#include "CoaHealerHeavyAttackRules.h"

#include <cassert>

int main()
{
    using namespace CoaHealerHeavyAttack;

    // Huntress Shot at level 43: 600 of 3000 mana (20%) is heavy; Touch of Moonlight (10%) is not.
    assert(IsHeavy(600, 3000));
    assert(!IsHeavy(300, 3000));
    assert(IsHeavy(450, 3000));   // exactly 15%
    assert(!IsHeavy(449, 3000));
    assert(!IsHeavy(600, 0));     // no mana pool

    // Full, the healer still shoots; at or under AiPlayerbot.HighMana (65) it keeps the mana for heals.
    assert(!HoldBack(true, 600, 3000, 100.0f, 65));
    assert(!HoldBack(true, 600, 3000, 65.5f, 65));
    assert(HoldBack(true, 600, 3000, 65.0f, 65));
    assert(HoldBack(true, 600, 3000, 20.0f, 65));

    // A cheap attack is never held here (the mana reserve handles it), nor any attack of a bot that does not heal.
    assert(!HoldBack(true, 300, 3000, 20.0f, 65));
    assert(!HoldBack(false, 600, 3000, 20.0f, 65));

    // Level 60, 6000 mana: the same shares, the same answers.
    assert(HoldBack(true, 1200, 6000, 50.0f, 65));
    assert(!HoldBack(true, 1200, 6000, 80.0f, 65));
    return 0;
}
