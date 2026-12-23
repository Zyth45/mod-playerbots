/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_LAVA_H
#define PLAYERBOTS_COA_LAVA_H

#include "CoaLavaRule.h"
#include "MovementActions.h"
#include "Trigger.h"

// Bots and lava, with AiPlayerbot.CoaAvoidLava.Enable (CoaLavaRule.h).
namespace CoaLava
{
    // Whether the liquid this unit stands in hurts it.
    bool Burns(Unit const* unit);
    // Whether it would hurt a unit of this size there.
    bool BurnsAt(Unit const* unit, float x, float y, float z);
}

class CoaLavaTrigger : public Trigger
{
public:
    CoaLavaTrigger(PlayerbotAI* botAI) : Trigger(botAI, "coa in lava") {}
    bool IsActive() override;
};

class CoaLeaveLavaAction : public MovementAction
{
public:
    CoaLeaveLavaAction(PlayerbotAI* botAI) : MovementAction(botAI, "coa leave lava") {}
    bool isUseful() override;
    bool Execute(Event event) override;

private:
    CoaLavaRule::Spot bank;       // where the last way out led
    uint32 leftAtMs = 0;          // when it was taken
    uint32 noBankAtMs = 0;        // when none was found
};

#endif
