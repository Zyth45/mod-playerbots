/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_MANASTORM_ZONES_RULE_H
#define PLAYERBOTS_COA_MANASTORM_ZONES_RULE_H

#include <cstdint>

// The ground effects of the Manastorm affixes. Each one is marked by an unselectable helper creature, on whatever map
// the floor is played: the marker's place is the effect's. The pure half, read by the standalone test.
namespace CoaManastormZonesRule
{
    struct Zone
    {
        std::uint32_t entry;
        float hit;      // radius of the effect (Spell.dbc)
        bool manaOnly;  // it only takes mana: the others stay in the fight
    };

    inline constexpr Zone ZONES[] = {
        {663025, 6.0f, false},  // Meteor: 93317 marks the spot, 93319 lands on it after 3 s, 6 yd
        {663028, 9.0f, true},   // Mana Bomb: at 4 s 93365 burns half the mana, 93489 drains more for 5 s, 9 yd
        {663029, 10.0f, false}, // Vortex: at 3.9 s 93419 pulls and throws up everyone within 10 yd. The whirl it leaves
                                // (93420, 3.5 yd, 20 s) is a damage area, already avoided
        {80914, 1.0f, false},   // Fungal: a mushroom (93379), Toxic Spores within 1 yd for 8 s
        {80913, 1.0f, false},   // Bone Storm: it walks after the nearest player, 93370 within 1 yd every half second
        {80925, 1.0f, false},   // Cold Snap: the frost its wisp leaves behind, 93449 within 1 yd, and a slow
    };

    inline Zone const* Find(std::uint32_t entry)
    {
        for (Zone const& zone : ZONES)
            if (zone.entry == entry)
                return &zone;
        return nullptr;
    }

    inline bool Concerns(Zone const& zone, bool usesMana) { return usesMana || !zone.manaOnly; }

    // In the terms of the ground hazards guard (CoaHazardRegistry.h). The body adds to the effect's radius, hence one
    // yard; the bot leaves from a yard further, and aims two yards past that.
    inline constexpr float BODY = 1.0f;
    inline constexpr float HOLD = 1.0f;
    inline constexpr float SLACK = 3.0f;
    inline constexpr float HEIGHT = 8.0f;
}

#endif
