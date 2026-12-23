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
 * minutes only when no other character can be. None is deleted. Several characters of a bot account may be online at
 * once (RandomPlayerbotMgr's login checks the character, not its account).
 *
 * Rerolls (Population.Rerolls, which turns all of the above on too): the realm's low level characters run out, so
 * an ordinary level 60 bot starts a new level 1 character on its own account, as a player would.
 *  - 1-19 is one band and keeps LowLevelPct online. While it has fewer characters, online and offline, a new one is
 *    made, one a pass at most, RerollsPerDayPct of MaxRandomBots a day at most. Its level 60 goes offline at the next
 *    pass if it still may, the new one logs in; the level 60 comes back in turn.
 *  - under level 20 it gains experience at RerollXpRateBelow20 in place of AiPlayerbot.RandomBotXPRate;
 *  - the end is the places of the accounts, the server's CharactersPerAccount (RerollsPerAccount: fewer), or
 *    MaxRerolls in all.
 *  - to make room the ordinary level 60 bots go offline first. Also kept online: the bots of an arena team, of an
 *    evening raid of the last 7 days, exalted with a faction, the Top60KeepPct best geared level 60 bots online, and
 *    the friends of a player who is offline.
 *  - the names are read by an asynchronous query (0.3 s on a realm of 3000), the character is made on the world
 *    thread as the core makes a player's. characters.coa_world_population_reroll keeps who made whom;
 *    characters.coa_world_population the bots by ten levels, once an hour (the dashboard's chart).
 * Recycling (Population.RecycleRerolls): when no free bot's account has a place left, or MaxRerolls is reached, one
 * reroll grown to 60 is deleted for the next one, RecyclePerDayPct of MaxRandomBots a day at most.
 *  - only a character with a row of its own in coa_world_population_reroll, on the account of that row and created
 *    at its time: never one from before the rerolls (the bot's main);
 *  - never one linked to a real player, now or before: `tied` in that table is set for good by a group, a trade, a
 *    mail or an auction sold either way (hooks), a guild or a friend list (every 5 minutes), a memory or a trust of the bot's; also by exalted. A
 *    real player seen while nobody watched (rerolls off for a time) ties them all;
 *  - nor one online, held, lent, grouped, leading a guild, in an arena team, in a recent evening raid, with an
 *    auction, among the best geared, or played less than RecycleHoursAt60 at 60;
 *  - the plainest first (Rules::RecycleOrder), deleted as the core deletes a character from the client's list
 *    (Player::DeleteFromDB, CharDelete.Method). What the core and the module leave under its guid goes later, once
 *    its row in `characters` is gone (Sweep).
 * Rerolls: the one switch of all this. -1 is by itself on a self-found realm (Rules::RerollsByThemselves), to 60 or to
 * 59; never on any other realm.
 * Rerolls = 0: none of this, no character made, nothing written.
 * One line a pass in playerbots.coa: bots online by band before and after the pass, the floors, the bots sent off.
 * World thread. Config: AiPlayerbot.CoaWorld.Population.*, no effect off a self-found realm.
 */

#include "CoaBotRaces.h"
#include "CoaWorldBots.h"
#include "CoaWorldPopulationRules.h"

#include "ArenaTeamMgr.h"
#include "AsyncCallbackProcessor.h"
#include "AuctionHouseMgr.h"
#include "CalendarMgr.h"
#include "CharacterCache.h"
#include "CoaAuctionHouseBot.h"
#include "CoaBotLoan.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Group.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Item.h"
#include "Log.h"
#include "Mail.h"
#include "ObjectAccessor.h"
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
#include "SocialMgr.h"
#include "StringFormat.h"
#include "Timer.h"
#include "World.h"
#include "WorldSession.h"
#include "WorldSessionMgr.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <ctime>
#include <deque>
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
        bool on = false;       // Enable or Rerolls, and a self-found realm
        bool rerolls = false;  // Rerolls, and a self-found realm
        bool create = false;   // rerolls, and a new bot stays at level 1 here
        uint32 floorPct = Rules::FloorPct;
        uint32 topKeepPct = Rules::TopKeepPct;
        uint32 lowLevelPct = Rules::LowLevelPct;
        uint32 top60KeepPct = Rules::Top60KeepPct;
        uint32 rerollsPerDayPct = Rules::RerollsPerDayPct;
        uint32 rerollsPerAccount = 0;
        int32 maxRerolls = Rules::MaxRerolls;
        bool recycle = false;  // RecycleRerolls, with the rerolls on
        uint32 recyclePerDayPct = Rules::RecyclePerDayPct;
        float xpRateBelow20 = 1.0f;  // 0: the bots' own rate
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

    std::size_t BandOf(uint32 level) { return Rules::BandOf(level, settings.rerolls); }

    Rules::Counts TheFloors()
    {
        return Rules::Floors(sPlayerbotAIConfig.maxRandomBots, settings.floorPct, settings.rerolls, settings.lowLevelPct);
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
        // Three teams, slots 0 to 2: MAX_ARENA_SLOT is 4 and slot 3 reads the honor points.
        for (uint8 slot = 0; slot < 3; ++slot)
            if (bot->GetArenaTeamId(slot))
                return true;
        return false;
    }

    std::unordered_map<uint32, std::int64_t> topGearAt;  // level 60 bot -> last pass it was among the best geared

    // The living rerolls, read by the map threads too (XP, links with real players). The mark of a bot born of a reroll is its row in
    // coa_world_population_reroll, with its account.
    struct Reroll
    {
        uint32 account = 0;
        bool tied = false;  // linked to a real player, now or before: never deleted
    };
    std::mutex livingLock;
    std::unordered_map<uint32, Reroll> living;
    std::atomic<bool> anyLiving = false;  // the hooks' first look

    // A character that is not a random bot's: a real player's, an alt bot's, a service account's.
    bool IsPlayersGuid(ObjectGuid guid)
    {
        uint32 const account = sCharacterCache->GetCharacterAccountIdByGuid(guid);
        return !account || !sPlayerbotAIConfig.IsInRandomAccountList(account);
    }

    // For good. Any thread.
    void Tie(uint32 guid)
    {
        {
            std::lock_guard<std::mutex> guard(livingLock);
            auto itr = living.find(guid);
            if (itr == living.end() || itr->second.tied)
                return;
            itr->second.tied = true;
        }
        CharacterDatabase.Execute("UPDATE `coa_world_population_reroll` SET `tied` = 1 WHERE `guid` = {}", guid);
    }

    // The two met: if one is a real player's, the other is tied.
    void Met(ObjectGuid a, ObjectGuid b)
    {
        if (!anyLiving)
            return;
        if (IsPlayersGuid(a))
            Tie(b.GetCounter());
        if (IsPlayersGuid(b))
            Tie(a.GetCounter());
    }

    std::unordered_set<uint32> RealPlayerGuilds();

    // The rerolls: one new character at a time, on the account of the level 60 bot chosen by the pass.
    class Rerolls
    {
    public:
        void Start()
        {
            CharacterDatabase.DirectExecute(
                "CREATE TABLE IF NOT EXISTS `coa_world_population_reroll` (`guid` INT UNSIGNED NOT NULL, "
                "`parent` INT UNSIGNED NOT NULL, `account` INT UNSIGNED NOT NULL, `at` INT UNSIGNED NOT NULL, "
                "`tied` TINYINT UNSIGNED NOT NULL DEFAULT 0, `retired` INT UNSIGNED NOT NULL DEFAULT 0, "
                "`cleaned` TINYINT UNSIGNED NOT NULL DEFAULT 0, PRIMARY KEY (`guid`), KEY `account` (`account`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
            CharacterDatabase.DirectExecute(
                "CREATE TABLE IF NOT EXISTS `coa_world_population` (`at` INT UNSIGNED NOT NULL, "
                "`level_min` TINYINT UNSIGNED NOT NULL, `online` INT UNSIGNED NOT NULL, "
                "`offline` INT UNSIGNED NOT NULL, `made` INT UNSIGNED NOT NULL, "
                "`recycled` INT UNSIGNED NOT NULL DEFAULT 0, PRIMARY KEY (`at`, `level_min`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
            if (QueryResult result = CharacterDatabase.Query(
                    "SELECT r.`guid`, r.`account`, r.`at`, r.`tied`, r.`retired`, r.`cleaned`, c.`guid` FROM `coa_world_population_reroll` r "
                    "LEFT JOIN `characters` c ON c.`guid` = r.`guid` AND c.`account` = r.`account` AND "
                    "ABS(CAST(UNIX_TIMESTAMP(c.`creation_date`) AS SIGNED) - CAST(r.`at` AS SIGNED)) <= 3600 ORDER BY r.`retired`"))
            {
                std::lock_guard<std::mutex> guard(livingLock);
                do
                {
                    Field* fields = result->Fetch();
                    uint32 const guid = fields[0].Get<uint32>();
                    uint32 const account = fields[1].Get<uint32>();
                    time_t const at = fields[2].Get<uint32>();
                    if (!guid)  // the last time the links were watched
                    {
                        _watched = at;
                        continue;
                    }
                    ++_made;
                    _last = std::max(_last, at);
                    if (time_t const retired = fields[4].Get<uint32>())
                    {
                        ++_recycled;
                        _recycledAt.push_back(retired);
                        _unclean += !fields[5].Get<uint8>();
                        continue;
                    }
                    // Its character was deleted by someone else; the guid may be another one's by now.
                    if (fields[6].IsNull())
                        continue;
                    living[guid] = { account, fields[3].Get<uint8>() != 0 };
                    ++_alive;
                    ++_perAccount[account];
                } while (result->NextRow());
                anyLiving = !living.empty();
            }
            _loaded = true;
        }

        bool Loaded() const { return _loaded; }
        uint32 Made() const { return _made; }
        uint32 Recycled() const { return _recycled; }

        // As many rerolls as MaxRerolls allows exist.
        bool AtLimit() const
        {
            uint32 const limit = Rules::RerollLimit(settings.maxRerolls, sPlayerbotAIConfig.maxRandomBots);
            return limit && _alive >= limit;
        }

        bool Due(uint32 lowOnline, uint32 lowReserve, uint32 lowFloor, time_t now)
        {
            bool const capped = AtLimit() && !settings.recycle;
            if (capped && !_cappedTold)
                LOG_INFO("playerbots.coa", "CoA World population: {} rerolls made, the limit (Population.MaxRerolls {}): no more "
                         "new bots", _made, settings.maxRerolls);
            _cappedTold = capped;
            if (capped)
                return false;
            return settings.create && _loaded && _step == Step::Idle && now >= _retryAt &&
                   Rules::WantsReroll(lowOnline, lowReserve, lowFloor, now - _last,
                                      Rules::RerollSeconds(sPlayerbotAIConfig.maxRandomBots, settings.rerollsPerDayPct));
        }

        // The free places of each account of the rotation (one query a reroll, on the characters' account index).
        std::unordered_map<uint32, uint32> Places()
        {
            std::unordered_map<uint32, uint32> places;
            std::vector<uint32> const& accounts = sRandomPlayerbotMgr.CoaLoginAccounts();
            std::unordered_set<uint32> const loginAccounts(accounts.begin(), accounts.end());
            uint32 const limit = sWorld->getIntConfig(CONFIG_CHARACTERS_PER_ACCOUNT);
            uint32 total = 0;
            if (QueryResult result = CharacterDatabase.Query("SELECT `account`, COUNT(*) FROM `characters` GROUP BY `account`"))
                do
                {
                    Field* fields = result->Fetch();
                    uint32 const account = fields[0].Get<uint32>();
                    if (!loginAccounts.contains(account))
                        continue;
                    auto itr = _perAccount.find(account);
                    uint32 const free = Rules::FreePlaces(uint32(fields[1].Get<uint64>()),
                                                          itr == _perAccount.end() ? 0 : itr->second, limit,
                                                          settings.rerollsPerAccount);
                    if (free)
                        places[account] = free;
                    total += free;
                } while (result->NextRow());
            if (!total && !_fullTold && !settings.recycle)
                LOG_INFO("playerbots.coa", "CoA World population: {} rerolls made, no place left on the bot accounts "
                         "(CharactersPerAccount {}, Population.RerollsPerAccount {}): no more new bots", _made, limit,
                         settings.rerollsPerAccount);
            _fullTold = !total;
            _places = total;
            return places;
        }

        void Begin(uint32 parent, uint32 account, time_t now)
        {
            _parent = parent;
            _account = account;
            _last = now;  // a failure waits for the next one's time too
            _tries = 0;
            _step = Step::Make;
        }

        // No free place, or no bot free to start one: the pass and its queries are not run again for this alone.
        void Postpone(time_t now, bool full) { _retryAt = now + (full ? HOUR : 15 * MINUTE); }

        // The level 60 bot whose new character waits: first to go offline, if it still may.
        bool Yields(uint32 guid) const { return _yields.contains(guid); }
        void Yielded(uint32 guid) { _yields.erase(guid); }

        void Update()
        {
            _callbacks.ProcessReadyCallbacks();
            if (_step == Step::Make)
                Make();
            else if (_step == Step::Recycle)
                Recycle();
        }

        // Every WatchSeconds with the rerolls on, the recycling on or not: the links with real players, for good.
        void Watch(time_t now)
        {
            if (!_loaded)
                return;
            if (anyLiving && _watched && now - _watched > 2 * Rules::WatchSeconds && PlayerSeenSince(_watched))
            {
                {
                    std::lock_guard<std::mutex> guard(livingLock);
                    for (auto& [guid, reroll] : living)
                        reroll.tied = true;
                }
                CharacterDatabase.DirectExecute("UPDATE `coa_world_population_reroll` SET `tied` = 1 WHERE `guid` > 0");
                LOG_INFO("playerbots.coa", "CoA World population: real players were on while the rerolls were off: none of "
                         "the characters made so far will be recycled");
            }
            _watched = now;
            CharacterDatabase.Execute("REPLACE INTO `coa_world_population_reroll` (`guid`, `parent`, `account`, `at`) "
                                      "VALUES (0, 0, 0, {})", uint32(now));
            if (!anyLiving)
                return;
            for (uint32 guid : FriendsOfPlayers())
                Tie(guid);
            std::unordered_set<uint32> const guilds = RealPlayerGuilds();
            std::vector<uint32> members;
            {
                std::lock_guard<std::mutex> guard(livingLock);
                for (auto const& [guid, reroll] : living)
                    if (uint32 const guild = sCharacterCache->GetCharacterGuildIdByGuid(ObjectGuid::Create<HighGuid::Player>(guid));
                        guild && guilds.contains(guild))
                        members.push_back(guid);
            }
            for (uint32 guid : members)
                Tie(guid);
            if (_unclean)
                Sweep(now);
        }

        // Room for a new character: one reroll of these accounts (empty: of any) grown to 60 is to be deleted.
        void AskRecycle(std::unordered_set<uint32> accounts, uint32 topGear, time_t now)
        {
            while (!_recycledAt.empty() && now - _recycledAt.front() >= DAY)
                _recycledAt.pop_front();
            if (_recycledAt.size() >= Rules::RecyclesPerDay(sPlayerbotAIConfig.maxRandomBots, settings.recyclePerDayPct))
            {
                Postpone(now, true);
                return;
            }
            _step = Step::Choosing;
            _callbacks.AddCallback(
                CharacterDatabase
                    .AsyncQuery(Acore::StringFormat(
                        "SELECT c.`guid`, c.`account`, c.`level`, c.`totaltime`, c.`leveltime`, i.`itemEntry`, v.`slot` "
                        "FROM `coa_world_population_reroll` r JOIN `characters` c ON c.`guid` = r.`guid` AND c.`account` = r.`account` "
                        "LEFT JOIN `character_inventory` v ON v.`guid` = c.`guid` AND v.`bag` = 0 AND v.`slot` < {} "
                        "LEFT JOIN `item_instance` i ON i.`guid` = v.`item` "
                        "WHERE r.`guid` > 0 AND r.`tied` = 0 AND r.`retired` = 0 AND c.`online` = 0 AND c.`level` >= 60 "
                        "AND c.`deleteDate` IS NULL AND c.`logout_time` < {} "
                        "AND ABS(CAST(UNIX_TIMESTAMP(c.`creation_date`) AS SIGNED) - CAST(r.`at` AS SIGNED)) <= 3600 "
                        "AND NOT EXISTS (SELECT 1 FROM `arena_team_member` a WHERE a.`guid` = c.`guid`) "
                        "AND NOT EXISTS (SELECT 1 FROM `guild` g WHERE g.`leaderguid` = c.`guid`) "
                        "AND c.`guid` NOT IN (SELECT h.`itemowner` FROM `auctionhouse` h WHERE h.`itemowner` IS NOT NULL) "
                        "AND c.`guid` NOT IN (SELECT h.`buyguid` FROM `auctionhouse` h WHERE h.`buyguid` IS NOT NULL)",
                        uint32(EQUIPMENT_SLOT_END), uint32(now - HOUR)))
                    .WithCallback([this, accounts = std::move(accounts), topGear](QueryResult result)
                                  { Choose(accounts, topGear, std::move(result)); }));
        }

    private:
        enum class Step { Idle, Names, Make, Choosing, Recycle };
        static constexpr std::size_t MAX_CHOICES = 5;

        // A real player's character was in the world after `since`, or is.
        static bool PlayerSeenSince(time_t since)
        {
            for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
                if (player && player->GetSession() && IsPlayersGuid(player->GetGUID()))
                    return true;
            if (QueryResult result = CharacterDatabase.Query("SELECT `account`, `logout_time` FROM `characters` WHERE "
                                                             "`logout_time` > {}", uint32(since)))
                do
                {
                    Field* fields = result->Fetch();
                    if (!sPlayerbotAIConfig.IsInRandomAccountList(fields[0].Get<uint32>()) &&
                        Rules::Unwatched(since, fields[1].Get<uint32>()))
                        return true;
                } while (result->NextRow());
            return false;
        }

        // Not in the world nor about to be, and nothing holds it.
        static bool InUse(uint32 guid, uint32 account)
        {
            ObjectGuid const full = ObjectGuid::Create<HighGuid::Player>(guid);
            CharacterCacheEntry const* cache = sCharacterCache->GetCharacterCacheByGuid(full);
            if (!cache || cache->AccountId != account || ObjectAccessor::FindConnectedPlayer(full) ||
                sWorldSessionMgr->FindOfflineSessionForCharacterGUID(guid) || sRandomPlayerbotMgr.CoaIsBotActive(guid) ||
                IsHeld(guid) || CoaBotLoan::IsWorldBotLent(full) || sGuildMgr->GetGuildByLeader(full) ||
                sArenaTeamMgr->GetArenaTeamByCaptain(full) || !sCharacterCache->GetCharacterGroupGuidByGuid(full).IsEmpty())
                return true;
            std::lock_guard<std::mutex> guard(timesLock);
            return returning.contains(guid);
        }

        // The bot remembers a player, trusts one, crafts for one, or holds a realm first: tables of the playerbots
        // database, each read only if it exists.
        static bool Remembered(uint32 guid)
        {
            static std::vector<std::pair<char const*, char const*>> const tables = Existing(
                PlayerbotsDatabase, { { "playerbots_coa_mind_memory", "bot" }, { "playerbots_coa_trust", "bot" },
                                      { "coa_economy_orders", "bot" }, { "coa_world_server_first", "guid" } });
            for (auto const& [table, column] : tables)
                if (PlayerbotsDatabase.Query("SELECT 1 FROM `{}` WHERE `{}` = {} LIMIT 1", table, column, guid))
                    return true;
            return false;
        }

        template <typename Pool>
        static std::vector<std::pair<char const*, char const*>> Existing(Pool& database,
                                                                         std::vector<std::pair<char const*, char const*>> all)
        {
            std::erase_if(all, [&database](auto const& t) {
                return !database.Query("SELECT 1 FROM information_schema.columns WHERE table_schema = DATABASE() AND "
                                       "table_name = '{}' AND column_name = '{}'", t.first, t.second);
            });
            return all;
        }

        // The rerolls that may be deleted, the plainest first.
        void Choose(std::unordered_set<uint32> const& accounts, uint32 topGear, QueryResult result)
        {
            time_t const now = time(nullptr);
            _choices.clear();
            _topGear = topGear;
            std::unordered_map<uint32, Rules::Recyclable> rows;
            if (result)
            {
                std::unordered_set<uint32> const raiders = RecentRaiders(now);
                do
                {
                    Field* fields = result->Fetch();
                    uint32 const guid = fields[0].Get<uint32>();
                    uint32 const account = fields[1].Get<uint32>();
                    if (!accounts.empty() && !accounts.contains(account))
                        continue;
                    auto [itr, fresh] = rows.try_emplace(guid);
                    Rules::Recyclable& r = itr->second;
                    if (fresh)
                    {
                        r.guid = guid;
                        r.level = fields[2].Get<uint8>();
                        r.played = fields[3].Get<uint32>();
                        r.at60 = fields[4].Get<uint32>();
                        r.inUse = raiders.contains(guid) || Yields(guid) || InUse(guid, account);
                        std::lock_guard<std::mutex> guard(livingLock);
                        auto known = living.find(guid);
                        r.born = known != living.end() && known->second.account == account;
                        r.linked = !r.born || known->second.tied;
                    }
                    if (fields[5].IsNull() || fields[6].Get<uint8>() == EQUIPMENT_SLOT_BODY ||
                        fields[6].Get<uint8>() == EQUIPMENT_SLOT_TABARD)
                        continue;
                    if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(fields[5].Get<uint32>()))
                        r.gear += proto->ItemLevel;
                } while (result->NextRow());
            }
            std::vector<Rules::Recyclable> all;
            for (auto const& [guid, r] : rows)
                all.push_back(r);
            _choices = Rules::RecycleOrder(std::move(all), topGear);
            if (_choices.size() > MAX_CHOICES)
                _choices.resize(MAX_CHOICES);
            std::reverse(_choices.begin(), _choices.end());  // taken from the back
            if (_choices.empty())
            {
                if (!_noneTold)
                    LOG_INFO("playerbots.coa", "CoA World population: no reroll may be recycled now, no new bot until one may");
                _noneTold = true;
                Postpone(now, false);
                _step = Step::Idle;
                return;
            }
            _noneTold = false;
            _step = Step::Recycle;
        }

        // One an update at most: everything is looked at again right before.
        void Recycle()
        {
            time_t const now = time(nullptr);
            if (_choices.empty() || !settings.recycle)
            {
                _choices.clear();
                Postpone(now, false);
                _step = Step::Idle;
                return;
            }
            Rules::Recyclable const r = _choices.back();
            _choices.pop_back();
            uint32 account = 0;
            {
                std::lock_guard<std::mutex> guard(livingLock);
                auto itr = living.find(r.guid);
                if (itr == living.end() || itr->second.tied)
                    return;
                account = itr->second.account;
            }
            ObjectGuid const full = ObjectGuid::Create<HighGuid::Player>(r.guid);
            if (!sPlayerbotAIConfig.IsInRandomAccountList(account) || InUse(r.guid, account))
                return;
            QueryResult still = CharacterDatabase.Query(
                "SELECT 1 FROM `characters` WHERE `guid` = {} AND `account` = {} AND `online` = 0 AND `level` >= 60", r.guid, account);
            if (!still)
                return;
            bool linked = Remembered(r.guid);
            if (uint32 const guild = sCharacterCache->GetCharacterGuildIdByGuid(full))
                linked = linked || RealPlayerGuilds().contains(guild);
            if (!linked)
                if (QueryResult result = CharacterDatabase.Query(
                        "SELECT o.`account` FROM `mail` m JOIN `characters` o ON o.`guid` = m.`sender` WHERE m.`receiver` = {} AND "
                        "m.`messageType` = 0 UNION SELECT o.`account` FROM `character_social` s JOIN `characters` o ON o.`guid` = s.`guid` "
                        "WHERE s.`friend` = {}", r.guid, r.guid))
                    do
                        linked = linked || !sPlayerbotAIConfig.IsInRandomAccountList(result->Fetch()[0].Get<uint32>());
                    while (result->NextRow());
            if (linked)
            {
                Tie(r.guid);
                return;
            }
            {
                // Out of the living ones under the lock: a link noted by a map thread until here still saves it.
                std::lock_guard<std::mutex> guard(livingLock);
                auto itr = living.find(r.guid);
                if (itr == living.end() || itr->second.tied)
                    return;
                living.erase(itr);
                anyLiving = !living.empty();
            }
            _choices.clear();
            _step = Step::Idle;

            uint32 const start = getMSTime();
            std::string name;
            sCharacterCache->GetCharacterNameByGuid(full, name);
            // The mark first and at once: after a crash in between, the character stays and is never chosen again.
            CharacterDatabase.DirectExecute("UPDATE `coa_world_population_reroll` SET `retired` = {} WHERE `guid` = {}",
                                            uint32(now), r.guid);
            // As WorldSession::HandleCharDeleteOpcode.
            sScriptMgr->OnPlayerDelete(full, account);
            sCalendarMgr->RemoveAllPlayerEventsAndInvites(full);
            Player::DeleteFromDB(r.guid, account, true, false);
            sRandomPlayerbotMgr.CoaForgetBot(r.guid);
            topGearAt.erase(r.guid);
            {
                std::lock_guard<std::mutex> guard(timesLock);
                hibernating.erase(r.guid);
                loggedInAt.erase(r.guid);
            }
            if (auto itr = _perAccount.find(account); itr != _perAccount.end() && itr->second)
                --itr->second;
            _alive -= _alive ? 1 : 0;
            ++_recycled;
            ++_unclean;
            _recycledAt.push_back(now);
            _retryAt = 0;
            LOG_INFO("playerbots.coa", "CoA World population: reroll {} ({}, account {}) deleted for a new one: gear {} (kept from "
                     "{}), {} hours played, {} at 60; {} recycled in all, {} ms", name, r.guid, account, r.gear, _topGear,
                     r.played / HOUR, r.at60 / HOUR, _recycled, GetMSTimeDiffToNow(start));
        }

        // What stays under the guid of a deleted reroll, in the tables neither the core nor their module clears: only
        // once its row in `characters` is gone (with CharDelete.Method 1, after CharDelete.KeepDays).
        void Sweep(time_t now)
        {
            _callbacks.AddCallback(
                CharacterDatabase
                    .AsyncQuery(Acore::StringFormat(
                        "SELECT r.`guid` FROM `coa_world_population_reroll` r LEFT JOIN `characters` c ON c.`guid` = r.`guid` WHERE "
                        "r.`guid` > 0 AND r.`retired` BETWEEN 1 AND {} AND r.`cleaned` = 0 AND c.`guid` IS NULL ORDER BY r.`retired` LIMIT 5",
                        uint32(now - Rules::WatchSeconds)))
                    .WithCallback([this](QueryResult result)
                    {
                        if (!result)
                            return;
                        static auto const characters = Existing(CharacterDatabase,
                            { { "recovery_item_snapshot", "owner_guid" }, { "character_worldforged_loot", "guid" },
                              { "character_achievement_offline_updates", "guid" }, { "coa_character_condition", "guid" },
                              { "coa_item_origin", "owner" }, { "coa_item_event", "owner" }, { "coa_formula_event", "owner" },
                              { "coa_world_sim_daily", "guid" }, { "coa_world_raid_sim", "guid" } });
                        static auto const playerbots = Existing(PlayerbotsDatabase,
                            { { "playerbots_coa_soul", "bot_guid" }, { "playerbots_db_store", "guid" },
                              { "playerbots_preferred_mounts", "guid" }, { "playerbots_coa_starter_weapon", "bot" },
                              { "playerbots_coa_mind_alt_rp", "guid" } });
                        do
                        {
                            uint32 const guid = result->Fetch()[0].Get<uint32>();
                            for (auto const& [table, column] : characters)
                                CharacterDatabase.Execute("DELETE FROM `{}` WHERE `{}` = {}", table, column, guid);
                            for (auto const& [table, column] : playerbots)
                                PlayerbotsDatabase.Execute("DELETE FROM `{}` WHERE `{}` = {}", table, column, guid);
                            CharacterDatabase.Execute("UPDATE `coa_world_population_reroll` SET `cleaned` = 1 WHERE `guid` = {}", guid);
                            _unclean -= _unclean ? 1 : 0;
                        } while (result->NextRow());
                    }));
        }
        static constexpr uint32 MAX_TRIES = 5;

        void AskNames()
        {
            _step = Step::Names;
            _callbacks.AddCallback(
                CharacterDatabase
                    .AsyncQuery("SELECT n.`name`, n.`gender` FROM `playerbots_names` n LEFT JOIN `characters` c ON "
                                "c.`name` = n.`name` WHERE c.`guid` IS NULL ORDER BY RAND() LIMIT 2000")
                    .WithCallback([this](QueryResult result)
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
                        _step = Step::Make;
                    }));
        }

        // One try an update.
        void Make()
        {
            // An empty list would send CreateRandomBot to its own query on this thread; a name taken since is dropped.
            std::size_t left = 0;
            for (auto& [kind, names] : _names)
            {
                std::erase_if(names, [](std::string const& n) { return !sCharacterCache->GetCharacterGuidByName(n).IsEmpty(); });
                left += names.size();
            }
            if (_tries >= MAX_TRIES)
            {
                LOG_ERROR("playerbots.coa", "CoA World population: no new character made on account {}, {} names left",
                          _account, left);
                _names.clear();  // read again next time
                _step = Step::Idle;
                return;
            }
            ++_tries;
            if (left < 500)
            {
                if (_tries == 1)
                {
                    AskNames();
                    return;
                }
                if (!left)
                    return;
            }
            std::vector<uint8> const classes = RandomPlayerbotFactory::CoaBirthClasses();
            if (classes.empty())
                return;
            uint32 const start = getMSTime();
            uint32 const guid = RandomPlayerbotFactory::CoaCreateCharacter(
                _account, classes[urand(0, uint32(classes.size()) - 1)], _names);
            if (!guid)
                return;
            // REPLACE: after a restart the core may give the guid of a deleted character again.
            CharacterDatabase.Execute("REPLACE INTO `coa_world_population_reroll` (`guid`, `parent`, `account`, `at`) "
                                      "VALUES ({}, {}, {}, {})", guid, _parent, _account, uint32(_last));
            {
                std::lock_guard<std::mutex> guard(livingLock);
                living[guid] = { _account };
                anyLiving = true;
            }
            ++_perAccount[_account];
            ++_made;
            ++_alive;
            _yields.insert(_parent);
            LOG_INFO("playerbots.coa", "CoA World population: bot {} starts a new level 1 character ({}) on its account {}: "
                     "{} made, {} places left, {} ms", _parent, guid, _account, _made, _places ? _places - 1 : 0,
                     GetMSTimeDiffToNow(start));
            _step = Step::Idle;
        }

        QueryCallbackProcessor _callbacks;
        std::unordered_map<RandomPlayerbotFactory::NameRaceAndGender, std::vector<std::string>> _names;
        std::unordered_map<uint32, uint32> _perAccount;  // rerolls made on each account
        std::unordered_set<uint32> _yields;
        std::vector<Rules::Recyclable> _choices;
        std::deque<time_t> _recycledAt;  // oldest first
        Step _step = Step::Idle;
        time_t _last = 0;
        time_t _retryAt = 0;
        time_t _watched = 0;
        uint32 _parent = 0;
        uint32 _account = 0;
        uint32 _tries = 0;
        uint32 _made = 0;
        uint32 _places = 0;
        uint32 _recycled = 0;
        uint32 _alive = 0;
        uint32 _unclean = 0;
        uint32 _topGear = 0;
        bool _loaded = false;
        bool _fullTold = false;
        bool _cappedTold = false;
        bool _noneTold = false;
    };

    Rerolls rerolls;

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
            rows += Acore::StringFormat("{}({}, {}, {}, {}, {}, {})", b ? ", " : "", uint32(now), b ? b * 10 : 1, online[b],
                                        offline[b], rerolls.Made(), rerolls.Recycled());
        CharacterDatabase.Execute("REPLACE INTO `coa_world_population` (`at`, `level_min`, `online`, `offline`, `made`, `recycled`) "
                                  "VALUES {}", rows);
        CharacterDatabase.Execute("DELETE FROM `coa_world_population` WHERE `at` < {}",
                                  uint32(now - time_t(Rules::HistoryDays) * DAY));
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
                ++reserve[BandOf(fields[2].Get<uint8>())];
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
                ++online[BandOf(bot->GetLevel())];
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
        }
        bool const reroll = missing && rerolls.Due(online[0], reserve[0], floors[0], now);
        if (!need && !dueTotal && !reroll)
            return;

        uint32 const topKeep = Rules::TopKeepLevel(levels, settings.topKeepPct);
        std::unordered_set<uint32> const realGuilds = RealPlayerGuilds();
        std::vector<Player*> humans;
        for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
            if (IsHumanPlayer(player))
                humans.push_back(player);
        // With the rerolls on only.
        std::unordered_set<uint32> friends, raiders;
        std::unordered_map<uint32, uint32> gear;  // of the level 60 bots online
        std::vector<uint32> gears;
        if (settings.rerolls)
        {
            friends = FriendsOfPlayers();
            raiders = RecentRaiders(now);
            for (auto const& [guid, bot] : RandomBots())
                if (bot && bot->IsInWorld() && bot->GetLevel() >= 60)
                    gears.push_back(gear[guid.GetCounter()] = WornGear(bot));
        }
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
                for (Player* human : humans)
                    if (PlayerSocial* social = human->GetSocial(); social && social->HasFriend(bot->GetGUID()))
                        ties.friendOfPlayer = true;
                ties.playerGuild = bot->GetGuildId() && realGuilds.contains(bot->GetGuildId());
                ties.recentLogin = RecentLogin(id, now);
                if (settings.rerolls)
                {
                    ties.arenaTeam = InArenaTeam(bot);
                    ties.recentRaid = raiders.contains(id);
                    ties.exalted = bot->GetReputationMgr().GetExaltedFactionCount() > 0;
                    if (ties.exalted)
                        Tie(id);
                }
                ties.level = bot->GetLevel();
                if (auto itr = gear.find(id); itr != gear.end())
                {
                    ties.gear = itr->second;
                    std::int64_t last = 0;
                    if (auto top = topGearAt.find(id); top != topGearAt.end())
                        last = top->second;
                    ties.topGear = Rules::KeptForGear(ties.gear, topGear, now, last);
                    if (ties.topGear)
                        topGearAt[id] = last;
                    else
                        topGearAt.erase(id);
                }
                if (!Rules::MayRest(ties, topKeep, topGear))
                    continue;
                std::size_t const band = BandOf(ties.level);
                candidates[band].push_back(bot);
                ++spare[band];
            }
        }

        // The floors first; the turns only in a pass with none to fill, one a minute.
        Rules::Counts plan{};
        if (need)
            plan = Rules::PlanPass(online, reserve, spare, floors, settings.swapPerMinute * settings.checkMinutes,
                                   settings.rerolls);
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
            // Those whose new character waits go first.
            if (settings.rerolls)
                std::stable_partition(candidates[b].begin(), candidates[b].end(),
                                      [](Player* bot) { return rerolls.Yields(bot->GetGUID().GetCounter()); });
            uint32 const go = plan[b] + turns[b];
            for (uint32 i = 0; i < go && i < candidates[b].size(); ++i)
            {
                uint32 const guid = candidates[b][i]->GetGUID().GetCounter();
                sRandomPlayerbotMgr.CoaRetireBot(guid);
                rerolls.Yielded(guid);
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
        // The bot that starts a new character: a level 60 one free to go; with none, one of a band above its floor.
        if (reroll)
        {
            // At MaxRerolls, or on accounts all full: a reroll grown to 60 is deleted first (RecycleRerolls).
            bool const atLimit = rerolls.AtLimit();
            std::unordered_map<uint32, uint32> places;
            if (!atLimit)
                places = rerolls.Places();
            Player* parent = nullptr;
            std::unordered_set<uint32> full;
            for (std::size_t b = Rules::Bands; b-- > 2 && !parent;)
            {
                if (b != Rules::CapBand && online[b] <= floors[b])
                    continue;
                // Not one sent offline in this very pass: its new character would have no place to take.
                for (std::size_t i = plan[b] + turns[b]; i < candidates[b].size(); ++i)
                {
                    Player* bot = candidates[b][i];
                    if (rerolls.Yields(bot->GetGUID().GetCounter()))
                        continue;
                    if (places.contains(bot->GetSession()->GetAccountId()))
                    {
                        parent = bot;
                        break;
                    }
                    full.insert(bot->GetSession()->GetAccountId());
                }
            }
            if (parent)
                rerolls.Begin(parent->GetGUID().GetCounter(), parent->GetSession()->GetAccountId(), now);
            else if (settings.recycle && !full.empty())
                rerolls.AskRecycle(atLimit ? std::unordered_set<uint32>{} : std::move(full), topGear, now);
            else
                rerolls.Postpone(now, places.empty());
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
        LOG_INFO("playerbots.coa", "CoA World population: online by band (1-9/10-19/20-29/30-39/40-49/50-59/60) {} -> {} "
                 "(floors {}{}), {} sent offline, {} back in turn, offline reserve {}", Line(online), Line(after), Line(floors),
                 settings.rerolls ? ", 1-19 counted together" : "",
                 sent, turned, Line(reserve));
    }

    void LoadSettings()
    {
        auto key = [](char const* name) { return std::string(PREFIX) + name; };
        // Never off a self-found realm; -1 is by itself on one.
        int32 const rerollsKey = sConfigMgr->GetOption<int32>(key("Rerolls"), -1, false);
        settings.rerolls = Rules::RerollsOn(rerollsKey, sPlayerbotAIConfig.coaSelfFound);
        settings.on = settings.rerolls ||
                      (sConfigMgr->GetOption<bool>(key("Enable"), false, false) && sPlayerbotAIConfig.coaSelfFound);
        settings.lowLevelPct =
            Rules::ClampLowLevelPct(sConfigMgr->GetOption<uint32>(key("LowLevelPct"), Rules::LowLevelPct, false));
        settings.top60KeepPct =
            Rules::ClampTop60KeepPct(sConfigMgr->GetOption<uint32>(key("Top60KeepPct"), Rules::Top60KeepPct, false));
        settings.rerollsPerDayPct = Rules::ClampRerollsPerDayPct(
            sConfigMgr->GetOption<uint32>(key("RerollsPerDayPct"), Rules::RerollsPerDayPct, false));
        settings.xpRateBelow20 =
            std::clamp(sConfigMgr->GetOption<float>(key("RerollXpRateBelow20"), 1.0f, false), 0.0f, 100.0f);
        // They go together: -1 follows the rerolls.
        int32 const recycle = sConfigMgr->GetOption<int32>(key("RecycleRerolls"), -1, false);
        settings.recycle = settings.rerolls && Rules::RecycleOn(recycle);
        settings.recyclePerDayPct = Rules::ClampRerollsPerDayPct(
            sConfigMgr->GetOption<uint32>(key("RecyclePerDayPct"), Rules::RecyclePerDayPct, false));
        settings.maxRerolls = sConfigMgr->GetOption<int32>(key("MaxRerolls"), Rules::MaxRerolls, false);
        settings.rerollsPerAccount = sConfigMgr->GetOption<uint32>(key("RerollsPerAccount"), 0, false);
        settings.floorPct = Rules::ClampFloorPct(sConfigMgr->GetOption<uint32>(key("FloorPct"), Rules::FloorPct, false));
        settings.topKeepPct =
            Rules::ClampTopKeepPct(sConfigMgr->GetOption<uint32>(key("TopKeepPct"), Rules::TopKeepPct, false));
        settings.swapPerMinute =
            Rules::ClampSwapPerMinute(sConfigMgr->GetOption<uint32>(key("SwapPerMinute"), Rules::SwapPerMinute, false));
        settings.checkMinutes =
            Rules::ClampCheckMinutes(sConfigMgr->GetOption<uint32>(key("CheckMinutes"), Rules::CheckMinutes, false));
        // A reroll keeps its level at its first login, self-found to 60 or to 59 (RandomPlayerbotMgr::RandomizeFirst),
        // and is of use here only if it starts low.
        settings.create = settings.rerolls && !sPlayerbotAIConfig.syncLevelWithPlayers &&
                          sWorld->getIntConfig(CONFIG_START_PLAYER_LEVEL) < 10;
        if (settings.rerolls && !settings.create)
            LOG_INFO("playerbots.coa", "CoA World population: no rerolls: SyncLevelWithPlayers is on, or "
                     "StartPlayerLevel is 10 or more");
        if (settings.rerolls && !rerolls.Loaded())
            rerolls.Start();
        LOG_INFO("playerbots.coa", "CoA World population: Rerolls {} -> {}; RecycleRerolls {} -> {}",
                 rerollsKey,
                 settings.create ? "on" : settings.rerolls ? "on, but no new bot can be made here"
                 : !sPlayerbotAIConfig.coaSelfFound ? "off (CoaSelfFound = 0)"
                 : rerollsKey < 0 ? "off (not on by itself in this version)" : "off",
                 recycle, settings.recycle ? "on" : !settings.rerolls ? "off (Rerolls off)" : "off");
    }
}

