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

    // The six hybrids whose spells take attack power: positive, about a third of their spell power.
    unsigned const hybrids[][2] = { { 20, 25 }, { 20, 26 }, { 29, 53 }, { 25, 41 }, { 32, 62 }, { 14, 7 } };
    for (auto const& h : hybrids)
    {
        CoaSpecStats const* spec = GetCoaSpecStats(uint8_t(h[0]), uint16_t(h[1]));
        assert(spec);
        float const ap = Weight(spec, STATS_TYPE_ATTACK_POWER);
        float const sp = Weight(spec, STATS_TYPE_SPELL_POWER);
        assert(ap > 0.0f && ap < sp && ap > sp / 4.0f);
        assert(CoaSpecWeightsChanged362(uint8_t(h[0]), uint16_t(h[1])));
    }

    // Barbarian / Ancestry
    assert(Weight(GetCoaSpecStats(12, 3), STATS_TYPE_EXPERTISE) == 2.04f);
    assert(Weight(GetCoaSpecStats(12, 3), STATS_TYPE_SPIRIT) == 0.0f);
    assert(CoaSpecWeightsChanged362(12, 3));

    // Barbarian / Headhunting
    assert(Weight(GetCoaSpecStats(12, 1), STATS_TYPE_EXPERTISE) == 0.0f);
    assert(CoaSpecWeightsChanged362(12, 1));

    // Witch Doctor / Shadowhunting
    assert(Weight(GetCoaSpecStats(13, 4), STATS_TYPE_AGILITY) == 2.4f);
    assert(CoaSpecWeightsChanged362(13, 4));

    // Witch Doctor / Voodoo
    assert(Weight(GetCoaSpecStats(13, 5), STATS_TYPE_ATTACK_POWER) == 0.1f);
    assert(CoaSpecWeightsChanged362(13, 5));

    // Witch Hunter / Boltslinger
    assert(Weight(GetCoaSpecStats(15, 10), STATS_TYPE_EXPERTISE) == 0.0f);
    assert(CoaSpecWeightsChanged362(15, 10));

    // Witch Hunter / Black Knight
    assert(Weight(GetCoaSpecStats(15, 97), STATS_TYPE_AGILITY) == 3.0f);
    assert(CoaSpecWeightsChanged362(15, 97));

    // Guardian / Gladiator
    assert(Weight(GetCoaSpecStats(18, 19), STATS_TYPE_AGILITY) == 0.85f);
    assert(CoaSpecWeightsChanged362(18, 19));

    // Guardian / Inspiration
    assert(Weight(GetCoaSpecStats(18, 20), STATS_TYPE_SPIRIT) == 0.0f);
    assert(CoaSpecWeightsChanged362(18, 20));

    // Bloodmage / Sanguine
    assert(Weight(GetCoaSpecStats(20, 26), STATS_TYPE_SPIRIT) == 0.7f);
    assert(CoaSpecWeightsChanged362(20, 26));

    // Chronomancer / Infinite
    assert(Weight(GetCoaSpecStats(22, 32), STATS_TYPE_INTELLECT) == 0.8f);
    assert(CoaSpecWeightsChanged362(22, 32));

    // Cultist / Godblade
    assert(Weight(GetCoaSpecStats(25, 42), STATS_TYPE_ARMOR_PENETRATION) == 0.7f);
    assert(CoaSpecWeightsChanged362(25, 42));

    // Starcaller / Moon Priest
    assert(Weight(GetCoaSpecStats(26, 43), STATS_TYPE_INTELLECT) == 1.0f);
    assert(Weight(GetCoaSpecStats(26, 43), STATS_TYPE_ATTACK_POWER) == 0.0f);
    assert(CoaSpecWeightsChanged362(26, 43));

    // Starcaller / Warden
    assert(Weight(GetCoaSpecStats(26, 45), STATS_TYPE_INTELLECT) == 1.0f);
    assert(Weight(GetCoaSpecStats(26, 45), STATS_TYPE_STRENGTH) == 1.0f);
    assert(CoaSpecWeightsChanged362(26, 45));

    // Starcaller / Moon Guard
    assert(Weight(GetCoaSpecStats(26, 100), STATS_TYPE_STRENGTH) == 0.81f);
    assert(CoaSpecWeightsChanged362(26, 100));

    // Reaper / Soul
    assert(Weight(GetCoaSpecStats(30, 55), STATS_TYPE_EXPERTISE) == 1.0f);
    assert(CoaSpecWeightsChanged362(30, 55));

    // Reaper / Harvest
    assert(Weight(GetCoaSpecStats(30, 56), STATS_TYPE_AGILITY) == 1.2f);
    assert(CoaSpecWeightsChanged362(30, 56));

    // Tinker / Mechanics
    assert(Weight(GetCoaSpecStats(28, 50), STATS_TYPE_EXPERTISE) == 0.0f);
    assert(CoaSpecWeightsChanged362(28, 50));

    // Venomancer / Stalking
    assert(Weight(GetCoaSpecStats(29, 53), STATS_TYPE_EXPERTISE) == 0.0f);
    assert(Weight(GetCoaSpecStats(29, 53), STATS_TYPE_ARMOR_PENETRATION) == 0.0f);
    assert(CoaSpecWeightsChanged362(29, 53));

    // Venomancer / Fortitude
    assert(Weight(GetCoaSpecStats(29, 52), STATS_TYPE_STRENGTH) == 1.09f);
    assert(CoaSpecWeightsChanged362(29, 52));

    // The collector counts attack power for a caster-type spec when its weight is positive, and ranged attack power
    // only for one that shoots (StatsWeightCalculator's constructor).
    assert(CoaSpecWeightOf(sentinel, STATS_TYPE_ATTACK_POWER) > 0.0f && CoaSpecWeightOf(sentinel, STATS_TYPE_RANGED_DPS) > 0.0f);
    assert(CoaSpecWeightOf(heretic, STATS_TYPE_ATTACK_POWER) > 0.0f && CoaSpecWeightOf(heretic, STATS_TYPE_RANGED_DPS) == 0.0f);
    assert(CoaSpecWeightOf(GetCoaSpecStats(20, 26), STATS_TYPE_RANGED_DPS) == 0.0f);
    assert(CoaSpecWeightOf(nullptr, STATS_TYPE_ATTACK_POWER) == 0.0f);
    // The regear target matches no item level, 0 included, and fits a signed INT column.
    static_assert(COA_GEAR_SCORE_REGEAR > 65535u && COA_GEAR_SCORE_REGEAR <= 2147483647u, "regear mark");

    // The specs geared again once in 3.6.2 are exactly those whose table changed, and each has a row.
    assert(CoaSpecWeightsChanged362(25, 40) && CoaSpecWeightsChanged362(26, 44));
    assert(!CoaSpecWeightsChanged362(12, 2) && !CoaSpecWeightsChanged362(0, 0));
    for (CoaSpecWeightFix const& fix : CoaSpecWeightFixes362)
        assert(GetCoaSpecStats(fix.classId, fix.specId));
    return 0;
}
