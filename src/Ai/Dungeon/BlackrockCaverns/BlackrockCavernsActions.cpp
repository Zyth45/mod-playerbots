/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "BlackrockCavernsActions.h"
#include "BlackrockCavernsShared.h"
#include "CoaBossMoves.h"
#include "Playerbots.h"

using namespace BlackrockCavernsShared;

bool BlackrockCavernsGoToSpotAction::Execute(Event /*event*/)
{
    Order const order = CurrentOrder(bot);
    if (!order.move)
        return false;
    // A cast would hold the step back.
    bot->CastStop();
    if (!MoveTo(bot->GetMapId(), order.spot.GetPositionX(), order.spot.GetPositionY(), order.spot.GetPositionZ(),
                false, false, false, true, MovementPriority::MOVEMENT_FORCED, true))
        return false;
    if (order.sign)
        CoaBossMoves::Sign(bot, order.sign);
    return true;
}

bool BlackrockCavernsBreakChainsAction::Execute(Event /*event*/)
{
    Order const order = CurrentOrder(bot);
    Unit* chains = botAI->GetUnit(order.attack);
    if (!chains || AI_VALUE(Unit*, "current target") == chains)
        return false;
    if (!Attack(chains))
        return false;
    if (order.sign)
        CoaBossMoves::Sign(bot, order.sign);
    return true;
}
