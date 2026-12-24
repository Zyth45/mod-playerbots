/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_ATALZULACTIONCONTEXT_H
#define PLAYERBOTS_ATALZULACTIONCONTEXT_H

#include "AtalzulActions.h"
#include "NamedObjectContext.h"

class CoaAtalzulActionContext : public NamedObjectContext<Action>
{
public:
    CoaAtalzulActionContext()
    {
        creators["atalzul hold altar"] = &CoaAtalzulActionContext::hold_altar;
        creators["atalzul stop channel"] = &CoaAtalzulActionContext::stop_channel;
        creators["atalzul break vessel"] = &CoaAtalzulActionContext::break_vessel;
    }
private:
    static Action* hold_altar(PlayerbotAI* botAI) { return new AtalzulHoldAltarAction(botAI); }
    static Action* stop_channel(PlayerbotAI* botAI) { return new AtalzulStopChannelAction(botAI); }
    static Action* break_vessel(PlayerbotAI* botAI) { return new AtalzulBreakVesselAction(botAI); }
};

#endif
