/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_HAKKARADDRULE_H
#define PLAYERBOTS_HAKKARADDRULE_H

#include <cstdint>

// Hakkar's CoA script (boss_hakkar_coa.cpp): during Blood Siphon his Heart hangs above him, what hits it hits him too,
// and breaking it ends the siphon early. A Son joins every minute; the pool where it dies poisons the blood that turns
// the siphon against him. A bot main tank marks both; with a player main tank nobody took them. No game state, for the
// standalone test.
namespace ZulGurubHelpers
{
    // The pool a Son leaves lasts 20 s, like the siphon, which comes every 80 s: a Son killed as soon as it joins
    // leaves nothing for the siphon. So the raid keeps the only Son for the siphon, which the Heart shows.
    enum class SonsTurn : std::uint8_t
    {
        AfterHeart,  // killed as they come, the Heart first
        First,       // the siphon runs and no pool is there: the Son before the Heart
        Kept         // no siphon yet, or its pool is already there: nobody goes for the Son
    };

    struct LoneSon
    {
        bool started = false;    // the raid already goes for it: finished, whatever its victim's health does next
        bool endangers = false;  // on someone it could kill
        bool inReach = true;     // SonInReach
    };

    // A second Son, or a Son on someone it could kill: no waiting. So a core that never shows the Heart keeps one at
    // most. A Son out of reach never comes before the Heart: the damage dealers would wait for it.
    constexpr SonsTurn SonsTurnFor(std::uint32_t sons, LoneSon son, bool siphon, bool pool)
    {
        if (sons != 1)
            return SonsTurn::AfterHeart;
        if (siphon && !pool && son.inReach)
            return SonsTurn::First;
        return son.started || son.endangers ? SonsTurn::AfterHeart : SonsTurn::Kept;
    }

    // From the main tank, within the chase leash of the damage dealers; 5 yd less to start, so that a Son at the edge
    // does not trade the skull with the Heart.
    constexpr bool SonInReach(float distance, float leash, bool started)
    {
        return distance <= (started ? leash : leash - 5.0f);
    }

    // Under that share of its health, whoever the Son hits and is not a tank is in danger.
    inline constexpr float SON_VICTIM_SAFE_PCT = 60.0f;

    // Same order as the bot main tank's mark: the Heart (it only lives during the siphon), then the Sons. The same
    // Sons also stand in the trash packs: only one in combat counts, and once it is near enough
    // to the tank for the chase leash: chosen as it comes up from its platform, 53 yd from the middle, the bot would
    // stand still. The Heart never fights back. 0: not a target.
    constexpr int HakkarAddRank(std::uint32_t entry, bool inCombat, bool leashed, SonsTurn turn = SonsTurn::AfterHeart)
    {
        if (entry == 92005 || entry == 9780022)
            return 2;
        if (entry != 11357 || !inCombat || leashed || turn == SonsTurn::Kept)
            return 0;
        return turn == SonsTurn::First ? 3 : 1;
    }

    struct HakkarAddPick
    {
        int rank = 0;  // 0: none yet
        bool current = false;
        float distance = 0.0f;
    };

    constexpr bool PicksHakkarAddOver(HakkarAddPick const& a, HakkarAddPick const& b)
    {
        if (a.rank != b.rank)
            return a.rank > b.rank;
        if (!a.rank)
            return false;
        if (a.current != b.current)
            return a.current;
        return a.distance < b.distance;
    }
}

#endif
