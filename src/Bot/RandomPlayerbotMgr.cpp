/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaPopulationRules.h"
#include "CoaBotUpkeep.h"
#include "CoaLongAbsentRules.h"
#include "CoaArenaRules.h"
#include "CoaArenaPairing.h"
#include "CoaBgAutoJoinRules.h"
#include "CoaBusyBotRules.h"
#include "CoaUpkeepTurnRules.h"
#include "CoaSeasonalBg.h"
#include "CoaFarMapRules.h"
#include "CoaLevelupTeleportRules.h"
#include "Config.h"
#include "CoaWorldGuildPresence.h"
#include "CoaEconomyConf.h"
#include "CoaEconomyRules.h"
#include "CoaWorldBgSim.h"
#include "RandomPlayerbotMgr.h"
#include "CoaOrphanRules.h"
#include "CoaLfgRules.h"
#include "CoaKeptGear.h"
#include "CoaPathProbe.h"
#include "GameTime.h"
#include "Group.h"

#include "CoaLive.h"

#include "CoaRulesetPvpRules.h"  // CoA World: High Risk / War Mode bots keep PvP on
#include "CoaBotLoan.h"  // CoA Live: a bot lent to another module is left alone
#if __has_include("CoaWorldPvpRegulars.h")
#include "CoaWorldPvpRegulars.h"
#endif
#include "CoaWorldBots.h"  // CoA World: CoaWorldIsBotHeld, CoaWorldHearthInstead, CoaWorldDensityOrderAccounts
#include "CoaWorldLfgLevelRules.h"  // CoA World: bots near the player's level first
#include "AscensionRulesets.h"
#include "BattlegroundUtils.h"
#include "AiFactory.h"
#include "ArenaTeam.h"
#include "ArenaTeamMgr.h"
#include "Battleground.h"
#include "BattlegroundMgr.h"
#include "Cell.h"
#include "CellImpl.h"
#include "ChannelMgr.h"
#include "CharacterCache.h"
#include "CityDuels.h"
#include "CoaBotRaces.h"
#include "CoaMissionMgr.h"
#include "CoaSafeMoveRules.h"
#include "DBCStores.h"
#include "DBCStructure.h"
#include "DatabaseEnv.h"
#include "Define.h"
#include "FleeManager.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "LFGMgr.h"
#include "MapMgr.h"
#include "NewRpgInfo.h"
#include "NewRpgStrategy.h"
#include "ObjectGuid.h"
#include "PerfMonitor.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "PlayerbotFactory.h"
#include "Ai/Coa/Combat/Mount/CoaMountRule.h"
#include "CoaSpecialization.h"
#include "CoaSpecLookup.h"
#include "CoaSpecStatWeightFixes.h"
#include "AscensionSpecialization.h"
#include "SpellMgr.h"
#include "Spell.h"
#include "Engine.h"
#include <array>
#include <atomic>
#include "PlayerbotTextMgr.h"
#include "Playerbots.h"
#include "Position.h"
#include "RaceMgr.h"
#include "Random.h"
#include "RandomBotLevelMgr.h"
#include "CoaMoveAudit.h"
#include "RandomPlayerbotFactory.h"
#include "ServerFacade.h"
#include "SharedDefines.h"
#include "SocialMgr.h"
#include "TravelMgr.h"
#include "Unit.h"
#include "World.h"
#include "WorldSessionMgr.h"
#include <algorithm>
#include <boost/thread/thread.hpp>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <random>
#include <map>
#include <set>
#include <utility>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

// --- CoA World (CoA Monde session) ---
static void CoaSyncBotRulesetPvp(Player* bot);
static void CoaResetBotPvp(Player* bot);
void CoaHomeOfflineFromOutland(std::vector<uint32> const& accounts);
// --- end CoA World ---

struct GuidClassRaceInfo
{
    ObjectGuid::LowType guid;
    uint32 rClass;
    uint32 rRace;
};

void PrintStatsThread() { sRandomPlayerbotMgr.PrintStats(); }

void activatePrintStatsThread()
{
    boost::thread t(PrintStatsThread);
    t.detach();
}

void CheckBgQueueThread() { sRandomPlayerbotMgr.CheckBgQueue(); }

void activateCheckBgQueueThread()
{
    boost::thread t(CheckBgQueueThread);
    t.detach();
}

void CheckLfgQueueThread() { sRandomPlayerbotMgr.CheckLfgQueue(); }

void activateCheckLfgQueueThread()
{
    boost::thread t(CheckLfgQueueThread);
    t.detach();
}

void CheckPlayersThread() { sRandomPlayerbotMgr.CheckPlayers(); }

void activateCheckPlayersThread()
{
    boost::thread t(CheckPlayersThread);
    t.detach();
}

class botPIDImpl
{
public:
    botPIDImpl(double dt, double max, double min, double Kp, double Ki, double Kd);
    ~botPIDImpl();
    double calculate(double setpoint, double pv);
    void adjust(double Kp, double Ki, double Kd)
    {
        _Kp = Kp;
        _Ki = Ki;
        _Kd = Kd;
    }
    void reset() { _integral = 0; }

private:
    double _dt;
    double _max;
    double _min;
    double _Kp;
    double _Ki;
    double _Kd;
    double _pre_error;
    double _integral;
};

botPID::botPID(double dt, double max, double min, double Kp, double Ki, double Kd)
{
    pimpl = new botPIDImpl(dt, max, min, Kp, Ki, Kd);
}
void botPID::adjust(double Kp, double Ki, double Kd) { pimpl->adjust(Kp, Ki, Kd); }
void botPID::reset() { pimpl->reset(); }
double botPID::calculate(double setpoint, double pv) { return pimpl->calculate(setpoint, pv); }
botPID::~botPID() { delete pimpl; }

/**
 * Implementation
 */
botPIDImpl::botPIDImpl(double dt, double max, double min, double Kp, double Ki, double Kd)
    : _dt(dt), _max(max), _min(min), _Kp(Kp), _Ki(Ki), _Kd(Kd), _pre_error(0), _integral(0)
{
}

double botPIDImpl::calculate(double setpoint, double pv)
{
    // Calculate error
    double error = setpoint - pv;

    // Proportional term
    double Pout = _Kp * error;

    // Integral term
    _integral += error * _dt;
    double Iout = _Ki * _integral;

    // Derivative term
    double derivative = (error - _pre_error) / _dt;
    double Dout = _Kd * derivative;

    // Calculate total output
    double output = Pout + Iout + Dout;

    // Restrict to max/min
    if (output > _max)
    {
        output = _max;
        _integral -= error * _dt;  // Stop integral buildup at max
    }
    else if (output < _min)
    {
        output = _min;
        _integral -= error * _dt;  // Stop integral buildup at min
    }

    // Save error to previous error
    _pre_error = error;

    return output;
}

botPIDImpl::~botPIDImpl() {}

uint32 RandomPlayerbotMgr::GetMaxAllowedBotCount() { return GetTargetBotCount(); }

// AiPlayerbot.CoaPlayersReplaceBots: real players take the place of random bots, so the world keeps about the same
// population. At 100 (%), 500 bots and 40 players online leave 460 bots; never fewer than CoaPlayersReplaceBotsMin.
// Alt bots and other bots of a real player are not random bots and are never counted or removed.
uint32 RandomPlayerbotMgr::GetTargetBotCount()
{
    uint32 const count = GetEventValue(0, "bot_count");
    if (!sPlayerbotAIConfig.coaPlayersReplaceBots || !count)
        return count;

    uint32 const players = sWorldSessionMgr->GetActiveSessionCount();
    uint32 const replaced = players * sPlayerbotAIConfig.coaPlayersReplaceBots / 100;
    uint32 const floor = std::min(count, sPlayerbotAIConfig.coaPlayersReplaceBotsMin);
    return replaced >= count - floor ? floor : count - replaced;
}

// Sends random bots home while more are in the world than the players leave room for, a few per pass. A margin keeps
// a player logging in and out from swapping bots each time. Bots grouped, in a dungeon, a battleground, an arena or a
// queue stay: ProcessBot() then logs out the ones marked here.
void RandomPlayerbotMgr::CoaTrimBotsForPlayers(uint32 target)
{
    if (!sPlayerbotAIConfig.coaPlayersReplaceBots)
        return;

    // Bots already leaving stay in currentBots until ProcessBot() logs them out: not counted again.
    uint32 staying = 0;
    for (uint32 const bot : currentBots)
        if (GetEventValue(bot, "add"))
            ++staying;

    if (staying <= target + 2 + target / 100)
        return;

    uint32 const toRemove =
        std::min<uint32>(staying - target, std::max<uint32>(1, sPlayerbotAIConfig.randomBotsPerInterval));
    std::vector<uint32> picked;
    for (uint32 const bot : currentBots)
    {
        if (picked.size() >= toRemove)
            break;

        if (!GetEventValue(bot, "add"))
            continue;  // already leaving

        Player* player = GetPlayerBot(ObjectGuid::Create<HighGuid::Player>(bot));
        if (player && (player->GetGroup() || player->InBattleground() || player->InArena() ||
                       player->InBattlegroundQueue() || !player->IsInWorld() || player->GetMap()->IsDungeon()))
            continue;

        picked.push_back(bot);
    }

    for (uint32 const bot : picked)
    {
        SetEventValue(bot, "add", 0, 0);
        if (!GetPlayerBot(ObjectGuid::Create<HighGuid::Player>(bot)))
            currentBots.erase(bot);  // not in the world yet: nothing to log out
    }

    if (!picked.empty())
        LOG_INFO("playerbots", "{} random bots leave for real players ({} staying, {} wanted)", picked.size(),
                 staying - picked.size(), target);
}

void RandomPlayerbotMgr::LogPlayerLocation()
{
    activeBots = 0;

    try
    {
        sPlayerbotAIConfig.openLog("player_location.csv", "w");

        if (sPlayerbotAIConfig.randomBotAutologin)
        {
            for (auto const& i : GetAllBotsRef())  // read only: writes the location log
            {
                Player* bot = i.second;
                if (!bot)
                    continue;

                std::ostringstream out;
                out << sPlayerbotAIConfig.GetTimestampStr() << "+00,";
                out << "RND"
                    << ",";
                out << bot->GetName() << ",";
                out << std::fixed << std::setprecision(2);
                WorldPosition(bot).printWKT(out);
                out << bot->GetOrientation() << ",";
                out << std::to_string(bot->getRace()) << ",";
                out << std::to_string(bot->getClass()) << ",";
                out << bot->GetMapId() << ",";
                out << bot->GetLevel() << ",";
                out << bot->GetHealth() << ",";
                out << bot->GetPowerPct(bot->getPowerType()) << ",";
                out << bot->GetMoney() << ",";

                if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot))
                {
                    out << std::to_string(uint8(botAI->GetGrouperType())) << ",";
                    out << std::to_string(uint8(botAI->GetGuilderType())) << ",";
                    out << (botAI->AllowActivity(ALL_ACTIVITY) ? "active" : "inactive") << ",";
                    out << (botAI->IsActive() ? "active" : "delay") << ",";
                    out << botAI->HandleRemoteCommand("state") << ",";

                    if (botAI->AllowActivity(ALL_ACTIVITY))
                        activeBots++;
                }
                else
                {
                    out << 0 << "," << 0 << ",err,err,err,";
                }

                out << (bot->IsInCombat() ? "combat" : "safe") << ",";
                out << (bot->isDead() ? (bot->GetCorpse() ? "ghost" : "dead") : "alive");

                sPlayerbotAIConfig.log("player_location.csv", out.str().c_str());
            }

            for (auto i : GetPlayers())
            {
                Player* bot = i;
                if (!bot)
                    continue;

                std::ostringstream out;
                out << sPlayerbotAIConfig.GetTimestampStr() << "+00,";
                out << "PLR"
                    << ",";
                out << bot->GetName() << ",";
                out << std::fixed << std::setprecision(2);
                WorldPosition(bot).printWKT(out);
                out << bot->GetOrientation() << ",";
                out << std::to_string(bot->getRace()) << ",";
                out << std::to_string(bot->getClass()) << ",";
                out << bot->GetMapId() << ",";
                out << bot->GetLevel() << ",";
                out << bot->GetHealth() << ",";
                out << bot->GetPowerPct(bot->getPowerType()) << ",";
                out << bot->GetMoney() << ",";

                if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot))
                {
                    out << std::to_string(uint8(botAI->GetGrouperType())) << ",";
                    out << std::to_string(uint8(botAI->GetGuilderType())) << ",";
                    out << (botAI->AllowActivity(ALL_ACTIVITY) ? "active" : "inactive") << ",";
                    out << (botAI->IsActive() ? "active" : "delay") << ",";
                    out << botAI->HandleRemoteCommand("state") << ",";

                    if (botAI->AllowActivity(ALL_ACTIVITY))
                        activeBots++;
                }
                else
                {
                    out << 0 << "," << 0 << ",player,player,player,";
                }

                out << (bot->IsInCombat() ? "combat" : "safe") << ",";
                out << (bot->isDead() ? (bot->GetCorpse() ? "ghost" : "dead") : "alive");

                sPlayerbotAIConfig.log("player_location.csv", out.str().c_str());
            }
        }
    }
    catch (...)
    {
        return;
        // This is to prevent some thread-unsafeness. Crashes would happen if bots get added or removed.
        // We really don't care here. Just skip a log. Making this thread-safe is not worth the effort.
    }
}

namespace
{
// World thread only (UpdateAIInternal).
uint32 upkeepLast = 0;  // the last bot the upkeep looked at
CoaUpkeepTurnRules::Waits upkeepWaits;

// Whether ProcessBot would look after it: the same bots as those it leaves alone.
bool UpkeepIsFree(Player* bot)
{
    return bot->IsInWorld() && !bot->GetGroup() && !bot->HasUnitState(UNIT_STATE_IN_FLIGHT) &&
           !CoaWorldIsBotHeld(bot->GetGUID().GetCounter()) && !CoaBotLoan::IsWorldBotLent(bot->GetGUID());
}

// Once an hour, how long the bots wait for their upkeep. In turn, with the default settings: RandomBotReviveTime (5 min
// at most) up to some 400 bots, then as long as a round of them all takes, 20 min or so at 3000.
void UpkeepReport()
{
    time_t const now = time(nullptr);
    static time_t saidAt = now;
    if (now < saidAt + HOUR)
        return;
    saidAt = now;
    LOG_INFO("playerbots.coa", "bots upkeep (in turn: {}): the longest wait is {} min, {} of {} bots wait for over 10 min",
             sPlayerbotAIConfig.coaUpkeepInTurn ? "on" : "off", upkeepWaits.Longest(now) / MINUTE,
             upkeepWaits.Over(now, 10 * MINUTE), upkeepWaits.Size());
}
}  // namespace

void RandomPlayerbotMgr::UpdateAIInternal(uint32 /*elapsed*/, bool /*minimal*/)
{
    if (totalPmo)
        totalPmo->finish();

    totalPmo = sPerfMonitor.start(PERF_MON_TOTAL, "RandomPlayerbotMgr::FullTick");

    if (!sPlayerbotAIConfig.randomBotAutologin || !sPlayerbotAIConfig.enabled)
        return;

    if (sPlayerbotAIConfig.randomBotConcentrateInPlayerZone)
        UpdatePlayerZones();

    /*if (sPlayerbotAIConfig.enablePrototypePerformanceDiff)
    {
        LOG_INFO("playerbots", "---------------------------------------");
        LOG_INFO("playerbots",
                 "PROTOTYPE: Playerbot performance enhancements are active. Issues and instability may occur.");
        LOG_INFO("playerbots", "---------------------------------------");
        ScaleBotActivity();
    }*/

    uint32 maxAllowedBotCount = GetEventValue(0, "bot_count");
    if (!maxAllowedBotCount || (maxAllowedBotCount < sPlayerbotAIConfig.minRandomBots ||
                                maxAllowedBotCount > sPlayerbotAIConfig.maxRandomBots))
    {
        maxAllowedBotCount = urand(sPlayerbotAIConfig.minRandomBots, sPlayerbotAIConfig.maxRandomBots);
        SetEventValue(0, "bot_count", maxAllowedBotCount,
                      urand(sPlayerbotAIConfig.randomBotCountChangeMinInterval,
                            sPlayerbotAIConfig.randomBotCountChangeMaxInterval));
    }

    maxAllowedBotCount = GetTargetBotCount();

    GetBots();
    CoaTrimBotsForPlayers(maxAllowedBotCount);
    CoaReportWeightRegear();
    // Copied deliberately: ProcessBot() erases from currentBots while this is
    // being iterated below, so the loops must run over a snapshot. A vector in
    // the same order: one allocation per tick instead of one per bot (2000 at the bench target).
    std::vector<uint32> const availableBots(currentBots.begin(), currentBots.end());
    uint32 availableBotCount = availableBots.size();
    uint32 onlineBotCount = playerBots.size();

    uint32 onlineBotFocus = 75;
    if (onlineBotCount < (uint32)(sPlayerbotAIConfig.minRandomBots * 90 / 100))
        onlineBotFocus = 25;

    // only keep updating till initializing time has completed,
    // which prevents unneeded expensive GameTime calls.
    if (_isBotInitializing)
    {
        _isBotInitializing = GameTime::GetUptime().count() < sPlayerbotAIConfig.maxRandomBots * (0.11 + 0.4);
    }

    uint32 updateIntervalTurboBoost = _isBotInitializing ? 1 : sPlayerbotAIConfig.randomBotUpdateInterval;
    SetNextCheckDelay(updateIntervalTurboBoost * (onlineBotFocus + 25) * 10);

    PerfMonitorOperation* pmo = sPerfMonitor.start(
        PERF_MON_TOTAL,
        onlineBotCount < maxAllowedBotCount ? "RandomPlayerbotMgr::Login" : "RandomPlayerbotMgr::UpdateAIInternal");

    bool realPlayerIsLogged = false;
    if (sPlayerbotAIConfig.disabledWithoutRealPlayer)
    {
        // Real players in the world only: a session at character select, or an alt bot, does not count.
        bool realPlayerInWorld = false;
        for (Player* player : players)
            if (player && player->IsInWorld() && (IsRealPlayer(player) || IsSelfBot(player)))
            {
                realPlayerInWorld = true;
                break;
            }

        if (realPlayerInWorld)
        {
            RealPlayerLastTimeSeen = time(nullptr);
            realPlayerIsLogged = true;

            if (DelayLoginBotsTimer == 0)
            {
                DelayLoginBotsTimer = time(nullptr) + sPlayerbotAIConfig.disabledWithoutRealPlayerLoginDelay;
            }
        }
        else
        {
            if (DelayLoginBotsTimer)
            {
                DelayLoginBotsTimer = 0;
            }

            if (RealPlayerLastTimeSeen != 0 && onlineBotCount > 0 &&
                time(nullptr) > RealPlayerLastTimeSeen + sPlayerbotAIConfig.disabledWithoutRealPlayerLogoutDelay)
            {
                LogoutAllBots();
                LOG_INFO("playerbots", "Logout all bots due no real player session.");
            }
        }

        if (availableBotCount < maxAllowedBotCount &&
            (sPlayerbotAIConfig.disabledWithoutRealPlayer == false ||
             (realPlayerIsLogged && DelayLoginBotsTimer != 0 && time(nullptr) >= DelayLoginBotsTimer)))
        {
            AddRandomBots();
        }
    }
    else if (availableBotCount < maxAllowedBotCount)
    {
        AddRandomBots();
    }

    if (sPlayerbotAIConfig.syncLevelWithPlayers && !players.empty())
    {
        if (time(nullptr) > (PlayersCheckTimer + 60))
            sRandomPlayerbotMgr.CheckPlayers();
    }

    if (sPlayerbotAIConfig.randomBotJoinBG /* && !players.empty()*/)
    {
        if (time(nullptr) > (BgCheckTimer + 35))
            sRandomPlayerbotMgr.CheckBgQueue();

        if (time(nullptr) > (ArenaTeamCheckTimer + 60) &&
            (!sPlayerbotAIConfig.disabledWithoutRealPlayer || realPlayerIsLogged))
            KeepArenaTeamsOnline();
    }

    if (sPlayerbotAIConfig.randomBotJoinLfg /* && !players.empty()*/)
    {
        if (time(nullptr) > (LfgCheckTimer + 30))
            sRandomPlayerbotMgr.CheckLfgQueue();
    }

    if (sPlayerbotAIConfig.randomBotAutologin && sPlayerbotAIConfig.randomBotPrintStatsInterval &&
        time(nullptr) > (printStatsTimer + sPlayerbotAIConfig.randomBotPrintStatsInterval))
    {
        if (!printStatsTimer)
        {
            printStatsTimer = time(nullptr);
        }
        else
        {
            sRandomPlayerbotMgr.PrintStats();
            // activatePrintStatsThread();
        }
    }
    uint32 updateBots = sPlayerbotAIConfig.randomBotsPerInterval * onlineBotFocus / 100;
    uint32 maxNewBots =
        onlineBotCount < maxAllowedBotCount &&
                (sPlayerbotAIConfig.disabledWithoutRealPlayer == false ||
                 (realPlayerIsLogged && DelayLoginBotsTimer != 0 && time(nullptr) >= DelayLoginBotsTimer))
            ? maxAllowedBotCount - onlineBotCount
            : 0;
    uint32 loginBots = std::min(sPlayerbotAIConfig.randomBotsPerInterval - updateBots, maxNewBots);
    updateBots = CoaUpkeepTurnRules::Share(updateBots);

    if (!availableBots.empty())
    {
        time_t const now = time(nullptr);
        // The waits are counted once a minute, for the hourly line alone.
        static time_t countedAt = 0;
        if (now >= countedAt + MINUTE)
        {
            countedAt = now;
            for (uint32 bot : availableBots)
                if (Player* player = GetPlayerBot(bot))
                    upkeepWaits.Seen(bot, UpkeepIsFree(player), now);
            upkeepWaits.EndPass();
        }

        // Update bots
        std::vector<uint32> const turn =
            sPlayerbotAIConfig.coaUpkeepInTurn ? CoaUpkeepTurnRules::InTurn(availableBots, upkeepLast) : availableBots;
        for (auto bot : turn)
        {
            if (!GetPlayerBot(bot))
                continue;

            upkeepLast = bot;
            if (ProcessBot(bot))
            {
                updateBots--;
                upkeepWaits.Done(bot, now);
            }

            if (!updateBots)
                break;
        }

        if (loginBots && !HasPendingLogins())
        {
            loginBots += updateBots;
            loginBots = std::min(loginBots, maxNewBots);

            LOG_DEBUG("playerbots", "{} new bots prepared to login", loginBots);

            // Log in bots
            for (auto bot : availableBots)
            {
                if (GetPlayerBot(bot))
                    continue;

                if (ProcessBot(bot))
                {
                    loginBots--;
                }

                if (!loginBots)
                    break;
            }

            DelayLoginBotsTimer = 0;
        }
        UpkeepReport();
    }

    if (pmo)
        pmo->finish();

    if (sPlayerbotAIConfig.hasLog("player_location.csv"))
    {
        LogPlayerLocation();
    }
}

// void RandomPlayerbotMgr::ScaleBotActivity()
//{
//     float activityPercentage = getActivityPercentage();
//
//     // if (activityPercentage >= 100.0f || activityPercentage <= 0.0f) pid.reset(); //Stop integer buildup during
//     // max/min activity
//
//     //    % increase/decrease                   wanted diff                                         , avg diff
//     float activityPercentageMod = pid.calculate(
//         sRandomPlayerbotMgr.GetPlayers().empty() ? sPlayerbotAIConfig.diffEmpty :
//         sPlayerbotAIConfig.diffWithPlayer, sWorldUpdateTime.GetAverageUpdateTime());
//
//     activityPercentage = activityPercentageMod + 50;
//
//     // Cap the percentage between 0 and 100.
//     activityPercentage = std::max(0.0f, std::min(100.0f, activityPercentage));
//
//     setActivityPercentage(activityPercentage);
// }

// Assigns accounts as RNDbot accounts (type 1) based on MaxRandomBots and EnablePeriodicOnlineOffline and its ratio,
// and assigns accounts as AddClass accounts (type 2) based AddClassAccountPoolSize. Type 1 and 2 assignments are
// permenant, unless MaxRandomBots or AddClassAccountPoolSize are set to 0. If so, their associated accounts will
// be unassigned (type 0)
void RandomPlayerbotMgr::AssignAccountTypes()
{
    LOG_INFO("playerbots", "Assigning account types for random bot accounts...");

    // Clear existing filtered lists
    rndBotTypeAccounts.clear();
    addClassTypeAccounts.clear();

    // First, get ALL randombot accounts from the database
    std::vector<uint32> allRandomBotAccounts;
    QueryResult allAccounts = LoginDatabase.Query(
        "SELECT id FROM account WHERE username LIKE '{}%%' ORDER BY id",
        sPlayerbotAIConfig.randomBotAccountPrefix.c_str());

    if (allAccounts)
    {
        do
        {
            Field* fields = allAccounts->Fetch();
            uint32 accountId = fields[0].Get<uint32>();
            allRandomBotAccounts.push_back(accountId);
        } while (allAccounts->NextRow());
    }

    LOG_INFO("playerbots", "Found {} total randombot accounts in database", allRandomBotAccounts.size());

    // Check existing assignments
    QueryResult existingAssignments = PlayerbotsDatabase.Query("SELECT account_id, account_type FROM playerbots_account_type");
    std::map<uint32, uint8> currentAssignments;

    if (existingAssignments)
    {
        do
        {
            Field* fields = existingAssignments->Fetch();
            uint32 accountId = fields[0].Get<uint32>();
            uint8 accountType = fields[1].Get<uint8>();
            currentAssignments[accountId] = accountType;
        } while (existingAssignments->NextRow());
    }

    // Mark ALL randombot accounts as unassigned if not already assigned
    for (uint32 accountId : allRandomBotAccounts)
    {
        if (currentAssignments.find(accountId) == currentAssignments.end())
        {
            PlayerbotsDatabase.Execute("INSERT INTO playerbots_account_type (account_id, account_type) VALUES ({}, 0) ON DUPLICATE KEY UPDATE account_type = account_type", accountId);
            currentAssignments[accountId] = 0;
        }
    }

    // Calculate needed RNDbot accounts
    uint32 neededRndBotAccounts = 0;
    if (sPlayerbotAIConfig.maxRandomBots > 0)
    {
        int divisor = RandomPlayerbotFactory::CalculateAvailableCharsPerAccount();
        // Take periodic online-offline into account (CoaPeriodicBotTotal: rounded up)
        int maxBots = int(CoaPeriodicBotTotal(sPlayerbotAIConfig.maxRandomBots,
                                              sPlayerbotAIConfig.enablePeriodicOnlineOffline,
                                              sPlayerbotAIConfig.periodicOnlineOfflineRatio));

        // Calculate base accounts needed for RNDbots, ensuring round up for maxBots not cleanly divisible by the divisor
        neededRndBotAccounts = (maxBots + divisor - 1) / divisor;
    }

    // Count existing assigned accounts
    uint32 existingRndBotAccounts = 0;
    uint32 existingAddClassAccounts = 0;

    for (auto const& [accountId, accountType] : currentAssignments)
    {
        if (accountType == 1) existingRndBotAccounts++;
        else if (accountType == 2) existingAddClassAccounts++;
    }

    // Assign RNDbot accounts from lowest position if needed
    if (existingRndBotAccounts < neededRndBotAccounts)
    {
        uint32 toAssign = neededRndBotAccounts - existingRndBotAccounts;
        uint32 assigned = 0;

        for (uint32 i = 0; i < allRandomBotAccounts.size() && assigned < toAssign; i++)
        {
            uint32 accountId = allRandomBotAccounts[i];
            if (currentAssignments[accountId] == 0) // Unassigned
            {
                PlayerbotsDatabase.Execute("UPDATE playerbots_account_type SET account_type = 1, assignment_date = NOW() WHERE account_id = {}", accountId);
                currentAssignments[accountId] = 1;
                assigned++;
            }
        }

        if (assigned < toAssign)
        {
            LOG_ERROR("playerbots", "Not enough unassigned accounts to fulfill RNDbot requirements. Need {} more accounts.", toAssign - assigned);
        }
    }

    // Assign AddClass accounts from highest position if needed
    uint32 neededAddClassAccounts = sPlayerbotAIConfig.addClassAccountPoolSize;

    if (existingAddClassAccounts < neededAddClassAccounts)
    {
        uint32 toAssign = neededAddClassAccounts - existingAddClassAccounts;
        uint32 assigned = 0;

        for (size_t idx = allRandomBotAccounts.size(); idx-- > 0 && assigned < toAssign;)
        {
            uint32 accountId = allRandomBotAccounts[idx];
            if (currentAssignments[accountId] == 0) // Unassigned
            {
                PlayerbotsDatabase.Execute("UPDATE playerbots_account_type SET account_type = 2, assignment_date = NOW() WHERE account_id = {}", accountId);
                currentAssignments[accountId] = 2;
                assigned++;
            }
        }

        if (assigned < toAssign)
        {
            LOG_ERROR("playerbots", "Not enough unassigned accounts to fulfill AddClass requirements. Need {} more accounts.", toAssign - assigned);
        }
    }

    _coaAccountTypes.Store(currentAssignments);  // CoA 3.5.2: IsAccountType no longer queries the database

    // Populate filtered account lists with ALL accounts of each type
    for (auto const& [accountId, accountType] : currentAssignments)
    {
        if (accountType == 1) rndBotTypeAccounts.push_back(accountId);
        else if (accountType == 2) addClassTypeAccounts.push_back(accountId);
    }

    LOG_INFO("playerbots", "Account type assignment complete: {} RNDbot accounts, {} AddClass accounts, {} unassigned",
             rndBotTypeAccounts.size(), addClassTypeAccounts.size(),
             currentAssignments.size() - rndBotTypeAccounts.size() - addClassTypeAccounts.size());
    CoaHomeOfflineFromOutland(rndBotTypeAccounts);  // CoA 3.2.2
}

bool RandomPlayerbotMgr::IsAccountType(uint32 accountId, uint8 accountType)
{
    // CoA 3.5.2: asked at every experience gain of a bot, on the map threads: from memory once the types are assigned.
    if (std::optional<bool> const known = _coaAccountTypes.Is(accountId, accountType))
        return *known;

    QueryResult result = PlayerbotsDatabase.Query("SELECT 1 FROM playerbots_account_type WHERE account_id = {} AND account_type = {}", accountId, accountType);
    return result != nullptr;
}

