/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// IA MIND+ (CoaMind.h). Threads: the whisper hook, the commands and the update are on the world thread; the HTTP
// calls run on the Queue's workers only. `stateLock` guards this file's state and is never held while calling out
// (a whisper, the bank, the database, a file, the queue).

#include "CoaMind.h"

#include "AsyncCallbackProcessor.h"
#include "CharacterCache.h"
#include "Chat.h"
#include "ChatCommand.h"
#include "CoaClassNames.h"
#include "CoaDbCheck.h"
#include "CoaLive.h"
#include "CoaLiveMindRules.h"
#include "CoaMindChannelRules.h"
#include "CoaMindHttp.h"
#include "CoaMindQueue.h"
#include "CoaMindCrowd.h"
#include "CoaMindRules.h"
#include "CellImpl.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Item.h"
#include "SpellAuras.h"
#include "CoaSoul.h"
#include "Config.h"
#include "DBCStores.h"
#include "DatabaseEnv.h"
#include "GameTime.h"
#include "Group.h"
#include "GroupScript.h"
#include "PlayerScript.h"
#include "Guild.h"
#include <unordered_set>
#include "GuildMgr.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "QueryCallback.h"
#include "Playerbots.h"
#include "QuestDef.h"
#include "RandomPlayerbotMgr.h"
#include "ScriptMgr.h"
#include "Util.h"
#include "WorldSession.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace
{
using namespace CoaMind;
using Acore::ChatCommands::ChatCommandTable;
using Acore::ChatCommands::Console;

char const* const TABLE = "playerbots_coa_mind_memory";
uint32 const LOAD_TIMEOUT_MS = 120000;  // a cold load of the model (Kind::Load), never a chat
constexpr uint64 CONDENSE_BIT = 1ull << 63;  // a condense job of a pair: never refused because a reply is in flight
constexpr uint64 TAGS_PAIR = 0;              // the connection check
constexpr uint64 LOAD_PAIR = 1ull << 62;     // the model preload
constexpr size_t HISTORY = 12;               // 6 exchanges
constexpr size_t TIMES = 100;                // the answer times kept for p50 / p95
constexpr size_t LOGGED = 50;                // AiPlayerbot.CoaMind.LogConversations

struct Conf
{
    bool enable = false;
    std::string url = "http://127.0.0.1:11434";
    std::string model = "gemma3n:e4b";  // bench A v5 + the user's blind read: 8 and 12 GB (3.4 GB loaded); empty: nothing is called
    uint32 timeoutMs = 6000;
    uint32 workers = 1;
    uint32 queueMax = 8;
    uint32 maxTurns = 12;
    uint32 memoryDays = 30;
    uint32 endMinutes = 10;
    bool logConversations = false;
    bool legends = true;  // IA Legends (3.4.1): the heroes of the realm the bots know (playerbots_coa_mind_legends)
    bool altRp = true;    // 3.5: the RP side of the player's alts (playerbots_coa_mind_alt_rp)
    bool altChatter = true;  // 3.4.1: an alt's little line in party chat now and then (CoaMindAltChatter)
    uint32 altChatterMin = 2, altChatterMax = 4;  // minutes (3.4.2, the user: "en groupe par defaut 2-4 minutes")
    bool altChatterRaid = true;  // 3.4.2: the player's alts speak in a raid too (/raid, CoaMindRaidChatter)
    bool raidChatter = true;     // 3.4.2: the raid's random bots too
    uint32 raidChatterMin = CoaMindAltChatter::RAID_MIN_MINUTES, raidChatterMax = CoaMindAltChatter::RAID_MAX_MINUTES;
    Options opts;
};

enum class Kind : uint8
{
    Chat,
    Condense,
    Tags,
    Load,   // keeps the model loaded on the player's GPU (no cold first answer)
    Greet,  // L4 Approach: the bot greets first a player it knows (no bank line when the model fails)
    Chatter,  // AltChatter (3.4.1): an alt's own line to its party (no bank line when the model fails)
};

struct Ask
{
    Kind kind = Kind::Chat;
    uint64 pair = 0;
    ObjectGuid bot, player;
    std::string intent;
    CoaLive::MindChannel ch = CoaLive::MindChannel::Whisper;  // the line's channel: the answer goes back on it
    bool free = false, sameGroup = false;  // the sheet at the time of the line, for AllowedAction
    std::string source;                    // a condense: what its facts may rest on (MemorySource)
    uint32 heard = 0;                      // a chat: the talk's count of player lines when it was asked (a burst)
    uint64 atMs = 0;                       // game time of the ask: a channel answer later than FRESH_MS is not said
    int lang = -1;                         // a condense: the player's language (PlayerLanguage), the summary's
    bool follower = false;                 // a chat: a raid burst's follower (its sheet had the answers said)
};

struct Talk
{
    std::vector<Turn> history;
    uint32 answers = 0;  // the model's answers in this conversation (AiPlayerbot.CoaMind.MaxTurns)
    uint32 sinceEmote = 3;  // the answers said since the last emote (KeepEmote: one in four at most)
    uint32 heard = 0;       // the player's lines heard (NoteHeard): newer than a chat's own, its answer is stale
    std::string lastIntent;  // the intent of the player's last line, asked again after a burst
    uint64 lastMs = 0;
    bool fr = false;
    int lang = -1;  // 3.4.2: the talk's language (LANG_*), fr is lang == LANG_FR
    std::string botName, playerName;
};

struct Logged
{
    int64 at = 0;
    std::string bot, player, line, say;
};

struct Stats
{
    uint64 answers = 0, timeout = 0, http = 0, filter = 0, queue = 0, forgets = 0;
    std::map<std::string, uint64> filters;  // the refusals by reason (Clean's, "length", "abrev"): counts, never texts
    std::deque<uint32> ms;
};

std::mutex stateLock;
Conf conf;
bool memoryReady = false;
bool memoryLoaded = false;  // read at the first update with CoaMind on, or with the moments on (MomentsOn)

// The moments lived together (AiPlayerbot.CoaMind.Events) are kept and told by the bank with the model off too (3.7).
bool MomentsOn() { return sPlayerbotAIConfig.coaMindEvents && sPlayerbotAIConfig.coaLiveEnable; }
std::unordered_map<uint64, Memory> memories;
std::unordered_map<uint64, Talk> talks;
// The last spontaneous lines (AltChatter, RaidChatter) said to each player's group, under stateLock: a new one close
// to one of them is refused (CoaMindCrowd::Copy, Near).
constexpr size_t CHATTER_LINES = 6;
std::unordered_map<uint32, std::deque<std::string>> chatterLines;
// Each bot's last answers, 1 bit each (newest lowest): closed by a question back ("you?"), under stateLock
// (BackQuestionTooSoon, 3.4.2-b).
std::unordered_map<uint32, uint8> backQuestions;

// The starts of the last 5 spontaneous lines and greetings to the player: not reused (3.4.2, the probe of 02/12:
// "hey tout le monde," twice in two raid lines; "ça fait plaisir de te croiser encore" from two bots).
void AvoidChatterStarts(uint32 player, Sheet& sheet)
{
    std::lock_guard<std::mutex> guard(stateLock);
    auto rc = chatterLines.find(player);
    if (rc == chatterLines.end())
        return;
    for (auto it = rc->second.rbegin(); it != rc->second.rend() && sheet.avoidStarts.size() < 5; ++it)
        if (std::string const start = CoaMindCrowd::StartOf(*it);
            !start.empty() &&
            std::find(sheet.avoidStarts.begin(), sheet.avoidStarts.end(), start) == sheet.avoidStarts.end())
            sheet.avoidStarts.push_back(start);
    for (std::string const& w : CoaMindCrowd::RepeatedFirstWords({rc->second.begin(), rc->second.end()}))
        if (std::find(sheet.avoidStarts.begin(), sheet.avoidStarts.end(), w) == sheet.avoidStarts.end())
            sheet.avoidStarts.push_back(w);
}
std::unordered_set<uint32> chatterRefused;  // bots whose spontaneous line a filter refused, under stateLock (3.4.2-e)
std::unordered_map<uint32, int> playerLanguage;  // the last sure language (LineLanguage) of each player's lines
std::unordered_map<uint32, uint64> playerLanguageMs;  // when it was heard (RecentHome, 3.4.2-b), under stateLock
// The languages the players asked for (LanguageOrder, 3.4.2): whispered to a bot, for that bot (by pair); in a group,
// guild or say line, for every bot. They hold until another order, a "forget me" or a restart.
std::unordered_map<uint64, int> pairOrders;
std::unordered_map<uint32, int> playerOrders;
std::unordered_map<uint32, int> botLangs;  // player 0 rows: a bot's own language (the dashboard's flag on an alt)
// The language the player wrote in when they gave each order (OrderHome, ChooseLanguage's `home`): in memory only, a
// restart keeps the orders without it (they hold, as before).
std::unordered_map<uint64, int> pairHomes;
std::unordered_map<uint32, int> playerHomes;
std::unordered_map<uint64, uint64> pairOrderMs;  // when each order was given (HomeOfOrder, 3.4.2-e)
std::unordered_map<uint32, uint64> playerOrderMs;
uint32 languageOrders = 0;  // mind.json's "languageOrders"

uint64 NowMs();  // below

// The `home` of the order OrderedLocked reads (a pair's, else the player's), else -1 (and -1 while the order is
// fresh: HomeOfOrder). Under stateLock.
int OrderHomeLocked(uint64 pair, uint32 player)
{
    if (pairOrders.count(pair))
    {
        auto h = pairHomes.find(pair);
        auto ms = pairOrderMs.find(pair);
        return HomeOfOrder(h != pairHomes.end() ? h->second : -1, ms != pairOrderMs.end() ? ms->second : 0, NowMs());
    }
    if (playerOrders.count(player))
    {
        auto h = playerHomes.find(player);
        auto ms = playerOrderMs.find(player);
        return HomeOfOrder(h != playerHomes.end() ? h->second : -1, ms != playerOrderMs.end() ? ms->second : 0,
                           NowMs());
    }
    return -1;
}

// The language a player asked of this bot (OrderedLanguage), else -1. Under stateLock.
int OrderedLocked(uint64 pair, uint32 player)
{
    auto p = pairOrders.find(pair);
    auto a = playerOrders.find(player);
    auto b = botLangs.find(uint32(pair >> 32));
    return OrderedLanguage(p != pairOrders.end() ? p->second : -1, a != playerOrders.end() ? a->second : -1,
                           b != botLangs.end() ? b->second : -1);
}
std::unordered_map<uint64, int64> lastGreet;  // L4: the last known greeting of a pair (GreetPairSeconds)
std::unordered_map<uint64, Ask> asks;  // by job token
std::unordered_map<uint64, std::string> lines;  // the player's line of a chat job, for LogConversations
uint64 nextToken = 1;
Stats stats;
std::deque<Logged> logged;
bool reachable = false;
std::vector<std::string> models;
std::string lastError;
uint32 pingMs = 0;
uint64 nextPingMs = 0, nextStatusMs = 0, nextEndMs = 0, nextPurgeMs = 0;
// The last chat or greeting sent to Ollama: the model stays loaded KeepAliveMinutes after it, then leaves the GPU.
uint64 lastUseMs = 0;
// The cold load in flight (its job token, 0 if none): until it ends, the bank answers and no second load is sent.
uint64 loadToken = 0;
// A start or a reload: the first /api/tags that lists the model loads it (PreloadAtStart).
bool startLoad = true;
uint32 startedWorkers = 0, startedQueueMax = 0;

// The live queue (world thread only). A change of Workers or QueueMax, or CoaMind turned off, retires it: it stops
// on its own (its calls are cancelled within ~100 ms) and is joined by a later update once Idle, never waited for.
std::unique_ptr<Queue> queue = std::make_unique<Queue>();
std::vector<std::unique_ptr<Queue>> retired;
std::atomic<bool> writing{false};
std::thread poster;  // the last mind.json write; joined before the next one and at shutdown

int64 Now() { return int64(time(nullptr)); }
uint64 NowMs() { return uint64(GameTime::GetGameTimeMS().count()); }
uint64 PairOf(uint32 bot, uint32 player) { return (uint64(bot) << 32) | player; }

// ---------------------------------------------------------------- configuration

Conf ReadConf()
{
    Conf c;
    c.enable = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaMind.Enable", false, false);
    c.url = sConfigMgr->GetOption<std::string>("AiPlayerbot.CoaMind.Url", c.url, false);
    while (!c.url.empty() && c.url.back() == '/')
        c.url.pop_back();
    c.model = sConfigMgr->GetOption<std::string>("AiPlayerbot.CoaMind.Model", "gemma3n:e4b", false);
    c.timeoutMs = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaMind.TimeoutMs", 6000, false), 1000, 30000);
    c.workers = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaMind.Workers", 1, false), 1, 4);
    c.queueMax = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaMind.QueueMax", 8, false), 1, 64);
    c.maxTurns = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaMind.MaxTurns", 12, false), 1, 100);
    c.memoryDays = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaMind.MemoryDays", 30, false), 1, 90);
    c.endMinutes = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaMind.EndMinutes", 10, false), 1, 60);
    c.logConversations = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaMind.LogConversations", false, false);
    c.legends = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaMind.Legends", true, false);
    c.altRp = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaMind.AltPersonality", true, false);
    c.altChatter = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaMind.AltChatter", true, false);
    c.altChatterMin = sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaMind.AltChatterMinMinutes", 2, false);
    c.altChatterMax = sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaMind.AltChatterMaxMinutes", 4, false);
    CoaMindAltChatter::Bounds(c.altChatterMin, c.altChatterMax);
    c.altChatterRaid = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaMind.AltChatterRaid", true, false);
    c.raidChatter = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaMind.RaidChatter", true, false);
    c.raidChatterMin = sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaMind.RaidChatterMinMinutes",
                                                     CoaMindAltChatter::RAID_MIN_MINUTES, false);
    c.raidChatterMax = sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaMind.RaidChatterMaxMinutes",
                                                     CoaMindAltChatter::RAID_MAX_MINUTES, false);
    CoaMindAltChatter::Bounds(c.raidChatterMin, c.raidChatterMax);
    c.opts.temperature =
        std::clamp(sConfigMgr->GetOption<float>("AiPlayerbot.CoaMind.Temperature", 0.8f, false), 0.0f, 2.0f);
    c.opts.numPredict = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaMind.NumPredict", 80, false), 16, 512);
    c.opts.numCtx = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaMind.NumCtx", 4096, false), 1024, 32768);
    c.opts.keepAliveMin =
        std::clamp<uint32>(sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaMind.KeepAliveMinutes", 10, false), 1, 60);
    if (c.enable && !ParseUrl(c.url + "/").ok)
    {
        LOG_ERROR("server.loading", ">> CoaMind: AiPlayerbot.CoaMind.Url = {} is not http://host[:port]: turned off.", c.url);
        c.enable = false;
    }
    return c;
}

Done Call(Job const& job, std::atomic<bool> const& cancel)
{
    HttpResult const h = Request(job.url, job.body, job.timeoutMs, &cancel);
    Done d;
    d.status = h.status;
    d.body = h.body;
    d.error = h.error;
    d.ms = h.ms;
    return d;
}

