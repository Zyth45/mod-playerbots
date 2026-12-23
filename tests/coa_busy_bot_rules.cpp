// Unit check for CoaBusyBotRules.h (the random bots' timer and a busy bot).
#include "Bot/CoaBusyBotRules.h"

#include <cassert>

using namespace CoaBusyBotRules;

int main()
{
    assert(!KeepsPlace(true, 1000, false, 0));
    assert(KeepsPlace(false, 1000, false, 0) && KeepsPlace(false, MaxMs - 1, false, 0));
    assert(!KeepsPlace(false, MaxMs, false, 0));  // asleep in the middle of a quest
    assert(KeepsPlace(true, 0, true, 0) && KeepsPlace(false, MaxMs, true, 1000));
    assert(!KeepsPlace(true, 0, true, MaxMs) && !KeepsPlace(false, MaxMs, true, MaxMs));
    return 0;
}
