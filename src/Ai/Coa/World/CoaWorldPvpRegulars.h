/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA World: the level 60 bots that live for PvP (CoaWorldPvpRegulars.cpp).

#ifndef PLAYERBOTS_COAWORLDPVPREGULARS_H
#define PLAYERBOTS_COAWORLDPVPREGULARS_H

#include "Define.h"

// AiPlayerbot.CoaWorld.Pvp.RegularsPct of the level 60 random bots, the same ones from one day to the next. Any thread.
bool CoaWorldIsPvpRegular(uint32 guid);

// A battleground of bots only: a level 60 bot that is not one of them waits for its turn,
// one minute in five. Any thread.
bool CoaWorldPvpRegularsFirst(uint32 guid, uint32 level);

void AddSC_coa_world_pvp_regulars();

#endif
