/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

/*
 * CoA World: a self-found realm keeps bots of every level online.
 *
 * On a self-found realm (AiPlayerbot.CoaSelfFound) the random bots level in one wave and, after some days, the
 * levels behind it have no bot online. A bot's level and gear are never touched: only which characters are online
 * changes, the number of bots online (MaxRandomBots) stays. Every CheckMinutes:
 *  - each leveling band (1-9, 10-19, ..., 50-59) should have FloorPct of MaxRandomBots online;
 *  - while a band is below it and its offline reserve has characters, a few bots of the band furthest above its
 *    floor go offline (SwapPerMinute x CheckMinutes a pass at most, never a band below its floor); the level 60
 *    bots only when the leveling bands have none to spare;
 *  - RandomPlayerbotMgr::AddRandomBots then logs in the missing bands' characters first (CoaWorldPopulationLoginOrder);
 *  - in a pass with no floor to fill, the bots sent offline more than HibernateHours ago come back in turns: one a
 *    minute at most, each in place of a bot online of its band, which goes offline in its turn.
 * Never sent offline: a bot grouped, with a master, in a battleground, an instance or a fight, borrowed or held by
 * an event, near a player, on a real player's friend list, in a guild with a real player, among the TopKeepPct
 * highest bots under 60, or logged in less than 30 minutes ago. A bot sent offline is logged in again before 30
 * minutes only when no other character can be. No character is made (the realm's reserve of characters), none is
 * deleted. Several characters of a bot account may be online at once (RandomPlayerbotMgr's login checks the
 * character, not its account).
 * One line a pass in playerbots.coa: bots online by band before and after the pass, the floor, the bots sent off.
 * World thread. Config: AiPlayerbot.CoaWorld.Population.*, no effect off a self-found realm.
 */

#include "CoaBotRaces.h"
#include "CoaWorldBots.h"
#include "CoaWorldPopulationRules.h"

#include "Config.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "RandomPlayerbotMgr.h"
#include "ScriptMgr.h"
#include "SocialMgr.h"
#include "StringFormat.h"
#include "WorldSession.h"

