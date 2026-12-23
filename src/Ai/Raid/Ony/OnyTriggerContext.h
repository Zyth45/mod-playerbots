/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_ONYTRIGGERCONTEXT_H
#define PLAYERBOTS_ONYTRIGGERCONTEXT_H

#include "NamedObjectContext.h"
#include "OnyBasalthane.h"
#include "OnyTriggers.h"

class RaidOnyxiaTriggerContext : public NamedObjectContext<Trigger>
{
public:
    RaidOnyxiaTriggerContext()
    {
        creators["ony near tail"] = &RaidOnyxiaTriggerContext::near_tail;
        creators["ony deep breath warning"] = &RaidOnyxiaTriggerContext::deep_breath;
        creators["ony fireball splash incoming"] = &RaidOnyxiaTriggerContext::fireball_splash;
        creators["ony whelps spawn"] = &RaidOnyxiaTriggerContext::whelps_spawn;
        creators["ony avoid eggs"] = &RaidOnyxiaTriggerContext::avoid_eggs;
        creators["ony phase three threat hold"] = &RaidOnyxiaTriggerContext::phase_three_threat_hold;
        creators["basalthane molten blood"] = &RaidOnyxiaTriggerContext::basalthane_ooze;
        creators["basalthane pillar"] = &RaidOnyxiaTriggerContext::basalthane_pillar;
        creators["basalthane tank swap"] = &RaidOnyxiaTriggerContext::basalthane_tank_swap;
    }

private:
    static Trigger* near_tail(PlayerbotAI* ai) { return new OnyxiaNearTailTrigger(ai); }
    static Trigger* deep_breath(PlayerbotAI* ai) { return new OnyxiaDeepBreathTrigger(ai); }
    static Trigger* fireball_splash(PlayerbotAI* ai) { return new RaidOnyxiaFireballSplashTrigger(ai); }
    static Trigger* whelps_spawn(PlayerbotAI* ai) { return new RaidOnyxiaWhelpsSpawnTrigger(ai); }
    static Trigger* avoid_eggs(PlayerbotAI* ai) { return new OnyxiaAvoidEggsTrigger(ai); }
    static Trigger* phase_three_threat_hold(PlayerbotAI* ai) { return new OnyxiaPhaseThreeThreatHoldTrigger(ai); }
    static Trigger* basalthane_ooze(PlayerbotAI* ai) { return new BasalthaneOozeTrigger(ai); }
    static Trigger* basalthane_pillar(PlayerbotAI* ai) { return new BasalthanePillarTrigger(ai); }
    static Trigger* basalthane_tank_swap(PlayerbotAI* ai) { return new BasalthaneTankSwapTrigger(ai); }
};

#endif
