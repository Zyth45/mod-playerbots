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
 *    mail or a duel (hooks), a guild or a friend list (every 5 minutes), a memory or a trust of the bot's; also by exalted. A
 *    real player seen while nobody watched (rerolls off for a time) ties them all. A battleground shared with a
 *    player is no link (Rules::CompanyLinks); an arena team is.
 *    An auction sold either way has a mark of its own (Rules::TiedBySale), which holds only with SaleProtects = 1;
 *  - nor one online, held, lent, grouped, leading a guild, in an arena team, in a recent evening raid, with an
 *    epic bound when equipped on sale or an auction with a player on the other side, among the best geared, or
 *    played less than RecycleHoursAt60 at 60; its other auctions are withdrawn, a bot's bid is paid back;
 *  - the plainest first (Rules::RecycleOrder), deleted as the core deletes a character from the client's list
 *    (Player::DeleteFromDB, CharDelete.Method). What the core and the module leave under its guid goes later, once
 *    its row in `characters` is gone (Sweep).
 * Rerolls: the one switch of all this. 1 only, on a self-found realm, to 60 or to 59; never on any other realm.
 * Rerolls = 0, or -1 as shipped: none of this, no character made, nothing written.
 * One line a pass in playerbots.coa: bots online by band before and after the pass, the floors, the bots sent off.
 * World thread. Config: AiPlayerbot.CoaWorld.Population.*, no effect off a self-found realm.
 */

#include "CoaBotRaces.h"
#include "CoaWorldBots.h"
#include "CoaWorldPvpRegulars.h"
#include "CoaWorldPopulationRules.h"