std::vector<std::size_t> CoaWorldPopulationLoginOrder(std::vector<uint32> const& levels,
                                                      std::vector<uint32> const& guids)
{
    if (!settings.on || (!settings.floorPct && !settings.rerolls) || levels.empty())
        return {};
    Rules::Counts online{};
    for (auto const& [guid, bot] : RandomBots())
        if (bot && bot->IsInWorld())
            ++online[BandOf(bot->GetLevel())];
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
    return Rules::LoginOrder(levels, recent, online, TheFloors(), back, settings.rerolls);
}

bool CoaWorldPopulationIsReroll(Player* bot)
{
    if (!settings.rerolls || !anyLiving || !bot || !bot->GetSession())
        return false;
    std::lock_guard<std::mutex> guard(livingLock);
    auto itr = living.find(bot->GetGUID().GetCounter());
    return itr != living.end() && itr->second.account == bot->GetSession()->GetAccountId();
}

float CoaWorldPopulationXpRate(Player* bot, float rate)
{
    if (!settings.rerolls || settings.xpRateBelow20 <= 0.0f || !bot || bot->GetLevel() >= 20)
        return rate;
    std::lock_guard<std::mutex> guard(livingLock);
    return living.contains(bot->GetGUID().GetCounter()) ? settings.xpRateBelow20 : rate;
}

