/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COAACKHUSH_H
#define _PLAYERBOT_COAACKHUSH_H

#include <cstdint>

// An order CoA Live gave a bot of the player's group while IA MIND+ answers the line in party chat (29/11, final 8:
// "Staying" whispered on top of the bot's "ok, I'll wait here"): the order's own acknowledgment ("Following",
// "Staying") is not whispered, once. A one-use token, taken by the next follow or stay only; any other line of the
// bot, a refusal among them, is said as before. Not armed (no IA MIND+, a command the player typed): nothing changes.
namespace CoaAckHush
{
constexpr uint64_t WINDOW_MS = 5000;  // the command runs at the bot's next update; an unused token goes stale

struct Token
{
    uint64_t untilMs = 0;

    void Arm(uint64_t nowMs) { untilMs = nowMs + WINDOW_MS; }

    // The follow or stay runs: true when its acknowledgment is not whispered. The token is used either way.
    bool Take(uint64_t nowMs)
    {
        bool const hushed = untilMs && nowMs < untilMs;
        untilMs = 0;
        return hushed;
    }
};
}  // namespace CoaAckHush

#endif
