// Unit check for CoaArenaRules.h (the rated arenas of the bots).
#include "Bot/CoaArenaRules.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <utility>
#include <vector>

using namespace CoaArenaRules;

int main()
{
    Matches const ours{DEFAULT_2V2, DEFAULT_3V3};
    assert(ours.Places() == 26);
    // 65 level 60 bots hold them all at 40 %; fewer hold a part, one of each from twenty bots; none with fewer.
    assert(Share(ours, 65, 40) == ours && !(Share(ours, 64, 40) == ours));
    assert(Share(ours, 25, 40) == (Matches{1, 1}) && Share(ours, 20, 40) == (Matches{1, 1}));
    assert(Share(ours, 19, 40) == (Matches{0, 0}) && Share({5, DEFAULT_3V3}, 19, 40) == (Matches{5, 0}));
    assert(Share(ours, 0, 40) == (Matches{0, 0}));
    assert(Share(ours, 0, 0) == ours);
    // A count of the owner's own is kept, and takes its places first.
    assert(Share({5, 0}, 10, 40) == (Matches{5, 0}));
    assert(Share({4, DEFAULT_3V3}, 55, 40) == (Matches{4, 1}));
    assert(Share({0, 0}, 500, 40) == (Matches{0, 0}));

    // A server already running: level 60 bots with honor and not a team. Their fields as the client has them, 7 for each
    // slot, then the honor points.
    auto const inTeam = [](std::vector<std::uint32_t> const& fields)
    { return InTeam([&](std::uint8_t slot) { return fields[slot * 7]; }); };
    std::vector<std::uint32_t> fields(22, 0);
    fields[21] = 1500;
    assert(!inTeam(fields));
    fields[7] = 12;
    assert(inTeam(fields));
    // The rated solo queue's own team is told by its name.
    assert(IsSoloName("Kaldor 2v2", "Kaldor") && IsSoloName("Kaldor 1v1", "Kaldor"));
    assert(!IsSoloName("Kaldor Raiders", "Kaldor") && !IsSoloName("Kaldor", "Kaldor") && !IsSoloName("Kaldorin 2v2", "Kaldor"));
    // Ten of them a minute at most, each to a team with a seat or to a new one: all the teams stand, then nothing more.
    std::uint32_t const noLimit = 1000;
    for (std::uint32_t size : {2u, 3u})
    {
        std::uint32_t const teams = size == 2 ? 12 : 16;
        std::vector<std::uint32_t> members;
        int minutes = 0;
        auto const wanted = [&]
        { return SeatsToFill(members, teams, size, noLimit) + ToMake(members, teams, size, noLimit) * size; };
        for (; wanted(); ++minutes)
            for (std::uint32_t left = std::min<std::uint32_t>(wanted(), 10); left; --left)
            {
                auto const fill = ToFill(members, teams, size, noLimit);
                if (!fill.empty())
                    ++members[fill.front()];
                else
                    members.push_back(1);
            }
        assert(members.size() == teams && minutes <= 5);
    }
    // Teams there are already. At the target, or under the floor (target 0), an incomplete one stays as it is.
    using Members = std::vector<std::uint32_t>;
    assert(ToFill(Members(20, 2), 12, 2, noLimit).empty() && !ToMake(Members(20, 2), 12, 2, noLimit));
    assert(ToFill({2, 2, 1}, 2, 2, noLimit).empty() && !ToMake({2, 2, 1}, 2, 2, noLimit));
    assert(ToFill({1, 2}, 0, 3, noLimit).empty() && !ToMake({1, 2}, 0, 3, noLimit));
    // The fullest first, as many as the target takes.
    assert(ToFill({1, 3, 2}, 2, 3, noLimit) == std::vector<std::size_t>{2} && ToFill({1, 3, 2}, 3, 3, noLimit).size() == 2);
    assert(SeatsToFill({1, 3, 2}, 3, 3, noLimit) == 3 && ToMake({1, 3, 2}, 5, 3, noLimit) == 2);
    // No more members than there is room for.
    assert(ToFill({1, 2}, 2, 3, 2) == std::vector<std::size_t>{1} && !ToMake({1, 2}, 2, 3, 3) && ToMake({}, 4, 3, 7) == 2);

    // The captains queue their teams themselves.
    assert(Waiting(2, 0, false) == 3 && Waiting(2, 1, true) == 2);
    assert(Waiting(2, 2, false) == 0 && Waiting(0, 0, false) == 0);
    assert(Waiting(2, 2, true) == 2 && Waiting(0, 0, true) == 2);
    assert(Waiting(2, 3, true) == 2 && Waiting(2, 4, true) == 0 && Waiting(0, 2, true) == 0);
    // Two 2v2 running and full, none waiting: free for a battleground. One ended: not any more.
    assert(!PlacesOpen(8, 2, 0, 2) && PlacesOpen(4, 2, 2, 1) && !PlacesOpen(12, 2, 2, 1) && !PlacesOpen(0, 5, 0, 0));

    // The bots of the arena: 4 % of the realm's, 15 % of its level 60 bots at most. 60 at 1,500 bots.
    assert(Population(1500, 4, 800, 15) == 60 && Population(1500, 4, 200, 15) == 30 && Population(1500, 4, 50, 15) == 7);
    assert(Population(130, 4, 50, 15) == 5 && Population(1500, 0, 800, 15) == 0);
    assert(Population(1500, 100, 800, 0) == 800 && Population(0, 4, 0, 15) == 0);
    // Their teams: 2v2 first, up to three, then as many of each.
    Asked const twos{TEAMS_BY_SHARE, true, true}, threes{TEAMS_BY_SHARE, true, true};
    assert((Playing(60, twos, threes) == Teams{12, 12}) && (Playing(50, twos, threes) == Teams{10, 10}));
    assert((Playing(30, twos, threes) == Teams{6, 6}) && (Playing(80, twos, threes) == Teams{16, 16}));
    assert((Playing(12, twos, threes) == Teams{3, 2}) && (Playing(11, twos, threes) == Teams{5, 0}));
    assert((Playing(7, twos, threes) == Teams{3, 0}) && (Playing(5, twos, threes) == Teams{2, 0}));
    assert((Playing(3, twos, threes) == Teams{0, 0}) && (Playing(0, twos, threes) == Teams{0, 0}));
    for (std::uint32_t bots = 0; bots < 400; ++bots)
    {
        Teams const teams = Playing(bots, twos, threes);
        assert(teams.two != 1 && teams.three != 1 && teams.two * 2 + teams.three * 3 <= bots);
        assert(bots < 12 || teams.two * 2 + teams.three * 3 + 2 >= bots);
    }
    // A count of the owner's own is kept, even none; the other format has its part, or all of it without the first.
    assert((Playing(60, {20, false, true}, threes) == Teams{20, 12}) && (Playing(60, twos, {4, false, true}) == Teams{12, 4}));
    assert((Playing(60, twos, {0, false, true}) == Teams{30, 0}) && (Playing(60, {5, false, false}, threes) == Teams{5, 20}));
    // No match of a format asked for: the bots play the other one.
    assert((Playing(60, twos, {TEAMS_BY_SHARE, true, false}) == Teams{30, 0}));
    // The teams there are: three at least for the players, none under twenty level 60 bots.
    assert(There(12, twos, 800) == 12 && There(0, threes, 50) == 3 && There(2, twos, 19) == 0 && There(1, {1, false, true}, 5) == 1);

    // Those that play: complete ones online first, then the same as before. The first team has a member away for long.
    using Order60 = std::vector<std::size_t>;
    assert((Order({{1, true, 5}, {2, false}, {2, true}, {0, false}, {1, false}}, 2) == Order60{2, 1, 0, 4, 3}));
    // One that played keeps its place while a member is away, for a few minutes: before a complete one that did not play,
    // after a complete one that did.
    assert((Order({{1, true}, {2, false}, {2, true}, {0, false}, {1, false}}, 2) == Order60{2, 0, 1, 4, 3}));
    assert((Order({{2, false}, {1, true, 4}}, 2) == Order60{1, 0}) && (Order({{2, false}, {1, true, 5}}, 2) == Order60{0, 1}));
    assert(Order({}, 2).empty());

    // Up at once, down after ten passes in a row.
    Steady steady;
    assert(steady.Update(30) == 30 && steady.Update(29) == 30 && steady.Update(30) == 30);
    for (int pass = 0; pass < 9; ++pass)
        assert(steady.Update(29) == 30);
    assert(steady.Update(29) == 29 && steady.Update(60) == 60);

    // By side: never more than half of its bots, never a format with one team.
    using Side = std::array<std::uint32_t, 2>;
    Sides const even = Place(2, 2, {10, 10});
    assert(even.two == (Side{1, 1}) && even.three == (Side{1, 1}));
    Sides const uneven = Place(2, 2, {17, 3});
    assert(uneven.two == (Side{0, 0}) && uneven.three == (Side{2, 0}));
    assert(Place(2, 2, {7, 3}).three == (Side{0, 0}) && Place(2, 2, {7, 3}).two == (Side{0, 0}));
    for (std::uint32_t alliance = 0; alliance < 200; ++alliance)
        for (std::uint32_t horde = 0; horde < 200; ++horde)
        {
            std::uint32_t const bots = alliance + horde;
            Teams const playing = Playing(Population(1500, 4, bots, 15), twos, threes);
            std::uint32_t const two = There(playing.two, twos, bots), three = There(playing.three, threes, bots);
            Sides const sides = Place(two, three, {alliance, horde});
            assert(2 * (sides.two[0] * 2 + sides.three[0] * 3) <= alliance && 2 * (sides.two[1] * 2 + sides.three[1] * 3) <= horde);
            assert(sides.two[0] + sides.two[1] != 1 && sides.three[0] + sides.three[1] != 1);
            // The bots that play always have their teams: 15 % is far under half of a side, on a realm with both.
            assert(alliance < 40 || horde < 40 ||
                   (sides.two[0] + sides.two[1] >= playing.two && sides.three[0] + sides.three[1] >= playing.three));
            assert(sides.two[0] + sides.two[1] <= two && sides.three[0] + sides.three[1] <= three);
        }
    // A small server, 50 bots: the three teams of each format there for the players.
    Sides const little = Place(3, 3, {25, 25});
    assert(little.two[0] + little.two[1] == 3 && little.three[0] + little.three[1] == 3);
    Sides const big = Place(12, 16, {90, 90});
    assert(big.two[0] + big.two[1] == 12 && big.three[0] + big.three[1] == 16);

    // By each side's share of the bots, not all to the larger one: 38 and 34 of the 72 seats.
    auto const seats = [](Sides const& sides, std::size_t side) { return sides.two[side] * 2 + sides.three[side] * 3; };
    auto const total = [](Side const& teams) { return teams[0] + teams[1]; };
    Sides const first = Place(12, 16, {800, 700});
    assert(total(first.two) == 12 && total(first.three) == 16);
    assert(seats(first, 0) >= 36 && seats(first, 0) <= 41 && seats(first, 0) + seats(first, 1) == 72);
    // The sides change: the same teams, no new one.
    Sides const then = Place(12, 16, {700, 800}, first);
    assert(then.two == first.two && then.three == first.three);
    // A team of the first server on one side only: the missing ones go to the other, up to the count.
    Sides const oneSide = Place(12, 16, {700, 800}, {{12, 0}, {8, 0}});
    assert(oneSide.two == (Side{12, 0}) && oneSide.three == (Side{8, 8}));
    // More teams than asked: a part of them play, none is made.
    Sides const many = Place(4, 6, {33, 32}, {{10, 10}, {10, 10}});
    assert(total(many.two) == 4 && total(many.three) == 6);

    // The plan of a side. Alliance: 2v2 with one of two to fill, 3v3 with one missing; Horde has its own.
    std::vector<Format> formats(2);
    formats[0] = {2, {{2, 0}, {1, 0}, {1, 1}}, true, {2, 1}};
    formats[1] = {3, {{3, 0}}, true, {2, 0}};
    using Index = std::vector<std::size_t>;
    assert(PlanOf(formats, 0, 0, {50, 50}).fill == Index{1} && !PlanOf(formats, 0, 0, {50, 50}).make);
    assert(PlanOf(formats, 0, 1, {50, 50}).fill == Index{2} && PlanOf(formats, 1, 0, {50, 50}).make == 1);
    assert(!PlanOf(formats, 1, 1, {50, 50}).make && PlanOf(formats, 0, 2, {50, 50}).fill.empty());
    // The room is shared: six members, one seat to fill in 2v2, then three for a new 3v3 make ten.
    assert(PlanOf(formats, 1, 0, {10, 50}).make == 1 && !PlanOf(formats, 1, 0, {9, 50}).make);
    assert(PlanOf(formats, 0, 0, {7, 50}).fill == Index{1} && PlanOf(formats, 0, 0, {6, 50}).fill.empty());
    // A team with a player is never filled and takes no place: another is made.
    formats[1].teams.push_back({1, 0, true});
    assert(PlanOf(formats, 1, 0, {50, 50}).fill.empty() && PlanOf(formats, 1, 0, {50, 50}).make == 1);
    // Only the 3v3 count is the owner's own: whole, whatever the sides, and out of the half of the 2v2.
    formats[1] = {3, {{3, 0}, {3, 0}, {2, 1}}, false, {}, 5};
    assert(PlanOf(formats, 1, 1, {0, 0}).fill == Index{2} && PlanOf(formats, 1, 0, {0, 0}).fill.empty());
    assert(PlanOf(formats, 1, 0, {0, 0}).make == 2 && PlanOf(formats, 0, 0, {4, 50}).fill == Index{1});
    // At the target or under the floor, an incomplete team stays as it is.
    formats[0].perSide = {1, 0};
    assert(PlanOf(formats, 0, 0, {50, 50}).fill.empty() && PlanOf(formats, 0, 1, {50, 50}).fill.empty());

    // A small server, 14 and 12 bots: two teams of each format, the same ones when the sides change.
    auto const [smallTwo, smallThree] = std::pair(2u, 2u);
    std::vector<Format> small(2);
    small[0].size = 2;
    small[1].size = 3;
    SetTargets(small[0], small[1], smallTwo, smallThree, true, true, {14, 12});
    assert(small[0].perSide == (Side{1, 1}) && small[1].perSide == (Side{1, 1}));
    small[0].teams = {{2, 0}, {2, 1}};
    small[1].teams = {{3, 0}, {3, 1}};
    SetTargets(small[0], small[1], smallTwo, smallThree, true, true, {12, 14});
    for (std::size_t which : {0u, 1u})
        for (std::uint32_t side : {0u, 1u})
            assert(!PlanOf(small, which, side, {6, 7}).make && PlanOf(small, which, side, {6, 7}).fill.empty());
    // One side has no room left for its 2v2: one more on the other, so that the first has an opponent.
    SetTargets(small[0], small[1], 2, 2, true, true, {16, 8});
    assert(small[0].perSide == (Side{2, 0}) && small[1].perSide == (Side{1, 1}));
    // A team with a player is not one of the two.
    small[0].teams = {{2, 0, true}, {2, 1}};
    SetTargets(small[0], small[1], 2, 2, true, true, {14, 12});
    assert(small[0].perSide == (Side{1, 1}) && PlanOf(small, 0, 0, {7, 6}).make == 1);
    // The 3v3 count is the owner's own: the 2v2 keep their share.
    SetTargets(small[0], small[1], 2, 9, true, false, {14, 12});
    assert(small[0].bySide && !small[1].bySide && small[1].both == 9 && small[0].perSide == (Side{1, 1}));

    // The incomplete teams over the count are idle, their members free; one comes back as soon as the count takes it.
    small[0].teams = {{2, 0}, {1, 0}, {1, 1}, {1, 1, true}};
    small[1].teams = {};
    small[0].bySide = small[1].bySide = true;
    small[0].perSide = {1, 1};
    assert(Idle(small, 0, {50, 50}) == Index{1} && Idle(small, 1, {50, 50}).empty());
    small[0].perSide = {0, 0};
    assert((Idle(small, 0, {50, 50}) == Index{1, 2}));
    small[0].perSide = {2, 1};
    assert(Idle(small, 0, {50, 50}).empty());
    auto const isIdle = [](std::uint32_t team) { return team == 7; };
    assert(Kept({5, 0, 0}, isIdle) && !Kept({7, 0, 0}, isIdle) && !Kept({0, 0, 0}, isIdle) && Kept({7, 5, 0}, isIdle));
    // A captain nobody knows: his team is of no side, is not counted nor filled, and is idle.
    small[0].teams = {{1, 2}, {2, 1}};
    SetTargets(small[0], small[1], 2, 0, true, true, {14, 12});
    assert(small[0].perSide == (Side{1, 1}) && PlanOf(small, 0, 0, {7, 6}).make == 1);
    assert(PlanOf(small, 0, 0, {7, 6}).fill.empty() && Idle(small, 0, {7, 6}) == Index{0});
    small[0].bySide = false;
    small[0].both = 2;
    assert(PlanOf(small, 0, 0, {7, 6}).make == 1 && Idle(small, 0, {7, 6}) == Index{0});
    // A bot lent to an event keeps the group from being made, captain or member.
    auto const isLent = [](int guid) { return guid == 3; };
    assert(MayGather(1, std::vector<int>{2}, isLent) && !MayGather(3, std::vector<int>{2}, isLent));
    assert(!MayGather(1, std::vector<int>{2, 3}, isLent));

    assert(BotsAreIn(950, 1000, 0) && !BotsAreIn(916, 1000, 299) && BotsAreIn(916, 1000, 300));
    assert(BotsAreIn(1394, 1500, 300) && !BotsAreIn(499, 1000, 9999));

    // The bench of 24/12/2026: the wait of the start, then two new mosts that stop nothing.
    {
        BotsIn bots;
        assert(!bots.Update(79, 130, 1000) && !bots.Update(79, 130, 1299) && bots.Update(79, 130, 1300));
        assert(bots.Update(103, 130, 2000) && bots.Update(123, 130, 2060) && bots.Update(98, 130, 2100));
        // Down to half they stay in; under it they are waited for again, five minutes without a new most.
        assert(bots.Update(65, 130, 2200) && !bots.Update(64, 130, 2300) && !bots.Update(80, 130, 2400));
        assert(!bots.Update(80, 130, 2699) && bots.Update(80, 130, 2700));
        // The count asked is raised: over half of it, nothing stops.
        assert(bots.Update(80, 160, 2800) && !bots.Update(80, 161, 2900));
    }
    {
        // 95 % at once, and no bot at all is never "in", whatever is asked.
        BotsIn bots;
        assert(!bots.Update(0, 0, 10) && !bots.Update(0, 100, 5000) && bots.Update(95, 100, 5001));
    }
    {
        using Says = Quiet::Says;
        Quiet quiet;
        std::uint32_t seconds = 0;
        assert(quiet.Update(true, 0, 1000, seconds) == Says::Nothing && quiet.Update(true, 0, 1599, seconds) == Says::Nothing);
        assert(quiet.Update(true, 0, 1600, seconds) == Says::Stopped && seconds == 600);
        assert(quiet.Update(true, 0, 9000, seconds) == Says::Nothing);
        assert(quiet.Update(true, 1, 9100, seconds) == Says::Back && seconds == 8100);
        assert(quiet.Update(true, 2, 9200, seconds) == Says::Nothing && quiet.Update(true, 0, 9799, seconds) == Says::Nothing);
        assert(quiet.Update(true, 0, 9800, seconds) == Says::Stopped);
        // None wanted any more: nothing to say, and the ten minutes start again.
        assert(quiet.Update(false, 0, 9900, seconds) == Says::Nothing && quiet.Update(true, 0, 10499, seconds) == Says::Nothing);
        assert(quiet.Update(true, 0, 10500, seconds) == Says::Stopped);
        // A pause of the battles for an hour (none wanted at each look) is not a time without a match.
        assert(quiet.Update(true, 1, 10600, seconds) == Says::Back);
        for (std::int64_t at = 10640; at <= 14240; at += 40)
            assert(quiet.Update(false, 0, at, seconds) == Says::Nothing);
        assert(quiet.Update(true, 0, 14280, seconds) == Says::Nothing && quiet.Update(true, 0, 14839, seconds) == Says::Nothing);
        assert(quiet.Update(true, 0, 14840, seconds) == Says::Stopped && seconds == 600);
    }
    return 0;
}
