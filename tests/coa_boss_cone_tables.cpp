// The cones of the boss tables that are only there during a cast (src/Ai/Dungeon/*/*FrontalCones.h).
#include "Ai/Dungeon/Mara/MaraFrontalCones.h"
#include "Ai/Dungeon/Scholo/ScholoFrontalCones.h"

#include <cassert>
#include <cmath>
#include <cstddef>
#include <string>

using namespace DungeonBoss;

template <std::size_t N>
static FrontalCone const* Row(FrontalCone const (&cones)[N], std::string const& boss)
{
    for (FrontalCone const& cone : cones)
        if (boss == cone.boss)
            return &cone;
    return nullptr;
}

// Everything the cone hits (12 degrees each side: no spell_cone row, TARGET_UNIT_CONE_ENEMY_24) is seen, the way out
// ends outside, and a bot has left the real cone well before the cast ends, at 7 yd/s.
static void Check(FrontalCone const* cone, char const* spell, float reach, float castSeconds)
{
    float const deg = DegreesToRadians(1.0f);
    float const bossReach = 1.5f, botReach = 1.5f;
    assert(cone && cone->spell && std::string(cone->spell) == spell && cone->reach == reach);
    assert(std::fabs(cone->halfArc - 12.0f * deg) < 0.0001f);
    for (float distance = 1.0f; distance <= reach + bossReach + botReach; distance += 1.0f)
        for (float degrees = -12.0f; degrees <= 12.0f; degrees += 1.0f)
        {
            float const angle = degrees * deg;
            assert(InCone(distance, angle, cone->reach, cone->halfArc, bossReach));
            float const exit = ConeExitAngle(angle, cone->halfArc);
            assert(!InCone(distance, exit, cone->reach, cone->halfArc, bossReach));
            float const half = std::fabs(exit - angle) / 2.0f;
            float const middle = std::fabs(exit + angle) / 2.0f;
            float const walk = distance * std::cos(half) * (std::tan(half) - std::tan(middle - cone->halfArc));
            assert(walk / 7.0f < castSeconds - 1.0f);
        }
    assert(!InCone(5.0f, 90.0f * deg, cone->reach, cone->halfArc, bossReach));
}

int main()
{
    using Scholomance::FRONTAL_CONES;
    Check(Row(FRONTAL_CONES, "ras frostwhisper"), "Frostbolt Volley", 40.0f, 3.0f);
    Check(Row(FRONTAL_CONES, "marduk blackpool"), "Shadow Bolt Volley", 40.0f, 3.0f);
    // The rows that were there before.
    FrontalCone const* const polkelt = Row(FRONTAL_CONES, "lorekeeper polkelt");
    assert(polkelt && polkelt->reach == 45.0f && std::string(polkelt->spell) == "Corrosive Acid");
    assert(Row(FRONTAL_CONES, "the ravenian") && !Row(FRONTAL_CONES, "the ravenian")->spell);
    assert(Row(FRONTAL_CONES, "lord alexei barov") && !Row(FRONTAL_CONES, "lord alexei barov")->spell);

    FrontalCone const* const veng = Row(Maraudon::FRONTAL_CONES, "veng");
    Check(veng, "Cut Down", 15.0f, 3.0f);
    FrontalCone const* const vyletongue = Row(Maraudon::FRONTAL_CONES, "lord vyletongue");
    assert(vyletongue && vyletongue->reach == 100.0f && std::string(vyletongue->spell) == "Focused Burst");
    FrontalCone const* const gizlock = Row(Maraudon::FRONTAL_CONES, "tinkerer gizlock");
    assert(gizlock && gizlock->reach == 10.0f && std::string(gizlock->spell) == "Goblin Dragon Gun");
    return 0;
}
