/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_ATALZULTRIGGERCONTEXT_H
#define PLAYERBOTS_ATALZULTRIGGERCONTEXT_H

#include "AtalzulTriggers.h"
#include "NamedObjectContext.h"

class CoaAtalzulTriggerContext : public NamedObjectContext<Trigger>
{
public:
    CoaAtalzulTriggerContext()
    {
        creators["atalzul altar to hold"] = &CoaAtalzulTriggerContext::altar_to_hold;
        creators["atalzul channel to stop"] = &CoaAtalzulTriggerContext::channel_to_stop;
        creators["atalzul vessel open"] = &CoaAtalzulTriggerContext::vessel_open;
    }
private:
    static Trigger* altar_to_hold(PlayerbotAI* botAI) { return new AtalzulAltarToHoldTrigger(botAI); }
    static Trigger* channel_to_stop(PlayerbotAI* botAI) { return new AtalzulChannelToStopTrigger(botAI); }
    static Trigger* vessel_open(PlayerbotAI* botAI) { return new AtalzulVesselOpenTrigger(botAI); }
};

#endif
