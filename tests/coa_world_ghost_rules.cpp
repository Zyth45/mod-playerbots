#include "CoaWorldGhostRules.h"

#include <cassert>

using namespace CoaWorldGhost;

int main()
{
    // The usual case, for every bot: its healer is there and its corpse waits somewhere on the map.
    assert(RisesAtGraveyard(true, true, true, 0));
    assert(RisesAtGraveyard(true, true, false, 0));

    // No corpse any more (three days dead): a random bot rises, healer or not; a player's alt does not, the core raises
    // it at its next login.
    assert(RisesAtGraveyard(true, false, true, 0));
    assert(RisesAtGraveyard(false, false, true, 0));
    assert(!RisesAtGraveyard(true, false, false, 0));
    assert(!RisesAtGraveyard(false, false, false, 999999));

    // No healer near: a random bot waits a quarter of an hour, then rises; an alt never does.
    assert(!RisesAtGraveyard(false, true, true, NO_HEALER_SECONDS - 1));
    assert(RisesAtGraveyard(false, true, true, NO_HEALER_SECONDS));
    assert(!RisesAtGraveyard(false, true, false, 999999));
    return 0;
}
