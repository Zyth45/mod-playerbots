/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "Aq20BuruEggs.h"

#include "Aq20Actions.h"
#include "Aq20Utils.h"
#include "ChooseTargetActions.h"
#include "CoaBuruEggRules.h"
#include "Creature.h"
#include "Map.h"
#include "Playerbots.h"
#include "Timer.h"

#include <cmath>
#include <list>
#include <unordered_map>
#include <vector>

namespace Rules = CoaBuruEggRules;

namespace
{
constexpr uint32 AQ20_MAP_ID = 509;
constexpr uint32 NPC_BURU_EGG = 15514;
constexpr uint32 SPELL_CHITIN = 2112400;  // -90% damage taken; gone while the shell is cracked
constexpr float EGG_SEARCH = 120.0f;
constexpr uint32 CACHE_MS = 250;  // the multiplier asks for every action

struct EggOrder
{
    Rules::Order kind = Rules::Order::NONE;
    ObjectGuid buru;
    ObjectGuid egg;
};

EggOrder ComputeOrder(Player* bot)
{
    EggOrder order;
    if (!bot->IsAlive() || !bot->IsInCombat())
        return order;
    Creature* buru = bot->FindNearestCreature(CoaAq20::NPC_BURU, 100.0f);
    if (!buru || !buru->IsInCombat() || !buru->HasAura(SPELL_CHITIN))
        return order;

    std::list<Creature*> found;
    buru->GetCreatureListWithEntryInGrid(found, NPC_BURU_EGG, EGG_SEARCH);
    std::vector<Creature*> eggs;
    std::vector<float> distances;
    for (Creature* egg : found)
        if (egg->IsAlive())
        {
            eggs.push_back(egg);
            distances.push_back(buru->GetExactDist2d(egg));
        }
    int const nearest = Rules::NearestEgg(distances);
    if (nearest < 0)
        return order;

    order.kind = Rules::Decide(true, buru->GetVictim() == bot, PlayerbotAI::IsHeal(bot), distances[nearest]);
    order.buru = buru->GetGUID();
    order.egg = eggs[nearest]->GetGUID();
    return order;
}

struct CachedOrder
{
    uint32 at = 0;
    EggOrder order;
};

EggOrder CurrentOrder(Player* bot)
{
    if (bot->GetMapId() != AQ20_MAP_ID || !AqCoaFixesOn())
        return {};
    // One map thread per instance: a cache per thread needs no lock.
    thread_local std::unordered_map<uint64, CachedOrder> cache;
    CachedOrder& entry = cache[bot->GetGUID().GetRawValue()];
    uint32 const now = getMSTime();
    if (!entry.at || getMSTimeDiff(entry.at, now) >= CACHE_MS)
    {
        entry.at = now ? now : 1;
        entry.order = ComputeOrder(bot);
    }
    return entry.order;
}
}  // namespace

bool Aq20BuruLeadTrigger::IsActive()
{
    return CurrentOrder(bot).kind == Rules::Order::LEAD;
}

bool Aq20BuruBurstTrigger::IsActive()
{
    return CurrentOrder(bot).kind == Rules::Order::BURST;
}

bool Aq20BuruLeadAction::Execute(Event /*event*/)
{
    EggOrder const order = CurrentOrder(bot);
    Unit* buru = botAI->GetUnit(order.buru);
    Unit* egg = botAI->GetUnit(order.egg);
    if (order.kind != Rules::Order::LEAD || !buru || !egg)
        return false;

    // Beyond the egg, seen from Buru: his way to the bot goes over it. A wall there turns the spot around the egg.
    float const beyond = buru->GetAngle(egg);
    for (float const turn : { 0.0f, 0.4f, -0.4f, 0.8f, -0.8f, 1.2f, -1.2f })
    {
        float x = egg->GetPositionX() + std::cos(beyond + turn) * Rules::PREY_BEYOND_EGG;
        float y = egg->GetPositionY() + std::sin(beyond + turn) * Rules::PREY_BEYOND_EGG;
        float z = egg->GetPositionZ();
        if (!bot->GetMap()->CheckCollisionAndGetValidCoords(egg, egg->GetPositionX(), egg->GetPositionY(),
                                                            egg->GetPositionZ(), x, y, z))
            continue;
        bot->CastStop();
        return MoveTo(bot->GetMapId(), x, y, z, false, false, false, true, MovementPriority::MOVEMENT_FORCED, true);
    }
    return false;
}

bool Aq20BuruBurstAction::Execute(Event /*event*/)
{
    EggOrder const order = CurrentOrder(bot);
    Unit* egg = order.kind == Rules::Order::BURST ? botAI->GetUnit(order.egg) : nullptr;
    if (!egg || AI_VALUE(Unit*, "current target") == egg)
        return false;
    return Attack(egg);
}

// The prey goes nowhere but to its egg, Devastate aside; the others keep the egg as their target until it bursts.
float Aq20BuruEggMultiplier::GetValue(Action* action)
{
    if (bot->GetMapId() != AQ20_MAP_ID)
        return 1.0f;
    bool const picksTarget = dynamic_cast<DpsAssistAction*>(action) || dynamic_cast<DpsAoeAction*>(action) ||
                             dynamic_cast<TankAssistAction*>(action);
    bool const moves = dynamic_cast<MovementAction*>(action) && !dynamic_cast<AttackAction*>(action) &&
                       !dynamic_cast<Aq20BuruLeadAction*>(action) &&
                       !dynamic_cast<Aq20BuruAvoidDevastateAction*>(action);
    if (!picksTarget && !moves)
        return 1.0f;
    Rules::Order const kind = CurrentOrder(bot).kind;
    if (picksTarget)
        return kind == Rules::Order::BURST ? 0.0f : 1.0f;
    return kind == Rules::Order::LEAD || kind == Rules::Order::STAND ? 0.0f : 1.0f;
}
