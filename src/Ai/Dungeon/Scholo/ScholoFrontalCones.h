/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_SCHOLOFRONTALCONES_H
#define PLAYERBOTS_SCHOLOFRONTALCONES_H

#include "Ai/Dungeon/FrontalConeRule.h"

namespace Scholomance
{
    // Lorekeeper Polkelt's Corrosive Acid (2100372): a 3 s cast at a random player, a 24 degree cone of 45 yd that
    // hits for a great part of a tank's health. The Ravenian's Mortal Cleave (2100193) and Lord Alexei Barov's
    // Shadow Cleave (2100356) are instant cones of 10 yd at the tank.
    // Ras Frostwhisper's Frostbolt Volley (2100367 on Heroic, 2100368 on Mythic): a 3 s cast at a random player every
    // 15-17 s, 40 yd and 24 degrees. It can be kicked (CoaDungeonPriorities); a bot in front steps aside first.
    // Marduk Blackpool's Shadow Bolt Volley (2100054, 2100055 on Mythic): the same shape and pace.
    constexpr DungeonBoss::FrontalCone FRONTAL_CONES[] = {
        { "lorekeeper polkelt", 45.0f, DungeonBoss::DegreesToRadians(12.0f), "Corrosive Acid" },
        { "the ravenian", 10.0f, DungeonBoss::DegreesToRadians(12.0f), nullptr },
        { "lord alexei barov", 10.0f, DungeonBoss::DegreesToRadians(12.0f), nullptr },
        { "ras frostwhisper", 40.0f, DungeonBoss::DegreesToRadians(12.0f), "Frostbolt Volley" },
        { "marduk blackpool", 40.0f, DungeonBoss::DegreesToRadians(12.0f), "Shadow Bolt Volley" },
    };
}

#endif
