#include "CoaWorldPopulationRules.h"

#include <cassert>
#include <cstdio>

using namespace CoaWorldPopulationRules;

int main()
{
    // Bands: 1-19, 20-29, ..., 50-59, then 60 and above.
    assert(BandOf(1) == 0 && BandOf(19) == 0 && BandOf(20) == 1 && BandOf(29) == 1 && BandOf(59) == 4);
    assert(BandOf(60) == CapBand && BandOf(80) == CapBand);
    assert(Floor(1000, 7) == 70 && Floor(1500, 7) == 105 && Floor(0, 7) == 0);
    assert((Floors(1000, 10, 7) == Counts{ 100, 70, 70, 70, 70, 0 }));
    assert(ClampFloorPct(40) == 15 && ClampCheckMinutes(0) == 1 && ClampSwapPerMinute(500) == 100);
    assert(ClampLowLevelPct(90) == 30 && ClampBirthMinutes(0) == 5);

    // A birth: 1-19 short with its reserve, a whole account left under the cap, the last one old enough.
    assert(WantsBirth(3, 3, 100, 0, 1000, 300 * 60, 300));
    assert(!WantsBirth(3, 97, 100, 0, 1000, 300 * 60, 300));      // the reserve is enough
    assert(!WantsBirth(3, 3, 100, 0, 1000, 300 * 60 - 1, 300));   // too soon
    assert(WantsBirth(3, 3, 100, 990, 1000, 300 * 60, 300));
    assert(!WantsBirth(3, 3, 100, 991, 1000, 300 * 60, 300) && CapReached(1000, 1000) && CapReached(0, 0));

    // The lowest free account number, holes first.
    assert(FreeNumber({}) == 0 && FreeNumber({ 2, 0, 1 }) == 3 && FreeNumber({ 0, 3, 1, 1 }) == 2);

    // Who may go offline: each tie alone keeps a bot.
    {
        Ties free;
        free.level = 60;
        free.gear = 800;
        assert(MayRest(free, 0, 0) && MayRest(free, 40, 801) && !MayRest(free, 0, 800));
        for (bool Ties::*tie : { &Ties::busy, &Ties::nearPlayer, &Ties::friendOfPlayer, &Ties::playerGuild,
                                 &Ties::arenaTeam, &Ties::recentLogin, &Ties::recentRaid, &Ties::exalted })
        {
            Ties kept = free;
            kept.*tie = true;
            assert(!MayRest(kept, 0, 0));
        }
        Ties leveling;
        leveling.level = 45;
        assert(MayRest(leveling, 46, 1) && !MayRest(leveling, 45, 0));  // the gear rule is for level 60 only
        assert(KeepFrom({ 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 }, 30) == 80 && KeepFrom({ 1, 2 }, 30) == 0);
    }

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
        Counts online{}, floors{ 2, 2, 0, 0, 0, 0 };
        online[1] = 100;  // 20-29 full, 1-19 missing 2
        std::vector<std::uint32_t> levels{ 25, 3, 14, 5, 26, 7 };
        std::vector<bool> recent{ false, false, false, false, false, true };
        assert((LoginOrder(levels, recent, online, floors) == std::vector<std::size_t>{ 1, 2, 0, 3, 4, 5 }));
    }

    // Back from hibernation: a returning character logs in after the missing bands, before the others.
    {
        Counts online{}, floors{ 1, 1, 0, 0, 0, 0 };
        online[1] = 100;
        std::vector<std::uint32_t> levels{ 25, 26, 3, 27 };
        std::vector<bool> recent(4, false), back{ false, true, false, false };
        assert((LoginOrder(levels, recent, online, floors, back) == std::vector<std::size_t>{ 2, 1, 0, 3 }));
    }

    // Turns: band after band within the budget, never more than due nor than the band can spare.
    {
        Counts due{ 0, 10, 2, 0, 0, 4 }, spare{ 0, 50, 0, 0, 0, 1 };
        Counts turns = PlanTurns(due, spare, 5);
        assert(turns[1] == 4 && turns[2] == 0 && turns[CapBand] == 1);
        assert(PlanTurns(due, spare, 0) == Counts{});
    }

    // Nothing to do when every band holds its floor, or when the low bands have no reserve.
    {
        Counts const floors = Floors(1000, 10, 7);
        Counts online{ 100, 300, 200, 100, 80, 220 }, reserve{ 500, 0, 0, 0, 0, 0 };
        assert(PlanPass(online, reserve, online, floors, 25) == Counts{});
        Counts wave{ 0, 1000, 0, 0, 0, 0 };
        assert(PlanPass(wave, Counts{}, wave, floors, 25) == Counts{});
    }

    // The level 60 bots free to go leave first; then the band furthest above its floor, never below it.
    {
        Counts const floors = Floors(1000, 10, 7);
        Counts online{ 0, 80, 70, 200, 70, 580 }, reserve{ 500, 0, 0, 0, 0, 0 }, spare = online;
        assert((PlanPass(online, reserve, spare, floors, 25) == Counts{ 0, 0, 0, 0, 0, 25 }));
        spare[CapBand] = 3;  // the others are kept (MayRest)
        assert((PlanPass(online, reserve, spare, floors, 25) == Counts{ 0, 0, 0, 22, 0, 3 }));
        spare = Counts{};
        assert(PlanPass(online, reserve, spare, floors, 25) == Counts{});
    }

    // A realm grown old: 300 bots online, 60 % at 60, nobody under 20 and none in reserve. Births fill 1-19 to its
    // floor; the count online never moves, the kept level 60 bots stay, the births stop at the cap.
    {
        std::uint32_t const target = 300, most = SwapPerMinute * CheckMinutes, maxBirths = 100;
        Counts const floors = Floors(target, 10, 7);
        Counts online{ 0, 21, 40, 30, 29, 180 }, reserve{};
        std::uint32_t const kept60 = 100;
        std::uint32_t made = 0;
        std::int64_t since = 1 << 20;
        bool reached = false;
        for (int pass = 0; pass < 4000; ++pass)
        {
            if (WantsBirth(online[0], reserve[0], floors[0], made, maxBirths, since, 10))
            {
                made += BirthBatch;
                reserve[0] += BirthBatch;
                since = 0;
            }
            since += CheckMinutes * 60;
            Counts spare = online;
            spare[CapBand] = online[CapBand] - kept60;
            Counts const plan = PlanPass(online, reserve, spare, floors, most);
            std::uint32_t logins = 0;
            for (std::size_t b = 0; b < Bands; ++b)
            {
                online[b] -= plan[b];
                logins += plan[b];
            }
            std::uint32_t const take = std::min({ floors[0] > online[0] ? floors[0] - online[0] : 0u, reserve[0], logins });
            assert(take == logins);  // as many come as went
            online[0] += take;
            reserve[0] -= take;
            std::uint32_t total = 0;
            for (std::uint32_t n : online)
                total += n;
            assert(total == target && online[CapBand] >= kept60 && made <= maxBirths);
            reached = reached || online[0] == floors[0];
            if (pass % 20 == 19 && online[0])  // one grows out of 1-19
            {
                --online[0];
                ++online[1];
            }
        }
        assert(reached && made == maxBirths && !online[0]);  // at the cap the flow stops and 1-19 empties again
    }
    std::printf("coa_world_population_rules: ok\n");
    return 0;
}
