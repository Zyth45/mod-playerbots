/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "AtalzulActions.h"
#include "AtalzulShared.h"
#include "GameObject.h"
#include "Playerbots.h"

using namespace AtalzulShared;

namespace
{
constexpr float AT_ALTAR = 4.0f; // within reach of a click (5 yards), with room for a path that stops short
}

// A bot given an altar walks to it, stands still and clicks it; then it channels, unmoving, until Atal'zul wakes.
bool AtalzulHoldAltarAction::Execute(Event /*event*/)
{
    if (Channels(bot))
        return true;

    GameObject* altar = AltarFor(bot);
    if (!altar)
        return false;

    if (!bot->IsWithinDist(altar, AT_ALTAR))
        return MoveTo(bot->GetMapId(), altar->GetPositionX(), altar->GetPositionY(), altar->GetPositionZ(), false,
                      false, false, true, MovementPriority::MOVEMENT_FORCED, true);

    if (bot->isMoving())
    {
        bot->StopMoving();
        return true;
    }
    if (bot->IsMounted())
    {
        bot->Dismount();
        bot->RemoveAurasByType(SPELL_AURA_MOUNTED);
    }
    bot->CastStop();
    bot->SetFacingToObject(altar);
    // The altar's script (go_atalzul_vessel_coa) starts the channel on its vessel, as for a player's click.
    altar->Use(bot);
    return true;
}

bool AtalzulStopChannelAction::Execute(Event /*event*/)
{
    if (!Channels(bot))
        return false;
    bot->InterruptSpell(CURRENT_CHANNELED_SPELL);
    return true;
}

// During a Spectral Veil every damage dealer hits the same open vessel: one broken ends the veil.
bool AtalzulBreakVesselAction::Execute(Event /*event*/)
{
    Creature* vessel = VesselToBreak(bot);
    if (!vessel || AI_VALUE(Unit*, "current target") == vessel)
        return false;
    return Attack(vessel);
}
