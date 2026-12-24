/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "OnyBasalthane.h"

#include "ChooseTargetActions.h"
#include "CoaBasalthaneRules.h"
#include "CoaBossMoves.h"
#include "Creature.h"
#include "Group.h"
#include "Map.h"
#include "OnyHelpers.h"
#include "Playerbots.h"
#include "Timer.h"

#include <algorithm>
#include <cmath>
#include <list>
#include <unordered_map>
#include <vector>

namespace Rules = CoaBasalthaneRules;

namespace
{
constexpr uint32 NPC_BASALTHANE = 10189;  // the other difficulties keep this entry
constexpr uint32 NPC_MOLTEN_BLOOD = 310189;
constexpr uint32 NPC_VOLATILE_PILLAR = 10186;
constexpr uint32 NPC_CRUMBLING_PILLAR = 10187;
constexpr uint32 NPC_SEARING_PILLAR = 10188;
constexpr uint32 SPELL_FLASH_BURN[] = { 2108201, 2108202, 2108203, 2108204 };  // one a difficulty
constexpr uint32 SPELL_ANNIHILATION_DEBUFF = 2108211;
constexpr float ROOM = 150.0f;
constexpr uint32 CACHE_MS = 250;  // the multiplier asks for every action

struct Order
{
    ObjectGuid ooze;    // kill it
    ObjectGuid pillar;  // his tank: take him there, and keep him there until it breaks
    bool there = false;
};

Creature* FightingBasalthane(Player* bot)
{
    if (!sPlayerbotAIConfig.coaCombatBasalthaneEnable ||
        bot->GetMapId() != OnyxiaHelpers::ONYXIAS_LAIR_MAP_ID || !bot->IsAlive() || !bot->IsInCombat())
        return nullptr;
    Creature* boss = bot->FindNearestCreature(NPC_BASALTHANE, ROOM);
    return boss && boss->IsInCombat() ? boss : nullptr;
}

Order ComputeOrder(Player* bot)
{
    Order order;
    Creature* boss = FightingBasalthane(bot);
    if (!boss)
        return order;

    bool const tank = PlayerbotAI::IsTank(bot);
    if (tank)
    {
        if (boss->GetVictim() != bot)
            return order;
        uint32 flashBurn = 0;
        for (uint32 const spell : SPELL_FLASH_BURN)
            flashBurn = std::max(flashBurn, bot->GetAuraCount(spell));
        std::vector<Creature*> pillars;
        std::vector<Rules::Pillar> kinds;
        auto const add = [&](uint32 entry, Rules::Pillar kind)
        {
            if (Creature* pillar = boss->FindNearestCreature(entry, ROOM))
            {
                pillars.push_back(pillar);
                kinds.push_back(kind);
            }
        };
        add(NPC_SEARING_PILLAR, Rules::PILLAR_SEARING);
        add(NPC_CRUMBLING_PILLAR, Rules::PILLAR_CRUMBLING);
        add(NPC_VOLATILE_PILLAR, Rules::PILLAR_VOLATILE);
        int const chosen = Rules::PillarToBreak(flashBurn, kinds);
        if (chosen >= 0)
        {
            order.pillar = pillars[chosen]->GetGUID();
            order.there = boss->GetDistance(pillars[chosen]) <= Rules::PILLAR_NEAR;
        }
        return order;
    }

    if (PlayerbotAI::IsHeal(bot))
        return order;
    std::list<Creature*> found;
    boss->GetCreatureListWithEntryInGrid(found, NPC_MOLTEN_BLOOD, ROOM);
    std::vector<Creature*> oozes;
    std::vector<float> distances;
    for (Creature* ooze : found)
        if (ooze->IsAlive() && bot->IsWithinLOSInMap(ooze))  // one behind a pillar would leave the bot idle
        {
            oozes.push_back(ooze);
            distances.push_back(boss->GetExactDist2d(ooze));
        }
    int const nearest = Rules::OozeToKill(distances);
    if (nearest >= 0 &&
        Rules::KillsOoze(false, false, PlayerbotAI::IsRanged(bot), oozes.size(), distances[nearest]))
        order.ooze = oozes[nearest]->GetGUID();
    return order;
}

struct CachedOrder
{
    uint32 at = 0;
    Order order;
};

Order CurrentOrder(Player* bot)
{
    if (bot->GetMapId() != OnyxiaHelpers::ONYXIAS_LAIR_MAP_ID)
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

bool BasalthaneOozeTrigger::IsActive()
{
    return !CurrentOrder(bot).ooze.IsEmpty();
}

bool BasalthanePillarTrigger::IsActive()
{
    Order const order = CurrentOrder(bot);
    return !order.pillar.IsEmpty() && !order.there;
}

// One tank takes over: the first of the group that is free of the strike.
bool BasalthaneTankSwapTrigger::IsActive()
{
    if (!PlayerbotAI::IsTank(bot))
        return false;
    Creature* boss = FightingBasalthane(bot);
    if (askedMs && boss && boss->GetVictim() == bot)
    {
        if (getMSTimeDiff(askedMs, getMSTime()) < 5000)
            CoaBossMoves::Sign(bot, "took Basalthane over");
        askedMs = 0;
    }
    if (bot->HasAura(SPELL_ANNIHILATION_DEBUFF))
        return false;
    Player* holder = boss && boss->GetVictim() ? boss->GetVictim()->ToPlayer() : nullptr;
    Group* group = bot->GetGroup();
    if (!holder || holder == bot || !group ||
        !Rules::TakesOver(holder->GetAuraCount(SPELL_ANNIHILATION_DEBUFF), 0))
        return false;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (member && member != holder && member->IsInWorld() && member->GetMap() == bot->GetMap() &&
            member->IsAlive() && PlayerbotAI::IsTank(member) && GET_PLAYERBOT_AI(member) &&
            !member->HasAura(SPELL_ANNIHILATION_DEBUFF))
        {
            if (member == bot)
                askedMs = std::max<uint32>(1, getMSTime());
            return member == bot;
        }
    }
    return false;
}

bool BasalthaneKillOozeAction::Execute(Event /*event*/)
{
    Unit* ooze = botAI->GetUnit(CurrentOrder(bot).ooze);
    if (!ooze || AI_VALUE(Unit*, "current target") == ooze)
        return false;
    if (!Attack(ooze))
        return false;
    CoaBossMoves::Sign(bot, "goes for a Molten Blood");
    return true;
}

bool BasalthaneToPillarAction::Execute(Event /*event*/)
{
    Order const order = CurrentOrder(bot);
    Unit* pillar = botAI->GetUnit(order.pillar);
    Creature* boss = FightingBasalthane(bot);
    if (!pillar || !boss || order.there)
        return false;

    // Beside the pillar as he comes: it blocks the way, and a tank in front of it would stop him short.
    float const towardsHim = pillar->GetAngle(boss);
    for (float const turn : { 1.57f, -1.57f, 2.2f, -2.2f, 0.8f, -0.8f })
    {
        float const x = pillar->GetPositionX() + std::cos(towardsHim + turn) * Rules::TANK_AT_PILLAR;
        float const y = pillar->GetPositionY() + std::sin(towardsHim + turn) * Rules::TANK_AT_PILLAR;
        float z = pillar->GetPositionZ();
        if (!CoaBossMoves::WalksTo(bot, x, y, z))
            continue;
        if (!MoveTo(bot->GetMapId(), x, y, z, false, false, false, true, MovementPriority::MOVEMENT_FORCED, true))
            return false;
        CoaBossMoves::Sign(bot, "takes Basalthane to a pillar");
        return true;
    }
    return false;
}

// The Molten Blood stays the target until it dies. The tank leaves the pillar only once it is broken, but still steps
// out of what burns under it.
float BasalthaneMultiplier::GetValue(Action* action)
{
    if (bot->GetMapId() != OnyxiaHelpers::ONYXIAS_LAIR_MAP_ID)
        return 1.0f;
    bool const picksTarget = dynamic_cast<DpsAssistAction*>(action) || dynamic_cast<DpsAoeAction*>(action);
    bool const moves = dynamic_cast<MovementAction*>(action) && !dynamic_cast<AttackAction*>(action) &&
                       !dynamic_cast<BasalthaneToPillarAction*>(action) && action->getName() != "avoid aoe";
    std::string const name = action->getName();
    if (name == "coa taunt" || name == "taunt spell" || name == "taunt" || name == "growl" ||
        name == "hand of reckoning" || name == "dark command" || name == "mocking blow" ||
        name == "righteous defense")
    {
        Creature* boss = FightingBasalthane(bot);
        // Only his own taunt is kept back: a Molten Blood may be taken. A Righteous Defense takes all that hits an ally.
        if (boss && name != "righteous defense" && AI_VALUE(Unit*, "current target") != boss)
            return 1.0f;
        Player* holder = boss && boss->GetVictim() ? boss->GetVictim()->ToPlayer() : nullptr;
        // "coa taunt" never takes what another tank holds: it goes for a loose Molten Blood, though he is the target.
        if (name == "coa taunt" && holder && holder != bot && PlayerbotAI::IsTank(holder))
            return 1.0f;
        return !holder || Rules::MayTaunt(holder != bot && PlayerbotAI::IsTank(holder),
                                          bot->GetAuraCount(SPELL_ANNIHILATION_DEBUFF))
                   ? 1.0f
                   : 0.0f;
    }
    Order const order = CurrentOrder(bot);
    if (!order.pillar.IsEmpty())
        CoaBossMoves::HoldPlace(botAI);
    if (!picksTarget && !moves)
        return 1.0f;
    if (picksTarget)
        return order.ooze.IsEmpty() ? 1.0f : 0.0f;
    return order.pillar.IsEmpty() ? 1.0f : 0.0f;
}
