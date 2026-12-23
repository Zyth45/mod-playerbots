// Adds killed before the boss (src/Ai/Coa/CoaKillFirstRules.h).
#include "Ai/Coa/CoaKillFirstRules.h"

#include <cassert>
#include <iterator>

int main()
{
    assert(CoaKillFirst::HasRowsFor(509) && !CoaKillFirst::HasRowsFor(36));
    assert(CoaKillFirst::Find(509, 15555) && !CoaKillFirst::Find(531, 15555));  // the map counts
    assert(CoaKillFirst::Find(90, 9780710)->rangedOnly && !CoaKillFirst::Find(329, 11197)->rangedOnly);
    assert(CoaKillFirst::Find(309, 14915)->cast == 2118119);
    assert(CoaKillFirst::HasRangedOnlyFor(90) && !CoaKillFirst::HasRangedOnlyFor(329));
    assert(CoaKillFirst::Find(509, 15527) && !CoaKillFirst::Find(509, 15527)->rangedOnly);
    // One row for each creature and map.
    for (auto const& a : CoaKillFirst::ROWS)
        assert(CoaKillFirst::Find(a.map, a.entry) == &a);
    return 0;
}
