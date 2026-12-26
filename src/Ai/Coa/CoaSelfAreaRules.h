/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COASELFAREARULES_H
#define PLAYERBOTS_COASELFAREARULES_H

#include <cstdint>

// Area spells of range "Self Only" (AiPlayerbot.CoaCombat.SelfAreaSpells.Enable). No game state, for the test.
namespace CoaSelfAreaRules
{
    // Hurt allies around the caster that make a wave worth its heal alone, with no enemy in its reach.
    inline constexpr std::uint32_t MIN_HURT_ALLIES = 3;

    // `strikesArea`: an effect reaches units in an area; a summon of that range (Spectral Scythe) does not, and stays
    // as before. `needsSpot`: an effect needs a spot. `needsUnit`: the spell is aimed at a unit. `clientPicksSpot`:
    // a player clicks the ground for it.
    inline bool LandsOnCaster(bool selfOnly, bool strikesArea, bool needsSpot, bool needsUnit, bool clientPicksSpot)
    {
        return selfOnly && strikesArea && needsSpot && !needsUnit && !clientPicksSpot;
    }

    // `distance` between the middles, `size` the reach of a creature, 0 for a player or its pet, as the core counts it.
    inline bool Reaches(float distance, float size, float radius)
    {
        return radius > 0.0f && distance <= radius + size;
    }

    inline bool WorthCasting(bool reachesTarget, std::uint32_t hurtAllies)
    {
        return reachesTarget || hurtAllies >= MIN_HURT_ALLIES;
    }
}

#endif
