/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_WORLD_GHOST_RULES_H
#define COA_WORLD_GHOST_RULES_H

#include <cstdint>

// When a ghost standing at its graveyard rises there. No game types here: tests/coa_world_ghost_rules.cpp.
//
// The spirit healer was looked for among the NPCs in line of sight. At Auberdine, Aldrassil and Kargathia a statue or a
// fountain stands between the graveyard's point and its healer: a bot sent there never rose, and after three days the
// core removes the corpse, which closed the other ways back too.
namespace CoaWorldGhost
{
    // A ghost still at a graveyard without a spirit healer in reach this long after its death rises anyway.
    constexpr int64_t NO_HEALER_SECONDS = 15 * 60;

    // A ghost with no corpse on its own map: nothing to walk back to there. Released out of a dungeon with its group, it
    // waits to go back in, even when the entrance refuses it for now (a boss fight): risen outside, it would be lost to
    // its group.
    inline bool NothingToWalkBackTo(bool corpseHere, bool corpseInDungeon, bool grouped)
    {
        return !corpseHere && !(corpseInDungeon && grouped);
    }

    // healer: a spirit healer within reach, seen or not. hasCorpse: its corpse is on this map. The two last resorts (no
    // corpse, no healer) are for random bots only: a player's alt without a corpse rises at its next login (the core).
    inline bool RisesAtGraveyard(bool healer, bool hasCorpse, bool randomBot, int64_t deadSeconds)
    {
        if (healer && hasCorpse)
            return true;
        if (!randomBot)
            return false;
        return !hasCorpse || deadSeconds >= NO_HEALER_SECONDS;
    }
}

#endif
