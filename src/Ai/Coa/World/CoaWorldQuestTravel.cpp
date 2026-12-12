/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

/*
 * CoA World: the quest area triggers as travel destinations (AiPlayerbot.CoaWorld.QuestTriggers.Enable).
 *
 * An objective given by an area trigger (an exploration, or a kill credit from the trigger's SmartAI) had only the
 * quest's POI to go by: the bot stood somewhere in the area, the trigger was elsewhere, and after the POI's time with
 * no progress the quest was dropped. Now the new RPG's quest walk (NewRpgBaseAction::GetQuestPOIPosAndObjectiveIdx)
 * takes the trigger's own place for that objective, instead of the POI, and walks well inside it; the trigger then
 * fires (CoaQuestTriggers, AiPlayerbot.CoaLive.QuestAreaTriggers). The places come from CoaQuestTriggers::PointsOfQuest
 * (no teleporter, no instance, no trigger whose script needs an instance, a map or a phase). Only a trigger on the
 * bot's map, in its zone and within 1500 yards, as for the POIs. A trigger that gives nothing (its script's own
 * conditions) ends as a POI does: no progress after the POI's time, the quest is set aside.
 * Config: AiPlayerbot.CoaWorld.QuestTriggers.Enable (1). Needs AiPlayerbot.CoaLive.QuestAreaTriggers = 1.
 */

#include "CoaWorldBots.h"
#include "CoaWorldQuestTravelRules.h"

#include "CoaQuestTriggers.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Map.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "QuestDef.h"
#include "ScriptMgr.h"

#include <mutex>
#include <unordered_map>
#include <vector>

namespace
{
namespace Rules = CoaWorldQuestTravelRules;

bool enabled = true;
uint32 noProgressMs = 600 * 1000;

// Trigger -> the creatures whose kill credit its SmartAI gives (action 33), read once.
std::once_flag creditsOnce;
std::unordered_map<uint32, std::vector<uint32>> credits;

void LoadCredits()
{
    if (QueryResult result = WorldDatabase.Query(
            "SELECT `entryorguid`, `action_param1` FROM `smart_scripts` WHERE `source_type` = 2 AND `action_type` = 33 "
            "AND `entryorguid` > 0 AND `action_param1` > 0"))
        do
        {
            Field* fields = result->Fetch();
            credits[fields[0].Get<uint32>()].push_back(fields[1].Get<uint32>());
        } while (result->NextRow());
}

void LoadSettings()
{
    enabled = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaWorld.QuestTriggers.Enable", true, false);
    noProgressMs = sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaWorld.QuestNoProgressSeconds", 600, false) * 1000;
}
}  // namespace

void CoaWorldQuestTriggerPois(Player* bot, Quest const* quest, QuestStatusData const& status,
                              std::vector<CoaWorldTriggerPoi>& out)
{
    if (!enabled || !sPlayerbotAIConfig.coaLiveQuestAreaTriggers || !bot || !quest ||
        status.Status != QUEST_STATUS_INCOMPLETE)
        return;
    std::vector<CoaQuestTriggers::TriggerPoint> const& points = CoaQuestTriggers::PointsOfQuest(quest->GetQuestId());
    if (points.empty())
        return;
    std::call_once(creditsOnce, LoadCredits);

    int32 required[Rules::CreatureObjectives];
    uint32 requiredCount[Rules::CreatureObjectives], count[Rules::CreatureObjectives];
    for (uint32 i = 0; i < Rules::CreatureObjectives; ++i)
    {
        required[i] = quest->RequiredNpcOrGo[i];
        requiredCount[i] = quest->RequiredNpcOrGoCount[i];
        count[i] = status.CreatureOrGOCount[i];
    }
    bool const exploration = quest->HasSpecialFlag(QUEST_SPECIAL_FLAGS_EXPLORATION_OR_EVENT);

    Map* map = bot->GetMap();
    std::vector<uint32> const none{ 0 };  // a trigger with no kill credit: an exploration
    for (CoaQuestTriggers::TriggerPoint const& point : points)
    {
        if (point.map != bot->GetMapId() || bot->GetDistance2d(point.x, point.y) >= Rules::MaxDistance)
            continue;
        if (map && bot->GetZoneId() != map->GetZoneId(bot->GetPhaseMask(), point.x, point.y, point.z))
            continue;
        auto const itr = credits.find(point.triggerId);
        for (uint32 const credit : itr != credits.end() ? itr->second : none)
        {
            int32 const objective =
                Rules::TriggerObjective(required, requiredCount, count, credit, exploration, status.Explored);
            if (objective != Rules::NoObjective)
                out.push_back({ point.x, point.y, point.z, Rules::ArriveWithin(point.radius), objective });
        }
    }
}

bool CoaWorldQuestExploreObjective(int32 objectiveIdx) { return objectiveIdx == Rules::ExploreObjective; }

uint32 CoaWorldQuestNoProgressMs() { return noProgressMs; }

class CoaWorldQuestTravelWorldScript : public WorldScript
{
public:
    CoaWorldQuestTravelWorldScript()
        : WorldScript("CoaWorldQuestTravelWorldScript", { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP })
    {
    }

    void OnAfterConfigLoad(bool reload) override
    {
        if (reload)
            LoadSettings();
    }

    void OnStartup() override { LoadSettings(); }
};

void AddSC_coa_world_quest_travel() { new CoaWorldQuestTravelWorldScript(); }
