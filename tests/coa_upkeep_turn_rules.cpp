// Unit check for CoaUpkeepTurnRules.h (the turn of the random bots' upkeep).
#include "Bot/CoaUpkeepTurnRules.h"

#include <cassert>
#include <map>
#include <set>

using namespace CoaUpkeepTurnRules;
using Bots = std::vector<std::uint32_t>;

namespace
{
constexpr std::uint32_t BUDGET = 45;

Bots Range(std::uint32_t from, std::uint32_t to)
{
    Bots bots;
    for (std::uint32_t bot = from; bot < to; ++bot)
        bots.push_back(bot);
    return bots;
}

// One pass, every bot due: those it handled.
Bots Pass(Bots const& bots, std::uint32_t& last)
{
    Bots seen = InTurn(bots, last);
    seen.resize(std::min<std::size_t>(seen.size(), BUDGET));
    if (!seen.empty())
        last = seen.back();
    return seen;
}

std::uint32_t Passes(std::size_t bots) { return std::uint32_t((bots + BUDGET - 1) / BUDGET); }
}  // namespace

int main()
{
    assert((InTurn({30, 10, 20}, 0) == Bots{10, 20, 30}) && (InTurn({30, 10, 20}, 10) == Bots{20, 30, 10}));
    // The last one is gone, or was the highest id; nobody online.
    assert((InTurn({30, 10, 20}, 15) == Bots{20, 30, 10}) && (InTurn({30, 10, 20}, 30) == Bots{10, 20, 30}));
    assert(InTurn({}, 5).empty() && (InTurn({7}, 7) == Bots{7}));

    assert(Share(0) == 1 && Share(1) == 1 && Share(45) == 45);
    // The countdown of a pass, every bot due: one for a share of none, not all of them.
    for (std::uint32_t asked : {0u, 1u, 45u})
    {
        std::uint32_t left = Share(asked);
        std::uint32_t handled = 0;
        for (std::uint32_t i = 0; i < 1000 && left; ++i, --left)
            ++handled;
        assert(handled == std::max(asked, 1u));
    }

    // Every bot within ceil(N / 45) passes, from any starting point, and none twice in a pass.
    for (std::uint32_t count : {1u, 44u, 45u, 46u, 400u, 1000u, 3000u})
        for (std::uint32_t start : {0u, 1u, count / 2, count, count + 50})
        {
            Bots const bots = Range(1, count + 1);
            std::uint32_t last = start;
            std::set<std::uint32_t> seen;
            for (std::uint32_t pass = 0; pass < Passes(count); ++pass)
            {
                Bots const handled = Pass(bots, last);
                assert(std::set<std::uint32_t>(handled.begin(), handled.end()).size() == handled.size());
                seen.insert(handled.begin(), handled.end());
            }
            assert(seen.size() == count);
        }

    // The list shrinks and grows between two passes: a bot that stays online waits no longer than the largest list asks.
    std::uint32_t last = 0;
    std::map<std::uint32_t, std::uint32_t> seenAt;
    Bots const staying = Range(1000, 1300);
    for (std::uint32_t pass = 1; pass <= 200; ++pass)
    {
        Bots bots = staying;
        // 0 to 299 others around them, other ones at each pass, under and over their ids.
        for (std::uint32_t i = 0; i < pass * 37 % 300; ++i)
            bots.push_back(i % 2 ? 1 + (pass * 13 + i) % 999 : 1300 + (pass * 7 + i) % 999);
        std::sort(bots.begin(), bots.end());
        bots.erase(std::unique(bots.begin(), bots.end()), bots.end());
        for (std::uint32_t bot : Pass(bots, last))
            seenAt[bot] = pass;
        for (std::uint32_t bot : staying)
            // The others change at each pass, so more of them than one list holds pass before it: one list more at most.
            assert(pass - seenAt[bot] < 2 * Passes(staying.size() + 299));
    }
    // It only shrinks: within what the first list asked.
    for (std::uint32_t start : {0u, 500u, 999u})
    {
        last = start;
        std::set<std::uint32_t> seen;
        for (std::uint32_t pass = 0; pass < Passes(1000); ++pass)
            for (std::uint32_t bot : Pass(Range(1 + pass * 5, 1001 - pass * 5), last))
                seen.insert(bot);
        for (std::uint32_t bot : Range(1 + Passes(1000) * 5, 1001 - Passes(1000) * 5))
            assert(seen.count(bot));
    }

    // The waits: a bot that is not free or is gone does not wait, one handled waits from then on.
    Waits waits;
    waits.Seen(1, true, 100);
    waits.Seen(2, true, 100);
    waits.Seen(3, false, 100);
    waits.EndPass();
    assert(waits.Size() == 2 && waits.Longest(160) == 60 && waits.Over(160, 60) == 0 && waits.Over(161, 60) == 2);
    waits.Done(1, 160);
    waits.Done(3, 160);
    waits.Seen(1, true, 180);
    waits.Seen(2, true, 180);
    waits.EndPass();
    assert(waits.Longest(200) == 100 && waits.Over(200, 60) == 1);
    waits.Seen(1, true, 220);
    waits.Seen(2, false, 220);
    waits.EndPass();
    assert(waits.Size() == 1 && waits.Longest(220) == 60);
    waits.EndPass();
    assert(waits.Size() == 0 && waits.Longest(300) == 0);
    return 0;
}
