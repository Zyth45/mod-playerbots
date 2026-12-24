/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA World, 3.6.1: rules of the exclusion lists of simulated raids and dungeons (AiPlayerbot.CoaWorld.SimExcludeGuilds
// and SimExcludeBots). No game type; tested in tests/coa_world_sim_exclude_rules.cpp.

#ifndef PLAYERBOTS_COAWORLDSIMEXCLUDERULES_H
#define PLAYERBOTS_COAWORLDSIMEXCLUDERULES_H

#include <string>
#include <string_view>
#include <vector>

namespace CoaWorldSimExcludeRules
{
// Equal but for the case of ASCII letters (as the core's StringEqualI, which GuildMgr::GetGuildByName uses).
inline bool EqualNoCase(std::string_view a, std::string_view b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i)
    {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z')
            x = char(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z')
            y = char(y - 'A' + 'a');
        if (x != y)
            return false;
    }
    return true;
}

// Names separated by commas. Only the blanks around each name go: a guild name keeps its inner spaces and
// apostrophes ("Knights of the Old Oak", "Kel'Thuzad's Own"). Empty names and repeats (any case) are dropped.
inline std::vector<std::string> ParseNames(std::string_view list)
{
    std::vector<std::string> names;
    size_t start = 0;
    while (start <= list.size())
    {
        size_t end = list.find(',', start);
        if (end == std::string_view::npos)
            end = list.size();
        std::string_view name = list.substr(start, end - start);
        while (!name.empty() && (name.front() == ' ' || name.front() == '\t'))
            name.remove_prefix(1);
        while (!name.empty() &&
               (name.back() == ' ' || name.back() == '\t' || name.back() == '\r' || name.back() == '\n'))
            name.remove_suffix(1);
        bool repeat = false;
        for (std::string const& known : names)
            repeat = repeat || EqualNoCase(known, name);
        if (!name.empty() && !repeat)
            names.emplace_back(name);
        start = end + 1;
    }
    return names;
}

inline bool Listed(std::vector<std::string> const& names, std::string_view name)
{
    if (name.empty())
        return false;
    for (std::string const& listed : names)
        if (EqualNoCase(listed, name))
            return true;
    return false;
}
}  // namespace CoaWorldSimExcludeRules

#endif
