/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "MCActions.h"
#include "CoaLava.h"
#include "Config.h"
#include "MCBombEscapeRule.h"
#include "MCBreathCones.h"
#include "MCHelpers.h"
#include "MCTriggers.h"
#include "Playerbots.h"
#include "RtiTargetValue.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

static constexpr float LIVING_BOMB_DISTANCE = 20.0f;
static constexpr float INFERNO_DISTANCE = 23.0f;

// dedicated tank positions; prevents assist tanks from positioning Core Ragers on steep walls on pull
static const Position GOLEMAGG_TANK_POSITION{795.7308, -994.8848, -207.18661};
static const Position CORE_RAGER_TANK_POSITION{846.6453, -1019.0639, -198.9819};

// Midpoint of the two tank camps (56y apart): healers standing here reach both
static const Position GOLEMAGG_HEALER_POSITION{821.2f, -1007.0f, -203.0f};
static constexpr float HEALER_POSITION_TOLERANCE = 8.0f;

static constexpr float GOLEMAGGS_TRUST_DISTANCE = 30.0f;
static constexpr float CORE_RAGER_STEP_DISTANCE = 5.0f;

using namespace MoltenCoreHelpers;

bool McMoveFromGroupAction::Execute(Event /*event*/)
{
    if (std::optional<BombSpot> const spot = SafeSpot())
        return MoveTo(bot->GetMapId(), spot->x, spot->y, spot->z);
    return MoveFromGroup(LIVING_BOMB_DISTANCE);
}

// Read once, at the first bomb: a change takes a restart.
static bool GeddonBombOn()
{
    static bool const on = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaCombat.MoltenCore.GeddonBomb.Enable", false);
    return on;
}

// None: its key is off, no idle enemy around, no way clear of them, or the raid is far enough. The plain move decides
// then.
std::optional<BombSpot> McMoveFromGroupAction::SafeSpot()
{
    Group* const group = bot->GetGroup();
    if (!group || !McCoaFixesOn() || !GeddonBombOn())
        return std::nullopt;

    std::vector<CoaRetreatPullGuardRule::Hazard> idle;
    for (ObjectGuid const guid : AI_VALUE(GuidVector, "possible targets no los"))
    {
        Creature* const creature = botAI->GetCreature(guid);
        if (!creature || !creature->IsAlive() || creature->IsInCombat() || !creature->HasReactState(REACT_AGGRESSIVE) ||
            creature->IsNeutralToAll() || creature->IsCivilian() || !creature->IsHostileTo(bot))
            continue;
        // As Creature::CanStartAttack, plus the margin.
        idle.push_back({creature->GetPositionX(), creature->GetPositionY(), creature->GetPositionZ(),
                        creature->GetAggroRange(bot) + creature->m_CombatDistance + BOMB_PULL_MARGIN});
    }
    if (idle.empty())
        return std::nullopt;

    // The same direction and the same step as MoveFromGroup.
    float x = 0.0f;
    float y = 0.0f;
    float closest = LIVING_BOMB_DISTANCE;
    std::vector<BombSpot> allies;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* const member = ref->GetSource();
        if (!member || member == bot || !member->IsAlive() || member->GetMapId() != bot->GetMapId())
            continue;
        closest = std::min(closest, bot->GetDistance2d(member));
        x += member->GetPositionX();
        y += member->GetPositionY();
        allies.push_back({member->GetPositionX(), member->GetPositionY(), member->GetPositionZ()});
    }
    float const step = LIVING_BOMB_DISTANCE - closest;
    if (allies.empty() || step <= 0.0f)
        return std::nullopt;

    BombSpot const here{bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()};
    float const away = bot->GetAngle(x / allies.size(), y / allies.size()) + static_cast<float>(M_PI);
    return BombWayOut(here, away, step, idle, allies, [&](float angle) -> std::optional<BombSpot>
    {
        // As MovementAction::Move.
        BombSpot to{here.x + std::cos(angle) * step, here.y + std::sin(angle) * step, here.z};
        float const ground = bot->GetMapWaterOrGroundLevel(to.x, to.y, here.z);
        if (ground > INVALID_HEIGHT)
            to.z = ground;
        if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, here.x, here.y, here.z, to.x, to.y, to.z, false) ||
            CoaLava::BurnsAt(bot, to.x, to.y, to.z))
            return std::nullopt;
        return to;
    });
}

