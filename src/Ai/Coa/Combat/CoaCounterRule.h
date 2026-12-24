/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_COUNTER_RULE_H
#define PLAYERBOTS_COA_COUNTER_RULE_H

#include <cstdint>

// A creature that answers each melee special with a strike of its own, for as long as it carries an aura. The pure
// half, read by the standalone test. White hits are not answered (the aura procs on melee spells only, Spell.dbc
// procFlags 32), so the melee bots stay on it and only hold their specials.
namespace CoaCounterRule
{
    struct Row
    {
        std::uint32_t mapId;
        std::uint32_t entry;
        std::uint32_t aura;
        std::uint8_t fromDifficulty;  // 0 normal, 1 heroic, 2 mythic: below it the answer costs less than the pause
    };

    inline constexpr Row ROWS[] = {
        // Mr. Smite's Retaliation, 10 s: 31% of his weapon damage for each special. He hits for x2.45 in normal, x17.6
        // in heroic and x37.9 in mythic (creature_template 646, 100646, 200646).
        {36, 646, 2102577, 1},
    };

    inline Row const* Find(std::uint32_t mapId, std::uint32_t entry, std::uint8_t difficulty)
    {
        for (Row const& r : ROWS)
            if (r.mapId == mapId && r.entry == entry && difficulty >= r.fromDifficulty)
                return &r;
        return nullptr;
    }

    // The tank goes on: it needs its threat, and he is its job.
    inline bool Holds(bool meleeSpell, bool tank, bool carriesAura) { return meleeSpell && !tank && carriesAura; }
}

#endif
