// A bot in lava: go on or leave, and by which bank (src/Ai/Coa/Combat/Lava/CoaLavaRule.h).
#include "Ai/Coa/Combat/Lava/CoaLavaRule.h"

#include <cassert>

using namespace CoaLavaRule;

int main()
{
    // Standing still: leaves. Following a player across: goes on, wherever its present step ends, but not in a fight.
    assert(!GoesOn({false, false, 0.0f, false, true}));
    assert(GoesOn({true, false, 5.0f, false, true}));
    assert(!GoesOn({true, false, 5.0f, true, true}));
    // The player is on the bridge above: its steps end in the lava for good, so it leaves after a while.
    assert(!GoesOn({true, false, 5.0f, false, true, FOLLOWING_MS}));
    assert(GoesOn({true, true, 5.0f, false, true, FOLLOWING_MS}));
    // On a route of its own: goes on when the move ends dry; in a fight for a few yards only.
    assert(GoesOn({true, true, 40.0f, false, false}) && !GoesOn({true, false, 40.0f, false, false}));
    assert(!GoesOn({true, true, 40.0f, true, false}) && GoesOn({true, true, 6.0f, true, false}));

    // A river of lava from x = 0 to x = 30, 8 yards deep, its banks at 1 and its level at 0; a cliff 20 yards down at y < -10.
    auto const river = [](float x, float y, float from)
    {
        Ground g;
        g.found = true;
        g.burns = x > 0.0f && x < 30.0f && y > -10.0f;
        g.floor = g.burns ? -8.0f : y <= -10.0f ? -20.0f : 1.0f;
        g.level = 0.0f;
        g.found = g.floor <= from;
        return g;
    };
    Spot const bot{4.0f, 0.0f, 0.0f};
    float const pi = 3.14159265f;
    std::optional<Spot> const nearBank = Bank(bot, pi, CLIMBS[0], river);
    std::optional<Spot> const farBank = Bank(bot, 0.0f, CLIMBS[0], river);
    assert(nearBank && nearBank->x <= 0.0f && nearBank->z == 1.0f);
    assert(farBank && farBank->x >= 30.0f && farBank->z == 1.0f);
    assert(!Bank(bot, -pi / 2.0f, CLIMBS[0], river));  // the cliff is no way out
    assert(!Bank(bot, pi / 2.0f, CLIMBS[0], river));   // lava as far as looked at

    // A basin with sides 6 yards high: no bank at the first climb, one at the next.
    auto const basin = [](float x, float, float from)
    {
        Ground g;
        g.burns = x > 0.0f && x < 30.0f;
        g.floor = g.burns ? -8.0f : 6.0f;
        g.found = g.floor <= from;
        return g;
    };
    assert(!Bank(bot, pi, CLIMBS[0], basin) && Bank(bot, pi, CLIMBS[1], basin)->z == 6.0f);

    // Still where it left from a moment ago: that bank and its neighbours are refused, the others are not.
    assert(Stuck(bot, {5.0f, 0.0f, 0.0f}, STUCK_MS) && !Stuck(bot, {5.0f, 0.0f, 0.0f}, STUCK_MS - 1));
    assert(!Stuck(bot, {8.0f, 0.0f, 0.0f}, STUCK_MS));
    assert(Refused(*nearBank, {*nearBank}) && !Refused(*farBank, {*nearBank}) && !Refused(*nearBank, {}));

    // In a fight the near bank; behind a leader who is across, the far one, from the first step in.
    std::vector<Spot> const banks{*nearBank, *farBank};
    Spot const leader{45.0f, 0.0f, 1.0f};
    assert(Choose(bot, banks, true, leader)->x == nearBank->x);
    assert(Choose(bot, banks, false, leader)->x == farBank->x);
    assert(Choose(bot, banks, false, std::nullopt)->x == nearBank->x);
    assert(Choose(bot, banks, false, Spot{-10.0f, 0.0f, 1.0f})->x == nearBank->x);
    assert(!Choose(bot, {}, false, leader));
    return 0;
}