bool McMoveFromBaronGeddonAction::Execute(Event /*event*/)
{
    if (Unit* boss = AI_VALUE2(Unit*, "find target", "baron geddon"))
    {
        float distToTravel = INFERNO_DISTANCE - bot->GetDistance2d(boss);
        if (distToTravel > 0)
        {
            // Stop channeling spell first
            bot->AttackStop();
            bot->CastStop();

            return MoveAway(boss, distToTravel);
        }
    }
    return false;
}

bool McShazzrahMoveAwayAction::Execute(Event /*event*/)
{
    if (Unit* boss = AI_VALUE2(Unit*, "find target", "shazzrah"))
    {
        float distToTravel = ARCANE_EXPLOSION_DISTANCE - bot->GetDistance2d(boss);
        if (distToTravel > 0)
            return MoveAway(boss, distToTravel);
    }
    return false;
}

// The nearest spot around the bot, ring by ring, that is `clearance` away from every Reflection rather
// than only from the nearest one, so a bot never runs out of one Arcane Explosion into the next. Ranged
// also stay outside Shazzrah's own explosion and within casting reach of him; on a ring, melee and tanks
// take the spot nearest Shazzrah.
static bool FindSpotClearOfReflections(Player* bot, Unit const* boss, std::vector<Creature*> const& reflections,
                                       float clearance, bool ranged, Position& spot)
{
    constexpr int ANGLE_STEPS = 16;
    constexpr float RING_STEP = 4.0f;
    constexpr float MAX_RING = 40.0f;

    for (float ring = RING_STEP; ring <= MAX_RING; ring += RING_STEP)
    {
        bool found = false;
        float bestBossDist = 0.0f;
        for (int step = 0; step < ANGLE_STEPS; ++step)
        {
            float const angle = step * (2.0f * static_cast<float>(M_PI) / ANGLE_STEPS);
            float x = bot->GetPositionX() + ring * std::cos(angle);
            float y = bot->GetPositionY() + ring * std::sin(angle);
            float z = bot->GetPositionZ();
            if (!IsClearOfReflections(reflections, x, y, clearance))
                continue;

            float const bossDist = boss->GetDistance2d(x, y);
            if (ranged && (bossDist < ARCANE_EXPLOSION_DISTANCE || bossDist > REFLECTION_RANGED_MAX_BOSS_DISTANCE))
                continue;

            if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                                 bot->GetPositionZ(), x, y, z) ||
                !IsClearOfReflections(reflections, x, y, clearance))
                continue;

            if (!found || (!ranged && bossDist < bestBossDist))
            {
                found = true;
                bestBossDist = bossDist;
                spot.Relocate(x, y, z);
                if (ranged)
                    break;
            }
        }
        if (found)
            return true;
    }
    return false;
}

bool McMoveFromShazzrahReflectionAction::Execute(Event /*event*/)
{
    Unit* boss = AI_VALUE2(Unit*, "find target", "shazzrah");
    if (!boss)
        return false;

    std::vector<Creature*> const reflections = GetShazzrahReflections(boss);
    Creature* reflection = FindReflectionNear(reflections, bot, REFLECTION_DISTANCE);
    if (!reflection)
        return false;

    // Stop past the trigger distance (hysteresis), on a spot clear of every Reflection.
    float const clearance = REFLECTION_DISTANCE + REFLECTION_CLEAR_MARGIN;
    Position spot;
    if (FindSpotClearOfReflections(bot, boss, reflections, clearance, PlayerbotAI::IsRanged(bot), spot))
        return MoveTo(bot->GetMapId(), spot.GetPositionX(), spot.GetPositionY(), spot.GetPositionZ(), false, false,
                      false, false, MovementPriority::MOVEMENT_FORCED, true);

    return MoveAway(reflection, clearance - bot->GetDistance2d(reflection));
}

