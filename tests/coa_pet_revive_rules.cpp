// CoA 3.4.4: a bot raises its dead pet (CoaPetReviveRules.h).
#include "CoaPetReviveRules.h"

#include <cassert>

using namespace CoaPetRevive;

int main()
{
    // A class without a pet: nothing is done, first test (user, 05/12).
    assert(!HasAnyPet(false, false));
    assert(HasAnyPet(true, false) && HasAnyPet(false, true));
    assert(!Wants(false, false, true, false, false, false, false, false));

    // Out of a fight: the dead pet is raised; nothing without a dead pet or a spell for it.
    assert(Wants(true, true, true, false, false, false, false, false));
    assert(!Wants(false, true, true, false, false, false, false, false));
    assert(!Wants(true, false, true, false, false, false, false, false));
    // Never dead, mounted, in flight or already casting.
    assert(!Wants(true, true, false, false, false, false, false, false));
    assert(!Wants(true, true, true, true, false, false, false, false));
    assert(!Wants(true, true, true, false, true, false, false, false));
    assert(!Wants(true, true, true, false, false, true, false, false));
    // In a fight (a duel included): only while nothing hits the bot.
    assert(Wants(true, true, true, false, false, false, true, false));
    assert(!Wants(true, true, true, false, false, false, true, true));

    // Tries: 10 s between two, a 10 min pause after three; then three more.
    Tries t;
    assert(t.May(0));
    t.Tried(1000);
    assert(!t.May(1000 + RETRY_MS - 1) && t.May(1000 + RETRY_MS));
    t.Tried(11000);
    assert(t.Count() == 2 && t.May(21000));
    t.Tried(21000);
    assert(t.Count() == 0 && !t.May(21000 + RETRY_MS) && !t.May(21000 + GIVE_UP_MS - 1) && t.May(21000 + GIVE_UP_MS));

    // No spell to raise the pet: the long pause at once.
    Tries p;
    p.Pause(5000);
    assert(!p.May(5000 + RETRY_MS) && p.May(5000 + GIVE_UP_MS) && p.Count() == 0);
    // Tries long past no longer count: a pet that died again later gets its three tries.
    Tries o;
    o.Tried(0);
    o.Tried(RETRY_MS);
    assert(o.Count() == 2);
    o.Tried(RETRY_MS + RETRY_MS + GIVE_UP_MS + 1);
    assert(o.Count() == 1);

    // Due: every bot once per period, spread by guid.
    for (uint32_t guid : {1u, 7u, 4242u})
    {
        int turns = 0;
        for (uint64_t now = 0; now < 10 * PERIOD_MS; now += 50)
            turns += Due(now, guid, 50) ? 1 : 0;
        assert(turns == 10);
    }
    assert(!Due(5, 1, 0));
    return 0;
}
