/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_TARAGAMAN_WALK_RULE_H
#define PLAYERBOTS_TARAGAMAN_WALK_RULE_H

#include <cmath>
#include <utility>
#include <vector>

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

    // The walk must also end on the floor of the spot (`endZ`), not on another one below it.
    // `sampleAt(i, previousZ)` reads the i-th sample; the height before it tells which of two floors is meant.
    template <class SampleAt>
    bool WalkIsSafe(float startZ, float endZ, int count, SampleAt&& sampleAt)
    {
        float previousZ = startZ;
        for (int i = 0; i < count; ++i)
        {
            Sample const sample = sampleAt(i, previousZ);
            if (!StepIsSafe(previousZ, sample))
                return false;
            previousZ = sample.z;
        }
        return std::fabs(previousZ - endZ) <= MAX_STEP_HEIGHT;
    }

    // A bot this close to its spot, seen from above, has arrived.
    inline constexpr float ARRIVED = 0.3f;
    // Around a spot that failed, no other one is tried this close.
    inline constexpr float SPOT_FAILED_AROUND = 0.45f;

    enum class Arrival
    {
        Walk,     // still to go
        Stay,     // hidden there, on its way to a stop, or waiting for the rock to rise
        Exposed   // stopped there in plain sight: on top of the rock, for example
    };

    inline Arrival JudgeArrival(float distance2d, bool moving, bool rockUp, bool hidden)
    {
        if (distance2d > ARRIVED)
            return Arrival::Walk;
        return moving || !rockUp || hidden ? Arrival::Stay : Arrival::Exposed;
    }

    inline bool SpotFailed(float x, float y, std::vector<std::pair<float, float>> const& failed)
    {
        for (auto const& [failedX, failedY] : failed)
            if (std::hypot(x - failedX, y - failedY) < SPOT_FAILED_AROUND)
                return true;
        return false;
    }
}

#endif
