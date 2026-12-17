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

    // The loop of a level 35 Death: an Abomination (3) and Rogues (1) that dismissed each other.
    assert(!RaiseFits(LifeForceCost(500335), 3, 1));
    assert(RaiseFits(LifeForceCost(500335), 3, 3));
    assert(!RaiseFits(LifeForceCost(500335), 2, 2));  // can never stand: only its mana would go
    assert(!RaiseFits(LifeForceCost(500969), 3, 0));
    assert(RaiseFits(LifeForceCost(500969), 3, 1));
    assert(RaiseFits(LifeForceCost(12345), 2, 0));  // not a raise
    assert(RaiseFits(LifeForceCost(500335), 0, 0)); // a core without the Life Force auras

    State p;
    p.maximum = p.free = 3;
    p.manaPct = 80.0f;
    assert(PickRaise(WARRIORS, p, true, true, true) == GREATER_WARRIOR);
    assert(PickRaise(ABOMINATION_FIRST, p, true, true, true) == ABOMINATION);
    assert(PickRaise(ABOMINATION_FIRST, p, false, true, true) == GREATER_WARRIOR);
    p.manaPct = 60.0f;
    assert(PickRaise(ABOMINATION_FIRST, p, true, true, true) == 0);
    p.free = 1;
    assert(PickRaise(ABOMINATION_FIRST, p, true, false, true) == LESSER_WARRIOR);
    p.maximum = p.free = 2;
    assert(PickRaise(ABOMINATION_FIRST, p, true, true, true) == GREATER_WARRIOR);

    // Alone in the open world: every one of the conditions is needed, and no player is looked for without a reason.
    int group = 0, near = 0;
    auto inGroup = [&](bool yes) { return [&group, yes] { ++group; return yes; }; };
    auto isNear = [&](bool yes) { return [&near, yes] { ++near; return yes; }; };
    assert(HoldsBackAlone(true, true, true, inGroup(false), isNear(false)));
    assert(group == 1 && near == 1);
    assert(!HoldsBackAlone(false, true, true, inGroup(false), isNear(false)));  // key off: 3.5.2 as it was
    assert(!HoldsBackAlone(true, false, true, inGroup(false), isNear(false)));  // a player's own bot
    assert(!HoldsBackAlone(true, true, false, inGroup(false), isNear(false)));  // dungeon, raid, battleground
    assert(group == 1 && near == 1);
    assert(!HoldsBackAlone(true, true, true, inGroup(true), isNear(false)));
    assert(group == 2 && near == 1);
    assert(!HoldsBackAlone(true, true, true, inGroup(false), isNear(true)));
    return 0;
}
