// A bot does not interrupt a player's cast the instant it starts.
#include "Ai/Coa/Combat/CoaPvpReactionRule.h"

#include <cassert>
#include <cstdio>
#include <set>

int main()
{
    using namespace CoaPvpReactionRule;
    std::set<std::uint32_t> seen;
    for (std::uint32_t bot = 1; bot <= 2000; ++bot)
    {
        std::uint32_t const d = DelayMs(bot, 93319, 3000);
        assert(d >= FASTEST_MS && d <= SLOWEST_MS && d == DelayMs(bot, 93319, 3000));
        seen.insert(d);
        assert(!Seen(bot, 93319, 3000, 3000) && !Seen(bot, 93319, 3000, 2751) && Seen(bot, 93319, 3000, 2350));
        assert(DelayMs(bot, 93319, 400) <= 200);  // a short cast can still be stopped
    }
    assert(seen.size() > 200);          // the bots do not all kick at the same instant
    assert(Seen(1, 2, 0, 0));           // no cast time to read: at once, as before
    std::puts("coa_pvp_reaction_rule: ok");
    return 0;
}
