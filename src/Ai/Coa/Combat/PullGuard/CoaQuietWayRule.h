/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_QUIET_WAY_RULE_H
#define PLAYERBOTS_COA_QUIET_WAY_RULE_H

#include <cstdint>

// Two more ways that keep clear of an idle pack in a five-man dungeon (CoaReachPathRule says which way does not), with
// AiPlayerbot.CoaCombat.QuietWay.Enable: a healer's to the ally it heals, and any bot's to a corpse or a chest. The
// pure half, read by the standalone test.
namespace CoaQuietWayRule
{
    // An ally under this health is reached whatever stands beside the way.
    inline constexpr float URGENT_HEALTH_PCT = 50.0f;
    // A loot given up is not looked at again for this long: by then the pack beside it is often dead.
    inline constexpr std::uint32_t LOOT_PASS_MS = 30000;

    struct Healer
    {
        bool heals = false;         // its role, and not the tank's
        bool fighting = false;
        bool playerTanks = false;   // the group keeps up with a player who tanks
    };

    struct Ally
    {
        bool ofTheGroup = false;
        float healthPct = 100.0f;
    };

    // Whether a healer looks at its way at all.
    inline bool HealerLooks(Healer const& healer, Ally const& ally)
    {
        return healer.heals && healer.fighting && !healer.playerTanks && ally.ofTheGroup &&
               ally.healthPct >= URGENT_HEALTH_PCT;
    }
}

#endif
