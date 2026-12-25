#include "CoaTankStandRules.h"

#undef NDEBUG
#include <cassert>
#include <iostream>

namespace
{
struct Effect
{
    std::uint32_t effect;  // 0: no effect
    std::uint32_t aura;
    std::int32_t misc;
    std::uint32_t target;
};

struct Spell
{
    Effect effects[3];
    std::int32_t durationMs;
};

bool Drops(Spell const& spell)
{
    for (Effect const& e : spell.effects)
        if (CoaTankStand::EffectDropsBoss(e.effect, e.aura, e.misc, e.target, spell.durationMs))
            return true;
    return false;
}

// What both ways of casting ask, the class kit and the rotation lines.
bool MayCast(Spell const& spell, bool tank, bool battleground, bool ally)
{
    return !(Drops(spell) && CoaTankStand::HoldsBack(tank, battleground, ally));
}

// Rows of the client's Spell.dbc: effect, aura, misc value, target.
Spell const guile = {{{6, 106, 0, 1}, {6, 39, 0x7f, 1}, {183, 4, 0, 1}}, 8000};     // 806109, Felsworn
Spell const burrow = {{{6, 12, 0, 1}, {6, 39, 0x7f, 1}, {6, 23, 0, 1}}, 8000};      // 806154, Venomancer
Spell const isolate = {{{6, 10, 0x7f, 21}, {6, 103, 0, 21}, {79, 0, 0, 21}}, 10000};  // 800368, Cultist
// 805770, Witch Hunter, as the core leaves it at load: the proc a dummy, the third effect gone.
Spell const shroud = {{{6, 4, 0, 1}, {6, 16, 0, 1}, {0, 0, 0, 0}}, 3000};
Spell const liquify = {{{6, 263, 0, 1}, {6, 40, 0x7f, 1}, {6, 33, 0, 1}}, 6000};    // 806310, Bloodmage
Spell const twistedSeal = {{{6, 287, 0, 1}, {6, 42, 0, 1}, {6, 60, 0, 1}}, 5000};   // 525065, Cultist
Spell const deathDraught = {{{6, 66, 0, 1}, {0, 0, 0, 0}, {0, 0, 0, 0}}, 300000};   // the feign death of 602220
Spell const limbo = {{{3, 0, 0, 1}, {137, 0, 6, 1}, {6, 39, 0x7e, 1}}, 6000};       // 800845, Reaper: magic alone
Spell const pressTheAttack = {{{6, 51, 0, 1}, {6, 263, 0, 1}, {6, 23, 0, 1}}, 5000};  // 801219, Guardian
}

int main()
{
    for (Spell const& spell : {guile, burrow, isolate, shroud, liquify, twistedSeal, deathDraught})
    {
        assert(Drops(spell));
        // A tank with a living ally holds it back; alone or last alive it may use it, as may any other role, and in a
        // battleground.
        assert(!MayCast(spell, true, false, true));
        assert(MayCast(spell, true, false, false));
        assert(MayCast(spell, false, false, true));
        assert(MayCast(spell, true, true, true));
    }
    // The tank stays on the boss with these.
    for (Spell const& spell : {limbo, pressTheAttack})
        assert(!Drops(spell) && MayCast(spell, true, false, true));

    // Skulk (Venomancer, 800843): a stealth with no end, taken out of combat.
    assert(!CoaTankStand::AuraDropsBoss(16, 0, -1));
    // A stun or a sanctuary aimed at an enemy is no loss for the tank.
    assert(!CoaTankStand::EffectDropsBoss(6, 12, 0, 6, 8000) && !CoaTankStand::EffectDropsBoss(79, 0, 0, 6, 8000));
    // Plain defences: damage taken 87, absorb 69, parry 47, dodge 49, block 51, health 34.
    for (std::uint32_t aura : {87u, 69u, 47u, 49u, 51u, 34u})
        assert(!CoaTankStand::AuraDropsBoss(aura, 0x7f, 8000));

    std::cout << "coa_tank_stand_rules: ok\n";
    return 0;
}
