/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaRpgTrade.h"

#include "CoaArtisans.h"
#include "CoaBotAuctions.h"
#include "CoaBotUpkeep.h"
#include "CoaEconomyRules.h"
#include "CoaItemTrail.h"
#include "CoaMaterials.h"
#include "CoaMissionMgr.h"
#include "Creature.h"
#include "Event.h"
#include "GameTime.h"
#include "Item.h"
#include "ItemPackets.h"
#include "ItemUsageValue.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace CoaEconomy::RpgTrade
{

namespace
{
    Creature* AsNpc(WorldObject* object, uint32 npcFlag)
    {
        Creature* creature = object ? object->ToCreature() : nullptr;
        return creature && creature->IsInWorld() && creature->IsAlive() && creature->HasNpcFlag(NPCFlags(npcFlag))
            ? creature : nullptr;
    }

    uint8 BagUsed(PlayerbotAI* botAI)
    {
        return botAI->GetAiObjectContext()->GetValue<uint8>("bag space")->Get();
    }

    ItemUsage UsageOf(PlayerbotAI* botAI, Item* item)
    {
        return botAI->GetAiObjectContext()->GetValue<ItemUsage>("item usage", item->GetEntry())->Get();
    }

    // Calls fn for every item in the backpack and the bags.
    template <typename Fn>
    void ForEachBagItem(Player* bot, Fn&& fn)
    {
        for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
            if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                fn(item);
        for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
            if (Bag* bag = bot->GetBagByPos(bagSlot))
                for (uint32 slot = 0; slot < bag->GetBagSize(); ++slot)
                    if (Item* item = bag->GetItemByPos(uint8(slot)))
                        fn(item);
    }

    bool HasAuctionLoot(PlayerbotAI* botAI)
    {
        bool found = false;
        ForEachBagItem(botAI->GetBot(), [&](Item* item)
        {
            if (!found && !item->IsSoulBound() && UsageOf(botAI, item) == ITEM_USAGE_AH &&
                !BotAuctions::IsLeftForVendor(item->GetGUID()))
                found = true;
        });
        return found;
    }

    // What a vendor stop sells (SellToVendor) and what makes a bot want one (WantsVendor): one test for both, so a bot
    // never walks to a vendor for what the vendor will not take (3.4 fix: "can sell" counted the auction loot too).
    struct VendorPlan
    {
        bool botAuctions = false;
        uint8 bagUsed = 0;
        std::unordered_set<uint32> stock;
        std::unordered_set<uint32> enchanting;
    };

    VendorPlan PlanFor(PlayerbotAI* botAI)
    {
        Player* bot = botAI->GetBot();
        return {BotAuctions::IsEnabled(), BagUsed(botAI), Materials::StockReagents(bot), Artisans::EnchantReagents(bot)};
    }

    // inThisSale: how many of the same item the sale under way already takes, so that it leaves the stock.
    bool SoldAtVendor(PlayerbotAI* botAI, Item* item, VendorPlan const& plan, uint32 inThisSale = 0)
    {
        ItemTemplate const* proto = item->GetTemplate();
        if (!proto || !proto->SellPrice || item->IsInTrade())
            return false;
        Player* bot = botAI->GetBot();
        // An artisan keeps its reagents, an enchanter those of its enchantments (3.2.2), unless the bags are nearly full.
        auto const kept = [&]
        {
            return Materials::KeepsInStock(bot, item, plan.stock, inThisSale) ||
                   Artisans::KeepsForEnchanting(bot, item, plan.enchanting, inThisSale);
        };
        if (plan.bagUsed < 95 && kept())
            return false;
        ItemUsage const usage = UsageOf(botAI, item);
        // 3.7.0: what its turn at the house left for a vendor is a vendor good, a rare recipe or gem too.
        bool const marked = plan.botAuctions && !item->IsSoulBound() && BotAuctions::IsLeftForVendor(item->GetGUID());
        bool const idleStock = (usage == ITEM_USAGE_SKILL || usage == ITEM_USAGE_NONE) && plan.stock.count(proto->ItemId);
        bool const left = marked && CoaEconomyRules::SellsLeftPiece(marked, usage == ITEM_USAGE_AH, idleStock,
                                                                    idleStock && kept());
        return CoaEconomyRules::SellsAtVendor(usage == ITEM_USAGE_VENDOR || left, usage == ITEM_USAGE_AH, plan.botAuctions,
                                              plan.bagUsed, proto->Quality,
                                              CoaEconomyRules::ProtectedBoe(proto->Bonding == BIND_WHEN_EQUIPPED,
                                                                            item->IsSoulBound(), proto->Quality));
    }

    // The bots whose last vendor stop sold nothing, and when (GameTime): the next one waits (VendorVisitWaits).
    std::mutex emptyLock;  // the bots' AI runs on the map threads
    std::unordered_map<uint64, uint32> emptyVendorStop;

    uint32 Now() { return uint32(GameTime::GetGameTime().count()); }

    bool VendorWaits(Player* bot)
    {
        std::lock_guard<std::mutex> guard(emptyLock);
        auto it = emptyVendorStop.find(bot->GetGUID().GetRawValue());
        if (it == emptyVendorStop.end())
            return false;
        if (CoaEconomyRules::VendorVisitWaits(it->second, Now(), CoaEconomyRules::EmptyVendorWaitSeconds))
            return true;
        emptyVendorStop.erase(it);
        return false;
    }

    void NoteVendorStop(Player* bot, bool soldSomething)
    {
        std::lock_guard<std::mutex> guard(emptyLock);
        if (soldSomething)
            emptyVendorStop.erase(bot->GetGUID().GetRawValue());
        else
            emptyVendorStop[bot->GetGUID().GetRawValue()] = Now();
    }

    // The bags' slots as the "bag space" value counts them (BagSpaceValue): the backpack and the general bags.
    void BagSlots(Player* bot, uint32& used, uint32& total)
    {
        used = 0;
        total = 16;
        for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
            if (bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                ++used;
        for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
            if (Bag* bag = bot->GetBagByPos(bagSlot))
                if (bag->GetTemplate()->Class == ITEM_CLASS_CONTAINER &&
                    bag->GetTemplate()->SubClass == ITEM_SUBCLASS_CONTAINER)
                {
                    total += bag->GetBagSize();
                    used += bag->GetBagSize() - bag->GetFreeSlots();
                }
    }

    bool WantsVendor(PlayerbotAI* botAI)
    {
        Player* bot = botAI->GetBot();
        uint8 const bagUsed = BagUsed(botAI);
        // The cheap tests first: most bots stop here.
        if (!CoaEconomyRules::WantsVendor(sPlayerbotAIConfig.coaEconomyRpgSellEnable, bagUsed,
                                          sPlayerbotAIConfig.coaEconomyRpgSellBagPercent, true) ||
            sCoaMissionMgr.IsOnMission(bot) || VendorWaits(bot))
            return false;
        VendorPlan const plan = PlanFor(botAI);
        bool canSell = false;
        ForEachBagItem(bot, [&](Item* item)
        {
            if (!canSell && SoldAtVendor(botAI, item, plan))
                canSell = true;
        });
        return CoaEconomyRules::WantsVendor(true, bagUsed, sPlayerbotAIConfig.coaEconomyRpgSellBagPercent, canSell);
    }

    bool WantsAuctioneer(PlayerbotAI* botAI)
    {
        // 3.1.4: guild stock to bank or surplus to sell is a reason too (a gatherer's ore is no auction loot to it).
        // 3.2: and gold to buy an upgrade, once an hour (BotAuctions.Shop): it went only to sell before.
        return BotAuctions::IsEnabled() && !BotAuctions::IsOnCooldown(botAI->GetBot()->GetGUID()) &&
               (HasAuctionLoot(botAI) || Materials::HasStockWork(botAI->GetBot()) ||
                BotAuctions::WantsToShop(botAI->GetBot()));
    }

    // What goes to the vendor: what the bot's item usage marks for a vendor, and its auction loot too when the bot
    // does not use the auction house or its bags are nearly full.
    uint32 SellToVendor(PlayerbotAI* botAI, Creature* vendor)
    {
        Player* bot = botAI->GetBot();
        // A bot on a gathering mission keeps what it gathers for its owner (as SellAction).
        if (sCoaMissionMgr.IsOnMission(bot))
            return 0;
        VendorPlan const plan = PlanFor(botAI);
        std::vector<Item*> toSell, greens;
        uint32 used = 0, total = 0;
        BagSlots(bot, used, total);
        std::unordered_map<uint32, uint32> taken;  // item -> how many of it this sale takes
        ForEachBagItem(bot, [&](Item* item)
        {
            uint32& inThisSale = taken[item->GetEntry()];
            if (!SoldAtVendor(botAI, item, plan, inThisSale))
                return;
            inThisSale += item->GetCount();
            // 3.4 (final 8): with the bots' house on, a green piece bound when equipped goes last, only to make room.
            ItemTemplate const* proto = item->GetTemplate();
            if (plan.botAuctions && !BotAuctions::IsLeftForVendor(item->GetGUID()) &&
                CoaEconomyRules::GreenBoe(proto->Bonding == BIND_WHEN_EQUIPPED, item->IsSoulBound(), proto->Quality))
                greens.push_back(item);
            else
                toSell.push_back(item);
        });
        uint32 const greensSold = CoaEconomyRules::GreenBoeToVendor(used, total, uint32(toSell.size()), uint32(greens.size()));
        toSell.insert(toSell.end(), greens.begin(), greens.begin() + greensSold);
        // A stop that sells nothing holds the next one off (3.4 fix), only when the bags made it wanted.
        if (!toSell.empty())
            NoteVendorStop(bot, true);
        else if (plan.bagUsed >= sPlayerbotAIConfig.coaEconomyRpgSellBagPercent)
            NoteVendorStop(bot, false);

        for (Item* item : toSell)
        {
            WorldPacket packet(CMSG_SELL_ITEM);
            packet << vendor->GetGUID() << item->GetGUID() << uint32(item->GetCount());
            WorldPackets::Item::SellItem sell(std::move(packet));
            sell.Read();
            CoaEconomy::ItemTrail::VendorSale trail(bot, item);
            BotAuctions::ForgetLeftForVendor(item->GetGUID());
            ItemTemplate const* soldProto = item->GetTemplate();
            uint64 const moneyBefore = bot->GetMoney();
            bot->GetSession()->HandleSellItemOpcode(sell);
            trail.Done();
            CoaEconomy::Upkeep::VendorSaleCut(bot, soldProto, moneyBefore);  // 3.4.6
        }
        return uint32(toSell.size());
    }
}

bool WantsTrade(PlayerbotAI* botAI)
{
    if (!botAI || !botAI->GetBot())
        return false;
    return WantsVendor(botAI) || WantsAuctioneer(botAI);
}

ObjectGuid ChooseTradeNpc(PlayerbotAI* botAI, std::vector<ObjectGuid> const& targets, float distanceLimit)
{
    Player* bot = botAI->GetBot();
    bool const vendor = WantsVendor(botAI);
    bool const auctioneer = WantsAuctioneer(botAI);
    if (!vendor && !auctioneer)
        return ObjectGuid();

    Creature* nearest = nullptr;
    for (ObjectGuid const& guid : targets)
    {
        WorldObject* object = ObjectAccessor::GetWorldObject(*bot, guid);
        Creature* npc = (vendor ? AsNpc(object, UNIT_NPC_FLAG_VENDOR) : nullptr);
        if (!npc && auctioneer)
            npc = AsNpc(object, UNIT_NPC_FLAG_AUCTIONEER);
        if (!npc)
            continue;
        if (distanceLimit > 0.0f && bot->GetDistance(npc) > distanceLimit)
            continue;
        if (!nearest || bot->GetExactDist(npc) < bot->GetExactDist(nearest))
            nearest = npc;
    }
    return nearest ? nearest->GetGUID() : ObjectGuid();
}

bool HasTradeNpcInReach(PlayerbotAI* botAI)
{
    if (!WantsTrade(botAI))
        return false;
    AiObjectContext* context = botAI->GetAiObjectContext();
    return !ChooseTradeNpc(botAI, AI_VALUE(GuidVector, "possible new rpg targets")).IsEmpty();
}

bool TradeAtNpc(PlayerbotAI* botAI, WorldObject* npc)
{
    if (!botAI || !npc)
        return false;

    AiObjectContext* context = botAI->GetAiObjectContext();
    bool traded = false;

    if (sPlayerbotAIConfig.coaEconomyRpgSellEnable)
    {
        if (Creature* vendor = AsNpc(npc, UNIT_NPC_FLAG_VENDOR))
        {
            // 3.1.4: a stop at a vendor is also when the guild stock goes to the bank (as at an auctioneer):
            // bots stop at vendors far more often than at auctioneers.
            traded |= Materials::TendGuildStock(botAI->GetBot()) > 0;
            // 3.2.2: an enchanter disenchants the pieces it would sell first (its reagents come from there).
            traded |= Materials::DisenchantBeforeSale(botAI->GetBot(), botAI) > 0;
            // 3.3.1 (Formulas.Buy): an enchanter buys a formula it may learn from this vendor, and learns it.
            traded |= Artisans::BuyFormulaAtVendor(botAI->GetBot(), vendor);
            traded |= SellToVendor(botAI, vendor) > 0;
        }

        if (AsNpc(npc, UNIT_NPC_FLAG_REPAIR) && AI_VALUE(bool, "should repair") && AI_VALUE(bool, "can repair"))
            traded |= botAI->DoSpecificAction("repair", Event("rpg action"), true);
    }

    if (AsNpc(npc, UNIT_NPC_FLAG_AUCTIONEER))
        traded |= BotAuctions::RequestVisit(botAI->GetBot(), npc->GetGUID());

    return traded;
}

} // namespace CoaEconomy::RpgTrade
