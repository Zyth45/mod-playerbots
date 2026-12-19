/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

/*
 * CoA World: the evening raids of the level 60 bots.
 *
 * The simulated dungeons stop at their mythic epics (item level 64); a player goes on in the raids. Each evening, from
 * RaidSim.Hour, a few level 60 bots of each side "were in Molten Core" with the raid, and once a week the best geared
 * "were in Zul'Gurub": the bosses' own loot tables are rolled once for the raid, a piece falls to the bots for their
 * share of the raid's seats (the rest of the raid takes the others), and among them to one it is an upgrade for, as the
 * simulated dungeons give it (CoaWorldDungeonSimRules::LootWinners). A bot is locked to a raid for its week, as a
 * player is; no gold is given. Nobody leaves the world: it is the evening's raid told by its loot.
 *
 * World thread only. Locks: characters.coa_world_raid_sim. Config: AiPlayerbot.CoaWorld.RaidSim.*.
 */

#include "AscensionRaidReleasePolicy.h"
#include "CoaQuietAchievements.h"
#include "CoaWorldBots.h"
#include "CoaWorldDungeonSimRules.h"
#include "CoaWorldItemOrigin.h"
#include "CoaWorldRaidSimRules.h"

#include "Config.h"
#include "DatabaseEnv.h"
#include "GameTime.h"
#include "Item.h"
#include "ItemUsageValue.h"
#include "Log.h"
#include "LootMgr.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "ScriptMgr.h"
#include "StringFormat.h"
#include "Timer.h"

#include <algorithm>
#include <random>
#include <set>
#include <unordered_map>
#include <vector>

namespace
{
    using namespace CoaWorld;
    using namespace CoaWorldRaidSimRules;

    struct RaidDef
    {
        uint32 mapId;
        char const* name;
        uint32 seats;
        bool best;  // the best geared of the realm, else any geared enough
        std::vector<uint32> bosses;
    };

    // Bosses of the world DB with a loot table of their own (Majordomo Executus's loot is his chest: left out).
    RaidDef const MOLTEN_CORE = { 409, "Molten Core", 40, false,
        { 12118, 11982, 12259, 12057, 12056, 12264, 12098, 11988, 11502 } };
    RaidDef const ZUL_GURUB = { 309, "Zul'Gurub", 20, true,
        { 14517, 14507, 14510, 11382, 15114, 14509, 14515, 11380, 14834 } };

    struct Settings
    {
        bool enabled = false;
        uint32 hour = 21;
        uint32 moltenCoreBots = 10;  // a side, each evening
        uint32 zulGurubBots = 10;    // a side, once a week
        uint32 zulGurubWeekday = 5;  // 0 Monday ... 6 Sunday
        uint32 minItemLevel = 58;
    };
    Settings settings;

    constexpr char const* PREFIX = "AiPlayerbot.CoaWorld.RaidSim.";
    constexpr uint32 CHECK_MS = 60 * IN_MILLISECONDS;

    // The mean item level of the 15 pieces every character wears (as the simulated dungeons count it).
    uint32 WornItemLevel(Player* bot)
    {
        static uint8 const SLOTS[CoaWorldDungeonSimRules::SIM_WORN_SLOTS] = { EQUIPMENT_SLOT_HEAD, EQUIPMENT_SLOT_NECK,
            EQUIPMENT_SLOT_SHOULDERS, EQUIPMENT_SLOT_BACK, EQUIPMENT_SLOT_CHEST, EQUIPMENT_SLOT_WRISTS,
            EQUIPMENT_SLOT_HANDS, EQUIPMENT_SLOT_WAIST, EQUIPMENT_SLOT_LEGS, EQUIPMENT_SLOT_FEET, EQUIPMENT_SLOT_FINGER1,
            EQUIPMENT_SLOT_FINGER2, EQUIPMENT_SLOT_TRINKET1, EQUIPMENT_SLOT_TRINKET2, EQUIPMENT_SLOT_MAINHAND };
        uint32 sum = 0;
        for (uint8 slot : SLOTS)
            if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                sum += item->GetTemplate()->ItemLevel;
        return CoaWorldDungeonSimRules::WornItemLevel(sum);
    }

    int64 Today(time_t now) { return DayIndex(int64(Acore::Time::GetLocalHourTimestamp(now, 0, false))); }

