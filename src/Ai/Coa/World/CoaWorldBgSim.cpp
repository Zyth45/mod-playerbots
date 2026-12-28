/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

/*
 * CoA World: simulated battlegrounds of random bots (AiPlayerbot.CoaWorld.BgSim.*), on the model of DungeonSim.
 *
 * While no real player is queued for a battleground, free bots of one level bracket, Alliance against Horde, say
 * they queue for a battleground (Warsong Gulch, Arathi Basin, Eye of the Storm, Akhen City Ruins, Alterac Valley, by their weights) and log out where they stand (unseen by real players). No instance
 * is loaded. After a believable time they log back in with a win or a loss and the honor the core's battleground
 * would have given (end of match, flag captures or resource ticks, a few shared honorable kills). Back in the world,
 * a bot with enough honor may buy one PvP piece: only what a real player can buy today, from a vendor that is
 * spawned in the world (its game event running, if it has one) and sells it for honor or arena points, itself or in a
 * list its gossip opens (npc_vendor + ItemExtendedCost), with the item's reputation and rating needs, whatever its level.
 * Nothing is hard-coded: when CoA opens such vendors, the bots use them.
 * The same shop also runs every BgSim.ShopEveryMinutes for the honor of real battlegrounds, BgSim on or off, self-found
 * realms included (a player there buys from the same vendors): up to BgSim.ShopPieces pieces per visit, each worn at
 * once, spread over the checks (BgSim.ShopBotsPerTick bots per 30 s); one line per purchase in CoaBots.log. A random
 * bot back from a real battleground (where the level 60 bots spend their time) shops too, once free, with the same
 * rules and budget. A bot looked at that bought nothing gets a line saying why (rate-limited).
 *
 * BgSim.ReplaceAutoJoin (default 0: bot battlegrounds keep the world alive): 1, the bots
 * no longer start real battlegrounds and arenas by themselves (RandomBotAutoJoinBG). Always: when a real player
 * queues, the bots look at the queues at once (RequestBgCheck) instead of up to 35 s later.
 * World thread only. Off by default (BgSim.Enable).
 */

#include "CoaWorldBgSim.h"
#include "CoaWorldItemOrigin.h"
#include "CoaQuietAchievements.h"

#include "CoaWorldBgSimRules.h"
#include "CoaWorldBots.h"
#include "CoaWorldPvpRegulars.h"
#include "CoaWorldPvpRegularsRules.h"
#include "CoaWorldState.h"
#include "CoaWorldStateRules.h"
#include "CoaWorldGuildRules.h"

#include "CoaMissionMgr.h"
#include "CoaEconomyRules.h"
#include "CoaKeptGear.h"
#include "Config.h"
#include "DBCStores.h"
#include "DatabaseEnv.h"
#include "GameEventMgr.h"
#include "Group.h"
#include "Item.h"
#include "ItemUsageValue.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "RandomPlayerbotMgr.h"
#include "ReputationMgr.h"
#include "ScriptMgr.h"
#include "StatsWeightCalculator.h"
#include "StringFormat.h"
#include "Timer.h"
#include "World.h"
#include "WorldSession.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
using namespace CoaWorld;
using namespace CoaWorldBgSimRules;

constexpr char const* PREFIX = "AiPlayerbot.CoaWorld.BgSim.";
constexpr uint32 CHECK_MS = 30 * IN_MILLISECONDS;
constexpr uint32 RETURN_WAIT_SECONDS = 15 * MINUTE;
// A spawn (`creature` c) neither in Northrend nor in Outland. Map 530 also holds, far apart (y under -5000, Outland's is over
// -200), the lands of Silvermoon and of the Exodar, open to players; the isle of Quel'Danas (x over 11500) stays out.
std::string const OLD_WORLD_SPAWN = "c.`map` <> 571 AND (c.`map` <> 530 OR (c.`position_y` < -4000 AND c.`position_x` < 11500))";
constexpr int64 SHOP_RETRY_SECONDS = 6 * HOUR;  // a bot that found nothing is looked at again after this at the latest
// ItemUsage asked of the best pieces only (heavy, cached per bot): the 3 best, then the 3 next if all 3 were refused,
// 9 at most per piece bought (with 3, cheap pieces first in gain per point could all be refused and the bot gave up).
constexpr uint32 SHOP_USAGE_CHECKS = 9;
constexpr uint32 SHOP_DIAG_PER_MINUTE = 20;     // "honor shop: ... nothing" lines at most, all bots together
constexpr int64 SHOP_AFTER_BG_SECONDS = 10 * MINUTE;  // a bot back from a real battleground shops within this

struct Settings
{
    bool enabled = false;
    bool replaceAutoJoin = false;
    uint32 matches = 2;               // at the same time
    uint32 intervalSeconds = 300;     // between two starts
    uint32 botCooldownMinutes = 60;
    std::vector<uint32> weights;      // of each of BGS, in its order
    uint32 matchesPerDay = 0;         // started in a day, 0: no limit
    uint32 minLevel = 10, maxLevel = 60;
    bool shop = true;
    bool announce = true;
    uint32 shopEveryMinutes = 20;  // honor from real battlegrounds too: a round of purchases (0: after BgSim only)
    uint32 shopPieces = 3;         // at most, per bot and per visit
    uint32 shopBotsPerTick = 4;    // bots that shop per check (30 s)
    bool repShop = true;           // the reputation vendors' epics for gold, rank and price as a player's
    uint32 repShopGoldFloor = 100; // gold a bot keeps after a purchase
    uint32 repShopMaxPercent = 50; // of its gold, at most, for one piece
    uint32 repShopBotDays = 7;     // one gold piece per bot in this many days
    uint32 repShopPerDay = 20;     // gold pieces a day, all bots together
    uint32 arenaPiecesPerWeek = 1; // for arena points, per bot (twice for a PvP regular); 0: none
};
Settings settings;

enum BgHonor : uint8
{
    BG_HONOR_FLAGS,  // Warsong: 2 "kills" a capture
    BG_HONOR_TICKS,  // Arathi, Eye of the Storm: one every 260 resources
    BG_HONOR_TOWERS, // Alterac: 3 a tower and the captain, 4 the general
    BG_HONOR_NONE    // Akhen: the end and the kills only
};
struct BgDef
{
    char const* name;
    uint32 mapId;
    uint32 teamSize;
    uint32 minMinutes, maxMinutes;
    BgHonor honor;
    char const* weightKey;
    uint32 weight;  // by default
};
std::vector<BgDef> const BGS = {
    { "Warsong Gulch", 489, 10, 12, 25, BG_HONOR_FLAGS, "WarsongWeight", 1 },
    { "Arathi Basin", 529, 15, 10, 20, BG_HONOR_TICKS, "ArathiWeight", 1 },
    { "Eye of the Storm", 566, 15, 10, 20, BG_HONOR_TICKS, "EyeOfTheStormWeight", 1 },
    { "Akhen City Ruins", 1911, 5, 8, 15, BG_HONOR_NONE, "AkhenWeight", 1 },
    { "Alterac Valley", 30, 40, 20, 40, BG_HONOR_TOWERS, "AlteracWeight", 0 },
};

struct Match
{
    BgDef const* bg = nullptr;
    uint32 minLevel = 0, maxLevel = 0;
    std::vector<ObjectGuid> members;
    std::unordered_map<ObjectGuid, uint32> honor;  // still to give
    std::unordered_set<uint32> guildsTold;  // the guilds that heard its result
    TeamId winner = TEAM_ALLIANCE;
    time_t until = 0;
    bool returning = false;
    time_t startedAt = 0, playUntil = 0;
    uint32 sides[2] = { 0, 0 };  // Alliance, Horde
    uint32 honorTotal = 0;
};

// A piece a real player can buy for honor or arena points: in the list of a spawned vendor, or one its gossip opens.
struct Offer
{
    uint32 item;
    uint32 honor;          // with arenaPoints, 0: a gold offer (the reputation shop)
    uint32 vendorFaction;  // the vendor's faction template
    uint32 vendor = 0;     // the vendor's entry (gold offers: noted as the purchase's detail)
    uint32 arenaPoints = 0;
    uint32 rating = 0;     // the personal arena rating asked, in a team of ratingSlot or larger
    uint32 ratingSlot = 0;
    int32 event = 0;       // the vendor is there while this game event runs only (SpawnedNow)
    int32 listEvent = 0;   // and its list open while this one does

    bool Gold() const { return !honor && !arenaPoints; }
};

// The battleground's name as the bots say it.
std::string BgName(BgDef const& bg, bool fr)
{
    if (!fr)
        return bg.name;
    switch (bg.mapId)
    {
        case 489: return "Goulet des Chanteguerres";
        case 529: return "bassin Arathi";
        case 566: return "\u0152il du cyclone";
        case 30: return "vall\u00e9e d'Alterac";
        default: return "ruines d'Akhen";
    }
}

