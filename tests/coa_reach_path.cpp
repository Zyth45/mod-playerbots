// The way to an engaged enemy past an idle pack (src/Ai/Coa/Combat/PullGuard/CoaReachPathRule.h).
#include "Ai/Coa/Combat/PullGuard/CoaReachPathRule.h"

#include <cassert>

using namespace CoaReachPathRule;

static bool Crosses(Pack const& pack, std::vector<Point> const& way)
{
    for (Point const& p : Samples(way))
        if (Reaches(pack, way.front(), p))
            return true;
    return false;
}

int main()
{
    std::vector<Point> const way = {{0, 0, 0}, {30, 0, 0}};
    std::vector<Point> const samples = Samples(way);
    assert(samples.size() == 20 && samples.front().x == 1.5f && samples.back().x == 30.0f);
    assert(Samples({}).empty() && Samples(std::vector<Point>(1)).empty());
    assert(Samples({{0, 0, 0}, {500, 0, 0}}).size() == MAX_SAMPLES);
    assert(Samples({{0, 0, 0}, {1, 0, 0}, {1, 1, 0}}).size() == 2);  // corners kept

    // A pack beside the way, the end out of its reach: the case the body pull guard does not see.
    assert(Crosses({{15, 8, 0}, 10, 3}, way));
    assert(!Crosses({{15, 12, 0}, 10, 3}, way));
    // On another floor, unless it flies.
    assert(!Crosses({{15, 0, 8}, 10, 3}, way));
    assert(Crosses({{15, 0, 8}, 10, 0}, way));
    // The bot already stands within its reach and walks away: free. Closer: not.
    assert(!Crosses({{-5, 0, 0}, 10, 3}, way));
    assert(Crosses({{6, 0, 0}, 10, 3}, way));
    // A corner that goes round the pack.
    assert(!Crosses({{15, 8, 0}, 10, 3}, {{0, 0, 0}, {0, -10, 0}, {30, -10, 0}, {30, 0, 0}}));

    // Who the way keeps clear of: an idle, aggressive, hostile mob that is not the target.
    assert(Watched(Mob{}));
    Mob mob;
    mob.target = true;
    assert(!Watched(mob));
    mob = {};
    mob.alive = false;
    assert(!Watched(mob));
    mob = {};
    mob.inCombat = true;
    assert(!Watched(mob));
    mob = {};
    mob.aggressive = false;
    assert(!Watched(mob));
    mob = {};
    mob.peaceful = true;
    assert(!Watched(mob));
    mob = {};
    mob.hostile = false;
    assert(!Watched(mob));

    // The wait is bounded and starts again after a quiet while.
    Wait wait;
    assert(KeepsWaiting(wait, 1000) && KeepsWaiting(wait, 5900) && !KeepsWaiting(wait, 6000));
    assert(!KeepsWaiting(wait, 15000));  // it has set out: not stopped again on its way
    assert(KeepsWaiting(wait, 25100));
    // Refused every second, for one target then the other: the wait knows no target, so the bot goes after 5 seconds.
    Wait switching;
    for (uint32_t now = 1000; now < 60000; now += 1000)
        assert(KeepsWaiting(switching, now) == (now < 6000));
    // Across the timer's wrap.
    Wait wrap;
    assert(KeepsWaiting(wrap, 0xFFFFFF00u) && KeepsWaiting(wrap, 0x100u) && !KeepsWaiting(wrap, 0x2000u));
    return 0;
}
