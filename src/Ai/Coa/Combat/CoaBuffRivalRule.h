/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COABUFFRIVALRULE_H
#define _PLAYERBOT_COABUFFRIVALRULE_H

#include <cstdint>

// When a bot's buff is taken off its target by another caster's buff, and when the bot may put its own back.
// Pure, so tests/coa_buff_rival.cpp reads it as is; CoaAiObjectContext.cpp feeds it the auras.
namespace CoaBuffRivalRule
{
    // spell_group_stack_rules.stack_rule, as SpellMgr.h numbers them.
    enum StackRule : uint8_t
    {
        STACK_DEFAULT = 0,
        STACK_EXCLUSIVE = 1,                   // the newest stays, whoever cast either
        STACK_EXCLUSIVE_FROM_SAME_CASTER = 2,  // one per caster
        STACK_EXCLUSIVE_SAME_EFFECT = 3,       // both stay, only the strongest effect counts
        STACK_EXCLUSIVE_HIGHEST = 4,           // the newest replaces a weaker or equal one, whoever cast either
    };

    // Whether casting a spell of the group takes a member of it off the target when another caster put it on.
    // EXCLUSIVE_HIGHEST does too (Aura::CanStackWith, SpellAuras.cpp: "existing aura is lower/equal"): the CoA
    // Rites, Honors and Bloodthorns (groups 2100001-2100008, 2112508) were left out, and two casters of one family
    // took each other's off for ever.
    inline bool DisplacesOtherCasters(uint8_t rule)
    {
        return rule == STACK_EXCLUSIVE || rule == STACK_EXCLUSIVE_HIGHEST;
    }

    // A member seen wearing the bot's buff no longer wears it. Raised from the dead or dispelled: put it back now.
    // Replaced by a rival buff of another caster: wait as for any buff cast, or the two casters take turns
    // ("one buff is overwriting another and they just go back and forth on it", raid report, 30/11).
    inline bool PutBackNow(bool seenBefore, bool wornNow, bool rivalOfOtherCasterWorn)
    {
        return seenBefore && !wornNow && !rivalOfOtherCasterWorn;
    }
}

#endif
