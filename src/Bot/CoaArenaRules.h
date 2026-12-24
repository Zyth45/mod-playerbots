/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_ARENA_RULES_H
#define COA_ARENA_RULES_H

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>
#include <tuple>
#include <vector>

// The rated arenas the teams of random bots keep going on their own (RandomPlayerbotMgr::CheckBgQueue).
// Pure rules: tests/coa_arena_rules.cpp.
namespace CoaArenaRules
{
// Our defaults, the only counts the share of bots holds back: another count is the server owner's own choice.
inline constexpr std::uint32_t DEFAULT_2V2 = 2;
inline constexpr std::uint32_t DEFAULT_3V3 = 3;
// The default count of teams, -1 in the configuration: the share of the bots decides (Playing).
inline constexpr std::uint32_t TEAMS_BY_SHARE = std::numeric_limits<std::uint32_t>::max();
inline constexpr std::uint32_t TEAMS_BEFORE = 12;  // of each format then, before the first count of the bots
inline constexpr std::uint32_t TEAMS_READY = 3;  // of each format at our default count, for the players who queue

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

// The incomplete teams that fill up, those with the most members first: with the whole ones, they are never more than
// target. The others stay as they are. members: of each team there is; room: the bots that may still join a team.
inline std::vector<std::size_t> ToFill(std::vector<std::uint32_t> const& members, std::uint32_t target,
                                       std::uint32_t size, std::uint32_t room)
{
    std::uint32_t whole = 0;
    std::vector<std::size_t> open;
    for (std::size_t i = 0; i < members.size(); ++i)
        if (members[i] >= size)
            ++whole;
        else
            open.push_back(i);
    std::stable_sort(open.begin(), open.end(),
                     [&](std::size_t a, std::size_t b) { return members[a] > members[b]; });

    std::vector<std::size_t> fill;
    for (std::size_t i : open)
    {
        std::uint32_t const need = size - members[i];
        if (whole + fill.size() >= target)
            break;
        if (need > room)
            continue;
        room -= need;
        fill.push_back(i);
    }
    return fill;
}

// The seats those teams still have.
inline std::uint32_t SeatsToFill(std::vector<std::uint32_t> const& members, std::uint32_t target, std::uint32_t size,
                                 std::uint32_t room)
{
    std::uint32_t seats = 0;
    for (std::size_t i : ToFill(members, target, size, room))
        seats += size - members[i];
    return seats;
}

// The teams still to make.
inline std::uint32_t ToMake(std::vector<std::uint32_t> const& members, std::uint32_t target, std::uint32_t size,
                            std::uint32_t room)
{
    std::uint32_t const count =
        std::uint32_t(std::count_if(members.begin(), members.end(), [&](std::uint32_t n) { return n >= size; }) +
                      ToFill(members, target, size, room).size());
    if (count >= target)
        return 0;
    return std::min(target - count, (room - SeatsToFill(members, target, size, room)) / size);
}

// The teams of bots there are of one format, and those wanted.
struct Format
{
    struct Team
    {
        std::uint32_t members;
        std::uint32_t side;       // Alliance 0, Horde 1; other: its captain is unknown, the team counts nowhere
        bool withPlayer = false;  // a player's team: who joins it is theirs to say, and it takes no place in the count
    };

    std::uint32_t size;
    std::vector<Team> teams;
    bool bySide = false;                     // at our default count: shared out by side (Place)
    std::array<std::uint32_t, 2> perSide{};  // the teams wanted then
    std::uint32_t both = 0;                  // or those of the server owner's own count, whatever the sides
};

struct Plan
{
    std::vector<std::size_t> fill;  // the teams of that side to fill up, among those of the format
    std::uint32_t make = 0;         // those to make
};

// What the bots of a side do in a format. half: of the bots of each side, the most in the teams shared out by side, all
// those formats together; the seats to fill in the other one come before a new team.
inline Plan PlanOf(std::vector<Format> const& formats, std::size_t which, std::uint32_t side,
                   std::array<std::uint32_t, 2> const& half)
{
    Plan plan;
    if (side > 1)
        return plan;

    Format const& format = formats[which];
    auto const membersOf = [side](Format const& of, std::vector<std::size_t>* index)
    {
        std::vector<std::uint32_t> members;
        for (std::size_t i = 0; i < of.teams.size(); ++i)
            if (!of.teams[i].withPlayer && of.teams[i].side < 2 && (!of.bySide || of.teams[i].side == side))
            {
                members.push_back(of.teams[i].members);
                if (index)
                    index->push_back(i);
            }
        return members;
    };

    std::uint32_t room = std::numeric_limits<std::uint32_t>::max();
    if (format.bySide)
    {
        std::uint32_t taken = 0;
        for (Format const& of : formats)
            if (of.bySide)
                for (std::uint32_t const count : membersOf(of, nullptr))
                    taken += count;
        room = half[side] > taken ? half[side] - taken : 0;
    }

    std::vector<std::size_t> index;
    std::vector<std::uint32_t> const members = membersOf(format, &index);
    std::uint32_t const target = format.bySide ? format.perSide[side] : format.both;
    for (std::size_t i : ToFill(members, target, format.size, room))
        if (format.teams[index[i]].side == side)
            plan.fill.push_back(index[i]);

    if (format.bySide)
        for (std::size_t i = 0; i < formats.size(); ++i)
            if (i != which && formats[i].bySide)
                room -= std::min(room, SeatsToFill(membersOf(formats[i], nullptr), formats[i].perSide[side],
                                                   formats[i].size, room));
    plan.make = ToMake(members, target, format.size, room);
    return plan;
}

struct Matches
{
    std::uint32_t two = 0;
    std::uint32_t three = 0;

