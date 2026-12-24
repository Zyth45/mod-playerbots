// Mr. Smite's Retaliation: the melee bots hold their specials in heroic and mythic, the tank and the white hits go on.
#include "Ai/Coa/Combat/CoaCounterRule.h"

#include <cassert>
#include <cstdio>

int main()
{
    using namespace CoaCounterRule;
    assert(!Find(36, 646, 0) && Find(36, 646, 1) && Find(36, 646, 2));
    assert(Find(36, 646, 1)->aura == 2102577);
    assert(!Find(36, 647, 1) && !Find(389, 646, 1));
    assert(Holds(true, false, true));
    assert(!Holds(true, true, true) && !Holds(false, false, true) && !Holds(true, false, false));
    std::puts("coa_counter_rule: ok");
    return 0;
}
