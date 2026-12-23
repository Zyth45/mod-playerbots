// Unit check for CoaArenaRules.h (the rated arenas of the bots).
#include "Bot/CoaArenaRules.h"

#include <algorithm>
#include <cassert>
#include <vector>

using namespace CoaArenaRules;

int main()
{
    Matches const ours{DEFAULT_2V2, DEFAULT_3V3};
    assert(ours.Places() == 26);
    // 65 level 60 bots hold them all at 40 %; fewer hold a part, one of each first; none without bots.
    assert(Share(ours, 65, 40) == ours && !(Share(ours, 64, 40) == ours));
    assert(Share(ours, 25, 40) == (Matches{1, 1}) && Share(ours, 10, 40) == (Matches{1, 0}));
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

    // 12 teams of two and 16 of three: 72 seats, kept free from 180 bots of the bracket.
    assert(TeamsKeepFree(72, 180, 40) && !TeamsKeepFree(72, 179, 40) && !TeamsKeepFree(0, 500, 40));
    assert(TeamsKeepFree(72, 180, 0));

    assert(BotsAreIn(950, 1000, 0) && !BotsAreIn(916, 1000, 299) && BotsAreIn(916, 1000, 300));
    assert(BotsAreIn(1394, 1500, 300) && !BotsAreIn(499, 1000, 9999));
    return 0;
}
