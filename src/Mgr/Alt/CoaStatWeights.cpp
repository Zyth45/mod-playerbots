/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaStatWeights.h"

#include "AiFactory.h"
#include "CoaSpecLookup.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "RandomPlayerbotMgr.h"
#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <shared_mutex>

namespace
{
// (character, specialization) -> its weights. Read for every item a bot judges, on every map thread: a count spares
// the lock while nobody set any.
using Key = std::pair<ObjectGuid::LowType, uint32>;
std::shared_mutex lock;
std::map<Key, CoaStatWeights::Weights> all;
std::atomic<uint32> count{0};
// Whether the table is there: a query on a missing one stops the server.
bool stored = false;

constexpr uint32 STOCK_CLASS_SPEC = 1000;  // a class with talent tabs: this + its tab, apart from the CoA spec ids

void Recount() { count.store(uint32(all.size()), std::memory_order_relaxed); }

void Erase(CoaStatWeights::Weights& weights, StatsType stat)
{
    weights.erase(std::remove_if(weights.begin(), weights.end(), [stat](auto const& entry) { return entry.first == stat; }),
                  weights.end());
}
}  // namespace

void CoaStatWeights::Load()
{
    std::unique_lock<std::shared_mutex> guard(lock);
    all.clear();
    stored = PlayerbotsDatabase.Query("SELECT 1 FROM information_schema.tables WHERE table_schema = DATABASE() AND "
                                      "table_name = 'playerbots_coa_stat_weights'") != nullptr;
    if (!stored)
    {
        LOG_ERROR("server.loading", "Table playerbots_coa_stat_weights is missing (2026_12_23_00_coa_stat_weights.sql not "
                                    "applied): the stat weights set with \"weights\" last until the restart only");
        Recount();
        return;
    }
    if (QueryResult result =
            PlayerbotsDatabase.Query("SELECT `guid`, `spec`, `stat`, `weight` FROM `playerbots_coa_stat_weights`"))
    {
        do
        {
            Field* fields = result->Fetch();
            uint32 const stat = fields[2].Get<uint8>();
            if (stat < STATS_TYPE_MAX)
                all[{fields[0].Get<uint32>(), fields[1].Get<uint16>()}].emplace_back(StatsType(stat), fields[3].Get<float>());
        } while (result->NextRow());
    }
    Recount();
}

uint32 CoaStatWeights::SpecKey(Player* player)
{
    if (CoaSpecStrategy const* coa = GetCoaSpecStrategyFor(player))
        return coa->specId;
    return STOCK_CLASS_SPEC + AiFactory::GetPlayerSpecTab(player);
}

CoaStatWeights::Weights CoaStatWeights::Of(Player* player)
{
    if (!count.load(std::memory_order_relaxed) || !player || !sPlayerbotAIConfig.coaStatWeights ||
        sRandomPlayerbotMgr.IsRandomBot(player))
        return {};
    Key const key{player->GetGUID().GetCounter(), SpecKey(player)};
    std::shared_lock<std::shared_mutex> guard(lock);
    auto const found = all.find(key);
    return found != all.end() ? found->second : Weights();
}

void CoaStatWeights::Set(Player* player, StatsType stat, float weight)
{
    Key const key{player->GetGUID().GetCounter(), SpecKey(player)};
    {
        std::unique_lock<std::shared_mutex> guard(lock);
        Weights& weights = all[key];
        Erase(weights, stat);
        weights.emplace_back(stat, weight);
        Recount();
    }
    if (stored)
        PlayerbotsDatabase.Execute(
        "REPLACE INTO `playerbots_coa_stat_weights` (`guid`, `spec`, `stat`, `weight`) VALUES ({}, {}, {}, {})", key.first,
        key.second, uint32(stat), weight);
}

void CoaStatWeights::Reset(Player* player, StatsType stat)
{
    Key const key{player->GetGUID().GetCounter(), SpecKey(player)};
    {
        std::unique_lock<std::shared_mutex> guard(lock);
        auto const found = all.find(key);
        if (found == all.end())
            return;
        Erase(found->second, stat);
        if (found->second.empty())
            all.erase(found);
        Recount();
    }
    if (stored)
        PlayerbotsDatabase.Execute("DELETE FROM `playerbots_coa_stat_weights` WHERE `guid` = {} AND `spec` = {} AND `stat` = {}",
                               key.first, key.second, uint32(stat));
}

void CoaStatWeights::ResetAll(Player* player)
{
    Key const key{player->GetGUID().GetCounter(), SpecKey(player)};
    {
        std::unique_lock<std::shared_mutex> guard(lock);
        if (!all.erase(key))
            return;
        Recount();
    }
    if (stored)
        PlayerbotsDatabase.Execute("DELETE FROM `playerbots_coa_stat_weights` WHERE `guid` = {} AND `spec` = {}", key.first,
                               key.second);
}

void CoaStatWeights::Forget(ObjectGuid guid)
{
    ObjectGuid::LowType const low = guid.GetCounter();
    {
        std::unique_lock<std::shared_mutex> guard(lock);
        if (!std::erase_if(all, [low](auto const& entry) { return entry.first.first == low; }))
            return;
        Recount();
    }
    if (stored)
        PlayerbotsDatabase.Execute("DELETE FROM `playerbots_coa_stat_weights` WHERE `guid` = {}", low);
}
