/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// A world bot lent to another module (Dungeon Clear's Dungeon Finder fill): the one public header for it.
//
// The borrower takes an online random bot as it is: it never changes its level, talents, gear, guild or position.
// While lent, the bot is left alone by the random bot manager (no randomize, refresh, logout or teleport of
// ProcessBot), by the recruiting of "lfg" and the addon, by the level brackets and the city duels, and by the
// CoA World activities (their pickers skip a held bot). Given back, it takes up its life again. A loan never given
// back ends by itself (CoaBotLoanRules: 2 hours by default, 6 at most).
//
// IsWorldBotAvailable: world thread only (it reads the CoA World registries). The loan calls: any thread.
// Lend a bot only after IsWorldBotAvailable said yes: giving it back lifts its hold.

#ifndef PLAYERBOTS_COABOTLOAN_H
#define PLAYERBOTS_COABOTLOAN_H

#include "ObjectGuid.h"

#include <cstdint>
#include <string>

class Player;

namespace CoaBotLoan
{
// The bot may be lent now: an online random bot, alive, out of combat, without a master, out of any group, queue,
// instance, battleground or flight, and taken by nothing else (a CoA World event, gathering or simulated run, an
// "lfg" offer, a test bench hold, a city duel, a mission, another loan). False with the reason in *why (if given).
bool IsWorldBotAvailable(Player* bot, std::string* why = nullptr);

// Lends the bot to owner (a name for the logs and the "why" above) for at most maxSeconds (0: the default).
// Lending a bot already lent to the same owner renews it. False if the bot is lent to another owner.
bool LendWorldBot(ObjectGuid guid, std::string const& owner, uint32_t maxSeconds = 0);

// Gives the bot back; nothing if it is not lent.
void ReturnWorldBot(ObjectGuid guid);

// Lent now, and to whom (owner may be null).
bool IsWorldBotLent(ObjectGuid guid, std::string* owner = nullptr);

// The bot belongs to an arena team that plays or fills up. IsWorldBotAvailable does not refuse it: a real player comes
// before the arenas of bots, but lend it last, when the group cannot be full without it (its team waits meanwhile).
// Any thread, no database query.
bool IsKeptForArena(Player* bot);

// A self-found realm (AiPlayerbot.CoaSelfFound): bots wear only what they find and are never rebuilt at another
// level. For one bot, PlayerbotFactory::IsSelfFoundBot and SelfFoundAt(level) say more.
bool IsSelfFoundRealm();
}  // namespace CoaBotLoan

#endif