#include <ctime>
#include <mutex>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
    using namespace CoaWorld;
    namespace Rules = CoaWorldPopulationRules;

    constexpr char const* PREFIX = "AiPlayerbot.CoaWorld.Population.";

    struct Settings
    {
        bool on = false;  // Enable and a self-found realm
        uint32 floorPct = Rules::FloorPct;
        uint32 topKeepPct = Rules::TopKeepPct;
        uint32 swapPerMinute = Rules::SwapPerMinute;
        uint32 checkMinutes = Rules::CheckMinutes;
    };

    Settings settings;

    // A bot a pass sent offline: when, and its band then.
    struct Hibernating
    {
        time_t at = 0;
        std::size_t band = 0;
    };

    std::mutex timesLock;
    std::unordered_map<uint32, time_t> loggedInAt;        // random bot -> its last login
    std::unordered_map<uint32, Hibernating> hibernating;  // random bot -> sent offline by a pass
    std::unordered_map<uint32, time_t> returning;         // hibernating bot whose turn came -> since when

    constexpr time_t RETURN_WAIT = HOUR;  // a turn not taken by then is given again later

    bool RecentLogin(uint32 guid, time_t now)
    {
        auto itr = loggedInAt.find(guid);
        return itr != loggedInAt.end() && now < itr->second + time_t(Rules::RejoinGuardSeconds);
    }

    bool RecentlySent(uint32 guid, time_t now)
    {
        auto itr = hibernating.find(guid);
        return itr != hibernating.end() && now < itr->second.at + time_t(Rules::RejoinGuardSeconds);
    }

    bool IsHumanPlayer(Player* player)
    {
        return player && player->IsInWorld() && !GET_PLAYERBOT_AI(player) && !player->IsGameMaster() &&
               player->GetSession() && !player->GetSession()->IsBot() && !IsTestDriver(player);
    }

    // Guilds with a character of a real player (online or not): their bots stay.
    std::unordered_set<uint32> RealPlayerGuilds()
    {
        std::unordered_set<uint32> guilds;
        if (QueryResult result = CharacterDatabase.Query(
                "SELECT gm.`guildid`, c.`account` FROM `guild_member` gm JOIN `characters` c ON c.`guid` = gm.`guid`"))
            do
            {
                Field* fields = result->Fetch();
                if (!sPlayerbotAIConfig.IsInRandomAccountList(fields[1].Get<uint32>()))
                    guilds.insert(fields[0].Get<uint32>());
            } while (result->NextRow());
        return guilds;
    }

    // The characters of the random bot accounts offline now that may log in, by band.
    Rules::Counts Reserve(time_t now)
    {
        Rules::Counts reserve{};
        std::vector<uint32> const& accounts = sRandomPlayerbotMgr.CoaLoginAccounts();
        std::unordered_set<uint32> const loginAccounts(accounts.begin(), accounts.end());
        if (QueryResult result = CharacterDatabase.Query(
                "SELECT `guid`, `account`, `level`, `race`, `class` FROM `characters` WHERE `online` = 0"))
        {
            std::lock_guard<std::mutex> guard(timesLock);
            do
            {
                Field* fields = result->Fetch();
                uint32 const guid = fields[0].Get<uint32>();
                if (!Rules::InReserve(loginAccounts.contains(fields[1].Get<uint32>()),
                                      CoaBotRaces::Allowed(fields[3].Get<uint8>()),
                                      fields[4].Get<uint8>() == CLASS_DEATH_KNIGHT,
                                      sPlayerbotAIConfig.disableDeathKnightLogin) ||
                    IsHeld(guid) || RecentlySent(guid, now))
                    continue;
                ++reserve[Rules::BandOf(fields[2].Get<uint8>())];
            } while (result->NextRow());
        }
        return reserve;
    }

    std::string Line(Rules::Counts const& c)
    {
        return Acore::StringFormat("{}/{}/{}/{}/{}/{}/{}", c[0], c[1], c[2], c[3], c[4], c[5], c[6]);
    }

    void Pass()
    {
        time_t const now = time(nullptr);
        Rules::Counts due{};
        {
            std::lock_guard<std::mutex> guard(timesLock);
            std::erase_if(loggedInAt, [now](auto const& e) { return now >= e.second + time_t(Rules::RejoinGuardSeconds); });
            std::erase_if(hibernating,
                          [now](auto const& e) { return now >= e.second.at + time_t(Rules::KeepHibernatedDays) * DAY; });
            std::erase_if(returning, [now](auto const& e) { return now >= e.second + RETURN_WAIT; });
            for (auto const& [guid, h] : hibernating)
                if (now >= h.at + time_t(Rules::HibernateHours) * HOUR && !returning.contains(guid))
                    ++due[h.band];
        }

        Rules::Counts online{};
        std::vector<uint32> levels;
        for (auto const& [guid, bot] : RandomBots())
            if (bot && bot->IsInWorld())
            {
                ++online[Rules::BandOf(bot->GetLevel())];
                levels.push_back(bot->GetLevel());
            }
        uint32 const floor = Rules::Floor(sPlayerbotAIConfig.maxRandomBots, settings.floorPct);
        bool missing = false;
        for (std::size_t b = 0; b < Rules::LevelingBands; ++b)
            missing = missing || online[b] < floor;
        uint32 dueTotal = 0;
        for (uint32 n : due)
            dueTotal += n;

        // The need first: a band below its floor with characters offline to take, or a turn due. Nothing: no
        // guild nor candidate is looked at (a young realm has no bot of 40-59 at all, for days).
        Rules::Counts reserve{};
        uint32 need = 0;
        if (missing)
        {
            reserve = Reserve(now);
            for (std::size_t b = 0; b < Rules::LevelingBands; ++b)
                if (online[b] < floor)
                    need += std::min(floor - online[b], reserve[b]);
        }
        if (!need && !dueTotal)
            return;

        uint32 const topKeep = Rules::TopKeepLevel(levels, settings.topKeepPct);
        std::unordered_set<uint32> const realGuilds = RealPlayerGuilds();
        std::vector<Player*> humans;
        for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
            if (IsHumanPlayer(player))
                humans.push_back(player);

        std::array<std::vector<Player*>, Rules::Bands> candidates;
        Rules::Counts spare{};
        {
            std::lock_guard<std::mutex> guard(timesLock);
            for (auto const& [guid, bot] : RandomBots())
            {
                if (!bot || !bot->IsInWorld())
                    continue;
                uint32 const level = bot->GetLevel();
                PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
                if (!botAI || botAI->GetMaster() || bot->GetGroup() || bot->InBattleground() || bot->InArena() ||
                    bot->InBattlegroundQueue() || bot->IsInCombat() || !IsFreeBot(bot) ||
                    IsHeld(bot->GetGUID().GetCounter()) || botAI->HasPlayerNearby(150.0f) ||
                    (bot->GetGuildId() && realGuilds.contains(bot->GetGuildId())) ||
                    (topKeep && level < 60 && level >= topKeep) || RecentLogin(bot->GetGUID().GetCounter(), now))
                    continue;
                bool friendOfPlayer = false;
                for (Player* human : humans)
                    if (PlayerSocial* social = human->GetSocial(); social && social->HasFriend(bot->GetGUID()))
                    {
                        friendOfPlayer = true;
                        break;
                    }
                if (friendOfPlayer)
                    continue;
                std::size_t const band = Rules::BandOf(level);
                candidates[band].push_back(bot);
                ++spare[band];
            }
        }

        // The floors first; the turns only in a pass with none to fill, one a minute.
        Rules::Counts plan{};
        if (need)
            plan = Rules::PlanPass(online, reserve, spare, floor, settings.swapPerMinute * settings.checkMinutes);
        uint32 planned = 0;
        for (uint32 n : plan)
            planned += n;
        Rules::Counts turns{};
        if (!planned && dueTotal)
        {
            turns = Rules::PlanTurns(due, spare,
                                     std::min(settings.swapPerMinute * settings.checkMinutes, settings.checkMinutes));
            // Whose turn: the longest asleep of each band.
            std::lock_guard<std::mutex> guard(timesLock);
            std::array<std::vector<std::pair<time_t, uint32>>, Rules::Bands> asleep;
            for (auto const& [guid, h] : hibernating)
                if (now >= h.at + time_t(Rules::HibernateHours) * HOUR && !returning.contains(guid))
                    asleep[h.band].push_back({ h.at, guid });
            for (std::size_t b = 0; b < Rules::Bands; ++b)
            {
                std::sort(asleep[b].begin(), asleep[b].end());
                for (uint32 i = 0; i < turns[b] && i < asleep[b].size(); ++i)
                    returning[asleep[b][i].second] = now;
            }
        }

        uint32 sent = 0, turned = 0;
        std::mt19937 rng(urand(0, 0x7FFFFFFF));
        Rules::Counts after = online;
        for (std::size_t b = 0; b < Rules::Bands; ++b)
        {
            std::shuffle(candidates[b].begin(), candidates[b].end(), rng);
            uint32 const go = plan[b] + turns[b];
            for (uint32 i = 0; i < go && i < candidates[b].size(); ++i)
            {
                uint32 const guid = candidates[b][i]->GetGUID().GetCounter();
                sRandomPlayerbotMgr.CoaRetireBot(guid);
                {
                    std::lock_guard<std::mutex> guard(timesLock);
                    hibernating[guid] = { now, b };
                }
                if (i < plan[b])
                {
                    --after[b];
                    ++sent;
                }
                else
                    ++turned;
            }
        }
        if (!sent && !turned)
            return;
        // The logins of the next minutes, as AddRandomBots orders them: the missing bands first.
        uint32 logins = sent;
        for (std::size_t b = 0; b < Rules::LevelingBands && logins; ++b)
        {
            uint32 const take = std::min({ after[b] < floor ? floor - after[b] : 0u, reserve[b], logins });
            after[b] += take;
            logins -= take;
        }
        LOG_INFO("playerbots.coa", "CoA World population: online by band (1-9/10-19/20-29/30-39/40-49/50-59/60) {} -> {} "
                 "(floor {}), {} sent offline, {} back in turn, offline reserve {}", Line(online), Line(after), floor,
                 sent, turned, Line(reserve));
    }

    void LoadSettings()
    {
        auto key = [](char const* name) { return std::string(PREFIX) + name; };
        settings.on = sConfigMgr->GetOption<bool>(key("Enable"), false, false) && sPlayerbotAIConfig.coaSelfFound;
        settings.floorPct = Rules::ClampFloorPct(sConfigMgr->GetOption<uint32>(key("FloorPct"), Rules::FloorPct, false));
        settings.topKeepPct =
            Rules::ClampTopKeepPct(sConfigMgr->GetOption<uint32>(key("TopKeepPct"), Rules::TopKeepPct, false));
        settings.swapPerMinute =
            Rules::ClampSwapPerMinute(sConfigMgr->GetOption<uint32>(key("SwapPerMinute"), Rules::SwapPerMinute, false));
        settings.checkMinutes =
            Rules::ClampCheckMinutes(sConfigMgr->GetOption<uint32>(key("CheckMinutes"), Rules::CheckMinutes, false));
    }
}

