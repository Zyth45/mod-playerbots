/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_MCBOMBESCAPERULE_H
#define PLAYERBOTS_MCBOMBESCAPERULE_H

#include <cmath>
#include <optional>
#include <vector>

#include "Ai/Coa/Combat/PullGuard/CoaRetreatPullGuardRule.h"

// Baron Geddon's Living Bomb (2105702 to 2105705, 8 s, then an explosion within 5 yd of the carrier). The carrier walks
// straight away from the raid; a tank did so up to 20.5 yd from Shazzrah, still at his place, who joined the fight with
// the packs around him. The way out now turns aside from the enemies that are not fighting yet.
namespace MoltenCoreHelpers
{
    // Added to the aggro range of each idle enemy: the carrier may drift, and so may they.
    constexpr float BOMB_PULL_MARGIN = 3.0f;

    // Where the carrier may go, from straight away from the raid to a quarter turn on either side, in radians.
    constexpr float BOMB_TURN = 0.3926991f;  // 22.5 degrees
    constexpr float BOMB_TURNS[] = {0.0f, BOMB_TURN, -BOMB_TURN, 2 * BOMB_TURN, -2 * BOMB_TURN,
                                    3 * BOMB_TURN, -3 * BOMB_TURN, 4 * BOMB_TURN, -4 * BOMB_TURN};

    struct BombSpot
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;
    };

    // The first way out, the straightest first, that comes no closer to an idle enemy within its aggro range. `walk`
    // gives the spot reached at an angle, or none if the ground refuses it. None: every way is refused, the caller
    // keeps the plain one.
    template <class Walk>
    std::optional<BombSpot> BombWayOut(BombSpot const& from, float away,
                                       std::vector<CoaRetreatPullGuardRule::Hazard> const& idle, Walk&& walk)
    {
        for (float const turn : BOMB_TURNS)
        {
            std::optional<BombSpot> const to = walk(away + turn);
            if (to && CoaRetreatPullGuardRule::StepPenalty(idle, from.x, from.y, from.z, to->x, to->y, to->z) <= 0.0f)
                return to;
        }
        return std::nullopt;
    }
}

#endif
