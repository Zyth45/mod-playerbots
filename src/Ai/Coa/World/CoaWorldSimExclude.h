/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAWORLDSIMEXCLUDE_H
#define PLAYERBOTS_COAWORLDSIMEXCLUDE_H

class Player;

namespace CoaWorld
{
// 3.6.1: the guilds and bots kept out of simulated raids (RaidSim) and dungeon runs (DungeonSim), from
// AiPlayerbot.CoaWorld.SimExcludeGuilds and SimExcludeBots. Read at start-up and on a config reload; one log line
// says how many names of each list match a guild or a character, and which do not (a typo shows there).
void LoadSimExclude();

// True: this bot is in a listed guild, or is a listed character. Names are matched when the bots are chosen, so a
// guild founded or renamed after start-up counts. A bot kept out can still raid and run dungeons with a player.
bool SimExcluded(Player* bot);

// AiPlayerbot.CoaWorld.SimGuildGroups (read with the lists): the simulated runs and raids are built around the bots
// of one guild when enough of them are free, others filling the rest (CoaWorldSimGuildRules).
bool SimGuildGroups();
}  // namespace CoaWorld

#endif
