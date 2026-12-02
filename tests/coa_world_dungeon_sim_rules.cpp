#include "CoaWorldDungeonSimRules.h"

#include <cassert>
#include <vector>

using namespace CoaWorldDungeonSimRules;

int main()
{
    // 0: proportional, one a side for every 250 bots online (the user's scale: 500 = 2, 1 000 = 4, 2 000 = 8).
    assert(GroupsPerFaction(0, 500) == 2);
    assert(GroupsPerFaction(0, 1000) == 4);
    assert(GroupsPerFaction(0, 2000) == 8);
    assert(GroupsPerFaction(0, 0) == 1 && GroupsPerFaction(0, 249) == 1 && GroupsPerFaction(0, 749) == 2);
    assert(GroupsPerFaction(0, 100000) == MAX_GROUPS);
    // An edited value stays as it is (at most 10).
    assert(GroupsPerFaction(2, 2000) == 2 && GroupsPerFaction(3, 0) == 3 && GroupsPerFaction(50, 0) == 10);

    // Tiers (02/12): all of level 60, the worst geared member decides; heroic from 55, mythic from 61.
    assert(WornItemLevel(15 * 57) == 57 && WornItemLevel(14 * 57) == 53);  // an empty slot counts 0
    std::vector<TierMember> const normalFull = { { 60, 57 }, { 60, 58 }, { 60, 60 }, { 60, 57 }, { 60, 56 } };
    assert(GroupTier(normalFull, 55, 61) == SIM_HEROIC);
    std::vector<TierMember> oneWeak = normalFull;
    oneWeak[2].wornItemLevel = 48;  // today's level 60 bots: 36 to 50
    assert(GroupTier(oneWeak, 55, 61) == SIM_NORMAL);
    std::vector<TierMember> const heroicFull = { { 60, 61 }, { 60, 62 }, { 60, 61 }, { 60, 64 }, { 60, 61 } };
    assert(GroupTier(heroicFull, 55, 61) == SIM_MYTHIC);
    std::vector<TierMember> oneLow = heroicFull;
    oneLow[0].level = 59;
    assert(GroupTier(oneLow, 55, 61) == SIM_NORMAL);         // a level 59 keeps the group in normal
    assert(GroupTier(heroicFull, 55, 0) == SIM_HEROIC);      // mythic off
    assert(GroupTier(heroicFull, 0, 0) == SIM_NORMAL);       // both off
    assert(GroupTier({}, 55, 61) == SIM_NORMAL);
    assert(TierDurationPct(SIM_NORMAL) == 100 && TierDurationPct(SIM_HEROIC) == 125 && TierDurationPct(SIM_MYTHIC) == 150);
    return 0;
}
