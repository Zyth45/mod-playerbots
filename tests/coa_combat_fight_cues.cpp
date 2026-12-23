// Fight cues (src/Ai/Coa/Combat/FightCues/CoaFightCuesRule.h).
#include "Ai/Coa/Combat/FightCues/CoaFightCuesRule.h"

#include <cassert>

using namespace CoaFightCuesRule;

int main()
{
    // Rattlegore's rage is his; an Anubisath's explosion is anybody's.
    assert(FindKeepAway(40417, 11622) && !FindKeepAway(40417, 1));
    assert(FindKeepAway(25698, 15277) && !FindKeepAway(133, 11622));

    assert(Clearance({}, 0.0f, 0.0f) == 1000.0f);
    assert(Clearance({{3.0f, 4.0f}, {10.0f, 0.0f}}, 0.0f, 0.0f) == 5.0f);

    // One ally on the spot: the first way out is a 12 yd walk that clears it.
    std::vector<Spot> spots = SpreadSpots({{0.0f, 0.0f}}, 0.0f, 0.0f, 12.0f);
    assert(!spots.empty());
    assert(Clearance({{0.0f, 0.0f}}, spots.front().x, spots.front().y) >= 11.99f);

    // A group on one side: the bearer walks the short way, away from it, and never into it.
    std::vector<Spot> const group = {{5.0f, 0.0f}, {6.0f, 2.0f}, {6.0f, -2.0f}};
    spots = SpreadSpots(group, 0.0f, 0.0f, 12.0f);
    assert(!spots.empty() && spots.front().x < -6.0f);
    assert(Clearance(group, spots.front().x, spots.front().y) >= 12.0f);

    // Surrounded with no clear spot in reach: it still gains room, the most first.
    std::vector<Spot> ring;
    for (int i = 0; i < 60; ++i)
        for (int j = 0; j < 60; ++j)
            if (i != 30 || j != 30)
                ring.push_back({(i - 30) * 1.0f, (j - 30) * 1.0f});
    spots = SpreadSpots(ring, 0.0f, 0.0f, 5.0f);
    for (Spot const& s : spots)
        assert(Clearance(ring, s.x, s.y) > Clearance(ring, 0.0f, 0.0f));
    return 0;
}
