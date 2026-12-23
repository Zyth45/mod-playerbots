/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_BUSY_BOT_RULES_H
#define COA_BUSY_BOT_RULES_H

#include <cstdint>

// Whether the timer of the random bots (RandomPlayerbotMgr::ProcessBot) leaves a bot where it is, with
// AiPlayerbot.CoaBusyBotsKeepPlace.Enable. Bounded: the activities end themselves only while the bot's AI runs, and one
// put to sleep in the middle of a quest would keep its place for hours. Pure rule: tests/coa_busy_bot_rules.cpp.
namespace CoaBusyBotRules
{
inline constexpr std::uint32_t MaxMs = 45 * 60 * 1000;

// resting: idle, at rest or wandering. activityMs: since its present activity began. aboardMs: since it was first seen
// on this boat or zeppelin, 0 when it is not aboard.
inline bool KeepsPlace(bool resting, std::uint32_t activityMs, bool aboard, std::uint32_t aboardMs)
{
    return (!resting && activityMs < MaxMs) || (aboard && aboardMs < MaxMs);
}
}  // namespace CoaBusyBotRules

#endif
