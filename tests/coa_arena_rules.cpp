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
    for (std::uint32_t size : {2u, 3u})
    {
        std::uint32_t const teams = size == 2 ? 12 : 16;
        std::vector<std::uint32_t> members;
        int minutes = 0;
        for (; MissingSeats(members, teams, size); ++minutes)
            for (std::uint32_t left = std::min<std::uint32_t>(MissingSeats(members, teams, size), 10); left; --left)
            {
                auto const open = std::find_if(members.begin(), members.end(), [&](std::uint32_t count) { return count < size; });
                if (open != members.end())
                    ++*open;
                else
                    members.push_back(1);
            }
        assert(members.size() == teams && minutes <= 5);
    }
    // More teams than asked, or full ones: nobody is added.
    assert(MissingSeats(std::vector<std::uint32_t>(20, 2), 12, 2) == 0);

    assert(Waiting(2, 0, false) == 3 && Waiting(2, 1, true) == 2);
    assert(Waiting(2, 2, false) == 0 && Waiting(0, 0, false) == 0);
    assert(Waiting(2, 2, true) == 2 && Waiting(0, 0, true) == 2);
    assert(Waiting(2, 3, true) == 2 && Waiting(2, 4, true) == 0 && Waiting(0, 2, true) == 0);

    // 12 teams of two and 16 of three from 180 bots of the bracket. With 65, just those of the five matches; with 20,
    // two of each; with fewer, none.
    auto const teams = [](std::uint32_t bots)
    {
        Matches const kept = Share({DEFAULT_2V2, DEFAULT_3V3}, bots, 40);
        return std::pair(Teams(TEAMS_2V2, TEAMS_2V2, kept.two, TEAMS_SEATS, bots, 40),
                         Teams(TEAMS_3V3, TEAMS_3V3, kept.three, TEAMS_SEATS, bots, 40));
    };
    assert(TEAMS_SEATS == 72 && teams(180) == std::pair(12u, 16u) && teams(1000) == std::pair(12u, 16u));
    assert(teams(65) == std::pair(4u, 6u) && teams(20) == std::pair(2u, 2u) && teams(19) == std::pair(0u, 0u));
    for (std::uint32_t bots = 0; bots < 400; ++bots)
        assert(teams(bots).first >= 2 * Share(ours, bots, 40).two && teams(bots).second >= 2 * Share(ours, bots, 40).three);
    assert(Teams(20, TEAMS_2V2, 2, TEAMS_SEATS, 10, 40) == 20 && Teams(TEAMS_2V2, TEAMS_2V2, 2, TEAMS_SEATS, 10, 0) == 12);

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
            auto const [two, three] = teams(alliance + horde);
            Sides const sides = Place(two, three, {alliance, horde});
            assert(2 * (sides.two[0] * 2 + sides.three[0] * 3) <= alliance && 2 * (sides.two[1] * 2 + sides.three[1] * 3) <= horde);
            assert(sides.two[0] + sides.two[1] != 1 && sides.three[0] + sides.three[1] != 1);
            assert(sides.two[0] + sides.two[1] <= two && sides.three[0] + sides.three[1] <= three);
        }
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

    // Two 2v2 running and full, none waiting: free for a battleground. One ended: not any more.
    assert(!PlacesOpen(8, 2, 0, 2) && PlacesOpen(4, 2, 2, 1) && !PlacesOpen(12, 2, 2, 1) && !PlacesOpen(0, 5, 0, 0));

    assert(BotsAreIn(950, 1000, 0) && !BotsAreIn(916, 1000, 299) && BotsAreIn(916, 1000, 300));
    assert(BotsAreIn(1394, 1500, 300) && !BotsAreIn(499, 1000, 9999));
    return 0;
}