bool McShazzrahTankMoveFromReflectionAction::Execute(Event /*event*/)
{
    Unit* boss = AI_VALUE2(Unit*, "find target", "shazzrah");
    if (!boss)
        return false;

    std::vector<Creature*> const reflections = GetShazzrahReflections(boss);
    Creature* reflection = FindReflectionNear(reflections, boss, REFLECTION_DISTANCE);
    if (!reflection)
        reflection = FindReflectionNear(reflections, bot, REFLECTION_DISTANCE);
    if (!reflection)
        return false;

    // Shazzrah follows his tank: walking the tank clear of every Reflection by the boss's reach brings him
    // along, which keeps every later Blink's reflection apart from the earlier ones.
    float const clearance = REFLECTION_DISTANCE + REFLECTION_CLEAR_MARGIN + boss->GetCombatReach();
    Position spot;
    if (FindSpotClearOfReflections(bot, boss, reflections, clearance, false, spot))
        return MoveTo(bot->GetMapId(), spot.GetPositionX(), spot.GetPositionY(), spot.GetPositionZ(), false, false,
                      false, false, MovementPriority::MOVEMENT_FORCED, true);

    float const distToTravel = clearance - bot->GetDistance2d(reflection);
    if (distToTravel <= 0.0f)
        return false;

    return MoveAway(reflection, distToTravel);
}

bool McAttackSacrificialChainsAction::Execute(Event /*event*/)
{
    Unit* majordomo = AI_VALUE2(Unit*, "find target", "majordomo executus");
    if (!majordomo)
        return false;

    Creature* chain = FindSacrificialChains(majordomo, bot);
    if (!chain || bot->GetVictim() == chain)
        return false;

    return Attack(chain);
}

bool McMoveFromLavaAction::Execute(Event /*event*/)
{
    // Escape to the nearest raid member on dry ground: raids fight on the
    // rock shelves, so a dry teammate marks the closest safe floor.
    Unit* dryTarget = nullptr;
    float bestDist = 100.0f;

    if (Group* group = bot->GetGroup())
    {
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (!member || member == bot || !member->IsAlive() || member->GetMapId() != bot->GetMapId())
                continue;

            if (member->GetLiquidData().Flags & MAP_LIQUID_TYPE_MAGMA)
                continue;

            float dist = bot->GetDistance(member);
            if (dist < bestDist)
            {
                bestDist = dist;
                dryTarget = member;
            }
        }
    }

    // No dry raid member in range: stay put and let the in-lava trigger fire
    // again — any other destination (the current target included) can path
    // straight back into the pool.
    if (!dryTarget)
        return false;

    bot->CastStop();

    if (!MoveTo(dryTarget->GetMapId(), dryTarget->GetPositionX(), dryTarget->GetPositionY(),
                dryTarget->GetPositionZ(), false, false, false, true, MovementPriority::MOVEMENT_FORCED))
        return false;

    // Hold the AI so rotation/facing actions can't cancel the escape spline
    // mid-lava. Capped at 2s on purpose: the in-lava trigger refires and
    // re-issues the escape while the bot is still swimming.
    constexpr uint32 MAX_ESCAPE_HOLD_MS = 2000;
    constexpr float MIN_ESCAPE_SPEED = 0.1f;

    float const speed = bot->GetSpeed(MOVE_RUN);
    if (speed > MIN_ESCAPE_SPEED)
        botAI->SetNextCheckDelay(std::min(MAX_ESCAPE_HOLD_MS, uint32(1000.0f * bot->GetDistance(dryTarget) / speed)));

    return true;
}

bool McGolemaggBackOffAction::Execute(Event /*event*/)
{
    Unit* boss = AI_VALUE2(Unit*, "find target", "golemagg the incinerator");
    if (!boss)
        return false;

    // Out of swing range the stack stops growing and expires 30s after
    // the last application; the multiplier blocks re-engaging until then.
    bot->CastStop();

    float distToTravel = MAGMA_SPLASH_BACK_OFF_DISTANCE - bot->GetDistance2d(boss);
    if (distToTravel <= 0.0f)
        return true;

    return MoveAway(boss, distToTravel);
}