bool IsHumanPlayer(Player* player)
{
    return player && player->IsInWorld() && !GET_PLAYERBOT_AI(player) && player->GetSession() &&
           !player->GetSession()->IsBot() && !CoaWorld::IsTestDriver(player);
}

class BgSimManager
{
public:
    static BgSimManager& Instance()
    {
        static BgSimManager instance;
        return instance;
    }

    void Update(uint32 diff)
    {
        _timer += diff;
        if (_timer < CHECK_MS)
            return;
        _timer = 0;
        time_t const now = time(nullptr);

        for (auto itr = _matches.begin(); itr != _matches.end();)
            itr = UpdateMatch(*itr, now) ? std::next(itr) : _matches.erase(itr);

        if (settings.shop)
            ShopRound(now);  // the rounds (ShopEveryMinutes, 0 = none) and the return from real battlegrounds

        if (!settings.enabled || _matches.size() >= settings.matches || now < _nextStart || HumansQueued())
            return;
        if (settings.matchesPerDay && StartedToday(now) >= settings.matchesPerDay)
            return;
        if (TryStart(now))
        {
            ++_startedToday;
            _nextStart = now + settings.intervalSeconds;
        }
    }

    void StopAll()
    {
        for (Match& match : _matches)
            for (ObjectGuid const& guid : match.members)
                ReleaseHold(guid.GetCounter());
        _matches.clear();
    }

    std::string Status() const
    {
        std::string out = Acore::StringFormat("{} simulated battleground(s){}.", _matches.size(),
                                              settings.enabled ? "" : " (switched off)");
        for (Match const& m : _matches)
            out += Acore::StringFormat(" [{} {}-{}, {} bots, {}]", m.bg->name, m.minLevel, m.maxLevel, m.members.size(),
                                       m.returning ? "back" : "playing");
        return out;
    }

private:
    // A real player in a battleground queue: real battles go on, the bots fill them.
    static bool HumansQueued()
    {
        for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
            if (IsHumanPlayer(player) && player->InBattlegroundQueue())
                return true;
        return false;
    }

    // The simulated battlegrounds started since midnight; those before a restart are read once in coa_world_run (written
    // at their end: one cut by the restart does not count).
    uint32 StartedToday(time_t now)
    {
        time_t const midnight = Acore::Time::GetLocalHourTimestamp(now, 0, false);
        if (_startedDay != midnight)
        {
            bool const first = !_startedDay;
            _startedDay = midnight;
            _startedToday = 0;
            if (first && CharacterDatabase.Query("SELECT 1 FROM information_schema.tables WHERE table_schema = DATABASE() AND "
                                                 "table_name = 'coa_world_run'"))
                if (QueryResult result = CharacterDatabase.Query("SELECT COUNT(*) FROM `coa_world_run` WHERE `kind` = {} AND `at` >= {}",
                                                                 uint32(CoaWorldState::RUN_BATTLEGROUND), uint32(midnight)))
                    _startedToday = uint32(result->Fetch()[0].Get<uint64>()) + uint32(_matches.size());
        }
        return _startedToday;
    }

    bool Free(Player* bot, time_t now) const
    {
        if (!bot || !IsFreeBot(bot) || IsHeld(bot->GetGUID().GetCounter()) || bot->IsInCombat() || !bot->IsAlive() ||
            bot->InBattleground() || bot->InBattlegroundQueue() || bot->GetGroup() || bot->GetLevel() < settings.minLevel ||
            bot->GetLevel() > settings.maxLevel)
            return false;
        auto itr = _cooldown.find(bot->GetGUID().GetCounter());
        if (itr != _cooldown.end() && itr->second > now)
            return false;
        PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
        return botAI && !botAI->HasPlayerNearby(150.0f);  // logs out unseen
    }

    bool TryStart(time_t now)
    {
        std::vector<Player*> free;
        for (auto const& [guid, bot] : RandomBots())
            if (Free(bot, now))
                free.push_back(bot);
        if (free.size() < 4)
            return false;
        std::shuffle(free.begin(), free.end(), std::mt19937(urand(0, 0x7FFFFFFF)));

        // One drawn by the weights; with too few bots for it, another of those left.
        std::vector<uint32> weights = settings.weights;
        for (int pick = PickWeighted(weights, urand(0, 0x7FFFFFFF)); pick >= 0; pick = PickWeighted(weights, urand(0, 0x7FFFFFFF)))
        {
            if (TryBattleground(BGS[pick], free, now))
                return true;
            weights[pick] = 0;
        }
        return false;
    }

    bool TryBattleground(BgDef const& bg, std::vector<Player*> const& free, time_t now)
    {
        // The bracket of a random free bot, as the battleground's own (PvPDifficulty.dbc); each bracket looked at once.
        std::unordered_set<PvPDifficultyEntry const*> seen;
        std::vector<Player*> ordered = free;  // the PvP regulars take their places first
        std::stable_partition(ordered.begin(), ordered.end(),
                              [](Player* bot) { return CoaWorldIsPvpRegular(bot->GetGUID().GetCounter()); });
        for (Player* seed : free)
        {
            PvPDifficultyEntry const* bracket = GetBattlegroundBracketByLevel(bg.mapId, seed->GetLevel());
            if (!bracket || !seen.insert(bracket).second)
                continue;
            std::vector<Player*> sides[2];
            for (Player* bot : ordered)
            {
                uint32 const level = bot->GetLevel();
                if (level < bracket->minLevel || level > bracket->maxLevel)
                    continue;
                std::vector<Player*>& side = sides[bot->GetTeamId() == TEAM_ALLIANCE ? 0 : 1];
                if (side.size() < bg.teamSize)
                    side.push_back(bot);
            }
            if (!EnoughPerSide(sides[0].size(), bg.teamSize) || !EnoughPerSide(sides[1].size(), bg.teamSize))
                continue;
            Start(bg, *bracket, sides, now);
            return true;
        }
        return false;
    }

