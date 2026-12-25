// The CoA guards a bot is given must all stay. Engine::addStrategy takes off the "siblings" of each strategy it adds:
// the other names of the same context, when that context is declared (..., true). That is for choices, such as the CoA
// roles. This reads the contexts and AiFactory.cpp, and replays the additions.
// The sources are found from this file's path, or from the module's folder given as the only argument.
#undef NDEBUG
#include <algorithm>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>

using Names = std::set<std::string>;

static std::string Read(std::string const& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        std::cerr << "not found: " << path << "\n";
    assert(file);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

// The strategy names of each context of a source, with whether they are siblings.
static void ReadContexts(std::string const& source, std::map<std::string, Names>& siblings, Names& known)
{
    std::regex const context(R"(NamedObjectContext<(\w+)>\((true|false), (true|false)\))");
    std::regex const entry("creators\\[\"([^\"]+)\"\\]");
    std::vector<std::smatch> const found(std::sregex_iterator(source.begin(), source.end(), context),
                                         std::sregex_iterator());
    for (std::size_t i = 0; i < found.size(); ++i)
    {
        if (found[i][1] != "Strategy")
            continue;
        // Up to the end of the constructor: the first line that closes a block at its level.
        std::size_t const begin = std::size_t(found[i].position());
        std::size_t end = source.find("\n}", begin);
        end = std::min(end, source.find("\n    }", begin));
        std::string const body = source.substr(begin, end - begin);
        Names names;
        for (std::sregex_iterator it(body.begin(), body.end(), entry), last; it != last; ++it)
            names.insert((*it)[1]);
        assert(!names.empty());
        for (std::string const& name : names)
        {
            known.insert(name);
            if (found[i][3] == "true")
                siblings[name] = names;
        }
    }
}

// The guards that `function` of AiFactory.cpp adds, and those left once all are added.
static void Replay(std::string const& factory, std::string const& function,
                   std::map<std::string, Names> const& siblings, Names const& known, Names& added, Names& left)
{
    std::size_t const begin = factory.find("void AiFactory::" + function + "(");
    assert(begin != std::string::npos);
    std::string const body = factory.substr(begin, factory.find("\n}", begin) - begin);
    // One role out of these, by the bot's specialization.
    Names const roles = {"coa", "coa ranged", "coa tank", "coa heal"};
    std::regex const call(R"(addStrateg(y|iesNoInit)\(([^;]*);)");
    std::regex const quoted("\"([^\"]+)\"");
    for (std::sregex_iterator it(body.begin(), body.end(), call), last; it != last; ++it)
    {
        std::string const arguments = (*it)[2];
        for (std::sregex_iterator name(arguments.begin(), arguments.end(), quoted); name != last; ++name)
        {
            std::string const guard = (*name)[1];
            if (!known.count(guard) || roles.count(guard))
                continue;
            if (auto const others = siblings.find(guard); others != siblings.end())
                for (std::string const& other : others->second)
                    left.erase(other);
            added.insert(guard);
            left.insert(guard);
        }
    }
}

int main(int argc, char** argv)
{
    std::string root = argc > 1 ? std::string(argv[1]) + "/" : std::string(__FILE__);
    if (argc <= 1)
        root = root.substr(0, root.find_last_of("/\\") + 1) + "../";

    std::map<std::string, Names> siblings;
    Names known;
    for (char const* path : {"src/Ai/Coa/Combat/CoaCombatContext.cpp", "src/Ai/Coa/Gardes/CoaGardesContext.cpp",
                             "src/Ai/Coa/CoaGenericContext.h", "src/Ai/Class/Coa/CoaAiObjectContext.cpp"})
        ReadContexts(Read(root + path), siblings, known);

    std::string const factory = Read(root + "src/Bot/Factory/AiFactory.cpp");
    for (char const* function : {"AddDefaultCombatStrategies", "AddDefaultNonCombatStrategies"})
    {
        Names added, left;
        Replay(factory, function, siblings, known, added, left);
        for (std::string const& guard : added)
            if (!left.count(guard))
                std::cerr << function << ": taken off by a sibling: " << guard << "\n";
        assert(added == left && added.size() >= 4);
    }

    // Only the non-combat half of the stuck combat breaker is a default.
    assert(factory.find("addStrategy(\"coa combat stuck combat\"") == std::string::npos);
    assert(factory.find("addStrategy(\"coa combat stuck combat nc\"") != std::string::npos);

    // The roles are a choice, the guards are not. After the replay, which this would hide.
    assert(siblings.count("coa tank") && siblings.at("coa tank").count("coa heal"));
    assert(known.count("coa combat stuck combat") && !siblings.count("coa combat stuck combat"));
    return 0;
}
