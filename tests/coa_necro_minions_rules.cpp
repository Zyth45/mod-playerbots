// CoA 3.5.2: a Necromancer bot fills its Life Force between fights (CoaNecroMinionsRules.h).
#include "CoaNecroMinionsRules.h"

#include <cassert>

using namespace CoaNecroMinions;

int main()
{
    State s;
    s.alive = true;
    s.maximum = 2;
    s.free = 2;
    s.manaPct = 50.0f;
    assert(Wants(s));  // no minion: from half its mana
    s.manaPct = 49.0f;
    assert(!Wants(s));
    s.free = 1;
    s.manaPct = 89.0f;
    assert(!Wants(s));  // one stands: the next on spare mana only
    s.manaPct = 90.0f;
    assert(Wants(s));
    s.free = 0;
    assert(!Wants(s));  // full
    s.free = 1;
    s.inCombat = true;
    assert(!Wants(s));
    s.inCombat = false;
    s.busy = true;
    assert(!Wants(s));
    s.busy = false;
    s.idleInTown = true;
    assert(!Wants(s));
    s.idleInTown = false;
    s.alive = false;
    assert(!Wants(s));
    s.alive = true;
    s.maximum = 0;  // a core without the Life Force auras
    assert(!Wants(s));
    return 0;
}
