#include "CoaFlightMasterRules.h"

#include <cassert>

using namespace CoaFlightMasterRules;

int main()
{
    // A bot on its own next to a flight master of the other faction: neither picked nor hit.
    Facts const alone{ true, true, false, false, false };
    assert(Spared(alone));

    Facts f = alone; f.flightMaster = false; assert(!Spared(f));  // any other creature
    f = alone; f.bot = false; assert(!Spared(f));                 // a real player
    f = alone; f.ledByPlayer = true; assert(!Spared(f));          // a player's bots, his character run as a bot or not
    f = alone; f.battleground = true; assert(!Spared(f));
    f = alone; f.alreadyFighting = true; assert(!Spared(f));      // it fights back, or helps its group
    return 0;
}
