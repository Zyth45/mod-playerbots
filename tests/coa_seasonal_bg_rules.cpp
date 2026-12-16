#include "CoaSeasonalBgRules.h"

#include <cassert>
#include <cstdio>

using namespace CoaSeasonalBgRules;

int main()
{
    // Type ids: 2 Warsong Gulch, 3 Arathi Basin, 32 random, 34 and 35 their winter versions, 836 Akhen City Ruins.
    int const random = 32;
    auto const base = [](int type) { return type == 34 ? 3 : type == 35 ? 2 : type; };
    auto const played = [&](int queued, int drawn) { return PlayedType(queued, drawn, random, base); };

    assert(played(2, 2) == 2 && played(3, 3) == 3 && played(1, 1) == 1 && played(7, 7) == 7);
    assert(played(random, 2) == 2 && played(random, 30) == 30);
    assert(played(random, 35) == 2 && played(random, 34) == 3);  // drawn by the random queue during the event
    assert(played(2, 35) == 2 && played(3, 34) == 3);            // the original's own queue during the event
    assert(played(35, 35) == 2 && played(34, 34) == 3);          // the winter version's own queue
    assert(played(random, 836) == 836 && played(836, 836) == 836);  // a map of its own: no tactics to borrow

    // The ground of a map at `surface`: nothing is found from under it.
    float const none = -200000.0f;
    auto const valid = [&](float ground) { return ground > none; };
    auto const lift = [&](float z, float surface)
    { return LiftToGround(z, [&](float from) { return from + 2.0f >= surface ? surface : none; }, valid); };
    assert(lift(-56.0f, -56.4f) == -56.4f);     // same ground as the original
    assert(lift(-110.7f, -103.8f) == -103.8f);  // the snow of the gold mine
    assert(lift(-55.2f, -36.1f) == -36.1f);     // the farm's hill, 19 yards
    assert(lift(0.0f, 200.0f) == 0.0f);         // no ground near: the recorded height

    // A roof above the point does not hide the floor under it.
    assert(LiftToGround(10.0f, [](float from) { return from > 18.0f ? 18.0f : 9.5f; }, valid) == 9.5f);

    std::puts("coa_seasonal_bg_rules: PASS");
}
