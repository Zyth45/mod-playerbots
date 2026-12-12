/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_NEWRPGINFO_H
#define PLAYERBOTS_NEWRPGINFO_H

#include "Define.h"
#include "ObjectGuid.h"
#include "ObjectMgr.h"
#include "QuestDef.h"
#include "Strategy.h"
#include "Timer.h"
#include "TravelMgr.h"

using NewRpgStatusTransitionProb = std::vector<std::vector<int>>;

struct NewRpgInfo
{
    NewRpgInfo() : data(Idle{}) {}
    ~NewRpgInfo() = default;

    // RPG_GO_GRIND
    struct GoGrind
    {
        WorldPosition pos{};
    };
    // RPG_GO_CAMP
    struct GoCamp
    {
        WorldPosition pos{};
    };
    // RPG_WANDER_NPC
    struct WanderNpc
    {
        ObjectGuid npcOrGo{};
        uint32 lastReach{0};
        uint32 givenUp{0};  // CoA 3.2: NPCs given up in a row (no walkable way in a capital)
        uint32 pickedAt{0};  // CoA 3.2: when npcOrGo was picked (getMSTime)
        bool toAuctioneer{false};  // CoA 3.2 (BuyLog): npcOrGo is an auctioneer, not reached yet
        uint32 refusals{0};  // CoA 3.2: moves toward npcOrGo refused in a row
        uint32 lastRun{0};   // CoA 3.2.2 (BuyLog): when the wander npc action last ran (getMSTime)
        bool reachGrace{false};  // CoA 3.2.2: the wander was kept one tick past its end for an NPC in reach
    };
    // RPG_WANDER_RANDOM
    struct WanderRandom
    {
        WanderRandom() = default;
    };
    // RPG_DO_QUEST
    struct DoQuest
    {
        Quest const* quest{nullptr};
        uint32 questId{0};
        int32 objectiveIdx{0};
        WorldPosition pos{};
        uint32 lastReachPOI{0};
        float within{0.0f};  // CoA World (QuestTriggers): how near pos the bot walks; 0: 10 yards
        float travelBest{0.0f};    // CoA World: the nearest the bot came to pos on its walk
        uint32 travelSince{0};     // CoA World: when it last came nearer; 0: walk not started
        uint32 travelLastMs{0};    // CoA World: the walk's last step (a longer gap: a fight, not walking)
    };
    // RPG_TRAVEL_FLIGHT
    struct TravelFlight
    {
        uint32 flightMasterEntry{0};
        WorldPosition flightMasterPos{};
        std::vector<uint32> path;
        bool inFlight{false};
    };
    // RPG_REST
    struct Rest
    {
        Rest() = default;
    };
    // RPG_OUTDOOR_PVP
    struct OutdoorPvP
    {
        ObjectGuid::LowType capturePointSpawnId{0};
    };
    // RPG_GO_CITY
    struct GoCity
    {
        WorldPosition pos{};
    };
    struct Idle
    {
    };

    uint32 startT{0};  // start timestamp of the current status

    // City life: until when the bot keeps visiting the city NPCs, and where it came from.
    uint32 cityStayMs{0};
    WorldPosition cityReturnPos{};

    // MOVE_FAR
    float nearestMoveFarDis{FLT_MAX};
    uint32 stuckTs{0};
    uint32 stuckAttempts{0};
    // CoA 3.2.2: when MoveFarTo last ran (getMSTime): a long gap (a fight, another action) is no time stuck.
    uint32 moveFarLastMs{0};
    WorldPosition moveFarPos;
    // END MOVE_FAR

    using RpgData = std::variant<
        Idle,
        GoGrind,
        GoCamp,
        WanderNpc,
        WanderRandom,
        DoQuest,
        Rest,
        TravelFlight,
        OutdoorPvP,
        GoCity
    >;
    RpgData data;

    NewRpgStatus GetStatus();
    static NewRpgStatus StatusFromString(std::string const& name);
    bool HasStatusPersisted(uint32 maxDuration) { return GetMSTimeDiffToNow(startT) > maxDuration; }
    void ChangeToGoGrind(WorldPosition pos);
    void ChangeToGoCamp(WorldPosition pos);
    void ChangeToWanderNpc();
    void ChangeToWanderRandom();
    void ChangeToDoQuest(uint32 questId, Quest const* quest);
    void ChangeToTravelFlight(uint32 flightMasterEntry, WorldPosition flightMasterPos, std::vector<uint32> path);
    void ChangeToOutdoorPvp(ObjectGuid::LowType capturePointSpawnId = 0);
    void ChangeToGoCity(WorldPosition pos);
    void ChangeToRest();
    void ChangeToIdle();
    bool CanChangeTo(NewRpgStatus status);
    void Reset();
    // CoA 3.2 (BuyLog): the wander being replaced was heading for an auctioneer it never reached.
    void NoteLeaving(int nextStatus);
    void SetMoveFarTo(WorldPosition pos);
    std::string ToString();
};

struct NewRpgStatistic
{
    uint32 questAccepted{0};
    uint32 questCompleted{0};
    uint32 questAbandoned{0};
    uint32 questRewarded{0};
    uint32 questDropped{0};
    uint32 questSetAside{0};  // CoA World: quests set aside on a walk without progress (QuestNoProgressSeconds)
    NewRpgStatistic operator+(NewRpgStatistic const& other) const
    {
        NewRpgStatistic result;
        result.questAccepted = this->questAccepted + other.questAccepted;
        result.questCompleted = this->questCompleted + other.questCompleted;
        result.questAbandoned = this->questAbandoned + other.questAbandoned;
        result.questRewarded = this->questRewarded + other.questRewarded;
        result.questDropped = this->questDropped + other.questDropped;
        result.questSetAside = this->questSetAside + other.questSetAside;
        return result;
    }
    NewRpgStatistic& operator+=(NewRpgStatistic const& other)
    {
        this->questAccepted += other.questAccepted;
        this->questCompleted += other.questCompleted;
        this->questAbandoned += other.questAbandoned;
        this->questRewarded += other.questRewarded;
        this->questDropped += other.questDropped;
        this->questSetAside += other.questSetAside;
        return *this;
    }
};

#endif
