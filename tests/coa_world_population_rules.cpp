#include "CoaWorldPopulationRules.h"

#include <cassert>
#include <cstdio>

using namespace CoaWorldPopulationRules;

int main()
{
    // Bands: 1-9, 10-19, ..., 50-59, then 60 and above.
    assert(BandOf(1) == 0 && BandOf(9) == 0 && BandOf(10) == 1 && BandOf(29) == 2 && BandOf(59) == 5);
    assert(BandOf(60) == CapBand && BandOf(80) == CapBand);
    assert(Floor(1000, 7) == 70 && Floor(1500, 7) == 105 && Floor(0, 7) == 0);
    assert(ClampFloorPct(40) == 15 && ClampCheckMinutes(0) == 1 && ClampSwapPerMinute(500) == 100);

    // The reserve: only characters the rotation can log in.
    assert(InReserve(true, true, false, true) && InReserve(true, true, true, false));
    assert(!InReserve(false, true, false, false));  // an AddClass account
    assert(!InReserve(true, false, false, false));  // a race not allowed for bots
    assert(!InReserve(true, true, true, true));     // a death knight while their login is disabled

    // The 10 % highest under 60: 20 bots of levels 1..20 -> the 2 highest (19, 20); level 60 not counted.
    {
        std::vector<std::uint32_t> levels;
        for (std::uint32_t l = 1; l <= 20; ++l)
            levels.push_back(l);
        levels.push_back(60);
        assert(TopKeepLevel(levels, 10) == 19);
        assert(TopKeepLevel({ 5, 6 }, 10) == 0);  // too few to keep any
        assert(TopKeepLevel(levels, 0) == 0);
    }

    // Login order: the missing bands first, the recently sent offline last.
    {
        Counts online{};
        online[2] = 100;  // 20-29 full, 1-9 missing 2 (floor 2)
        std::vector<std::uint32_t> levels{ 25, 3, 4, 5, 26, 7 };
        std::vector<bool> recent{ false, false, false, false, false, true };
        std::vector<std::size_t> order = LoginOrder(levels, recent, online, 2);
        assert((order == std::vector<std::size_t>{ 1, 2, 0, 3, 4, 5 }));
    }

    // Back from hibernation: a returning character logs in after the missing bands, before the others.
    {
        Counts online{};
        online[2] = 100;
        std::vector<std::uint32_t> levels{ 25, 26, 3, 27 };
        std::vector<bool> recent(4, false), back{ false, true, false, false };
        assert((LoginOrder(levels, recent, online, 1, back) == std::vector<std::size_t>{ 2, 1, 0, 3 }));
    }

    // Turns: band after band within the budget, never more than due nor than the band can spare.
    {
        Counts due{ 0, 0, 10, 2, 0, 0, 4 }, spare{ 0, 0, 50, 0, 0, 0, 1 };
        Counts turns = PlanTurns(due, spare, 5);
        assert(turns[2] == 4 && turns[3] == 0 && turns[CapBand] == 1);  // 3 has no bot to spare, 60 gives one
        turns = PlanTurns(due, spare, 0);
        for (std::uint32_t n : turns)
            assert(n == 0);
        Counts few{ 0, 0, 1, 0, 0, 0, 0 };
        assert(PlanTurns(few, spare, 5)[2] == 1);
        // A turn keeps the band's count: one goes offline, one of the same band comes back (LoginOrder).
    }

    // Nothing to do when every band holds its floor, or when the low bands have no reserve.
    {
        Counts online{ 80, 80, 300, 200, 100, 80, 160 }, reserve{ 500, 500, 0, 0, 0, 0, 0 }, spare = online;
        Counts plan = PlanPass(online, reserve, spare, 70, 25);
        for (std::uint32_t n : plan)
            assert(n == 0);
        Counts empty{ 0, 0, 1000, 0, 0, 0, 0 };
        plan = PlanPass(empty, Counts{}, empty, 70, 25);
        for (std::uint32_t n : plan)
            assert(n == 0);
    }

    // The cap band goes offline only when the leveling bands have nothing to spare.
    {
        Counts online{ 0, 0, 70, 0, 0, 0, 930 }, reserve{ 500, 0, 0, 0, 0, 0, 0 };
        Counts spare = online;
        Counts plan = PlanPass(online, reserve, spare, 70, 25);
        assert(plan[2] == 0 && plan[CapBand] == 25);
        spare[CapBand] = 3;  // the 60s kept (grouped, near a player...)
        plan = PlanPass(online, reserve, spare, 70, 25);
        assert(plan[CapBand] == 3);
    }

    // The leveling wave: 1 000 online, 60 % in 20-29, the rest in 30-39 and 40-49, nothing online in 1-9,
    // 10-19 and 50-59; a reserve offline in 1-9 and 10-19 only. Each pass sends off at most SwapPerMinute x
    // CheckMinutes = 25, the logins fill the missing bands first; the floors of the bands with a reserve are
    // reached, then nothing moves.
    {
        std::uint32_t const target = 1000, floor = Floor(target, FloorPct), most = SwapPerMinute * CheckMinutes;
        Counts online{ 0, 0, 600, 300, 100, 0, 0 }, reserve{ 2000, 500, 0, 0, 0, 0, 0 };
        int passes = 0;
        for (;; ++passes)
        {
            assert(passes < 20);
            Counts plan = PlanPass(online, reserve, online, floor, most);
            std::uint32_t total = 0;
            for (std::size_t b = 0; b < Bands; ++b)
            {
                assert(plan[b] <= online[b]);
                online[b] -= plan[b];
                total += plan[b];
            }
            assert(total <= most);
            if (!total)
                break;
            // The logins of the next minutes take the missing bands first (LoginOrder).
            std::uint32_t logins = total;
            for (std::size_t b = 0; b < LevelingBands && logins; ++b)
            {
                std::uint32_t const take = std::min({ online[b] < floor ? floor - online[b] : 0u, reserve[b], logins });
                online[b] += take;
                reserve[b] -= take;
                logins -= take;
            }
            assert(logins == 0);  // never more sent off than the missing bands can take
            for (std::size_t b = 2; b <= 4; ++b)
                assert(online[b] >= floor);  // a full band is never sent below its floor
        }
        assert(online[0] == floor && online[1] == floor);  // 1-9 and 10-19 back to 7 %
        assert(online[2] + online[3] + online[4] + online[0] + online[1] == target);
        assert(online[2] >= floor && online[3] >= floor && online[4] >= floor);
        assert(std::uint32_t(passes) == (2 * floor + most - 1) / most);  // 140 logins, 25 a pass: 6 passes, then stable
        std::printf("wave: %d passes, bands %u %u %u %u %u\n", passes, online[0], online[1], online[2], online[3],
                    online[4]);
    }
    std::printf("coa_world_population_rules: ok\n");
    return 0;
}
