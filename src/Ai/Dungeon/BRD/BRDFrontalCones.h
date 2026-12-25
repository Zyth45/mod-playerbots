/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_BRDFRONTALCONES_H
#define PLAYERBOTS_BRDFRONTALCONES_H

#include "Ai/Dungeon/FrontalConeRule.h"

namespace BlackrockDepths
{
    // Seeth'rel's Cone of Cold (15244): instant, every 15-17 s at the tank, 10 yd and 53 degrees (the core's
    // spell_cone table).
    // Hurley Blackbreath's Flame Breath (9573): a 2 s cast at the tank every 10-14 s, 15 yd and 53 degrees (the
    // core's spell_cone table), the same spell on every difficulty (x12 damage on Mythic, enough to kill a healer from
    // full health). "coa boss dodge" watches the bot's own target only, and the group kills his cronies first.
    // Neither the boss's victim nor the unit the breath is aimed at steps out, and the tank never does.
    constexpr DungeonBoss::FrontalCone FRONTAL_CONES[] = {
        { "seeth'rel", 10.0f, DungeonBoss::DegreesToRadians(26.5f), nullptr },
        { "hurley blackbreath", 15.0f, DungeonBoss::DegreesToRadians(26.5f), "Flame Breath" },
    };
}

#endif
