// An arena team with a player in it is never disbanded by the bots, nor left by one of them for another. Read in the
// sources: a new way to disband a team, or one that loses its guard, fails here.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
std::string Read(std::filesystem::path const& file)
{
    std::ifstream in(file, std::ios::binary);
    std::stringstream content;
    content << in.rdbuf();
    std::string clean;
    for (char c : content.str())
        if (c != '\r')
            clean += c;
    return clean;
}

int Count(std::string const& text, std::string const& what)
{
    int count = 0;
    for (std::size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1))
        ++count;
    return count;
}
}  // namespace

int main()
{
    std::filesystem::path const src = std::filesystem::path(__FILE__).parent_path().parent_path() / "src";
    int errors = 0;
    auto const check = [&errors](bool good, char const* what)
    {
        if (!good)
        {
            std::puts(what);
            ++errors;
        }
    };

    std::string const factory = Read(src / "Bot/Factory/RandomPlayerbotFactory.cpp");
    std::string const action = Read(src / "Ai/Base/Actions/ArenaTeamActions.cpp");

    // One door in the factory, and its guard comes first.
    std::size_t const door = factory.find("bool RandomPlayerbotFactory::DisbandBotArenaTeam(");
    std::size_t const guard = factory.find("HasPlayerMember(team)", door), disband = factory.find("team->Disband(", door);
    check(door != std::string::npos && guard < disband && disband < factory.find("\n}", door), "the door has lost its guard");
    check(Count(factory, "->Disband(") == 1, "a team is disbanded beside DisbandBotArenaTeam");
    check(Count(factory, "+= DisbandBotArenaTeam(") == 2, "the start no longer goes through DisbandBotArenaTeam");

    // A bot captain deleted for good hands the team to the player in it: the core disbands a team without its captain.
    std::string const script = Read(src / "Script/Playerbots.cpp");
    std::size_t const hook = script.find("void OnPlayerDeleteFromDB(");
    check(hook != std::string::npos && script.find("RandomPlayerbotFactory::PassArenaTeams(", hook) < script.find("\n    }", hook),
          "a deleted captain leaves its team to nobody");
    std::size_t const pass = factory.find("SET t.captainGuid = p.guid"), purge = factory.find("DELETE FROM characters WHERE account IN");
    check(pass < purge && purge != std::string::npos, "the bot accounts are deleted before their captains hand over");
    check(factory.find("team->SetCaptain(member.Guid)") != std::string::npos, "no player made captain");

    // A bot invited by its master: its own team of one is disbanded; it leaves another only without a player in it.
    std::size_t const alone = action.find("held->GetMembersSize() <= 1"), solo = action.find("held->Disband(nullptr)");
    std::size_t const player = action.find("!RandomPlayerbotFactory::HasPlayerMember(held)"), leave = action.find("held->DelMember(");
    check(alone < solo && solo < player && player < leave && leave != std::string::npos, "an invited bot leaves a player's team");
    check(Count(action, "->Disband(") == 1 && Count(action, "->DelMember(") == 1, "a new way out in ArenaTeamActions");

    // Its bot captain does not queue it, nor keep its bots for it; and no bot is taken out of a player's group for a match.
    std::string const join = Read(src / "Ai/Base/Actions/BattleGroundJoinAction.cpp");
    auto const guarded = [&](char const* function, char const* then)
    {
        std::size_t const begin = join.find(function), end = join.find("\n}", begin);
        std::size_t const at = join.find("RandomPlayerbotFactory::HasPlayerMember(", begin), next = join.find(then, begin);
        return begin != std::string::npos && at < next && next < end;
    };
    check(guarded("\nbool ArenaTeamIsNeeded(", "PlacesOpen("), "a player's team keeps its bots out of the battlegrounds");
    check(guarded("\nbool MembersAreFree(", "++free"), "a bot captain queues a player's team");
    check(guarded("\nbool BGJoinAction::gatherArenaTeam(", "ArenaGroupFormationOperation>("), "a player's team is gathered");
    check(Count(join, "ratedList.push_back(") == 2 && Count(join, "MembersAreFree(captainTeam, type)") == 2,
          "a rated arena is listed without its check");
    std::string const operations = Read(src / "Script/WorldThr/PlayerbotOperations.h");
    std::size_t const grouped = operations.find("RandomPlayerbotFactory::GroupedWithPlayer("), taken = operations.find("// Step 1: Remove all members");
    check(grouped < taken && taken != std::string::npos, "a bot is taken out of a player's group");

    // No other file touches an arena team.
    for (auto const& entry : std::filesystem::recursive_directory_iterator(src))
    {
        if (entry.path().extension() != ".cpp" || entry.path().filename() == "RandomPlayerbotFactory.cpp" ||
            entry.path().filename() == "ArenaTeamActions.cpp")
            continue;
        std::string const text = Read(entry.path());
        if (text.find("ArenaTeam") != std::string::npos &&
            (text.find("->Disband(nullptr)") != std::string::npos || text.find("->DelMember(") != std::string::npos))
        {
            std::printf("%s touches an arena team\n", entry.path().filename().string().c_str());
            ++errors;
        }
    }
    if (!errors)
        std::puts("coa_arena_player_team: OK");
    return errors;
}
