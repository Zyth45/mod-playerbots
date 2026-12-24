/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaArenaPairing.h"
#include "CoaQuestMenu.h"
#include "CoaSoul.h"

#include "CoaWorldBots.h"  // CoA World: CoaWorldQuestQuarantined, CoaWorldAreaTooHigh
#include "CoaRpgTrade.h"
#include "CoaBotAuctions.h"
#include "CoaCityLife.h"
#include "CoaSafeMove.h"
#include "CoaPathProbe.h"
#include "CoaSafeMoveRules.h"
#include "CoaQuestLogRules.h"
#include "NewRpgBaseAction.h"
#include "BroadcastHelper.h"
#include "ChatHelper.h"
#include "Creature.h"
#include "GameObject.h"
#include "GossipDef.h"
#include "GridTerrainData.h"
#include "IVMapMgr.h"
#include "LFGMgr.h"
#include "NewRpgInfo.h"
#include "NewRpgStrategy.h"
#include "Object.h"
#include "ObjectAccessor.h"
#include "ObjectDefines.h"
#include "ObjectGuid.h"
#include "ObjectMgr.h"
#include "OutdoorPvPMgr.h"
#include "PathGenerator.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "PlayerbotTextMgr.h"
#include "Group.h"
#include "Playerbots.h"
#include "Position.h"
#include "QuestDef.h"
#include "QuestPackets.h"
#include "Random.h"
#include <cmath>
#include "RandomPlayerbotMgr.h"
#include "SharedDefines.h"
#include "StatsWeightCalculator.h"
#include "Timer.h"
#include "TravelMgr.h"
#include "G3D/Vector2.h"
#include "CoaRealPlayerSight.h"
#include <atomic>
#include <ctime>

QuestStatusData const* NewRpgBaseAction::GetQuestStatusData(uint32 questId) const
{
    QuestStatusMap const& statusMap = bot->getQuestStatusMap();
    auto const itr = statusMap.find(questId);
    return itr != statusMap.end() ? &itr->second : nullptr;
}

bool NewRpgBaseAction::MoveFarTo(WorldPosition dest)
{
    if (dest == WorldPosition())
        return false;

    // Don't start a ground move while the bot is on a taxi: the MovePoint issued
    // below would fight the active flight spline. Returning true consumes the tick
    // instead of returning false, because the callers of MoveFarTo fall through to
    // MoveRandomNear, which is also a ground move.
    if (bot->IsInFlight())
        return true;

    if (dest != botAI->rpgInfo.moveFarPos)
    {
        // clear stuck information if it's a new dest
        botAI->rpgInfo.SetMoveFarTo(dest);
    }
    // CoA 3.2.2: the time the bot spent fighting (or doing anything but this walk) does not count as time stuck:
    // after a long fight on the way, it teleported to its target at once. A gap of more than MOVE_FAR_GAP_MS between
    // two calls moves the progress mark forward by that gap.
    {
        constexpr uint32 MOVE_FAR_GAP_MS = 5000;
        uint32 const now = getMSTime();
        uint32& last = botAI->rpgInfo.moveFarLastMs;
        if (last && botAI->rpgInfo.stuckTs)
        {
            uint32 const gap = getMSTimeDiff(last, now);
            if (gap > MOVE_FAR_GAP_MS)
                botAI->rpgInfo.stuckTs += gap;
        }
        last = now;
    }

    // performance optimization
    if (IsWaitingForLastMove(MovementPriority::MOVEMENT_NORMAL))
    {
        return false;
    }

    // Let previously committed movement finish before recomputing.
    //
    // MoveTo internally caps its stored delay at maxWaitForMove
    // (default 5s), but a long path (200+ yd routed around a
    // mountain) takes 30+ seconds to walk. After 5s
    // IsWaitingForLastMove returns false and MoveFarTo re-enters.
    // Without this gate, DoMovePoint would call mm->Clear() and
    // reissue MovePoint from the new bot position — and from a new
    // position mmap's partial-path endpoint often differs, so the
    // bot gets clobbered mid-walk and ends up oscillating (e.g.
    // cave entrance -> inside cave -> cave entrance -> mountain
    // base -> cave entrance...) around an unreachable destination.
    //
    // If the bot is still actively walking toward its last
    // committed point on the same map, just let the current spline
    // finish. The stuck counter below continues to track real
    // progress toward dest and triggers teleport recovery if the
    // committed paths genuinely aren't closing the gap.
    {
        LastMovement& lastMove = AI_VALUE(LastMovement&, "last movement");
        if (bot->isMoving() && lastMove.lastMoveToMapId == bot->GetMapId())
        {
            float remaining = bot->GetExactDist(lastMove.lastMoveToX, lastMove.lastMoveToY, lastMove.lastMoveToZ);
            if (remaining > 10.0f)
                return true;
        }
    }

    // stuck check
    float disToDest = bot->GetDistance(dest);
    // Require a meaningful improvement (5yd) to reset the stuck counter.
    // The old 1yd threshold was small enough that bots oscillating back
    // and forth around an obstacle would keep "making progress" forever
    // and never trigger the teleport recovery below.
    if (disToDest + 5.0f < botAI->rpgInfo.nearestMoveFarDis)
    {
        botAI->rpgInfo.nearestMoveFarDis = disToDest;
        botAI->rpgInfo.stuckTs = getMSTime();
        botAI->rpgInfo.stuckAttempts = 0;
    }
    else if (++botAI->rpgInfo.stuckAttempts >= 5 && GetMSTimeDiffToNow(botAI->rpgInfo.stuckTs) >= stuckTime)
    {
        // No meaningful progress toward dest for `stuckTime`: fall
        // back to teleporting directly so the bot can get on with
        // its RPG objective instead of oscillating indefinitely.
        if (sPlayerbotAIConfig.teleportOnlyOutOfSight && CoaRealPlayerSight::SeenByRealPlayer(bot))
        {
            // Seen: wait without walking, still counted as stuck, so it teleports the moment nobody watches. Seen
            // for 2 more minutes: give the target up. The progress mark is reset too, so a target picked again
            // starts a fresh 90 s count instead of a give-up at once.
            if (GetMSTimeDiffToNow(botAI->rpgInfo.stuckTs) < stuckTime + 2 * MINUTE * IN_MILLISECONDS)
                return true;
            LOG_DEBUG("playerbots.coa", "[New RPG] {} gives up a target it cannot reach while a player watches",
                      bot->GetName());
            botAI->rpgInfo.nearestMoveFarDis = FLT_MAX;
            botAI->rpgInfo.stuckTs = getMSTime();
            botAI->rpgInfo.stuckAttempts = 0;
            botAI->rpgInfo.ChangeToIdle();
            return false;
        }
        botAI->rpgInfo.stuckTs = getMSTime();
        botAI->rpgInfo.stuckAttempts = 0;
        AreaTableEntry const* entry = sAreaTableStore.LookupEntry(bot->GetZoneId());
        std::string zone_name = PlayerbotAI::GetLocalizedAreaName(entry);
        LOG_DEBUG(
            "playerbots",
            "[New RPG] Teleport {} from ({},{},{},{}) to ({},{},{},{}) as it stuck when moving far - Zone: {} ({})",
            bot->GetName(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetMapId(),
            dest.GetPositionX(), dest.GetPositionY(), dest.GetPositionZ(), dest.GetMapId(), bot->GetZoneId(),
            zone_name);
        bot->RemoveAurasWithInterruptFlags(AURA_INTERRUPT_FLAG_TELEPORTED | AURA_INTERRUPT_FLAG_CHANGE_MAP);
        return bot->TeleportTo(dest);
    }

    float dis = bot->GetExactDist(dest);
    if (dis < pathFinderDis)
    {
        return MoveTo(dest.GetMapId(), dest.GetPositionX(), dest.GetPositionY(), dest.GetPositionZ(), false, false,
                      false, true);
    }

    const uint32 typeOk = PATHFIND_NORMAL | PATHFIND_INCOMPLETE | PATHFIND_FARFROMPOLY;

    // Primary strategy: ask mmap for a route to the TRUE destination.
    // If mmap can reach it directly (PATHFIND_NORMAL) or partially
    // (PATHFIND_INCOMPLETE — destinations beyond the smooth-path cap
    // of ~296 yards, or where local geometry blocks the final step),
    // walk to the furthest reachable waypoint mmap computed. This
    // lets bots follow the real route around obstacles (mountains,
    // cave walls, cliffs) instead of trying to cut straight through.
    // The spline system walks the whole returned path smoothly, so
    // subsequent ticks early-out via IsWaitingForLastMove and no
    // further PathGenerator calls fire until the bot arrives.
    {
        PathGenerator path(bot);
        path.CalculatePath(dest.GetPositionX(), dest.GetPositionY(), dest.GetPositionZ());
        PathType type = path.GetPathType();
        bool canReach = !(type & (~typeOk));
        if (canReach)
        {
            G3D::Vector3 const& endPos = path.GetActualEndPosition();
            // Only commit if the mmap endpoint actually makes progress
            // toward the destination. For pathological INCOMPLETE
            // results (e.g. disconnected polys that still report
            // INCOMPLETE) the endpoint can land right under the bot;
            // fall through to cone sampling in that case.
            float endDistToDest = dest.GetExactDist(endPos.x, endPos.y, endPos.z);
            if (endDistToDest + 5.0f < disToDest)
            {
                return MoveTo(bot->GetMapId(), endPos.x, endPos.y, endPos.z, false, false, false, true);
            }
        }
    }

    // Fallback: mmap couldn't route to the destination. Sample the
    // forward cone for a reachable stepping stone so the bot keeps
    // moving and can try again from a new vantage point. Cap at 2
    // samples — we already spent one PathGenerator call above and at
    // 3000 bots every extra CalculatePath matters.
    float minDelta = M_PI;
    const float x = bot->GetPositionX();
    const float y = bot->GetPositionY();
    const float z = bot->GetPositionZ();
    const float baseAngle = bot->GetAngle(&dest);
    float rx, ry, rz;
    bool found = false;
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        float delta = (rand_norm() - 0.5f) * static_cast<float>(M_PI);  // ±π/2, forward cone
        float sampleDis = (0.5f + rand_norm() * 0.5f) * pathFinderDis;
        float angle = baseAngle + delta;
        float dx = x + cos(angle) * sampleDis;
        float dy = y + sin(angle) * sampleDis;
        float dz = z + 0.5f;
        PathGenerator path(bot);
        path.CalculatePath(dx, dy, dz);
        PathType type = path.GetPathType();
        bool canReach = !(type & (~typeOk));

        if (canReach && fabs(delta) <= minDelta)
        {
            found = true;
            G3D::Vector3 const& endPos = path.GetActualEndPosition();
            rx = endPos.x;
            ry = endPos.y;
            rz = endPos.z;
            minDelta = fabs(delta);
        }
    }
    if (found)
    {
        return MoveTo(bot->GetMapId(), rx, ry, rz, false, false, false, true);
    }
    return false;
}