// The queue follows the configuration: started when on, retired when off or resized (no wait on the world thread).
// Asks of a retired queue are dropped: their bots already said nothing more than the player's line.
void Apply(Conf const& c)
{
    bool restart = false, stop = false;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        restart = c.enable && (startedWorkers != c.workers || startedQueueMax != c.queueMax);
        stop = !c.enable && startedWorkers != 0;
        // A restarted queue drops the load in flight (its answer never comes back), and another Ollama or model is
        // cold: the next line sends a new load instead of waiting on the old one for ever.
        if (restart || stop || conf.url != c.url || conf.model != c.model)
        {
            loadToken = 0;
            lastUseMs = 0;
            startLoad = true;
        }
        conf = c;
        if (restart || stop)
        {
            asks.clear();
            lines.clear();
            startedWorkers = c.enable ? c.workers : 0;
            startedQueueMax = c.enable ? c.queueMax : 0;
        }
        nextPingMs = 0;
    }
    if (stop || restart)
    {
        queue->RequestStop();
        retired.push_back(std::move(queue));
        queue = std::make_unique<Queue>();
    }
    if (restart)
        queue->Start(c.workers, c.queueMax, &Call);
    if (c.enable)
        LOG_INFO("server.loading", ">> CoaMind: on, {} model {}, {} worker(s), deadline {} ms, memory {} days.", c.url,
                 c.model.empty() ? "(none: nothing is called)" : c.model, c.workers, c.timeoutMs, c.memoryDays);
}

// ---------------------------------------------------------------- memory (playerbots_coa_mind_memory)

// Same schema as data/sql/playerbots/custom/zz_coa_mind_3_4.sql: a repack (EnableDatabases = 0) or a self-built server
// may not have applied the module SQL, and a player who turns IA MIND+ on must still get the table.
void EnsureMemoryTable()
{
    PlayerbotsDatabase.DirectExecute(
        "CREATE TABLE IF NOT EXISTS `playerbots_coa_mind_memory` ("
        "`bot` INT UNSIGNED NOT NULL COMMENT 'characters.guid of the bot', "
        "`player` INT UNSIGNED NOT NULL COMMENT 'characters.guid of the player', "
        "`met` SMALLINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'conversations', "
        "`last` INT UNSIGNED NOT NULL COMMENT 'unix time of the last one', "
        "`summary` VARCHAR(255) NOT NULL DEFAULT '', "
        "`facts` VARCHAR(600) NOT NULL DEFAULT '[]' COMMENT 'JSON list, 5 at most', "
        "`events` VARCHAR(600) NOT NULL DEFAULT '[]' COMMENT 'JSON list \"key:detail\" of shared moments noted by the game, 5 at most', "
        "PRIMARY KEY (`bot`, `player`), KEY `k_player` (`player`), KEY `k_last` (`last`)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
}

void LoadMemories()
{
    std::unordered_map<uint64, Memory> loaded;
    EnsureMemoryTable();
    bool const ready = CoaDbCheck::Require("CoaMind memory", TABLE, {"bot", "player", "met", "last", "summary", "facts", "events"});
    if (!ready)
        LOG_ERROR("server.loading",
                  ">> CoaMind: could not create {} in the playerbots database (rights?): the bots talk, without memory.", TABLE);
    uint32 days = 30;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        days = conf.memoryDays;
    }
    if (ready)
    {
        int64 const cutoff = Now() - int64(days) * 86400;
        PlayerbotsDatabase.Execute("DELETE FROM `playerbots_coa_mind_memory` WHERE `last` < {}", cutoff);
        if (QueryResult r = PlayerbotsDatabase.Query(
                "SELECT `bot`, `player`, `met`, `last`, `summary`, `facts`, `events` FROM `playerbots_coa_mind_memory` WHERE `last` >= {}",
                cutoff))
        {
            do
            {
                Field* f = r->Fetch();
                Memory m;
                m.known = true;
                m.met = f[2].Get<uint32>();
                m.last = int64(f[3].Get<uint32>());
                m.summary = f[4].Get<std::string>();
                m.facts = ListFromJson(f[5].Get<std::string>());
                m.events = ListFromJson(f[6].Get<std::string>());
                loaded[PairOf(f[0].Get<uint32>(), f[1].Get<uint32>())] = std::move(m);
            } while (r->NextRow());
        }
    }
    size_t const count = loaded.size();
    {
        std::lock_guard<std::mutex> guard(stateLock);
        memoryReady = ready;
        memories = std::move(loaded);
    }
    LOG_INFO("server.loading", ">> CoaMind: {} memories of the last {} days.", count, days);
}

// ---------------------------------------------------------------- IA Legends (playerbots_coa_mind_legends)

