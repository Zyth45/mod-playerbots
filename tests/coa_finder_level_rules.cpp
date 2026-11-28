// CoA 3.3.2: a bot invited by hand that would keep the group out of the Dungeon Finder (CoaFinderLevelRules.h).
#include "CoaFinderLevelRules.h"

#include <cassert>

using namespace CoaFinderLevelRules;

int main()
{
    // The report: a level 18 player, a level 1 tank.
    assert(BlocksFinder(18, 1, 60));
    assert(BlocksFinder(15, 14, 60));
    assert(!BlocksFinder(18, 15, 60));
    assert(!BlocksFinder(14, 1, 60));  // the player cannot queue yet either
    assert(!BlocksFinder(18, 30, 60));
    // At the cap: no one below the player's level.
    assert(BlocksFinder(60, 59, 60));
    assert(!BlocksFinder(60, 60, 60));
    assert(BlocksFinder(80, 79, 80) && !BlocksFinder(79, 70, 80));

    assert(ForInvite(false, true, false) == Invited::Accept);
    assert(ForInvite(true, true, false) == Invited::Rebuild);
    assert(ForInvite(true, true, true) == Invited::Refuse);
    assert(ForInvite(true, false, false) == Invited::Warn);  // an alt is never changed
    assert(ForInvite(true, false, true) == Invited::Warn);

    assert(Text(Invited::Rebuild, "Roleon", 1, 18, 60, "") ==
           "Roleon was level 1: brought to your level, as the Dungeon Finder takes no one under level 15.");
    assert(Text(Invited::Refuse, "Roleon", 1, 18, 60, "in self-found mode") ==
           "Roleon is level 1 and bots keep their level in self-found mode: it declines, as the Dungeon Finder takes "
           "no one under level 15.");
    assert(Text(Invited::Warn, "Alisha", 58, 60, 60, "") ==
           "Alisha is level 58: the Dungeon Finder takes no one below your level in your group.");
    assert(Text(Invited::Accept, "Roleon", 18, 18, 60, "").empty());
    return 0;
}
