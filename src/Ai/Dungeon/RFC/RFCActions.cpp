/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "RFCActions.h"
#include "AiObjectContext.h"
#include "PathGenerator.h"
#include "Playerbots.h"
#include "TaragamanWalkRule.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace
{
    // Whether a bot can stand at (x, y) near reference height z: ground found, no drop of more than
    // TARAGAMAN_ARM_MAX_DROP and no lava or slime over it (the pit around the pillars, where four bench runs
    // ended). The spot and the half-way point are both checked. z is set to the ground height.
    bool TaragamanSafeGround(Player* bot, float x, float y, float& z)
    {
        Map* map = bot->GetMap();
        float const refZ = bot->GetPositionZ();
        for (float part : { 0.5f, 1.0f })
        {
            float const px = bot->GetPositionX() + (x - bot->GetPositionX()) * part;
            float const py = bot->GetPositionY() + (y - bot->GetPositionY()) * part;
            float const ground = map->GetHeight(bot->GetPhaseMask(), px, py, refZ + 3.0f);
            if (ground <= INVALID_HEIGHT || std::fabs(ground - refZ) > TARAGAMAN_ARM_MAX_DROP)
                return false;
            LiquidData const liquid = map->GetLiquidData(bot->GetPhaseMask(), px, py, ground, bot->GetCollisionHeight(), {});
            if (liquid.Status != LIQUID_MAP_NO_WATER && liquid.Level > ground - 0.2f)
                return false;
            if (part == 1.0f)
                z = ground;
        }
        return true;
    }

    // Whether the path the bot will take to `spot` stays on the rock, all along. The summoned rock is left out of the
    // heights: bots walk through it, and it read as a wall between a bot and its cover.
    bool TaragamanSafeWalk(Player* bot, Position const& spot)
    {
        PathGenerator path(bot);
        path.CalculatePath(spot.GetPositionX(), spot.GetPositionY(), spot.GetPositionZ(), false);
        Movement::PointsArray const& points = path.GetPath();
        // A path that stops short would leave the bot forever on its way, its casts cut at every pass.
        if (points.empty() || spot.GetExactDist2d(points.back().x, points.back().y) > TaragamanWalkRule::ARRIVED)
            return false;

        // Every yard of the path.
        std::vector<std::pair<float, float>> steps;
        float fromX = bot->GetPositionX(), fromY = bot->GetPositionY();
        for (G3D::Vector3 const& point : points)
        {
            int const count = int(std::ceil(std::hypot(point.x - fromX, point.y - fromY) / TaragamanWalkRule::STEP));
            for (int i = 1; i <= count; ++i)
                steps.emplace_back(fromX + (point.x - fromX) * i / count, fromY + (point.y - fromY) * i / count);
            fromX = point.x;
            fromY = point.y;
        }

        // From the floor under the bot: it may stand on top of the summoned rock.
        Map* const map = bot->GetMap();
        float const floor = map->GetHeight(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ() + 2.0f);
        float const startZ = floor > INVALID_HEIGHT ? floor : bot->GetPositionZ();
        return TaragamanWalkRule::WalkIsSafe(startZ, spot.GetPositionZ(), int(steps.size()), [&](int i, float previousZ)
        {
            auto const [x, y] = steps[i];
            TaragamanWalkRule::Sample sample;
            sample.z = map->GetHeight(x, y, previousZ + 2.0f);
            sample.ground = sample.z > INVALID_HEIGHT;
            if (sample.ground)
            {
                LiquidData const liquid =
                    map->GetLiquidData(bot->GetPhaseMask(), x, y, sample.z, bot->GetCollisionHeight(), {});
                sample.lava = liquid.Status != LIQUID_MAP_NO_WATER && liquid.Level > sample.z - 0.2f;
            }
            return sample;
        });
    }
}

bool AttackOggleflintAddAction::isUseful() { return !botAI->IsHeal(bot); }
bool AttackOggleflintAddAction::Execute(Event /*event*/)
{
    Unit* add = RagefireEscort::Nearest(botAI, bot, context, "oggleflint",
                                        {NPC_RAGEFIRE_SHAMAN, NPC_RAGEFIRE_TROGG});
    if (!add || AI_VALUE(Unit*, "current target") == add)
        return false;

    return Attack(add);
}

bool AttackJergoshAddAction::isUseful() { return !botAI->IsHeal(bot); }
bool AttackJergoshAddAction::Execute(Event /*event*/)
{
    Unit* add = RagefireEscort::Nearest(botAI, bot, context, "jergosh the invoker",
                                        {NPC_SEARING_BLADE_CULTIST});
    if (!add || AI_VALUE(Unit*, "current target") == add)
        return false;

    return Attack(add);
}

bool AttackBazzalanAction::Execute(Event /*event*/)
{
    Unit* boss = AI_VALUE2(Unit*, "find target", "bazzalan");
    if (!boss || AI_VALUE(Unit*, "current target") == boss)
        return false;

    return Attack(boss);
}

bool TaragamanAvoidFireNovaAction::Execute(Event /*event*/)
{
    Unit* boss = AI_VALUE2(Unit*, "find target", "taragaman the hungerer");
    if (!boss)
        return false;

    float const distance = bot->GetExactDist2d(boss->GetPosition());
    float const wanted = FIRE_NOVA_RADIUS + FIRE_NOVA_SAFETY;
    if (distance >= wanted)
        return false;

    // keepLevel: his platform stands over a pit of lava, and a healer stepped off it (bench, 25/12).
    return MoveAway(boss, wanted - distance, false, nullptr, true);
}

