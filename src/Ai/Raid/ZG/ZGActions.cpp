/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "ZGActions.h"

#include <algorithm>

#include "Playerbots.h"
#include "ZGHelpers.h"
#include "DynamicObject.h"

using namespace ZulGurubHelpers;

bool BloodlordMandokirStopCausingThreatAction::Execute(Event /*event*/)
{
    // Auto-attack, Auto Shot and a cast under way; the multiplier blocks new ones.
    bot->AttackStop();
    bot->InterruptNonMeleeSpells(false);
    return true;
}

HakkarAvoidBloodScytheAction::HakkarAvoidBloodScytheAction(PlayerbotAI* botAI)
    : ZulGurubMoveToBossFlankAction(botAI, "hakkar avoid blood scythe", "hakkar", HAKKAR_SCYTHE_FLANK_ANGLE)
{
}

VenoxisAvoidVenomSpitAction::VenoxisAvoidVenomSpitAction(PlayerbotAI* botAI)
    : ZulGurubMoveToBossFlankAction(botAI, "venoxis avoid venom spit", "high priest venoxis", VENOXIS_SPIT_FLANK_ANGLE)
{
}

bool ZulGurubMoveToBossFlankAction::Execute(Event /*event*/)
{
    Unit* boss = AI_VALUE2(Unit*, "find target", bossName);
    if (!boss)
        return false;

    float const distance = std::max(bot->GetDistance2d(boss), bot->GetMeleeRange(boss) * 0.5f);
    Position left = boss->GetPosition();
    Position right = boss->GetPosition();
    left.RelocatePolarOffset(flankAngle, distance);
    right.RelocatePolarOffset(-flankAngle, distance);
    Position const& destination = bot->GetExactDist2d(left) < bot->GetExactDist2d(right) ? left : right;

    float x = destination.GetPositionX();
    float y = destination.GetPositionY();
    float z = boss->GetPositionZ();
    bool const exact = bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                                     bot->GetPositionZ(), x, y, z);

    return MoveTo(boss->GetMapId(), x, y, z, false, false, false, exact, MovementPriority::MOVEMENT_COMBAT);
}

// ---- CoA Combat (lot 7, docs/ZG-ETAT-3.0.md) ----

std::vector<uint32> HakkarMarkAction::GetAddEntries()
{
    uint32 const son = static_cast<uint32>(ZulGurubNpcs::NPC_SON_OF_HAKKAR);
    SonsTurn const turn = HakkarSonsTurn(botAI, bot);
    std::vector<uint32> order;
    if (turn == SonsTurn::First)
        order.push_back(son);
    // CoA Combat (HK1): the heart the CoA script summons (92005), with the fixes on.
    if (ZgCoaFixesOn())
        order.push_back(NPC_COA_HEART_OF_HAKKAR_SCRIPT);
    order.push_back(static_cast<uint32>(ZulGurubNpcs::NPC_COA_HEART_OF_HAKKAR));
    if (turn == SonsTurn::AfterHeart)
        order.push_back(son);
    return order;
}

bool HakkarMoveToSiphonPoolAction::Execute(Event /*event*/)
{
    DynamicObject* pool = FindPoisonPool(bot, 60.0f);
    if (!pool)
        return false;
    return MoveTo(bot->GetMapId(), pool->GetPositionX(), pool->GetPositionY(), pool->GetPositionZ(), false, false,
                  false, true, MovementPriority::MOVEMENT_FORCED);
}

bool JindoWalkToTotemAction::Execute(Event /*event*/)
{
    Unit* const target = HiddenJindoTarget(botAI, bot);
    if (!target)
        return false;
    return MoveTo(target->GetMapId(), target->GetPositionX(), target->GetPositionY(), target->GetPositionZ(), false,
                  false, false, false, MovementPriority::MOVEMENT_COMBAT);
}

bool GrilekPreyRunAction::Execute(Event /*event*/)
{
    Unit* boss = AI_VALUE2(Unit*, "find target", "gri'lek");
    if (!boss)
        return false;
    return MoveAway(boss, GRILEK_PREY_KEEP_YARDS + 4.0f - bot->GetDistance2d(boss));
}
