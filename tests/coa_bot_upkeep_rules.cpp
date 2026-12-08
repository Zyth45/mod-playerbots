// CoA Economy 3.4.6 (A/B bench): the bot upkeep rules (Economy/Upkeep/CoaBotUpkeepRules.h).
#include <cassert>
#include <cstdio>

#include "Ai/Coa/Economy/Upkeep/CoaBotUpkeepRules.h"

using namespace CoaEconomy::UpkeepRules;

int main()
{
    // Paid repairs off: always free.
    assert(!RepairIsPaid(false, 60, 20, 1000000, 5000, 1000));
    // Under the free level: free, however rich.
    assert(!RepairIsPaid(true, 19, 20, 1000000, 5000, 1000));
    assert(RepairIsPaid(true, 20, 20, 1000000, 5000, 1000));
    // Nothing to repair: nothing paid.
    assert(!RepairIsPaid(true, 60, 20, 1000000, 0, 1000));
    // The safety net: level 60 keeps 60 x 10 silver = 6 gold after paying.
    assert(RepairIsPaid(true, 60, 20, 60000 + 5000, 5000, 1000));   // exactly 6 g left
    assert(!RepairIsPaid(true, 60, 20, 60000 + 4999, 5000, 1000));  // 1 copper short: free
    assert(!RepairIsPaid(true, 60, 20, 3000, 5000, 1000));          // cannot pay at all: free
    // A zero reserve still never pays more than the bot has.
    assert(RepairIsPaid(true, 30, 20, 5000, 5000, 0));
    assert(!RepairIsPaid(true, 30, 20, 4999, 5000, 0));

    // Consumables: 100 % and above, as before.
    assert(ConsumableCount(20, 100) == 20);
    assert(ConsumableCount(20, 150) == 20);
    assert(ConsumableCount(0, 50) == 0);
    // Half, rounded up; something given stays at least 1.
    assert(ConsumableCount(20, 50) == 10);
    assert(ConsumableCount(5, 50) == 3);
    assert(ConsumableCount(1, 50) == 1);
    assert(ConsumableCount(6000, 50) == 3000);
    assert(ConsumableCount(1, 1) == 1);
    // 0 % gives nothing.
    assert(ConsumableCount(20, 0) == 0);

    // 3.4.6: the vendor's cut on equipment (green or better weapons and armor only).
    assert(VendorCutApplies(2, 2) && VendorCutApplies(4, 4) && VendorCutApplies(3, 4));
    assert(!VendorCutApplies(1, 4) && !VendorCutApplies(0, 2) && !VendorCutApplies(2, 7) && !VendorCutApplies(3, 0));
    assert(VendorCut(1000, 100) == 0 && VendorCut(1000, 150) == 0);
    assert(VendorCut(1000, 50) == 500 && VendorCut(1001, 50) == 501 && VendorCut(1000, 0) == 1000);
    // The luxury budget: half of what is above 200 gold + 2 gold per level.
    assert(LuxuryBudget(0, 60, 2000000, 20000, 50) == 0);
    assert(LuxuryBudget(3200000, 60, 2000000, 20000, 50) == 0);           // exactly the reserve (320 gold at 60)
    assert(LuxuryBudget(5200000, 60, 2000000, 20000, 50) == 1000000);     // 200 gold above it: 100 gold
    assert(LuxuryBudget(5200000, 60, 2000000, 20000, 200) == 2000000);    // capped at all of the surplus

    std::puts("coa_bot_upkeep_rules: OK");
    return 0;
}
