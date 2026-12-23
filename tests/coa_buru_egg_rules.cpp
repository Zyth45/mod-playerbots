#include "CoaBuruEggRules.h"

#include <cassert>

using namespace CoaBuruEggRules;

int main()
{
    constexpr float FAR = 25.0f;
    // Cracked, or the last 20%: nobody bothers with the eggs.
    assert(Decide(false, true, Role::RANGED, true, 30.0f, FAR) == Order::NONE);
    assert(Decide(false, false, Role::RANGED, true, 5.0f, FAR) == Order::NONE);
    // The prey, healer or not, leads him to the egg and stops once he is there.
    assert(Decide(true, true, Role::MELEE, true, 30.0f, FAR) == Order::LEAD);
    assert(Decide(true, true, Role::HEALER, true, 30.0f, FAR) == Order::LEAD);
    assert(Decide(true, true, Role::MELEE, true, 7.0f, FAR) == Order::STAND);
    // The others wait for him: an egg burst far from him is wasted.
    assert(Decide(true, false, Role::RANGED, true, 30.0f, FAR) == Order::NONE);
    // The ranged burst it from out of its reach; everyone else gets out of it.
    assert(Decide(true, false, Role::RANGED, true, 7.0f, FAR) == Order::BURST);
    assert(Decide(true, false, Role::RANGED, true, 7.0f, 6.0f) == Order::BACK);
    assert(Decide(true, false, Role::MELEE, true, 7.0f, 3.0f) == Order::BACK);
    assert(Decide(true, false, Role::MELEE, true, 7.0f, EGG_STEP_BACK) == Order::WAIT);
    assert(Decide(true, false, Role::HEALER, true, 7.0f, 6.0f) == Order::BACK);
    assert(Decide(true, false, Role::HEALER, true, 7.0f, FAR) == Order::NONE);
    // No ranged left: the melee do it.
    assert(Decide(true, false, Role::MELEE, false, 7.0f, 3.0f) == Order::BURST);
    // His prey, a healer or somebody across the room do not count as the ranged who will burst it.
    assert(BurstsFromAfar(false, true, false, 30.0f) && !BurstsFromAfar(true, true, false, 30.0f));
    assert(!BurstsFromAfar(false, true, true, 30.0f) && !BurstsFromAfar(false, true, false, 80.0f) &&
           !BurstsFromAfar(false, false, false, 5.0f));
    // The nearest egg, or none.
    assert(NearestEgg({ 30.0f, 12.0f, 40.0f }) == 1);
    assert(NearestEgg({}) == -1);
    // He is still next to the egg where the prey stops, and the prey is out of the burst.
    static_assert(PREY_ARRIVED <= EGG_BURST_REACH && EGG_BURST_REACH < 10.0f && PREY_BEYOND_EGG > EGG_SPLASH &&
                  EGG_STEP_BACK > EGG_SPLASH);
    return 0;
}
