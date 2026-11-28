/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COALIVEMIND_H
#define _PLAYERBOT_COALIVEMIND_H

#include "Common.h"

#include <string>
#include <vector>

class Player;

// IA MIND+ L2 (3.4), the game side kept by CoA Live (rules: CoaLiveMindRules.h): the bot that stays by the player it
// talks with, and the moments the code notes for CoaMind's memory. CoaMind (IA MIND) is only reached through
// CoaLive.h's interface.
namespace CoaLiveMind
{
// World thread (CoaLive::MindSay): the bot stays by `player` until AiPlayerbot.CoaMind.HoldSeconds after this line.
void StartHold(Player* bot, Player* player);
// The bot's AI update (its map's thread): true while it stays by its player (it stops, faces them, and its AI waits).
bool HoldTick(Player* bot);
// Any thread: a moment lived together, given to CoaMind at CoA Live's next world update.
void QueueEvent(uint32 botGuid, uint32 playerGuid, std::string const& key, std::string const& detail);
struct Event
{
    uint32 bot = 0, player = 0;
    std::string key, detail;
};
std::vector<Event> TakeEvents();
}  // namespace CoaLiveMind

void AddSC_coa_live_mind();

#endif
