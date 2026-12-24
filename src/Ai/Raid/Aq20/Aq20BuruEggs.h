/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_AQ20BURUEGGS_H
#define PLAYERBOTS_AQ20BURUEGGS_H

#include "AttackAction.h"
#include "MovementActions.h"
#include "Multiplier.h"
#include "Trigger.h"

// Buru the Gorger's eggs (rules: CoaBuruEggRules.h).
class Aq20BuruLeadTrigger : public Trigger
{
public:
    Aq20BuruLeadTrigger(PlayerbotAI* botAI) : Trigger(botAI, "aq20 buru lead to egg") {}
    bool IsActive() override;
};

class Aq20BuruBurstTrigger : public Trigger
{
public:
    Aq20BuruBurstTrigger(PlayerbotAI* botAI) : Trigger(botAI, "aq20 buru burst egg") {}
    bool IsActive() override;
};

class Aq20BuruLeadAction : public MovementAction
{
public:
    Aq20BuruLeadAction(PlayerbotAI* botAI) : MovementAction(botAI, "aq20 buru lead to egg") {}
    bool Execute(Event event) override;
};

class Aq20BuruBurstAction : public AttackAction
{
public:
    Aq20BuruBurstAction(PlayerbotAI* botAI) : AttackAction(botAI, "aq20 buru burst egg") {}
    bool Execute(Event event) override;
};

class Aq20BuruEggMultiplier : public Multiplier
{
public:
    Aq20BuruEggMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "aq20 buru eggs") {}
    float GetValue(Action* action) override;
};

#endif
