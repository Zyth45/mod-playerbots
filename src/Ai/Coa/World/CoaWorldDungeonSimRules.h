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

// Runs a side may have going at once: the configured count (1 to 10), or with 0 one for every 250 bots online, at
// least 1 (500 bots = 2, 1 000 = 4, 2 000 = 8).
inline uint32_t GroupsPerFaction(uint32_t configured, uint32_t botsOnline)
{
    if (configured)
        return std::min(configured, MAX_GROUPS);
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

// The tier of a group: all of level 60, and the worst geared of them at heroicMin, or mythicMin (0: never).
// 52: most of the 15 pieces in the blues of the normal 60 dungeons and of the honor vendors (item level 57 to 63),
// a few still from leveling; 61: the item level of the heroic epics, so mythic once the group wears heroic loot.
inline SimTier GroupTier(std::vector<TierMember> const& group, uint32_t heroicMin, uint32_t mythicMin)
{
    if (group.empty())
        return SIM_NORMAL;
    uint32_t lowest = UINT32_MAX;
    for (TierMember const& m : group)
    {
        if (m.level < SIM_TIER_LEVEL)
            return SIM_NORMAL;
        lowest = std::min(lowest, m.wornItemLevel);
    }
    if (mythicMin && lowest >= mythicMin)
        return SIM_MYTHIC;
    if (heroicMin && lowest >= heroicMin)
        return SIM_HEROIC;
    return SIM_NORMAL;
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