    uint32 HourNow(time_t now)
    {
        tm local = Acore::Time::TimeBreakdown(now);
        return uint32(local.tm_hour);
    }

    class RaidSim
    {
    public:
        static RaidSim& Instance()
        {
            static RaidSim instance;
            return instance;
        }

        void Update(uint32 diff)
        {
            _timer += diff;
            if (_timer < CHECK_MS)
                return;
            _timer = 0;
            if (!_loaded)
                Load();
            time_t const now = time(nullptr);
            int64 const today = Today(now);
            uint32 const hour = HourNow(now);
            Evening(MOLTEN_CORE, settings.moltenCoreBots, 7, today, hour);
            Evening(ZUL_GURUB, settings.zulGurubBots, settings.zulGurubWeekday, today, hour);
        }

    private:
        // Locks of this week and the day each raid last ran, from the table (row guid 0: the day).
        void Load()
        {
            _loaded = true;
            CharacterDatabase.DirectExecute(
                "CREATE TABLE IF NOT EXISTS `coa_world_raid_sim` (`guid` INT UNSIGNED NOT NULL, `map` INT UNSIGNED NOT NULL, "
                "`week` INT NOT NULL, `day` INT NOT NULL, PRIMARY KEY (`guid`, `map`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
            int64 const week = WeekIndex(Today(time(nullptr)));
            _lockWeek = week;
            if (QueryResult result = CharacterDatabase.Query("SELECT `guid`, `map`, `week`, `day` FROM `coa_world_raid_sim`"))
                do
                {
                    Field* f = result->Fetch();
                    uint32 const guid = f[0].Get<uint32>();
                    uint32 const map = f[1].Get<uint32>();
                    if (!guid)
                        _lastDay[map] = f[3].Get<int32>();
                    else if (f[2].Get<int32>() == week)
                        _locked[map].insert(guid);
                } while (result->NextRow());
        }

        void Evening(RaidDef const& raid, uint32 bots, uint32 weekday, int64 today, uint32 hour)
        {
            auto last = _lastDay.find(raid.mapId);
            if (!bots || !EveningDue(hour, settings.hour, today, last == _lastDay.end() ? -1 : last->second, weekday))
                return;
            _lastDay[raid.mapId] = today;
            CharacterDatabase.Execute(Acore::StringFormat(
                "REPLACE INTO `coa_world_raid_sim` (`guid`, `map`, `week`, `day`) VALUES (0, {}, {}, {})", raid.mapId,
                WeekIndex(today), today));
            if (!RaidRelease::IsRaidReleased(raid.mapId, RaidRelease::ReleasedStage()))
                return;
            int64 const week = WeekIndex(today);
            if (_lockWeek != week)
            {
                _lockWeek = week;
                for (auto& [map, set] : _locked)
                    set.clear();
            }
            for (TeamId team : { TEAM_ALLIANCE, TEAM_HORDE })
                Raid(raid, team, bots, week);
        }

        void Raid(RaidDef const& raid, TeamId team, uint32 bots, int64 week)
        {
            std::vector<RaidCandidate> candidates;
            std::unordered_map<uint32, Player*> byId;
            for (auto const& [guid, bot] : RandomBots())
                if (bot && bot->IsInWorld() && bot->GetTeamId() == team && bot->GetLevel() >= 60 && IsFreeBot(bot))
                {
                    uint32 const id = guid.GetCounter();
                    candidates.push_back({ id, WornItemLevel(bot), _locked[raid.mapId].count(id) > 0 });
                    byId[id] = bot;
                }
            std::shuffle(candidates.begin(), candidates.end(), std::mt19937(urand(0, 0x7FFFFFFF)));
            std::vector<Player*> raiders;
            for (uint32 id : PickRaiders(candidates, settings.minItemLevel, raid.best, bots))
                raiders.push_back(byId[id]);
            if (raiders.empty())
                return;

            // The raid's loot, rolled once from the bosses' own tables.
            std::vector<std::pair<uint32, uint32>> items;
            for (uint32 entry : raid.bosses)
            {
                CreatureTemplate const* cInfo = sObjectMgr->GetCreatureTemplate(entry);
                if (!cInfo || !cInfo->lootid)
                    continue;
                Loot loot;
                loot.FillLoot(cInfo->lootid, LootTemplates_Creature, raiders.front(), false, true);
                for (LootItem const& item : loot.items)
                    if (item.itemid && sObjectMgr->GetItemTemplate(item.itemid))
                        items.emplace_back(item.itemid, std::max<uint32>(1, item.count));
            }

            // The bots' share of it, each piece to one it is an upgrade for, else one who can wear it, else any.
            std::vector<std::vector<std::pair<uint32, uint32>>> got(raiders.size());
            uint32 given = 0;
            for (auto const& item : items)
            {
                if (!PieceToBots(urand(0, raid.seats - 1), uint32(raiders.size()), raid.seats))
                    continue;
                ItemTemplate const* proto = sObjectMgr->GetItemTemplate(item.first);
                std::vector<CoaWorldDungeonSimRules::LootCandidate> members;
                for (size_t i = 0; i < raiders.size(); ++i)
                {
                    Player* member = raiders[i];
                    CoaWorldDungeonSimRules::LootCandidate c{ false, false, uint32(got[i].size()), true };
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
                    members.push_back(c);
                }
                std::vector<size_t> const winners = CoaWorldDungeonSimRules::LootWinners(members);
                if (winners.empty())
                    continue;
                got[winners[urand(0, winners.size() - 1)]].push_back(item);
                ++given;
            }

            for (size_t i = 0; i < raiders.size(); ++i)
            {
                Player* bot = raiders[i];
                uint32 const id = bot->GetGUID().GetCounter();
                _locked[raid.mapId].insert(id);
                CharacterDatabase.Execute(Acore::StringFormat(
                    "REPLACE INTO `coa_world_raid_sim` (`guid`, `map`, `week`, `day`) VALUES ({}, {}, {}, 0)", id,
                    raid.mapId, week));
                CoaQuietAchievements::Scope quiet(bot);
                std::string names;
                for (auto const& [itemId, count] : got[i])
                {
                    ItemPosCountVec dest;
                    if (bot->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, itemId, count) != EQUIP_ERR_OK)
                        continue;
                    Item* stored = bot->StoreNewItem(dest, itemId, true);
                    NoteItemOrigin(stored, "raidsim", raid.mapId);
                    if (stored && stored->GetTemplate()->Quality >= ITEM_QUALITY_EPIC)
                        names += (names.empty() ? "" : ", ") + stored->GetTemplate()->Name1;
                }
                LogEvent("pve", bot->GetName(),
                         names.empty() ? Acore::StringFormat("raided {} with the raid", raid.name)
                                       : Acore::StringFormat("raided {} with the raid: {}", raid.name, names));
            }
            LOG_INFO("playerbots.coa", "CoA World: evening raid {} for {}: {} bots, {} of {} pieces to them", raid.name,
                     team == TEAM_ALLIANCE ? "the Alliance" : "the Horde", raiders.size(), given, items.size());
        }

