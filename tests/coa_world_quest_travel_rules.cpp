#include "CoaWorldQuestTravelRules.h"

#include <cassert>
#include <cstdio>

using namespace CoaWorldQuestTravelRules;

int main()
{
    std::int32_t const required[4] = { 161721, 161729, 0, -180000 };
    std::uint32_t const need[4] = { 1, 1, 0, 3 };
    std::uint32_t count[4] = { 0, 0, 0, 0 };

    // A kill credit: the creature objective it counts for, while it is still to do.
    assert(TriggerObjective(required, need, count, 161721, false, false) == 0);
    assert(TriggerObjective(required, need, count, 161729, true, false) == 1);  // a credit wins over the flag
    count[0] = 1;
    assert(TriggerObjective(required, need, count, 161721, false, false) == NoObjective);  // done
    assert(TriggerObjective(required, need, count, 99999, false, false) == NoObjective);   // not this quest's
    assert(TriggerObjective(required, need, count, 180000, false, false) == NoObjective);  // a game object, not it

    // An exploration: while the quest is not explored.
    assert(TriggerObjective(required, need, count, 0, true, false) == ExploreObjective);
    assert(TriggerObjective(required, need, count, 0, true, true) == NoObjective);
    assert(TriggerObjective(required, need, count, 0, false, false) == NoObjective);
    assert(ExploreObjective >= 4 + 6);  // past the creature and item objectives

    // Well inside the trigger, at most the 10 yards of a POI, at least one yard.
    assert(ArriveWithin(5.0f) == 3.0f && ArriveWithin(100.0f) == 10.0f && ArriveWithin(0.5f) == 1.0f);
    assert(CameNearer(70.0f, 100.0f) && !CameNearer(85.0f, 100.0f) && !CameNearer(100.0f, 100.0f));
    std::printf("coa_world_quest_travel_rules: ok\n");
    return 0;
}
