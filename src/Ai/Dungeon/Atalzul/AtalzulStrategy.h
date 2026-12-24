/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_ATALZULSTRATEGY_H
#define PLAYERBOTS_ATALZULSTRATEGY_H

#include "Strategy.h"
#include <string>
#include <vector>

// Atal'zul, the Soulreaver (CoA world boss, map 890).
class CoaAtalzulStrategy : public Strategy
{
public:
    CoaAtalzulStrategy(PlayerbotAI* botAI) : Strategy(botAI) {}

    std::string const getName() override { return "coa-atalzul"; }

    void InitTriggers(std::vector<TriggerNode*>& triggers) override;
    void InitMultipliers(std::vector<Multiplier*>& multipliers) override;
};

#endif
