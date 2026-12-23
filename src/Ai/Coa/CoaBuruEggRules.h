/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// Buru the Gorger (CoA, Ruins of Ahn'Qiraj, boss_buru_coa.cpp): his chitin takes 90% off every
// hit until three of his eggs have burst within 10 yards of him; it is then open for 30 s, and for good below 20%.
// He runs after one player at a time: that player leads him to an egg, the ranged burst it once he is next to it, from
// afar: whoever stands within 10 yards of the burst is covered in Brood Blood for a minute, and takes one more stack
// of Creeping Plague every 3 s. Plain functions, unit tested (tests/coa_buru_egg_rules.cpp).

#ifndef PLAYERBOTS_COABURUEGGRULES_H
#define PLAYERBOTS_COABURUEGGRULES_H

#include <algorithm>
#include <vector>

namespace CoaBuruEggRules
{
constexpr float EGG_BURST_REACH = 9.0f;    // Buru to the egg: the core asks for 10 yards
constexpr float PREY_BEYOND_EGG = 14.0f;   // the prey stops out of the burst, the egg between it and Buru
constexpr float EGG_SPLASH = 13.0f;        // the burst: 10 yards, and the size of the egg and of the player
constexpr float EGG_STEP_BACK = 15.0f;
constexpr float PREY_ARRIVED = 9.0f;       // Buru this close to the egg: the prey stands still

enum class Order
{
    NONE,
    LEAD,    // prey: to the far side of the egg
    STAND,   // prey: Buru is next to it, stay
    BACK,    // everyone else: out of the burst first
    BURST,   // the ranged, from there: break the egg
    WAIT,    // the melee, from there: nothing, he takes a tenth of a hit
};

// The egg everyone works on: the nearest to Buru, so that each step of his towards it confirms the choice. -1: none.
inline int NearestEgg(std::vector<float> const& toBuru)
{
    if (toBuru.empty())
        return -1;
    return int(std::min_element(toBuru.begin(), toBuru.end()) - toBuru.begin());
}

enum class Role
{
    HEALER,
    MELEE,   // tanks included
    RANGED,
};

constexpr float RANGED_IN_REACH = 50.0f;  // of the egg: farther, nobody counts on them

// Whether this member can burst the egg from afar. Not his prey, who only leads him.
inline bool BurstsFromAfar(bool prey, bool ranged, bool healer, float toEgg)
{
    return !prey && ranged && !healer && toEgg <= RANGED_IN_REACH;
}

// rangedAlive: somebody of the group can burst it from afar. Without one, the melee do it and take the plague.
inline Order Decide(bool armored, bool prey, Role role, bool rangedAlive, float eggToBuru, float eggToBot)
{
    if (!armored)
        return Order::NONE;
    if (prey)
        return eggToBuru > PREY_ARRIVED ? Order::LEAD : Order::STAND;
    if (eggToBuru > EGG_BURST_REACH)
        return Order::NONE;
    if (role == Role::MELEE && !rangedAlive)
        return Order::BURST;
    if (eggToBot < EGG_SPLASH)
        return Order::BACK;
    return role == Role::RANGED ? Order::BURST : role == Role::MELEE ? Order::WAIT : Order::NONE;
}
}  // namespace CoaBuruEggRules

#endif
