// The Greench's reindeer (src/Ai/Coa/Combat/Greench/CoaGreenchRule.h).
#include "Ai/Coa/Combat/Greench/CoaGreenchRule.h"

#include <cassert>

using namespace CoaGreenchRule;

int main()
{
    assert(Decide(false, true, true, true, 10.0f) == Step::NONE);   // he is on the ground
    assert(Decide(true, false, true, true, 10.0f) == Step::NONE);   // others throw
    assert(Decide(true, true, false, true, 10.0f) == Step::FETCH);
    assert(Decide(true, true, false, false, 10.0f) == Step::FETCH); // ready before the swoop
    assert(Decide(true, true, true, false, 10.0f) == Step::NONE);   // too high: fight the wave
    assert(Decide(true, true, true, true, 33.0f) == Step::THROW);
    assert(Decide(true, true, true, true, 50.0f) == Step::APPROACH);

    // Ranged first, then by guid; three of them.
    std::vector<Candidate> const raid = {{1, false}, {9, true}, {5, true}, {2, false}};
    assert(IsThrower(raid, 5) && IsThrower(raid, 9) && IsThrower(raid, 1));
    assert(!IsThrower(raid, 2) && !IsThrower(raid, 42));
    assert(IsThrower({{7, false}}, 7) && !IsThrower({}, 7));
    return 0;
}
