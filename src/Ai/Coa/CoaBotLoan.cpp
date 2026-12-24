/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaBotLoan.h"

#include "CityDuels.h"
#include "CoaBotLoanRules.h"
#include "CoaMissionMgr.h"
#include "CoaSpecialization.h"
#include "CoaWorldBots.h"
#include "LFGMgr.h"
#include "Log.h"
#include "Map.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "RandomBotLevelMgr.h"
#include "RandomPlayerbotFactory.h"
#include "RandomPlayerbotMgr.h"

#include <ctime>
#include <mutex>
#include <unordered_map>

namespace
{
struct Loan
{
    std::string owner;
    time_t lentAt = 0;
    uint32 seconds = 0;
};

std::mutex LoanLock;
std::unordered_map<ObjectGuid, Loan> Loans;

// Under LoanLock: the loan of guid if it still runs; an expired one is ended here (the bot goes back to its life).
Loan const* Running(ObjectGuid guid)
{
    auto itr = Loans.find(guid);
    if (itr == Loans.end())
        return nullptr;
    if (!CoaBotLoanRules::Expired(time(nullptr), itr->second.lentAt, itr->second.seconds))
        return &itr->second;
    LOG_INFO("playerbots", "coa loan: {} lent to {} was never given back, ended after {} s", guid.ToString(),
             itr->second.owner, itr->second.seconds);
    Loans.erase(itr);
    RandomBotLevelMgr::SetHeld(guid, false);
    return nullptr;
}

bool Fail(std::string* why, char const* reason)
{
    if (why)
        *why = reason;
    return false;
}
}  // namespace

namespace CoaBotLoan
{
bool IsWorldBotAvailable(Player* bot, std::string* why)
{
    if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported() || bot->IsDuringRemoveFromWorld() ||
        !bot->GetSession() || bot->GetSession()->isLogingOut())
        return Fail(why, "not in the world");
    if (!sRandomPlayerbotMgr.IsRandomBot(bot))
        return Fail(why, "not a random bot");
    if (!bot->IsAlive())
        return Fail(why, "dead");
    if (bot->IsInCombat())
        return Fail(why, "in combat");
    if (bot->IsInFlight())
        return Fail(why, "in flight");
    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (!botAI)
        return Fail(why, "no bot AI");
    if (botAI->GetMaster())
        return Fail(why, "has a master");
    // The addon's guild party and raid and a simulated run's members are in a group.
    if (bot->GetGroup() || bot->GetGroupInvite())
        return Fail(why, "in a group or invited");
    if (bot->InBattleground() || bot->InArena() || bot->InBattlegroundQueue())
        return Fail(why, "in a battleground or its queue");
    // Queued, role check or proposal: a state left behind after a dungeon never keeps a bot out for good (as
    // CoaWorld's IsFreeImpl).
    lfg::LfgState const lfgState = sLFGMgr->GetState(bot->GetGUID());
    if (lfgState != lfg::LFG_STATE_NONE && lfgState < lfg::LFG_STATE_DUNGEON)
        return Fail(why, "in the dungeon finder");
    if (bot->GetMap() && bot->GetMap()->Instanceable())
        return Fail(why, "in an instance");
    if (IsWorldBotLent(bot->GetGUID()))
        return Fail(why, "lent already");
    // CoA World: an event, a guild gathering, or a simulated dungeon run on its way (BorrowBots / SendBot).
    if (CoaWorld::IsBorrowedBot(bot->GetGUID()) || CoaWorld::IsHeld(bot->GetGUID().GetCounter()))
        return Fail(why, "taken by a CoA World activity");
    if (CoaLfgOfferedToOther(bot, nullptr))
        return Fail(why, "offered to a player by lfg");
    if (RandomBotLevelMgr::IsHeld(bot->GetGUID()))
        return Fail(why, "held (test bench or city duel)");
    if (CityDuels::IsDuellist(bot->GetGUID()))
        return Fail(why, "in a city duel");
    if (sCoaMissionMgr.IsOnMission(bot))
        return Fail(why, "on a mission");
    return true;
}

bool LendWorldBot(ObjectGuid guid, std::string const& owner, uint32_t maxSeconds)
{
    if (!guid)
        return false;
    {
        std::lock_guard<std::mutex> guard(LoanLock);
        if (Loan const* loan = Running(guid); loan && loan->owner != owner)
            return false;
        Loans[guid] = { owner, time(nullptr), CoaBotLoanRules::Duration(maxSeconds) };
    }
    // The hold keeps the recruiting, the level brackets, the duels and the CoA World pickers off the bot.
    RandomBotLevelMgr::SetHeld(guid, true);
    return true;
}

void ReturnWorldBot(ObjectGuid guid)
{
    {
        std::lock_guard<std::mutex> guard(LoanLock);
        if (Loans.erase(guid) == 0)
            return;
    }
    RandomBotLevelMgr::SetHeld(guid, false);
}

bool IsWorldBotLent(ObjectGuid guid, std::string* owner)
{
    std::lock_guard<std::mutex> guard(LoanLock);
    Loan const* loan = Running(guid);
    if (loan && owner)
        *owner = loan->owner;
    return loan != nullptr;
}

bool IsKeptForArena(Player* bot) { return bot && RandomPlayerbotFactory::KeptForArena(bot); }

bool IsSelfFoundRealm() { return sPlayerbotAIConfig.coaSelfFound; }
}  // namespace CoaBotLoan