// Same schema as data/sql/playerbots/custom/zz_coa_mind_3_4_1_legends.sql (a server that did not apply it gets the
// table, empty). The dashboard's page writes it; an update writes shipped_* always, name/aliases/topo only while the
// row is still 'shipped' (never over the players' edits or deletions).
void EnsureLegendsTable()
{
    PlayerbotsDatabase.DirectExecute(
        "CREATE TABLE IF NOT EXISTS `playerbots_coa_mind_legends` ("
        "`slug` VARCHAR(48) NOT NULL COMMENT 'stable id, ASCII lower case', "
        "`name` VARCHAR(32) NOT NULL, "
        "`aliases` VARCHAR(160) NOT NULL DEFAULT '' COMMENT 'joined by |', "
        "`topo` VARCHAR(300) NOT NULL DEFAULT '', "
        "`state` ENUM('shipped','edited','deleted') NOT NULL DEFAULT 'shipped', "
        "`shipped_name` VARCHAR(32) NULL DEFAULT NULL, "
        "`shipped_aliases` VARCHAR(160) NULL DEFAULT NULL, "
        "`shipped_topo` VARCHAR(300) NULL DEFAULT NULL, "
        "`updated_at` INT UNSIGNED NOT NULL DEFAULT 0, "
        "PRIMARY KEY (`slug`)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
}

QueryCallbackProcessor legendQueries;           // world thread only (Update)
std::vector<CoaMindLegends::Legend> legends;    // under stateLock: the legends not deleted, cleaned
std::string legendsStamp;                       // the table's last stamp read (count, last edit, checksum)
uint64 legendsNextMs = 0;
bool legendsTable = false;
constexpr uint64 LEGENDS_EVERY_MS = 60000;
constexpr uint32 LEGENDS_MAX = 200;

void ReadLegends()
{
    legendQueries.AddCallback(
        PlayerbotsDatabase
            .AsyncQuery("SELECT `slug`, `name`, `aliases`, `topo`, `state` FROM `playerbots_coa_mind_legends` "
                        "WHERE `state` <> 'deleted' ORDER BY `slug` LIMIT " + std::to_string(LEGENDS_MAX))
            .WithCallback([](QueryResult r)
            {
                std::vector<CoaMindLegends::Legend> loaded;
                if (r)
                    do
                    {
                        Field* f = r->Fetch();
                        loaded.push_back(CoaMindLegends::Make(f[0].Get<std::string>(), f[1].Get<std::string>(),
                                                              f[2].Get<std::string>(), f[3].Get<std::string>(),
                                                              f[4].Get<std::string>()));
                    } while (r->NextRow());
                LOG_INFO("playerbots.coa", "CoaMind: {} legends", loaded.size());
                std::lock_guard<std::mutex> guard(stateLock);
                legends.swap(loaded);
            }));
}

// Every minute with IA MIND+ and Legends on, a stamp of the table (one small query, off the world thread); the list
// is read again only when it changed. Off: no query at all, and no legend told.
void LegendsTick(Conf const& c, uint64 nowMs)
{
    legendQueries.ProcessReadyCallbacks();
    if (!c.legends)
    {
        std::lock_guard<std::mutex> guard(stateLock);
        legends.clear();
        legendsStamp.clear();
        return;
    }
    if (nowMs < legendsNextMs)
        return;
    legendsNextMs = nowMs + LEGENDS_EVERY_MS;
    if (!legendsTable)
    {
        legendsTable = true;
        EnsureLegendsTable();
    }
    legendQueries.AddCallback(
        PlayerbotsDatabase
            .AsyncQuery("SELECT CONCAT(COUNT(*), '/', COALESCE(MAX(`updated_at`), 0), '/', "
                        "COALESCE(SUM(CRC32(CONCAT_WS('|', `slug`, `name`, `aliases`, `topo`, `state`))), 0)) "
                        "FROM `playerbots_coa_mind_legends`")
            .WithCallback([](QueryResult r)
            {
                std::string const stamp = r ? r->Fetch()[0].Get<std::string>() : std::string();
                if (stamp == legendsStamp)
                    return;
                legendsStamp = stamp;
                ReadLegends();
            }));
}

// ---------------------------------------------------------------- the alts' RP side (playerbots_coa_mind_alt_rp)

// Same schema as data/sql/playerbots/custom/zz_coa_mind_3_4_1_alt_rp.sql and D:\CoA-Commun\tmp\contrat-alts-35.md
// (the dashboard writes it). A server that did not apply it gets the table, empty.
void EnsureAltRpTable()
{
    PlayerbotsDatabase.DirectExecute(
        "CREATE TABLE IF NOT EXISTS `playerbots_coa_mind_alt_rp` ("
        "`guid` INT UNSIGNED NOT NULL COMMENT 'characters.guid of the alt', "
        "`account` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'characters.account: the owner, for the dashboard', "
        "`mood` VARCHAR(16) NOT NULL DEFAULT '' COMMENT 'one of the 8 moods, or empty', "
        "`text` VARCHAR(200) NOT NULL DEFAULT '' COMMENT 'the player''s words, any language', "
        "`state` ENUM('auto','edited','off') NOT NULL DEFAULT 'auto', "
        "`updated_at` INT UNSIGNED NOT NULL DEFAULT 0, "
        "PRIMARY KEY (`guid`), KEY `account` (`account`)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
}

struct AltRp
{
    std::string mood, text;
    bool off = false;
};
QueryCallbackProcessor altRpQueries;                 // world thread only (Update)
std::unordered_map<uint32, AltRp> altRps;           // under stateLock: by the alt's guid counter
std::unordered_set<uint32> altRpDrawn;              // world thread: the alts given a mood this run (once each)
std::string altRpStamp;                             // world thread
uint64 altRpNextMs = 0;
bool altRpTable = false;
uint32 chatterAsked = 0, chatterSkipped = 0;        // under stateLock: mind.json's "altChatter" (AltChatter, 3.4.1)
uint32 altRpRefused = 0;                            // under stateLock: the texts refused at the last read
constexpr uint64 ALT_RP_EVERY_MS = 60000;
constexpr uint32 ALT_RP_MAX = 20000;

void ReadAltRps()
{
    altRpQueries.AddCallback(
        PlayerbotsDatabase
            .AsyncQuery("SELECT `guid`, `mood`, `text`, `state` FROM `playerbots_coa_mind_alt_rp` LIMIT " +
                        std::to_string(ALT_RP_MAX))
            .WithCallback([](QueryResult r)
            {
                std::unordered_map<uint32, AltRp> loaded;
                uint32 refused = 0;
                if (r)
                    do
                    {
                        Field* f = r->Fetch();
                        AltRp rp;
                        rp.off = f[3].Get<std::string>() == "off";
                        rp.mood = CoaMindAltRp::MoodOf(f[1].Get<std::string>()) ? f[1].Get<std::string>() : "";
                        std::string const raw = f[2].Get<std::string>();
                        rp.text = CoaMindAltRp::TextOf(raw);
                        // A text the answer filter refuses, too long, or with a link: never told; the mood stays.
                        if (!raw.empty() && (rp.text.empty() || Banned(rp.text)))
                        {
                            ++refused;
                            rp.text.clear();
                            LOG_INFO("playerbots.coa", "CoaMind: the RP text of alt {} is refused (filter or length)",
                                     f[0].Get<uint32>());
                        }
                        loaded[f[0].Get<uint32>()] = rp;
                    } while (r->NextRow());
                LOG_INFO("playerbots.coa", "CoaMind: {} alt personalities ({} texts refused)", loaded.size(), refused);
                std::lock_guard<std::mutex> guard(stateLock);
                altRps.swap(loaded);
                altRpRefused = refused;
            }));
}

// Every minute with IA MIND+ and AltPersonality on, a stamp of the table; read again when it changed (the dashboard
// writes updated_at). ".coamind reload": at once. Off: no query, nothing told.
void AltRpTick(Conf const& c, uint64 nowMs)
{
    altRpQueries.ProcessReadyCallbacks();
    if (!c.altRp)
    {
        std::lock_guard<std::mutex> guard(stateLock);
        altRps.clear();
        altRpStamp.clear();
        return;
    }
    if (nowMs < altRpNextMs)
        return;
    altRpNextMs = nowMs + ALT_RP_EVERY_MS;
    if (!altRpTable)
    {
        altRpTable = true;
        EnsureAltRpTable();
    }
    altRpQueries.AddCallback(
        PlayerbotsDatabase
            .AsyncQuery("SELECT CONCAT(COUNT(*), '/', COALESCE(MAX(`updated_at`), 0), '/', "
                        "COALESCE(SUM(CRC32(CONCAT_WS('|', `guid`, `mood`, `text`, `state`))), 0)) "
                        "FROM `playerbots_coa_mind_alt_rp`")
            .WithCallback([](QueryResult r)
            {
                std::string const stamp = r ? r->Fetch()[0].Get<std::string>() : std::string();
                if (stamp == altRpStamp)
                    return;
                altRpStamp = stamp;
                ReadAltRps();
            }));
}

// The alt's profile: its row, made once ('auto', the dashboard shows it) with its stable mood when none is known yet.
// Returns the alt's RP side as told (nothing for 'off'). World thread.
AltRp AltRpOf(Player* alt)
{
    uint32 const guid = alt->GetGUID().GetCounter();
    {
        std::lock_guard<std::mutex> guard(stateLock);
        auto it = altRps.find(guid);
        if (it != altRps.end())
            return it->second.off ? AltRp{} : it->second;
    }
    if (!altRpTable)
    {
        altRpTable = true;
        EnsureAltRpTable();
    }
    AltRp rp;
    rp.mood = CoaMindAltRp::StableMood(guid);
    if (!altRpDrawn.insert(guid).second)
        return rp;
    uint32 const account = alt->GetSession() ? alt->GetSession()->GetAccountId() : 0;
    PlayerbotsDatabase.Execute("INSERT IGNORE INTO `playerbots_coa_mind_alt_rp` (`guid`, `account`, `mood`, `text`, "
                               "`state`, `updated_at`) VALUES (" + std::to_string(guid) + ", " +
                               std::to_string(account) + ", '" + rp.mood + "', '', 'auto', UNIX_TIMESTAMP())");
    LOG_INFO("playerbots.coa", "CoaMind: alt {} gets its profile ({})", alt->GetName(), rp.mood);
    return rp;
}

// The player's own alt: its mood and its player's words in the sheet. 'off': nothing.
void AltRpFor(Player* alt, Sheet& sheet)
{
    AltRp const rp = AltRpOf(alt);
    sheet.altMood = rp.mood;
    sheet.altText = rp.text;
}

// An alt joins its player's group (the user, 01/12: "quand un alt est invite par un joueur ca cree son profil"): its
// row is made at once, the dashboard shows it. IA MIND+, AltPersonality and IncludeAlts on; a random bot: nothing.
void AltJoined(Group* group, ObjectGuid guid)
{
    if (!group || !guid.IsPlayer() || !sPlayerbotAIConfig.coaMindIncludeAlts)
        return;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        if (!conf.enable || !conf.altRp)
            return;
    }
    Player* const alt = ObjectAccessor::FindPlayer(guid);
    PlayerbotAI* const ai = alt ? GET_PLAYERBOT_AI(alt) : nullptr;
    Player* const master = ai ? ai->GetMaster() : nullptr;
    if (!master || master == alt || sRandomPlayerbotMgr.IsRandomBot(alt) || !group->IsMember(master->GetGUID()))
        return;
    AltRpOf(alt);
}

// The legends the line names (2 at most), as the sheet tells them.
std::vector<std::pair<std::string, std::string>> LegendsOf(std::string const& line)
{
    std::vector<std::pair<std::string, std::string>> out;
    std::lock_guard<std::mutex> guard(stateLock);
    for (CoaMindLegends::Legend const* l : CoaMindLegends::CitedIn(line, legends))
        out.emplace_back(l->name, l->topo);
    return out;
}

void SaveMemory(uint64 pair, Memory const& m)
{
    {
        std::lock_guard<std::mutex> guard(stateLock);
        if (!memoryReady)
            return;
    }
    std::string summary = Head(m.summary, 250);
    std::vector<std::string> facts = m.facts;
    std::string list = ListJson(facts);
    while (list.size() > 600 && !facts.empty())
    {
        facts.pop_back();
        list = ListJson(facts);
    }
    std::vector<std::string> events = m.events;
    std::string moments = ListJson(events);
    while (moments.size() > 600 && !events.empty())
    {
        events.erase(events.begin());  // the oldest first
        moments = ListJson(events);
    }
    PlayerbotsDatabase.EscapeString(summary);
    PlayerbotsDatabase.EscapeString(list);
    PlayerbotsDatabase.EscapeString(moments);
    PlayerbotsDatabase.Execute(
        "INSERT INTO `playerbots_coa_mind_memory` (`bot`, `player`, `met`, `last`, `summary`, `facts`, `events`) VALUES ({}, {}, "
        "{}, {}, '{}', '{}', '{}') AS `n` ON DUPLICATE KEY UPDATE `met` = `n`.`met`, `last` = `n`.`last`, "
        "`summary` = `n`.`summary`, `facts` = `n`.`facts`, `events` = `n`.`events`",
        uint32(pair >> 32), uint32(pair & 0xFFFFFFFF), std::min<uint32>(m.met, 65535), uint32(m.last), summary, list,
        moments);
}

// ---------------------------------------------------------------- the languages kept (playerbots_coa_mind_lang)

// Same schema as data/sql/playerbots/custom/zz_coa_mind_3_4_2_lang.sql and D:\CoA-Commun\tmp\contrat-langue-342.md
// (the dashboard writes the player 0 rows). A server that did not apply it gets the table, empty.
QueryCallbackProcessor langQueries;  // world thread only (Update)
std::string langStamp;               // world thread
uint64 langNextMs = 0;
uint64 langWrittenMs = 0;            // under stateLock: our last write (a read started before it is dropped)
bool langTable = false;
constexpr uint32 LANG_MAX = 50000;

void EnsureLangTable()
{
    if (langTable)
        return;
    langTable = true;
    PlayerbotsDatabase.DirectExecute(
        "CREATE TABLE IF NOT EXISTS `playerbots_coa_mind_lang` ("
        "`player` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'characters.guid of the player; 0: anyone', "
        "`bot` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'characters.guid of the bot; 0: every bot of the player', "
        "`lang` VARCHAR(5) NOT NULL DEFAULT '' COMMENT 'en, fr', "
        "`updated_at` INT UNSIGNED NOT NULL DEFAULT 0, "
        "PRIMARY KEY (`player`, `bot`), KEY `bot` (`bot`)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
}

// An order kept. `all`: an order for every bot of the player, whose older per-bot rows go.
void WriteLang(uint32 player, uint32 bot, int lang, bool all = false)
{
    char const* const code = LangCode(lang);
    if (!*code)
        return;
    EnsureLangTable();
    {
        std::lock_guard<std::mutex> guard(stateLock);
        langWrittenMs = NowMs();
    }
    if (all)
        PlayerbotsDatabase.Execute("DELETE FROM `playerbots_coa_mind_lang` WHERE `player` = {} AND `bot` <> 0", player);
    PlayerbotsDatabase.Execute("REPLACE INTO `playerbots_coa_mind_lang` (`player`, `bot`, `lang`, `updated_at`) VALUES "
                               "({}, {}, '{}', UNIX_TIMESTAMP())",
                               player, bot, code);
}

// "forget me": the player's orders go (the dashboard's flags on the alts stay).
void ForgetLangs(uint32 player, uint32 bot)
{
    if (!player)
        return;
    EnsureLangTable();
    {
        std::lock_guard<std::mutex> guard(stateLock);
        langWrittenMs = NowMs();
    }
    if (bot)
        PlayerbotsDatabase.Execute("DELETE FROM `playerbots_coa_mind_lang` WHERE `player` = {} AND `bot` = {}", player, bot);
    else
        PlayerbotsDatabase.Execute("DELETE FROM `playerbots_coa_mind_lang` WHERE `player` = {}", player);
}

void ReadLangs()
{
    uint64 const askedMs = NowMs();
    langQueries.AddCallback(
        PlayerbotsDatabase
            .AsyncQuery("SELECT `player`, `bot`, `lang` FROM `playerbots_coa_mind_lang` LIMIT " + std::to_string(LANG_MAX))
            .WithCallback([askedMs](QueryResult r)
            {
                std::unordered_map<uint64, int> pairs;
                std::unordered_map<uint32, int> players, bots;
                if (r)
                    do
                    {
                        Field* f = r->Fetch();
                        uint32 const player = f[0].Get<uint32>(), bot = f[1].Get<uint32>();
                        int const lang = LangOf(f[2].Get<std::string>());
                        if (lang < 0 || (!player && !bot))
                            continue;
                        if (player && bot)
                            pairs[PairOf(bot, player)] = lang;
                        else if (player)
                            players[player] = lang;
                        else
                            bots[bot] = lang;
                    } while (r->NextRow());
                std::lock_guard<std::mutex> guard(stateLock);
                if (langWrittenMs + 5000 > askedMs)
                {
                    langStamp.clear();  // our own write may not be in it yet: read again at the next tick
                    return;
                }
                pairOrders.swap(pairs);
                playerOrders.swap(players);
                botLangs.swap(bots);
            }));
}

// Every minute with IA MIND+ on, a stamp of the table; read again when it changed (the dashboard writes updated_at).
// ".coamind reload": at once.
void LangTick(Conf const& c, uint64 nowMs)
{
    langQueries.ProcessReadyCallbacks();
    if (!c.enable || nowMs < langNextMs)
        return;
    langNextMs = nowMs + 60000;
    EnsureLangTable();
    langQueries.AddCallback(
        PlayerbotsDatabase
            .AsyncQuery("SELECT CONCAT(COUNT(*), '/', COALESCE(MAX(`updated_at`), 0), '/', "
                        "COALESCE(SUM(CRC32(CONCAT_WS('|', `player`, `bot`, `lang`))), 0)) "
                        "FROM `playerbots_coa_mind_lang`")
            .WithCallback([](QueryResult r)
            {
                std::string const stamp = r ? r->Fetch()[0].Get<std::string>() : std::string();
                if (stamp == langStamp)
                    return;
                langStamp = stamp;
                ReadLangs();
            }));
}

// What the bots know of a player: every bot (bot 0), or one. Returns the memories erased.
size_t Forget(uint32 player, uint32 bot)
{
    size_t erased = 0;
    bool ready = false;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        ready = memoryReady;
        for (auto it = memories.begin(); it != memories.end();)
        {
            uint32 const b = uint32(it->first >> 32), p = uint32(it->first & 0xFFFFFFFF);
            if (p == player && (!bot || b == bot))
                it = memories.erase(it), ++erased;
            else
                ++it;
        }
        for (auto it = talks.begin(); it != talks.end();)
        {
            uint32 const b = uint32(it->first >> 32), p = uint32(it->first & 0xFFFFFFFF);
            it = p == player && (!bot || b == bot) ? talks.erase(it) : std::next(it);
        }
        // A summary on its way (the talk just over) would write the memory again: its answer is dropped (3.7).
        for (auto it = asks.begin(); it != asks.end();)
        {
            uint32 const b = uint32(it->second.pair >> 32), p = uint32(it->second.pair & 0xFFFFFFFF);
            bool const drop = it->second.kind == Kind::Condense && p == player && (!bot || b == bot);
            it = drop ? asks.erase(it) : std::next(it);
        }
        // The language orders: all of the player's, whatever bot is told (defect 23, ForgetOrders).
        ForgetOrders(pairOrders, playerOrders, pairHomes, playerHomes, player);
        // And the player's last language: a later order's home is the lines after "forget me" (3.4.2-b).
        playerLanguage.erase(player);
        playerLanguageMs.erase(player);
        ++stats.forgets;
    }
    if (ready)
        ForgetLangs(player, 0);
    if (ready && bot)
        PlayerbotsDatabase.Execute("DELETE FROM `playerbots_coa_mind_memory` WHERE `player` = {} AND `bot` = {}", player, bot);
    else if (ready)
        PlayerbotsDatabase.Execute("DELETE FROM `playerbots_coa_mind_memory` WHERE `player` = {}", player);
    return erased;
}

// ---------------------------------------------------------------- the sheet: only what the game says

std::string Lowered(std::string const& s)
{
    std::wstring wide;
    std::string out = s;
    if (Utf8toWStr(s, wide))
    {
        wstrToLower(wide);
        WStrToUtf8(wide, out);
    }
    return out;
}

std::string Local(char const* const* names, LocaleConstant locale)
{
    char const* n = names[locale];
    if (!n || !*n)
        n = names[LOCALE_enUS];
    return n ? Lowered(n) : "";
}

std::string AreaName(uint32 id, LocaleConstant locale)
{
    AreaTableEntry const* area = sAreaTableStore.LookupEntry(id);
    return area ? Local(area->area_name, locale) : "";
}

std::string RaceName(uint8 race, LocaleConstant locale)
{
    ChrRacesEntry const* r = sChrRacesStore.LookupEntry(race);
    return r ? Local(r->name, locale) : "";
}

std::string ClassName(uint8 cls, LocaleConstant locale)
{
    if (char const* coa = CoaClassName(cls))
        return Lowered(coa);
    ChrClassesEntry const* c = sChrClassesStore.LookupEntry(cls);
    return c ? Local(c->name, locale) : "";
}

int DefaultLang(Player* player);

bool French(Player* player)
{
    return DefaultLang(player) == LANG_FR;
}

// The language after the orders and the line: AiPlayerbot.BotTextLocale, else the client's locale (DefaultLanguage).
int DefaultLang(Player* player)
{
    return DefaultLanguage(sPlayerbotAIConfig.botTextLocale,
                           player && player->GetSession() ? int32(player->GetSession()->GetSessionDbLocaleIndex()) : -1);
}

// The title of the first quest of the bot's log still to do, in `loc` (the bot's real activity; empty when none).
std::string QuestOfLog(Player* bot, LocaleConstant loc)
{
    for (uint8 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 const id = bot->GetQuestSlotQuestId(slot);
        Quest const* quest = id ? sObjectMgr->GetQuestTemplate(id) : nullptr;
        if (!quest || bot->GetQuestStatus(id) != QUEST_STATUS_INCOMPLETE)
            continue;
        std::string title = quest->GetTitle();
        if (QuestLocale const* ql = sObjectMgr->GetQuestLocale(id))
            ObjectMgr::GetLocaleString(ql->Title, loc, title);
        return Head(title, 60);
    }
    return "";
}

Sheet SheetOf(Player* bot, Player* player, bool fr)
{
    LocaleConstant const loc = fr ? LOCALE_frFR : LOCALE_enUS;
    Sheet s;
    // The bot's group: the player's when its roster has the bot (3.4.2-g, CoaLive::InPlayersGroup), else its own.
    bool const withPlayer = CoaLive::InPlayersGroup(bot, player);
    Group* const botGroup = withPlayer ? player->GetGroup() : bot->GetGroup();
    s.name = bot->GetName();
    s.gender = bot->getGender() == GENDER_FEMALE ? (fr ? "femme" : "female") : (fr ? "homme" : "male");
    s.race = RaceName(bot->getRace(), loc);
    s.raceId = bot->getRace();
    s.alliance = bot->GetTeamId() == TEAM_ALLIANCE;
    s.cls = ClassName(bot->getClass(), loc);
    s.level = bot->GetLevel();
    if (PlayerbotAI* ai = GET_PLAYERBOT_AI(bot))
        s.ilvl = ai->GetEquipGearScore(bot);
    if (Guild* guild = bot->GetGuildId() ? sGuildMgr->GetGuildById(bot->GetGuildId()) : nullptr)
    {
        s.guild = guild->GetName();
        if (Guild::Member const* master = guild->GetMember(guild->GetLeaderGUID()))
            s.guildMaster = master->GetName();
        s.botRank = int(bot->GetRank());
    }
    s.zone = AreaName(bot->GetZoneId(), loc);
    if (bot->GetAreaId() != bot->GetZoneId())
        s.subzone = AreaName(bot->GetAreaId(), loc);
    Map* map = bot->GetMap();
    bool const instance = map && map->Instanceable();
    // The dungeon by its name (19/12: "in a dungeon" only, and a Shadowfang Keep bot said Sunken Temple).
    if (map && map->IsDungeon())
        if (MapEntry const* entry = sMapStore.LookupEntry(map->GetId()))
            s.dungeon = Local(entry->name, loc);
    // The weapons it really wears, by name (19/12: a staff it did not hold).
    for (uint8 slot : {EQUIPMENT_SLOT_MAINHAND, EQUIPMENT_SLOT_OFFHAND, EQUIPMENT_SLOT_RANGED})
        if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            if (ItemTemplate const* proto = item->GetTemplate();
                proto && (proto->Class == ITEM_CLASS_WEAPON || proto->InventoryType == INVTYPE_SHIELD))
            {
                std::string name = proto->Name1;
                if (ItemLocale const* il = sObjectMgr->GetItemLocale(proto->ItemId))
                    ObjectMgr::GetLocaleString(il->Name, loc, name);
                if (!name.empty())
                    s.weapons.push_back(name);
            }
    if (bot->IsInCombat())
        s.doing = fr ? "en plein combat" : "in a fight";
    else if (CoaLive::IsFishing(bot))
        s.doing = fr ? "en train de p\xc3\xaa""cher" : "fishing";
    else if (CoaLive::IsGathering(bot))
        s.doing = fr ? "en train de r\xc3\xa9""colter" : "gathering herbs and ore";
    // 3.4, Warsong: "heading to the next pull" in a battleground; the zone names it, the activity says what it is.
    else if (map && map->IsBattlegroundOrArena())
        s.doing = map->IsBattleArena() ? (fr ? "en ar\xc3\xa8ne, en plein match JcJ" : "in an arena match")
                                       : (fr ? "sur un champ de bataille, en JcJ contre l'autre faction"
                                             : "in a battleground, PvP against the other faction");
    else if (map && map->IsDungeon())
        s.doing = s.dungeon.empty() ? (fr ? "dans un donjon" : "in a dungeon")
                                    : (fr ? "dans le donjon " : "in the dungeon ") + s.dungeon;
    else if (Group* group = botGroup)
    {
        Player* leader = ObjectAccessor::FindPlayer(group->GetLeaderGUID());
        if (leader && leader != bot)
            s.doing = (fr ? "dans le groupe de " : "in ") + leader->GetName() + (fr ? "" : "'s group");
        else
            s.doing = fr ? "en groupe" : "in a group";
    }
    else if (bot->IsInFlight())
        s.doing = fr ? "en vol, sur une monture de transport" : "on a flight path";
    else if (AreaTableEntry const* zone = sAreaTableStore.LookupEntry(bot->GetZoneId());
             (zone && (zone->flags & AREA_FLAG_CAPITAL)) || bot->HasRestFlag(REST_FLAG_IN_CITY))
        s.doing = fr ? "en ville" : "in town";
    else if (std::string const quest = QuestOfLog(bot, loc); !quest.empty())
        s.doing = (fr ? "sur la qu\xc3\xaate \xc2\xab " : "on the quest \"") + quest + (fr ? " \xc2\xbb" : "\"");
    // otherwise nothing: the prompt has the bot stay vague ("just farming a bit"), never a made-up task
    // The same test as the bank's wh_group_yes: a "sure, invite me" is never a lie.
    s.free = !bot->GetGroup() && !player->GetGroup() && !instance && !bot->IsInCombat() &&
             std::abs(int32(bot->GetLevel()) - int32(player->GetLevel())) <= 5;
    uint8 const arch = CoaSoul::Get(bot).archetype;
    s.archetype = arch < 5 ? "lqwtp"[arch] : 'w';
    s.playerName = player->GetName();
    s.playerRace = RaceName(player->getRace(), loc);
    s.playerClass = ClassName(player->getClass(), loc);
    s.playerLevel = player->GetLevel();
    s.playerGroup = withPlayer;
    s.playerGuild = bot->GetGuildId() && bot->GetGuildId() == player->GetGuildId();
    // The player's guild rank (0 the master, 1 an officer): now and then a "chef", a "boss" (3.5).
    s.playerRank = s.playerGuild ? int(player->GetRank()) : -1;
    s.rankRoll = uint32(GameTime::GetGameTimeMS().count() / 1000);
    // The real role (a bot: its strategies, what it does in a fight; a player: the spec), and who tanks and heals in
    // the bot's group: the model never claims another role nor promises to switch (29/11).
    auto roleOf = [](Player* p) {
        return PlayerbotAI::IsTank(p) ? "tank" : PlayerbotAI::IsHeal(p) ? "heal" : "dps";
    };
    s.role = roleOf(bot);
    if (Group* group = botGroup)
    {
        s.inGroup = true;
        if (PlayerbotAI* ai = GET_PLAYERBOT_AI(bot))
            s.move = ai->HasStrategy("stay", BOT_STATE_NON_COMBAT)     ? "stay"
                     : ai->HasStrategy("follow", BOT_STATE_NON_COMBAT) ? "follow"
                                                                       : "";
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            if (Player* m = ref->GetSource(); m && m->IsInWorld())
            {
                std::string const r = roleOf(m);
                if (r == "tank")
                    s.tanks.push_back(m->GetName());
                else if (r == "heal")
                    s.heals.push_back(m->GetName());
            }
    }
    return s;
}

// The text emotes of CoaMindTexts::Emotes, in its order.
uint32 const EMOTE_IDS[] = {TEXT_EMOTE_WAVE,  TEXT_EMOTE_HELLO, TEXT_EMOTE_BOW,   TEXT_EMOTE_LAUGH,  TEXT_EMOTE_CHEER, TEXT_EMOTE_THANK,
                            TEXT_EMOTE_NOD,   TEXT_EMOTE_SHRUG, TEXT_EMOTE_SMILE, TEXT_EMOTE_DANCE,  TEXT_EMOTE_SIGH,  TEXT_EMOTE_SALUTE,
                            TEXT_EMOTE_POINT, TEXT_EMOTE_CRY,   TEXT_EMOTE_FLEX,  TEXT_EMOTE_BYE};
static_assert(sizeof(EMOTE_IDS) / sizeof(EMOTE_IDS[0]) == sizeof(CoaMindTexts::Emotes) / sizeof(CoaMindTexts::Emotes[0]),
              "one text emote per name of CoaMindTexts::Emotes");

uint32 EmoteId(std::string const& name)
{
    int const i = EmoteIndex(name);
    return i < 0 ? 0 : EMOTE_IDS[i];
}

// ---------------------------------------------------------------- the whisper (world thread)

// The job's token, 0 when refused (full queue, a job in flight for this pair, stopped).
uint64 Push(Kind kind, uint64 pair, Player* bot, Player* player, std::string const& intent, std::string const& path,
            std::string body, std::string const& line = "", Sheet const* sheet = nullptr,
            CoaLive::MindChannel ch = CoaLive::MindChannel::Whisper)
{
    Job job;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        job.token = nextToken++;
        job.url = conf.url + path;
        // A load reads the model from disk into the player's GPU: often more than the chat deadline with the game
        // running. Cut at TimeoutMs, Ollama dropped it and every later line met a cold model again (test of 29/11).
        job.timeoutMs = kind == Kind::Load ? std::max<uint32>(conf.timeoutMs, LOAD_TIMEOUT_MS) : conf.timeoutMs;
        // TimeoutMs counts the wait in the queue too (3.7): a player's line then gets the bank's answer, a greeting or an
        // alt's own line is dropped.
        if (kind == Kind::Chat || kind == Kind::Greet || kind == Kind::Chatter)
            job.totalMs = conf.timeoutMs;
        Ask& ask = asks[job.token];
        ask.kind = kind;
        ask.pair = pair;
        ask.bot = bot ? bot->GetGUID() : ObjectGuid::Empty;
        ask.player = player ? player->GetGUID() : ObjectGuid::Empty;
        ask.intent = intent;
        ask.ch = ch;
        ask.atMs = GameTime::GetGameTimeMS().count();
        ask.free = sheet && sheet->free;
        ask.sameGroup = sheet && sheet->playerGroup;
        ask.follower = sheet && !sheet->crowdEcho.empty();
        if (conf.logConversations && !line.empty())
            lines[job.token] = line;
    }
    job.pair = kind == Kind::Condense ? (pair | CONDENSE_BIT) : pair;
    job.body = std::move(body);
    uint64 const token = job.token;
    if (queue->Push(std::move(job)))
        return token;
    std::lock_guard<std::mutex> guard(stateLock);
    asks.erase(token);
    lines.erase(token);
    if (kind == Kind::Chat)
        ++stats.queue;
    return 0;
}

