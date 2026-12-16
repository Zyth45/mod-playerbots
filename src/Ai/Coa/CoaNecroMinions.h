/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COANECROMINIONS_H
#define _PLAYERBOT_COANECROMINIONS_H

#include <cstdint>

class Player;
class PlayerbotAI;

// A Necromancer bot (random bot or alt) raises its Skeletal Warriors out of a fight (CoaNecroMinionsRules.h).
namespace CoaNecroMinions
{
void Tick(Player* bot, PlayerbotAI* botAI, uint32_t diff);
// Whether a raise of its rotation finds its Life Force free: no minion is dismissed for it. True for any other spell.
bool RaiseFits(Player* bot, uint32_t firstRankSpell);
void Forget(uint32_t guidLow);  // the bot logs out: its tries go
}

#endif
