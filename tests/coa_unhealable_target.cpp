#include "CoaUnhealableTargetRules.h"

#include <cassert>

int main()
{
    using namespace CoaUnhealable;

    // The healing taken multiplier: no aura (1), a partial cut (-50% gives 0.5), a full cut (-100% gives 0), a
    // stronger or a doubled one (0 or less). Only the full cut and beyond block the heals.
    assert(!CannotBeHealed(1.0f));
    assert(!CannotBeHealed(0.5f));
    assert(!CannotBeHealed(0.01f));
    assert(CannotBeHealed(0.0f));
    assert(CannotBeHealed(-0.5f));

    // Nobody offered: nothing to heal, last resort allowed or not.
    {
        TargetPick<int> pick(100.0f);
        assert(pick.Get(true, -1) == -1 && pick.Get(false, -1) == -1);
    }

    // Healable members only: the lowest score wins.
    {
        TargetPick<int> pick(100.0f);
        pick.Offer(60.0f, 1, false);
        pick.Offer(40.0f, 2, false);
        pick.Offer(80.0f, 3, false);
        assert(pick.Get(true, -1) == 2 && pick.Get(false, -1) == 2);
    }

    // A score at the ceiling is never picked (full health in the generic value).
    {
        TargetPick<int> pick(100.0f);
        assert(!pick.Worth(100.0f, false) && !pick.Worth(100.0f, true));
        pick.Offer(100.0f, 1, false);
        pick.Offer(100.0f, 2, true);
        assert(pick.Get(true, -1) == -1);
    }

    // An unhealable member lower than a healable one: the healable one is healed, in either order.
    {
        TargetPick<int> pick(100.0f);
        pick.Offer(10.0f, 1, true);
        pick.Offer(90.0f, 2, false);
        assert(pick.Get(true, -1) == 2);
    }
    {
        TargetPick<int> pick(100.0f);
        pick.Offer(90.0f, 2, false);
        pick.Offer(10.0f, 1, true);
        assert(pick.Get(true, -1) == 2);
    }

    // Once a healable member is held, an unhealable one is not worth the costly tests (range, sight).
    {
        TargetPick<int> pick(100.0f);
        pick.Offer(90.0f, 2, false);
        assert(!pick.Worth(5.0f, true));
        assert(pick.Worth(5.0f, false));
    }

    // The only one hurt cannot be healed: the generic value takes it as a last resort, the smart heal does not.
    {
        TargetPick<int> pick(100.0f);
        pick.Offer(30.0f, 1, true);
        assert(pick.Get(true, -1) == 1);
        assert(pick.Get(false, -1) == -1);
    }

    // Several unhealable members only: the lowest of them is the last resort.
    {
        TargetPick<int> pick(100.0f);
        pick.Offer(50.0f, 1, true);
        pick.Offer(20.0f, 2, true);
        pick.Offer(70.0f, 3, true);
        assert(pick.Get(true, -1) == 2);
    }

    // Equal scores: the first offered stays, as with the stock minimum.
    {
        TargetPick<int> pick(100.0f);
        pick.Offer(50.0f, 1, false);
        pick.Offer(50.0f, 2, false);
        assert(pick.Get(true, -1) == 1);
    }

    // The smart heal's ceiling and negative scores (tank, carrier and critical bonuses).
    {
        TargetPick<int> pick(1000.0f);
        pick.Offer(-40.0f, 1, false);
        pick.Offer(-55.0f, 2, false);
        assert(pick.Get(false, -1) == 2);
    }

    return 0;
}