// Under stateLock. Warm only when no cold load is in flight; `load`: the caller sends one (this call took the slot).
bool WarmOrLoad(Conf const& c, bool& load)
{
    bool const warm = !loadToken && Warm(lastUseMs, NowMs(), c.opts.keepAliveMin);
    load = !warm && !loadToken;
    if (load)
        loadToken = ~uint64(0);  // taken; the real token once pushed
    lastUseMs = NowMs();
    return warm;
}

// A cold load (WarmOrLoad said so), with a deadline of its own (LOAD_TIMEOUT_MS); the bank answers meanwhile.
void SendLoad(Conf const& c)
{
    uint64 const token =
        Push(Kind::Load, LOAD_PAIR, nullptr, nullptr, "", "/api/generate", LoadBody(c.model, c.opts));
    std::lock_guard<std::mutex> guard(stateLock);
    if (loadToken == ~uint64(0))
        loadToken = token;  // 0: the queue refused it, the next line tries again
    if (!token)
        lastUseMs = 0;
}

// CoA Live's greeter (lot L4), on the world thread with no CoA Live lock held, for a real player passing near the bot
// while greet_pass's pace allows a greeting. Taken: the model's line comes later through MindSay, from Update.
// CoA Live asks it before the bank answers a paced channel question: the model is on, reachable and warm.
bool MindReady()
{
    std::lock_guard<std::mutex> guard(stateLock);
    return conf.enable && !conf.model.empty() && reachable && !loadToken &&
           Warm(lastUseMs, NowMs(), conf.opts.keepAliveMin);
}

CoaLive::MindGreet OnMindGreet(Player* bot, Player* player)
{
    if (!bot || !player || !sRandomPlayerbotMgr.IsRandomBot(bot) || sRandomPlayerbotMgr.IsRandomBot(player))
        return CoaLive::MindGreet::None;
    uint64 const pair = PairOf(bot->GetGUID().GetCounter(), player->GetGUID().GetCounter());
    int64 const now = Now();
    Conf c;
    Memory mem;
    bool model = false, warm = false, load = false;
    int ordered = -1, playerLang = -1;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        c = conf;
        auto it = memories.find(pair);
        if ((!c.enable && !MomentsOn()) || it == memories.end() || !Known(it->second, now, c.memoryDays))
            return CoaLive::MindGreet::None;
        if (!c.enable)
            return CoaLive::MindGreet::Bank;  // no model: the bank greets someone it lived a moment with
        auto t = talks.find(pair);
        if (t != talks.end() && NowMs() - t->second.lastMs < uint64(c.endMinutes) * 60000)
            return CoaLive::MindGreet::None;  // they are talking already
        int64& last = lastGreet[pair];
        if (now - last < int64(CoaMindTexts::GreetPairSeconds))
            return CoaLive::MindGreet::None;
        last = now;
        mem = it->second;
        ordered = OrderedLocked(pair, player->GetGUID().GetCounter());
        if (auto pl = playerLanguage.find(player->GetGUID().GetCounter()); pl != playerLanguage.end())
            playerLang = pl->second;
        model = !c.model.empty() && reachable && queue;
        if (model)
            warm = WarmOrLoad(c, load);
    }
    if (load)
        SendLoad(c);
    if (!model || !warm)
        return CoaLive::MindGreet::Bank;  // no Ollama, or the model is loading: the bank's greet_known
    // The user's rule (02/12): an order, else the language the player writes in, else BotTextLocale.
    int const lang = ChooseLanguage(ordered, -1, -1, playerLang, DefaultLang(player));
    bool const fr = lang == LANG_FR;
    Sheet sheet = SheetOf(bot, player, fr);
    sheet.replyIn = ReplyInLine(lang);
    AvoidChatterStarts(player->GetGUID().GetCounter(), sheet);
    std::string body = GreetBody(c.model, sheet, mem, fr, now, c.opts);
    return Push(Kind::Greet, pair, bot, player, "", "/api/chat", std::move(body), "", &sheet, CoaLive::MindChannel::Say)
               ? CoaLive::MindGreet::Taken
               : CoaLive::MindGreet::Bank;
}

// CoA Live's handler (lot L2): a whisper, a party line that gave this bot the floor, or a /say at it.
// Under stateLock: a player's line the bank answers (or no one: the group's pace) still enters the talk, for the
// next answers and the memory ("call me Alex" lost in a group, 29/11).
void NoteHeardLocked(uint64 pair, Player* from, Player* to, std::string const& line, int lang)
{
    Talk& talk = talks[pair];
    talk.history.push_back({true, line});
    if (talk.history.size() > HISTORY)
        talk.history.erase(talk.history.begin(), talk.history.end() - HISTORY);
    ++talk.heard;
    talk.lastMs = NowMs();
    talk.fr = lang == LANG_FR;
    talk.lang = lang;
    talk.botName = to->GetName();
    talk.playerName = from->GetName();
}

void NoteHeard(uint64 pair, Player* from, Player* to, std::string const& line, int lang)
{
    std::lock_guard<std::mutex> guard(stateLock);
    NoteHeardLocked(pair, from, to, line, lang);
}

