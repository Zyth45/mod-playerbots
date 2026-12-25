// The defensives kept for the hardest hits of Jin'do's curse (src/Ai/Raid/ZG/JindoCurseRule.h).
#include "Ai/Raid/ZG/JindoCurseRule.h"

using namespace ZulGurubHelpers;

int main()
{
    // Against Shadow (32) only: Witchblood Tonic (802278, -60% to every magic school, 126), an absorb of all schools.
    static_assert(ShadowGuard(AURA_DAMAGE_TAKEN_PCT, -60, 126) == 60 && ShadowGuard(AURA_ABSORB, 0, 127) == 25);
    static_assert(ShadowGuard(AURA_IMMUNITY, 0, 127) == 100 && ShadowGuard(AURA_DAMAGE_TAKEN_PCT, -100, 127) == 99);
    static_assert(ShadowGuard(AURA_HEALTH_PCT, 30, 0) == 15 && ShadowGuard(AURA_HEALTH, 1000, 0) == 10);
    // Physical only (1), a damage increase, a parry (47), a dodge (49), a block (51): nothing.
    static_assert(!ShadowGuard(AURA_DAMAGE_TAKEN_PCT, -60, 1) && !ShadowGuard(AURA_ABSORB, 0, 1));
    static_assert(!ShadowGuard(AURA_IMMUNITY, 0, 1) && !ShadowGuard(AURA_DAMAGE_TAKEN_PCT, 20, 127));
    static_assert(!ShadowGuard(47, 50, 127) && !ShadowGuard(49, 50, 127) && !ShadowGuard(51, 50, 127));

    // Nothing early, nothing without one ready, nothing on top of another.
    static_assert(PicksCurseGuard(0, 3, false) == CurseGuard::None);
    static_assert(PicksCurseGuard(40999, 3, false) == CurseGuard::None);
    static_assert(PicksCurseGuard(55000, 0, false) == CurseGuard::None);
    static_assert(PicksCurseGuard(45000, 2, true) == CurseGuard::None);
    static_assert(PicksCurseGuard(55000, 2, true) == CurseGuard::None);
    // Two ready: the weakest first, the strongest for the hits of 55 and 60 s. A single one waits for those.
    static_assert(PicksCurseGuard(41000, 2, false) == CurseGuard::Weakest);
    static_assert(PicksCurseGuard(41000, 1, false) == CurseGuard::None);
    static_assert(PicksCurseGuard(50999, 1, false) == CurseGuard::None);
    static_assert(PicksCurseGuard(51000, 1, false) == CurseGuard::Strongest);
    static_assert(PicksCurseGuard(51000, 3, false) == CurseGuard::Strongest);
    return 0;
}
