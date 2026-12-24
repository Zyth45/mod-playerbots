/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_JINDOTOTEMRULE_H
#define PLAYERBOTS_JINDOTOTEMRULE_H

#include <cstdint>

// Jin'do the Hexxer's CoA script puts his totems at random points of a pit about 80 by 85 yd, far from the main tank
// more often than not. The chase leash (38.5 yd from the tank) and the combat regroup (40 yd) kept the bots off the
// marked totem: they shot wands out of range at it while it held a member. No game state, for the standalone test.
namespace ZulGurubHelpers
{
    inline constexpr std::uint32_t ZG_MAP_ID = 309;
    inline constexpr std::uint32_t NPC_BRAIN_WASH_TOTEM = 15112;
    inline constexpr std::uint32_t NPC_POWERFUL_HEALING_WARD = 14987;

    // Whether a bot may leave the tank for this target. Only while the totem lives and is its target: both rules hold
    // it again right after. Healers stay with the tank.
    constexpr bool LeavesTankFor(std::uint32_t map, std::uint32_t entry, bool alive, bool healer)
    {
        return map == ZG_MAP_ID && alive && !healer &&
               (entry == NPC_BRAIN_WASH_TOTEM || entry == NPC_POWERFUL_HEALING_WARD);
    }
}

#endif
