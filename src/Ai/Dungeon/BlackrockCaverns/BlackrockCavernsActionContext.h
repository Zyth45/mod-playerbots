/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_BLACKROCKCAVERNSACTIONCONTEXT_H
#define PLAYERBOTS_BLACKROCKCAVERNSACTIONCONTEXT_H

#include "BlackrockCavernsActions.h"
#include "NamedObjectContext.h"

class CoaBlackrockCavernsActionContext : public NamedObjectContext<Action>
{
public:
    CoaBlackrockCavernsActionContext()
    {
        creators["blackrock caverns go to spot"] = &CoaBlackrockCavernsActionContext::go_to_spot;
        creators["blackrock caverns break chains"] = &CoaBlackrockCavernsActionContext::break_chains;
    }
private:
    static Action* go_to_spot(PlayerbotAI* botAI) { return new BlackrockCavernsGoToSpotAction(botAI); }
    static Action* break_chains(PlayerbotAI* botAI) { return new BlackrockCavernsBreakChainsAction(botAI); }
};

#endif
