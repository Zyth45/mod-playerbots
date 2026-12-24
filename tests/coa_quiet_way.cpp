// A healer's way and a looter's past an idle pack (src/Ai/Coa/Combat/PullGuard/CoaQuietWayRule.h).
#include "Ai/Coa/Combat/PullGuard/CoaQuietWayRule.h"

#include <cassert>

using namespace CoaQuietWayRule;

int main()
{
    Healer const healer{true, true, false};
    assert(HealerLooks(healer, {true, 80.0f}) && HealerLooks(healer, {true, 50.0f}));
    // An ally in danger comes first.
    assert(!HealerLooks(healer, {true, 49.9f}));
    // Not a damage dealer, not out of a fight, not behind a player who tanks, not to a stranger.
    assert(!HealerLooks({false, true, false}, {true, 80.0f}));
    assert(!HealerLooks({true, false, false}, {true, 80.0f}));
    assert(!HealerLooks({true, true, true}, {true, 80.0f}));
    assert(!HealerLooks(healer, {false, 80.0f}));
    return 0;
}
