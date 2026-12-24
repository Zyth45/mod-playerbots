/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_AICLOCK_H
#define PLAYERBOTS_AICLOCK_H

#include <cstdint>

// 3.7.0: the time of the bot's update, read once and shared by the cached values it asks for (hundreds of reads of the
// clock per update). Per thread: maps update their bots on several. Outside an update, the caller's own clock.
namespace AiClock
{
inline thread_local std::uint32_t updateTime = 0;  // 0 = no bot is being updated on this thread

class Update
{
public:
    explicit Update(std::uint32_t now) : previous(updateTime) { updateTime = now; }
    ~Update() { updateTime = previous; }
    Update(Update const&) = delete;
    Update& operator=(Update const&) = delete;

private:
    std::uint32_t previous;
};

template <typename Clock>
std::uint32_t Now(Clock&& clock)
{
    return updateTime ? updateTime : clock();
}

// Time since `last`, over the 49.7-day wrap. `last` may be a few ms ahead of `now` (another bot's value, read by an
// update begun earlier): no time has passed then, not 49 days.
inline std::uint32_t Elapsed(std::uint32_t last, std::uint32_t now)
{
    std::uint32_t const passed = now - last;
    return passed > 0xFFFF0000u ? 0 : passed;  // up to 65 s ahead
}
}

#endif