    void Start(BgDef const& bg, PvPDifficultyEntry const& bracket, std::vector<Player*> (&sides)[2], time_t now)
    {
        Match match;
        match.bg = &bg;
        match.minLevel = bracket.minLevel;
        match.maxLevel = bracket.maxLevel;
        uint32 const minutes = MatchMinutes(bg.minMinutes, bg.maxMinutes, urand(0, 100));
        match.until = now + minutes * MINUTE;
        match.startedAt = now;
        match.playUntil = match.until;
        match.sides[0] = uint32(sides[0].size());
        match.sides[1] = uint32(sides[1].size());

        float levels[2] = { 0.0f, 0.0f };
        for (int s = 0; s < 2; ++s)
        {
            for (Player* bot : sides[s])
                levels[s] += bot->GetLevel();
            levels[s] /= float(sides[s].size());
        }
        match.winner = urand(1, 100) <= AllianceWinPct(levels[0], levels[1]) ? TEAM_ALLIANCE : TEAM_HORDE;
        Roll(match, sides);

        if (settings.announce)
            for (int s = 0; s < 2; ++s)
                Announce(sides[s].front(), bg);

        for (int s = 0; s < 2; ++s)
            for (Player* bot : sides[s])
            {
                match.members.push_back(bot->GetGUID());
                if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot))
                    botAI->rpgInfo.ChangeToIdle();
                HoldBot(bot->GetGUID().GetCounter(), match.until);
                sRandomPlayerbotMgr.LogoutPlayerBot(bot->GetGUID());
            }
        LOG_INFO("playerbots.coa", "CoA World: simulated {} ({}-{}), {} v {} bots, {} minutes", bg.name, bracket.minLevel,
                 bracket.maxLevel, sides[0].size(), sides[1].size(), minutes);
        _matches.push_back(std::move(match));
    }

    // The honor of each, as the core's battleground gives it.
    void Roll(Match& match, std::vector<Player*> (&sides)[2])
    {
        uint32 const maxLevel = match.maxLevel;
        uint32 objectives[2] = { 0, 0 };
        for (int s = 0; s < 2; ++s)
        {
            bool const won = (s == 0) == (match.winner == TEAM_ALLIANCE);
            switch (match.bg->honor)
            {
                case BG_HONOR_FLAGS: objectives[s] = 2 * (won ? 3 : urand(0, 2)); break;
                case BG_HONOR_TICKS: objectives[s] = ArathiTicks(won ? 1600 : urand(400, 1500)); break;
                case BG_HONOR_TOWERS: objectives[s] = won ? 4 + 3 * urand(2, 5) : 3 * urand(0, 3); break;
                case BG_HONOR_NONE: objectives[s] = 0; break;
            }
        }
        uint32 const today = uint32(time(nullptr) / DAY);
        for (int s = 0; s < 2; ++s)
        {
            bool const won = (s == 0) == (match.winner == TEAM_ALLIANCE);
            for (Player* bot : sides[s])
            {
                // The first win of the day gives the "first" reward, as the core's random winner flag.
                uint32& lastWin = _lastWinDay[bot->GetGUID().GetCounter()];
                bool const first = lastWin != today;
                uint32 endKills;
                if (won)
                {
                    endKills = sWorld->getIntConfig(first ? CONFIG_BG_REWARD_WINNER_HONOR_FIRST : CONFIG_BG_REWARD_WINNER_HONOR_LAST);
                    lastWin = today;
                }
                else
                    endKills = sWorld->getIntConfig(first ? CONFIG_BG_REWARD_LOSER_HONOR_FIRST : CONFIG_BG_REWARD_LOSER_HONOR_LAST);
                match.honor[bot->GetGUID()] = MatchHonor(maxLevel, endKills, objectives[s], urand(1, 10), urand(2, 5));
                match.honorTotal += match.honor[bot->GetGUID()];
            }
        }
    }

    // The bank's lines (bgsim_queue, bgsim_won, bgsim_lost); the fixed ones only on a bank that has none.
    void Announce(Player* bot, BgDef const& bg)
    {
        PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
        if (!botAI || BotLine(bot, "bgsim_queue", BgSlots(bg.mapId)) || BankHas("bgsim_queue"))
            return;
        static char const* const lines[] = { "queueing {}, anyone?", "{} time, who's in", "off to {}, wish us luck",
                                             "{} queue popped, brb" };
        static char const* const linesFr[] = { "je lance une file {}, quelqu'un ?", "c'est l'heure du {}, qui vient ?",
                                               "direction {}, souhaitez-nous bonne chance", "file {} lanc\u00e9e, brb" };
        static char const* const linesDe[] = { "geh in die {} queue, wer noch?", "{} zeit, wer ist dabei",
                                               "ab nach {}, dr\u00fcckt uns die daumen", "{} queue ist aufgegangen, brb" };
        bool const fr = BotsFrench();
        std::string const text = Acore::StringFormat(fr ? linesFr[urand(0, 3)] : BotsGerman() ? linesDe[urand(0, 3)] : lines[urand(0, 3)],
                                                     BgName(bg, fr));
        if (!BotChatOn())
            return;
        if (bot->GetGuildId())
            botAI->SayToGuild(text);
        else
            botAI->Say(text);
    }

    // false: the match is over.
    bool UpdateMatch(Match& match, time_t now)
    {
        if (!match.returning)
        {
            if (now < match.until)
                return true;
            for (ObjectGuid const& guid : match.members)
                ReleaseHold(guid.GetCounter());  // RandomPlayerbotMgr logs them back in
            match.returning = true;
            Record(match, now);
            match.until = now + RETURN_WAIT_SECONDS;
            return true;
        }

        for (ObjectGuid const& guid : match.members)
        {
            auto itr = match.honor.find(guid);
            if (itr == match.honor.end())
                continue;
            Player* bot = ObjectAccessor::FindPlayer(guid);
            if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported())
                continue;
            {
                CoaQuietAchievements::Scope quiet(bot);  // 3.2: a simulated credit is never announced
                bot->ModifyHonorPoints(int32(itr->second));
            }
            match.honor.erase(itr);
            _cooldown[guid.GetCounter()] = now + settings.botCooldownMinutes * MINUTE;
            if (settings.shop)
                ShopPieces(bot, true);
            Back(bot, match);
        }
        return !match.honor.empty() && now < match.until;
    }

    void Back(Player* bot, Match& match)
    {
        // A word from a few of them only, one a match in each guild (3.7: these were 39% of the guild chat).
        if (urand(0, 9) || (bot->GetGuildId() && match.guildsTold.count(bot->GetGuildId())))
            return;
        PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
        bool const won = bot->GetTeamId() == match.winner;
        char const* const situation = won ? "bgsim_won" : "bgsim_lost";
        if (!botAI)
            return;
        if (BotLine(bot, situation, BgSlots(match.bg->mapId)))
        {
            match.guildsTold.insert(bot->GetGuildId());
            return;
        }
        if (BankHas(situation))
            return;
        match.guildsTold.insert(bot->GetGuildId());
        static char const* const wonLines[] = { "gg, {} won", "easy {} win", "{} done, we won" };
        static char const* const lostLines[] = { "lost {} again", "gg, rough {}", "{} lost, next one" };
        static char const* const wonFr[] = { "gg, {} gagn\u00e9", "{} gagn\u00e9 facile", "{} fini, on a gagn\u00e9" };
        static char const* const lostFr[] = { "encore perdu {}", "gg, {} difficile", "{} perdu, au suivant" };
        static char const* const wonDe[] = { "gg, {} gewonnen", "easy {} win", "{} durch, gewonnen" };
        static char const* const lostDe[] = { "{} schon wieder verloren", "gg, {} war hart", "{} verloren, n\u00e4chste runde" };
        bool const fr = BotsFrench();
        bool const de = BotsGerman();
        char const* const* pool = won ? (fr ? wonFr : de ? wonDe : wonLines) : (fr ? lostFr : de ? lostDe : lostLines);
        std::string const text = Acore::StringFormat(pool[urand(0, 2)], BgName(*match.bg, fr));
        if (bot->GetGuildId() && BotChatOn())
            botAI->SayToGuild(text);
    }

    // The offers of the vendors in the world, read once.
    std::vector<Offer> const& Offers()
    {
        if (_offersRead)
            return _offers;
        _offersRead = true;
        // The spawn's entry column: `id` since the core's update 2026_06_16_00 (ours and the official one), `id1`
        // before. The query named `id1` only, and the error 1054 stopped the server at the first shop (3.1.7).
        char const* const entryColumn =
            WorldDatabase.Query("SELECT 1 FROM information_schema.columns WHERE table_schema = DATABASE() AND "
                                "table_name = 'creature' AND column_name = 'id'")
                ? "id"
                : "id1";
        // The menus: some vendors sell through their gossip only, in lists of another entry (OptionType 3 opens the
        // list ActionMenuID, 1 the menu ActionMenuID), as Quartermaster Hadwin and Warbringer Krogash do.
        // A menu, an option or a sale under a condition of the core (`conditions` 14, 15, 23) is left out: a player may be
        // refused it. But an option open during a game event (the phases of the PvP vendors) is kept with its event.
        std::map<std::pair<uint32, uint32>, std::vector<OptionCondition>> optionConditions;  // menu, option
        if (QueryResult result = WorldDatabase.Query(
                "SELECT `SourceGroup`, CAST(`SourceEntry` AS SIGNED), CAST(`ConditionTypeOrReference` AS SIGNED), "
                "CAST(`ConditionValue1` AS UNSIGNED), CAST(`NegativeCondition` AS UNSIGNED) FROM `conditions` "
                "WHERE `SourceTypeOrReferenceId` = 15"))
            do
            {
                Field* f = result->Fetch();
                optionConditions[{ f[0].Get<uint32>(), uint32(f[1].Get<int64>()) }].push_back(
                    { uint32(f[2].Get<int64>()), uint32(f[3].Get<uint64>()), f[4].Get<uint64>() != 0 });
            } while (result->NextRow());
        std::unordered_map<uint32, std::vector<GossipOpens>> menus;
        if (QueryResult result = WorldDatabase.Query(
                "SELECT m.`MenuID`, m.`OptionType`, m.`ActionMenuID`, CAST(m.`OptionID` AS UNSIGNED) "
                "FROM `gossip_menu_option` m WHERE m.`ActionMenuID` > 0 AND m.`OptionType` IN (1, 3) AND NOT EXISTS "
                "(SELECT 1 FROM `conditions` k WHERE k.`SourceGroup` = m.`MenuID` AND k.`SourceTypeOrReferenceId` = 14)"))
            do
            {
                Field* f = result->Fetch();
                auto const conditions = optionConditions.find({ f[0].Get<uint32>(), uint32(f[3].Get<uint64>()) });
                std::optional<int32> const event =
                    conditions == optionConditions.end() ? std::optional<int32>(0) : OptionEvent(conditions->second);
                if (event)
                    menus[f[0].Get<uint32>()].push_back({ f[1].Get<uint32>(), f[2].Get<uint32>(), *event });
            } while (result->NextRow());
        std::set<std::pair<uint32, uint32>> conditioned;  // list, item
        if (QueryResult result = WorldDatabase.Query(
                "SELECT DISTINCT `SourceGroup`, CAST(`SourceEntry` AS UNSIGNED) FROM `conditions` "
                "WHERE `SourceTypeOrReferenceId` = 23 AND `SourceEntry` > 0"))
            do
            {
                Field* f = result->Fetch();
                conditioned.emplace(f[0].Get<uint32>(), uint32(f[1].Get<uint64>()));
            } while (result->NextRow());
        std::set<std::tuple<uint32, uint32, uint32, int32, int32>> known;  // item, cost, faction, events
        if (QueryResult result = WorldDatabase.Query(
                "SELECT DISTINCT t.`entry`, t.`faction`, t.`gossip_menu_id`, CAST(IFNULL(g.`eventEntry`, 0) AS SIGNED) "
                "FROM `creature` c JOIN `creature_template` t ON t.`entry` = c.`{}` "
                "LEFT JOIN `game_event_creature` g ON g.`guid` = c.`guid` "
                "WHERE t.`npcflag` & 128 AND " + OLD_WORLD_SPAWN,
                entryColumn))
        {
            do
            {
                Field* f = result->Fetch();
                uint32 const vendor = f[0].Get<uint32>(), faction = f[1].Get<uint32>();
                int32 const event = int32(f[3].Get<int64>());
                for (auto const& [list, listEvent] : VendorLists(vendor, f[2].Get<uint32>(), menus))
                {
                    VendorItemData const* sold = sObjectMgr->GetNpcVendorItemList(list);
                    if (!sold)
                        continue;
                    for (VendorItem const* row : sold->m_items)
                    {
                        ItemExtendedCostEntry const* cost =
                            row->ExtendedCost ? sItemExtendedCostStore.LookupEntry(row->ExtendedCost) : nullptr;
                        // A limited stock is left to the players.
                        if (!cost || row->maxcount || conditioned.count({ list, row->item }) ||
                            conditioned.count({ vendor, row->item }))
                            continue;
                        bool items = false;
                        for (uint32 i = 0; i < MAX_ITEM_EXTENDED_COST_REQUIREMENTS; ++i)
                            items |= cost->reqitem[i] != 0;
                        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(row->item);
                        // Points and gold together: none today, and the shop would forget the gold.
                        if (!proto || !PointsOnlyCost(cost->reqhonorpoints, cost->reqarenapoints, items) ||
                            (row->IsGoldRequired(proto) && proto->BuyPrice > 0) ||
                            !known.emplace(row->item, row->ExtendedCost, faction, event, listEvent).second)
                            continue;
                        _offers.push_back({ row->item, cost->reqhonorpoints, faction, 0, cost->reqarenapoints,
                                            cost->reqpersonalarenarating, cost->reqarenaslot, event, listEvent });
                    }
                }
            } while (result->NextRow());
        }
        size_t const honorOffers = _offers.size();
        // The reputation shop: the blues and epics asking a reputation that a vendor spawned all year (not for a
        // holiday only) sells for gold only, as GoldOfferListed says.
        if (QueryResult result = WorldDatabase.Query(
                "SELECT DISTINCT v.`item`, t.`faction`, v.`entry`, v.`maxcount` FROM `npc_vendor` v "
                "JOIN `creature_template` t ON t.`entry` = v.`entry` "
                "WHERE v.`item` > 0 AND v.`ExtendedCost` = 0 AND EXISTS (SELECT 1 FROM `creature` c WHERE c.`{}` = v.`entry` "
                "AND " + OLD_WORLD_SPAWN + " "
                "AND NOT EXISTS (SELECT 1 FROM `game_event_creature` g WHERE g.`guid` = c.`guid`)) "
                "AND NOT EXISTS (SELECT 1 FROM `conditions` k WHERE k.`SourceTypeOrReferenceId` = 23 "
                "AND k.`SourceGroup` = v.`entry` AND k.`SourceEntry` = v.`item`)",
                entryColumn))
        {
            do
            {
                Field* f = result->Fetch();
                ItemTemplate const* proto = sObjectMgr->GetItemTemplate(f[0].Get<uint32>());
                if (!proto || !GoldOfferListed(0, proto->Quality, proto->BuyPrice, f[3].Get<uint32>(),
                                               proto->RequiredReputationFaction, proto->RequiredReputationRank))
                    continue;
                _offers.push_back({ proto->ItemId, 0, f[1].Get<uint32>(), f[2].Get<uint32>() });
            } while (result->NextRow());
        }
        // The last gold piece of each bot (the pace survives a restart): a "vendor" origin bought from a vendor (detail
        // > 0; honor purchases are "honor") of an item of the reputation shop. Any gold purchase is "vendor" too: the
        // item tells them apart.
        std::unordered_set<uint32> goldItems;
        for (size_t i = honorOffers; i < _offers.size(); ++i)
            goldItems.insert(_offers[i].item);
        if (!goldItems.empty() &&
            CharacterDatabase.Query("SELECT 1 FROM information_schema.tables WHERE table_schema = DATABASE() AND "
                                    "table_name = 'coa_item_origin'"))
            if (QueryResult result = CharacterDatabase.Query(
                    "SELECT `owner`, `entry`, `at` FROM `coa_item_origin` WHERE `source` = 'vendor' AND `detail` > 0"))
                do
                {
                    Field* f = result->Fetch();
                    if (!goldItems.count(f[1].Get<uint32>()))
                        continue;
                    time_t& last = _goldBoughtAt[f[0].Get<uint32>()];
                    last = std::max(last, time_t(f[2].Get<uint32>()));
                } while (result->NextRow());
        LOG_INFO("playerbots.coa", "CoA World: {} PvP pieces sold for honor or arena points, {} reputation pieces for gold by vendors in the world",
                 honorOffers, _offers.size() - honorOffers);
        return _offers;
    }

    // The honor and the arena points of the cheapest pieces sold now for that alone (0: none).
    std::pair<uint32, uint32> CheapestPoints()
    {
        std::pair<uint32, uint32> cheapest{ 0, 0 };
        for (Offer const& offer : Offers())
        {
            if (!OnSale(offer))
                continue;
            if (offer.honor && !offer.arenaPoints && (!cheapest.first || offer.honor < cheapest.first))
                cheapest.first = offer.honor;
            if (offer.arenaPoints && !offer.honor && (!cheapest.second || offer.arenaPoints < cheapest.second))
                cheapest.second = offer.arenaPoints;
        }
        return cheapest;
    }

    // Its vendor stands in the world and its list is open now (Ascension.PvPVendors.ReleaseStage starts and stops the events
    // of some).
    static bool OnSale(Offer const& offer)
    {
        auto const active = [](uint32 event) { return sGameEventMgr->IsActiveEvent(uint16(event)); };
        return SpawnedNow(offer.event, active) && SpawnedNow(offer.listEvent, active);
    }

    // When the shop for arena points opened on this realm and each bot's last piece (ArenaShopTable), read once; then, each
    // hour, that it is open. Not read: no such purchase.
    void LoadArenaShop(time_t now)
    {
        if (!settings.arenaPiecesPerWeek)
            return;
        if (!_arenaShopRead)
        {
            _arenaShopRead = true;
            if (!ReadArenaShop())
            {
                _arenaShop.start = 0;
                LOG_ERROR("playerbots.coa", "CoA World: coa_world_arena_shop could not be read, the bots buy nothing for arena "
                          "points until the next restart");
                return;
            }
            if (!_arenaShop.start)
                StartArenaShop(now);
            CharacterDatabase.Execute("DELETE FROM `coa_world_arena_shop` WHERE `guid` > 0 AND `guid` < {} AND `at` < {}",
                                      ARENA_SHOP_OPEN, uint32(now - time_t(WEEK_SECONDS)));
        }
        if (!_arenaShop.start)
            return;
        if (ArenaShopReopens(int64(now), _arenaShop.open))
            StartArenaShop(now);
        if (now >= _arenaShop.open + HOUR)
        {
            _arenaShop.open = now;
            CharacterDatabase.Execute("REPLACE INTO `coa_world_arena_shop` (`guid`, `at`) VALUES ({}, {})", ARENA_SHOP_OPEN,
                                      uint32(now));
        }
    }

    void StartArenaShop(time_t now)
    {
        _arenaShop.start = now;
        CharacterDatabase.Execute("REPLACE INTO `coa_world_arena_shop` (`guid`, `at`) VALUES (0, {})", uint32(now));
    }

    bool ReadArenaShop()
    {
        // As data/sql/characters/updates/2026_12_24_01_coa_world_arena_shop.sql: the packages do not carry it.
        CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS `coa_world_arena_shop` (`guid` INT UNSIGNED NOT NULL, "
                                        "`at` INT UNSIGNED NOT NULL, PRIMARY KEY (`guid`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
        // Looked at before it is read: a query on an unknown table would stop the server.
        if (!CharacterDatabase.Query("SELECT 1 FROM information_schema.tables WHERE table_schema = DATABASE() AND "
                                     "table_name = 'coa_world_arena_shop'"))
            return false;
        // Counted first: an empty table and a failed query look the same.
        QueryResult count = CharacterDatabase.Query("SELECT COUNT(*) FROM `coa_world_arena_shop`");
        if (!count)
            return false;
        if (!count->Fetch()[0].Get<uint64>())
            return true;
        QueryResult result = CharacterDatabase.Query("SELECT `guid`, `at` FROM `coa_world_arena_shop`");
        if (!result)
            return false;
        do
        {
            Field* f = result->Fetch();
            _arenaShop.Row(f[0].Get<uint32>(), int64(f[1].Get<uint32>()));
        } while (result->NextRow());
        return true;
    }

    bool ArenaDue(uint32 guid, time_t now) const
    {
        return ArenaShopDue(int64(now), _arenaShop.Last(guid), _arenaShop.start,
                            CoaWorldPvpRegularsRules::Rank(guid + uint32(_arenaShop.start)), settings.arenaPiecesPerWeek, CoaWorldIsPvpRegular(guid));
    }

    // Why a bot buys nothing for arena points now, for its diagnostic line.
    char const* ArenaWait(uint32 guid, time_t now) const
    {
        if (!settings.arenaPiecesPerWeek)
            return " (off)";
        if (!_arenaShop.start)
            return " (table not read)";
        return ArenaDue(guid, now) ? "" : " (not its time)";
    }

    // A bot worth queuing: honor or arena points for the cheapest piece, or gold beyond the reputation shop's floor.
    bool MayAfford(Player* bot, std::pair<uint32, uint32> cheapest, time_t now) const
    {
        if ((cheapest.first && bot->GetHonorPoints() >= cheapest.first) ||
            (cheapest.second && bot->GetArenaPoints() >= cheapest.second && ArenaDue(bot->GetGUID().GetCounter(), now)))
            return true;
        return settings.repShop && bot->GetMoney() > uint64(settings.repShopGoldFloor) * GOLD;
    }

    // Honor earned in real battlegrounds was never spent: only BgSim's return shopped, and BgSim is off by default, so
    // level 60 bots kept tens of thousands of honor in the greens and blues of their leveling. Every ShopEveryMinutes,
    // the random bots with enough honor for the cheapest piece are queued (OrderShopQueue: those skipped as busy in the
    // last round first, then the highest level first); ShopBotsPerTick of them shop at each check (30 s), so a round
    // never walks all bots at once, and the next round starts when the queue is done. A bot that found nothing waits
    // for more honor, a new level or SHOP_RETRY_SECONDS. Random bots only, alone or in a group of bots (BusyWhy,
    // PeopleLetShop): the honor of a player's character or alt, or of a bot grouped with a player, is never spent.
    void ShopRound(time_t now)
    {
        if (settings.shopEveryMinutes && now >= _nextShopRound)
        {
            _nextShopRound = now + settings.shopEveryMinutes * MINUTE;
            std::vector<Offer> const& offers = Offers();
            if (!offers.empty() && _shopQueue.empty())
            {
                LoadArenaShop(now);
                std::pair<uint32, uint32> const cheapest = CheapestPoints();
                std::vector<ShopQueueEntry> queue;
                for (auto const& [guid, bot] : RandomBots())
                {
                    if (!bot || !MayAfford(bot, cheapest, now))
                        continue;
                    auto seen = _nothingAt.find(guid.GetCounter());
                    if (seen == _nothingAt.end() ||
                        ShopAgain(bot->GetHonorPoints() + bot->GetArenaPoints(), bot->GetLevel(), int64(now), seen->second.points,
                                  seen->second.level, int64(seen->second.at), SHOP_RETRY_SECONDS))
                        queue.push_back({ guid.GetCounter(), bot->GetLevel(), _skipped.count(guid.GetCounter()) != 0,
                                          CoaWorldIsPvpRegular(guid.GetCounter()) });
                }
                OrderShopQueue(queue);
                for (ShopQueueEntry const& entry : queue)
                    _shopQueue.push_back(ObjectGuid::Create<HighGuid::Player>(entry.id));
                _skipped.clear();
                _round = Round{ now, uint32(_shopQueue.size()) };
            }
        }
        uint32 const start = getMSTime();
        uint32 done = ShopAfterBattlegrounds(now);
        for (; done < settings.shopBotsPerTick && !_shopQueue.empty(); ++done)
        {
            ObjectGuid const guid = _shopQueue.front();
            _shopQueue.pop_front();
            Player* bot = ObjectAccessor::FindPlayer(guid);
            if (char const* why = BusyWhy(bot))
            {
                ++_round.busy;
                _skipped.insert(guid.GetCounter());  // first in the next round's queue
                if (bot)
                    DiagLine(bot, "round", why, nullptr, now);
                continue;  // busy: the next round
            }
            ++_round.looked;
            if (ShopPieces(bot, false, "round"))
            {
                ++_round.bought;
                _nothingAt.erase(guid.GetCounter());
            }
            else
                _nothingAt[guid.GetCounter()] = { bot->GetHonorPoints() + bot->GetArenaPoints(), bot->GetLevel(), now };
        }
        uint32 const ms = GetMSTimeDiffToNow(start);
        _round.ms += ms;
        _round.worstMs = std::max(_round.worstMs, ms);
        if (_round.queued && _shopQueue.empty())
        {
            LOG_INFO("playerbots.coa", "CoA World: honor shop round: {} bots queued, {} busy, {} looked at, {} bought, {} min, "
                     "{} ms in all, {} ms the longest check",
                     _round.queued, _round.busy, _round.looked, _round.bought, (now - _round.start + 59) / 60, _round.ms,
                     _round.worstMs);
            _round = Round{};
        }
    }

    // Why a bot may not shop now, nullptr when it may: the rounds and the return from a real battleground share it.
    char const* BusyWhy(Player* bot)
    {
        if (!bot || !bot->IsInWorld())
            return "offline";
        if (!bot->IsAlive())
            return "dead";
        if (bot->IsInCombat())
            return "combat";
        if (bot->InBattleground() || bot->InArena())
            return "battleground";
        if (bot->InBattlegroundQueue())
            return "bg queue";
        if (bot->IsInFlight() || bot->IsBeingTeleported())
            return "travel";
        if (!bot->GetMap() || bot->GetMap()->Instanceable())
            return "instance";
        if (IsHeld(bot->GetGUID().GetCounter()))
            return "held";
        if (IsBorrowedBot(bot->GetGUID()))
            return "borrowed";
        PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
        if (!botAI)
            return "no AI";
        // A group of bots only may shop in town (unlike IsFreeBot, which keeps groups for the events).
        if (!PeopleLetShop(sRandomPlayerbotMgr.IsRandomBot(bot), botAI->GetMaster() != nullptr, bot->GetGroup() != nullptr,
                           PlayerInGroup(bot)))
            return bot->GetGroup() ? "group with a player" : "a player's bot";
        return nullptr;
    }

    // A real player in the bot's group, or one who may be (a member offline or unknown), or a player's own bot.
    static bool PlayerInGroup(Player* bot)
    {
        Group* group = bot->GetGroup();
        if (!group)
            return false;
        for (Group::MemberSlot const& slot : group->GetMemberSlots())
        {
            if (slot.guid == bot->GetGUID())
                continue;
            Player* member = ObjectAccessor::FindConnectedPlayer(slot.guid);
            if (!member || IsHumanPlayer(member))
                return true;
            PlayerbotAI* memberAI = GET_PLAYERBOT_AI(member);
            if (!memberAI || memberAI->GetMaster() || !sRandomPlayerbotMgr.IsRandomBot(member))
                return true;
        }
        return false;
    }

    // The level 60 bots spend their time in real battlegrounds, where the rounds skip them: a random bot seen in one
    // at a check shops once it is free again after leaving it (within SHOP_AFTER_BG_SECONDS), before the round's
    // queue and within the same ShopBotsPerTick. Same rule as the rounds: random bots only, never in combat, a
    // battleground or an arena, never with a real-player master. The bots shopped this tick.
    uint32 ShopAfterBattlegrounds(time_t now)
    {
        for (auto const& [guid, bot] : RandomBots())
        {
            if (!bot || !bot->IsInWorld())
                continue;
            uint32 const low = guid.GetCounter();
            if (bot->InBattleground())
                _inRealBg.insert(low);
            else if (_inRealBg.erase(low))
                _leftBgAt[low] = now;
        }
        uint32 done = 0;
        for (auto itr = _leftBgAt.begin(); itr != _leftBgAt.end() && done < settings.shopBotsPerTick;)
        {
            Player* bot = ObjectAccessor::FindPlayer(ObjectGuid::Create<HighGuid::Player>(itr->first));
            if (!AfterBattlegroundStillDue(int64(itr->second), int64(now), SHOP_AFTER_BG_SECONDS) || !bot ||
                !bot->IsInWorld())
            {
                if (bot)
                    DiagLine(bot, "after battleground", "not free in time", nullptr, now);
                itr = _leftBgAt.erase(itr);
                continue;
            }
            if (BusyWhy(bot))
            {
                ++itr;  // not yet: the next check
                continue;
            }
            ++done;
            if (ShopPieces(bot, false, "after battleground"))
                _nothingAt.erase(itr->first);
            itr = _leftBgAt.erase(itr);
        }
        return done;
    }

    // What one visit saw, for the line of a bot that bought nothing.
    struct ShopLook
    {
        uint32 offers = 0, affordable = 0, allowed = 0, upgrades = 0, usageRefused = 0;
        uint32 refused[HONOR_OFFER_REFUSALS] = {};
        float bestGain = 0.0f;
        uint32 bestItem = 0;
        bool noRoom = false;
    };

    // One line per bot looked at that bought nothing, with why, SHOP_DIAG_PER_MINUTE lines a minute at most.
    void DiagLine(Player* bot, char const* when, char const* why, ShopLook const* look, time_t now)
    {
        if (!DiagLineAllowed(int64(now), _diagMinute, _diagWritten, SHOP_DIAG_PER_MINUTE))
            return;
        if (!look)
        {
            LOG_INFO("playerbots.coa", "CoA World: honor shop: {} (level {}) nothing ({}): {}, {} honor, {} arena points", bot->GetName(),
                     bot->GetLevel(), when, why, bot->GetHonorPoints(), bot->GetArenaPoints());
            return;
        }
        std::string refused;
        for (int r = 0; r < HONOR_OFFER_REFUSALS; ++r)
            if (look->refused[r])
                refused += Acore::StringFormat(" {} {}", HonorOfferRefusalName(HonorOfferRefusal(r)), look->refused[r]);
        LOG_INFO("playerbots.coa", "CoA World: honor shop: {} (level {}) nothing ({}): {}, {} honor, {} arena points{}, "
                 "{} offers, {} affordable, "
                 "refused:{}, {} allowed, {} with a gain, {} refused by item usage, best gain {:.1f} [{}]{}",
                 bot->GetName(), bot->GetLevel(), when, why, bot->GetHonorPoints(), bot->GetArenaPoints(),
                 ArenaWait(bot->GetGUID().GetCounter(), now), look->offers, look->affordable,
                 refused.empty() ? " none" : refused, look->allowed, look->upgrades, look->usageRefused, look->bestGain,
                 look->bestItem, look->noRoom ? ", bags full" : "");
    }

    // Up to ShopPieces pieces, the best upgrade first each time. True when one was bought. when: "round",
    // "after battleground" or nullptr (BgSim's return), named in the diagnostic line of a bot that bought nothing.
    bool ShopPieces(Player* bot, bool afterBgSim, char const* when = nullptr)
    {
        PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
        if (!botAI || !MayShopNow(bot->IsInWorld(), bot->IsAlive(), bot->IsInCombat(), bot->InBattleground() || bot->InArena(),
                                  botAI->GetMaster() != nullptr))
        {
            if (when)
                DiagLine(bot, when, botAI ? "busy or a player's master" : "no AI", nullptr, time(nullptr));
            return false;
        }
        ShopLook look;
        uint32 const honorBought = BuyUpTo(settings.shopPieces, [&]() { return Shop(bot, afterBgSim, &look); });
        // The reputation shop in the same visit and budget (ShopPieces): one gold piece at most (GoldBuyAllowed).
        bool const goldBought = settings.repShop && honorBought < settings.shopPieces && Shop(bot, afterBgSim, &look, true);
        bool const bought = honorBought > 0 || goldBought;
        if (!bought && when)
            DiagLine(bot, when, "no upgrade bought", &look, time(nullptr));
        return bought;
    }

    // One piece: what a player of this bot's side could buy and wear (HonorOfferAllowed), the best gain of the bot's
    // stat weights per point of honor (gold: per gold coin) first, among the few best ones the first that the bot's own
    // judgment calls an upgrade for its spec (ItemUsage: equip or replace, the EquipUpgradeThreshold of looting). Worn at
    // once, in the slot its gain was measured against. gold: the reputation shop, at the vendor's price for the bot's
    // reputation (GetReputationPriceDiscount), within GoldAffordable and GoldBuyAllowed, never a worn bind-on-equip epic
    // given up for less (CoA Economie's WornBoeGuarded / BuyReplacesWorn).
    bool Shop(Player* bot, bool afterBgSim, ShopLook* look, bool gold = false)
    {
        std::vector<Offer> const& offers = Offers();
        PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
        if (offers.empty() || !botAI)
            return false;  // nothing sold today: the honor and the gold wait
        time_t const now = time(nullptr);
        LoadArenaShop(now);
        bool const arenaDue = !gold && ArenaDue(bot->GetGUID().GetCounter(), now);
        if (gold)
        {
            auto last = _goldBoughtAt.find(bot->GetGUID().GetCounter());
            if (!GoldBuyAllowed(int64(now), last == _goldBoughtAt.end() ? 0 : int64(last->second), settings.repShopBotDays,
                                Day(now).goldPurchases, settings.repShopPerDay))
                return false;
        }
        FactionTemplateEntry const* own = sFactionTemplateStore.LookupEntry(bot->GetFaction());
        StatsWeightCalculator calc(bot);
        // PvP weights for a PvP bot, as ItemUsage below: with resilience counted against, the pieces without any came
        // first, ItemUsage refused all those it was asked, and the bot kept its honor.
        if (sRandomPlayerbotMgr.IsSpecPvp(bot->GetGUID().GetCounter(), bot->getClass()))
            calc.SetPvpSpec(true);
        CoaKeptGear::Buyer buyer(bot);
        std::vector<HonorPiece> pieces;
        std::vector<Offer const*> pieceOffers;
        std::vector<uint8> pieceSlots;
        std::vector<uint32> piecePrices;  // gold: copper
        if (look && !gold)
            *look = ShopLook{ uint32(offers.size()) };
        for (Offer const& offer : offers)
        {
            if (offer.Gold() != gold || (offer.arenaPoints && !arenaDue) || !OnSale(offer))
                continue;
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(offer.item);
            if (!proto)
                continue;
            FactionTemplateEntry const* vendor = sFactionTemplateStore.LookupEntry(offer.vendorFaction);
            uint32 price = 0;
            if (gold)
            {
                price = uint32(std::floor(proto->BuyPrice * (vendor ? bot->GetReputationPriceDiscount(vendor) : 1.0f)));
                if (!GoldAffordable(bot->GetMoney(), price, uint64(settings.repShopGoldFloor) * GOLD,
                                    settings.repShopMaxPercent))
                    continue;
            }
            else if (!PointsAfford(offer.honor, offer.arenaPoints, offer.rating, bot->GetHonorPoints(), bot->GetArenaPoints(),
                                   offer.rating ? bot->GetMaxPersonalArenaRatingRequirement(offer.ratingSlot) : 0))
                continue;
            if (look)
                ++look->affordable;
            if (!OfferLevelAllowed(proto->RequiredLevel, bot->GetLevel()))
            {
                if (look)
                    ++look->refused[HONOR_OFFER_USE];
                continue;
            }
            auto scoreAt = [&](uint8 at)
            {
                Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, at);
                return item ? calc.CalculateItem(item->GetEntry(), item->GetItemRandomPropertyId()) : 0.0f;
            };
            // FindEquipSlot gives the free place, else always the first of the two.
            uint8 slot = botAI->FindEquipSlot(proto, NULL_SLOT, true);
            if ((slot == EQUIPMENT_SLOT_FINGER1 || slot == EQUIPMENT_SLOT_TRINKET1) &&
                bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot) && bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot + 1))
                slot += uint8(LowerOfPair(scoreAt(slot), scoreAt(slot + 1)));
            uint16 equipDest = 0;
            HonorOfferFacts const facts{ own && vendor && !vendor->IsHostileTo(*own),
                                         bot->CanUseItem(proto) == EQUIP_ERR_OK,
                                         !proto->RequiredReputationFaction ||
                                             uint32(bot->GetReputationRank(proto->RequiredReputationFaction)) >=
                                                 proto->RequiredReputationRank,
                                         bot->HasItemCount(offer.item, 1, true), slot != NULL_SLOT,
                                         slot != NULL_SLOT &&
                                             bot->CanEquipNewItem(slot, equipDest, offer.item, true) == EQUIP_ERR_OK };
            HonorOfferRefusal const refusal = HonorOfferRefused(facts);
            if (refusal != HONOR_OFFER_OK)
            {
                if (look)
                    ++look->refused[refusal];
                continue;
            }
            Item* worn = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            float const wornScore = scoreAt(slot);
            float const gain = calc.CalculateItem(offer.item) - wornScore;
            // Not a piece beaten by those it already bought and keeps: it would go at once and be bought again.
            if (gain > 0.0f && !buyer.WouldKeep(proto))
                continue;
            if (gold && worn && wornScore > 0.0f)
            {
                ItemTemplate const* wornProto = worn->GetTemplate();
                bool const guarded = CoaEconomyRules::WornBoeGuarded(wornProto->Bonding == BIND_WHEN_EQUIPPED,
                                                                     worn->IsSoulBound(), wornProto->Quality, proto->Quality);
                if (!CoaEconomyRules::BuyReplacesWorn(guarded, gain * 100.0f / wornScore))
                    continue;
            }
            pieces.push_back({ gold ? std::max<uint32>(1, price / GOLD)
                                    : PointsCost(offer.honor, sWorld->getIntConfig(CONFIG_MAX_HONOR_POINTS),
                                                 offer.arenaPoints, sWorld->getIntConfig(CONFIG_MAX_ARENA_POINTS)), gain,
                               ClearsThreshold(gain, wornScore, sPlayerbotAIConfig.equipUpgradeThreshold) });
            pieceOffers.push_back(&offer);
            pieceSlots.push_back(slot);
            piecePrices.push_back(price);
            if (look)
            {
                ++look->allowed;
                if (gain > 0.0f)
                    ++look->upgrades;
                if (gain > look->bestGain)
                {
                    look->bestGain = gain;
                    look->bestItem = offer.item;
                }
            }
        }
        // Only the affordable ones were kept.
        int const pick = PickHonorPiece(pieces, UINT32_MAX, SHOP_USAGE_CHECKS, [&](int i)
        {
            ItemUsage const usage = botAI->GetAiObjectContext()
                                        ->GetValue<ItemUsage>("item usage", std::to_string(pieceOffers[i]->item))
                                        ->Get();
            bool const up = usage == ITEM_USAGE_EQUIP || usage == ITEM_USAGE_REPLACE;
            if (!up && look)
                ++look->usageRefused;
            return up;
        });
        if (pick < 0)
            return false;
        Offer const* best = pieceOffers[pick];
        ItemPosCountVec dest;
        if (bot->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, best->item, 1) != EQUIP_ERR_OK)
        {
            if (look)
                look->noRoom = true;
            return false;
        }
        Today& today = Day(now);
        uint32 const honorBefore = bot->GetHonorPoints(), arenaBefore = bot->GetArenaPoints();
        uint64 const moneyBefore = bot->GetMoney();
        Item* item = bot->StoreNewItem(dest, best->item, true);
        if (!item)
            return false;  // nothing made: nothing paid
        // Worn at once, in the slot its gain was measured against: in the bag, the next purchase would score against
        // the old piece and buy the same slot again.
        // Its origin is noted before it is worn: OnPlayerEquip reads the note (a note after it is never read, and the
        // piece shows no origin). A purchase for honor or arena points: "honor", detail 0; a gold one: "vendor", the vendor's entry (the
        // pace is read back from it after a restart). A piece not worn is destroyed: no note for it.
        uint16 equipDest = 0;
        // Worn or not bought (CoA Economie): a piece left in the bag would be sold. Paid only once worn.
        if (bot->CanEquipItem(pieceSlots[pick], equipDest, item, true) != EQUIP_ERR_OK)
        {
            bot->DestroyItem(item->GetBagSlot(), item->GetSlot(), true);
            return false;
        }
        CoaWorld::NoteItemOrigin(item, gold ? "vendor" : "honor", gold ? best->vendor : 0);
        ObjectGuid const itemGuid = item->GetGUID();
        CoaMissionMgr::EquipItem(bot, item, pieceSlots[pick]);
        // The core may still refuse the swap (the worn piece finds no place): looked at, not assumed.
        if (Item* inSlot = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, pieceSlots[pick]); !inSlot || inSlot->GetGUID() != itemGuid)
        {
            if (Item* left = bot->GetItemByGuid(itemGuid))
                bot->DestroyItem(left->GetBagSlot(), left->GetSlot(), true);
            return false;
        }
        if (gold)
        {
            bot->ModifyMoney(-int32(piecePrices[pick]));
            ++today.goldPurchases;
            _goldBoughtAt[bot->GetGUID().GetCounter()] = now;
        }
        else
        {
            if (best->honor)
                bot->ModifyHonorPoints(-int32(best->honor));
            if (best->arenaPoints)
            {
                bot->ModifyArenaPoints(-int32(best->arenaPoints));
                _arenaShop.boughtAt[bot->GetGUID().GetCounter()] = now;
                CharacterDatabase.Execute("REPLACE INTO `coa_world_arena_shop` (`guid`, `at`) VALUES ({}, {})",
                                          bot->GetGUID().GetCounter(), uint32(now));
            }
            ++(afterBgSim ? today.purchases : today.shopPurchases);
        }
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(best->item);
        CoaKeptGear::Keep(bot, item);
        if (gold)
        {
            LOG_INFO("playerbots.coa", "CoA World: reputation shop: {} (level {}) bought {} [{}] ilvl {} for {}g {}s from {} ({}g -> {}g), gain {:.1f}",
                     bot->GetName(), bot->GetLevel(), best->item, proto->Name1, proto->ItemLevel, piecePrices[pick] / GOLD,
                     piecePrices[pick] % GOLD / SILVER, best->vendor, moneyBefore / GOLD, bot->GetMoney() / GOLD,
                     pieces[pick].gain);
            LogEvent("pve", bot->GetName(), Acore::StringFormat("bought {} for {} gold", proto->Name1, piecePrices[pick] / GOLD));
            return true;
        }
        LOG_INFO("playerbots.coa", "CoA World: honor shop: {} (level {}) bought {} [{}] ilvl {} for {} honor ({} -> {}) and {} arena points ({} -> {}), gain {:.1f}",
                 bot->GetName(), bot->GetLevel(), best->item, proto->Name1, proto->ItemLevel, best->honor, honorBefore,
                 bot->GetHonorPoints(), best->arenaPoints, arenaBefore, bot->GetArenaPoints(), pieces[pick].gain);
        LogEvent("pvp", bot->GetName(), best->arenaPoints
                                            ? Acore::StringFormat("bought {} for {} arena points", proto->Name1, best->arenaPoints)
                                            : Acore::StringFormat("bought {} for {} honor", proto->Name1, best->honor));
        return true;
    }

