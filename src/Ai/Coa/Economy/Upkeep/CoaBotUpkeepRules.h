/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_BOT_UPKEEP_RULES_H
#define COA_BOT_UPKEEP_RULES_H

#include <cstdint>

// CoA Economy 3.4.6 (A/B bench): what a bot's upkeep costs it, apart from the game objects, so that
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
}

#endif
