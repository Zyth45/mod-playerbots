#include "CoaTankStandRules.h"

#undef NDEBUG
#include <cassert>
#include <iostream>

// The auras are those of the client's Spell.dbc.
int main()
{
    using namespace CoaTankStand;

    // Illidan's Guile (Felsworn, 806109): immune to everything 8 s; its aura 807235 stuns.
    assert(AuraDropsBoss(39, 0x7f, 8000));
    assert(AuraDropsBoss(12, 0, 8000));
    // Burrow (Venomancer, 806154): stunned and immune 8 s. Liquify (Bloodmage, 806310): immune to all damage 6 s.
    assert(AuraDropsBoss(12, 0, 8000) && AuraDropsBoss(40, 0x7f, 6000));
    // Witching Shroud (Witch Hunter, 805770): stealth 3 s. Twisted Seal (Cultist, 525065): pacified and silenced 5 s.
    assert(AuraDropsBoss(16, 0, 3000) && AuraDropsBoss(60, 0, 5000));

    // Limbo (Reaper, 800845), and the Shroud's own immunity: magic alone, the boss keeps hitting the tank.
    assert(!AuraDropsBoss(39, 0x7e, 6000));
    // Skulk (Venomancer, 800843): a stealth with no end.
    assert(!AuraDropsBoss(16, 0, -1));
    // Plain defences: damage taken 87, absorb 69, parry 47, dodge 49, block 51, health 34.
    for (std::uint32_t aura : {87u, 69u, 47u, 49u, 51u, 34u})
        assert(!AuraDropsBoss(aura, 0x7f, 8000));

    // A tank with a living ally holds it back; alone, or the last one alive, it may use it. So may any other role.
    assert(HoldsBack(true, false, true));
    assert(!HoldsBack(true, false, false));
    assert(!HoldsBack(false, false, true));
    assert(!HoldsBack(true, true, true));

    std::cout << "coa_tank_stand_rules: ok\n";
    return 0;
}
