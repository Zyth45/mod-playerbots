#include "CoaHealerHeavyAttackRules.h"

#include <cassert>

int main()
{
    using namespace CoaHealerHeavyAttack;

    // Huntress Shot at level 43: 600 of 3000 mana (20%) is heavy at 15%; Touch of Moonlight (10%) is not.
    assert(IsHeavy(600, 3000, 15));
    assert(!IsHeavy(300, 3000, 15));
    assert(IsHeavy(450, 3000, 15));   // exactly 15%
    assert(!IsHeavy(449, 3000, 15));
    assert(!IsHeavy(600, 0, 15));     // no mana pool
    assert(!IsHeavy(600, 3000, 0));   // rule off
    assert(!IsHeavy(600, 3000, 25));  // a higher setting spares the 20% shot

    // In a group: full, the healer still shoots; at or under AiPlayerbot.HighMana (65) it keeps the mana for heals.
    assert(!HoldBack(true, true, 600, 3000, 15, 100.0f, 65));
    assert(!HoldBack(true, true, 600, 3000, 15, 65.5f, 65));
    assert(HoldBack(true, true, 600, 3000, 15, 65.0f, 65));
    assert(HoldBack(true, true, 600, 3000, 15, 20.0f, 65));

    // Alone (or no other living member): a healer levelling on its own keeps every attack, even at 5% mana.
    assert(!HoldBack(true, false, 600, 3000, 15, 5.0f, 65));

    // A cheap attack is never held here (the mana reserve handles it), nor any attack of a bot that does not heal.
    assert(!HoldBack(true, true, 300, 3000, 15, 20.0f, 65));
    assert(!HoldBack(false, true, 600, 3000, 15, 20.0f, 65));

    // Level 60, 6000 mana: the same shares, the same answers.
    assert(HoldBack(true, true, 1200, 6000, 15, 50.0f, 65));
    assert(!HoldBack(true, true, 1200, 6000, 15, 80.0f, 65));
    return 0;
}
