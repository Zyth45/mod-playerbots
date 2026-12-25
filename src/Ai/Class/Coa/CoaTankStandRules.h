/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COATANKSTANDRULES_H
#define PLAYERBOTS_COATANKSTANDRULES_H

#include <cstdint>

// A spell that makes its caster drop the boss: it cannot act (stunned, pacified, confused), it gives up its threat
// (feign death, sanctuary), or the core takes it out of the threat list (ThreatReference::ShouldBeOffline when the boss
// cannot see it, ShouldBeSuppressed when it is immune to the boss' blows). Illidan's Guile (Felsworn, 806109) kept a
// tank 8 s out of the fight: Taragaman turned to a damage dealer and killed it, then to the healer (bench, 25/12).
// Without the game objects, for the unit test.
namespace CoaTankStand
{
// The core's values: SPELL_AURA_MOD_CONFUSE 5, MOD_STUN 12, MOD_STEALTH 16, MOD_INVISIBILITY 18, MOD_PACIFY 25,
// SCHOOL_IMMUNITY 39, DAMAGE_IMMUNITY 40, MOD_PACIFY_SILENCE 60, FEIGN_DEATH 66, SPELL_SCHOOL_MASK_NORMAL 1,
// SPELL_EFFECT_APPLY_AURA 6, SPELL_EFFECT_SANCTUARY 79, TARGET_UNIT_CASTER 1, TARGET_UNIT_TARGET_ALLY 21.
constexpr uint32_t EFFECT_APPLY_AURA = 6;
constexpr uint32_t EFFECT_SANCTUARY = 79;
constexpr uint32_t TARGET_CASTER = 1;
constexpr uint32_t TARGET_ALLY = 21;
constexpr uint32_t AURA_CONFUSE = 5;
constexpr uint32_t AURA_STUN = 12;
constexpr uint32_t AURA_STEALTH = 16;
constexpr uint32_t AURA_INVISIBILITY = 18;
constexpr uint32_t AURA_PACIFY = 25;
constexpr uint32_t AURA_SCHOOL_IMMUNITY = 39;
constexpr uint32_t AURA_DAMAGE_IMMUNITY = 40;
constexpr uint32_t AURA_PACIFY_SILENCE = 60;
constexpr uint32_t AURA_FEIGN_DEATH = 66;
constexpr int32_t SCHOOL_MASK_PHYSICAL = 1;

// One aura the spell puts on its caster. An immunity to magic alone (Limbo, Reaper) leaves the tank on the boss; a
// stealth with no end is a stance (Skulk, Venomancer), taken out of combat.
inline bool AuraDropsBoss(uint32_t aura, int32_t misc, int32_t durationMs)
{
    switch (aura)
    {
        case AURA_CONFUSE: case AURA_STUN: case AURA_PACIFY: case AURA_PACIFY_SILENCE:
        case AURA_FEIGN_DEATH:
            return true;
        case AURA_SCHOOL_IMMUNITY: case AURA_DAMAGE_IMMUNITY:
            return (misc & SCHOOL_MASK_PHYSICAL) != 0;
        case AURA_STEALTH: case AURA_INVISIBILITY:
            return durationMs > 0;
        default:
            return false;
    }
}

// One effect of the spell. A sanctuary counts on "yourself or an ally" too: Isolate (Cultist, 800368) wipes the threat
// of whoever it lands on, and its rotation line casts it on the bot itself.
inline bool EffectDropsBoss(uint32_t effect, uint32_t aura, int32_t misc, uint32_t target, int32_t durationMs)
{
    if (effect == EFFECT_SANCTUARY)
        return target == TARGET_CASTER || target == TARGET_ALLY;
    return effect == EFFECT_APPLY_AURA && target == TARGET_CASTER && AuraDropsBoss(aura, misc, durationMs);
}

// A tank keeps such a spell for when no ally is left to be hit in its place. Between players there is no threat to
// hold.
inline bool HoldsBack(bool tank, bool inBattleground, bool livingAlly)
{
    return tank && !inBattleground && livingAlly;
}
}

#endif
