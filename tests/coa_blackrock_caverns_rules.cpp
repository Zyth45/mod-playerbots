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

int main()
{
    RomoggRules();
    return 0;
}
