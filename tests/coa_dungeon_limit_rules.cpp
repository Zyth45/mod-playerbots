// CoA 3.7: a bot turned away from a dungeon by the hourly limit tells its group, once per copy (CoaDungeonLimitRules.h).
#include "CoaDungeonLimitRules.h"

#include <cassert>

using CoaDungeonLimitRules::Told;

int main()
{
    Told told;
    // At the door before the player, then summoned once the player is in copy 71: one refusal, one line.
    assert(told.Say(1, 36, 0, 1000));
    assert(!told.Say(1, 36, 0, 1030));
    assert(!told.Say(1, 36, 71, 1060));
    assert(!told.Say(1, 36, 71, 3000));  // summoned again and again into the same copy
    // The next copy of the same dungeon, and another dungeon: told again.
    assert(told.Say(1, 36, 72, 3100));
    assert(told.Say(1, 43, 80, 3200));
    assert(!told.Say(1, 36, 72, 3300));  // the first dungeon is not forgotten for it
    // Each bot for itself.
    assert(told.Say(2, 36, 72, 3300));
    // The player reset the dungeon and waits outside: a new copy.
    assert(told.Say(1, 36, 0, 3400));
    // At a door long after: another try, not the same one.
    assert(!told.Say(1, 36, 0, 3400 + Told::SAME_DOOR_SECONDS - 1));
    assert(told.Say(1, 36, 0, 3400 + Told::SAME_DOOR_SECONDS));
    assert(told.Say(3, 48, 0, 10000) && told.Say(3, 48, 90, 10000 + Told::SAME_DOOR_SECONDS));
    // Kept for three hours, then forgotten.
    assert(told.Say(4, 48, 95, 20000) && !told.Say(4, 48, 95, 20000 + Told::KEPT_SECONDS - 1));
    assert(told.Say(4, 48, 95, 20000 + Told::KEPT_SECONDS));
    return 0;
}
