#include "CoaKnockbackCeilingRules.h"

#include <cassert>
#include <cmath>

int main()
{
    using namespace CoaKnockbackCeiling;
    float const g = 19.29110527038574f;  // Movement::gravity

    // Berserker Charge, vertical speed 35: a free rise of about 31.7 yards.
    assert(std::fabs(FreeRise(35.0f, g) - 31.75f) < 0.1f);

    // Nothing above (or the ray hit nothing): untouched.
    assert(CappedVerticalSpeed(35.0f, g, -1.0f) == 35.0f);
    // A ceiling above the free apex: untouched.
    assert(CappedVerticalSpeed(35.0f, g, 40.0f) == 35.0f);

    // A hall ceiling 17 yards over the head: the apex stops there.
    float const capped = CappedVerticalSpeed(35.0f, g, 17.0f);
    assert(capped < 35.0f && std::fabs(FreeRise(capped, g) - 17.0f) < 0.01f);

    // A model right over the head: the bot is still lifted a little, never pushed down.
    float const low = CappedVerticalSpeed(35.0f, g, 0.0f);
    assert(low > 0.0f && std::fabs(FreeRise(low, g) - MinRise) < 0.001f);

    // A knockback that does not go up is left alone.
    assert(CappedVerticalSpeed(0.0f, g, 1.0f) == 0.0f);
    assert(CappedVerticalSpeed(-5.0f, g, 1.0f) == -5.0f);
    return 0;
}
