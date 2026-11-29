// CoA 3.4: the item trail's pure rules (CoaItemTrailRules.h).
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
    // A name with a quote or a backslash is kept as it is: CoaWorld::LogEvent escapes the whole text for JSON.
    assert(Text(Step::Vendor, 1, 2, 3, nullptr, "The \"Bow\" \ of") ==
           "step=vendor id=1 guid=2 copper=3 by=- name=The \"Bow\" \ of");

    // The first wear: armed at the check before the equip (not loading, not yet bound), noted once.
    assert(ArmsFirstWear(true, false, true));
    assert(!ArmsFirstWear(true, true, true));    // worn before: bound
    assert(!ArmsFirstWear(true, false, false));  // the login's check (_LoadInventory)
    assert(!ArmsFirstWear(false, false, true));  // not followed
    {
        FirstWear w;
        assert(!w.Fire(7));                      // a login, a re-equip, the factory's piece: never armed
        w.Arm(7);
        w.Arm(7);
        assert(w.Size() == 1);
        assert(w.Fire(7) && !w.Fire(7));         // once
        for (uint64_t g = 0; g < FirstWear::Cap; ++g)
            w.Arm(1000 + g);
        assert(w.Size() == FirstWear::Cap);
        w.Arm(1);                                // past the cap: the old armed guids go
        assert(w.Size() == 1 && w.Fire(1) && !w.Fire(1000));
    }

    // The quality before the name (3.4 final 8: the dashboard tells the rares it follows from the epics).
    assert(Text(Step::Sold, 2825, 4812345, 325000, "player", "Bow of Searing Arrows", 4) ==
           "step=sold id=2825 guid=4812345 copper=325000 by=player q=4 name=Bow of Searing Arrows");
    assert(Text(Step::Listed, 9, 8, 7, nullptr, "Blue Cloak", 3) == "step=listed id=9 guid=8 copper=7 by=- q=3 name=Blue Cloak");

    // The wear ends (3.4 final 8): a slot's next piece ends the followed one that held it; a move to the bags too.
    {
        WornSlots w;
        assert(!w.Put(7, 15, 100, 2164, true).guid);              // a login or a first wear: the slot held nothing
        assert(!w.Put(7, 15, 100, 2164, true).guid);              // the same piece again: nothing ends
        WornPiece const e = w.Put(7, 15, 200, 9999, false);       // a green, not followed, takes its place
        assert(e.guid == 100 && e.entry == 2164 && w.Size() == 0);
        assert(!w.Put(7, 15, 300, 1, false).guid);                // nothing followed held it
        w.Put(7, 15, 400, 2, true);
        w.Put(8, 15, 500, 3, true);                               // another bot, same slot
        assert(w.Put(7, 15, 600, 4, true).guid == 400 && w.Size() == 2);
        assert(w.TakeOff(7, 600) && !w.TakeOff(7, 600) && !w.TakeOff(7, 500));  // taken off once; another bot's piece
        assert(w.TakeOff(8, 500) && w.Size() == 0);
        assert(WornSlots::Key(1, 18) == 274);
        // Put on again after its wear ended: "equipped" once more, once.
        assert(w.Rewears(600) && !w.Rewears(600));
        assert(w.Rewears(400) && w.Rewears(500) && !w.Rewears(100 + 1));
        WornSlots v;
        v.Put(9, 0, 10, 1, true);
        assert(!v.Rewears(10));                                   // still worn: no new line
    }
    assert(std::string(StepName(Step::Unworn)) == "unworn");
    assert(Text(Step::Unworn, 2164, 5154778, 0, nullptr, "Gut Ripper", 4) ==
           "step=unworn id=2164 guid=5154778 copper=0 by=- q=4 name=Gut Ripper");

    for (Step s : {Step::Looted, Step::Equipped, Step::Listed, Step::Sold, Step::Expired, Step::Vendor,
                   Step::Disenchanted, Step::Destroyed, Step::Unworn})
        assert(std::string(StepName(s)) != "?");

    std::puts("coa_item_trail_rules: OK");
    return 0;
}
