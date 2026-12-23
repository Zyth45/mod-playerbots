/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaLava.h"

#include "DBCStores.h"
#include "LastMovementValue.h"
#include "Log.h"
#include "Map.h"
#include "MoveSpline.h"
#include "Playerbots.h"
#include <algorithm>

namespace
{
constexpr uint32 NO_BANK_RETRY_MS = 3 * IN_MILLISECONDS;
constexpr uint32 SAME_WAY_OUT_MS = 5 * IN_MILLISECONDS;
constexpr float FLOOR_SEARCH = 50.0f;

// As the core hurts a player: lava at the first contact (Player::HandleDrowning), slime only where the liquid has a
// spell of its own, cast on who swims in it (Unit::ProcessTerrainStatusUpdate). Common slime does nothing.
bool Hurts(LiquidData const& liquid)
{
    bool const swims = liquid.Status & MAP_LIQUID_STATUS_SWIMMING;
    if (liquid.Flags & MAP_LIQUID_TYPE_MAGMA)
        return swims || liquid.Status == LIQUID_MAP_WATER_WALK;
    if (!swims || !(liquid.Flags & MAP_LIQUID_TYPE_SLIME))
        return false;
    LiquidTypeEntry const* entry = sLiquidTypeStore.LookupEntry(liquid.Entry);
    return entry && entry->SpellId;
}

LiquidData LiquidAt(Unit const* unit, float x, float y, float z)
{
    return unit->GetMap()->GetLiquidData(unit->GetPhaseMask(), x, y, z, unit->GetCollisionHeight(),
                                         uint8(MAP_LIQUID_TYPE_MAGMA | MAP_LIQUID_TYPE_SLIME));
}
}  // namespace

bool CoaLava::Burns(Unit const* unit) { return unit && unit->IsInWorld() && Hurts(unit->GetLiquidData()); }

bool CoaLava::BurnsAt(Unit const* unit, float x, float y, float z)
{
    return unit && unit->IsInWorld() && Hurts(LiquidAt(unit, x, y, z));
}

bool CoaLavaTrigger::IsActive()
{
    return sPlayerbotAIConfig.coaAvoidLava && bot->IsAlive() && CoaLava::Burns(bot);
}

bool CoaLeaveLavaAction::isUseful()
{
    if (!sPlayerbotAIConfig.coaAvoidLava || !CoaLava::Burns(bot) || !botAI->CanMove() || bot->GetVehicle() ||
        bot->GetTransport() || bot->IsInFlight() || IsWaitingForLastMove(MovementPriority::MOVEMENT_FORCED))
        return false;
    if (noBankAtMs && GetMSTimeDiffToNow(noBankAtMs) < NO_BANK_RETRY_MS)
        return false;

    CoaLavaRule::Now now;
    now.inCombat = bot->IsInCombat();
    now.moving = bot->movespline->Initialized() && !bot->movespline->Finalized();
    if (now.moving)
    {
        G3D::Vector3 const end = bot->movespline->FinalDestination();
        now.endsDry = !CoaLava::BurnsAt(bot, end.x, end.y, end.z);
        now.yardsLeft = bot->GetExactDist(end.x, end.y, end.z);
        // Already on the way to the bank it chose, however far.
        if (now.endsDry && leftAtMs && CoaLavaRule::Yards(bank, {end.x, end.y, end.z}) < 1.0f)
            return false;
    }
    Player* master = botAI->GetMaster();
    now.behindPlayer = master && master != bot && IsRealPlayer(master) && master->IsInMap(bot) &&
                       botAI->HasStrategy("follow", BOT_STATE_NON_COMBAT);
    return !CoaLavaRule::GoesOn(now);
}

bool CoaLeaveLavaAction::Execute(Event /*event*/)
{
    Map* map = bot->GetMap();
    auto const probe = [&](float x, float y, float from)
    {
        CoaLavaRule::Ground ground;
        ground.floor = map->GetHeight(bot->GetPhaseMask(), x, y, from, true, FLOOR_SEARCH);
        ground.found = ground.floor > INVALID_HEIGHT;
        if (ground.found)
        {
            LiquidData const liquid = LiquidAt(bot, x, y, ground.floor);
            ground.burns = Hurts(liquid);
            ground.level = liquid.Level;
        }
        return ground;
    };

    CoaLavaRule::Spot const here{bot->GetPositionX(), bot->GetPositionY(),
                                 std::max(bot->GetPositionZ(), bot->GetLiquidData().Level)};
    std::vector<CoaLavaRule::Spot> banks;
    for (int i = 0; i < CoaLavaRule::HEADINGS; ++i)
    {
        float const heading = bot->GetOrientation() + 2.0f * float(M_PI) * i / CoaLavaRule::HEADINGS;
        if (std::optional<CoaLavaRule::Spot> const spot = CoaLavaRule::Bank(here, heading, probe))
            if (bot->IsWithinLOS(spot->x, spot->y, spot->z))
                banks.push_back(*spot);
    }

    std::optional<CoaLavaRule::Spot> goal;
    if (Player* master = botAI->GetMaster(); master && master != bot && master->IsInMap(bot))
        goal = CoaLavaRule::Spot{master->GetPositionX(), master->GetPositionY(), master->GetPositionZ()};

    std::optional<CoaLavaRule::Spot> const chosen = CoaLavaRule::Choose(here, banks, bot->IsInCombat(), goal);
    if (!chosen || !IsMovingAllowed())
    {
        noBankAtMs = getMSTime();
        return false;
    }
    if (bot->IsNonMeleeSpellCast(true))
        bot->InterruptNonMeleeSpells(true);
    if (bot->IsSitState())
        bot->SetStandState(UNIT_STAND_STATE_STAND);
    // In a straight line, not by MoveTo, which asks the path finder unless the bot swims: for bots it leaves lava out
    // (PathGenerator::UpdateFilter), so it knows no way out of it and may start from another floor.
    DoMovePoint(bot, chosen->x, chosen->y, chosen->z, false, false);
    AI_VALUE(LastMovement&, "last movement")
        .Set(bot->GetMapId(), chosen->x, chosen->y, chosen->z, bot->GetOrientation(),
             std::min(1000.0f * MoveDelay(bot->GetExactDist(chosen->x, chosen->y, chosen->z)),
                      float(sPlayerbotAIConfig.maxWaitForMove)),
             MovementPriority::MOVEMENT_FORCED);

    // One line for a way out: the same one taken up again is not another.
    if (!leftAtMs || GetMSTimeDiffToNow(leftAtMs) > SAME_WAY_OUT_MS)
        LOG_INFO("playerbots.coa", "coa lava: {} leaves it, map {} at {:.1f} {:.1f} {:.1f} to {:.1f} {:.1f} {:.1f}{}",
                 bot->GetName(), bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
                 chosen->x, chosen->y, chosen->z, bot->IsInCombat() ? " (in a fight)" : "");
    leftAtMs = getMSTime();
    bank = *chosen;
    WaitForReach(CoaLavaRule::Yards(here, bank));
    return true;
}
