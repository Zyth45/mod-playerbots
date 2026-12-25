/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_RETREAT_PULL_GUARD_RULE_H
#define COA_RETREAT_PULL_GUARD_RULE_H

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

// The retreat pull guard (FleeAction -> MovementAction::MoveAway), with AiPlayerbot.CoaLive.RetreatPullGuard.
// A grouped healer or damage dealer backing away from its target picked the first step the ground allowed, even one
// whose straight path ran through the aggro radius of an idle pack: it pulled a second pack while kiting the first.
// Each candidate step is now checked against the idle hostile mobs around; a step that crosses one's aggro sphere is
// put aside. When every step is put aside, the bot still moves: it takes the step that reaches least deep into the
// aggro spheres, since standing still leaves a ranged bot in melee. Idea from prosbloom225.
namespace CoaRetreatPullGuardRule
{
    // Largest aggro radius the core can give: Creature::GetAggroRange clamps to MAX_AGGRO_RADIUS (45 yd, a mob 25
    // levels above the bot), times RATE_CREATURE_AGGRO, which is 1 on CoA.
    constexpr float MAX_AGGRO_YARDS = 45.0f;

    // The idle mobs are searched at most once per this many ms per bot (several flee calls in a row reuse them),
    // and again when the bot has moved more than CACHE_MOVED_YARDS since the search.
    constexpr uint32_t CACHE_MS = 500;
    constexpr float CACHE_MOVED_YARDS = 5.0f;

    // A mob whose aggro sphere the step can reach lies within the step's length plus that sphere's radius: nothing
    // farther can matter, so the grid search stops there instead of at the visibility range.
    inline float SearchRadius(float stepYards)
    {
        return (stepYards > 0.0f ? stepYards : 0.0f) + MAX_AGGRO_YARDS;
    }

    struct Hazard
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;  // the mob's position (map coordinates)
        float radius = 0.0f;                  // its aggro radius against the bot

        // How deep the straight step from s to e reaches into this mob's aggro sphere (0: the step stays clear).
        // Only the part of the step that comes closer to the mob counts: a mob behind the start never blocks.
        float Depth(float sx, float sy, float sz, float ex, float ey, float ez) const
        {
            float const dx = ex - sx, dy = ey - sy, dz = ez - sz;
            float const hx = x - sx, hy = y - sy, hz = z - sz;
            float const lengthSq = dx * dx + dy * dy + dz * dz;
            float const projection = hx * dx + hy * dy + hz * dz;
            if (radius <= 0.0f || lengthSq <= 0.0f || projection <= 0.0f)
                return 0.0f;

            float const t = projection < lengthSq ? projection / lengthSq : 1.0f;
            float const ax = hx - t * dx, ay = hy - t * dy, az = hz - t * dz;
            float const closestSq = ax * ax + ay * ay + az * az;
            if (closestSq >= radius * radius)
                return 0.0f;

            return radius - std::sqrt(closestSq);
        }
    };

    // Whether a step ends over a ledge or on the floor below: steeper than 45 degrees down.
    inline bool GoesOverLedge(float fromZ, float toZ, float walk) { return fromZ - toZ > walk; }

    // The step's penalty: the sum of its depths into every hazard (0: the step is free).
    inline float StepPenalty(std::vector<Hazard> const& hazards, float sx, float sy, float sz, float ex, float ey,
                             float ez)
    {
        float penalty = 0.0f;
        for (Hazard const& hazard : hazards)
            penalty += hazard.Depth(sx, sy, sz, ex, ey, ez);
        return penalty;
    }

    // The least bad of the steps put aside: the smallest penalty, the first one on a tie (the candidates come in
    // order, straight away from the target first). Returns penalties.size() when there is none.
    inline std::size_t LeastBadStep(std::vector<float> const& penalties)
    {
        std::size_t best = penalties.size();
        for (std::size_t i = 0; i < penalties.size(); ++i)
            if (best == penalties.size() || penalties[i] < penalties[best])
                best = i;
        return best;
    }
}

#endif