// Logs-in bots in 4 phases. Phase 1 logs Alliance bots up to how much is expected according to the faction ratio,
// and Phase 2 logs-in the remainder Horde bots to reach the total maxAllowedBotCount. If maxAllowedBotCount is not
// reached after Phase 2, the function goes back to log-in Alliance bots and reach maxAllowedBotCount. This is done
// because not every account is guaranteed 5A/5H bots, so the true ratio might be skewed by few percentages. Finally,
// Phase 4 is reached if and only if the value of RandomBotAccountCount is lower than it should.
uint32 RandomPlayerbotMgr::AddRandomBots()
{
    uint32 maxAllowedBotCount = GetTargetBotCount();
    static time_t missingBotsTimer = 0;
    // AiPlayerbot.CoaLongAbsentFirst.Enable: the draw of the server's start only, until the target is reached once.
    static bool startDraw = sPlayerbotAIConfig.coaLongAbsentFirst;
    static CoaLongAbsentRules::Shares startShares{};
    static uint32 longAbsentBack = 0;

    if (currentBots.size() < maxAllowedBotCount)
    {
        // Calculate how many bots to add
        maxAllowedBotCount -= currentBots.size();
        maxAllowedBotCount = std::min(sPlayerbotAIConfig.randomBotsPerInterval, maxAllowedBotCount);

        // Single RNG instance for all shuffling
        std::mt19937 rng(std::chrono::steady_clock::now().time_since_epoch().count());

        // Only need to track the Alliance count, as it's in Phase 1
        uint32 totalRatio = sPlayerbotAIConfig.randomBotAllianceRatio + sPlayerbotAIConfig.randomBotHordeRatio;
        uint32 allowedAllianceCount = maxAllowedBotCount * (sPlayerbotAIConfig.randomBotAllianceRatio) / totalRatio;

        uint32 remainder = maxAllowedBotCount * (sPlayerbotAIConfig.randomBotAllianceRatio) % totalRatio;

        // Fix #1082: Randomly add one based on reminder
        if (remainder && urand(1, totalRatio) <= remainder)
        {
            allowedAllianceCount++;
        }

        // Determine which accounts to use based on EnablePeriodicOnlineOffline
        std::vector<uint32> accountsToUse;
        if (sPlayerbotAIConfig.enablePeriodicOnlineOffline)
        {

            // Calculate how many accounts can be used
            // With enablePeriodicOnlineOffline, don't use all of rndBotTypeAccounts right away. Fraction results are rounded up
            uint32 accountsToUseCount = CoaPeriodicAccountsToUse(uint32(rndBotTypeAccounts.size()),
                                                                 sPlayerbotAIConfig.periodicOnlineOfflineRatio);

            // Randomly select accounts
            std::vector<uint32> shuffledAccounts = rndBotTypeAccounts;
            std::shuffle(shuffledAccounts.begin(), shuffledAccounts.end(), rng);

            // OnlineSelection.FollowPlayerLevels: accounts with a character near a real player's level go first.
            if (sPlayerbotAIConfig.onlineSelectionFollowPlayerLevels && !shuffledAccounts.empty())
            {
                std::vector<uint32> playerLevels;
                for (auto const& [id, session] : sWorldSessionMgr->GetAllSessions())
                {
                    Player* player = session ? session->GetPlayer() : nullptr;
                    if (player && player->IsInWorld() && !GET_PLAYERBOT_AI(player))
                        playerLevels.push_back(player->GetLevel());
                }
                if (!playerLevels.empty())
                {
                    int32 const window = int32(sPlayerbotAIConfig.onlineSelectionLevelWindow);
                    auto const [minimum, maximum] = std::minmax_element(shuffledAccounts.begin(), shuffledAccounts.end());
                    std::unordered_set<uint32> nearAccounts;
                    if (QueryResult result = CharacterDatabase.Query(
                            "SELECT account, level FROM characters WHERE account BETWEEN {} AND {}", *minimum, *maximum))
                    {
                        do
                        {
                            Field* fields = result->Fetch();
                            int32 const level = fields[1].Get<uint8>();
                            for (uint32 playerLevel : playerLevels)
                                if (std::abs(level - int32(playerLevel)) <= window)
                                {
                                    nearAccounts.insert(fields[0].Get<uint32>());
                                    break;
                                }
                        } while (result->NextRow());
                    }
                    std::stable_partition(shuffledAccounts.begin(), shuffledAccounts.end(),
                                          [&nearAccounts](uint32 account) { return nearAccounts.contains(account); });
                }
            }

            // --- CoA World (CoA Monde session) ---
            // Density: the accounts with a character in a real player's zone log in first (CoaWorldDensity).
            CoaWorldDensityOrderAccounts(shuffledAccounts);
            // A real player's guild: its bot members first (Guilds.PlayerGuildOnline, CoaWorldGuildPresence).
            CoaWorldGuildPresenceOrderAccounts(shuffledAccounts);
            // --- end CoA World ---

            for (uint32 i = 0; i < accountsToUseCount && i < shuffledAccounts.size(); i++)
            {
                accountsToUse.push_back(shuffledAccounts[i]);
            }
        }
        else
        {
            accountsToUse = rndBotTypeAccounts;
        }

        // Pre-map all characters from selected accounts
        struct CharacterInfo
        {
            uint32 guid;
            uint8 rClass;
            uint8 rRace;
            uint32 accountId;
            uint8 level = 0;  // CoA World: CoaWorldPopulationLoginOrder
            int64 absence = 0;  // CoaLongAbsentRules::Absence
            bool ahead = false;  // moved forward in the draw for it
        };
        std::vector<CharacterInfo> allCharacters;

        // One bounded roster read instead of a synchronous round trip for every bot account on every batch.
        // Filter the range back to the exact selected account set, including periodic online/offline rotation.
        if (!accountsToUse.empty())
        {
            auto const [minimum, maximum] = std::minmax_element(accountsToUse.begin(), accountsToUse.end());
            std::unordered_set<uint32> selectedAccounts(accountsToUse.begin(), accountsToUse.end());
            // A plain query: the core has no prepared statement for this range (Seth's patch added one to it).
            QueryResult result = CharacterDatabase.Query(
                "SELECT guid, class, race, account, level, logout_time, totaltime FROM characters WHERE account BETWEEN {} AND {}",
                *minimum, *maximum);
            if (result)
            {
                time_t const now = time(nullptr);
                do
                {
                    Field* fields = result->Fetch();
                    uint32 accountId = fields[3].Get<uint32>();
                    if (!selectedAccounts.contains(accountId))
                        continue;
                    allCharacters.push_back({fields[0].Get<uint32>(), fields[1].Get<uint8>(),
                        fields[2].Get<uint8>(), accountId, fields[4].Get<uint8>(),
                        CoaLongAbsentRules::Absence(now, fields[5].Get<uint32>(), fields[6].Get<uint32>())});
                } while (result->NextRow());
            }
        }

        // Shuffle for class balance
        std::shuffle(allCharacters.begin(), allCharacters.end(), rng);

        auto const mayLogin = [&](CharacterInfo const& charInfo)
        {
            return !GetEventValue(charInfo.guid, "add") && !GetEventValue(charInfo.guid, "logout") &&
                   !GetPlayerBot(charInfo.guid) && !currentBots.contains(charInfo.guid) &&
                   !(sPlayerbotAIConfig.disableDeathKnightLogin && charInfo.rClass == CLASS_DEATH_KNIGHT);
        };

        // Bots away for more than ten days, in the place of others of their faction and level band.
        if (startDraw)
        {
            // Two reads for the whole draw: asked bot by bot, the events are one query each for thousands of them.
            // tryLoginBot still asks for those it logs in.
            static std::unordered_set<uint32> busy;    // "add" or "logout" still running
            static std::unordered_set<uint32> guarded;  // members of a guild with a character that is no random bot
            static bool loaded = false;
            if (!loaded)
            {
                loaded = true;
                if (QueryResult result = PlayerbotsDatabase.Query(
                        "SELECT DISTINCT bot FROM playerbots_random_bots WHERE owner = 0 AND event IN ('add', 'logout') "
                        "AND value <> 0 AND (COALESCE(validIn, 0) = 0 OR time + validIn > {})", NowSeconds()))
                    do
                        busy.insert(result->Fetch()[0].Get<uint32>());
                    while (result->NextRow());

                if (QueryResult result = CharacterDatabase.Query(
                        "SELECT gm.guildid, gm.guid, c.account FROM guild_member gm JOIN characters c ON c.guid = gm.guid"))
                {
                    std::unordered_set<uint32> const botAccounts(sPlayerbotAIConfig.randomBotAccounts.begin(),
                                                                 sPlayerbotAIConfig.randomBotAccounts.end());
                    std::unordered_set<uint32> playerGuilds;
                    std::vector<std::pair<uint32, uint32>> members;
                    do
                    {
                        Field* fields = result->Fetch();
                        members.emplace_back(fields[0].Get<uint32>(), fields[1].Get<uint32>());
                        if (!botAccounts.contains(fields[2].Get<uint32>()))
                            playerGuilds.insert(members.back().first);
                    } while (result->NextRow());
                    for (auto const& [guildId, guid] : members)
                        if (playerGuilds.contains(guildId))
                            guarded.insert(guid);
                }
            }
            auto const mayBeDrawn = [&](CharacterInfo const& info)
            {
                return CoaBotRaces::Allowed(info.rRace) && !busy.contains(info.guid) &&
                       !currentBots.contains(info.guid) && !GetPlayerBot(info.guid) &&
                       !(sPlayerbotAIConfig.disableDeathKnightLogin && info.rClass == CLASS_DEATH_KNIGHT);
            };
            std::vector<CoaLongAbsentRules::Candidate> candidates;
            candidates.reserve(allCharacters.size());
            for (CharacterInfo const& info : allCharacters)
                candidates.push_back({CoaLongAbsentRules::GroupOf(IsAlliance(info.rRace), info.level), info.absence,
                                      mayBeDrawn(info), guarded.contains(info.guid)});
            std::vector<bool> ahead;
            std::vector<std::size_t> const order = CoaLongAbsentRules::Order(candidates, startShares, ahead);
            std::vector<CharacterInfo> ordered;
            ordered.reserve(order.size());
            for (std::size_t i : order)
            {
                ordered.push_back(allCharacters[i]);
                ordered.back().ahead = ahead[i];
            }
            allCharacters.swap(ordered);
        }

        // --- CoA World (CoA Monde session) ---
        // Population: on a self-found realm, the leveling bands below their floor log in first.
        {
            std::vector<uint32> levels, guids;
            std::vector<bool> inWorld;  // mayLogin refuses them
            for (CharacterInfo const& info : allCharacters)
            {
                levels.push_back(info.level);
                guids.push_back(info.guid);
                inWorld.push_back(currentBots.contains(info.guid) || GetPlayerBot(info.guid));
            }
            std::vector<std::size_t> const order = CoaWorldPopulationLoginOrder(levels, guids, inWorld);
            if (order.size() == allCharacters.size())
            {
                std::vector<CharacterInfo> ordered;
                ordered.reserve(order.size());
                for (std::size_t i : order)
                    ordered.push_back(allCharacters[i]);
                allCharacters.swap(ordered);
            }
        }
        // --- end CoA World ---

        // Separate characters by faction for phased login
        std::vector<CharacterInfo> allianceChars;
        std::vector<CharacterInfo> hordeChars;

        for (auto const& charInfo : allCharacters)
        {
            if (!CoaBotRaces::Allowed(charInfo.rRace))
                continue;

            if (IsAlliance(charInfo.rRace))
                allianceChars.push_back(charInfo);

            else
                hordeChars.push_back(charInfo);
        }

        // Lambda to handle bot login logic
        auto tryLoginBot = [&](CharacterInfo const& charInfo) -> bool
        {
            if (!mayLogin(charInfo))
                return false;

            uint32 add_time = sPlayerbotAIConfig.enablePeriodicOnlineOffline
                                ? urand(sPlayerbotAIConfig.minRandomBotInWorldTime,
                                        sPlayerbotAIConfig.maxRandomBotInWorldTime)
                                : sPlayerbotAIConfig.permanentlyInWorldTime;
            // CoA Live sessions: a session of a believable length instead.
            if (uint32 const session = CoaLive::SessionSeconds())
                add_time = session;

            SetEventValue(charInfo.guid, "add", 1, add_time);
            SetEventValue(charInfo.guid, "logout", 0, 0);
            currentBots.insert(charInfo.guid);
            if (startDraw)
            {
                CoaLongAbsentRules::Share& share =
                    startShares[CoaLongAbsentRules::GroupOf(IsAlliance(charInfo.rRace), charInfo.level)];
                ++share.drawn;
                share.ahead += charInfo.ahead ? 1 : 0;
                longAbsentBack += charInfo.absence ? 1 : 0;
            }

            return true;
        };

        // PHASE 1: Log-in Alliance bots up to allowedAllianceCount
        for (auto const& charInfo : allianceChars)
        {
            if (!allowedAllianceCount)
                break;

            if (tryLoginBot(charInfo))
            {
                maxAllowedBotCount--;
                allowedAllianceCount--;
            }
        }

        // PHASE 2: Log-in Horde bots up to maxAllowedBotCount
        for (auto const& charInfo : hordeChars)
        {
            if (!maxAllowedBotCount)
                break;

            if (tryLoginBot(charInfo))
                maxAllowedBotCount--;
        }

        // PHASE 3: If maxAllowedBotCount wasn't reached, log-in more Alliance bots
        for (auto const& charInfo : allianceChars)
        {
            if (!maxAllowedBotCount)
                break;

            if (tryLoginBot(charInfo))
                maxAllowedBotCount--;
        }

        // The start's draw is over: the target is reached, or no other character can log in.
        if (startDraw && (maxAllowedBotCount || currentBots.size() >= GetTargetBotCount()))
        {
            startDraw = false;
            uint32 ahead = 0;
            for (CoaLongAbsentRules::Share const& share : startShares)
                ahead += share.ahead;
            LOG_INFO("server.loading", "coa population: {} long-absent bots brought back at this start (away for {} days or "
                     "more), {} of them ahead of their turn", longAbsentBack, CoaLongAbsentRules::AfterSeconds / DAY, ahead);
        }

        // PHASE 4: An error is given if maxAllowedBotCount is still not reached
        if (maxAllowedBotCount)
        {
            if (missingBotsTimer == 0)
                missingBotsTimer = time(nullptr);

            if (time(nullptr) - missingBotsTimer >= 10)
            {
                int divisor = RandomPlayerbotFactory::CalculateAvailableCharsPerAccount();
                uint32 moreAccountsNeeded = (maxAllowedBotCount + divisor - 1) / divisor;
                LOG_ERROR("playerbots",
                          "Can't log-in all the requested bots. Try increasing RandomBotAccountCount in your conf file.\n"
                          "{} more accounts needed.", moreAccountsNeeded);
                missingBotsTimer = 0;    // Reset timer so error is not spammed every tick
            }
        }
        else
        {
            missingBotsTimer = 0;       // Reset timer if logins for this interval were successful
        }
    }
    else
    {
        missingBotsTimer = 0;           // Reset timer if there's enough bots
    }

    return currentBots.size();
}

void RandomPlayerbotMgr::LoadBattleMastersCache()
{
    BattleMastersCache.clear();
    BattleMasterSpawnIds.clear();

    LOG_INFO("playerbots", "Loading Battlemasters Cache...");

    QueryResult result = WorldDatabase.Query("SELECT `entry`,`bg_template` FROM `battlemaster_entry`");

    if (!result)
    {
        return;
    }

    std::vector<std::pair<uint32, uint32>> battleMasterEntries;
    do
    {
        Field* fields = result->Fetch();
        uint32 entry = fields[0].Get<uint32>();
        battleMasterEntries.emplace_back(entry, fields[1].Get<uint32>());
        BattleMasterSpawnIds.emplace(entry, 0);
    } while (result->NextRow());

    // Resolve every entry to its first spawn once; 0 marks entries with no static spawn.
    for (auto const& [spawnId, creatureData] : sObjectMgr->GetAllCreatureData())
    {
        auto spawnIt = BattleMasterSpawnIds.find(creatureData.id);
        if (spawnIt != BattleMasterSpawnIds.end() && !spawnIt->second)
            spawnIt->second = spawnId;
    }

    uint32 count = 0;

    for (auto const& [entry, bgTypeId] : battleMasterEntries)
    {
        ++count;

        CreatureTemplate const* bmaster = sObjectMgr->GetCreatureTemplate(entry);
        if (!bmaster)
            continue;

        // A faction the client data lacks: neutral.
        FactionTemplateEntry const* bmFaction = sFactionTemplateStore.LookupEntry(bmaster->faction);
        uint32 bmFactionId = bmFaction ? bmFaction->faction : 0;
        FactionEntry const* bmParentFaction = sFactionStore.LookupEntry(bmFactionId);
        uint32 bmParentTeam = bmParentFaction ? bmParentFaction->team : 0;
        TeamId bmTeam = TEAM_NEUTRAL;
        if (bmParentTeam == 891)
            bmTeam = TEAM_ALLIANCE;

        if (bmFactionId == 189)
            bmTeam = TEAM_ALLIANCE;

        if (bmParentTeam == 892)
            bmTeam = TEAM_HORDE;

        if (bmFactionId == 66)
            bmTeam = TEAM_HORDE;

        BattleMastersCache[bmTeam][BattlegroundTypeId(bgTypeId)].insert(
            BattleMastersCache[bmTeam][BattlegroundTypeId(bgTypeId)].end(), entry);
        LOG_DEBUG("playerbots", "Cached Battlemaster #{} for BG Type {} ({})", entry, bgTypeId,
                  bmTeam == TEAM_ALLIANCE ? "Alliance"
                  : bmTeam == TEAM_HORDE  ? "Horde"
                                          : "Neutral");
    }

    LOG_INFO("playerbots", ">> Loaded {} battlemaster entries", count);
}

std::vector<uint32> parseBrackets(std::string const& str)
{
    std::vector<uint32> brackets;
    std::stringstream ss(str);
    std::string item;

    while (std::getline(ss, item, ','))
    {
        brackets.push_back(static_cast<uint32>(std::stoi(item)));
    }

    return brackets;
}

// A rated solo queue entry (AscensionArenaQueue) is rated and holds one player: no rated team queues alone.
// Its 2v2 and 3v3 matches are played by two temporary teams, its 1v1 matches by personal teams. A party joined
// as a group with personal teams waits there as one entry too: the core files it with the solos, in the normal
// queues, where a rated arena team never goes.
enum class RatedSolo : uint8
{
    None,
    Waiting,
    Premade,
    Taken  // invited or in its match
};

static RatedSolo GetRatedSolo(Player* player, BattlegroundQueueTypeId queueTypeId, GroupQueueInfo* queued = nullptr)
{
    GroupQueueInfo ginfo;
    if (sBattlegroundMgr->GetBattlegroundQueue(queueTypeId).GetPlayerGroupInfoData(player->GetGUID(), &ginfo))
    {
        bool const premade = ginfo.Players.size() > 1 &&
                             (ginfo.GroupType == BG_QUEUE_NORMAL_ALLIANCE || ginfo.GroupType == BG_QUEUE_NORMAL_HORDE);
        if (!ginfo.IsRated || (ginfo.Players.size() != 1 && !premade))
            return RatedSolo::None;
        if (ginfo.IsInvitedToBGInstanceGUID)
            return RatedSolo::Taken;
        if (queued)
            *queued = ginfo;
        return premade ? RatedSolo::Premade : RatedSolo::Waiting;
    }

    Battleground* bg = player->GetBattleground();
    if (bg && bg->isArena() && bg->isRated() &&
        (bg->GetArenaType() == ARENA_TYPE_1v1 || bg->GetArenaTeamIdForTeam(TEAM_ALLIANCE) >= MAX_ARENA_TEAM_ID))
        return RatedSolo::Taken;
    return RatedSolo::None;
}

namespace
{
bool InPlayersGroup(Player* bot);
}

// Whether the random bots are in, for the battles of their own (CheckBgQueue) and the line about the regear
// (CoaReportWeightRegear). World thread.
static CoaArenaRules::BotsIn botsIn;

// A random bot leaves a battleground queue that will not start: 2 minutes after the last real player of that queue
// left it, or after 10 minutes in any case. Bots had filled a queue to 26/20 for a duo who then left it; the battle
// never started and the next players of that bracket waited behind them. Queues the bots fill on their own
// (RandomBotAutoJoinBG) keep them while no player is queued. A group of bots leaves too, each of them here in the same
// pass, as they joined together; one with a player in it waits for as long as the player wants.
static bool LeavesStuckBgQueue(Player* bot, BattlegroundQueueTypeId queueTypeId, BattlegroundInfo const& info)
{
    if (bot->InBattleground() || InPlayersGroup(bot))
        return false;
    BattlegroundQueue& queue = sBattlegroundMgr->GetBattlegroundQueue(queueTypeId);
    GroupQueueInfo ginfo;
    if (!queue.GetPlayerGroupInfoData(bot->GetGUID(), &ginfo) || ginfo.IsInvitedToBGInstanceGUID)
        return false;
    uint32 const waited = getMSTimeDiff(ginfo.JoinTime, GameTime::GetGameTimeMS().count());
    bool const noPlayer = (!sPlayerbotAIConfig.randomBotAutoJoinBG || CoaWorldBgSimReplacesAutoJoin()) &&
                          !(info.bgAlliancePlayerCount + info.bgHordePlayerCount);
    if (waited < (noPlayer ? 2 : 10) * MINUTE * IN_MILLISECONDS)
        return false;
    bot->RemoveBattlegroundQueueId(queueTypeId);
    queue.RemovePlayer(bot->GetGUID(), true);
    LOG_DEBUG("playerbots", "Bot {} left battleground queue {} after {} s ({})", bot->GetName(), uint32(queueTypeId),
              waited / IN_MILLISECONDS, noPlayer ? "no player queued" : "never started");
    return true;
}

