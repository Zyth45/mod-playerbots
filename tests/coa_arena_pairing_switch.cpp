// AiPlayerbot.RandomBotArenaPairing: 1, the server queues the teams of bots (CoaArenaPairing); 0, their captains do
// (BGJoinAction). Never both, never neither. Read in the sources: a path that loses its guard fails here.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
std::string root;
int errors = 0;

std::string Read(std::string const& file)
{
    std::ifstream in(root + "/" + file, std::ios::binary);
    std::stringstream content;
    content << in.rdbuf();
    std::string clean;
    for (char c : content.str())
        if (c != '\r')
            clean += c;
    return clean;
}

// The function whose definition starts so, to its closing brace at the start of a line.
std::string Body(std::string const& text, std::string const& definition)
{
    std::size_t const begin = text.find("\n" + definition);
    std::size_t const end = begin == std::string::npos ? begin : text.find("\n}", begin);
    return end == std::string::npos ? "" : text.substr(begin, end - begin);
}

void Before(std::string const& body, char const* guard, char const* what, char const* says)
{
    std::size_t const at = body.find(guard), then = body.find(what);
    if (at == std::string::npos || then == std::string::npos || at > then)
    {
        std::puts(says);
        ++errors;
    }
}
}  // namespace

int main()
{
    root = __FILE__;
    root = root.substr(0, root.find_last_of("/\\"));
    root = root.substr(0, root.find_last_of("/\\"));

    // On by default, in the code as in the configuration.
    if (Read("src/PlayerbotAIConfig.cpp").find("\"AiPlayerbot.RandomBotArenaPairing\", true)") == std::string::npos ||
        Read("conf/playerbots.conf.dist").find("\nAiPlayerbot.RandomBotArenaPairing = 1\n") == std::string::npos)
    {
        std::puts("the default is not 1 everywhere");
        ++errors;
    }

    // Off, the server sends no team and no bot passes for one it keeps.
    std::string const pairing = Read("src/Bot/CoaArenaPairing.cpp");
    std::string const update = Body(pairing, "void Update()");
    Before(update, "if (!Enabled())", "Pass(format", "Update: pairs the teams with the option off");
    Before(update, "if (!Enabled())", "Advance(way", "Update: queues the teams with the option off");
    Before(update, "        away.clear();\n        return;\n    }", "Pass(format", "Update: goes on with the option off");
    Before(update, "ReleaseJoinedByPlayer();", "if (!Enabled())", "Update: the group of a team a player joined stays");
    Before(update, "ReleaseIdle(", "        away.clear();", "Update: the groups made for a match stay with the option off");
    Before(update, "playing.clear();", "Pass(format", "Update: the teams stay kept with the option off");

    // On, no captain queues its team: both places that put a rated arena on the list ask first.
    std::string const join = Read("src/Ai/Base/Actions/BattleGroundJoinAction.cpp");
    if (Body(join, "bool TeamMayQueue(").find("return !CoaArenaPairing::Enabled() &&") == std::string::npos)
    {
        std::puts("TeamMayQueue: does not read the option");
        ++errors;
    }
    unsigned lists = 0;
    for (std::size_t at = join.find("ratedList.push_back("); at != std::string::npos;
         at = join.find("ratedList.push_back(", at + 1))
        ++lists;
    if (lists != 2)
    {
        std::printf("a rated arena is put on the list in %u places, two are known\n", lists);
        ++errors;
    }
    for (char const* action : {"bool BGJoinAction::shouldJoinBg(", "bool FreeBGJoinAction::shouldJoinBg("})
        Before(Body(join, action), "if (!TeamMayQueue(bot, ", "ratedList.push_back(", action);

    // A battleground waits for the arena team only when that team may play: on, one the server keeps; off, one that may
    // queue.
    std::string const needed = Body(join, "bool ArenaTeamIsNeeded(");
    Before(needed, "if (CoaArenaPairing::Enabled())\n        return CoaArenaPairing::Plays(bot);", "PlacesOpen(",
           "ArenaTeamIsNeeded: does not read the option");
    Before(needed, "TeamMayQueue(bot, ", "PlacesOpen(", "ArenaTeamIsNeeded: keeps a team that may not queue");

    // Off, every captain is awake to queue its team.
    if (Read("src/Bot/RandomPlayerbotMgr.cpp").find("coaArenaCaptain = i < toPlay || !CoaArenaPairing::Enabled();") ==
        std::string::npos)
    {
        std::puts("KeepArenaTeamsOnline: a captain sleeps with the option off");
        ++errors;
    }

    // On, the whole check again when the group is made; off, the one of before.
    Before(Read("src/Script/WorldThr/PlayerbotOperations.h"), "? !CoaArenaPairing::Ready(", ": CoaWorld::IsBorrowedBot(guid) ||",
           "ArenaGroupFormationOperation: does not read the option");

    // Off, the places the captains fill are counted.
    Before(Body(Read("src/Bot/RandomPlayerbotMgr.cpp"), "void RandomPlayerbotMgr::CheckBgQueue()"),
           "if (!CoaArenaPairing::Enabled())", "updateRatedArenaInstanceCount(BATTLEGROUND_QUEUE_2v2",
           "CheckBgQueue: no place for the captains");

    if (!errors)
        std::puts("coa_arena_pairing_switch: OK");
    return errors;
}