public:
    std::string Json(time_t now)
    {
        if (!settings.enabled && _matches.empty())
            return "null";
        using CoaWorldStateRules::Quote;
        auto side = [](TeamId team) { return team == TEAM_ALLIANCE ? std::string("\"alliance\"") : std::string("\"horde\""); };
        std::string running = "[";
        for (Match const& m : _matches)
            running += std::string(running.size() > 1 ? "," : "") + "{\"bg\":" + std::to_string(m.bg->mapId) +
                       ",\"bgName\":" + Quote(m.bg->name) + ",\"levelMin\":" + std::to_string(m.minLevel) +
                       ",\"levelMax\":" + std::to_string(m.maxLevel) + ",\"alliance\":" + std::to_string(m.sides[0]) +
                       ",\"horde\":" + std::to_string(m.sides[1]) + ",\"phase\":\"" + (m.returning ? "back" : "playing") +
                       "\",\"startedAt\":" + std::to_string(int64(m.startedAt)) + ",\"endsAt\":" + std::to_string(int64(m.playUntil)) + "}";
        Today const& t = Day(now);
        std::string last = "[";
        for (Done const& d : _last)
            last += std::string(last.size() > 1 ? "," : "") + "{\"bg\":" + std::to_string(d.bg->mapId) + ",\"bgName\":" +
                    Quote(d.bg->name) + ",\"levelMin\":" + std::to_string(d.minLevel) + ",\"levelMax\":" +
                    std::to_string(d.maxLevel) + ",\"bots\":" + std::to_string(d.bots) + ",\"winner\":" + side(d.winner) +
                    ",\"durationS\":" + std::to_string(d.durationS) + ",\"honor\":" + std::to_string(d.honor) +
                    ",\"at\":" + std::to_string(int64(d.at)) + "}";
        return "{\"running\":" + running + "],\"today\":{\"since\":" + std::to_string(t.since) + ",\"matches\":" +
               std::to_string(t.matches) + ",\"allianceWins\":" + std::to_string(t.wins[0]) + ",\"hordeWins\":" +
               std::to_string(t.wins[1]) + ",\"honor\":" + std::to_string(t.honor) + ",\"purchases\":" +
               std::to_string(t.purchases) + ",\"shopPurchases\":" + std::to_string(t.shopPurchases) + "},\"last\":" + last + "]}";
    }

