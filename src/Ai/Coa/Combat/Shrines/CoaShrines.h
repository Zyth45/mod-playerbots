/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */
#ifndef PLAYERBOTS_COA_SHRINES_H
#define PLAYERBOTS_COA_SHRINES_H

#include "MovementActions.h"
#include "Strategy.h"
#include "Trigger.h"

// The bots go through a world boss' shrine after the player they follow, in and out (CoaShrinesRule.h). Out of combat;
// nothing unless AiPlayerbot.CoaCombat.WorldBossShrines.Enable is 1.
class CoaShrinesTrigger : public Trigger
{
public:
    CoaShrinesTrigger(PlayerbotAI* botAI) : Trigger(botAI, "coa combat shrines", 1000) {}
    bool IsActive() override;
};

class CoaShrinesAction : public MovementAction
{
public:
    CoaShrinesAction(PlayerbotAI* botAI) : MovementAction(botAI, "coa combat shrines") {}
    bool Execute(Event event) override;

private:
    uint32 nextTouchMs = 0;  // refused (Heroic, a lock): not again at once
};

class CoaShrinesStrategy : public Strategy
{
public:
    CoaShrinesStrategy(PlayerbotAI* botAI) : Strategy(botAI) {}
    std::string const getName() override { return "coa combat shrines"; }
    void InitTriggers(std::vector<TriggerNode*>& triggers) override;
};

#endif
