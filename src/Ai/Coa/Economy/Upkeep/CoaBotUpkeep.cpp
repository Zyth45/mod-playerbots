/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaBotUpkeep.h"

#include "CheckMountStateAction.h"
#include "CoaBotUpkeepRules.h"
#include "CreatureData.h"
#include "DBCStores.h"
#include "GameEventMgr.h"
#include "Item.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "Random.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "World.h"
#include "WorldSession.h"

#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
    bool IsRandomBot(Player* bot)
    {
        WorldSession* session = bot ? bot->GetSession() : nullptr;
        return session && sPlayerbotAIConfig.IsInRandomAccountList(session->GetAccountId());
    }

    // 3.4.6: the ground mounts sold for gold by a vendor of Kalimdor or the Eastern Kingdoms (map 1 or 0)
    // with a spawn outside the game events, read once from the server's own tables. No reputation asked, a spell
    // the item teaches (its learn trigger) that is a mount and not a flying one, a price; the class and race masks
    // and the vendors' faction templates are checked per bot.
    struct LuxuryOffer
    {
        std::uint32_t item = 0;
        std::uint32_t spell = 0;
        std::uint64_t price = 0;
        std::uint32_t level = 0;
        std::uint32_t classMask = 0;
        std::uint32_t raceMask = 0;
        std::vector<std::uint32_t> vendorFactions;
    };

    bool IsGroundMount(SpellInfo const* info)
    {
        bool mounted = false;
        for (SpellEffectInfo const& effect : info->GetEffects())
        {
            if (effect.ApplyAuraName == SPELL_AURA_MOD_INCREASE_MOUNTED_FLIGHT_SPEED || effect.ApplyAuraName == SPELL_AURA_FLY)
                return false;
            if (effect.ApplyAuraName == SPELL_AURA_MOUNTED)
                mounted = true;
        }
        return mounted;
    }

    std::vector<LuxuryOffer> const& LuxuryOffers()
    {
        static std::vector<LuxuryOffer> offers;
        static std::once_flag once;
        std::call_once(once, []()
        {
            std::unordered_set<ObjectGuid::LowType> eventSpawns;
            for (auto const& guids : sGameEventMgr->GameEventCreatureGuids)
                eventSpawns.insert(guids.begin(), guids.end());
            std::unordered_set<std::uint32_t> vendors;  // creature entries with a spawn on map 0 or 1, no event
            for (auto const& [spawnId, data] : sObjectMgr->GetAllCreatureData())
                if ((data.mapid == 0 || data.mapid == 1) && !eventSpawns.count(spawnId))
                    vendors.insert(data.id);
            std::unordered_map<std::uint32_t, std::size_t> byItem;
            for (std::uint32_t const entry : vendors)
            {
                CreatureTemplate const* creature = sObjectMgr->GetCreatureTemplate(entry);
                VendorItemData const* list = sObjectMgr->GetNpcVendorItemList(entry);
                if (!creature || !list)
                    continue;
                for (VendorItem const* sold : list->m_items)
                {
                    if (!sold || sold->ExtendedCost)
                        continue;
                    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(sold->item);
                    if (!proto || proto->Class != ITEM_CLASS_MISC || proto->SubClass != ITEM_SUBCLASS_JUNK_MOUNT ||
                        !proto->BuyPrice || proto->RequiredReputationFaction || proto->RequiredSkill ||
                        proto->RequiredSpell)
                        continue;
                    std::uint32_t spell = 0;
                    for (auto const& itemSpell : proto->Spells)
                        if (itemSpell.SpellTrigger == ITEM_SPELLTRIGGER_LEARN_SPELL_ID && itemSpell.SpellId > 0)
                            spell = std::uint32_t(itemSpell.SpellId);
                    SpellInfo const* info = spell ? sSpellMgr->GetSpellInfo(spell) : nullptr;
                    if (!info || !IsGroundMount(info))
                        continue;
                    auto [found, added] = byItem.emplace(proto->ItemId, offers.size());
                    if (added)
                    {
                        LuxuryOffer offer;
                        offer.item = proto->ItemId;
                        offer.spell = spell;
                        offer.price = proto->BuyPrice;
                        offer.level = proto->RequiredLevel;
                        offer.classMask = proto->AllowableClass;
                        offer.raceMask = proto->AllowableRace;
                        offers.push_back(offer);
                    }
                    offers[found->second].vendorFactions.push_back(creature->faction);
                }
            }
            LOG_INFO("playerbots.coa", "CoaEconomy: {} vendor ground mounts for the luxury purchases", offers.size());
        });
        return offers;
    }
}

