#include "CoaWorldRaidSimRules.h"

#include <cassert>
#include <vector>

using namespace CoaWorldRaidSimRules;

int main()
{
    // Days and weeks: 1970-01-01 (day 0) is a Thursday; 2026-12-21 is a Monday.
    assert(Weekday(0) == 3);
    int64_t const monday = 20808;  // 2026-12-21
    assert(Weekday(monday) == 0 && Weekday(monday + 6) == 6);
    assert(WeekIndex(monday) == WeekIndex(monday + 6) && WeekIndex(monday + 7) == WeekIndex(monday) + 1);
    assert(WeekIndex(monday - 1) == WeekIndex(monday) - 1);  // the Sunday before is the week before
    // A local midnight an hour off UTC (Paris) is the same day.
    assert(DayIndex(monday * DAY_SECONDS - 3600) == monday && DayIndex(monday * DAY_SECONDS) == monday);

    // The evening: from its hour, once a day; a weekly one on its weekday only.
    assert(!EveningDue(20, 21, monday, monday - 1, 7));
    assert(EveningDue(21, 21, monday, monday - 1, 7));
    // Each side needs half its seats: 6 Horde and 0 Alliance is not over before 23.
    assert(!EveningDone(0, 6, 10, 22) && EveningDone(0, 6, 10, 23));
    assert(EveningDone(5, 6, 10, 21) && !EveningDone(4, 10, 10, 21));
    assert(SideWants(4, 10) && !SideWants(5, 10) && !SideWants(10, 10));
    assert(!EveningDue(23, 21, monday, monday, 7));      // already ran today
    assert(EveningDue(22, 21, monday + 5, monday, 5));   // Saturday, the weekly day
    assert(!EveningDue(22, 21, monday + 4, monday, 5));  // Friday: not its day

    // The loot: the bots' seats in the raid.
    uint32_t toBots = 0;
    for (uint32_t roll = 0; roll < 40; ++roll)
        toBots += PieceToBots(roll, 10, 40) ? 1 : 0;
    assert(toBots == 10);
    assert(!PieceToBots(0, 0, 40) && !PieceToBots(0, 10, 0) && PieceToBots(19, 30, 20));

    // The raiders: geared enough and not locked; the best first for Zul'Gurub; at most `most`.
    std::vector<RaidCandidate> const list = { { 1, 57, false }, { 2, 62, false }, { 3, 60, true }, { 4, 59, false },
                                              { 5, 61, false } };
    assert((PickRaiders(list, 58, false, 10) == std::vector<uint32_t>{ 2, 4, 5 }));
    assert((PickRaiders(list, 58, true, 2) == std::vector<uint32_t>{ 2, 5 }));
    assert((PickRaiders(list, 0, true, 10) == std::vector<uint32_t>{ 2, 5, 4, 1 }));
    assert(PickRaiders(list, 70, true, 10).empty());
    return 0;
}
