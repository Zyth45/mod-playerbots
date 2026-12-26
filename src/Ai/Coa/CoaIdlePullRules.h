/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAIDLEPULLRULES_H
#define PLAYERBOTS_COAIDLEPULLRULES_H

#include <algorithm>
#include <cstddef>
#include <vector>

// Which creatures an enemy area spell would pull (AiPlayerbot.CoaAoeNoIdlePull). No game state, for the test.
namespace CoaIdlePullRules
{
    // Yards added around a dispel that also strikes enemies: a patrol walks a little during its cast time.
    inline constexpr float DISPEL_MARGIN = 3.0f;

    // `dx`, `dy`, `dz`: from the middle of the area to the creature. Heights count and sight does not: Continuum
    // Restoration ignores it, and woke Jandice Barov through the floor of the corridor above her.
    inline bool WouldPull(bool alive, bool fighting, float dx, float dy, float dz, float size, float radius,
                          float margin)
    {
        float const reach = radius + margin + size;
        return alive && !fighting && dx * dx + dy * dy + dz * dz <= reach * reach;
    }

    // Whether areas that stay on the ground are held (AiPlayerbot.CoaCombat.AreaSpellsHoldIdle): in dungeons of five
    // only. A raid fights long beside creatures at rest, and nothing limits how long a spell is held.
    inline bool HoldsGroundAreas(bool enabled, bool dungeon, bool raid)
    {
        return enabled && dungeon && !raid;
    }

    // How far from its middle an area that stays on the ground is watched for a patrol, in yards.
    inline constexpr float PATROL_REACH = 30.0f;

    // Yards a creature at rest may walk into an area that stays `seconds` on the ground: none when it stands still or
    // the area strikes once. `radius` + the walk stops at PATROL_REACH: a longer round rarely heads straight for it.
    inline float PatrolWalk(bool patrols, float speed, float seconds, float radius)
    {
        if (!patrols || speed <= 0.0f || seconds <= 0.0f)
            return 0.0f;

        return std::clamp(speed * seconds, 0.0f, std::max(PATROL_REACH - radius, 0.0f));
    }

    // What became of one dispel tried on one member.
    enum class Tried
    {
        Cast,
        No,    // nothing to take off, out of reach, on cooldown: as before
        Held   // it would wake a sleeper there, and perhaps not around the next member
    };

    // The dispels, member by member. A spell held on one member is still tried on the others: only a round that casts
    // nothing sets it aside, or a sleeper near one member kept it from all of them.
    template <typename Members, typename Spells, typename TryOne, typename SetAside>
    bool DispelFirstClear(Members const& members, Spells const& spells, TryOne tryOne, SetAside setAside)
    {
        std::vector<bool> held(spells.size(), false);
        for (auto const& member : members)
            for (std::size_t i = 0; i < spells.size(); ++i)
            {
                Tried const tried = tryOne(member, spells[i]);
                if (tried == Tried::Cast)
                    return true;
                if (tried == Tried::Held)
                    held[i] = true;
            }
        for (std::size_t i = 0; i < spells.size(); ++i)
            if (held[i])
                setAside(spells[i]);
        return false;
    }
}

#endif
