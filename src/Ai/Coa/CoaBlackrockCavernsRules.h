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

// ---- Karsh Steelbender ----
// Quicksilver Armor takes 80% off every hit. It melts while he stands within 5 yards of the lava fountain in the middle
// of his room: Superheated for 17 s, +20% damage taken a stack, one stack a second, each one burning the group more.
// When it runs out the fountain erupts on everyone within 10 yards of it and the armor is back.
constexpr float FOUNTAIN_HEAT = 5.0f;         // the core's own distance
constexpr float KARSH_CLEAR = 8.0f;           // Karsh this far from the fountain takes no more stacks
constexpr float KARSH_TANK_SPOT = 16.0f;      // where his tank stops, across the fountain: he ends up some 12 yards out
constexpr int32_t KARSH_RENEW_MS = 6000;      // time to cross again before the stacks run out
constexpr uint32_t KARSH_MAX_STACKS = 4;      // from here on the stacks are left to run out
constexpr float GRATE_SAFE = 11.0f;           // out of the eruption
constexpr float GRATE_STEP_OUT = 13.0f;
constexpr int32_t GRATE_LEAVE_MS = 2500;

enum class KarshOrder : uint8_t
{
    NONE,
    CROSS,  // through the fountain to the other side, Karsh behind
    WAIT,   // he stands in it: let him heat up
    OUT,    // he is hot: away from the fountain
};

// For his tank. stacks: of Superheated, 0 while the quicksilver is cold.
inline KarshOrder KarshTank(uint32_t stacks, int32_t leftMs, float karshToFountain)
{
    bool const heat = !stacks || (leftMs <= KARSH_RENEW_MS && stacks < KARSH_MAX_STACKS);
    if (heat)
        return karshToFountain < FOUNTAIN_HEAT ? KarshOrder::WAIT : KarshOrder::CROSS;
    return karshToFountain < KARSH_CLEAR ? KarshOrder::OUT : KarshOrder::NONE;
}

// For everyone else: the stacks are about to run out with Karsh away from the fountain, nobody is renewing them.
inline bool LeaveGrate(uint32_t stacks, int32_t leftMs, float karshToFountain, float botToFountain)
{
    return stacks && leftMs <= GRATE_LEAVE_MS && karshToFountain >= KARSH_CLEAR && botToFountain < GRATE_SAFE;
}
}  // namespace CoaBlackrockCavernsRules

#endif
