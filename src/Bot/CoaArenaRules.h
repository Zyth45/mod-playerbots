/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_ARENA_RULES_H
#define COA_ARENA_RULES_H

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <vector>

// The rated arenas the teams of random bots keep going on their own (RandomPlayerbotMgr::CheckBgQueue).
// Pure rules: tests/coa_arena_rules.cpp.
namespace CoaArenaRules
{
// Our defaults, the only counts the share of bots holds back: another count is the server owner's own choice.
inline constexpr std::uint32_t DEFAULT_2V2 = 2;
inline constexpr std::uint32_t DEFAULT_3V3 = 3;
inline constexpr std::uint32_t TEAMS_2V2 = 12;
inline constexpr std::uint32_t TEAMS_3V3 = 16;
inline constexpr std::uint32_t TEAMS_SEATS = TEAMS_2V2 * 2 + TEAMS_3V3 * 3;

// The arena team slots of a character: 2v2, 3v3, 5v5 (and 1v1). The core's MAX_ARENA_SLOT was 4, and the fourth reads the
// field after them, the honor points: a bot with honor passed for a team member, and got no team.
inline constexpr std::uint8_t TEAM_SLOTS = 3;

template <class TeamAt>
bool InTeam(TeamAt&& teamAt)
{
    for (std::uint8_t slot = 0; slot < TEAM_SLOTS; ++slot)
        if (teamAt(slot))
            return true;
    return false;
}

// The name of a team of the rated solo queue: its only member's and the format.
inline bool IsSoloName(std::string_view team, std::string_view captain)
{
    if (!team.starts_with(captain))
        return false;
    team.remove_prefix(captain.size());
    return team == " 1v1" || team == " 2v2" || team == " 3v3";
}

// The members still wanted by the teams of one type, those to make included. members: of each team there is.
inline std::uint32_t MissingSeats(std::vector<std::uint32_t> const& members, std::uint32_t teams, std::uint32_t size)
{
    std::uint32_t missing = members.size() < teams ? (teams - std::uint32_t(members.size())) * size : 0;
    for (std::uint32_t count : members)
        missing += count < size ? size - count : 0;
    return missing;
}

struct Matches
{
    std::uint32_t two = 0;
    std::uint32_t three = 0;

    bool operator==(Matches const& other) const { return two == other.two && three == other.three; }
    std::uint32_t Places() const { return two * 4 + three * 6; }
};

// The matches kept going, one more of each in turn while the players in them stay under maxPct of the bots online of
// the bracket (0: no limit). Every server with the ten bots for it has one 2v2 and one 3v3.
inline Matches Share(Matches asked, std::uint32_t bots, std::uint32_t maxPct)
{
    Matches kept;
    if (!maxPct || asked.two != DEFAULT_2V2)
        kept.two = asked.two;
    if (!maxPct || asked.three != DEFAULT_3V3)
        kept.three = asked.three;

    if (bots >= Matches{1, 1}.Places())
    {
        kept.two = std::max(kept.two, std::min<std::uint32_t>(asked.two, 1));
        kept.three = std::max(kept.three, std::min<std::uint32_t>(asked.three, 1));
    }

    auto const fits = [&](Matches const& matches)
    { return std::uint64_t(matches.Places()) * 100 <= std::uint64_t(bots) * maxPct; };
    for (bool more = true; more;)
    {
        more = false;
        if (kept.two < asked.two && fits({kept.two + 1, kept.three}))
        {
            ++kept.two;
            more = true;
        }
        if (kept.three < asked.three && fits({kept.two, kept.three + 1}))
        {
            ++kept.three;
            more = true;
        }
    }
    return kept;
}

// The matches worth of teams that may wait in the queue. One more than are missing: the core only pairs teams within
// 150 points of matchmaking rating for the first ten minutes, so two teams alone often waited for nothing. The same
// for a player who waits, up to two matches more than asked: the bots of those would play each other all the same.
inline constexpr std::uint32_t FOR_PLAYER = 2;

inline std::uint32_t Waiting(std::uint32_t wanted, std::uint32_t running, bool playerWaits)
{
    if (running < wanted)
        return wanted - running + 1;
    return playerWaits && running < wanted + FOR_PLAYER ? 2 : 0;
}

// Places still open in the matches of a format, running and waiting. A team of that format comes first to them: while
// there are some, its members take no place in a battleground of bots, where they would keep it from playing.
inline bool PlacesOpen(std::uint32_t taken, std::uint32_t teamSize, std::uint32_t waiting, std::uint32_t running)
{
    return taken < 2 * teamSize * (waiting + running);
}

// The teams of a format. Our default count is for a server whose level 60 bots fill it with maxPct of them; a smaller
// one has its share of it, and always enough for the matches it keeps going. A count of the owner's own is kept.
// seats: of all the formats at their default count.
inline std::uint32_t Teams(std::uint32_t configured, std::uint32_t ours, std::uint32_t matches, std::uint32_t seats,
                           std::uint32_t bots, std::uint32_t maxPct)
{
    if (configured != ours || !maxPct || std::uint64_t(seats) * 100 <= std::uint64_t(bots) * maxPct)
        return configured;
    std::uint32_t const share = std::uint32_t(std::uint64_t(configured) * bots * maxPct / (std::uint64_t(seats) * 100));
    return std::min(configured, std::max(share, 2 * matches));
}

// Whether the random bots are in, so that battles of their own may start. 95 % of the count asked was the only rule,
// and a realm whose bots leave for simulated battles and dungeons stayed at 92 % for good, without a battle. Half of
// them, and no new most in five minutes, is enough.
inline bool BotsAreIn(std::uint32_t online, std::uint32_t asked, std::uint32_t secondsSinceMost)
{
    return std::uint64_t(online) * 100 >= std::uint64_t(asked) * 95 ||
           (std::uint64_t(online) * 2 >= asked && secondsSinceMost >= 5 * 60);
}
}  // namespace CoaArenaRules

#endif
