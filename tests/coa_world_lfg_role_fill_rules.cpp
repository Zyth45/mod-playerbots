#include "CoaWorldLfgRoleFillRules.h"

#include <cassert>

using namespace CoaWorldLfgRoleFillRules;

int main()
{
    // The tank first, then the healer; a role a queued bot near the party covers is not made.
    assert(WantedRole(true, true, false, false) == Role::Tank);
    assert(WantedRole(true, true, true, false) == Role::Heal);
    assert(WantedRole(false, true, false, false) == Role::Heal);
    assert(WantedRole(false, true, false, true) == Role::None);
    assert(WantedRole(true, false, true, false) == Role::None);
    assert(WantedRole(false, false, false, false) == Role::None);

    // Two minutes in the queue first, then one bot every five minutes at most.
    time_t const now = 100000;
    assert(!PartyMayGetBot(WAIT_SECONDS - 1, 0, now));
    assert(PartyMayGetBot(WAIT_SECONDS, 0, now));
    assert(!PartyMayGetBot(600, now - PARTY_COOLDOWN_SECONDS + 1, now));
    assert(PartyMayGetBot(600, now - PARTY_COOLDOWN_SECONDS, now));

    // A bot that keeps its level beats one of the role that would be rebuilt.
    assert(Better({ false, 2 }, { true, 3 }));
    assert(!Better({ true, 30 }, { false, 0 }));
    // Both near, or both far: the one already of the role, then the nearest level.
    assert(Better({ true, 2 }, { false, 0 }));
    assert(Better({ true, 10 }, { false, 4 }));
    assert(Better({ false, 4 }, { false, 10 }));
    assert(!Better({ false, 1 }, { false, 1 }));

    // A healer 2 levels away queues by itself; a damage dealer 2 levels away changes specialization; anything further
    // is rebuilt at the leader's level.
    assert(FixFor({ true, 2 }) == Fix::None);
    assert(FixFor({ false, 2 }) == Fix::SwitchSpec);
    assert(FixFor({ false, 0 }) == Fix::SwitchSpec);
    assert(FixFor({ true, 3 }) == Fix::Rebuild);
    assert(FixFor({ false, 20 }) == Fix::Rebuild);
    return 0;
}
