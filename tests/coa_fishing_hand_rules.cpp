#include "CoaFishingHandRules.h"

#include <cassert>

int main()
{
    using namespace CoaFishingHand;

    // Pole held: weapons, shields and off-hand items wait; the rest of the gear is still upgraded.
    assert(SkipWhilePoleHeld(true, 13));  // one-hand weapon (Viscous Hammer)
    assert(SkipWhilePoleHeld(true, 17));  // two-hand
    assert(SkipWhilePoleHeld(true, 14));  // shield
    assert(SkipWhilePoleHeld(true, 23));  // held in off hand
    assert(SkipWhilePoleHeld(true, 21) && SkipWhilePoleHeld(true, 22));
    assert(!SkipWhilePoleHeld(true, 15));  // ranged
    assert(!SkipWhilePoleHeld(true, 5));   // chest
    assert(!SkipWhilePoleHeld(true, 25));  // thrown

    // The gear score asks the same: with the pole held (two-hand, off hand empty), a one-hand weapon or an off-hand
    // piece is no upgrade for a dual wielder (CoaGearScore::UpgradeGain, UpgradePct).
    assert(SkipWhilePoleHeld(true, 13) && SkipWhilePoleHeld(true, 22) && SkipWhilePoleHeld(true, 14));

    // No pole: nothing changes.
    assert(!SkipWhilePoleHeld(false, 13));
    assert(!SkipWhilePoleHeld(false, 17));

    // Item trail: a pole in the main hand is no wear; anything else is.
    assert(TrailSkipsWear(true, 15));
    assert(!TrailSkipsWear(false, 15));
    assert(!TrailSkipsWear(true, 16));
    return 0;
}
