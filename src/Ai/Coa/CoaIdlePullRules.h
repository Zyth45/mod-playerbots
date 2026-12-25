/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAIDLEPULLRULES_H
#define PLAYERBOTS_COAIDLEPULLRULES_H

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
}

#endif