#include "ArenaTeamMgr.h"
#include "AsyncCallbackProcessor.h"
#include "AuctionHouseMgr.h"
#include "Battleground.h"
#include "CalendarMgr.h"
#include "CharacterCache.h"
#include "CoaAuctionHouseBot.h"
#include "CoaBotLoan.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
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
#include <set>
#include <shared_mutex>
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
        bool saleProtects = false;  // an auction concluded with a real player links the reroll for good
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
    // Bot accounts that are a player's all the same: logged into by hand once (no bot login touches `last_login`), or of the
    // addclass pool (a player's alts). Read by the map threads too.
    std::shared_mutex playersAccountsLock;
    std::unordered_set<uint32> playersAccounts;

    // Every random bot account, those included, for an SQL list. Not 0: the account of a character deleted with
    // CharDelete.Method = 1, which may have been a player's.
    std::string PoolAccounts()
    {
        std::string list = "4294967295";
        for (uint32 account : sPlayerbotAIConfig.randomBotAccounts)
            list += "," + std::to_string(account);
        return list;
    }

    // Read again from the databases. False: a query failed, the list is as before and nothing may be deleted on it.
    bool ReadPlayersAccounts()
    {
        std::string const logins = "FROM `account` WHERE `last_login` IS NOT NULL AND `id` IN (" + PoolAccounts() + ")";
        std::string const pool = "FROM `playerbots_account_type` WHERE `account_type` = 2";
        std::unordered_set<uint32> accounts;
        auto read = [&accounts](auto& database, std::string const& column, std::string const& from)
        {
            // An empty result and a failure look the same: counted first.
            QueryResult count = database.Query("{}", "SELECT COUNT(*) " + from);
            if (!count)
                return false;
            if (!count->Fetch()[0].template Get<uint64>())
                return true;
            QueryResult result = database.Query("{}", "SELECT `" + column + "` " + from);
            if (!result)
                return false;
            do
                accounts.insert(result->Fetch()[0].template Get<uint32>());
            while (result->NextRow());
            return true;
        };
        if (!read(LoginDatabase, "id", logins) || !read(PlayerbotsDatabase, "account_id", pool))
            return false;
        std::unique_lock<std::shared_mutex> guard(playersAccountsLock);
        playersAccounts = std::move(accounts);
        return true;
    }

    // A real player's account: not a bot account, or one of playersAccounts.
    bool IsPlayersAccount(uint32 account)
    {
        if (!account || !sPlayerbotAIConfig.IsInRandomAccountList(account))
            return true;
        std::shared_lock<std::shared_mutex> guard(playersAccountsLock);
        return playersAccounts.contains(account);
    }

    // The friend -> one of the players who have it.
    std::unordered_map<uint32, uint32> FriendsOfPlayers()
    {
        std::unordered_map<uint32, uint32> friends;
        if (QueryResult result = CharacterDatabase.Query(
                "SELECT s.`friend`, c.`account`, s.`guid` FROM `character_social` s JOIN `characters` c ON c.`guid` = s.`guid` "
                "WHERE s.`flags` & 1"))
            do
            {
                Field* fields = result->Fetch();
                if (IsPlayersAccount(fields[1].Get<uint32>()))
                    friends.try_emplace(fields[0].Get<uint32>(), fields[2].Get<uint32>());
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

    std::unordered_map<uint32, std::int64_t> topGearAt;  // level 60 bot -> last pass it was among the best geared, for the recycling
    std::unordered_map<uint32, std::int64_t> restGearAt;  // the same for Top60KeepPct: never sent offline

    // The living rerolls, read by the map threads too (XP, links with real players). The mark of a bot born of a reroll is its row in
    // coa_world_population_reroll, with its account.
    struct Reroll
    {
        uint32 account = 0;
        uint8 tied = Rules::TiedNot;  // linked to a real player, now or before: never deleted (Rules::TiedKeeps)
    };
    std::mutex livingLock;
    std::unordered_map<uint32, Reroll> living;
    std::atomic<bool> anyLiving = false;  // the hooks' first look

    std::unordered_map<uint32, uint32> playerGuilds;  // guilds with a real player -> one of them, as last read; under livingLock

    // Someone at the keyboard, whatever the account: a bot's account may be logged into as well.
    bool IsRealSession(Player* player)
    {
        return player && player->GetSession() && !player->GetSession()->IsBot();
    }

    // A character that is not a random bot's (a real player's, an alt bot's, a service account's), or one played by hand.
    bool IsPlayersGuid(ObjectGuid guid)
    {
        return IsPlayersAccount(sCharacterCache->GetCharacterAccountIdByGuid(guid)) ||
               IsRealSession(ObjectAccessor::FindConnectedPlayer(guid));
    }

    // The accounts of bots only (not playersAccounts), for an SQL list. None: every character counts as a player's.
    std::string BotAccounts()
    {
        std::string list = "4294967295";
        std::shared_lock<std::shared_mutex> guard(playersAccountsLock);
        for (uint32 account : sPlayerbotAIConfig.randomBotAccounts)
            if (!playersAccounts.contains(account))
                list += "," + std::to_string(account);
        return list;
    }

    // The first column of a query that always gives one row. A failed query gives none, as an empty one does: hence COUNT, and
    // `failed` for it.
    template <typename Pool>
    uint64 CountOf(Pool& database, std::string const& sql, uint64 failed)
    {
        QueryResult result = database.Query("{}", sql);
        return result ? result->Fetch()[0].template Get<uint64>() : failed;
    }

    // True for the character `guid` (SQL) if the database links it with one that is not on a bot account, online or not: a
    // guild with such a member (or one of no known account), a friend or ignore list, a mail, a group, a charter signed either way. None of the marks (tied) is
    // read: this holds when a mark was missed.
    std::string LinkedSql(std::string const& guid, std::string const& bots, bool sentMail)
    {
        std::string sql = Acore::StringFormat(
            "(EXISTS (SELECT 1 FROM `guild_member` me JOIN `guild_member` gm ON gm.`guildid` = me.`guildid` LEFT JOIN `characters` p ON "
            "p.`guid` = gm.`guid` WHERE me.`guid` = {0} AND (p.`guid` IS NULL OR p.`account` NOT IN ({1}))) "
            "OR EXISTS (SELECT 1 FROM `character_social` s LEFT JOIN `characters` p ON p.`guid` = s.`guid` WHERE s.`friend` = {0} AND "
            "(p.`guid` IS NULL OR p.`account` NOT IN ({1}))) "
            "OR EXISTS (SELECT 1 FROM `character_social` s LEFT JOIN `characters` p ON p.`guid` = s.`friend` WHERE s.`guid` = {0} AND "
            "(p.`guid` IS NULL OR p.`account` NOT IN ({1}))) "
            "OR EXISTS (SELECT 1 FROM `mail` m LEFT JOIN `characters` p ON p.`guid` = m.`sender` WHERE m.`receiver` = {0} AND "
            "m.`messageType` = 0 AND m.`sender` <> 0 AND (p.`guid` IS NULL OR p.`account` NOT IN ({1}))) "
            "OR EXISTS (SELECT 1 FROM `group_member` me JOIN `group_member` gm ON gm.`guid` = me.`guid` LEFT JOIN `characters` p ON "
            "p.`guid` = gm.`memberGuid` WHERE me.`memberGuid` = {0} AND (p.`guid` IS NULL OR p.`account` NOT IN ({1}))) "
            "OR EXISTS (SELECT 1 FROM `petition_sign` t LEFT JOIN `characters` p ON p.`guid` = t.`ownerguid` WHERE t.`playerguid` = {0} "
            "AND (p.`guid` IS NULL OR p.`account` NOT IN ({1}))) "
            "OR EXISTS (SELECT 1 FROM `petition_sign` t LEFT JOIN `characters` p ON p.`guid` = t.`playerguid` WHERE t.`ownerguid` = {0} "
            "AND (p.`guid` IS NULL OR p.`account` NOT IN ({1})))", guid, bots);
        if (sentMail)  // no index on the sender: for one character only
            sql += Acore::StringFormat(
                " OR EXISTS (SELECT 1 FROM `mail` m LEFT JOIN `characters` p ON p.`guid` = m.`receiver` WHERE m.`sender` = {} AND "
                "m.`messageType` = 0 AND (p.`guid` IS NULL OR p.`account` NOT IN ({})))", guid, bots);
        return sql + ")";
    }

    // The same for what holds it without a real player: a team, a guild to lead, a group. The auctions: AuctionsKeep.
    std::string HeldSql(std::string const& guid)
    {
        return Acore::StringFormat(
            "(EXISTS (SELECT 1 FROM `arena_team_member` a WHERE a.`guid` = {0}) OR EXISTS (SELECT 1 FROM `arena_team` a WHERE "
            "a.`captainGuid` = {0}) OR EXISTS (SELECT 1 FROM `guild` g WHERE g.`leaderguid` = {0}) OR EXISTS (SELECT 1 FROM "
            "`group_member` g WHERE g.`memberGuid` = {0}) OR EXISTS (SELECT 1 FROM `groups` g WHERE g.`leaderGuid` = {0}))", guid);
    }

    // The auction houses, each once: one for all with AllowTwoSide.Interaction.Auction.
    std::set<AuctionHouseObject*> AuctionHouses()
    {
        return { sAuctionMgr->GetAuctionsMapByHouseId(AuctionHouseId::Alliance), sAuctionMgr->GetAuctionsMapByHouseId(AuctionHouseId::Horde),
                 sAuctionMgr->GetAuctionsMapByHouseId(AuctionHouseId::Neutral) };
    }

    // The characters an auction keeps now (Rules::AuctionKeeps). World thread, as the auctions.
    std::unordered_set<uint32> AuctionsKeep()
    {
        auto isPlayers = [](ObjectGuid guid)
        { return guid && !auctionbot->IsHouseCharacter(guid.GetCounter()) && IsPlayersGuid(guid); };
        std::unordered_set<uint32> kept;
        for (AuctionHouseObject* house : AuctionHouses())
            for (auto const& [id, auction] : house->GetAuctions())
            {
                ItemTemplate const* proto = sObjectMgr->GetItemTemplate(auction->item_template);
                if (Rules::AuctionKeeps(true, isPlayers(auction->bidder), proto ? proto->Quality : 0, proto ? proto->Bonding : 0))
                    kept.insert(auction->owner.GetCounter());
                if (auction->bidder && Rules::AuctionKeeps(false, isPlayers(auction->owner), 0, 0))
                    kept.insert(auction->bidder.GetCounter());
            }
        return kept;
    }

    // Before a deletion: what the bot sells leaves the auction house, the item is destroyed with the rest of its bags and
    // the bidder (a bot: AuctionsKeep) gets the gold back. The core deletes the item of such an auction but leaves the
    // auction up: its buyer would get nothing. What the bot bids on needs nothing: the core pays the seller at the end.
    uint32 WithdrawAuctions(ObjectGuid seller)
    {
        uint32 count = 0;
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        for (AuctionHouseObject* house : AuctionHouses())
        {
            std::vector<AuctionEntry*> own;
            for (auto const& [id, auction] : house->GetAuctions())
                if (auction->owner == seller)
                    own.push_back(auction);
            for (AuctionEntry* auction : own)
            {
                if (auction->bidder)
                    sAuctionMgr->SendAuctionCancelledToBidderMail(auction, trans);
                auction->DeleteFromDB(trans);
                sAuctionMgr->RemoveAItem(auction->item_guid, true, &trans);
                house->RemoveAuction(auction);
                ++count;
            }
        }
        CharacterDatabase.CommitTransaction(trans);
        return count;
    }

    bool Tied(Reroll const& reroll) { return Rules::TiedKeeps(reroll.tied, settings.saleProtects); }

    // The same on the row `r` of coa_world_population_reroll.
    std::string NotTiedSql()
    {
        return settings.saleProtects ? Acore::StringFormat("r.`tied` = {}", Rules::TiedNot)
                                     : Acore::StringFormat("r.`tied` IN ({}, {})", Rules::TiedNot, Rules::TiedBySale);
    }

    // For good, but a sale (Rules::TiedBySale). Any thread. how, with: the link and the character at the other end (0:
    // none, or not known), for the line a reroll gets in playerbots.coa when it is linked.
    void Tie(uint32 guid, char const* how, uint32 with = 0, bool sale = false)
    {
        {
            std::lock_guard<std::mutex> guard(livingLock);
            auto itr = living.find(guid);
            if (itr == living.end())
                return;
            uint8 const tied = Rules::TiedAfter(itr->second.tied, sale);
            if (tied == itr->second.tied)
                return;
            itr->second.tied = tied;
        }
        // Several threads: the sale never writes over a link for good.
        CharacterDatabase.Execute("UPDATE `coa_world_population_reroll` SET `tied` = {} WHERE `guid` = {}{}",
                                  sale ? Rules::TiedBySale : Rules::TiedForGood, guid, sale ? " AND `tied` = 0" : "");
        std::string other;
        if (with)
        {
            uint32 const account = sCharacterCache->GetCharacterAccountIdByGuid(ObjectGuid::Create<HighGuid::Player>(with));
            other = Acore::StringFormat(", with character {} of account {}{}", with, account,
                                        sPlayerbotAIConfig.IsInRandomAccountList(account) ? " (a bots' account)" : "");
        }
        LOG_INFO("playerbots.coa", "CoA World population: reroll {} is linked, {}: {}{}", guid,
                 sale ? "kept with SaleProtects = 1 only" : "never recycled", how, other);
    }

    // The two met: if one is a real player's, the other is tied. One of them empty (a letter of the game itself, the daily
    // login reward) is nobody, not a player of an unknown account.
    void Met(ObjectGuid a, ObjectGuid b, char const* how, bool sale = false)
    {
        if (!anyLiving || !a || !b)
            return;
        if (IsPlayersGuid(a))
            Tie(b.GetCounter(), how, a.GetCounter(), sale);
        if (IsPlayersGuid(b))
            Tie(a.GetCounter(), how, b.GetCounter(), sale);
    }

    std::unordered_map<uint32, uint32> RealPlayerGuilds();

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
                "`cleaned` TINYINT UNSIGNED NOT NULL DEFAULT 0, `name` VARCHAR(12) NOT NULL DEFAULT '', PRIMARY KEY (`guid`), KEY `account` (`account`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
            CharacterDatabase.DirectExecute(
                "CREATE TABLE IF NOT EXISTS `coa_world_population` (`at` INT UNSIGNED NOT NULL, "
                "`level_min` TINYINT UNSIGNED NOT NULL, `online` INT UNSIGNED NOT NULL, "
                "`offline` INT UNSIGNED NOT NULL, `made` INT UNSIGNED NOT NULL, "
                "`recycled` INT UNSIGNED NOT NULL DEFAULT 0, PRIMARY KEY (`at`, `level_min`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
            CharacterDatabase.DirectExecute(
                "CREATE TABLE IF NOT EXISTS `coa_world_population_gone` (`name` VARCHAR(12) NOT NULL, `at` INT UNSIGNED NOT NULL, "
                "PRIMARY KEY (`name`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
            CharacterDatabase.DirectExecute("DELETE FROM `coa_world_population_gone` WHERE `at` <= {}",
                                            uint32(time(nullptr) - time_t(Rules::HistoryDays) * DAY));
            _goneNames = CoaWorld::GoneNames();
            ReadPlayersAccounts();
            // Tables made by a version before the recycling.
            for (auto const& [table, column, type] : std::initializer_list<std::array<char const*, 3>>{
                     { "coa_world_population_reroll", "tied", "TINYINT UNSIGNED NOT NULL DEFAULT 1" },
                     { "coa_world_population_reroll", "retired", "INT UNSIGNED NOT NULL DEFAULT 0" },
                     { "coa_world_population_reroll", "cleaned", "TINYINT UNSIGNED NOT NULL DEFAULT 0" },
                     { "coa_world_population_reroll", "name", "VARCHAR(12) NOT NULL DEFAULT ''" },
                     { "coa_world_population", "recycled", "INT UNSIGNED NOT NULL DEFAULT 0" } })
                if (!CountOf(CharacterDatabase, Acore::StringFormat("SELECT COUNT(*) FROM information_schema.columns WHERE table_schema = "
                                                "DATABASE() AND table_name = '{}' AND column_name = '{}'", table, column), 1))
                    CharacterDatabase.DirectExecute("ALTER TABLE `{}` ADD COLUMN `{}` {}", table, column, type);
            if (QueryResult result = CharacterDatabase.Query(
                    "SELECT r.`guid`, r.`account`, r.`at`, r.`tied`, r.`retired`, r.`cleaned`, c.`guid`, r.`parent` FROM `coa_world_population_reroll` r "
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
                        _gap = fields[7].Get<uint32>() != 0;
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
                    living[guid] = { account, fields[3].Get<uint8>() };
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

        // The rerolls are off: nobody watches from now on, or since the start. No row of a watch, nothing written.
        void Unwatch()
        {
            _gap = true;
            static bool const known = TableExists("coa_world_population_reroll");
            if (known || _loaded)
                CharacterDatabase.Execute("UPDATE `coa_world_population_reroll` SET `parent` = 1 WHERE `guid` = 0");
        }

        // Every WatchSeconds with the rerolls on, the recycling on or not: the links with real players, for good.
        void Watch(time_t now)
        {
            if (!_loaded || sPlayerbotAIConfig.randomBotAccounts.empty())  // no account known: all would be players'
                return;
            if (anyLiving && Rules::MayHaveMissed(_watched, _gap, now) && PlayerSeenSince(Rules::UnwatchedFrom(_watched, _gap)))
            {
                {
                    std::lock_guard<std::mutex> guard(livingLock);
                    for (auto& [guid, reroll] : living)
                        reroll.tied = Rules::TiedForGood;
                }
                CharacterDatabase.DirectExecute("UPDATE `coa_world_population_reroll` SET `tied` = 1 WHERE `guid` > 0");
                LOG_INFO("playerbots.coa", "CoA World population: real players were on while the rerolls were off: none of "
                         "the characters made so far will be recycled");
            }
            if (!ReadPlayersAccounts())  // tried again at the next pass; the watch did not take place
                return;
            _gap = false;
            _watched = now;
            CharacterDatabase.Execute("REPLACE INTO `coa_world_population_reroll` (`guid`, `parent`, `account`, `at`) "
                                      "VALUES (0, 0, 0, {})", uint32(now));
            if (!anyLiving)
                return;
            for (auto const& [guid, player] : FriendsOfPlayers())
                Tie(guid, "a player's friend list", player);
            std::unordered_map<uint32, uint32> const guilds = RealPlayerGuilds();
            std::vector<std::pair<uint32, uint32>> members;
            {
                std::lock_guard<std::mutex> guard(livingLock);
                playerGuilds = guilds;
                for (auto const& [guid, reroll] : living)
                    if (uint32 const guild = sCharacterCache->GetCharacterGuildIdByGuid(ObjectGuid::Create<HighGuid::Player>(guid));
                        guild && guilds.contains(guild))
                        members.emplace_back(guid, guilds.at(guild));
            }
            for (auto const& [guid, player] : members)
                Tie(guid, "a guild", player);
            if (_unclean)
                Sweep(now);
        }

        // Room for a new character: one reroll grown to 60 on one of these accounts is to be deleted. Each comes with the bot,
        // free to go, that starts the new character there right after: no deletion without one.
        void AskRecycle(std::unordered_map<uint32, uint32> parents, uint32 topGear, bool playersOn, time_t now)
        {
            while (!_recycledAt.empty() && now - _recycledAt.front() >= DAY)
                _recycledAt.pop_front();
            if (_recycledAt.size() >= Rules::RecyclesPerDay(sPlayerbotAIConfig.maxRandomBots, settings.recyclePerDayPct))
            {
                Postpone(now, true);
                return;
            }
            // Best with nobody on to see or feel it; with players on, spaced out.
            if (playersOn && !_recycledAt.empty() && now - _recycledAt.back() < time_t(Rules::RecycleSpacingWithPlayers))
            {
                _retryAt = _recycledAt.back() + time_t(Rules::RecycleSpacingWithPlayers);
                return;
            }
            if (!ReadPlayersAccounts())
            {
                Postpone(now, false);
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
                        "WHERE r.`guid` > 0 AND {} AND r.`retired` = 0 AND c.`online` = 0 AND c.`level` >= 60 "
                        "AND c.`deleteDate` IS NULL AND c.`logout_time` < {} "
                        "AND ABS(CAST(UNIX_TIMESTAMP(c.`creation_date`) AS SIGNED) - CAST(r.`at` AS SIGNED)) <= 3600 "
                        "AND NOT {} AND NOT {}",
                        uint32(EQUIPMENT_SLOT_END), NotTiedSql(), uint32(now - time_t(Rules::RecycleOfflineHours) * HOUR), HeldSql("c.`guid`"),
                        LinkedSql("c.`guid`", BotAccounts(), false)))
                    .WithCallback([this, parents = std::move(parents), topGear](QueryResult result) mutable
                                  { Choose(std::move(parents), topGear, std::move(result)); }));
        }

    private:
        enum class Step { Idle, Names, Make, Choosing, Recycle };
        static constexpr std::size_t MAX_CHOICES = 5;

        // Someone was in the world after `since`, or is: a character off the bot accounts, or a bot account logged into by
        // hand (no bot login touches `last_login`). A query that fails counts as yes.
        static bool PlayerSeenSince(time_t since)
        {
            for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
                if (player && (IsRealSession(player) || (player->GetSession() &&
                               !sPlayerbotAIConfig.IsInRandomAccountList(player->GetSession()->GetAccountId()))))
                    return true;
            // The bots of an account logged into by hand once log out all day: only its own `last_login` tells.
            std::string const bots = PoolAccounts();
            return CountOf(CharacterDatabase, Acore::StringFormat("SELECT COUNT(*) FROM `characters` WHERE `logout_time` > {} AND `account` "
                                              "NOT IN ({})", uint32(since), bots), 1) ||
                   CountOf(LoginDatabase, Acore::StringFormat("SELECT COUNT(*) FROM `account` WHERE `last_login` > FROM_UNIXTIME({}) AND "
                                          "`id` IN ({})", uint32(since), bots), 1);
        }

        // Not in the world nor about to be, and nothing holds it.
        static bool InUse(uint32 guid, uint32 account)
        {
            ObjectGuid const full = ObjectGuid::Create<HighGuid::Player>(guid);
            CharacterCacheEntry const* cache = sCharacterCache->GetCharacterCacheByGuid(full);
            if (!cache || cache->AccountId != account || ObjectAccessor::FindConnectedPlayer(full) ||
                sWorldSessionMgr->FindSession(account) || sWorldSessionMgr->FindOfflineSession(account) ||
                sWorldSessionMgr->FindOfflineSessionForCharacterGUID(guid) || sRandomPlayerbotMgr.CoaIsBotActive(guid) ||
                IsHeld(guid) || CoaBotLoan::IsWorldBotLent(full) || sGuildMgr->GetGuildByLeader(full) ||
                sArenaTeamMgr->GetArenaTeamByCaptain(full) || !sCharacterCache->GetCharacterGroupGuidByGuid(full).IsEmpty())
                return true;
            std::lock_guard<std::mutex> guard(timesLock);
            return returning.contains(guid);
        }

        // Exalted with a faction, read in the database: 1 yes, 0 no, -1 not known.
        static int32 ExaltedInDatabase(uint32 guid)
        {
            QueryResult result = CharacterDatabase.Query(
                "SELECT c.`race`, c.`class`, COALESCE(r.`faction`, 0), COALESCE(r.`standing`, 0) FROM `characters` c LEFT JOIN "
                "`character_reputation` r ON r.`guid` = c.`guid` WHERE c.`guid` = {}", guid);
            if (!result)
                return -1;
            do
            {
                Field* fields = result->Fetch();
                uint32 const race = fields[0].Get<uint8>(), cls = fields[1].Get<uint8>();
                FactionEntry const* faction = sFactionStore.LookupEntry(uint32(fields[2].Get<int64>()));
                if (!race || !cls || !faction)
                    continue;
                int32 const base = ReputationMgr::GetBaseReputation(faction, 1u << (race - 1), 1u << (cls - 1));
                if (ReputationMgr::ReputationToRank(base + int32(fields[3].Get<int64>())) == REP_EXALTED)
                    return 1;
            } while (result->NextRow());
            return 0;
        }

        // The bot remembers a player, trusts one, crafts for one, or holds a realm first: tables of the playerbots
        // database, each read only if it exists.
        static bool Remembered(uint32 guid)
        {
            static std::vector<std::pair<char const*, char const*>> const tables = Existing(
                PlayerbotsDatabase, { { "playerbots_coa_mind_memory", "bot" }, { "playerbots_coa_trust", "bot" },
                                      { "coa_economy_orders", "bot" }, { "coa_world_server_first", "guid" } });
            for (auto const& [table, column] : tables)
                if (CountOf(PlayerbotsDatabase, Acore::StringFormat("SELECT COUNT(*) FROM `{}` WHERE `{}` = {}", table, column, guid), 1))
                    return true;
            return false;
        }

        template <typename Pool>
        static std::vector<std::pair<char const*, char const*>> Existing(Pool& database,
                                                                         std::vector<std::pair<char const*, char const*>> all)
        {
            std::erase_if(all, [&database](auto const& t) {
                // Not known: kept in the list, where its own query fails too.
                return !CountOf(database, Acore::StringFormat("SELECT COUNT(*) FROM information_schema.columns WHERE table_schema = "
                                          "DATABASE() AND table_name = '{}' AND column_name = '{}'", t.first, t.second), 1);
            });
            return all;
        }

        // The rerolls that may be deleted, the plainest first.
        void Choose(std::unordered_map<uint32, uint32> parents, uint32 topGear, QueryResult result)
        {
            time_t const now = time(nullptr);
            _choices.clear();
            _topGear = topGear;
            std::unordered_map<uint32, Rules::Recyclable> rows;
            if (result)
            {
                std::unordered_set<uint32> const raiders = RecentRaiders(now);
                uint32 const start = getMSTime();
                std::unordered_set<uint32> const auctions = AuctionsKeep();
                LOG_INFO("playerbots.coa", "CoA World population: auctions read before a deletion in {} ms", GetMSTimeDiffToNow(start));
                do
                {
                    Field* fields = result->Fetch();
                    uint32 const guid = fields[0].Get<uint32>();
                    uint32 const account = fields[1].Get<uint32>();
                    if (!parents.contains(account))
                        continue;
                    auto [itr, fresh] = rows.try_emplace(guid);
                    Rules::Recyclable& r = itr->second;
                    if (fresh)
                    {
                        r.guid = guid;
                        r.level = fields[2].Get<uint8>();
                        r.played = fields[3].Get<uint32>();
                        r.at60 = fields[4].Get<uint32>();
                        auto const top = topGearAt.find(guid);
                        r.inUse = raiders.contains(guid) || auctions.contains(guid) || Yields(guid) || InUse(guid, account) || CoaWorldIsPvpRegular(guid) ||
                                  (top != topGearAt.end() && now - top->second < std::int64_t(Rules::TopGearKeepHours) * HOUR);
                        std::lock_guard<std::mutex> guard(livingLock);
                        auto known = living.find(guid);
                        r.born = known != living.end() && known->second.account == account;
                        r.linked = !r.born || Tied(known->second);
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
            _parents = std::move(parents);
            _step = Step::Recycle;
        }

        // One an update at most: everything is looked at again right before.
        void Recycle()
        {
            time_t const now = time(nullptr);
            if (_choices.empty() || !settings.recycle || !settings.create || !sPlayerbotAIConfig.coaSelfFound)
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
                if (itr == living.end() || Tied(itr->second))
                    return;
                account = itr->second.account;
            }
            ObjectGuid const full = ObjectGuid::Create<HighGuid::Player>(r.guid);
            if (!sPlayerbotAIConfig.IsInRandomAccountList(account) || InUse(r.guid, account) || CoaWorldIsPvpRegular(r.guid))
                return;
            auto const parent = _parents.find(account);
            if (parent == _parents.end())
                return;
            uint32 const start = getMSTime();
            if (!ReadPlayersAccounts() || IsPlayersAccount(account))
                return;
            // The database itself, whatever the marks say. Each count fails to the side that keeps the character.
            std::string const guid = std::to_string(r.guid);
            std::string const bots = BotAccounts();
            if (CountOf(CharacterDatabase, Acore::StringFormat(
                    "SELECT COUNT(*) FROM `characters` c JOIN `coa_world_population_reroll` r ON r.`guid` = c.`guid` AND r.`account` = c.`account` "
                    "WHERE c.`guid` = {} AND c.`account` = {} AND c.`account` IN ({}) AND c.`online` = 0 AND c.`level` >= 60 AND "
                    "c.`deleteDate` IS NULL AND {} AND r.`retired` = 0 AND c.`logout_time` < {} AND c.`leveltime` >= {} AND "
                    "ABS(CAST(UNIX_TIMESTAMP(c.`creation_date`) AS SIGNED) - CAST(r.`at` AS SIGNED)) <= 3600 AND NOT {}",
                    guid, account, bots, NotTiedSql(), uint32(now - time_t(Rules::RecycleOfflineHours) * HOUR),
                    Rules::RecycleHoursAt60 * HOUR, HeldSql(guid)), 0) != 1)
                return;
            // An account someone ever logged into by hand is a person's for good.
            if (CountOf(LoginDatabase, Acore::StringFormat("SELECT COUNT(*) FROM `account` WHERE `id` = {} AND `last_login` IS NULL",
                                       account), 0) != 1)
                return;
            int32 const exalted = ExaltedInDatabase(r.guid);
            if (exalted < 0)
                return;
            char const* const link = exalted ? "exalted, in the database" :
                Remembered(r.guid) ? "a memory, a trust, an order or a realm first" :
                CountOf(CharacterDatabase, "SELECT COUNT(*) FROM `characters` WHERE `guid` = " + guid + " AND " +
                                           LinkedSql(guid, bots, true), 1) ?
                "a guild, a friend list, a letter, a group or a charter, in the database" : nullptr;
            if (link)
            {
                Tie(r.guid, link);
                return;
            }
            if (AuctionsKeep().contains(r.guid))
                return;
            uint32 const checked = GetMSTimeDiffToNow(start);
            {
                // Out of the living ones under the lock: a link noted by a map thread until here still saves it.
                std::lock_guard<std::mutex> guard(livingLock);
                auto itr = living.find(r.guid);
                if (itr == living.end() || Tied(itr->second))
                    return;
                living.erase(itr);
                anyLiving = !living.empty();
            }
            _choices.clear();
            _step = Step::Idle;

            std::string name;
            sCharacterCache->GetCharacterNameByGuid(full, name);
            _goneNames.insert(name);  // not given again to another bot
            // The mark first and at once: after a crash in between, the character stays and is never chosen again.
            CharacterDatabase.DirectExecute("UPDATE `coa_world_population_reroll` SET `retired` = {}, `name` = '{}' WHERE `guid` = {}",
                                            uint32(now), name, r.guid);
            uint32 const withdrawn = WithdrawAuctions(full);
            // Apart from the row above: that one is written over when the core gives the guid again.
            CharacterDatabase.Execute("REPLACE INTO `coa_world_population_gone` (`name`, `at`) VALUES ('{}', {})", name, uint32(now));
            // As WorldSession::HandleCharDeleteOpcode.
            sScriptMgr->OnPlayerDelete(full, account);
            sCalendarMgr->RemoveAllPlayerEventsAndInvites(full);
            Player::DeleteFromDB(r.guid, account, true, false);
            sRandomPlayerbotMgr.CoaForgetBot(r.guid);
            topGearAt.erase(r.guid);
            restGearAt.erase(r.guid);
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
            // The new character at once, on the place just freed: one deletion, one birth.
            uint32 const starter = parent->second;
            _parents.clear();
            Begin(starter, account, now);
            LOG_INFO("playerbots.coa", "CoA World population: reroll {} ({}, account {}) deleted for a new one: gear {} (kept from "
                     "{}), {} hours played, {} at 60, {} auctions withdrawn; {} recycled in all, {} ms of which {} to check", name, r.guid, account, r.gear, _topGear,
                     r.played / HOUR, r.at60 / HOUR, withdrawn, _recycled, GetMSTimeDiffToNow(start), checked);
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
                              // Not coa_item_origin nor coa_item_event: the item may be a player's by now, they age by themselves.
                              { "coa_formula_event", "owner" }, { "mod_ascension_bank_item", "owner_id" },
                              { "mod_ascension_bank_money", "owner_id" }, { "mod_ascension_bank_log", "owner_id" },
                              { "mod_ascension_bank_tab", "owner_id" }, { "coa_world_sim_daily", "guid" }, { "coa_world_raid_sim", "guid" },
                              { "coa_world_arena_shop", "guid" } });
                        static auto const playerbots = Existing(PlayerbotsDatabase,
                            { { "playerbots_coa_soul", "bot_guid" }, { "playerbots_db_store", "guid" },
                              { "playerbots_preferred_mounts", "guid" }, { "playerbots_coa_starter_weapon", "bot" },
                              { "playerbots_coa_mind_alt_rp", "guid" } });
                        do
                        {
                            uint32 const guid = result->Fetch()[0].Get<uint32>();
                            for (auto const& [table, column] : characters)
                                CharacterDatabase.Execute(
                                    "DELETE FROM `{0}` WHERE `{1}` = {2}{3} AND NOT EXISTS (SELECT 1 FROM `characters` WHERE `guid` = {2})",
                                    table, column, guid,
                                    std::string_view(column) == "owner_id" ? " AND `owner_kind` = 0" : "");  // 1: a realm bank
                            if (sCharacterCache->GetCharacterCacheByGuid(ObjectGuid::Create<HighGuid::Player>(guid)))
                                continue;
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
            if (!settings.create || !sPlayerbotAIConfig.coaSelfFound)  // turned off since the pass
            {
                _step = Step::Idle;
                return;
            }
            // An empty list would send CreateRandomBot to its own query on this thread; a name taken since is dropped.
            std::size_t left = 0;
            for (auto& [kind, names] : _names)
            {
                std::erase_if(names, [this](std::string const& n)
                              { return _goneNames.contains(n) || !sCharacterCache->GetCharacterGuidByName(n).IsEmpty(); });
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
            CharacterDatabase.Execute("REPLACE INTO `coa_world_population_reroll` (`guid`, `parent`, `account`, `at`, `tied`, `retired`, "
                                      "`cleaned`, `name`) VALUES ({}, {}, {}, {}, 0, 0, 0, '')", guid, _parent, _account, uint32(_last));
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
        std::unordered_map<uint32, uint32> _parents;    // account -> the bot that starts a character on it
        std::unordered_set<std::string> _goneNames;     // of the deleted ones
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
        bool _gap = false;  // the realm ran with the rerolls off after _watched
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
    std::unordered_map<uint32, uint32> RealPlayerGuilds()
    {
        std::unordered_map<uint32, uint32> guilds;
        if (QueryResult result = CharacterDatabase.Query(
                "SELECT gm.`guildid`, c.`account`, gm.`guid` FROM `guild_member` gm JOIN `characters` c ON c.`guid` = gm.`guid`"))
            do
            {
                Field* fields = result->Fetch();
                if (IsPlayersAccount(fields[1].Get<uint32>()))
                    guilds.try_emplace(fields[0].Get<uint32>(), fields[2].Get<uint32>());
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
        std::unordered_map<uint32, uint32> const realGuilds = RealPlayerGuilds();
        std::vector<Player*> humans;
        for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
            if (IsHumanPlayer(player))
                humans.push_back(player);
        // With the rerolls on only.
        std::unordered_map<uint32, uint32> friends;
        std::unordered_set<uint32> raiders;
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
        // The recycling keeps the best geared whatever Top60KeepPct is; 0 (too few to tell): it deletes none.
        uint32 const recycleGear = Rules::KeepFrom(gears, std::max(settings.top60KeepPct, Rules::Top60KeepPct));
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
                        Tie(id, "exalted");
                }
                ties.level = bot->GetLevel();
                if (auto itr = gear.find(id); itr != gear.end())
                {
                    ties.gear = itr->second;
                    // Two lines: the recycling keeps its own (recycleGear), Top60KeepPct at 0 too.
                    auto kept = [id, now, worn = itr->second](std::unordered_map<uint32, std::int64_t>& at, uint32 from)
                    {
                        auto const top = at.find(id);
                        std::int64_t last = top == at.end() ? 0 : top->second;
                        bool const keep = Rules::KeptForGear(worn, from, now, last);
                        if (keep)
                            at[id] = last;
                        else
                            at.erase(id);
                        return keep;
                    };
                    kept(topGearAt, recycleGear);
                    ties.topGear = kept(restGearAt, topGear);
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
            std::unordered_map<uint32, uint32> full;  // account -> its bot free to go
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
                    full.try_emplace(bot->GetSession()->GetAccountId(), bot->GetGUID().GetCounter());
                }
            }
            if (parent)
                rerolls.Begin(parent->GetGUID().GetCounter(), parent->GetSession()->GetAccountId(), now);
            else if (settings.recycle && !full.empty())
            {
                // Anyone at the keyboard, a game master too.
                bool playersOn = false;
                for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
                    playersOn = playersOn || IsRealSession(player);
                rerolls.AskRecycle(std::move(full), recycleGear, playersOn, now);
            }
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

    // -1, 0 or 1. Anything else ("false", "no", "0.0") would be read as the default, which deletes: it is 0, and told.
    int32 SwitchKey(std::string const& name)
    {
        std::string const text = sConfigMgr->GetOption<std::string>(name, "-1", false);
        std::int32_t value = 0;
        if (!Rules::ReadSwitch(text, value))
            LOG_ERROR("playerbots.coa", "{} = \"{}\" is not -1, 0 or 1: taken as 0 (off)", name, text);
        return value;
    }

    void LoadSettings()
    {
        auto key = [](char const* name) { return std::string(PREFIX) + name; };
        bool const wasOn = settings.rerolls;
        // 1 only, and never off a self-found realm.
        int32 const rerollsKey = SwitchKey(key("Rerolls"));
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
        int32 const recycle = SwitchKey(key("RecycleRerolls"));
        // 0 a day is none, not the smallest number.
        settings.recyclePerDayPct =
            std::min<uint32>(sConfigMgr->GetOption<uint32>(key("RecyclePerDayPct"), Rules::RecyclePerDayPct, false), 1000);
        settings.recycle = settings.rerolls && Rules::RecycleOn(recycle) && settings.recyclePerDayPct;
        // Anything but 0 keeps the bot.
        settings.saleProtects = sConfigMgr->GetOption<std::string>(key("SaleProtects"), "0", false) != "0";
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
        // The links of the time it was off first, before any pass.
        if (!settings.rerolls)
            rerolls.Unwatch();
        else if (!wasOn)
        {
            if (!rerolls.Loaded())
                rerolls.Start();
            rerolls.Watch(time(nullptr));
        }
        LOG_INFO("playerbots.coa", "CoA World population: Rerolls {} -> {}; RecycleRerolls {} -> {}",
                 rerollsKey,
                 settings.create ? "on" : settings.rerolls ? "on, but no new bot can be made here"
                 : !sPlayerbotAIConfig.coaSelfFound ? "off (CoaSelfFound = 0)"
                 : rerollsKey < 0 ? "off (-1: nobody turned it on)" : "off",
                 recycle, settings.recycle ? "on" : !settings.rerolls ? "off (Rerolls off)" : "off");
    }
}

namespace CoaWorld
{
// The names of the rerolls recycled in the last HistoryDays: not given to a new bot meanwhile.
std::unordered_set<std::string> GoneNames()
{
    std::unordered_set<std::string> names;
    if (!TableExists("coa_world_population_gone"))
        return names;
    if (QueryResult result = CharacterDatabase.Query("SELECT `name` FROM `coa_world_population_gone` WHERE `at` > {}",
                                                     uint32(time(nullptr) - time_t(Rules::HistoryDays) * DAY)))
        do
            names.insert(result->Fetch()[0].Get<std::string>());
        while (result->NextRow());
    return names;
}
}  // namespace CoaWorld

std::vector<std::size_t> CoaWorldPopulationLoginOrder(std::vector<uint32> const& levels,
                                                      std::vector<uint32> const& guids,
                                                      std::vector<bool> const& inWorld)
{
    if (!settings.on || (!settings.floorPct && !settings.rerolls) || levels.empty())
        return {};
    Rules::Counts online{};
    for (auto const& [guid, bot] : RandomBots())
        if (bot && bot->IsInWorld())
            ++online[BandOf(bot->GetLevel())];
    time_t const now = time(nullptr);
    static std::unordered_map<uint32, time_t> loadingSince;  // world thread only
    for (std::size_t i = 0; i < guids.size() && i < inWorld.size(); ++i)
        if (!Rules::LoggingIn(inWorld[i], sRandomPlayerbotMgr.GetPlayerBot(guids[i]) != nullptr,
                              CoaWorldIsBotHeld(guids[i])))
            loadingSince.erase(guids[i]);
        else if (Rules::LoggingInCounts(now - loadingSince.try_emplace(guids[i], now).first->second))
            ++online[BandOf(levels[i])];
    std::vector<bool> recent(guids.size(), false), back(guids.size(), false);
    {
        std::lock_guard<std::mutex> guard(timesLock);
        for (std::size_t i = 0; i < guids.size(); ++i)
        {
            recent[i] = Rules::LoginLast(RecentlySent(guids[i], now), i < inWorld.size() && inWorld[i]);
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
    uint32 _watch = Rules::WatchSeconds * IN_MILLISECONDS;  // first watch at the start, should LoadSettings' come too early
    uint32 _history = HOUR * IN_MILLISECONDS - 10 * MINUTE * IN_MILLISECONDS;  // first row 10 minutes after the start
};

// A random bot's login starts its RejoinGuard (it does not go offline again at once) and ends its hibernation.
class CoaWorldPopulationPlayerScript : public PlayerScript
{
public:
    CoaWorldPopulationPlayerScript() : PlayerScript("CoaWorldPopulationPlayerScript", { PLAYERHOOK_ON_LOGIN }) {}

    void OnPlayerLogin(Player* player) override
    {
        if (settings.rerolls && IsRealSession(player))
        {
            Tie(player->GetGUID().GetCounter(), "played by hand", player->GetGUID().GetCounter());
            if (sPlayerbotAIConfig.IsInRandomAccountList(player->GetSession()->GetAccountId()))
            {
                std::unique_lock<std::shared_mutex> guard(playersAccountsLock);
                playersAccounts.insert(player->GetSession()->GetAccountId());
            }
        }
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
    CoaWorldPopulationTradeScript()
        : PlayerScript("CoaWorldPopulationTradeScript",
                       { PLAYERHOOK_CAN_INIT_TRADE, PLAYERHOOK_ON_DUEL_START, PLAYERHOOK_CAN_PLAYER_USE_PRIVATE_CHAT })
    {
    }

    void OnPlayerDuelStart(Player* player1, Player* player2) override
    {
        if (settings.rerolls && player1 && player2)
            Met(player1->GetGUID(), player2->GetGUID(), "a duel");
    }

    // A whisper of a player. One of the bot's alone is no link: the player's answer is.
    bool OnPlayerCanUseChat(Player* player, uint32 /*type*/, uint32 language, std::string& /*msg*/, Player* receiver) override
    {
        if (settings.rerolls && anyLiving && language != LANG_ADDON && player && receiver && IsPlayersGuid(player->GetGUID()))
            Tie(receiver->GetGUID().GetCounter(), "a whisper", player->GetGUID().GetCounter());
        return true;
    }

    bool OnPlayerCanInitTrade(Player* player, Player* target) override
    {
        if (settings.rerolls && player && target)
            Met(player->GetGUID(), target->GetGUID(), "a trade");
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
        // The core puts all of one side of a battleground in one raid, arenas too: only the joiner's battle tells them apart.
        Player* const joiner = group->isBGGroup() ? ObjectAccessor::FindConnectedPlayer(guid) : nullptr;
        Battleground const* const battle = joiner ? joiner->GetBattleground() : nullptr;
        Rules::Company const company = Rules::CompanyOf(group->isBGGroup(), group->isBFGroup(), battle != nullptr, battle && battle->isArena());
        if (!Rules::CompanyLinks(company))
            return;
        char const* const how = company == Rules::Company::Arena ? "an arena team" :
            company == Rules::Company::Battlefield ? "a battlefield's raid" : "a group";
        bool const player = IsPlayersGuid(guid);
        uint32 with = player ? guid.GetCounter() : 0;
        for (Group::MemberSlot const& slot : group->GetMemberSlots())
        {
            if (!with && IsPlayersGuid(slot.guid))
                with = slot.guid.GetCounter();
            if (player)
                Tie(slot.guid.GetCounter(), how, guid.GetCounter());
        }
        if (with)
            Tie(guid.GetCounter(), how, with);
    }
};

// A guild shared once, even if one of them leaves it before the next watch.
class CoaWorldPopulationGuildScript : public GuildScript
{
public:
    CoaWorldPopulationGuildScript() : GuildScript("CoaWorldPopulationGuildScript", { GUILDHOOK_ON_ADD_MEMBER }) {}

    void OnAddMember(Guild* guild, Player* player, uint8& /*rank*/) override
    {
        if (!settings.rerolls || !anyLiving || !guild || !player)
            return;
        std::vector<std::pair<uint32, uint32>> ties;
        bool const real = IsPlayersGuid(player->GetGUID());
        {
            std::lock_guard<std::mutex> guard(livingLock);
            if (real)
            {
                playerGuilds.try_emplace(guild->GetId(), player->GetGUID().GetCounter());
                for (auto const& [guid, reroll] : living)
                    if (sCharacterCache->GetCharacterGuildIdByGuid(ObjectGuid::Create<HighGuid::Player>(guid)) == guild->GetId())
                        ties.emplace_back(guid, player->GetGUID().GetCounter());
            }
            else if (auto itr = playerGuilds.find(guild->GetId()); itr != playerGuilds.end())
                ties.emplace_back(player->GetGUID().GetCounter(), itr->second);
        }
        for (auto const& [guid, with] : ties)
            Tie(guid, "a guild", with);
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
                ObjectGuid::Create<HighGuid::Player>(receiver.GetPlayerGUIDLow()), "a letter");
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
            Met(entry->owner, entry->bidder, "an auction", true);
    }
};

void AddSC_coa_world_population()
{
    new CoaWorldPopulationWorldScript();
    new CoaWorldPopulationPlayerScript();
    new CoaWorldPopulationTradeScript();
    new CoaWorldPopulationGroupScript();
    new CoaWorldPopulationGuildScript();
    new CoaWorldPopulationMailScript();
    new CoaWorldPopulationAuctionScript();
}
