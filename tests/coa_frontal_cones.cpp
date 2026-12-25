// The cones dungeon bosses cast in front of themselves (src/Ai/Dungeon/FrontalConeRule.h)
// and the Blackrock Depths rows.
#include "Ai/Dungeon/BRD/BRDFrontalCones.h"

#include <cassert>
#include <cmath>
#include <iterator>
#include <string>

using namespace DungeonBoss;

static FrontalCone const* Row(std::string const& boss)
{
    for (FrontalCone const& cone : BlackrockDepths::FRONTAL_CONES)
        if (boss == cone.boss)
            return &cone;
    return nullptr;
}

int main()
{
    float const deg = DegreesToRadians(1.0f);
    float const bossReach = 1.5f, botReach = 1.5f;

    FrontalCone const* const hurley = Row("hurley blackbreath");
    assert(hurley && hurley->spell && std::string(hurley->spell) == "Flame Breath");  // only during the cast
    assert(hurley->reach == 15.0f && std::fabs(hurley->halfArc - 26.5f * deg) < 0.0001f);
    FrontalCone const* const seethrel = Row("seeth'rel");
    assert(seethrel && !seethrel->spell && seethrel->reach == 10.0f);  // always on
    assert(std::fabs(seethrel->halfArc - 26.5f * deg) < 0.0001f);  // spell_cone: 53 degrees
    // A bot at the edge of the cone is seen with the whole margin, and its way out ends outside.
    assert(InCone(8.0f, 41.0f * deg, seethrel->reach, seethrel->halfArc, bossReach));
    assert(!InCone(8.0f, ConeExitAngle(26.5f * deg, seethrel->halfArc), seethrel->reach, seethrel->halfArc, bossReach));
    assert(std::size(BlackrockDepths::FRONTAL_CONES) == 2);

    auto const in = [&](float distance, float degrees)
    { return InCone(distance, degrees * deg, hurley->reach, hurley->halfArc, bossReach); };

    // Everything the breath hits (spell_cone: 26.5 degrees each side, 15 yd between the edges of the
    // units) is in the cone.
    for (float distance = 0.5f; distance <= 15.0f + bossReach + botReach; distance += 0.5f)
        for (float degrees = -26.5f; degrees <= 26.5f; degrees += 1.0f)
            assert(in(distance, degrees));

    // 15 degrees of margin on each side, 15 + 1.5 + 2 yd of reach, nothing beside or behind him.
    assert(in(10.0f, 41.0f) && !in(10.0f, 42.0f) && in(10.0f, -41.0f) && !in(10.0f, -42.0f));
    assert(in(18.4f, 0.0f) && !in(18.6f, 0.0f));
    assert(!in(5.0f, 90.0f) && !in(5.0f, 180.0f));

    // The way out ends outside the cone, on the bot's own side, and the bot is past the 26.5 degrees
    // of the breath well before its 2 s are over, at 7 yd/s.
    for (float distance = 3.5f; distance <= 18.0f; distance += 0.5f)
        for (float degrees = -41.0f; degrees <= 41.0f; degrees += 1.0f)
        {
            float const exit = ConeExitAngle(degrees * deg, hurley->halfArc);
            assert(!InCone(distance, exit, hurley->reach, hurley->halfArc, bossReach));
            assert((degrees >= 0.0f) == (exit > 0.0f));
            if (std::fabs(degrees) >= 26.5f)
                continue;
            // The straight walk from (distance, degrees) to (distance, exit), up to the edge of the breath.
            float const half = std::fabs(exit - degrees * deg) / 2.0f;
            float const middle = std::fabs(exit + degrees * deg) / 2.0f;
            float const walk = distance * std::cos(half) * (std::tan(half) - std::tan(middle - hurley->halfArc));
            assert(walk / 7.0f < 1.5f);
        }
    return 0;
}