bool OnMindLine(Player* from, Player* to, std::string const& msg, std::string const& intent, CoaLive::MindChannel ch)
{
    if (!from || !to || !to->IsInWorld())
        return false;
    // A random bot, or the player's own alt (AiPlayerbot.CoaMind.IncludeAlts, CoaLiveMindRules::MindBot).
    PlayerbotAI* const toAI = GET_PLAYERBOT_AI(to);
    Player* const toMaster = toAI ? toAI->GetMaster() : nullptr;
    if (!CoaLiveMindRules::MindBot(sRandomPlayerbotMgr.IsRandomBot(to), sPlayerbotAIConfig.coaMindIncludeAlts,
                                   toMaster && toMaster == from))
        return false;
    Conf c;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        c = conf;
    }
    // "speak english": stored before any other check (a line the bank answers, or heard by the group, still orders).
    int const order = intent == "forget" ? -1 : LanguageOrder(Lowered(msg));
    // IA MIND+ off: only a German or Spanish order and its lifting, answered by the code below; never the model.
    if (!c.enable)
    {
        // "forget me": the moments are kept with the model off too, so they go too.
        if (intent == "forget" && MomentsOn())
        {
            Forget(from->GetGUID().GetCounter(), to->GetGUID().GetCounter());
            int const said = SureLanguage(msg, sPlayerbotAIConfig.botTextLocale);
            LanguageInfo const* const li = LanguageOf(said >= 0 ? said : DefaultLang(from));
            CoaLive::MindSay(to, from, li ? li->forgetAck : "ok, forgotten", TEXT_EMOTE_NOD, ch);
            LOG_INFO("playerbots.coa", "CoaMind: {} forgets {} (asked by whisper, model off)", to->GetName(), from->GetName());
            return true;
        }
        uint32 const playerKey = from->GetGUID().GetCounter();
        int ordered;
        {
            std::lock_guard<std::mutex> guard(stateLock);
            ordered = OrderedLocked(PairOf(to->GetGUID().GetCounter(), playerKey), playerKey);
        }
        if (!TakenWithModelOff(order, intent != "forget" && LanguageFree(Lowered(msg)), ordered))
            return false;
    }
    if (order >= 0)
    {
        uint32 const playerKey = from->GetGUID().GetCounter(), botKey = to->GetGUID().GetCounter();
        bool const whisper = ch == CoaLive::MindChannel::Whisper;
        bool const ownAlt = whisper && !sRandomPlayerbotMgr.IsRandomBot(to);
        {
            std::lock_guard<std::mutex> guard(stateLock);
            auto before = playerLanguage.find(playerKey);
            auto beforeMs = playerLanguageMs.find(playerKey);
            int const home = OrderHome(RecentHome(before != playerLanguage.end() ? before->second : -1,
                                                  beforeMs != playerLanguageMs.end() ? beforeMs->second : 0, NowMs()),
                                       LineLanguage(msg), order);
            if (ownAlt)
                botLangs[botKey] = order;  // the alt's own language: the dashboard shows it (its flag)
            else if (whisper)
                pairOrders[PairOf(botKey, playerKey)] = order, pairHomes[PairOf(botKey, playerKey)] = home,
                pairOrderMs[PairOf(botKey, playerKey)] = NowMs();
            else
            {
                playerOrders[playerKey] = order, playerHomes[playerKey] = home, playerOrderMs[playerKey] = NowMs();
                for (auto it = pairOrders.begin(); it != pairOrders.end();)  // the newer order for all bots wins
                    it = uint32(it->first & 0xFFFFFFFF) == playerKey ? pairOrders.erase(it) : std::next(it);
            }
            // The talks the order changes start afresh: their lines in the old language led the model back to it
            // (3.4.2, the probe of 02/12: the bot that said "ok, English from now on" went on in French, the others
            // obeyed). The memory stays.
            for (auto& [key, talk] : talks)
                if (uint32(key & 0xFFFFFFFF) == playerKey && (!whisper || uint32(key >> 32) == botKey))
                    talk.history.clear();
            ++languageOrders;
        }
        // Kept for the next run (playerbots_coa_mind_lang): the alt's row (player 0), the pair's, or the player's.
        if (ownAlt)
            WriteLang(0, botKey, order);
        else if (whisper)
            WriteLang(playerKey, botKey, order);
        else
            WriteLang(playerKey, 0, order, true);
    }
    // "speak any language" (LanguageFree): all the player's orders go, the group's and every bot's (the alt's flag
    // too, whispered to the alt); the bots follow the player's language again (3.4.2, the Pilote of 02/12).
    bool const freed = order < 0 && intent != "forget" && LanguageFree(Lowered(msg));
    if (freed)
    {
        uint32 const playerKey = from->GetGUID().GetCounter(), botKey = to->GetGUID().GetCounter();
        bool const whisper = ch == CoaLive::MindChannel::Whisper;
        bool const ownAlt = whisper && !sRandomPlayerbotMgr.IsRandomBot(to);
        {
            std::lock_guard<std::mutex> guard(stateLock);
            ForgetOrders(pairOrders, playerOrders, pairHomes, playerHomes, playerKey);
            if (ownAlt)
                botLangs.erase(botKey);
            for (auto& [key, talk] : talks)
                if (uint32(key & 0xFFFFFFFF) == playerKey && (!whisper || uint32(key >> 32) == botKey))
                    talk.history.clear();
        }
        ForgetLangs(playerKey, 0);
        if (ownAlt)
            PlayerbotsDatabase.Execute("DELETE FROM `playerbots_coa_mind_lang` WHERE `player` = 0 AND `bot` = {}", botKey);
    }
    // A public channel's line (AiPlayerbot.CoaMind.Channels): whispers and party lines first, the bank answers it
    // when jobs already wait.
    if (ch == CoaLive::MindChannel::Channel && !CoaMindChannel::QueueHasRoom(queue->Waiting()))
        return false;
    // The next bot of a raid or battleground burst (CoaLive::CrowdEcho): the model only with no job waiting, else the
    // bank's short line at once (never a wait behind the queue).
    std::string const crowdEcho = ch == CoaLive::MindChannel::Party || ch == CoaLive::MindChannel::Guild
                                      ? CoaLive::CrowdEcho(to, from)
                                      : std::string();
    if (!crowdEcho.empty() && queue->Waiting() > 0)
        return false;
    uint64 const pair = PairOf(to->GetGUID().GetCounter(), from->GetGUID().GetCounter());
    // The language of the line; not sure: the talk's, else the player's last sure line, else the default
    // (BotTextLocale, the client's locale). Spanish (3.4.2) and any language the prompts are not written in: the
    // English prompts and a line of the sheet (ReplyInLine).
    int lang;
    {
        int const said = SureLanguage(msg, sPlayerbotAIConfig.botTextLocale);  // "hi" on a German server: German
        std::lock_guard<std::mutex> guard(stateLock);
        auto t = talks.find(pair);
        int const talkLang = t != talks.end() && !t->second.history.empty() ? t->second.lang : -1;
        uint32 const playerKey = from->GetGUID().GetCounter();
        if (said >= 0)
            playerLanguage[playerKey] = said, playerLanguageMs[playerKey] = NowMs();
        auto p = playerLanguage.find(playerKey);
        // An order ("parle anglais") comes first, even before the line's own language (OrderedLanguage).
        int const ordered = OrderedLocked(pair, playerKey);
        lang = ChooseLanguage(ordered, said, talkLang, p != playerLanguage.end() ? p->second : -1, DefaultLang(from),
                              OrderHomeLocked(pair, playerKey));
    }
    bool const fr = lang == LANG_FR;

    // "forget me": the code decides, never the model, and it works with no model set.
    if (ForgetAsked(Lowered(msg)))
    {
        Forget(from->GetGUID().GetCounter(), to->GetGUID().GetCounter());
        LanguageInfo const* const li = LanguageOf(lang);
        CoaLive::MindSay(to, from, li ? li->forgetAck : "ok, forgotten", TEXT_EMOTE_NOD, ch);
        LOG_INFO("playerbots.coa", "CoaMind: {} forgets {} (asked by whisper)", to->GetName(), from->GetName());
        return true;
    }
    if (freed)
    {
        if (intent == "note" || ((ch == CoaLive::MindChannel::Party || ch == CoaLive::MindChannel::Guild) &&
                                 CoaLive::CrowdFollower(to, from)))
            return intent != "note";
        int const freeLang = LanguageFreeLang(Lowered(msg));
        CoaLive::MindSay(to, from, LanguageFreeAck(freeLang >= 0 ? freeLang : lang), TEXT_EMOTE_NOD, ch);
        LOG_INFO("playerbots.coa", "CoaMind: {} follows {}'s language again (orders lifted)", to->GetName(),
                 from->GetName());
        return true;
    }
    // The order's answer, by the code and in the language asked; a line only heard (intent "note") answers nothing.
    if (order >= 0)
    {
        if (intent == "note")
            return false;
        // One answer to an order: a burst's next bot says nothing (3.4.2, the probe of 02/12: "/raid parlez
        // français", two bots said "d'accord, je te parle en français maintenant").
        if ((ch == CoaLive::MindChannel::Party || ch == CoaLive::MindChannel::Guild) && CoaLive::CrowdFollower(to, from))
            return true;
        CoaLive::MindSay(to, from, LanguageOrderAck(order), TEXT_EMOTE_NOD, ch);
        LOG_INFO("playerbots.coa", "CoaMind: {} speaks {} to {} from now on", to->GetName(), LangCode(order),
                 from->GetName());
        return true;
    }
    std::string const line = Head(msg, 255);
    // The bot was still typing its answer to an earlier line: dropped, and out of the talk (Unsay). Not for a "note"
    // (the group's talk around the bot).
    if (intent != "note" && CoaLive::DropMindLine(to, from))
    {
        std::lock_guard<std::mutex> guard(stateLock);
        auto t = talks.find(pair);
        if (t != talks.end() && Unsay(t->second.history) && t->second.answers)
            --t->second.answers;
    }
    // "note": CoA Live heard a line no one answers (the group's pace): only the talk keeps it.
    if (intent == "note")
    {
        if (!c.model.empty())
            NoteHeard(pair, from, to, line, lang);
        return false;
    }
    if (c.model.empty() || !MindIntent(intent) || !HasLetter(line))
        return false;
    {
        // Ollama down (the last check or call): the bank answers at once, no deadline to wait (matrix case b).
        std::lock_guard<std::mutex> guard(stateLock);
        if (!reachable)
        {
            NoteHeardLocked(pair, from, to, line, lang);
            return false;
        }
    }
    {
        // The model left the GPU (no talk for KeepAliveMinutes): it loads now, and the bank answers this first line at
        // once instead of a cold call that could miss the deadline.
        bool warm, load;
        {
            std::lock_guard<std::mutex> guard(stateLock);
            warm = WarmOrLoad(c, load);
        }
        if (load)
            SendLoad(c);
        if (!warm)
        {
            NoteHeard(pair, from, to, line, lang);
            return false;
        }
    }
    {
        // A burst: the model is still on an earlier line of this player. One answer, to the last line: this one joins
        // the talk, and the answer in flight, now stale, is asked again with it (OnChat). No bank answer meanwhile.
        std::lock_guard<std::mutex> guard(stateLock);
        bool busy = false;
        for (auto const& [token, a] : asks)
            busy = busy || (a.kind == Kind::Chat && a.pair == pair);
        // A raid, party or guild line to a bot still answering the line before: the bank answers this one now
        // (3.4.2, the probe of 02/12: a raid line got 0 answers after 11 bursts, its bot's model job still queued);
        // the answer in flight stays the old line's.
        if (busy && (ch == CoaLive::MindChannel::Party || ch == CoaLive::MindChannel::Guild))
            return false;
        if (busy)
        {
            NoteHeardLocked(pair, from, to, line, lang);
            talks[pair].lastIntent = intent;
            return true;
        }
    }

    Memory mem;
    std::vector<Turn> history;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        Talk& talk = talks[pair];
        if (talk.answers >= c.maxTurns)
        {
            NoteHeardLocked(pair, from, to, line, lang);
            return false;  // the bank, and its whisper talk's escape, take the end of a long talk
        }
        history = talk.history;
        auto it = memories.find(pair);
        if (it != memories.end() && !Expired(it->second, Now(), c.memoryDays))
            mem = it->second;
    }
    Sheet sheet = SheetOf(to, from, fr);
    sheet.replyIn = AnswerInLine(lang, LineLanguage(msg));
    sheet.answerLang = lang;
    if (c.legends)
        sheet.legends = LegendsOf(line);
    // "who is Zarvok?" and no legend of that name: "never heard of them", not a made-up hero (3.4.2).
    sheet.unknownAsked = sheet.legends.empty() && CoaMindLegends::AsksAboutSomeone(line);
    sheet.pastAsked = PastAsked(line);
    sheet.crowdEcho = crowdEcho;
    if (ch == CoaLive::MindChannel::Party || ch == CoaLive::MindChannel::Guild)
        sheet.avoidStarts = CoaLive::CrowdStarts(to, from);
    // The player's own alt: its RP side (AiPlayerbot.CoaMind.AltPersonality, 3.5).
    // Never a random bot the player invited (the test of 01/12: "Linbec Bot gets its profile").
    if (c.altRp && toMaster && toMaster == from && !sRandomPlayerbotMgr.IsRandomBot(to))
        AltRpFor(to, sheet);
    std::string body = ChatBody(c.model, sheet, mem, history, line, fr, Now(), c.opts, intent);
    uint64 const token = Push(Kind::Chat, pair, to, from, intent, "/api/chat", std::move(body), line, &sheet, ch);
    // Queued or not (full queue: the bank answers now), the line enters the talk.
    std::lock_guard<std::mutex> guard(stateLock);
    NoteHeardLocked(pair, from, to, line, lang);
    Talk& talk = talks[pair];
    talk.lastIntent = intent;
    if (auto a = asks.find(token); token && a != asks.end())
        a->second.heard = talk.heard;
    return token != 0;
}

// ---------------------------------------------------------------- the answers (world thread, each update)

// Ollama up or down: said once in the log at each change (no spam), checked every 60 s while up, 15 s while down.
// The model named in AiPlayerbot.CoaMind.Model must be in /api/tags ("name" or "name:latest").
void SetReachable(bool up, std::string const& error)
{
    bool changed = false;
    std::string url;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        changed = reachable != up;
        reachable = up;
        if (!up)
            lastError = error;
        else
            lastError.clear();
        if (changed && !up)
            nextPingMs = NowMs() + 15000;
        url = conf.url;
    }
    if (changed && up)
        LOG_INFO("playerbots.coa", "CoaMind: Ollama at {} answers: the bots talk through it again.", url);
    else if (changed)
        LOG_WARN("playerbots.coa", "CoaMind: Ollama at {} does not answer ({}): the bank answers until it is back.", url, error);
}

bool ModelListed(std::vector<std::string> const& list, std::string const& model)
{
    for (std::string const& m : list)
        if (m == model || m == model + ":latest")
            return true;
    return false;
}