void RandomPlayerbotMgr::CheckBgQueue()
{
    if (!BgCheckTimer)
    {
        BgCheckTimer = time(nullptr);
        return;  // Exit immediately after initializing the timer
    }

    if (time(nullptr) < BgCheckTimer)
    {
        return;  // No need to proceed if the current time is less than the timer
    }

    // Update the timer to the current time
    BgCheckTimer = time(nullptr);

    LOG_DEBUG("playerbots", "Checking BG Queue...");

    // Initialize Battleground Data (do not clear here)

    for (int bracket = BG_BRACKET_ID_FIRST; bracket < MAX_BATTLEGROUND_BRACKETS; ++bracket)
    {
        for (int queueType = BATTLEGROUND_QUEUE_AV; queueType < MAX_BATTLEGROUND_QUEUE_TYPES; ++queueType)
        {
            BattlegroundData[queueType][bracket] = BattlegroundInfo();
        }
    }

    ratedSoloWaiting.clear();
    ratedSoloPremades.clear();

    // Process real players and populate Battleground Data with player/queue count
    // Opens a queue for bots to join
    for (Player* player : players)
    {
        // Skip player if not currently in a queue
        if (!player->InBattlegroundQueue())
            continue;

        Battleground* bg = player->GetBattleground();
        if (bg && bg->GetStatus() == STATUS_WAIT_LEAVE)
            continue;

        TeamId teamId = player->GetTeamId();

        for (uint8 queueType = 0; queueType < PLAYER_MAX_BATTLEGROUND_QUEUES; ++queueType)
        {
            BattlegroundQueueTypeId queueTypeId = player->GetBattlegroundQueueTypeId(queueType);
            if (queueTypeId == BATTLEGROUND_QUEUE_NONE)
                continue;

            // Check if real player is able to create/join this queue
            BattlegroundTypeId bgTypeId = sBattlegroundMgr->BGTemplateId(queueTypeId);
            uint32 mapId = sBattlegroundMgr->GetBattlegroundTemplate(bgTypeId)->GetMapId();
            PvPDifficultyEntry const* pvpDiff = GetBattlegroundBracketByLevel(mapId, player->GetLevel());
            if (!pvpDiff)
                continue;

            // If player is allowed, populate the BattlegroundData with the appropriate level requirements
            BattlegroundBracketId bracketId = pvpDiff->GetBracketId();
            BattlegroundData[queueTypeId][bracketId].minLevel = pvpDiff->minLevel;
            BattlegroundData[queueTypeId][bracketId].maxLevel = pvpDiff->maxLevel;

            // Arena logic
            bool isRated = false;
            if (BattlegroundMgr::BGArenaType(queueTypeId))
            {
                // A rated solo player opens no queue for the rated teams of bots: they would wait for nothing.
                GroupQueueInfo queued;
                if (RatedSolo solo = GetRatedSolo(player, queueTypeId, &queued); solo != RatedSolo::None)
                {
                    BattlegroundInfo& info = BattlegroundData[queueTypeId][bracketId];
                    if (solo == RatedSolo::Waiting)
                    {
                        bool const healer = GetCoaRole(player) == CoaRole::Heal;
                        ++(healer ? info.ratedSoloPlayerHealers : info.ratedSoloPlayerDamage);
                        ratedSoloWaiting.push_back(
                            { player->GetGUID(), queued.JoinTime, queueTypeId, bracketId, healer, false });
                    }
                    // A party once, whichever of its real members is seen; its role read from the specs.
                    else if (solo == RatedSolo::Premade && !ratedSoloPremades.count(queued.ArenaTeamId))
                    {
                        uint32 healers = 0;
                        for (ObjectGuid const& guid : queued.Players)
                            if (Player* member = ObjectAccessor::FindPlayer(guid))
                                healers += GetCoaRole(member) == CoaRole::Heal ? 1 : 0;
                        ratedSoloPremades[queued.ArenaTeamId] = { queueTypeId, bracketId,
                                                                  uint32(queued.Players.size()), healers };
                        ratedSoloWaiting.push_back(
                            { *queued.Players.begin(), queued.JoinTime, queueTypeId, bracketId, healers > 0, true });
                    }
                    continue;
                }

                BattlegroundQueue& bgQueue = sBattlegroundMgr->GetBattlegroundQueue(queueTypeId);
                GroupQueueInfo ginfo;

                if (bgQueue.GetPlayerGroupInfoData(player->GetGUID(), &ginfo))
                {
                    isRated = ginfo.IsRated;
                }

                if (bgQueue.IsPlayerInvitedToRatedArena(player->GetGUID()) ||
                    (player->InArena() && bg && bg->isRated()))
                    isRated = true;

                if (isRated)
                    BattlegroundData[queueTypeId][bracketId].ratedArenaPlayerCount++;
                else
                    BattlegroundData[queueTypeId][bracketId].skirmishArenaPlayerCount++;
            }
            // BG Logic
            else
            {
                if (teamId == TEAM_ALLIANCE)
                {
                    BattlegroundData[queueTypeId][bracketId].bgAlliancePlayerCount++;
                    BattlegroundData[queueTypeId][bracketId].bgAllianceLevelSum += player->GetLevel();
                }
                else
                {
                    BattlegroundData[queueTypeId][bracketId].bgHordePlayerCount++;
                    BattlegroundData[queueTypeId][bracketId].bgHordeLevelSum += player->GetLevel();
                }

                // If a player has joined the BG, update the instance count in BattlegroundData (for consistency)
                if (player->InBattleground() && bg)
                {
                    std::vector<uint32>* instanceIds = nullptr;
                    uint32 instanceId = bg->GetInstanceID();

                    instanceIds = &BattlegroundData[queueTypeId][bracketId].bgInstances;
                    if (instanceIds &&
                        std::find(instanceIds->begin(), instanceIds->end(), instanceId) == instanceIds->end())
                        instanceIds->push_back(instanceId);

                    BattlegroundData[queueTypeId][bracketId].bgInstanceCount = instanceIds->size();
                }
            }

            if (!player->IsInvitedForBattlegroundInstance() && !player->InBattleground())
            {
                if (BattlegroundMgr::BGArenaType(queueTypeId))
                {
                    if (isRated)
                    {
                        BattlegroundData[queueTypeId][bracketId].activeRatedArenaQueue = 1;
                        BattlegroundData[queueTypeId][bracketId].ratedArenaPlayerWaits = true;
                    }
                    else
                        BattlegroundData[queueTypeId][bracketId].activeSkirmishArenaQueue = 1;
                }
                else
                {
                    BattlegroundData[queueTypeId][bracketId].activeBgQueue = 1;
                }
            }
        }
    }

    // A real player's battleground starts only once each faction holds its minimum in the core queue:
    // "21/20" was announced for a random battleground that never started, the 21 almost all of one
    // faction (jealous-sound #5826). What each faction still lacks is read from the queue itself.
    for (int bracket = BG_BRACKET_ID_FIRST; bracket < MAX_BATTLEGROUND_BRACKETS; ++bracket)
    {
        for (int queueType = BATTLEGROUND_QUEUE_AV; queueType < MAX_BATTLEGROUND_QUEUE_TYPES; ++queueType)
        {
            BattlegroundInfo& info = BattlegroundData[queueType][bracket];
            if (!info.activeBgQueue || !(info.bgAlliancePlayerCount + info.bgHordePlayerCount) ||
                BattlegroundMgr::BGArenaType(BattlegroundQueueTypeId(queueType)))
                continue;

            Battleground* bg =
                sBattlegroundMgr->GetBattlegroundTemplate(BattlegroundMgr::BGTemplateId(BattlegroundQueueTypeId(queueType)));
            PvPDifficultyEntry const* bracketEntry =
                bg ? GetBattlegroundBracketById(bg->GetMapId(), BattlegroundBracketId(bracket)) : nullptr;
            if (!bracketEntry)
                continue;

            uint32 const needed = GetMinPlayersPerTeam(bg, bracketEntry);
            BattlegroundQueue& queue = sBattlegroundMgr->GetBattlegroundQueue(BattlegroundQueueTypeId(queueType));
            uint32 const alliance = queue.GetPlayersCountInGroupsQueue(BattlegroundBracketId(bracket), BG_QUEUE_NORMAL_ALLIANCE);
            uint32 const horde = queue.GetPlayersCountInGroupsQueue(BattlegroundBracketId(bracket), BG_QUEUE_NORMAL_HORDE);
            info.bgAllianceMissing = needed > alliance ? needed - alliance : 0;
            info.bgHordeMissing = needed > horde ? needed - horde : 0;
            if (info.bgAllianceMissing || info.bgHordeMissing)
                LOG_DEBUG("playerbots", "BG queue {} bracket {}: {} Alliance and {} Horde queued, {} each needed",
                          queueType, bracket, alliance, horde, needed);
        }
    }

    // Process player bots
    for (auto& [guid, bot] : playerBots)
    {
        if (!bot || !bot->InBattlegroundQueue() || !bot->IsInWorld() || !IsRandomBot(bot))
            continue;

        Battleground* bg = bot->GetBattleground();
        if (bg && bg->GetStatus() == STATUS_WAIT_LEAVE)
            continue;

        TeamId teamId = bot->GetTeamId();

        for (uint8 queueType = 0; queueType < PLAYER_MAX_BATTLEGROUND_QUEUES; ++queueType)
        {
            BattlegroundQueueTypeId queueTypeId = bot->GetBattlegroundQueueTypeId(queueType);
            if (queueTypeId == BATTLEGROUND_QUEUE_NONE)
                continue;

            BattlegroundTypeId bgTypeId = sBattlegroundMgr->BGTemplateId(queueTypeId);
            uint32 mapId = sBattlegroundMgr->GetBattlegroundTemplate(bgTypeId)->GetMapId();
            PvPDifficultyEntry const* pvpDiff = GetBattlegroundBracketByLevel(mapId, bot->GetLevel());
            if (!pvpDiff)
                continue;

            BattlegroundBracketId bracketId = pvpDiff->GetBracketId();
            BattlegroundData[queueTypeId][bracketId].minLevel = pvpDiff->minLevel;
            BattlegroundData[queueTypeId][bracketId].maxLevel = pvpDiff->maxLevel;

            if (BattlegroundMgr::BGArenaType(queueTypeId))
            {
                // Bots of the rated solo queues are counted apart, their matches with them.
                if (RatedSolo solo = GetRatedSolo(bot, queueTypeId); solo != RatedSolo::None)
                {
                    BattlegroundInfo& info = BattlegroundData[queueTypeId][bracketId];
                    // A bot in the party of a real player is counted with that party.
                    if (solo == RatedSolo::Waiting)
                        ++(GetCoaRole(bot) == CoaRole::Heal ? info.ratedSoloBotHealers : info.ratedSoloBotDamage);
                    continue;
                }

                bool isRated = false;
                BattlegroundQueue& bgQueue = sBattlegroundMgr->GetBattlegroundQueue(queueTypeId);
                GroupQueueInfo ginfo;

                if (bgQueue.GetPlayerGroupInfoData(guid, &ginfo))
                {
                    isRated = ginfo.IsRated;
                }

                if (bgQueue.IsPlayerInvitedToRatedArena(guid) || (bot->InArena() && bg && bg->isRated()))
                    isRated = true;

                if (isRated)
                    BattlegroundData[queueTypeId][bracketId].ratedArenaBotCount++;
                else
                    BattlegroundData[queueTypeId][bracketId].skirmishArenaBotCount++;
            }
            else
            {
                if (LeavesStuckBgQueue(bot, queueTypeId, BattlegroundData[queueTypeId][bracketId]))
                    continue;
                if (teamId == TEAM_ALLIANCE)
                {
                    BattlegroundData[queueTypeId][bracketId].bgAllianceBotCount++;
                    BattlegroundData[queueTypeId][bracketId].bgAllianceLevelSum += bot->GetLevel();
                }
                else
                {
                    BattlegroundData[queueTypeId][bracketId].bgHordeBotCount++;
                    BattlegroundData[queueTypeId][bracketId].bgHordeLevelSum += bot->GetLevel();
                }
            }

            if (bot->InBattleground() && bg)
            {
                std::vector<uint32>* instanceIds = nullptr;
                uint32 instanceId = bg->GetInstanceID();
                bool isArena = false;
                bool isRated = false;

                // Arena logic
                if (bot->InArena())
                {
                    isArena = true;
                    if (bg->isRated())
                    {
                        isRated = true;
                        instanceIds = &BattlegroundData[queueTypeId][bracketId].ratedArenaInstances;
                    }
                    else
                    {
                        instanceIds = &BattlegroundData[queueTypeId][bracketId].skirmishArenaInstances;
                    }
                }
                // BG Logic
                else
                {
                    instanceIds = &BattlegroundData[queueTypeId][bracketId].bgInstances;
                }

                if (instanceIds &&
                    std::find(instanceIds->begin(), instanceIds->end(), instanceId) == instanceIds->end())
                    instanceIds->push_back(instanceId);

                if (isArena)
                {
                    if (isRated)
                        BattlegroundData[queueTypeId][bracketId].ratedArenaInstanceCount = instanceIds->size();
                    else
                        BattlegroundData[queueTypeId][bracketId].skirmishArenaInstanceCount = instanceIds->size();
                }
                else
                {
                    BattlegroundData[queueTypeId][bracketId].bgInstanceCount = instanceIds->size();
                }
            }
        }
    }

    if (sPlayerbotAIConfig.coaRatedSoloQueue)
        CountRatedSoloNeeds();

    // If enabled, wait for the bots to have logged in before queueing for arenas and battlegrounds
    // (CoaArenaRules::BotsIn). Never for all of them: a few are always logging out and in again.
    bool const botsAreIn = botsIn.Update(playerBots.size(), GetMaxAllowedBotCount(), time(nullptr));
    static bool saidIn = false;
    if (botsAreIn != saidIn && sPlayerbotAIConfig.randomBotAutoJoinBG)
    {
        saidIn = botsAreIn;
        if (botsAreIn)
            LOG_INFO("server.loading", "coa battles: {} of {} bots are in, arenas and battlegrounds of their own may start",
                     playerBots.size(), GetMaxAllowedBotCount());
        else
            LOG_INFO("server.loading", "coa battles: only {} of {} bots are in, no new arena or battleground of their own "
                     "until they are back", playerBots.size(), GetMaxAllowedBotCount());
    }
    // CoA World (BgSim.ReplaceAutoJoin, default 1): no battle of bots only; the bots fill real players' queues.
    bool const ownBattles = sPlayerbotAIConfig.randomBotAutoJoinBG && !CoaWorldBgSimReplacesAutoJoin() && botsAreIn;
    static CoaArenaRules::Quiet quiet;
    uint32 seconds = 0;
    if (!ownBattles)
    {
        quiet.Update(false, 0, time(nullptr), seconds);  // a pause is not counted as a time without a match
        CoaArenaPairing::SetMatches(0, 0, 0);
    }
    if (ownBattles)
    {
        uint32 const randomBotAutoJoinArenaBracket = CoaArenaPairing::Bracket();
        uint32 randomBotAutoJoinBGRatedArena2v2Count = sPlayerbotAIConfig.randomBotAutoJoinBGRatedArena2v2Count;
        uint32 randomBotAutoJoinBGRatedArena3v3Count = sPlayerbotAIConfig.randomBotAutoJoinBGRatedArena3v3Count;
        uint32 randomBotAutoJoinBGRatedArena5v5Count = sPlayerbotAIConfig.randomBotAutoJoinBGRatedArena5v5Count;

        uint32 randomBotAutoJoinBGICCount = sPlayerbotAIConfig.randomBotAutoJoinBGICCount;
        uint32 randomBotAutoJoinBGEYCount = sPlayerbotAIConfig.randomBotAutoJoinBGEYCount;
        uint32 randomBotAutoJoinBGAVCount = sPlayerbotAIConfig.randomBotAutoJoinBGAVCount;
        uint32 randomBotAutoJoinBGABCount = sPlayerbotAIConfig.randomBotAutoJoinBGABCount;
        uint32 randomBotAutoJoinBGWSCount = sPlayerbotAIConfig.randomBotAutoJoinBGWSCount;

        std::vector<uint32> icBrackets = parseBrackets(sPlayerbotAIConfig.randomBotAutoJoinICBrackets);
        std::vector<uint32> eyBrackets = parseBrackets(sPlayerbotAIConfig.randomBotAutoJoinEYBrackets);
        std::vector<uint32> avBrackets = parseBrackets(sPlayerbotAIConfig.randomBotAutoJoinAVBrackets);
        std::vector<uint32> abBrackets = parseBrackets(sPlayerbotAIConfig.randomBotAutoJoinABBrackets);
        std::vector<uint32> wsBrackets = parseBrackets(sPlayerbotAIConfig.randomBotAutoJoinWSBrackets);

        // Check both bgInstanceCount / bgInstances.size
        // to help counter against potentional inconsistencies
        auto updateBGInstanceCount = [&](uint32 queueType, std::vector<uint32> brackets, uint32 minCount)
        {
            for (uint32 bracket : brackets)
            {
                if (BattlegroundData[queueType][bracket].activeBgQueue == 0 &&
                    BattlegroundData[queueType][bracket].bgInstanceCount < minCount &&
                    BattlegroundData[queueType][bracket].bgInstances.size() < minCount)
                    BattlegroundData[queueType][bracket].activeBgQueue = 1;
            }
        };

        auto updateRatedArenaInstanceCount = [&](uint32 queueType, uint32 bracket, uint32 minCount)
        {
            BattlegroundInfo& info = BattlegroundData[queueType][bracket];
            uint32 const running = std::max<uint32>(info.ratedArenaInstanceCount, info.ratedArenaInstances.size());
            info.activeRatedArenaQueue = CoaArenaRules::Waiting(minCount, running, info.activeRatedArenaQueue > 0);
        };

        // Update battleground instance counts
        updateBGInstanceCount(BATTLEGROUND_QUEUE_IC, icBrackets, randomBotAutoJoinBGICCount);
        updateBGInstanceCount(BATTLEGROUND_QUEUE_AV, avBrackets, randomBotAutoJoinBGAVCount);
        updateBGInstanceCount(BATTLEGROUND_QUEUE_AB, abBrackets, randomBotAutoJoinBGABCount);
        updateBGInstanceCount(BATTLEGROUND_QUEUE_WS, wsBrackets, randomBotAutoJoinBGWSCount);

        // Akhen City Ruins, then the Eye of the Storm, where enough bots of the bracket are left for them.
        std::vector<std::array<uint32, 3>> planned;  // lowest and highest level, places a side
        auto rangeOf = [](Battleground* bg, uint32 bracket) -> PvPDifficultyEntry const*
        { return bg ? GetBattlegroundBracketById(bg->GetMapId(), BattlegroundBracketId(bracket)) : nullptr; };
        auto plan = [&](BattlegroundQueueTypeId queueType, std::vector<uint32> const& brackets, uint32 count)
        {
            Battleground* bg = sBattlegroundMgr->GetBattlegroundTemplate(BattlegroundMgr::BGTemplateId(queueType));
            for (uint32 bracket : brackets)
                if (PvPDifficultyEntry const* range = rangeOf(bg, bracket); range && count)
                    planned.push_back({range->minLevel, range->maxLevel, bg->GetMaxPlayersPerTeam() * count});
        };
        // The rated arenas: a share of the bots of their bracket of their own, not taken from the battlegrounds.
        CoaArenaRules::Matches const asked{randomBotAutoJoinBGRatedArena2v2Count, randomBotAutoJoinBGRatedArena3v3Count};
        CoaArenaRules::Matches arenas = asked;
        if (PvPDifficultyEntry const* range =
                rangeOf(sBattlegroundMgr->GetBattlegroundTemplate(BattlegroundMgr::BGTemplateId(BATTLEGROUND_QUEUE_2v2)),
                        randomBotAutoJoinArenaBracket))
        {
            uint32 bots = 0;
            for (auto const& entry : playerBots)
                if (Player* bot = entry.second; bot && bot->IsInWorld() && bot->GetLevel() >= range->minLevel &&
                                                bot->GetLevel() <= range->maxLevel && IsRandomBot(bot))
                    ++bots;
            arenas = CoaArenaRules::Share(asked, bots, sPlayerbotAIConfig.randomBotAutoJoinBGMaxSharePct);
            // No more than there are teams for.
            arenas.two = std::min(arenas.two, RandomPlayerbotFactory::ArenaTeamShare(ARENA_TYPE_2v2) / 2);
            arenas.three = std::min(arenas.three, RandomPlayerbotFactory::ArenaTeamShare(ARENA_TYPE_3v3) / 2);

            static CoaArenaRules::Matches said;
            static bool saidOnce = false;
            if (!saidOnce || !(said == arenas))
                LOG_INFO("server.loading", "coa arenas: {} 2v2 and {} 3v3 of {} and {} kept going between bots, {} bots "
                         "online of levels {} to {}", arenas.two, arenas.three, asked.two, asked.three, bots,
                         range->minLevel, range->maxLevel);
            said = arenas;
            saidOnce = true;
        }
        CoaArenaPairing::SetMatches(arenas.two, arenas.three, randomBotAutoJoinBGRatedArena5v5Count);
        if (!CoaArenaPairing::Enabled())
        {
            updateRatedArenaInstanceCount(BATTLEGROUND_QUEUE_2v2, randomBotAutoJoinArenaBracket, arenas.two);
            updateRatedArenaInstanceCount(BATTLEGROUND_QUEUE_3v3, randomBotAutoJoinArenaBracket, arenas.three);
            updateRatedArenaInstanceCount(BATTLEGROUND_QUEUE_5v5, randomBotAutoJoinArenaBracket,
                                          randomBotAutoJoinBGRatedArena5v5Count);
        }

        // The matches stopped, or back: written, as nothing else shows it.
        BattlegroundInfo const& twos = BattlegroundData[BATTLEGROUND_QUEUE_2v2][randomBotAutoJoinArenaBracket];
        BattlegroundInfo const& threes = BattlegroundData[BATTLEGROUND_QUEUE_3v3][randomBotAutoJoinArenaBracket];
        CoaArenaRules::Quiet::Says const says = quiet.Update(
            arenas.two + arenas.three != 0, twos.ratedArenaInstanceCount + threes.ratedArenaInstanceCount, time(nullptr),
            seconds);
        if (says == CoaArenaRules::Quiet::Says::Stopped)
        {
            uint32 inBattlegrounds = 0;
            for (auto const& entry : playerBots)
                if (Player* bot = entry.second; bot && bot->IsInWorld() && bot->InBattleground() && !bot->InArena() &&
                                                bot->GetLevel() >= RandomPlayerbotFactory::ArenaTeamMinLevel())
                    ++inBattlegrounds;
            LOG_INFO("server.loading", "coa arenas: no rated match for {} min: {} bots queued for 2v2 and {} for 3v3, {} "
                     "of the arena level in battlegrounds", seconds / MINUTE, twos.ratedArenaBotCount,
                     threes.ratedArenaBotCount, inBattlegrounds);
        }
        else if (says == CoaArenaRules::Quiet::Says::Back)
            LOG_INFO("server.loading", "coa arenas: rated matches are back after {} min", seconds / MINUTE);

        plan(BATTLEGROUND_QUEUE_IC, icBrackets, randomBotAutoJoinBGICCount);
        plan(BATTLEGROUND_QUEUE_AV, avBrackets, randomBotAutoJoinBGAVCount);
        plan(BATTLEGROUND_QUEUE_AB, abBrackets, randomBotAutoJoinBGABCount);
        plan(BATTLEGROUND_QUEUE_WS, wsBrackets, randomBotAutoJoinBGWSCount);
        auto openIfRoom = [&](BattlegroundQueueTypeId queueType, std::vector<uint32> const& brackets, uint32 count)
        {
            Battleground* bg = queueType == BATTLEGROUND_QUEUE_NONE
                                   ? nullptr
                                   : sBattlegroundMgr->GetBattlegroundTemplate(BattlegroundMgr::BGTemplateId(queueType));
            if (!bg || !count)
                return;
            for (uint32 bracket : brackets)
            {
                PvPDifficultyEntry const* range = rangeOf(bg, bracket);
                if (!range)
                    continue;
                uint32 alliance = 0;
                uint32 horde = 0;
                for (auto const& entry : playerBots)
                    if (Player* bot = entry.second; bot && bot->IsInWorld() && bot->GetLevel() >= range->minLevel &&
                                                    bot->GetLevel() <= range->maxLevel && IsRandomBot(bot))
                        ++(bot->GetTeamId() == TEAM_ALLIANCE ? alliance : horde);
                uint32 taken = 0;
                for (std::array<uint32, 3> const& other : planned)
                    if (other[0] <= range->maxLevel && other[1] >= range->minLevel)
                        taken += other[2];
                static std::map<std::pair<uint32, uint32>, bool> open;  // said each time one closes, never each pass
                auto const [state, first] = open.try_emplace({uint32(queueType), bracket}, false);
                uint32 limit = CoaBgAutoJoinRules::LimitFor(count, sPlayerbotAIConfig.randomBotAutoJoinBGMaxSharePct);
                if (state->second)
                    limit = CoaBgAutoJoinRules::LimitWhenOpen(limit);
                bool const fits =
                    CoaBgAutoJoinRules::Fits(alliance, horde, taken, bg->GetMaxPlayersPerTeam(), count, limit);
                bool const closes = !fits && (first || state->second);
                state->second = fits;
                if (!fits)
                {
                    if (closes)
                        LOG_INFO("server.loading", "coa battlegrounds: {} not opened for levels {} to {}: only {} bots online "
                                 "on the smaller side, needs {}; set AiPlayerbot.RandomBotAutoJoinBGMaxSharePct = 0 to "
                                 "force it", bg->GetName(), range->minLevel, range->maxLevel, std::min(alliance, horde),
                                 // To open again, not to have stayed open.
                                 CoaBgAutoJoinRules::Needed(taken, bg->GetMaxPlayersPerTeam(), count,
                                                            CoaBgAutoJoinRules::LimitFor(
                                                                count, sPlayerbotAIConfig.randomBotAutoJoinBGMaxSharePct)));
                    continue;
                }
                updateBGInstanceCount(queueType, {bracket}, count);
                planned.push_back({range->minLevel, range->maxLevel, bg->GetMaxPlayersPerTeam() * count});
            }
        };
        openIfRoom(CoaAkhenQueue(), parseBrackets(sPlayerbotAIConfig.randomBotAutoJoinAkhenBrackets),
                   sPlayerbotAIConfig.randomBotAutoJoinBGAkhenCount);
        openIfRoom(BATTLEGROUND_QUEUE_EY, eyBrackets, randomBotAutoJoinBGEYCount);
    }

    LogBattlegroundInfo();
}

// Bots for the rated solo queues a real player waits in, just enough to complete matches. A 1v1 pairs any two.
// A 2v2 or 3v3 lineup (AscensionArenaQueue::ComposeLineup) holds either one healer and damage dealers per side,
// or damage dealers only, and never leaves a waiting healer the only one of a match: each pair of real healers
// gets damage dealers, the real damage dealers left over fill matches of their own.
//
// The role of a real player is read from their spec, the core keeping the one they queued with. One who waited
// AiPlayerbot.CoaRatedSoloRoleFallback seconds with bots and no match is given one bot of the other role, once
// per wait; the bots no lineup needs are counted as surplus, to leave after their usual wait. A party too: the
// core takes the role its members last queued with, or damage, so a party read as holding a healer by its specs
// may meet a healer bot it cannot play against (each side has a healer or neither does).
void RandomPlayerbotMgr::CountRatedSoloNeeds()
{
    std::unordered_map<ObjectGuid, std::pair<uint32, bool>> fallbacks;
    uint32 const now = GameTime::GetGameTimeMS().count();
    uint32 const fallbackAfter = sPlayerbotAIConfig.coaRatedSoloRoleFallback * IN_MILLISECONDS;
    for (RatedSoloWait const& wait : ratedSoloWaiting)
    {
        uint8 const arenaType = BattlegroundMgr::BGArenaType(BattlegroundQueueTypeId(wait.queueTypeId));
        if (arenaType == ARENA_TYPE_1v1)
            continue;

        BattlegroundInfo& info = BattlegroundData[wait.queueTypeId][wait.bracketId];
        auto const sent = ratedSoloFallbacks.find(wait.guid);
        if (sent != ratedSoloFallbacks.end() && sent->second.first == wait.joinTime)
            fallbacks[wait.guid] = sent->second;
        else if (fallbackAfter && info.ratedSoloBotHealers + info.ratedSoloBotDamage &&
                 getMSTimeDiff(wait.joinTime, now) > fallbackAfter)
        {
            fallbacks[wait.guid] = { wait.joinTime, !wait.healer };
            Player* waiting = ObjectAccessor::FindPlayer(wait.guid);
            LOG_INFO("playerbots", "Rated solo {}v{}: {}{} still waits, read as {}: one {} bot more", uint32(arenaType),
                     uint32(arenaType), wait.party ? "the party of " : "player ",
                     waiting ? waiting->GetName() : wait.guid.ToString(),
                     wait.party ? (wait.healer ? "with a healer" : "without a healer") : (wait.healer ? "healer" : "damage"),
                     wait.healer ? "damage" : "healer");
        }
        else
            continue;

        ++(fallbacks[wait.guid].second ? info.ratedSoloFallbackHealers : info.ratedSoloFallbackDamage);
    }
    ratedSoloFallbacks.swap(fallbacks);

    // A party plays on one side (AscensionArenaQueue::ComposeLineup): damage dealers complete it, and the other
    // side is a full team, with a healer when the party has one, as each side has a healer or neither does.
    for (auto const& [teamId, premade] : ratedSoloPremades)
    {
        BattlegroundInfo& info = BattlegroundData[premade.queueTypeId][premade.bracketId];
        uint8 const arenaType = BattlegroundMgr::BGArenaType(BattlegroundQueueTypeId(premade.queueTypeId));
        uint32 const teamSize = sBattlegroundMgr->isArenaTesting() ? 1 : arenaType;
        if (premade.players > teamSize)
            continue;

        uint32 const opposingHealers = premade.healers ? 1 : 0;
        ++info.ratedSoloPremades;
        info.ratedSoloPremadeHealerSlots += opposingHealers;
        info.ratedSoloPremadeDamageSlots += teamSize - premade.players + teamSize - opposingHealers;
    }

    for (int bracket = BG_BRACKET_ID_FIRST; bracket < MAX_BATTLEGROUND_BRACKETS; ++bracket)
    {
        for (BattlegroundQueueTypeId queueTypeId : { BATTLEGROUND_QUEUE_1v1, BATTLEGROUND_QUEUE_2v2, BATTLEGROUND_QUEUE_3v3 })
        {
            BattlegroundInfo& info = BattlegroundData[queueTypeId][bracket];
            uint32 const realHealers = info.ratedSoloPlayerHealers;
            uint32 const realDamage = info.ratedSoloPlayerDamage;

            uint8 const arenaType = BattlegroundMgr::BGArenaType(queueTypeId);
            if (arenaType == ARENA_TYPE_1v1)
            {
                uint32 const real = realHealers + realDamage;
                uint32 const bots = info.ratedSoloBotHealers + info.ratedSoloBotDamage;
                info.ratedSoloDamageNeeded = real ? (real + bots) % 2 : 0;
                info.ratedSoloDamageSurplus = bots - std::min(bots, real % 2);
            }
            else
            {
                // Real solos take the slots the parties leave first; the others play matches of solos.
                uint32 const premadeHealers = info.ratedSoloPremadeHealerSlots;
                uint32 const premadeDamage = info.ratedSoloPremadeDamageSlots;
                uint32 const soloHealers = realHealers - std::min(realHealers, premadeHealers);
                uint32 const soloDamage = realDamage - std::min(realDamage, premadeDamage);
                uint32 const teamSize = sBattlegroundMgr->isArenaTesting() ? 1 : arenaType;
                uint32 const healerMatches = (soloHealers + 1) / 2;
                uint32 const healerMatchDamage = healerMatches * (2 * teamSize - 2);
                uint32 const damageLeft = soloDamage > healerMatchDamage ? soloDamage - healerMatchDamage : 0;
                uint32 const damageMatches = (damageLeft + 2 * teamSize - 1) / (2 * teamSize);
                uint32 const healers = premadeHealers + 2 * healerMatches + info.ratedSoloFallbackHealers;
                uint32 const damage =
                    premadeDamage + healerMatchDamage + damageMatches * 2 * teamSize + info.ratedSoloFallbackDamage;
                uint32 const haveHealers = realHealers + info.ratedSoloBotHealers;
                uint32 const haveDamage = realDamage + info.ratedSoloBotDamage;
                info.ratedSoloHealersNeeded = healers > haveHealers ? healers - haveHealers : 0;
                info.ratedSoloDamageNeeded = damage > haveDamage ? damage - haveDamage : 0;
                uint32 const botHealers = healers > realHealers ? healers - realHealers : 0;
                uint32 const botDamage = damage > realDamage ? damage - realDamage : 0;
                info.ratedSoloHealersSurplus =
                    info.ratedSoloBotHealers > botHealers ? info.ratedSoloBotHealers - botHealers : 0;
                info.ratedSoloDamageSurplus = info.ratedSoloBotDamage > botDamage ? info.ratedSoloBotDamage - botDamage : 0;
            }

            // Where a real player waits: what the bots are counted on, when it changes and every 2 minutes.
            if (realHealers + realDamage + info.ratedSoloPremades)
            {
                std::string const line = Acore::StringFormat(
                    "Rated solo {}v{} {}-{}: players {} healers {} damage, {} parties; bots queued {} healers {} damage; "
                    "needed {} healers {} damage; surplus {} healers {} damage; extra for roles {} healers {} damage",
                    uint32(arenaType), uint32(arenaType), info.minLevel, info.maxLevel, realHealers, realDamage,
                    info.ratedSoloPremades, info.ratedSoloBotHealers, info.ratedSoloBotDamage,
                    info.ratedSoloHealersNeeded, info.ratedSoloDamageNeeded, info.ratedSoloHealersSurplus,
                    info.ratedSoloDamageSurplus, info.ratedSoloFallbackHealers, info.ratedSoloFallbackDamage);
                auto& logged = ratedSoloNeedsLogged[uint32(queueTypeId) * MAX_BATTLEGROUND_BRACKETS + bracket];
                time_t const at = time(nullptr);
                if (logged.second != line || at - logged.first >= 120)
                {
                    LOG_INFO("playerbots", "{}", line);
                    logged = { at, line };
                }
            }
        }
    }
}

void RandomPlayerbotMgr::LogBattlegroundInfo()
{
    for (auto const& queueTypePair : BattlegroundData)
    {
        uint8 queueType = queueTypePair.first;

        BattlegroundQueueTypeId queueTypeId = BattlegroundQueueTypeId(queueType);

        if (uint8 type = BattlegroundMgr::BGArenaType(queueTypeId))
        {
            for (auto const& bracketIdPair : queueTypePair.second)
            {
                auto& bgInfo = bracketIdPair.second;
                if (bgInfo.minLevel == 0)
                    continue;
                LOG_INFO("playerbots",
                         "ARENA:{} {}: Player (Skirmish:{}, Rated:{}) Bots (Skirmish:{}, Rated:{}) Total (Skirmish:{} "
                         "Rated:{}), Instances (Skirmish:{} Rated:{})",
                         type == ARENA_TYPE_2v2   ? "2v2"
                         : type == ARENA_TYPE_3v3 ? "3v3"
                                                  : "5v5",
                         std::to_string(bgInfo.minLevel) + "-" + std::to_string(bgInfo.maxLevel),
                         bgInfo.skirmishArenaPlayerCount, bgInfo.ratedArenaPlayerCount, bgInfo.skirmishArenaBotCount,
                         bgInfo.ratedArenaBotCount, bgInfo.skirmishArenaPlayerCount + bgInfo.skirmishArenaBotCount,
                         bgInfo.ratedArenaPlayerCount + bgInfo.ratedArenaBotCount, bgInfo.skirmishArenaInstanceCount,
                         bgInfo.ratedArenaInstanceCount);
            }
            continue;
        }

        BattlegroundTypeId bgTypeId = BattlegroundMgr::BGTemplateId(queueTypeId);
        std::string _bgType;
        switch (bgTypeId)
        {
            case BATTLEGROUND_AV:
                _bgType = "AV";
                break;
            case BATTLEGROUND_WS:
                _bgType = "WSG";
                break;
            case BATTLEGROUND_AB:
                _bgType = "AB";
                break;
            case BATTLEGROUND_EY:
                _bgType = "EotS";
                break;
            case BATTLEGROUND_RB:
                _bgType = "Random";
                break;
            case BATTLEGROUND_SA:
                _bgType = "SotA";
                break;
            case BATTLEGROUND_IC:
                _bgType = "IoC";
                break;
            default:
                _bgType = "Other";
                break;
        }

        for (auto const& bracketIdPair : queueTypePair.second)
        {
            auto& bgInfo = bracketIdPair.second;
            if (bgInfo.minLevel == 0)
                continue;

            LOG_INFO("playerbots",
                     "BG:{} {}: Player ({}:{}) Bot ({}:{}) Total (A:{} H:{}), Instances {}, Active Queue: {}", _bgType,
                     std::to_string(bgInfo.minLevel) + "-" + std::to_string(bgInfo.maxLevel),
                     bgInfo.bgAlliancePlayerCount, bgInfo.bgHordePlayerCount, bgInfo.bgAllianceBotCount,
                     bgInfo.bgHordeBotCount, bgInfo.bgAlliancePlayerCount + bgInfo.bgAllianceBotCount,
                     bgInfo.bgHordePlayerCount + bgInfo.bgHordeBotCount, bgInfo.bgInstanceCount, bgInfo.activeBgQueue);
        }
    }
    LOG_DEBUG("playerbots", "BG Queue check finished");
}

void RandomPlayerbotMgr::CheckLfgQueue()
{
    if (!LfgCheckTimer || time(nullptr) > (LfgCheckTimer + 30))
        LfgCheckTimer = time(nullptr);

    LOG_DEBUG("playerbots", "Checking LFG Queue...");

    // Clear LFG list
    LfgDungeons[TEAM_ALLIANCE].clear();
    LfgDungeons[TEAM_HORDE].clear();
    std::map<TeamId, std::map<uint32, std::pair<uint8, uint8>>> playerLevels;
    std::map<TeamId, std::map<uint32, time_t>> playerWaited;
    std::unordered_map<ObjectGuid, time_t> queuedSince;
    time_t const lfgNow = time(nullptr);
    bool needTankOrHeal[2] = {false, false};
    bool needTank[2] = {false, false};
    bool needHeal[2] = {false, false};
    uint32 partiesWithoutTank[2] = {0, 0};
    uint32 partiesWithoutHeal[2] = {0, 0};
    std::unordered_set<ObjectGuid> countedParties;

    for (std::vector<Player*>::iterator i = players.begin(); i != players.end(); ++i)
    {
        Player* player = *i;
        if (!player || !player->IsInWorld())
            continue;

        Group* group = player->GetGroup();
        ObjectGuid guid = group ? group->GetGUID() : player->GetGUID();

        lfg::LfgState gState = sLFGMgr->GetState(guid);
        if (gState != lfg::LFG_STATE_NONE && gState < lfg::LFG_STATE_DUNGEON)
        {
            auto const since = lfgQueuedSince.find(player->GetGUID());
            time_t const queuedAt = since != lfgQueuedSince.end() ? since->second : lfgNow;
            queuedSince[player->GetGUID()] = queuedAt;
            lfg::LfgDungeonSet const& dList = sLFGMgr->GetSelectedDungeons(player->GetGUID());
            for (lfg::LfgDungeonSet::const_iterator itr = dList.begin(); itr != dList.end(); ++itr)
            {
                lfg::LFGDungeonData const* dungeon = sLFGMgr->GetLFGDungeon(*itr);
                if (!dungeon)
                    continue;

                LfgDungeons[player->GetTeamId()].push_back(dungeon->id);
                uint8 const level = player->GetLevel();
                auto [levels, added] = playerLevels[player->GetTeamId()].try_emplace(dungeon->id, level, level);
                if (!added)
                {
                    levels->second.first = std::min(levels->second.first, level);
                    levels->second.second = std::max(levels->second.second, level);
                }
                time_t& waited = playerWaited[player->GetTeamId()][dungeon->id];
                waited = std::max(waited, lfgNow - queuedAt);
            }

            if (!sPlayerbotAIConfig.coaLfgMissingRoles)
            {
                uint8 roles = sLFGMgr->GetRoles(player->GetGUID());
                if (!(roles & lfg::PLAYER_ROLE_TANK) || !(roles & lfg::PLAYER_ROLE_HEALER))
                    needTankOrHeal[player->GetTeamId()] = true;
                needTank[player->GetTeamId()] |= !(roles & lfg::PLAYER_ROLE_TANK);
                needHeal[player->GetTeamId()] |= !(roles & lfg::PLAYER_ROLE_HEALER);
                continue;
            }

            if (!countedParties.insert(guid).second)
                continue;

            uint8 partyRoles = 0;
            if (group)
            {
                for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                    if (Player* member = ref->GetSource())
                        partyRoles |= sLFGMgr->GetRoles(member->GetGUID());
            }
            else
                partyRoles = sLFGMgr->GetRoles(player->GetGUID());

            if (!(partyRoles & lfg::PLAYER_ROLE_TANK))
                ++partiesWithoutTank[player->GetTeamId()];
            if (!(partyRoles & lfg::PLAYER_ROLE_HEALER))
                ++partiesWithoutHeal[player->GetTeamId()];
        }
    }

    if (sPlayerbotAIConfig.coaLfgMissingRoles &&
        (partiesWithoutTank[TEAM_ALLIANCE] + partiesWithoutTank[TEAM_HORDE] + partiesWithoutHeal[TEAM_ALLIANCE] +
         partiesWithoutHeal[TEAM_HORDE]) > 0)
    {
        uint32 queuedTanks[2] = {0, 0};
        uint32 queuedHeals[2] = {0, 0};
        for (auto itr = GetPlayerBotsBegin(); itr != GetPlayerBotsEnd(); ++itr)
        {
            Player* bot = itr->second;
            if (!bot || !bot->IsInWorld() || bot->GetGroup() ||
                sLFGMgr->GetState(bot->GetGUID()) != lfg::LFG_STATE_QUEUED)
                continue;

            uint8 roles = sLFGMgr->GetRoles(bot->GetGUID());
            if (roles & lfg::PLAYER_ROLE_TANK)
                ++queuedTanks[bot->GetTeamId()];
            if (roles & lfg::PLAYER_ROLE_HEALER)
                ++queuedHeals[bot->GetTeamId()];
        }

        for (uint8 team : {TEAM_ALLIANCE, TEAM_HORDE})
        {
            needTank[team] = partiesWithoutTank[team] > queuedTanks[team];
            needHeal[team] = partiesWithoutHeal[team] > queuedHeals[team];
            needTankOrHeal[team] = needTank[team] || needHeal[team];
        }
    }

    LfgNeedTankOrHeal[TEAM_ALLIANCE] = needTankOrHeal[TEAM_ALLIANCE];
    LfgNeedTankOrHeal[TEAM_HORDE] = needTankOrHeal[TEAM_HORDE];
    for (uint8 team : {TEAM_ALLIANCE, TEAM_HORDE})
    {
        LfgNeedTank[team] = needTank[team];
        LfgNeedHeal[team] = needHeal[team];
    }

    {
        std::lock_guard<std::mutex> lock(lfgPlayerLevelsLock);
        lfgPlayerLevels.swap(playerLevels);
        lfgPlayerWaited.swap(playerWaited);
    }
    lfgQueuedSince.swap(queuedSince);

    LOG_DEBUG("playerbots", "LFG Queue check finished");
}

