// CoA 3.5: a walk to an unreachable target is not searched again at every tick (CoaPathRetryRules.h).
#include "CoaPathRetryRules.h"

#include <cassert>

using namespace CoaPathRetry;

int main()
{
    State s;
    // Nothing tried yet: a search is allowed, nothing is known of the target.
    assert(s.MayTry(7, 1000));
    assert(!s.Unreachable(7, 1000));
    assert(!s.Heading(7));

    // A way found: the bot walks it, no new search before RETRY_MS.
    s.Note(7, 1000, true, 20000);
    assert(s.Heading(7));
    assert(!s.Heading(8));
    assert(!s.MayTry(7, 1000 + RETRY_MS - 1));
    assert(s.MayTry(7, 1000 + RETRY_MS));
    // Another target is searched at once.
    assert(s.MayTry(8, 1001));

    // No way: the target is left for the whole block, then tried again.
    s.Note(7, 5000, false, 20000);
    assert(!s.Heading(7));
    assert(s.Unreachable(7, 5000 + RETRY_MS));
    assert(!s.MayTry(7, 5000 + 19999));
    assert(!s.Unreachable(7, 25000));
    assert(s.MayTry(7, 25000));
    assert(!s.Unreachable(8, 6000));

    // Across the wrap of getMSTime().
    uint32_t const nearWrap = 0xFFFFFF00u;
    s.Note(9, nearWrap, false, 20000);
    assert(s.Unreachable(9, nearWrap + 1000));  // wrapped past 0
    assert(!s.MayTry(9, nearWrap + 1000));
    assert(s.MayTry(9, nearWrap + 20000));
    s.Note(9, nearWrap, true, 0);
    assert(!s.MayTry(9, nearWrap + RETRY_MS - 1));
    assert(s.MayTry(9, nearWrap + RETRY_MS));
    return 0;
}
