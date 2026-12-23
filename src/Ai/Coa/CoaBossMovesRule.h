/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COABOSSMOVESRULE_H
#define PLAYERBOTS_COABOSSMOVESRULE_H

#include <cmath>

// The pure half of CoaBossMoves.h, read by the standalone test (tests/coa_boss_moves.cpp).
namespace CoaBossMovesRule
{
// Whether a way of `length` yards that ends at (endX, endY) is worth taking to (wantedX, wantedY), `straight` yards
// away: a wall cuts the way short, or sends it around the room.
inline bool Arrives(float wantedX, float wantedY, float endX, float endY, float length, float straight)
{
    return std::hypot(endX - wantedX, endY - wantedY) <= 1.0f && length <= straight * 1.5f + 4.0f;
}

// Whether a bot told to be somewhere stays where it is: with no way out of the danger it stands in, the usual moves are
// its best chance.
inline bool Holds(bool inDanger, bool hasSpot) { return !inDanger || hasSpot; }
}  // namespace CoaBossMovesRule

#endif