bool RandomPlayerbotMgr::IsNearLfgPlayerLevels(TeamId team, uint32 dungeonId, uint32 level)
{
    return NearLfgPlayerLevels(team, dungeonId, level).value_or(true);
}

std::optional<bool> RandomPlayerbotMgr::NearLfgPlayerLevels(TeamId team, uint32 dungeonId, uint32 level)
{
    // Seen: bots of level 18-19 joined a player of 13 in Ragefire Chasm through the random dungeon.
    // CoA World: within 2 levels of the players for their first two minutes of waiting, then within 5
    // (AiPlayerbot.CoaWorld.LfgBotLevelWindow: a fixed window, or any level the dungeon takes).
    std::lock_guard<std::mutex> lock(lfgPlayerLevelsLock);
    auto const teamLevels = lfgPlayerLevels.find(team);
    if (teamLevels == lfgPlayerLevels.end())
        return std::nullopt;

    auto const levels = teamLevels->second.find(dungeonId);
    if (levels == teamLevels->second.end())
        return std::nullopt;

    time_t waited = CoaWorldLfgLevelRules::WIDE_AFTER_SECONDS;
    if (auto const teamWaited = lfgPlayerWaited.find(team); teamWaited != lfgPlayerWaited.end())
        if (auto const w = teamWaited->second.find(dungeonId); w != teamWaited->second.end())
            waited = w->second;
    return CoaWorldLfgLevelRules::NearPlayers(level, levels->second.first, levels->second.second, waited,
                                              sPlayerbotAIConfig.coaLfgBotLevelWindow);
}

void RandomPlayerbotMgr::CheckPlayers()
{
    if (!PlayersCheckTimer || time(nullptr) > (PlayersCheckTimer + 60))
        PlayersCheckTimer = time(nullptr);

    LOG_INFO("playerbots", "Checking Players...");

    if (!playersLevel)
        playersLevel = sPlayerbotAIConfig.randombotStartingLevel;

    for (std::vector<Player*>::iterator i = players.begin(); i != players.end(); ++i)
    {
        Player* player = *i;

        if (player->IsGameMaster())
            continue;

        // if (player->GetSession()->GetSecurity() > SEC_PLAYER)
        //     continue;

        if (player->GetLevel() > playersLevel)
            playersLevel = player->GetLevel() + 3;
    }

    LOG_INFO("playerbots", "Max player level is {}, max bot level set to {}", playersLevel - 3, playersLevel);
}

void RandomPlayerbotMgr::ScheduleRandomize(uint32 bot, uint32 time) { SetEventValue(bot, "randomize", 1, time); }

void RandomPlayerbotMgr::ScheduleTeleport(uint32 bot, uint32 time)
{
    if (!time)
        time = 60 + urand(sPlayerbotAIConfig.randomBotUpdateInterval, sPlayerbotAIConfig.randomBotUpdateInterval * 3);

    SetEventValue(bot, "teleport", 1, time);
}

void RandomPlayerbotMgr::ScheduleChangeStrategy(uint32 bot, uint32 time)
{
    if (!time)
        time = urand(sPlayerbotAIConfig.minRandomBotChangeStrategyTime,
                     sPlayerbotAIConfig.maxRandomBotChangeStrategyTime);

    SetEventValue(bot, "change_strategy", 1, time);
}

// --- CoA World (CoA Monde session) ---
// Density: a bot far from every real player ends its time in the world now; ProcessBot logs it out as at the end
// of its usual time, and the rotation logs in another one, near the players (CoaWorldDensity).
void RandomPlayerbotMgr::CoaRetireBot(uint32 bot)
{
    // A bot member of a real player's guild leaves last (Guilds.PlayerGuildOnline): retired, it would come back in
    // place of another one a minute later.
    if (CoaWorldGuildPresenceKeep(GetPlayerBot(ObjectGuid::Create<HighGuid::Player>(bot))))
        return;
    SetEventValue(bot, "add", 0, 0);
}

bool RandomPlayerbotMgr::CoaIsBotActive(uint32 bot)
{
    return currentBots.contains(bot) || GetPlayerBot(ObjectGuid::Create<HighGuid::Player>(bot)) || GetEventValue(bot, "add");
}

void RandomPlayerbotMgr::CoaForgetBot(uint32 bot)
{
    PlayerbotsDatabasePreparedStatement* stmt =
        PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_DEL_RANDOM_BOTS_BY_OWNER);
    stmt->SetData(0, 0);
    stmt->SetData(1, bot);
    PlayerbotsDatabase.Execute(stmt);
    currentBots.erase(bot);
    std::lock_guard<std::mutex> lock(eventCacheLock);
    eventCache.erase(bot);
}

// Guilds.PlayerGuildOnline (CoaWorldGuildPresence): a bot member of a real player's guild comes in place of a bot
// from outside, chosen free by the caller. `out` logs out now as at the end of its time; `in` logs in at once
// (ProcessBot, as the login pass does), its "logout" pause cleared. One for one: the bot count never changes.
bool RandomPlayerbotMgr::CoaSwapBot(uint32 in, uint32 out)
{
    ObjectGuid const outGuid = ObjectGuid::Create<HighGuid::Player>(out);
    Player* const player = GetPlayerBot(outGuid);
    if (in == out || currentBots.contains(in) || GetPlayerBot(ObjectGuid::Create<HighGuid::Player>(in)) ||
        CoaWorldIsBotHeld(in) || !player || !currentBots.contains(out) || !GetEventValue(out, "add") || player->GetGroup())
        return false;

    LogoutPlayerBot(outGuid);
    currentBots.erase(out);
    SetEventValue(out, "add", 0, 0);
    uint32 const away = CoaLive::OfflineSeconds();
    SetEventValue(out, "logout", 1,
                  away ? away : urand(sPlayerbotAIConfig.minRandomBotInWorldTime, sPlayerbotAIConfig.maxRandomBotInWorldTime));

    uint32 addTime = sPlayerbotAIConfig.enablePeriodicOnlineOffline
                         ? urand(sPlayerbotAIConfig.minRandomBotInWorldTime, sPlayerbotAIConfig.maxRandomBotInWorldTime)
                         : sPlayerbotAIConfig.permanentlyInWorldTime;
    if (uint32 const session = CoaLive::SessionSeconds())
        addTime = session;
    SetEventValue(in, "add", 1, addTime);
    SetEventValue(in, "logout", 0, 0);
    currentBots.insert(in);
    ProcessBot(in);  // logs it in now, as the login pass would: no gap in the bot count while it waits its turn
    return true;
}
// --- end CoA World ---

bool RandomPlayerbotMgr::ProcessBot(uint32 bot)
{
    // --- CoA World (CoA Monde session) ---
    // A bot away on a simulated dungeon run stays offline until it comes back (CoaWorldDungeonSim).
    if (CoaWorldIsBotHeld(bot))
        return false;
    // --- end CoA World ---

    // --- CoA Live ---
    // A bot lent to another module (CoaBotLoan, Dungeon Clear's Dungeon Finder fill) is left as it is: no randomize,
    // refresh, logout or teleport until it is given back or its loan ends.
    if (CoaBotLoan::IsWorldBotLent(ObjectGuid::Create<HighGuid::Player>(bot)))
        return false;
    // --- end CoA Live ---

    ObjectGuid botGUID = ObjectGuid::Create<HighGuid::Player>(bot);
    Player* player = GetPlayerBot(botGUID);
    PlayerbotAI* botAI = player ? GET_PLAYERBOT_AI(player) : nullptr;

    CharacterCacheEntry const* character = sCharacterCache->GetCharacterCacheByGuid(botGUID);
    uint32 const race = player ? player->getRace() : character ? character->Race : 0;
    if (!race || !CoaBotRaces::Allowed(race))
    {
        SetEventValue(bot, "add", 0, 0);
        currentBots.erase(bot);
        if (player)
            LogoutPlayerBot(botGUID);
        return false;
    }

    uint32 isValid = GetEventValue(bot, "add");
    // A bot of the mission bench stays in the world until its mission ends.
    if (!isValid && player && sCoaMissionMgr.IsOnMission(player))
        isValid = 1;
    // CoA World: a bot sent offline by Population's rerolls that is in a fight or a battleground by now ends it first.
    if (!isValid && player && CoaWorldPopulationStillBusy(player))
        return false;
    if (!isValid)
    {
        if (!player || !player->GetGroup())
        {
            if (player)
                LOG_DEBUG("playerbots", "Bot #{} {}:{} <{}>: log out", bot, IsAlliance(player->getRace()) ? "A" : "H",
                          player->GetLevel(), player->GetName().c_str());
            else
                LOG_DEBUG("playerbots", "Bot #{}: log out", bot);

            SetEventValue(bot, "add", 0, 0);
            currentBots.erase(bot);

            if (player)
                LogoutPlayerBot(botGUID);
        }

        return false;
    }

    uint32 randomTime;
    if (!player)
    {
        AddPlayerBot(botGUID, 0);
        randomTime = urand(1, 2);

        uint32 randomBotUpdateInterval = _isBotInitializing ? 1 : sPlayerbotAIConfig.randomBotUpdateInterval;
        randomTime = urand(std::max(5, static_cast<int>(randomBotUpdateInterval * 0.5)),
                           std::max(12, static_cast<int>(randomBotUpdateInterval * 2)));
        SetEventValue(bot, "update", 1, randomTime);

        // do not randomize or teleport immediately after server start (prevent lagging)
        if (!GetEventValue(bot, "randomize"))
        {
            randomTime = urand(3, std::max(4, static_cast<int>(randomBotUpdateInterval * 0.4)));
            ScheduleRandomize(bot, randomTime);
        }
        if (!GetEventValue(bot, "teleport"))
        {
            randomTime = urand(std::max(7, static_cast<int>(randomBotUpdateInterval * 0.7)),
                               std::max(14, static_cast<int>(randomBotUpdateInterval * 1.4)));
            ScheduleTeleport(bot, randomTime);
        }

        return true;
    }

    if (!player->IsInWorld())
        return false;

    if (player->GetGroup() || player->HasUnitState(UNIT_STATE_IN_FLIGHT))
        return false;

    uint32 update = GetEventValue(bot, "update");
    if (!update)
    {
        if (botAI)
            botAI->GetAiObjectContext()->GetValue<bool>("random bot update")->Set(true);

        bool update = true;
        if (botAI)
        {
            // botAI->GetAiObjectContext()->GetValue<bool>("random bot update")->Set(true);
            if (!sRandomPlayerbotMgr.IsRandomBot(player))
                update = false;

            if (player->GetGroup() && botAI->GetGroupLeader())
            {
                PlayerbotAI* groupLeaderBotAI = GET_PLAYERBOT_AI(botAI->GetGroupLeader());
                if (!groupLeaderBotAI || IsSelfBot(botAI->GetGroupLeader()))
                    update = false;
            }

            // if (botAI->HasPlayerNearby(sPlayerbotAIConfig.grindDistance))
            //     update = false;
        }

        if (update)
            ProcessBot(player);

        randomTime = urand(sPlayerbotAIConfig.minRandomBotReviveTime, sPlayerbotAIConfig.maxRandomBotReviveTime);
        SetEventValue(bot, "update", 1, randomTime);

        return true;
    }

    uint32 logout = GetEventValue(bot, "logout");
    // CoA World (Guilds.PlayerGuildOnline): a bot member of a real player's guild logs out last.
    if (player && !logout && !isValid && CoaWorldGuildPresenceKeep(player))
        return false;
    if (player && !logout && !isValid)
    {
        LOG_DEBUG("playerbots", "Bot #{} {}:{} <{}>: log out", bot, IsAlliance(player->getRace()) ? "A" : "H",
                  player->GetLevel(), player->GetName().c_str());
        LogoutPlayerBot(botGUID);
        currentBots.erase(bot);
        uint32 const away = CoaLive::OfflineSeconds();  // CoA Live sessions: a break of a believable length
        SetEventValue(bot, "logout", 1,
                      away ? away
                           : urand(sPlayerbotAIConfig.minRandomBotInWorldTime, sPlayerbotAIConfig.maxRandomBotInWorldTime));
        return true;
    }

    return false;
}

namespace
{
// A random bot in the group of a player (a recruit of ".playerbots coa raid", the addon, a guild party): the player
// chose it at its level, so nothing rebuilds it, changes its level or teleports it while it is there. The members
// are read from the group's slots, so a player offline (the bot logging in first) still counts.
bool InPlayersGroup(Player* bot)
{
    Group* group = bot ? bot->GetGroup() : nullptr;
    if (!group)
        return false;
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
        if (slot.guid != bot->GetGUID() &&
            !sPlayerbotAIConfig.IsInRandomAccountList(sCharacterCache->GetCharacterAccountIdByGuid(slot.guid)))
            return true;
    return false;
}

// AiPlayerbot.CoaLive.HeavyRefreshPerTick: the bot rebuilds (Randomize) and refreshes (Refresh) of one world tick,
// about 70 ms each at 2,000 bots; several in one tick made it pass 500 ms (a45). Over the budget, a bot's turn waits
// for a later tick: its event is not consumed, the same rebuild comes back. World thread.
uint64 heavyTickMs = 0;
uint32 heavyThisTick = 0;

bool HeavyAllowed()
{
    uint32 const budget = sPlayerbotAIConfig.coaLiveHeavyRefreshPerTick;
    if (!budget)
        return true;
    uint64 const now = GameTime::GetGameTimeMS().count();  // one value for the whole world update
    if (now != heavyTickMs)
    {
        heavyTickMs = now;
        heavyThisTick = 0;
    }
    if (heavyThisTick >= budget)
        return false;
    ++heavyThisTick;
    return true;
}
}  // namespace

bool RandomPlayerbotMgr::ProcessBot(Player* bot)
{

    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (!botAI)
        return false;

    if (bot->InBattleground())
        return false;

    if (bot->InBattlegroundQueue())
        return false;

    // Duelling in front of a capital (AiPlayerbot.CityDuels): no randomize nor teleport until it is handed back.
    if (CityDuels::IsDuellist(bot->GetGUID()))
        return false;

    CoaApplyRuleset(bot);

     uint32 botId = bot->GetGUID().GetCounter();

    // if death revive
    if (bot->isDead())
    {
        if (!GetEventValue(botId, "dead"))
        {
            uint32 randomTime =
                urand(sPlayerbotAIConfig.minRandomBotReviveTime, sPlayerbotAIConfig.maxRandomBotReviveTime);
            LOG_DEBUG("playerbots", "Mark bot {} as dead, will be revived in {}s.", bot->GetName().c_str(),
                      randomTime);
            SetEventValue(botId, "dead", 1, sPlayerbotAIConfig.maxRandomBotInWorldTime);
            SetEventValue(botId, "revive", 1, randomTime);
            return false;
        }

        if (!GetEventValue(botId, "revive"))
        {
            CoaMoveAudit::TeleportCause const cause("revive", true);  // CoA 3.3.1: the move audit's cause
            Revive(bot);
            return true;
        }

        return false;
    }

    // A random bot of the mission bench: no teleport nor randomize until its mission ends.
    if (sCoaMissionMgr.IsOnMission(bot))
        return false;

    // leave group if leader is rndbot
    Group* group = bot->GetGroup();
    if (group && !group->isLFGGroup() && IsRandomBot(group->GetLeader()))
    {
        botAI->LeaveOrDisbandGroup();
        LOG_INFO("playerbots", "Bot {} remove from group since leader is random bot.", bot->GetName().c_str());
    }

    // CoA: on a new install every new bot starts at level 1 in the same few starting areas, and those waiting on
    // the respawn of a "kill 8" quest mob stood by the quest giver for good (Blood Elves at Deathknell, 07/10). A
    // low level bot on its own that earns no experience for 10 minutes goes to another grinding spot of its level.
    if (bot->GetLevel() <= 10 && !bot->GetGroup() && !bot->IsInCombat())
    {
        uint32 const progress = bot->GetLevel() * 1000000 + bot->GetUInt32Value(PLAYER_XP) + 1;
        uint32 const now = uint32(time(nullptr));
        // In memory: two database writes a pass for every low level bot were too many at 2000 bots.
        auto& [mark, since] = coaXpTrack[botId];
        if (mark != progress)
        {
            mark = progress;
            since = now;
        }
        else if (now - since >= 10 * MINUTE)
        {
            LOG_INFO("playerbots", "coa: {} (level {}) earned no experience for 10 minutes, new grinding spot",
                     bot->GetName(), bot->GetLevel());
            since = now;
            CoaMoveAudit::TeleportCause const cause("no xp 10 min", true);  // CoA 3.3.1: the move audit's cause
            RandomTeleportGrindForLevel(bot);
            return true;
        }
    }

    // only randomize and teleport idle bots
    bool idleBot = false;
    if (TravelTarget* target = botAI->GetAiObjectContext()->GetValue<TravelTarget*>("travel target")->Get())
    {
        if (target->getTravelState() == TravelState::TRAVEL_STATE_IDLE)
        {
            idleBot = true;
        }
    }
    else
    {
        idleBot = true;
    }

    // The new RPG never sets the travel target: every bot passed for idle above, and one on its way or on a quest was
    // teleported by the timer. A bot under level 3 still waits for its first roll (Randomize) and keeps the old test.
    if (!bot->GetTransport())
        botAI->coaAboardSince = 0;
    else if (!botAI->coaAboardSince)
        botAI->coaAboardSince = std::max<uint32>(getMSTime(), 1);
    if (sPlayerbotAIConfig.coaBusyBotsKeepPlace)
    {
        NewRpgStatus const status = botAI->rpgInfo.GetStatus();
        bool const resting = !sPlayerbotAIConfig.enableNewRpgStrategy || bot->GetLevel() < 3 || status == RPG_IDLE ||
                             status == RPG_REST || status == RPG_WANDER_RANDOM || status == RPG_WANDER_NPC;
        if (CoaBusyBotRules::KeepsPlace(resting, GetMSTimeDiffToNow(botAI->rpgInfo.startT), botAI->coaAboardSince != 0,
                                        botAI->coaAboardSince ? GetMSTimeDiffToNow(botAI->coaAboardSince) : 0))
            idleBot = false;
    }

    // A recruit in a player's group keeps its level, gear and place (a raid's bots fell back from 60, a47).
    if (idleBot && InPlayersGroup(bot))
        return false;

    if (idleBot)
    {
        // randomize
        uint32 randomize = GetEventValue(botId, "randomize");
        if (!randomize)
        {
            if (!HeavyAllowed())
                return false;  // the budget of this tick is spent: a later one
            // bool randomiser = true;
            // if (player->GetGuildId())
            // {
            //     if (Guild* guild = sGuildMgr->GetGuildById(player->GetGuildId()))
            //     {
            //         if (guild->GetLeaderGUID() == player->GetGUID())
            //         {
            //             for (std::vector<Player*>::iterator i = players.begin(); i != players.end(); ++i)
            //                 GuildTaskMgr::instance().Update(*i, player);
            //         }

            //         uint32 accountId = sCharacterCache->GetCharacterAccountIdByGuid(guild->GetLeaderGUID());
            //         if (!sPlayerbotAIConfig.IsInRandomAccountList(accountId))
            //         {
            //             uint8 rank = player->GetRank();
            //             randomiser = rank < 4 ? false : true;
            //         }
            //     }
            // }
            // if (randomiser)
            // {
            CoaMoveAudit::TeleportCause const cause("randomize", true);  // CoA 3.3.1: the move audit's cause
            Randomize(bot);
            LOG_DEBUG("playerbots", "Bot #{} {}:{} <{}>: randomized", botId,
                      bot->GetTeamId() == TEAM_ALLIANCE ? "A" : "H", bot->GetLevel(), bot->GetName());
            uint32 randomTime =
                urand(sPlayerbotAIConfig.minRandomBotRandomizeTime, sPlayerbotAIConfig.maxRandomBotRandomizeTime);
            ScheduleRandomize(botId, randomTime);
            return true;
        }

        // uint32 changeStrategy = GetEventValue(bot, "change_strategy");
        // if (!changeStrategy)
        // {
        //     LOG_INFO("playerbots", "Changing strategy for bot  #{} <{}>", bot, player->GetName().c_str());
        //     ChangeStrategy(player);
        //     return true;
        // }

        uint32 teleport = GetEventValue(botId, "teleport");
        if (!teleport)
        {
            if (!HeavyAllowed())
                return false;
            LOG_DEBUG("playerbots", "Bot #{} <{}>: teleport for level and refresh", botId, bot->GetName());
            CoaMoveAudit::TeleportCause const cause("timer", true);  // CoA 3.3.1: the move audit's cause
            Refresh(bot);
            RandomTeleportForLevel(bot);
            uint32 time = urand(sPlayerbotAIConfig.minRandomBotTeleportInterval,
                                sPlayerbotAIConfig.maxRandomBotTeleportInterval);
            ScheduleTeleport(botId, time);
            return true;
        }
    }

    return false;
}

void RandomPlayerbotMgr::Revive(Player* player)
{
    uint32 bot = player->GetGUID().GetCounter();

    // LOG_INFO("playerbots", "Bot {} revived", player->GetName().c_str());
    SetEventValue(bot, "dead", 0, 0);
    SetEventValue(bot, "revive", 0, 0);

    Refresh(player);
    // CoA 3.3.1 (bench 331a): under level 6 the grinding hubs are the races' starting points: a bot revived there rises
    // where it lay (Refresh) instead of appearing at the starting point (AiPlayerbot.CoaLive.LevelupTeleportGuard).
    if (!CoaReviveTeleports(sConfigMgr->GetOption<bool>("AiPlayerbot.CoaLive.LevelupTeleportGuard", true, false),
                            player->GetLevel()))
        return;
    RandomTeleportGrindForLevel(player);
}

namespace
{
// What RandomTeleportByLocations reads of a location: the same for every bot of one phase and one collision height.
struct TeleportSpot
{
    uint32 zoneId = 0;
    uint32 areaId = 0;
    bool inWater = false;
    float ground = INVALID_HEIGHT;
    bool full = true;  // 3.2.2: read with the grid loaded (the buildings' floors of the vmap seen), else terrain only
};

std::mutex teleportSpotsLock;
std::unordered_map<std::string, TeleportSpot> teleportSpots;  // map, x, y, z, phase, collision height -> spot

TeleportSpot SpotOf(Map* map, Player* bot, float x, float y, float z)
{
    uint32 const phase = bot->GetPhaseMask();
    float const height = bot->GetCollisionHeight();
    std::string const key = std::to_string(map->GetId()) + ":" + std::to_string(x) + ":" + std::to_string(y) + ":" +
                            std::to_string(z) + ":" + std::to_string(phase) + ":" + std::to_string(height);
    {
        std::lock_guard<std::mutex> guard(teleportSpotsLock);
        auto it = teleportSpots.find(key);
        if (it != teleportSpots.end())
            return it->second;
    }
    TeleportSpot spot;
    spot.zoneId = map->GetZoneId(phase, x, y, z);
    spot.areaId = map->GetAreaId(phase, x, y, z);
    spot.inWater = map->IsInWater(phase, x, y, z, height);
    spot.ground = map->GetHeight(phase, x, y, z + 0.5f);
    // 3.2.2: a read with the grid unloaded (no vmap: the terrain only) is never kept. (Not the bank's cause: the sonde of
    // 2448cbcb read 97.66 there with the grid loaded too, the vmap holds no floor under the bank; see RandomTeleport.)
    spot.full = map->IsGridLoaded(x, y);
    if (!spot.full)
        return spot;
    std::lock_guard<std::mutex> guard(teleportSpotsLock);
    if (teleportSpots.size() > 200000)
        teleportSpots.clear();
    teleportSpots.emplace(key, spot);
    return spot;
}

// 3.1.8 (move audit of 20/11): the arrival of a teleport to a banker, outdoors around the bank
// (CoaSafeMove::ArrivalOk); the banker's own spot when none is found or it is outdoors already. Computed once per spot.
std::mutex bankArrivalsLock;
std::unordered_map<std::string, WorldLocation> bankArrivals;

// CoA 3.2.2 (the user, 24/11: "à northrend il devrait y avoir 0 bots CoA, ZERO"; 380 bots in map 530 on the showcase,
// the Exodar, Silvermoon and the zones around): a random bot has no business on map 530 (Outland, the Blood Elves' and
// Draenei's isles) or 571 (Northrend). CoA starts every race on the old continents (playercreateinfo: maps 0, 1, 609).
// 3.3.1: AiPlayerbot.CoaLive.FarMaps.Allow = 1 opens them: every guard below goes through here (CoaFarMapRules.h).
bool CoaFarMap(uint32 mapId) { return CoaFarMapBlocked(sPlayerbotAIConfig.coaLiveFarMapsAllow, mapId); }

// CoA 3.2.2 (Pilote, bench of 02b229e4: Opuve and Wylniar, level 19, cast their hearthstone toward map 530 from maps 1
// and 0, refused by the far map gate, again and again): a random bot whose hearth lies on map 530 or 571 gets its race's
// start (off those maps in CoA) for hearth, at its login, at each refresh and at a refused teleport. Counted.
std::atomic<uint32> farHearthsMoved{0};

bool CoaHearthFromOutland(Player* bot)
{
    if (!bot || !CoaFarMap(bot->m_homebindMapId) || !sRandomPlayerbotMgr.IsRandomBot(bot))
        return false;
    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (!botAI || botAI->HasGameClientMaster())
        return false;
    PlayerInfo const* info = sObjectMgr->GetPlayerInfo(bot->getRace(), bot->getClass());
    if (!info || CoaFarMap(info->mapId))
        return false;
    uint32 const fromMap = bot->m_homebindMapId;
    bot->SetHomebind(WorldLocation(info->mapId, info->positionX, info->positionY, info->positionZ, info->orientation),
                     info->areaId);
    LOG_INFO("playerbots.coa", "coa: {} (level {}) had its hearth on map {}: now its race's start, map {} ({} so far)",
             bot->GetName(), bot->GetLevel(), fromMap, info->mapId, ++farHearthsMoved);
    return true;
}

// A random bot there goes home: its hearth when it lies off maps 530 and 571, else its race's start, which then becomes
// its hearth (a hearth elsewhere is never rewritten). Never in a fight, a group, an instance, or the bot of a player.
// At its login and at each refresh. Maps 530 and 571 are the open worlds: their dungeons have maps of their own.
void CoaHomeFromOutland(Player* bot)
{
    if (bot && !CoaFarMap(bot->GetMapId()))
        CoaHearthFromOutland(bot);
    if (!bot || !CoaFarMap(bot->GetMapId()) || !sRandomPlayerbotMgr.IsRandomBot(bot) || bot->IsInCombat() ||
        bot->GetGroup() || !GET_PLAYERBOT_AI(bot) || GET_PLAYERBOT_AI(bot)->HasGameClientMaster() ||
        bot->IsBeingTeleported() || !bot->IsInWorld() || bot->GetMap()->Instanceable())
        return;
    if (!CoaFarMap(bot->m_homebindMapId))
    {
        LOG_INFO("playerbots.coa", "coa: {} (level {}) leaves map {} for its hearth", bot->GetName(), bot->GetLevel(),
                 bot->GetMapId());
        bot->TeleportTo(bot->m_homebindMapId, bot->m_homebindX, bot->m_homebindY, bot->m_homebindZ,
                        bot->GetOrientation());
        return;
    }
    PlayerInfo const* info = sObjectMgr->GetPlayerInfo(bot->getRace(), bot->getClass());
    if (!info || CoaFarMap(info->mapId))
        return;
    LOG_INFO("playerbots.coa", "coa: {} (level {}) leaves map {} for its race's start", bot->GetName(), bot->GetLevel(),
             bot->GetMapId());
    WorldLocation const start(info->mapId, info->positionX, info->positionY, info->positionZ, info->orientation);
    bot->SetHomebind(start, info->areaId);
    bot->TeleportTo(start);
}

}  // namespace (3.2.2: the far map gate and the offline sweep are called from outside this file)

// CoA 3.2.2 (Pilote, bench of 1e991b2d: 9 bots still left map 530 during the bench, the database going from 1 to 5
// characters there): whatever the caller (a quest, a travel, a hearthstone, a portal, a boat), a random bot with no
// player for master never teleports to map 530 or 571 from another map: the core's OnPlayerBeforeTeleport asks here.
// Each refusal is told once a minute per bot with its cause: the spell it casts, its last actions, its RPG status.
static std::mutex farGateLock;
static std::unordered_map<uint64, time_t> farGateTold;
static std::atomic<uint32> farGateRefused{0};