bool CoaWorldPopulationStillBusy(Player* bot)
{
    if (!settings.rerolls || !bot || !(bot->IsInCombat() || bot->InBattleground()))
        return false;
    std::lock_guard<std::mutex> guard(timesLock);
    return hibernating.contains(bot->GetGUID().GetCounter());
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
        if (settings.rerolls)
        {
            rerolls.Update();
            _watch += diff;
            if (_watch >= Rules::WatchSeconds * IN_MILLISECONDS)
            {
                _watch = 0;
                rerolls.Watch(time(nullptr));
            }
            _history += diff;
            if (_history >= HOUR * IN_MILLISECONDS)
            {
                _history = 0;
                WriteHistory(time(nullptr));
            }
        }
        if ((!settings.floorPct && !settings.rerolls) || !settings.swapPerMinute)
            return;
        _timer += diff;
        if (_timer < settings.checkMinutes * MINUTE * IN_MILLISECONDS)
            return;
        _timer = 0;
        Pass();
    }

private:
    uint32 _timer = 0;
    uint32 _watch = Rules::WatchSeconds * IN_MILLISECONDS;  // first watch at the start: what nobody watched before it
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

// The links of a reroll with a real player that leave no trace by themselves. Map and world threads.
class CoaWorldPopulationTradeScript : public PlayerScript
{
public:
    CoaWorldPopulationTradeScript() : PlayerScript("CoaWorldPopulationTradeScript", { PLAYERHOOK_CAN_INIT_TRADE }) {}

