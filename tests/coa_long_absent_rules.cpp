// Unit check for CoaLongAbsentRules.h (the long-absent bots in the draw of a server start).
#include "Bot/CoaLongAbsentRules.h"

#include <cassert>
#include <set>

using namespace CoaLongAbsentRules;

int main()
{
    constexpr std::int64_t Day = 86400, Now = 1000 * Day;
    assert(Absence(Now, Now - 11 * Day, 3600) == 11 * Day);
    assert(!Absence(Now, Now - 9 * Day, 3600));
    assert(!Absence(Now, Now - 40 * Day, 0));  // never played: a new bot, a reroll
    assert(!Absence(Now, 0, 3600));
    assert(GroupOf(true, 9) == 0 && GroupOf(true, 60) == 6 && GroupOf(true, 80) == 6 && GroupOf(false, 10) == 8);

    // 400 bots of two groups, the last 60 of the first one long absent: one place in four at most, from the longest.
    std::vector<Candidate> all;
    for (std::size_t i = 0; i < 400; ++i)
        all.push_back({ i % 2, i % 2 == 0 && i >= 280 ? std::int64_t(10 * Day + i) : 0, true });
    Shares shares{};
    std::vector<bool> ahead;
    std::vector<std::size_t> order = Order(all, shares, ahead);
    assert(std::set<std::size_t>(order.begin(), order.end()).size() == all.size());  // nobody lost, nobody twice
    std::uint32_t seen = 0, moved = 0;
    for (std::size_t i = 0; i < order.size(); ++i)
    {
        assert(all[order[i]].group == all[i].group);  // each place keeps its faction and level band
        if (all[i].group == 1)
            assert(order[i] == i);  // a group without a long-absent bot: the draw as it was
        else
        {
            ++seen;
            moved += ahead[order[i]] ? 1 : 0;
            assert(moved * OneIn <= seen);
        }
    }
    assert(order[6] == 398 && ahead[398]);  // the fourth place of the group, to the longest away
    assert(moved > 0);

    // Nobody long absent: nothing moves.
    std::vector<Candidate> none(50, Candidate{ 3, 0, true });
    order = Order(none, shares, ahead);
    for (std::size_t i = 0; i < order.size(); ++i)
        assert(order[i] == i && !ahead[i]);

    // One that cannot log in (online already, a race left out) neither moves nor counts as a place.
    std::vector<Candidate> held{ { 0, 0, true }, { 0, 0, false }, { 0, 0, true }, { 0, 0, true }, { 0, 0, true },
                                 { 0, 20 * Day, false }, { 0, 12 * Day, true } };
    order = Order(held, shares, ahead);
    assert((order == std::vector<std::size_t>{ 0, 1, 2, 3, 6, 5, 4 }));

    // Small batches add up: a group drawn two at a time gets its share too.
    std::vector<Candidate> two{ { 0, 0, true }, { 0, 0, true }, { 0, 12 * Day, true } };
    order = Order(two, shares, ahead);
    assert(order[0] == 0 && order[1] == 1);
    shares[0] = { 2, 0 };
    order = Order(two, shares, ahead);
    assert(order[0] == 0 && order[1] == 2 && ahead[2]);
    shares[0] = { 4, 1 };
    order = Order(two, shares, ahead);
    assert(order[1] == 1);
    // A member of a real player's guild keeps its place; the next one gives its own.
    std::vector<Candidate> guild{ { 0, 0, true }, { 0, 0, true }, { 0, 0, true }, { 0, 0, true, true }, { 0, 0, true },
                                  { 0, 12 * Day, true } };
    order = Order(guild, Shares{}, ahead);
    assert((order == std::vector<std::size_t>{ 0, 1, 2, 3, 5, 4 }));
    for (Candidate& one : guild)
        one.kept = true;
    order = Order(guild, Shares{}, ahead);
    assert((order == std::vector<std::size_t>{ 0, 1, 2, 3, 4, 5 }));
    return 0;
}
