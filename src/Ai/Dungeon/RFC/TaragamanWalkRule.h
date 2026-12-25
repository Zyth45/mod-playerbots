/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_TARAGAMAN_WALK_RULE_H
#define PLAYERBOTS_TARAGAMAN_WALK_RULE_H

#include <cmath>

// Whether a walk to cover stays on the rock of Taragaman's room, which slopes from -18.7 at the boss to -25.2 at the
// east door, ten yards above the lava. No game type here, so tests/coa_taragaman_walk.cpp checks it on its own.
namespace TaragamanWalkRule
{
    // The walk is sampled this often (yards).
    inline constexpr float STEP = 1.0f;
    // The ground may rise or fall by this much from one sample to the next: a slope passes, a ledge does not. It is
    // never measured from the bot's own height: 30 yd down the east slope, every spot by the boss read as a ledge.
    inline constexpr float MAX_STEP_HEIGHT = 1.25f;

    struct Sample
    {
        bool ground = false;  // some floor was found
        float z = 0.0f;       // its height, without the summoned rock
        bool lava = false;    // lava or slime over it
    };

    inline bool StepIsSafe(float previousZ, Sample const& sample)
    {
        return sample.ground && !sample.lava && std::fabs(sample.z - previousZ) <= MAX_STEP_HEIGHT;
    }

    // `sampleAt(i, previousZ)` reads the i-th sample; the height before it tells which of two floors is meant.
    template <class SampleAt>
    bool WalkIsSafe(float startZ, int count, SampleAt&& sampleAt)
    {
        float previousZ = startZ;
        for (int i = 0; i < count; ++i)
        {
            Sample const sample = sampleAt(i, previousZ);
            if (!StepIsSafe(previousZ, sample))
                return false;
            previousZ = sample.z;
        }
        return count > 0;
    }
}

#endif
