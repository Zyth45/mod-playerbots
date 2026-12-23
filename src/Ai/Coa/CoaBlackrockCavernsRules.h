/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// Blackrock Caverns (CoA dungeon, map 645, core: coa/CoABlackrockCaverns.cpp): what a bot does about the mechanics
// that kill the group or never end when nobody answers them. Plain functions, unit tested
// (tests/coa_blackrock_caverns_rules.cpp).

#ifndef PLAYERBOTS_COABLACKROCKCAVERNSRULES_H
#define PLAYERBOTS_COABLACKROCKCAVERNSRULES_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace CoaBlackrockCavernsRules
{
// ---- Rom'ogg Bonecrusher ----
// Chains of Woe pulls everyone to a chain creature and roots them for as long as it lives. The Skullcracker (5 s cast)
// starts within 4 s: ten times the health of anyone still rooted, 75% of it within 3 yards of the chains.
constexpr float CHAINS_SAFE = 6.0f;           // from the chains, outside the 3 yards with a margin
constexpr float CHAINS_STEP_OUT = 8.0f;       // where the bot goes
constexpr int32_t CHAINS_LEAVE_CAST_MS = 2000;  // a bot that is free leaves living chains this late in the cast

enum class RomoggOrder : uint8_t
{
    NONE,
    BREAK_CHAINS,
    LEAVE_CHAINS,  // get CHAINS_SAFE away, then stay there until the hit
};

inline RomoggOrder Romogg(bool chainsAlive, bool chainsSeen, bool rooted, bool skullcracker, int32_t castLeftMs)
{
    if (skullcracker && !rooted && chainsSeen && (!chainsAlive || castLeftMs <= CHAINS_LEAVE_CAST_MS))
        return RomoggOrder::LEAVE_CHAINS;
    return chainsAlive ? RomoggOrder::BREAK_CHAINS : RomoggOrder::NONE;
}
}  // namespace CoaBlackrockCavernsRules

#endif