        uint32 _timer = 0;
        bool _loaded = false;
        int64 _lockWeek = 0;
        std::unordered_map<uint32, int64> _lastDay;            // raid map -> day it last ran
        std::unordered_map<uint32, std::set<uint32>> _locked;  // raid map -> bots locked this week
    };

    void LoadSettings()
    {
        auto key = [](char const* name) { return std::string(PREFIX) + name; };
        settings.enabled = sConfigMgr->GetOption<bool>(key("Enable"), true, false);
        settings.hour = std::min<uint32>(23, sConfigMgr->GetOption<uint32>(key("Hour"), 21, false));
        settings.moltenCoreBots = std::min<uint32>(20, sConfigMgr->GetOption<uint32>(key("MoltenCoreBots"), 10, false));
        settings.zulGurubBots = std::min<uint32>(10, sConfigMgr->GetOption<uint32>(key("ZulGurubBots"), 10, false));
        settings.zulGurubWeekday = std::min<uint32>(6, sConfigMgr->GetOption<uint32>(key("ZulGurubWeekday"), 5, false));
        settings.minItemLevel = sConfigMgr->GetOption<uint32>(key("MinItemLevel"), 58, false);
    }

    class CoaWorldRaidSimWorldScript : public WorldScript
    {
    public:
        CoaWorldRaidSimWorldScript()
            : WorldScript("CoaWorldRaidSimWorldScript", { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_UPDATE })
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
            if (settings.enabled)
                RaidSim::Instance().Update(diff);
        }
    };
}  // namespace

void AddSC_coa_world_raid_sim() { new CoaWorldRaidSimWorldScript(); }