std::vector<std::size_t> CoaWorldPopulationLoginOrder(std::vector<uint32> const& levels,
                                                      std::vector<uint32> const& guids)
{
    if (!settings.on || !settings.floorPct || levels.empty())
        return {};
    Rules::Counts online{};
    for (auto const& [guid, bot] : RandomBots())
        if (bot && bot->IsInWorld())
            ++online[Rules::BandOf(bot->GetLevel())];
    time_t const now = time(nullptr);
    std::vector<bool> recent(guids.size(), false), back(guids.size(), false);
    {
        std::lock_guard<std::mutex> guard(timesLock);
        for (std::size_t i = 0; i < guids.size(); ++i)
        {
            recent[i] = RecentlySent(guids[i], now);
            back[i] = returning.contains(guids[i]);
        }
    }
    return Rules::LoginOrder(levels, recent, online, Rules::Floor(sPlayerbotAIConfig.maxRandomBots, settings.floorPct),
                             back);
}

class CoaWorldPopulationWorldScript : public WorldScript
{
public:
    CoaWorldPopulationWorldScript()
        : WorldScript("CoaWorldPopulationWorldScript", { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_UPDATE })
    {
    }

    void OnAfterConfigLoad(bool reload) override
    {
        if (reload)
            LoadSettings();
    }

