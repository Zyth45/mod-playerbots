#include "CoaMsTimeRules.h"

#include <cassert>
#include <cstdint>

int main()
{
    using namespace CoaMsTime;
    uint32_t const top = 0xFFFFFFFFu;

    // Plain case.
    assert(Elapsed(1000, 1500) == 500);
    // Across the wrap: a move stamped 1 s before the wrap is 1.5 s old 500 ms after it, not 49 days in the future.
    assert(Elapsed(top - 999, 500) == 1500);
    // IsWaitingForLastMove: wait while Elapsed < delay. Before the fix `stamp + delay > now` held for 49 days.
    assert(!(Elapsed(top - 999, 500) < 1000u));
    assert(Elapsed(top - 199, 100) < 1000u);

    // Deadlines.
    assert(Before(1000, 2000));
    assert(!Before(2000, 2000));
    assert(!Before(3000, 2000));
    assert(!Before(5, 0));                     // none set
    assert(!Before(0x90000000u, 0));           // none set, past 24.8 days of uptime
    assert(Before(top - 100, 400));            // set just before the wrap, 500 ms ahead
    assert(!Before(600, top - 100));           // set before the wrap, passed after it
    return 0;
}
