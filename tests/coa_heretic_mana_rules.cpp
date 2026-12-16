// CoA 3.5.2: a Heretic keeps its mana from damage in a dungeon (CoaHereticManaRules.h).
#include "CoaHereticManaRules.h"

#include <cassert>

using namespace CoaHereticMana;

int main()
{
    assert(KeepsManaFromDamage(40, true, false, true, 49.0f, 50, false));
    assert(!KeepsManaFromDamage(40, true, false, true, 50.0f, 50, false));
    assert(!KeepsManaFromDamage(40, true, false, true, 10.0f, 50, true));   // its damage heals the bound ally
    assert(!KeepsManaFromDamage(43, true, false, true, 10.0f, 50, false));  // Moon Priest: as before
    assert(!KeepsManaFromDamage(40, false, false, true, 10.0f, 50, false));
    assert(!KeepsManaFromDamage(40, true, true, true, 10.0f, 50, false));   // raids keep their own floor
    assert(!KeepsManaFromDamage(40, true, false, false, 10.0f, 50, false));
    assert(!KeepsManaFromDamage(40, true, false, true, 10.0f, 0, false));   // 0 turns it off
    return 0;
}
