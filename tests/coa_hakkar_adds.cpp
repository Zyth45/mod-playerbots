// What the damage dealers take by themselves at Hakkar without a skull (src/Ai/Raid/ZG/HakkarAddRule.h).
#include "Ai/Raid/ZG/HakkarAddRule.h"

using namespace ZulGurubHelpers;

int main()
{
    // The Heart, which never fights back; a Son in combat, not those of the trash packs; not Hakkar, not a bat.
    static_assert(HakkarAddRank(92005, false, false) == 2 && HakkarAddRank(9780022, true, false) == 2);
    static_assert(HakkarAddRank(11357, true, false) == 1 && HakkarAddRank(11357, false, false) == 0);
    static_assert(HakkarAddRank(14834, true, false) == 0 && HakkarAddRank(11368, true, false) == 0);
    // A Son still too far from the tank waits; the Heart does not.
    static_assert(HakkarAddRank(11357, true, true) == 0 && HakkarAddRank(92005, false, true) == 2);

    // The Heart before the Son under attack, then the one under attack, then the nearest.
    static_assert(PicksHakkarAddOver({1, false, 40.0f}, {}) && !PicksHakkarAddOver({}, {}));
    static_assert(PicksHakkarAddOver({2, false, 40.0f}, {1, true, 2.0f}));
    static_assert(!PicksHakkarAddOver({1, true, 2.0f}, {2, false, 40.0f}));
    static_assert(PicksHakkarAddOver({1, true, 30.0f}, {1, false, 5.0f}));
    static_assert(!PicksHakkarAddOver({1, false, 5.0f}, {1, true, 30.0f}));
    static_assert(PicksHakkarAddOver({1, false, 5.0f}, {1, false, 30.0f}));
    static_assert(!PicksHakkarAddOver({1, false, 30.0f}, {1, false, 30.0f}));
    return 0;
}
