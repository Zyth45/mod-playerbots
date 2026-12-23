/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA World: monde.json for the CoA Dashboard, the current state of the session's systems (schema
// "squidbot.monde/1"): invasions, rushes, guilds, guild orders, server firsts, recovery over 24 h, simulated dungeons
// and battlegrounds (null when switched off). Every 30 s, only
// while squidbot/watch.json asks for "monde" (less than 90 s old). events.jsonl keeps the history.
// Off by default: AiPlayerbot.CoaWorld.StateFile.Enable = 1, and AiPlayerbot.CoaDataFiles not 0.

#ifndef PLAYERBOTS_COAWORLDSTATE_H
#define PLAYERBOTS_COAWORLDSTATE_H

#include "Define.h"

#include <ctime>
#include <functional>
#include <string>
#include <vector>

namespace CoaWorldState
{
// Kept only while the file is on; cheap no-ops otherwise. Any thread.
void Order(std::string const& guild, uint32 item, uint32 count, char const* state, std::string const& by);
void Recovery(uint32 botLowGuid, bool unstuck);
void First(std::string const& what, std::string const& by, std::string const& guild, time_t at);
// A simulated dungeon or battleground that ended: one row of coa_world_run (characters database), whether monde.json is
// on or not. No name nor guid; kept RUN_KEEP_DAYS. World thread.
enum RunKind : uint8
{
    RUN_DUNGEON = 1,
    RUN_BATTLEGROUND = 2,
    RUN_RAID = 3
};
struct RunRow
{
    RunKind kind = RUN_DUNGEON;
    uint32 map = 0;
    uint32 levelMin = 0, levelMax = 0;  // dungeon: the group's mean level in both
    uint32 tier = 0;                    // dungeon: 0 normal, 1 heroic, 2 mythic
    uint32 alliance = 0, horde = 0;     // bots of each side
    uint32 winner = 0;                  // battleground: 1 Alliance, 2 Horde
    uint32 duration = 0;                // seconds
    uint32 bosses = 0, items = 0, honor = 0;
    uint32 group = 0;                   // raid: 1, 2... of its side that evening
};
void Run(RunRow const& row, time_t now);
// The start of "today": 00:00 server time, or the server's start when more recent.
int64 TodaySince(time_t now);
}  // namespace CoaWorldState

// Built by their own bricks on the world thread: JSON arrays.
namespace CoaWorld
{
std::string InvasionsJson(time_t now);
std::string RushesJson(time_t now);
// JSON objects, or "null" when the brick is off.
std::string DungeonSimJson(time_t now);
std::string BgSimJson(time_t now);
std::string RaidSimJson();
}  // namespace CoaWorld

// The SquidBots Lite world protocol, WEV? (CoaWorldAddon.cpp), world thread.
class Player;
namespace CoaWorldAddon
{
bool On();  // AiPlayerbot.CoaWorld.Events.Addon
// Sends each player who asked WEV? less than 30 min ago the line lineFor gives them (empty: not for them), then "-".
void Push(std::function<std::string(Player*)> const& lineFor);
// The bricks' parts of the answer (their own visibility rules), and whether they are on.
bool InvasionsOn();
void Invasions(Player* player, std::vector<std::string>& out);
bool RushOn();
void Rushes(Player* player, std::vector<std::string>& out);
bool FirstsOn();
void Firsts(std::vector<std::string>& out);
}  // namespace CoaWorldAddon

void AddSC_coa_world_state();

#endif