namespace
{
// CoA 3.2.3: a player (a real session) shares the bot's group.
bool InGroupWithRealPlayer(Player* bot)
{
    if (Group* group = bot->GetGroup())
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->GetSource())
                if (member != bot && member->GetSession() && !member->GetSession()->IsBot())
                    return true;
    return false;
}
}  // namespace

bool NewRpgBaseAction::MoveWorldObjectTo(ObjectGuid guid, float distance)
{
    if (IsWaitingForLastMove(MovementPriority::MOVEMENT_NORMAL))
    {
        return false;
    }

    WorldObject* object = botAI->GetWorldObject(guid);
    if (!object)
        return false;
    float x = object->GetPositionX();
    float y = object->GetPositionY();
    float z = object->GetPositionZ();
    float mapId = object->GetMapId();
    float angle = 0.f;

    if (!object->ToUnit() || !object->ToUnit()->isMoving())
        angle = object->GetAngle(bot) + (M_PI * irand(-25, 25) / 100.0);  // Closest 45 degrees towards the target
    else
        angle = object->GetOrientation() +
                (M_PI * irand(-25, 25) / 100.0);  // 45 degrees infront of target (leading it's movement)

    float rnd = rand_norm();
    if (sPlayerbotAIConfig.standOffObjects)
    {
        // Stop at talking distance instead of anywhere up to it: 0 yards walked bots into the NPC.
        float const reach = bot->GetCombatReach() + (object->ToUnit() ? object->ToUnit()->GetCombatReach() : 0.0f);
        rnd = distance > 0.0f ? std::max(0.5f + 0.5f * rnd, std::min(1.0f, reach / distance)) : rnd;
    }
    float stop = distance * rnd;
    // CoA 3.2.3 (AiPlayerbot.CoaLive.NpcStopAside): by a still NPC or object, off its axis, not on its face
    // (CoaSafeMove::AsideOffset, AsideDistance), when that stop is on walkable ground (CoaSafeMove::AsideStopOk: the
    // server's floor, not in a booth, no avoided spot, a path to it, in the NPC's sight); else as before.
    // Never in a dungeon, a raid, a battleground or an arena, in a player's group nor in a fight: there nothing
    // changes from 3.2.2.
    if (sPlayerbotAIConfig.standOffObjects && CoaPathProbe::NpcStopAside() &&
        (!object->ToUnit() || !object->ToUnit()->isMoving()) && !bot->GetMap()->Instanceable() &&
        !bot->IsInCombat() && !botAI->HasGameClientMaster() && !InGroupWithRealPlayer(bot))
    {
        // A square of the city first: its slot, not the anchor NPC (as below).
        float qx = x, qy = y, qz = z;
        if (CoaCityLife::SquareSpot(botAI, guid, qx, qy, qz))
            return MoveTo(mapId, qx, qy, qz, false, false, false, true);
        Creature const* creature = object->ToCreature();
        float const facing = creature ? creature->GetHomePosition().GetOrientation() : object->GetOrientation();
        float const offset = CoaSafeMove::AsideOffset(bot->GetGUID().GetCounter());
        float const asideStop = CoaSafeMove::AsideDistance(object->ToUnit() ? object->ToUnit()->GetCombatReach() : 0.0f,
                                                           bot->GetObjectSize(), offset, distance);
        float ax = x + cos(facing + offset) * asideStop;
        float ay = y + sin(facing + offset) * asideStop;
        float az = z;
        if (CoaSafeMove::AsideStopOk(bot, object, ax, ay, az))
            return MoveTo(mapId, ax, ay, az, false, false, false, true);
    }
    x += cos(angle) * stop;
    y += sin(angle) * stop;
    if (!object->GetMap()->CheckCollisionAndGetValidCoords(object, object->GetPositionX(), object->GetPositionY(),
                                                           object->GetPositionZ(), x, y, z))
    {
        x = object->GetPositionX();
        y = object->GetPositionY();
        z = object->GetPositionZ();
    }
    // CoA (3.2.2): a square of the city: its slot, not the anchor NPC.
    if (CoaCityLife::SquareSpot(botAI, guid, x, y, z))
        return MoveTo(mapId, x, y, z, false, false, false, true);
    // CoA (3.2): in a capital, the city guard refuses a stop off the navmesh (a banker or an auctioneer behind its
    // counter) and the NPC was given up while the bot stood still: the walkable point nearest the NPC is taken.
    if (sRandomPlayerbotMgr.IsRandomBot(bot) && !botAI->HasGameClientMaster() && !bot->IsInCombat())
    {
        AreaTableEntry const* zone = sAreaTableStore.LookupEntry(bot->GetZoneId());
        // 3.2.2: no stop found, the raw point by the NPC is not taken when it lies in a booth (InNpcBooth).
        if (zone && (zone->flags & AREA_FLAG_CAPITAL) && !CoaSafeMove::StandByNpc(bot, object, x, y, z) &&
            CoaSafeMove::InNpcBooth(bot, x, y, z))
            return false;
    }
    return MoveTo(mapId, x, y, z, false, false, false, true);
}

