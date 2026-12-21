/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

/*
 * CoA World, 3.6.1: exclusion lists of the simulated raids and dungeon runs (asked by a player whose real characters
 * share a guild with bots: those bots must not raid without them, while a guild of bots led by a player raids on).
 * No automatic rule: only the names a server lists are kept out, and only of the simulations.
 */

#include "CoaWorldSimExclude.h"

#include "CharacterCache.h"
#include "CoaWorldSimExcludeRules.h"
#include "Config.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"

#include <algorithm>
#include <string>
#include <vector>

namespace
{
std::vector<std::string> excludedGuilds;
std::vector<std::string> excludedBots;
bool guildGroups = true;
std::string loadedGuilds, loadedBots;  // the raw values last read, so a reload with no change logs nothing

std::string NotFound(std::vector<std::string> const& names, std::vector<bool> const& known)
{
    std::string out;
    for (size_t i = 0; i < names.size(); ++i)
        if (!known[i])
            out += (out.empty() ? "" : ", ") + names[i];
    return out.empty() ? "none" : out;
}
}  // namespace

namespace CoaWorld
{
void LoadSimExclude()
{
    guildGroups = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaWorld.SimGuildGroups", true, false);
    std::string const guilds = sConfigMgr->GetOption<std::string>("AiPlayerbot.CoaWorld.SimExcludeGuilds", "", false);
    std::string const bots = sConfigMgr->GetOption<std::string>("AiPlayerbot.CoaWorld.SimExcludeBots", "", false);
    if (guilds == loadedGuilds && bots == loadedBots)
        return;
    loadedGuilds = guilds;
    loadedBots = bots;
    excludedGuilds = CoaWorldSimExcludeRules::ParseNames(guilds);
    excludedBots = CoaWorldSimExcludeRules::ParseNames(bots);

    std::vector<bool> guildKnown, botKnown;
    for (std::string const& name : excludedGuilds)
        guildKnown.push_back(sGuildMgr->GetGuildByName(name) != nullptr);
    for (std::string name : excludedBots)
        botKnown.push_back(normalizePlayerName(name) && !sCharacterCache->GetCharacterGuidByName(name).IsEmpty());
    LOG_INFO("playerbots.coa",
             "CoA World: kept out of simulated raids and dungeons: {} of {} guild(s) found (not found: {}), {} of {} "
             "character(s) found (not found: {})",
             std::count(guildKnown.begin(), guildKnown.end(), true), excludedGuilds.size(),
             NotFound(excludedGuilds, guildKnown), std::count(botKnown.begin(), botKnown.end(), true),
             excludedBots.size(), NotFound(excludedBots, botKnown));
}

bool SimGuildGroups() { return guildGroups; }

bool SimExcluded(Player* bot)
{
    if (!bot || (excludedGuilds.empty() && excludedBots.empty()))
        return false;
    if (CoaWorldSimExcludeRules::Listed(excludedBots, bot->GetName()))
        return true;
    if (excludedGuilds.empty() || !bot->GetGuildId())
        return false;
    Guild const* guild = sGuildMgr->GetGuildById(bot->GetGuildId());
    return guild && CoaWorldSimExcludeRules::Listed(excludedGuilds, guild->GetName());
}
}  // namespace CoaWorld
