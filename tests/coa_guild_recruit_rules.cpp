// AiPlayerbot.CoaRecruit.KeepRealGuildBots: the bots of a player's guild join as they are (CoaGuildRecruitRules.h).
#include "CoaGuildRecruitRules.h"

#include <cassert>

using namespace CoaGuildRecruitRules;

int main()
{
    // A random bot in a guild with a player's character keeps what it has, unless a player orders new gear.
    assert(Kept(true, true, true, false));
    assert(!Kept(true, true, true, true));    // autogear, init=...
    assert(!Kept(false, true, true, false));  // the key is off
    assert(!Kept(true, false, true, false));  // a player's own character
    assert(!Kept(true, true, false, false));  // no guild, or a guild of bots only
    // Dressed all the same when it stands in its weapon alone, from level 10.
    assert(MayDressKept(10, 0) && MayDressKept(60, 1));
    assert(!MayDressKept(60, 2) && !MayDressKept(9, 0));

    // Two levels, or the wider range of the server.
    assert(LevelRange(0) == 2);
    assert(LevelRange(2) == 2);
    assert(LevelRange(5) == 5);
    assert(LevelRange(255) == 255);

    // The report: a level 24 damage dealer for a level 40 player looking for a tank.
    assert(!MayTake(true, false, true));
    assert(!MayTake(true, true, true));
    assert(!MayTake(true, false, false));
    assert(MayTake(true, true, false));
    assert(MayTake(false, false, true));

    assert(Refusal("Roleon", 12, false, 0) ==
           "Roleon is level 12 and the bots of a player's guild keep their level: it declines, as the Dungeon Finder "
           "takes no one under level 15.");
    assert(Refusal("Roleon", 58, true, 0) ==
           "Roleon is level 58 and the bots of a player's guild keep their level: it declines, as the Dungeon Finder "
           "takes no one below your level.");
    assert(Refusal("Roleon", 58, true, FRENCH).find("en dessous de ton niveau.") != std::string::npos);
    assert(Refusal("Roleon", 12, false, GERMAN).find("unter Stufe 15.") != std::string::npos);
    assert(Refusal("Roleon", 12, false, 6) == Refusal("Roleon", 12, false, 0));
    return 0;
}
