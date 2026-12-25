/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_JINDOCURSERULE_H
#define PLAYERBOTS_JINDOCURSERULE_H

#include <cstddef>
#include <cstdint>

// Delusions of Jin'do (2118512 to 2118515, 60 s): a Shadow hit every 5 s that doubles every 10 s and that nothing
// removes. From 45 s on it hits for more than many bots have: waiting for low health is too late. No game state, for
// the standalone test.
namespace ZulGurubHelpers
{
    inline constexpr std::uint32_t SPELL_DELUSIONS_DAMAGE_FIRST = 2118512;  // one per difficulty
    inline constexpr std::uint32_t SPELL_DELUSIONS_DAMAGE_LAST = 2118515;
    inline constexpr std::uint32_t SHADOW_SCHOOL = 32;

    // Just before the hits of 45 and 50 s, then before those of 55 and 60 s, twice as hard. Most defensives last
    // 10 or 15 s, some of the strongest 8 s: from 52 s these still cover the last hit.
    inline constexpr std::uint32_t CURSE_FIRST_GUARD_MS = 41000;
    inline constexpr std::uint32_t CURSE_LAST_GUARD_MS = 52000;

    // AuraType values of the core, checked where they are used.
    inline constexpr std::uint32_t AURA_HEALTH = 34;
    inline constexpr std::uint32_t AURA_IMMUNITY = 39;
    inline constexpr std::uint32_t AURA_ABSORB = 69;
    inline constexpr std::uint32_t AURA_DAMAGE_TAKEN_PCT = 87;
    inline constexpr std::uint32_t AURA_HEALTH_PCT = 133;

    // Under 10%, not worth the cast (Time Out!, Satiate: a cut of 0 or 1%).
    inline constexpr std::int32_t LEAST_CUT_PCT = 10;

    // How much an aura on the bot helps against Shadow damage, 0 for not at all: a dodge, a parry, a block or a
    // physical shield does nothing. The size of an absorb is not in the data: between the weak and the strong cuts.
    constexpr int ShadowGuard(std::uint32_t aura, std::int32_t basePoints, std::uint32_t schools)
    {
        switch (aura)
        {
            case AURA_IMMUNITY:
                return schools & SHADOW_SCHOOL ? 100 : 0;
            case AURA_DAMAGE_TAKEN_PCT:
                if (basePoints > -LEAST_CUT_PCT || !(schools & SHADOW_SCHOOL))
                    return 0;
                return basePoints < -99 ? 99 : -basePoints;
            case AURA_ABSORB:
                return schools & SHADOW_SCHOOL ? 25 : 0;
            case AURA_HEALTH_PCT:
                return basePoints > 1 ? basePoints / 2 : 0;
            case AURA_HEALTH:
                return 10;
            default:
                return 0;
        }
    }

    enum class CurseGuard : std::uint8_t
    {
        None,
        Weakest,
        Strongest
    };

    // With two or more ready, the weakest takes the first hits; the last one ready waits for the hardest. `active` is
    // the strongest guard already on the bot, 0 for none: only a stronger one goes on top, so a weak one still up at
    // 52 s does not hold back the strongest.
    constexpr CurseGuard PicksCurseGuard(std::uint32_t curseMs, std::size_t ready, int weakest, int strongest,
                                         int active)
    {
        if (!ready || curseMs < CURSE_FIRST_GUARD_MS)
            return CurseGuard::None;
        if (curseMs >= CURSE_LAST_GUARD_MS)
            return strongest > active ? CurseGuard::Strongest : CurseGuard::None;
        return ready > 1 && weakest > active ? CurseGuard::Weakest : CurseGuard::None;
    }
}

#endif