private:
    struct Today
    {
        int64 since = 0;
        uint32 matches = 0, wins[2] = { 0, 0 }, honor = 0, purchases = 0;
        uint32 shopPurchases = 0;  // the rounds' purchases (honor of real battlegrounds), apart from BgSim's
        uint32 goldPurchases = 0;  // the reputation shop's (RepShopPerDay at most)
    };
    struct Done
    {
        BgDef const* bg;
        uint32 minLevel, maxLevel, bots;
        TeamId winner;
        uint32 durationS, honor;
        time_t at;
    };
    Today& Day(time_t now)
    {
        int64 const since = CoaWorldState::TodaySince(now);
        if (_today.since != since)
            _today = Today{ since };
        return _today;
    }
    // For monde.json: counted when the match ends (the winner is known from its start, shown only then).
    void Record(Match const& m, time_t now)
    {
        Today& t = Day(now);
        ++t.matches;
        ++t.wins[m.winner == TEAM_ALLIANCE ? 0 : 1];
        t.honor += m.honorTotal;
        CoaWorldState::RunRow row;
        row.kind = CoaWorldState::RUN_BATTLEGROUND;
        row.map = m.bg->mapId;
        row.levelMin = m.minLevel;
        row.levelMax = m.maxLevel;
        row.alliance = m.sides[0];
        row.horde = m.sides[1];
        row.winner = m.winner == TEAM_ALLIANCE ? 1 : 2;
        row.duration = uint32(m.playUntil - m.startedAt);
        row.honor = m.honorTotal;
        CoaWorldState::Run(row, now);
        _last.push_front({ m.bg, m.minLevel, m.maxLevel, uint32(m.members.size()), m.winner,
                           uint32(m.playUntil - m.startedAt), m.honorTotal, now });
        if (_last.size() > 8)
            _last.pop_back();
    }
    Today _today;
    std::deque<Done> _last;

    std::vector<Match> _matches;
    std::unordered_map<uint32, time_t> _cooldown;
    std::unordered_map<uint32, uint32> _lastWinDay;
    std::vector<Offer> _offers;
    bool _offersRead = false;
    struct NothingAt
    {
        uint32 points;  // honor and arena points
        uint32 level;
        time_t at;
    };
    std::unordered_map<uint32, NothingAt> _nothingAt;  // bot -> when nothing was worth buying
    std::deque<ObjectGuid> _shopQueue;              // this round's bots still to shop
    struct Round
    {
        time_t start = 0;
        uint32 queued = 0, busy = 0, looked = 0, bought = 0;
        uint32 ms = 0, worstMs = 0;  // of the world thread
    };
    Round _round;                                   // counted for the round's closing line
    std::unordered_map<uint32, time_t> _goldBoughtAt;  // bot -> its last gold piece (read back at the first shop)
    ArenaShopTable _arenaShop;
    bool _arenaShopRead = false;
    std::unordered_set<uint32> _skipped;            // bots skipped as busy this round: first in the next one
    std::unordered_set<uint32> _inRealBg;          // random bots seen in a real battleground at the last check
    std::unordered_map<uint32, time_t> _leftBgAt;   // bot -> when it left a real battleground, still to shop
    int64 _diagMinute = 0;
    uint32 _diagWritten = 0;
    time_t _nextShopRound = 0;
    time_t _nextStart = 0;
    time_t _startedDay = 0;    // the midnight _startedToday counts from
    uint32 _startedToday = 0;
    uint32 _timer = 0;
};

