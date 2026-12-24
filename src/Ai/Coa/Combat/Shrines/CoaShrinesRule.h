/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */
#ifndef PLAYERBOTS_COA_SHRINES_RULE_H
#define PLAYERBOTS_COA_SHRINES_RULE_H

#include <cstdint>

// The shrines of the CoA world bosses: one in the open world takes in whoever touches it, one in the boss' map takes
// them back out. No area trigger tells the bots that their player went through. The pure half, read by the standalone
// test.
namespace CoaShrinesRule
{
    struct Boss
    {
        std::uint32_t bossMap;
        std::uint32_t worldMap;
        std::uint32_t enter;  // the shrine of the open world
        std::uint32_t leave;  // the one of the boss' map
    };

    inline constexpr Boss BOSSES[] = {
        {880, 1, 380138, 64604},   // Setis
        {881, 1, 280139, 978072},  // Azuregos
        {882, 0, 280137, 978075},  // Lord Kazzak
        {883, 1, 280144, 978079},  // the Will of Soggoth
        {884, 1, 978080, 978082},  // Kaldros Depthbreaker
        {889, 1, 978095, 978097},  // Korrim Snowgrave
        {890, 0, 978090, 978092},  // Atal'zul
    };

    // Whether this map is the lair of one of them.
    inline bool IsLair(std::uint32_t map)
    {
        for (Boss const& boss : BOSSES)
            if (map == boss.bossMap)
                return true;
        return false;
    }

    // The shrine that leads a bot from its map to its player's, 0 for none.
    inline std::uint32_t ShrineTo(std::uint32_t botMap, std::uint32_t masterMap)
    {
        for (Boss const& boss : BOSSES)
        {
            if (botMap == boss.worldMap && masterMap == boss.bossMap)
                return boss.enter;
            if (botMap == boss.bossMap && masterMap == boss.worldMap)
                return boss.leave;
        }
        return 0;
    }

    // Who goes through after whom.
    struct Follower
    {
        bool ready = false;          // alive, out of combat, not on its way elsewhere
        bool ownCharacter = false;   // a player's own character run as a bot
        bool toldToStay = false;
    };

    struct Leader
    {
        bool player = false;         // a real one, not a bot
        bool arrived = false;        // in the world, its own passage over
        bool sameGroup = false;
    };

    inline bool Follows(Follower const& bot, Leader const& leader)
    {
        return bot.ready && !bot.ownCharacter && !bot.toldToStay && leader.player && leader.arrived &&
               leader.sameGroup;
    }

    // A shrine that refuses (the difficulty, a closed raid) is left alone after a few tries, until the bot has had
    // nothing to follow through it for a while: the player came back, or left for elsewhere.
    inline constexpr std::uint32_t RETRY_MS = 10000;
    inline constexpr std::uint32_t MAX_REFUSALS = 3;
    inline constexpr std::uint32_t FORGET_MS = 30000;

    struct Tries
    {
        std::uint32_t shrine = 0;
        std::uint32_t refusals = 0;
        std::uint32_t touchedMs = 0;
        std::uint32_t wantedMs = 0;
    };

    // Asked for as long as the bot wants through; whether it may touch the shrine now.
    inline bool MayTouch(Tries& tries, std::uint32_t shrine, std::uint32_t nowMs)
    {
        if (tries.shrine != shrine || nowMs - tries.wantedMs > FORGET_MS)
            tries = {shrine, 0, 0, nowMs};
        tries.wantedMs = nowMs;
        return tries.refusals < MAX_REFUSALS && (!tries.refusals || nowMs - tries.touchedMs >= RETRY_MS);
    }

    // Touched, and still there. True on the refusal that ends it.
    inline bool Refused(Tries& tries, std::uint32_t nowMs)
    {
        tries.touchedMs = nowMs;
        return ++tries.refusals == MAX_REFUSALS;
    }
}

#endif
