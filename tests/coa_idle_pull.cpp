// Which creatures an enemy area spell would pull (src/Ai/Coa/CoaIdlePullRules.h).
#include "Ai/Coa/CoaIdlePullRules.h"

#undef NDEBUG
#include <cassert>

using namespace CoaIdlePullRules;

int main()
{
    constexpr float radius = 15.0f;  // Continuum Restoration
    constexpr float size = 1.5f;

    // Scholomance, where she woke: Jandice asleep a floor below, the spell aimed at the tank above her.
    assert(WouldPull(true, false, 268.2f - 262.3f, 73.6f - 75.1f, 95.9f - 110.0f, size, radius, DISPEL_MARGIN));
    // Two floors below: out of the area, the spell goes.
    assert(!WouldPull(true, false, 5.9f, -1.5f, -28.0f, size, radius, DISPEL_MARGIN));

    // Nobody asleep around: already in the fight, or dead.
    assert(!WouldPull(true, true, 5.0f, 0.0f, 0.0f, size, radius, DISPEL_MARGIN));
    assert(!WouldPull(false, false, 5.0f, 0.0f, 0.0f, size, radius, DISPEL_MARGIN));

    // The margin: a pack just outside the area holds a dispel, not an area attack.
    assert(WouldPull(true, false, 18.0f, 0.0f, 0.0f, size, radius, DISPEL_MARGIN));
    assert(!WouldPull(true, false, 18.0f, 0.0f, 0.0f, size, radius, 0.0f));
    assert(!WouldPull(true, false, 20.0f, 0.0f, 0.0f, size, radius, DISPEL_MARGIN));
    return 0;
}