bool CoaRefusesFarMap(Player* bot, uint32 mapId)
{
    if (!bot || !CoaFarMap(mapId) || bot->GetMapId() == mapId || !sRandomPlayerbotMgr.IsRandomBot(bot))
        return false;
    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (!botAI || botAI->HasGameClientMaster())
        return false;
    Player* master = botAI->GetMaster();
    if (master && master != bot && !GET_PLAYERBOT_AI(master))
        return false;  // a real player's bot goes where its player takes it
    ++farGateRefused;
    CoaHearthFromOutland(bot);  // 3.2.2: a hearthstone toward map 530 is not cast again
    // 3.2.2 (bench of 5f662017: refused at a flight's map change, a bot stayed on its taxi at the pass, refused again
    // each minute): a bot in flight leaves its taxi and goes to its hearth on maps 0/1, from the next update.
    if (bot->IsInFlight() || !bot->m_taxi.empty())
    {
        ObjectGuid const guid = bot->GetGUID();
        bot->m_Events.AddEventAtOffset(
            [guid]()
            {
                Player* p = ObjectAccessor::FindPlayer(guid);
                if (!p || !p->IsInWorld() || p->IsBeingTeleported())
                    return;
                if (p->IsInFlight())
                {
                    p->GetMotionMaster()->Clear();
                    p->CleanupAfterTaxiFlight();
                }
                p->m_taxi.ClearTaxiDestinations();
                if (PlayerbotAI* ai = GET_PLAYERBOT_AI(p))
                    ai->rpgInfo.ChangeToIdle();
                if (!CoaFarMap(p->m_homebindMapId))
                    p->TeleportTo(p->m_homebindMapId, p->m_homebindX, p->m_homebindY, p->m_homebindZ, p->GetOrientation());
            },
            Milliseconds(0));
    }
    time_t const now = time(nullptr);
    {
        std::lock_guard<std::mutex> guard(farGateLock);
        if (farGateTold.size() > 4096)
            farGateTold.clear();
        time_t& told = farGateTold[bot->GetGUID().GetRawValue()];
        if (now - told < 60)
            return true;
        told = now;
    }
    uint32 spellId = 0;
    for (uint32 slot : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
        if (Spell const* spell = bot->GetCurrentSpell(CurrentSpellTypes(slot)))
            spellId = spell->m_spellInfo->Id;
    Engine* const calm = botAI->GetEngine(BOT_STATE_NON_COMBAT);
    Engine* const fight = botAI->GetEngine(BOT_STATE_COMBAT);
    LOG_INFO("playerbots.coa", "coa: far map gate: {} (level {}) refused map {} from map {} zone {} ({:.1f} {:.1f} {:.1f}): "
             "spell {}, last action {} / combat {}, rpg {} ({} refused so far)", bot->GetName(), bot->GetLevel(), mapId,
             bot->GetMapId(), bot->GetZoneId(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), spellId,
             calm ? calm->GetLastExecutedAction() : std::string(), fight ? fight->GetLastExecutedAction() : std::string(),
             botAI->rpgInfo.ToString(), farGateRefused.load());
    return true;
}

// 3.2.2 (Pilote: 0 in the database, online and offline): once at startup, the random bots' characters left offline on
// map 530 or 571 are moved in the database to their hearth when it lies off those maps, else to their race's start
// (their hearth too). A bot online there goes home at its login and at each refresh (CoaHomeFromOutland).
void CoaHomeOfflineFromOutland(std::vector<uint32> const& accounts)
{
    static bool done = false;
    if (done || accounts.empty() || sPlayerbotAIConfig.coaLiveFarMapsAllow)  // 3.3.1: FarMaps.Allow, no sweep
        return;
    done = true;
    // Only the random bots' accounts (type 1 of the module, in its random account list): never a player's account, nor
    // the bots a player added (AddClass accounts, alts).
    std::string list;
    for (uint32 account : accounts)
        if (sPlayerbotAIConfig.IsInRandomAccountList(account))
            list += (list.empty() ? "" : ",") + std::to_string(account);
    if (list.empty())
        return;
    // 3.2.2 (Pilote, bench of 02b229e4): the hearths left on map 530 or 571 of the random bots offline elsewhere: their
    // race's start.
    if (QueryResult hearths = CharacterDatabase.Query(
            "SELECT c.guid, c.race, c.class FROM characters c JOIN character_homebind h ON h.guid = c.guid WHERE "
            "c.online = 0 AND h.mapId IN (530, 571) AND c.map NOT IN (530, 571) AND c.account IN ({})",
            list))
    {
        uint32 moved = 0, kept = 0;
        do
        {
            Field* f = hearths->Fetch();
            PlayerInfo const* info = sObjectMgr->GetPlayerInfo(f[1].Get<uint8>(), f[2].Get<uint8>());
            if (!info || CoaFarMap(info->mapId))
            {
                ++kept;
                continue;
            }
            CharacterDatabase.Execute("REPLACE INTO character_homebind (guid, mapId, zoneId, posX, posY, posZ) VALUES "
                                      "({}, {}, {}, {}, {}, {})", f[0].Get<uint32>(), info->mapId, info->areaId,
                                      info->positionX, info->positionY, info->positionZ);
            ++moved;
        } while (hearths->NextRow());
        LOG_INFO("playerbots.coa", "coa: offline random bots with a hearth on map 530 or 571: {} given their race's "
                 "start, {} kept (no start off those maps)", moved, kept);
    }
    else
        LOG_INFO("playerbots.coa", "coa: offline random bots with a hearth on map 530 or 571: none");
    QueryResult result = CharacterDatabase.Query(
        "SELECT c.guid, c.race, c.class, h.mapId, h.zoneId, h.posX, h.posY, h.posZ FROM characters c LEFT JOIN "
        "character_homebind h ON h.guid = c.guid WHERE c.online = 0 AND c.map IN (530, 571) AND c.account IN ({}) AND "
        "c.guid NOT IN (SELECT memberGuid FROM group_member)",
        list);
    if (!result)
    {
        LOG_INFO("playerbots.coa", "coa: offline random bots on map 530 or 571: none");
        return;
    }
    uint32 hearth = 0, start = 0, left = 0;
    do
    {
        Field* f = result->Fetch();
        uint32 const guid = f[0].Get<uint32>();
        bool const hasHome = !f[3].IsNull();
        uint32 mapId = hasHome ? f[3].Get<uint16>() : 530;
        uint32 zoneId = hasHome ? f[4].Get<uint16>() : 0;
        float x = hasHome ? f[5].Get<float>() : 0.0f;
        float y = hasHome ? f[6].Get<float>() : 0.0f;
        float z = hasHome ? f[7].Get<float>() : 0.0f;
        if (CoaFarMap(mapId))
        {
            PlayerInfo const* info = sObjectMgr->GetPlayerInfo(f[1].Get<uint8>(), f[2].Get<uint8>());
            if (!info || CoaFarMap(info->mapId))
            {
                ++left;
                continue;
            }
            mapId = info->mapId;
            zoneId = info->areaId;
            x = info->positionX;
            y = info->positionY;
            z = info->positionZ;
            CharacterDatabase.Execute("REPLACE INTO character_homebind (guid, mapId, zoneId, posX, posY, posZ) VALUES "
                                      "({}, {}, {}, {}, {}, {})", guid, mapId, zoneId, x, y, z);
            ++start;
        }
        else
            ++hearth;
        CharacterDatabase.Execute("UPDATE characters SET map = {}, zone = {}, position_x = {}, position_y = {}, "
                                  "position_z = {}, instance_id = 0, transguid = 0, trans_x = 0, trans_y = 0, trans_z = 0, trans_o = 0, "
                                  "taxi_path = '' WHERE guid = {} AND online = 0",
                                  mapId, zoneId, x, y, z, guid);
    } while (result->NextRow());
    LOG_INFO("playerbots.coa", "coa: offline random bots on map 530 or 571: {} sent to their hearth, {} to their race's "
             "start, {} left (no start off those maps)", hearth, start, left);
}

namespace
{

// CoA 3.2.2 (Pilote: the update shows at once, not at a bot's next randomize): a random bot of a player-less kind, of
// the ground mount level or more, with no riding skill or no ground mount known, gets at its login the riding of its
// level (Novice under 20, Apprentice from 20, Journeyman from the fast mount level, as InitSkills) and its race's mount
// (InitMounts: only the kinds it lacks); nothing else of it changes. Never the bot of a player.
void CoaRidingAtLogin(Player* bot)
{
    if (!bot || !sRandomPlayerbotMgr.IsRandomBot(bot) || !GET_PLAYERBOT_AI(bot) ||
        GET_PLAYERBOT_AI(bot)->HasGameClientMaster() ||
        bot->GetLevel() < sPlayerbotAIConfig.useGroundMountAtMinLevel)
        return;
    // 3.2.2: the trainer's spell learned by mistake before (CoaMountRule::NOVICE_RIDING_TEACHER) goes.
    if (bot->HasSpell(CoaMountRule::NOVICE_RIDING_TEACHER))
        bot->removeSpell(CoaMountRule::NOVICE_RIDING_TEACHER, SPEC_MASK_ALL, false);
    bool const riding = bot->GetSkillValue(SKILL_RIDING) > 0;
    bool mount = false;
    for (auto const& [spellId, state] : bot->GetSpellMap())
    {
        if (state->State == PLAYERSPELL_REMOVED || !state->Active)
            continue;
        SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
        if (info && info->HasAura(SPELL_AURA_MOUNTED))
        {
            mount = true;
            break;
        }
    }
    if (riding && mount)
        return;
    if (!riding)
    {
        bot->learnSpell(CoaMountRule::NoviceOrApprentice(bot->GetLevel()));
        if (bot->GetLevel() >= sPlayerbotAIConfig.useFastGroundMountAtMinLevel)
            bot->learnSpell(33391);
    }
    if (!mount)
    {
        PlayerbotFactory factory(bot, bot->GetLevel());
        factory.InitMounts();
    }
    LOG_INFO("playerbots.coa", "coa: {} (level {}) given at login: riding {}, race's mount {}", bot->GetName(),
             bot->GetLevel(), riding ? "kept" : "learned", mount ? "kept" : "learned");
}

WorldLocation BankArrival(WorldLocation const& banker)
{
    std::string const key = std::to_string(banker.GetMapId()) + ":" + std::to_string(banker.GetPositionX()) + ":" +
                            std::to_string(banker.GetPositionY()) + ":" + std::to_string(banker.GetPositionZ());
    {
        std::lock_guard<std::mutex> guard(bankArrivalsLock);
        auto it = bankArrivals.find(key);
        if (it != bankArrivals.end())
            return it->second;
    }
    WorldLocation arrival = banker;
    if (Map* map = sMapMgr->FindMap(banker.GetMapId(), 0))
    {
        PositionFullTerrainStatus here;
        map->GetFullTerrainStatusForPosition(PHASEMASK_NORMAL, banker.GetPositionX(), banker.GetPositionY(),
                                             banker.GetPositionZ() + 0.5f, 2.0f, here);
        if (!here.outdoors)
        {
            bool found = false;
            for (float const ring : CoaSafeMove::ARRIVAL_RINGS)
            {
                for (uint32 i = 0; i < CoaSafeMove::ARRIVAL_DIRECTIONS && !found; ++i)
                {
                    float const angle = 2.0f * float(M_PI) * float(i) / float(CoaSafeMove::ARRIVAL_DIRECTIONS);
                    float const x = banker.GetPositionX() + ring * std::cos(angle);
                    float const y = banker.GetPositionY() + ring * std::sin(angle);
                    float const z = map->GetHeight(PHASEMASK_NORMAL, x, y, banker.GetPositionZ() + 4.0f);
                    if (z <= INVALID_HEIGHT)
                        continue;
                    PositionFullTerrainStatus there;
                    map->GetFullTerrainStatusForPosition(PHASEMASK_NORMAL, x, y, z + 0.5f, 2.0f, there);
                    bool const water = there.liquidInfo.Status != LIQUID_MAP_NO_WATER;
                    if (CoaSafeMove::ArrivalOk(z, banker.GetPositionZ(), there.outdoors, water, map->GetGridHeight(x, y)))
                    {
                        arrival = WorldLocation(banker.GetMapId(), x, y, z, banker.GetOrientation());
                        found = true;
                    }
                }
                if (found)
                    break;
            }
        }
    }
    std::lock_guard<std::mutex> guard(bankArrivalsLock);
    bankArrivals.emplace(key, arrival);
    return arrival;
}
}  // namespace

void RandomPlayerbotMgr::RandomTeleport(Player* bot, std::vector<WorldLocation>& locs, bool hearth, bool guardArrival)
{
    // ignore when alrdy teleported or not in the world yet.
    if (bot->IsBeingTeleported() || !bot->IsInWorld())
        return;

    // no teleport / movement update when rooted.
    if (bot->IsRooted())
        return;

    // ignore when in queue for battle grounds.
    if (bot->InBattlegroundQueue())
        return;

    // ignore when in battle grounds or arena.
    if (bot->InBattleground() || bot->InArena())
        return;

    // ignore when in group (e.g. world, dungeons, raids) and leader is not a player.
    if (bot->GetGroup() && !bot->GetGroup()->IsLeader(bot->GetGUID()))
        return;

    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (botAI)
    {
        // ignore when in when taxi with boat/zeppelin and has players nearby
        if (bot->HasUnitMovementFlag(MOVEMENTFLAG_ONTRANSPORT) && bot->HasUnitState(UNIT_STATE_IGNORE_PATHFINDING) &&
            botAI->HasPlayerNearby())
            return;
    }

    // if (sPlayerbotAIConfig.randomBotRpgChance < 0)
    //     return;

    if (locs.empty())
    {
        LOG_DEBUG("playerbots", "Cannot teleport bot {} - no locations available", bot->GetName().c_str());
        return;
    }

    std::vector<WorldPosition> tlocs;
    for (auto& loc : locs)
        tlocs.push_back(WorldPosition(loc));
    // Do not teleport to maps disabled in config
    tlocs.erase(std::remove_if(tlocs.begin(), tlocs.end(),
                               [](WorldPosition l)
                               {
                                   std::vector<uint32>::iterator i =
                                       find(sPlayerbotAIConfig.randomBotMaps.begin(),
                                            sPlayerbotAIConfig.randomBotMaps.end(), l.GetMapId());
                                   return i == sPlayerbotAIConfig.randomBotMaps.end();
                               }),
                tlocs.end());
    if (tlocs.empty())
    {
        LOG_DEBUG("playerbots", "Cannot teleport bot {} - all locations removed by filter", bot->GetName().c_str());
        return;
    }

    PerfMonitorOperation* pmo = sPerfMonitor.start(PERF_MON_RNDBOT, "RandomTeleportByLocations");

    std::shuffle(std::begin(tlocs), std::end(tlocs), RandomEngine::Instance());

    // Crowded zones: the random bots of about the bot's level already there. A first pass leaves out the zones that
    // hold AiPlayerbot.ZoneCrowdLimit of them or more; only when every location is crowded does a second pass take one.
    uint32 const crowdLimit = sPlayerbotAIConfig.zoneCrowdLimit;
    std::unordered_map<uint32, uint32> zoneBots;
    if (crowdLimit)
        for (auto const& [guid, other] : playerBots)
            if (other && other != bot && other->IsInWorld() &&
                std::abs(int32(other->GetLevel()) - int32(bot->GetLevel())) <= 5)
                ++zoneBots[other->GetZoneId()];

    // CoA 3.3: the teleport of a level up; 3.3.1: every teleport for level or grinding (guardArrival), with
    // AiPlayerbot.CoaLive.LevelupTeleportGuard (see the arrival below).
    bool const arrivalGuard =
        guardArrival && sConfigMgr->GetOption<bool>("AiPlayerbot.CoaLive.LevelupTeleportGuard", true, false);

    bool stop = false;
    for (uint32 pass = 0; pass < (crowdLimit ? 2u : 1u) && !stop; ++pass)
    for (uint32 i = 0; i < tlocs.size(); i++)
    {
        WorldLocation loc = tlocs[i];
        // CoA 3.2.2: never to map 530 or 571 (CoaFarMap): the levelling zones of the isles, their capitals' bankers.
        if (CoaFarMap(loc.GetMapId()) && IsRandomBot(bot))
            continue;

        float x = loc.GetPositionX();  // + (attemtps > 0 ? urand(0, sPlayerbotAIConfig.grindDistance) -
                                       // sPlayerbotAIConfig.grindDistance / 2 : 0);
        float y = loc.GetPositionY();  // + (attemtps > 0 ? urand(0, sPlayerbotAIConfig.grindDistance) -
                                       // sPlayerbotAIConfig.grindDistance / 2 : 0);
        float z = loc.GetPositionZ();

        Map* map = sMapMgr->FindMap(loc.GetMapId(), 0);
        if (!map)
            continue;

        // CoA: the zone, area, water and ground of a location never change, but each lookup loaded the map cell from
        // disk when no one stood there (up to 128 ms a call). Read once per location, then remembered.
        TeleportSpot const spot = SpotOf(map, bot, x, y, z);
        AreaTableEntry const* zone = sAreaTableStore.LookupEntry(spot.zoneId);
        if (!zone)
            continue;
        // 3.2.2: in a capital (buildings everywhere), never to a ground read without the buildings' floors.
        if (!spot.full && (zone->flags & AREA_FLAG_CAPITAL))
            continue;

        AreaTableEntry const* area = sAreaTableStore.LookupEntry(spot.areaId);
        if (!area)
            continue;

        // Do not teleport to enemy zones if level is low
        if (zone->team == 4 && bot->GetTeamId() == TEAM_ALLIANCE)
            continue;

        if (zone->team == 2 && bot->GetTeamId() == TEAM_HORDE)
            continue;

        if (pass == 0 && crowdLimit)
        {
            auto const crowd = zoneBots.find(zone->ID);
            if (crowd != zoneBots.end() && crowd->second >= crowdLimit)
                continue;
        }

        if (spot.inWater)
            continue;

        float ground = spot.ground;
        if (ground <= INVALID_HEIGHT)
            continue;

        z = 0.05f + ground;

        if (!botAI->StarterLevelDistanceCheck(bot, loc, true))
            continue;

        LocaleConstant const& locale = sWorld->GetDefaultDbcLocale();
        LOG_DEBUG("playerbots",
                  "Random teleporting bot {} (level {}) to Map: {} ({}) Zone: {} ({}) Area: {} ({}) ZoneLevel: {} "
                  "AreaLevel: {} {},{},{} ({}/{} "
                  "locations)",
                  bot->GetName().c_str(), bot->GetLevel(), map->GetId(), map->GetMapName(), zone->ID,
                  zone->area_name[locale], area->ID, area->area_name[locale], zone->area_level, area->area_level, x, y,
                  z, i + 1, tlocs.size());

        // 3.2.2 (sonde of 2448cbcb, the user in game): under the Stormwind bank the vmap holds no floor, so the ground
        // above was the terrain under the bank (97.66, the bank's floor at 99.5) and the bots piled there. In a capital
        // the height is the navmesh's floor nearest the spot's own height, on the city's floor, moved onto it within 10
        // yards, or the spot dropped; a spot not judged yet is skipped (judged on the world thread soon).
        {
            float ax = loc.GetPositionX(), ay = loc.GetPositionY(), az = loc.GetPositionZ();
            CoaPathProbe::Arrival const arrival = CoaPathProbe::ArrivalVerdict(loc.GetMapId(), ax, ay, az);
            bool const capital = zone->flags & AREA_FLAG_CAPITAL;
            if (arrival == CoaPathProbe::Arrival::Dropped ||
                (capital && arrival == CoaPathProbe::Arrival::Unknown))
                continue;
            if (capital && (arrival == CoaPathProbe::Arrival::Ok || arrival == CoaPathProbe::Arrival::Moved))
            {
                x = ax;
                y = ay;
                z = az;
            }
        }

        // CoA 3.3 (bench 2 of 3.3: bots appearing at the starting points under the eyes of a player starting a
        // character): the departure is unseen (150 yards below), the arrival too, for a level up and since 3.3.1 every
        // teleport for level or grinding: a location with a real player within 150 yards of it is left for the next
        // one (none left: the bot stays where it is and tries again at its next turn).
        if (arrivalGuard)
        {
            bool seen = false;
            for (Player* player : players)
            {
                if (!player || !player->IsInWorld() || player->GetMapId() != loc.GetMapId() ||
                    (player->IsGameMaster() && !player->isGMVisible()))
                    continue;
                float const dx = player->GetPositionX() - x, dy = player->GetPositionY() - y,
                            dz = player->GetPositionZ() - z;
                if (CoaTeleportArrivalSeen(true, dx * dx + dy * dy + dz * dz))
                {
                    seen = true;
                    break;
                }
            }
            if (seen)
                continue;
        }

        if (hearth)
        {
            bot->SetHomebind(WorldLocation(loc.GetMapId(), x, y, z, loc.GetOrientation()), zone->ID);
        }

        // Prevent blink to be detected by visible real players
        if (botAI->HasPlayerNearby(150.0f))
        {
            // --- CoA World (CoA Monde session) ---
            // Seen by a real player, a move to a new home goes by a visible hearthstone instead (CoaWorldTravel).
            if (hearth)
                CoaWorldHearthInstead(bot);
            // --- end CoA World ---
            stop = true;
            break;
        }

        bot->GetMotionMaster()->Clear();
        PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
        if (botAI)
            botAI->Reset(true);
        bot->RemoveAurasWithInterruptFlags(AURA_INTERRUPT_FLAG_TELEPORTED | AURA_INTERRUPT_FLAG_CHANGE_MAP);
        bot->TeleportTo(loc.GetMapId(), x, y, z, 0);
        bot->SendMovementFlagUpdate();

        if (pmo)
            pmo->finish();

        return;
    }

    if (pmo)
        pmo->finish();

    // LOG_ERROR("playerbots", "Cannot teleport bot {} - no locations available ({} locations)", bot->GetName().c_str(),
    //           tlocs.size());
}

void RandomPlayerbotMgr::PrepareAddclassCache()
{
    // Using accounts marked as type 2 (AddClass)
    int32 collected = 0;

    // CoA 3.2.2 (Dungeon Clear, issue 62): every class below MAX_CLASSES, the CoA classes 12-32 too (the loop stopped
    // at the druid, so the queue fill found no CoA class in the cache); one query per account.
    for (uint32 accountId : addClassTypeAccounts)
    {
        QueryResult results = CharacterDatabase.Query(
            "SELECT guid, race, class FROM characters WHERE account = {} AND online = 0", accountId);
        if (!results)
            continue;
        do
        {
            Field* fields = results->Fetch();
            uint8 claz = fields[2].Get<uint8>();
            if (!CoaAddclassCacheClass(claz, MAX_CLASSES))
                continue;
            ObjectGuid guid = ObjectGuid(HighGuid::Player, fields[0].Get<uint32>());
            uint32 race = fields[1].Get<uint32>();
            bool isAlliance = IsAlliance(uint8(race));  // added races too (ChrRaces, AiPlayerbot.BotRace.<id>)
            addclassCache[GetTeamClassIdx(isAlliance, claz)].insert(guid);
            collected++;
        } while (results->NextRow());
    }

    LOG_INFO("playerbots", ">> {} characters collected for addclass command from {} AddClass accounts.", collected, addClassTypeAccounts.size());
}

void RandomPlayerbotMgr::Init()
{
    if (sPlayerbotAIConfig.addClassCommand)
        sRandomPlayerbotMgr.PrepareAddclassCache();

    if (sPlayerbotAIConfig.randomBotJoinBG)
        sRandomPlayerbotMgr.LoadBattleMastersCache();

    PlayerbotsDatabase.Execute("DELETE FROM playerbots_random_bots WHERE event = 'add'");
}

// CoA: a bot team queues only with all its members online, and every restart or rotation logs in other bots, so the
// teams stopped playing. Those the server keeps going are brought in here, a few members a minute, each in the place of
// another level 60 bot of its side when the world is full: never above the count of bots asked for.
void RandomPlayerbotMgr::KeepArenaTeamsOnline()
{
    ArenaTeamCheckTimer = time(nullptr);
    if (sPlayerbotAIConfig.deleteRandomBotArenaTeams)
        return;

    uint32 bots = 0;
    uint32 regulars = 0;
    std::array<uint32, 2> bySide{};
    std::vector<Player*> free;  // the level 60 bots without a team
    for (auto const& entry : playerBots)
    {
        Player* bot = entry.second;
        PlayerbotAI* botAI = bot && bot->IsInWorld() ? GET_PLAYERBOT_AI(bot) : nullptr;
        if (!botAI || !IsRandomBot(bot))
            continue;
        botAI->coaArenaCaptain = false;
        if (bot->GetLevel() < RandomPlayerbotFactory::ArenaTeamMinLevel())
            continue;
        ++bots;
        ++bySide[bot->GetTeamId() == TEAM_HORDE ? 1 : 0];
#if __has_include("CoaWorldPvpRegulars.h")
        regulars += CoaWorldIsPvpRegular(bot->GetGUID().GetCounter());
#endif
        if (!RandomPlayerbotFactory::InArenaTeam(bot))
            free.push_back(bot);
    }
    // The bots that live for PvP first (AiPlayerbot.CoaWorld.Pvp.RegularsPct), wherever that part is built in.
    for (std::size_t i = free.size(); i > 1; --i)
        std::swap(free[i - 1], free[urand(0, i - 1)]);
#if __has_include("CoaWorldPvpRegulars.h")
    std::stable_partition(free.begin(), free.end(),
                          [](Player* bot) { return CoaWorldIsPvpRegular(bot->GetGUID().GetCounter()); });
#endif

    // The teams that play are a share of the bots; the others there are wait for a player.
    CoaArenaRules::Asked const twos{sPlayerbotAIConfig.randomBotArenaTeam2v2Count,
                                    sPlayerbotAIConfig.randomBotArenaTeam2v2Count == CoaArenaRules::TEAMS_BY_SHARE,
                                    sPlayerbotAIConfig.randomBotAutoJoinBGRatedArena2v2Count != 0};
    CoaArenaRules::Asked const threes{sPlayerbotAIConfig.randomBotArenaTeam3v3Count,
                                      sPlayerbotAIConfig.randomBotArenaTeam3v3Count == CoaArenaRules::TEAMS_BY_SHARE,
                                      sPlayerbotAIConfig.randomBotAutoJoinBGRatedArena3v3Count != 0};
    static CoaArenaRules::Steady steady;
    uint32 const population = steady.Update(
        CoaArenaRules::Population(GetTargetBotCount(), sPlayerbotAIConfig.randomBotArenaPct, bots,
                                  sPlayerbotAIConfig.randomBotArenaMaxPctOfLevel60));
    CoaArenaRules::Teams const playing = CoaArenaRules::Playing(population, twos, threes);
    // Each format apart: a count of the owner's own is made whole, whatever the sides.
    RandomPlayerbotFactory::SetArenaTeamTargets(
        {CoaArenaRules::There(playing.two, twos, bots), CoaArenaRules::There(playing.three, threes, bots)}, playing,
        twos.ours, threes.ours, bySide);

    static time_t saidAt = 0;
    if (time(nullptr) >= saidAt + HOUR)
    {
        saidAt = time(nullptr);
        auto const running = [this](BattlegroundQueueTypeId queue)
        { return BattlegroundData[queue][CoaArenaPairing::Bracket()].ratedArenaInstanceCount; };
        LOG_INFO("playerbots.coa", "arenas: {} matches 2v2, {} matches 3v3, teams {}/{}, {} 2v2 and {} 3v3 of them play "
                 "between bots, {} pvp regulars of {} bots",
                 running(BATTLEGROUND_QUEUE_2v2),
                 running(BATTLEGROUND_QUEUE_3v3),
                 RandomPlayerbotFactory::GetBotArenaTeamCount(ARENA_TYPE_2v2) +
                     RandomPlayerbotFactory::GetBotArenaTeamCount(ARENA_TYPE_3v3),
                 RandomPlayerbotFactory::ArenaTeamTarget(ARENA_TYPE_2v2) +
                     RandomPlayerbotFactory::ArenaTeamTarget(ARENA_TYPE_3v3),
                 RandomPlayerbotFactory::ArenaTeamsToPlay(ARENA_TYPE_2v2).size(),
                 RandomPlayerbotFactory::ArenaTeamsToPlay(ARENA_TYPE_3v3).size(), regulars, bots);
    }

    // A player's friend, or a bot in the Dungeon Finder or offered by it: somebody counts on it.
    auto const isCountedOn = [this](Player* bot)
    {
        if (sLFGMgr->GetState(bot->GetGUID()) != lfg::LFG_STATE_NONE || CoaLfgOfferedToOther(bot, nullptr))
            return true;
        return std::any_of(players.begin(), players.end(), [bot](Player* player)
                           { return player && player->GetSocial() && player->GetSocial()->HasFriend(bot->GetGUID()); });
    };

    // Makes room for a member of that side: the last of the free bots that nobody would miss.
    auto const makeRoom = [&](TeamId side)
    {
        if (currentBots.size() < GetTargetBotCount())
            return true;
        for (std::size_t i = free.size(); i > 0; --i)
        {
            Player* bot = free[i - 1];
            PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
            uint32 const low = bot->GetGUID().GetCounter();
            if (bot->GetTeamId() != side || !currentBots.contains(low) || !CoaWorld::IsFreeBot(bot) ||
                CoaWorldIsBotHeld(low) || CoaBotLoan::IsWorldBotLent(bot->GetGUID()) ||
                RandomBotLevelMgr::IsHeld(bot->GetGUID()) || sCoaMissionMgr.IsOnMission(bot) || botAI->IsInRealGuild() ||
                botAI->HasPlayerNearby(150.0f) || isCountedOn(bot))
                continue;
            free.erase(free.begin() + (i - 1));
            SetEventValue(low, "add", 0, 0);
            currentBots.erase(low);
            LogoutPlayerBot(bot->GetGUID());
            return true;
        }
        return false;
    };

    std::pair<ArenaType, uint32> const formats[] = {
        {ARENA_TYPE_2v2, sPlayerbotAIConfig.randomBotAutoJoinBGRatedArena2v2Count},
        {ARENA_TYPE_3v3, sPlayerbotAIConfig.randomBotAutoJoinBGRatedArena3v3Count},
        {ARENA_TYPE_5v5, sPlayerbotAIConfig.randomBotAutoJoinBGRatedArena5v5Count}};
    uint32 logins = 0;
    for (auto const& [type, count] : formats)
    {
        if (!count)
            continue;
        std::vector<ArenaTeam*> teams = RandomPlayerbotFactory::ArenaTeamsToPlay(type);
        std::size_t const toPlay = teams.size();
        // Then those a player may meet, as many as the server has teams.
        for (ArenaTeam* team : RandomPlayerbotFactory::ArenaTeamsForPlayers(type))
            if (teams.size() < RandomPlayerbotFactory::ArenaTeamTarget(type))
                teams.push_back(team);
        for (std::size_t i = 0; i < teams.size(); ++i)
        {
            ArenaTeam* team = teams[i];
            if (Player* captain = ObjectAccessor::FindConnectedPlayer(team->GetCaptain()))
                if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(captain))
                    // Awake between its matches, ready for the next (AllowActive). Asleep, a captain that queues its team
                    // itself never would, not even for a player.
                    botAI->coaArenaCaptain = i < toPlay || !CoaArenaPairing::Enabled();

            // The captain, then as many others as a match takes.
            std::vector<ObjectGuid> members{team->GetCaptain()};
            uint32 online = 0;
            for (ArenaTeamMember const& member : team->GetMembers())
            {
                online += ObjectAccessor::FindConnectedPlayer(member.Guid) || currentBots.contains(member.Guid.GetCounter());
                if (member.Guid != team->GetCaptain())
                    members.push_back(member.Guid);
            }
            for (ObjectGuid const& guid : members)
            {
                uint32 const low = guid.GetCounter();
                CharacterCacheEntry const* character = sCharacterCache->GetCharacterCacheByGuid(guid);
                if (logins >= 10 || (online >= uint32(type) && guid != team->GetCaptain()))
                    break;
                if (ObjectAccessor::FindConnectedPlayer(guid) || currentBots.contains(low) || !character ||
                    CoaWorldIsBotHeld(low) || !sPlayerbotAIConfig.IsInRandomAccountList(character->AccountId) ||
                    !makeRoom(Player::TeamIdForRace(character->Race)))
                    continue;

                SetEventValue(low, "add", 1, sPlayerbotAIConfig.permanentlyInWorldTime);
                SetEventValue(low, "logout", 0, 0);
                currentBots.insert(low);
                AddPlayerBot(guid, 0);
                ++logins;
                ++online;
            }
        }
    }
    if (logins)
        LOG_INFO("playerbots.coa", "arenas: {} team members brought online, {} bots of {}", logins, currentBots.size(),
                 GetTargetBotCount());

    // The teams fill up here: only a login gave a bot its team, so one that reached level 60 in the world waited for its
    // next. The world picks the PvP regulars two minutes after the start: nobody is drawn before that.
    static uint32 passes = 0;
    if (++passes < 4)
        return;
    std::array<uint32, 2> seats{RandomPlayerbotFactory::MissingArenaSeats(TEAM_ALLIANCE),
                                RandomPlayerbotFactory::MissingArenaSeats(TEAM_HORDE)};
    uint32 drawn = 0;
    for (Player* bot : free)
    {
        uint32& left = seats[bot->GetTeamId() == TEAM_HORDE ? 1 : 0];
        // Not one at an event or lent to another module.
        if (!left || drawn >= 10 || CoaWorld::IsBorrowedBot(bot->GetGUID()) ||
            CoaBotLoan::IsWorldBotLent(bot->GetGUID()))
            continue;
        --left;
        ++drawn;
        RandomPlayerbotFactory::AssignBotToArenaTeam(bot, true);
    }
}

void RandomPlayerbotMgr::InitArenaTeams()
{
    // Whether the bots that live for PvP come first in the teams: that part is CoA World's, built in or not.
#if __has_include("CoaWorldPvpRegulars.h")
    LOG_INFO("server.loading", "coa arenas: pvp regulars: on");
#else
    LOG_INFO("server.loading", "coa arenas: pvp regulars: off (CoaWorldPvpRegulars.h not in this build)");
#endif

    if (sPlayerbotAIConfig.deleteRandomBotArenaTeams)
    {
        RandomPlayerbotFactory::DeleteBotArenaTeams();
        return;
    }

    RandomPlayerbotFactory::LoadArenaTeamData();

    LOG_INFO("playerbots", "Bot arena teams: 2v2={}/{}, 3v3={}/{}, 5v5={}/{}",
             RandomPlayerbotFactory::GetBotArenaTeamCount(ARENA_TYPE_2v2), int32(sPlayerbotAIConfig.randomBotArenaTeam2v2Count),
             RandomPlayerbotFactory::GetBotArenaTeamCount(ARENA_TYPE_3v3), int32(sPlayerbotAIConfig.randomBotArenaTeam3v3Count),
             RandomPlayerbotFactory::GetBotArenaTeamCount(ARENA_TYPE_5v5), sPlayerbotAIConfig.randomBotArenaTeam5v5Count);
}

