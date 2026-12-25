/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COADISPELHOLDRULES_H
#define PLAYERBOTS_COADISPELHOLDRULES_H

#include <cstdint>

// Harmful auras of CoA's raid bosses that a dispel makes worse, or only wastes a cast on. Read in the boss scripts of
// mod-coa-raid-difficulty. No game state, for the standalone test.
namespace CoaDispelHoldRules
{
    enum class Raid : std::uint8_t
    {
        BlackwingLair,
        ZulGurub
    };

    enum class Hold : std::uint8_t
    {
        Always,          // never worth a dispel
        WhileCrowded,    // until nobody stands within CROWD_YARDS of the carrier, CROWD_WAIT_MS at most
        OnTank,          // while a tank carries it
        WhileBlessed     // while the carrier has the aura `blessing`
    };

    struct Row
    {
        std::uint32_t first;  // the spells first to last, one per difficulty
        std::uint32_t last;
        Raid raid;
        Hold hold;
        std::uint32_t blessing;
    };

    // Combustion blasts 8 yd around its carrier; the carrier walks 10 yd clear (COMBUSTION_CLEAR_YARDS).
    constexpr float CROWD_YARDS = 10.0f;

    // Time enough to walk clear. Past it the carrier is not going to make it: the blast will hit the same members
    // later, after more seconds of fire on all of them.
    constexpr std::int32_t CROWD_WAIT_MS = 3000;

    constexpr bool WaitsForRoom(bool memberNear, std::int32_t carriedMs)
    {
        return memberNear && carriedMs < CROWD_WAIT_MS;
    }

    constexpr Row ROWS[] = {
        // Vaelastrasz, Burning Adrenaline: the stacks are put back every second, and the burn is counted from 2110621,
        // which no dispel removes.
        { 2110622, 2110625, Raid::BlackwingLair, Hold::Always, 0 },
        // Flamegor, Combustion: it explodes as soon as it is gone, dispelled or not. Off a carrier who stands alone it
        // is worth a dispel: until then it burns every second. A bot walks clear by itself ("bwl flamegor combustion").
        { 2110858, 2110861, Raid::BlackwingLair, Hold::WhileCrowded, 0 },
        // Chromaggus, Brood Affliction red, green, blue and black: under the Dragonflight Blessing of the same colour
        // it is back within a second.
        { 2111012, 2111012, Raid::BlackwingLair, Hold::WhileBlessed, 2111007 },
        { 2111013, 2111013, Raid::BlackwingLair, Hold::WhileBlessed, 2111008 },
        { 2111014, 2111014, Raid::BlackwingLair, Hold::WhileBlessed, 2111009 },
        { 2111015, 2111015, Raid::BlackwingLair, Hold::WhileBlessed, 2111010 },
        // Arlokk, Mark of Arlokk: the prowlers hunt its carrier, and it jumps to a random player when it is removed. A
        // tank is the best one to carry it.
        { 2118311, 2118311, Raid::ZulGurub, Hold::OnTank, 0 },
        // Jin'do, Delusions: only its carrier sees the Shade that has to die. The damage comes from 2118512 to
        // 2118515, which no dispel removes.
        { 2118511, 2118511, Raid::ZulGurub, Hold::Always, 0 },
    };

    constexpr Row const* Find(std::uint32_t spellId)
    {
        for (Row const& row : ROWS)
            if (spellId >= row.first && spellId <= row.last)
                return &row;
        return nullptr;
    }

    constexpr bool Keeps(Hold hold, bool crowded, bool tank, bool blessed)
    {
        switch (hold)
        {
            case Hold::Always:
                return true;
            case Hold::WhileCrowded:
                return crowded;
            case Hold::OnTank:
                return tank;
            case Hold::WhileBlessed:
                return blessed;
        }
        return false;
    }
}

#endif
