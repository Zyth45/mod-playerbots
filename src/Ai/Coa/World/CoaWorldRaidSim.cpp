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
 * "were in Zul'Gurub" (Onyxia's Lair and Blackwing Lair the same way, once asked for and released): the bosses' own loot tables are rolled once for the raid, a piece falls to the bots for their
 * share of the raid's seats (the rest of the raid takes the others), and among them to one it is an upgrade for, as the
 * simulated dungeons give it (CoaWorldDungeonSimRules::LootWinners). A bot is locked to a raid for its week, as a
 * player is; no gold is given. The loot is settled at the start; then the raiders are away for RaidSim.AwayMinutes, but
 * those of a guild with a real player online, who stay to tell the raid in its chat, and one a real player sees. More bots
 * than one raid takes (half its seats) go in several raids, one a minute at most.
 *
 * World thread only. Locks: characters.coa_world_raid_sim. Config: AiPlayerbot.CoaWorld.RaidSim.*.
 */

#include "AscensionRaidReleasePolicy.h"
#include "CoaQuietAchievements.h"
#include "CoaWorldBots.h"
#include "CoaWorldDungeonSimRules.h"
#include "CoaWorldItemOrigin.h"
#include "CoaWorldRaidSimRules.h"
#include "CoaWorldRaidTalk.h"
#include "CoaWorldSimExclude.h"
#include "CoaWorldState.h"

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
#include "RandomPlayerbotMgr.h"
#include "ScriptMgr.h"
#include "StringFormat.h"
#include "Timer.h"

#include <algorithm>
#include <array>
#include <random>
#include <unordered_map>
#include <unordered_set>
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
    RaidDef const ONYXIAS_LAIR = { 249, "Onyxia's Lair", 40, false, { 10184 } };
    RaidDef const BLACKWING_LAIR = { 469, "Blackwing Lair", 40, true,
        { 12435, 13020, 12017, 11983, 14601, 11981, 14020, 11583 } };

    struct Settings
    {
        bool enabled = false;
        uint32 hour = 21;
        uint32 awayMinutes = 60;
        // Of each raid: the bots of a side an evening, and its days (ParseDays).
        struct Plan
        {
            uint32 bots = 0;
            uint8 days = EVERY_DAY;
        };
        Plan moltenCore, zulGurub, onyxia, blackwingLair;
        uint32 minItemLevel = 58;
    };
    Settings settings;

    constexpr char const* PREFIX = "AiPlayerbot.CoaWorld.RaidSim.";
    // A side an evening: four raids of 20 bots in a raid of 40, four of 10 in one of 20.
    constexpr uint32 MAX_BOTS_40 = 80;
    constexpr uint32 MAX_BOTS_20 = 40;
    constexpr uint32 CHECK_MS = 60 * IN_MILLISECONDS;
    constexpr time_t STARTUP_WAIT_SECONDS = 15 * MINUTE;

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

    // The tier tokens ("Global Token for Tier N ..."): Molten Core drops the token, the player trades it at the tier
    // vendor (npc_coa_tier_token_vendor) for the piece of its class; the bot gets that piece. The Normal vendors only
    // (T1, T2, T3): the token alone buys there. token -> the pieces it buys.
    std::unordered_map<uint32, std::vector<uint32>> const& TokenPieces()
    {
        static std::unordered_map<uint32, std::vector<uint32>> pieces;
        static bool read = false;
        if (read)
            return pieces;
        read = true;
        for (uint32 vendor : { 91000001u, 91000005u, 91000009u })
            if (VendorItemData const* list = sObjectMgr->GetNpcVendorItemList(vendor))
                for (uint32 i = 0; i < list->GetItemCount(); ++i)
                    if (VendorItem const* v = list->GetItem(i))
                        if (ItemExtendedCostEntry const* cost = v->ExtendedCost ? sItemExtendedCostStore.LookupEntry(v->ExtendedCost) : nullptr)
                            for (uint32 req : cost->reqitem)
                                if (req)
                                    pieces[req].push_back(v->item);
        return pieces;
    }

    // What a member would take of a piece fallen to the raid: the piece itself, or for a token the piece of the
    // tier vendor it is an upgrade for (else one it can wear, else the token).
    struct Choice
    {
        uint32 item = 0;
        bool wants = false;
        bool canWear = false;
    };
    Choice ChooseFor(Player* member, uint32 itemId)
    {
        auto judge = [member](uint32 id, Choice& c)
        {
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(id);
            c.item = id;
            c.wants = false;
            if (PlayerbotAI* memberAI = GET_PLAYERBOT_AI(member))
            {
                ItemUsage const usage =
                    memberAI->GetAiObjectContext()->GetValue<ItemUsage>("item usage", std::to_string(id))->Get();
                c.wants = usage == ITEM_USAGE_EQUIP || usage == ITEM_USAGE_REPLACE;
            }
            c.canWear = proto && proto->InventoryType != INVTYPE_NON_EQUIP &&
                        (!proto->GetSkill() || member->GetSkillValue(proto->GetSkill())) &&
                        member->BotCanUseItem(proto) == EQUIP_ERR_OK;
        };
        Choice choice;
        judge(itemId, choice);
        auto token = TokenPieces().find(itemId);
        if (token == TokenPieces().end())
            return choice;
        Choice wearable;
        for (uint32 piece : token->second)
        {
            // The limit of the pieces that fall, for the one traded too.
            if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(piece); !proto || proto->ItemLevel > MAX_PIECE_LEVEL)
                continue;
            Choice c;
            judge(piece, c);
            if (c.wants)
                return c;
            if (c.canWear && !wearable.item)
                wearable = c;
        }
        return wearable.item ? wearable : choice;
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
            time_t const now = time(nullptr);
            if (!_loaded)
                Load(now);
            // The bots log in after a start: an evening started with the few already there would be spent on them.
            if (now < _since + STARTUP_WAIT_SECONDS)
                return;
            int64 const today = Today(now);
            uint32 const hour = HourNow(now);
            // One raid a pass, a minute: its loot is weighed for each raider on this thread. The best geared's raids first;
            // after them, those that left short of their group the fewest times this evening, or a few bots coming free
            // each minute could take every pass of an evening that starts at 23:00.
            std::array<std::pair<RaidDef const*, Settings::Plan const*>, 4> raids{ {
                { &BLACKWING_LAIR, &settings.blackwingLair }, { &ZUL_GURUB, &settings.zulGurub },
                { &ONYXIAS_LAIR, &settings.onyxia }, { &MOLTEN_CORE, &settings.moltenCore } } };
            auto shorts = [this, today](auto const& r)
            {
                auto const itr = _tonight.find(r.first->mapId);
                return itr != _tonight.end() && itr->second.day == today ? itr->second.shorts : 0u;
            };
            std::stable_sort(raids.begin(), raids.end(), [&](auto const& a, auto const& b) { return shorts(a) < shorts(b); });
            for (auto const& [raid, plan] : raids)
                if (Evening(*raid, *plan, today, hour))
                    break;
        }

    private:
        // The weeks each bot last raided and the day each raid last ran, from the table (row guid 0: the day).
        void Load(time_t now)
        {
            _loaded = true;
            _since = now;
            CharacterDatabase.DirectExecute(
                "CREATE TABLE IF NOT EXISTS `coa_world_raid_sim` (`guid` INT UNSIGNED NOT NULL, `map` INT UNSIGNED NOT NULL, "
                "`week` INT NOT NULL, `day` INT NOT NULL, `team` TINYINT UNSIGNED NOT NULL DEFAULT 0, "
                "PRIMARY KEY (`guid`, `map`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
            // A table made by the first evening raids (19/12 test builds) has no `team`: added.
            if (!CharacterDatabase.Query("SELECT 1 FROM INFORMATION_SCHEMA.COLUMNS WHERE TABLE_SCHEMA = DATABASE() AND "
                                         "TABLE_NAME = 'coa_world_raid_sim' AND COLUMN_NAME = 'team'"))
                CharacterDatabase.DirectExecute(
                    "ALTER TABLE `coa_world_raid_sim` ADD COLUMN `team` TINYINT UNSIGNED NOT NULL DEFAULT 0");
            int64 const today = Today(now);
            if (QueryResult result =
                    CharacterDatabase.Query("SELECT `guid`, `map`, `week`, `day`, `team` FROM `coa_world_raid_sim`"))
                do
                {
                    Field* f = result->Fetch();
                    uint32 const guid = f[0].Get<uint32>();
                    uint32 const map = f[1].Get<uint32>();
                    int64 const day = f[3].Get<int32>();
                    if (!guid)
                        _lastDay[map] = day;
                    else
                    {
                        _week[map][guid] = f[2].Get<int32>();
                        // This evening's raiders: a restart in the middle of the evening goes on from them.
                        if (day == today)
                        {
                            Tonight& tonight = _tonight[map];
                            if (tonight.day != today)
                                tonight = { today };
                            ++tonight.bots[std::min<uint32>(f[4].Get<uint8>(), 1)];
                        }
                    }
                } while (result->NextRow());
        }

        // Locked to the raid: this week; for the best-geared raid (Zul'Gurub) last week too, so its loot goes round.
        bool Locked(RaidDef const& raid, uint32 guid, int64 week)
        {
            auto& weeks = _week[raid.mapId];
            auto itr = weeks.find(guid);
            return itr != weeks.end() && itr->second >= week - (raid.best ? 1 : 0);
        }

        // True when a raid went in this pass.
        bool Evening(RaidDef const& raid, Settings::Plan const& plan, int64 today, uint32 hour)
        {
            uint32 const bots = plan.bots;
            auto last = _lastDay.find(raid.mapId);
            if (!bots || !EveningDue(hour, settings.hour, today, last == _lastDay.end() ? -1 : last->second, plan.days))
                return false;
            bool done = !RaidRelease::IsRaidReleased(raid.mapId, RaidRelease::ReleasedStage());
            if (!done)
            {
                int64 const week = WeekIndex(today);
                auto& tonight = _tonight[raid.mapId];
                if (tonight.day != today)
                    tonight = { today };
                // A side short of half its bots tries again on the next pass (never more than `bots` a side in an
                // evening), until both have half (EveningDone) or the evening's last hour.
                uint32 const group = RaidGroup(raid.seats);
                bool const hordeFirst = tonight.bots[TEAM_HORDE] < tonight.bots[TEAM_ALLIANCE];
                for (TeamId team : { hordeFirst ? TEAM_HORDE : TEAM_ALLIANCE, hordeFirst ? TEAM_ALLIANCE : TEAM_HORDE })
                {
                    uint32& gone = tonight.bots[team];
                    if (!SideWants(gone, bots, tonight.full[team]))
                        continue;
                    uint32 const wanted = std::min(group, bots - gone);
                    uint32 const went = Raid(raid, team, wanted, week, today, GroupNumber(gone, group));
                    gone += went;
                    tonight.full[team] = went == group;
                    if (went)
                    {
                        tonight.shorts += went < wanted;
                        return true;
                    }
                }
                // Nobody left to go in this pass.
                done = EveningDone(tonight.bots[TEAM_ALLIANCE], tonight.bots[TEAM_HORDE], bots, hour);
            }
            if (!done)
                return false;
            _lastDay[raid.mapId] = today;
            CharacterDatabase.DirectExecute(Acore::StringFormat(
                "REPLACE INTO `coa_world_raid_sim` (`guid`, `map`, `week`, `day`) VALUES (0, {}, {}, {})", raid.mapId,
                WeekIndex(today), today));
            return false;
        }

        // Out of the world for the raid, as the simulated dungeons do; back at their login turn after it. Those of a guild
        // with a real player online stay: they tell the raid in its chat. Nor does one vanish before a player's eyes.
        void SendAway(std::vector<Player*> const& raiders)
        {
            if (!settings.awayMinutes)
                return;
            std::unordered_set<uint32> guilds;
            for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
                if (player && player->GetGuildId() && player->GetSession() && !player->GetSession()->IsBot())
                    guilds.insert(player->GetGuildId());
            std::vector<ObjectGuid> away;
            for (Player* bot : raiders)
            {
                PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
                if (botAI && !guilds.contains(bot->GetGuildId()) && !bot->IsInCombat() && !botAI->HasPlayerNearby(150.0f))
                    away.push_back(bot->GetGUID());
            }
            time_t const back = time(nullptr) + time_t(settings.awayMinutes) * MINUTE;
            for (ObjectGuid const& guid : away)
            {
                HoldBot(guid.GetCounter(), back);
                sRandomPlayerbotMgr.LogoutPlayerBot(guid);
            }
            LOG_DEBUG("playerbots.coa", "CoA World: {} of {} raiders away for {} minutes", away.size(), raiders.size(),
                      settings.awayMinutes);
        }

        // A side's raid: returns its bots.
        uint32 Raid(RaidDef const& raid, TeamId team, uint32 bots, int64 week, int64 today, uint32 number)
        {
            uint32 const start = getMSTime();
            std::vector<RaidCandidate> candidates;
            std::unordered_map<uint32, Player*> byId;
            for (auto const& [guid, bot] : RandomBots())
                if (bot && bot->IsInWorld() && bot->GetTeamId() == team && bot->GetLevel() >= 60 &&
                    IsFreeBot(bot, CoaWorldFreeRules::Purpose::EveningRaid) && !IsHeld(guid.GetCounter()) &&
                    !SimExcluded(bot))
                {
                    uint32 const id = guid.GetCounter();
                    candidates.push_back({ id, WornItemLevel(bot), Locked(raid, id, week), bot->GetGuildId() });
                    byId[id] = bot;
                }
            std::shuffle(candidates.begin(), candidates.end(), std::mt19937(urand(0, 0x7FFFFFFF)));
            std::vector<Player*> raiders;
            uint32 guild = 0;
            for (uint32 id : PickRaiders(candidates, settings.minItemLevel, raid.best, bots,
                                         SimGuildGroups() ? CoaWorldSimGuildRules::GUILD_RAID_MIN : 0,
                                         urand(0, 0x7FFFFFFF), &guild))
                raiders.push_back(byId[id]);
            if (raiders.empty())
                return 0;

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
                    if (ItemTemplate const* proto = item.itemid ? sObjectMgr->GetItemTemplate(item.itemid) : nullptr;
                        proto && proto->ItemLevel <= MAX_PIECE_LEVEL)
                        items.emplace_back(item.itemid, std::max<uint32>(1, item.count));
            }

            // The bots' share of it, each piece to one it is an upgrade for, else one who can wear it, else any.
            std::vector<std::vector<std::pair<uint32, uint32>>> got(raiders.size());
            uint32 given = 0;
            for (auto const& item : items)
            {
                if (!PieceToBots(urand(0, raid.seats - 1), uint32(raiders.size()), raid.seats))
                    continue;
                std::vector<CoaWorldDungeonSimRules::LootCandidate> members;
                std::vector<Choice> choices;
                for (size_t i = 0; i < raiders.size(); ++i)
                {
                    Choice const c = ChooseFor(raiders[i], item.first);
                    choices.push_back(c);
                    members.push_back({ c.wants, c.canWear, uint32(got[i].size()), true });
                }
                // Only a piece a raider wants or can wear: the rest (a token no raider can trade for a piece of its
                // class, quest items, reagents) stays with the rest of the raid, never an item a bot has no use for.
                if (std::none_of(members.begin(), members.end(),
                                 [](CoaWorldDungeonSimRules::LootCandidate const& m) { return m.wants || m.canWear; }))
                    continue;
                std::vector<size_t> const winners = CoaWorldDungeonSimRules::LootWinners(members);
                if (winners.empty())
                    continue;
                size_t const pick = winners[urand(0, winners.size() - 1)];
                got[pick].emplace_back(choices[pick].item, choices[pick].item == item.first ? item.second : 1);
                ++given;
            }

            // The locks first, written before the loot: a crash never gives a bot its raid twice, and this evening's
            // raiders are known again after a restart.
            CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
            for (Player* bot : raiders)
            {
                uint32 const id = bot->GetGUID().GetCounter();
                _week[raid.mapId][id] = week;
                trans->Append(Acore::StringFormat(
                    "REPLACE INTO `coa_world_raid_sim` (`guid`, `map`, `week`, `day`, `team`) VALUES ({}, {}, {}, {}, {})",
                    id, raid.mapId, week, today, uint32(team)));
            }
            CharacterDatabase.DirectCommitTransaction(trans);

            uint32 lost = 0;
            std::vector<ObjectGuid> raiderGuids;
            std::vector<std::pair<ObjectGuid, uint32>> epics;
            for (size_t i = 0; i < raiders.size(); ++i)
            {
                Player* bot = raiders[i];
                raiderGuids.push_back(bot->GetGUID());
                CoaQuietAchievements::Scope quiet(bot);
                std::string names;
                for (auto const& [itemId, count] : got[i])
                {
                    // A piece the bags cannot take (full, or a unique one already owned) stays with the raid: never
                    // by mail (a bot reads only its players' mail) and never a second unique.
                    ItemPosCountVec dest;
                    if (bot->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, itemId, count) != EQUIP_ERR_OK)
                    {
                        ++lost;
                        continue;
                    }
                    Item* item = bot->StoreNewItem(dest, itemId, true);
                    if (!item)
                        continue;
                    NoteItemOrigin(item, "raidsim", raid.mapId);
                    if (item->GetTemplate()->Quality >= ITEM_QUALITY_EPIC)
                    {
                        names += (names.empty() ? "" : ", ") + item->GetTemplate()->Name1;
                        epics.emplace_back(bot->GetGUID(), itemId);
                    }
                }
                LogEvent("pve", bot->GetName(),
                         names.empty() ? Acore::StringFormat("raided {} with the raid", raid.name)
                                       : Acore::StringFormat("raided {} with the raid: {}", raid.name, names));
            }
            TellRaid(raid.mapId, raiderGuids, epics);
            LOG_INFO("playerbots.coa",
                     "CoA World: evening raid {} for {}: {} bots (guild {}), {} of {} pieces to them ({} not stored), {} ms",
                     raid.name, team == TEAM_ALLIANCE ? "the Alliance" : "the Horde", raiders.size(), guild, given,
                     items.size(), lost, GetMSTimeDiffToNow(start));
            CoaWorldState::RunRow row;
            row.kind = CoaWorldState::RUN_RAID;
            row.map = raid.mapId;
            row.levelMin = row.levelMax = 60;
            (team == TEAM_ALLIANCE ? row.alliance : row.horde) = uint32(raiders.size());
            row.duration = settings.awayMinutes * MINUTE;
            row.bosses = uint32(raid.bosses.size());
            row.items = given - lost;
            row.group = number;
            CoaWorldState::Run(row, time(nullptr));
            uint32 const went = uint32(raiders.size());
            // IA MIND's TellRaid goes here, one call a group, BEFORE SendAway.
            SendAway(raiders);  // last: these players are gone after it
            return went;
        }

        uint32 _timer = 0;
        bool _loaded = false;
        time_t _since = 0;
        struct Tonight
        {
            int64 day = -1;
            uint32 bots[2] = { 0, 0 };
            bool full[2] = { false, false };  // the side's last raid was a full one
            uint32 shorts = 0;                // raids that left with fewer bots than wanted
        };
        std::unordered_map<uint32, Tonight> _tonight;  // raid map -> the bots of each side this evening
        std::unordered_map<uint32, int64> _lastDay;                                  // raid map -> day it last ran
        std::unordered_map<uint32, std::unordered_map<uint32, int64>> _week;         // raid map -> bot -> week it raided
    };

    void LoadSettings()
    {
        auto key = [](char const* name) { return std::string(PREFIX) + name; };
        settings.enabled = sConfigMgr->GetOption<bool>(key("Enable"), true, false);
        LoadSimExclude();  // shared with DungeonSim: a second call with the same lists does nothing
        settings.hour = std::min<uint32>(23, sConfigMgr->GetOption<uint32>(key("Hour"), 21, false));
        // Above its maximum: the maximum, and told.
        auto capped = [&key](char const* name, uint32 byDefault, uint32 most)
        {
            uint32 const value = sConfigMgr->GetOption<uint32>(key(name), byDefault, false);
            if (value > most)
                LOG_WARN("playerbots.coa", "{} = {}: {} is the most, taken as {}", key(name), value, most, most);
            return std::min(value, most);
        };
        auto days = [&key](char const* name, char const* byDefault, uint8 ifEmpty)
        {
            uint8 out = 0;
            std::string const text = sConfigMgr->GetOption<std::string>(key(name), byDefault, false);
            if (!ParseDays(text, ifEmpty, out))
                LOG_ERROR("playerbots.coa", "{} = \"{}\": a day is 0 (Monday) to 6 (Sunday); the others are left out", key(name), text);
            return out;
        };
        settings.awayMinutes = capped("AwayMinutes", 60, 180);
        settings.moltenCore = { capped("MoltenCoreBots", 10, MAX_BOTS_40), days("MoltenCoreDays", "", EVERY_DAY) };
        settings.onyxia = { capped("OnyxiaBots", 0, MAX_BOTS_40), days("OnyxiaDays", "", EVERY_DAY) };
        settings.blackwingLair = { capped("BlackwingLairBots", 0, MAX_BOTS_40), days("BlackwingLairDays", "", EVERY_DAY) };
        settings.zulGurub = { capped("ZulGurubBots", 10, MAX_BOTS_20),
                              days("ZulGurubDays", "", uint8(1u << capped("ZulGurubWeekday", 5, 6))) };
        settings.minItemLevel = std::clamp<uint32>(sConfigMgr->GetOption<uint32>(key("MinItemLevel"), 58, false), 50, 300);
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

namespace CoaWorld
{
// The evening raids as set, with their days; "open": the release stage lets it.
std::string RaidSimJson()
{
    if (!settings.enabled)
        return "null";
    std::string raids;
    for (auto const& [raid, plan] : { std::pair{ &MOLTEN_CORE, &settings.moltenCore }, std::pair{ &ONYXIAS_LAIR, &settings.onyxia },
                                      std::pair{ &BLACKWING_LAIR, &settings.blackwingLair }, std::pair{ &ZUL_GURUB, &settings.zulGurub } })
        raids += Acore::StringFormat("{}{{\"map\":{},\"bots\":{},\"days\":{},\"open\":{}}}", raids.empty() ? "" : ",", raid->mapId,
                                     plan->bots, DaysJson(plan->days),
                                     RaidRelease::IsRaidReleased(raid->mapId, RaidRelease::ReleasedStage()));
    return Acore::StringFormat("{{\"hour\":{},\"away_minutes\":{},\"raids\":[{}]}}", settings.hour, settings.awayMinutes, raids);
}
}  // namespace CoaWorld

void AddSC_coa_world_raid_sim() { new CoaWorldRaidSimWorldScript(); }
