/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAREVEALRULES_H
#define PLAYERBOTS_COAREVEALRULES_H

#include <cstdint>

// A spell that only reveals stealthed or invisible enemies in an area is no attack. Vigil of the Moon (Starcaller,
// 802797) puts a ground aura on the enemies of the spot, a dispel immunity of stealth and invisibility and a dummy,
// with no damage: its enemy-area target made it an area attack, and a Moon Priest healer cast it 5 to 9 times a
// Road run, 6 % of her mana each, half a bar a run (bench, 19/12). Without the game objects, for the unit test.
namespace CoaReveal
{
// The core's values: SPELL_EFFECT_PERSISTENT_AREA_AURA 27, SPELL_EFFECT_APPLY_AURA 6, SPELL_EFFECT_TRIGGER_SPELL 64,
// SPELL_AURA_DUMMY 4, SPELL_AURA_DISPEL_IMMUNITY 41, DISPEL_STEALTH 5, DISPEL_INVISIBILITY 6.
constexpr uint32_t EFFECT_APPLY_AURA = 6;
constexpr uint32_t EFFECT_PERSISTENT_AREA_AURA = 27;
constexpr uint32_t EFFECT_TRIGGER_SPELL = 64;
constexpr uint32_t AURA_DUMMY = 4;
constexpr uint32_t AURA_DISPEL_IMMUNITY = 41;
constexpr int32_t DISPEL_STEALTH = 5;
constexpr int32_t DISPEL_INVISIBILITY = 6;

struct Effect
{
    uint32_t effect;  // 0: no effect
    uint32_t aura;
    int32_t misc;
};

// True when the spell reveals (a dispel immunity of stealth or invisibility) and does nothing else: its other
// effects are dummies or triggers (what the triggered spells do is classified on its own, damage included).
inline bool RevealsOnly(Effect const* effects, uint32_t count)
{
    bool reveals = false;
    for (uint32_t i = 0; i < count; ++i)
    {
        Effect const& e = effects[i];
        if (!e.effect || e.effect == EFFECT_TRIGGER_SPELL)
            continue;
        if (e.effect != EFFECT_APPLY_AURA && e.effect != EFFECT_PERSISTENT_AREA_AURA)
            return false;
        if (e.aura == AURA_DISPEL_IMMUNITY && (e.misc == DISPEL_STEALTH || e.misc == DISPEL_INVISIBILITY))
            reveals = true;
        else if (e.aura != AURA_DUMMY)
            return false;
    }
    return reveals;
}
}

#endif
