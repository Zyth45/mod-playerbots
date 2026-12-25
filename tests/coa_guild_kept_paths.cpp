// AiPlayerbot.CoaRecruit.KeepRealGuildBots: each path that strips or rebuilds a random bot asks PlayerbotFactory::
// IsGuildKeptBot before it touches anything. Read in the sources: a path that loses its guard fails here.
// Limits: only the .cpp files are read, not the headers. New paths are found by the calls listed at the end, on one line,
// from a variable named as they are; an item moved out of the bags another way or a level set another way is not seen.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace
{
std::string root;

std::string Read(std::string const& file)
{
    std::ifstream in(root + "/src/" + file, std::ios::binary);
    std::stringstream content;
    content << in.rdbuf();
    std::string text = content.str(), clean;
    for (char c : text)
        if (c != '\r')
            clean += c;
    return clean;
}

// The body of the function whose definition starts so, to its closing brace at the start of a line.
std::string Body(std::string const& file, std::string const& definition)
{
    std::string const text = Read(file);
    std::size_t const begin = text.find("\n" + definition);
    std::size_t const end = begin == std::string::npos ? begin : text.find("\n}", begin);
    return end == std::string::npos ? "" : text.substr(begin, end - begin);
}

struct Path
{
    char const* what;
    char const* file;
    char const* definition;
    char const* touches;  // the first thing that changes the bot: the guard comes before
};
}  // namespace

