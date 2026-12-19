#include "CoaRevealRules.h"

#include <cassert>

int main()
{
    using namespace CoaReveal;

    // Vigil of the Moon (802797): stealth and invisibility revealed on the spot, plus a trigger. A reveal only.
    Effect const vigil[3] = {{27, 41, 5}, {27, 41, 6}, {64, 0, 0}};
    assert(RevealsOnly(vigil, 3));

    // A ground aura that slows or hurts the enemies is still an attack.
    Effect const slowGround[2] = {{27, 41, 5}, {27, 33, 0}};  // + SPELL_AURA_MOD_DECREASE_SPEED
    assert(!RevealsOnly(slowGround, 2));
    Effect const damage[2] = {{27, 41, 5}, {2, 0, 0}};  // + SPELL_EFFECT_SCHOOL_DAMAGE
    assert(!RevealsOnly(damage, 2));

    // A dispel immunity of another kind (magic) is no reveal; a dummy alone reveals nothing.
    Effect const magicImmunity[1] = {{6, 41, 1}};
    assert(!RevealsOnly(magicImmunity, 1));
    Effect const dummyOnly[2] = {{27, 4, 5}, {0, 0, 0}};
    assert(!RevealsOnly(dummyOnly, 2));
    return 0;
}
