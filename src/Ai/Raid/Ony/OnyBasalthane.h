/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_ONYBASALTHANE_H
#define PLAYERBOTS_ONYBASALTHANE_H

#include "AttackAction.h"
#include "MovementActions.h"
#include "Multiplier.h"
#include "Trigger.h"

// Basalthane, in Onyxia's Lair (rules: CoaBasalthaneRules.h).
class BasalthaneOozeTrigger : public Trigger
{
public:
    BasalthaneOozeTrigger(PlayerbotAI* botAI) : Trigger(botAI, "basalthane molten blood") {}
    bool IsActive() override;
};

class BasalthanePillarTrigger : public Trigger
{
public:
    BasalthanePillarTrigger(PlayerbotAI* botAI) : Trigger(botAI, "basalthane pillar") {}
    bool IsActive() override;
};

class BasalthaneTankSwapTrigger : public Trigger
{
public:
    BasalthaneTankSwapTrigger(PlayerbotAI* botAI) : Trigger(botAI, "basalthane tank swap") {}
    bool IsActive() override;

private:
    uint32 askedMs = 0;  // asked to take him over: signed once he has turned on the bot
};

class BasalthaneKillOozeAction : public AttackAction
{
public:
    BasalthaneKillOozeAction(PlayerbotAI* botAI) : AttackAction(botAI, "basalthane kill molten blood") {}
    bool Execute(Event event) override;
};

class BasalthaneToPillarAction : public MovementAction
{
public:
    BasalthaneToPillarAction(PlayerbotAI* botAI) : MovementAction(botAI, "basalthane to pillar") {}
    bool Execute(Event event) override;
};

class BasalthaneMultiplier : public Multiplier
{
public:
    BasalthaneMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "basalthane") {}
    float GetValue(Action* action) override;
};

#endif