bool NewRpgBaseAction::MoveRandomNear(float moveStep, MovementPriority priority, WorldObject*)
{
    if (IsWaitingForLastMove(priority))
        return false;

    Map* map = bot->GetMap();
    const float x = bot->GetPositionX();
    const float y = bot->GetPositionY();
    const float z = bot->GetPositionZ();
    AreaTableEntry const* zone = sAreaTableStore.LookupEntry(bot->GetZoneId());
    bool const inCapital = zone && (zone->flags & AREA_FLAG_CAPITAL);
    // A few fresh samples so a bad roll (water, blocked poly) does not freeze the bot.
    // Each one is a full path query; the caller retries next tick.
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        float distance = (0.4f + rand_norm() * 0.6f) * moveStep;
        float angle = (float)rand_norm() * 2 * static_cast<float>(M_PI);
        float dx = x + distance * cos(angle);
        float dy = y + distance * sin(angle);
        float dz = z;

        PathGenerator path(bot);
        path.CalculatePath(dx, dy, dz);
        PathType type = path.GetPathType();
        uint32 typeOk = PATHFIND_NORMAL | PATHFIND_INCOMPLETE | PATHFIND_FARFROMPOLY;
        bool canReach = !(type & (~typeOk));

        if (!canReach)
            continue;

        // CoA 3.2.2 (the user: a bot in the Stormwind inn's floor after a step aimed at 97.9, the server's floor at
        // 96.1): in a capital, the step's end where the navmesh's floor and the server's agree (CityFloorAgrees).
        if (inCapital)
        {
            G3D::Vector3 const& end = path.GetEndPosition();
            float const ground = map->GetHeight(bot->GetPhaseMask(), end.x, end.y, end.z + 0.5f);
            if (ground <= INVALID_HEIGHT || !CoaSafeMove::CityFloorAgrees(end.z, ground))
                continue;
        }

        if (!map->CanReachPositionAndGetValidCoords(bot, dx, dy, dz))
            continue;

        if (map->IsInWater(bot->GetPhaseMask(), dx, dy, dz, bot->GetCollisionHeight()))
            continue;

        // CoA 3.2.2 (Pilote, bench of 96b4114c: a bot behind Ironforge's bankers): in a capital, no random step ends
        // in a banker's or an auctioneer's booth.
        if (inCapital && CoaSafeMove::InNpcBooth(bot, dx, dy, dz))
            continue;
        // 3.2.2 (the user's eye): nor on a spot the players see otherwise (a pole, a planter, a platform).
        if (CoaSafeMove::Avoided(bot->GetMapId(), dx, dy, dz))
            continue;

        bool moved = MoveTo(bot->GetMapId(), dx, dy, dz, false, false, false, true, priority);
        if (moved)
            return true;
    }

    return false;
}

bool NewRpgBaseAction::ForceToWait(uint32 duration, MovementPriority priority)
{
    AI_VALUE(LastMovement&, "last movement")
        .Set(bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetOrientation(),
             duration, priority);
    return true;
}

/// @TODO: Fix redundant code
/// Quest related method refer to TalkToQuestGiverAction.h
bool NewRpgBaseAction::InteractWithNpcOrGameObjectForQuest(ObjectGuid guid)
{
    WorldObject* object = ObjectAccessor::GetWorldObject(*bot, guid);
    if (!object || !bot->CanInteractWithQuestGiver(object))
        return false;

    // Creature* creature = bot->GetNPCIfCanInteractWith(guid, UNIT_NPC_FLAG_NONE);
    // if (creature)
    // {
    //     WorldPacket packet(CMSG_GOSSIP_HELLO);
    //     packet << guid;
    //     bot->GetSession()->HandleGossipHelloOpcode(packet);
    // }

    if (!CoaQuestMenuFits(bot, guid))
        return true;
    bot->PrepareQuestMenu(guid);
    QuestMenu const& menu = bot->PlayerTalkClass->GetQuestMenu();
    if (menu.Empty())
        return true;

    for (uint8 idx = 0; idx < menu.GetMenuItemCount(); idx++)
    {
        QuestMenuItem const& item = menu.GetItem(idx);
        Quest const* quest = sObjectMgr->GetQuestTemplate(item.QuestId);
        if (!quest)
            continue;

        // Dropped by OrganizeQuestLog: taking it again at once made accept / drop loops (two quests taken
        // 2,000 times in 4 hours by one bot).
        if (botAI->lowPriorityQuest.find(item.QuestId) != botAI->lowPriorityQuest.end())
            continue;

        QuestStatus const& status = bot->GetQuestStatus(item.QuestId);
        if (status == QUEST_STATUS_NONE && bot->CanTakeQuest(quest, false) && bot->CanAddQuest(quest, false) &&
            IsQuestWorthDoing(quest) && IsQuestCapableDoing(quest))
        {
            AcceptQuest(quest, guid);
            if (botAI->GetMaster())
                botAI->TellMasterNoFacing(PlayerbotTextMgr::instance().GetBotTextOrDefault(
                    "new_rpg_quest_accepted",
                    "Quest accepted %quest",
                    {{"%quest", ChatHelper::FormatQuest(quest)}}));
            BroadcastHelper::BroadcastQuestAccepted(botAI, bot, quest);
            botAI->rpgStatistic.questAccepted++;
            LOG_DEBUG("playerbots", "[New RPG] {} accept quest {}", bot->GetName(), quest->GetQuestId());
        }
        if (status == QUEST_STATUS_COMPLETE && bot->CanRewardQuest(quest, 0, false))
        {
            TurnInQuest(quest, guid);
            if (botAI->GetMaster())
                botAI->TellMasterNoFacing(PlayerbotTextMgr::instance().GetBotTextOrDefault(
                    "new_rpg_quest_rewarded",
                    "Quest rewarded %quest",
                    {{"%quest", ChatHelper::FormatQuest(quest)}}));
            BroadcastHelper::BroadcastQuestTurnedIn(botAI, bot, quest);
            botAI->rpgStatistic.questRewarded++;
            LOG_DEBUG("playerbots", "[New RPG] {} turned in quest {}", bot->GetName(), quest->GetQuestId());
        }
    }
    return true;
}

bool NewRpgBaseAction::CanInteractWithQuestGiver(Object* questGiver)
{
    // This is a variant of Player::CanInteractWithQuestGiver
    // that removes the distance check and keeps all other checks
    switch (questGiver->GetTypeId())
    {
        case TYPEID_UNIT: // Player::GetNPCIfCanInteractWith
        {
            ObjectGuid guid = questGiver->GetGUID();

            // unit checks
            if (!guid)
                return false;

            if (!bot->IsInWorld() || bot->IsDuringRemoveFromWorld())
                return false;

            if (bot->IsInFlight())
                return false;

            // exist (we need look pets also for some interaction (quest/etc)
            Creature* creature = ObjectAccessor::GetCreatureOrPetOrVehicle(*bot, guid);
            if (!creature)
                return false;

            // Deathstate checks
            if (!bot->IsAlive() &&
                !(creature->GetCreatureTemplate()->type_flags & CREATURE_TYPE_FLAG_VISIBLE_TO_GHOSTS))
                return false;

            // alive or spirit healer
            if (!creature->IsAlive() &&
                !(creature->GetCreatureTemplate()->type_flags & CREATURE_TYPE_FLAG_INTERACT_WHILE_DEAD))
                return false;

            // appropriate npc type
            if (!creature->HasNpcFlag(UNIT_NPC_FLAG_QUESTGIVER))
                return false;

            // not allow interaction under control, but allow with own pets
            if (creature->GetCharmerGUID())
                return false;

            // xinef: perform better check
            if (creature->GetReactionTo(bot) <= REP_UNFRIENDLY)
                return false;

            return true;
        }
        case TYPEID_GAMEOBJECT: // Player::GetGameObjectIfCanInteractWith
        {
            ObjectGuid guid = questGiver->GetGUID();

            if (GameObject* go = bot->GetMap()->GetGameObject(guid))
            {
                if (go->GetGoType() == GAMEOBJECT_TYPE_QUESTGIVER)
                {
                    // Players cannot interact with gameobjects that use the "Point" icon
                    if (go->GetGOInfo()->IconName == "Point")
                        return false;

                    return true;
                }
            }

            return false;
        }
        // unused for now
        // case TYPEID_PLAYER:
        //     return bot->IsAlive() && questGiver->ToPlayer()->IsAlive();
        // case TYPEID_ITEM:
        //     return bot->IsAlive();
        default:
            break;
    }
    return false;
}

