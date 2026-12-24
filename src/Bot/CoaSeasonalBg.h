/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COASEASONALBG_H
#define _PLAYERBOT_COASEASONALBG_H

#include "Battleground.h"
#include "BattlegroundMgr.h"
#include "CoaCtfBgRules.h"
#include "CoaSeasonalBgRules.h"
#include "SharedDefines.h"

// Only in cores that swap a battleground for its seasonal version during an event (coa_battleground_season).
#if __has_include("BattlegroundSeasonData.h")
#include "BattlegroundSeasonData.h"
#define COA_SEASONAL_BG 1
#endif

// Only in cores that read capture-the-flag battlegrounds from their data (coa_ctf_battleground): Akhen City Ruins.
#if __has_include("CtfBattlegroundData.h")
#include "CtfBattlegroundData.h"
#include "GameGraveyard.h"
#include "Log.h"
#define COA_CTF_BG 1
#endif

// The battleground a seasonal type stands for, itself otherwise.
inline BattlegroundTypeId CoaCreditBgType(BattlegroundTypeId type)
{
#ifdef COA_SEASONAL_BG
    return BattlegroundSeason::CreditType(type);
#else
    return type;
#endif
}

// Whether the core reads type from its capture-the-flag data.
inline bool CoaIsDataCtfBgType(BattlegroundTypeId type)
{
#ifdef COA_CTF_BG
    return Ctf::Find(type) != nullptr;
#else
    (void)type;
    return false;
#endif
}

inline constexpr uint32 COA_BG_AKHEN_CITY_RUINS = 836;

// The queue of Akhen City Ruins: the core numbers it at startup. None on a core without it, or while it is disabled.
inline BattlegroundQueueTypeId CoaAkhenQueue()
{
#ifdef COA_CTF_BG
    BattlegroundTypeId const type = BattlegroundTypeId(COA_BG_AKHEN_CITY_RUINS);
    if (Ctf::Find(type) && Ctf::IsEnabled(type))
        return BattlegroundMgr::BGQueueTypeId(type, 0);
#endif
    return BATTLEGROUND_QUEUE_NONE;
}

// The battleground whose rules a type follows: itself, unless it is a seasonal version or a capture-the-flag map of
// the core's data. Those run on the class of the original (BattlegroundCTF is a BattlegroundWS, BattlegroundABWinter a
// BattlegroundAB), so the bots play them the same way: a seasonal version as the battleground it stands for, a
// capture-the-flag map of its own (Akhen City Ruins) by Warsong Gulch's flag rules, on its own field (CoaCtfOwnField).
inline BattlegroundTypeId CoaBaseBgType(BattlegroundTypeId type)
{
    return CoaCtfBgRules::RulesType(
        type, BATTLEGROUND_WS, [](BattlegroundTypeId t) { return CoaCreditBgType(t); },
        [](BattlegroundTypeId t) { return CoaIsDataCtfBgType(t); });
}

// The battleground whose tactics the bots follow in bg.
inline BattlegroundTypeId CoaPlayedBgType(Battleground const* bg)
{
    return CoaSeasonalBgRules::PlayedType(bg->GetBgTypeID(), bg->GetBgTypeID(true), BATTLEGROUND_RB, CoaBaseBgType);
}

// Whether bg runs on a map other than the one of the battleground it plays as: a seasonal copy, or a capture-the-flag
// map of its own. Neither has an area trigger at the flags. From the queue of the original, only the second type id
// says so.
inline bool CoaOnSeasonalBgMap(Battleground const* bg)
{
    BattlegroundTypeId const type = bg->GetBgTypeID(true);
    return CoaBaseBgType(type) != type;
}

// Whether bg plays on a capture-the-flag field of its own (Akhen City Ruins): cheap, for every update of the tactics.
inline bool CoaHasCtfOwnField(Battleground const* bg)
{
    return bg && CoaCtfBgRules::HasOwnField(
                     bg->GetBgTypeID(true), BATTLEGROUND_WS, [](BattlegroundTypeId t) { return CoaCreditBgType(t); },
                     [](BattlegroundTypeId t) { return CoaIsDataCtfBgType(t); });
}

// The field of a capture-the-flag map of its own (Akhen City Ruins), read from the core's data: flag stands, capture
// radius and captures to win (coa_ctf_battleground), rez points (game_graveyard), gates and buffs
// (coa_ctf_battleground_object), start locations (battleground_template). False on any other battleground: Warsong
// Gulch and its winter copy keep their recorded places.
inline bool CoaCtfOwnField(Battleground const* bg, CoaCtfBgRules::Field& field)
{
#ifdef COA_CTF_BG
    if (!CoaHasCtfOwnField(bg))
        return false;
    Ctf::MapData const* data = Ctf::Find(bg->GetBgTypeID(true));
    if (!data)
        return false;

    // Once per process. Its text is also the build probe: it is in worldserver only when this block is compiled.
    static bool announced = false;
    if (!announced)
    {
        announced = true;
        LOG_INFO("playerbots", "CoaCtfFieldsFromCoreData: bots play capture-the-flag fields of the core's data");
    }

    auto const pt = [](Position const& p) { return CoaCtfBgRules::Pt{p.GetPositionX(), p.GetPositionY(), p.GetPositionZ()}; };
    field = CoaCtfBgRules::Field();
    field.captureRadius = data->CaptureRadius;
    field.capturesToWin = data->CapturesToWin;
    uint32 gates[PVP_TEAMS_COUNT] = {0, 0};
    for (uint8 team = TEAM_ALLIANCE; team < PVP_TEAMS_COUNT; ++team)
    {
        field.stand[team] = pt(data->FlagStands[team]);
        // The core checked at load that both rez points are in game_graveyard.
        if (GraveyardStruct const* rez = sGraveyard->GetGraveyard(data->RezGraveyards[team]))
            field.rez[team] = {rez->x, rez->y, rez->z};
        else
            field.rez[team] = field.stand[team];
        if (Position const* start = bg->GetTeamStartPosition(TeamId(team)))
            field.start[team] = pt(*start);
        else
            field.start[team] = field.rez[team];
    }
    for (Ctf::ObjectSpawn const& spawn : data->Objects)
    {
        if (spawn.Kind == Ctf::ObjectKind::Buff)
        {
            field.buffs.push_back(pt(spawn.Pos));
            continue;
        }
        if (spawn.Team != TEAM_ALLIANCE && spawn.Team != TEAM_HORDE)
            continue;
        // A team with several gates waits by their middle.
        uint32 const n = ++gates[spawn.Team];
        CoaCtfBgRules::Pt& gate = field.gate[spawn.Team];
        CoaCtfBgRules::Pt const p = pt(spawn.Pos);
        gate = {gate.x + (p.x - gate.x) / n, gate.y + (p.y - gate.y) / n, gate.z + (p.z - gate.z) / n};
        field.hasGate[spawn.Team] = true;
    }
    return true;
#else
    (void)bg;
    (void)field;
    return false;
#endif
}

#endif
