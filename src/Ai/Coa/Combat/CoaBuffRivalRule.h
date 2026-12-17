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
        // As HIGHEST, but only effects of the same form are weighed (SameForm). Our own number: cores older than
        // the rule have no name for it in SpellMgr.h, and never return it.
        STACK_EXCLUSIVE_STRONGEST = 5,
    };

    // Whether casting a spell of the group takes a member of it off the target when another caster put it on.
    // EXCLUSIVE_HIGHEST does too (Aura::CanStackWith, SpellAuras.cpp: "existing aura is lower/equal"): the CoA
    // Rites, Honors and Bloodthorns (groups 2100001-2100008, 2112508) were left out, and two casters of one family
    // took each other's off for ever. EXCLUSIVE_STRONGEST, the class buff categories, does as well.
    inline bool DisplacesOtherCasters(uint8_t rule)
    {
        return rule == STACK_EXCLUSIVE || rule == STACK_EXCLUSIVE_HIGHEST || rule == STACK_EXCLUSIVE_STRONGEST;
    }

    // Whether a buff of the group the target wears keeps the bot from casting its own: always for EXCLUSIVE, the
    // newest would take it off; for EXCLUSIVE_HIGHEST and EXCLUSIVE_STRONGEST only when the worn one is at least as
    // strong, as the server keeps the strongest (group 1133: Battle Screech 355 against Song of Steel 95; Rite of
    // Power ranks 20 to 77).
    inline bool BlocksCast(uint8_t rule, bool wornAtLeastAsStrong)
    {
        return rule == STACK_EXCLUSIVE ||
               ((rule == STACK_EXCLUSIVE_HIGHEST || rule == STACK_EXCLUSIVE_STRONGEST) && wornAtLeastAsStrong);
    }

    // The server's measure for EXCLUSIVE_HIGHEST: the amounts of the same aura type, signs aside.
    inline bool AtLeastAsStrong(int32_t worn, int32_t mine)
    {
        return (worn < 0 ? -int64_t(worn) : int64_t(worn)) >= (mine < 0 ? -int64_t(mine) : int64_t(mine));
    }

    // The aura types whose misc value is a stat, a school mask, a power type or a creature type mask: under
    // EXCLUSIVE_STRONGEST the server weighs two of them only when it is the same one (Unit.cpp,
    // IsMiscValuePartOfAuraForm). By number, SpellAuraDefines.h.
    inline bool MiscValueIsPartOfForm(uint32_t auraType)
    {
        switch (auraType)
        {
            case 22:   // MOD_RESISTANCE
            case 24:   // PERIODIC_ENERGIZE
            case 29:   // MOD_STAT
            case 72:   // MOD_POWER_COST_SCHOOL_PCT
            case 79:   // MOD_DAMAGE_PERCENT_DONE
            case 85:   // MOD_POWER_REGEN
            case 102:  // MOD_MELEE_ATTACK_POWER_VERSUS
            case 137:  // MOD_TOTAL_STAT_PERCENTAGE
            case 143:  // MOD_RESISTANCE_EXCLUSIVE
            case 345:  // ASCENSION_MOD_SPELL_POWER_FLAT
                return true;
            default:
                return false;
        }
    }

    inline bool SameForm(uint32_t wornType, int32_t wornMisc, uint32_t myType, int32_t myMisc)
    {
        return wornType == myType && (!MiscValueIsPartOfForm(myType) || wornMisc == myMisc);
    }

    // What the effects of one form say, gathered over a worn buff and the one the bot would cast.
    struct Weighing
    {
        bool wornStronger = false;  // of one form at least: the server refuses the bot's buff
        bool mineStronger = false;  // of one form at least

        void Add(int32_t worn, int32_t mine)
        {
            wornStronger |= !AtLeastAsStrong(mine, worn);
            mineStronger |= !AtLeastAsStrong(worn, mine);
        }

        // The bot casts over it only to make it better. Equal, or with no form in common, the server lets the newest
        // take the other one's place, and two casters would take turns.
        bool WornAtLeastAsStrong() const { return wornStronger || !mineStronger; }
    };

    // A member seen wearing the bot's buff no longer wears it. Raised from the dead or dispelled: put it back now.
    // Replaced by a rival buff of another caster: wait as for any buff cast, or the two casters take turns
    // ("one buff is overwriting another and they just go back and forth on it", raid report, 30/11).
    inline bool PutBackNow(bool seenBefore, bool wornNow, bool rivalOfOtherCasterWorn)
    {
        return seenBefore && !wornNow && !rivalOfOtherCasterWorn;
    }
}

#endif
