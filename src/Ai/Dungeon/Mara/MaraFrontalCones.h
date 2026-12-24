/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_MARAFRONTALCONES_H
#define PLAYERBOTS_MARAFRONTALCONES_H

#include "Ai/Dungeon/FrontalConeRule.h"

namespace Maraudon
{
    // Lord Vyletongue's Focused Burst (2100740): a 4.5 s cast at the tank, then a 24 degree cone of 100 yd at them
    // (2100741). Tinkerer Gizlock's Goblin Dragon Gun (21833): 8 s of a 24 degree cone of 10 yd in front of him.
    // Veng's Cut Down (2100730): a 3 s cast every 20-22 s, 15 yd and 24 degrees in front of him, 150% weapon damage
    // and a 5 s stun.
    constexpr DungeonBoss::FrontalCone FRONTAL_CONES[] = {
        { "lord vyletongue", 100.0f, DungeonBoss::DegreesToRadians(12.0f), "Focused Burst" },
        { "tinkerer gizlock", 10.0f, DungeonBoss::DegreesToRadians(12.0f), "Goblin Dragon Gun" },
        { "veng", 15.0f, DungeonBoss::DegreesToRadians(12.0f), "Cut Down" },
    };
}

#endif
