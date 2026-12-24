/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_BLACKROCKCAVERNSTRIGGERS_H
#define PLAYERBOTS_BLACKROCKCAVERNSTRIGGERS_H

#include "Trigger.h"

class BlackrockCavernsSpotToReachTrigger : public Trigger
{
public:
    BlackrockCavernsSpotToReachTrigger(PlayerbotAI* botAI) : Trigger(botAI, "blackrock caverns spot to reach") {}
    bool IsActive() override;
};

class BlackrockCavernsChainsUpTrigger : public Trigger
{
public:
    BlackrockCavernsChainsUpTrigger(PlayerbotAI* botAI) : Trigger(botAI, "blackrock caverns chains up") {}
    bool IsActive() override;
};

#endif
