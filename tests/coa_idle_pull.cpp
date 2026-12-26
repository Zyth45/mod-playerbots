// Which creatures an enemy area spell would pull (src/Ai/Coa/CoaIdlePullRules.h).
#include "Ai/Coa/CoaIdlePullRules.h"

#undef NDEBUG
#include <cassert>

using namespace CoaIdlePullRules;

int main()
{
    constexpr float radius = 15.0f;  // Continuum Restoration
    constexpr float size = 1.5f;

    // Scholomance, where she woke: Jandice asleep a floor below, the spell aimed at the tank above her.
    assert(WouldPull(true, false, 268.2f - 262.3f, 73.6f - 75.1f, 95.9f - 110.0f, size, radius, DISPEL_MARGIN));
    // Two floors below: out of the area, the spell goes.
    assert(!WouldPull(true, false, 5.9f, -1.5f, -28.0f, size, radius, DISPEL_MARGIN));

    // Nobody asleep around: already in the fight, or dead.
    assert(!WouldPull(true, true, 5.0f, 0.0f, 0.0f, size, radius, DISPEL_MARGIN));
    assert(!WouldPull(false, false, 5.0f, 0.0f, 0.0f, size, radius, DISPEL_MARGIN));

    // A Conjure Storm (8 yards) and a guard asleep 7 yards from its middle, behind a wall or not: held.
    assert(WouldPull(true, false, 7.0f, 0.0f, 0.0f, size, 8.0f, 0.0f));
    assert(!WouldPull(true, false, 9.6f, 0.0f, 0.0f, size, 8.0f, 0.0f));

    // The margin: a pack just outside the area holds a dispel, not an area attack.
    assert(WouldPull(true, false, 18.0f, 0.0f, 0.0f, size, radius, DISPEL_MARGIN));
    assert(!WouldPull(true, false, 18.0f, 0.0f, 0.0f, size, radius, 0.0f));
    assert(!WouldPull(true, false, 20.0f, 0.0f, 0.0f, size, radius, DISPEL_MARGIN));

    // Members 1 to 3, spells 10 (an area) and 20 (one ally). Member 1 stands near a pack asleep.
    std::vector<int> const members{1, 2, 3};
    std::vector<int> aside;
    int castOn = 0;
    int castSpell = 0;
    auto const setAside = [&](int spell) { aside.push_back(spell); };

    // Only the area dispel works on them: held on the first, it goes on the second and is not set aside.
    assert(DispelFirstClear(members, std::vector<int>{10}, [&](int member, int spell)
    {
        if (member == 1)
            return Tried::Held;
        castOn = member;
        castSpell = spell;
        return Tried::Cast;
    }, setAside));
    assert(castOn == 2 && castSpell == 10 && aside.empty());

    // The other dispel frees the first member at once.
    assert(DispelFirstClear(members, std::vector<int>{10, 20}, [&](int member, int spell)
    {
        if (spell == 10)
            return Tried::Held;
        castOn = member;
        castSpell = spell;
        return Tried::Cast;
    }, setAside));
    assert(castOn == 1 && castSpell == 20 && aside.empty());

    // Held on everybody: set aside, once. A spell that had nothing to do is not.
    assert(!DispelFirstClear(members, std::vector<int>{10, 20}, [](int, int spell)
        { return spell == 10 ? Tried::Held : Tried::No; }, setAside));
    assert(aside.size() == 1 && aside[0] == 10);

    // Nobody to dispel.
    assert(!DispelFirstClear(std::vector<int>{}, std::vector<int>{10}, [](int, int) { return Tried::Cast; }, setAside));
    assert(aside.size() == 1);
    return 0;
}
