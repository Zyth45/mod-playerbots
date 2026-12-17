/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaNecroMinions.h"

#include <mutex>
#include <unordered_map>

#include "CoaNecroMinionsRules.h"
#include "CoaPetReviveRules.h"
#include "GameTime.h"
#include "Map.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "RandomPlayerbotMgr.h"
#include "SpellAuras.h"

namespace CoaNecroMinions
{
namespace
{
struct Entry
{
    CoaPetRevive::Tries tries;
    uint32 freeBefore = 0;  // free Life Force at the last try
};

std::mutex entriesLock;
std::unordered_map<uint32, Entry> entries;  // by bot guid (low), Necromancers only, under entriesLock

uint32 Stacks(Player* bot, uint32 aura)
{
    Aura const* found = bot->GetAura(aura);
    return found ? found->GetStackAmount() : 0;
}
}  // namespace

void Tick(Player* bot, PlayerbotAI* botAI, uint32_t diff)
{
    if (!bot || !botAI || bot->getClass() != CLASS_NECROMANCER || !sPlayerbotAIConfig.coaLiveNecromancerMinions ||
        !bot->IsInWorld() || IsSelfBot(bot))
        return;
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    uint32 const guid = bot->GetGUID().GetCounter();
    if (!CoaPetRevive::Due(nowMs, guid, diff))
        return;

    State state;
    state.alive = bot->IsAlive();
    state.inCombat = bot->IsInCombat();
    state.busy = bot->isMoving() || !bot->IsStandState() || bot->IsMounted() || bot->IsInFlight() || bot->GetVehicle() ||
                 bot->IsNonMeleeSpellCast(false);
    // Nobody needs them there, and thousands of bots would keep hundreds of creatures standing in the cities.
    state.idleInTown = (bot->IsInSanctuary() || bot->HasRestFlag(REST_FLAG_IN_TAVERN) ||
                        bot->HasRestFlag(REST_FLAG_IN_CITY) || bot->HasRestFlag(REST_FLAG_IN_FACTION_AREA)) &&
                       sRandomPlayerbotMgr.IsRandomBot(bot) &&
                       !(bot->GetGroup() && RandomPlayerbotMgr::CoaGroupHasRealPlayer(bot->GetGroup()));
    state.maximum = Stacks(bot, LIFE_FORCE);  // 0 on a core without the Life Force auras: nothing is done
    state.free = Stacks(bot, FREE_LIFE_FORCE);
    state.manaPct = bot->GetPowerPct(POWER_MANA);
    if (!Wants(state))
        return;

    uint32 const spellId = PickRaise(sPlayerbotAIConfig.coaLiveNecromancerMinions, state,
                                     bot->HasActiveSpell(ABOMINATION), bot->HasActiveSpell(GREATER_WARRIOR),
                                     bot->HasActiveSpell(LESSER_WARRIOR));
    if (!spellId)
        return;
    if (HoldsBackAlone(
            sPlayerbotAIConfig.coaLiveNecromancerMinionsNeedPlayer, sRandomPlayerbotMgr.IsRandomBot(bot),
            !bot->GetMap()->Instanceable(),
            [bot] { return bot->GetGroup() && RandomPlayerbotMgr::CoaGroupHasRealPlayer(bot->GetGroup()); },
            [botAI] { return botAI->HasPlayerNearby(PLAYER_NEAR_RANGE); }))
        return;
    {
        std::lock_guard<std::mutex> guard(entriesLock);
        Entry& entry = entries[guid];
        // The last one came: the next is not a new try of the same.
        if (entry.freeBefore > state.free)
            entry = Entry();
        if (!entry.tries.May(nowMs))
            return;
        entry.tries.Tried(nowMs);
        entry.freeBefore = state.free;
    }
    botAI->CastSpell(spellId, bot);
}

bool RaiseFits(Player* bot, uint32_t firstRankSpell)
{
    if (!sPlayerbotAIConfig.coaLiveNecromancerMinions)
        return true;
    uint32 const cost = LifeForceCost(firstRankSpell, bot->HasAura(807937));
    return !cost || RaiseFits(cost, Stacks(bot, LIFE_FORCE), Stacks(bot, FREE_LIFE_FORCE));
}

void Forget(uint32_t guidLow)
{
    std::lock_guard<std::mutex> guard(entriesLock);
    entries.erase(guidLow);
}
}  // namespace CoaNecroMinions