int main()
{
    root = __FILE__;
    root = root.substr(0, root.find_last_of("/\\"));
    root = root.substr(0, root.find_last_of("/\\"));

    char const* const factory = "Bot/Factory/PlayerbotFactory.cpp";
    char const* const manager = "Bot/RandomPlayerbotMgr.cpp";
    char const* const levels = "Bot/RandomBotLevelMgr.cpp";
    std::vector<Path> const paths = {
        {"upkeep: bags", factory, "void PlayerbotFactory::Refresh()", "ClearInventory();"},
        {"upkeep: enchantments", factory, "void PlayerbotFactory::ApplyEnchantAndGemsNew(", "GetCurrentGemsCount"},
        {"upkeep: full bags", "Ai/Base/Actions/DestroyItemAction.cpp", "bool SmartDestroyItemAction::Execute(",
         "bestToDestroy"},
        {"upkeep: Classic bags", "Ai/Coa/Social/CoaClassicBags.cpp", "void ", "bot->DestroyItem("},
        {"rebuild", factory, "void PlayerbotFactory::Randomize(", "Prepare();"},
        {"rebuild: gear and bags", factory, "void PlayerbotFactory::ClearAllItems()", "IterateItems("},
        {"rebuild: gear", factory, "void PlayerbotFactory::ClearEquippedItems()", "IterateItems("},
        {"rebuild: bags emptied", factory, "void PlayerbotFactory::ClearInventory()", "IterateItems("},
        {"rebuild: bags replaced", factory, "void PlayerbotFactory::InitBags(", "DestroyItem("},
        {"rebuild: gear above level", factory, "uint32 PlayerbotFactory::UnequipAboveLevel(", "DestroyItem("},
        {"rebuild: worn gear", factory, "void PlayerbotFactory::DestroyEquippedGear(", "DestroyItem("},
        {"timer: randomize", manager, "void RandomPlayerbotMgr::Randomize(", "PlayerbotFactory factory"},
        {"timer: first level", manager, "void RandomPlayerbotMgr::RandomizeFirst(", "SetValue("},
        {"timer: lowest level", manager, "void RandomPlayerbotMgr::RandomizeMin(", "SetValue("},
        {"timer: one level more", manager, "void RandomPlayerbotMgr::IncreaseLevel(", "PlayerbotFactory factory"},
        {"login: level cap", manager, "void RandomPlayerbotMgr::OnBotLoginInternal(", "SetValue(bot, \"level\", levelCap)"},
        {"login: addclass at the player's level", "Bot/PlayerbotMgr.cpp", "void PlayerbotHolder::OnBotLogin(",
         "factory.Randomize(false)"},
        {"automatic regear: battlegrounds, player's item level, new weights", manager,
         "void RandomPlayerbotMgr::CoaUpdateGear(", "SetEventValue("},
        {"level up, change of specialization: gear made", factory, "void PlayerbotFactory::InitEquipment(",
         "StoreCoaStarterItems"},
        {"level up: consumables", factory, "void PlayerbotFactory::CleanupConsumables()", "DestroyItem("},
        {"level brackets", levels, "void RandomBotLevelMgr::AdjustBotToRange(", "Dismount()"},
        {"level reset", levels, "void RandomBotLevelMgr::ResetBot(", "Dismount()"},
        {"level skip", levels, "void RandomBotLevelMgr::SkipBotLevel(", "Dismount()"},
        {"recruiting, guild activities", "Ai/Class/Coa/CoaSpecialization.cpp", "bool PrepareCoaRecruit(",
         "SwitchStockSpec("},
        {"invited by hand", "Ai/Class/Coa/CoaSpecialization.cpp", "bool CoaPrepareInvitedBot(", "PrepareCoaRecruit("},
    };

    int errors = 0;
    for (Path const& path : paths)
    {
        std::string body = Body(path.file, path.definition);
        if (std::string(path.definition) == "void ")  // the one function of the file that destroys a bag
            body = Read(path.file);
        std::size_t const guard = body.find("IsGuildKeptBot("), touch = body.find(path.touches);
        if (touch == std::string::npos || guard == std::string::npos || guard > touch)
        {
            std::printf("%s: %s\n", path.what,
                        touch == std::string::npos ? "not found, the test must follow the code" : "not guarded");
            ++errors;
        }
    }

    // The guilds are read after the bot accounts, never before.
    std::string const config = Read("PlayerbotAIConfig.cpp");
    std::size_t const accounts = config.find("RandomPlayerbotFactory::CreateRandomBots();");
    std::size_t const guilds = config.find("CoaPlayerGuilds::Init();");
    if (accounts == std::string::npos || guilds == std::string::npos || guilds < accounts ||
        Body("Mgr/Guild/CoaPlayerGuilds.cpp", "bool CoaPlayerGuilds::Has(").find("!loaded ||") == std::string::npos)
    {
        std::puts("player guilds: read before the bot accounts");
        ++errors;
    }

    // No bot enters such a guild of its own accord: the assignment at login, by the guild or by a name still free, and the
    // invitations of its bots.
    struct Entry
    {
        char const* file;
        char const* definition;
        char const* guard;
        char const* enters;
    };
    for (Entry const& entry :
         {Entry{"Mgr/Guild/PlayerbotGuildMgr.cpp", "std::string PlayerbotGuildMgr::AssignToGuild(",
                "!CoaPlayerGuilds::Has(keyValue.first)", "partiallyfilledguilds.push_back("},
          Entry{"Bot/Factory/PlayerbotFactory.cpp", "void PlayerbotFactory::InitGuild()",
                "CoaPlayerGuilds::Has(guild->GetId())", "guild->AddMember("},
          Entry{"Ai/Base/Actions/GuildManagementActions.cpp", "bool GuildManageNearbyAction::Execute(",
                "CoaPlayerGuilds::Has(bot->GetGuildId())", "DoSpecificAction(\"guild invite\""}})
    {
        std::string const body = Body(entry.file, entry.definition);
        std::size_t const guard = body.find(entry.guard), enters = body.find(entry.enters);
        if (guard == std::string::npos || enters == std::string::npos || guard > enters)
        {
            std::printf("%s: a bot enters the guild of a player\n", entry.definition);
            ++errors;
        }
    }

    // Nor does it keep the place of a guild for the bots without one: those a player joined are not counted.
    std::string const assign = Body("Mgr/Guild/PlayerbotGuildMgr.cpp", "std::string PlayerbotGuildMgr::AssignToGuild(");
    if (assign.find("!CoaPlayerGuilds::Has(pair.first)") == std::string::npos ||
        assign.find("!CoaPlayerGuilds::Has(id)") == std::string::npos)
    {
        std::puts("AssignToGuild: counts the guilds a player joined");
        ++errors;
    }

    // And no new guild has the name of one there is, nor is made before the guilds of the players are known.
    std::size_t const known = assign.find("if (!CoaPlayerGuilds::Known())"), counted = assign.find("size_t count =");
    if (assign.find("_guildNames[key] && !sGuildMgr->GetGuildByName(key)") == std::string::npos ||
        known == std::string::npos || known > counted)
    {
        std::puts("AssignToGuild: gives the name of a guild there is, or too early");
        ++errors;
    }

    // DeleteRandomBotGuilds spares the guild a player joined, led by a bot or not.
    std::string const disband = Body("Mgr/Guild/PlayerbotGuildMgr.cpp", "void PlayerbotGuildMgr::DeleteRandomBotGuilds()");
    std::size_t const spared = disband.find("CoaPlayerGuilds::Has(guildId)");
    if (spared == std::string::npos || spared > disband.find("guildsToDisband.push_back("))
    {
        std::puts("DeleteRandomBotGuilds: disbands the guild of a player");
        ++errors;
    }

    // Nor does DeleteRandomBotAccounts delete it: the bots leave it, then only the guilds without a member go.
    std::string const purge =
        Body("Bot/Factory/RandomPlayerbotFactory.cpp", "void RandomPlayerbotFactory::CreateRandomBots()");
    std::size_t const left = purge.find("DELETE FROM guild_member WHERE guid NOT IN (SELECT guid FROM characters)");
    std::size_t const empty = purge.find("DELETE FROM guild WHERE guildid NOT IN (SELECT guildid FROM guild_member)");
    if (left == std::string::npos || empty == std::string::npos || left > empty ||
        purge.find("DELETE FROM guild WHERE leaderguid") != std::string::npos)
    {
        std::puts("DeleteRandomBotAccounts: deletes the guild of a player");
        ++errors;
    }

    // Nor does a bot of the guild change its name at startup, which reads the guilds first.
    std::string const names = Body("Ai/Class/Coa/CoaBotNames.cpp", "void ApplyCoaBotSurnames()");
    std::size_t const surnames = config.find("ApplyCoaBotSurnames();");
    if (names.find("CoaPlayerGuilds::Has(") == std::string::npos || names.find("!kept &&") == std::string::npos ||
        surnames == std::string::npos || surnames < guilds)
    {
        std::puts("ApplyCoaBotSurnames: renames a bot of a player's guild");
        ++errors;
    }

    // The events and the simulated runs ask whether a player of the guild is online; the gathering a player starts and
    // the evening raid do not. Not in MayLeaveWorld, asked of a bot at an event too, nor where one that is stuck is freed.
    std::string const world = "Ai/Coa/World/", bots = Read(world + "CoaWorldBots.cpp");
    std::string const recovery = Read(world + "CoaWorldRecovery.cpp");
    std::string const gather = Read(world + "CoaWorldGuildActivities.cpp"), raid = Read(world + "CoaWorldRaidSim.cpp");
    auto const has = [](std::string const& text, char const* what) { return text.find(what) != std::string::npos; };
    auto const indented = [&bots](std::string const& from, std::string const& to)
    {
        std::size_t const begin = bots.find(from), end = bots.find(to, begin);
        return end == std::string::npos ? std::string() : bots.substr(begin, end - begin);
    };
    std::string const asked = indented("        bool LeftToItsPlayers(", "\n        }\n");
    if (!has(asked, "IsGuildKeptBot(") || !has(asked, "CoaPlayerGuilds::PlayerOnline(") ||
        !has(indented("        bool IsFreeImpl(", "\n        }\n"), "LeftToItsPlayers(bot, purpose)") ||
        !has(gather, "IsFreeBot(bot, CoaWorldFreeRules::Purpose::PlayerGather)") ||
        !has(gather, "request.purpose = CoaWorldFreeRules::Purpose::PlayerGather;") ||
        !has(raid, "IsFreeBot(bot, CoaWorldFreeRules::Purpose::EveningRaid)"))
    {
        std::puts("events and simulated runs: take the bots of a player online, or refuse them to the player");
        ++errors;
    }
    // Asked again until a simulated dungeon or a ship leaves. The bot may be out of the world by then.
    std::string const forget = indented("    std::vector<ObjectGuid> ForgetTaken(", "\n    }\n");
    if (!has(forget, "!IsLeftToItsPlayers(bot)") ||
        !has(indented("    bool IsLeftToItsPlayers(", "\n    }\n"), "return bot && LeftToItsPlayers(") ||
        !has(Read(world + "CoaWorldDungeonSim.cpp"), "ForgetTaken(run.Owner())") ||
        !has(Read(world + "CoaWorldTravel.cpp"), "ForgetTaken(route.Owner(side))"))
    {
        std::puts("simulated dungeons, ships: leave with the bots of a player come online meanwhile");
        ++errors;
    }
    // One left to its players goes back where it was once given up, never out of a group nor in sight of a player.
    std::string const home = indented("        void SendHome(", "\n        }\n");
    if (forget.find("SendHome(b, bot, botAI)") == std::string::npos ||
        forget.find("SendHome(b, bot, botAI)") < forget.find("ForgetBot(owner, guid)") ||
        !has(home, "!b.teleported || !MayLeaveWorld(bot) || botAI->HasPlayerNearby(") || !has(home, "RealPlayerNear(b.home") ||
        !has(indented("    void ReleaseBots(", "\n    }\n"), "SendHome(b, bot, botAI)"))
    {
        std::puts("simulated dungeons, ships: a bot left to its players stays at the door");
        ++errors;
    }
    // The duels before the capitals pick their bots themselves.
    if (!has(Body("Bot/CityDuels.cpp", "bool IsFree("), "!CoaWorld::IsLeftToItsPlayers(bot)") ||
        !has(indented("    bool IsLeftToItsPlayers(", "\n    }\n"), "LeftToItsPlayers(bot, CoaWorldFreeRules::Purpose::Event)"))
    {
        std::puts("city duels: take the bots of a player online");
        ++errors;
    }
    std::string const doing = indented("        CoaWorldFreeRules::Doing DoingOf(", "\n        }\n");
    std::string const leaves = indented("    bool MayLeaveWorld(", "\n    }\n");
    if (doing.empty() || leaves.empty() || recovery.empty() || has(doing, "LeftToItsPlayers(") ||
        has(leaves, "LeftToItsPlayers(") || has(leaves, "IsFreeImpl(") || has(recovery, "IsFreeBot(") ||
        has(recovery, "LeftToItsPlayers("))
    {
        std::puts("a bot already gone, or stuck, is held by the players of its guild");
        ++errors;
    }

    // The orders of a player are carried out.
    for (char const* order : {"bool BisGearAction::Execute(", "bool AutoGearAction::Execute("})
        if (Body("Ai/Base/Actions/TrainerAction.cpp", order).find("OrderScope const order;") == std::string::npos)
        {
            std::printf("%s: no order scope\n", order);
            ++errors;
        }
    std::string const command = Body("Bot/PlayerbotMgr.cpp", "std::string const PlayerbotHolder::ProcessBotCommand(");
    if (command.find("OrderScope const order;") > command.find("factory.Randomize(false);"))
    {
        std::puts("init=...: no order scope");
        ++errors;
    }

    // The places of a pass of the level brackets are for the bots it may move.
    for (char const* pass : {"int RandomBotLevelMgr::GetOrFlagPlayerBracket(", "void RandomBotLevelMgr::RunLevelBracketsDistribution(",
                             "void RandomBotLevelMgr::ProcessPendingLevelResets("})
        if (Body(levels, pass).find("IsGuildKeptBot(") == std::string::npos)
        {
            std::printf("%s: counts the bots it may not move\n", pass);
            ++errors;
        }

    // A new path. Those through the factory (Randomize, InitEquipment, ClearAllItems...) are guarded in it, whoever calls
    // them. One that destroys an item or gives a level by itself must be in one of these files, all read for this option;
    // in a file not listed: guard it if it takes something from a bot of its own accord, then add the file.
    // Reagents used, bank orders and quest items take nothing a bot wears.
    std::set<std::string> const direct = {
        "BankAction.cpp", "CoaArtisans.cpp", "OCActions.cpp", "STActions.cpp",
        "CoaBotAuctions.cpp", "CoaClassicBags.cpp", "CoaDungeonBags.cpp", "CoaMaterials.cpp", "CoaWorldBgSim.cpp",
        "CoaAltBags.cpp", "DestroyItemAction.cpp", "LootAction.cpp", "PlayerbotFactory.cpp", "RandomPlayerbotMgr.cpp",
        "SSCActions.cpp", "TrainerAction.cpp", "TravelMgr.cpp", "WarlockActions.cpp", "XpGainAction.cpp"};
    for (auto const& entry : std::filesystem::recursive_directory_iterator(root + "/src"))
    {
        std::string const name = entry.path().filename().string();
        if (entry.path().extension() != ".cpp" || direct.count(name))
            continue;
        std::ifstream in(entry.path(), std::ios::binary);
        std::string line;
        while (std::getline(in, line))
        {
            line = line.substr(0, line.find("//"));
            for (char const* call : {"->DestroyItem(", "->DestroyItemCount(", "->RemoveItem(", "layer->SetUInt32Value(UNIT_FIELD_LEVEL",
                                     "bot->SetUInt32Value(UNIT_FIELD_LEVEL", "->GiveLevel(", "layer->SetLevel(", "bot->SetLevel(", "StripEquipment("})
                if (line.find(call) != std::string::npos)
                {
                    std::printf("%s calls %s: a new path to read\n", name.c_str(), call);
                    ++errors;
                }
        }
    }

    if (!errors)
        std::printf("coa_guild_kept_paths: OK, %u paths\n", unsigned(paths.size()));
    return errors;
}
