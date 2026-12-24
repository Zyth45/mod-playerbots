/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_BREATH_RULE_H
#define PLAYERBOTS_COA_BREATH_RULE_H

#include <cstdint>

// The breath guard's clock (CoA Combat, guard B2), with no game types so the unit test builds it alone.
//
// A bot under water for half its 180 s breath bar is brought back up, but never during a fight (its own movers own the
// bot). The bar runs down in a fight too, so the count does as well: a bot that spent it on Old Serra'kis comes up as
// soon as he is dead, not 90 s later, drowned. Surfacing for one tick restarts the count.
namespace CoaBreathRule
{
    inline constexpr std::uint32_t UNDER_WATER_LIMIT_MS = 90 * 1000;

    // Advances one bot's under-water time by `diffMs` and says whether to bring it up now. `underWaterMs` is the bot's
    // own counter; it goes back to zero on the surface and once the bot has been brought up.
    inline bool Step(std::uint32_t& underWaterMs, std::uint32_t diffMs, bool underWater, bool inCombat)
    {
        if (!underWater)
        {
            underWaterMs = 0;
            return false;
        }
        underWaterMs += diffMs;
        if (inCombat || underWaterMs < UNDER_WATER_LIMIT_MS)
            return false;
        underWaterMs = 0;
        return true;
    }
}

#endif
