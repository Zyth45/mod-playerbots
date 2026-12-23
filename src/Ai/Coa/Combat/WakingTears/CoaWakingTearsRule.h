/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_WAKING_TEARS_RULE_H
#define PLAYERBOTS_COA_WAKING_TEARS_RULE_H

#include <algorithm>
#include <cstdint>
#include <vector>

// Waking Tear (the Will of Soggoth and his herald Azil, map 883): a tear opens where the target stood when the cast
// began, 5 yd wide for 20 s. The boss script keeps the spots to itself, no object nor aura shows them: they are noted
// from the cast. The pure half, read by the standalone test.
namespace CoaWakingTearsRule
{
    inline constexpr std::uint32_t MAP_ID = 883;
    inline constexpr float RADIUS = 5.0f;
    inline constexpr std::uint32_t CAST_MS = 5000;   // the cast takes 3 s; an interrupted one is soon forgotten
    inline constexpr std::uint32_t OPEN_MS = 20500;  // 20 hits, one a second

    inline bool IsTear(std::uint32_t spellId) { return spellId == 2119315 || spellId == 2119373; }

    struct Tear
    {
        std::uint32_t instanceId;
        std::uint64_t caster;
        std::uint32_t spellId;
        float x, y, z;
        std::uint32_t untilMs;
        bool open;
    };

    // The clock wraps around: only the difference counts.
    inline bool Over(Tear const& tear, std::uint32_t nowMs)
    {
        return static_cast<std::int32_t>(nowMs - tear.untilMs) >= 0;
    }

    // The cast begins: the spot is known from now on.
    inline void Begin(std::vector<Tear>& tears, Tear tear, std::uint32_t nowMs)
    {
        tears.erase(std::remove_if(tears.begin(), tears.end(),
                                   [&](Tear const& t)
                                   {
                                       return Over(t, nowMs) || (!t.open && t.caster == tear.caster &&
                                                                 t.instanceId == tear.instanceId);
                                   }),
                    tears.end());
        tear.untilMs = nowMs + CAST_MS;
        tear.open = false;
        tears.push_back(tear);
    }

    // The cast is done: the tear is open. False when its beginning was not seen.
    inline bool Open(std::vector<Tear>& tears, std::uint32_t instanceId, std::uint64_t caster, std::uint32_t spellId,
                     std::uint32_t nowMs)
    {
        for (Tear& tear : tears)
            if (!tear.open && tear.instanceId == instanceId && tear.caster == caster && tear.spellId == spellId)
            {
                tear.open = true;
                tear.untilMs = nowMs + OPEN_MS;
                return true;
            }
        return false;
    }

    inline std::vector<Tear> Of(std::vector<Tear> const& tears, std::uint32_t instanceId, std::uint32_t nowMs)
    {
        std::vector<Tear> mine;
        for (Tear const& tear : tears)
            if (tear.instanceId == instanceId && !Over(tear, nowMs))
                mine.push_back(tear);
        return mine;
    }
}

#endif
