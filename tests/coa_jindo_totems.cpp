// The bots that leave the tank for Jin'do's totems (src/Ai/Raid/ZG/JindoTotemRule.h), and what brings them back
// (src/Ai/Coa/Gardes/Regroup/CoaRegroupDecision.h).
#include "Ai/Coa/Gardes/Regroup/CoaRegroupDecision.h"
#include "Ai/Raid/ZG/JindoTotemRule.h"

#include <cassert>
#include <initializer_list>

using namespace ZulGurubHelpers;

int main()
{
    static_assert(LeavesTankFor(309, 15112, true, false, false) && LeavesTankFor(309, 14987, true, false, false));
    // Not the healers, not a dead totem, not the other tanks.
    static_assert(!LeavesTankFor(309, 15112, true, true, false) && !LeavesTankFor(309, 14987, true, true, false));
    static_assert(!LeavesTankFor(309, 15112, false, false, false));
    static_assert(!LeavesTankFor(309, 15112, true, false, true) && !LeavesTankFor(309, 14987, true, false, true));
    // Zul'Gurub only, and nothing else there: Jin'do, his shades, the trolls of the pit.
    for (std::uint32_t map : {0u, 1u, 409u, 469u, 509u, 531u, 568u, 859u})
        assert(!LeavesTankFor(map, 15112, true, false, false) && !LeavesTankFor(map, 14987, true, false, false));
    for (std::uint32_t entry : {0u, 11380u, 14986u, 14826u})
        assert(!LeavesTankFor(309, entry, true, false, false));

    // Without a mark: the totem that holds a member first, then the one under attack, then the nearest.
    static_assert(PicksTotemOver({15112, false, 60.0f}, {}) && !PicksTotemOver({}, {}));
    static_assert(PicksTotemOver({15112, false, 60.0f}, {14987, true, 5.0f}));
    static_assert(!PicksTotemOver({14987, true, 5.0f}, {15112, false, 60.0f}));
    static_assert(PicksTotemOver({15112, true, 40.0f}, {15112, false, 10.0f}));
    static_assert(!PicksTotemOver({15112, false, 10.0f}, {15112, true, 40.0f}));
    static_assert(PicksTotemOver({15112, false, 10.0f}, {15112, false, 40.0f}));
    static_assert(!PicksTotemOver({15112, false, 40.0f}, {15112, false, 40.0f}));

    // A Shade: the cursed damage dealers only, in Zul'Gurub, while it lives.
    static_assert(TakesShade(309, 14986, true, false, false, true));
    static_assert(!TakesShade(309, 14986, true, false, false, false));
    static_assert(!TakesShade(309, 14986, false, false, false, true));
    static_assert(!TakesShade(309, 14986, true, true, false, true) && !TakesShade(309, 14986, true, false, true, true));
    static_assert(!TakesShade(0, 14986, true, false, false, true) && !TakesShade(309, 11380, true, false, false, true));
    // Its own first, then the one it is on, then the nearest.
    static_assert(PicksShadeOver({true, false, false, 60.0f}, {}) && !PicksShadeOver({}, {}));
    static_assert(PicksShadeOver({true, true, false, 60.0f}, {true, false, true, 5.0f}));
    static_assert(!PicksShadeOver({true, false, true, 5.0f}, {true, true, false, 60.0f}));
    static_assert(PicksShadeOver({true, false, true, 40.0f}, {true, false, false, 10.0f}));
    static_assert(PicksShadeOver({true, false, false, 10.0f}, {true, false, false, 40.0f}));
    static_assert(!PicksShadeOver({true, false, false, 40.0f}, {true, false, false, 40.0f}));

    // Out of sight: a Brain Wash Totem before a ward in sight, nothing before a Brain Wash Totem in sight.
    static_assert(WalksToTotem(15112, 0) && WalksToTotem(14987, 0) && WalksToTotem(15112, 14987));
    static_assert(!WalksToTotem(14987, 15112) && !WalksToTotem(14987, 14987) && !WalksToTotem(15112, 15112));
    static_assert(!WalksToTotem(0, 0) && !WalksToTotem(0, 14987));

    // The walk: 15 s, then 15 s without, across the wrap of the clock too.
    for (std::uint32_t start : {0u, 1000u, 0xFFFFFFFFu - 7000u})
    {
        JindoWalk walk;
        for (std::uint32_t t = 0; t < WALK_MS; t += 500)
            assert(MayWalk(walk, start + t));
        for (std::uint32_t t = WALK_MS; t < 2 * WALK_MS; t += 500)
            assert(!MayWalk(walk, start + t));
        assert(MayWalk(walk, start + 2 * WALK_MS));
        // Seen after 10 s, then another one out of sight 6 s later: a new walk, with its own 15 s.
        JindoWalk other;
        for (std::uint32_t t = 0; t <= 10000; t += 500)
            assert(MayWalk(other, start + t));
        for (std::uint32_t t = 16000; t < 16000 + WALK_MS; t += 500)
            assert(MayWalk(other, start + t));
        assert(!MayWalk(other, start + 16000 + WALK_MS));
    }

    // The totem dead, a bot past the tether walks back at once, even with Jin'do in sight.
    CoaRegroupDecision::RegroupInputs in;
    in.hasVisibleAttacker = in.hasLosTarget = in.tankLos = true;
    in.tankDist2d = 60.0f;
    in.healRange = 38.5f;
    in.hardTether = 40.0f;
    in.slack = 8.0f;
    auto const verdict = CoaRegroupDecision::DecideCombatRegroup(in);
    assert(verdict == CoaRegroupDecision::RegroupVerdict::HardTether);
    CoaRegroupDecision::RegroupLatch latch;
    CoaRegroupDecision::StandDown(latch);
    assert(CoaRegroupDecision::Step(latch, verdict, 1000, 5000));
    return 0;
}
