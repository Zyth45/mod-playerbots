/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "BlackrockCavernsTriggers.h"
#include "BlackrockCavernsShared.h"
#include "Playerbots.h"

using namespace BlackrockCavernsShared;

bool BlackrockCavernsSpotToReachTrigger::IsActive()
{
    return CurrentOrder(bot).move;
}

bool BlackrockCavernsChainsUpTrigger::IsActive()
{
    return !CurrentOrder(bot).attack.IsEmpty();
}
