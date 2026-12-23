/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_BLACKROCKCAVERNSSHARED_H
#define PLAYERBOTS_BLACKROCKCAVERNSSHARED_H

#include "Define.h"
#include "ObjectGuid.h"
#include "Position.h"

class Player;
class Spell;

// Blackrock Caverns (CoA dungeon, map 645). Every mechanic comes down to one order per bot, worked out four times a
// second: break the chains, go to a spot, or stay where it is.
namespace BlackrockCavernsShared
{
constexpr uint32 BLACKROCK_CAVERNS_MAP_ID = 645;

struct Order
{
    bool hold = false;  // no other movement: the bot is on its way to its spot, or on it
    bool move = false;  // go to spot
    Position spot;
    ObjectGuid attack;  // leave everything else for this creature
    bool stays = false;  // it is where it was sent
    char const* sign = nullptr;  // for the log (CoaBossMoves::Sign), once done
    uint32 hitAtMs = 0;  // it leaves before this hit (getMSTime), 0 for none
};

Order CurrentOrder(Player* bot);
// The cast of a bot that must leave would keep it there until the hit.
bool MustDropCast(Player* bot, Spell* cast);
}  // namespace BlackrockCavernsShared

#endif
