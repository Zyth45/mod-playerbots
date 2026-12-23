/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "AtalzulMultipliers.h"
#include "AtalzulActions.h"
#include "AtalzulShared.h"
#include "Playerbots.h"

using namespace AtalzulShared;

// A bot on its way to its altar or channelling it does nothing else: following its master, casting or moving would
// break the channel, and the boss wakes only while all four altars are held.
float AtalzulAltarMultiplier::GetValue(Action* action)
{
    if (dynamic_cast<AtalzulHoldAltarAction*>(action) || dynamic_cast<AtalzulStopChannelAction*>(action))
        return 1.0f;
    if (bot->GetMapId() != ATALZUL_MAP_ID)
        return 1.0f;
    return Holding(bot) ? 0.0f : 1.0f;
}