    bool OnPlayerCanInitTrade(Player* player, Player* target) override
    {
        if (settings.rerolls && player && target)
            Met(player->GetGUID(), target->GetGUID());
        return true;
    }
};

class CoaWorldPopulationGroupScript : public GroupScript
{
public:
    CoaWorldPopulationGroupScript() : GroupScript("CoaWorldPopulationGroupScript", { GROUPHOOK_ON_ADD_MEMBER }) {}

    void OnAddMember(Group* group, ObjectGuid guid) override
    {
        if (!settings.rerolls || !anyLiving || !group)
            return;
        bool const player = IsPlayersGuid(guid);
        bool with = player;
        for (Group::MemberSlot const& slot : group->GetMemberSlots())
        {
            with = with || IsPlayersGuid(slot.guid);
            if (player)
                Tie(slot.guid.GetCounter());
        }
        if (with)
            Tie(guid.GetCounter());
    }
};

class CoaWorldPopulationMailScript : public MailScript
{
public:
    CoaWorldPopulationMailScript() : MailScript("CoaWorldPopulationMailScript", { MAILHOOK_ON_BEFORE_MAIL_DRAFT_SEND_MAIL_TO }) {}

    void OnBeforeMailDraftSendMailTo(MailDraft* /*draft*/, MailReceiver const& receiver, MailSender const& sender,
                                     MailCheckMask& /*checked*/, uint32& /*delay*/, uint32& /*expiration*/,
                                     bool& /*deleteItems*/, bool& /*send*/) override
    {
        if (settings.rerolls && sender.GetMailMessageType() == MAIL_NORMAL)
            Met(ObjectGuid::Create<HighGuid::Player>(sender.GetSenderId()),
                ObjectGuid::Create<HighGuid::Player>(receiver.GetPlayerGUIDLow()));
    }
};

// An auction one of the two sold to the other. The house's own seller and buyer (AHBot) is no player.
class CoaWorldPopulationAuctionScript : public AuctionHouseScript
{
public:
    CoaWorldPopulationAuctionScript()
        : AuctionHouseScript("CoaWorldPopulationAuctionScript", { AUCTIONHOUSEHOOK_ON_AUCTION_SUCCESSFUL }) {}

    void OnAuctionSuccessful(AuctionHouseObject* /*ah*/, AuctionEntry* entry) override
    {
        if (settings.rerolls && entry && entry->owner && entry->bidder &&
            !auctionbot->IsHouseCharacter(entry->owner.GetCounter()) &&
            !auctionbot->IsHouseCharacter(entry->bidder.GetCounter()))
            Met(entry->owner, entry->bidder);
    }
};

void AddSC_coa_world_population()
{
    new CoaWorldPopulationWorldScript();
    new CoaWorldPopulationPlayerScript();
    new CoaWorldPopulationTradeScript();
    new CoaWorldPopulationGroupScript();
    new CoaWorldPopulationMailScript();
    new CoaWorldPopulationAuctionScript();
}
