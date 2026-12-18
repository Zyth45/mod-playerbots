/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAKNOCKBACKCEILINGRULES_H
#define PLAYERBOTS_COAKNOCKBACKCEILINGRULES_H

#include <algorithm>
#include <cmath>

// A bot's knockback is a server spline with no collision: a client stops at the ceiling, a bot went through it and
// could land on the floor above, among a pack it then pulled. Without the game objects, for the unit test.
namespace CoaKnockbackCeiling
{
// Lowest rise kept when a model sits right over the bot's head, so the knockback still lifts it off the ground.
constexpr float MinRise = 0.3f;

// How high a free flight rises above its start: v^2 / 2g.
inline float FreeRise(float verticalSpeed, float gravity)
{
    return verticalSpeed > 0.0f && gravity > 0.0f ? verticalSpeed * verticalSpeed / (2.0f * gravity) : 0.0f;
}

// The vertical speed to use when the first model straight above the head is `ceilingGap` yards up (negative: none
// found). Unchanged when nothing is hit below the free apex; otherwise the apex stops at the ceiling.
inline float CappedVerticalSpeed(float verticalSpeed, float gravity, float ceilingGap)
{
    float const rise = FreeRise(verticalSpeed, gravity);
    if (rise <= 0.0f || ceilingGap < 0.0f || ceilingGap >= rise)
        return verticalSpeed;

    return std::sqrt(2.0f * gravity * std::max(ceilingGap, MinRise));
}
}

#endif
