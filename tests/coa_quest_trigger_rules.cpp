// CoA 3.4.3: a random bot fires the area trigger of a quest it has (CoaQuestTriggerRules.h).
#include "CoaQuestTriggerRules.h"

#include <cassert>

using namespace CoaQuestTriggers;

int main()
{
    // The table: the three sources merged, one trigger once per quest; nothing for a quest without one.
    Table table;
    assert(table.Empty() && table.Of(1660012).empty());
    table.Add(1660012, 6138);  // The Carrion Road: SmartAI credit of trigger 6138
    table.Add(1660012, 6138);  // the same row from another source
    table.Add(1660007, 6137);
    table.Add(175131, 6306);
    table.Add(62, 87);         // an exploration with two triggers
    table.Add(62, 88);
    table.Add(0, 5);           // nothing from an empty row
    table.Add(7, 0);
    assert(table.Quests() == 4 && table.Of(1660012).size() == 1 && table.Of(1660012)[0] == 6138);
    assert(table.Of(62).size() == 2 && table.Of(7).empty() && table.Of(0).empty());

    // Fired once per trigger while the quest is open: the script plays once, not at every check in the trigger.
    Fired f;
    assert(!f.Has(6138, 1660012));
    f.Mark(6138, 1660012);
    f.Mark(6138, 1660012);
    assert(f.Has(6138, 1660012) && f.Size() == 1 && !f.Has(6138, 1660007));
    f.Mark(6137, 1660007);
    // The Carrion Road done (out of the open list): its trigger may fire again if the quest is taken again.
    f.Forget([](uint32_t q) { return q == 1660007; });
    assert(!f.Has(6138, 1660012) && f.Has(6137, 1660007) && f.Size() == 1);
    f.Forget([](uint32_t) { return false; });
    assert(f.Empty());

    // About every 2 s per bot, spread over the bots by their guid.
    uint32_t turns = 0;
    for (uint64_t now = 0; now < 20000; now += 50)
        turns += Due(now, 42, 50) ? 1 : 0;
    assert(turns == 10);  // 20 s of 50 ms updates: 10 checks
    uint32_t bots = 0;
    for (uint32_t guid = 1; guid <= 1500; ++guid)
        bots += Due(1000, guid, 50) ? 1 : 0;
    assert(bots > 0 && bots < 100);  // a 50 ms update checks about 1 500 / 40 bots, not all of them
    assert(!Due(1000, 42, 0) && !Due(1000, 42, 50, 0));
    assert(Due(0, 0, 50));

    // Whose triggers: a random bot alone (or led by a bot), alive, not on a flight. A bot with a real master is
    // left to the playerbots relay of its master's triggers, as before.
    assert(Fires(true, false, true, false));
    assert(!Fires(true, true, true, false));   // a real player's group: unchanged
    assert(!Fires(false, false, true, false)); // a player's own bot (not random)
    assert(!Fires(true, false, false, false) && !Fires(true, false, true, true));
    // The travel planner's places: a radius trigger as it is; a box, half its smallest side; nothing for no size.
    assert(SafeRadius(30.0f, 0, 0, 0) == 30.0f);    // 6306, Bitter Legacy of the War
    assert(SafeRadius(0, 17.0f, 5.0f, 8.0f) == 2.5f);  // 6137, A Promising Path: a 17 x 5 box
    assert(SafeRadius(0, 10.0f, 10.0f, 4.0f) == 2.0f && SafeRadius(0, 10.0f, 10.0f, 0) == 5.0f);
    assert(SafeRadius(0, 0, 0, 0) == 0.0f);
    // A trigger whose script needs an instance's data, a map or a phase is no open-world goal; a quest condition is.
    assert(!OpenWorldCondition(13) && !OpenWorldCondition(22) && !OpenWorldCondition(26));
    assert(OpenWorldCondition(9) && OpenWorldCondition(48) && OpenWorldCondition(1) && OpenWorldCondition(28));
    return 0;
}