    bool operator==(Matches const& other) const { return two == other.two && three == other.three; }
    std::uint32_t Places() const { return two * 4 + three * 6; }
};

// Fewer level 60 bots online than this: no team and no match of ours. Two teams of each format take ten of them.
inline constexpr std::uint32_t BOTS_LEAST = 20;

// The matches kept going, one more of each in turn while the players in them stay under maxPct of the bots online of
// the bracket (0: no limit). Every server with BOTS_LEAST of them has one 2v2 and one 3v3.
inline Matches Share(Matches asked, std::uint32_t bots, std::uint32_t maxPct)
{
    Matches kept;
    if (!maxPct || asked.two != DEFAULT_2V2)
        kept.two = asked.two;
    if (!maxPct || asked.three != DEFAULT_3V3)
        kept.three = asked.three;

    if (bots < BOTS_LEAST)
        return kept;
    kept.two = std::max(kept.two, std::min<std::uint32_t>(asked.two, 1));
    kept.three = std::max(kept.three, std::min<std::uint32_t>(asked.three, 1));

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

// When the captains queue their teams themselves (AiPlayerbot.RandomBotArenaPairing = 0), the matches worth of teams that
// may wait in the queue. One more than are missing: the core only pairs teams within 150 points of matchmaking rating for
// the first ten minutes, so two teams alone often waited for nothing. The same for a player who waits, up to two matches
// more than asked: the bots of those would play each other all the same.
inline constexpr std::uint32_t FOR_PLAYER = 2;

inline std::uint32_t Waiting(std::uint32_t wanted, std::uint32_t running, bool playerWaits)
{
    if (running < wanted)
        return wanted - running + 1;
    return playerWaits && running < wanted + FOR_PLAYER ? 2 : 0;
}

// Places still open in the matches of a format then, running and waiting. A team of that format comes first to them:
// while there are some, its members take no place in a battleground of bots, where they would keep it from playing.
inline bool PlacesOpen(std::uint32_t taken, std::uint32_t teamSize, std::uint32_t waiting, std::uint32_t running)
{
    return taken < 2 * teamSize * (waiting + running);
}

// A format: the count of teams configured, whether it is TEAMS_BY_SHARE, and whether bots keep matches of it going.
struct Asked
{
    std::uint32_t configured = 0;
    bool ours = false;
    bool matches = false;
};

struct Teams
{
    std::uint32_t two = 0;
    std::uint32_t three = 0;

    bool operator==(Teams const& other) const { return two == other.two && three == other.three; }
};

// The bots that live for the arena: pct of the realm's, and maxPct of its level 60 bots at most (0: no such limit), so
// that the first ones to get there run dungeons. realm: the bots asked for, of all levels.
inline std::uint32_t Population(std::uint32_t realm, std::uint32_t pct, std::uint32_t level60, std::uint32_t maxPct)
{
    std::uint64_t const share = std::uint64_t(realm) * pct / 100;
    std::uint64_t const most = maxPct ? std::uint64_t(level60) * maxPct / 100 : level60;
    return std::uint32_t(std::min(share, most));
}

// The level 60 bots come and go: the count goes up at once, and down only when it was lower for ten passes, one a minute.
// A team changed its life each time one of them left.
struct Steady
{
    std::uint32_t kept = 0;
    std::uint32_t lower = 0;  // passes

    std::uint32_t Update(std::uint32_t wanted)
    {
        lower = wanted < kept ? lower + 1 : 0;
        if (wanted >= kept || lower >= 10)
        {
            kept = wanted;
            lower = 0;
        }
        return kept;
    }
};

// Their teams: three of 2v2 first, then two of 3v3, then as many of each. One alone has nobody to play against. A count
// of the owner's own is kept, and the other format has its part of the bots, two fifths in 2v2.
inline Teams Playing(std::uint32_t population, Asked const& two, Asked const& three)
{
    Teams teams{two.ours ? 0 : two.configured, three.ours ? 0 : three.configured};
    bool const twos = two.ours && two.matches;
    bool const threes = three.ours && three.matches;
    if (twos && threes)
    {
        for (std::uint32_t left = population;;)
        {
            if (teams.two >= 3 && !teams.three && left >= 6)
            {
                teams.three = 2;
                left -= 6;
            }
            else if (teams.three && teams.three <= teams.two && left >= 3)
            {
                ++teams.three;
                left -= 3;
            }
            else if (left >= 2)
            {
                ++teams.two;
                left -= 2;
            }
            else
                break;
        }
    }
    else if (twos)
        teams.two = (teams.three && three.matches ? population * 2 / 5 : population) / 2;
    else if (threes)
        teams.three = (teams.two && two.matches ? population * 3 / 5 : population) / 3;
    if (two.ours && teams.two == 1)
        teams.two = 0;
    if (three.ours && teams.three == 1)
        teams.three = 0;
    return teams;
}

// The teams there are of a format at our default count: those that play, and three at least, or a player who queues on a
// small realm, or a new one, would find nobody. The bots of the others live as the rest do, and play only against a
// player. None under BOTS_LEAST.
inline std::uint32_t There(std::uint32_t playing, Asked const& asked, std::uint32_t level60)
{
    if (!asked.ours)
        return asked.configured;
    return level60 < BOTS_LEAST ? 0 : std::max(playing, TEAMS_READY);
}

// The teams of each side (Alliance, Horde): a team is of one faction, and half of a side's level 60 bots at most are in
// one. bots: online, of each side; have: the teams there are. The teams there are come first and count wherever they
// are, so none is made on the other side when the sides change; the new ones go to each side by its share of the bots.
// Two teams of a format come before the rest, one alone has nobody to play against.
struct Sides
{
    std::array<std::uint32_t, 2> two{};
    std::array<std::uint32_t, 2> three{};
};

inline Sides Place(std::uint32_t two, std::uint32_t three, std::array<std::uint32_t, 2> const& bots,
                   Sides const& have = {})
{
    struct Placing
    {
        std::uint32_t size;
        std::uint32_t left;                 // still to place
        std::array<std::uint32_t, 2> have;  // of the teams there are, those not placed
        std::uint32_t make;                 // those to make
        std::array<std::uint32_t, 2> teams{};
    };
    auto const format = [](std::uint32_t size, std::uint32_t count, std::array<std::uint32_t, 2> const& there)
    { return Placing{size, count, there, count - std::min(count, there[0] + there[1])}; };
    Placing twos = format(2, two, have.two);
    Placing threes = format(3, three, have.three);
    std::array<std::uint32_t, 2> seats{};

    // The side with the fewest seats for its bots takes the next team.
    auto const put = [&](Placing& of, bool existing)
    {
        std::array<bool, 2> can{};
        for (std::size_t side : {0u, 1u})
            can[side] = (seats[side] + of.size) * 2 <= bots[side] && (!existing || of.have[side]);
        if (!of.left || (!can[0] && !can[1]))
            return false;
        std::size_t const side = !can[0] || (can[1] && std::uint64_t(seats[1] + of.size) * bots[0] <
                                                           std::uint64_t(seats[0] + of.size) * bots[1]);
        seats[side] += of.size;
        ++of.teams[side];
        --of.left;
        if (existing)
            --of.have[side];
        else
            of.make -= std::min<std::uint32_t>(of.make, 1);
        return true;
    };
    auto const pair = [&](Placing& of)
    {
        auto const before = seats;
        for (int team = 0; team < 2; ++team)
            if (!put(of, true) && !put(of, false))
            {
                seats = before;
                of.teams = {};
                of.left = 0;
                return;
            }
    };
    pair(threes);
    pair(twos);
    for (bool more = true; more;)
    {
        more = put(threes, true);
        more = put(twos, true) || more;
    }
    for (bool more = true; more;)
    {
        more = threes.make && put(threes, false);
        more = (twos.make && put(twos, false)) || more;
    }
    return {twos.teams, threes.teams};
}

// The teams wanted in both formats. ours: the format is at our default count, its teams are shared out by side.
inline void SetTargets(Format& twos, Format& threes, std::uint32_t two, std::uint32_t three, bool ours2v2,
                       bool ours3v3, std::array<std::uint32_t, 2> const& bots)
{
    auto const there = [](Format const& format)
    {
        std::array<std::uint32_t, 2> count{};
        for (Format::Team const& team : format.teams)
            if (!team.withPlayer && team.side < 2)
                ++count[team.side];
        return count;
    };
    Sides const sides = Place(ours2v2 ? two : 0, ours3v3 ? three : 0, bots, {there(twos), there(threes)});
    twos.bySide = ours2v2;
    twos.perSide = sides.two;
    twos.both = two;
    threes.bySide = ours3v3;
    threes.perSide = sides.three;
    threes.both = three;
}

// The teams that play the matches of bots, best first: those with everyone online, then those that played already, so
// that they stay the same, then those with the most members online. The others are for the players. One that played
// keeps its place while a member is away for less than five passes, one a minute.
struct Whole
{
    std::uint32_t online = 0;
    bool played = false;
    std::uint32_t away = 0;  // passes without everyone
};

inline std::vector<std::size_t> Order(std::vector<Whole> const& teams, std::uint32_t size)
{
    std::vector<std::size_t> order(teams.size());
    for (std::size_t i = 0; i < order.size(); ++i)
        order[i] = i;
    auto const rank = [&](std::size_t i)
    { return std::tuple(teams[i].online >= size || (teams[i].played && teams[i].away < 5), teams[i].played, teams[i].online); };
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return rank(a) > rank(b); });
    return order;
}

