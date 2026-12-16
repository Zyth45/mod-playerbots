/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COASEASONALBG_H
#define _PLAYERBOT_COASEASONALBG_H

#include "Battleground.h"
#include "CoaSeasonalBgRules.h"
#include "SharedDefines.h"

// Only in cores that swap a battleground for its seasonal version during an event (coa_battleground_season).
#if __has_include("BattlegroundSeasonData.h")
#include "BattlegroundSeasonData.h"
#define COA_SEASONAL_BG 1
#endif

// The battleground a type stands for: itself, unless it is a seasonal version. Those run on the class of the original
// (BattlegroundCTF is a BattlegroundWS, BattlegroundABWinter a BattlegroundAB), so the bots play them the same way.
inline BattlegroundTypeId CoaBaseBgType(BattlegroundTypeId type)
{
#ifdef COA_SEASONAL_BG
    return BattlegroundSeason::CreditType(type);
#else
    return type;
#endif
}

// The battleground whose tactics the bots follow in bg.
inline BattlegroundTypeId CoaPlayedBgType(Battleground const* bg)
{
    return CoaSeasonalBgRules::PlayedType(bg->GetBgTypeID(), bg->GetBgTypeID(true), BATTLEGROUND_RB, CoaBaseBgType);
}

// Whether bg runs on a seasonal map. From the queue of the original, only the second type id says so.
inline bool CoaOnSeasonalBgMap(Battleground const* bg)
{
    BattlegroundTypeId const type = bg->GetBgTypeID(true);
    return CoaBaseBgType(type) != type;
}

#endif
