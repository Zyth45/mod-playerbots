/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COA_MISSION_REST_RULES_H
#define _PLAYERBOT_COA_MISSION_REST_RULES_H

#include <cstdint>

// Whether an alt on a mission keeps resting before its next fight. It waited for 60 % health and 40 % mana with no
// end, while its own food strategy eats only under 45 % and drinks only under 15 %: an alt in between stood still on
// natural regeneration for minutes (wool order, Redridge, 12/12). Kept apart so that tests can check it.
namespace CoaMissionRest
{
constexpr float RESTED_HEALTH_PCT = 60.0f;
constexpr float RESTED_MANA_PCT = 40.0f;
// Below these a fight is a risk: the alt waits longer for its regeneration.
constexpr float FLOOR_HEALTH_PCT = 35.0f;
constexpr float FLOOR_MANA_PCT = 20.0f;
constexpr uint32_t WAIT_MS = 45 * 1000;        // above the floor
constexpr uint32_t FLOOR_WAIT_MS = 120 * 1000; // below it

// manaPct < 0: no mana bar. eating: a food or drink aura is on. waitedMs: since the rest began.
inline bool Waits(float healthPct, float manaPct, bool eating, uint32_t waitedMs)
{
    bool const lowMana = manaPct >= 0.0f && manaPct < RESTED_MANA_PCT;
    if (healthPct >= RESTED_HEALTH_PCT && !lowMana)
        return false;
    if (eating)
        return true;
    bool const belowFloor = healthPct < FLOOR_HEALTH_PCT || (manaPct >= 0.0f && manaPct < FLOOR_MANA_PCT);
    return waitedMs < (belowFloor ? FLOOR_WAIT_MS : WAIT_MS);
}
}  // namespace CoaMissionRest

#endif
