/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_ONYACTIONCONTEXT_H
#define PLAYERBOTS_ONYACTIONCONTEXT_H

#include "Action.h"
#include "NamedObjectContext.h"
#include "OnyActions.h"
#include "OnyBasalthane.h"
#include "RaidBossScripts.h"

class RaidOnyxiaActionContext : public NamedObjectContext<Action>
{
public:
    RaidOnyxiaActionContext()
    {
        creators["ony move to side"] = &RaidOnyxiaActionContext::move_to_side;
        creators["ony spread out"] = &RaidOnyxiaActionContext::spread_out;
        creators["ony move to safe zone"] = &RaidOnyxiaActionContext::move_to_safe_zone;
        creators["ony kill whelps"] = &RaidOnyxiaActionContext::kill_whelps;
        creators["ony avoid eggs move"] = &RaidOnyxiaActionContext::avoid_eggs;
        creators["ony stop attack"] = &RaidOnyxiaActionContext::stop_attack;
        creators["basalthane kill molten blood"] = &RaidOnyxiaActionContext::basalthane_kill_ooze;
        creators["basalthane to pillar"] = &RaidOnyxiaActionContext::basalthane_to_pillar;
        creators["basalthane tank swap"] = &RaidOnyxiaActionContext::basalthane_tank_swap;
    }

private:
    static Action* move_to_side(PlayerbotAI* ai) { return new RaidOnyxiaMoveToSideAction(ai); }
    static Action* spread_out(PlayerbotAI* ai) { return new RaidOnyxiaSpreadOutAction(ai); }
    static Action* move_to_safe_zone(PlayerbotAI* ai) { return new RaidOnyxiaMoveToSafeZoneAction(ai); }
    static Action* kill_whelps(PlayerbotAI* ai) { return new RaidOnyxiaKillWhelpsAction(ai); }
    static Action* avoid_eggs(PlayerbotAI* ai) { return new OnyxiaAvoidEggsAction(ai); }
    static Action* stop_attack(PlayerbotAI* ai) { return new OnyxiaStopAttackAction(ai); }
    static Action* basalthane_kill_ooze(PlayerbotAI* ai) { return new BasalthaneKillOozeAction(ai); }
    static Action* basalthane_to_pillar(PlayerbotAI* ai) { return new BasalthaneToPillarAction(ai); }
    static Action* basalthane_tank_swap(PlayerbotAI* ai)
    {
        return new RaidBackupTauntAction(ai, "basalthane tank swap", "basalthane");
    }
};

#endif
