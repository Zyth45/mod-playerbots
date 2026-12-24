/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COABOSSMOVES_H
#define PLAYERBOTS_COABOSSMOVES_H

#include "Define.h"

#include <string>

class Player;
class PlayerbotAI;

// What the rules about bosses share when they move a bot.
namespace CoaBossMoves
{
// Whether the bot can walk to (x, y), without the wall that would stop it short nor a long way around. Sets z to the
// ground there.
bool WalksTo(Player* bot, float x, float y, float& z);

// The bot's place matters now: for half a second no charge, leap or blink takes it off (CoaCarriesBotAway).
void HoldPlace(PlayerbotAI* botAI);
bool HoldsPlace(PlayerbotAI* botAI);

// The line that proves in the server log that a bot answered a mechanic: a dead boss does not. At most one every
// 5 s for the same bot and gesture.
void Sign(Player* bot, std::string const& what);
}  // namespace CoaBossMoves

#endif