void RandomPlayerbotMgr::RandomTeleportForLevel(Player* bot) { TeleportForLevel(bot); }

void RandomPlayerbotMgr::RandomTeleportForLevelUp(Player* bot) { TeleportForLevel(bot); }

void RandomPlayerbotMgr::TeleportForLevel(Player* bot)
{
    if (bot->InBattleground())
        return;

    if (bot->GetLevel() >= 10 && urand(0, 100) < sPlayerbotAIConfig.probTeleToBankers * 100)
    {
        std::vector<WorldLocation> locs = sTravelMgr.GetCityLocations(bot);
        if (!locs.empty())
        {
            // 3.1.8: outdoors around the bank, not inside it (BankArrival): the home is set there too.
            for (WorldLocation& loc : locs)
                loc = BankArrival(loc);
            RandomTeleport(bot, locs, true, true);  // CoA 3.3.1: the arrival guard
            return;
        }
    }
    std::vector<WorldLocation> locs = sTravelMgr.GetTeleportLocations(bot);
    CoaWorldLevelingFilter(bot, locs);  // CoA World: the zones of its side's levelling route

    if (sPlayerbotAIConfig.randomBotConcentrateInPlayerZone && !locs.empty())
    {
        std::vector<WorldLocation> playerZoneLocs = GetPlayerZoneTeleportLocations(locs, bot);
        if (!playerZoneLocs.empty())
            locs = std::move(playerZoneLocs);
    }

    if (!locs.empty())
    {
        RandomTeleport(bot, locs, false, true);  // CoA 3.3.1: the arrival guard
        return;
    }
}

// World thread only: the snapshot of the real players' maps and zones that GetPlayerZoneTeleportLocations reads.
void RandomPlayerbotMgr::UpdatePlayerZones()
{
    std::set<std::pair<uint32, uint32>> playerMapZones;

    // players only ever holds real (non random bot) players and is maintained on login/logout, so
    // this is a pass over the online player list, not a world-wide scan.
    for (Player* player : players)
    {
        if (!player || !player->IsInWorld() || player->IsGameMaster())
            continue;

        Map* map = player->GetMap();
        if (!map)
            continue;

        // Instanceable maps (dungeons, raids, battlegrounds, arenas) are never valid targets: a
        // WorldLocation carries no instance id, so a bot would be sent to another instance of the
        // same map rather than to the player.
        if (map->Instanceable())
            continue;

        // Resolve the player zone the same way as the candidate locations below (unphased terrain),
        // so a player standing in a phased area still matches its underlying zone.
        uint32 zoneId = map->GetZoneId(PHASEMASK_NORMAL, player->GetPositionX(), player->GetPositionY(),
                                       player->GetPositionZ());
        playerMapZones.insert(std::make_pair(map->GetId(), zoneId));
    }

    std::lock_guard<std::mutex> lock(_playerZonesLock);
    _playerZones = std::move(playerMapZones);
}

// Returns the subset of teleport locations that lie in a zone currently occupied by a real
// (non-GM) player, so random bots can be gathered where players actually are. Returns an empty
// vector when no player is online or none of the locations match, letting the caller fall back
// to the default world-wide behaviour.
std::vector<WorldLocation> RandomPlayerbotMgr::GetPlayerZoneTeleportLocations(std::vector<WorldLocation> const& locs,
                                                                              Player* bot)
{
    // Called from the map update threads (RandomTeleportForLevel runs from bot actions): read the snapshot
    // UpdatePlayerZones takes on the world thread, never the player list itself.
    std::set<std::pair<uint32, uint32>> playerMapZones;
    {
        std::lock_guard<std::mutex> lock(_playerZonesLock);
        playerMapZones = _playerZones;
    }

    std::set<uint32> playerMaps;
    for (auto const& mapZone : playerMapZones)
        playerMaps.insert(mapZone.first);

    std::vector<WorldLocation> filtered;
    if (playerMapZones.empty())
        return filtered;

    for (WorldLocation const& loc : locs)
    {
        if (playerMaps.find(loc.GetMapId()) == playerMaps.end())
            continue;

        uint32 zoneId = sMapMgr->GetZoneId(PHASEMASK_NORMAL, loc);
        if (playerMapZones.find(std::make_pair(loc.GetMapId(), zoneId)) == playerMapZones.end())
            continue;

        // Skip enemy-faction zones, matching the check in RandomTeleport. This has to be done here:
        // the caller only falls back to normal teleporting when the filtered set is empty, so keeping
        // a hostile location would let the downstream team check drain the set and strand the bot.
        if (AreaTableEntry const* zone = sAreaTableStore.LookupEntry(zoneId))
        {
            if (zone->team == 4 && bot->GetTeamId() == TEAM_ALLIANCE)
                continue;

            if (zone->team == 2 && bot->GetTeamId() == TEAM_HORDE)
                continue;
        }

        filtered.push_back(loc);
    }

    return filtered;
}

void RandomPlayerbotMgr::RandomTeleportGrindForLevel(Player* bot)
{
    if (bot->InBattleground())
        return;

    std::vector<WorldLocation> locs = sTravelMgr.GetTeleportLocations(bot);
    CoaWorldLevelingFilter(bot, locs);  // CoA World: the zones of its side's levelling route
    LOG_DEBUG("playerbots", "Random teleporting bot {} for level {} ({} locations available)", bot->GetName().c_str(),
              bot->GetLevel(), locs.size());

    RandomTeleport(bot, locs, false, true);  // CoA 3.3.1: the arrival guard
}

void RandomPlayerbotMgr::RandomTeleport(Player* bot)
{
    if (bot->InBattleground())
        return;

    PerfMonitorOperation* pmo = sPerfMonitor.start(PERF_MON_RNDBOT, "RandomTeleport");
    std::vector<WorldLocation> locs;

    std::list<Unit*> targets;
    float range = sPlayerbotAIConfig.randomBotTeleportDistance;
    Acore::AnyUnitInObjectRangeCheck u_check(bot, range);
    Acore::UnitListSearcher<Acore::AnyUnitInObjectRangeCheck> searcher(bot, targets, u_check);
    Cell::VisitObjects(bot, searcher, range);

    if (!targets.empty())
    {
        for (Unit* unit : targets)
        {
            bot->UpdatePosition(*unit);
            FleeManager manager(bot, sPlayerbotAIConfig.sightDistance, 0, true);
            float rx, ry, rz;
            if (manager.CalculateDestination(&rx, &ry, &rz))
            {
                WorldLocation loc(bot->GetMapId(), rx, ry, rz);
                locs.push_back(loc);
            }
        }
    }
    else
    {
        RandomTeleportForLevel(bot);
    }

    if (pmo)
        pmo->finish();

    Refresh(bot);
}

void RandomPlayerbotMgr::Randomize(Player* bot)
{
    if (bot->InBattleground())
        return;

    // KeepRealGuildBots: a bot of a player's guild keeps its level, its place and its group.
    if (PlayerbotFactory::IsGuildKeptBot(bot))
    {
        Refresh(bot);
        return;
    }

    // A bot below level 3 is rebuilt from scratch, which rolls its level again
    // inside the configured range. When that range tops out below 3 the roll can
    // only return the bot to where it started, so a level 1 population could never
    // grow: every login rerolled the levels the bots had earned. Leave those bots
    // alone and let the branch below keep the level they reached.
    if ((bot->GetLevel() < 3 && bot->GetLevel() < sPlayerbotAIConfig.randomBotMaxLevel)
        || (bot->GetLevel() < 56 && bot->getClass() == CLASS_DEATH_KNIGHT))
    {
        RandomizeFirst(bot);
    }
    else if (bot->GetLevel() < sPlayerbotAIConfig.randomBotMaxLevel || !sPlayerbotAIConfig.downgradeMaxLevelBot)
    {
        uint8 level = bot->GetLevel();
        PlayerbotFactory factory(bot, level);
        factory.Randomize(true);
        // IncreaseLevel(bot);
    }
    else
    {
        RandomizeFirst(bot);
    }
}

void RandomPlayerbotMgr::IncreaseLevel(Player* bot)
{
    // KeepRealGuildBots: a bot of a player's guild keeps its level, its place and its group.
    if (PlayerbotFactory::IsGuildKeptBot(bot))
    {
        Refresh(bot);
        return;
    }

    uint32 maxLevel = sPlayerbotAIConfig.randomBotMaxLevel;
    if (maxLevel > sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL))
        maxLevel = sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL);

    PerfMonitorOperation* pmo = sPerfMonitor.start(PERF_MON_RNDBOT, "IncreaseLevel");
    uint32 lastLevel = GetValue(bot, "level");
    uint8 level = bot->GetLevel() + 1;
    if (level > maxLevel)
    {
        level = maxLevel;
    }
    if (lastLevel != level)
    {
        PlayerbotFactory factory(bot, level);
        factory.Randomize(true);
    }

    if (pmo)
        pmo->finish();
}

void RandomPlayerbotMgr::RandomizeFirst(Player* bot)
{
    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (!botAI)
        return;

    // KeepRealGuildBots: a bot of a player's guild keeps its level, its place and its group.
    if (PlayerbotFactory::IsGuildKeptBot(bot))
    {
        Refresh(bot);
        return;
    }

    uint32 maxLevel = sPlayerbotAIConfig.randomBotMaxLevel;
    if (maxLevel > sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL))
        maxLevel = sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL);

    // if lvl sync is enabled, max level is limited by online players lvl
    if (sPlayerbotAIConfig.syncLevelWithPlayers)
        maxLevel = std::max(sPlayerbotAIConfig.randomBotMinLevel,
                            std::min(playersLevel, sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL)));

    uint32 minLevel = sPlayerbotAIConfig.randomBotMinLevel;
    if (bot->getClass() == CLASS_DEATH_KNIGHT)
    {
        maxLevel = std::max(maxLevel, sWorld->getIntConfig(CONFIG_START_HEROIC_PLAYER_LEVEL));
        minLevel = std::max(minLevel, sWorld->getIntConfig(CONFIG_START_HEROIC_PLAYER_LEVEL));
    }

    // urand below asserts max >= min.
    minLevel = std::min(minLevel, maxLevel);

    PerfMonitorOperation* pmo = sPerfMonitor.start(PERF_MON_RNDBOT, "RandomizeFirst");

    uint32 level;

    if (sPlayerbotAIConfig.downgradeMaxLevelBot && bot->GetLevel() >= sPlayerbotAIConfig.randomBotMaxLevel)
    {
        if (bot->getClass() == CLASS_DEATH_KNIGHT)
        {
            level = sWorld->getIntConfig(CONFIG_START_HEROIC_PLAYER_LEVEL);
        }
        else
        {
            level = sPlayerbotAIConfig.randomBotMinLevel;
        }
    }
    else
    {
        uint32 roll = urand(1, 100);
        if (roll <= 100 * sPlayerbotAIConfig.randomBotMaxLevelChance)
        {
            level = maxLevel;
        }
        else if (roll <=
                 (100 * (sPlayerbotAIConfig.randomBotMaxLevelChance + sPlayerbotAIConfig.randomBotMinLevelChance)))
        {
            level = minLevel;
        }
        else
        {
            level = urand(minLevel, maxLevel);
        }
    }

    if (sPlayerbotAIConfig.disableRandomLevels)
    {
        level = bot->getClass() == CLASS_DEATH_KNIGHT ? std::max(sPlayerbotAIConfig.randombotStartingLevel,
                                                                 sWorld->getIntConfig(CONFIG_START_HEROIC_PLAYER_LEVEL))
                                                      : sPlayerbotAIConfig.randombotStartingLevel;
    }

    // Self-found: a new bot stays at the level it was made at, an older one at the level it earned.
    // CoA Live launch of a new realm (AiPlayerbot.CoaFreshStart.Enable): every bot, whatever the roll (no 60 on day one).
    // CoA World: a reroll too, whatever the roll (self-found 1-59: a roll of 60 is not self-found).
    if (PlayerbotFactory::SelfFoundAt(level) || PlayerbotFactory::IsSelfFoundBot(bot) ||
        sPlayerbotAIConfig.coaFreshStartEnable || CoaWorldPopulationIsReroll(bot))
        level = bot->GetLevel();

    SetValue(bot, "level", level);
    PlayerbotFactory factory(bot, level);
    factory.Randomize(false);

    uint32 randomTime =
        urand(sPlayerbotAIConfig.minRandomBotRandomizeTime, sPlayerbotAIConfig.maxRandomBotRandomizeTime);
    uint32 inworldTime =
        urand(sPlayerbotAIConfig.minRandomBotInWorldTime, sPlayerbotAIConfig.maxRandomBotInWorldTime);

    PlayerbotsDatabasePreparedStatement* stmt = PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_UPD_RANDOM_BOTS);
    stmt->SetData(0, randomTime);
    stmt->SetData(1, "bot_delete");
    stmt->SetData(2, bot->GetGUID().GetCounter());
    PlayerbotsDatabase.Execute(stmt);

    stmt = PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_UPD_RANDOM_BOTS);
    stmt->SetData(0, inworldTime);
    stmt->SetData(1, "logout");
    stmt->SetData(2, bot->GetGUID().GetCounter());
    PlayerbotsDatabase.Execute(stmt);

    // teleport to a random inn for bot level
    botAI->Reset(true);

    if (bot->GetGroup())
        botAI->LeaveOrDisbandGroup();

    if (pmo)
        pmo->finish();

    RandomTeleportForLevel(bot);
}

void RandomPlayerbotMgr::RandomizeMin(Player* bot)
{
    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (!botAI)
        return;

    // KeepRealGuildBots: a bot of a player's guild keeps its level, its place and its group.
    if (PlayerbotFactory::IsGuildKeptBot(bot))
    {
        Refresh(bot);
        return;
    }

    PerfMonitorOperation* pmo = sPerfMonitor.start(PERF_MON_RNDBOT, "RandomizeMin");
    uint32 level = sPlayerbotAIConfig.randomBotMinLevel;
    SetValue(bot, "level", level);
    PlayerbotFactory factory(bot, level);
    factory.Randomize(false);

    uint32 randomTime =
        urand(sPlayerbotAIConfig.minRandomBotRandomizeTime, sPlayerbotAIConfig.maxRandomBotRandomizeTime);
    uint32 inworldTime =
        urand(sPlayerbotAIConfig.minRandomBotInWorldTime, sPlayerbotAIConfig.maxRandomBotInWorldTime);

    PlayerbotsDatabasePreparedStatement* stmt = PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_UPD_RANDOM_BOTS);
    stmt->SetData(0, randomTime);
    stmt->SetData(1, "bot_delete");
    stmt->SetData(2, bot->GetGUID().GetCounter());
    PlayerbotsDatabase.Execute(stmt);

    stmt = PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_UPD_RANDOM_BOTS);
    stmt->SetData(0, inworldTime);
    stmt->SetData(1, "logout");
    stmt->SetData(2, bot->GetGUID().GetCounter());
    PlayerbotsDatabase.Execute(stmt);

    // teleport to a random inn for bot level
    botAI->Reset(true);

    if (bot->GetGroup())
        botAI->LeaveOrDisbandGroup();

    if (pmo)
        pmo->finish();
}

void RandomPlayerbotMgr::Clear(Player* bot)
{
    PlayerbotFactory factory(bot, bot->GetLevel());
    factory.ClearEverything();
}

uint32 RandomPlayerbotMgr::GetZoneLevel(uint16 mapId, float teleX, float teleY, float /*teleZ*/)
{
    uint32 maxLevel = sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL);

    uint32 level = 0;
    QueryResult results = WorldDatabase.Query(
        "SELECT AVG(t.minlevel) minlevel, AVG(t.maxlevel) maxlevel FROM creature c "
        "INNER JOIN creature_template t ON c.id = t.entry WHERE map = {} AND minlevel > 1 AND ABS(position_x - {}) < "
        "{} AND ABS(position_y - {}) < {}",
        mapId, teleX, sPlayerbotAIConfig.randomBotTeleportDistance / 2, teleY,
        sPlayerbotAIConfig.randomBotTeleportDistance / 2);

    if (results)
    {
        Field* fields = results->Fetch();
        uint8 minLevel = fields[0].Get<uint8>();
        uint8 maxLevel = fields[1].Get<uint8>();
        // Creature templates whose minimum level tops their maximum pull the averages the wrong way round.
        if (minLevel > maxLevel)
            std::swap(minLevel, maxLevel);
        level = urand(minLevel, maxLevel);
        if (level > maxLevel)
            level = maxLevel;
    }
    else
    {
        level = urand(1, maxLevel);
    }

    return level;
}

void RandomPlayerbotMgr::Refresh(Player* bot)
{
    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (!botAI)
        return;
    CoaHomeFromOutland(bot);  // CoA 3.2.2: a bot that got to map 530 or 571 anyway (a boat, a portal) goes home

    if (bot->isDead())
    {
        bot->ResurrectPlayer(1.0f);
        bot->SpawnCorpseBones();
        botAI->ResetStrategies(false);
    }

    // if (sPlayerbotAIConfig.disableRandomLevels)
    //     return;

    if (bot->InBattleground())
        return;

    LOG_DEBUG("playerbots", "Refreshing bot {} <{}>", bot->GetGUID().ToString().c_str(), bot->GetName().c_str());

    PerfMonitorOperation* pmo = sPerfMonitor.start(PERF_MON_RNDBOT, "Refresh");

    botAI->Reset();

    CoaEconomy::Upkeep::Repair(bot);  // CoA Economy 3.4.6: paid with BotRepairs.Paid
    bot->SetFullHealth();
    // --- CoA World (CoA Monde session) ---
    // A High Risk / War Mode bot keeps PvP on after its revive (Discord: High Risk aura, no PvP flag).
    CoaResetBotPvp(bot);
    // --- end CoA World ---

    // The full-bags clean-up belongs to the "maintenance" strategy, which no random bot is given: run it
    // here, with the repair. It does nothing below 90% of the bag space.
    botAI->DoSpecificAction("smart destroy item", Event(), true);

    PlayerbotFactory factory(bot, bot->GetLevel());
    factory.Refresh();

    if (bot->GetMaxPower(POWER_MANA) > 0)
        bot->SetPower(POWER_MANA, bot->GetMaxPower(POWER_MANA));

    if (bot->GetMaxPower(POWER_ENERGY) > 0)
        bot->SetPower(POWER_ENERGY, bot->GetMaxPower(POWER_ENERGY));

    uint32 money = bot->GetMoney();
    // --- CoA Economy --- (the return-to-town pocket money, scaled as the starting gold)
    bot->SetMoney(money + CoaEconomyRules::ScaleBotGold(uint32(500 * sqrt(urand(1, bot->GetLevel() * 5))),
                                                        CoaBotStartGoldPercent()));
    CoaEconomy::Upkeep::LuxuryMount(bot);  // 3.4.6: a rich bot buys a vendor mount (LuxuryMounts.Enable)
    // --- end CoA Economy ---

    if (bot->GetGroup())
        botAI->LeaveOrDisbandGroup();

    if (pmo)
        pmo->finish();
}

bool RandomPlayerbotMgr::IsRandomBot(Player* bot)
{
    if (bot && GET_PLAYERBOT_AI(bot))
    {
        if (IsSelfBot(bot))
            return false;
    }
    if (bot)
    {
        return IsRandomBot(bot->GetGUID().GetCounter());
    }

    return false;
}

bool RandomPlayerbotMgr::IsRandomBot(ObjectGuid::LowType bot)
{
    // Cheap set lookup first: most callers ask about players that are not current random bots.
    if (!currentBots.contains(bot))
        return false;

    ObjectGuid guid = ObjectGuid::Create<HighGuid::Player>(bot);
    return sPlayerbotAIConfig.IsInRandomAccountList(sCharacterCache->GetCharacterAccountIdByGuid(guid));
}

bool RandomPlayerbotMgr::IsAddclassBot(Player* bot)
{
    if (bot && GET_PLAYERBOT_AI(bot))
    {
        if (IsSelfBot(bot))
            return false;
    }
    if (bot)
    {
        return IsAddclassBot(bot->GetGUID().GetCounter());
    }

    return false;
}

bool RandomPlayerbotMgr::IsAddclassBot(ObjectGuid::LowType bot)
{
    ObjectGuid guid = ObjectGuid::Create<HighGuid::Player>(bot);

    // Check the cache with faction considerations (CoA 3.2.2: the CoA classes too)
    for (uint8 claz = CLASS_WARRIOR; claz < MAX_CLASSES; claz++)
    {
        if (!CoaAddclassCacheClass(claz, MAX_CLASSES))
            continue;

        for (uint8 isAlliance = 0; isAlliance <= 1; isAlliance++)
        {
            if (addclassCache[GetTeamClassIdx(isAlliance, claz)].find(guid) !=
                addclassCache[GetTeamClassIdx(isAlliance, claz)].end())
            {
                return true;
            }
        }
    }

    // If not in cache, check the account type
    uint32 accountId = sCharacterCache->GetCharacterAccountIdByGuid(guid);
    if (accountId && IsAccountType(accountId, 2)) // Type 2 = AddClass
    {
        return true;
    }

    return false;
}

void RandomPlayerbotMgr::GetBots()
{
    if (!currentBots.empty())
        return;

    PlayerbotsDatabasePreparedStatement* stmt =
        PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_SEL_RANDOM_BOTS_BY_OWNER_AND_EVENT);
    stmt->SetData(0, 0);
    stmt->SetData(1, "add");
    uint32 maxAllowedBotCount = GetTargetBotCount();
    if (PreparedQueryResult result = PlayerbotsDatabase.Query(stmt))
    {
        do
        {
            Field* fields = result->Fetch();
            uint32 bot = fields[0].Get<uint32>();
            if (GetEventValue(bot, "add"))
                currentBots.insert(bot);

            if (currentBots.size() >= maxAllowedBotCount)
                break;
        } while (result->NextRow());
    }
}

std::vector<uint32> RandomPlayerbotMgr::GetBgBots(uint32 bracket)
{
    // if (!currentBgBots.empty()) return currentBgBots;

    std::vector<uint32> BgBots;

    PlayerbotsDatabasePreparedStatement* stmt =
        PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_SEL_RANDOM_BOTS_BY_EVENT_AND_VALUE);
    stmt->SetData(0, "bg");
    stmt->SetData(1, bracket);
    if (PreparedQueryResult result = PlayerbotsDatabase.Query(stmt))
    {
        do
        {
            Field* fields = result->Fetch();
            uint32 bot = fields[0].Get<uint32>();
            BgBots.push_back(bot);
        } while (result->NextRow());
    }

    return BgBots;
}

CachedEvent* RandomPlayerbotMgr::FindEvent(uint32 bot, std::string const& event)
{
    BotEventCache& cache = eventCache[bot];

    // Load once
    if (!cache.loaded)
    {
        cache.events.clear();

        PlayerbotsDatabasePreparedStatement* stmt =
            PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_SEL_RANDOM_BOTS_BY_OWNER_AND_BOT);
        stmt->SetData(0, 0);
        stmt->SetData(1, bot);

        if (PreparedQueryResult result = PlayerbotsDatabase.Query(stmt))
        {
            do
            {
                Field* fields = result->Fetch();

                CachedEvent e;
                e.value = fields[1].Get<uint32>();
                e.lastChangeTime = fields[2].Get<uint32>();
                e.validIn = fields[3].Get<uint32>();
                e.data = fields[4].Get<std::string>();

                cache.events.emplace(fields[0].Get<std::string>(), std::move(e));
            } while (result->NextRow());
        }

        cache.loaded = true;
    }

    auto it = cache.events.find(event);
    if (it == cache.events.end())
        return nullptr;

    CachedEvent& e = it->second;

    // remove expired events
    if (e.validIn && (NowSeconds() - e.lastChangeTime) >= e.validIn &&
        event != "specNo" && event != "specLink" && event != "coa_manual_spec")
    {
        cache.events.erase(it);
        return nullptr;
    }

    return &e;
}

bool RandomPlayerbotMgr::IsSpecPvp(uint32 bot, uint8 cls)
{
    if (sPlayerbotAIConfig.coaGearByContent && GetValue(bot, "coaGearPvp"))
        return true;
    uint32 stored = GetValue(bot, "specNo");
    if (!stored)
        return false;
    uint32 specIndex = stored - 1;
    std::string const& name = sPlayerbotAIConfig.premadeSpecName[cls][specIndex];
    return !name.empty() && name.find("pvp") != std::string::npos;
}

uint32 RandomPlayerbotMgr::GetEventValue(uint32 bot, std::string const& event)
{
    std::lock_guard<std::mutex> lock(eventCacheLock);
    if (CachedEvent* e = FindEvent(bot, event))
        return e->value;

    return 0;
}

std::string RandomPlayerbotMgr::GetEventData(uint32 bot, std::string const& event)
{
    std::lock_guard<std::mutex> lock(eventCacheLock);
    if (CachedEvent* e = FindEvent(bot, event))
        return e->data;

    return "";
}

uint32 RandomPlayerbotMgr::SetEventValue(uint32 bot, std::string const& event, uint32 value, uint32 validIn,
                                         std::string const& data)
{
    // CoA 3.2.2: one statement, no transaction of a DELETE then an INSERT: thousands of bots logging in at once made
    // those deadlock (error 1213). The row is kept unique by (owner, bot, event) (2026_11_24_00_coa_random_bots_unique);
    // a database without that key yet (the SQL update not applied) keeps the old DELETE then INSERT.
    static std::once_flag keyChecked;
    static bool uniqueKey = false;
    std::call_once(keyChecked, []()
    {
        uniqueKey = PlayerbotsDatabase.Query(
                        "SELECT 1 FROM information_schema.statistics WHERE table_schema = DATABASE() AND "
                        "table_name = 'playerbots_random_bots' AND index_name = 'owner_bot_event'") != nullptr;
        LOG_INFO("server.loading", "Playerbots: random bot events written {}", uniqueKey ?
                 "in one statement (unique key owner_bot_event)" :
                 "by DELETE then INSERT (apply 2026_11_24_00_coa_random_bots_unique.sql for the unique key)");
    });
    if (!uniqueKey)
    {
        PlayerbotsDatabaseTransaction trans = PlayerbotsDatabase.BeginTransaction();
        PlayerbotsDatabasePreparedStatement* stmt =
            PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_DEL_RANDOM_BOTS_BY_OWNER_AND_EVENT);
        stmt->SetData(0, 0);
        stmt->SetData(1, bot);
        stmt->SetData(2, event.c_str());
        trans->Append(stmt);
        if (value)
        {
            stmt = PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_INS_RANDOM_BOTS);
            stmt->SetData(0, 0);
            stmt->SetData(1, bot);
            stmt->SetData(2, NowSeconds());
            stmt->SetData(3, validIn);
            stmt->SetData(4, event.c_str());
            stmt->SetData(5, value);
            if (!data.empty())
                stmt->SetData(6, data.c_str());
            else
                stmt->SetData(6);  // NULL
            trans->Append(stmt);
        }
        PlayerbotsDatabase.CommitTransaction(trans);
    }
    else if (!value)
    {
        PlayerbotsDatabasePreparedStatement* stmt =
            PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_DEL_RANDOM_BOTS_BY_OWNER_AND_EVENT);
        stmt->SetData(0, 0);
        stmt->SetData(1, bot);
        stmt->SetData(2, event.c_str());
        PlayerbotsDatabase.Execute(stmt);
    }
    else
    {
        std::string safeEvent = event;
        PlayerbotsDatabase.EscapeString(safeEvent);
        std::string safeData = data;
        if (!safeData.empty())
            PlayerbotsDatabase.EscapeString(safeData);
        PlayerbotsDatabase.Execute(Acore::StringFormat(
            "INSERT INTO playerbots_random_bots (owner, bot, time, validIn, event, value, data) "
            "VALUES (0, {}, {}, {}, '{}', {}, {}) ON DUPLICATE KEY UPDATE time = VALUES(time), "
            "validIn = VALUES(validIn), value = VALUES(value), data = VALUES(data)",
            bot, NowSeconds(), validIn, safeEvent, value, safeData.empty() ? std::string("NULL") : "'" + safeData + "'"));
    }

    // Update in-memory cache
    std::lock_guard<std::mutex> lock(eventCacheLock);
    // The rows are read first: a bot whose first access is a write (the arena captains at startup) hid all its others.
    FindEvent(bot, event);
    BotEventCache& cache = eventCache[bot];

    if (!value)
    {
        cache.events.erase(event);
        return 0;
    }

    CachedEvent& e = cache.events[event];  // create-on-write is OK here
    e.value = value;
    e.lastChangeTime = NowSeconds();
    e.validIn = validIn;
    e.data = data;

    return value;
}

uint32 RandomPlayerbotMgr::GetValue(uint32 bot, std::string const& type) { return GetEventValue(bot, type); }

uint32 RandomPlayerbotMgr::GetValue(Player* bot, std::string const& type)
{
    return GetValue(bot->GetGUID().GetCounter(), type);
}

std::string RandomPlayerbotMgr::GetData(uint32 bot, std::string const& type) { return GetEventData(bot, type); }

void RandomPlayerbotMgr::SetValue(uint32 bot, std::string const& type, uint32 value, std::string const& data)
{
    SetEventValue(bot, type, value, sPlayerbotAIConfig.maxRandomBotInWorldTime, data);
}

void RandomPlayerbotMgr::SetValue(Player* bot, std::string const& type, uint32 value, std::string const& data)
{
    SetValue(bot->GetGUID().GetCounter(), type, value, data);
}

void RandomPlayerbotMgr::SetPermanentValue(uint32 guid, std::string const& type, uint32 value, std::string const& data)
{
    SetEventValue(guid, type, value, 0, data);
}

