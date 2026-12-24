#include "CoaWorldFreeRules.h"

#include <cassert>
#include <vector>

using namespace CoaWorldFreeRules;

int main()
{
    // Nothing known about it: left alone.
    assert(!Free({}));

    Doing idle;
    idle.inWorld = idle.alive = true;
    idle.combat = idle.moving = idle.grouped = idle.trade = idle.pvp = idle.instance = idle.lfg = idle.mastered = idle.lent = false;
    assert(Free(idle));

    // Any one of these, begun after it was picked, keeps it out of the run: at the door or not, seen or not.
    std::vector<Doing> busy(11, idle);
    busy[0].inWorld = false;
    busy[1].alive = false;
    busy[2].combat = true;
    busy[3].moving = true;
    busy[4].trade = true;
    busy[5].grouped = true;
    busy[6].pvp = true;
    busy[7].instance = true;
    busy[8].lfg = true;
    busy[9].mastered = true;
    busy[10].lent = true;
    for (Doing const& d : busy)
    {
        assert(!Free(d));
        assert(!MayGoIn({ d, true, false }) && !MayGoIn({ d, false, false }) && !MayGoIn({ d, true, true }));
    }

    // Taken by someone else, a player's invitation first: given up at once. A fight, a trade, a duel, a death or a flight on the way, or
    // one gone offline: not taken.
    for (std::size_t i = 0; i < busy.size(); ++i)
        assert(Taken(busy[i]) == (i >= 5));
    assert(!Taken(idle) && !Taken({}));

    // Free: at the door always, elsewhere only unseen.
    assert(MayGoIn({ idle, true, true }) && MayGoIn({ idle, true, false }) && MayGoIn({ idle, false, false }));
    assert(!MayGoIn({ idle, false, true }));

    // Uldaman, 24/12: two of the five joined a Dungeon Clear group meanwhile. The three others go in alone.
    Member const free{ idle, false, false };
    Doing clearing = idle;
    clearing.grouped = clearing.instance = true;
    Member const taken{ clearing, false, false };
    assert((GoIn({ free, taken, free, taken, free }) == std::vector<std::size_t>{ 0, 2, 4 }));
    assert(GoIn({ free, free, free, free, free }).size() == 5);
    // A third one taken: called off, nobody is moved.
    assert(GoIn({ free, taken, taken, taken, free }).empty());
    assert(GoIn({ taken, taken, taken, taken, taken }).empty());
    assert(GoIn({}).empty());

    // A bot of a player's guild: left alone by the events while a player of it is online, back to its runs when not.
    assert(LeftToItsPlayers(true, true, Purpose::Event));
    assert(!LeftToItsPlayers(true, false, Purpose::Event));
    // The player who gathers the guild gets it, and it goes to the evening raid the guild hears of.
    assert(!LeftToItsPlayers(true, true, Purpose::PlayerGather) && !LeftToItsPlayers(true, true, Purpose::EveningRaid));
    // KeepRealGuildBots = 0, or a guild without a player.
    assert(!LeftToItsPlayers(false, true, Purpose::Event));
    return 0;
}
