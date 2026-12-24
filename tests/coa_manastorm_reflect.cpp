// A hurt bot waits for a reflecting creature to stop; the tank, the kicks, the taunts and the dispels go on.
#include "Ai/Coa/Combat/Manastorm/CoaManastormReflectRule.h"

#include <cassert>
#include <cstdio>

int main()
{
    using namespace CoaManastormReflectRule;
    assert(HoldsFire(false, false, 59.0f) && !HoldsFire(false, false, 60.0f));
    assert(!HoldsFire(true, false, 10.0f) && !HoldsFire(false, true, 10.0f));
    // A kick that hurts goes on, a dispel that hurts waits.
    assert(Needed(true, false, true) && Needed(false, true, false));
    assert(!Needed(false, true, true) && !Needed(false, false, false));
    std::puts("coa_manastorm_reflect: ok");
    return 0;
}
