/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "AtalzulMultipliers.h"
#include "AtalzulActions.h"
#include "AtalzulShared.h"
#include "ChooseTargetActions.h"
#include "Playerbots.h"

using namespace AtalzulShared;

// A bot on its way to its altar or channelling it does nothing else: following its master, casting or moving would
// break the channel, and the boss wakes only while all four altars are held. Survival goes first: under 30% health the
// bot heals, drinks or defends itself, and goes back to its altar afterwards.
// In a Spectral Veil a damage dealer leaves the boss for the open vessel: "dps assist" and "dps aoe" took the boss back
// every other tick, so a melee next to him never reached the vessel (review, 23/12).
float AtalzulAltarMultiplier::GetValue(Action* action)
{
    if (dynamic_cast<AtalzulHoldAltarAction*>(action) || dynamic_cast<AtalzulStopChannelAction*>(action) ||
        dynamic_cast<AtalzulBreakVesselAction*>(action))
        return 1.0f;
    if (bot->GetMapId() != ATALZUL_MAP_ID)
        return 1.0f;
    if (dynamic_cast<DpsAssistAction*>(action) || dynamic_cast<DpsAoeAction*>(action))
        return !PlayerbotAI::IsTank(bot) && !PlayerbotAI::IsHeal(bot) && VesselToBreak(bot) ? 0.0f : 1.0f;
    if (bot->GetHealthPct() < 30.0f)
        return 1.0f;
    return Holding(bot) ? 0.0f : 1.0f;
}
