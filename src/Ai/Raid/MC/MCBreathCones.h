/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_MCBREATHCONES_H
#define PLAYERBOTS_MCBREATHCONES_H

#include "Ai/Dungeon/FrontalConeRule.h"

namespace MoltenCoreHelpers
{
    // Magmadar's two heads (80642, 80643) each draw Scorching Breath (2105360) for 2 s every 16-20 s, then breathe for
    // 3 s, a hit every half second in a 24 degree cone of 30 yd (2105361). They aim at their own victim, who is not
    // always the tank of the body: the cone is taken from the head, and no spot around the body is safe from both.
    constexpr DungeonBoss::FrontalCone MAGMADAR_HEAD_BREATHS[] = {
        { "magmadar's right head", 30.0f, DungeonBoss::DegreesToRadians(12.0f), "Scorching Breath" },
        { "magmadar's left head", 30.0f, DungeonBoss::DegreesToRadians(12.0f), "Scorching Breath" },
    };
}

#endif
