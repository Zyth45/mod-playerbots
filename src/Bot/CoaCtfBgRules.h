/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COACTFBGRULES_H
#define _PLAYERBOT_COACTFBGRULES_H

#include <cmath>
#include <cstdint>
#include <vector>

// The rules of the capture-the-flag battlegrounds the core reads from its data (coa_ctf_battleground), without the
// core, for tests/coa_ctf_bg_rules.cpp. Akhen City Ruins (836) is one: the core runs it on the class of Warsong Gulch
// (BattlegroundCTF is a BattlegroundWS), with the same flags, auras and buffs, on a map of its own. The bots play it
// by Warsong Gulch's flag rules and take its places (flag stands, gates, rez points, buffs) from the core's data.
namespace CoaCtfBgRules
{
struct Pt
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

inline float Dist2d(Pt const& a, Pt const& b) { return std::hypot(a.x - b.x, a.y - b.y); }

// The battleground whose flag rules a type follows: a seasonal version follows the battleground it stands for
// (creditOf), a capture-the-flag map of the core's data follows Warsong Gulch (ws), any other type itself.
template <class Type, class CreditOf, class IsDataCtf>
Type RulesType(Type type, Type ws, CreditOf const& creditOf, IsDataCtf const& isDataCtf)
{
    Type const credit = creditOf(type);
    if (credit != type)
        return credit;
    if (type != ws && isDataCtf(type))
        return ws;
    return type;
}

// Whether a type plays on a field of its own, whose places come from the core's data. The winter Warsong Gulch is a
// copy of Warsong Gulch at the same coordinates: it keeps the recorded places, as in 3.5.2.
template <class Type, class CreditOf, class IsDataCtf>
bool HasOwnField(Type type, Type ws, CreditOf const& creditOf, IsDataCtf const& isDataCtf)
{
    return creditOf(type) == type && type != ws && isDataCtf(type);
}

// Where a bot waits for the gates to open: `back` yards behind its gate, on the way to its start location.
inline Pt WaitSpot(Pt const& gate, Pt const& start, float back)
{
    float const dx = start.x - gate.x, dy = start.y - gate.y, dz = start.z - gate.z;
    float const length = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (length < 0.1f)
        return start;
    float const k = std::fmin(back, length) / length;
    return {gate.x + dx * k, gate.y + dy * k, gate.z + dz * k};
}

// The core captures when the carrier stands within CaptureRadius of its stand: the bot walks a yard inside it.
inline float CaptureReach(float captureRadius) { return std::fmax(captureRadius - 1.0f, captureRadius * 0.5f); }

// The share of a team's bots (role 0 to 9 below the threshold) that defends, as Warsong Gulch: balanced 3 in 10,
// 2 in 10 against a defensive enemy. Strategies 4 to 9 are Warsong Gulch's unused heavy offense and defense.
inline uint8_t DefenderThreshold(uint8_t strategy, uint8_t enemyStrategy, uint8_t defensive)
{
    uint8_t threshold = 3;
    if (strategy >= 4 && strategy <= 7)
        threshold = 1;
    else if (strategy == 8 || strategy == 9)
        threshold = 6;
    if (enemyStrategy == defensive)
        threshold = 2;
    return threshold;
}

enum class Goal : uint8_t
{
    EscortOwnCarrier,    // walk with the team's carrier
    ChaseEnemyCarrier,   // run after the enemy carrier (to kill it and return the flag)
    CampEnemyGraveyard,  // one capture from the win and the enemy has none: wait at the enemy rez point
    CarryHome,           // carrying the enemy flag: to the own stand, where the core captures
    GuardOwnStand,       // defend the own flag
    Roam,                // a buff of the field
    TakeEnemyFlag,       // to the enemy stand, to take its flag
};

struct State
{
    bool hasFlag = false;        // the bot carries the enemy flag
    bool ownCarrier = false;     // a team mate carries the enemy flag
    bool enemyCarrier = false;   // an enemy carries the team's flag
    uint8_t role = 0;            // "bg role", 0 to 9
    uint8_t defenders = 3;       // DefenderThreshold
    uint32_t ownScore = 0;
    uint32_t enemyScore = 0;
    uint32_t capturesToWin = 3;
};

// What a bot of a capture-the-flag field goes for. roll is 0 to 99. Same order and shares as Warsong Gulch's
// tactics; the places come from the field, not from Warsong Gulch.
inline Goal PickGoal(State const& s, uint32_t roll)
{
    if (!s.hasFlag && s.ownCarrier && s.enemyCarrier)
        return roll < 20 ? Goal::EscortOwnCarrier : Goal::ChaseEnemyCarrier;

    if (!s.hasFlag && s.role < 8 && s.capturesToWin > 1 && s.ownScore + 1 == s.capturesToWin && s.enemyScore == 0)
        return Goal::CampEnemyGraveyard;

    if (s.hasFlag)
        return Goal::CarryHome;

    if (s.role < s.defenders)
    {
        if (s.enemyCarrier)
            return Goal::ChaseEnemyCarrier;
        if (roll < 33)
            return Goal::GuardOwnStand;
        if (s.ownCarrier)
            return Goal::EscortOwnCarrier;
        return Goal::Roam;
    }

    if (s.enemyCarrier && roll < 70)
        return Goal::ChaseEnemyCarrier;
    if (s.ownCarrier)
        return Goal::EscortOwnCarrier;
    if (roll >= 95)
        return Goal::Roam;
    return Goal::TakeEnemyFlag;
}

// The places of a field, team 0 Alliance and 1 Horde.
struct Field
{
    Pt stand[2];
    Pt rez[2];
    Pt start[2];
    Pt gate[2];
    bool hasGate[2] = {false, false};
    std::vector<Pt> buffs;
    float captureRadius = 5.0f;
    uint32_t capturesToWin = 3;
};

// The place of a goal on the field. pick (any number) chooses among the buffs; carrier is the position of the
// carrier the goal names. With no buff in the data, Roam goes half-way between the stands.
inline Pt GoalPlace(Field const& f, Goal goal, int team, uint32_t pick, Pt const& carrier)
{
    int const enemy = 1 - team;
    switch (goal)
    {
        case Goal::EscortOwnCarrier:
        case Goal::ChaseEnemyCarrier:
            return carrier;
        case Goal::CampEnemyGraveyard:
            return f.rez[enemy];
        case Goal::CarryHome:
        case Goal::GuardOwnStand:
            return f.stand[team];
        case Goal::Roam:
            if (!f.buffs.empty())
                return f.buffs[pick % f.buffs.size()];
            return {(f.stand[0].x + f.stand[1].x) / 2.0f, (f.stand[0].y + f.stand[1].y) / 2.0f,
                    (f.stand[0].z + f.stand[1].z) / 2.0f};
        case Goal::TakeEnemyFlag:
        default:
            return f.stand[enemy];
    }
}

// Where a bot of team waits before the start: by its gate when the data has one, else at its start location.
inline Pt WaitPlace(Field const& f, int team, float back)
{
    return f.hasGate[team] ? WaitSpot(f.gate[team], f.start[team], back) : f.start[team];
}
}  // namespace CoaCtfBgRules

#endif