bool NewRpgBaseAction::IsWithinInteractionDist(Object* questGiver)
{
    // This is a variant of Player::CanInteractWithQuestGiver
    // that only keep the distance check
    switch (questGiver->GetTypeId())
    {
        case TYPEID_UNIT:
        {
            ObjectGuid guid = questGiver->GetGUID();
            // unit checks
            if (!guid)
                return false;

            // exist (we need look pets also for some interaction (quest/etc)
            Creature* creature = ObjectAccessor::GetCreatureOrPetOrVehicle(*bot, guid);
            if (!creature)
                return false;

            if (!creature->IsWithinDistInMap(bot, INTERACTION_DISTANCE))
                return false;

            return true;
        }
        case TYPEID_GAMEOBJECT:
        {
            ObjectGuid guid = questGiver->GetGUID();
            if (GameObject* go = bot->GetMap()->GetGameObject(guid))
            {
                if (go->IsWithinDistInMap(bot))
                {
                    return true;
                }
            }
            return false;
        }
        // case TYPEID_PLAYER:
        //     return bot->IsAlive() && questGiver->ToPlayer()->IsAlive();
        // case TYPEID_ITEM:
        //     return bot->IsAlive();
        default:
            break;
    }
    return false;
}

bool NewRpgBaseAction::AcceptQuest(Quest const* quest, ObjectGuid guid)
{
    WorldPacket p(CMSG_QUESTGIVER_ACCEPT_QUEST);
    uint32 unk1 = 0;
    p << guid << quest->GetQuestId() << unk1;
    p.rpos(0);
    bot->GetSession()->HandleQuestgiverAcceptQuestOpcode(p);

    return true;
}

bool NewRpgBaseAction::TurnInQuest(Quest const* quest, ObjectGuid guid)
{
    uint32 questID = quest->GetQuestId();

    if (bot->GetQuestRewardStatus(questID))
    {
        return false;
    }

    if (!bot->CanRewardQuest(quest, false))
    {
        return false;
    }

    bot->PlayDistanceSound(621);

    WorldPacket p(CMSG_QUESTGIVER_CHOOSE_REWARD);
    p << guid << quest->GetQuestId();
    if (quest->GetRewChoiceItemsCount() <= 1)
    {
        p << 0;
        bot->GetSession()->HandleQuestgiverChooseRewardOpcode(p);
    }
    else
    {
        uint32 bestId = BestRewardIndex(quest);
        p << bestId;
        bot->GetSession()->HandleQuestgiverChooseRewardOpcode(p);
    }

    return true;
}

uint32 NewRpgBaseAction::BestRewardIndex(Quest const* quest)
{
    ItemIds returnIds;
    ItemUsage bestUsage = ITEM_USAGE_NONE;
    if (quest->GetRewChoiceItemsCount() <= 1)
        return 0;
    else
    {
        for (uint8 i = 0; i < quest->GetRewChoiceItemsCount(); ++i)
        {
            ItemUsage usage = AI_VALUE2(ItemUsage, "item usage", quest->RewardChoiceItemId[i]);
            if (usage == ITEM_USAGE_EQUIP || usage == ITEM_USAGE_REPLACE)
                bestUsage = ITEM_USAGE_EQUIP;
            else if (usage == ITEM_USAGE_BAD_EQUIP && bestUsage != ITEM_USAGE_EQUIP)
                bestUsage = usage;
            else if (usage != ITEM_USAGE_NONE && bestUsage == ITEM_USAGE_NONE)
                bestUsage = usage;
        }
        StatsWeightCalculator calc(bot);
        uint32 best = 0;
        float bestScore = 0;
        for (uint8 i = 0; i < quest->GetRewChoiceItemsCount(); ++i)
        {
            ItemUsage usage = AI_VALUE2(ItemUsage, "item usage", quest->RewardChoiceItemId[i]);
            if (usage == bestUsage || usage == ITEM_USAGE_REPLACE)
            {
                float score = calc.CalculateItem(quest->RewardChoiceItemId[i]);
                if (score > bestScore)
                {
                    bestScore = score;
                    best = i;
                }
            }
        }
        return best;
    }
}

bool NewRpgBaseAction::IsQuestWorthDoing(Quest const* quest)
{
    bool isLowLevelQuest =
        bot->GetLevel() > (bot->GetQuestLevel(quest) + sWorld->getIntConfig(CONFIG_QUEST_LOW_LEVEL_HIDE_DIFF));

    if (isLowLevelQuest)
        return false;

    if (quest->IsRepeatable())
        return false;

    if (quest->IsSeasonal())
        return false;

    return true;
}

bool NewRpgBaseAction::IsQuestCapableDoing(Quest const* quest)
{
    bool highLevelQuest = bot->GetLevel() + 3 < bot->GetQuestLevel(quest);
    if (highLevelQuest)
        return false;

    // Elite quest and dungeon quest etc
    if (quest->GetType() != 0)
        return false;

    // now we only capable of doing solo quests
    if (quest->GetSuggestedPlayers() >= 2)
        return false;

    return true;
}

bool NewRpgBaseAction::OrganizeQuestLog()
{
    // Grouped with a real player, the log follows that player: the quests they share, grey or elite dungeon
    // quests included, are theirs to drop (jealous-sound/azerothcore-wotlk-coa#5776).
    if (Group* group = bot->GetGroup())
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->GetSource())
                if (member != bot && !GET_PLAYERBOT_AI(member))
                    return false;
    // An altbot's log is its player's too, grouped or not.
    if (Player* master = botAI->GetMaster(); master && !GET_PLAYERBOT_AI(master))
        return false;

    uint32 freeSlotNum = 0;
    for (uint16 i = 0; i < MAX_QUEST_LOG_SIZE; ++i)
        if (!bot->GetQuestSlotQuestId(i))
            freeSlotNum++;

    // it's ok if we have two more free slots
    if (freeSlotNum >= 2)
        return false;

    // Score every logged quest and drop only the worst few (no zone pass, no wipe of the whole log).
    std::vector<CoaQuestLogEntry> entries;
    entries.reserve(MAX_QUEST_LOG_SIZE);
    for (uint16 i = 0; i < MAX_QUEST_LOG_SIZE; ++i)
    {
        uint32 questId = bot->GetQuestSlotQuestId(i);
        if (!questId)
            continue;

        Quest const* quest = sObjectMgr->GetQuestTemplate(questId);
        QuestStatus const status = bot->GetQuestStatus(questId);
        CoaQuestKeepInfo info;
        info.templateMissing = !quest;
        info.failed = status == QUEST_STATUS_FAILED;
        info.complete = status == QUEST_STATUS_COMPLETE;
        if (quest)
        {
            info.worthDoing = IsQuestWorthDoing(quest);
            info.capableDoing = IsQuestCapableDoing(quest);
            if (QuestStatusData const* statusData = GetQuestStatusData(questId))
            {
                uint32 required = 0;
                uint32 done = 0;
                for (uint8 j = 0; j < QUEST_OBJECTIVES_COUNT; ++j)
                    if (uint32 const need = quest->RequiredNpcOrGoCount[j])
                    {
                        required += need;
                        done += std::min<uint32>(statusData->CreatureOrGOCount[j], need);
                    }
                for (uint8 j = 0; j < QUEST_ITEM_OBJECTIVES_COUNT; ++j)
                    if (uint32 const need = quest->RequiredItemCount[j])
                    {
                        required += need;
                        done += std::min<uint32>(statusData->ItemCount[j], need);
                    }
                if (required)
                    info.progress = static_cast<float>(done) / static_cast<float>(required);
            }
            int32 const zoneOrSort = quest->GetZoneOrSort();
            info.inBotZone = zoneOrSort > 0 && static_cast<uint32>(zoneOrSort) == bot->GetZoneId();
            info.sortBucket = zoneOrSort < 0;
            info.hasPoi = sObjectMgr->GetQuestPOIVector(questId) != nullptr;
            info.levelGap = static_cast<int32>(bot->GetLevel()) - static_cast<int32>(bot->GetQuestLevel(quest));
        }
        info.lowPriority = botAI->lowPriorityQuest.find(questId) != botAI->lowPriorityQuest.end();
        entries.push_back({i, CoaQuestKeepScore(info), info.complete});
    }

    bool dropped = false;
    // Clearing a slot does not compact the log, so the slots stay valid while dropping.
    for (uint16 const slot : CoaQuestSlotsToDrop(entries, sPlayerbotAIConfig.questMaxDropsPerPass))
    {
        uint32 const questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
            continue;

        Quest const* quest = sObjectMgr->GetQuestTemplate(questId);
        LOG_DEBUG("playerbots", "[New RPG] {} drop quest {}", bot->GetName(), questId);
        WorldPacket packet(CMSG_QUESTLOG_REMOVE_QUEST);
        packet << (uint8)slot;
        WorldPackets::Quest::QuestLogRemoveQuest removeQuest(std::move(packet));
        removeQuest.Read();
        bot->GetSession()->HandleQuestLogRemoveQuest(removeQuest);
        if (quest && botAI->GetMaster())
            botAI->TellMasterNoFacing(PlayerbotTextMgr::instance().GetBotTextOrDefault(
                "new_rpg_quest_dropped",
                "Quest dropped %quest",
                {{"%quest", ChatHelper::FormatQuest(quest)}}));
        botAI->rpgStatistic.questDropped++;
        botAI->lowPriorityQuest.insert(questId);
        dropped = true;
    }

    return dropped;
}

