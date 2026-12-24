/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_LONG_ABSENT_RULES_H
#define COA_LONG_ABSENT_RULES_H

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <utility>
#include <vector>

// The bots a server start draws (RandomPlayerbotMgr::AddRandomBots), with AiPlayerbot.CoaLongAbsentFirst.Enable. The
// draw is by chance and, without the periodic online-offline, holds until the next start: an unlucky bot stayed away for
// weeks, and its mail expires after 30 days. Here a long-absent bot takes the place in the draw of another of its
// faction and level band, one place in four at most: how many bots, of which faction and band, does not change.
// Pure rule: tests/coa_long_absent_rules.cpp.
namespace CoaLongAbsentRules
{
inline constexpr std::int64_t AfterSeconds = 10 * 86400;
inline constexpr std::uint32_t OneIn = 4;
inline constexpr std::size_t Bands = 7;  // 1-9, 10-19, ... 50-59, 60 and above
inline constexpr std::size_t Groups = 2 * Bands;

inline std::size_t GroupOf(bool alliance, std::uint32_t level)
{
    return (alliance ? 0 : Bands) + std::min<std::size_t>(level / 10, Bands - 1);
}

// Seconds away when long absent, 0 otherwise. A character that never played is not absent: a new bot, or a reroll of
// CoaWorldPopulation, which has its own way online (its logout time is that of its creation).
inline std::int64_t Absence(std::int64_t now, std::int64_t logoutTime, std::uint32_t playedSeconds)
{
    if (!playedSeconds || logoutTime <= 0 || now - logoutTime < AfterSeconds)
        return 0;
    return now - logoutTime;
}

struct Candidate
{
    std::size_t group = 0;
    std::int64_t absence = 0;  // Absence()
    bool available = false;    // may be logged in now
    bool kept = false;         // never gives its place: a member of a guild that has a real player
};

// What the batches of this start drew so far in a group, and how many of these came ahead of their turn.
struct Share
{
    std::uint32_t drawn = 0;
    std::uint32_t ahead = 0;
};
using Shares = std::array<Share, Groups>;

// The order to log them in: the given one, some places exchanged inside a group. ahead: who was moved forward, by
// index in `all`. The longest away first; one already in its place by chance uses none of the share.
inline std::vector<std::size_t> Order(std::vector<Candidate> const& all, Shares const& shares, std::vector<bool>& ahead)
{
    std::vector<std::size_t> order(all.size());
    std::iota(order.begin(), order.end(), std::size_t(0));
    ahead.assign(all.size(), false);

    std::array<std::vector<std::size_t>, Groups> places, absent;
    for (std::size_t i = 0; i < all.size(); ++i)
        if (all[i].available && all[i].group < Groups)
        {
            places[all[i].group].push_back(i);
            if (all[i].absence)
                absent[all[i].group].push_back(i);
        }

    for (std::size_t g = 0; g < Groups; ++g)
    {
        std::stable_sort(absent[g].begin(), absent[g].end(),
                         [&all](std::size_t a, std::size_t b) { return all[a].absence > all[b].absence; });
        Share share = shares[g];
        std::size_t next = 0;
        for (std::size_t const place : places[g])
        {
            ++share.drawn;
            if (all[order[place]].absence || all[order[place]].kept || (share.ahead + 1) * OneIn > share.drawn)
                continue;
            while (next < absent[g].size() && absent[g][next] <= place)
                ++next;  // its turn came already
            if (next == absent[g].size())
                break;
            std::size_t const from = absent[g][next++];
            std::swap(order[place], order[from]);
            ahead[order[place]] = true;
            ++share.ahead;
        }
    }
    return order;
}
}  // namespace CoaLongAbsentRules

#endif
