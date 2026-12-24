// AiPlayerbot.CoaRecruit.KeepRealGuildBots: the bots of a player's guild join as they are (CoaGuildRecruitRules.h).
#include "CoaGuildRecruitRules.h"

#include <cassert>

using namespace CoaGuildRecruitRules;

int main()
{
    // The player's own guild or any guild led by a player; never a bot without a guild or of a bots' guild.
    assert(Protected(7, true, false, false));
    assert(Protected(7, false, true, false));
    assert(!Protected(7, false, false, false));
    assert(!Protected(0, true, true, false));  // neither has a guild: 0 == 0 is not the same guild
    // The guild activities change the bots of the player's own guild, never those of another player's.
    assert(!Protected(7, true, false, true));
    assert(!Protected(7, true, true, true));
    assert(Protected(7, false, true, true));
    assert(!Protected(7, false, false, true));

    // Each guild is looked up once, a "no" as well as a "yes", and one guild says nothing of another.
    RealGuilds guilds;
    int lookups = 0;
    auto ledByPlayer = [&lookups](uint32_t guildId)
    {
        ++lookups;
        return guildId == 7;
    };
    assert(guilds.Ask(7, ledByPlayer) && guilds.Ask(7, ledByPlayer) && lookups == 1);
    assert(!guilds.Ask(8, ledByPlayer) && !guilds.Ask(8, ledByPlayer) && lookups == 2);
    assert(guilds.Ask(7, ledByPlayer) && lookups == 2);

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
