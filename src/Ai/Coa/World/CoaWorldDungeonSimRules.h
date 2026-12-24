/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA World: rules of the simulated dungeons (no game type, tested in tests/coa_world_dungeon_sim_rules.cpp).

#ifndef PLAYERBOTS_COAWORLDDUNGEONSIMRULES_H
#define PLAYERBOTS_COAWORLDDUNGEONSIMRULES_H

#include <algorithm>
#include <cstdint>
#include <vector>

namespace CoaWorldDungeonSimRules
{
constexpr uint32_t BOTS_PER_GROUP = 250;  // 3.2.3: one simulated group a side for every 250 bots online
constexpr uint32_t MAX_GROUPS = 10;
constexpr uint32_t MAX_GROUPS_SET = 40;  // when GroupsPerFaction is set by hand: 200 bots a side

// Runs a side may have going at once: the configured count (1 to 10), or with 0 one for every 250 bots online, at
// least 1 (500 bots = 2, 1 000 = 4, 2 000 = 8).
inline uint32_t GroupsPerFaction(uint32_t configured, uint32_t botsOnline)
{
    if (configured)
        return std::min(configured, MAX_GROUPS_SET);
    return std::clamp<uint32_t>(botsOnline / BOTS_PER_GROUP, 1, MAX_GROUPS);
}

// The tier of a run: normal, heroic or mythic.
enum SimTier : uint8_t { SIM_NORMAL = 0, SIM_HEROIC = 1, SIM_MYTHIC = 2 };
constexpr uint8_t SIM_TIER_LEVEL = 60;
constexpr uint32_t SIM_WORN_SLOTS = 15;  // head, neck, shoulders, back, chest, wrists, hands, waist, legs, feet,
                                         // two rings, two trinkets, main hand

// The mean item level of the 15 pieces from their sum (an empty slot adds 0).
inline uint32_t WornItemLevel(uint32_t sumOfItemLevels) { return sumOfItemLevels / SIM_WORN_SLOTS; }

// One member of a group, as the tier sees it.
struct TierMember
{
    uint32_t level;
    uint32_t wornItemLevel;
};

// The tier of a group: all of level 60, the worst geared of them at heroicMin; mythic when, besides, the group's mean
// reaches mythicMin (0: never).
// 52: most of the 15 pieces in the blues of the normal 60 dungeons and of the honor vendors (item level 57 to 63),
// a few still from leveling. 58 (3.5.3, was "the worst member at 61"): the heroic epics are item level 61, so a group
// whose worst member had to wear 61 already wore the best a dungeon gives; mythic never came (Malfurion 19/12: 47
// level 60 of 1101 at 61, none of the runs mythic, the bots stuck at the heroic epics). The mean at 58 is half the
// level 60 of the realms (590 of 1101), so mythic and its item level 64 come with the heroic gear.
constexpr uint32_t MYTHIC_LOWEST_GAP = 4;  // a mythic group's worst member: at most this below mythicMin
inline SimTier GroupTier(std::vector<TierMember> const& group, uint32_t heroicMin, uint32_t mythicMin)
{
    if (group.empty())
        return SIM_NORMAL;
    uint32_t lowest = UINT32_MAX;
    uint32_t sum = 0;
    for (TierMember const& m : group)
    {
        if (m.level < SIM_TIER_LEVEL)
            return SIM_NORMAL;
        lowest = std::min(lowest, m.wornItemLevel);
        sum += m.wornItemLevel;
    }
    if (!heroicMin || lowest < heroicMin)
        return SIM_NORMAL;
    // And none far below the others: a member at 52 among four at 61 took the largest share of their mythic loot.
    if (mythicMin && sum / uint32_t(group.size()) >= mythicMin && lowest + MYTHIC_LOWEST_GAP >= mythicMin)
        return SIM_MYTHIC;
    return SIM_HEROIC;
}

// Level 60 groups a side runs at once so that its level 60 do runsPerDay runs a day (3.5.3; Malfurion 19/12: 4 groups
// a side and a start every 10 minutes, 0.8 run a day for a level 60): seats a day over the seats a group gives in a
// day, rounded up; and never more than awayPct % of the side's level 60 online away in a dungeon at once (the world
// keeps its level 60: 12 % of 550 = 66 bots, 13 groups), at most MAX_LEVEL60_GROUPS. 0 when off or no level 60.
constexpr uint32_t LEVEL60_RUN_MINUTES = 60;  // a heroic run: the median clear 125 %, the gathering and the return
constexpr uint32_t MAX_LEVEL60_GROUPS = 20;
constexpr uint32_t LEVEL60_START_SECONDS = 120;  // between two starts while the level 60 are short of their runs
inline uint32_t Level60Groups(uint32_t level60Online, uint32_t runsPerDay, uint32_t awayPct)
{
    if (!runsPerDay || !level60Online)
        return 0;
    uint64_t const seats = uint64_t(level60Online) * runsPerDay * LEVEL60_RUN_MINUTES;
    uint64_t const perGroup = 5ull * 24 * 60;
    uint64_t const away = uint64_t(level60Online) * awayPct / 100 / 5;
    return uint32_t(std::min<uint64_t>({ (seats + perGroup - 1) / perGroup, away, uint64_t(awayPct > 25 ? 2 * MAX_LEVEL60_GROUPS : MAX_LEVEL60_GROUPS) }));
}

// The level 60 of a run (3.5.3): those with the fewest runs today first, so every level 60 gets its runs and not the
// best geared alone; then by gear in bands of 3 item levels, the best first, so the geared go mythic together; then the
// nearest to the door.
inline uint32_t GearBand(uint32_t wornItemLevel) { return wornItemLevel / 3; }

// The bosses a run kills: all of a dungeon with at most maxBosses of them, else between 4 (or maxBosses if lower) and
// maxBosses, roll picking within (0 to the span); maxBosses 0: all, a full clear as a player group does. Each boss
// gives its own loot table (about one green or better piece per boss in the level 60 dungeons).
inline uint32_t BossesKilled(uint32_t bosses, uint32_t maxBosses, uint32_t roll)
{
    if (!maxBosses || bosses <= maxBosses)
        return bosses;
    uint32_t const low = std::min<uint32_t>(4, maxBosses);
    return low + roll % (maxBosses - low + 1);
}
struct PickKey
{
    uint32_t runsToday;
    uint32_t band;
    float distance;
};
inline bool PickBefore(PickKey const& a, PickKey const& b)
{
    if (a.runsToday != b.runsToday)
        return a.runsToday < b.runsToday;
    if (a.band != b.band)
        return a.band > b.band;
    return a.distance < b.distance;
}

// The tier a run may take on this realm: heroic and mythic only once the realm's release stage has opened them to the
// players (RaidRelease::IsDungeonDifficultyReleased, Ascension.CallboardCache.ReleaseStage); a group above the open
// tier goes at the highest open one.
inline SimTier ReleasedTier(SimTier tier, bool heroicReleased, bool mythicReleased)
{
    if (tier == SIM_MYTHIC && !mythicReleased)
        tier = SIM_HEROIC;
    if (tier == SIM_HEROIC && !heroicReleased)
        tier = SIM_NORMAL;
    return tier;
}

// The level 60 bots first (3.4.2, gear60 bench of 2 December: 14 runs in 70 minutes, none at level 60). A side starts
// one run at a time, at the first dungeon of a shuffled list that fills a group, so the lower dungeons took the turns;
// and the level 60 dungeons also take the 54 to 59, nearest first, so a group of five 60 (the heroic's condition)
// hardly ever formed. The dungeons a level 60 can go to before the others when the free level 60 alone fill a group
// with a tank and a healer (levelOf: the dungeon's highest level; the group itself: PickTierGroup). Stable: the
// shuffle stays within each part.
inline bool TierFirstWanted(uint32_t freeAtTierLevel) { return freeAtTierLevel >= 5; }
template <class T, class LevelOf>
void TierFirst(std::vector<T>& list, LevelOf levelOf)
{
    std::stable_partition(list.begin(), list.end(), [&levelOf](T const& x) { return levelOf(x) >= SIM_TIER_LEVEL; });
}

// One tank, one healer and three others, taken in the list's order (the nearest to the door first); empty when the
// list cannot fill the five.
template <class T, class IsTank, class IsHeal>
std::vector<T> PickRoles(std::vector<T> const& list, IsTank isTank, IsHeal isHeal)
{
    T const* tank = nullptr;
    T const* healer = nullptr;
    std::vector<T> others;
    for (T const& x : list)
    {
        bool const t = isTank(x);
        bool const h = isHeal(x);
        if (!tank && t)
            tank = &x;
        else if (!healer && h)
            healer = &x;
        else if (!t && !h && others.size() < 3)
            others.push_back(x);
    }
    if (!tank || !healer || others.size() < 3)
        return {};
    std::vector<T> out = { *tank, *healer };
    out.insert(out.end(), others.begin(), others.end());
    return out;
}

// The group of a run (gear60 bench g' of 3 December: the level 60 first, but the tank or the healer taken from the 54
// to 59, so every forced Dire Maul went normal and only spent the 60's cooldown). When the level 60 alone fill a group
// with a tank and a healer, a group of level 60 only; otherwise the usual nearest-first pick, the 60 not moved ahead.
template <class T, class LevelOf, class IsTank, class IsHeal>
std::vector<T> PickTierGroup(std::vector<T> const& byDistance, LevelOf levelOf, IsTank isTank, IsHeal isHeal)
{
    std::vector<T> tier;
    for (T const& x : byDistance)
        if (levelOf(x) >= SIM_TIER_LEVEL)
            tier.push_back(x);
    if (TierFirstWanted(uint32_t(tier.size())))
    {
        std::vector<T> group = PickRoles(tier, isTank, isHeal);
        if (!group.empty())
            return group;
    }
    return PickRoles(byDistance, isTank, isHeal);
}

// The loot of a run is rolled once the members are back from the portal (gear60 bench G3 of 3 December: rolled when the
// first came back, the others still logged out, so a heroic Dire Maul's four epics went "at random, 0 member(s) wanted
// it", three to the same bot). Rolled when all are back, or ROLL_WAIT_SECONDS after the return began with those back.
constexpr uint32_t ROLL_WAIT_SECONDS = 5 * 60;
inline bool RollNow(uint32_t back, uint32_t members, int64_t now, int64_t returnSince)
{
    return back > 0 && (back >= members || now >= returnSince + int64_t(ROLL_WAIT_SECONDS));
}

// Who a piece goes to: a member it is an upgrade for, else a member who can wear it, else any member; among them the
// one with the fewest pieces of this run so far (ties: the caller draws one). Returns their indexes.
// Only the members back from the portal (gear60 bench G6 of 3 December: rolled five minutes into the return without a
// member who never came back, and five pieces nobody wanted went to him, lost): an absent member never wins.
struct LootCandidate
{
    bool wants;
    bool canWear;
    uint32_t received;
    bool back = true;
};
inline std::vector<size_t> LootWinners(std::vector<LootCandidate> const& members)
{
    auto best = [&members](auto pick)
    {
        std::vector<size_t> out;
        uint32_t fewest = UINT32_MAX;
        for (size_t i = 0; i < members.size(); ++i)
            if (members[i].back && pick(members[i]))
                fewest = std::min(fewest, members[i].received);
        for (size_t i = 0; i < members.size(); ++i)
            if (members[i].back && pick(members[i]) && members[i].received == fewest)
                out.push_back(i);
        return out;
    };
    std::vector<size_t> out = best([](LootCandidate const& m) { return m.wants; });
    if (out.empty())
        out = best([](LootCandidate const& m) { return m.canWear; });
    if (out.empty())
        out = best([](LootCandidate const&) { return true; });
    return out;
}

// Heroic and mythic take longer than the normal clear the median was measured on: 125 % and 150 %.
inline uint32_t TierDurationPct(SimTier tier) { return tier == SIM_MYTHIC ? 150 : tier == SIM_HEROIC ? 125 : 100; }

// A boss's reputation on kill (creature_onkill_reputation), as the core gives it: its first faction to the Alliance
// and its second to the Horde when it is team dependent, both to everyone otherwise. second: the RepFaction2 column.
inline bool OnKillFactionFor(bool teamDependent, bool second, bool alliance)
{
    return !teamDependent || (second ? !alliance : alliance);
}
}  // namespace CoaWorldDungeonSimRules

#endif
