// Where "avoid aoe" steps out of a ground cloud (src/Ai/Base/Actions/CoaStepOutRule.h).
#include "Ai/Base/Actions/CoaStepOutRule.h"

#include <cassert>
#include <cmath>
#include <vector>

using namespace CoaStepOutRule;

static bool Near(float a, float b) { return std::fabs(a - b) < 0.01f; }

int main()
{
    Target const none;
    std::vector<Circle> const noOthers;

    // One cloud, 5 yd reach, the bot 2 yd east of its centre: straight out east, 1.5 yd past the reach.
    {
        Circle const cloud{0.0f, 0.0f, 5.0f};
        std::vector<Spot> const spots = StepOutSpots(cloud, noOthers, 2.0f, 0.0f, 0.0f, Role::None, none);
        assert(spots.size() == 16);  // two rings of eight, none blocked
        assert(Near(spots[0].x, 6.5f) && Near(spots[0].y, 0.0f) && spots[0].tier == 0 && Near(spots[0].walk, 4.5f));
        for (Spot const& s : spots)
            assert(!Inside(cloud, s.x, s.y));
        for (size_t i = 1; i < spots.size(); ++i)
            assert(spots[i - 1].walk <= spots[i].walk);  // shorter walk first
    }

    // On the centre: out along the fallback angle (north here).
    {
        Circle const cloud{0.0f, 0.0f, 5.0f};
        std::vector<Spot> const spots = StepOutSpots(cloud, noOthers, 0.2f, 0.0f, 1.5707963f, Role::None, none);
        assert(Near(spots[0].walk, 6.5f) && Near(spots[1].walk, 6.5f));  // a ring is one walk from the centre
        assert(!spots.empty() && Near(spots[0].x, 0.0f) && Near(spots[0].y, 6.5f));
    }

    // Overlapping clouds: straight out east lands in the next cloud, so the bot goes round it at 45 degrees.
    {
        Circle const cloud{0.0f, 0.0f, 5.0f};
        std::vector<Circle> const others = {{8.0f, 0.0f, 5.0f}};
        std::vector<Spot> const spots = StepOutSpots(cloud, others, 2.0f, 0.0f, 0.0f, Role::None, none);
        assert(!spots.empty());
        for (Spot const& s : spots)
            assert(Clear(cloud, others, s.x, s.y));
        assert(std::fabs(spots[0].y) > 4.0f && Near(spots[0].x, 4.5962f));

        // Standing in both: a walk through the second cloud is allowed, the spot must still clear both.
        std::vector<Spot> const both = StepOutSpots(cloud, others, 4.0f, 0.0f, 0.0f, Role::None, none);
        assert(!both.empty() && Clear(cloud, others, both[0].x, both[0].y) && Near(both[0].x, 4.5962f));
    }

    // A circle the bot is not in (a telegraph marker) blocks the walk through it, not only the spot.
    {
        Circle const cloud{0.0f, 0.0f, 3.0f};
        std::vector<Circle> const others = {{3.0f, 0.0f, 1.0f}};
        std::vector<Spot> const spots = StepOutSpots(cloud, others, 1.0f, 0.0f, 0.0f, Role::None, none);
        assert(!spots.empty());
        for (Spot const& s : spots)
            assert(!(Near(s.y, 0.0f) && s.x > 0.0f));  // (4.5, 0) is clear but the way to it is not
        assert(std::fabs(spots[0].y) > 1.0f);
    }

    // Tank: the boss 10 yd east follows it. Never toward or past the boss: out to the side, no closer to it.
    {
        Circle const cloud{0.0f, 0.0f, 5.0f};
        Target boss;
        boss.present = true;
        boss.x = 10.0f;
        boss.y = 0.0f;
        std::vector<Spot> const spots = StepOutSpots(cloud, noOthers, 2.0f, 0.0f, 0.0f, Role::Tank, boss);
        assert(spots[0].tier == 0 && Near(spots[0].x, 0.0f) && Near(std::fabs(spots[0].y), 6.5f));
        assert(std::hypot(spots[0].x - boss.x, spots[0].y - boss.y) >= 8.0f);
        // Without a role the same bot steps straight east, toward the boss.
        std::vector<Spot> const plain = StepOutSpots(cloud, noOthers, 2.0f, 0.0f, 0.0f, Role::None, boss);
        assert(Near(plain[0].x, 6.5f));
        // The spot past the boss is kept, last tier: better out of the cloud than in it.
        bool kept = false;
        for (Spot const& s : spots)
            if (Near(s.x, 6.5f) && Near(s.y, 0.0f))
                kept = s.tier == 1;
        assert(kept);
    }

    // Melee: the boss stands on the rim east of the bot. Not over the boss's back, but within reach on its side.
    {
        Circle const cloud{0.0f, 0.0f, 3.0f};
        Target boss;
        boss.present = true;
        boss.x = 4.0f;
        boss.y = 0.0f;
        boss.meleeReach = 5.0f;
        std::vector<Spot> const spots = StepOutSpots(cloud, noOthers, 1.0f, 0.0f, 0.0f, Role::Melee, boss);
        assert(spots[0].tier == 0 && Near(spots[0].x, 3.1820f) && Near(std::fabs(spots[0].y), 3.1820f));
        std::vector<Spot> const plain = StepOutSpots(cloud, noOthers, 1.0f, 0.0f, 0.0f, Role::None, boss);
        assert(Near(plain[0].x, 4.5f) && Near(plain[0].y, 0.0f));
    }

    // Ranged: straight out would leave casting range of a target 27 yd west; 45 degrees keeps it.
    {
        Circle const cloud{0.0f, 0.0f, 5.0f};
        Target mob;
        mob.present = true;
        mob.x = -25.0f;
        mob.y = 0.0f;
        mob.minRange = 5.0f;
        mob.maxRange = 30.0f;
        std::vector<Spot> const spots = StepOutSpots(cloud, noOthers, 2.0f, 0.0f, 0.0f, Role::Ranged, mob);
        assert(spots[0].tier == 0 && Near(spots[0].x, 4.5962f));
    }

    // No valid point: a wider circle covers every ring; the caller keeps its old flee.
    {
        Circle const cloud{0.0f, 0.0f, 5.0f};
        std::vector<Circle> const others = {{0.0f, 0.0f, 100.0f}};
        assert(StepOutSpots(cloud, others, 2.0f, 0.0f, 0.0f, Role::None, none).empty());
    }

    // A channel stops only for a move made, when it ends outside, holds that move, and when it is the bot's own spell.
    assert(StopsChannel(true, true, true));
    assert(!StopsChannel(false, true, true));   // no danger, or no way out: a channelled heal goes on
    assert(!StopsChannel(true, false, true));   // a channel that allows moving
    assert(EndsOutside({10.0f, 0.0f, 8.0f}, 10.0f, 8.5f) && !EndsOutside({10.0f, 0.0f, 8.0f}, 10.0f, 7.5f));
    assert(!StopsChannel(true, true, false));   // an altar, a cube, a flag

    // No target: every spot fits.
    assert(FitsRole(Role::Tank, none, 0.0f, 0.0f, 5.0f, 5.0f));

    return 0;
}
