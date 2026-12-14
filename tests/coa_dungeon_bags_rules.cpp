// CoA 3.5.1: a random bot entering a dungeon sells its grey items from afar (CoaDungeonBagsRules.h).
#include "CoaDungeonBagsRules.h"

#include <cassert>

using namespace CoaDungeonBags;

int main()
{
    // A plain grey item is sold.
    assert(SellsFromAfar(0, false, false, false, false));
    // Better than grey: kept.
    assert(!SellsFromAfar(1, false, false, false, false));
    assert(!SellsFromAfar(2, false, false, false, false));
    // Grey but for a quest, starting one, bound to one, or a bag holding something: kept.
    assert(!SellsFromAfar(0, true, false, false, false));
    assert(!SellsFromAfar(0, false, true, false, false));
    assert(!SellsFromAfar(0, false, false, true, false));
    assert(!SellsFromAfar(0, false, false, false, true));
    // A random bot going into a dungeon, the option on: yes. Off, an alt, or the open world: no.
    assert(Applies(true, true, true));
    assert(!Applies(false, true, true));
    assert(!Applies(true, false, true));
    assert(!Applies(true, true, false));
    return 0;
}