void OnChat(Ask const& ask, Done const& d, Conf const& c)
{
    Player* bot = ObjectAccessor::FindPlayer(ask.bot);
    Player* player = ObjectAccessor::FindPlayer(ask.player);
    if (!bot || !player)
        return;
    std::string why, raw;
    Reply r;
    if (d.status != 200)
        why = d.error == "timeout" || d.error == "late" ? d.error : "http";
    // Not a slow model but no Ollama at all (refused, unreachable, no such model): the bank takes every line now.
    if (d.status == 404 || (d.status == 0 && d.error != "timeout" && d.error != "late" && d.error != "cancelled"))
        SetReachable(false, d.error.empty() ? "http " + std::to_string(d.status) : d.error);
    else if (d.status == 200)  // a timeout or an HTTP 500 keeps its own reason, never "filter" (3.7)
    {
        raw = Content(d.body);
        r = Clean(raw);
        if (!r.ok)
        {
            why = "filter";
            // A JSON cut short: the answer ran out of NumPredict, not a broken model.
            if (r.reason == "json" && d.body.find("\"done_reason\":\"length\"") != std::string::npos)
                r.reason = "length";
        }
    }
    // Stale: the player said more since this line was asked (a burst). Its last line is asked again, alone, whether
    // the model answered or failed (a failure answered the old line from the bank before, 29/11).
    std::string again, againIntent;
    if (ask.kind == Kind::Chat)
    {
        std::lock_guard<std::mutex> guard(stateLock);
        auto t = talks.find(ask.pair);
        if (t != talks.end())
        {
            again = TakeStale(t->second.history, t->second.heard, ask.heard);
            againIntent = t->second.lastIntent;
        }
    }
    if (why.empty())
    {
        std::lock_guard<std::mutex> guard(stateLock);
        std::string prev;
        auto t = talks.find(ask.pair);
        if (!again.empty())
            why = "stale";
        if (t != talks.end())
            for (auto it = t->second.history.rbegin(); it != t->second.history.rend() && prev.empty(); ++it)
                if (!it->player)
                    prev = it->text;
        std::string const came = r.say;
        r.say = Tidy(Untic(Unlaugh(Rarer(r.say, prev), uint32(NowMs() / 5 + r.say.size())),
                           uint32(NowMs() / 7 + r.say.size())));
        // A line the cleaning broke ("tout à, on fait..."): as it came; a line that came broken: refused (3.4.2-e).
        if (Broken(came))
        {
            if (why.empty())
                why = "filter", r.reason = "cassee";
        }
        else if (Broken(r.say))
            r.say = came;
        // The question back to the player once in three answers of the bot at most; no "what's the plan?" the
        // player's line did not ask for (3.4.2-b).
        if (!r.say.empty())
        {
            if (t != talks.end())
                for (auto it = t->second.history.rbegin(); it != t->second.history.rend(); ++it)
                    if (it->player)
                    {
                        r.say = DropPlanTail(r.say, it->text);
                        break;
                    }
            if (backQuestions.size() > 4096)
                backQuestions.clear();
            uint8& recent = backQuestions[uint32(ask.pair >> 32)];
            if (BackQuestion(r.say) != std::string::npos && BackQuestionTooSoon(recent))
                r.say = DropBackQuestion(r.say);
            recent = uint8((recent << 1) | (BackQuestion(r.say) != std::string::npos ? 1 : 0));
        }
        // An answer surely in another language than the talk's (3.4.2, the probe of 02/12: "yo Tester, what's the
        // plan tonite?" to "salut tout le monde", a small model drifting): refused, the bank answers in the right one.
        if (why.empty() && t != talks.end() && t->second.lang >= 0)
            if (SurelyOtherLanguage(r.say, t->second.lang))
                why = "filter", r.reason = "langue";
        bool const inSight = bot->IsInWorld() && bot->GetMapId() == player->GetMapId() && bot->IsWithinDist(player, 40.0f);
        bool const emote = t != talks.end() ? KeepEmote(r.emote, t->second.answers + (t->second.history.size() > 1 ? 1 : 0),
                                                        t->second.sinceEmote, inSight)
                                            : KeepEmote(r.emote, 0, 3, inSight);
        if (!emote)
            r.emote.clear();
        if (why.empty() && r.say.empty())
            why = "filter", r.reason = "abrev";
        // A spontaneous line close to one of the last ones heard in the player's group (3.4.2, raid lines every 1 to
        // 3 min: never twice the same thing): refused, the turn is lost (no bank line for a line nobody asked).
        if (why.empty() && (ask.kind == Kind::Chatter || ask.kind == Kind::Greet))
            if (auto rc = chatterLines.find(uint32(ask.pair & 0xFFFFFFFF)); rc != chatterLines.end())
                for (std::string const& before : rc->second)
                    if (CoaMindCrowd::Copy(r.say, before) || CoaMindCrowd::Near(r.say, before))
                    {
                        why = "filter", r.reason = "copie";
                        break;
                    }  // nothing left but abbreviations (counted as a queue refusal before)
        std::vector<std::string> said;
        if (t != talks.end())
            for (auto it = t->second.history.rbegin(); it != t->second.history.rend() && said.size() < 3; ++it)
                if (!it->player)
                    said.push_back(it->text);
        if (why.empty() && Repeats(r.say, said))
            why = "filter", r.reason = "repete";
    }
    // Words put in the mouth of a person the sheet names (the guild master, the group's leader): refused, the bank
    // answers (3.4.2-e, a test of 02/12: "Aldric said we needed the extra gold", made up).
    if (why.empty())
    {
        std::vector<std::string> names;
        auto other = [&](ObjectGuid guid, std::string const& name) {
            if (!name.empty() && guid != bot->GetGUID() && guid != player->GetGUID())
                names.push_back(name);
        };
        if (Guild* guild = bot->GetGuildId() ? sGuildMgr->GetGuildById(bot->GetGuildId()) : nullptr)
            if (Guild::Member const* master = guild->GetMember(guild->GetLeaderGUID()))
                other(guild->GetLeaderGUID(), master->GetName());
        if (Group* group = CoaLive::InPlayersGroup(bot, player) ? player->GetGroup() : bot->GetGroup())
            if (Player* leader = ObjectAccessor::FindPlayer(group->GetLeaderGUID()))
                other(leader->GetGUID(), leader->GetName());
        if (QuotesSomeone(r.say, names))
            why = "filter", r.reason = "parole";
    }
    // Another bot already said it to the player, word for word (3.4.2, a raid burst): refused (outside stateLock:
    // CrowdCopies takes CoaLive's lock).
    if (why.empty() && (ask.ch == CoaLive::MindChannel::Party || ask.ch == CoaLive::MindChannel::Guild) &&
        CoaLive::CrowdCopies(bot, player, r.say))
        why = "filter", r.reason = "copie";
    // A channel answer that comes too late is not said: the bank's channel line instead (never a late answer).
    if (why.empty() && ask.ch == CoaLive::MindChannel::Channel &&
        !CoaMindChannel::Fresh(ask.atMs, GameTime::GetGameTimeMS().count()))
        why = "late";
    if (why == "stale")
    {
        if (!OnMindLine(player, bot, again, againIntent, ask.ch))
            CoaLive::AnswerFromBank(bot, player, againIntent, ask.ch);
        return;
    }
    // A burst's follower whose turn is over (the player said more, a new burst, 20 s gone): never said late, nor the
    // bank instead (3.5, the probe of 01/12: a second answer long after, "salut Feri").
    if (ask.follower && !CoaLive::CrowdFollower(bot, player))
    {
        LOG_INFO("playerbots.coa", "CoaMind: {} -> {}: a follower's answer too late, not said", bot->GetName(),
                  player->GetName());
        return;
    }
    // A spontaneous line whose player fights now (the model took seconds; 3.4.2-h): not said, no bank line instead.
    if (ask.kind == Kind::Chatter && why.empty() && !r.say.empty() &&
        (CoaMindAltChatter::PlayerFights(player->IsInCombat(), uint32(player->getAttackers().size())) ||
         bot->IsInCombat()))
    {
        LOG_INFO("playerbots.coa", "CoaMind: chatter in {}'s group skipped: the player fights ({} not said)",
                 player->GetName(), bot->GetName());
        return;
    }
    bool const said = why.empty() && !r.say.empty() && CoaLive::MindSay(bot, player, r.say, EmoteId(r.emote), ask.ch);
    if (!said)
    {
        {
            std::lock_guard<std::mutex> guard(stateLock);
            if (why == "timeout")
            {
                ++stats.timeout;
                // A chat that timed out may have hung up on a load (Ollama drops it then): the next line is cold and
                // sends a load with its own deadline instead of another short chat.
                if (!loadToken)
                    lastUseMs = 0;
            }
            else if (why == "http")
                ++stats.http, lastError = d.error.empty() ? "http " + std::to_string(d.status) : d.error;
            else if (why == "filter")
            {
                ++stats.filter, ++stats.filters[r.reason];
                // LogConversations only: the refused answer and why, to find a filter's false positive (29/11).
                if (c.logConversations)
                    LOG_INFO("playerbots.coa", "CoaMind: {} -> {}: refused ({}): {}", bot->GetName(), player->GetName(),
                             r.reason, Head(raw, 400));
            }
            else
                ++stats.queue;
        }
        LOG_DEBUG("playerbots.coa", "CoaMind: {} -> {}: the bank answers ({} {})", bot->GetName(), player->GetName(),
                  why.empty() ? "queue" : why, why == "filter" ? r.reason : d.error);
        // A spontaneous line refused by a filter (a copy, the language): its group tries again soon (AltChatterTick,
        // 3.4.2-e) rather than after a whole new wait.
        if (ask.kind == Kind::Chatter && why == "filter")
        {
            std::lock_guard<std::mutex> guard(stateLock);
            if (chatterRefused.size() > 1000)
                chatterRefused.clear();
            chatterRefused.insert(uint32(ask.pair >> 32));
        }
        if (ask.kind == Kind::Greet || ask.kind == Kind::Chatter)
            return;  // a greeting (or an alt's own line) that failed: the bot just walks by (the pace is already counted)
        if (!again.empty())
        {
            if (!OnMindLine(player, bot, again, againIntent, ask.ch))
                CoaLive::AnswerFromBank(bot, player, againIntent, ask.ch);
            return;
        }
        // A burst's follower refused: silence, unless the line is one everyone can echo (CoaMindCrowd::Crowd::Quiet);
        // the bot that answered first already did, so the player is never left without an answer.
        if ((ask.ch == CoaLive::MindChannel::Party || ask.ch == CoaLive::MindChannel::Guild) &&
            CoaLive::CrowdQuiet(bot, player))
            return;
        int bankLocale = -1;
        {
            std::lock_guard<std::mutex> guard(stateLock);
            auto t = talks.find(ask.pair);
            if (t != talks.end())
                bankLocale = LocaleOfLanguage(t->second.lang);
        }
        // A Spanish or German talk: the bank has no lines in it, so a short line for a hello, a how are you...,
        // else silence, never an English "yeah?" (3.4.2-b, a test of 02/12; German 3.6.1).
        if (int const own = LanguageOfLocale(bankLocale); ModelOnlyLanguage(own))
        {
            std::string const es = ModelOnlyFallback(own, ask.intent, uint32(NowMs() / 3));
            if (es.empty() || !CoaLive::MindSay(bot, player, es, 0, ask.ch))
                LOG_INFO("playerbots.coa", "CoaMind: {} -> {}: no coded answer ({} {})", bot->GetName(),
                         player->GetName(), why.empty() ? "the say refused it" : why,
                         why == "filter" ? r.reason : d.error);
            return;
        }
        if (!CoaLive::AnswerFromBank(bot, player, ask.intent, ask.ch, bankLocale))
            LOG_INFO("playerbots.coa", "CoaMind: {} -> {}: no answer, the bank had none either ({} {})", bot->GetName(),
                     player->GetName(), why.empty() ? "queue" : why, why == "filter" ? r.reason : d.error);
        return;
    }
    {
        std::lock_guard<std::mutex> guard(stateLock);
        ++stats.answers;
        stats.ms.push_back(d.ms);
        if (stats.ms.size() > TIMES)
            stats.ms.pop_front();
        auto t = talks.find(ask.pair);
        if (t != talks.end())
        {
            t->second.history.push_back({false, r.say});
            if (t->second.history.size() > HISTORY)
                t->second.history.erase(t->second.history.begin(), t->second.history.end() - HISTORY);
            ++t->second.answers;
            t->second.sinceEmote = r.emote.empty() ? t->second.sinceEmote + 1 : 0;
            t->second.lastMs = NowMs();
        }
        if (ask.kind == Kind::Chatter || ask.kind == Kind::Greet)
        {
            std::deque<std::string>& kept = chatterLines[uint32(ask.pair & 0xFFFFFFFF)];
            kept.push_back(r.say);
            if (kept.size() > CHATTER_LINES)
                kept.pop_front();
        }
        auto l = lines.find(d.job.token);
        if (c.logConversations && l != lines.end())
        {
            logged.push_back({Now(), bot->GetName(), player->GetName(), l->second, r.say});
            if (logged.size() > LOGGED)
                logged.pop_front();
        }
        if (l != lines.end())
            lines.erase(l);
    }
    // The model only proposes; the code checks (AllowedAction), then CoA Live checks again and acts (lot L2), right
    // after the line it goes with.
    std::string const action = ask.kind == Kind::Greet || ask.kind == Kind::Chatter ? "" : AllowedAction(r.action, ask.free, ask.sameGroup, ask.intent);
    if (!action.empty() && action != "forget")
    {
        bool const done = CoaLive::MindAct(bot, player, action, ask.ch);
        LOG_DEBUG("playerbots.coa", "CoaMind: {} -> {}: action {} ({})", bot->GetName(), player->GetName(), action,
                  done ? "done" : "refused");
    }
    if (action == "forget")
        Forget(player->GetGUID().GetCounter(), bot->GetGUID().GetCounter());
}

// CoA Live's sink (lot L2, world thread, no CoA Live lock held): a moment lived together, kept in the pair's memory.
void OnMindEvent(uint32 botGuid, uint32 playerGuid, std::string const& key, std::string const& detail)
{
    Memory noted;
    uint64 const pair = PairOf(botGuid, playerGuid);
    {
        std::lock_guard<std::mutex> guard(stateLock);
        if (!conf.enable && !MomentsOn())
            return;
        auto it = memories.find(pair);
        Memory const old = it != memories.end() && !Expired(it->second, Now(), conf.memoryDays) ? it->second : Memory();
        noted = Note(old, key, detail, Now());
        if (noted.events == old.events && noted.last == old.last)
            return;  // an unknown key, or an empty or banned detail; the same moment again only moves its date
        memories[pair] = noted;
    }
    SaveMemory(pair, noted);
}

void OnCondense(Ask const& ask, Done const& d, Conf const& c)
{
    Memory merged;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        auto it = memories.find(ask.pair);
        Memory old = it != memories.end() && !Expired(it->second, Now(), c.memoryDays) ? it->second : Memory();
        merged = Merge(old, d.status == 200 ? Content(d.body) : "", Now(), &ask.source, ask.lang);
        memories[ask.pair] = merged;
    }
    SaveMemory(ask.pair, merged);
}

void OnTags(Done const& d, Conf const& c)
{
    std::vector<std::string> const list = d.status == 200 ? Models(d.body) : std::vector<std::string>();
    {
        std::lock_guard<std::mutex> guard(stateLock);
        pingMs = d.ms;
        if (d.status == 200)
            models = list;
    }
    if (d.status != 200)
        SetReachable(false, d.error.empty() ? "http " + std::to_string(d.status) : d.error);
    else if (!c.model.empty() && !ModelListed(list, c.model))
        SetReachable(false, "model " + c.model + " not in ollama list");
    else
    {
        SetReachable(true, "");
        bool warm, start = false;
        Options keep = c.opts;
        {
            std::lock_guard<std::mutex> guard(stateLock);
            warm = Warm(lastUseMs, NowMs(), c.opts.keepAliveMin);
            keep.keepAliveLeftS = KeepAliveLeftS(lastUseMs, NowMs(), c.opts.keepAliveMin);
            if (!c.model.empty() && !warm && PreloadAtStart(startLoad, lastUseMs, loadToken))
            {
                loadToken = ~uint64(0);  // taken, as WarmOrLoad; the bank answers until it ends
                lastUseMs = NowMs();
                start = true;
            }
            startLoad = false;
        }
        // No talk for KeepAliveMinutes: no reload, Ollama frees the player's GPU by itself (the game shares it). Once
        // after a start or a reload, the model listed: loaded now, not at the first player's line. While warm, the
        // check keeps the model only for the time left (Ollama restarted meanwhile: loaded again), never longer.
        if (start)
            SendLoad(c);
        else if (!c.model.empty() && warm)
            Push(Kind::Load, LOAD_PAIR, nullptr, nullptr, "", "/api/generate", LoadBody(c.model, keep));
    }
}

// A conversation is over after EndMinutes without a line: one call condenses it into the pair's memory. A refused
// call still moves the date and the count (Merge of nothing).
void EndTalks(uint64 nowMs, Conf const& c)
{
    struct Ended
    {
        uint64 pair;
        Talk talk;
        Memory old;
    };
    std::vector<Ended> ended;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        for (auto it = lastGreet.begin(); it != lastGreet.end();)
            it = Now() - it->second >= int64(CoaMindTexts::GreetPairSeconds) ? lastGreet.erase(it) : std::next(it);
        for (auto it = talks.begin(); it != talks.end();)
        {
            if (nowMs - it->second.lastMs < uint64(c.endMinutes) * 60000)
            {
                ++it;
                continue;
            }
            size_t said = 0;
            for (Turn const& t : it->second.history)
                said += t.player ? 1 : 0;
            // The model answered, or the player said enough for a memory even when the bank answered it all.
            if (it->second.answers || said >= 2)
            {
                auto m = memories.find(it->first);
                ended.push_back({it->first, std::move(it->second),
                                 m != memories.end() && !Expired(m->second, Now(), c.memoryDays) ? m->second : Memory()});
            }
            it = talks.erase(it);
        }
    }
    // A summary keeps the model only for the time left after the last player line (0: Ollama unloads it right after),
    // and is no use of its own: lastUseMs stays (3.4.2, the GPU freed 10 min after the last line, not 20).
    Options keep = c.opts;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        keep.keepAliveLeftS = KeepAliveLeftS(lastUseMs, nowMs, c.opts.keepAliveMin);
    }
    for (Ended& e : ended)
    {
        int const lang = PlayerLanguage(e.talk.history, e.talk.fr);  // the summary in the player's language
        std::string body =
            CondenseBody(c.model, e.talk.botName, e.talk.playerName, e.talk.history, e.old, lang == 1, keep);
        uint64 const token =
            c.model.empty() ? 0 : Push(Kind::Condense, e.pair, nullptr, nullptr, "", "/api/chat", std::move(body));
        if (token)
        {
            std::lock_guard<std::mutex> guard(stateLock);
            auto it = asks.find(token);
            if (it != asks.end())
            {
                it->second.source = MemorySource(e.talk.history, e.old);
                it->second.lang = lang;
            }
        }
        else
        {
            Memory const merged = Merge(e.old, "", Now(), nullptr, lang);
            {
                std::lock_guard<std::mutex> guard(stateLock);
                memories[e.pair] = merged;
            }
            SaveMemory(e.pair, merged);
        }
    }
}

void Purge(Conf const& c)
{
    bool ready = false;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        ready = memoryReady;
        for (auto it = memories.begin(); it != memories.end();)
            it = Expired(it->second, Now(), c.memoryDays) ? memories.erase(it) : std::next(it);
    }
    if (ready)
        PlayerbotsDatabase.Execute("DELETE FROM `playerbots_coa_mind_memory` WHERE `last` < {}",
                                   Now() - int64(c.memoryDays) * 86400);
}

// ---------------------------------------------------------------- the dashboard's file (squidbot/mind.json)

std::filesystem::path Dir()
{
    std::string dir = sPlayerbotAIConfig.coaLiveDataDir;
    if (dir.empty())
        dir = (std::filesystem::path(sConfigMgr->GetOption<std::string>("LogsDir", "", false)) / "squidbot").string();
    return std::filesystem::path(dir);
}

bool MindWatched()
{
    std::error_code error;
    std::filesystem::path const watch = Dir() / "watch.json";
    if (!std::filesystem::exists(watch, error))
        return false;
    std::ifstream in(watch, std::ios::binary);
    char head[4096];
    in.read(head, sizeof(head));  // the dashboard's file is a few dozen bytes: never more than 4 KB read here
    std::string const text(head, size_t(in.gcount()));
    auto const fileTime = std::filesystem::last_write_time(watch, error);
    int64 const fileEpoch = error ? 0
                                  : std::chrono::duration_cast<std::chrono::seconds>(
                                        (fileTime - std::filesystem::file_time_type::clock::now()) +
                                        std::chrono::system_clock::now().time_since_epoch())
                                        .count();
    return Watched(text, "mind", fileEpoch, Now());
}