namespace CoaEconomy::Upkeep
{
    // Player::DurabilityRepair's cost, read only: the same positions as DurabilityRepairAll (equipped, backpack, the
    // bags themselves, then the bags' content), the same tables and rounding, no discount.
    std::uint64_t RepairCost(Player* bot)
    {
        if (!bot)
            return 0;
        float const rate = sWorld->getRate(RATE_REPAIRCOST);
        auto const costOf = [bot, rate](std::uint16_t pos) -> std::uint64_t
        {
            Item* item = bot->GetItemByPos(pos);
            if (!item)
                return 0;
            std::uint32_t const maxDurability = item->GetUInt32Value(ITEM_FIELD_MAXDURABILITY);
            std::uint32_t const curDurability = item->GetUInt32Value(ITEM_FIELD_DURABILITY);
            if (!maxDurability || curDurability >= maxDurability)
                return 0;
            ItemTemplate const* proto = item->GetTemplate();
            DurabilityCostsEntry const* dcost = proto ? sDurabilityCostsStore.LookupEntry(proto->ItemLevel) : nullptr;
            DurabilityQualityEntry const* quality =
                proto ? sDurabilityQualityStore.LookupEntry((proto->Quality + 1) * 2) : nullptr;
            if (!dcost || !quality)
                return 0;
            std::uint32_t const multiplier =
                dcost->multiplier[ItemSubClassToDurabilityMultiplierId(proto->Class, proto->SubClass)];
            std::uint32_t costs =
                std::uint32_t((maxDurability - curDurability) * multiplier * double(quality->quality_mod));
            costs = std::uint32_t(costs * 1.0f * rate);
            return costs ? costs : 1;
        };
        std::uint64_t total = 0;
        for (std::uint8_t i = EQUIPMENT_SLOT_START; i < INVENTORY_SLOT_ITEM_END; ++i)
            total += costOf(std::uint16_t((INVENTORY_SLOT_BAG_0 << 8) | i));
        for (std::uint8_t j = INVENTORY_SLOT_BAG_START; j < INVENTORY_SLOT_BAG_END; ++j)
            for (std::uint8_t i = 0; i < MAX_BAG_SIZE; ++i)
                total += costOf(std::uint16_t((j << 8) | i));
        return total;
    }

    void Repair(Player* bot)
    {
        if (!bot)
            return;
        if (sPlayerbotAIConfig.coaEconomyBotRepairsPaid && IsRandomBot(bot) &&
            UpkeepRules::RepairIsPaid(true, bot->GetLevel(), sPlayerbotAIConfig.coaEconomyBotRepairsFreeBelowLevel,
                                      bot->GetMoney(), RepairCost(bot),
                                      sPlayerbotAIConfig.coaEconomyBotRepairsReservePerLevel))
            bot->DurabilityRepairAll(true, 1.0f, false);  // the core charges each item, as at a vendor
        // Free, as before; after a paid repair it only mends what was left (nothing, the money was checked).
        bot->DurabilityRepairAll(false, 1.0f, false);
    }

    std::uint32_t ConsumableCount(Player* bot, std::uint32_t count)
    {
        std::uint32_t const percent = sPlayerbotAIConfig.coaEconomyFactoryConsumablePercent;
        if (percent >= 100 || !IsRandomBot(bot))
            return count;
        return UpkeepRules::ConsumableCount(count, percent);
    }

    void VendorSaleCut(Player* bot, ItemTemplate const* proto, std::uint64_t moneyBefore)
    {
        std::uint32_t const percent = sPlayerbotAIConfig.coaEconomyVendorEquipmentPercent;
        if (percent >= 100 || !bot || !proto || !UpkeepRules::VendorCutApplies(proto->Quality, proto->Class) ||
            !IsRandomBot(bot))
            return;
        std::uint64_t const money = bot->GetMoney();
        if (money <= moneyBefore)
            return;
        std::uint64_t const cut = UpkeepRules::VendorCut(money - moneyBefore, percent);
        if (!cut)
            return;
        bot->ModifyMoney(-int32(cut));
    }

    void LuxuryMount(Player* bot)
    {
        if (!sPlayerbotAIConfig.coaEconomyLuxuryMountsEnable || !bot ||
            bot->GetLevel() < sPlayerbotAIConfig.coaEconomyLuxuryMountsMinLevel || !IsRandomBot(bot))
            return;
        std::uint64_t const budget = UpkeepRules::LuxuryBudget(
            bot->GetMoney(), bot->GetLevel(), sPlayerbotAIConfig.coaEconomyLuxuryMountsReserveCopper,
            sPlayerbotAIConfig.coaEconomyLuxuryMountsReservePerLevel, sPlayerbotAIConfig.coaEconomyLuxuryMountsSurplusPercent);
        if (!budget)
            return;
        FactionTemplateEntry const* own = bot->GetFactionTemplateEntry();
        if (!own)
            return;
        LuxuryOffer const* best = nullptr;
        std::uint32_t ties = 0;
        for (LuxuryOffer const& offer : LuxuryOffers())
        {
            if (offer.price > budget || offer.level > bot->GetLevel() ||
                !(offer.classMask & bot->getClassMask()) ||
                !(offer.raceMask & bot->getRaceMask()) || bot->HasSpell(offer.spell))
                continue;
            bool sold = false;
            for (std::uint32_t const faction : offer.vendorFactions)
            {
                FactionTemplateEntry const* vendor = sFactionTemplateStore.LookupEntry(faction);
                if (vendor && !vendor->IsHostileTo(*own))
                {
                    sold = true;
                    break;
                }
            }
            if (!sold)
                continue;
            // The dearest; among equal prices, one at random.
            if (!best || offer.price > best->price)
            {
                best = &offer;
                ties = 1;
            }
            else if (offer.price == best->price && urand(0, ties++) == 0)
                best = &offer;
        }
        if (!best)
            return;
        bot->ModifyMoney(-int32(best->price));
        bot->learnSpell(best->spell);
        CheckMountStateAction::SetPreferredMount(bot->GetGUID().GetCounter(), 0, best->spell);
    }
}
