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

    // A lone Son is kept until the siphon, dies then, and the next one waits while its pool is there.
    static_assert(SonsTurnFor(1, false, false, false) == SonsTurn::Kept);
    static_assert(SonsTurnFor(1, false, true, false) == SonsTurn::First);
    static_assert(SonsTurnFor(1, false, true, true) == SonsTurn::Kept);
    // Two Sons, or a Son on someone it could kill: as they come. During the siphon the Son still comes first.
    static_assert(SonsTurnFor(2, false, false, false) == SonsTurn::AfterHeart);
    static_assert(SonsTurnFor(2, false, true, false) == SonsTurn::AfterHeart);
    static_assert(SonsTurnFor(1, true, false, false) == SonsTurn::AfterHeart);
    static_assert(SonsTurnFor(1, true, true, false) == SonsTurn::First);
    static_assert(SonsTurnFor(0, false, true, false) == SonsTurn::AfterHeart);
    // The ranks that follow: before the Heart, after it, not at all; the leash still holds.
    static_assert(HakkarAddRank(11357, true, false, SonsTurn::First) > HakkarAddRank(92005, false, false));
    static_assert(HakkarAddRank(11357, true, false, SonsTurn::AfterHeart) == 1);
    static_assert(HakkarAddRank(11357, true, false, SonsTurn::Kept) == 0);
    static_assert(HakkarAddRank(11357, true, true, SonsTurn::First) == 0);
    static_assert(HakkarAddRank(92005, false, false, SonsTurn::Kept) == 2);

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
