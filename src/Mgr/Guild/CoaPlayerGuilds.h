/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COAPLAYERGUILDS_H
#define _PLAYERBOT_COAPLAYERGUILDS_H

#include "Define.h"

// The guilds with at least one character of a real player, online or not, leader or not. PlayerbotGuildMgr::IsRealGuild
// only knows the guilds led by a player, and learns of a new one up to an hour late.
namespace CoaPlayerGuilds
{
// Read from the database once the bot accounts are known, which PlayerbotAIConfig does right after them: before that,
// every character would pass for a player's, until the next reading.
void Init();
// Any thread. Before Init nobody knows: true, a bot is then left alone.
bool Has(uint32 guildId);
// Any thread. Whether Init has read them.
bool Known();
// Any thread. Whether a real player of that guild is online, up to 5 s late; one whose character the AI plays counts.
bool PlayerOnline(uint32 guildId);
}  // namespace CoaPlayerGuilds

void AddSC_coa_player_guilds();

#endif
