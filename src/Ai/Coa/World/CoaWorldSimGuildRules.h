/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA World, 3.6.1: the bots of one guild go together to simulated dungeons and raids (AiPlayerbot.CoaWorld.
// SimGuildGroups). No game type; tested in tests/coa_world_sim_guild_rules.cpp.

#ifndef PLAYERBOTS_COAWORLDSIMGUILDRULES_H
#define PLAYERBOTS_COAWORLDSIMGUILDRULES_H

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace CoaWorldSimGuildRules
{
// A guild run: at least this many of the group from one guild (3 of a dungeon's 5, 5 of a raid's 10).
constexpr uint32_t GUILD_DUNGEON_MIN = 3;
constexpr uint32_t GUILD_RAID_MIN = 5;

// The guild a run is built around: one of the guilds with at least minMembers in the list, drawn evenly among them
// (roll), so a big guild has no more turns than a small one; 0 when none has enough (the run goes as before). The
// list holds only the bots free for the run: cooldowns, runs of the day and raid locks are already out of it.
template <class T, class GuildOf>
uint32_t PickGuild(std::vector<T> const& list, GuildOf guildOf, uint32_t minMembers, uint32_t roll)
{
    std::vector<std::pair<uint32_t, uint32_t>> counts;  // guild, members; in the list's order
    for (T const& x : list)
    {
        uint32_t const guild = guildOf(x);
        if (!guild)
            continue;
        auto itr = std::find_if(counts.begin(), counts.end(), [guild](auto const& c) { return c.first == guild; });
        if (itr == counts.end())
            counts.emplace_back(guild, 1);
        else
            ++itr->second;
    }
    std::vector<uint32_t> enough;
    for (auto const& [guild, members] : counts)
        if (members >= std::max<uint32_t>(1, minMembers))
            enough.push_back(guild);
    return enough.empty() ? 0 : enough[roll % enough.size()];
}

// The members of guild first, each part in its own order; the others after them fill what the guild cannot (a tank, a
// healer, the last seats).
template <class T, class GuildOf>
std::vector<T> GuildFirst(std::vector<T> list, GuildOf guildOf, uint32_t guild)
{
    if (guild)
        std::stable_partition(list.begin(), list.end(), [&](T const& x) { return guildOf(x) == guild; });
    return list;
}

template <class T, class GuildOf>
uint32_t CountOf(std::vector<T> const& group, GuildOf guildOf, uint32_t guild)
{
    return guild ? uint32_t(std::count_if(group.begin(), group.end(), [&](T const& x) { return guildOf(x) == guild; }))
                 : 0;
}
}  // namespace CoaWorldSimGuildRules

#endif
