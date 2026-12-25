/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaDispelHold.h"
#include "CoaDispelHoldRules.h"
#include "Group.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "SpellAuras.h"

namespace
{
    bool MemberNear(Player* carrier, float yards)
    {
        Group* group = carrier->GetGroup();
        if (!group)
            return false;

        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (member && member != carrier && member->IsAlive() && member->IsInMap(carrier) &&
                member->GetDistance2d(carrier) < yards)
                return true;
        }

        return false;
    }

    int32 CarriedMs(Unit* carrier, uint32 spellId)
    {
        Aura const* aura = carrier->GetAura(spellId);
        return aura ? aura->GetMaxDuration() - aura->GetDuration() : 0;
    }
}

bool CoaDispelHold::Keeps(Unit* carrier, uint32 spellId)
{
    using namespace CoaDispelHoldRules;

    Row const* row = Find(spellId);
    if (!row)
        return false;

    if (row->raid == Raid::ZulGurub ? !sPlayerbotAIConfig.coaCombatZulGurubEnable
                                    : !sPlayerbotAIConfig.coaCombatBlackwingLairEnable)
        return false;

    Player* player = carrier->ToPlayer();
    bool const crowded = row->hold == Hold::WhileCrowded && player &&
                         WaitsForRoom(MemberNear(player, CROWD_YARDS), CarriedMs(carrier, spellId));
    return CoaDispelHoldRules::Keeps(row->hold, crowded,
                                     row->hold == Hold::OnTank && player && PlayerbotAI::IsTank(player),
                                     row->hold == Hold::WhileBlessed && carrier->HasAura(row->blessing));
}
