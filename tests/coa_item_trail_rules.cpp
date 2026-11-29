// CoA 3.5: the item trail's pure rules (CoaItemTrailRules.h).
#include "CoaItemTrailRules.h"

#include <cassert>
#include <string>
#include <cstdio>

using namespace CoaItemTrailRules;

int main()
{
    // Followed: bound when equipped, at least the minimum quality, never collection or heirloom.
    assert(Tracked(4, 2, 4) && Tracked(5, 2, 4));
    assert(!Tracked(3, 2, 4) && Tracked(3, 2, 3));   // rares with MinQuality = 3
    assert(!Tracked(4, 1, 4) && !Tracked(4, 0, 4));  // bound when picked up, unbound kinds
    assert(!Tracked(6, 2, 4) && !Tracked(7, 2, 3));

    // The buyer.
    assert(std::string(BuyerKind(true, false)) == "ahbot");
    assert(std::string(BuyerKind(true, true)) == "ahbot");
    assert(std::string(BuyerKind(false, true)) == "bot");
    assert(std::string(BuyerKind(false, false)) == "player");

    // The line the dashboard reads: key=value, the name last.
    assert(Text(Step::Sold, 2825, 4812345, 325000, "player", "Bow of Searing Arrows") ==
           "step=sold id=2825 guid=4812345 copper=325000 by=player name=Bow of Searing Arrows");
    assert(Text(Step::Looted, 940, 7, 0, nullptr, "Robes of Insight") ==
           "step=looted id=940 guid=7 copper=0 by=- name=Robes of Insight");
    for (Step s : {Step::Looted, Step::Equipped, Step::Listed, Step::Sold, Step::Expired, Step::Vendor,
                   Step::Disenchanted, Step::Destroyed})
        assert(std::string(StepName(s)) != "?");

    std::puts("coa_item_trail_rules: OK");
    return 0;
}
