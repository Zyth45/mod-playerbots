/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaBotUpkeep.h"

#include "CoaBotUpkeepRules.h"
#include "DBCStores.h"
#include "Item.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "World.h"
#include "WorldSession.h"

namespace
{
    bool IsRandomBot(Player* bot)
    {
        WorldSession* session = bot ? bot->GetSession() : nullptr;
        return session && sPlayerbotAIConfig.IsInRandomAccountList(session->GetAccountId());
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
}
