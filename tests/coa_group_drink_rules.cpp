// CoA 3.4.9: a healer drinks with its group in a dungeon (CoaGroupDrinkRules.h).
#include "CoaGroupDrinkRules.h"

#include <cassert>

using namespace CoaGroupDrink;

int main()
{
    // A healer in a dungeon, out of a fight, below 90 % mana, a member drinking: it drinks too.
    assert(Wants(true, true, true, false, false, 60, true));
    // Not when off, outside a dungeon, not a healer, in a fight, already drinking, nearly full, or nobody drinks.
    assert(!Wants(false, true, true, false, false, 60, true));
    assert(!Wants(true, false, true, false, false, 60, true));
    assert(!Wants(true, true, false, false, false, 60, true));
    assert(!Wants(true, true, true, true, false, 60, true));
    assert(!Wants(true, true, true, false, true, 60, true));
    assert(!Wants(true, true, true, false, false, 90, true));
    assert(!Wants(true, true, true, false, false, 60, false));
    return 0;
}
