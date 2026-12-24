/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_ARENA_PAIR_RULES_H
#define COA_ARENA_PAIR_RULES_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

// Which arena teams of bots go to the rated queue of a format now (CoaArenaPairing, every five seconds). Each captain
// queued its team on its own: two teams the core does not pair waited there for up to ten minutes, and the matches
// asked for did not start. Only teams that may meet are sent, together.
// Pure rules: tests/coa_arena_pairs.cpp.
namespace CoaArenaPairs
{
// The core's own rules (Arena.MaxRatingDifference, Arena.RatingDiscardTimer, Arena.PreviousOpponentsDiscardTimer).
struct Limits
{
    std::uint32_t ratingGap = 150;
    std::uint32_t anyRatingAfter = 600;    // seconds in the queue
    std::uint32_t sameOpponentAfter = 120;
};

// Seconds in the queue: a team on its way, or that the core pairs now.
inline constexpr std::uint32_t JUST_CAME = 10;

struct Team
{
    std::uint32_t id = 0;
    std::uint32_t rating = 0;  // of matchmaking
    std::uint32_t last = 0;    // its last opponent
    std::int64_t sentAt = 0;   // to the queue, the last time; 0: not yet
    bool forPlayers = false;   // of bots that live as the others do: it only plays against a player
};

// A team in the queue, not invited to a match yet, or on its way there.
struct Queued
{
    Team team;
    bool withPlayer = false;
    std::uint32_t seconds = 0;
};

struct Format
{
    std::vector<Team> teams;     // of bots, that play the matches of bots: free or not
    std::vector<Team> free;      // those that can queue now, with those for the players
    std::vector<Queued> queued;  // those of players included
    std::uint32_t running = 0;   // the matches of the format
    std::uint32_t target = 0;    // the matches wanted (Target)
};

// One match more than asked: one ends every minute or so, and the next takes a while to start.
inline std::uint32_t Target(std::uint32_t asked) { return asked ? asked + 1 : 0; }

inline std::uint32_t Gap(Team const& a, Team const& b)
{
    return a.rating > b.rating ? a.rating - b.rating : b.rating - a.rating;
}

inline bool MetLast(Team const& a, Team const& b) { return a.last == b.id || b.last == a.id; }

// The last match of both was that one: never again at once, or two teams could trade wins.
inline bool MetEachOther(Team const& a, Team const& b) { return a.last == b.id && b.last == a.id; }

// Whether they may meet at once.
inline bool CanMeet(Team const& a, Team const& b, Limits const& limits)
{
    return a.id != b.id && Gap(a, b) <= limits.ratingGap && !MetLast(a, b);
}

// The free team of bots to send to one that waits in the queue. A player's gets one whenever the core allows it: one of
// those kept for the players when no other suits, its last opponent when there is no other at all, as that rule of the
// core lasts two minutes only. After these two minutes, a team of bots may meet the last opponent of one of the two, not
// of both, unless there is no third team: with few teams, all could have met the same one last, and none played any more.
inline std::optional<std::size_t> OpponentFor(Queued const& waiting, Format const& format, Limits const& limits)
{
    bool const anyRating = waiting.seconds >= limits.anyRatingAfter;
    auto const isRefused = [&](Team const& team)
    {
        if (waiting.withPlayer || !MetLast(waiting.team, team))
            return false;
        return waiting.seconds < limits.sameOpponentAfter ||
               (format.teams.size() > 2 && MetEachOther(waiting.team, team));
    };
    std::optional<std::size_t> best;
    auto const worse = [&](Team const& team)
    { return std::tuple(MetLast(waiting.team, team), team.forPlayers, Gap(waiting.team, team)); };
    for (std::size_t i = 0; i < format.free.size(); ++i)
    {
        Team const& team = format.free[i];
        if (team.id == waiting.team.id || (team.forPlayers && !waiting.withPlayer) ||
            (!anyRating && Gap(waiting.team, team) > limits.ratingGap) || isRefused(team))
            continue;
        if (!best || worse(team) < worse(format.free[*best]))
            best = i;
    }
    return best;
}

// The teams to send to the queue now, by index in free: none, one, or two that play each other.
// Players come first: while a team of theirs waits without an opponent, the next free team that suits it is theirs.
inline std::vector<std::size_t> Choose(Format const& format, Limits const& limits)
{
    // Those another one in the queue is there for.
    auto const isServed = [&](Queued const& waiting)
    {
        return std::any_of(format.queued.begin(), format.queued.end(), [&](Queued const& other)
        {
            if (other.team.id == waiting.team.id)
                return false;
            // The core starts from the rating of the team that just came, then from that of the oldest one: a team that
            // waited long takes any newcomer, but no other that was already there and has not waited as long.
            bool const anyRating = std::max(waiting.seconds, other.seconds) >= limits.anyRatingAfter &&
                                   (std::min(waiting.seconds, other.seconds) >= limits.anyRatingAfter ||
                                    std::min(waiting.seconds, other.seconds) < JUST_CAME);
            return (anyRating || Gap(waiting.team, other.team) <= limits.ratingGap) &&
                   (waiting.withPlayer != other.withPlayer || !MetLast(waiting.team, other.team));
        });
    };
    for (bool const players : {true, false})
        for (Queued const& waiting : format.queued)
            if (waiting.withPlayer == players && !isServed(waiting))
                if (std::optional<std::size_t> const team = OpponentFor(waiting, format, limits))
                    return {*team};

    // One match at a time is made: with four teams in the queue, the core could leave two that may not meet.
    for (Queued const& a : format.queued)
        for (Queued const& b : format.queued)
            if (!a.withPlayer && !b.withPlayer && CanMeet(a.team, b.team, limits))
                return {};
    if (format.running >= format.target)
        return {};

    // The core may pair a team in the queue with either of the two, and does not look at the last opponent of teams of
    // opposite sides.
    auto const meetsAgain = [&](Team const& team)
    {
        return std::any_of(format.queued.begin(), format.queued.end(), [&](Queued const& waiting)
                           { return !waiting.withPlayer && MetEachOther(waiting.team, team); });
    };

    // Two that may meet, those that have not played for the longest first, then the closest.
    std::vector<std::size_t> pair;
    auto const before = [&](std::size_t a, std::size_t b)
    {
        Team const& x = format.free[a];
        Team const& y = format.free[b];
        return std::tuple(std::max(x.sentAt, y.sentAt), std::min(x.sentAt, y.sentAt), Gap(x, y));
    };
    for (std::size_t a = 0; a < format.free.size(); ++a)
        for (std::size_t b = a + 1; b < format.free.size(); ++b)
            if (!format.free[a].forPlayers && !format.free[b].forPlayers &&
                CanMeet(format.free[a], format.free[b], limits) && !meetsAgain(format.free[a]) &&
                !meetsAgain(format.free[b]) && (pair.empty() || before(a, b) < before(pair[0], pair[1])))
                pair = {a, b};
    if (!pair.empty())
        return pair;

    // One that may meet no other team, playing or not (its rating went far from theirs): it waits in the queue, where
    // the core drops the limit after ten minutes. One at a time.
    if (std::any_of(format.queued.begin(), format.queued.end(),
                    [](Queued const& waiting) { return !waiting.withPlayer; }))
        return {};
    for (std::size_t i = 0; i < format.free.size(); ++i)
        if (!format.free[i].forPlayers && format.teams.size() > 1 &&
            std::none_of(format.teams.begin(), format.teams.end(),
                         [&](Team const& other) { return CanMeet(format.free[i], other, limits); }))
            return {i};
    return {};
}
}  // namespace CoaArenaPairs

#endif
