// The Manastorm ground effects: who leaves which marker, and how far.
#include "Ai/Coa/Combat/Manastorm/CoaManastormZonesRule.h"
#include "Ai/Coa/Gardes/GroundHazards/CoaHazardKernel.h"

#include <cassert>
#include <cstdio>

int main()
{
    namespace R = CoaManastormZonesRule;
    static_assert(R::SLACK > R::HOLD);
    for (R::Zone const& zone : R::ZONES)
    {
        float const rim = zone.hit + R::BODY;
        CoaHazard::LiveSet const live = {{0, 0, 0, rim, R::HEIGHT, rim, R::HOLD, R::SLACK, true}};
        assert(CoaHazard::NearestVacate(live, zone.hit, 0, 0).ok);
        // Where the retreat aims, the bot is out for good: no keep-out, no danger band.
        float const aim = rim + R::SLACK;
        assert(!CoaHazard::PointIsHot(live, aim, 0, 0) && !CoaHazard::PointIsInVacateBand(live, aim, 0, 0));
        // Another floor of the building is not concerned.
        assert(!CoaHazard::NearestVacate(live, 0, 0, 20).ok);
        assert(R::Find(zone.entry) == &zone && R::Concerns(zone, true));
    }
    assert(!R::Find(646) && !R::Find(0));
    assert(R::Find(663025) && R::Concerns(*R::Find(663025), false));
    assert(R::Find(663028) && !R::Concerns(*R::Find(663028), false));  // a warrior stays on its target
    assert(R::Find(663029));
    assert(R::Find(80914));
    assert(R::Find(80913));
    assert(R::Find(80925) && !R::Find(80924));  // the wisp itself does not hurt
    std::puts("coa_manastorm_zones: ok");
    return 0;
}
