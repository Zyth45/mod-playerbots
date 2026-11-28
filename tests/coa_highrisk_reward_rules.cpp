// CoA 3.4 (issue #63): the High-Risk reward's pure rules (CoaHighRiskRewardRules.h).
#include "CoaHighRiskRewardRules.h"

#include <cassert>
#include <cstdio>

using namespace CoaHighRiskRewardRules;

static Kill Good()
{
    Kill k;
    k.victimIsBot = true;
    k.victimHighRisk = true;
    k.openWorld = true;
    k.victimLevel = 60;
    k.killerGrayLevel = 49;
    return k;
}

int main()
{
    // Who is paid.
    assert(Rewarded(Good()));
    Kill k = Good(); k.killerIsBot = true;       assert(!Rewarded(k));
    k = Good(); k.victimIsBot = false;           assert(!Rewarded(k));  // a real player: the core's chest
    k = Good(); k.victimHighRisk = false;        assert(!Rewarded(k));
    k = Good(); k.openWorld = false;             assert(!Rewarded(k));
    k = Good(); k.sameTeam = true;               assert(!Rewarded(k));
    k = Good(); k.sameAccount = true;            assert(!Rewarded(k));  // its own bots
    k = Good(); k.killerIsMaster = true;         assert(!Rewarded(k));
    k = Good(); k.sameGroup = true;              assert(!Rewarded(k));
    k = Good(); k.victimLevel = 14;  k.killerGrayLevel = 0; assert(!Rewarded(k));  // below High-Risk
    k = Good(); k.victimLevel = 49;              assert(!Rewarded(k));  // grey to the killer

    Settings s;  // 10 kills, 100c per level, 30 min
    // Amount by level: one creature's gold, within level x 100c a day.
    Daily d = Today(Daily{}, 100);
    assert(Copper(150, 60, d, s) == 150);
    assert(Copper(9000, 60, d, s) == 6000);           // one kill never above the day's ceiling
    assert(Copper(9000, 20, d, s) == 2000);
    d.copper = 5900;
    assert(Copper(150, 60, d, s) == 100);             // what is left today
    d.copper = 6000;
    assert(Copper(150, 60, d, s) == 0);

    // The kill cap.
    d = Today(Daily{}, 100);
    for (int i = 0; i < 10; ++i)
    {
        uint32_t const c = Copper(100, 60, d, s);
        assert(c == 100);
        d = Pay(d, c);
    }
    assert(d.kills == 10 && d.copper == 1000);
    assert(Copper(100, 60, d, s) == 0);               // the 11th pays nothing

    // A relog or a restart: the day read back from the database keeps the cap; a new day starts again.
    Daily const stored{d.day, d.kills, d.copper};
    assert(Copper(100, 60, Today(stored, 100), s) == 0);
    assert(Today(stored, 101).kills == 0 && Today(stored, 101).copper == 0);
    assert(Copper(100, 60, Today(stored, 101), s) == 100);
    assert(DayOf(86399) == 0 && DayOf(86400) == 1);

    // The same bot again soon pays nothing.
    assert(Recent(1000, 1000 + 1799, 1800));
    assert(!Recent(1000, 1000 + 1800, 1800));
    assert(!Recent(0, 500, 1800));                    // never paid

    // Gold by level: normal creatures only, a level without one takes the level below.
    std::vector<CreatureGold> cr = {{10, 12, 0, 100, 300}, {10, 10, 0, 300, 500}, {11, 11, 1, 9999, 9999},
                                    {12, 12, 0, 0, 0}};
    std::vector<uint32_t> g = GoldByLevel(cr, 14);
    assert(g[9] == 0 && g[10] == 300 && g[11] == 200 && g[12] == 200 && g[14] == 200);

    // The item: grey junk of the original game, never gear.
    std::vector<ItemInfo> it = {
        {4000, 0, 15, 0, 60, 50, false},   // junk 60
        {4001, 0, 15, 0, 30, 50, false},   // junk 30
        {4002, 0, 4, 1, 60, 50, false},    // grey armour: gear
        {4003, 0, 2, 7, 60, 50, false},    // grey weapon: gear
        {4004, 2, 15, 0, 60, 50, false},   // green
        {4005, 0, 15, 0, 60, 0, false},    // no sell price
        {4006, 0, 15, 0, 60, 50, true},    // quest or unique
        {30000, 0, 15, 0, 60, 50, false},  // later expansion
    };
    std::vector<uint32_t> j = JunkFor(it, 60, 2);
    assert(j.size() == 1 && j[0] == 4000);
    j = JunkFor(it, 45, 2);                            // none close: the nearest
    assert(j.size() == 2);
    for (ItemInfo const& i : it)
        if (i.itemClass != 15)
            assert(!Junk(i));

    std::puts("coa_highrisk_reward_rules: OK");
    return 0;
}
