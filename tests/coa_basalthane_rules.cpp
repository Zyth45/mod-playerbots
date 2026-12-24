#include "CoaBasalthaneRules.h"

#include <cassert>

using namespace CoaBasalthaneRules;

int main()
{
    // Molten Bloods: the nearest to him first. The ranged always, the melee when it is close or there are two.
    assert(OozeToKill({ 40.0f, 18.0f, 30.0f }) == 1);
    assert(OozeToKill({}) == -1);
    assert(KillsOoze(false, false, true, 1, 45.0f));
    assert(!KillsOoze(false, false, false, 1, 45.0f));
    assert(KillsOoze(false, false, false, 1, 20.0f));
    assert(KillsOoze(false, false, false, 2, 45.0f));
    assert(!KillsOoze(true, false, false, 3, 5.0f));
    assert(!KillsOoze(false, true, true, 3, 5.0f));
    assert(!KillsOoze(false, false, true, 0, 0.0f));

    // Pillars: kept until Flash Burn hurts, the Searing one first, the Volatile one last and later.
    std::vector<Pillar> const all = { PILLAR_VOLATILE, PILLAR_CRUMBLING, PILLAR_SEARING };
    assert(PillarToBreak(3, all) == -1);
    assert(PillarToBreak(4, all) == 2);
    assert(PillarToBreak(4, { PILLAR_VOLATILE, PILLAR_CRUMBLING }) == 1);
    assert(PillarToBreak(5, { PILLAR_VOLATILE }) == -1);
    assert(PillarToBreak(6, { PILLAR_VOLATILE }) == 0);
    assert(PillarToBreak(20, {}) == -1);

    // Tanks: a clean one takes over at two stacks.
    assert(!TakesOver(1, 0));
    assert(TakesOver(2, 0));
    assert(!TakesOver(3, 1));
    // The one relieved leaves him there until its stacks are gone, unless nobody holds him any more.
    assert(!MayTaunt(true, 2));
    assert(MayTaunt(true, 0));
    assert(MayTaunt(false, 2));
    return 0;
}
