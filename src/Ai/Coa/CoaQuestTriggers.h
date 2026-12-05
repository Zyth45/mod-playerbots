/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COAQUESTTRIGGERS_H
#define _PLAYERBOT_COAQUESTTRIGGERS_H

#include <cstdint>
#include <vector>

class Player;
class PlayerbotAI;

// AiPlayerbot.CoaLive.QuestAreaTriggers: a random bot fires the area trigger of a quest it has when it walks into it
// (CoaQuestTriggerRules.h).
namespace CoaQuestTriggers
{
// The quest -> trigger table, from the world database (startup).
void Load();

// A place where a bot must stand for a quest objective: the trigger's center and how far from it the bot is surely
// inside (CoaQuestTriggerRules SafeRadius).
struct TriggerPoint
{
    uint32_t triggerId = 0;
    uint32_t map = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float radius = 0.0f;
};

// After the world is loaded (OnStartup): the places of each quest, for the travel planner.
void LoadPoints();

// For the travel planner (CoA World): where a bot must walk for an area trigger objective of this quest, read only,
// filtered: no teleporter, no instance map, no trigger whose SmartAI has an instance, map or phase condition. A bot
// of AiPlayerbot.CoaLive.QuestAreaTriggers that walks within `radius` fires it within about 2 s. Empty: none.
std::vector<TriggerPoint> const& PointsOfQuest(uint32_t questId);

// The area triggers that give an objective of this quest (exploration or SmartAI credit), teleporters left out at
// load. For the travel planner (CoA World): where a bot must walk for such an objective. Empty: none.
std::vector<uint32_t> const& TriggersOfQuest(uint32_t questId);

// Every bot update (map thread): about every 2 s per bot, the triggers of its open quests it stands in.
void Tick(Player* bot, PlayerbotAI* botAI, uint32_t diff);
}  // namespace CoaQuestTriggers

#endif