bool McGolemaggMarkBossAction::Execute(Event /*event*/)
{
    if (Unit* boss = AI_VALUE2(Unit*, "find target", "golemagg the incinerator"))
    {
        if (Group* group = bot->GetGroup())
        {
            ObjectGuid currentSkullGuid = group->GetTargetIcon(RtiTargetValue::skullIndex);
            if (currentSkullGuid.IsEmpty() || currentSkullGuid != boss->GetGUID())
            {
                group->SetTargetIcon(RtiTargetValue::skullIndex, bot->GetGUID(), boss->GetGUID());
                return true;
            }
        }
    }
    return false;
}

bool McGolemaggTankAction::MoveUnitToPosition(Unit* target, Position const& tankPosition, float maxDistance,
                                              float stepDistance)
{
    if (bot->GetVictim() != target)
        return Attack(target);
    if (target->GetVictim() == bot)
    {
        float distanceToTankPosition = bot->GetExactDist2d(tankPosition.GetPositionX(), tankPosition.GetPositionY());
        if (distanceToTankPosition > maxDistance)
        {
            float dX = tankPosition.GetPositionX() - bot->GetPositionX();
            float dY = tankPosition.GetPositionY() - bot->GetPositionY();
            float dist = sqrt(dX * dX + dY * dY);
            float moveX = bot->GetPositionX() + (dX / dist) * stepDistance;
            float moveY = bot->GetPositionY() + (dY / dist) * stepDistance;
            return MoveTo(bot->GetMapId(), moveX, moveY, bot->GetPositionZ(), false, false,
                          false, false, MovementPriority::MOVEMENT_COMBAT, true,
                          true);
        }
    }
    else if (botAI->DoSpecificAction("taunt spell", Event(), true))
        return true;
    return false;
}

bool McGolemaggTankAction::FindCoreRagers(Unit*& coreRager1, Unit*& coreRager2) const
{
    coreRager1 = coreRager2 = nullptr;
    for (auto const& target : AI_VALUE(GuidVector, "possible targets no los"))
    {
        Unit* unit = botAI->GetUnit(target);
        if (unit && unit->IsAlive() && IsMcEntry(unit->GetEntry(), NPC_CORE_RAGER))
        {
            if (coreRager1 == nullptr)
                coreRager1 = unit;
            else if (coreRager2 == nullptr)
            {
                coreRager2 = unit;
                break; // There should be no third Core Rager.
            }
        }
    }
    return coreRager1 != nullptr && coreRager2 != nullptr;
}

bool McGolemaggMainTankAttackGolemaggAction::Execute(Event /*event*/)
{
    // At this point, we know we are not the last living tank in the group.
    if (Unit* boss = AI_VALUE2(Unit*, "find target", "golemagg the incinerator"))
    {
        Unit* coreRager1;
        Unit* coreRager2;
        if (!FindCoreRagers(coreRager1, coreRager2))
            return false; // safety check

        // We only need to move if the Core Ragers still have Golemagg's Trust
        if (coreRager1->HasAura(SPELL_GOLEMAGGS_TRUST) || coreRager2->HasAura(SPELL_GOLEMAGGS_TRUST))
            return MoveUnitToPosition(boss, GOLEMAGG_TANK_POSITION, boss->GetCombatReach());
    }
    return false;
}

bool McGolemaggHealerPositionAction::Execute(Event /*event*/)
{
    if (bot->GetExactDist2d(GOLEMAGG_HEALER_POSITION) <= HEALER_POSITION_TOLERANCE)
        return false;

    return MoveTo(bot->GetMapId(), GOLEMAGG_HEALER_POSITION.GetPositionX(), GOLEMAGG_HEALER_POSITION.GetPositionY(),
                  GOLEMAGG_HEALER_POSITION.GetPositionZ(), false, false, false, false,
                  MovementPriority::MOVEMENT_COMBAT, true, false);
}