bool NewRpgBaseAction::SearchQuestGiverAndAcceptOrReward()
{
    OrganizeQuestLog();
    if (ObjectGuid npcOrGo = ChooseNpcOrGameObjectToInteract(true, 80.0f))
    {
        WorldObject* object = ObjectAccessor::GetWorldObject(*bot, npcOrGo);
        if (!object)
            return false;

        if (bot->CanInteractWithQuestGiver(object))
        {
            InteractWithNpcOrGameObjectForQuest(npcOrGo);
            ForceToWait(5000);
            return true;
        }
        return MoveWorldObjectTo(npcOrGo);
    }
    return false;
}

ObjectGuid NewRpgBaseAction::ChooseNpcOrGameObjectToInteract(bool questgiverOnly, float distanceLimit)
{
    GuidVector possibleTargets = AI_VALUE(GuidVector, "possible new rpg targets");
    GuidVector possibleGameObjects = AI_VALUE(GuidVector, "possible new rpg game objects");

    if (possibleTargets.empty() && possibleGameObjects.empty())
        return ObjectGuid();

    WorldObject* nearestObject = nullptr;
    for (ObjectGuid& guid : possibleTargets)
    {
        WorldObject* object = ObjectAccessor::GetWorldObject(*bot, guid);

        if (!object || !object->IsInWorld())
            continue;

        if (distanceLimit && bot->GetDistance(object) > distanceLimit)
            continue;

        if (CanInteractWithQuestGiver(object) && HasQuestToAcceptOrReward(object))
        {
            if (!nearestObject || bot->GetExactDist(nearestObject) > bot->GetExactDist(object))
                nearestObject = object;
            break;
        }
    }

    for (ObjectGuid& guid : possibleGameObjects)
    {
        WorldObject* object = ObjectAccessor::GetWorldObject(*bot, guid);

        if (!object || !object->IsInWorld())
            continue;

        if (distanceLimit && bot->GetDistance(object) > distanceLimit)
            continue;

        if (CanInteractWithQuestGiver(object) && HasQuestToAcceptOrReward(object))
        {
            if (!nearestObject || bot->GetExactDist(nearestObject) > bot->GetExactDist(object))
                nearestObject = object;
            break;
        }
    }

    if (nearestObject)
        return nearestObject->GetGUID();

    // No questgiver to accept or reward
    if (questgiverOnly)
        return ObjectGuid();

    // CoA Economy: a vendor or an auctioneer the bot has business with, before a random NPC
    if (CoaEconomy::RpgTrade::WantsTrade(botAI))
    {
        ObjectGuid const tradeNpc = CoaEconomy::RpgTrade::ChooseTradeNpc(botAI, possibleTargets, distanceLimit);
        if (!tradeNpc.IsEmpty())
        {
            // 3.2 (BuyLog): an auctioneer its business picked.
            if (Creature* npc = ObjectAccessor::GetCreature(*bot, tradeNpc))
                if (npc->HasNpcFlag(UNIT_NPC_FLAG_AUCTIONEER))
                    CoaEconomy::BotAuctions::NoteWay(CoaEconomy::BotAuctions::Way::Sought);
            return tradeNpc;
        }
    }

    if (possibleTargets.empty())
        return ObjectGuid();

    int idx = urand(0, possibleTargets.size() - 1);
    ObjectGuid guid = possibleTargets[idx];
    WorldObject* object = ObjectAccessor::GetCreatureOrPetOrVehicle(*bot, guid);
    if (!object)
        object = ObjectAccessor::GetGameObject(*bot, guid);

    if (object && object->IsInWorld())
    {
        return object->GetGUID();
    }
    return ObjectGuid();
}

bool NewRpgBaseAction::HasQuestToAcceptOrReward(WorldObject* object)
{
    ObjectGuid guid = object->GetGUID();
    if (!CoaQuestMenuFits(bot, guid))
        return false;
    bot->PrepareQuestMenu(guid);
    QuestMenu const& menu = bot->PlayerTalkClass->GetQuestMenu();
    if (menu.Empty())
        return false;

    for (uint8 idx = 0; idx < menu.GetMenuItemCount(); idx++)
    {
        QuestMenuItem const& item = menu.GetItem(idx);
        Quest const* quest = sObjectMgr->GetQuestTemplate(item.QuestId);
        if (!quest)
            continue;
        QuestStatus const& status = bot->GetQuestStatus(item.QuestId);
        if (status == QUEST_STATUS_COMPLETE && bot->CanRewardQuest(quest, 0, false))
        {
            return true;
        }
    }
    for (uint8 idx = 0; idx < menu.GetMenuItemCount(); idx++)
    {
        QuestMenuItem const& item = menu.GetItem(idx);
        Quest const* quest = sObjectMgr->GetQuestTemplate(item.QuestId);
        if (!quest)
            continue;

        if (botAI->lowPriorityQuest.find(item.QuestId) != botAI->lowPriorityQuest.end())
            continue;

        QuestStatus const& status = bot->GetQuestStatus(item.QuestId);
        if (status == QUEST_STATUS_NONE && bot->CanTakeQuest(quest, false) && bot->CanAddQuest(quest, false) &&
            IsQuestWorthDoing(quest) && IsQuestCapableDoing(quest))
        {
            return true;
        }
    }
    return false;
}

static std::vector<float> GenerateRandomWeights(int n)
{
    std::vector<float> weights(n);
    float sum = 0.0;

    for (int i = 0; i < n; ++i)
    {
        weights[i] = rand_norm();
        sum += weights[i];
    }
    for (int i = 0; i < n; ++i)
    {
        weights[i] /= sum;
    }
    return weights;
}

