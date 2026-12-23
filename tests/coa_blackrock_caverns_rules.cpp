#include "CoaBlackrockCavernsRules.h"

#include <cassert>

using namespace CoaBlackrockCavernsRules;

static void RomoggRules()
{
    // No chains: nothing to do, with or without a cast.
    assert(Romogg(false, false, false, false, 0) == RomoggOrder::NONE);
    assert(Romogg(false, false, false, true, 5000) == RomoggOrder::NONE);
    // The chains stand: break them, before the cast and during it, for as long as the bot is held.
    assert(Romogg(true, true, true, false, 0) == RomoggOrder::BREAK_CHAINS);
    assert(Romogg(true, true, true, true, 5000) == RomoggOrder::BREAK_CHAINS);
    assert(Romogg(true, true, true, true, 500) == RomoggOrder::BREAK_CHAINS);
    // A bot that is free helps the others, then leaves in time.
    assert(Romogg(true, true, false, true, 5000) == RomoggOrder::BREAK_CHAINS);
    assert(Romogg(true, true, false, true, 2000) == RomoggOrder::LEAVE_CHAINS);
    // Broken: away from the spot for the whole cast, then back to the fight.
    assert(Romogg(false, true, false, true, 4000) == RomoggOrder::LEAVE_CHAINS);
    assert(Romogg(false, true, false, false, 0) == RomoggOrder::NONE);
    static_assert(CHAINS_SAFE > 3.0f && CHAINS_STEP_OUT > CHAINS_SAFE);
}

static void KarshRules()
{
    // Cold: drag him across the fountain, and let him stand in it until the first stack.
    assert(KarshTank(0, 0, 12.0f) == KarshOrder::CROSS);
    assert(KarshTank(0, 0, 4.0f) == KarshOrder::WAIT);
    // Hot: out of it, then fight where he stands.
    assert(KarshTank(1, 17000, 4.0f) == KarshOrder::OUT);
    assert(KarshTank(1, 15000, 12.0f) == KarshOrder::NONE);
    // The stacks run out: once more through it, unless they already hurt too much.
    assert(KarshTank(2, 6000, 12.0f) == KarshOrder::CROSS);
    assert(KarshTank(KARSH_MAX_STACKS, 6000, 12.0f) == KarshOrder::NONE);
    assert(KarshTank(0, 0, 12.0f) == KarshOrder::CROSS);  // they ran out: from the start

    // The eruption: only when it is about to come, and not while Karsh is taken through the fountain.
    assert(LeaveGrate(4, 2000, 12.0f, 6.0f));
    assert(!LeaveGrate(4, 9000, 12.0f, 6.0f));
    assert(!LeaveGrate(4, 2000, 12.0f, 12.0f));
    assert(!LeaveGrate(2, 2000, 4.0f, 6.0f));
    assert(!LeaveGrate(0, 0, 12.0f, 6.0f));
    static_assert(GRATE_SAFE > 10.0f && GRATE_STEP_OUT > GRATE_SAFE && KARSH_CLEAR > FOUNTAIN_HEAT);
}

int main()
{
    RomoggRules();
    KarshRules();
    return 0;
}
