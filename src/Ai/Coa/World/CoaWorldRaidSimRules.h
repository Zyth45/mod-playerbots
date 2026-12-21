/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COAWORLDRAIDSIMRULES_H
#define _PLAYERBOT_COAWORLDRAIDSIMRULES_H

// CoA World: rules of the evening raids (no game type, tested in tests/coa_world_raid_sim_rules.cpp).

#include "CoaWorldSimGuildRules.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace CoaWorldRaidSimRules
{
constexpr int64_t DAY_SECONDS = 24 * 60 * 60;

// The day of a local midnight (the timestamp of the realm's midnight, an offset of at most 12 hours from UTC).
inline int64_t DayIndex(int64_t localMidnight) { return (localMidnight + DAY_SECONDS / 2) / DAY_SECONDS; }

// The raid week of a day, from Monday (day 0 of the epoch is a Thursday).
inline int64_t WeekIndex(int64_t dayIndex) { return (dayIndex + 3) / 7; }

// The day of the week, 0 Monday to 6 Sunday.
inline uint32_t Weekday(int64_t dayIndex) { return uint32_t((dayIndex + 3) % 7); }

// The evening's raid is due: from its hour, once a day (lastDay: the day it last ran), and for a weekly raid only on
// its weekday (weekday: 0 to 6; 7 every day).
inline bool EveningDue(uint32_t hourNow, uint32_t hour, int64_t today, int64_t lastDay, uint32_t weekday)
{
    if (hourNow < hour || lastDay == today)
        return false;
    return weekday > 6 || Weekday(today) == weekday;
}

// The evening is over when each side filled half its seats, or at its last hour (23): a side short of geared bots
// does not close the evening of the other one (19/12 test: 6 Horde went, the Alliance's 0 then never tried again).
inline bool SideWants(uint32_t went, uint32_t bots) { return went * 2 < bots; }
inline bool EveningDone(uint32_t wentAlliance, uint32_t wentHorde, uint32_t bots, uint32_t hourNow)
{
    return hourNow >= 23 || (!SideWants(wentAlliance, bots) && !SideWants(wentHorde, bots));
}

// A raid's pieces fall to its seats: the bots hold `bots` of the raid's `seats`, the others are the rest of the raid
// (real raids are not made of bots alone), so a piece goes to the bots when roll (0 to seats - 1) is below bots. With
// 10 bots in a 40 Molten Core, a quarter of the loot: about one piece for each bot in two evenings, as a keen player.
inline bool PieceToBots(uint32_t roll, uint32_t bots, uint32_t seats)
{
    return seats && roll < std::min(bots, seats);
}

// The bots of an evening: those at minItemLevel and not locked to this raid this week. best: the best geared first
// (Zul'Gurub, for the best of the realm), else in the given (shuffled) order. At most `most`. guildMin (3.6.1,
// SimGuildGroups): the members of one guild with at least that many such bots go first (PickGuild, drawn with roll;
// *guild tells which, 0 none), the others filling the seats left.
struct RaidCandidate
{
    uint32_t id;
    uint32_t wornItemLevel;
    bool locked;
    uint32_t guild = 0;  // 0: none
};
inline std::vector<uint32_t> PickRaiders(std::vector<RaidCandidate> list, uint32_t minItemLevel, bool best,
                                         uint32_t most, uint32_t guildMin = 0, uint32_t roll = 0,
                                         uint32_t* guild = nullptr)
{
    list.erase(std::remove_if(list.begin(), list.end(), [minItemLevel](RaidCandidate const& c)
               { return c.locked || c.wornItemLevel < minItemLevel; }),
               list.end());
    if (best)
        std::stable_sort(list.begin(), list.end(), [](RaidCandidate const& a, RaidCandidate const& b)
                         { return a.wornItemLevel > b.wornItemLevel; });
    auto const guildOf = [](RaidCandidate const& c) { return c.guild; };
    uint32_t const chosen = guildMin ? CoaWorldSimGuildRules::PickGuild(list, guildOf, guildMin, roll) : 0;
    list = CoaWorldSimGuildRules::GuildFirst(std::move(list), guildOf, chosen);
    if (guild)
        *guild = chosen;
    std::vector<uint32_t> out;
    for (RaidCandidate const& c : list)
    {
        if (out.size() >= most)
            break;
        out.push_back(c.id);
    }
    return out;
}
}  // namespace CoaWorldRaidSimRules

#endif
