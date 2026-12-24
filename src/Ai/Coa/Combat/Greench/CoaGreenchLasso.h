/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_GREENCH_LASSO_H
#define PLAYERBOTS_COA_GREENCH_LASSO_H

#include "MovementActions.h"
#include "Strategy.h"
#include "Trigger.h"

// Free the Greench's reindeer (CoaGreenchRule.h). Both engines: between two waves nobody fights.
class CoaGreenchTrigger : public Trigger
{
public:
    CoaGreenchTrigger(PlayerbotAI* botAI) : Trigger(botAI, "coa combat greench", 500) {}
    bool IsActive() override;
};

class CoaGreenchAction : public MovementAction
{
public:
    CoaGreenchAction(PlayerbotAI* botAI) : MovementAction(botAI, "coa combat greench") {}
    bool Execute(Event event) override;

private:
    bool Fetch();
    bool Throw(Unit* reindeer);
};

class CoaGreenchStrategy : public Strategy
{
public:
    CoaGreenchStrategy(PlayerbotAI* botAI) : Strategy(botAI) {}
    std::string const getName() override { return "coa combat greench"; }
    void InitTriggers(std::vector<TriggerNode*>& triggers) override;
};

#endif
