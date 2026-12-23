/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "Aq20BuruEggs.h"

#include "Aq20Actions.h"
#include "Aq20Utils.h"
#include "ChooseTargetActions.h"
#include "CoaBossMoves.h"
#include "CoaBossMovesRule.h"
#include "CoaBuruEggRules.h"
#include "Creature.h"
#include "Group.h"
#include "Map.h"
#include "Playerbots.h"
#include "Timer.h"

#include <cmath>
#include <list>
#include <mutex>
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

bool HasLivingRanged(Player* bot, Creature* buru, Creature* egg)
{
    auto const bursts = [&](Player* member)
    {
        return Rules::BurstsFromAfar(buru->GetVictim() == member, PlayerbotAI::IsRanged(member),
                                     PlayerbotAI::IsHeal(member), member->GetExactDist2d(egg));
    };
    Group* group = bot->GetGroup();
    if (!group)
        return bursts(bot);
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        if (Player* member = ref->GetSource();
            member && member->IsInWorld() && member->FindMap() == bot->FindMap() && member->IsAlive() && bursts(member))
            return true;
    return false;
}

// The bots that found no way to their spot, and when: nothing holds them back for a second.
std::mutex noWayGuard;
std::unordered_map<uint64, uint32> noWay;

void SetNoWay(Player* bot)
{
    std::lock_guard<std::mutex> lock(noWayGuard);
    noWay[bot->GetGUID().GetRawValue()] = getMSTime();
}

bool HasWay(Player* bot)
{
    std::lock_guard<std::mutex> lock(noWayGuard);
    auto const it = noWay.find(bot->GetGUID().GetRawValue());
    return it == noWay.end() || getMSTimeDiff(it->second, getMSTime()) >= 1000;
}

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

    Rules::Role const role = PlayerbotAI::IsHeal(bot)     ? Rules::Role::HEALER
                             : PlayerbotAI::IsRanged(bot) ? Rules::Role::RANGED
                                                          : Rules::Role::MELEE;
    order.kind = Rules::Decide(true, buru->GetVictim() == bot, role, HasLivingRanged(bot, buru, eggs[nearest]), distances[nearest],
                               bot->GetExactDist2d(eggs[nearest]));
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
    if (bot->GetMapId() != AQ20_MAP_ID || !AqCoaFixesOn() || !sPlayerbotAIConfig.coaCombatBuruEggsEnable)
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
    Rules::Order const kind = CurrentOrder(bot).kind;
    return kind == Rules::Order::LEAD || kind == Rules::Order::BACK;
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
    bool const lead = order.kind == Rules::Order::LEAD;
    if ((!lead && order.kind != Rules::Order::BACK) || !buru || !egg)
        return false;

    // Beyond the egg, seen from Buru: his way to the bot goes over it. A wall there turns the spot around the egg.
    // Everyone else: straight back from the egg.
    float const beyond = lead ? buru->GetAngle(egg) : egg->GetAngle(bot);
    float const distance = lead ? Rules::PREY_BEYOND_EGG : Rules::EGG_STEP_BACK;
    for (float const turn : { 0.0f, 0.4f, -0.4f, 0.8f, -0.8f, 1.2f, -1.2f })
    {
        float const x = egg->GetPositionX() + std::cos(beyond + turn) * distance;
        float const y = egg->GetPositionY() + std::sin(beyond + turn) * distance;
        // Arrived, and waiting for him: a cast may go on.
        if (bot->GetExactDist2d(x, y) < 1.5f)
            return false;
        float z = egg->GetPositionZ();
        if (!CoaBossMoves::WalksTo(bot, x, y, z))
            continue;
        bot->CastStop();
        if (!MoveTo(bot->GetMapId(), x, y, z, false, false, false, true, MovementPriority::MOVEMENT_FORCED, true))
            return false;
        CoaBossMoves::Sign(bot, lead ? "leads Buru to an egg" : "steps back from an egg");
        return true;
    }
    SetNoWay(bot);
    return false;
}

bool Aq20BuruBurstAction::Execute(Event /*event*/)
{
    EggOrder const order = CurrentOrder(bot);
    Unit* egg = order.kind == Rules::Order::BURST ? botAI->GetUnit(order.egg) : nullptr;
    if (!egg || AI_VALUE(Unit*, "current target") == egg)
        return false;
    if (!Attack(egg))
        return false;
    bool const afar = bot->GetExactDist2d(egg) >= Rules::EGG_SPLASH;
    CoaBossMoves::Sign(bot, afar ? "bursts an egg from afar" : "bursts an egg in melee");
    return true;
}

// The prey goes nowhere but to its egg, Devastate and what burns under it aside; those who stepped back stay there; the
// others keep the egg as their target until it bursts.
float Aq20BuruEggMultiplier::GetValue(Action* action)
{
    if (bot->GetMapId() != AQ20_MAP_ID)
        return 1.0f;
    Rules::Order const kind = CurrentOrder(bot).kind;
    bool const goes = kind == Rules::Order::LEAD || kind == Rules::Order::BACK;
    bool const placed = kind == Rules::Order::STAND || kind == Rules::Order::WAIT ||
                        (goes && CoaBossMovesRule::Holds(true, HasWay(bot)));
    if (placed)
        CoaBossMoves::HoldPlace(botAI);
    bool const picksTarget = dynamic_cast<DpsAssistAction*>(action) || dynamic_cast<DpsAoeAction*>(action) ||
                             dynamic_cast<TankAssistAction*>(action);
    bool const moves = dynamic_cast<MovementAction*>(action) && !dynamic_cast<AttackAction*>(action) &&
                       !dynamic_cast<Aq20BuruLeadAction*>(action) &&
                       !dynamic_cast<Aq20BuruAvoidDevastateAction*>(action) && action->getName() != "avoid aoe";
    if (!picksTarget && !moves)
        return 1.0f;
    if (picksTarget)
        return kind == Rules::Order::BURST ? 0.0f : 1.0f;
    return placed ? 0.0f : 1.0f;
}
