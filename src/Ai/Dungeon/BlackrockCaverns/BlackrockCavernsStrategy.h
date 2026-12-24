/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_BLACKROCKCAVERNSSTRATEGY_H
#define PLAYERBOTS_BLACKROCKCAVERNSSTRATEGY_H

#include "Strategy.h"
#include <string>
#include <vector>

// Blackrock Caverns (CoA dungeon, map 645).
class CoaBlackrockCavernsStrategy : public Strategy
{
public:
    CoaBlackrockCavernsStrategy(PlayerbotAI* botAI) : Strategy(botAI) {}

    std::string const getName() override { return "coa-blackrock-caverns"; }

    void InitTriggers(std::vector<TriggerNode*>& triggers) override;
    void InitMultipliers(std::vector<Multiplier*>& multipliers) override;
};

#endif
