// CoA 3.5.2: a summon line does not cast again on an old "nothing stands" (CoaSummonMemoryRules.h).
#include "CoaSummonMemoryRules.h"

#include <cassert>

using namespace CoaSummonMemory;

int main()
{
    Answer a;
    assert(!Usable(a));  // never looked

    a.known = true;
    a.ageMs = 2999;
    assert(Usable(a));  // nothing stands, nothing tried: kept, as before
    a.ageMs = 3000;
    assert(!Usable(a));

    // Looked, then cast: the answer is older than the turret.
    a.ageMs = 1400;
    a.tried = true;
    a.sinceTryMs = 1300;
    assert(!Usable(a));
    // Looked again while the spell was still flying.
    a.ageMs = 100;
    a.sinceTryMs = 900;
    assert(!Usable(a));
    a.sinceTryMs = ARRIVAL_MS;
    assert(Usable(a));  // it did not come: back to one look every 3 seconds

    // The core swapped the spell for the one that takes the turret down: never on memory.
    a.tried = false;
    a.undoes = true;
    assert(!Usable(a));

    // It stands: kept, whatever was tried.
    a.standing = true;
    a.tried = true;
    a.sinceTryMs = 0;
    assert(Usable(a));
    a.ageMs = KEPT_MS;
    assert(!Usable(a));
    return 0;
}
