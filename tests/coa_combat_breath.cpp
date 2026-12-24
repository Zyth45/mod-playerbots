// The breath guard's clock (src/Ai/Coa/Combat/Breath/CoaBreathRule.h).
#include "Ai/Coa/Combat/Breath/CoaBreathRule.h"

#include <cassert>
#include <cstdint>

using CoaBreathRule::Step;
using CoaBreathRule::UNDER_WATER_LIMIT_MS;

int main()
{
    // 89 s under water out of combat: not yet; the 90th second brings it up and restarts the count.
    std::uint32_t ms = 0;
    for (int s = 1; s < 90; ++s)
        assert(!Step(ms, 1000, true, false));
    assert(Step(ms, 1000, true, false));
    assert(ms == 0);

    // Surfacing for one tick restarts the count.
    ms = 0;
    for (int s = 0; s < 80; ++s)
        Step(ms, 1000, true, false);
    assert(!Step(ms, 1000, false, false));
    assert(ms == 0);
    for (int s = 1; s < 90; ++s)
        assert(!Step(ms, 1000, true, false));

    // A long fight under water is left alone, but it spends the breath: up on the first tick after it.
    ms = 0;
    for (int s = 0; s < 170; ++s)
        assert(!Step(ms, 1000, true, true));
    assert(Step(ms, 1000, true, false));
    assert(ms == 0);

    // A short one leaves the rest of the 90 s.
    for (int s = 0; s < 30; ++s)
        assert(!Step(ms, 1000, true, true));
    for (int s = 1; s < 60; ++s)
        assert(!Step(ms, 1000, true, false));
    assert(Step(ms, 1000, true, false));

    // Uneven sweeps add up.
    ms = 0;
    assert(!Step(ms, 60000, true, false));
    assert(Step(ms, 30000, true, false));
    return 0;
}
