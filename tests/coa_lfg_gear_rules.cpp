// Unit test of CoaLfgGearRules.h: an under-geared random bot does not queue as tank or healer.
#include "CoaLfgGearRules.h"

#include <cassert>
#include <cstdio>

using namespace CoaLfgGearRules;

int main()
{
    // The tank of the Dungeon Finder issue (22/12): level 31, an axe and nothing else.
    assert(!MayTankOrHeal(31, 1, 3));
    assert(!MayTankOrHeal(31, 0, 3));
    // Two pieces are still too few, three are enough.
    assert(!MayTankOrHeal(31, 2, 3) && MayTankOrHeal(31, 3, 3));
    // The least geared random bot measured on the showcase realms: 7 armor pieces and a weapon.
    for (uint32_t level = MIN_LEVEL; level <= 80; ++level)
        assert(MayTankOrHeal(level, 8, 3));
    // A fully geared bot.
    assert(MayTankOrHeal(60, COUNTED_PIECES, 3));
    // Under level 10 the starting outfit is enough.
    assert(MayTankOrHeal(9, 0, 3) && MayTankOrHeal(1, 0, 3));
    assert(!MayTankOrHeal(10, 0, 3));
    // 0 turns the check off.
    assert(MayTankOrHeal(31, 0, 0) && MayTankOrHeal(60, 0, 0));

    std::puts("coa_lfg_gear_rules: OK");
    return 0;
}
