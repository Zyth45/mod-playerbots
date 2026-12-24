/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_PVP_REACTION_RULE_H
#define PLAYERBOTS_COA_PVP_REACTION_RULE_H

#include <algorithm>
#include <cstdint>

// How long a bot looks at a player's cast before it interrupts it. The pure half, read by the standalone test.
namespace CoaPvpReactionRule
{
    inline constexpr std::uint32_t FASTEST_MS = 250;
    inline constexpr std::uint32_t SLOWEST_MS = 650;

    // The same for the whole of one cast (nothing is stored), different from bot to bot and from spell to spell. Never
    // more than half of the cast: a short one can still be stopped.
    inline std::uint32_t DelayMs(std::uint32_t bot, std::uint32_t spell, std::uint32_t castMs)
    {
        std::uint32_t h = bot * 2654435761u ^ spell * 2246822519u;
        h ^= h >> 15;
        h *= 3266489917u;
        h ^= h >> 13;
        std::uint32_t const delay = FASTEST_MS + h % (SLOWEST_MS - FASTEST_MS + 1);
        return std::min(delay, castMs / 2);
    }

    inline bool Seen(std::uint32_t bot, std::uint32_t spell, std::int32_t castMs, std::int32_t remainingMs)
    {
        if (castMs <= 0)
            return true;
        return castMs - remainingMs >= std::int32_t(DelayMs(bot, spell, std::uint32_t(castMs)));
    }
}

#endif
