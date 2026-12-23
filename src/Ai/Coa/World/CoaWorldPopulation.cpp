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
 *  - the band 1-19 should have LowLevelPct of MaxRandomBots online, each band 20-29, ..., 50-59 FloorPct;
 *  - while a band is below it and its offline reserve has characters, a few bots go offline (SwapPerMinute x
 *    CheckMinutes a pass at most): ordinary level 60 bots first, then the band furthest above its floor (never a
 *    band below its floor);
 *  - RandomPlayerbotMgr::AddRandomBots then logs in the missing bands' characters first (CoaWorldPopulationLoginOrder);
 *  - in a pass with no floor to fill, the bots sent offline more than HibernateHours ago come back in turns: one a
 *    minute at most, each in place of a bot online of its band, which goes offline in its turn.
 * Births: while 1-19 has fewer characters, online and offline, than its floor, a new bot account of ten level 1
 * characters is made every BirthMinutes, up to MaxBirths characters on the realm (all starts together: the accounts
 * are in characters.coa_world_population_birth). They join the reserve above. One step every few seconds on the
 * world thread, the names read by an asynchronous query. At the cap the births stop, with one line in the log.
 * Never sent offline (CoaWorldPopulationRules::MayRest): a bot grouped, with a master, in a battleground, an
 * instance or a fight, borrowed or held by an event, near a player, on a real player's friend list, in a guild with
 * a real player, in an arena team, in an evening raid of the last 7 days, exalted with a faction, among the
 * TopKeepPct highest bots under 60 or the Top60KeepPct best geared level 60 bots online, or logged in less than 30
 * minutes ago. A bot sent offline is logged in again before 30 minutes only when no other character can be. No
 * character is deleted. Several characters of a bot account may be online at once (RandomPlayerbotMgr's login checks
 * the character, not its account).
 * One line a pass in playerbots.coa: bots online by band before and after the pass, the floors, the bots sent off.
 * Once an hour, characters.coa_world_population gets the bots by ten levels (the dashboard's chart).
 * World thread. Config: AiPlayerbot.CoaWorld.Population.*, no effect off a self-found realm.
 */

#include "CoaBotRaces.h"
#include "CoaWorldBots.h"
#include "CoaWorldPopulationRules.h"

#include "AccountMgr.h"
#include "AsyncCallbackProcessor.h"
#include "CharacterCache.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Item.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "QueryCallback.h"
#include "RandomPlayerbotFactory.h"
#include "RandomPlayerbotMgr.h"
#include "ReputationMgr.h"
#include "ScriptMgr.h"
#include "StringFormat.h"
#include "Timer.h"
#include "World.h"

#include <algorithm>
#include <charconv>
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
        bool births = false;  // on, and a new bot stays at level 1 here
        uint32 lowLevelPct = Rules::LowLevelPct;
        uint32 floorPct = Rules::FloorPct;
        uint32 topKeepPct = Rules::TopKeepPct;
        uint32 top60KeepPct = Rules::Top60KeepPct;
        uint32 maxBirths = Rules::MaxBirths;
        uint32 birthMinutes = Rules::BirthMinutes;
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

    Rules::Counts TheFloors()
    {
        return Rules::Floors(sPlayerbotAIConfig.maxRandomBots, settings.lowLevelPct, settings.floorPct);
    }

    bool TableExists(char const* name)
    {
        return CharacterDatabase.Query("SELECT 1 FROM information_schema.tables WHERE table_schema = DATABASE() AND "
                                       "table_name = '{}'", name) != nullptr;
    }

    // The characters on a real player's friend list (the player online or not).
    std::unordered_set<uint32> FriendsOfPlayers()
    {
        std::unordered_set<uint32> friends;
        if (QueryResult result = CharacterDatabase.Query(
                "SELECT s.`friend`, c.`account` FROM `character_social` s JOIN `characters` c ON c.`guid` = s.`guid` "
                "WHERE s.`flags` & 1"))
            do
            {
                Field* fields = result->Fetch();
                if (!sPlayerbotAIConfig.IsInRandomAccountList(fields[1].Get<uint32>()))
                    friends.insert(fields[0].Get<uint32>());
            } while (result->NextRow());
        return friends;
    }

    // The bots of the evening raids (CoaWorldRaidSim) of the last days.
    std::unordered_set<uint32> RecentRaiders(time_t now)
    {
        std::unordered_set<uint32> raiders;
        static bool const known = TableExists("coa_world_raid_sim");
        if (!known)
            return raiders;
        if (QueryResult result = CharacterDatabase.Query("SELECT DISTINCT `guid` FROM `coa_world_raid_sim` WHERE "
                                                         "`guid` > 0 AND `day` >= {}",
                                                         int64(now / DAY) - int64(Rules::RaidKeepDays)))
            do
                raiders.insert(result->Fetch()[0].Get<uint32>());
            while (result->NextRow());
        return raiders;
    }

    // The item levels a bot wears, added up (shirt and tabard left out).
    uint32 WornGear(Player* bot)
    {
        uint32 sum = 0;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            if (slot != EQUIPMENT_SLOT_BODY && slot != EQUIPMENT_SLOT_TABARD)
                if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                    sum += item->GetTemplate()->ItemLevel;
        return sum;
    }

    bool InArenaTeam(Player* bot)
    {
        for (uint8 slot = 0; slot < MAX_ARENA_SLOT; ++slot)
            if (bot->GetArenaTeamId(slot))
                return true;
        return false;
    }

    // The births: an account, then its ten characters, one step at a time.
    class Births
    {
    public:
        void Start()
        {
            CharacterDatabase.DirectExecute(
                "CREATE TABLE IF NOT EXISTS `coa_world_population_birth` (`account` INT UNSIGNED NOT NULL, "
                "`at` INT UNSIGNED NOT NULL, PRIMARY KEY (`account`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
            CharacterDatabase.DirectExecute(
                "CREATE TABLE IF NOT EXISTS `coa_world_population` (`at` INT UNSIGNED NOT NULL, "
                "`level_min` TINYINT UNSIGNED NOT NULL, `online` INT UNSIGNED NOT NULL, "
                "`offline` INT UNSIGNED NOT NULL, `made` INT UNSIGNED NOT NULL, "
                "PRIMARY KEY (`at`, `level_min`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
            _made = 0;
            _last = 0;
            if (QueryResult result = CharacterDatabase.Query(
                    "SELECT COUNT(c.`guid`), IFNULL(MAX(b.`at`), 0) FROM `coa_world_population_birth` b "
                    "LEFT JOIN `characters` c ON c.`account` = b.`account`"))
            {
                Field* fields = result->Fetch();
                _made = uint32(fields[0].Get<uint64>());
                _last = time_t(fields[1].Get<uint64>());
            }
            _loaded = true;
        }

        bool Loaded() const { return _loaded; }
        uint32 Made() const { return _made; }

        // A pass found 1-19 short: a birth starts when one is due.
        void Ask(uint32 lowOnline, uint32 lowReserve, uint32 lowFloor, time_t now)
        {
            if (!settings.births || _step != Step::Idle || lowOnline + lowReserve >= lowFloor)
                return;
            if (Rules::CapReached(_made, settings.maxBirths))
            {
                if (settings.maxBirths && !_capTold)
                    LOG_INFO("playerbots.coa", "CoA World population: {} characters made, the realm's cap ({}) is reached: "
                             "no more new bots (AiPlayerbot.CoaWorld.Population.MaxBirths)", _made, settings.maxBirths);
                _capTold = true;
                return;
            }
            if (!Rules::WantsBirth(lowOnline, lowReserve, lowFloor, _made, settings.maxBirths, now - _last,
                                   settings.birthMinutes))
                return;

            _classes = RandomPlayerbotFactory::CoaBirthClasses();
            if (_classes.empty())
                return;
            // The lowest free number of the bot accounts.
            std::string const& prefix = sPlayerbotAIConfig.randomBotAccountPrefix;
            std::vector<uint32> used;
            if (QueryResult result =
                    LoginDatabase.Query("SELECT `username` FROM `account` WHERE `username` LIKE '{}%'", prefix))
                do
                {
                    std::string const name = result->Fetch()[0].Get<std::string>();
                    uint32 number = 0;
                    char const* const end = name.data() + name.size();
                    if (name.size() > prefix.size())
                        if (auto [ptr, ec] = std::from_chars(name.data() + prefix.size(), end, number);
                            ec == std::errc() && ptr == end)
                            used.push_back(number);
                } while (result->NextRow());
            _name = prefix + std::to_string(Rules::FreeNumber(used));
            _last = now;  // a failure waits for the next turn too
            std::string password = _name;
            if (sPlayerbotAIConfig.randomBotRandomPassword)
            {
                password.clear();
                for (int i = 0; i < 10; ++i)
                    password += char(urand('!', 'z'));
            }
            if (sAccountMgr->CreateAccount(_name, password) != AOR_OK)
            {
                LOG_ERROR("playerbots.coa", "CoA World population: bot account {} not made", _name);
                return;
            }
            _tries = 0;
            _step = Step::Account;
        }

        void Update(uint32 diff)
        {
            _callbacks.ProcessReadyCallbacks();
            if (_step == Step::Idle || _step == Step::Names)
                return;
            _timer += diff;
            if (_timer < STEP_MS)
                return;
            _timer = 0;
            if (_step == Step::Account)
                WaitAccount();
            else
                MakeOne();
        }

    private:
        enum class Step { Idle, Account, Names, Characters };
        static constexpr uint32 STEP_MS = 3 * IN_MILLISECONDS;
        static constexpr uint32 MAX_TRIES = 40;

        // The account's row is written by the database thread: looked for until it is there.
        void WaitAccount()
        {
            _account = AccountMgr::GetId(_name);
            if (!_account)
            {
                if (++_tries < MAX_TRIES)
                    return;
                LOG_ERROR("playerbots.coa", "CoA World population: bot account {} not found after its creation", _name);
                _step = Step::Idle;
                return;
            }
            CharacterDatabase.Execute("REPLACE INTO `coa_world_population_birth` (`account`, `at`) VALUES ({}, {})",
                                      _account, uint32(_last));
            sRandomPlayerbotMgr.CoaAddLoginAccount(_account);
            _step = Step::Names;
            // The whole table against the characters: 0.3 s on a realm of 3 000, never on the world thread.
            _callbacks.AddCallback(
                CharacterDatabase
                    .AsyncQuery("SELECT n.`name`, n.`gender` FROM `playerbots_names` n LEFT JOIN `characters` c ON "
                                "c.`name` = n.`name` WHERE c.`guid` IS NULL ORDER BY RAND() LIMIT 2000")
                    .WithCallback([this](QueryResult result) { GotNames(result); }));
        }

        void GotNames(QueryResult result)
        {
            _names.clear();
            if (result)
                do
                {
                    Field* fields = result->Fetch();
                    std::string name = fields[0].Get<std::string>();
                    if (ObjectMgr::CheckPlayerName(name) == CHAR_NAME_SUCCESS)
                        _names[static_cast<RandomPlayerbotFactory::NameRaceAndGender>(fields[1].Get<uint8>())]
                            .push_back(std::move(name));
                } while (result->NextRow());
            _bornNow = 0;
            _tries = 0;
            _slowest = 0;
            std::shuffle(_classes.begin(), _classes.end(), std::mt19937(urand(0, 0x7FFFFFFF)));
            _step = Step::Characters;
        }

        void MakeOne()
        {
            // An empty list would send CreateRandomBot to its own query on this thread; a name taken since is dropped.
            std::size_t left = 0;
            for (auto& [kind, names] : _names)
            {
                std::erase_if(names, [](std::string const& n) { return !sCharacterCache->GetCharacterGuidByName(n).IsEmpty(); });
                left += names.size();
            }
            if (!left || _tries >= MAX_TRIES)
            {
                LOG_ERROR("playerbots.coa", "CoA World population: account {} stops at {} characters ({} names left)", _name,
                          _bornNow, left);
                Done();
                return;
            }
            uint8 const cls = _classes[_tries++ % _classes.size()];
            uint32 const start = getMSTime();
            if (RandomPlayerbotFactory::CoaCreateCharacter(_account, cls, _names))
            {
                ++_bornNow;
                ++_made;
            }
            _slowest = std::max(_slowest, GetMSTimeDiffToNow(start));
            if (_bornNow >= Rules::BirthBatch)
                Done();
        }

        void Done()
        {
            LOG_INFO("playerbots.coa", "CoA World population: {} new level 1 bots on account {} ({} made of {} at most, {} ms "
                     "for the slowest)", _bornNow, _name, _made, settings.maxBirths, _slowest);
            _names.clear();
            _step = Step::Idle;
        }

        QueryCallbackProcessor _callbacks;
        std::unordered_map<RandomPlayerbotFactory::NameRaceAndGender, std::vector<std::string>> _names;
        std::vector<uint8> _classes;
        std::string _name;
        Step _step = Step::Idle;
        time_t _last = 0;
        uint32 _timer = 0;
        uint32 _account = 0;
        uint32 _tries = 0;
        uint32 _bornNow = 0;
        uint32 _made = 0;
        uint32 _slowest = 0;
        bool _loaded = false;
        bool _capTold = false;
    };

    Births births;

    // The dashboard's chart: the rotation's characters by ten levels, once an hour.
    void WriteHistory(time_t now)
    {
        std::array<uint32, 7> online{}, offline{};
        auto slot = [](uint32 level) { return std::min<std::size_t>(level / 10, 6); };
        for (auto const& [guid, bot] : RandomBots())
            if (bot && bot->IsInWorld())
                ++online[slot(bot->GetLevel())];
        std::vector<uint32> const& accounts = sRandomPlayerbotMgr.CoaLoginAccounts();
        std::unordered_set<uint32> const loginAccounts(accounts.begin(), accounts.end());
        if (QueryResult result = CharacterDatabase.Query("SELECT `account`, `level` FROM `characters` WHERE `online` = 0"))
            do
            {
                Field* fields = result->Fetch();
                if (loginAccounts.contains(fields[0].Get<uint32>()))
                    ++offline[slot(fields[1].Get<uint8>())];
            } while (result->NextRow());
        std::string rows;
        for (std::size_t b = 0; b < online.size(); ++b)
            rows += Acore::StringFormat("{}({}, {}, {}, {}, {})", b ? ", " : "", uint32(now), b ? b * 10 : 1, online[b],
                                        offline[b], births.Made());
        CharacterDatabase.Execute("REPLACE INTO `coa_world_population` (`at`, `level_min`, `online`, `offline`, `made`) "
                                  "VALUES {}", rows);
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
        return Acore::StringFormat("{}/{}/{}/{}/{}/{}", c[0], c[1], c[2], c[3], c[4], c[5]);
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
        Rules::Counts const floors = TheFloors();
        bool missing = false;
        for (std::size_t b = 0; b < Rules::LevelingBands; ++b)
            missing = missing || online[b] < floors[b];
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
                if (online[b] < floors[b])
                    need += std::min(floors[b] - online[b], reserve[b]);
            births.Ask(online[0], reserve[0], floors[0], now);
        }
        if (!need && !dueTotal)
            return;

        uint32 const topKeep = Rules::TopKeepLevel(levels, settings.topKeepPct);
        std::unordered_set<uint32> const realGuilds = RealPlayerGuilds();
        std::unordered_set<uint32> const friends = FriendsOfPlayers();
        std::unordered_set<uint32> const raiders = RecentRaiders(now);
        std::unordered_map<uint32, uint32> gear;  // of the level 60 bots online
        std::vector<uint32> gears;
        for (auto const& [guid, bot] : RandomBots())
            if (bot && bot->IsInWorld() && bot->GetLevel() >= 60)
                gears.push_back(gear[guid.GetCounter()] = WornGear(bot));
        uint32 const topGear = Rules::KeepFrom(std::move(gears), settings.top60KeepPct);

        std::array<std::vector<Player*>, Rules::Bands> candidates;
        Rules::Counts spare{};
        {
            std::lock_guard<std::mutex> guard(timesLock);
            for (auto const& [guid, bot] : RandomBots())
            {
                if (!bot || !bot->IsInWorld())
                    continue;
                uint32 const id = guid.GetCounter();
                PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
                if (!botAI)
                    continue;
                Rules::Ties ties;
                ties.busy = botAI->GetMaster() || bot->GetGroup() || bot->InBattleground() || bot->InArena() ||
                            bot->InBattlegroundQueue() || bot->IsInCombat() || !IsFreeBot(bot) || IsHeld(id);
                ties.nearPlayer = !ties.busy && botAI->HasPlayerNearby(150.0f);
                ties.friendOfPlayer = friends.contains(id);
                ties.playerGuild = bot->GetGuildId() && realGuilds.contains(bot->GetGuildId());
                ties.arenaTeam = InArenaTeam(bot);
                ties.recentLogin = RecentLogin(id, now);
                ties.recentRaid = raiders.contains(id);
                ties.exalted = bot->GetReputationMgr().GetExaltedFactionCount() > 0;
                ties.level = bot->GetLevel();
                if (auto itr = gear.find(id); itr != gear.end())
                    ties.gear = itr->second;
                if (!Rules::MayRest(ties, topKeep, topGear))
                    continue;
                std::size_t const band = Rules::BandOf(ties.level);
                candidates[band].push_back(bot);
                ++spare[band];
            }
        }

        // The floors first; the turns only in a pass with none to fill, one a minute.
        Rules::Counts plan{};
        if (need)
            plan = Rules::PlanPass(online, reserve, spare, floors, settings.swapPerMinute * settings.checkMinutes);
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
            uint32 const take = std::min({ after[b] < floors[b] ? floors[b] - after[b] : 0u, reserve[b], logins });
            after[b] += take;
            logins -= take;
        }
        LOG_INFO("playerbots.coa", "CoA World population: online by band (1-19/20-29/30-39/40-49/50-59/60) {} -> {} "
                 "(floors {}), {} sent offline, {} back in turn, offline reserve {}", Line(online), Line(after), Line(floors),
                 sent, turned, Line(reserve));
    }

    void LoadSettings()
    {
        auto key = [](char const* name) { return std::string(PREFIX) + name; };
        settings.on = sConfigMgr->GetOption<bool>(key("Enable"), false, false) && sPlayerbotAIConfig.coaSelfFound;
        settings.lowLevelPct =
            Rules::ClampLowLevelPct(sConfigMgr->GetOption<uint32>(key("LowLevelPct"), Rules::LowLevelPct, false));
        settings.top60KeepPct =
            Rules::ClampTop60KeepPct(sConfigMgr->GetOption<uint32>(key("Top60KeepPct"), Rules::Top60KeepPct, false));
        settings.maxBirths = sConfigMgr->GetOption<uint32>(key("MaxBirths"), Rules::MaxBirths, false);
        settings.birthMinutes =
            Rules::ClampBirthMinutes(sConfigMgr->GetOption<uint32>(key("BirthMinutes"), Rules::BirthMinutes, false));
        settings.floorPct = Rules::ClampFloorPct(sConfigMgr->GetOption<uint32>(key("FloorPct"), Rules::FloorPct, false));
        settings.topKeepPct =
            Rules::ClampTopKeepPct(sConfigMgr->GetOption<uint32>(key("TopKeepPct"), Rules::TopKeepPct, false));
        settings.swapPerMinute =
            Rules::ClampSwapPerMinute(sConfigMgr->GetOption<uint32>(key("SwapPerMinute"), Rules::SwapPerMinute, false));
        settings.checkMinutes =
            Rules::ClampCheckMinutes(sConfigMgr->GetOption<uint32>(key("CheckMinutes"), Rules::CheckMinutes, false));
        // A new bot keeps its level at its first login only while every level it could be given is self-found
        // (RandomPlayerbotMgr::RandomizeFirst), and is of use here only if it starts low.
        uint32 const top = std::min(sPlayerbotAIConfig.randomBotMaxLevel, sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL));
        settings.births = settings.on && settings.maxBirths && sPlayerbotAIConfig.coaSelfFoundMaxLevel >= top &&
                          sWorld->getIntConfig(CONFIG_START_PLAYER_LEVEL) < 10;
        if (settings.on && settings.maxBirths && !settings.births)
            LOG_INFO("playerbots.coa", "CoA World population: no new bots: CoaSelfFoundMaxLevel is below RandomBotMaxLevel, or "
                     "StartPlayerLevel is 10 or more");
        if (settings.on && !births.Loaded())
            births.Start();
    }
}

std::vector<std::size_t> CoaWorldPopulationLoginOrder(std::vector<uint32> const& levels,
                                                      std::vector<uint32> const& guids)
{
    if (!settings.on || (!settings.floorPct && !settings.lowLevelPct) || levels.empty())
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
    return Rules::LoginOrder(levels, recent, online, TheFloors(), back);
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
        if (!settings.on)
            return;
        births.Update(diff);
        _history += diff;
        if (_history >= HOUR * IN_MILLISECONDS)
        {
            _history = 0;
            WriteHistory(time(nullptr));
        }
        if ((!settings.floorPct && !settings.lowLevelPct) || !settings.swapPerMinute)
            return;
        _timer += diff;
        if (_timer < settings.checkMinutes * MINUTE * IN_MILLISECONDS)
            return;
        _timer = 0;
        Pass();
    }

private:
    uint32 _timer = 0;
    uint32 _history = HOUR * IN_MILLISECONDS - 10 * MINUTE * IN_MILLISECONDS;  // first row 10 minutes after the start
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
