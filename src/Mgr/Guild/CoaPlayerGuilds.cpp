/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaPlayerGuilds.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <shared_mutex>
#include <unordered_set>
#include <utility>

#include "CoaWorldBots.h"
#include "DatabaseEnv.h"
#include "Guild.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "ScriptMgr.h"
#include "Timer.h"
#include "WorldSession.h"

namespace
{
// Read again this long after the last change: the core writes the members to the database behind us.
constexpr uint32 RELOAD_AFTER_MS = 30 * IN_MILLISECONDS;
constexpr uint32 ONLINE_EVERY_MS = 5 * IN_MILLISECONDS;

std::shared_mutex guildsLock;  // the bots are looked at from the map threads
std::unordered_set<uint32> guilds;
std::unordered_set<uint32> online;  // those with a player online
bool loaded = false;
std::atomic<uint32> changedAt{0};  // getMSTime, 0: nothing to read again

void Changed() { changedAt = std::max<uint32>(1, getMSTime()); }

bool OfPlayer(Player* player)
{
    return !player || !player->GetSession() ||  // offline: unknown, the database will tell
           !sPlayerbotAIConfig.IsInRandomAccountList(player->GetSession()->GetAccountId());
}

std::unordered_set<uint32> Load()
{
    std::unordered_set<uint32> found;
    if (QueryResult result = CharacterDatabase.Query(
            "SELECT DISTINCT gm.`guildid`, c.`account` FROM `guild_member` gm JOIN `characters` c ON c.`guid` = gm.`guid`"))
        do
        {
            Field* fields = result->Fetch();
            if (!sPlayerbotAIConfig.IsInRandomAccountList(fields[1].Get<uint32>()))
                found.insert(fields[0].Get<uint32>());
        } while (result->NextRow());
    return found;
}

class CoaPlayerGuildsGuild : public GuildScript
{
public:
    CoaPlayerGuildsGuild()
        : GuildScript("CoaPlayerGuildsGuild",
                      { GUILDHOOK_ON_ADD_MEMBER, GUILDHOOK_ON_REMOVE_MEMBER, GUILDHOOK_ON_DISBAND })
    {
    }

    void OnAddMember(Guild* guild, Player* player, uint8& /*plRank*/) override
    {
        if (!OfPlayer(player))
            return;
        Changed();
        if (player)
        {
            std::unique_lock<std::shared_mutex> guard(guildsLock);
            guilds.insert(guild->GetId());
        }
    }

    // A player left: another one may remain. Until the reload the guild keeps its bots as they are.
    void OnRemoveMember(Guild* /*guild*/, Player* player, bool isDisbanding, bool /*isKicked*/) override
    {
        if (!isDisbanding && OfPlayer(player))
            Changed();
    }

    void OnDisband(Guild* /*guild*/) override { Changed(); }
};

class CoaPlayerGuildsWorld : public WorldScript
{
public:
    CoaPlayerGuildsWorld() : WorldScript("CoaPlayerGuildsWorld", { WORLDHOOK_ON_UPDATE }) {}

    void OnUpdate(uint32 diff) override
    {
        if (_onlineIn > diff)
            _onlineIn -= diff;
        else
        {
            _onlineIn = ONLINE_EVERY_MS;
            ReadOnline();
        }

        uint32 const at = changedAt;
        if (!at || GetMSTimeDiffToNow(at) < RELOAD_AFTER_MS)
            return;
        {
            std::shared_lock<std::shared_mutex> guard(guildsLock);
            if (!loaded)
                return;
        }
        changedAt = 0;
        CoaPlayerGuilds::Init();
    }

private:
    static void ReadOnline()
    {
        std::unordered_set<uint32> found;
        for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
            if (player && player->GetGuildId() && player->GetSession() && !player->GetSession()->IsBot() &&
                !CoaWorld::IsTestDriver(player))
                found.insert(player->GetGuildId());
        std::unique_lock<std::shared_mutex> guard(guildsLock);
        online = std::move(found);
    }

    uint32 _onlineIn = 0;
};
}  // namespace

void CoaPlayerGuilds::Init()
{
    std::unordered_set<uint32> found = Load();
    std::unique_lock<std::shared_mutex> guard(guildsLock);
    guilds = std::move(found);
    loaded = true;
}

bool CoaPlayerGuilds::Has(uint32 guildId)
{
    if (!guildId)
        return false;
    std::shared_lock<std::shared_mutex> guard(guildsLock);
    return !loaded || guilds.count(guildId) != 0;
}

bool CoaPlayerGuilds::Known()
{
    std::shared_lock<std::shared_mutex> guard(guildsLock);
    return loaded;
}

bool CoaPlayerGuilds::PlayerOnline(uint32 guildId)
{
    std::shared_lock<std::shared_mutex> guard(guildsLock);
    return online.count(guildId) != 0;
}

void AddSC_coa_player_guilds()
{
    new CoaPlayerGuildsGuild();
    new CoaPlayerGuildsWorld();
}
