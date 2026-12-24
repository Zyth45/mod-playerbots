// Unit check for CoaBgAutoJoinRules.h (the battlegrounds bots start on their own).
#include "Bot/CoaBgAutoJoinRules.h"

#include <cassert>

using namespace CoaBgAutoJoinRules;

int main()
{
    // 500 bots, 35 % at level 60: 87 a side. Warsong (10) and Arathi (15) are planned: Akhen (5) fits, the Eye (15) not.
    assert(Fits(87, 87, 25, 5, 1, 40));
    assert(!Fits(87, 87, 30, 15, 1, 40));
    // 1,000 bots and more: both.
    assert(Fits(157, 196, 25, 5, 1, 40) && Fits(157, 196, 30, 15, 1, 40));
    // The smaller side decides; a new server without level 60 bots starts none.
    assert(!Fits(300, 60, 25, 5, 1, 40));
    assert(!Fits(0, 0, 0, 5, 1, 40));
    // The limit itself is allowed; 0 is no limit.
    assert(Fits(75, 75, 25, 5, 1, 40) && !Fits(74, 75, 25, 5, 1, 40));
    assert(Fits(0, 0, 0, 5, 1, 0));
    // What the log says is needed is the first count that fits.
    assert(Needed(25, 5, 1, 40) == 75 && Needed(30, 15, 1, 40) == 113 && Needed(30, 15, 1, 0) == 0);
    assert(Fits(113, 113, 30, 15, 1, 40) && !Fits(112, 112, 30, 15, 1, 40));
    // More battles than our default are the owner's choice.
    assert(LimitFor(1, 40) == 40 && LimitFor(2, 40) == 0);
    // Open at 113 bots a side, it stays open down to 90.
    assert(LimitWhenOpen(40) == 50 && LimitWhenOpen(90) == 100 && LimitWhenOpen(0) == 0);
    assert(Fits(90, 90, 30, 15, 1, LimitWhenOpen(40)) && !Fits(89, 89, 30, 15, 1, LimitWhenOpen(40)));
    return 0;
}
