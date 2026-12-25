// The walk to cover in Taragaman's room (src/Ai/Dungeon/RFC/TaragamanWalkRule.h), with heights read in its map.
#include "Ai/Dungeon/RFC/TaragamanWalkRule.h"

#undef NDEBUG
#include <cassert>
#include <vector>

using namespace TaragamanWalkRule;

static bool Walk(float startZ, float endZ, std::vector<Sample> const& samples)
{
    return WalkIsSafe(startZ, endZ, int(samples.size()), [&](int i, float) { return samples[i]; });
}

static std::vector<Sample> Slope(float fromZ, float toZ, int yards)
{
    std::vector<Sample> samples;
    for (int i = 1; i <= yards; ++i)
        samples.push_back({true, fromZ + (toZ - fromZ) * i / yards, false});
    return samples;
}

int main()
{
    // Up the east slope to the platform: 2.8 yd higher, over 15 yd. Refused before, on the height alone.
    assert(Walk(-21.6f, -18.8f, Slope(-21.6f, -18.8f, 15)));
    // Down to the door.
    assert(Walk(-21.6f, -25.2f, Slope(-21.6f, -25.2f, 10)));

    // The edge of the platform: the pit is twenty yards below.
    std::vector<Sample> ledge = Slope(-18.8f, -18.8f, 5);
    ledge.push_back({true, -38.0f, false});
    ledge.push_back({true, -18.8f, false});
    assert(!Walk(-18.8f, -18.8f, ledge));

    // Lava anywhere on the way, and not only at its middle or its end.
    std::vector<Sample> lava = Slope(-18.8f, -18.8f, 9);
    lava[2].lava = true;
    assert(!Walk(-18.8f, -18.8f, lava));

    // No floor.
    assert(!Walk(-18.8f, -18.8f, {{false, -200000.0f, false}}));

    // A level floor twelve yards under the platform, without lava: not the floor of the spot.
    assert(!Walk(-31.0f, -18.8f, Slope(-31.0f, -31.0f, 6)));

    // No walk to make: right only on the floor of the spot.
    assert(Walk(-18.8f, -18.8f, {}));
    assert(!Walk(-31.0f, -18.8f, {}));

    // The height before each sample is handed over, to tell two floors apart.
    float seen = 0.0f;
    assert(WalkIsSafe(-18.0f, -19.5f, 2, [&](int i, float previousZ)
    {
        seen = previousZ;
        return Sample{true, i ? -19.5f : -18.5f, false};
    }));
    assert(seen == -18.5f);

    // Arrived is not enough once the rock is up: the bot must be hidden where it really stands.
    assert(JudgeArrival(2.0f, false, true, false) == Arrival::Walk);
    assert(JudgeArrival(0.2f, false, true, true) == Arrival::Stay);
    assert(JudgeArrival(0.2f, true, true, false) == Arrival::Stay);
    assert(JudgeArrival(0.2f, false, false, false) == Arrival::Stay);
    assert(JudgeArrival(0.2f, false, true, false) == Arrival::Exposed);

    // The spot that failed is not offered again, nor the ground right beside it; the next radius out is.
    assert(!SpotFailed(1.5f, 0.0f, {}));
    assert(SpotFailed(1.5f, 0.0f, {{1.5f, 0.0f}}));
    assert(SpotFailed(1.7f, 0.2f, {{1.5f, 0.0f}}));
    assert(!SpotFailed(2.0f, 0.0f, {{1.5f, 0.0f}}));
    return 0;
}
