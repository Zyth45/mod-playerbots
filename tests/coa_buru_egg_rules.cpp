#include "CoaBuruEggRules.h"

#include <cassert>

using namespace CoaBuruEggRules;

int main()
{
    // Cracked, or the last 20%: nobody bothers with the eggs.
    assert(Decide(false, true, false, 30.0f) == Order::NONE);
    assert(Decide(false, false, false, 5.0f) == Order::NONE);
    // The prey, healer or not, leads him to the egg and stops once he is there.
    assert(Decide(true, true, false, 30.0f) == Order::LEAD);
    assert(Decide(true, true, true, 30.0f) == Order::LEAD);
    assert(Decide(true, true, false, 7.0f) == Order::STAND);
    // The others wait for him: an egg burst far from him is wasted. The healers heal.
    assert(Decide(true, false, false, 30.0f) == Order::NONE);
    assert(Decide(true, false, false, 7.0f) == Order::BURST);
    assert(Decide(true, false, true, 7.0f) == Order::NONE);
    // The nearest egg, or none.
    assert(NearestEgg({ 30.0f, 12.0f, 40.0f }) == 1);
    assert(NearestEgg({}) == -1);
    // He is still next to the egg where the prey stops, and the prey is out of the burst.
    static_assert(PREY_ARRIVED <= EGG_BURST_REACH && EGG_BURST_REACH < 10.0f && PREY_BEYOND_EGG > 10.0f);
    return 0;
}
