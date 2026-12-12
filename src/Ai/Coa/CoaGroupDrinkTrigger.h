/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COA_GROUP_DRINK_TRIGGER_H
#define _PLAYERBOT_COA_GROUP_DRINK_TRIGGER_H

#include "CoaGroupDrinkRules.h"
#include "Group.h"
#include "Playerbots.h"
#include "SpellAuraEffects.h"
#include "Trigger.h"

// "group drinks": a healer in a dungeon tops up its mana while a group member nearby drinks or eats
// (AiPlayerbot.CoaLive.HealerDrinksWithGroup). Healers are the bot's role, CoA classes included (PlayerbotAI::IsHeal).
class CoaGroupDrinksTrigger : public Trigger
{
public:
    CoaGroupDrinksTrigger(PlayerbotAI* botAI) : Trigger(botAI, "group drinks", 2) {}

    bool IsActive() override
    {
        Map* map = bot->GetMap();
        bool const inDungeon = map && map->IsDungeon();
        if (!sPlayerbotAIConfig.coaLiveHealerDrinksWithGroup || !inDungeon || bot->IsInCombat() ||
            !PlayerbotAI::IsHeal(bot) || !bot->GetGroup())
            return false;
        uint8 const mana = AI_VALUE2(uint8, "mana", "self target");
        return CoaGroupDrink::Wants(true, inDungeon, true, false, IsDrinking(bot), mana, MemberDrinks());
    }

private:
    // Seated with a food or drink aura (both end on standing up).
    static bool IsDrinking(Unit* unit)
    {
        for (AuraType type : {SPELL_AURA_MOD_POWER_REGEN, SPELL_AURA_MOD_REGEN})
            for (AuraEffect const* eff : unit->GetAuraEffectsByType(type))
                if (eff->GetSpellInfo()->AuraInterruptFlags & AURA_INTERRUPT_FLAG_NOT_SEATED)
                    return true;
        return false;
    }

    bool MemberDrinks() const
    {
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (member && member != bot && member->IsInMap(bot) && bot->GetDistance(member) < 40.0f &&
                IsDrinking(member))
                return true;
        }
        return false;
    }
};

#endif
