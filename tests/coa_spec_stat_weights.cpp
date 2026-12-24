#define COA_RULES_TEST
#include "CoaSpecStatWeights.h"
#include "CoaSpecStatWeightFixes.h"

#include <cassert>
#include <cstring>
#include <initializer_list>

namespace
{
float Weight(CoaSpecStats const* spec, StatsType stat)
{
    for (uint8_t i = 0; i < spec->count; ++i)
        if (spec->weights[i].stat == stat)
            return spec->weights[i].weight;
    return 0.0f;
}

// The weight of a character that knows every passive of its spec.
float Grown(uint8_t classId, uint16_t specId, StatsType stat)
{
    float weight = Weight(GetCoaSpecStats(classId, specId), stat);
    ForEachCoaPassiveWeight(classId, specId, [](uint32_t) { return true; },
                            [&](StatsType s, float w) { weight += s == stat ? w : 0.0f; });
    return weight;
}

bool Near(float a, float b) { return a - b < 0.001f && b - a < 0.001f; }
}  // namespace

int main()
{
    // Every row has weights, and its count stays inside the stats.
    for (CoaSpecStats const& row : CoaSpecStatsTable)
    {
        assert(row.weights && row.count > 0);
        for (uint8_t i = 0; i < row.count; ++i)
        {
            assert(row.weights[i].stat < STATS_TYPE_MAX);
            for (uint8_t j = 0; j < i; ++j)
                assert(row.weights[i].stat != row.weights[j].stat);
        }
        // Block needs a shield: GetCoaArmorProficiency's usesShield (Knight of Xoroth, Guardian, Cultist, Starcaller, Sun
        // Cleric, Tinker), and a tank's weapon shape.
        bool const shieldClass = row.classId == 17 || row.classId == 18 || (row.classId >= 25 && row.classId <= 28);
        if (!shieldClass || (std::strcmp(row.shape, "tank") == 0 && std::strcmp(row.weapon, "shield") != 0))
            assert(Weight(&row, STATS_TYPE_BLOCK_RATING) == 0.0f && Weight(&row, STATS_TYPE_BLOCK_VALUE) == 0.0f);
        // Armor never swamps the stats of a tank.
        // 0.15 at most, times what the form makes of the armor of items: five for Eternal (804320), two for Fortitude
        // (Beetle Form, 803216).
        float const form = row.classId == 20 && row.specId == 99 ? 5.0f : row.classId == 29 && row.specId == 52 ? 2.0f : 1.0f;
        assert(Weight(&row, STATS_TYPE_ARMOR) <= 0.15f * form + 0.001f);
    }
    // The count is the array's own size.
    static_assert(CoaSpecStatsTable[0].count == sizeof(CoaStats_12_2) / sizeof(CoaStatWeight), "count");

    // A passive adds to a stat its spec weighs already, and only for who knows it.
    for (CoaPassiveWeight const& e : CoaPassiveWeights)
    {
        assert(GetCoaSpecStats(e.classId, e.specId) && e.weight > 0.0f && e.passive);
        assert(Weight(GetCoaSpecStats(e.classId, e.specId), e.stat) > 0.0f);
        assert(CoaSpecWeightsChanged370(e.classId, e.specId));
    }
    ForEachCoaPassiveWeight(15, 97, [](uint32_t) { return false; }, [](StatsType, float) { assert(false); });
    float agility = 0.0f;
    ForEachCoaPassiveWeight(15, 97, [](uint32_t id) { return id == 681200; },
                            [&](StatsType, float w) { agility += w; });
    assert(Near(agility, 0.8f));
    assert(Near(Grown(15, 97, STATS_TYPE_AGILITY), 3.0f) && Near(Grown(20, 26, STATS_TYPE_SPIRIT), 0.7f));
    assert(Grown(13, 4, STATS_TYPE_INTELLECT) >= Weight(GetCoaSpecStats(13, 4), STATS_TYPE_ATTACK_POWER) - 0.001f);
    assert(Near(Grown(13, 4, STATS_TYPE_INTELLECT), 2.3f) && Near(Grown(32, 62, STATS_TYPE_SPIRIT), 1.14f));
    assert(Near(Grown(22, 33, STATS_TYPE_SPIRIT), 1.62f));
    assert(Near(Grown(22, 32, STATS_TYPE_SPIRIT), 0.92f) && Near(Grown(26, 45, STATS_TYPE_INTELLECT), 1.0f));
    assert(Grown(27, 48, STATS_TYPE_STRENGTH) < Weight(GetCoaSpecStats(27, 48), STATS_TYPE_STAMINA));
    assert(Near(Grown(25, 40, STATS_TYPE_STRENGTH), 0.8f) && Near(Grown(25, 40, STATS_TYPE_ATTACK_POWER), 0.4f));
    assert(Weight(GetCoaSpecStats(25, 40), STATS_TYPE_STRENGTH) < Weight(GetCoaSpecStats(25, 40), STATS_TYPE_INTELLECT));

    // Cultist / Heretic (class 25, spec 40): a melee healer whose shield and heals take spell power; attack power,
    // Strength and weapon damage count a little (Void Power), hit and expertise do not (Shadow Training).
    CoaSpecStats const* heretic = GetCoaSpecStats(25, 40);
    assert(heretic);
    assert(Weight(heretic, STATS_TYPE_SPELL_POWER) + Weight(heretic, STATS_TYPE_HEAL_POWER) >
           2.0f * Weight(heretic, STATS_TYPE_INTELLECT));
    assert(Weight(heretic, STATS_TYPE_ATTACK_POWER) > 0.0f);
    assert(Weight(heretic, STATS_TYPE_STRENGTH) == 2.0f * Weight(heretic, STATS_TYPE_ATTACK_POWER));
    assert(Weight(heretic, STATS_TYPE_MELEE_DPS) > 0.0f && Weight(heretic, STATS_TYPE_HASTE) > 0.0f);
    assert(Weight(heretic, STATS_TYPE_HIT) == 0.0f && Weight(heretic, STATS_TYPE_EXPERTISE) == 0.0f);

    // Starcaller / Sentinel (class 26, spec 44): the bow's damage first; ranged attack power counts (Moon Arrow 0.48,
    // the shots' weapon damage), spell power stays (Moon Arrow, Lunar Lance, Huntress Shot, Starcall).
    CoaSpecStats const* sentinel = GetCoaSpecStats(26, 44);
    assert(sentinel);
    assert(Weight(sentinel, STATS_TYPE_RANGED_DPS) > Weight(sentinel, STATS_TYPE_INTELLECT));
    assert(Weight(sentinel, STATS_TYPE_ATTACK_POWER) > 0.0f);
    assert(Weight(sentinel, STATS_TYPE_SPELL_POWER) > 0.0f);

    // The five hybrids whose spells take attack power: positive, well under their spell power.
    unsigned const hybrids[][2] = { { 20, 25 }, { 29, 53 }, { 25, 41 }, { 32, 62 }, { 14, 7 } };
    for (auto const& h : hybrids)
    {
        CoaSpecStats const* spec = GetCoaSpecStats(uint8_t(h[0]), uint16_t(h[1]));
        assert(spec);
        float const ap = Weight(spec, STATS_TYPE_ATTACK_POWER);
        float const sp = Weight(spec, STATS_TYPE_SPELL_POWER);
        assert(ap > 0.0f && ap < sp / 2.0f);
        assert(CoaSpecWeightsChanged370(uint8_t(h[0]), uint16_t(h[1])));
    }

    // Barbarian / Ancestry
    assert(Weight(GetCoaSpecStats(12, 3), STATS_TYPE_EXPERTISE) == 2.04f);
    assert(Weight(GetCoaSpecStats(12, 3), STATS_TYPE_SPIRIT) == 0.0f);
    assert(CoaSpecWeightsChanged370(12, 3));

    // Barbarian / Headhunting
    assert(Weight(GetCoaSpecStats(12, 1), STATS_TYPE_EXPERTISE) == 0.0f);
    assert(CoaSpecWeightsChanged370(12, 1));

    // Witch Doctor / Shadowhunting
    assert(Weight(GetCoaSpecStats(13, 4), STATS_TYPE_AGILITY) == 2.4f);
    assert(CoaSpecWeightsChanged370(13, 4));

    // Witch Doctor / Voodoo
    assert(Weight(GetCoaSpecStats(13, 5), STATS_TYPE_ATTACK_POWER) == 0.1f);
    assert(CoaSpecWeightsChanged370(13, 5));

    // Witch Hunter / Boltslinger
    assert(Weight(GetCoaSpecStats(15, 10), STATS_TYPE_EXPERTISE) == 0.0f);
    assert(CoaSpecWeightsChanged370(15, 10));

    // Witch Hunter / Black Knight
    assert(Weight(GetCoaSpecStats(15, 97), STATS_TYPE_AGILITY) == 1.3f);
    assert(CoaSpecWeightsChanged370(15, 97));

    // Guardian / Gladiator
    assert(Weight(GetCoaSpecStats(18, 19), STATS_TYPE_AGILITY) == 0.85f);
    assert(CoaSpecWeightsChanged370(18, 19));

    // Guardian / Inspiration
    assert(Weight(GetCoaSpecStats(18, 20), STATS_TYPE_SPIRIT) == 0.0f);
    assert(CoaSpecWeightsChanged370(18, 20));

    // Bloodmage / Sanguine
    assert(Weight(GetCoaSpecStats(20, 26), STATS_TYPE_ATTACK_POWER) == 0.0f);
    assert(Weight(GetCoaSpecStats(20, 26), STATS_TYPE_SPIRIT) == 0.3f);
    assert(CoaSpecWeightsChanged370(20, 26));

    // Chronomancer / Infinite
    assert(Weight(GetCoaSpecStats(22, 32), STATS_TYPE_INTELLECT) == 0.8f);
    assert(CoaSpecWeightsChanged370(22, 32));

    // Cultist / Godblade
    assert(Weight(GetCoaSpecStats(25, 42), STATS_TYPE_ARMOR_PENETRATION) == 0.7f);
    assert(CoaSpecWeightsChanged370(25, 42));

    // Starcaller / Moon Priest
    assert(Weight(GetCoaSpecStats(26, 43), STATS_TYPE_INTELLECT) == 1.0f);
    assert(Weight(GetCoaSpecStats(26, 43), STATS_TYPE_ATTACK_POWER) == 0.0f);
    assert(CoaSpecWeightsChanged370(26, 43));

    // Starcaller / Warden
    assert(Weight(GetCoaSpecStats(26, 45), STATS_TYPE_INTELLECT) == 0.7f);
    assert(Weight(GetCoaSpecStats(26, 45), STATS_TYPE_STRENGTH) == 1.0f);
    assert(CoaSpecWeightsChanged370(26, 45));

    // Starcaller / Moon Guard
    assert(Weight(GetCoaSpecStats(26, 100), STATS_TYPE_STRENGTH) == 0.81f);
    assert(CoaSpecWeightsChanged370(26, 100));

    // Reaper / Soul
    assert(Weight(GetCoaSpecStats(30, 55), STATS_TYPE_EXPERTISE) == 1.0f);
    assert(CoaSpecWeightsChanged370(30, 55));

    // Reaper / Harvest
    assert(Weight(GetCoaSpecStats(30, 56), STATS_TYPE_AGILITY) == 1.2f);
    assert(CoaSpecWeightsChanged370(30, 56));

    // Tinker / Mechanics
    assert(Weight(GetCoaSpecStats(28, 50), STATS_TYPE_EXPERTISE) == 0.0f);
    assert(CoaSpecWeightsChanged370(28, 50));

    // Venomancer / Stalking
    assert(Weight(GetCoaSpecStats(29, 53), STATS_TYPE_EXPERTISE) == 0.0f);
    assert(Weight(GetCoaSpecStats(29, 53), STATS_TYPE_ARMOR_PENETRATION) == 0.0f);
    assert(CoaSpecWeightsChanged370(29, 53));

    // Venomancer / Fortitude
    assert(Weight(GetCoaSpecStats(29, 52), STATS_TYPE_STRENGTH) == 1.09f);
    assert(CoaSpecWeightsChanged370(29, 52));

    // The collector counts attack power for a caster-type spec when its weight is positive, and ranged attack power
    // only for one that shoots (StatsWeightCalculator's constructor).
    assert(CoaSpecWeightOf(sentinel, STATS_TYPE_ATTACK_POWER) > 0.0f && CoaSpecWeightOf(sentinel, STATS_TYPE_RANGED_DPS) > 0.0f);
    assert(CoaSpecWeightOf(heretic, STATS_TYPE_ATTACK_POWER) > 0.0f && CoaSpecWeightOf(heretic, STATS_TYPE_RANGED_DPS) == 0.0f);
    assert(CoaSpecWeightOf(GetCoaSpecStats(20, 26), STATS_TYPE_RANGED_DPS) == 0.0f);
    assert(CoaSpecWeightOf(nullptr, STATS_TYPE_ATTACK_POWER) == 0.0f);
    // The regear target matches no item level, 0 included, and fits a signed INT column.
    static_assert(COA_GEAR_SCORE_REGEAR > 65535u && COA_GEAR_SCORE_REGEAR <= 2147483647u, "regear mark");

    // The line that ends the regear: once, with nobody left, a minute after the last, nearly all bots online.
    static_assert(CoaWeightRegearAllIn(950, 1000) && !CoaWeightRegearAllIn(949, 1000) && !CoaWeightRegearAllIn(0, 0));
    {
        using Line = CoaWeightRegearLine;
        static_assert(CoaWeightRegearSays(Line::None, 3, 0, 60) == Line::Over);
        static_assert(CoaWeightRegearSays(Line::None, 3, 0, 59) == Line::None);
        static_assert(CoaWeightRegearSays(Line::Over, 3, 0, 9000) == Line::None);
        // A realm of self-found bots only: said once.
        static_assert(CoaWeightRegearSays(Line::None, 0, 0, 60) == Line::Nothing);
        static_assert(CoaWeightRegearSays(Line::Nothing, 0, 0, 9000) == Line::None);
        // One left that cannot be geared: after 15 minutes without anyone geared, once, then the end when it was.
        static_assert(CoaWeightRegearSays(Line::None, 3, 1, 899) == Line::None);
        static_assert(CoaWeightRegearSays(Line::None, 3, 1, 900) == Line::StillWaiting);
        static_assert(CoaWeightRegearSays(Line::None, 0, 1, 900) == Line::StillWaiting);
        static_assert(CoaWeightRegearSays(Line::StillWaiting, 3, 1, 9000) == Line::None);
        static_assert(CoaWeightRegearSays(Line::StillWaiting, 4, 0, 60) == Line::Over);
        // It logged out before anyone was geared: nothing more to say.
        static_assert(CoaWeightRegearSays(Line::StillWaiting, 0, 0, 60) == Line::None);
    }

    // The specs geared again once in 3.7.0 are exactly those whose table changed, and each has a row.
    assert(CoaSpecWeightsChanged370(25, 40) && CoaSpecWeightsChanged370(26, 44));
    assert(!CoaSpecWeightsChanged370(16, 13) && !CoaSpecWeightsChanged370(0, 0));
    for (CoaSpecWeightFix const& fix : CoaSpecWeightFixes370)
        assert(GetCoaSpecStats(fix.classId, fix.specId));
    // The one-time regear: a bot that cannot be geared today keeps its turn.
    {
        using Step = CoaWeightRegearStep;
        struct Bot { bool done = false; bool asked = false; };
        auto const login = [](Bot& bot, bool changed)
        {
            Step const step = CoaWeightRegearAtLogin(bot.done, bot.asked, true, changed);
            bot.done |= step == Step::Done;
            bot.asked |= step == Step::Ask;
        };
        // One look of CoaUpdateGear: true when the bot is geared again.
        auto const gear = [](Bot& bot, bool byContent, bool selfFound, uint32_t level)
        {
            if (!CoaWeightRegearPossible(bot.asked, byContent, selfFound, level))
                return false;
            bot.asked = false;
            return bot.done = true;
        };
        // Geared at once, and only once.
        Bot plain;
        login(plain, true);
        assert(!plain.done && gear(plain, true, false, 60));
        login(plain, true);
        assert(plain.done && !plain.asked && !gear(plain, true, false, 60));
        // Self-found, CoaGearByContent = 0, level 9: nothing over several logins, then once when that is over.
        struct Case { bool byContent, selfFound; uint32_t level; };
        for (Case const& now : { Case{true, true, 60}, Case{false, false, 60}, Case{true, false, 9} })
        {
            Bot bot;
            for (int session = 0; session < 3; ++session)
            {
                login(bot, true);
                assert(!gear(bot, now.byContent, now.selfFound, now.level) && !bot.done && bot.asked);
            }
            assert(gear(bot, true, false, 10) && bot.done);
            login(bot, true);
            assert(!gear(bot, true, false, 10));
        }
        // Weights unchanged: done without gearing. No specialization yet: looked at again next login.
        Bot same;
        login(same, false);
        assert(same.done && !gear(same, true, false, 60));
        assert(CoaWeightRegearAtLogin(false, false, false, true) == Step::Nothing);
        assert(CoaWeightRegearAtLogin(false, false, false, false) == Step::Nothing);
    }

    return 0;
}
