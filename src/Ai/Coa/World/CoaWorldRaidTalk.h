/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAWORLDRAIDTALK_H
#define PLAYERBOTS_COAWORLDRAIDTALK_H

#include "Define.h"
#include "ObjectGuid.h"

#include <utility>
#include <vector>

namespace CoaWorld
{
    // The evening raid of these bots (CoaWorldRaidSim), told by a few of them in their guild's chat over the next hour.
    // loot: the epics stored, by raider. World thread.
    void TellRaid(uint32 mapId, std::vector<ObjectGuid> const& raiders,
                  std::vector<std::pair<ObjectGuid, uint32>> const& loot);
}

#endif
