// Unit check for CoaArenaPairRules.h (which arena teams of bots the server queues, and when).
#include "Bot/CoaArenaPairRules.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

using namespace CoaArenaPairs;
using Sent = std::vector<std::size_t>;

namespace
{
struct Played
{
    double two = 0.0;         // of the time with two matches or more
    double rematches = 0.0;   // of the matches: the last one of both teams was the same
    std::uint32_t player = 0; // matches of the player's team
    std::uint32_t waited = 0; // its longest wait, seconds
};

// Four hours of a format: the server's pass every five seconds, the core's queue, the ratings that move. withPlayer: a
// player's team queues again 30 seconds after each of its matches.
Played Play(std::size_t count, std::uint32_t target, bool withPlayer, std::uint32_t seed)
{
    struct Side
    {
        double rating;
        double skill;
        std::uint32_t last = 0;
        std::int64_t sentAt = 0;
        std::int64_t freeAt = 0;
        bool busy = false;
    };
    struct Match
    {
        std::int64_t end;
        std::size_t a, b;
        std::int64_t start;
    };
    struct Waiting
    {
        std::size_t team;
        std::int64_t since;
    };

    std::mt19937 engine(seed);
    auto const between = [&](double from, double to) { return from + (to - from) * (engine() / 4294967296.0); };
    auto const bell = [&](double spread) { return spread * (between(-1, 1) + between(-1, 1) + between(-1, 1)); };

    std::vector<Side> sides;
    for (std::size_t i = 0; i < count; ++i)
        sides.push_back({between(1400, 1600), bell(60)});
    std::size_t const player = count;
    sides.push_back({1500, 0});
    Limits const limits;
    auto const teamOf = [&](std::size_t i)
    { return Team{std::uint32_t(i + 1), std::uint32_t(sides[i].rating), sides[i].last, sides[i].sentAt}; };

    std::vector<Match> running;
    std::vector<Waiting> queue;
    std::vector<Waiting> onWay;  // since: when it gets there
    std::int64_t playerAt = withPlayer ? 600 : -1;
    std::uint64_t two = 0, seconds = 0, games = 0, rematches = 0;
    Played played;
    for (std::int64_t now = 1; now < 4 * 3600; ++now)
    {
        for (std::size_t i = running.size(); i-- > 0;)
        {
            if (running[i].end > now)
                continue;
            Match const match = running[i];
            running.erase(running.begin() + i);
            Side& a = sides[match.a];
            Side& b = sides[match.b];
            auto const chance = [](double mine, double theirs) { return 1.0 / (1.0 + std::pow(10.0, (theirs - mine) / 400.0)); };
            double const change = 24.0 * ((between(0, 1) < chance(a.skill, b.skill) ? 1.0 : 0.0) - chance(a.rating, b.rating));
            a.rating += change;
            b.rating -= change;
            ++games;
            rematches += MetEachOther(teamOf(match.a), teamOf(match.b));
            a.last = std::uint32_t(match.b + 1);
            b.last = std::uint32_t(match.a + 1);
            for (std::size_t team : {match.a, match.b})
            {
                sides[team].busy = false;
                sides[team].freeAt = now + 10;
                if (team == player)
                    playerAt = now + 30;
            }
        }
        if (now == playerAt)
            queue.push_back({player, now});
        for (std::size_t i = onWay.size(); i-- > 0;)
            if (onWay[i].since <= now)
            {
                queue.push_back(onWay[i]);
                onWay.erase(onWay.begin() + i);
            }

        // The core: the last opponent is not looked at between teams of opposite sides.
        for (bool found = true; found;)
        {
            found = false;
            for (std::size_t a = 0; a < queue.size() && !found; ++a)
                for (std::size_t b = a + 1; b < queue.size() && !found; ++b)
                {
                    Team const x = teamOf(queue[a].team);
                    Team const y = teamOf(queue[b].team);
                    std::int64_t const waited = now - std::min(queue[a].since, queue[b].since);
                    std::int64_t const least = now - std::max(queue[a].since, queue[b].since);
                    bool const anyRating = waited >= limits.anyRatingAfter && (!least || least >= limits.anyRatingAfter);
                    if ((Gap(x, y) > limits.ratingGap && !anyRating) ||
                        (MetLast(x, y) && waited < limits.sameOpponentAfter && (x.id + y.id) % 2 == 0))
                        continue;
                    for (std::size_t each : {a, b})
                        if (queue[each].team == player)
                        {
                            ++played.player;
                            played.waited = std::max(played.waited, std::uint32_t(now - queue[each].since));
                        }
                    std::int64_t const start = now + 5;
                    running.push_back({start + std::int64_t(between(40, 110)), queue[a].team, queue[b].team, start});
                    queue.erase(queue.begin() + b);
                    queue.erase(queue.begin() + a);
                    found = true;
                }
        }

        if (now % 5 == 0)
        {
            Format format;
            std::vector<std::size_t> free;
            for (std::size_t i = 0; i < count; ++i)
            {
                format.teams.push_back(teamOf(i));
                if (sides[i].busy || sides[i].freeAt > now)
                    continue;
                format.free.push_back(teamOf(i));
                free.push_back(i);
            }
            for (Waiting const& waiting : queue)
                format.queued.push_back({teamOf(waiting.team), waiting.team == player, std::uint32_t(now - waiting.since)});
            for (Waiting const& waiting : onWay)
                format.queued.push_back({teamOf(waiting.team)});
            format.running = std::uint32_t(running.size());
            format.target = target;
            for (std::size_t chosen : Choose(format, limits))
            {
                Side& side = sides[free[chosen]];
                side.busy = true;
                side.sentAt = now;
                onWay.push_back({free[chosen], now + 5 + std::int64_t(between(0, 7))});
            }
        }
        if (now >= 1800)
        {
            ++seconds;
            two += std::count_if(running.begin(), running.end(), [&](Match const& match) { return match.start <= now; }) >= 2;
        }
    }
    played.two = double(two) / seconds;
    played.rematches = games ? double(rematches) / games : 0.0;
    return played;
}

double TwoAtOnce(std::size_t teams, std::uint32_t target)
{
    double sum = 0.0;
    for (std::uint32_t seed = 1; seed <= 8; ++seed)
    {
        Played const played = Play(teams, target, false, seed);
        sum += played.two / 8;
        // Nobody trades wins: two teams do not meet twice in a row.
        assert(teams <= 2 || played.rematches < 0.01);
    }
    return sum;
}
}  // namespace

