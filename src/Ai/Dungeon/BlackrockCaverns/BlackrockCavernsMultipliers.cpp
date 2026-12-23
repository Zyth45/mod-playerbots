/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "BlackrockCavernsMultipliers.h"
#include "BlackrockCavernsActions.h"
#include "BlackrockCavernsShared.h"
#include "ChooseTargetActions.h"
#include "CoaBossMoves.h"
#include "GenericSpellActions.h"
#include "Playerbots.h"

using namespace BlackrockCavernsShared;

constexpr uint32 NPC_SHADOW_OF_OBSIDIUS = 40817;

// While a bot has a spot, reaching its target, following or regrouping would walk it straight back: only the move of
// the order goes through, or the step out of what burns under it, and it keeps fighting from there. While it has a
// creature to break, nothing picks another target.
float BlackrockCavernsOrderMultiplier::GetValue(Action* action)
{
    if (bot->GetMapId() != BLACKROCK_CAVERNS_MAP_ID)
        return 1.0f;
    // An area attack that touches a Shadow of Obsidius brings it onto its caster.
    if (sPlayerbotAIConfig.coaCombatKillOrderEnable && action && action->getThreatType() == Action::ActionThreatType::Aoe &&
        !PlayerbotAI::IsTank(bot))
    {
        Unit* target = AI_VALUE(Unit*, "current target");
        if (target && target->FindNearestCreature(NPC_SHADOW_OF_OBSIDIUS, 15.0f))
            return 0.0f;
    }
    bool const picksTarget = dynamic_cast<DpsAssistAction*>(action) || dynamic_cast<DpsAoeAction*>(action) ||
                             dynamic_cast<TankAssistAction*>(action);
    bool const moves = dynamic_cast<MovementAction*>(action) && !dynamic_cast<AttackAction*>(action) &&
                       !dynamic_cast<BlackrockCavernsGoToSpotAction*>(action) && action->getName() != "avoid aoe";
    Order const order = CurrentOrder(bot);
    if (order.hold)
        CoaBossMoves::HoldPlace(botAI);
    if (order.noCast && !PlayerbotAI::IsTank(bot) && !PlayerbotAI::IsMelee(bot) &&
        (dynamic_cast<CastSpellAction*>(action) || action->getName() == "coa attack" ||
         action->getName() == "coa aoe" || action->getName() == "coa heal" || action->getName() == "coa group heal"))
        return 0.0f;
    if (!picksTarget && !moves)
        return 1.0f;
    if (picksTarget)
        return order.attack.IsEmpty() ? 1.0f : 0.0f;
    return order.hold ? 0.0f : 1.0f;
}
