/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COAPETREVIVE_H
#define _PLAYERBOT_COAPETREVIVE_H

#include <cstdint>

class Player;
class PlayerbotAI;

// A bot (random bot or alt) whose pet is dead casts the spell it knows that raises it (RESURRECT_PET: Call From
// The Shadows of a Houndmaster), out of a fight or in one while nothing hits it (CoaPetReviveRules.h).
namespace CoaPetRevive
{
void Tick(Player* bot, PlayerbotAI* botAI, uint32_t diff);
void Forget(uint32_t guidLow);  // the bot logs out: its tries go
}

#endif