void LoadSettings()
{
    auto key = [](char const* name) { return std::string(PREFIX) + name; };
    settings.enabled = sConfigMgr->GetOption<bool>(key("Enable"), false, false);
    settings.replaceAutoJoin = sConfigMgr->GetOption<bool>(key("ReplaceAutoJoin"), false, false);
    // Above its maximum: the maximum, and told.
    auto capped = [&key](char const* name, uint32 byDefault, uint32 most)
    {
        uint32 const value = sConfigMgr->GetOption<uint32>(key(name), byDefault, false);
        if (value > most)
            LOG_WARN("playerbots.coa", "{} = {}: {} is the most, taken as {}", key(name), value, most, most);
        return std::min(value, most);
    };
    settings.matches = capped("Matches", 2, 20);
    settings.weights.clear();
    for (BgDef const& bg : BGS)
        settings.weights.push_back(capped(bg.weightKey, bg.weight, 100));
    settings.matchesPerDay = sConfigMgr->GetOption<uint32>(key("MatchesPerDay"), 0, false);
    settings.minLevel = std::max<uint32>(10, sConfigMgr->GetOption<uint32>(key("MinLevel"), 10, false));
    settings.maxLevel = sConfigMgr->GetOption<uint32>(key("MaxLevel"), 60, false);
    settings.intervalSeconds = sConfigMgr->GetOption<uint32>(key("IntervalSeconds"), 300, false);
    settings.botCooldownMinutes = sConfigMgr->GetOption<uint32>(key("BotCooldownMinutes"), 60, false);
    settings.shop = sConfigMgr->GetOption<bool>(key("Shop"), true, false);
    settings.announce = sConfigMgr->GetOption<bool>(key("Announce"), true, false);
    settings.shopEveryMinutes = sConfigMgr->GetOption<uint32>(key("ShopEveryMinutes"), 20, false);
    settings.shopPieces = std::clamp<uint32>(sConfigMgr->GetOption<uint32>(key("ShopPieces"), 3, false), 1, 17);
    settings.shopBotsPerTick = std::clamp<uint32>(sConfigMgr->GetOption<uint32>(key("ShopBotsPerTick"), 4, false), 1, 50);
    settings.repShop = sConfigMgr->GetOption<bool>(key("RepShop"), true, false);
    settings.repShopGoldFloor = sConfigMgr->GetOption<uint32>(key("RepShopGoldFloor"), 100, false);
    settings.repShopMaxPercent = std::clamp<uint32>(sConfigMgr->GetOption<uint32>(key("RepShopMaxPercent"), 50, false), 1, 100);
    settings.repShopBotDays = sConfigMgr->GetOption<uint32>(key("RepShopBotDays"), 7, false);
    settings.repShopPerDay = sConfigMgr->GetOption<uint32>(key("RepShopPerDay"), 20, false);
    settings.arenaPiecesPerWeek =
        std::min<uint32>(sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaWorld.Pvp.ArenaShopPiecesPerWeek", 1, false), 17);
}

class CoaWorldBgSimWorldScript : public WorldScript
{
public:
    CoaWorldBgSimWorldScript()
        : WorldScript("CoaWorldBgSimWorldScript", { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_UPDATE,
                                                    WORLDHOOK_ON_SHUTDOWN })
    {
    }

    void OnAfterConfigLoad(bool reload) override
    {
        if (reload)
            LoadSettings();
    }
    void OnStartup() override { LoadSettings(); }
    void OnShutdown() override { BgSimManager::Instance().StopAll(); }
    void OnUpdate(uint32 diff) override { BgSimManager::Instance().Update(diff); }
};

// A real player queues for a battleground: the bots look at the queues now, not up to 35 s later.
class CoaWorldBgSimPlayerScript : public PlayerScript
{
public:
    CoaWorldBgSimPlayerScript()
        : PlayerScript("CoaWorldBgSimPlayerScript", { PLAYERHOOK_CAN_JOIN_IN_BATTLEGROUND_QUEUE, PLAYERHOOK_CAN_JOIN_IN_ARENA_QUEUE })
    {
    }

    bool OnPlayerCanJoinInBattlegroundQueue(Player* player, ObjectGuid, BattlegroundTypeId, uint8, GroupJoinBattlegroundResult&) override
    {
        if (IsHumanPlayer(player))
            sRandomPlayerbotMgr.RequestBgCheck();
        return true;
    }

    bool OnPlayerCanJoinInArenaQueue(Player* player, ObjectGuid, uint8, BattlegroundTypeId, uint8, uint8, GroupJoinBattlegroundResult&) override
    {
        if (IsHumanPlayer(player))
            sRandomPlayerbotMgr.RequestBgCheck();
        return true;
    }
};
}  // namespace

bool CoaWorldBgSimReplacesAutoJoin() { return settings.replaceAutoJoin; }

void AddSC_coa_world_bg_sim()
{
    new CoaWorldBgSimWorldScript();
    new CoaWorldBgSimPlayerScript();
}

std::string CoaWorld::BgSimJson(time_t now) { return BgSimManager::Instance().Json(now); }