// The incomplete teams of a format that no longer fill up: their members are free for the rest.
inline std::vector<std::size_t> Idle(std::vector<Format> const& formats, std::size_t which,
                                     std::array<std::uint32_t, 2> const& half)
{
    Format const& format = formats[which];
    std::vector<bool> fills(format.teams.size(), false);
    for (std::uint32_t side : {0u, 1u})
        for (std::size_t team : PlanOf(formats, which, side, half).fill)
            fills[team] = true;

    std::vector<std::size_t> idle;
    for (std::size_t i = 0; i < format.teams.size(); ++i)
        if (!format.teams[i].withPlayer && format.teams[i].members < format.size && !fills[i])
            idle.push_back(i);
    return idle;
}

// Whether a bot is kept for its arena team. teams: its team in each slot, 0 for none.
template <class IsIdle>
bool Kept(std::array<std::uint32_t, TEAM_SLOTS> const& teams, IsIdle&& isIdle)
{
    return std::any_of(teams.begin(), teams.end(), [&](std::uint32_t team) { return team && !isIdle(team); });
}

// Whether the group of a team may be made now: nobody in it is lent to an event or to another module.
template <class Guid, class IsLent>
bool MayGather(Guid const& captain, std::vector<Guid> const& members, IsLent&& isLent)
{
    return !isLent(captain) && std::none_of(members.begin(), members.end(), isLent);
}

