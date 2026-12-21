/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// AiPlayerbot.CoaLfgRoleMinGear: a random bot that queues for the Dungeon Finder on its own takes the tank or healer
// seat only when it wears enough for its level; else it queues as a damage dealer. Plain functions, unit tested
// (tests/coa_lfg_gear_rules.cpp).

#ifndef PLAYERBOTS_COALFGGEARRULES_H
#define PLAYERBOTS_COALFGGEARRULES_H

#include <cstdint>

namespace CoaLfgGearRules
{
// Under this level a bot wears its starting outfit: no check.
constexpr uint32_t MIN_LEVEL = 10;
// The pieces counted: the nine armor slots (head, shoulders, chest, waist, legs, feet, wrists, hands, back) and the
// main hand. The random bots of the showcase realms (22/12) wear at least 7 armor pieces from level 5 to 60.
constexpr uint32_t COUNTED_PIECES = 10;

// May take the tank or healer seat: the check is off (minPieces 0), the bot is under MIN_LEVEL, or it wears at least
// minPieces of the counted pieces.
inline bool MayTankOrHeal(uint32_t level, uint32_t wornPieces, uint32_t minPieces)
{
    return !minPieces || level < MIN_LEVEL || wornPieces >= minPieces;
}
}  // namespace CoaLfgGearRules

#endif
