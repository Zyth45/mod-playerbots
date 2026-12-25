/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_JINDOTOTEMRULE_H
#define PLAYERBOTS_JINDOTOTEMRULE_H

#include <cstdint>

// Jin'do the Hexxer's CoA script puts his totems at random points of a pit about 80 by 85 yd, far from the main tank
// more often than not. The chase leash (38.5 yd from the tank) and the combat regroup (40 yd) kept the bots off the
// marked totem: they shot wands out of range at it while it held a member. No game state, for the standalone test.
namespace ZulGurubHelpers
{
    inline constexpr std::uint32_t ZG_MAP_ID = 309;
    inline constexpr std::uint32_t NPC_BRAIN_WASH_TOTEM = 15112;
    inline constexpr std::uint32_t NPC_POWERFUL_HEALING_WARD = 14987;

    // Whether a bot may leave the tank for this target. Only while the totem lives and is its target: both rules hold
    // it again right after. Healers stay with the main tank, and so do the other tanks: packs stand around the pit.
    constexpr bool LeavesTankFor(std::uint32_t map, std::uint32_t entry, bool alive, bool healer, bool tank)
    {
        return map == ZG_MAP_ID && alive && !healer && !tank &&
               (entry == NPC_BRAIN_WASH_TOTEM || entry == NPC_POWERFUL_HEALING_WARD);
    }

    // Delusions of Jin'do (2118511, every 20 s): only its carriers see the Shades, and they deal them 350% more damage.
    // Until a Shade dies, its bolts hit the whole raid every 4 s.
    inline constexpr std::uint32_t NPC_SHADE_OF_JINDO = 14986;
    inline constexpr std::uint32_t SPELL_DELUSIONS_VISION = 2118511;

    // Whether a bot takes a Shade before any mark: a cursed damage dealer. The tanks keep Jin'do and the trolls.
    constexpr bool TakesShade(std::uint32_t map, std::uint32_t entry, bool alive, bool healer, bool tank, bool cursed)
    {
        return map == ZG_MAP_ID && entry == NPC_SHADE_OF_JINDO && alive && !healer && !tank && cursed;
    }

    struct ShadePick
    {
        bool found = false;  // false: none yet
        bool own = false;    // the bot's own curse brought it
        bool current = false;
        float distance = 0.0f;
    };

    // Its own Shade first, then the others it sees: those of the tanks and healers have nobody else.
    constexpr bool PicksShadeOver(ShadePick const& a, ShadePick const& b)
    {
        if (!b.found)
            return a.found;
        if (a.own != b.own)
            return a.own;
        if (a.current != b.current)
            return a.current;
        return a.distance < b.distance;
    }

    // Each damage dealer picks its own totem. The mark of a bot main tank holds one at a time, until it
    // dies: on one the others do not see, they would stay on Jin'do.
    struct TotemPick
    {
        std::uint32_t entry = 0;  // 0: none yet
        bool current = false;     // the bot is on it already
        float distance = 0.0f;
    };

    // Whether `a` comes before `b`: a member's Brain Wash Totem before the ward, then the one the bot is on, so that it
    // finishes it, then the nearest: several totems hold several members, and the bots spread over them.
    constexpr bool PicksTotemOver(TotemPick const& a, TotemPick const& b)
    {
        if (!b.entry)
            return a.entry != 0;
        if (a.entry != b.entry)
            return a.entry == NPC_BRAIN_WASH_TOTEM;
        if (a.current != b.current)
            return a.current;
        return a.distance < b.distance;
    }
}

#endif
