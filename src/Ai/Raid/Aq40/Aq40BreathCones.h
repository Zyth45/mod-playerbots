/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_AQ40BREATHCONES_H
#define PLAYERBOTS_AQ40BREATHCONES_H

#include "Ai/Dungeon/FrontalConeRule.h"

namespace CoaAq40
{
    // Ouro's Sand Breath (2116803) and Acidic Breath (2116835): 2 s casts at his victim every 20 s and 30 s, then 3 s
    // of hits every half second in a 24 degree cone of 60 yd. The sand takes all the threat of whoever it hits. He is
    // rooted and turns only to his victim. Out of the cone for the breath only: at his flank for the whole fight, the
    // healers and the ranged would stand in his Whirling Sweep (15 yd).
    constexpr DungeonBoss::FrontalCone OURO_BREATHS[] = {
        { "ouro", 60.0f, DungeonBoss::DegreesToRadians(12.0f), "Sand Breath" },
        { "ouro", 60.0f, DungeonBoss::DegreesToRadians(12.0f), "Acidic Breath" },
    };
}

#endif
