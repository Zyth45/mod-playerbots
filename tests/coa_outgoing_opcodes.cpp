// PlayerbotAI::ReadsOutgoingOpcode drops every other packet: its list must hold each opcode HandleBotOutgoingPacket reads.
#include <cstdio>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <string>

static std::string Between(std::string const& text, std::string const& from, std::string const& to)
{
    std::size_t const begin = text.find(from);
    if (begin == std::string::npos)
        return "";
    std::size_t const end = text.find(to, begin + from.size());
    return end == std::string::npos ? "" : text.substr(begin + from.size(), end - begin - from.size());
}

static std::set<std::string> Opcodes(std::string const& text)
{
    std::set<std::string> found;
    std::istringstream lines(text);
    std::string line;
    std::regex const opcode(R"(\b[SC]?MSG_[A-Z0-9_]+\b)");
    while (std::getline(lines, line))
    {
        line = line.substr(0, line.find("//"));
        for (std::sregex_iterator it(line.begin(), line.end(), opcode), end; it != end; ++it)
            found.insert(it->str());
    }
    return found;
}

int main()
{
    std::string root = __FILE__;
    root = root.substr(0, root.find_last_of("/\\"));
    root = root.substr(0, root.find_last_of("/\\"));
    std::ifstream in(root + "/src/Bot/PlayerbotAI.cpp");
    std::stringstream content;
    content << in.rdbuf();
    std::string const source = content.str();

    std::set<std::string> const listed =
        Opcodes(Between(source, "bool PlayerbotAI::ReadsOutgoingOpcode(uint16 opcode)", "opcodes->set(own)"));
    std::set<std::string> const read =
        Opcodes(Between(source, "void PlayerbotAI::HandleBotOutgoingPacket(WorldPacket const& packet)", "\n}"));

    int errors = 0;
    if (read.size() < 12)
    {
        std::printf("handler not found or cut: %u opcodes\n", unsigned(read.size()));
        ++errors;
    }
    for (std::string const& opcode : read)
        if (!listed.count(opcode))
        {
            std::printf("%s is read by HandleBotOutgoingPacket and missing from ReadsOutgoingOpcode\n", opcode.c_str());
            ++errors;
        }
    // The two other tables the filter lets through.
    for (char const* table : {"botOutgoingPacketHandlers.SetHandlers(registry[1])",
                              "masterOutgoingPacketHandlers.SetHandlers(registry[2])"})
        if (source.find(table) == std::string::npos)
        {
            std::printf("not found: %s\n", table);
            ++errors;
        }

    if (!errors)
        std::puts("coa_outgoing_opcodes: OK");
    return errors;
}
