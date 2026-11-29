/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA 3.3.2 (issue #63, AiPlayerbot.CoaEconomy.HighRiskReward.*): a real player who kills an enemy bot that is in
// High-Risk, honorably and in the open world, gets the gold of one creature of the bot's level and a grey junk item of
// its level. Never the bot's own gear, nothing from its bags. Capped per account and day (KillsPerDay, and at most
// CopperPerLevelPerDay x the bot's level in gold), the counts kept in characters.coa_highrisk_reward so a relog or a
// restart starts nothing again. The same bot pays the same account once in RekillMinutes. The core's own High-Risk chest
// is untouched (it leaves bots out on purpose).

#include "CoaEconomyConf.h"
#include "CoaHighRiskRewardRules.h"
#include "DatabaseEnv.h"
#include "Formulas.h"
#include "GameTime.h"
#include "Group.h"
#include "Chat.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "Random.h"
#include "ScriptMgr.h"
#include "SharedDefines.h"
#include "StringFormat.h"
#include "WorldSession.h"

#include <iterator>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
    using namespace CoaHighRiskRewardRules;

    constexpr uint32 HighRiskAura = 1004019;  // the core's High-Risk aura (it stays on a dead player)
    constexpr uint32 MaxLevel = 80;
    constexpr uint32 JunkLevelMargin = 2;

    bool enabled = true;
    bool giveItem = true;
    Settings settings;

    std::mutex lock;  // kills come from the map threads
    std::unordered_map<uint32, Daily> days;           // account -> its day
    std::unordered_map<uint64, uint32> lastReward;    // account << 32 | bot guid -> when it last paid
    std::vector<uint32> goldByLevel;                  // creature gold per level, built at start
    std::vector<std::vector<uint32>> junkByLevel;     // grey junk per level, built at start
    bool tableReady = false;

    void LoadSettings()
    {
        enabled = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.HighRiskReward.Enable", true);
        giveItem = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.HighRiskReward.Item", true);
        uint32 const kills = CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.HighRiskReward.KillsPerDay", 10);
        uint32 const copper =
            CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.HighRiskReward.CopperPerLevelPerDay", 100);
        uint32 const minutes = CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.HighRiskReward.RekillMinutes", 30);
        bool clamped = false;
        Settings const bounded = Bounded(kills, copper, minutes, clamped);
        if (clamped)
            LOG_WARN("playerbots.coa", "CoaEconomy: High-Risk reward: KillsPerDay {}, CopperPerLevelPerDay {}, "
                     "RekillMinutes {} brought within bounds ({}-{}, {}-{}, {}-{}): {}, {}, {}", kills, copper, minutes,
                     MinKillsPerDay, MaxKillsPerDay, MinCopperPerLevelPerDay, MaxCopperPerLevelPerDay, MinRekillMinutes,
                     MaxRekillMinutes, bounded.killsPerDay, bounded.copperPerLevelPerDay, bounded.rekillSeconds / 60);
        std::lock_guard<std::mutex> guard(lock);
        settings = bounded;
    }

    void BuildPools()
    {
        std::vector<CreatureGold> creatures;
        for (auto const& [entry, t] : *sObjectMgr->GetCreatureTemplates())
            creatures.push_back({t.minlevel, t.maxlevel, t.rank, t.mingold, t.maxgold});
        std::vector<ItemInfo> items;
        for (auto const& [entry, proto] : *sObjectMgr->GetItemTemplateStore())
            items.push_back({entry, proto.Quality, proto.Class, proto.SubClass, proto.ItemLevel, proto.SellPrice,
                             proto.StartQuest != 0 || proto.MaxCount > 0 || proto.Bonding == BIND_QUEST_ITEM});
        std::vector<std::vector<uint32>> junk(MaxLevel + 1);
        for (uint32 level = 1; level <= MaxLevel; ++level)
            junk[level] = JunkFor(items, level, JunkLevelMargin);
        std::lock_guard<std::mutex> guard(lock);
        goldByLevel = GoldByLevel(creatures, MaxLevel);
        junkByLevel = std::move(junk);
    }

    // The counts of today, read once at start: a restart keeps the day's cap.
    void LoadDays()
    {
        CharacterDatabase.DirectExecute(
            "CREATE TABLE IF NOT EXISTS `coa_highrisk_reward` (`account` INT UNSIGNED NOT NULL, "
            "`day` INT UNSIGNED NOT NULL, `kills` INT UNSIGNED NOT NULL DEFAULT 0, "
            "`copper` INT UNSIGNED NOT NULL DEFAULT 0, PRIMARY KEY (`account`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
        uint32 const today = DayOf(uint32(GameTime::GetGameTime().count()));
        std::unordered_map<uint32, Daily> loaded;
        if (QueryResult result = CharacterDatabase.Query(
                "SELECT `account`, `kills`, `copper` FROM `coa_highrisk_reward` WHERE `day` = {}", today))
            do
            {
                Field* fields = result->Fetch();
                loaded[fields[0].Get<uint32>()] = Daily{today, fields[1].Get<uint32>(), fields[2].Get<uint32>()};
            } while (result->NextRow());
        std::lock_guard<std::mutex> guard(lock);
        days = std::move(loaded);
        tableReady = true;
    }

    std::string CoinText(uint32 copper)
    {
        std::string out;
        if (uint32 const g = copper / 10000)
            out += std::to_string(g) + "g ";
        if (uint32 const s = copper / 100 % 100)
            out += std::to_string(s) + "s ";
        if (uint32 const c = copper % 100; c || out.empty())
            out += std::to_string(c) + "c ";
        out.pop_back();
        return out;
    }

    bool IsBot(Player* player)
    {
        PlayerbotAI* ai = GET_PLAYERBOT_AI(player);
        return ai && ai->IsBotAI();
    }

    void Reward(Player* killer, Player* victim)
    {
        if (!enabled || !killer || !victim || killer == victim || !killer->GetSession() || !victim->GetSession())
            return;
        PlayerbotAI* victimAI = GET_PLAYERBOT_AI(victim);
        Kill kill;
        kill.killerIsBot = IsBot(killer) || killer->GetSession()->IsBot();
        kill.victimIsBot = victimAI && victimAI->IsBotAI();
        if (kill.killerIsBot || !kill.victimIsBot)
            return;  // the common case first: nothing to look at
        kill.victimHighRisk = victim->HasAura(HighRiskAura);
        kill.openWorld = victim->GetMap() && !victim->GetMap()->Instanceable();
        kill.sameTeam = killer->GetTeamId() == victim->GetTeamId();
        kill.sameAccount = killer->GetSession()->GetAccountId() == victim->GetSession()->GetAccountId();
        kill.killerIsMaster = victimAI->GetMaster() == killer;
        kill.sameGroup = victim->GetGroup() && victim->GetGroup() == killer->GetGroup();
        kill.victimLevel = victim->GetLevel();
        kill.killerGrayLevel = Acore::XP::GetGrayLevel(killer->GetLevel());
        if (!Rewarded(kill))
            return;

        uint32 const account = killer->GetSession()->GetAccountId();
        uint32 const now = uint32(GameTime::GetGameTime().count());
        uint64 const pairKey = (uint64(account) << 32) | victim->GetGUID().GetCounter();
        uint32 copper = 0, item = 0, maxKills = 0;
        Daily paid;
        {
            std::lock_guard<std::mutex> guard(lock);
            if (!tableReady || goldByLevel.empty())
                return;
            auto last = lastReward.find(pairKey);
            if (last != lastReward.end() && Recent(last->second, now, settings.rekillSeconds))
                return;
            Daily const today = Today(days[account], DayOf(now));
            uint32 const level = std::min<uint32>(kill.victimLevel, MaxLevel);
            copper = Copper(goldByLevel[level], kill.victimLevel, today, settings);
            if (!copper)
            {
                days[account] = today;
                return;  // the day's reward is used: nothing, not even the item
            }
            if (giveItem && !junkByLevel[level].empty())
                item = junkByLevel[level][urand(0, uint32(junkByLevel[level].size()) - 1)];
            paid = Pay(today, copper);
            maxKills = settings.killsPerDay;
            days[account] = paid;
            lastReward[pairKey] = now;
            if (lastReward.size() > 20000)  // old pairs go, so the map stays small
                for (auto it = lastReward.begin(); it != lastReward.end();)
                    it = Recent(it->second, now, settings.rekillSeconds) ? std::next(it) : lastReward.erase(it);
        }
        CharacterDatabase.Execute("REPLACE INTO `coa_highrisk_reward` (`account`, `day`, `kills`, `copper`) "
                                  "VALUES ({}, {}, {}, {})", account, paid.day, paid.kills, paid.copper);

        if (killer->GetMoney() + copper <= MAX_MONEY_AMOUNT)
            killer->ModifyMoney(int32(copper));
        bool const stored = item && killer->StoreNewItemInBestSlots(item, 1);
        ChatHandler(killer->GetSession())
            .SendSysMessage(Acore::StringFormat("High-Risk: you take {}{} from {} ({} of {} rewarded kills today).",
                                                CoinText(copper), stored ? " and an item" : "", victim->GetName(),
                                                paid.kills, maxKills));
        LOG_INFO("playerbots.coa", "CoaEconomy: High-Risk reward: {} (account {}) killed bot {} (level {}): {}c{}, "
                 "{} of {} today", killer->GetName(), account, victim->GetName(), kill.victimLevel, copper,
                 stored ? Acore::StringFormat(" and item {}", item) : std::string(), paid.kills, maxKills);
    }

    class CoaHighRiskRewardWorld : public WorldScript
    {
    public:
        CoaHighRiskRewardWorld()
            : WorldScript("CoaHighRiskRewardWorld", {WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP}) { }
        void OnAfterConfigLoad(bool /*reload*/) override { LoadSettings(); }
        void OnStartup() override
        {
            BuildPools();
            LoadDays();
        }
    };

    class CoaHighRiskRewardPlayer : public PlayerScript
    {
    public:
        CoaHighRiskRewardPlayer() : PlayerScript("CoaHighRiskRewardPlayer", {PLAYERHOOK_ON_PVP_KILL}) { }
        void OnPlayerPVPKill(Player* killer, Player* killed) override { Reward(killer, killed); }
    };
}

void AddSC_coa_economy_highrisk_reward()
{
    LoadSettings();
    new CoaHighRiskRewardWorld();
    new CoaHighRiskRewardPlayer();
}
