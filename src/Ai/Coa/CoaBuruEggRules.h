/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// Buru the Gorger (CoA, Ruins of Ahn'Qiraj, boss_buru_coa.cpp): his chitin takes 90% off every
// hit until three of his eggs have burst within 10 yards of him; it is then open for 30 s, and for good below 20%.
// He runs after one player at a time: that player leads him to an egg, the others burst it once he is next to it. Plain
// functions, unit tested (tests/coa_buru_egg_rules.cpp).

#ifndef PLAYERBOTS_COABURUEGGRULES_H
#define PLAYERBOTS_COABURUEGGRULES_H

#include <algorithm>
#include <vector>

namespace CoaBuruEggRules
{
constexpr float EGG_BURST_REACH = 9.0f;    // Buru to the egg: the core asks for 10 yards
constexpr float PREY_BEYOND_EGG = 12.0f;   // the prey stops out of the burst (10 yards), the egg between it and Buru
constexpr float PREY_ARRIVED = 8.0f;       // Buru this close to the egg: the prey stands still

enum class Order
{
    NONE,
    LEAD,    // prey: to the far side of the egg
    STAND,   // prey: Buru is next to it, stay
    BURST,   // everyone else: break the egg
};

// The egg everyone works on: the nearest to Buru, so that each step of his towards it confirms the choice. -1: none.
inline int NearestEgg(std::vector<float> const& toBuru)
{
    if (toBuru.empty())
        return -1;
    return int(std::min_element(toBuru.begin(), toBuru.end()) - toBuru.begin());
}

inline Order Decide(bool armored, bool prey, bool healer, float eggToBuru)
{
    if (!armored)
        return Order::NONE;
    if (prey)
        return eggToBuru > PREY_ARRIVED ? Order::LEAD : Order::STAND;
    return !healer && eggToBuru <= EGG_BURST_REACH ? Order::BURST : Order::NONE;
}
}  // namespace CoaBuruEggRules

#endif
