#include "CoaWorldPopulationRules.h"

#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <tuple>
#include <vector>

using namespace CoaWorldPopulationRules;

// The same floor for every leveling band, as with the rerolls off.
static Counts Each(std::uint32_t floor)
{
    Counts floors{};
    for (std::size_t b = 0; b < LevelingBands; ++b)
        floors[b] = floor;
    return floors;
}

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
        std::vector<std::size_t> order = LoginOrder(levels, recent, online, Each(2));
        assert((order == std::vector<std::size_t>{ 1, 2, 0, 3, 4, 5 }));
    }

    // Back from hibernation: a returning character logs in after the missing bands, before the others.
    {
        Counts online{};
        online[2] = 100;
        std::vector<std::uint32_t> levels{ 25, 26, 3, 27 };
        std::vector<bool> recent(4, false), back{ false, true, false, false };
        assert((LoginOrder(levels, recent, online, Each(1), back) == std::vector<std::size_t>{ 2, 1, 0, 3 }));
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
        Counts plan = PlanPass(online, reserve, spare, Each(70), 25);
        for (std::uint32_t n : plan)
            assert(n == 0);
        Counts empty{ 0, 0, 1000, 0, 0, 0, 0 };
        plan = PlanPass(empty, Counts{}, empty, Each(70), 25);
        for (std::uint32_t n : plan)
            assert(n == 0);
    }

    // The cap band goes offline only when the leveling bands have nothing to spare.
    {
        Counts online{ 0, 0, 70, 0, 0, 0, 930 }, reserve{ 500, 0, 0, 0, 0, 0, 0 };
        Counts spare = online;
        Counts plan = PlanPass(online, reserve, spare, Each(70), 25);
        assert(plan[2] == 0 && plan[CapBand] == 25);
        spare[CapBand] = 3;  // the 60s kept (grouped, near a player...)
        plan = PlanPass(online, reserve, spare, Each(70), 25);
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
            Counts plan = PlanPass(online, reserve, online, Each(floor), most);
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

    // ---- Rerolls off: the floors are the same for every leveling band, the level 60 bots go last.
    assert(Floors(1000, 7) == Each(70));

    // ---- Rerolls on.
    // 1-19 is one band, the second one stays empty with no floor.
    assert(BandOf(1, true) == 0 && BandOf(19, true) == 0 && BandOf(20, true) == 2 && BandOf(60, true) == CapBand);
    assert((Floors(1000, 7, true, 10) == Counts{ 100, 0, 70, 70, 70, 70, 0 }));
    assert(ClampLowLevelPct(90) == 30 && ClampRerollsPerDayPct(0) == 1 && ClampRerollsPerDayPct(5000) == 1000);

    // A 10-19 character is of the low band too, at login as in the pass; without the rerolls it is not.
    {
        Counts const floors = Floors(1000, 7, true, 10);
        Counts const online{ 98, 0, 70, 70, 70, 70, 622 };
        std::vector<std::uint32_t> const levels{ 60, 45, 15, 60, 3, 12 };
        std::vector<bool> const none(levels.size(), false);
        assert((LoginOrder(levels, none, online, floors, {}, true) == std::vector<std::size_t>{ 2, 4, 0, 1, 3, 5 }));
        Counts const apart{ 70, 69, 70, 70, 70, 70, 581 };
        assert((LoginOrder(levels, none, apart, Floors(1000, 7)) == std::vector<std::size_t>{ 2, 0, 1, 3, 4, 5 }));
    }

    // 1-19 has 147 bots online for a floor of 150, and four new characters wait offline. The list holds the characters
    // already in the world too, ahead of them here: the next login is a waiting one, and a place freed three times
    // takes three. The others keep their order.
    {
        Counts const online{ 147, 0, 105, 105, 377, 437, 329 };
        std::vector<std::uint32_t> levels{ 60, 45 };
        std::vector<bool> inWorld{ false, false };
        for (int i = 0; i < 147; ++i)
        {
            levels.push_back(10);
            inWorld.push_back(true);
        }
        for (int i = 0; i < 4; ++i)
        {
            levels.push_back(1);
            inWorld.push_back(false);
        }
        std::vector<bool> last(levels.size());
        for (std::size_t i = 0; i < levels.size(); ++i)
            last[i] = LoginLast(false, inWorld[i]);
        std::vector<std::size_t> logins;  // as AddRandomBots takes them: those in the world are refused
        for (std::size_t i : LoginOrder(levels, last, online, Floors(1500, 7, true, 10), {}, true))
            if (!inWorld[i])
                logins.push_back(i);
        assert((logins == std::vector<std::size_t>{ 149, 150, 151, 0, 1, 152 }));
        assert(LoginLast(true, false) && !LoginLast(false, false));
    }

    // A server start: 60 characters drawn at a time, none in the world before the tenth draw. The band of 40-49 takes
    // its floor first, not every place of each draw; the level 60 bots, with no floor, have theirs.
    {
        std::vector<std::uint32_t> levels;
        for (int i = 0; i < 600; ++i)
            levels.push_back(45);
        for (int i = 0; i < 1800; ++i)
            levels.insert(levels.begin() + (i * 4) % levels.size(), 60);
        std::vector<bool> chosen(levels.size(), false);
        std::uint32_t taken = 0;
        for (int draw = 0; draw < 10; ++draw)
        {
            Counts online{};
            for (std::size_t i = 0; i < levels.size(); ++i)
                if (LoggingIn(chosen[i], false, false))
                    ++online[BandOf(levels[i], true)];
            int places = 60;
            for (std::size_t i : LoginOrder(levels, chosen, online, Floors(1500, 7, true, 10), {}, true))
                if (places && !chosen[i])
                {
                    chosen[i] = true;
                    taken += levels[i] == 45;
                    --places;
                }
        }
        assert(taken >= 105 && taken < 300);  // 600 without LoggingIn
        assert(!LoggingIn(true, true, false) && !LoggingIn(true, false, true) && !LoggingIn(false, false, false));
    }

    // A login that failed: the bot stays chosen and never loads. It holds its band's place for a while only, then the
    // character that waits is first again.
    {
        std::vector<std::uint32_t> const levels{ 60, 5, 1 };  // offline, the one that failed, a new character
        std::vector<bool> const last{ false, true, false };
        auto first = [&](std::int64_t seconds)
        {
            Counts online{ 149, 0, 105, 105, 105, 105, 931 };
            if (LoggingIn(true, false, false) && LoggingInCounts(seconds))
                ++online[BandOf(5, true)];
            return LoginOrder(levels, last, online, Floors(1500, 7, true, 10), {}, true).front();
        };
        assert(first(0) == 0 && first(LoggingInSeconds - 1) == 0);
        assert(first(LoggingInSeconds) == 2 && first(86400) == 2);
    }

    // The pace follows the number of bots.
    assert(RerollSeconds(1000, 10) == 864 && RerollSeconds(3000, 10) == 288 && RerollSeconds(0, 10) == 86400);
    assert(WantsReroll(3, 3, 100, 864, 864) && !WantsReroll(3, 3, 100, 863, 864));
    assert(!WantsReroll(3, 97, 100, 86400, 864));  // the reserve is enough

    // The places of an account: 21 characters of 50; at most two rerolls; an account already past the limit.
    assert(FreePlaces(21, 0, 50, 0) == 29 && FreePlaces(21, 0, 50, 2) == 2 && FreePlaces(23, 2, 50, 2) == 0);
    assert(FreePlaces(49, 0, 50, 5) == 1 && FreePlaces(50, 0, 50, 0) == 0 && FreePlaces(60, 0, 50, 0) == 0);

    // Who may go offline: each tie alone keeps a bot.
    {
        Ties free;
        free.level = 60;
        free.gear = 800;
        assert(MayRest(free, 0, 0) && MayRest(free, 40, 801) && !MayRest(free, 0, 800));
        for (bool Ties::*tie : { &Ties::busy, &Ties::nearPlayer, &Ties::friendOfPlayer, &Ties::playerGuild,
                                 &Ties::arenaTeam, &Ties::recentLogin, &Ties::recentRaid, &Ties::exalted,
                                 &Ties::topGear })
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

    // A bot at the edge of the best geared stays kept for a day after the last pass it was among them.
    {
        std::int64_t const hour = 3600, start = 1000000;
        std::int64_t last = 0;
        assert(!KeptForGear(799, 800, start, last) && last == 0);
        assert(KeptForGear(800, 800, start, last) && last == start);
        assert(KeptForGear(799, 800, start + 23 * hour, last) && last == start);
        assert(!KeptForGear(799, 800, start + 24 * hour, last));
        assert(!KeptForGear(900, 0, start, last));  // Top60KeepPct 0: none
    }

    // ---- Recycling.
    // The keys: Rerolls on at 1 only, never off a self-found realm; -1 is off everywhere. RecycleRerolls follows it but at 0.
    for (std::int32_t k : { -1, 0, 1 })
        assert(!RerollsOn(k, false) && RerollsOn(k, true) == (k == 1));
    assert(RecycleOn(-1) && RecycleOn(1) && !RecycleOn(0));
    // The limit: -1 is as many as the bots online, never none; 0 none.
    assert(RerollLimit(-1, 3000) == 3000 && RerollLimit(-1, 0) == 1 && RerollLimit(0, 3000) == 0 && RerollLimit(50, 3000) == 50);
    assert(RecyclesPerDay(1000, 10) == 100 && RecyclesPerDay(5, 10) == 1);
    {
        // Nothing known: kept. Each reason to keep one is enough alone.
        assert(!MayRecycle(Recyclable{}, 1000));
        Recyclable plain;
        plain.guid = 7;
        plain.born = true;
        plain.linked = plain.inUse = false;
        plain.level = 60;
        plain.gear = 800;
        plain.played = 400 * 3600;
        plain.at60 = 24 * 3600;
        assert(!MayRecycle(plain, 0) && MayRecycle(plain, 801) && !MayRecycle(plain, 800));  // 0: no line known
        Recyclable r = plain;
        r.born = false;  // a character from before the rerolls
        assert(!MayRecycle(r, 1000));
        (r = plain).linked = true;
        assert(!MayRecycle(r, 1000));
        (r = plain).inUse = true;
        assert(!MayRecycle(r, 1000));
        (r = plain).level = 59;
        assert(!MayRecycle(r, 1000));
        (r = plain).gear = 0;  // its gear could not be read
        assert(!MayRecycle(r, 1000));
        (r = plain).at60 = 24 * 3600 - 1;
        assert(!MayRecycle(r, 1000));

        // The plainest first: the worst geared, the least played, the longest at 60; the others are not in the list.
        Recyclable worse = plain, fresher = plain, older = plain, main = plain, best = plain;
        worse.guid = 1; worse.gear = 700; worse.played = 900 * 3600;
        fresher.guid = 2; fresher.played = 300 * 3600;
        older.guid = 3; older.at60 = 90 * 3600;
        main.guid = 4; main.born = false; main.gear = 100;
        best.guid = 5; best.gear = 1200;
        std::vector<Recyclable> const order = RecycleOrder({ best, plain, main, older, fresher, worse }, 1000);
        std::vector<std::uint32_t> guids;
        for (Recyclable const& o : order)
            guids.push_back(o.guid);
        assert((guids == std::vector<std::uint32_t>{ 1, 2, 3, 7 }));
        assert(RecycleOrder({ main, best }, 1000).empty());
    }
    // Auctions: an epic bound when equipped on sale, or a player on the other side.
    assert(AuctionKeeps(true, false, 4, 2) && AuctionKeeps(true, false, 5, 2));
    assert(!AuctionKeeps(true, false, 3, 2) && !AuctionKeeps(true, false, 4, 0) && !AuctionKeeps(true, false, 4, 1));
    assert(!AuctionKeeps(false, false, 4, 2));
    assert(AuctionKeeps(true, true, 1, 0) && AuctionKeeps(false, true, 1, 0));
    // An auction concluded with a player: SaleProtects decides, also for the ones marked before. Another link holds
    // whatever the key and the order.
    {
        Recyclable sold;
        sold.guid = 1;
        sold.born = true;
        sold.inUse = false;
        sold.level = 60;
        sold.gear = 800;
        sold.at60 = RecycleHoursAt60 * 3600;
        std::uint8_t const sale = TiedAfter(TiedNot, true);
        sold.linked = TiedKeeps(sale, false);
        assert(MayRecycle(sold, 1000));
        sold.linked = TiedKeeps(sale, true);
        assert(!MayRecycle(sold, 1000));
        assert(TiedAfter(sale, true) == TiedBySale && TiedAfter(sale, false) == TiedForGood);
        assert(TiedAfter(TiedNot, false) == TiedForGood && TiedAfter(TiedForGood, true) == TiedForGood);
        for (bool const key : { false, true })
        {
            sold.linked = TiedKeeps(TiedAfter(TiedForGood, true), key);
            assert(!MayRecycle(sold, 1000));
            assert(!TiedKeeps(TiedNot, key) && TiedKeeps(TiedForGood, key) && TiedKeeps(9, key));
        }
        // Under way with a player, or an epic bound when equipped on sale: kept until it ends, whatever the key.
        sold.linked = TiedKeeps(sale, false);
        sold.inUse = AuctionKeeps(true, true, 1, 0);
        assert(!MayRecycle(sold, 1000));
        sold.inUse = AuctionKeeps(false, true, 1, 0);
        assert(!MayRecycle(sold, 1000));
        sold.inUse = AuctionKeeps(true, false, 4, 2);
        assert(!MayRecycle(sold, 1000));
        sold.inUse = AuctionKeeps(true, false, 3, 2);
        assert(MayRecycle(sold, 1000));
    }
    static_assert(RecycleOfflineHours < HibernateHours);
    // A time nobody watched: past the usual delay after a stop, at once after a run with the rerolls off or a lost row.
    assert(!MayHaveMissed(1000, false, 1600) && MayHaveMissed(1000, false, 1601));
    assert(MayHaveMissed(1000, true, 1001) && MayHaveMissed(0, false, 10));
    assert(UnwatchedFrom(1000, false) == 1600 && UnwatchedFrom(1000, true) == 700 && UnwatchedFrom(100, true) == 0 &&
           UnwatchedFrom(0, false) == 0);
    // The keys that delete: a value not understood is off, never the default.
    for (auto const& [text, value, known] : std::initializer_list<std::tuple<char const*, std::int32_t, bool>>{
             { "-1", -1, true }, { "0", 0, true }, { "1", 1, true }, { " 0 ", 0, true }, { "false", 0, false },
             { "no", 0, false }, { "0.0", 0, false }, { "", 0, false }, { "true", 0, false }, { "10", 0, false } })
    {
        std::int32_t v = 7;
        assert(ReadSwitch(text, v) == known && v == value);
    }

    // The ordinary level 60 bots go first, then the band furthest above its floor.
    {
        Counts const floors = Floors(1000, 7, true, 10);
        Counts online{ 0, 0, 80, 70, 200, 70, 580 }, reserve{ 500, 0, 0, 0, 0, 0, 0 }, spare = online;
        assert((PlanPass(online, reserve, spare, floors, 25, true) == Counts{ 0, 0, 0, 0, 0, 0, 25 }));
        assert((PlanPass(online, reserve, spare, floors, 25, false) == Counts{ 0, 0, 0, 0, 25, 0, 0 }));
        spare[CapBand] = 3;  // the others are kept (MayRest)
        assert((PlanPass(online, reserve, spare, floors, 25, true) == Counts{ 0, 0, 0, 0, 22, 0, 3 }));
        assert(PlanPass(online, reserve, Counts{}, floors, 25, true) == Counts{});
    }

    // Realms grown old, 60 % at 60, nobody under 20 and none in reserve; a new character stays under 20 for 50 hours.
    // At 300, 1000 and 3000 bots alike: one new character a pass at most, 1-19 reaches its floor and holds it, the
    // count online never moves and the kept level 60 bots stay.
    for (std::uint32_t target : { 300u, 1000u, 3000u })
    {
        Counts const floors = Floors(target, 7, true, 10);
        std::uint32_t const share = target / 10;
        Counts online{ 0, 0, share, share, share, share, target - 4 * share }, reserve{};
        std::uint32_t const kept60 = target * 3 / 10;
        std::int64_t const every = RerollSeconds(target, RerollsPerDayPct), pass = CheckMinutes * 60;
        std::int64_t last = -every;
        std::vector<std::int64_t> born;  // online under 20, oldest first
        int reachedAt = -1;
        for (int i = 0; i < 12 * 24 * 10; ++i)  // ten days
        {
            std::int64_t const now = i * pass;
            while (!born.empty() && now - born.front() >= 50 * 3600)
            {
                born.erase(born.begin());
                --online[0];
                ++online[2];
            }
            Counts spare = online;
            spare[CapBand] = online[CapBand] - kept60;
            Counts const plan = PlanPass(online, reserve, spare, floors, SwapPerMinute * CheckMinutes, true);
            std::uint32_t logins = 0, total = 0;
            for (std::size_t b = 0; b < Bands; ++b)
            {
                online[b] -= plan[b];
                logins += plan[b];
            }
            assert(logins <= reserve[0]);  // as many come as went
            online[0] += logins;
            reserve[0] -= logins;
            for (; logins; --logins)
                born.push_back(now);
            for (std::uint32_t n : online)
                total += n;
            assert(total == target && online[CapBand] >= kept60);
            if (WantsReroll(online[0], reserve[0], floors[0], now - last, every))
            {
                ++reserve[0];
                last = now;
            }
            if (reachedAt < 0 && online[0] == floors[0])
                reachedAt = i;
            if (reachedAt >= 0)
                assert(online[0] * 10 >= floors[0] * 7);
        }
        assert(reachedAt >= 0);
        std::printf("rerolls: %u bots, 1-19 at its floor after %d hours\n", target, reachedAt / 12);
    }
    // A battleground with a player links nobody; a group, a dungeon's or a raid's, an arena team and the rest do.
    assert(CompanyOf(true, false, true, false) == Company::Battleground);
    assert(!CompanyLinks(CompanyOf(true, false, true, false)));
    assert(CompanyOf(true, false, true, true) == Company::Arena);
    assert(CompanyLinks(CompanyOf(true, false, true, true)));
    assert(CompanyLinks(CompanyOf(true, false, false, false)));  // the battle is not found: kept
    assert(CompanyOf(false, false, false, false) == Company::Group);
    assert(CompanyLinks(CompanyOf(false, false, false, false)));
    assert(CompanyLinks(CompanyOf(false, false, true, false)));  // a group made while one of them is in a battleground
    assert(CompanyOf(false, true, false, false) == Company::Battlefield);
    assert(CompanyLinks(CompanyOf(false, true, false, false)));

    std::printf("coa_world_population_rules: ok\n");
    return 0;
}