bool NewRpgBaseAction::GetQuestPOIPosAndObjectiveIdx(uint32 questId, std::vector<POIInfo>& poiInfo, bool toComplete)
{
    Quest const* quest = sObjectMgr->GetQuestTemplate(questId);
    if (!quest)
        return false;

    QuestPOIVector const* poiVector = sObjectMgr->GetQuestPOIVector(questId);
    // --- CoA World (CoA Monde session) ---
    // A quest with no POI may still have its area triggers' places (QuestTriggers, below).
    static QuestPOIVector const noPoi;
    if (!poiVector)
        poiVector = &noPoi;
    // --- end CoA World ---

    QuestStatusData const* statusData = GetQuestStatusData(questId);
    if (!statusData)
        return false;
    QuestStatusData const& q_status = *statusData;

    if (toComplete && q_status.Status == QUEST_STATUS_COMPLETE)
    {
        for (QuestPOI const& qPoi : *poiVector)
        {
            if (qPoi.MapId != bot->GetMapId())
                continue;

            // not the poi pos to reward quest
            if (qPoi.ObjectiveIndex != -1)
                continue;

            if (qPoi.points.size() == 0)
                continue;

            float dx = 0, dy = 0;
            std::vector<float> weights = GenerateRandomWeights(qPoi.points.size());
            for (size_t i = 0; i < qPoi.points.size(); i++)
            {
                QuestPOIPoint const& point = qPoi.points[i];
                dx += point.x * weights[i];
                dy += point.y * weights[i];
            }

            if (bot->GetDistance2d(dx, dy) >= 1500.0f)
                continue;

            float dz = std::max(bot->GetMap()->GetHeight(dx, dy, MAX_HEIGHT), bot->GetMap()->GetWaterLevel(dx, dy));

            if (dz == INVALID_HEIGHT || dz == VMAP_INVALID_HEIGHT_VALUE)
                continue;

            if (bot->GetZoneId() != bot->GetMap()->GetZoneId(bot->GetPhaseMask(), dx, dy, dz))
                continue;

            poiInfo.push_back({{dx, dy}, qPoi.ObjectiveIndex});
        }

        if (poiInfo.empty())
            return false;

        return true;
    }

    if (q_status.Status != QUEST_STATUS_INCOMPLETE)
        return false;

    // Get incomplete quest objective index
    std::vector<int32> incompleteObjectiveIdx;
    for (int i = 0; i < QUEST_OBJECTIVES_COUNT; i++)
    {
        int32 npcOrGo = quest->RequiredNpcOrGo[i];
        if (!npcOrGo)
            continue;

        if (q_status.CreatureOrGOCount[i] < quest->RequiredNpcOrGoCount[i])
            incompleteObjectiveIdx.push_back(i);
    }
    for (int i = 0; i < QUEST_ITEM_OBJECTIVES_COUNT; i++)
    {
        uint32 itemId = quest->RequiredItemId[i];
        if (!itemId)
            continue;

        if (q_status.ItemCount[i] < quest->RequiredItemCount[i])
            incompleteObjectiveIdx.push_back(QUEST_OBJECTIVES_COUNT + i);
    }

    // --- CoA World (CoA Monde session) ---
    // An objective given by an area trigger goes to the trigger's own place, not to its POI (QuestTriggers).
    {
        std::vector<CoaWorldTriggerPoi> triggers;
        CoaWorldQuestTriggerPois(bot, quest, q_status, triggers);
        for (CoaWorldTriggerPoi const& t : triggers)
        {
            poiInfo.push_back({ { t.x, t.y }, t.objectiveIdx, t.z, t.within });
            incompleteObjectiveIdx.erase(
                std::remove(incompleteObjectiveIdx.begin(), incompleteObjectiveIdx.end(), t.objectiveIdx),
                incompleteObjectiveIdx.end());
        }
    }
    // --- end CoA World ---

    // Get POIs to go
    for (QuestPOI const& qPoi : *poiVector)
    {
        if (qPoi.MapId != bot->GetMapId())
            continue;

        bool inComplete = false;
        for (uint32 objective : incompleteObjectiveIdx)
        {
            if (qPoi.ObjectiveIndex == static_cast<int32>(objective))
            {
                inComplete = true;
                break;
            }
        }
        if (!inComplete)
            continue;
        if (qPoi.points.size() == 0)
            continue;
        float dx = 0, dy = 0;
        std::vector<float> weights = GenerateRandomWeights(qPoi.points.size());
        for (size_t i = 0; i < qPoi.points.size(); i++)
        {
            QuestPOIPoint const& point = qPoi.points[i];
            dx += point.x * weights[i];
            dy += point.y * weights[i];
        }

        if (bot->GetDistance2d(dx, dy) >= 1500.0f)
            continue;

        float dz = std::max(bot->GetMap()->GetHeight(dx, dy, MAX_HEIGHT), bot->GetMap()->GetWaterLevel(dx, dy));

        if (dz == INVALID_HEIGHT || dz == VMAP_INVALID_HEIGHT_VALUE)
            continue;

        if (bot->GetZoneId() != bot->GetMap()->GetZoneId(bot->GetPhaseMask(), dx, dy, dz))
            continue;

        poiInfo.push_back({{dx, dy}, qPoi.ObjectiveIndex});
    }

    if (poiInfo.size() == 0)
    {
        // LOG_DEBUG("playerbots", "[New rpg] {}: No available poi can be found for quest {}", bot->GetName(), questId);
        return false;
    }

    return true;
}

WorldPosition NewRpgBaseAction::SelectRandomGrindPos(Player* bot)
{
    std::vector<WorldLocation> const& locs = sTravelMgr.GetLocsPerLevelCache(bot->GetLevel());
    float hiRange = 500.0f;
    float loRange = 2500.0f;
    if (bot->GetLevel() < 5)
    {
        hiRange /= 3;
        loRange /= 3;
    }
    std::vector<WorldLocation> lo_prepared_locs, hi_prepared_locs;

    bool inCity = false;
    if (AreaTableEntry const* zone = sAreaTableStore.LookupEntry(bot->GetZoneId()))
    {
        if (zone->flags & AREA_FLAG_CAPITAL)
            inCity = true;
    }

    for (auto& loc : locs)
    {
        if (bot->GetMapId() != loc.GetMapId())
            continue;

        if (bot->GetExactDist(loc) > 2500.0f)
            continue;

        if (!inCity && bot->GetMap()->GetZoneId(bot->GetPhaseMask(), loc.GetPositionX(), loc.GetPositionY(),
                                                loc.GetPositionZ()) != bot->GetZoneId())
            continue;

        // --- CoA World (CoA Monde session) ---
        // Not a subzone for levels well above the bot's (CoaWorldLeveling's AreaGuard).
        if (CoaWorldAreaTooHigh(bot, loc.GetMapId(), loc.GetPositionX(), loc.GetPositionY(), loc.GetPositionZ()))
            continue;
        // --- end CoA World ---

        if (bot->GetExactDist(loc) < hiRange)
        {
            hi_prepared_locs.push_back(loc);
        }

        if (bot->GetExactDist(loc) < loRange)
        {
            lo_prepared_locs.push_back(loc);
        }
    }
    WorldPosition dest{};
    if (urand(1, 100) <= 50 && !hi_prepared_locs.empty())
    {
        uint32 idx = urand(0, hi_prepared_locs.size() - 1);
        dest = hi_prepared_locs[idx];
    }
    else if (!lo_prepared_locs.empty())
    {
        uint32 idx = urand(0, lo_prepared_locs.size() - 1);
        dest = lo_prepared_locs[idx];
    }
    LOG_DEBUG("playerbots", "[New RPG] Bot {} select random grind pos Map:{} X:{} Y:{} Z:{} ({}+{} available in {})",
              bot->GetName(), dest.GetMapId(), dest.GetPositionX(), dest.GetPositionY(), dest.GetPositionZ(),
              hi_prepared_locs.size(), lo_prepared_locs.size() - hi_prepared_locs.size(), locs.size());
    return dest;
}

namespace
{
struct CityPoint
{
    TeamId team;
    char const* city;
    uint32 mapId;
    float x, y, z;
};

// Banks, auction houses and inns of the eight capitals (averaged from the NPC spawns).
CityPoint const CityPoints[] =
{
    {TEAM_ALLIANCE, "Stormwind", 0, -8935.3f, 613.2f, 99.6f},
    {TEAM_ALLIANCE, "Stormwind", 0, -8820.1f, 662.0f, 97.2f},
    {TEAM_ALLIANCE, "Stormwind", 0, -8867.8f, 673.7f, 98.0f},
    {TEAM_ALLIANCE, "Ironforge", 0, -4886.5f, -997.4f, 504.0f},
    {TEAM_ALLIANCE, "Ironforge", 0, -4959.7f, -907.9f, 505.2f},
    {TEAM_ALLIANCE, "Ironforge", 0, -4840.7f, -857.1f, 502.0f},
    {TEAM_ALLIANCE, "Darnassus", 1, 9942.0f, 2519.7f, 1317.7f},
    {TEAM_ALLIANCE, "Darnassus", 1, 9864.5f, 2341.7f, 1326.8f},
    {TEAM_ALLIANCE, "Darnassus", 1, 10127.9f, 2224.8f, 1328.8f},
    {TEAM_ALLIANCE, "Exodar", 530, -3919.0f, -11544.7f, -150.1f},
    {TEAM_ALLIANCE, "Exodar", 530, -4025.5f, -11736.0f, -151.8f},
    {TEAM_ALLIANCE, "Exodar", 530, -3746.4f, -11696.1f, -105.8f},
    {TEAM_HORDE, "Orgrimmar", 1, 1627.5f, -4375.7f, 12.1f},
    {TEAM_HORDE, "Orgrimmar", 1, 1683.6f, -4461.3f, 20.4f},
    {TEAM_HORDE, "Orgrimmar", 1, 1634.0f, -4439.4f, 15.8f},
    {TEAM_HORDE, "Thunder Bluff", 1, -1257.7f, 22.8f, 128.3f},
    {TEAM_HORDE, "Thunder Bluff", 1, -1204.7f, 102.8f, 134.7f},
    {TEAM_HORDE, "Thunder Bluff", 1, -1300.3f, 38.5f, 129.3f},
    {TEAM_HORDE, "Undercity", 0, 1595.8f, 240.3f, -52.1f},
    {TEAM_HORDE, "Undercity", 0, 1595.2f, 240.1f, -56.8f},
    {TEAM_HORDE, "Undercity", 0, 1635.4f, 223.3f, -43.0f},
    {TEAM_HORDE, "Silvermoon", 530, 9666.8f, -7354.9f, 14.9f},
    {TEAM_HORDE, "Silvermoon", 530, 9663.3f, -7303.7f, 17.5f},
    {TEAM_HORDE, "Silvermoon", 530, 9624.9f, -7293.2f, 14.2f},
};

constexpr float CityWalkDistance = 1500.0f;
// A bot this close to a city point is still in town when its visit ends.
constexpr float CityLeaveDistance = 500.0f;
// Below this level a bot only walks to a capital near it: a level 5 bot hearthing across the world looks wrong.
constexpr uint8 CityTeleportMinLevel = 10;
// CoA starts Blood Elves and Draenei on Kalimdor and the Eastern Kingdoms (jealous-sound/azerothcore-wotlk-coa#6397)
// and leaves Outland's map out of the game: Exodar and Silvermoon are not visited.
constexpr uint32 CityMapOutland = 530;
// High Risk ruleset aura (CoaApplyRuleset): such a bot belongs out in the world where players hunt it.
constexpr uint32 CoaHighRiskAura = 1004019;

// Thousands of bots come and go: one line a minute shows the trend without flooding the log.
void LogCityVisit(Player* bot, bool start, char const* city)
{
    static std::atomic<uint32> started{0};
    static std::atomic<uint32> ended{0};
    static std::atomic<uint32> nextLog{0};
    ++(start ? started : ended);
    uint32 const now = uint32(std::time(nullptr));
    uint32 next = nextLog.load(std::memory_order_relaxed);
    if (now < next || !nextLog.compare_exchange_strong(next, now + 60))
        return;
    LOG_INFO("playerbots", "coa city: {} (level {}) {} {} (last minute: {} visits started, {} ended)", bot->GetName(),
             uint32(bot->GetLevel()), start ? "goes to" : "leaves", city, started.exchange(0), ended.exchange(0));
}
}

