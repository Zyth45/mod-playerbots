#include "CoaBgGuildFirstRules.h"

#include <cassert>

using namespace CoaBgGuildFirstRules;

int main()
{
    // Squid World or self-found, a player of guild 7 with 3 of its bots online in the bracket.
    uint32_t const guild = FavouredGuild(15, true, 7, 3);
    assert(guild == 7);
    // A bot of the guild: at once. Another bot: 15 s after the player queued, what is left of it later on.
    assert(WaitMs(15, guild, 7, 0) == 0);
    assert(WaitMs(15, guild, 0, 0) == 15000);
    assert(WaitMs(15, guild, 9, 4000) == 11000);
    assert(WaitMs(15, guild, 9, 15000) == 0 && WaitMs(15, guild, 9, 60000) == 0);

    // No wait for anyone: no guild, no guild bot online, the key at 0, a realm where bots are rebuilt (CoA).
    assert(FavouredGuild(15, true, 0, 3) == 0);
    assert(FavouredGuild(15, true, 7, 0) == 0);
    assert(FavouredGuild(0, true, 7, 3) == 0);
    assert(FavouredGuild(15, false, 7, 3) == 0);
    assert(WaitMs(15, 0, 9, 0) == 0);
    return 0;
}