// Whether the random bots are in, so that battles of their own may start. 95 % of the count asked was the only rule,
// and a realm whose bots leave for simulated battles and dungeons stayed at 92 % for good, without a battle. Half of
// them, and no new most in five minutes, is enough.
inline bool BotsAreIn(std::uint32_t online, std::uint32_t asked, std::uint32_t secondsSinceMost)
{
    return std::uint64_t(online) * 100 >= std::uint64_t(asked) * 95 ||
           (std::uint64_t(online) * 2 >= asked && secondsSinceMost >= 5 * 60);
}

// Once in, they stay so while half of them are online: each new most reopened the wait of five minutes, without a match,
// and the arena teams went to the battlegrounds meanwhile (24/12/2026: from 79 to 123 bots of 130, no match for the
// next twenty minutes). Under half, they are waited for again as at the start.
class BotsIn
{
public:
    // now: in seconds, never going back.
    bool Update(std::uint32_t online, std::uint32_t asked, std::int64_t now)
    {
        bool const half = online && std::uint64_t(online) * 2 >= asked;
        if (online > most || (in && !half))
        {
            most = online;
            mostAt = now;
        }
        in = half && (in || BotsAreIn(online, asked, std::uint32_t(now - mostAt)));
        return in;
    }

private:
    bool in = false;
    std::uint32_t most = 0;
    std::int64_t mostAt = 0;
};

// The rated matches of the bots stopped although some are wanted, or are back: said once each, for the server log.
class Quiet
{
public:
    enum class Says : std::uint8_t
    {
        Nothing,
        Stopped,  // none for ten minutes
        Back
    };

    // seconds, with Back or Stopped: how long there was none.
    Says Update(bool wanted, std::uint32_t running, std::int64_t now, std::uint32_t& seconds)
    {
        if (!wanted || running || !since)
        {
            seconds = since ? std::uint32_t(now - since) : 0;
            bool const back = said && running;
            since = now;
            said = said && !running && wanted;
            return back ? Says::Back : Says::Nothing;
        }
        seconds = std::uint32_t(now - since);
        if (said || seconds < 10 * 60)
            return Says::Nothing;
        said = true;
        return Says::Stopped;
    }

private:
    std::int64_t since = 0;  // the last time a match was running, or none was wanted
    bool said = false;
};
}  // namespace CoaArenaRules

#endif
