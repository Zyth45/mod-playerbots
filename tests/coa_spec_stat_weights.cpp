#define COA_RULES_TEST
#include "CoaSpecStatWeights.h"
#include "CoaSpecStatWeightFixes.h"

#include <cassert>

namespace
{
float Weight(CoaSpecStats const* spec, StatsType stat)
{
    for (uint8_t i = 0; i < spec->count; ++i)
        if (spec->weights[i].stat == stat)
            return spec->weights[i].weight;
    return 0.0f;
}

// The stat weighed most, weapon damage aside (its scale is per point of damage per second).
StatsType Top(CoaSpecStats const* spec)
{
    StatsType best = STATS_TYPE_BONUS;
    float weight = -1e9f;
    for (uint8_t i = 0; i < spec->count; ++i)
        if (spec->weights[i].stat != STATS_TYPE_MELEE_DPS && spec->weights[i].stat != STATS_TYPE_RANGED_DPS &&
            spec->weights[i].weight > weight)
        {
            best = spec->weights[i].stat;
            weight = spec->weights[i].weight;
        }
    return best;
}
}  // namespace

int main()
{
    // Every row has weights, and its count stays inside the stats.
    for (CoaSpecStats const& row : CoaSpecStatsTable)
    {
        assert(row.weights && row.count > 0);
        for (uint8_t i = 0; i < row.count; ++i)
            assert(row.weights[i].stat < STATS_TYPE_MAX);
    }

    // Cultist / Heretic (class 25, spec 40): a melee healer whose Intellect becomes attack power, hit, expertise and
    // healing (807697). Intellect first; attack power, weapon damage, hit and expertise count; spell power under
    // Intellect.
    CoaSpecStats const* heretic = GetCoaSpecStats(25, 40);
    assert(heretic);
    assert(Top(heretic) == STATS_TYPE_INTELLECT);
    assert(Weight(heretic, STATS_TYPE_ATTACK_POWER) > 0.0f);
    assert(Weight(heretic, STATS_TYPE_MELEE_DPS) > 0.0f);
    assert(Weight(heretic, STATS_TYPE_HIT) > 0.0f && Weight(heretic, STATS_TYPE_EXPERTISE) > 0.0f);
    assert(Weight(heretic, STATS_TYPE_SPELL_POWER) < Weight(heretic, STATS_TYPE_INTELLECT));
    assert(Weight(heretic, STATS_TYPE_HEAL_POWER) > 0.0f);

    // Starcaller / Sentinel (class 26, spec 44): the bow's damage first; ranged attack power counts (Moon Arrow 0.48,
    // the shots' weapon damage), spell power stays (Moon Arrow, Lunar Lance, Huntress Shot, Starcall).
    CoaSpecStats const* sentinel = GetCoaSpecStats(26, 44);
    assert(sentinel);
    assert(Weight(sentinel, STATS_TYPE_RANGED_DPS) > Weight(sentinel, STATS_TYPE_INTELLECT));
    assert(Weight(sentinel, STATS_TYPE_ATTACK_POWER) > 0.0f);
    assert(Weight(sentinel, STATS_TYPE_SPELL_POWER) > 0.0f);

    // The specs geared again once in 3.6.2 are exactly those whose table changed, and each has a row.
    assert(CoaSpecWeightsChanged362(25, 40) && CoaSpecWeightsChanged362(26, 44));
    assert(!CoaSpecWeightsChanged362(25, 42) && !CoaSpecWeightsChanged362(26, 43) && !CoaSpecWeightsChanged362(0, 0));
    for (CoaSpecWeightFix const& fix : CoaSpecWeightFixes362)
        assert(GetCoaSpecStats(fix.classId, fix.specId));
    return 0;
}