bool RandomPlayerbotMgr::HandlePlayerbotConsoleCommand(ChatHandler* handler, char const* args)
{
    if (!sPlayerbotAIConfig.enabled)
    {
        LOG_ERROR("playerbots", "Playerbots system is currently disabled!");
        return false;
    }

    if (!args || !*args)
    {
        LOG_ERROR("playerbots", "Usage: rndbot stats/update/reset/init/refresh/add/remove");
        return false;
    }

    std::string const cmd = args;

    if (cmd == "memory")
    {
        // Bounded, read-only sample; never evaluate calculated values or modify bot state.
        handler->PSendSysMessage("Random bots online: {}", sRandomPlayerbotMgr.playerBots.size());
        std::map<std::string, uint32> counts;
        uint32 sampled = 0;
        uint64 spells = 0;
        uint64 values = 0;
        for (auto const& [guid, bot] : sRandomPlayerbotMgr.playerBots)
        {
            PlayerbotAI* ai = GET_PLAYERBOT_AI(bot);
            if (!ai)
                continue;
            spells += bot->GetSpellMap().size();
            for (std::string const& name : ai->GetAiObjectContext()->GetValues())
            {
                ++counts[name.substr(0, name.find("::"))];
                ++values;
            }
            if (++sampled == 100)
                break;
        }
        handler->PSendSysMessage("Bot memory sample: {} bots, {} cached values, {} learned spells. "
            "Inline sizes (exclude heap allocations): Player={} AI={} Session={}",
            sampled, values, spells, sizeof(Player), sizeof(PlayerbotAI), sizeof(WorldSession));
        uint64 grids = 0;
        uint64 creatures = 0;
        uint64 gameObjects = 0;
        sMapMgr->DoForAllMaps([&](Map* map)
        {
            grids += map->GetLoadedGridsCount();
            creatures += map->GetCreatureBySpawnIdStore().size();
            gameObjects += map->GetGameObjectBySpawnIdStore().size();
        });
        handler->PSendSysMessage("Shared world: {} loaded grids, {} spawned creatures, {} spawned gameobjects",
            grids, creatures, gameObjects);
        std::vector<std::pair<std::string, uint32>> sorted(counts.begin(), counts.end());
        std::sort(sorted.begin(), sorted.end(), [](auto const& left, auto const& right)
        {
            return left.second > right.second;
        });
        for (std::size_t index = 0; index < std::min<std::size_t>(20, sorted.size()); ++index)
            handler->PSendSysMessage("Cache {}: {} instances", sorted[index].first, sorted[index].second);
        return true;
    }

    if (cmd == "reset")
    {
        PlayerbotsDatabase.Execute(PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_DEL_RANDOM_BOTS));
        {
            std::lock_guard<std::mutex> lock(sRandomPlayerbotMgr.eventCacheLock);
            // Known to be empty, not to be read again: the DELETE above may still be on its way.
            for (auto& entry : sRandomPlayerbotMgr.eventCache)
                entry.second = BotEventCache{true, {}};
        }
        LOG_INFO("playerbots", "Random bots were reset for all players. Please restart the Server.");
        return true;
    }

    if (cmd == "stats")
    {
        sRandomPlayerbotMgr.PrintStats();
        // activatePrintStatsThread();
        return true;
    }

    if (cmd == "reload")
    {
        sPlayerbotAIConfig.Initialize();
        return true;
    }

    if (cmd == "update")
    {
        sRandomPlayerbotMgr.UpdateAIInternal(0);
        return true;
    }

    std::map<std::string, ConsoleCommandHandler> handlers;
    // handlers["initmin"] = &RandomPlayerbotMgr::RandomizeMin;
    handlers["init"] = &RandomPlayerbotMgr::RandomizeFirst;
    handlers["clear"] = &RandomPlayerbotMgr::Clear;
    handlers["levelup"] = handlers["level"] = &RandomPlayerbotMgr::IncreaseLevel;
    handlers["refresh"] = &RandomPlayerbotMgr::Refresh;
    handlers["teleport"] = &RandomPlayerbotMgr::RandomTeleportForLevel;
    // handlers["rpg"] = &RandomPlayerbotMgr::RandomTeleportForRpg;
    handlers["revive"] = &RandomPlayerbotMgr::Revive;
    handlers["grind"] = &RandomPlayerbotMgr::RandomTeleport;
    handlers["change_strategy"] = &RandomPlayerbotMgr::ChangeStrategy;

    for (std::map<std::string, ConsoleCommandHandler>::iterator j = handlers.begin(); j != handlers.end(); ++j)
    {
        std::string const prefix = j->first;
        if (cmd.find(prefix) != 0)
            continue;

        std::string const name = cmd.size() > prefix.size() + 1 ? cmd.substr(1 + prefix.size()) : "%";

        std::vector<uint32> botIds;
        for (std::vector<uint32>::iterator i = sPlayerbotAIConfig.randomBotAccounts.begin();
             i != sPlayerbotAIConfig.randomBotAccounts.end(); ++i)
        {
            uint32 account = *i;
            if (QueryResult results = CharacterDatabase.Query(
                    "SELECT guid FROM characters WHERE account = {} AND name like '{}'", account, name.c_str()))
            {
                do
                {
                    Field* fields = results->Fetch();

                    uint32 botId = fields[0].Get<uint32>();
                    ObjectGuid guid = ObjectGuid::Create<HighGuid::Player>(botId);
                    if (!sRandomPlayerbotMgr.IsRandomBot(guid.GetCounter()))
                    {
                        continue;
                    }
                    Player* bot = ObjectAccessor::FindPlayer(guid);
                    if (!bot)
                        continue;

                    botIds.push_back(botId);
                } while (results->NextRow());
            }
        }

        if (botIds.empty())
        {
            LOG_INFO("playerbots", "Nothing to do");
            return false;
        }

        uint32 processed = 0;
        for (std::vector<uint32>::iterator i = botIds.begin(); i != botIds.end(); ++i)
        {
            ObjectGuid guid = ObjectGuid::Create<HighGuid::Player>(*i);
            Player* bot = ObjectAccessor::FindPlayer(guid);
            if (!bot)
                continue;

            LOG_INFO("playerbots", "[{}/{}] Processing command {} for bot {}", processed++, botIds.size(), cmd.c_str(),
                     bot->GetName().c_str());

            ConsoleCommandHandler handler = j->second;
            (sRandomPlayerbotMgr.*handler)(bot);
        }

        return true;
    }

    // std::vector<std::string> messages = sRandomPlayerbotMgr.HandlePlayerbotCommand(args);
    // for (std::vector<std::string>::iterator i = messages.begin(); i != messages.end(); ++i)
    // {
    //     LOG_INFO("playerbots", "{}", i->c_str());
    // }
    return true;
}

void RandomPlayerbotMgr::HandleCommand(uint32 type, std::string const text, Player* fromPlayer, std::string channelName)
{
    // The sender needs guarding too: chatting right after a (GM/panel) teleport
    // reached LevelFor(from) with transient map/group state and crashed
    // (Andrew's repro, 2026-08-20). Symmetric to the per-bot guard below.
    if (!fromPlayer || !fromPlayer->IsInWorld() || fromPlayer->IsBeingTeleported() || !fromPlayer->FindMap())
        return;

    for (PlayerBotMap::const_iterator it = GetPlayerBotsBegin(); it != GetPlayerBotsEnd(); ++it)
    {
        Player* const bot = it->second;
        // Bots mid-login/logout sit in this map without a usable Player or AI.
        // Chatting during a login flood walked into them: GET_PLAYERBOT_AI
        // returned null and ->HandleCommand crashed the server (SIGSEGV 0x258,
        // 2026-08-20). Skip anything not fully in the world with an attached AI.
        if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported())
            continue;

        PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
        if (!botAI)
            continue;

        if (!channelName.empty())
        {
            if (ChannelMgr* cMgr = ChannelMgr::forTeam(bot->GetTeamId()))
            {
                Channel* chn = cMgr->GetChannel(channelName, bot);
                if (!chn)
                    continue;
            }
        }

        botAI->HandleCommand(type, text, fromPlayer);
    }
}

void RandomPlayerbotMgr::OnPlayerLogout(Player* player)
{
    coaXpTrack.erase(player->GetGUID().GetCounter());
    DisablePlayerBot(player->GetGUID());

    for (PlayerBotMap::const_iterator it = GetPlayerBotsBegin(); it != GetPlayerBotsEnd(); ++it)
    {
        Player* const bot = it->second;
        PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
        if (botAI && player == botAI->GetMaster())
        {
            botAI->SetMaster(nullptr);
            if (!bot->InBattleground())
            {
                botAI->ResetStrategies();
            }
        }
    }

    std::vector<Player*>::iterator i = std::find(players.begin(), players.end(), player);
    if (i != players.end())
        players.erase(i);
}

bool RandomPlayerbotMgr::CoaIsOrphanGroup(Group const* group, bool* left)
{
    if (left)
        *left = false;
    if (!group || group->isBGGroup() || group->isBFGroup() || group->isLFGGroup())
        return false;

    bool character = false, masterGone = false;
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
    {
        // FindConnectedPlayer also finds a player in a battleground (another group) or on a loading screen.
        if (Player* member = ObjectAccessor::FindConnectedPlayer(slot.guid))
        {
            // A player, a selfbot, or an alt or addclass bot, which is only online with its owner.
            PlayerbotAI* memberAI = GET_PLAYERBOT_AI(member);
            if (!memberAI || !IsRandomBot(member))
                return CoaOrphanRules::Orphan(true, false, false, false);
            // 3.3.1 (a player's report, Blackrock Mountain): the player who formed the raid left it with /leave; the
            // core keeps the bots' raid, all random bots, and they stood still for minutes, still following him.
            Player* master = memberAI->GetMaster();
            if (master && !GET_PLAYERBOT_AI(master) && master->GetGroup() != group &&
                master->GetOriginalGroup() != group)
                masterGone = true;
        }
        else if (!sPlayerbotAIConfig.IsInRandomAccountList(sCharacterCache->GetCharacterAccountIdByGuid(slot.guid)))
            character = true;
    }
    // 3.3.1: a group a real player was seen in, none left in it (/leave then a logout: the master was cleared).
    bool born = false;
    {
        std::lock_guard<std::mutex> guard(coaPlayerGroupsLock);
        born = coaPlayerGroups.count(group->GetGUID().GetCounter()) > 0;
    }
    if (left)
        *left = CoaOrphanRules::Left(false, character, masterGone, born);
    return CoaOrphanRules::Orphan(false, character, masterGone, born);
}

bool RandomPlayerbotMgr::CoaGroupHasRealPlayer(Group const* group)
{
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
        if (Player* member = ObjectAccessor::FindConnectedPlayer(slot.guid))
            if (IsRealPlayer(member))
                return true;
    return false;
}

// The core keeps a player who logs out in his raid, and the bots he left there had no master and stood still
// until he came back. One look per group, never per bot, so that the whole group goes at once.
void RandomPlayerbotMgr::CoaReleaseOrphanGroups()
{
    uint32 const delay = sPlayerbotAIConfig.coaOrphanGroupReleaseDelay;
    if (!delay)
    {
        coaOrphanGroups.clear();
        return;
    }

    time_t const now = time(nullptr);
    if (now < coaOrphanCheckAt)
        return;
    coaOrphanCheckAt = now + 10;

    // Groups of bots only, groups with a player connected and groups gone since the last pass drop out of the map.
    std::unordered_set<ObjectGuid::LowType> seen;
    std::unordered_map<ObjectGuid::LowType, time_t> orphans;
    std::vector<std::pair<Group*, time_t>> due;
    std::unordered_set<ObjectGuid::LowType> playerGroups;
    {
        std::lock_guard<std::mutex> guard(coaPlayerGroupsLock);
        playerGroups = coaPlayerGroups;
    }
    for (auto const& [guid, bot] : playerBots)
    {
        Group* group = bot ? bot->GetGroup() : nullptr;
        if (!group || !seen.insert(group->GetGUID().GetCounter()).second)
            continue;
        // 3.3.1: the mark of a group formed around a real player (a raid, a party he invited bots in, or joined).
        if (!group->isBGGroup() && !group->isBFGroup() && CoaGroupHasRealPlayer(group))
            playerGroups.insert(group->GetGUID().GetCounter());

        bool left = false;
        if (!CoaIsOrphanGroup(group, &left) || sLFGMgr->GetState(group->GetGUID()) != lfg::LFG_STATE_NONE)
            continue;

        auto const known = coaOrphanGroups.find(group->GetGUID().GetCounter());
        time_t const since = known != coaOrphanGroups.end() ? known->second : now;
        orphans.emplace(group->GetGUID().GetCounter(), since);
        // A player who left his group does not come back to it: his bots go after 30 seconds at most.
        if (now - since >= time_t(left ? std::min<uint32>(delay, 30) : delay))
            due.emplace_back(group, since);
    }
    coaOrphanGroups.swap(orphans);
    // Marks of the groups gone since the last pass go too (a group's id is never given again until a restart).
    for (auto it = playerGroups.begin(); it != playerGroups.end();)
        it = seen.count(*it) ? std::next(it) : playerGroups.erase(it);
    {
        std::lock_guard<std::mutex> guard(coaPlayerGroupsLock);
        coaPlayerGroups.swap(playerGroups);
    }

    uint32 released = 0;
    for (auto const& [group, since] : due)
    {
        if (released >= 1)  // one group per pass: each removal costs database queries of mod-coa-challenges
            break;

        // A member in a battleground is linked here through its original group only; a bot on its way
        // somewhere or held by a test bench goes on a later pass.
        ObjectGuid const groupGuid = group->GetGUID();
        std::vector<Player*> leaving;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (member && member->GetGroup() == group && IsRandomBot(member) && GetPlayerBot(member->GetGUID()) &&
                member->IsInWorld() && !member->IsBeingTeleported() && !RandomBotLevelMgr::IsHeld(member->GetGUID()))
                leaving.push_back(member);
        }
        if (leaving.empty())
            continue;
        ++released;

        // A leave as on /leave; the last ones disband the group, so it is never touched after the first one.
        for (Player* member : leaving)
            if (Group* current = member->GetGroup(); current && current->GetGUID() == groupGuid)
                member->RemoveFromGroup(GROUP_REMOVEMETHOD_LEAVE);

        uint32 left = 0;
        for (Player* member : leaving)
        {
            if (member->GetGroup())
                continue;

            ++left;
            // Back to the life of a random bot, as UpdateAIGroupMaster does for a bot out of its group.
            if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(member))
            {
                botAI->SetMaster(nullptr);
                botAI->Reset(true);
                botAI->ResetStrategies();
            }
        }
        LOG_INFO("playerbots.coa", "coa: released {} bots of a group whose players are offline or gone for {}s", left,
                 uint32(now - since));
    }
}

// Spells and auras of the CoA rulesets (core: src/server/coa/AscensionRulesets.cpp, ApplyRuleset).
namespace
{
constexpr uint32 COA_RULESET_HIGH_RISK = 1004019;
constexpr uint32 COA_RULESET_WAR_MODE = 1004119;
constexpr uint32 COA_RULESET_PVE = 9931032;
constexpr uint8 COA_RULESET_HIGH_RISK_MIN_LEVEL = 15;
}

// --- CoA World (CoA Monde session) ---
// The PvP flag follows the ruleset auras the bot has, as the core does at login and map change
// (AscensionRulesets.cpp, SyncRulesetPvP): the bot code resets PvP to the realm's default after a revive or a random
// teleport, which left High Risk bots unflagged on a PvE realm until their next ruleset check.
static void CoaSyncBotRulesetPvp(Player* bot)
{
    if (!bot || !bot->IsInWorld())
        return;
    bool const pveMarker = bot->HasAura(COA_RULESET_PVE);
    bool const inPvp = CoaInPvpRuleset(bot->HasAura(COA_RULESET_HIGH_RISK), bot->HasAura(COA_RULESET_WAR_MODE), pveMarker);
    int const change = CoaRulesetPvpFlagChange(inPvp, pveMarker, bot->HasPlayerFlag(PLAYER_FLAGS_IN_PVP));
    if (change > 0)
        bot->SetPlayerFlag(PLAYER_FLAGS_IN_PVP);
    else if (change < 0)
        bot->RemovePlayerFlag(PLAYER_FLAGS_IN_PVP);
    if (inPvp && !bot->IsPvP())
        bot->UpdatePvP(true, true);
}

// The realm's default PvP state for a random bot being reset, never off under a PvP ruleset.
static void CoaResetBotPvp(Player* bot)
{
    bool const inPvp = CoaInPvpRuleset(bot->HasAura(COA_RULESET_HIGH_RISK), bot->HasAura(COA_RULESET_WAR_MODE),
                                       bot->HasAura(COA_RULESET_PVE));
    bot->SetPvP(CoaBotPvpAfterReset(sWorld->IsPvPRealm(), inPvp));
    CoaSyncBotRulesetPvp(bot);
}
// --- end CoA World ---

// The core puts every character without a ruleset in PvE at login, bots included. With
// AiPlayerbot.CoaRulesetForBots, a share of the random bots is put in High Risk or War Mode instead: the bucket
// comes from the guid, so a bot keeps its ruleset from one login to the next, and changing the shares moves
// only the bots whose bucket changed side. Not in a battleground, in combat or dead.
void RandomPlayerbotMgr::CoaApplyRuleset(Player* bot)
{
    if (!sPlayerbotAIConfig.coaRulesetForBots || !bot || !bot->IsInWorld() || !IsRandomBot(bot))
        return;
    // CoA World: the flag is kept right in combat too (a High Risk bot fighting without it could not be attacked).
    CoaSyncBotRulesetPvp(bot);
    if (bot->InBattleground() || bot->InArena() || bot->IsInCombat() || !bot->IsAlive())
        return;

    uint32 const highRisk = std::min<uint32>(sPlayerbotAIConfig.coaRulesetHighRiskPct, 100);
    uint32 const warMode = std::min<uint32>(sPlayerbotAIConfig.coaRulesetWarModePct, 100 - highRisk);
    uint32 const bucket = (bot->GetGUID().GetCounter() * 2654435761u) % 100;
    // High Risk opens at level 15 (core: AscensionHighRiskPolicy.h); a younger bot of that bucket stays in PvE.
    uint32 const wanted = bucket < highRisk ? (bot->GetLevel() >= COA_RULESET_HIGH_RISK_MIN_LEVEL ? COA_RULESET_HIGH_RISK
                                                                                                    : COA_RULESET_PVE)
                        : bucket < highRisk + warMode ? COA_RULESET_WAR_MODE
                        : COA_RULESET_PVE;

    // High Risk put aside by the core (instance, battle): the core gives it back itself.
    if (AscensionRulesets::HighRiskSuspended(bot))
        return;
    bool const hasHighRisk = bot->HasAura(COA_RULESET_HIGH_RISK);
    bool const hasPve = bot->HasAura(COA_RULESET_PVE);
    bool const hasWarMode = bot->HasAura(COA_RULESET_WAR_MODE);
    bool const ok = wanted == COA_RULESET_HIGH_RISK ? hasHighRisk && !hasPve && !hasWarMode
                  : wanted == COA_RULESET_WAR_MODE ? hasWarMode && !hasPve && !hasHighRisk
                  : hasPve && !hasHighRisk;
    if (!ok)
    {
        // Through the core, as a player's choice: its checks, the PvP sync, mercenaries and level scaling.
        AscensionRulesets::Apply(bot, wanted == COA_RULESET_HIGH_RISK ? AscensionRulesets::Ruleset::HighRisk
                                      : wanted == COA_RULESET_WAR_MODE ? AscensionRulesets::Ruleset::WarMode
                                      : AscensionRulesets::Ruleset::PvE);
        LOG_DEBUG("playerbots", "coa: {} ruleset {}", bot->GetName(),
                  wanted == COA_RULESET_HIGH_RISK ? "High Risk" : wanted == COA_RULESET_WAR_MODE ? "War Mode" : "PvE");
    }

    // The core only puts the aura: on a PvE realm a High Risk or War Mode character was never flagged for PvP.
    // These bots keep the PvP flag on, as the rulesets mean on Ascension; PvE bots let it run out. CoA World: from
    // the auras the bot has, not the wanted ruleset, so a change the core refused never leaves High Risk unflagged.
    CoaSyncBotRulesetPvp(bot);
}

namespace
{
// The one-time regear of the 3.7.0 stat weights: who of the bots online still waits for it, and what it cost, for the
// line that says it is over. Marked in the world thread, geared in the maps' threads.
struct WeightRegear
{
    std::mutex lock;
    std::unordered_set<uint32> waiting;
    uint32 done = 0;
    uint32 totalMs = 0;
    uint32 maxMs = 0;
    time_t firstAt = 0;
    time_t lastAt = 0;
    time_t allInAt = 0;
    time_t lookedAt = 0;
    CoaWeightRegearLine said = CoaWeightRegearLine::None;
};
WeightRegear weightRegear;

// Marked and within what CoaUpdateGear gears: the mark can run out or the bot turn self-found while it waits.
bool WeightRegearPending(Player* bot)
{
    return bot && sPlayerbotAIConfig.IsInRandomAccountList(bot->GetSession()->GetAccountId()) &&
           CoaWeightRegearPossible(sRandomPlayerbotMgr.GetValue(bot, "coaGearScore") == COA_GEAR_SCORE_REGEAR,
                                   sPlayerbotAIConfig.coaGearByContent,
                                   PlayerbotFactory::SelfFoundAt(bot->GetLevel()) || PlayerbotFactory::IsSelfFoundBot(bot) ||
                                       PlayerbotFactory::IsGuildKeptBot(bot),
                                   bot->GetLevel());
}

void WeightRegearWaits(uint32 bot)
{
    std::lock_guard<std::mutex> guard(weightRegear.lock);
    weightRegear.waiting.insert(bot);
}

void WeightRegearDone(uint32 bot, uint32 ms)
{
    std::lock_guard<std::mutex> guard(weightRegear.lock);
    weightRegear.waiting.erase(bot);
    weightRegear.lastAt = time(nullptr);
    if (!weightRegear.done++)
        weightRegear.firstAt = weightRegear.lastAt;
    weightRegear.totalMs += ms;
    weightRegear.maxMs = std::max(weightRegear.maxMs, ms);
}
}  // namespace

// The end of the one-time regear, said once per start (CoaWeightRegearSays): everyone geared, nobody to gear, or the
// bots left that cannot be geared for now. The bots that come back later have theirs, and a line of their own.
void RandomPlayerbotMgr::CoaReportWeightRegear()
{
    using Line = CoaWeightRegearLine;
    std::lock_guard<std::mutex> guard(weightRegear.lock);
    time_t const now = time(nullptr);  // under the lock: never before lastAt
    if (weightRegear.said == Line::Over || weightRegear.said == Line::Nothing || now - weightRegear.lookedAt < MINUTE ||
        !botsIn.Update(playerBots.size(), GetMaxAllowedBotCount(), now))
        return;
    weightRegear.lookedAt = now;
    if (!weightRegear.allInAt)
        weightRegear.allInAt = now;
    std::erase_if(weightRegear.waiting, [this](uint32 bot)
                  { return !WeightRegearPending(GetPlayerBot(ObjectGuid::Create<HighGuid::Player>(bot))); });
    Line const line = CoaWeightRegearSays(weightRegear.said, weightRegear.done, weightRegear.waiting.size(),
                                          now - std::max(weightRegear.lastAt, weightRegear.allInAt));
    if (line == Line::None)
        return;
    weightRegear.said = line;
    if (line == Line::Nothing)
    {
        LOG_INFO("server.loading", "coa gear: new stat weights: nothing to re-gear among the bots online");
        return;
    }
    if (line == Line::StillWaiting)
    {
        uint32 dead = 0;
        uint32 grouped = 0;
        for (uint32 bot : weightRegear.waiting)
            if (Player* player = GetPlayerBot(ObjectGuid::Create<HighGuid::Player>(bot)))
            {
                if (!player->IsAlive())
                    ++dead;
                else if (InPlayersGroup(player))
                    ++grouped;
            }
        LOG_INFO("server.loading", "coa gear: new stat weights: {} bots re-geared, {} still waiting ({} dead, {} grouped "
                 "with a player, {} busy otherwise)", weightRegear.done, weightRegear.waiting.size(), dead, grouped,
                 weightRegear.waiting.size() - dead - grouped);
        return;
    }
    LOG_INFO("server.loading", "coa gear: new stat weights: {} bots re-geared in {} min ({} ms each on average, {} ms at "
             "most), none left among the bots online", weightRegear.done,
             (weightRegear.lastAt - weightRegear.firstAt + 59) / MINUTE, weightRegear.totalMs / weightRegear.done,
             weightRegear.maxMs);
}

