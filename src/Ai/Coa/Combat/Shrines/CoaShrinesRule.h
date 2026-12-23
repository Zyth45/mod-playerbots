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
}

#endif
