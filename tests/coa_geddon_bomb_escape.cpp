// Baron Geddon's bomb carrier turns aside from the enemies that are not fighting (src/Ai/Raid/MC/MCBombEscapeRule.h).
#include "Ai/Raid/MC/MCBombEscapeRule.h"

#include <cassert>
#include <cmath>
#include <optional>
#include <vector>

using namespace MoltenCoreHelpers;
using CoaRetreatPullGuardRule::Hazard;

namespace
{
    bool Near(float a, float b) { return std::fabs(a - b) < 0.01f; }

    float Distance(BombSpot const& a, BombSpot const& b)
    {
        return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
    }

    auto Flat(BombSpot const& from, float step)
    {
        return [from, step](float angle) -> std::optional<BombSpot>
        { return BombSpot{from.x + std::cos(angle) * step, from.y + std::sin(angle) * step, from.z}; };
    }
}

int main()
{
    BombSpot const origin;

    // Nothing around, or an enemy behind the raid: straight away from it.
    std::optional<BombSpot> spot = BombWayOut(origin, 0.0f, 15.0f, {}, {}, Flat(origin, 15.0f));
    assert(spot && Near(spot->x, 15.0f) && Near(spot->y, 0.0f));
    spot = BombWayOut(origin, 0.0f, 15.0f, {Hazard{-20.0f, 0.0f, 0.0f, 23.5f}}, {}, Flat(origin, 15.0f));
    assert(spot && Near(spot->x, 15.0f) && Near(spot->y, 0.0f));

    // An enemy ahead: the smallest turn that stays out of its range, on the side it leaves free.
    Hazard const ahead{30.0f, -6.0f, 0.0f, 23.5f};
    spot = BombWayOut(origin, 0.0f, 15.0f, {ahead}, {}, Flat(origin, 15.0f));
    assert(spot && spot->y > 0.0f && Distance(*spot, {ahead.x, ahead.y, ahead.z}) >= ahead.radius);
    float const turn = std::atan2(spot->y, spot->x);
    assert(turn > 0.0f && turn <= 4 * BOMB_TURN + 0.01f);

    // A way the ground refuses is not taken.
    spot = BombWayOut(origin, 0.0f, 15.0f, {}, {}, [&](float angle) -> std::optional<BombSpot>
    {
        if (std::fabs(angle) < 0.01f)
            return std::nullopt;
        return Flat(origin, 15.0f)(angle);
    });
    assert(spot && Near(std::atan2(spot->y, spot->x), BOMB_TURN));

    // Nor one a wall cuts short: the next direction is tried.
    spot = BombWayOut(origin, 0.0f, 15.0f, {}, {}, [&](float angle) -> std::optional<BombSpot>
    { return Flat(origin, std::fabs(angle) < 0.01f ? 1.0f : 15.0f)(angle); });
    assert(spot && Near(std::atan2(spot->y, spot->x), BOMB_TURN));

    // An ally at the end of the way: turned aside until 8 yd from it, here two notches.
    BombSpot const ally{15.0f, 0.0f, 0.0f};
    spot = BombWayOut(origin, 0.0f, 15.0f, {}, {ally}, Flat(origin, 15.0f));
    assert(spot && BombYards(*spot, ally) >= BOMB_ALLY_YARDS);
    assert(Near(std::atan2(spot->y, spot->x), 2 * BOMB_TURN));

    // Allies at the end of every way the idle enemies leave: better near them than waking a boss.
    Hazard const wide{30.0f, -6.0f, 0.0f, 23.5f};
    std::vector<BombSpot> const crowd{ally, BombSpot{10.6f, 10.6f, 0.0f}, BombSpot{0.0f, 15.0f, 0.0f},
                                      BombSpot{0.0f, -15.0f, 0.0f}, BombSpot{10.6f, -10.6f, 0.0f}};
    spot = BombWayOut(origin, 0.0f, 15.0f, {wide}, crowd, Flat(origin, 15.0f));
    assert(spot && Distance(*spot, {wide.x, wide.y, wide.z}) >= wide.radius);

    // Every way is refused, by the enemies or by the ground: none, the carrier then moves as before.
    std::vector<Hazard> const around{Hazard{25.0f, 0.0f, 0.0f, 23.5f}, Hazard{0.0f, 25.0f, 0.0f, 23.5f},
                                     Hazard{0.0f, -25.0f, 0.0f, 23.5f}};
    assert(!BombWayOut(origin, 0.0f, 15.0f, around, {}, Flat(origin, 15.0f)));
    assert(!BombWayOut(origin, 0.0f, 15.0f, {}, {}, [](float) -> std::optional<BombSpot> { return std::nullopt; }));

    // Shazzrah at his place, in the raid of 26/12: he joined at 20.5 yd. The raid fights at Geddon's place and the
    // carrier starts between the two: 20 yd straight away from the raid wakes Shazzrah, the way out does not.
    Hazard const shazzrah{583.4f, -799.8f, -205.3f, 20.5f + BOMB_PULL_MARGIN};
    BombSpot const boss{shazzrah.x, shazzrah.y, shazzrah.z};
    BombSpot const raid{617.7f, -785.2f, -208.2f};
    BombSpot carrier{613.0f, -787.2f, -208.0f};
    float const plain = std::atan2(carrier.y - raid.y, carrier.x - raid.x);
    assert(Distance(*Flat(raid, 20.0f)(plain), boss) < 20.5f);
    int steps = 0;
    for (; steps < 12 && Distance(carrier, raid) < 20.0f; ++steps)
    {
        float const away = std::atan2(carrier.y - raid.y, carrier.x - raid.x);
        spot = BombWayOut(carrier, away, 3.0f, {shazzrah}, {raid}, Flat(carrier, 3.0f));
        assert(spot);
        carrier = *spot;
        assert(Distance(carrier, boss) > 20.5f);
    }
    // 36 yd at most in 3 yd steps: under 6 s at 7 yd/s, and the bomb lasts 8 s.
    assert(Distance(carrier, raid) >= 20.0f);
    return 0;
}
