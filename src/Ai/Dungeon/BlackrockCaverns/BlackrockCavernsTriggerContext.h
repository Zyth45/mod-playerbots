/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_BLACKROCKCAVERNSTRIGGERCONTEXT_H
#define PLAYERBOTS_BLACKROCKCAVERNSTRIGGERCONTEXT_H

#include "BlackrockCavernsTriggers.h"
#include "NamedObjectContext.h"

class CoaBlackrockCavernsTriggerContext : public NamedObjectContext<Trigger>
{
public:
    CoaBlackrockCavernsTriggerContext()
    {
        creators["blackrock caverns spot to reach"] = &CoaBlackrockCavernsTriggerContext::spot_to_reach;
        creators["blackrock caverns chains up"] = &CoaBlackrockCavernsTriggerContext::chains_up;
    }
private:
    static Trigger* spot_to_reach(PlayerbotAI* botAI) { return new BlackrockCavernsSpotToReachTrigger(botAI); }
    static Trigger* chains_up(PlayerbotAI* botAI) { return new BlackrockCavernsChainsUpTrigger(botAI); }
};

#endif
