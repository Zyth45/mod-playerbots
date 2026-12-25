// The stuck combat breaker's rules (src/Ai/Coa/Combat/StuckCombat/CoaStuckCombatRule.h).
#include "Ai/Coa/Combat/StuckCombat/CoaStuckCombatRule.h"

#include <cassert>
#include <cstdint>
#include <limits>

using namespace CoaStuckCombatRule;

int main()
{
    // Phantom only when flagged with nothing at all.
    assert(IsPhantomCombat(true, false, false, false));
    assert(!IsPhantomCombat(false, false, false, false));
    assert(!IsPhantomCombat(true, true, false, false));
    assert(!IsPhantomCombat(true, false, true, false));
    assert(!IsPhantomCombat(true, false, false, true));

    // A legitimate holder prosecutes the fight in engage range or while closing; unseen ones only while closing.
    float const inf = std::numeric_limits<float>::infinity();
    assert(IsHolderProsecutingFight(true, 10.0f, ENGAGE_RANGE, false));
    assert(IsHolderProsecutingFight(true, inf, ENGAGE_RANGE, true));
    assert(!IsHolderProsecutingFight(true, inf, ENGAGE_RANGE, false));
    assert(!IsHolderProsecutingFight(true, 60.0f, ENGAGE_RANGE, false));
    assert(!IsHolderProsecutingFight(false, 0.0f, ENGAGE_RANGE, true));

    // Only a trigger creature is unresolvable.
    assert(IsUnresolvableCombatHolder(true, true));
    assert(!IsUnresolvableCombatHolder(true, false));
    assert(!IsUnresolvableCombatHolder(false, true));

    // A healer 30 yd from a boss the tank holds, or behind a pillar: phantom by the numbers, but the group fights.
    assert(!IsStuckAlone(true, false, true));
    assert(!IsStuckAlone(true, true, false));
    assert(!IsStuckAlone(false, false, false));
    assert(IsStuckAlone(true, false, false));

    // The group's fight: a living enemy, not going home, within 100 yd and seen. A whole group held by an enemy nobody
    // sees does not wait on itself.
    assert(IsRealOpponent(true, false, 5.0f, true));
    assert(!IsRealOpponent(false, false, 5.0f, true));
    assert(!IsRealOpponent(true, true, 5.0f, true));
    assert(!IsRealOpponent(true, false, 101.0f, true));
    assert(!IsRealOpponent(true, false, 5.0f, false));

    // A holder out of sight counts when it is a short walk away, not through the floor.
    assert(IsHolderAtHand(true, false, inf));
    assert(IsHolderAtHand(false, true, 5.0f));
    assert(!IsHolderAtHand(false, true, 60.0f));
    assert(!IsHolderAtHand(false, false, inf));

    // The group's fight restarts the streak: 15 s from its end, not from its beginning.
    std::uint32_t held = 0;
    for (std::uint32_t now = 1000; now <= 61000; now += 1000)
        assert(!ShouldBreakStuckCombat(IsStuckAlone(true, false, true), now, 15000, held));
    assert(!ShouldBreakStuckCombat(IsStuckAlone(true, false, false), 62000, 15000, held));
    assert(!ShouldBreakStuckCombat(IsStuckAlone(true, false, false), 76000, 15000, held));
    assert(ShouldBreakStuckCombat(IsStuckAlone(true, false, false), 77000, 15000, held));

    // A boss nobody sees, in a five-man dungeon: the bot leaves after 15 s, as in front of any other holder.
    auto const stuckOn = [&](bool seen, float walkDist, bool closing, bool fiveMan, bool groupFights)
    {
        bool const atHand = IsHolderAtHand(seen, walkDist < inf, walkDist);
        bool const holder = IsHolderProsecutingFight(true, atHand ? 14.0f : inf, ENGAGE_RANGE, closing);
        return IsStuckAlone(IsPhantomCombat(true, false, false, holder), IsHeldByRaidBoss(true, fiveMan), groupFights);
    };
    std::uint32_t onBoss = 0;
    assert(!ShouldBreakStuckCombat(stuckOn(false, 60.0f, false, true, false), 1000, 15000, onBoss));
    assert(!ShouldBreakStuckCombat(stuckOn(false, 60.0f, false, true, false), 15000, 15000, onBoss));
    assert(ShouldBreakStuckCombat(stuckOn(false, 60.0f, false, true, false), 16000, 15000, onBoss));
    assert(stuckOn(false, inf, false, true, false));
    // Seen, a short walk away, coming closer, or fought by another member: the bot stays.
    assert(!stuckOn(true, 60.0f, false, true, false));
    assert(!stuckOn(false, 5.0f, false, true, false));
    assert(!stuckOn(false, 60.0f, true, true, false));
    assert(!stuckOn(false, 60.0f, false, true, true));
    // A raid boss: never.
    assert(!stuckOn(false, 60.0f, false, false, false));

    // The streak: 15 s of continuous phantom combat; a gap restarts it; 0 switches it off.
    std::uint32_t since = 0;
    assert(!ShouldBreakStuckCombat(true, 1000, 15000, since));
    assert(since == 1000);
    assert(!ShouldBreakStuckCombat(true, 15999, 15000, since));
    assert(ShouldBreakStuckCombat(true, 16000, 15000, since));
    assert(!ShouldBreakStuckCombat(false, 17000, 15000, since));
    assert(since == 0);
    assert(!ShouldBreakStuckCombat(true, 18000, 15000, since));
    assert(!ShouldBreakStuckCombat(true, 32000, 15000, since));
    assert(ShouldBreakStuckCombat(true, 33000, 15000, since));
    assert(!ShouldBreakStuckCombat(true, 99000, 0, since));
    assert(since == 0);
    // Arming at ms 0 uses the 1 sentinel; a backward step never fires.
    assert(!ShouldBreakStuckCombat(true, 0, 15000, since));
    assert(since == 1);
    since = 5000;
    assert(!ShouldBreakStuckCombat(true, 4000, 1, since));

    // Read once a second, the streak holds; a bot that was on the combat engine meanwhile starts its 15 s over.
    assert(!IsStreakStale(5000, 0));
    assert(!IsStreakStale(6000, 5000));
    assert(!IsStreakStale(8000, 5000));
    assert(IsStreakStale(8001, 5000));
    assert(IsStreakStale(4000, 5000));
    std::uint32_t streak = 0;
    std::uint32_t lastRead = 0;
    auto const read = [&](std::uint32_t now)
    {
        if (IsStreakStale(now, lastRead))
            streak = 0;
        lastRead = now;
        return ShouldBreakStuckCombat(true, now, 15000, streak);
    };
    for (std::uint32_t now = 1000; now <= 10000; now += 1000)
        assert(!read(now));
    for (std::uint32_t now = 40000; now < 55000; now += 1000)  // 30 s of fight in between
        assert(!read(now));
    assert(read(55000));

    // The closing watch: the first sample closes, then only a 0.5 yd gain does.
    ClosingWatch w;
    assert(w.Tick(60.0f, CLOSING_STEP));
    assert(!w.Tick(60.0f, CLOSING_STEP));
    assert(!w.Tick(59.6f, CLOSING_STEP));
    assert(w.Tick(59.4f, CLOSING_STEP));
    assert(!w.Tick(70.0f, CLOSING_STEP));  // walking away from a stopped holder is no progress
    w.Reset();
    assert(w.Tick(70.0f, CLOSING_STEP));

    // The timeout: the old key first, clamped, 0 or negative off.
    assert(TimeoutMs(-1.0f, 15.0f) == 15000);
    assert(TimeoutMs(30.0f, 15.0f) == 30000);
    assert(TimeoutMs(0.0f, 15.0f) == 0);
    assert(TimeoutMs(-1.0f, 0.0f) == 0);
    assert(TimeoutMs(-1.0f, 500.0f) == 120000);
    return 0;
}