std::string CountsJson(std::map<std::string, uint64> const& m)
{
    std::string s = "{";
    for (auto const& [k, v] : m)
        s += (s.size() > 1 ? "," : "") + Quote(k) + ":" + std::to_string(v);
    return s + "}";
}

std::string StatusJson()
{
    std::lock_guard<std::mutex> guard(stateLock);
    std::vector<uint32_t> times(stats.ms.begin(), stats.ms.end());
    std::string s = "{\"at\":" + std::to_string(Now()) + ",\"enable\":" + (conf.enable ? "true" : "false") +
                    ",\"url\":" + Quote(conf.url) + ",\"model\":" + Quote(conf.model) +
                    ",\"reachable\":" + (reachable ? "true" : "false") + ",\"models\":" + ListJson(models) +
                    ",\"pingMs\":" + std::to_string(pingMs) + ",\"lastError\":" + Quote(lastError) +
                    ",\"p50\":" + std::to_string(Percentile(times, 50)) + ",\"p95\":" + std::to_string(Percentile(times, 95)) +
                    ",\"queued\":" + std::to_string(asks.size()) + ",\"refused\":" + std::to_string(queue->Refused()) +
                    ",\"answers\":" + std::to_string(stats.answers) + ",\"fallback\":{\"timeout\":" +
                    std::to_string(stats.timeout) + ",\"http\":" + std::to_string(stats.http) +
                    ",\"filter\":" + std::to_string(stats.filter) + ",\"filters\":" + CountsJson(stats.filters) +
                    ",\"queue\":" + std::to_string(stats.queue) +
                    "},\"forgets\":" + std::to_string(stats.forgets) + ",\"talks\":" + std::to_string(talks.size()) +
                    ",\"memories\":" + std::to_string(memories.size()) + ",\"altRp\":{\"rows\":" + std::to_string(altRps.size()) +
                    ",\"refused\":" + std::to_string(altRpRefused) + "}" + ",\"languageOrders\":" + std::to_string(languageOrders) + ",\"altChatter\":{\"asked\":" +
                    std::to_string(chatterAsked) + ",\"skipped\":" + std::to_string(chatterSkipped) + "}" + ",\"memoryDays\":" +
                    std::to_string(conf.memoryDays) + ",\"log\":[";
    if (conf.logConversations)
        for (size_t i = 0; i < logged.size(); ++i)
            s += std::string(i ? "," : "") + "{\"at\":" + std::to_string(logged[i].at) + ",\"bot\":" + Quote(logged[i].bot) +
                 ",\"player\":" + Quote(logged[i].player) + ",\"line\":" + Quote(logged[i].line) +
                 ",\"say\":" + Quote(logged[i].say) + "}";
    return s + "]}\n";
}

// Off the world thread: a .tmp beside the file, renamed over it. A write still going skips the next one.
void Post(std::filesystem::path const& path, std::string text)
{
    if (writing.exchange(true))
        return;
    if (poster.joinable())
        poster.join();  // ended: `writing` was false
    poster = std::thread([path, text = std::move(text)]()
    {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        std::filesystem::path const tmp = path.string() + ".tmp";
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out << text;
        }
        for (int attempt = 0; attempt < 5; ++attempt)
        {
            std::filesystem::rename(tmp, path, error);
            if (!error)
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        writing = false;
    });
}

// ---------------------------------------------------------------- AltChatter (3.4.1)

std::unordered_map<uint32, uint64> spokeMs;  // under stateLock: a real player's last say or group line (NowMs)
struct ChatterGroup
{
    uint64 nextMs = 0;
    uint32 lastAlt = 0;
    uint8 lastTopic = 0;  // a raid's last CoaMindRaidChatter::Topic
    uint32 asked = 0;     // the bot asked last (its line refused: chatterRefused)
    uint32 retries = 0;   // tries again after a refusal, CoaMindAltChatter::RETRIES_MAX at most (3.4.2-e)
    bool retry = false;   // the turn due is such a try
    std::string skipped;  // the reason the due turn was last skipped, logged once (3.4.2-e)
};
// A raid's last rare loot (CoaMindRaidChatter's LOOT), by the group's guid counter, under stateLock.
struct RaidLoot
{
    std::string item, who;
    uint64 ms = 0;
};
std::unordered_map<uint32, RaidLoot> raidLoot;
std::unordered_map<uint32, ChatterGroup> chatterGroups;  // world thread, by the group's guid counter
std::unordered_map<uint32, CoaMindAltChatter::GroupLang> groupLangs;  // by player, under stateLock (3.4.2-e)
uint64 chatterScanMs = 0;
constexpr uint64 CHATTER_SCAN_MS = 5000;

// A real player's say, party, raid or guild line: AltChatter keeps quiet a minute, and its language (a sure one) is
// the player's last (the test of 01/12: an English line from an alt to a French player on an English client).
// `groupLine`: said in the player's group, or whispered to one of its members: the group's language (GroupLang).
void Spoke(Player* player, uint32 lang, std::string const& msg, bool groupLine = false)
{
    if (!player || lang == LANG_ADDON || !IsRealPlayer(player))
        return;
    // A language order ("/raid speak english") is not the player's own language: OrderHome reads the one before it.
    int const said = LanguageOrder(Lowered(msg)) >= 0 ? -1 : LineLanguage(msg);
    Group* const group = groupLine ? player->GetGroup() : nullptr;
    std::lock_guard<std::mutex> guard(stateLock);
    if (group)
    {
        if (groupLangs.size() > 5000)
            groupLangs.clear();
        CoaMindAltChatter::NoteGroupLine(groupLangs[player->GetGUID().GetCounter()], group->GetGUID().GetRawValue(),
                                         said);
    }
    spokeMs[player->GetGUID().GetCounter()] = NowMs();
    if (said >= 0)
        playerLanguage[player->GetGUID().GetCounter()] = said,
        playerLanguageMs[player->GetGUID().GetCounter()] = NowMs();
}

// The speaker's line: its sheet (RP side for an alt, zone, level, what the group does), the model, then party chat
// (a raid: /raid, SetMindGroupChat) through OnChat and MindSay (the same filters as an answer). A refused or failed
// line: nothing. Its language (the user's rule, 02/12): an order, else the group's (the last sure language its human
// leader, else `player`, wrote since in this group: GroupLang), else the server's (BotTextLocale). A language spoken
// before the group, or to bots out of it, no longer counts. `ask` empty: AltChatter's party line.
void ChatterSay(Conf const& c, Player* speaker, Player* player, std::string const& raidTopicKey,
                CoaMindRaidChatter::Topic topic, CoaMindRaidChatter::Facts const& facts)
{
    uint64 const pairKey = PairOf(speaker->GetGUID().GetCounter(), player->GetGUID().GetCounter());
    Group* const group = player->GetGroup();
    Player* const leader = group ? ObjectAccessor::FindPlayer(group->GetLeaderGUID()) : nullptr;
    Player* const voice = leader && IsRealPlayer(leader) ? leader : player;
    int lang;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        int const ordered = OrderedLocked(pairKey, player->GetGUID().GetCounter());
        auto g = groupLangs.find(voice->GetGUID().GetCounter());
        int const groupLang = g == groupLangs.end() || !group
                                  ? -1
                                  : CoaMindAltChatter::LangOfGroup(g->second, group->GetGUID().GetRawValue());
        lang = CoaMindAltChatter::ChatterLanguage(ordered, groupLang, DefaultLang(player));
    }
    bool const fr = lang == LANG_FR;
    Sheet sheet = SheetOf(speaker, player, fr);
    sheet.replyIn = ReplyInLine(lang);
    AvoidChatterStarts(player->GetGUID().GetCounter(), sheet);
    if (!sRandomPlayerbotMgr.IsRandomBot(speaker))
        AltRpFor(speaker, sheet);
    bool const raid = topic != CoaMindRaidChatter::NONE;
    std::string body = raid ? RaidChatterBody(c.model, sheet, fr,
                                              CoaMindRaidChatter::Ask(topic, facts, fr, urand(0, 0x7FFFFFFF)) +
                                                  CoaMindRaidChatter::Form(urand(0, 0x7FFFFFFF), fr),
                                              c.opts)
                            : ChatterBody(c.model, sheet, fr, c.opts);
    if (raid)
        CoaLive::SetMindGroupChat(speaker, player, uint8(CoaMindCrowd::Chat::Raid));
    if (Push(Kind::Chatter, pairKey, speaker, player, "", "/api/chat", std::move(body), "", &sheet,
             CoaLive::MindChannel::Party))
        LOG_DEBUG("playerbots.coa", "CoaMind: {} speaks to {}'s {} ({})", speaker->GetName(), player->GetName(),
                  raid ? "raid" : "party", raid ? raidTopicKey : std::string("AltChatter"));
}

// The facts of a raid for its lines (CoaMindRaidChatter), read from the game now: never a fact it did not give.
CoaMindRaidChatter::Facts RaidFacts(Group* group, Player* player, uint64 nowMs)
{
    CoaMindRaidChatter::Facts f;
    for (GroupReference* r = group->GetFirstMember(); r; r = r->next())
    {
        Player* const m = r->GetSource();
        if (!m || !m->IsInWorld() || !m->IsAlive() || m->GetMapId() != player->GetMapId())
            continue;
        if (f.noWeapon.empty() && m->GetLevel() >= 10 &&
            !m->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND))
            f.noWeapon = m->GetName();
        if (f.lowManaHealer.empty() && !m->IsInCombat() && PlayerbotAI::IsHeal(m) && m->getPowerType() == POWER_MANA &&
            m->GetMaxPower(POWER_MANA) > 0)
        {
            uint32 const pct = uint32(uint64(m->GetPower(POWER_MANA)) * 100 / m->GetMaxPower(POWER_MANA));
            if (pct < CoaMindRaidChatter::LOW_MANA_PCT)
                f.lowManaHealer = m->GetName(), f.manaPct = pct;
        }
        if (f.noBuff.empty() && m->GetLevel() >= 10)
        {
            bool buffed = false;
            for (auto const& [id, app] : m->GetAppliedAuras())
            {
                Aura const* const aura = app->GetBase();
                if (app->IsPositive() && aura->GetCasterGUID() != m->GetGUID() && aura->GetCasterGUID().IsPlayer() &&
                    aura->GetMaxDuration() >= 5 * MINUTE * IN_MILLISECONDS)
                {
                    buffed = true;
                    break;
                }
            }
            if (!buffed)
                f.noBuff = m->GetName();
        }
    }
    // The nearest boss alive in sight, out of a fight, in an instance.
    if (player->GetMap() && player->GetMap()->IsDungeon())
    {
        std::list<Unit*> around;
        Acore::AnyUnitInObjectRangeCheck check(player, 100.0f);
        Acore::UnitListSearcher<Acore::AnyUnitInObjectRangeCheck> searcher(player, around, check);
        Cell::VisitObjects(player, searcher, 100.0f);
        float best = 1000.0f;
        for (Unit* u : around)
            if (Creature* cr = u->ToCreature(); cr && cr->IsAlive() && !cr->IsInCombat() && cr->IsDungeonBoss())
                if (float const d = player->GetDistance(cr); d < best)
                    best = d, f.boss = cr->GetName();
    }
    {
        std::lock_guard<std::mutex> guard(stateLock);
        auto l = raidLoot.find(group->GetGUID().GetCounter());
        if (l != raidLoot.end() && nowMs < l->second.ms + CoaMindRaidChatter::LOOT_MS)
            f.lootItem = l->second.item, f.lootWho = l->second.who;
    }
    return f;
}

