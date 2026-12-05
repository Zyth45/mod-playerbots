/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaQuestTriggers.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

#include "CoaQuestTriggerRules.h"
#include "DBCStores.h"
#include "DatabaseEnv.h"
#include "GameTime.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "RandomPlayerbotMgr.h"
#include "WorldPacket.h"
#include "WorldSession.h"

namespace CoaQuestTriggers
{
namespace
{
Table table;  // written once at startup, read only after
std::unordered_set<uint32> closedTriggers;  // SmartAI with an instance, map or phase condition (startup)
std::unordered_map<uint32, std::vector<TriggerPoint>> points;  // by quest, after the world is loaded
std::vector<uint32> questsOfTable;  // the quests of the table, for LoadPoints

std::mutex firedLock;
std::unordered_map<uint32, Fired> fired;  // by bot guid (low), under firedLock

// The cost and the count, for the log line every 5 minutes (no bot behaviour is read from it).
std::atomic<uint64> checks{0};
std::atomic<uint64> fires{0};
std::atomic<uint64> spentUs{0};
std::atomic<uint64> lastLogMs{0};
constexpr uint64 LOG_EVERY_MS = 5 * 60 * 1000;

void AddRows(QueryResult result)
{
    if (!result)
        return;
    do
    {
        Field* fields = result->Fetch();
        uint32 const quest = fields[0].Get<uint32>();
        table.Add(quest, fields[1].Get<uint32>());
        if (std::find(questsOfTable.begin(), questsOfTable.end(), quest) == questsOfTable.end())
            questsOfTable.push_back(quest);
    } while (result->NextRow());
}

void LogNow(uint64 nowMs)
{
    uint64 last = lastLogMs.load(std::memory_order_relaxed);
    if (!last)
    {
        lastLogMs.compare_exchange_strong(last, nowMs);
        return;
    }
    if (nowMs - last < LOG_EVERY_MS || !lastLogMs.compare_exchange_strong(last, nowMs))
        return;
    uint64 const n = checks.exchange(0);
    uint64 const f = fires.exchange(0);
    uint64 const us = spentUs.exchange(0);
    LOG_INFO("playerbots.coa", "CoaQuestTriggers: {} checks, {} triggers fired, {} us in all ({:.2f} us a check) in {} s",
             n, f, us, n ? double(us) / double(n) : 0.0, (nowMs - last) / 1000);
}
}  // namespace

void Load()
{
    uint32 const oldMSTime = getMSTime();
    // An exploration: the trigger is the objective.
    AddRows(WorldDatabase.Query("SELECT quest, id FROM areatrigger_involvedrelation"));
    // SmartAI of an area trigger (source_type 2): action 15 gives the quest itself (param1).
    AddRows(WorldDatabase.Query(
        "SELECT action_param1, entryorguid FROM smart_scripts WHERE source_type = 2 AND action_type = 15 AND "
        "entryorguid > 0"));
    // Action 33 gives a creature's kill credit (param1): the quests that ask that creature.
    AddRows(WorldDatabase.Query(
        "SELECT t.ID, s.entryorguid FROM smart_scripts s JOIN quest_template t ON s.action_param1 IN "
        "(t.RequiredNpcOrGo1, t.RequiredNpcOrGo2, t.RequiredNpcOrGo3, t.RequiredNpcOrGo4) "
        "WHERE s.source_type = 2 AND s.action_type = 33 AND s.action_param1 > 0 AND s.entryorguid > 0"));
    // The conditions of the triggers' SmartAI (conditions source 22, source_id 2: an area trigger's script).
    if (QueryResult result = WorldDatabase.Query(
            "SELECT SourceEntry, ConditionTypeOrReference FROM conditions WHERE SourceTypeOrReferenceId = 22 AND "
            "SourceId = 2"))
        do
        {
            Field* fields = result->Fetch();
            if (!OpenWorldCondition(fields[1].Get<uint32>()))
                closedTriggers.insert(fields[0].Get<uint32>());
        } while (result->NextRow());
    LOG_INFO("server.loading", ">> CoaQuestTriggers: {} quests with an area trigger objective in {} ms", table.Quests(),
             GetMSTimeDiffToNow(oldMSTime));
}

void LoadPoints()
{
    size_t kept = 0;
    for (uint32 const questId : questsOfTable)
        for (uint32 const triggerId : table.Of(questId))
        {
            if (closedTriggers.count(triggerId) || sObjectMgr->GetAreaTriggerTeleport(triggerId))
                continue;
            AreaTrigger const* at = sObjectMgr->GetAreaTrigger(triggerId);
            MapEntry const* map = at ? sMapStore.LookupEntry(at->map) : nullptr;
            if (!map || map->Instanceable())
                continue;
            points[questId].push_back(
                {triggerId, at->map, at->x, at->y, at->z, SafeRadius(at->radius, at->length, at->width, at->height)});
            ++kept;
        }
    LOG_INFO("server.loading", ">> CoaQuestTriggers: {} open-world trigger places for {} quests", kept, points.size());
}

std::vector<TriggerPoint> const& PointsOfQuest(uint32_t questId)
{
    static std::vector<TriggerPoint> const none;
    auto it = points.find(questId);
    return it == points.end() ? none : it->second;
}

std::vector<uint32_t> const& TriggersOfQuest(uint32_t questId) { return table.Of(questId); }

void Tick(Player* bot, PlayerbotAI* botAI, uint32_t diff)
{
    if (!sPlayerbotAIConfig.coaLiveQuestAreaTriggers || table.Empty() || !bot || !botAI || !bot->IsInWorld())
        return;
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    if (!Due(nowMs, bot->GetGUID().GetCounter(), diff))
        return;
    Player* master = botAI->GetMaster();
    bool const realMaster = master && master != bot && !GET_PLAYERBOT_AI(master);
    if (!Fires(sRandomPlayerbotMgr.IsRandomBot(bot), realMaster, bot->IsAlive(), bot->IsInFlight()))
        return;

    auto const start = std::chrono::steady_clock::now();
    ++checks;
    // The quests open in the log, and the triggers of theirs the bot stands in.
    std::vector<uint32> open;
    std::vector<std::pair<uint32, uint32>> inside;  // trigger, quest
    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 const questId = bot->GetQuestSlotQuestId(slot);
        if (!questId || bot->GetQuestStatus(questId) != QUEST_STATUS_INCOMPLETE)
            continue;
        open.push_back(questId);
        for (uint32 const triggerId : table.Of(questId))
        {
            if (sObjectMgr->GetAreaTriggerTeleport(triggerId))
                continue;  // a teleporter is never fired here
            AreaTrigger const* at = sObjectMgr->GetAreaTrigger(triggerId);
            if (at && at->map == bot->GetMapId() && bot->IsInAreaTriggerRadius(at))
                inside.emplace_back(triggerId, questId);
        }
    }