int main()
{
    Limits const limits;
    assert(Target(0) == 0 && Target(2) == 3 && Target(3) == 4);

    // Two that may meet, within 150 points and not their last opponent.
    Team const a{1, 1500}, b{2, 1520}, c{3, 1700}, d{4, 1690};
    Format format;
    format.teams = format.free = {a, b, c, d};
    format.target = 2;
    assert((Choose(format, limits) == Sent{2, 3}));  // the closest, nobody has played
    format.free[2].sentAt = 100;
    assert((Choose(format, limits) == Sent{0, 1}));  // then those that have rested the longest
    format.free[0].last = 2;
    assert((Choose(format, limits) == Sent{2, 3}));
    format.running = 2;
    assert(Choose(format, limits).empty());
    format.target = 0;  // no match of bots asked for
    format.running = 0;
    assert(Choose(format, limits).empty());

    // Two on their way to the queue: no third before they have met.
    format.target = 3;
    format.free = {c, d};
    format.queued = {{a}, {b}};
    assert(Choose(format, limits).empty());

    // A player waits: the closest team that suits is theirs, whatever the matches running, and only one.
    Queued const player{{99, 1600}, true, 5};
    format.free = {a, b, c, d};
    format.queued = {player};
    format.running = 9;
    assert((Choose(format, limits) == Sent{1}));  // 80 points away; the others 90 and 100
    format.queued = {player, {b}};
    assert(Choose(format, limits).empty());
    // Its last opponent only when there is no other: the core lets them meet after two minutes.
    format.queued = {{{99, 1600, 2}, true, 5}};
    assert((Choose(format, limits) == Sent{3}));
    format.free = {b};
    assert((Choose(format, limits) == Sent{0}));
    // Far from all of them, it waits as long as the core makes it wait, then gets the closest.
    format.free = {a, b, c, d};
    format.queued = {{{99, 2300}, true, 599}};
    assert(Choose(format, limits).empty());
    format.queued[0].seconds = 600;
    assert((Choose(format, limits) == Sent{2}));
    // Two teams of players that may meet need nobody; two that have just met do.
    format.queued = {player, {{98, 1650}, true, 5}};
    assert(Choose(format, limits).empty());
    format.queued = {{{99, 1600, 98}, true, 5}, {{98, 1650, 99}, true, 5}};
    assert(Choose(format, limits).size() == 1);

    // The teams kept for the players: theirs when none of those that play suits, before a last opponent, and in no
    // match of bots.
    {
        Team spare{5, 1600}, other{6, 1610};
        spare.forPlayers = other.forPlayers = true;
        Format kept;
        kept.teams = {a, b, c, d};
        kept.target = 3;
        kept.free = {spare, a, other};
        kept.queued = {player};
        assert((Choose(kept, limits) == Sent{1}));
        kept.queued = {{{99, 1600, 1}, true, 5}};
        assert((Choose(kept, limits) == Sent{0}));
        kept.queued = {};
        assert(Choose(kept, limits).empty());
        kept.free = {spare, other};
        assert(Choose(kept, limits).empty());
        kept.queued = {{a, false, 200}};
        assert(Choose(kept, limits).empty());
    }

    // One that waited ten minutes takes any newcomer, not a team that was already there and has not waited as long.
    format.free = {a, b, c, d};
    format.queued = {{{99, 2300}, true, 600}, {{98, 1650}, true, 100}};
    assert((Choose(format, limits) == Sent{2}));
    format.free = {b, d};
    format.queued = {{{98, 1650}, true, 100}, {{99, 2300}, true, 600}};
    assert((Choose(format, limits) == Sent{1}));
    format.queued[0].seconds = 0;
    assert(Choose(format, limits).empty());
    format.queued[0].seconds = 600;
    assert(Choose(format, limits).empty());

    // One left alone in the queue (a player took its opponent) gets another. Its last opponent never when that was the
    // last match of both, unless there are only two teams.
    format.running = 9;
    format.queued = {{{1, 1500, 2}, false, 5}};
    format.free = {{2, 1520, 1}, c};
    assert(Choose(format, limits).empty());
    format.queued[0].seconds = 200;
    assert(Choose(format, limits).empty());
    format.free = {{2, 1520, 7}, c};
    assert((Choose(format, limits) == Sent{0}));
    format.teams = {{1, 1500, 2}, {2, 1520, 1}};
    format.free = {{2, 1520, 1}};
    assert((Choose(format, limits) == Sent{0}));

    // One too far from all the others waits in the queue, where the core drops the limit after ten minutes; the others go
    // on meanwhile.
    Team const far{5, 2000};
    format = {};
    format.target = 3;
    format.teams = {a, b, far};
    format.free = {far};
    assert((Choose(format, limits) == Sent{0}));
    format.queued = {{far, false, 60}};
    format.free = {a, b};
    assert((Choose(format, limits) == Sent{0, 1}));
    format.queued = {{far, false, 600}};
    assert((Choose(format, limits) == Sent{1}));
    // A team that only waits for a busy one is not sent alone.
    format.teams = {a, b, c};
    format.queued = {};
    format.free = {a};
    assert(Choose(format, limits).empty());

    // Four hours each: with four teams, those out of a match are left with their last opponent; five on a small realm.
    double const four = TwoAtOnce(4, 3);
    double const five = TwoAtOnce(5, 3);
    double const twelve = TwoAtOnce(12, 3);
    assert(four > 0.05 && five > four && five > 0.25);
    assert(TwoAtOnce(8, 3) > 0.65 && twelve > 0.8 && TwoAtOnce(16, 4) > 0.9);

    // A player who queues again and again always finds a team of bots.
    for (std::size_t teams : {4u, 5u, 12u})
        for (std::uint32_t seed = 1; seed <= 8; ++seed)
        {
            Played const played = Play(teams, 3, true, seed);
            assert(played.player > 40 && played.waited < 400);
        }
    return 0;
}
