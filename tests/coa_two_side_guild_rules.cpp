#include "CoaTwoSideGuildRules.h"

#include <cassert>

using namespace CoaTwoSideGuildRules;

int main()
{
    // Opposite factions, same guild, mixed groups allowed: accepted.
    assert(!Refuses(true, true, 5, 5));
    // Same guild but the core forbids mixed groups: refused.
    assert(Refuses(true, false, 5, 5));
    // Another guild, or no guild at all, with mixed groups allowed: refused.
    assert(Refuses(true, true, 5, 6));
    assert(Refuses(true, true, 0, 0));
    assert(Refuses(true, true, 5, 0) && Refuses(true, true, 0, 5));
    // Same faction: never refused here, whatever the guilds and the setting.
    assert(!Refuses(false, false, 0, 0) && !Refuses(false, true, 5, 6));
    return 0;
}
