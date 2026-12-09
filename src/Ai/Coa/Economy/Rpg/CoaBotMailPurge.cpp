/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA Economy 3.4.7 (BotMail.StartupPurge, off by default until proven on a large stock): after start-up, the auction
// house's empty letters to the random bots go (CoaBotMailRules), one batch of BatchSize every 2 seconds, from the world
// update and through the characters' database's asynchronous queue: the world thread never waits on it (OnStartup runs
// once the network is open and the freeze detector armed). No thread of its own: the query's answer comes back on the
// world thread (ProcessReadyCallbacks), the deletions go to the queue; a batch still queued at shutdown is harmless.
// Safe against the bots online: only letters already empty in the database go, and a letter never fills again (its gold
// and items only leave it); a deleted letter still in a bot's mailbox in memory only makes its next save's UPDATE or
// DELETE by id touch no row (Player::_SaveMail).

#include "AsyncCallbackProcessor.h"
#include "CoaBotMailRules.h"
#include "CoaEconomyConf.h"
#include "CoaEconomyDb.h"
#include "DatabaseEnv.h"
#include "GameTime.h"
#include "Log.h"
#include "QueryCallback.h"
#include "ScriptMgr.h"
#include "Timer.h"

#include <algorithm>
#include <vector>

namespace
{
    std::vector<uint32> RandomBotCharacters()
    {
        std::vector<uint32> accounts;
        if (QueryResult result = PlayerbotsDatabase.Query(CoaBotMailRules::RandomBotAccounts))
            do
                accounts.push_back((*result)[0].Get<uint32>());
            while (result->NextRow());

        std::vector<uint32> characters;
        for (std::size_t i = 0; i < accounts.size(); i += 1000)
        {
            std::vector<uint32> const chunk(accounts.begin() + i,
                                            accounts.begin() + std::min(accounts.size(), i + 1000));
            if (QueryResult result = CharacterDatabase.Query("SELECT guid FROM characters WHERE account IN ({})",
                                                             CoaBotMailRules::IdList(chunk)))
                do
                    characters.push_back((*result)[0].Get<uint32>());
                while (result->NextRow());
        }
        return characters;
    }

    constexpr uint32 PurgeIntervalMs = 2000;
    constexpr std::size_t ReceiversPerBatch = 500;

    // World thread only (OnStartup, OnUpdate and the callbacks they process).
    struct PurgeState
    {
        bool running = false;
        bool inFlight = false;
        uint32 batch = 2000;
        uint32 now = 0;
        uint32 started = 0;
        uint32 sinceLast = 0;
        std::vector<uint32> receivers;
        std::size_t next = 0;  // first receiver of the current chunk
        uint32 afterId = 0;    // the chunk's letters are read past this id
        uint64 deleted = 0;
        QueryCallbackProcessor callbacks;
    } purge;

    void NextChunk()
    {
        purge.next += ReceiversPerBatch;
        purge.afterId = 0;
    }

    void SendBatch()
    {
        std::vector<uint32> const chunk(purge.receivers.begin() + purge.next,
            purge.receivers.begin() + std::min(purge.receivers.size(), purge.next + ReceiversPerBatch));
        purge.inFlight = true;
        purge.callbacks.AddCallback(CharacterDatabase.AsyncQuery(
            CoaBotMailRules::EmptyAuctionMailIds(chunk, purge.afterId, purge.batch, purge.now)).WithCallback(
            [](QueryResult result)
            {
                purge.inFlight = false;
                std::vector<uint32> ids;
                if (result)
                    do
                        ids.push_back((*result)[0].Get<uint32>());
                    while (result->NextRow());
                if (ids.empty())
                {
                    NextChunk();
                    return;
                }
                // Letters with no item (has_items = 0): the mail_items line only guards against a stray row.
                std::string const list = CoaBotMailRules::IdList(ids);
                CharacterDatabase.Execute("DELETE FROM mail_items WHERE mail_id IN ({})", list);
                CharacterDatabase.Execute("DELETE FROM mail WHERE id IN ({})", list);
                purge.deleted += ids.size();
                purge.afterId = ids.back();
                if (ids.size() < purge.batch)
                    NextChunk();
            }));
    }

    class CoaBotMailPurgeWorld : public WorldScript
    {
    public:
        CoaBotMailPurgeWorld() : WorldScript("CoaBotMailPurgeWorld", {WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_UPDATE}) { }

        void OnStartup() override
        {
            if (!CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.BotMail.StartupPurge.Enable", false))
                return;
            purge.batch = std::clamp<uint32>(
                CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.BotMail.StartupPurge.BatchSize", 2000), 100, 10000);
            purge.now = uint32(GameTime::GetGameTime().count());
            purge.started = getMSTime();
            purge.receivers = RandomBotCharacters();  // two short queries (accounts, then their characters)
            purge.running = !purge.receivers.empty();
            LOG_INFO("server.loading", "CoaEconomy: bot mail purge: the empty auction letters of {} random bot characters "
                     "go in the background, {} every {} s (BotMail.StartupPurge.Enable)", purge.receivers.size(),
                     purge.batch, PurgeIntervalMs / 1000);
        }

        void OnUpdate(uint32 diff) override
        {
            if (!purge.running)
                return;
            purge.callbacks.ProcessReadyCallbacks();
            if (purge.inFlight)
                return;
            if (purge.next >= purge.receivers.size())
            {
                purge.running = false;
                LOG_INFO("server.loading", "CoaEconomy: bot mail purge: {} empty auction letters of {} random bot "
                         "characters deleted in {} s", purge.deleted, purge.receivers.size(),
                         GetMSTimeDiffToNow(purge.started) / 1000);
                std::vector<uint32>().swap(purge.receivers);
                return;
            }
            purge.sinceLast += diff;
            if (purge.sinceLast < PurgeIntervalMs)
                return;
            purge.sinceLast = 0;
            SendBatch();
        }
    };
}

void AddSC_coa_economy_bot_mail()
{
    new CoaBotMailPurgeWorld();
}
