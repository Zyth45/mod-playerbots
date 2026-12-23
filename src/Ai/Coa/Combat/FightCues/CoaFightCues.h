/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_FIGHT_CUES_H
#define PLAYERBOTS_COA_FIGHT_CUES_H

#include "MovementActions.h"
#include "Multiplier.h"
#include "Strategy.h"
#include "Trigger.h"

// Move as an aura asks (CoaFightCuesRule.h): the marked player walks off, the group gathers on a shared hit, everyone
// leaves a boss that hits all around it. Combat engine, every bot, dungeons and raids, unless
// AiPlayerbot.CoaCombat.FightCues.Enable is 0.
class CoaFightCuesTrigger : public Trigger
{
public:
    CoaFightCuesTrigger(PlayerbotAI* botAI) : Trigger(botAI, "coa combat fight cues") {}
    bool IsActive() override;
};

class CoaFightCuesAction : public MovementAction
{
public:
    CoaFightCuesAction(PlayerbotAI* botAI) : MovementAction(botAI, "coa combat fight cues") {}
    bool Execute(Event event) override;

private:
    // Nothing found: no new search before this time, each one costs a few paths.
    uint32 nextSearchMs = 0;
};

// Nothing walks the bot back while it must stay apart, together, or out of the boss' reach.
class CoaFightCuesMultiplier : public Multiplier
{
public:
    CoaFightCuesMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "coa combat fight cues") {}
    float GetValue(Action* action) override;
};

class CoaFightCuesStrategy : public Strategy
{
public:
    CoaFightCuesStrategy(PlayerbotAI* botAI) : Strategy(botAI) {}
    std::string const getName() override { return "coa combat fight cues"; }
    void InitTriggers(std::vector<TriggerNode*>& triggers) override;
    void InitMultipliers(std::vector<Multiplier*>& multipliers) override;
};

#endif