WorldPosition NewRpgBaseAction::SelectRandomCityPos(Player* bot, char const** city)
{
    std::vector<CityPoint const*> nearby, all;
    for (CityPoint const& point : CityPoints)
    {
        if (point.team != bot->GetTeamId() || point.mapId == CityMapOutland)
            continue;
        all.push_back(&point);
        if (point.mapId == bot->GetMapId() && bot->GetExactDist2d(point.x, point.y) < CityWalkDistance)
            nearby.push_back(&point);
    }

    // Mostly the capital the bot can walk to, sometimes a trip to another one.
    bool const walkOnly = bot->GetLevel() < CityTeleportMinLevel;
    std::vector<CityPoint const*> const& pool = walkOnly || (!nearby.empty() && urand(0, 99) < 70) ? nearby : all;
    if (pool.empty())
        return WorldPosition();

    CityPoint const* point = pool[urand(0, pool.size() - 1)];
    if (city)
        *city = point->city;
    // Spread the bots around the building instead of stacking them on one spot.
    float const angle = frand(0.0f, 2 * float(M_PI));
    float const radius = frand(2.0f, 8.0f);
    return WorldPosition(point->mapId, point->x + radius * std::cos(angle), point->y + radius * std::sin(angle),
                         point->z);
}

void NewRpgBaseAction::LeaveCity()
{
    NewRpgInfo& info = botAI->rpgInfo;
    info.cityStayMs = 0;
    WorldPosition const back = info.cityReturnPos;
    info.cityReturnPos = WorldPosition();
    LogCityVisit(bot, false, "town");
    if (back == WorldPosition() || bot->IsInCombat() || !bot->IsAlive() || bot->GetGroup())
        return;

    // Only from the city: a bot moved meanwhile (battleground, random teleport) stays where it now is.
    bool inCity = false;
    for (CityPoint const& point : CityPoints)
        if (point.mapId == bot->GetMapId() && bot->GetExactDist2d(point.x, point.y) < CityLeaveDistance)
            inCity = true;
    if (!inCity)
        return;

    bot->TeleportTo(back.GetMapId(), back.GetPositionX(), back.GetPositionY(), back.GetPositionZ(),
                    bot->GetOrientation());
}

WorldPosition NewRpgBaseAction::SelectRandomCampPos(Player* bot)
{
    const std::vector<WorldLocation> locs = sTravelMgr.GetTravelHubs(bot);

    bool inCity = false;

    if (AreaTableEntry const* zone = sAreaTableStore.LookupEntry(bot->GetZoneId()))
    {
        if (zone->flags & AREA_FLAG_CAPITAL)
            inCity = true;
    }

    std::vector<WorldLocation> prepared_locs;
    for (auto& loc : locs)
    {
        if (bot->GetMapId() != loc.GetMapId())
            continue;

        float range = bot->GetLevel() <= 5 ? 500.0f : 2500.0f;
        if (bot->GetExactDist(loc) > range)
            continue;

        if (bot->GetExactDist(loc) < 50.0f)
            continue;

        if (!inCity && bot->GetMap()->GetZoneId(bot->GetPhaseMask(), loc.GetPositionX(), loc.GetPositionY(),
                                                loc.GetPositionZ()) != bot->GetZoneId())
            continue;

        // --- CoA World (CoA Monde session) ---
        // Not a subzone for levels well above the bot's (CoaWorldLeveling's AreaGuard).
        if (CoaWorldAreaTooHigh(bot, loc.GetMapId(), loc.GetPositionX(), loc.GetPositionY(), loc.GetPositionZ()))
            continue;
        // --- end CoA World ---

        prepared_locs.push_back(loc);
    }
    WorldPosition dest{};
    if (!prepared_locs.empty())
    {
        uint32 idx = urand(0, prepared_locs.size() - 1);
        dest = prepared_locs[idx];
    }
    LOG_DEBUG("playerbots", "[New RPG] Bot {} select random inn keeper pos Map:{} X:{} Y:{} Z:{} ({} available in {})",
              bot->GetName(), dest.GetMapId(), dest.GetPositionX(), dest.GetPositionY(), dest.GetPositionZ(),
              prepared_locs.size(), locs.size());
    return dest;
}

bool NewRpgBaseAction::SelectRandomFlightTaxiNode(uint32& flightMasterEntry, WorldPosition& flightMasterPos, std::vector<uint32>& path)
{
    TravelMgr::FlightMasterInfo const* info = sTravelMgr.GetNearestFlightMasterInfo(bot);
    if (!info)
        return false;

    std::vector<std::vector<uint32>> availablePaths = sTravelMgr.GetOptimalFlightDestinations(bot);
    if (availablePaths.empty())
        return false;

    flightMasterEntry = info->templateEntry;
    flightMasterPos = info->pos;
    path = availablePaths[urand(0, availablePaths.size() - 1)];
    LOG_DEBUG("playerbots", "[New RPG] Bot {} select random flight taxi node from:{} (node {}) to:{} ({} available)",
              bot->GetName(), flightMasterEntry, path[0], path[path.size() - 1], availablePaths.size());
    return true;
}

