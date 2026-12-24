/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

/*
 * CoA World: simulated dungeon runs of random bots.
 *
 * When no real player is waiting in the Dungeon Finder, free random bots of a faction get together
 * for a classic dungeon of their level: the leader calls in LookingForGroup, the five gather at the
 * entrance (walking, or brought out of sight of real players), and step through the portal: they
 * log out there. Nobody sees inside another group's instance, so no instance is loaded and no CPU
 * is spent while they are "inside". After a believable time (the median clear time of Dungeon
 * Clear's bench runs, with some spread) they log back in at the entrance with the experience of the
 * run and the real loot of the bosses they killed, rolled from the bosses' own loot tables at the
 * usual chances. One of them says a word about it.
 *
 * The idea of bots creating Dungeon Finder demand comes from Wilhelm8585's mod-playerbots work
 * (GPL-2.0, autonomy v0.12); this is a different design, decided for CoA (simulated run, no queue,
 * no group object, no instance).
 *
 * Bosses and times come from the CoA data (coa-local MCP: world DB 2.9.3, Dungeon Clear
 * test runs). World thread only. Config: AiPlayerbot.CoaWorld.DungeonSim.*, off by default.
 */

#include "AscensionRaidReleasePolicy.h"
#include "CoaQuietAchievements.h"
#include "CoaWorldBots.h"
#include "CoaWorldDungeonSimRules.h"
#include "CoaWorldItemOrigin.h"
#include "CoaWorldSimExclude.h"
#include "CoaWorldSimGuildRules.h"
#include "CoaWorldState.h"
#include "CoaWorldStateRules.h"

#include "Chat.h"
#include "ChatCommand.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "Formulas.h"
#include "Item.h"
#include "ItemUsageValue.h"
#include "LFGMgr.h"
#include "Log.h"
#include "LootMgr.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "PlayerbotAIConfig.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "RandomPlayerbotMgr.h"
#include "ReputationMgr.h"
#include "ScriptMgr.h"
#include "StringFormat.h"
#include "Timer.h"
#include "World.h"
#include "WorldSession.h"

#include <algorithm>
#include <deque>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace Acore::ChatCommands;

namespace
{
    using namespace CoaWorld;

    struct DungeonDef
    {
        uint32 mapId;
        char const* name;
        uint8 minLevel;          // bots of this level band go
        uint8 maxLevel;
        uint32 medianMinutes;    // median clear time of the DC bench (normal)
        std::vector<uint32> bosses;
    };

    // Classic dungeons of CoA: bosses (level 63 and below) and median clear times from coa-local.
    std::vector<DungeonDef> const DUNGEONS = {
        { 389, "Ragefire Chasm", 13, 16, 27, { 11517, 11518, 11519, 11520 } },
        { 36, "Deadmines", 16, 21, 25, { 644, 3586, 642, 645, 646, 647, 1763, 639 } },
        { 43, "Wailing Caverns", 17, 21, 47, { 3653, 3669, 3671, 5912, 3670, 3673, 3674, 5775 } },
        { 34, "Stormwind Stockade", 21, 29, 19, { 1696, 1663, 1720, 1666, 1717, 1716 } },
        { 33, "Shadowfang Keep", 17, 26, 26, { 3914, 3886, 3887, 4278, 4279, 3872, 3927, 4274, 14682, 4275, 10000 } },
        { 48, "Blackfathom Deeps", 22, 28, 39, { 4831, 4887, 4830, 6243, 12902, 4832, 4829 } },
        { 90, "Gnomeregan", 27, 34, 29, { 7079, 6229, 6235, 6228, 7800 } },
        { 47, "Razorfen Kraul", 25, 33, 46, { 6168, 4424, 4428, 4420, 4425, 4842, 4421, 4422 } },
        { 129, "Razorfen Downs", 34, 41, 29, { 7356, 7357, 7354, 8567, 14686, 7358 } },
        { 189, "Scarlet Monastery", 29, 42, 14, { 3983, 6488, 6489, 6490, 3974, 4543, 14693, 6487, 3975, 4542, 3976, 3977 } },
        { 70, "Uldaman", 37, 47, 26, { 6910, 7228, 6906, 7023, 7206, 4854, 7291, 2748 } },
        { 209, "Zul'Farrak", 42, 48, 27, { 7604, 10080, 10082, 7271, 7272, 7795, 7797, 10081, 7267, 8127 } },
        { 349, "Maraudon", 44, 51, 40, { 12236, 12237, 12258, 13282, 12225, 12203, 13596, 13601, 12201 } },
        { 109, "Sunken Temple", 47, 55, 47, { 8580, 5708, 5712, 5720, 5716, 5717, 5719, 5711, 5721, 5722, 5710, 5709 } },
        { 230, "Blackrock Depths", 48, 59, 60, { 9025, 9018, 9024, 9319, 9543, 9016, 9056, 9017, 9034, 9035, 9042, 9499, 9502, 9537, 9036, 9037, 9038, 9040, 9041, 8923, 8983, 9033, 9039, 9156, 9938, 8929, 9019 } },
        { 229, "Blackrock Spire", 54, 60, 40, { 9219, 10263, 9217, 9218, 9236, 9196, 9237, 9596, 9718, 9736, 10220, 10509, 10596, 9568, 9816, 10376, 10899, 10363, 10429, 10430, 10162 } },
        { 429, "Dire Maul", 53, 60, 23, { 14349, 11490, 13280, 14327, 14354, 11491, 11492, 14241, 11467, 14321, 14322, 14323, 14326, 11487, 11488, 11489, 14308, 14324, 11486, 11496, 14325, 11501 } },
        { 289, "Scholomance", 55, 60, 43, { 10433, 10432, 10502, 10504, 10505, 10507, 10901, 11261, 1853, 10503, 11622, 14861, 10508 } },
        { 329, "Stratholme", 54, 60, 46, { 10516, 10558, 11082, 10393, 10435, 10808, 10436, 10437, 10809, 10811, 10917, 10997, 11032, 10438, 10440, 10812 } },
    };

    struct Settings
    {
        bool enabled = false;
        uint32 maxLevel = 0;          // no dungeon for levels above it (0: all)
        uint32 groupsPerFaction = 0;  // 0: one a side for every 250 bots online
        uint32 factionIntervalSeconds = 600;
        uint32 botCooldownMinutes = 120;
        uint32 gatherMinutes = 6;
        uint32 durationPct = 100;
        uint32 durationSpreadPct = 25;
        uint32 xpPct = 100;
        bool announce = true;
        uint32 heroicMinItemLevel = 52;  // a group of level 60 this well geared goes heroic (0: never)
        uint32 mythicMinItemLevel = 58;  // and mythic when the group's mean is here (0: never)
        uint32 level60RunsPerDay = 3;    // runs a day wanted for each level 60 (0: only GroupsPerFaction)
        uint32 maxBossesPerRun = 12;     // a big dungeon: 4 to this many bosses killed (0: all of them)
        uint32 level60AwayPct = 12;      // at most this share of a side's level 60 online away in a dungeon at once
        bool reputation = true;          // the bosses' reputation on kill, as a real run gives it
    };

