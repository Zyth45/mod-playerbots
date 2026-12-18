/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAMSTIMERULES_H
#define PLAYERBOTS_COAMSTIMERULES_H

#include <cstdint>

// getMSTime() is a uint32 of milliseconds since the server started: it wraps after 49.7 days. A direct comparison
// such as `stamp + delay < getMSTime()` or `getMSTime() < until` then holds for up to 49 days: bots waited on a
// "last move" that never ended and stood still out of combat. Without the game objects, for the unit test.
namespace CoaMsTime
{
// Milliseconds from `from` to `now`, across the wrap (same as the core's getMSTimeDiff).
inline uint32_t Elapsed(uint32_t from, uint32_t now) { return now - from; }

// A deadline `until` (a getMSTime() value, 0 for none) still ahead of `now`. Deadlines are set at most a few minutes
// ahead, far under the 24.8 days a signed difference can tell apart.
inline bool Before(uint32_t now, uint32_t until) { return until != 0 && int32_t(until - now) > 0; }
}

#endif
