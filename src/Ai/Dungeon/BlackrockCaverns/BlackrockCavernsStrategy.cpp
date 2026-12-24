/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "BlackrockCavernsStrategy.h"
#include "BlackrockCavernsMultipliers.h"

void CoaBlackrockCavernsStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    // Rom'ogg: out of the Skullcracker once the chains are broken. Karsh: his tank drags him through the lava fountain.
    // Corla: in and out of the nether beams.
    triggers.push_back(new TriggerNode("blackrock caverns spot to reach", {
        NextAction("blackrock caverns go to spot", ACTION_EMERGENCY + 6) }));

    // Rom'ogg: the Chains of Woe hold everyone until they are broken.
    triggers.push_back(new TriggerNode("blackrock caverns chains up", {
        NextAction("blackrock caverns break chains", ACTION_EMERGENCY + 5) }));
}

void CoaBlackrockCavernsStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new BlackrockCavernsOrderMultiplier(botAI));
}
