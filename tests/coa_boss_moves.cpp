#include "Ai/Coa/CoaBossMovesRule.h"

#include <cassert>

using namespace CoaBossMovesRule;

int main()
{
    assert(Arrives(10.0f, 0.0f, 10.0f, 0.0f, 10.0f, 10.0f));
    // A wall three yards before the spot: another turn is tried.
    assert(!Arrives(10.0f, 0.0f, 7.0f, 0.0f, 7.0f, 10.0f));
    assert(Arrives(10.0f, 0.0f, 9.2f, 0.0f, 9.2f, 10.0f));
    // It is there, but by the other door.
    assert(!Arrives(10.0f, 0.0f, 10.0f, 0.0f, 40.0f, 10.0f));
    assert(Arrives(1.0f, 0.0f, 1.0f, 0.0f, 5.0f, 1.0f));
    return 0;
}