    Settings settings;

    // With the normal loot alone, level 60 bots stop at item level 57 and never see an epic. A group of 60 with the
    // gear for it goes heroic, then mythic, and the bosses' loot is the heroic (difficulty_entry_1) or mythic
    // (difficulty_entry_2) one of the world DB: epics of item level 61 and 64 in the 60 dungeons.
    using namespace CoaWorldDungeonSimRules;
    char const* const SIM_TIER_NAMES[] = { "normal", "heroic", "mythic" };

    // The mean item level of the 15 pieces every character wears (an empty slot counts 0).
    uint32 BotWornItemLevel(Player* bot)
    {
        static uint8 const SLOTS[SIM_WORN_SLOTS] = { EQUIPMENT_SLOT_HEAD, EQUIPMENT_SLOT_NECK, EQUIPMENT_SLOT_SHOULDERS,
            EQUIPMENT_SLOT_BACK, EQUIPMENT_SLOT_CHEST, EQUIPMENT_SLOT_WRISTS, EQUIPMENT_SLOT_HANDS, EQUIPMENT_SLOT_WAIST,
            EQUIPMENT_SLOT_LEGS, EQUIPMENT_SLOT_FEET, EQUIPMENT_SLOT_FINGER1, EQUIPMENT_SLOT_FINGER2,
            EQUIPMENT_SLOT_TRINKET1, EQUIPMENT_SLOT_TRINKET2, EQUIPMENT_SLOT_MAINHAND };
        uint32 sum = 0;
        for (uint8 slot : SLOTS)
            if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                sum += item->GetTemplate()->ItemLevel;
        return WornItemLevel(sum);
    }

    SimTier BotGroupTier(std::vector<Player*> const& group)
    {
        std::vector<TierMember> members;
        for (Player* bot : group)
            members.push_back({ bot->GetLevel(), BotWornItemLevel(bot) });
        uint32 const stage = RaidRelease::ReleasedStage();
        return ReleasedTier(GroupTier(members, settings.heroicMinItemLevel, settings.mythicMinItemLevel),
                            RaidRelease::IsDungeonDifficultyReleased(RaidRelease::DungeonDifficultyHeroic, stage),
                            RaidRelease::IsDungeonDifficultyReleased(RaidRelease::DungeonDifficultyMythic, stage));
    }

    constexpr char const* PREFIX = "AiPlayerbot.CoaWorld.DungeonSim.";
    constexpr uint32 CHECK_MS = 30 * IN_MILLISECONDS;
    constexpr uint32 RETURN_WAIT_SECONDS = 15 * MINUTE;
    constexpr float AT_ENTRANCE = 25.0f;

    enum class Phase : uint8
    {
        Gathering,
        Inside,
        Returning,
    };

    struct Reward
    {
        uint32 xp = 0;
        uint32 money = 0;
        std::vector<std::pair<uint32, uint32>> items;  // item, count
        bool given = false;
    };

    // Runs a side may have going at once: the configured count, or with 0 one for every 250 bots online.
    // The realm's day (local midnight), the same across a restart (CoaWorldState::TodaySince starts at the start).
    int64 SimDay(time_t now) { return int64(Acore::Time::GetLocalHourTimestamp(now, 0, false)) / DAY; }

    uint32 GroupsWanted()
    {
        return CoaWorldDungeonSimRules::GroupsPerFaction(settings.groupsPerFaction, CoaWorld::OnlineRandomBots());
    }

    // Level 60 groups a side runs at once for Level60RunsPerDay (CoaWorldDungeonSimRules::Level60Groups).
    uint32 Level60GroupsWanted(TeamId team)
    {
        uint32 level60 = 0;
        for (auto const& [guid, bot] : RandomBots())
            if (bot && bot->IsInWorld() && bot->GetTeamId() == team && bot->GetLevel() >= SIM_TIER_LEVEL)
                ++level60;
        return Level60Groups(level60, settings.level60RunsPerDay, settings.level60AwayPct);
    }

    struct Run
    {
        uint32 id = 0;
        TeamId team = TEAM_ALLIANCE;
        DungeonDef const* dungeon = nullptr;
        WorldLocation entrance;
        std::vector<ObjectGuid> members;
        Phase phase = Phase::Gathering;
        time_t until = 0;
        bool rolled = false;
        bool spoke = false;
        std::vector<uint32> killed;
        std::unordered_map<ObjectGuid, Reward> rewards;
        uint32 level = 0;  // the group's mean level
        SimTier tier = SIM_NORMAL;
        time_t startedAt = 0, enteredAt = 0, insideUntil = 0;

        uint32 Owner() const { return BOT_OWNER_DUNGEON_SIM_BASE + id; }
    };


    // The dungeon's name as the bots say it (the French client's names).
    std::string DungeonName(DungeonDef const& d, bool fr)
    {
        if (!fr)
            return d.name;
        switch (d.mapId)
        {
            case 389: return "Gouffre de Ragefeu";
            case 36: return "Mortemines";
            case 43: return "Cavernes des lamentations";
            case 34: return "Prison de Hurlevent";
            case 33: return "Donjon d'Ombrecroc";
            case 48: return "Profondeurs de Brassenoire";
            case 47: return "Kraal de Tranchebauge";
            case 129: return "Souilles de Tranchebauge";
            case 189: return "Monast\u00e8re \u00e9carlate";
            case 109: return "Temple englouti";
            case 230: return "Profondeurs de Rochenoire";
            case 229: return "Pic Rochenoire";
            case 429: return "Hache-Tripes";
            default: return d.name;  // Gnomeregan, Uldaman, Zul'Farrak, Maraudon, Scholomance, Stratholme
        }
    }

    bool IsHumanPlayer(Player* player)
    {
        return player && player->IsInWorld() && !GET_PLAYERBOT_AI(player) && player->GetSession() &&
               !player->GetSession()->IsBot() && !CoaWorld::IsTestDriver(player);
    }

    class DungeonSimManager
    {
    public:
        static DungeonSimManager& Instance()
        {
            static DungeonSimManager instance;
            return instance;
        }

        bool Active() const { return !_runs.empty(); }

