/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "AtalzulTriggers.h"
#include "AtalzulShared.h"
#include "Playerbots.h"

using namespace AtalzulShared;

bool AtalzulAltarToHoldTrigger::IsActive()
{
    return Holding(bot) && !ChannelToStop(bot);
}

bool AtalzulChannelToStopTrigger::IsActive()
{
    return ChannelToStop(bot);
}

// The damage dealers break the vessel; the tank keeps Atal'zul and the healers keep everyone up in the veil.
bool AtalzulVesselOpenTrigger::IsActive()
{
    if (PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot))
        return false;
    return VesselToBreak(bot) != nullptr;
}
