#include "CoaWorldDungeonSimRules.h"

#include <cassert>
#include <vector>

using namespace CoaWorldDungeonSimRules;

int main()
{
    // 0: proportional, one a side for every 250 bots online (500 = 2, 1 000 = 4, 2 000 = 8).
    assert(GroupsPerFaction(0, 500) == 2);
    assert(GroupsPerFaction(0, 1000) == 4);
    assert(GroupsPerFaction(0, 2000) == 8);
    assert(GroupsPerFaction(0, 0) == 1 && GroupsPerFaction(0, 249) == 1 && GroupsPerFaction(0, 749) == 2);
    assert(GroupsPerFaction(0, 100000) == MAX_GROUPS);
    // An edited value stays as it is (at most 10).
    assert(GroupsPerFaction(2, 2000) == 2 && GroupsPerFaction(3, 0) == 3 && GroupsPerFaction(30, 0) == 30 && GroupsPerFaction(50, 0) == 40);

    // Tiers: all of level 60, the worst geared member decides; heroic from 52, mythic from 61.
    assert(WornItemLevel(15 * 57) == 57 && WornItemLevel(14 * 57) == 53);  // an empty slot counts 0
    std::vector<TierMember> const normalFull = { { 60, 57 }, { 60, 58 }, { 60, 60 }, { 60, 57 }, { 60, 56 } };
    assert(GroupTier(normalFull, 52, 61) == SIM_HEROIC);
    std::vector<TierMember> oneWeak = normalFull;
    oneWeak[2].wornItemLevel = 48;  // a member still in leveling gear
    assert(GroupTier(oneWeak, 52, 61) == SIM_NORMAL);
    oneWeak[2].wornItemLevel = 52;  // the threshold itself is enough
    assert(GroupTier(oneWeak, 52, 61) == SIM_HEROIC);
    oneWeak[2].wornItemLevel = 51;
    assert(GroupTier(oneWeak, 52, 61) == SIM_NORMAL);
    std::vector<TierMember> const heroicFull = { { 60, 61 }, { 60, 62 }, { 60, 61 }, { 60, 64 }, { 60, 61 } };
    assert(GroupTier(heroicFull, 52, 61) == SIM_MYTHIC);
    // 3.5.3: mythic by the group's mean (58), the worst member at heroic at least.
    std::vector<TierMember> const mixedGear = { { 60, 61 }, { 60, 55 }, { 60, 58 }, { 60, 60 }, { 60, 57 } };  // mean 58.2
    assert(GroupTier(mixedGear, 52, 58) == SIM_MYTHIC);
    assert(GroupTier(mixedGear, 52, 61) == SIM_HEROIC);  // the former rule: the worst at 55, never mythic
    std::vector<TierMember> weakOne = mixedGear;
    weakOne[1].wornItemLevel = 50;                    // below heroic: normal, whatever the mean
    assert(GroupTier(weakOne, 52, 58) == SIM_NORMAL);
    std::vector<TierMember> const justUnder = { { 60, 58 }, { 60, 58 }, { 60, 58 }, { 60, 58 }, { 60, 57 } };  // 57.8
    assert(GroupTier(justUnder, 52, 58) == SIM_HEROIC);

    // Level 60 groups for 3 runs a day: 550 level 60 online = 550 * 3 * 60 / 7200 = 13.75, so 14; but at most 12 % of
    // them away: 550 * 12 / 100 / 5 = 13 groups. Capped at 20.
    assert(Level60Groups(550, 3, 12) == 13);
    assert(Level60Groups(550, 3, 25) == 14);
    assert(Level60Groups(5000, 12, 25) == 20 && Level60Groups(5000, 12, 50) == 40);
    assert(Level60Groups(0, 3, 12) == 0 && Level60Groups(550, 0, 12) == 0 && Level60Groups(550, 3, 0) == 0);
    assert(Level60Groups(40, 1, 25) == 1);          // 40 * 60 / 7200 = 0.3, so 1; 25 % of 40 = 10 bots, 2 groups
    assert(Level60Groups(40, 3, 12) == 0);          // 12 % of 40 = 4 bots: not a group
    assert(Level60Groups(100000, 6, 25) == MAX_LEVEL60_GROUPS);
    // A mythic group's worst member at most 4 below the threshold: 52 among four at 61 stays heroic.
    std::vector<TierMember> const oneFresh = { { 60, 52 }, { 60, 62 }, { 60, 62 }, { 60, 62 }, { 60, 62 } };  // mean 60
    assert(GroupTier(oneFresh, 52, 58) == SIM_HEROIC);
    std::vector<TierMember> const near = { { 60, 54 }, { 60, 60 }, { 60, 59 }, { 60, 60 }, { 60, 60 } };  // mean 58.6
    assert(GroupTier(near, 52, 58) == SIM_MYTHIC);
    // The pick: fewest runs today, then the best gear band, then the nearest.
    assert(PickBefore({ 0, 18, 500.0f }, { 1, 20, 10.0f }));
    assert(PickBefore({ 1, 20, 500.0f }, { 1, 19, 10.0f }));
    assert(PickBefore({ 1, 20, 10.0f }, { 1, 20, 500.0f }));
    assert(!PickBefore({ 1, 20, 10.0f }, { 1, 20, 10.0f }));
    // Bosses killed: 12 (the default) keeps 4 to 12 of a big dungeon, all of one with 12 or fewer; 0 all of them.
    assert(BossesKilled(12, 12, 5) == 12 && BossesKilled(5, 7, 123) == 5 && BossesKilled(13, 0, 9) == 13);
    for (uint32_t roll = 0; roll < 20; ++roll)
    {
        assert(BossesKilled(22, 12, roll) >= 4 && BossesKilled(22, 12, roll) <= 12);
        assert(BossesKilled(22, 7, roll) >= 4 && BossesKilled(22, 7, roll) <= 7);
    }
    assert(BossesKilled(22, 7, 0) == 4 && BossesKilled(22, 7, 3) == 7 && BossesKilled(22, 12, 8) == 12);
    assert(GearBand(61) == 20 && GearBand(60) == 20 && GearBand(59) == 19 && GearBand(57) == 19);
    std::vector<TierMember> oneLow = heroicFull;
    oneLow[0].level = 59;
    assert(GroupTier(oneLow, 52, 61) == SIM_NORMAL);         // a level 59 keeps the group in normal
    assert(GroupTier(heroicFull, 52, 0) == SIM_HEROIC);      // mythic off
    assert(GroupTier(heroicFull, 0, 0) == SIM_NORMAL);       // both off
    assert(GroupTier({}, 52, 61) == SIM_NORMAL);
    assert(TierDurationPct(SIM_NORMAL) == 100 && TierDurationPct(SIM_HEROIC) == 125 && TierDurationPct(SIM_MYTHIC) == 150);

    // The realm's release stage: a tier not yet open to the players falls to the highest open one.
    assert(ReleasedTier(SIM_MYTHIC, true, true) == SIM_MYTHIC && ReleasedTier(SIM_HEROIC, true, true) == SIM_HEROIC);
    assert(ReleasedTier(SIM_MYTHIC, true, false) == SIM_HEROIC);   // stage 1: heroic open, mythic not yet
    assert(ReleasedTier(SIM_MYTHIC, false, false) == SIM_NORMAL);  // stage 0: neither
    assert(ReleasedTier(SIM_HEROIC, false, false) == SIM_NORMAL);
    assert(ReleasedTier(SIM_NORMAL, false, false) == SIM_NORMAL);

    // The level 60 first: their dungeons when five are free, then the 60 in the group; each part keeps its order.
    assert(!TierFirstWanted(4) && TierFirstWanted(5));
    std::vector<uint32_t> dungeonMax = { 25, 60, 59, 47, 60, 41 };  // shuffled: Deadmines, Strat, BRD, Uldaman, Scholo, RFD
    TierFirst(dungeonMax, [](uint32_t l) { return l; });
    assert((dungeonMax == std::vector<uint32_t>{ 60, 60, 25, 59, 47, 41 }));
    std::vector<uint32_t> none = { 25, 41 };
    TierFirst(none, [](uint32_t l) { return l; });
    assert((none == std::vector<uint32_t>{ 25, 41 }));

    // The group: level 60 only when they fill it with a tank and a healer, else the usual nearest-first pick.
    struct B { uint32_t id; uint32_t level; char role; };  // role: 't' tank, 'h' healer, 'd' other
    auto level = [](B const& b) { return b.level; };
    auto tank = [](B const& b) { return b.role == 't'; };
    auto heal = [](B const& b) { return b.role == 'h'; };
    auto ids = [](std::vector<B> const& g) { std::vector<uint32_t> v; for (B const& b : g) v.push_back(b.id); return v; };
    // Nearest first: a 56 tank, a 58 healer, then six 60 with their own tank and healer.
    std::vector<B> const mixed = { { 1, 56, 't' }, { 2, 58, 'h' }, { 3, 60, 'd' }, { 4, 60, 't' }, { 5, 60, 'd' },
                                   { 6, 60, 'h' }, { 7, 60, 'd' }, { 8, 54, 'd' } };
    assert((ids(PickTierGroup(mixed, level, tank, heal)) == std::vector<uint32_t>{ 4, 6, 3, 5, 7 }));  // all 60
    // The 60 have no healer: the usual pick, nearest first, the 60 not moved ahead.
    std::vector<B> noHealer60 = mixed;
    noHealer60[5].role = 'd';
    assert((ids(PickTierGroup(noHealer60, level, tank, heal)) == std::vector<uint32_t>{ 1, 2, 3, 5, 6 }));
    // Only four 60: the usual pick.
    std::vector<B> const four60 = { { 1, 55, 'd' }, { 2, 60, 't' }, { 3, 60, 'h' }, { 4, 57, 'd' }, { 5, 60, 'd' },
                                    { 6, 60, 'd' }, { 7, 59, 'd' } };
    assert((ids(PickTierGroup(four60, level, tank, heal)) == std::vector<uint32_t>{ 2, 3, 1, 4, 5 }));
    // Not enough for a group: empty.
    assert(PickTierGroup(std::vector<B>{ { 1, 60, 't' }, { 2, 60, 'd' }, { 3, 60, 'd' }, { 4, 60, 'd' } }, level, tank, heal).empty());
    assert(PickRoles(std::vector<B>{ { 1, 60, 't' }, { 2, 60, 'd' }, { 3, 60, 'd' }, { 4, 60, 'd' }, { 5, 60, 'd' } }, tank, heal).empty());
    // A second tank is never taken as one of the three others.
    std::vector<B> const twoTanks = { { 1, 60, 't' }, { 2, 60, 't' }, { 3, 60, 'h' }, { 4, 60, 'd' }, { 5, 60, 'd' }, { 6, 60, 'd' } };
    assert((ids(PickRoles(twoTanks, tank, heal)) == std::vector<uint32_t>{ 1, 3, 4, 5, 6 }));

    // The roll waits for the members back from the portal: all of them, or five minutes into the return.
    assert(!RollNow(0, 5, 1000, 0));                     // nobody back yet
    assert(!RollNow(1, 5, 100, 0) && !RollNow(4, 5, 299, 0));
    assert(RollNow(5, 5, 1, 0));                         // all back
    assert(RollNow(1, 5, 300, 0) && RollNow(3, 5, 1300, 1000));  // late: those back

    // Who gets a piece: an upgrade first, then who can wear it, then anyone; the fewest pieces of the run first.
    using C = LootCandidate;
    assert((LootWinners({ { false, true, 0 }, { true, true, 2 }, { false, false, 0 } }) == std::vector<size_t>{ 1 }));
    assert((LootWinners({ { true, true, 1 }, { true, true, 0 }, { true, true, 0 } }) == std::vector<size_t>{ 1, 2 }));
    // Nobody wants it: who can wear it, fewest first; three epics no longer go to the same bot.
    std::vector<C> nobody = { { false, true, 0 }, { false, false, 0 }, { false, true, 0 }, { false, true, 0 } };
    std::vector<uint32_t> got(nobody.size(), 0);
    for (int piece = 0; piece < 3; ++piece)
    {
        size_t const w = LootWinners(nobody).front();
        assert(nobody[w].canWear);
        ++nobody[w].received;
        ++got[w];
    }
    assert((got == std::vector<uint32_t>{ 1, 0, 1, 1 }));
    // Nobody can wear it (a quest item): anyone, fewest first.
    assert((LootWinners({ { false, false, 1 }, { false, false, 0 } }) == std::vector<size_t>{ 1 }));
    assert(LootWinners({}).empty());
    // A member who never came back (banned, G6): never a winner, at any rank, even with the fewest pieces.
    std::vector<C> absent = { { false, false, 0, false }, { false, false, 3, true }, { false, false, 2, true } };
    assert((LootWinners(absent) == std::vector<size_t>{ 2 }));
    absent[0].wants = absent[0].canWear = true;  // what the roll could not know about him
    assert((LootWinners(absent) == std::vector<size_t>{ 2 }));
    absent[1].canWear = true;
    assert((LootWinners(absent) == std::vector<size_t>{ 1 }));
    std::vector<uint32_t> gotBack(absent.size(), 0);
    for (int piece = 0; piece < 6; ++piece)
    {
        size_t const w = LootWinners(absent).front();
        ++absent[w].received;
        ++gotBack[w];
    }
    assert(gotBack[0] == 0);
    assert(LootWinners({ { true, true, 0, false } }).empty());  // nobody back: nobody (the roll waits for one)

    // Reputation on kill: both factions to everyone, or the first to the Alliance and the second to the Horde.
    assert(OnKillFactionFor(false, false, true) && OnKillFactionFor(false, true, true));
    assert(OnKillFactionFor(false, false, false) && OnKillFactionFor(false, true, false));
    assert(OnKillFactionFor(true, false, true) && !OnKillFactionFor(true, true, true));
    assert(!OnKillFactionFor(true, false, false) && OnKillFactionFor(true, true, false));
    return 0;
}