        void Update(uint32 diff)
        {
            _checkTimer += diff;
            if (_checkTimer < CHECK_MS)
                return;
            _checkTimer = 0;
            if (!_dailyLoaded)
                LoadDaily();

            time_t now = time(nullptr);
            for (auto itr = _runs.begin(); itr != _runs.end();)
            {
                if (UpdateRun(*itr, now))
                    ++itr;
                else
                    itr = _runs.erase(itr);
            }

            if (!settings.enabled || HumansQueued())
                return;

            uint32 const groups = GroupsWanted();
            for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
            {
                if (now < _nextStart[team])
                    continue;
                if (RunsOf(team) < groups)
                {
                    if (TryStart(team, nullptr, now))
                        _nextStart[team] = now + settings.factionIntervalSeconds;
                }
                // Beyond GroupsPerFaction, level 60 runs only, until the side's level 60 runs (those of
                // GroupsPerFaction included) give its level 60 their runs a day.
                else if (RunsOf(team, true) < Level60GroupsWanted(team) && TryStart(team, nullptr, now, true))
                    _nextStart[team] = now + std::min<uint32>(settings.factionIntervalSeconds, LEVEL60_START_SECONDS);
            }
        }

        // GM start: one run for that side now, at that dungeon if given.
        bool ForceStart(TeamId team, DungeonDef const* dungeon)
        {
            return TryStart(team, dungeon, time(nullptr));
        }

        std::string Status() const
        {
            std::string out = Acore::StringFormat("{} simulated dungeon run(s){}.", _runs.size(),
                settings.enabled ? "" : " (switched off)");
            time_t now = time(nullptr);
            for (Run const& run : _runs)
                out += Acore::StringFormat(" [{} {} {}, {} bots, {}]", run.team == TEAM_ALLIANCE ? "A" : "H",
                    run.dungeon->name,
                    run.phase == Phase::Gathering ? "gathering" : run.phase == Phase::Inside ? "inside" : "back",
                    run.members.size(),
                    run.until > now ? Acore::StringFormat("{} min", (run.until - now + 59) / 60) : std::string("-"));
            return out;
        }

        // Ends every run: the bots inside come back on the next pass of the random bot manager.
        void StopAll()
        {
            for (Run& run : _runs)
            {
                ReleaseBots(run.Owner(), true);
                for (ObjectGuid const& guid : run.members)
                    ReleaseHold(guid.GetCounter());
            }
            _runs.clear();
        }

    private:
        uint32 RunsOf(TeamId team, bool level60Only = false) const
        {
            uint32 n = 0;
            for (Run const& run : _runs)
                if (run.team == team && (!level60Only || run.level >= SIM_TIER_LEVEL))
                    ++n;
            return n;
        }

        // A real player waiting in the Dungeon Finder: the bots fill that queue instead
        // (RandomPlayerbotMgr::CheckLfgQueue), as before.
        static bool HumansQueued()
        {
            for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
            {
                if (!IsHumanPlayer(player))
                    continue;
                ObjectGuid id = player->GetGroup() ? player->GetGroup()->GetGUID() : player->GetGUID();
                lfg::LfgState state = sLFGMgr->GetState(id);
                if (state != lfg::LFG_STATE_NONE && state < lfg::LFG_STATE_DUNGEON)
                    return true;
            }
            return false;
        }