    void OnStartup() override { LoadSettings(); }

    void OnUpdate(uint32 diff) override
    {
        if (!settings.on || !settings.floorPct || !settings.swapPerMinute)
            return;
        _timer += diff;
        if (_timer < settings.checkMinutes * MINUTE * IN_MILLISECONDS)
            return;
        _timer = 0;
        Pass();
    }

private:
    uint32 _timer = 0;
};

// A random bot's login starts its RejoinGuard (it does not go offline again at once) and ends its hibernation.
class CoaWorldPopulationPlayerScript : public PlayerScript
{
public:
    CoaWorldPopulationPlayerScript() : PlayerScript("CoaWorldPopulationPlayerScript", { PLAYERHOOK_ON_LOGIN }) {}

    void OnPlayerLogin(Player* player) override
    {
        if (!settings.on || !player || !sRandomPlayerbotMgr.IsRandomBot(player))
            return;
        uint32 const guid = player->GetGUID().GetCounter();
        std::lock_guard<std::mutex> guard(timesLock);
        loggedInAt[guid] = time(nullptr);
        hibernating.erase(guid);
        returning.erase(guid);
    }
};

void AddSC_coa_world_population()
{
    new CoaWorldPopulationWorldScript();
    new CoaWorldPopulationPlayerScript();
}
