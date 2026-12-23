// Fight cues (src/Ai/Coa/Combat/FightCues/CoaFightCuesRule.h).
#include "Ai/Coa/Combat/FightCues/CoaFightCuesRule.h"

#include <cassert>
#include <cmath>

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

    // Back to a wall, an Anubisath about to explode in front (20 yd): the first tries are not all behind the wall.
    std::vector<Spot> const blast = {{8.0f, 0.0f}};
    spots = SpreadSpots(blast, 0.0f, 0.0f, 22.5f);
    bool clears = false;
    for (Spot const& s : spots)
        clears |= s.x > -2.0f && Clearance(blast, s.x, s.y) >= 22.5f;
    assert(clears);
    // In a corner (nothing beyond x < -2, y < -2, y > 13): no spot clears it, some still gain room.
    bool gains = false;
    for (Spot const& s : spots)
        gains |= s.x > -2.0f && s.y > -2.0f && s.y < 13.0f && Clearance(blast, s.x, s.y) > 9.0f;
    assert(gains);
    assert(spots.size() <= 48);  // each one may cost a path

    // The near side of the bearer first, all of them close enough.
    spots = StackSpots(10.0f, 0.0f, 0.0f, 0.0f, 3.5f);
    assert(spots.size() == 8 && std::fabs(spots.front().x - 6.5f) < 0.01f && std::fabs(spots.front().y) < 0.01f);
    for (Spot const& s : spots)
        assert(std::fabs(std::hypot(s.x - 10.0f, s.y) - 3.5f) < 0.01f);

    // A short mark: every bearer but the tank leaves, and the group leaves the tank. A lasting one: ranged bearers only.
    for (Spread const& row : SPREADS)
    {
        assert(!BearerLeaves(row, true, true) && BearerLeaves(row, false, true));
        assert(BearerLeaves(row, false, false) == !row.lasting);
        assert(GroupLeaves(row, true) == !row.lasting && !GroupLeaves(row, false));
    }
    // Kazzak's mark: nobody walks off with a full pool, everybody does when it runs dry, and a bearer without
    // mana explodes before it could.
    Spread const mark{2119203, 17.0f, false, 1250};
    assert(!Due(mark, true, 5000) && Due(mark, true, 1249) && !Due(mark, false, 0));
    assert(Due(SPREADS[0], true, 5000));
    bool lasting = false;
    for (Spread const& row : SPREADS)
        lasting |= row.aura == 22997 && row.lasting;  // the plague of the Ruins' guardians
    assert(lasting);
    return 0;
}