        // Today's runs of the level 60, from the table (written at the end of each run).
        void LoadDaily()
        {
            _dailyLoaded = true;
            CharacterDatabase.DirectExecute(
                "CREATE TABLE IF NOT EXISTS `coa_world_sim_daily` (`guid` INT UNSIGNED NOT NULL, `day` INT NOT NULL, "
                "`runs` INT UNSIGNED NOT NULL, PRIMARY KEY (`guid`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
            int64 const today = SimDay(time(nullptr));
            if (QueryResult result = CharacterDatabase.Query(Acore::StringFormat(
                    "SELECT `guid`, `runs` FROM `coa_world_sim_daily` WHERE `day` = {}", today)))
                do
                {
                    Field* f = result->Fetch();
                    _daily[f[0].Get<uint32>()] = { today, f[1].Get<uint32>() };
                } while (result->NextRow());
        }

        bool OnCooldown(Player* bot, time_t now) const
        {
            auto itr = _cooldown.find(bot->GetGUID().GetCounter());
            if (itr != _cooldown.end() && itr->second > now)
                return true;
            // A level 60 has its runs of the day (Level60RunsPerDay): never faster than a keen player.
            if (settings.level60RunsPerDay && bot->GetLevel() >= SIM_TIER_LEVEL)
            {
                auto day = _daily.find(bot->GetGUID().GetCounter());
                return day != _daily.end() && day->second.first == SimDay(now) &&
                       day->second.second >= settings.level60RunsPerDay;
            }
            return false;
        }

        // level60Only: a run of level 60 at a level 60 dungeon, or none (Level60RunsPerDay).
        bool TryStart(TeamId team, DungeonDef const* only, time_t now, bool level60Only = false)
        {
            // A member of a run going on is never taken again, even back in the world already: its run of the day
            // and its cooldown count only when the whole run ends (3.6.1: 4 runs a day for Level60RunsPerDay 3).
            std::unordered_set<uint32> busy;
            for (Run const& run : _runs)
                for (ObjectGuid const& member : run.members)
                    busy.insert(member.GetCounter());
            std::vector<Player*> free;
            for (auto const& [guid, bot] : RandomBots())
                if (bot && bot->GetTeamId() == team && IsFreeBot(bot) && !busy.count(guid.GetCounter()) &&
                    !OnCooldown(bot, now) && !IsHeld(bot->GetGUID().GetCounter()) && !SimExcluded(bot) &&
                    (!level60Only || bot->GetLevel() >= SIM_TIER_LEVEL))
                    free.push_back(bot);
            if (free.size() < 5)
                return false;

            std::vector<DungeonDef const*> order;
            for (DungeonDef const& d : DUNGEONS)
                if ((!only || &d == only) && (!level60Only || d.maxLevel >= SIM_TIER_LEVEL) &&
                    (only || !settings.maxLevel || d.maxLevel <= settings.maxLevel))
                    order.push_back(&d);
            std::shuffle(order.begin(), order.end(), std::mt19937(urand(0, 0x7FFFFFFF)));
            std::vector<Player*> freeAtTier;
            for (Player* bot : free)
                if (bot->GetLevel() >= SIM_TIER_LEVEL)
                    freeAtTier.push_back(bot);
            if (TierFirstWanted(uint32(freeAtTier.size())) && !PickRoles(freeAtTier, IsTankBot, IsHealBot).empty())
                TierFirst(order, [](DungeonDef const* d) { return uint32(d->maxLevel); });

            for (DungeonDef const* dungeon : order)
            {
                // The spot outside the portal, where leaving the dungeon puts you.
                AreaTriggerTeleport const* door = sObjectMgr->GetGoBackTrigger(dungeon->mapId);
                if (!door)
                    continue;
                WorldLocation entrance(door->target_mapId, door->target_X, door->target_Y, door->target_Z,
                    door->target_Orientation);

                std::vector<Player*> group = PickGroup(free, *dungeon, entrance);
                if (group.size() < 5)
                    continue;

                Run run;
                run.id = ++_lastId;
                run.team = team;
                run.dungeon = dungeon;
                run.entrance = entrance;
                run.until = now + settings.gatherMinutes * MINUTE;
                run.startedAt = now;
                for (Player* bot : group)
                    run.level += bot->GetLevel();
                run.level /= uint32(group.size());
                run.tier = BotGroupTier(group);

                BorrowRequest request;
                request.mapId = entrance.GetMapId();
                request.goal = entrance;
                request.rally = entrance;
                request.nearRadius = 400.0f;
                request.teleport = true;
                for (Player* bot : group)
                    if (SendBot(run.Owner(), bot, request))
                        run.members.push_back(bot->GetGUID());

                if (run.members.size() < 3)
                {
                    ReleaseBots(run.Owner(), true);
                    continue;
                }

                if (settings.announce)
                    Announce(run, group.front());

                LOG_INFO("playerbots.coa", "CoA World: simulated {} run ({}) for {} ({} bots gathering)", dungeon->name,
                    SIM_TIER_NAMES[run.tier], team == TEAM_ALLIANCE ? "the Alliance" : "the Horde", run.members.size());
                _runs.push_back(std::move(run));
                return true;
            }
            return false;
        }

        // One tank, one healer, three others, all of the dungeon's level; the nearest to the door first.
        std::vector<Player*> PickGroup(std::vector<Player*> const& free, DungeonDef const& dungeon,
                                       WorldLocation const& entrance) const
        {
            std::vector<Player*> fit;
            for (Player* bot : free)
                if (bot->GetLevel() >= dungeon.minLevel && bot->GetLevel() <= dungeon.maxLevel)
                    fit.push_back(bot);
            if (fit.size() < 5)
                return {};

            // The fewest runs today first, then the gear band, the best first, then the nearest (PickBefore).
            std::unordered_map<Player*, PickKey> keys;
            int64 const today = SimDay(time(nullptr));
            for (Player* bot : fit)
            {
                bool const at60 = bot->GetLevel() >= SIM_TIER_LEVEL;
                auto day = _daily.find(bot->GetGUID().GetCounter());
                keys[bot] = { at60 && day != _daily.end() && day->second.first == today ? day->second.second : 0,
                              at60 ? GearBand(BotWornItemLevel(bot)) : 0,
                              bot->GetMapId() == entrance.GetMapId() ? bot->GetExactDist(&entrance) : 1e9f };
            }
            std::sort(fit.begin(), fit.end(), [&keys](Player* a, Player* b) { return PickBefore(keys[a], keys[b]); });
            auto const levelOf = [](Player* bot) { return uint32(bot->GetLevel()); };
            // 3.6.1 (SimGuildGroups): a group of one guild when 3 of its bots can make it with others, the guild drawn
            // evenly among those with enough free bots here; else the group as before.
            if (SimGuildGroups())
            {
                auto const guildOf = [](Player* bot) { return uint32(bot->GetGuildId()); };
                uint32 const guild = CoaWorldSimGuildRules::PickGuild(fit, guildOf,
                    CoaWorldSimGuildRules::GUILD_DUNGEON_MIN, urand(0, 0x7FFFFFFF));
                if (guild)
                {
                    std::vector<Player*> group = PickTierGroup(CoaWorldSimGuildRules::GuildFirst(fit, guildOf, guild),
                                                               levelOf, IsTankBot, IsHealBot);
                    if (CoaWorldSimGuildRules::CountOf(group, guildOf, guild) >= CoaWorldSimGuildRules::GUILD_DUNGEON_MIN)
                        return group;
                }
            }
            return PickTierGroup(fit, levelOf, IsTankBot, IsHealBot);
        }

        static bool IsTankBot(Player* bot) { return PlayerbotAI::IsTank(bot, true); }
        static bool IsHealBot(Player* bot) { return PlayerbotAI::IsHeal(bot, true); }

        // (Lines to move to IA MIND's phrase bank.)
        void Announce(Run const& run, Player* leader)
        {
            PlayerbotAI* botAI = GET_PLAYERBOT_AI(leader);
            if (!botAI)
                return;
            static std::vector<char const*> const lines = {
                "LFM {}, got tank and heal, meeting at the stone",
                "{} run forming, all roles in, heading there now",
                "anyone up for {}? group's full, going in a few",
                "{} with a full group, see you inside",
            };
            static std::vector<char const*> const linesFr = {
                "LFM {}, on a tank et heal, rdv \u00e0 la pierre",
                "groupe {} mont\u00e9, tous les r\u00f4les sont l\u00e0, on y va",
                "qui pour {} ? groupe complet, on part dans pas longtemps",
                "{} avec un groupe complet, \u00e0 tout' dedans",
            };
            static std::vector<char const*> const linesDe = {
                "LFM {}, tank und heal sind da, treffpunkt am stein",
                "{} gruppe steht, alle rollen da, gehen jetzt los",
                "wer hat bock auf {}? gruppe voll, gehen gleich rein",
                "{} mit voller gruppe, bis gleich drin",
            };
            bool const fr = BotsFrench();
            auto const& pool = fr ? linesFr : BotsGerman() ? linesDe : lines;
            std::string line = Acore::StringFormat(pool[urand(0, pool.size() - 1)], DungeonName(*run.dungeon, fr));
            // The bank's line when it has one.
            if (!BotLine(leader, "dsim_lfm", { { "dungeon", run.dungeon->name }, { "need", "1 dps" } }) && BotChatOn())
                botAI->SayToChannel(line, LOOKING_FOR_GROUP);
        }

        // false: the run is over.
        bool UpdateRun(Run& run, time_t now)
        {
            switch (run.phase)
            {
                case Phase::Gathering:
                {
                    // Invited by a player meanwhile, or taken by a group: the run goes on without it, or not at all.
                    for (ObjectGuid const& guid : ForgetTaken(run.Owner()))
                        std::erase(run.members, guid);
                    uint32 there = 0;
                    uint32 online = 0;
                    for (ObjectGuid const& guid : run.members)
                    {
                        Player* bot = ObjectAccessor::FindPlayer(guid);
                        if (!bot || !bot->IsInWorld())
                            continue;
                        ++online;
                        if (bot->GetMapId() == run.entrance.GetMapId() && bot->GetExactDist(&run.entrance) < AT_ENTRANCE)
                            ++there;
                    }
                    if (online < 3)
                    {
                        ReleaseBots(run.Owner(), true);
                        return false;
                    }
                    if (there < online && now < run.until)
                        return true;
                    Enter(run, now);
                    return !run.members.empty();
                }
                case Phase::Inside:
                    if (now < run.until)
                        return true;
                    // Out again: RandomPlayerbotMgr logs them back in at the door.
                    for (ObjectGuid const& guid : run.members)
                        ReleaseHold(guid.GetCounter());
                            run.phase = Phase::Returning;
                    run.until = now + RETURN_WAIT_SECONDS;
                    return true;
                case Phase::Returning:
                    return Return(run, now);
            }
            return false;
        }

        // Those at the door go in, and those still on their way when time is up if nobody sees them.
        void Enter(Run& run, time_t now)
        {
            // Heroic and mythic take longer than the normal clear the median was measured on.
            uint32 const tierPct = TierDurationPct(run.tier);
            uint32 minutes = std::max<uint32>(5, run.dungeon->medianMinutes * settings.durationPct / 100 * tierPct / 100);
            int32 spread = int32(minutes * settings.durationSpreadPct / 100);
            minutes = uint32(std::max<int32>(5, int32(minutes) + irand(-spread, spread)));

            // Looked at again: free when picked, a bot may be in a group, an instance or a queue by now. It stays there.
            std::vector<CoaWorldFreeRules::Member> state;
            for (ObjectGuid const& guid : run.members)
            {
                Player* bot = ObjectAccessor::FindPlayer(guid);
                state.push_back(RunMember(bot, bot && bot->GetMapId() == run.entrance.GetMapId() &&
                                               bot->GetExactDist(&run.entrance) < AT_ENTRANCE));
            }
            std::vector<ObjectGuid> inside;
            for (std::size_t i : CoaWorldFreeRules::GoIn(state))
                inside.push_back(run.members[i]);

            // Who is not going in goes back to its usual life, unless it does something else already.
            for (ObjectGuid const& guid : run.members)
                if (std::find(inside.begin(), inside.end(), guid) == inside.end())
                    if (Player* bot = ObjectAccessor::FindPlayer(guid); MayLeaveWorld(bot))
                        if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot))
                            botAI->rpgInfo.ChangeToIdle();
            ReleaseBots(run.Owner(), inside.empty());

