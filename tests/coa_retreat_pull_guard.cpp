// The retreat pull guard (src/Ai/Coa/Combat/PullGuard/CoaRetreatPullGuardRule.h). Idea from prosbloom225.
#include "Ai/Coa/Combat/PullGuard/CoaRetreatPullGuardRule.h"

#include <cassert>
#include <cstddef>
#include <vector>

using namespace CoaRetreatPullGuardRule;

int main()
{
    // Taragaman's platform (bench, 25/12): the healer stood on the rock at -240.3 143.4 -18.7 and ended in the lava
    // at -237.3 138.3 -34.0, 5.9 yd away. The rock beside it, where another bot stopped, stays open to a step.
    assert(GoesOverLedge(-18.7f, -34.0f, 5.9f));
    assert(!GoesOverLedge(-18.7f, -18.8f, 4.5f));
    assert(!GoesOverLedge(-18.7f, -15.0f, 1.0f));  // up is no ledge
    assert(!GoesOverLedge(0.0f, -5.0f, 5.0f));     // a slope of 45 degrees is walked
    assert(GoesOverLedge(0.0f, -5.1f, 5.0f));

    // The bot stands at the origin and steps 5 yd along +x.
    float const sx = 0.0f, sy = 0.0f, sz = 0.0f;

    // Segment crossing: a mob 23 yd ahead with a 20 yd aggro radius; the step ends 18 yd from it.
    Hazard const ahead{23.0f, 0.0f, 0.0f, 20.0f};
    assert(ahead.Depth(sx, sy, sz, 5.0f, 0.0f, 0.0f) > 1.9f);
    assert(ahead.Depth(sx, sy, sz, 5.0f, 0.0f, 0.0f) < 2.1f);
    // A mob beside the path: the closest point of the step (mid-way) is inside its sphere, the end is not.
    Hazard const beside{2.5f, 19.9f, 0.0f, 20.0f};
    assert(beside.Depth(sx, sy, sz, 5.0f, 0.0f, 0.0f) > 0.0f);

    // Behind the start: a step away from the mob never blocks, even when the bot already stands in its sphere.
    Hazard const inside{18.0f, 0.0f, 0.0f, 20.0f};
    assert(inside.Depth(sx, sy, sz, 5.0f, 0.0f, 0.0f) > 0.0f);
    assert(inside.Depth(sx, sy, sz, -5.0f, 0.0f, 0.0f) == 0.0f);
    assert(ahead.Depth(sx, sy, sz, 0.0f, 5.0f, 0.0f) == 0.0f);  // sideways: no closer to it
    assert(ahead.Depth(sx, sy, sz, sx, sy, sz) == 0.0f);        // no step at all

    // Outside the radius: the step stays clear of the sphere (a mob far ahead, or on another floor).
    Hazard const far{40.0f, 0.0f, 0.0f, 20.0f};
    assert(far.Depth(sx, sy, sz, 5.0f, 0.0f, 0.0f) == 0.0f);
    Hazard const above{3.0f, 0.0f, 21.0f, 20.0f};
    assert(above.Depth(sx, sy, sz, 5.0f, 0.0f, 0.0f) == 0.0f);
    Hazard const noAggro{3.0f, 0.0f, 0.0f, 0.0f};
    assert(noAggro.Depth(sx, sy, sz, 5.0f, 0.0f, 0.0f) == 0.0f);

    // The penalty sums the depths: free steps score 0, two spheres crossed score more than one.
    std::vector<Hazard> const hazards = {ahead, far};
    assert(StepPenalty(hazards, sx, sy, sz, 0.0f, 5.0f, 0.0f) == 0.0f);
    assert(StepPenalty({ahead, inside}, sx, sy, sz, 5.0f, 0.0f, 0.0f) >
           StepPenalty({ahead}, sx, sy, sz, 5.0f, 0.0f, 0.0f));

    // Fallback choice: every step put aside, the least deep one is taken, the first one on a tie.
    assert((LeastBadStep({3.0f, 0.5f, 2.0f}) == 1));
    assert((LeastBadStep({1.0f, 1.0f, 4.0f}) == 0));
    assert((LeastBadStep({}) == 0));

    // The search reaches the step plus the 45 yd aggro cap, never less than the cap.
    assert(SearchRadius(5.0f) == 50.0f);
    assert(SearchRadius(-1.0f) == MAX_AGGRO_YARDS);
    return 0;
}
