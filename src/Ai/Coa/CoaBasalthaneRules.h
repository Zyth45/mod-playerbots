/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// Basalthane (CoA, Onyxia's Lair, core: Custom/spell_basalthane.cpp). Molten Bloods walk to him, one every 8 to 16 s:
// one that reaches him explodes over the whole room and makes him stronger. Flash Burn adds a stack to the whole raid
// every 15 s, and only goes away when his Annihilation Strike shatters one of the three pillars, 6 yards from him at
// most. The strike also leaves 25% less armor and fire resistance a stack on his tank, for 30 s. Plain functions, unit
// tested (tests/coa_basalthane_rules.cpp).

#ifndef PLAYERBOTS_COABASALTHANERULES_H
#define PLAYERBOTS_COABASALTHANERULES_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace CoaBasalthaneRules
{
constexpr float OOZE_CLOSE = 25.0f;           // yards to him, some 8 s of its walk
constexpr float PILLAR_NEAR = 4.0f;           // he stands this close: the next strike shatters it (the core asks for 6)
constexpr float TANK_AT_PILLAR = 4.0f;        // where his tank stands, beside the pillar
constexpr uint32_t FLASH_BURN_PILLAR = 4;     // stacks worth a pillar
constexpr uint32_t FLASH_BURN_VOLATILE = 6;   // stacks worth the Volatile Pillar and its thirty Molten Bloods
constexpr uint32_t STRIKE_SWAP = 2;           // stacks of the strike on the tank that call the other one

// The Molten Blood to kill: the nearest to him. -1: none.
inline int OozeToKill(std::vector<float> const& toBoss)
{
    if (toBoss.empty())
        return -1;
    return int(std::min_element(toBoss.begin(), toBoss.end()) - toBoss.begin());
}

// The ranged always go for it; the melee, who walk away from him for it, when it is close or not alone.
inline bool KillsOoze(bool tank, bool healer, bool ranged, size_t oozes, float oozeToBoss)
{
    if (tank || healer || !oozes)
        return false;
    return ranged || oozes >= 2 || oozeToBoss <= OOZE_CLOSE;
}

enum Pillar : uint8_t  // in the order they are spent
{
    PILLAR_SEARING = 0,
    PILLAR_CRUMBLING = 1,  // six Molten Bloods
    PILLAR_VOLATILE = 2,   // thirty
};

// The pillar his tank takes him to, an index into `standing`, or -1.
inline int PillarToBreak(uint32_t flashBurn, std::vector<Pillar> const& standing)
{
    int best = -1;
    for (size_t i = 0; i < standing.size(); ++i)
        if (flashBurn >= (standing[i] == PILLAR_VOLATILE ? FLASH_BURN_VOLATILE : FLASH_BURN_PILLAR) &&
            (best < 0 || standing[i] < standing[best]))
            best = int(i);
    return best;
}

// Whether a tank with `mine` stacks of the strike takes him from one with `his`.
inline bool TakesOver(uint32_t his, uint32_t mine) { return his >= STRIKE_SWAP && !mine; }

// Whether a tank may taunt him: not while another one holds him and the strikes have not left its own armor. The main
// tank of the raid would take him straight back.
inline bool MayTaunt(bool otherTankHolds, uint32_t mine) { return !otherTankHolds || !mine; }
}  // namespace CoaBasalthaneRules

#endif
