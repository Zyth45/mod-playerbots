// CoA 3.5: an alt on a mission does not wait forever to rest when it has nothing to eat (CoaMissionRestRules.h).
#include "CoaMissionRestRules.h"

#include <cassert>

using namespace CoaMissionRest;

int main()
{
    // Rested: it hunts at once, with or without a mana bar.
    assert(!Waits(60.0f, 40.0f, false, 0));
    assert(!Waits(80.0f, -1.0f, false, 0));
    // Between the floor and rested: a short wait, then it hunts (it stood for minutes at 50 %).
    assert(Waits(50.0f, 30.0f, false, 0));
    assert(Waits(50.0f, 30.0f, false, WAIT_MS - 1));
    assert(!Waits(50.0f, 30.0f, false, WAIT_MS));
    // Below the floor: longer, but not forever.
    assert(Waits(30.0f, -1.0f, false, WAIT_MS));
    assert(Waits(90.0f, 10.0f, false, FLOOR_WAIT_MS - 1));
    assert(!Waits(30.0f, 10.0f, false, FLOOR_WAIT_MS));
    // Eating or drinking: it waits for the meal to end.
    assert(Waits(50.0f, 30.0f, true, FLOOR_WAIT_MS * 2));
    assert(!Waits(70.0f, 50.0f, true, 0));
    return 0;
}
