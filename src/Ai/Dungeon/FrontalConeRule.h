/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_FRONTALCONERULE_H
#define PLAYERBOTS_FRONTALCONERULE_H

#include <cmath>

// The geometry of the cones a dungeon boss casts in front of itself, without game state
// (tests/coa_frontal_cones.cpp). Which boss, which cast and which bot is DungeonBoss::ConeOver.
namespace DungeonBoss
{
    constexpr float DegreesToRadians(float degrees) { return degrees * 3.14159265f / 180.0f; }

    // A cone a boss casts in front of itself. With a spell name the cone is there while the boss casts it or
    // carries it as an aura (a channel such as Goblin Dragon Gun); without one the boss casts it so often, or
    // without a cast bar, that its front is never safe.
    struct FrontalCone
    {
        char const* boss;
        float reach;
        float halfArc;
        char const* spell;
    };

    // Margin around a cone, so that the boss turning to a new target does not catch a bot at its edge.
    constexpr float CONE_MARGIN = DegreesToRadians(15.0f);
    constexpr float CONE_SIDE_STEP = DegreesToRadians(30.0f);
    // Past the reach, which the core measures between the edges of the two units.
    constexpr float RANGE_MARGIN = 2.0f;

    // From the boss's centre: where the cone's reach ends for a boss of that combat reach.
    constexpr float KeepAwayDistance(float radius, float combatReach) { return radius + combatReach + RANGE_MARGIN; }

    // `distance` from the boss's centre, `angle` from its facing in (-pi, pi].
    inline bool InCone(float distance, float angle, float reach, float halfArc, float combatReach)
    {
        return distance < KeepAwayDistance(reach, combatReach) && std::fabs(angle) < halfArc + CONE_MARGIN;
    }

    // The angle from the boss's facing to step to: out on the bot's own side, never across the front.
    constexpr float ConeExitAngle(float angle, float halfArc)
    {
        return angle >= 0.0f ? halfArc + CONE_SIDE_STEP : -(halfArc + CONE_SIDE_STEP);
    }
}

#endif