// Every 5 s: the parties of real players with their own alts in them (AltChatter), and their raids (AltChatterRaid:
// their alts; RaidChatter: the raid's random bots). Each draws its next line in Min..Max minutes (a raid: its own,
// RaidChatterMin/MaxMinutes).
void AltChatterTick(Conf const& c, uint64 nowMs)
{
    bool const alts = c.altChatter && c.altRp && sPlayerbotAIConfig.coaMindIncludeAlts;
    bool const raidOn = (alts && c.altChatterRaid) || c.raidChatter;
    if ((!alts && !raidOn) || c.model.empty())
    {
        chatterGroups.clear();
        return;
    }
    static uint32 drawnMin = 0, drawnMax = 0, drawnRaidMin = 0, drawnRaidMax = 0;
    if (c.altChatterMin != drawnMin || c.altChatterMax != drawnMax || c.raidChatterMin != drawnRaidMin ||
        c.raidChatterMax != drawnRaidMax)
    {
        drawnMin = c.altChatterMin, drawnMax = c.altChatterMax;
        drawnRaidMin = c.raidChatterMin, drawnRaidMax = c.raidChatterMax;
        chatterGroups.clear();  // ".reload config" with new minutes: the waits drawn with the old ones go
    }
    if (nowMs < chatterScanMs)
        return;
    chatterScanMs = nowMs + CHATTER_SCAN_MS;
    std::unordered_set<uint32> seen;
    for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
    {
        if (!player || !player->IsInWorld() || !IsRealPlayer(player))
            continue;
        Group* const group = player->GetGroup();
        bool const raid = group && group->isRaidGroup();
        if (!group || !CoaMindAltChatter::GroupAllowed(raid, group->isBGGroup() || group->isBFGroup() ||
                                                                 player->InBattleground() || player->InArena(),
                                                       raidOn))
            continue;
        if (!raid && !alts)
            continue;
        // A fight (3.4.2-f): the player, or a third of the group, fighting; a speaker fighting does not speak (one
        // member fighting far away no longer silences a whole raid). The same rule in a party and a raid.
        bool const playerFighting =
            CoaMindAltChatter::PlayerFights(player->IsInCombat(), uint32(player->getAttackers().size()));
        std::string fighter = playerFighting ? player->GetName() : std::string();
        uint32 fighters = playerFighting ? 1 : 0, members = 1;
        std::vector<Player*> speakers;  // the free ones: out of a fight
        bool anySpeaker = false;
        for (GroupReference* r = group->GetFirstMember(); r; r = r->next())
        {
            Player* const m = r->GetSource();
            if (!m || m == player || !m->IsInWorld())
                continue;
            ++members;
            if (m->IsInCombat())
            {
                ++fighters;
                if (fighter.empty())
                    fighter = m->GetName();
            }
            PlayerbotAI* const ai = GET_PLAYERBOT_AI(m);
            if (!ai || !m->IsAlive() || m->GetMapId() != player->GetMapId())
                continue;
            bool const random = sRandomPlayerbotMgr.IsRandomBot(m);
            bool const may = (!random && ai->GetMaster() == player && (raid ? alts && c.altChatterRaid : alts)) ||
                             (random && raid && c.raidChatter);
            if (!may)
                continue;
            anySpeaker = true;
            if (!m->IsInCombat())
                speakers.push_back(m);
        }
        if (!anySpeaker)
            continue;
        bool const combat = CoaMindAltChatter::GroupFighting(playerFighting, fighters, members) || speakers.empty();
        uint32 const gid = group->GetGUID().GetCounter();
        if (!seen.insert(gid).second)
            continue;  // two players with alts in one party: the first one met
        ChatterGroup& cg = chatterGroups[gid];
        auto draw = [&]() {
            uint32 const roll = urand(0, 0x7FFFFFFF);
            return nowMs + (raid ? CoaMindAltChatter::RaidDelayMs(c.raidChatterMin, c.raidChatterMax, roll)
                                 : CoaMindAltChatter::DelayMs(c.altChatterMin, c.altChatterMax, roll));
        };
        if (!cg.nextMs)
        {
            cg.nextMs = draw();
            continue;
        }
        // The last line asked was refused by a filter: tried again RETRY_MS on, twice at most (3.4.2-e).
        if (cg.asked)
        {
            bool refused = false;
            {
                std::lock_guard<std::mutex> guard(stateLock);
                refused = chatterRefused.erase(cg.asked) != 0;
            }
            if (refused)
            {
                cg.asked = 0;
                if (CoaMindAltChatter::RetryAfterRefusal(cg.retries))
                {
                    ++cg.retries;
                    cg.retry = true;
                    cg.nextMs = std::min(cg.nextMs, nowMs + CoaMindAltChatter::RETRY_MS);
                    LOG_INFO("playerbots.coa", "CoaMind: chatter in {}'s group refused, tried again in {} s ({}/{})",
                             player->GetName(), CoaMindAltChatter::RETRY_MS / 1000, cg.retries,
                             CoaMindAltChatter::RETRIES_MAX);
                }
            }
        }
        if (nowMs < cg.nextMs)
            continue;
        uint64 since = ~uint64(0);
        {
            std::lock_guard<std::mutex> guard(stateLock);
            auto sp = spokeMs.find(player->GetGUID().GetCounter());
            if (sp != spokeMs.end())
                since = nowMs - std::min(nowMs, sp->second);
        }
        if (!CoaMindAltChatter::MaySpeak(false, combat, since, MindReady(), uint32(queue->Waiting()),
                                         raid ? CoaMindAltChatter::RAID_QUIET_MS : CoaMindAltChatter::QUIET_MS))
        {
            cg.nextMs = nowMs + CoaMindAltChatter::RETRY_MS;
            {
                std::lock_guard<std::mutex> guard(stateLock);
                ++chatterSkipped;
            }
            // In the log once per reason (3.4.2-e): not again every 30 s while the reason holds.
            std::string const why = CoaMindAltChatter::SkipWhy(combat, fighter, since, MindReady(),
                                                               uint32(queue->Waiting()),
                                                               raid ? CoaMindAltChatter::RAID_QUIET_MS
                                                                    : CoaMindAltChatter::QUIET_MS);
            if (why != cg.skipped)
                LOG_INFO("playerbots.coa", "CoaMind: chatter in {}'s {} skipped: {}", player->GetName(),
                         raid ? "raid" : "group", why);
            cg.skipped = why;
            continue;
        }
        cg.skipped.clear();
        // A turn drawn in full (not a try after a refusal): the tries count again from 0.
        if (!cg.retry)
            cg.retries = 0;
        cg.retry = false;
        cg.nextMs = draw();
        CoaMindRaidChatter::Facts facts;
        CoaMindRaidChatter::Topic topic = CoaMindRaidChatter::NONE;
        if (raid)
        {
            facts = RaidFacts(group, player, nowMs);
            topic = CoaMindRaidChatter::Pick(CoaMindRaidChatter::Topics(facts), CoaMindRaidChatter::Topic(cg.lastTopic),
                                             urand(0, 0x7FFFFFFF));
            cg.lastTopic = uint8(topic);
        }
        std::vector<uint32> ids;
        std::vector<std::string> names;
        for (Player* a : speakers)
            ids.push_back(a->GetGUID().GetCounter()), names.push_back(a->GetName());
        uint32 const pick = CoaMindRaidChatter::PickSpeaker(ids, names, CoaMindRaidChatter::Named(topic, facts),
                                                            cg.lastAlt, urand(0, 0x7FFFFFFF));
        for (Player* a : speakers)
            if (a->GetGUID().GetCounter() == pick)
            {
                cg.lastAlt = pick;
                cg.asked = pick;
                {
                    std::lock_guard<std::mutex> guard(stateLock);
                    ++chatterAsked;
                }
                ChatterSay(c, a, player, std::to_string(int(topic)), topic, facts);
                break;
            }
    }
    for (auto it = chatterGroups.begin(); it != chatterGroups.end();)
        if (!seen.count(it->first))
            it = chatterGroups.erase(it);
        else
            ++it;
}

void Update()
{
    Conf c;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        c = conf;
    }
    for (auto it = retired.begin(); it != retired.end();)
        if ((*it)->Idle())
            (*it)->Stop(), it = retired.erase(it);  // the workers have ended: joined at once
        else
            ++it;
    if (!c.enable && !MomentsOn())
        return;
    if (!memoryLoaded)
    {
        memoryLoaded = true;
        LoadMemories();
    }
    if (!c.enable)
    {
        // The moments kept with the model off expire too.
        uint64 const now = NowMs();
        uint64 purge = now + 1;
        {
            std::lock_guard<std::mutex> guard(stateLock);
            if (now >= nextPurgeMs)
                purge = nextPurgeMs, nextPurgeMs = now + 3600000;
        }
        if (purge && now >= purge)
            Purge(c);
        return;
    }
    LegendsTick(c, NowMs());
    AltRpTick(c, NowMs());
    LangTick(c, NowMs());
    AltChatterTick(c, NowMs());
    for (Done& d : queue->Drain())
    {
        Ask ask;
        {
            std::lock_guard<std::mutex> guard(stateLock);
            auto it = asks.find(d.job.token);
            if (it == asks.end())
                continue;
            ask = it->second;
            asks.erase(it);
        }
        if (ask.kind == Kind::Chat || ask.kind == Kind::Greet || ask.kind == Kind::Chatter)
            OnChat(ask, d, c);
        else if (ask.kind == Kind::Condense)
            OnCondense(ask, d, c);
        else if (ask.kind == Kind::Tags)
            OnTags(d, c);
        else if (ask.kind == Kind::Load)
        {
            std::lock_guard<std::mutex> guard(stateLock);
            if (d.job.token == loadToken)
            {
                loadToken = 0;
                if (d.status != 200)
                    lastUseMs = 0;  // not loaded: the next line sends a new load
            }
        }
    }
    uint64 const nowMs = NowMs();
    uint64 ping = 0, status = 0, end = 0, purge = 0;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        ping = nextPingMs, status = nextStatusMs, end = nextEndMs, purge = nextPurgeMs;
        if (nowMs >= ping)
            nextPingMs = nowMs + (reachable ? 60000 : 15000);
        if (nowMs >= status)
            nextStatusMs = nowMs + 10000;
        if (nowMs >= end)
            nextEndMs = nowMs + 30000;
        if (nowMs >= purge)
            nextPurgeMs = nowMs + 3600000;
    }
    if (nowMs >= ping)
        Push(Kind::Tags, TAGS_PAIR, nullptr, nullptr, "", "/api/tags", "");
    if (nowMs >= end)
        EndTalks(nowMs, c);
    if (nowMs >= purge && purge)
        Purge(c);
    if (nowMs >= status && MindWatched())
        Post(Dir() / "mind.json", StatusJson());
}

// ---------------------------------------------------------------- commands

uint32 GuidOfName(std::string name)
{
    if (!normalizePlayerName(name))
        return 0;
    ObjectGuid const guid = sCharacterCache->GetCharacterGuidByName(name);
    return guid.IsEmpty() ? 0 : guid.GetCounter();
}

bool HandleStatus(ChatHandler* handler)
{
    std::string const json = StatusJson();
    Conf c;
    bool up = false;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        c = conf;
        up = reachable;
    }
    handler->PSendSysMessage("[CoaMind] {} | {} | model {} | {}", c.enable ? "on" : "off", c.url,
                             c.model.empty() ? "(none)" : c.model, up ? "reachable" : "not reachable");
    handler->PSendSysMessage("[CoaMind] {}", json.substr(0, 900));
    return true;
}

bool HandleReload(ChatHandler* handler)
{
    if (!sConfigMgr->Reload())
    {
        handler->PSendSysMessage("[CoaMind] the config files could not be read again: nothing changed.");
        return true;
    }
    Apply(ReadConf());
    // The legends and the alts' RP texts: read again at the next update, not in a minute (the dashboard's save).
    legendsNextMs = 0;
    legendsStamp.clear();
    altRpNextMs = 0;
    altRpStamp.clear();
    langNextMs = 0;
    langStamp.clear();
    handler->PSendSysMessage("[CoaMind] settings read again (AiPlayerbot.CoaMind.*).");
    return true;
}

bool HandleForget(ChatHandler* handler, std::string player, Optional<std::string> bot)
{
    uint32 const p = GuidOfName(player);
    uint32 const b = bot ? GuidOfName(*bot) : 0;
    if (!p || (bot && !b))
    {
        handler->PSendSysMessage("[CoaMind] no character named {}.", !p ? player : *bot);
        return true;
    }
    size_t const n = Forget(p, b);
    handler->PSendSysMessage("[CoaMind] {} memories of {} erased{}.", n, player, bot ? " (" + *bot + ")" : std::string());
    return true;
}

bool HandleMindForget(ChatHandler* handler)
{
    Player* player = handler->GetSession() ? handler->GetSession()->GetPlayer() : nullptr;
    if (!player)
        return false;
    size_t const n = Forget(player->GetGUID().GetCounter(), 0);
    LOG_INFO("playerbots.coa", "CoaMind: {} erased what the bots knew of them ({} memories)", player->GetName(), n);
    handler->PSendSysMessage(French(player) ? "Les bots ont oubli\xc3\xa9 vos conversations ({})."
                                            : "The bots forgot your conversations ({}).",
                             n);
    return true;
}

class CoaMindCommandScript : public CommandScript
{
public:
    CoaMindCommandScript() : CommandScript("CoaMindCommandScript") {}

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable coamindTable = {
            {"status", HandleStatus, SEC_GAMEMASTER, Console::Yes},
            {"reload", HandleReload, SEC_ADMINISTRATOR, Console::Yes},
            {"forget", HandleForget, SEC_GAMEMASTER, Console::Yes},
        };
        static ChatCommandTable mindTable = {
            {"forget", HandleMindForget, SEC_PLAYER, Console::No},
        };
        static ChatCommandTable commandTable = {
            {"coamind", coamindTable},
            {"mind", mindTable},
        };
        return commandTable;
    }
};

class CoaMindWorldScript : public WorldScript
{
public:
    CoaMindWorldScript()
        : WorldScript("CoaMindWorldScript",
                      {WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_UPDATE, WORLDHOOK_ON_SHUTDOWN})
    {
    }

    void OnAfterConfigLoad(bool /*reload*/) override { Apply(ReadConf()); }

    void OnStartup() override
    {
        CoaLive::RegisterMindHandler(CoaLive::MindHandler(&OnMindLine));
        CoaLive::RegisterMindEventSink(&OnMindEvent);
        CoaLive::RegisterMindLocaleSource([](uint32 bot, uint32 player)
        {
            std::lock_guard<std::mutex> guard(stateLock);
            return LocaleOfLanguage(OrderedLocked(PairOf(bot, player), player));
        });
        CoaLive::RegisterMindGreeter(&OnMindGreet);
        CoaLive::RegisterMindMomentSource([](uint32 bot, uint32 player, std::string& key, std::string& detail)
        {
            std::lock_guard<std::mutex> guard(stateLock);
            auto const it = memories.find(PairOf(bot, player));
            return it != memories.end() && !Expired(it->second, Now(), conf.memoryDays) &&
                   MomentToRecall(it->second, urand(0, 9999), key, detail);
        });
        CoaLive::RegisterMindReady(&MindReady);
    }

    void OnUpdate(uint32 /*diff*/) override { Update(); }

    // The calls in flight are cancelled: every worker ends within ~100 ms (a first name lookup aside).
    void OnShutdown() override
    {
        queue->Stop();
        for (std::unique_ptr<Queue>& q : retired)
            q->Stop();
        retired.clear();
        if (poster.joinable())
            poster.join();
    }
};
// A real player's own say and group lines: AltChatter keeps quiet for a minute after them.
class CoaMindPlayerScript : public PlayerScript
{
public:
    CoaMindPlayerScript()
        : PlayerScript("CoaMindPlayerScript", {PLAYERHOOK_CAN_PLAYER_USE_CHAT, PLAYERHOOK_CAN_PLAYER_USE_GROUP_CHAT,
                                               PLAYERHOOK_CAN_PLAYER_USE_GUILD_CHAT, PLAYERHOOK_CAN_PLAYER_USE_PRIVATE_CHAT,
                                               PLAYERHOOK_ON_LOOT_ITEM})
    {
    }
    // A rare item or better looted in a raid: the raid's lines may speak of it (CoaMindRaidChatter, LOOT).
    void OnPlayerLootItem(Player* player, Item* item, uint32 /*count*/, ObjectGuid /*lootguid*/) override
    {
        if (!player || !item || !item->GetTemplate() || item->GetTemplate()->Quality < ITEM_QUALITY_RARE)
            return;
        Group* const group = player->GetGroup();
        if (!group || !group->isRaidGroup())
            return;
        std::lock_guard<std::mutex> guard(stateLock);
        if (raidLoot.size() > 1000)
            raidLoot.clear();
        raidLoot[group->GetGUID().GetCounter()] = {item->GetTemplate()->Name1, player->GetName(), NowMs()};
    }
    bool OnPlayerCanUseChat(Player* player, uint32 /*type*/, uint32 lang, std::string& msg) override
    {
        Spoke(player, lang, msg);
        return true;
    }
    bool OnPlayerCanUseChat(Player* player, uint32 /*type*/, uint32 lang, std::string& msg, Group* /*group*/) override
    {
        Spoke(player, lang, msg, true);
        return true;
    }
    // A whisper to a member of the player's group: the group's language too (3.4.2-e); else nothing here.
    bool OnPlayerCanUseChat(Player* player, uint32 /*type*/, uint32 lang, std::string& msg, Player* receiver) override
    {
        if (player && receiver && CoaLive::InPlayersGroup(receiver, player))
        {
            int const said = LanguageOrder(Lowered(msg)) >= 0 || lang == LANG_ADDON ? -1 : LineLanguage(msg);
            if (IsRealPlayer(player))
            {
                std::lock_guard<std::mutex> guard(stateLock);
                CoaMindAltChatter::NoteGroupLine(groupLangs[player->GetGUID().GetCounter()],
                                                 player->GetGroup()->GetGUID().GetRawValue(), said);
            }
        }
        return true;
    }
    bool OnPlayerCanUseChat(Player* player, uint32 /*type*/, uint32 lang, std::string& msg, Guild* /*guild*/) override
    {
        Spoke(player, lang, msg);
        return true;
    }
};

class CoaMindGroupScript : public GroupScript
{
public:
    CoaMindGroupScript() : GroupScript("CoaMindGroupScript", {GROUPHOOK_ON_ADD_MEMBER, GROUPHOOK_ON_REMOVE_MEMBER}) {}
    void OnAddMember(Group* group, ObjectGuid guid) override { AltJoined(group, guid); }
    // A player who leaves the group: its language goes (rejoined, the server's again; 3.4.2-e).
    void OnRemoveMember(Group* /*group*/, ObjectGuid guid, RemoveMethod /*method*/, ObjectGuid /*kicker*/,
                        char const* /*reason*/) override
    {
        std::lock_guard<std::mutex> guard(stateLock);
        groupLangs.erase(guid.GetCounter());
    }
};
}  // namespace

void AddSC_coa_mind()
{
    new CoaMindCommandScript();
    new CoaMindWorldScript();
    new CoaMindGroupScript();
    new CoaMindPlayerScript();
}
