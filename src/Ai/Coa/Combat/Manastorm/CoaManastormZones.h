/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_MANASTORM_ZONES_H
#define PLAYERBOTS_COA_MANASTORM_ZONES_H

#include "Define.h"

#include <vector>

class Player;

// The Manastorm zones around a bot (CoaManastormZonesRule.h). Two readers, as for Soggoth's tears: the ground hazards
// guard (CoaHazard::Sample), which walks the bots out, and CoaHostileGround, which keeps them from walking back in.
namespace CoaManastormZones
{
    struct Spot
    {
        float x;
        float y;
        float z;
        float hit;
    };

    // AiPlayerbot.CoaCombat.Manastorm.Enable, on a Manastorm floor.
    bool InUse(Player const* bot);
    std::vector<Spot> Around(Player* bot);
}

#endif
