// Where an area spell of range "Self Only" lands, and when it is worth casting (src/Ai/Coa/CoaSelfAreaRules.h).
#include "Ai/Coa/CoaSelfAreaRules.h"

#undef NDEBUG
#include <cassert>

using namespace CoaSelfAreaRules;

int main()
{
    // Seismic Wave: range "Self Only", an area around a spot, no unit asked for, no spot picked by the player.
    assert(LandsOnCaster(true, true, true, false, false));
    // A summon of that range (Spectral Scythe) strikes no area: as before, not held for ever as out of reach.
    assert(!LandsOnCaster(true, false, true, false, false));
    // A ranged area spell, one with no spot, one aimed at a unit, one the player lays on the ground: as before.
    assert(!LandsOnCaster(false, true, true, false, false));
    assert(!LandsOnCaster(true, true, false, false, false));
    assert(!LandsOnCaster(true, true, true, true, false));
    assert(!LandsOnCaster(true, true, true, false, true));

    // Its 10 yards of damage: Garr, 111 yards away, is out of reach; the size of a target close by counts.
    assert(!Reaches(110.8f, 3.0f, 10.0f));
    assert(Reaches(12.5f, 3.0f, 10.0f));
    assert(!Reaches(13.5f, 3.0f, 10.0f));
    // An ally is a player: no size added.
    assert(Reaches(25.0f, 0.0f, 25.0f));
    assert(!Reaches(25.1f, 0.0f, 25.0f));
    // A spell without that side (no damage, no heal) reaches nobody, not even at no distance.
    assert(!Reaches(0.0f, 3.0f, 0.0f));

    // The target in reach is enough. Out of reach, three hurt allies are, two are not.
    assert(WorthCasting(true, 0));
    assert(WorthCasting(false, MIN_HURT_ALLIES));
    assert(!WorthCasting(false, MIN_HURT_ALLIES - 1));
    assert(!WorthCasting(false, 0));
    return 0;
}
