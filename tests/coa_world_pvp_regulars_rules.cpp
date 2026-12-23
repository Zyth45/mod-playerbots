// Pure rules of the PvP regulars (src/Ai/Coa/World/CoaWorldPvpRegularsRules.h). Build and run it alone, no core.
#undef NDEBUG
#include "../src/Ai/Coa/World/CoaWorldPvpRegularsRules.h"

#include <cassert>
#include <set>

using namespace CoaWorldPvpRegularsRules;

int main()
{
    std::vector<Candidate> all;
    for (std::uint32_t i = 1; i <= 1368; ++i)
        all.push_back({ i * 7, std::uint8_t(i % 5 < 3 ? 0 : 1), std::uint8_t(12 + i % 21) });
    auto const picked = Pick(all, 5);
    std::set<std::uint32_t> const set(picked.begin(), picked.end());
    assert(picked.size() == 68 && set.size() == 68);

    // Both sides by their numbers, every class.
    std::uint32_t horde = 0;
    std::set<int> classes;
    for (Candidate const& c : all)
        if (set.contains(c.guid))
        {
            horde += c.team;
            classes.insert(c.clazz);
        }
    assert(horde >= 20 && horde <= 35 && classes.size() == 21);

    // The same whatever the order they are read in, and nearly the same with one more bot.
    std::vector<Candidate> reversed(all.rbegin(), all.rend());
    auto const again = Pick(reversed, 5);
    assert(std::set<std::uint32_t>(again.begin(), again.end()) == set);
    all.push_back({ 99999, 0, 12 });
    std::uint32_t kept = 0;
    for (std::uint32_t guid : Pick(all, 5))
        kept += set.contains(guid);
    assert(kept >= 66);

    assert(Pick(all, 0).empty() && Pick({}, 5).empty());
    assert(Pick(all, 100).size() == all.size() && Pick(all, 500).size() == all.size());
    assert(Pick({ { 1, 0, 12 } }, 5).empty());  // a young realm: none yet

    assert(TakesPlace(false, false, 60, 99));  // off: as before
    assert(TakesPlace(true, true, 60, 99) && TakesPlace(true, false, 59, 99));
    assert(TakesPlace(true, false, 60, 19) && !TakesPlace(true, false, 60, 20));

    // One in five each minute, others the next one, and every bot within the hour: a battleground always fills.
    std::uint32_t now = 0, both = 0, never = 0;
    for (std::uint32_t guid = 1; guid <= 10000; ++guid)
    {
        bool const first = Turn(guid, 29000000) < OthersPassPct;
        now += first;
        both += first && Turn(guid, 29000001) < OthersPassPct;
        bool any = false;
        for (std::uint32_t m = 0; m < 60; ++m)
            any = any || Turn(guid, 29000000 + m) < OthersPassPct;
        never += !any;
    }
    assert(now > 1800 && now < 2200 && both > 250 && both < 550 && never < 5);

    assert(WorthHonor(false, 57, false, 0, 75000) && WorthHonor(true, 57, true, 0, 75000));
    assert(WorthHonor(true, 65, false, 0, 75000) && WorthHonor(true, 68, false, 0, 75000));
    assert(!WorthHonor(true, 57, false, 67499, 75000) && WorthHonor(true, 57, false, 67500, 75000));
    return 0;
}