// Once in cover the action steps aside: the bot keeps casting and healing from behind the pillar,
// and the multiplier only keeps movement from taking it back out.
bool TaragamanHideBehindPillarAction::isUseful()
{
    Unit* boss = TaragamanPillar::Boss(botAI, context);
    Creature* pillar = TaragamanPillar::Find(bot);
    return boss && pillar && !TaragamanPillar::InCover(bot, boss, pillar);
}

bool TaragamanAvoidEarthBreakAction::Execute(Event /*event*/)
{
    Creature* pillar = TaragamanPillar::EruptingNear(bot);
    if (!pillar)
        return false;

    if (bot->IsNonMeleeSpellCast(false))
        bot->InterruptNonMeleeSpells(false);

    // Forced, so a cover run that is still under way cannot hold the bot inside the zone. Straight away from the
    // pillar first, then 45 and 90 degrees either side: a bot between the pillar and the pit edge must not run
    // into the lava (Dungeon Clear review, 2.9.5). No safe spot: the bot stays rather than jumping in.
    float const base = pillar->GetAngle(bot);
    float const radius = EARTH_BREAK_RADIUS + EARTH_BREAK_SAFETY + 0.5f;
    for (float offset : { 0.0f, float(M_PI) / 4, -float(M_PI) / 4, float(M_PI) / 2, -float(M_PI) / 2 })
    {
        float x = pillar->GetPositionX() + std::cos(base + offset) * radius;
        float y = pillar->GetPositionY() + std::sin(base + offset) * radius;
        float z = bot->GetPositionZ();
        bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
                                                       x, y, z);
        if (!TaragamanSafeGround(bot, x, y, z))
            continue;
        return MoveTo(bot->GetMapId(), x, y, z, false, false, false, true, MovementPriority::MOVEMENT_FORCED);
    }
    return false;
}

bool TaragamanHoldCenterAction::Execute(Event /*event*/)
{
    Unit* boss = TaragamanPillar::Boss(botAI, context);
    std::optional<Position> const spot = boss ? TaragamanArena::TankSpot(bot, boss) : std::nullopt;
    if (!spot || bot->GetExactDist2d(spot->GetPositionX(), spot->GetPositionY()) <= TARAGAMAN_TANK_TOLERANCE)
        return false;

    return MoveTo(bot->GetMapId(), spot->GetPositionX(), spot->GetPositionY(), spot->GetPositionZ(), false, false,
                  false, true, MovementPriority::MOVEMENT_COMBAT);
}

std::optional<Position> TaragamanHideBehindPillarAction::Spot(Unit* boss, Creature* pillar)
{
    bool const erupting = TaragamanPillar::IsErupting(pillar);
    bool const risen = TaragamanPillar::HasCore(pillar);
    if (pillar->GetGUID() != pillarGuid)
    {
        pillarGuid = pillar->GetGUID();
        failed.clear();
        keptAt = 0;
    }

    uint32 const now = getMSTime();
    if (keptAt && erupting == pillarErupting && risen == pillarRisen &&
        getMSTimeDiff(keptAt, now) < TARAGAMAN_COVER_KEPT)
        return keptSpot;

    pillarErupting = erupting;
    pillarRisen = risen;
    keptAt = std::max<uint32>(now, 1);
    // Cover behind the pillar only by solid ground, never over the pit (Dungeon Clear review, 2.9.5).
    keptSpot = TaragamanPillar::CoverSpot(bot, boss, pillar, failed,
                                          [this](Position const& to) { return TaragamanSafeWalk(bot, to); });
    if (!keptSpot)
        LOG_DEBUG("playerbots.coa", "taragaman cover: {} at {} finds no walk to the pillar at {}", bot->GetName(),
                  bot->GetPosition().ToString(), pillar->GetPosition().ToString());
    return keptSpot;
}

bool TaragamanHideBehindPillarAction::Execute(Event /*event*/)
{
    Unit* boss = TaragamanPillar::Boss(botAI, context);
    Creature* pillar = TaragamanPillar::Find(bot);
    if (!boss || !pillar || TaragamanPillar::InCover(bot, boss, pillar))
        return false;

    auto const arrival = [&](Position const& to)
    {
        return TaragamanWalkRule::JudgeArrival(
            bot->GetExactDist2d(to.GetPositionX(), to.GetPositionY()), !bot->movespline->Finalized(),
            TaragamanPillar::HasCore(pillar),
            TaragamanPillar::Hidden(bot, boss, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()));
    };

    std::optional<Position> spot = Spot(boss, pillar);
    if (spot && arrival(*spot) == TaragamanWalkRule::Arrival::Exposed)
    {
        // It stands there, but higher than planned or at the edge of the shadow: that spot is out for this pillar.
        failed.emplace_back(spot->GetPositionX(), spot->GetPositionY());
        keptAt = 0;
        spot = Spot(boss, pillar);
    }

    // Already on the best spot there is, or no spot at all: keep casting.
    if (!spot || arrival(*spot) != TaragamanWalkRule::Arrival::Walk)
        return false;

    // Until the pillar has broken out, its Earth Break is not to be crossed; the bot waits where it is.
    if (TaragamanPillar::PathCrossesEruption(bot, pillar, *spot))
    {
        if (bot->isMoving())
            bot->StopMoving();
        return true;
    }

    if (bot->IsNonMeleeSpellCast(false))
        bot->InterruptNonMeleeSpells(false);

    return MoveTo(bot->GetMapId(), spot->GetPositionX(), spot->GetPositionY(), spot->GetPositionZ(), false, false,
                  false, true, MovementPriority::MOVEMENT_FORCED);
}