void RandomPlayerbotMgr::CoaUpdateGear(Player* bot)
{
    // Any bot of a random bot account, those the LFG recruits out of the active list included; never a player's own
    // characters.
    if (!bot || !bot->IsInWorld() || !bot->IsAlive() || bot->IsInCombat() || bot->IsInFlight() || bot->GetLevel() < 10 ||
        !sPlayerbotAIConfig.IsInRandomAccountList(bot->GetSession()->GetAccountId()))
        return;
    // Self-found: a bot keeps the gear it found, PvP or not.
    if (PlayerbotFactory::SelfFoundAt(bot->GetLevel()) || PlayerbotFactory::IsSelfFoundBot(bot))
        return;
    // KeepRealGuildBots: so does a bot of a player's guild, alone, grouped or in a battleground.
    if (PlayerbotFactory::IsGuildKeptBot(bot))
        return;
    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (!botAI)
        return;

    // The player who groups the bot sets its item level; a High Risk bot stays in PvP gear with them.
    // AiPlayerbot.CoaGearMatchGroup = 0: a grouped bot keeps the gear it has, as on its own.
    Player* master = botAI->GetMaster();
    if (!sPlayerbotAIConfig.coaGearMatchGroup || !master || master == bot || GET_PLAYERBOT_AI(master) ||
        !bot->GetGroup() || master->GetGroup() != bot->GetGroup())
        master = nullptr;

    // AiPlayerbot.CoaGearHighRiskPvp = 0: a High Risk bot wears PvP gear only in a battleground or an arena, as the
    // others (the test servers' boss bench measures every bot in PvE gear).
    // A bot of an arena team that plays stays in it between its matches: the server queues two teams that meet at once,
    // and the time in the queue was the one its gear went on in.
    bool const pvp = (sPlayerbotAIConfig.coaGearHighRiskPvp && bot->HasAura(COA_RULESET_HIGH_RISK)) ||
                     (!IsRealPlayer(botAI->GetMaster()) && !InPlayersGroup(bot) && CoaArenaPairing::Plays(bot)) ||
                     bot->InBattleground() || bot->InArena() || bot->InBattlegroundQueue();

    // The level 60 honor sets: Knight-Lieutenant's (rare 66), Knight-Captain's (rare 68), Lieutenant Commander's
    // (rare 71), Marshal's (epic 71), Field Marshal's (epic 74) and their Horde counterparts.
    static std::array<std::pair<uint32, uint32>, 5> const tiers = {{
        { ITEM_QUALITY_RARE, 66 }, { ITEM_QUALITY_RARE, 68 }, { ITEM_QUALITY_RARE, 71 },
        { ITEM_QUALITY_EPIC, 71 }, { ITEM_QUALITY_EPIC, 74 } }};
    uint32 quality = 0;
    uint32 itemLevel = 0;
    if (master)
    {
        // The player's average item level, compared item by item: a gear score weighed by quality let green
        // items far above it in (a bot at 88 for a player at 72). In PvP, never under the first honor tier.
        uint32 sum = 0;
        uint32 count = 0;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            if (slot != EQUIPMENT_SLOT_BODY && slot != EQUIPMENT_SLOT_TABARD)
                if (Item* item = master->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                {
                    // A piece that scales with its wearer (heirlooms, CoA leveling legendaries) has a tiny base item
                    // level: it counts as a piece of the player's level, or the bots of a player in them stood naked.
                    ItemTemplate const* proto = item->GetTemplate();
                    // Test items far above any level (ilvl 435, 65535) are held to twice the player's level.
                    bool const scales = proto->ScalingStatDistribution || proto->Quality == ITEM_QUALITY_HEIRLOOM ||
                                        (proto->Quality >= ITEM_QUALITY_LEGENDARY && proto->ItemLevel < master->GetLevel());
                    uint32 const level = scales ? std::max<uint32>(proto->ItemLevel, master->GetLevel() + 5) : proto->ItemLevel;
                    sum += std::min<uint32>(level, master->GetLevel() * 2 + 20);
                    ++count;
                }
        if (!count)
            return;
        quality = ITEM_QUALITY_EPIC;
        // Never under the item level of the bot's own level: items carry about five more than their required level,
        // and a player at item level 22 left level 22 bots with nothing to wear (PTR, 07/10).
        itemLevel = std::max<uint32>(sum / count, bot->GetLevel() + 5);
        if (pvp && bot->GetLevel() >= 60)
            itemLevel = std::max(itemLevel, tiers[0].second);
    }
    else if (pvp && bot->GetLevel() >= 60)
    {
        // The tier follows the bot's best arena rating; without a team it is drawn once from the guid.
        uint32 rating = 0;
        for (uint8 slot = 0; slot <= ARENA_SLOT_5v5; ++slot)  // MAX_ARENA_SLOT reads the honor points too
            if (ArenaTeam* team = sArenaTeamMgr->GetArenaTeamById(bot->GetArenaTeamId(slot)))
                rating = std::max<uint32>(rating, team->GetRating());
        uint32 const tier = rating ? (rating < 1300 ? 0 : rating < 1500 ? 1 : rating < 1700 ? 2 : rating < 1900 ? 3 : 4)
                                   : (bot->GetGUID().GetCounter() * 2654435761u) % 4;
        quality = tiers[tier].first;
        itemLevel = tiers[tier].second;
    }

    uint32 const botId = bot->GetGUID().GetCounter();
    if (GetValue(botId, "coaGearPvp") == uint32(pvp) && GetValue(botId, "coaGearScore") == itemLevel)
        return;

    // A bot on its own keeps its PvP gear for 10 minutes out of a battleground and its queue: most queue again at
    // once, and each battleground cost two changes of some seventeen items (18,000 changes a night on the NUC).
    if (pvp)
        botAI->coaGearPvpSeenAt = getMSTime();
    else if (!master && botAI->coaGearPvpSeenAt && GetMSTimeDiffToNow(botAI->coaGearPvpSeenAt) < 10 * MINUTE * IN_MILLISECONDS)
        return;

    // Each change destroys and creates some seventeen items: one bot at a time on the whole server.
    static std::atomic<uint32> lastRegear{0};
    uint32 last = lastRegear.load();
    // A bot grouped with a player goes first: it waited behind the High Risk bots regeared after a restart.
    if (!master && (getMSTimeDiff(last, getMSTime()) < 1000 || !lastRegear.compare_exchange_strong(last, getMSTime())))
        return;

    uint32 const startedAt = getMSTime();
    bool const newWeights = GetValue(botId, "coaGearScore") == COA_GEAR_SCORE_REGEAR;
    SetEventValue(botId, "coaGearPvp", pvp, 30 * DAY);
    SetEventValue(botId, "coaGearScore", itemLevel, 30 * DAY);
    // The gear worn before is no longer destroyed first: a search that found nothing left the bot with its weapon
    // alone (Dungeon Finder, 22/12). The full search below swaps a piece only for the one it finds; what it took off
    // goes to the bags and is destroyed at the end, and a slot it found nothing for keeps its piece.
    std::vector<ObjectGuid> wornBefore;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        if (slot != EQUIPMENT_SLOT_BODY && slot != EQUIPMENT_SLOT_TABARD)
            if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                wornBefore.push_back(item->GetGUID());
    // The configured RandomGearScoreLimit applies to a bot out in the world, as in every other way of gearing a random
    // bot; a bot grouped under a player follows the player's item level (dungeons and raids), never this cap.
    uint32 const gearScoreLimit = !master && sPlayerbotAIConfig.randomGearScoreLimit
                                      ? PlayerbotFactory::CalcMixedGearScore(sPlayerbotAIConfig.randomGearScoreLimit,
                                                                            sPlayerbotAIConfig.randomGearQualityLimit)
                                      : 0;
    PlayerbotFactory factory(bot, bot->GetLevel(), quality, gearScoreLimit);
    factory.maxItemLevel = itemLevel;
    factory.preferResilience = pvp;
    factory.InitEquipment(false, false);
    // Slots nothing filled under the limit: the item level limit is loosened step by step (never removed while the
    // gear score limit stays), so a bot is never left without gear and never gets test or out-of-content items.
    auto emptySlots = [bot]()
    {
        uint32 empty = 0;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            if (slot != EQUIPMENT_SLOT_BODY && slot != EQUIPMENT_SLOT_TABARD &&
                !bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                ++empty;
        return empty;
    };
    for (uint32 step = 1; step <= 4 && emptySlots() > 3; ++step)
    {
        factory.maxItemLevel = itemLevel + itemLevel * 15 * step / 100;
        factory.InitEquipment(true, false);
    }
    // The pieces it bought that beat what the factory found go back on; what they replace goes like the rest.
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        if (slot != EQUIPMENT_SLOT_BODY && slot != EQUIPMENT_SLOT_TABARD)
            if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                wornBefore.push_back(item->GetGUID());
    CoaKeptGear::PutBack(bot, master ? itemLevel : 0);
    // The pieces taken off: in the bags now, destroyed as the regear always did, except those the bot bought: they wait
    // there for the other profile.
    for (ObjectGuid const& guid : wornBefore)
        if (Item* item = bot->GetItemByGuid(guid))
            if (!item->IsEquipped() && !CoaKeptGear::IsKept(item))
                bot->DestroyItem(item->GetBagSlot(), item->GetSlot(), true);
    factory.InitAmmo();
    if (bot->GetLevel() >= sPlayerbotAIConfig.minEnchantingBotLevel)
        factory.ApplyEnchantAndGemsNew();
    CoaEconomy::Upkeep::Repair(bot);  // CoA Economy 3.4.6: paid with BotRepairs.Paid
    uint32 const took = GetMSTimeDiffToNow(startedAt);
    if (newWeights)
    {
        SetEventValue(botId, "coaGearedWeights370", 1, 365 * DAY);
        WeightRegearDone(botId, took);
    }
    LOG_INFO("playerbots.coa", "coa gear: {} {} gear, item level limit {}{}{}, {} ms", bot->GetName(), pvp ? "PvP" : "PvE",
             itemLevel, master ? " (grouped)" : "", newWeights ? " (new stat weights)" : "", took);
}

void RandomPlayerbotMgr::OnBotLoginInternal(Player* const bot)
{
    if (_isBotLogging)
    {
        LOG_INFO("playerbots", "{}/{} Bot {} logged in", playerBots.size(),
                 sRandomPlayerbotMgr.GetMaxAllowedBotCount(), bot->GetName().c_str());

        if (playerBots.size() == sRandomPlayerbotMgr.GetMaxAllowedBotCount())
        {
            _isBotLogging = false;
        }
    }

    // Run guild recovery/assignment at login to handle empty guild tables after restart.
    if (sPlayerbotAIConfig.randomBotGuildCount > 0)
    {
        PlayerbotFactory factory(bot, bot->GetLevel());
        factory.InitGuild();
    }

    RandomPlayerbotFactory::AssignBotToArenaTeam(bot);
    CoaApplyRuleset(bot);

    // CoA starts Blood Elves in Deathknell and Draenei in Shadowglen (jealous-sound/azerothcore-wotlk-coa#6397). Bots
    // made before stayed at Sunstrider Isle or Ammen Vale, where no CoA quest awaits them, and stood there (Discord
    // 07/10): a low level random bot in Outland's map goes to its race's start.
    CoaHomeFromOutland(bot);  // CoA 3.2.2
    CoaRidingAtLogin(bot);    // CoA 3.2.2

    // A bot made before MaxPlayerLevel or RandomBotMaxLevel was lowered kept its level, since Randomize only
    // rebuilds a bot at the level it has: bring it down to the cap, gear, talents and spells redone.
    // Self-found: a bot keeps the level it earned, above the cap as well.
    if (IsRandomBot(bot) && !bot->InBattleground() && !bot->InArena() && GET_PLAYERBOT_AI(bot))
    {
        uint32 const levelCap = std::min<uint32>(sPlayerbotAIConfig.randomBotMaxLevel,
                                                 sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL));
        if (levelCap && bot->GetLevel() > levelCap && !PlayerbotFactory::SelfFoundAt(levelCap) &&
            !PlayerbotFactory::IsSelfFoundBot(bot) && !PlayerbotFactory::IsGuildKeptBot(bot) && !InPlayersGroup(bot))
        {
            uint32 const oldLevel = bot->GetLevel();
            if (bot->IsMounted())
                bot->Dismount();
            SetValue(bot, "level", levelCap);
            PlayerbotFactory factory(bot, levelCap);
            factory.Randomize(false);
            RandomTeleportForLevel(bot);
            LOG_INFO("playerbots", "coa: {} was level {}, above the cap {}: rebuilt at level {}", bot->GetName(),
                     oldLevel, levelCap, levelCap);
        }
    }

    // Once per bot for 2.0, a repair in place of a purge, which would lose the arena teams, ratings, PvP statistics
    // and achievements: a bot made by older versions loses the mounts and companions it piled up (1,224 on
    // average before jealous-sound#5107, each reloaded at every login), and one wearing gear above its level is
    // geared again.
    if (IsRandomBot(bot) && GetValue(bot, "coaRepaired") < 20)
    {
        SetEventValue(bot->GetGUID().GetCounter(), "coaRepaired", 20, 365 * DAY);
        std::vector<uint32> companions;
        std::vector<uint32> mounts;
        for (auto const& [spellId, playerSpell] : bot->GetSpellMap())
            if (playerSpell->State != PLAYERSPELL_REMOVED)
            {
                SkillLineAbilityMapBounds const bounds = sSpellMgr->GetSkillLineAbilityMapBounds(spellId);
                for (auto itr = bounds.first; itr != bounds.second; ++itr)
                {
                    if (itr->second->SkillLine == SKILL_COMPANIONS)
                        companions.push_back(spellId);
                    else if (itr->second->SkillLine == SKILL_MOUNTS)
                        mounts.push_back(spellId);
                }
            }
        // A bot rides one mount: it keeps a few, the companions all go.
        size_t const keptMounts = 4;
        if (companions.size() + mounts.size() > 20)
        {
            for (uint32 const spellId : companions)
                bot->removeSpell(spellId, SPEC_MASK_ALL, false);
            for (size_t i = keptMounts; i < mounts.size(); ++i)
                bot->removeSpell(mounts[i], SPEC_MASK_ALL, false);
            LOG_INFO("playerbots", "coa repair: {} drops {} companions and {} mounts", bot->GetName(), companions.size(),
                     mounts.size() > keptMounts ? mounts.size() - keptMounts : 0);
        }
        bool overLevel = false;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END && !overLevel; ++slot)
            if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                overLevel = item->GetTemplate()->RequiredLevel > bot->GetLevel();
        if (overLevel && !PlayerbotFactory::SelfFoundAt(bot->GetLevel()) && !PlayerbotFactory::IsSelfFoundBot(bot) &&
            !PlayerbotFactory::IsGuildKeptBot(bot))
        {
            PlayerbotFactory::DestroyEquippedGear(bot);
            PlayerbotFactory factory(bot, bot->GetLevel());
            factory.InitEquipment(false, false);
            factory.InitAmmo();
            LOG_INFO("playerbots", "coa repair: {} wore gear above level {}: geared again", bot->GetName(), bot->GetLevel());
        }
    }

    // Once per bot: a self-found random bot raised by Randomize before the fix of 22/12 was left with its starting
    // weapon alone (CoaSelfFound 0, CoaSelfFoundBotsPercent above 0); it is geared for its level, then lives self-found.
    if (IsRandomBot(bot) && !GetValue(bot, "coaNakedGeared") && GET_PLAYERBOT_AI(bot) && !bot->InBattleground() &&
        !bot->InArena())
    {
        SetEventValue(bot->GetGUID().GetCounter(), "coaNakedGeared", 1, 365 * DAY);
        if (PlayerbotFactory::GearCoaNakedSelfFoundBot(bot))
            LOG_INFO("playerbots", "coa repair: {} (level {}) wore its starting weapon alone: geared once for its level",
                     bot->GetName(), bot->GetLevel());
    }

    // Once per bot: the stat weights of a few specializations changed in 3.7.0 (CoaSpecStatWeightFixes.h); a random bot
    // of one of them still wore what the old weights chose. Its gear target is set to a value no target ever has, so
    // CoaUpdateGear gears it again at its own level and item level, one bot at a time, and marks it done then. (A bot
    // on its own in PvE aims at 0, which is also what an unset target reads: clearing it to 0 regeared nothing.) A
    // self-found bot, one under level 10 and all with AiPlayerbot.CoaGearByContent = 0 are asked for as well, and
    // geared again only once that is over. A player's alt is no random bot.
    // It waits for a chosen specialization: GetCoaSpecStrategyFor falls back to the class default.
    if (IsRandomBot(bot) && GET_PLAYERBOT_AI(bot))
    {
        uint32 const botId = bot->GetGUID().GetCounter();
        CoaSpecStrategy const* coa = GetCoaSpecStrategyFor(bot);
        switch (CoaWeightRegearAtLogin(GetValue(bot, "coaGearedWeights370") != 0,
                                       GetValue(bot, "coaGearScore") == COA_GEAR_SCORE_REGEAR,
                                       !IsCoaClass(bot) || GetAscensionActiveSpecialization(bot),
                                       coa && CoaSpecWeightsChanged370(coa->classId, coa->specId)))
        {
            case CoaWeightRegearStep::Done:
                SetEventValue(botId, "coaGearedWeights370", 1, 365 * DAY);
                break;
            case CoaWeightRegearStep::Ask:
                SetEventValue(botId, "coaGearScore", COA_GEAR_SCORE_REGEAR, 365 * DAY);
                break;
            case CoaWeightRegearStep::Nothing:
                break;
        }
    }
    // Asked for now or in an earlier session, and geared as soon as its turn comes.
    if (IsRandomBot(bot) && WeightRegearPending(bot))
        WeightRegearWaits(bot->GetGUID().GetCounter());

    // The core resets at login the talents of a character that spent more than its level allows (bots made by older
    // versions): the bot then stood without talents until its next randomize, up to 14 days later. It picks them now.
    // A CoA class has no talent tree but Character Advancement entries, set from our level builds: they were set only
    // on a level up or a change of specialization, so a bot made by an older version kept entries above its level or
    // missing ones. ApplyCoaTalents brings them to the build of its level, down and up.
    if (IsAscensionCustomClassId(bot->getClass()))
    {
        if (uint32 const changed = ApplyCoaTalents(bot))
            LOG_INFO("playerbots", "coa repair: {} (level {}) had {} Character Advancement entries off its build",
                     bot->GetName(), bot->GetLevel(), changed);
    }
    else if (IsRandomBot(bot) && bot->GetFreeTalentPoints() >= 5)
    {
        uint32 const freePoints = bot->GetFreeTalentPoints();
        PlayerbotFactory factory(bot, bot->GetLevel());
        factory.InitTalentsTree(true);
        LOG_INFO("playerbots", "coa repair: {} had {} free talent points: talents picked again", bot->GetName(), freePoints);
    }

    // Bots rebuilt under level 5 before 1.5 lost their CoA starter kit and still stand naked.
    PlayerbotFactory::DressNakedCoaStarter(bot);
    // And those brought down in level before 1.5.1 still carry the spell ranks of their old level.
    if (uint32 const dropped = PlayerbotFactory::DropCoaRanksAbove(bot, bot->GetLevel()))
        LOG_INFO("playerbots", "{} (level {}): {} spell ranks above its level removed", bot->GetName(),
                 uint32(bot->GetLevel()), dropped);

    if (sPlayerbotAIConfig.randomBotFixedLevel)
    {
        bot->SetPlayerFlag(PLAYER_FLAGS_NO_XP_GAIN);
    }
    else
    {
        bot->RemovePlayerFlag(PLAYER_FLAGS_NO_XP_GAIN);
    }
}

void RandomPlayerbotMgr::OnPlayerLogin(Player* player)
{
    uint32 botsNearby = 0;

    for (PlayerBotMap::const_iterator it = GetPlayerBotsBegin(); it != GetPlayerBotsEnd(); ++it)
    {
        Player* const bot = it->second;
        if (player == bot /* || GET_PLAYERBOT_AI(player)*/)  // TEST
            continue;

        Cell playerCell(player->GetPositionX(), player->GetPositionY());
        Cell botCell(bot->GetPositionX(), bot->GetPositionY());

        // if (playerCell == botCell)
        // botsNearby++;

        Group* group = bot->GetGroup();
        if (!group)
            continue;

        for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
        {
            Player* member = gref->GetSource();
            PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
            if (botAI && member == player && (!botAI->GetMaster() || GET_PLAYERBOT_AI(botAI->GetMaster())))
            {
                if (!bot->InBattleground())
                {
                    botAI->SetMaster(player);
                    botAI->ResetStrategies();
                    botAI->TellMasterGreeting(PlayerbotTextMgr::instance().GetBotTextOrDefault(
                        "hello", "Hello", {}));
                }

                break;
            }
        }
    }

    if (botsNearby > 100 && false)
    {
        WorldPosition botPos(player);

        // botPos.GetReachableRandomPointOnGround(player, sPlayerbotAIConfig.reactDistance * 2, true);

        // player->TeleportTo(botPos);
        // player->Relocate(botPos.coord_x, botPos.coord_y, botPos.coord_z, botPos.orientation);

        if (!player->GetFactionTemplateEntry())
        {
            botPos.GetReachableRandomPointOnGround(player, sPlayerbotAIConfig.reactDistance * 2, true);
        }
        else
        {
            std::vector<TravelDestination*> dests = TravelMgr::instance().getRpgTravelDestinations(player, true, true, 200000.0f);

            // No destination at all: drawing one from the empty list read out of it.
            if (dests.empty())
                botPos.GetReachableRandomPointOnGround(player, sPlayerbotAIConfig.reactDistance * 2, true);
            else
            do
            {
                RpgTravelDestination* dest = (RpgTravelDestination*)dests[urand(0, dests.size() - 1)];
                CreatureTemplate const* cInfo = dest->GetCreatureTemplate();
                if (!cInfo)
                    continue;

                FactionTemplateEntry const* factionEntry = sFactionTemplateStore.LookupEntry(cInfo->faction);
                ReputationRank reaction = Unit::GetFactionReactionTo(player->GetFactionTemplateEntry(), factionEntry);

                if (reaction > REP_NEUTRAL && dest->nearestPoint(&botPos)->GetMapId() == player->GetMapId())
                {
                    botPos = *dest->nearestPoint(&botPos);
                    break;
                }
            } while (true);
        }

        player->RemoveAurasWithInterruptFlags(AURA_INTERRUPT_FLAG_TELEPORTED | AURA_INTERRUPT_FLAG_CHANGE_MAP);
        player->TeleportTo(botPos);

        // player->Relocate(botPos.getX(), botPos.getY(), botPos.getZ(), botPos.getO());
    }

    if (IsRandomBot(player))
    {
        // ObjectGuid::LowType guid = player->GetGUID().GetCounter(); //not used, conditional could be rewritten for
        // simplicity. line marked for removal.
        CoaResetBotPvp(player);  // CoA World: the realm's PvP, but High Risk / War Mode keep it on at (re)login
    }
    else
    {
        players.push_back(player);
        LOG_DEBUG("playerbots", "Including non-random bot player {} into random bot update", player->GetName().c_str());
    }
}

void RandomPlayerbotMgr::OnPlayerLoginError(uint32 bot)
{
    SetEventValue(bot, "add", 0, 0);
    currentBots.erase(bot);
}

Player* RandomPlayerbotMgr::GetRandomPlayer()
{
    if (players.empty())
        return nullptr;

    uint32 index = urand(0, players.size() - 1);
    return players[index];
}

void RandomPlayerbotMgr::PrintStats()
{
    printStatsTimer = time(nullptr);
    LOG_INFO("playerbots", "Random Bots Stats: {} online", playerBots.size());

    std::map<uint8, uint32> alliance, horde;
    for (uint32 i = 0; i < 10; ++i)
    {
        alliance[i] = 0;
        horde[i] = 0;
    }

    std::map<uint8, uint32> perRace;
    std::map<uint8, uint32> perClass;

    std::map<uint8, uint32> lvlPerRace;
    std::map<uint8, uint32> lvlPerClass;
    for (uint8 race = RACE_HUMAN; race < sRaceMgr->GetMaxRaces(); ++race)
    {
        perRace[race] = 0;
        lvlPerRace[race] = 0;
    }

    for (uint8 cls = CLASS_WARRIOR; cls < MAX_CLASSES; ++cls)
    {
        perClass[cls] = 0;
        lvlPerClass[cls] = 0;
    }

    uint32 dps = 0;
    uint32 heal = 0;
    uint32 tank = 0;
    uint32 active = 0;
/*    uint32 update = 0;
    uint32 randomize = 0;
    uint32 teleport = 0;
    uint32 changeStrategy = 0;*/
    uint32 dead = 0;
    uint32 combat = 0;
    // uint32 revive = 0; //not used, line marked for removal.
    uint32 inFlight = 0;
    uint32 moving = 0;
    uint32 mounted = 0;
    uint32 inBg = 0;
    uint32 rest = 0;
    uint32 engine_noncombat = 0;
    uint32 engine_combat = 0;
    uint32 engine_dead = 0;
    std::unordered_map<NewRpgStatus, int> rpgStatusCount;
    uint32 botsInCity = 0;
    // static NewRpgStatistic rpgStasticTotal;
    std::unordered_map<uint32, int> zoneCount;
    uint8 maxBotLevel = 0;
    for (PlayerBotMap::iterator i = playerBots.begin(); i != playerBots.end(); ++i)
    {
        Player* bot = i->second;
        if (IsAlliance(bot->getRace()))
            ++alliance[bot->GetLevel()];
        else
            ++horde[bot->GetLevel()];
        maxBotLevel = std::max(maxBotLevel, bot->GetLevel());

        ++perRace[bot->getRace()];
        ++perClass[bot->getClass()];

        lvlPerClass[bot->getClass()] += bot->GetLevel();
        lvlPerRace[bot->getRace()] += bot->GetLevel();

        PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
        if (!botAI)
        {
            LOG_ERROR("playerbots", "Player/Bot {} is registered in sRandomPlayerbotMgr playerBots and has no bot AI!", bot->GetName().c_str());
            continue;
        }

        if (botAI->IsActivityAllowedCached())
            ++active;
        /* TODO: Review statistics on rpg merge
        if (botAI->GetAiObjectContext()->GetValue<bool>("random bot update")->Get())
            ++update;

        uint32 botId = bot->GetGUID().GetCounter();
        if (!GetEventValue(botId, "randomize"))
            ++randomize;

        if (!GetEventValue(botId, "teleport"))
            ++teleport;

        if (!GetEventValue(botId, "change_strategy"))
            ++changeStrategy;
        */
        if (bot->isDead())
        {
            ++dead;
            // if (!GetEventValue(botId, "dead"))
            //++revive;
        }
        if (bot->IsInCombat())
            ++combat;

        if (bot->isMoving())
            ++moving;

        if (bot->IsInFlight())
            ++inFlight;

        if (bot->IsMounted())
            ++mounted;

        if (bot->InBattleground() || bot->InArena())
            ++inBg;

        if (bot->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_RESTING))
            ++rest;

        if (botAI->GetState() == BOT_STATE_NON_COMBAT)
            ++engine_noncombat;

        else if (botAI->GetState() == BOT_STATE_COMBAT)
            ++engine_combat;

        else
            ++engine_dead;

        if (botAI->IsHeal(bot, false))
            ++heal;

        else if (botAI->IsTank(bot, false))
            ++tank;

        else
            ++dps;

        zoneCount[bot->GetZoneId()]++;

        if (sPlayerbotAIConfig.enableNewRpgStrategy)
        {
            rpgStatusCount[botAI->rpgInfo.GetStatus()]++;
            if (botAI->rpgInfo.cityStayMs)
                ++botsInCity;
            rpgStasticTotal += botAI->rpgStatistic;
            botAI->rpgStatistic = NewRpgStatistic();
        }
    }

    LOG_INFO("playerbots", "Bots level:");
    // uint32 maxLevel = sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL);
    uint32_t currentAlliance = 0, currentHorde = 0;
    uint32_t step = std::max(1, static_cast<int>((maxBotLevel + 4) / 8));
    uint32_t from = 1;

    for (uint8 i = 1; i <= maxBotLevel; ++i)
    {
        currentAlliance += alliance[i];
        currentHorde += horde[i];

        if (((i + 1) % step == 0) || i == maxBotLevel)
        {
            if (currentAlliance || currentHorde)
                LOG_INFO("playerbots", "    {}..{}: {} alliance, {} horde", from, i, currentAlliance, currentHorde);
            currentAlliance = 0;
            currentHorde = 0;
            from = i + 1;
        }
    }

    LOG_INFO("playerbots", "Bots race:");
    for (uint8 race = RACE_HUMAN; race < sRaceMgr->GetMaxRaces(); ++race)
    {
        if (perRace[race])
        {
            uint32 lvl = lvlPerRace[race] * 10 / perRace[race];
            float flvl = lvl / 10.0f;
            LOG_INFO("playerbots", "    {}: {}, avg lvl: {}", ChatHelper::FormatRace(race).c_str(), perRace[race],
                     flvl);
        }
    }

    LOG_INFO("playerbots", "Bots class:");
    for (uint8 cls = CLASS_WARRIOR; cls < MAX_CLASSES; ++cls)
    {
        if (perClass[cls])
        {
            uint32 lvl = lvlPerClass[cls] * 10 / perClass[cls];
            float flvl = lvl / 10.0f;
            LOG_INFO("playerbots", "    {}: {}, avg lvl: {}", ChatHelper::FormatClass(cls).c_str(), perClass[cls],
                     flvl);
        }
    }

    LOG_INFO("playerbots", "Bots role:");
    LOG_INFO("playerbots", "    tank: {}, heal: {}, dps: {}", tank, heal, dps);

    LOG_INFO("playerbots", "Bots status:");
    LOG_INFO("playerbots", "    Active: {}", active);
    LOG_INFO("playerbots", "    Moving: {}", moving);

    // LOG_INFO("playerbots", "Bots to:");
    // LOG_INFO("playerbots", "    update: {}", update);
    // LOG_INFO("playerbots", "    randomize: {}", randomize);
    // LOG_INFO("playerbots", "    teleport: {}", teleport);
    // LOG_INFO("playerbots", "    change_strategy: {}", changeStrategy);
    // LOG_INFO("playerbots", "    revive: {}", revive);

    LOG_INFO("playerbots", "    In flight: {}", inFlight);
    LOG_INFO("playerbots", "    On mount: {}", mounted);
    LOG_INFO("playerbots", "    In combat: {}", combat);
    LOG_INFO("playerbots", "    In BG: {}", inBg);
    LOG_INFO("playerbots", "    In Rest: {}", rest);
    LOG_INFO("playerbots", "    Dead: {}", dead);

    if (sPlayerbotAIConfig.enableNewRpgStrategy)
    {
        LOG_INFO("playerbots", "Bots rpg status:");
        LOG_INFO("playerbots",
                 "    Idle: {}, Rest: {}, GoGrind: {}, GoCamp: {}, MoveRandom: {}, MoveNpc: {}, DoQuest: {}, "
                 "TravelFlight: {}, OutdoorPvP: {}, GoCity: {}, InCity: {}",
                 rpgStatusCount[RPG_IDLE], rpgStatusCount[RPG_REST], rpgStatusCount[RPG_GO_GRIND],
                 rpgStatusCount[RPG_GO_CAMP], rpgStatusCount[RPG_WANDER_RANDOM], rpgStatusCount[RPG_WANDER_NPC],
                 rpgStatusCount[RPG_DO_QUEST], rpgStatusCount[RPG_TRAVEL_FLIGHT], rpgStatusCount[RPG_OUTDOOR_PVP],
                 rpgStatusCount[RPG_GO_CITY], botsInCity);

        LOG_INFO("playerbots", "Bots total quests:");
        // CoA World: Abandoned (the new RPG's own) and SetAside (QuestNoProgressSeconds) are counted for the bench.
        LOG_INFO("playerbots", "    Accepted: {}, Rewarded: {}, Dropped: {}, Abandoned: {}, SetAside: {}",
                 rpgStasticTotal.questAccepted, rpgStasticTotal.questRewarded, rpgStasticTotal.questDropped,
                 rpgStasticTotal.questAbandoned, rpgStasticTotal.questSetAside);
    }

    LOG_INFO("playerbots", "Bots engine:", dead);
    LOG_INFO("playerbots", "    Non-combat: {}, Combat: {}, Dead: {}", engine_noncombat, engine_combat, engine_dead);
}

double RandomPlayerbotMgr::GetBuyMultiplier(Player* bot)
{
    uint32 id = bot->GetGUID().GetCounter();
    uint32 value = GetEventValue(id, "buymultiplier");
    if (!value)
    {
        value = urand(50, 120);
        uint32 validIn = urand(sPlayerbotAIConfig.minRandomBotsPriceChangeInterval,
                               sPlayerbotAIConfig.maxRandomBotsPriceChangeInterval);
        SetEventValue(id, "buymultiplier", value, validIn);
    }

    return (double)value / 100.0;
}

double RandomPlayerbotMgr::GetSellMultiplier(Player* bot)
{
    uint32 id = bot->GetGUID().GetCounter();
    uint32 value = GetEventValue(id, "sellmultiplier");
    if (!value)
    {
        value = urand(80, 250);
        uint32 validIn = urand(sPlayerbotAIConfig.minRandomBotsPriceChangeInterval,
                               sPlayerbotAIConfig.maxRandomBotsPriceChangeInterval);
        SetEventValue(id, "sellmultiplier", value, validIn);
    }

    return (double)value / 100.0;
}

void RandomPlayerbotMgr::AddTradeDiscount(Player* bot, Player* master, int32 value)
{
    if (!master)
        return;

    uint32 discount = GetTradeDiscount(bot, master);
    int32 result = (int32)discount + value;
    discount = (result < 0 ? 0 : result);

    SetTradeDiscount(bot, master, discount);
}

void RandomPlayerbotMgr::SetTradeDiscount(Player* bot, Player* master, uint32 value)
{
    if (!master)
        return;

    uint32 botId = bot->GetGUID().GetCounter();
    uint32 masterId = master->GetGUID().GetCounter();

    std::ostringstream name;
    name << "trade_discount_" << masterId;
    SetEventValue(botId, name.str(), value, sPlayerbotAIConfig.maxRandomBotInWorldTime);
}

uint32 RandomPlayerbotMgr::GetTradeDiscount(Player* bot, Player* master)
{
    if (!master)
        return 0;

    uint32 botId = bot->GetGUID().GetCounter();
    uint32 masterId = master->GetGUID().GetCounter();

    std::ostringstream name;
    name << "trade_discount_" << masterId;
    return GetEventValue(botId, name.str());
}

std::string const RandomPlayerbotMgr::HandleRemoteCommand(std::string const request)
{
    std::string::const_iterator pos = std::find(request.begin(), request.end(), ',');
    if (pos == request.end())
    {
        std::ostringstream out;
        out << "invalid request: " << request;
        return out.str();
    }

    std::string const command = std::string(request.begin(), pos);
    ObjectGuid guid = ObjectGuid::Create<HighGuid::Player>(atoi(std::string(pos + 1, request.end()).c_str()));
    Player* bot = GetPlayerBot(guid);
    if (!bot)
        return "invalid guid";

    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (!botAI)
        return "invalid guid";

    return botAI->HandleRemoteCommand(command);
}

void RandomPlayerbotMgr::ChangeStrategy(Player* player)
{
    uint32 bot = player->GetGUID().GetCounter();

    if (frand(0.f, 100.f) > sPlayerbotAIConfig.randomBotRpgChance)
    {
        LOG_INFO("playerbots", "Bot #{} <{}>: sent to grind spot", bot, player->GetName().c_str());
        ScheduleTeleport(bot, 30);
    }
    else
    {
        LOG_INFO("playerbots", "Changing strategy for bot #{} <{}> to RPG", bot, player->GetName().c_str());
        LOG_INFO("playerbots", "Bot #{} <{}>: sent to inn", bot, player->GetName().c_str());
        RandomTeleportForLevel(player);
        SetEventValue(bot, "teleport", 1, sPlayerbotAIConfig.maxRandomBotInWorldTime);
    }

    ScheduleChangeStrategy(bot);
}

void RandomPlayerbotMgr::ChangeStrategyOnce(Player* player)
{
    uint32 bot = player->GetGUID().GetCounter();

    if (frand(0.f, 100.f) > sPlayerbotAIConfig.randomBotRpgChance)  // select grind / pvp
    {
        LOG_INFO("playerbots", "Bot #{} <{}>: sent to grind spot", bot, player->GetName().c_str());
        RandomTeleportForLevel(player);
        Refresh(player);
    }
    else
    {
        LOG_INFO("playerbots", "Bot #{} <{}>: sent to inn", bot, player->GetName().c_str());
        RandomTeleportForLevel(player);
    }
}

void RandomPlayerbotMgr::RandomTeleportForRpg(Player* bot)
{
    uint32 race = bot->getRace();
    uint32 level = bot->GetLevel();
    LOG_DEBUG("playerbots", "Random teleporting bot {} for RPG ({} locations available)", bot->GetName().c_str(),
              rpgLocsCacheLevel[race].size());
    RandomTeleport(bot, rpgLocsCacheLevel[race][level], true);
}

void RandomPlayerbotMgr::Remove(Player* bot)
{
    ObjectGuid owner = bot->GetGUID();

    PlayerbotsDatabasePreparedStatement* stmt =
        PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_DEL_RANDOM_BOTS_BY_OWNER);
    stmt->SetData(0, 0);
    stmt->SetData(1, owner.GetCounter());
    PlayerbotsDatabase.Execute(stmt);

    uint32 botId = owner.GetCounter();
    {
        std::lock_guard<std::mutex> lock(eventCacheLock);
        // Known to be empty, not to be read again: the DELETE above may still be on its way.
        eventCache[botId] = BotEventCache{true, {}};
    }

    LogoutPlayerBot(owner);
}

CreatureData const* RandomPlayerbotMgr::GetCreatureDataByEntry(uint32 entry)
{
    if (entry != 0)
    {
        for (auto const& itr : sObjectMgr->GetAllCreatureData())
            if (itr.second.id == entry)
                return &itr.second;
    }

    return nullptr;
}

ObjectGuid RandomPlayerbotMgr::GetBattleMasterGUID(Player* bot, BattlegroundTypeId bgTypeId)
{
    ObjectGuid battleMasterGUID = ObjectGuid::Empty;

    TeamId team = bot->GetTeamId();
    std::vector<uint32> Bms;

    for (auto i = std::begin(BattleMastersCache[team][bgTypeId]); i != std::end(BattleMastersCache[team][bgTypeId]);
         ++i)
    {
        Bms.insert(Bms.end(), *i);
    }

    for (auto i = std::begin(BattleMastersCache[TEAM_NEUTRAL][bgTypeId]);
         i != std::end(BattleMastersCache[TEAM_NEUTRAL][bgTypeId]); ++i)
    {
        Bms.insert(Bms.end(), *i);
    }

    if (Bms.empty())
        return battleMasterGUID;

    float dist1 = FLT_MAX;

    for (auto i = begin(Bms); i != end(Bms); ++i)
    {
        CreatureData const* data = nullptr;
        auto spawnIt = BattleMasterSpawnIds.find(*i);
        if (spawnIt == BattleMasterSpawnIds.end())
            data = sRandomPlayerbotMgr.GetCreatureDataByEntry(*i);
        else if (spawnIt->second)
            data = sObjectMgr->GetCreatureData(spawnIt->second);

        if (!data)
            continue;

        Unit* Bm = PlayerbotAI::GetUnit(data);
        if (!Bm)
            continue;

        if (bot->GetMapId() != Bm->GetMapId())
            continue;

        // return first available guid on map if queue from anywhere
        if (!BattlegroundMgr::IsArenaType(bgTypeId))
        {
            battleMasterGUID = Bm->GetGUID();
            break;
        }

        AreaTableEntry const* zone = sAreaTableStore.LookupEntry(Bm->GetZoneId());
        if (!zone)
            continue;

        if (zone->team == 4 && bot->GetTeamId() == TEAM_ALLIANCE)
            continue;

        if (zone->team == 2 && bot->GetTeamId() == TEAM_HORDE)
            continue;

        if (Bm->getDeathState() == DeathState::Dead)
            continue;

        float dist2 = ServerFacade::instance().GetDistance2d(bot, data->posX, data->posY);
        if (dist2 < dist1)
        {
            dist1 = dist2;
            battleMasterGUID = Bm->GetGUID();
        }
    }

    return battleMasterGUID;
}