bool NewRpgBaseAction::RandomChangeStatus(std::vector<NewRpgStatus> candidateStatus)
{
    std::vector<NewRpgStatus> availableStatus;
    uint32 probSum = 0;
    // CoA souls: the configured weight tilted by the bot's soul (the configured one when off).
    auto weight = [this](NewRpgStatus status)
    { return CoaSoul::RpgWeight(bot, status, sPlayerbotAIConfig.RpgStatusProbWeight[status]); };
    for (NewRpgStatus status : candidateStatus)
    {
        if (weight(status) == 0)
            continue;

        if (CheckRpgStatusAvailable(status))
        {
            availableStatus.push_back(status);
            probSum += weight(status);
        }
    }
    // Safety check. Default to "rest" if all RPG weights = 0
    if (availableStatus.empty() || probSum == 0)
    {
        botAI->rpgInfo.ChangeToRest();
        bot->SetStandState(UNIT_STAND_STATE_SIT);
        return true;
    }
    uint32 rand = urand(1, probSum);
    uint32 accumulate = 0;
    NewRpgStatus chosenStatus = RPG_STATUS_END;
    for (NewRpgStatus status : availableStatus)
    {
        accumulate += weight(status);
        if (accumulate >= rand)
        {
            chosenStatus = status;
            break;
        }
    }

    switch (chosenStatus)
    {
        case RPG_WANDER_RANDOM:
        {
            botAI->rpgInfo.ChangeToWanderRandom();
            return true;
        }
        case RPG_WANDER_NPC:
        {
            botAI->rpgInfo.ChangeToWanderNpc();
            return true;
        }
        case RPG_GO_GRIND:
        {
            WorldPosition pos = SelectRandomGrindPos(bot);
            if (pos != WorldPosition())
            {
                botAI->rpgInfo.ChangeToGoGrind(pos);
                return true;
            }
            return false;
        }
        case RPG_GO_CAMP:
        {
            WorldPosition pos = SelectRandomCampPos(bot);
            if (pos != WorldPosition())
            {
                botAI->rpgInfo.ChangeToGoCamp(pos);
                return true;
            }
            return false;
        }
        case RPG_DO_QUEST:
        {
            std::vector<uint32> availableQuests;
            for (uint8 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
            {
                uint32 questId = bot->GetQuestSlotQuestId(slot);
                if (botAI->lowPriorityQuest.find(questId) != botAI->lowPriorityQuest.end())
                    continue;

                // --- CoA World (CoA Monde session) ---
                // A quest the bot got stuck on is left aside a while (CoaWorldRecovery).
                if (CoaWorldQuestQuarantined(bot->GetGUID().GetCounter(), questId))
                    continue;
                // --- end CoA World ---

                // An elite, group or too high quest in the log (copied from the master, shared, "accept all") is
                // only handed in, never worked on alone: bots died on it again and again
                // (jealous-sound/azerothcore-wotlk-coa#5521).
                if (Quest const* logged = sObjectMgr->GetQuestTemplate(questId))
                    if (bot->GetQuestStatus(questId) != QUEST_STATUS_COMPLETE && !IsQuestCapableDoing(logged))
                        continue;

                std::vector<POIInfo> poiInfo;
                if (GetQuestPOIPosAndObjectiveIdx(questId, poiInfo, true))
                {
                    // --- CoA World (CoA Monde session) ---
                    // Not a quest whose place is a subzone for levels well above the bot's (Leveling's AreaGuard).
                    if (!poiInfo.empty() && CoaWorldAreaTooHigh(bot, bot->GetMapId(), poiInfo.front().pos.x,
                                                                poiInfo.front().pos.y, bot->GetPositionZ()))
                        continue;
                    // --- end CoA World ---
                    availableQuests.push_back(questId);
                }
            }
            if (availableQuests.size())
            {
                uint32 questId = availableQuests[urand(0, availableQuests.size() - 1)];
                Quest const* quest = sObjectMgr->GetQuestTemplate(questId);
                if (quest)
                {
                    botAI->rpgInfo.ChangeToDoQuest(questId, quest);
                    return true;
                }
            }
            return false;
        }
        case RPG_TRAVEL_FLIGHT:
        {
            uint32 flightMasterEntry = 0;
            WorldPosition flightMasterPos;
            std::vector<uint32> path;
            if (SelectRandomFlightTaxiNode(flightMasterEntry, flightMasterPos, path))
            {
                botAI->rpgInfo.ChangeToTravelFlight(flightMasterEntry, flightMasterPos, path);
                return true;
            }
            return false;
        }
        case RPG_IDLE:
        {
            botAI->rpgInfo.ChangeToIdle();
            return true;
        }
        case RPG_REST:
        {
            botAI->rpgInfo.ChangeToRest();
            bot->SetStandState(UNIT_STAND_STATE_SIT);
            return true;
        }
        case RPG_OUTDOOR_PVP:
        {
            botAI->rpgInfo.ChangeToOutdoorPvp();
            return true;
        }
        case RPG_GO_CITY:
        {
            char const* city = "";
            WorldPosition pos = SelectRandomCityPos(bot, &city);
            if (pos == WorldPosition())
                return false;

            // Too far to walk: take the hearth, and come back here once the visit is over.
            if (pos.GetMapId() != bot->GetMapId() ||
                bot->GetExactDist2d(pos.GetPositionX(), pos.GetPositionY()) > CityWalkDistance)
            {
                botAI->rpgInfo.cityReturnPos = WorldPosition(bot);
                if (!bot->TeleportTo(pos.GetMapId(), pos.GetPositionX(), pos.GetPositionY(), pos.GetPositionZ(),
                                     bot->GetOrientation()))
                {
                    botAI->rpgInfo.cityReturnPos = WorldPosition();
                    return false;
                }
            }
            botAI->rpgInfo.ChangeToGoCity(pos);
            LogCityVisit(bot, true, city);
            return true;
        }
        default:
        {
            botAI->rpgInfo.ChangeToRest();
            bot->SetStandState(UNIT_STAND_STATE_SIT);
            return true;
        }
    }
    return false;
}

bool NewRpgBaseAction::CheckRpgStatusAvailable(NewRpgStatus status)
{
    switch (status)
    {
        case RPG_IDLE:
        case RPG_REST:
            return true;
        case RPG_WANDER_RANDOM:
        {
            Unit* target = AI_VALUE(Unit*, "grind target");
            return target != nullptr;
        }
        case RPG_GO_GRIND:
        {
            WorldPosition pos = SelectRandomGrindPos(bot);
            return pos != WorldPosition();
        }
        case RPG_GO_CAMP:
        {
            WorldPosition pos = SelectRandomCampPos(bot);
            return pos != WorldPosition();
        }
        case RPG_WANDER_NPC:
        {
            GuidVector possibleTargets = AI_VALUE(GuidVector, "possible new rpg targets");
            return possibleTargets.size() >= 3;
        }
        case RPG_DO_QUEST:
        {
            std::vector<uint32> availableQuests;
            for (uint8 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
            {
                uint32 questId = bot->GetQuestSlotQuestId(slot);
                if (botAI->lowPriorityQuest.find(questId) != botAI->lowPriorityQuest.end())
                    continue;

                // --- CoA World (CoA Monde session) ---
                // A quest the bot got stuck on is left aside a while (CoaWorldRecovery).
                if (CoaWorldQuestQuarantined(bot->GetGUID().GetCounter(), questId))
                    continue;
                // --- end CoA World ---

                // An elite, group or too high quest in the log (copied from the master, shared, "accept all") is
                // only handed in, never worked on alone: bots died on it again and again
                // (jealous-sound/azerothcore-wotlk-coa#5521).
                if (Quest const* logged = sObjectMgr->GetQuestTemplate(questId))
                    if (bot->GetQuestStatus(questId) != QUEST_STATUS_COMPLETE && !IsQuestCapableDoing(logged))
                        continue;

                std::vector<POIInfo> poiInfo;
                if (GetQuestPOIPosAndObjectiveIdx(questId, poiInfo, true))
                {
                    // --- CoA World (CoA Monde session) ---
                    if (!poiInfo.empty() && CoaWorldAreaTooHigh(bot, bot->GetMapId(), poiInfo.front().pos.x,
                                                                poiInfo.front().pos.y, bot->GetPositionZ()))
                        continue;
                    // --- end CoA World ---
                    return true;
                }
            }
            return false;
        }
        case RPG_TRAVEL_FLIGHT:
        {
            // Its arena team would wait for it to land.
            if (CoaArenaPairing::Plays(bot))
                return false;
            uint32 flightMasterEntry = 0;
            WorldPosition flightMasterPos;
            std::vector<uint32> path;
            return SelectRandomFlightTaxiNode(flightMasterEntry, flightMasterPos, path);
        }
        case RPG_GO_CITY:
            // A free random bot only: never one with a group, in a queue or an instance, nor a High Risk one.
            return sRandomPlayerbotMgr.IsRandomBot(bot) && !bot->GetGroup() && bot->IsAlive() && !bot->IsInCombat() &&
                   !bot->IsInFlight() && WorldPosition(bot).isOverworld() && !bot->InBattlegroundQueue() &&
                   sLFGMgr->GetState(bot->GetGUID()) == lfg::LFG_STATE_NONE && !bot->HasAura(CoaHighRiskAura) &&
                   SelectRandomCityPos(bot) != WorldPosition();
        case RPG_OUTDOOR_PVP:
        {
            if (!bot->IsPvP())
                return false;
            uint32 zoneId = bot->GetZoneId();
            if (zoneId == AREA_NAGRAND)
                return false;

            OutdoorPvP* outdoorPvP = sOutdoorPvPMgr->GetOutdoorPvPToZoneId(zoneId);
            return outdoorPvP != nullptr;
        }
        default:
            return false;
    }
    return false;
}
