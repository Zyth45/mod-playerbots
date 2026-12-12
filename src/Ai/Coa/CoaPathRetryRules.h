/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COA_PATH_RETRY_RULES_H
#define _PLAYERBOT_COA_PATH_RETRY_RULES_H

#include <cstdint>

/*
 * A walk to one target (a corpse, an ore node) that the bot keeps asking for every tick. A failed path search leaves
 * nothing behind (no "last movement"), so an unreachable target was searched again at every tick, by every healer with
 * a body in sight: suspected in a 3.5 tick 2.2 times longer with 2000 bots (13/12). Here: one search per target every
 * RETRY_MS, none while the bot already walks to it, and none for blockMs after a search that found no way.
 * Times are getMSTime() values: the comparisons survive its wrap.
 */
namespace CoaPathRetry
{
constexpr uint32_t RETRY_MS = 2000;

inline bool Before(uint32_t a, uint32_t b) { return static_cast<int32_t>(a - b) < 0; }

struct State
{
    uint64_t key = 0;
    uint32_t lastTryMs = 0;
    uint32_t blockedUntilMs = 0;
    bool tried = false;
    bool found = false;

    // The last search for this target found no way and its block runs.
    bool Unreachable(uint64_t k, uint32_t now) const { return tried && k == key && !found && Before(now, blockedUntilMs); }

    // The last search for this target found a way: while the bot moves, it is that walk.
    bool Heading(uint64_t k) const { return tried && k == key && found; }

    // A new search for this target is allowed now.
    bool MayTry(uint64_t k, uint32_t now) const
    {
        if (!tried || k != key)
            return true;
        if (Unreachable(k, now))
            return false;
        return !Before(now, lastTryMs + RETRY_MS);
    }

    void Note(uint64_t k, uint32_t now, bool wayFound, uint32_t blockMs)
    {
        key = k;
        tried = true;
        found = wayFound;
        lastTryMs = now;
        blockedUntilMs = now + blockMs;
    }
};
}  // namespace CoaPathRetry

#endif