            if (inside.empty())
            {
                run.members.clear();
                return;
            }

            for (ObjectGuid const& guid : inside)
            {
                Player* bot = ObjectAccessor::FindPlayer(guid);
                if (!bot)
                    continue;
                if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot))
                    botAI->rpgInfo.ChangeToIdle();
                // Through the portal: logged out at the door, where it comes back. A bot still on its
                // way (unseen, checked above) is put there first.
                if (bot->GetMapId() != run.entrance.GetMapId() || bot->GetExactDist(&run.entrance) >= AT_ENTRANCE)
                    bot->TeleportTo(run.entrance);
                HoldBot(guid.GetCounter(), now + minutes * MINUTE);
                    sRandomPlayerbotMgr.LogoutPlayerBot(guid);
            }

            // The bosses of this run: all of a small dungeon, some of a big one (MaxBossesPerRun, BossesKilled).
            std::vector<uint32> bosses = run.dungeon->bosses;
            std::shuffle(bosses.begin(), bosses.end(), std::mt19937(urand(0, 0x7FFFFFFF)));
            bosses.resize(BossesKilled(uint32(bosses.size()), settings.maxBossesPerRun, urand(0, 0x7FFFFFFF)));
            run.killed = bosses;

            run.members = inside;
            run.phase = Phase::Inside;
            run.until = now + minutes * MINUTE;
            run.enteredAt = now;
            run.insideUntil = run.until;
            LOG_DEBUG("playerbots.coa", "CoA World: {} bots entered {} for {} minutes", inside.size(), run.dungeon->name, minutes);
        }

        // Back at the door: the experience, money and loot of the run, rolled once from the bosses'
        // own tables (the first one back holds the roll), then handed to each as they log in.
        bool Return(Run& run, time_t now)
        {
            std::vector<Player*> back;
            for (ObjectGuid const& guid : run.members)
                if (Player* bot = ObjectAccessor::FindPlayer(guid))
                    if (bot->IsInWorld() && !bot->IsBeingTeleported())
                        back.push_back(bot);

            if (!run.rolled && RollNow(uint32(back.size()), uint32(run.members.size()), int64(now),
                                       int64(run.until) - int64(RETURN_WAIT_SECONDS)))
            {
                Roll(run, back);
                Record(run, now);
            }

            for (Player* bot : back)
                Give(run, bot);

            if (!run.spoke && !back.empty())
            {
                run.spoke = true;
                Speak(run, back[urand(0, back.size() - 1)]);
            }

            bool everyone = std::all_of(run.members.begin(), run.members.end(), [&run](ObjectGuid const& guid)
            {
                auto itr = run.rewards.find(guid);
                return itr != run.rewards.end() && itr->second.given;
            });
            if (everyone || now >= run.until)
            {
                for (ObjectGuid const& guid : run.members)
                {
                    _cooldown[guid.GetCounter()] = now + settings.botCooldownMinutes * MINUTE;
                    auto& day = _daily[guid.GetCounter()];
                    int64 const today = SimDay(now);
                    day = { today, day.first == today ? day.second + 1 : 1 };
                    // Kept across a restart: never more runs a day than a keen player (coa_world_sim_daily).
                    CharacterDatabase.Execute(Acore::StringFormat(
                        "REPLACE INTO `coa_world_sim_daily` (`guid`, `day`, `runs`) VALUES ({}, {}, {})",
                        guid.GetCounter(), today, day.second));
                    auto itr = run.rewards.find(guid);
                    if (sPlayerbotAIConfig.coaSelfFoundRollLog && (itr == run.rewards.end() || !itr->second.given))
                        LOG_INFO("playerbots.loot", "dungeon sim: not given to {} ({}): not back before the end of the return",
                                 guid.GetCounter(), run.dungeon->name);
                }
                return false;
            }
            return true;
        }

        void Roll(Run& run, std::vector<Player*> const& back)
        {
            Player* holder = back.front();
            run.rolled = true;
            ContentLevels content = GetContentLevelsForMapAndZone(run.dungeon->mapId, 0);
            uint32 money = 0;
            uint32 bossLevelSum = 0;
            std::vector<std::pair<uint32, uint32>> items;

            for (uint32 entry : run.killed)
            {
                CreatureTemplate const* cInfo = sObjectMgr->GetCreatureTemplate(entry);
                if (!cInfo)
                    continue;
                // The heroic or mythic boss, with its own loot, when the world DB has it.
                if (run.tier != SIM_NORMAL && cInfo->DifficultyEntry[run.tier - 1])
                    if (CreatureTemplate const* tiered = sObjectMgr->GetCreatureTemplate(cInfo->DifficultyEntry[run.tier - 1]))
                        if (tiered->lootid)
                            cInfo = tiered;
                bossLevelSum += cInfo->maxlevel;
                money += urand(cInfo->mingold, std::max(cInfo->mingold, cInfo->maxgold));
                if (!cInfo->lootid)
                    continue;

                Loot loot;
                loot.FillLoot(cInfo->lootid, LootTemplates_Creature, holder, false, true);
                for (LootItem const& item : loot.items)
                    if (item.itemid && sObjectMgr->GetItemTemplate(item.itemid))
                        items.emplace_back(item.itemid, std::max<uint32>(1, item.count));
            }

            // Experience: each boss as an elite kill, plus the trash between bosses (about four elite
            // kills per boss), shared by five as the core shares a group's kills.
            uint32 kills = run.killed.empty() ? 1 : uint32(run.killed.size());
            uint8 bossLevel = uint8(bossLevelSum / kills);
            uint32 share = std::max<uint32>(1, uint32(run.members.size()));
            for (ObjectGuid const& guid : run.members)
            {
                Reward& reward = run.rewards[guid];
                reward.money = money / share;
                Player* bot = ObjectAccessor::FindPlayer(guid);
                uint8 level = bot ? bot->GetLevel() : bossLevel;
                uint32 perKill = Acore::XP::BaseGain(level, bossLevel, content) * 2;
                reward.xp = perKill * kills * 5 / share * settings.xpPct / 100;
            }

            // Each piece to one member, as the rolls would have done (LootWinners): a member it is an upgrade for, else
            // one who can wear it, else any; the fewest pieces of this run first (3.1.8: it was always a member at
            // random; G3 of 3 December: three heroic epics to the same bot).
            for (auto const& item : items)
            {
                ItemTemplate const* proto = sObjectMgr->GetItemTemplate(item.first);
                std::vector<LootCandidate> candidates;
                uint32 wanting = 0;
                for (ObjectGuid const& guid : run.members)
                {
                    LootCandidate c{ false, false, uint32(run.rewards[guid].items.size()), false };
                    c.back = std::any_of(back.begin(), back.end(), [&guid](Player* b) { return b->GetGUID() == guid; });
                    if (Player* member = c.back ? ObjectAccessor::FindPlayer(guid) : nullptr)
                    {
                        if (PlayerbotAI* memberAI = GET_PLAYERBOT_AI(member))
                        {
                            ItemUsage const usage = memberAI->GetAiObjectContext()
                                                        ->GetValue<ItemUsage>("item usage", std::to_string(item.first))
                                                        ->Get();
                            c.wants = usage == ITEM_USAGE_EQUIP || usage == ITEM_USAGE_REPLACE;
                        }
                        c.canWear = proto && proto->InventoryType != INVTYPE_NON_EQUIP &&
                                    (!proto->GetSkill() || member->GetSkillValue(proto->GetSkill())) &&
                                    member->BotCanUseItem(proto) == EQUIP_ERR_OK;
                    }
                    wanting += c.wants ? 1 : 0;
                    candidates.push_back(c);
                }
                std::vector<size_t> const winners = LootWinners(candidates);
                if (winners.empty())
                    continue;  // nobody back: never, the roll waits for one (RollNow)
                size_t const pick = winners[urand(0, winners.size() - 1)];
                ObjectGuid const winner = run.members[pick];
                run.rewards[winner].items.push_back(item);
                if (sPlayerbotAIConfig.coaSelfFoundRollLog)
                {
                    Player* member = ObjectAccessor::FindPlayer(winner);
                    LOG_INFO("playerbots.loot", "dungeon sim: item {} to {} ({}, {} member(s) wanted it)", item.first,
                             member ? member->GetName() : std::to_string(winner.GetCounter()),
                             wanting ? "an upgrade" : candidates[pick].canWear ? "at random, can wear it" : "at random",
                             wanting);
                }
            }
        }

        // For monde.json: today's totals and the last runs, counted when the loot is rolled.
        void Record(Run const& run, time_t now)
        {
            int64 const since = CoaWorldState::TodaySince(now);
            if (_today.since != since)
                _today = Today{ since };
            ++_today.runs;
            _today.bossKills += uint32(run.killed.size());
            uint32 items = 0;
            for (auto const& [guid, reward] : run.rewards)
                items += uint32(reward.items.size());
            _today.items += items;
            CoaWorldState::RunRow row;
            row.map = run.dungeon->mapId;
            row.levelMin = row.levelMax = run.level;
            row.tier = uint32(run.tier);
            (run.team == TEAM_ALLIANCE ? row.alliance : row.horde) = uint32(run.members.size());
            row.duration = uint32(run.insideUntil - run.enteredAt);
            row.bosses = uint32(run.killed.size());
            row.items = items;
            CoaWorldState::Run(row, now);
            _last.push_front({ run.dungeon, uint32(run.members.size()), uint32(run.insideUntil - run.enteredAt),
                               uint32(run.killed.size()), run.level, now, run.tier });
            if (_last.size() > 8)
                _last.pop_back();
        }

    public:
        std::string Json(time_t now)
        {
            if (!settings.enabled && _runs.empty())
                return "null";
            using CoaWorldStateRules::Quote;
            std::string running = "[";
            for (Run const& run : _runs)
            {
                char const* phase = run.phase == Phase::Gathering ? "gathering" : run.phase == Phase::Inside ? "inside" : "back";
                time_t const ends = run.phase == Phase::Gathering ? 0 : run.insideUntil;
                running += std::string(running.size() > 1 ? "," : "") + "{\"dungeon\":" + std::to_string(run.dungeon->mapId) +
                           ",\"dungeonName\":" + Quote(run.dungeon->name) +
                           ",\"faction\":" + (run.team == TEAM_ALLIANCE ? "\"alliance\"" : "\"horde\"") +
                           ",\"level\":" + std::to_string(run.level) + ",\"tier\":\"" + SIM_TIER_NAMES[run.tier] + "\"" +
                           ",\"bots\":" + std::to_string(run.members.size()) +
                           ",\"phase\":\"" + phase + "\",\"startedAt\":" + std::to_string(int64(run.startedAt)) +
                           ",\"endsAt\":" + CoaWorldStateRules::DateOrNull(ends) + ",\"bosses\":" + std::to_string(run.killed.size()) + "}";
            }
            int64 const since = CoaWorldState::TodaySince(now);
            if (_today.since != since)
                _today = Today{ since };
            std::string last = "[";
            for (Done const& d : _last)
                last += std::string(last.size() > 1 ? "," : "") + "{\"dungeon\":" + std::to_string(d.dungeon->mapId) +
                        ",\"dungeonName\":" + Quote(d.dungeon->name) + ",\"level\":" + std::to_string(d.level) +
                        ",\"tier\":\"" + SIM_TIER_NAMES[d.tier] + "\"" +
                        ",\"bots\":" + std::to_string(d.bots) +
                        ",\"durationS\":" + std::to_string(d.durationS) + ",\"bossesKilled\":" + std::to_string(d.bosses) +
                        ",\"at\":" + std::to_string(int64(d.at)) + "}";
            return "{\"running\":" + running + "],\"today\":{\"since\":" + std::to_string(_today.since) +
                   ",\"runs\":" + std::to_string(_today.runs) + ",\"bossKills\":" + std::to_string(_today.bossKills) +
                   ",\"items\":" + std::to_string(_today.items) + "},\"last\":" + last + "]}";
        }

    private:
        struct Today
        {
            int64 since = 0;
            uint32 runs = 0, bossKills = 0, items = 0;
        };
        struct Done
        {
            DungeonDef const* dungeon;
            uint32 bots, durationS, bosses;
            uint32 level;  // the group's mean level
            time_t at;
            SimTier tier;
        };
        Today _today;
        std::deque<Done> _last;

        void Give(Run& run, Player* bot)
        {
            auto itr = run.rewards.find(bot->GetGUID());
            if (itr == run.rewards.end() || itr->second.given)
                return;
            Reward& reward = itr->second;
            reward.given = true;
            CoaQuietAchievements::Scope quiet(bot);  // 3.2: a simulated run's level-ups and loot are never announced

            if (reward.xp && bot->GetLevel() < sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL))
                bot->GiveXP(reward.xp, nullptr);
            if (reward.money)
                bot->ModifyMoney(int32(reward.money));
            uint32 stored = 0;
            for (auto const& [itemId, count] : reward.items)
            {
                ItemPosCountVec dest;
                if (bot->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, itemId, count) == EQUIP_ERR_OK)
                {
                    CoaWorld::NoteItemOrigin(bot->StoreNewItem(dest, itemId, true), "dungeonsim", run.dungeon->mapId);
                    ++stored;
                }
            }
            std::string reputation;
            if (settings.reputation)
                reputation = GiveReputation(run, bot);
            // What each member got, as it got it (gear60 bench G6: the reputation of a heroic run seen on one member
            // of five, the others' pieces not in their bags; this line tells a lost reward from a member not back).
            if (sPlayerbotAIConfig.coaSelfFoundRollLog)
                LOG_INFO("playerbots.loot", "dungeon sim: given to {} ({} {}): {} of {} piece(s) stored, reputation{}",
                         bot->GetName(), run.dungeon->name, SIM_TIER_NAMES[run.tier], stored, reward.items.size(),
                         reputation.empty() ? std::string(" none") : reputation);
        }

        // The reputation the bosses killed give on kill (creature_onkill_reputation of the normal boss), as
        // Player::RewardReputation gives it: the core's gain for the boss's level, up to the row's cap. The Argent
        // Dawn of Stratholme and Scholomance, the factions of the raids later: the way to the reputation vendors'
        // epics. Bosses only: the trash of a real run gives more.
        // Returns what it gave, " faction +gain (before->after)" for each part, for the log.
        std::string GiveReputation(Run const& run, Player* bot)
        {
            std::string given;
            bool const alliance = bot->GetTeamId(true) == TEAM_ALLIANCE;
            for (uint32 entry : run.killed)
            {
                CreatureTemplate const* cInfo = sObjectMgr->GetCreatureTemplate(entry);
                ReputationOnKillEntry const* rep = sObjectMgr->GetReputationOnKilEntry(entry);
                if (!cInfo || !rep)
                    continue;
                struct Part
                {
                    uint32 faction, cap;
                    float value;
                    bool second;
                };
                Part const parts[] = { { rep->RepFaction1, rep->ReputationMaxCap1, rep->RepValue1, false },
                                       { rep->RepFaction2, rep->ReputationMaxCap2, rep->RepValue2, true } };
                for (Part const& part : parts)
                {
                    if (!part.faction || !OnKillFactionFor(rep->TeamDependent, part.second, alliance))
                        continue;
                    FactionEntry const* faction = sFactionStore.LookupEntry(part.faction);
                    if (!faction)
                        continue;
                    float const gain = bot->CalculateReputationGain(REPUTATION_SOURCE_KILL, cInfo->maxlevel, part.value,
                                                                    int32(part.faction));
                    int32 const before = bot->GetReputationMgr().GetReputation(faction);
                    bot->GetReputationMgr().ModifyReputation(faction, gain, false, static_cast<ReputationRank>(part.cap));
                    given += Acore::StringFormat(" {} {:+.0f} ({}->{})", part.faction, gain, before,
                                                 bot->GetReputationMgr().GetReputation(faction));
                }
            }
            return given;
        }

        // One word on the way out: pleased with a good drop, tired otherwise. To guild chat when the
        // bot has a guild, else aloud at the door. (Lines to move to IA MIND's phrase bank.)
        void Speak(Run const& run, Player* bot)
        {
            PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
            if (!botAI)
                return;

            bool goodDrop = false;
            for (auto const& [guid, reward] : run.rewards)
                for (auto const& [itemId, count] : reward.items)
                    if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId))
                        goodDrop |= proto->Quality >= ITEM_QUALITY_RARE;

            static std::vector<char const*> const happy = { "finally a drop from {}", "gg, {} was generous today",
                "{} done, and a blue at last", "good {} run, ty all" };
            static std::vector<char const*> const plain = { "gg", "{} done, gg all", "ty for the {} run",
                "{} cleared, nothing for me again", "gg, that was a long {}" };
            static std::vector<char const*> const happyFr = { "enfin un drop sur {}", "gg, {} a \u00e9t\u00e9 g\u00e9n\u00e9reux aujourd'hui",
                "{} fini, et enfin un bleu", "bon run {}, merci \u00e0 tous" };
            static std::vector<char const*> const plainFr = { "gg", "{} fini, gg \u00e0 tous", "merci pour le run {}",
                "{} clean, encore rien pour moi", "gg, c'\u00e9tait long {}" };
            static std::vector<char const*> const happyDe = { "endlich ein drop in {}", "gg, {} war heute gro\u00dfz\u00fcgig",
                "{} durch, und endlich was blaues", "guter {} run, danke an alle" };
            static std::vector<char const*> const plainDe = { "gg", "{} durch, gg an alle", "danke f\u00fcr den {} run",
                "{} clear, wieder nix f\u00fcr mich", "gg, das war ein langes {}" };
            bool const fr = BotsFrench();
            bool const de = !fr && BotsGerman();
            auto const& pool = goodDrop ? (fr ? happyFr : de ? happyDe : happy) : (fr ? plainFr : de ? plainDe : plain);
            std::string line = Acore::StringFormat(pool[urand(0, pool.size() - 1)], DungeonName(*run.dungeon, fr));
            // The bank's line first, with the run's best item for %item.
            std::string item;
            for (auto const& [guid, reward] : run.rewards)
                for (auto const& [itemId, count] : reward.items)
                    if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId))
                        if (proto->Quality >= ITEM_QUALITY_RARE)
                            item = proto->Name1;
            if (BotLine(bot, goodDrop ? "dsim_back_drop" : "dsim_back_plain", { { "dungeon", run.dungeon->name }, { "item", item } }))
                return;
            if (!BotChatOn())
                return;
            if (bot->GetGuildId())
                botAI->SayToGuild(line);
            else
                botAI->Say(line);
        }

        std::vector<Run> _runs;
        std::unordered_map<uint32, time_t> _cooldown;
        std::unordered_map<uint32, std::pair<int64, uint32>> _daily;  // bot -> (day, runs that day)
        bool _dailyLoaded = false;
        time_t _nextStart[2] = { 0, 0 };
        uint32 _checkTimer = 0;
        uint32 _lastId = 0;
    };

    DungeonSimManager& Sim() { return DungeonSimManager::Instance(); }

    void LoadSettings()
    {
        auto key = [](char const* name) { return std::string(PREFIX) + name; };
        settings.enabled = sConfigMgr->GetOption<bool>(key("Enable"), true, false);
        LoadSimExclude();  // shared with RaidSim: a second call with the same lists does nothing
        // 3.2.3: 0 (the default) = one group a side for every 250 bots online (500 = 2, 1 000 = 4, 2 000 = 8).
        // Above its maximum: the maximum, and told.
        auto capped = [&key](char const* name, uint32 byDefault, uint32 most)
        {
            uint32 const value = sConfigMgr->GetOption<uint32>(key(name), byDefault, false);
            if (value > most)
                LOG_WARN("playerbots.coa", "{} = {}: {} is the most, taken as {}", key(name), value, most, most);
            return std::min(value, most);
        };
        settings.groupsPerFaction = capped("GroupsPerFaction", 0, CoaWorldDungeonSimRules::MAX_GROUPS_SET);
        settings.maxLevel = sConfigMgr->GetOption<uint32>(key("MaxLevel"), 0, false);
        settings.factionIntervalSeconds = sConfigMgr->GetOption<uint32>(key("FactionIntervalSeconds"), 600, false);
        settings.botCooldownMinutes = sConfigMgr->GetOption<uint32>(key("BotCooldownMinutes"), 120, false);
        settings.gatherMinutes = std::clamp<uint32>(sConfigMgr->GetOption<uint32>(key("GatherMinutes"), 6, false), 1, 30);
        settings.durationPct = std::clamp<uint32>(sConfigMgr->GetOption<uint32>(key("DurationPct"), 100, false), 20, 500);
        settings.durationSpreadPct = std::min<uint32>(90, sConfigMgr->GetOption<uint32>(key("DurationSpreadPct"), 25, false));
        settings.xpPct = std::min<uint32>(1000, sConfigMgr->GetOption<uint32>(key("XpPct"), 100, false));
        settings.announce = sConfigMgr->GetOption<bool>(key("Announce"), true, false);
        settings.heroicMinItemLevel = sConfigMgr->GetOption<uint32>(key("HeroicMinItemLevel"), 52, false);
        settings.mythicMinItemLevel = sConfigMgr->GetOption<uint32>(key("MythicMinItemLevel"), 58, false);
        settings.level60RunsPerDay = capped("Level60RunsPerDay", 3, 12);
        settings.maxBossesPerRun = sConfigMgr->GetOption<uint32>(key("MaxBossesPerRun"), 12, false);
        if (settings.maxBossesPerRun)
            settings.maxBossesPerRun = std::clamp<uint32>(settings.maxBossesPerRun, 4, 30);
        settings.level60AwayPct = capped("Level60AwayPercent", 12, 50);
        settings.reputation = sConfigMgr->GetOption<bool>(key("Reputation"), true, false);
    }

    DungeonDef const* FindDungeon(std::string name)
    {
        std::transform(name.begin(), name.end(), name.begin(), ::tolower);
        for (DungeonDef const& d : DUNGEONS)
        {
            std::string dn = d.name;
            std::transform(dn.begin(), dn.end(), dn.begin(), ::tolower);
            if (dn.find(name) != std::string::npos)
                return &d;
        }
        return nullptr;
    }
}

