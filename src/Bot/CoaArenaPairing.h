/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_ARENA_PAIRING_H
#define COA_ARENA_PAIRING_H

#include "Define.h"
#include "ObjectGuid.h"

class ArenaTeam;
class Player;

// The rated matches between arena teams of bots: every five seconds the server picks two teams that may meet
// (CoaArenaPairs), makes their groups and queues both together. A team with a player in it is never touched, nor are
// the queues of players: one of their teams that waits there gets the next bot team that suits it.
namespace CoaArenaPairing
{
// AiPlayerbot.RandomBotArenaPairing. Off, the captains queue their teams themselves (BGJoinAction): Update only
// disbands the groups that have no match to go to, and Plays is false. Any thread.
bool Enabled();

// The matches bots keep going between them in each format; 0: none, only players are served. World thread.
void SetMatches(uint32 twos, uint32 threes, uint32 fives);

// World thread, on each tick.
void Update();

// Whether the bot may leave what it does for a match: nothing a player counts on, no fight, instance or Dungeon Finder.
// World thread.
bool Ready(Player* bot);

// The group made for the matches of a team (ArenaGroupFormationOperation), the only one disbanded after them. World
// thread.
void Formed(uint32 teamId, ObjectGuid group);

// The group of the team was not made, one of its bots was not free (world thread). A captain that queues its team itself
// does not ask again for three minutes: the places it takes meanwhile would stay empty (any thread).
void Refused(uint32 teamId);
bool JustRefused(uint32 teamId);

// Whether the bot is in a team that plays these matches: it is kept for them (no battleground of bots, no flight, and
// it stays in PvP gear), but while it is at an event or lent. Any thread.
bool Plays(Player* bot);

// The bracket the teams of bots queue in, which the players of their level share: the core files a team by its level,
// whatever AiPlayerbot.RandomBotAutoJoinArenaBracket says on a realm that ends before level 70.
uint32 Bracket();

// Whether a player is in the bot's group, offline or not. World thread.
bool InGroupOfPlayer(Player* bot);

// Whether the bot leads the group its arena team plays with: full, and of its members only.
bool LeadsTeamGroup(Player* bot, ArenaTeam* team);
bool LeadsTeamGroup(Player* bot);  // for any of its teams
}  // namespace CoaArenaPairing

#endif
