/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_BOT_UPKEEP_RULES_H
#define COA_BOT_UPKEEP_RULES_H

#include <algorithm>
#include <cstdint>

// CoA Economy 3.4.6: what a bot's upkeep costs it, apart from the game objects, so that
// tests/coa_bot_upkeep_rules.cpp can check it.
namespace CoaEconomy::UpkeepRules
{
    // Whether a bot pays for the repair the module gives it. Paid repairs off: never (free, as before). Under
    // freeBelowLevel: never. Otherwise only when it keeps at least level x reservePerLevel copper after paying:
    // a bot short of gold is repaired for free, so a paid repair never leaves it broke (the safety net).
    inline bool RepairIsPaid(bool paidOn, std::uint32_t level, std::uint32_t freeBelowLevel, std::uint64_t money,
                             std::uint64_t cost, std::uint64_t reservePerLevel)
    {
        if (!paidOn || !cost || level < freeBelowLevel)
            return false;
        std::uint64_t const reserve = std::uint64_t(level) * reservePerLevel;
        return money >= cost && money - cost >= reserve;
    }

    // How many of a consumable the factory gives, out of count, at percent (100 = all, as before). Something given
    // stays at least 1; 0 % gives nothing.
    inline std::uint32_t ConsumableCount(std::uint32_t count, std::uint32_t percent)
    {
        if (!count || percent >= 100)
            return count;
        if (!percent)
            return 0;
        std::uint64_t const scaled = (std::uint64_t(count) * percent + 99) / 100;
        return std::uint32_t(scaled ? scaled : 1);
    }

    // 3.4.6 (VendorSales.EquipmentPercent): a vendor pays a random bot only percent of an equipment sale.
    // Equipment is a weapon (item class 2) or an armor (item class 4) of uncommon quality (2) or better; the rest,
    // grey items, trade goods, consumables, is paid in full. 100 = in full, as before.
    inline bool VendorCutApplies(std::uint32_t quality, std::uint32_t itemClass)
    {
        return quality >= 2 && (itemClass == 2 || itemClass == 4);
    }
    // The copper the vendor no longer pays, out of the copper the core paid.
    inline std::uint64_t VendorCut(std::uint64_t paid, std::uint32_t percent)
    {
        if (percent >= 100)
            return 0;
        return paid - paid * percent / 100;
    }

    // 3.4.6 (LuxuryMounts): a rich random bot buys a vendor mount. It keeps baseCopper + level x
    // perLevelCopper, and spends at most surplusPercent of what it holds above that on one mount.
    inline std::uint64_t LuxuryBudget(std::uint64_t money, std::uint32_t level, std::uint64_t baseCopper,
                                      std::uint64_t perLevelCopper, std::uint32_t surplusPercent)
    {
        std::uint64_t const reserve = baseCopper + std::uint64_t(level) * perLevelCopper;
        if (money <= reserve)
            return 0;
        return (money - reserve) * std::min<std::uint32_t>(surplusPercent, 100) / 100;
    }
}

#endif