bool McGolemaggAssistTankAttackCoreRagerAction::Execute(Event event)
{
    Unit* boss = AI_VALUE2(Unit*, "find target", "golemagg the incinerator");
    if (!boss)
        return false;

    // Step 0: Filter additional assist tanks. We only need 2.
    bool isFirstAssistTank = PlayerbotAI::IsAssistTankOfIndex(bot, 0, true);
    bool isSecondAssistTank = PlayerbotAI::IsAssistTankOfIndex(bot, 1, true);
    if (!isFirstAssistTank && !isSecondAssistTank)
        return Attack(boss);

    // Step 1: Find both Core Ragers
    Unit* coreRager1;
    Unit* coreRager2;
    if (!FindCoreRagers(coreRager1, coreRager2))
        return false; // safety check

    // Step 2: Assign Core Rager to bot
    Unit* myCoreRager = nullptr;
    Unit* otherCoreRager = nullptr;
    if (isFirstAssistTank)
    {
        myCoreRager = coreRager1;
        otherCoreRager = coreRager2;
    }
    else // isSecondAssistTank is always true here
    {
        myCoreRager = coreRager2;
        otherCoreRager = coreRager1;
    }

    // Step 3: Select the right target
    if (myCoreRager->GetVictim() != bot)
    {
        // Step 3.1: My Core Rager isn't attacking me. Attack until it does.
        if (bot->GetVictim() != myCoreRager)
            return Attack(myCoreRager);
        return botAI->DoSpecificAction("taunt spell", event, true);
    }

    Unit* otherCoreRagerVictim = otherCoreRager->GetVictim();
    if (otherCoreRagerVictim) // Core Rager victim can be NULL
    {
        // Step 3.2: Check if the other Core Rager isn't attacking its assist tank.
        Player* otherCoreRagerPlayerVictim = otherCoreRagerVictim->ToPlayer();
        if (otherCoreRagerPlayerVictim &&
            !PlayerbotAI::IsAssistTankOfIndex(otherCoreRagerPlayerVictim, 0, true) &&
            !PlayerbotAI::IsAssistTankOfIndex(otherCoreRagerPlayerVictim, 1, true))
        {
            // Assume we are the only assist tank or the other assist tank is dead => pick up other Core Rager!
            if (bot->GetVictim() != otherCoreRager)
                return Attack(otherCoreRager);
            return botAI->DoSpecificAction("taunt spell", event, true);
        }
    }

    if (bot->GetVictim() != myCoreRager)
        return Attack(myCoreRager); // Step 3.3: Attack our Core Rager in case we previously switched in 3.2.

    // Step 4: Prevent Golemagg's Trust on Core Ragers
    if (myCoreRager->HasAura(SPELL_GOLEMAGGS_TRUST) ||
        (otherCoreRagerVictim == bot && otherCoreRager->HasAura(SPELL_GOLEMAGGS_TRUST)))
    {
        // Step 4.1: Move Core Ragers to dedicated tank position (only if Golemagg is far enough away from said position)
        float bossDistanceToCoreRagerTankPosition = boss->GetExactDist2d(
            CORE_RAGER_TANK_POSITION.GetPositionX(), CORE_RAGER_TANK_POSITION.GetPositionY());
        if (bossDistanceToCoreRagerTankPosition > GOLEMAGGS_TRUST_DISTANCE)
        {
            float distanceToTankPosition = bot->GetExactDist2d(CORE_RAGER_TANK_POSITION.GetPositionX(),
                                                               CORE_RAGER_TANK_POSITION.GetPositionY());
            if (distanceToTankPosition > CORE_RAGER_STEP_DISTANCE)
                return MoveUnitToPosition(myCoreRager, CORE_RAGER_TANK_POSITION, CORE_RAGER_STEP_DISTANCE);
        }

        // Step 4.2: if boss is too close to tank position, or we are already there, move away from Golemagg to try to out-range Golemagg's Trust
        return MoveAway(boss, CORE_RAGER_STEP_DISTANCE, true);
    }

    return false;
}