    std::vector<uint32> toFire;
    {
        std::lock_guard<std::mutex> guard(firedLock);
        auto it = fired.find(bot->GetGUID().GetCounter());
        if (it != fired.end())
        {
            it->second.Forget([&](uint32 q) { return std::find(open.begin(), open.end(), q) != open.end(); });
            if (it->second.Empty())
                fired.erase(it);
        }
        if (!inside.empty())
        {
            if (fired.size() > FIRED_MAX)
                fired.clear();
            Fired& mine = fired[bot->GetGUID().GetCounter()];
            for (auto const& [triggerId, questId] : inside)
                if (!mine.Has(triggerId, questId))
                {
                    mine.Mark(triggerId, questId);
                    if (std::find(toFire.begin(), toFire.end(), triggerId) == toFire.end())
                        toFire.push_back(triggerId);
                }
        }
    }

    // As the client does when it walks in: the core checks the distance again, then the scripts and the credit.
    for (uint32 const triggerId : toFire)
    {
        // For the bench: where the bot stood when it fired (debug level only, no behaviour reads it).
        if (AreaTrigger const* at = sObjectMgr->GetAreaTrigger(triggerId))
            LOG_DEBUG("playerbots.coa",
                      "CoaQuestTriggers: bot {} fired trigger {} at {:.1f},{:.1f},{:.1f} map {} (center dist {:.1f}, radius "
                      "{:.1f}, box {:.1f}x{:.1f}x{:.1f})",
                      bot->GetGUID().GetCounter(), triggerId, bot->GetPositionX(), bot->GetPositionY(),
                      bot->GetPositionZ(), bot->GetMapId(), bot->GetExactDist(at->x, at->y, at->z), at->radius,
                      at->length, at->width, at->height);
        WorldPacket packet(CMSG_AREATRIGGER);
        packet << triggerId;
        packet.rpos(0);
        bot->GetSession()->HandleAreaTriggerOpcode(packet);
        ++fires;
    }
    spentUs += uint64(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count());
    LogNow(nowMs);
}
}  // namespace CoaQuestTriggers
