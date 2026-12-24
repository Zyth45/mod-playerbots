// Ouro's Sand Breath and Acidic Breath (src/Ai/Raid/Aq40/Aq40BreathCones.h).
#include "Ai/Raid/Aq40/Aq40BreathCones.h"

#include <cassert>
#include <cmath>
#include <string>

using namespace DungeonBoss;

int main()
{
    float const deg = DegreesToRadians(1.0f);
    int rows = 0;
    for (FrontalCone const& cone : CoaAq40::OURO_BREATHS)
    {
        ++rows;
        assert(cone.spell && cone.reach == 60.0f && std::fabs(cone.halfArc - 12.0f * deg) < 0.0001f);
        // Everything the breath hits is seen (12 degrees each side), and nothing beside or behind.
        for (float distance = 1.0f; distance <= 60.0f; distance += 1.0f)
            for (float degrees = -12.0f; degrees <= 12.0f; degrees += 1.0f)
            {
                float const angle = degrees * deg;
                assert(InCone(distance, angle, cone.reach, cone.halfArc, 1.5f));
                float const exit = ConeExitAngle(angle, cone.halfArc);
                assert(!InCone(distance, exit, cone.reach, cone.halfArc, 1.5f));
                // Out of the real cone before the 2 s cast ends, at 7 yd/s, from any range a bot fights at.
                float const half = std::fabs(exit - angle) / 2.0f;
                float const middle = std::fabs(exit + angle) / 2.0f;
                float const walk = distance * std::cos(half) * (std::tan(half) - std::tan(middle - cone.halfArc));
                assert(distance > 40.0f || walk / 7.0f < 1.5f);
            }
        assert(!InCone(5.0f, 60.0f * deg, cone.reach, cone.halfArc, 1.5f));
        assert(!InCone(5.0f, 180.0f * deg, cone.reach, cone.halfArc, 1.5f));
    }
    assert(rows == 2);
    assert(std::string(CoaAq40::OURO_BREATHS[0].spell) == "Sand Breath");
    assert(std::string(CoaAq40::OURO_BREATHS[1].spell) == "Acidic Breath");
    return 0;
}