Unit* McCoreHoundMarkAction::GetTarget()
{
    Unit* highestHealthHound = nullptr;
    for (auto const& [guid, ref] : bot->GetThreatMgr().GetThreatenedByMeList())
    {
        Unit* unit = ref->GetOwner();
        if (unit && unit->IsAlive() && IsMcEntry(unit->GetEntry(), NPC_CORE_HOUND))
        {
            if (!highestHealthHound || unit->GetHealth() > highestHealthHound->GetHealth())
                highestHealthHound = unit;
        }
    }

    if (!highestHealthHound)
        return nullptr;

    Group* group = bot->GetGroup();
    ObjectGuid currentSkullGuid = group ? group->GetTargetIcon(RtiTargetValue::skullIndex) : ObjectGuid::Empty;
    if (!currentSkullGuid.IsEmpty() && currentSkullGuid != highestHealthHound->GetGUID())
    {
        // Only switch skull if the new target has meaningfully more health (10% buffer) to prevent rapid re-marking
        if (Unit* currentSkullUnit = botAI->GetUnit(currentSkullGuid))
            if (currentSkullUnit->IsAlive() && highestHealthHound->GetHealth() <= currentSkullUnit->GetHealth() * 1.10f)
                return nullptr;
    }

    if (currentSkullGuid.IsEmpty() || currentSkullGuid != highestHealthHound->GetGUID())
        return highestHealthHound;

    return nullptr;
}

bool McCoreHoundMarkAction::Execute(Event /*event*/)
{
    Unit* target = GetTarget();
    if (!target)
        return false;

    bot->GetGroup()->SetTargetIcon(RtiTargetValue::skullIndex, bot->GetGUID(), target->GetGUID());
    return true;
}

bool McMajordomoStopAttackAction::Execute(Event /*event*/)
{
    // Auto-attack keeps swinging into the Damage Shield; the multiplier keeps the bot from re-engaging.
    return bot->AttackStop();
}

bool McRagnarosSonsMarkAction::Execute(Event /*event*/)
{
    Group* group = bot->GetGroup();
    if (!group)
        return false;
    ObjectGuid const skull = group->GetTargetIcon(RtiTargetValue::skullIndex);
    if (Unit* current = skull.IsEmpty() ? nullptr : botAI->GetUnit(skull))
        if (current->IsAlive() && (IsMcEntry(current->GetEntry(), NPC_COA_LESSER_SON_OF_FLAME) ||
                                   IsMcEntry(current->GetEntry(), NPC_COA_SON_OF_FLAME) ||
                                   IsMcEntry(current->GetEntry(), NPC_COA_GREATER_SON_OF_FLAME) ||
                                   IsMcEntry(current->GetEntry(), NPC_COA_UNSTABLE_SON_OF_FLAME)))
            return false;  // the kill in progress finishes
    Creature* son = FindSonOfFlameToKill(bot);
    if (!son)
        return false;
    group->SetTargetIcon(RtiTargetValue::skullIndex, bot->GetGUID(), son->GetGUID());
    return true;
}

bool McGarrFireswornMarkAction::Execute(Event /*event*/)
{
    Group* group = bot->GetGroup();
    if (!group)
        return false;
    ObjectGuid const skull = group->GetTargetIcon(RtiTargetValue::skullIndex);
    if (Unit* current = skull.IsEmpty() ? nullptr : botAI->GetUnit(skull))
        if (current->IsAlive() && IsMcEntry(current->GetEntry(), NPC_GARR_FIRESWORN))
            return false;  // the kill in progress finishes
    Creature* add = FindFireswornToKill(bot);
    if (!add)
        return false;
    group->SetTargetIcon(RtiTargetValue::skullIndex, bot->GetGUID(), add->GetGUID());
    return true;
}

bool McGarrMoveFromFireswornAction::Execute(Event /*event*/)
{
    Creature* add = FindDyingFireswornNear(bot, FIRESWORN_ERUPTION_YARDS + 1.0f);
    if (!add)
        return false;
    return MoveAway(add, FIRESWORN_ERUPTION_YARDS + 3.0f - bot->GetDistance2d(add));
}

bool McRaidDispelAction::Execute(Event /*event*/)
{
    uint32 spellId = 0;
    Player* target = McRaidDispelTarget(bot, spellId);
    if (!target || !spellId || !botAI->CanCastSpell(spellId, target))
        return false;
    return botAI->CastSpell(spellId, target);
}

bool McMagmadarLeaveHeadBreathAction::Execute(Event /*event*/)
{
    DungeonBoss::FrontalCone const* cone = nullptr;
    Unit* caster = DungeonBoss::ConeOver(botAI, context, bot, MoltenCoreHelpers::MAGMADAR_HEAD_BREATHS, cone);
    return caster && MoveOutOfCone(caster, *cone);
}