class CoaWorldDungeonSimWorldScript : public WorldScript
{
public:
    CoaWorldDungeonSimWorldScript()
        : WorldScript("CoaWorldDungeonSimWorldScript", { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_UPDATE })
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
        // Switched off with runs going on: they come back on their own.
        if (settings.enabled || Sim().Active())
            Sim().Update(diff);
    }
};

class CoaWorldDungeonSimCommandScript : public CommandScript
{
public:
    CoaWorldDungeonSimCommandScript() : CommandScript("CoaWorldDungeonSimCommandScript") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable simTable = {
            { "status", HandleStatus, SEC_GAMEMASTER, Console::Yes },
            { "start",  HandleStart,  SEC_GAMEMASTER, Console::Yes },
            { "stop",   HandleStop,   SEC_GAMEMASTER, Console::Yes },
        };
        static ChatCommandTable worldTable = {
            { "dungeon", simTable },
        };
        static ChatCommandTable commandTable = {
            { "coaworld", worldTable },
        };
        return commandTable;
    }

    static bool HandleStatus(ChatHandler* handler)
    {
        handler->SendSysMessage(Sim().Status());
        return true;
    }

    // .coaworld dungeon start <alliance|horde> [part of a dungeon name]
    static bool HandleStart(ChatHandler* handler, std::string side, Optional<Tail> name)
    {
        TeamId team = (side == "horde" || side == "h") ? TEAM_HORDE : TEAM_ALLIANCE;
        DungeonDef const* dungeon = nullptr;
        if (name && !name->empty())
        {
            dungeon = FindDungeon(std::string(*name));
            if (!dungeon)
            {
                handler->SendSysMessage("No such dungeon in the list.");
                handler->SetSentErrorMessage(true);
                return false;
            }
        }
        if (!settings.enabled || !Sim().ForceStart(team, dungeon))
        {
            handler->SendSysMessage("No run started: switched off (AiPlayerbot.CoaWorld.DungeonSim.Enable), or no five "
                                    "free bots of the level with a tank and a healer.");
            handler->SetSentErrorMessage(true);
            return false;
        }
        handler->SendSysMessage(Sim().Status());
        return true;
    }

    static bool HandleStop(ChatHandler* handler)
    {
        Sim().StopAll();
        handler->SendSysMessage(Sim().Status());
        return true;
    }
};

void AddSC_coa_world_dungeon_sim()
{
    new CoaWorldDungeonSimWorldScript();
    new CoaWorldDungeonSimCommandScript();
}

std::string CoaWorld::DungeonSimJson(time_t now) { return DungeonSimManager::Instance().Json(now); }
