/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "AtalzulStrategy.h"
#include "AtalzulMultipliers.h"

void CoaAtalzulStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    // A real player channels an Altar of the Soul Vessel: three bots of the group take the free ones and hold them
    // until Atal'zul and Zul'rogg wake.
    triggers.push_back(new TriggerNode("atalzul channel to stop", {
        NextAction("atalzul stop channel", ACTION_EMERGENCY + 7) }));
    triggers.push_back(new TriggerNode("atalzul altar to hold", {
        NextAction("atalzul hold altar", ACTION_EMERGENCY + 6) }));

    // Spectral Veil (80/60/40/20%): the four vessels open; one broken ends the veil.
    triggers.push_back(new TriggerNode("atalzul vessel open", {
        NextAction("atalzul break vessel", ACTION_RAID + 5) }));
}

void CoaAtalzulStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new AtalzulAltarMultiplier(botAI));
}
