/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAFISHINGHANDRULES_H
#define PLAYERBOTS_COAFISHINGHANDRULES_H

#include <cstdint>

// A fishing pole in the main hand is no weapon to beat: every weapon of the bags scored above it, the equip upgrade
// put the weapon back, fishing took the pole again, and so on (Stonewake, 83 h: 2746 of 3791 "equipped" undone within
// 2 min, a Viscous Hammer put on and off 127 times). While the pole is held, the hands are left alone; CoaFishingGear
// gives the weapons back when the fishing ends. Without the game objects, for the unit test.
namespace CoaFishingHand
{
// The inventory types that go in the hands (InventoryType of the core: weapon 13, shield 14, two-hand 17, main hand
// 21, off hand 22, held in off hand 23). Ranged, thrown and relics are not in the hands.
inline bool InHands(uint32_t inventoryType)
{
    switch (inventoryType)
    {
        case 13: case 14: case 17: case 21: case 22: case 23:
            return true;
        default:
            return false;
    }
}

// Whether the equip upgrade leaves this bag item alone.
inline bool SkipWhilePoleHeld(bool poleInMainHand, uint32_t inventoryType)
{
    return poleInMainHand && InHands(inventoryType);
}

// The item trail of the showcase (CoaItemTrail): a fishing pole put in the main hand (slot 15) is not a wear. The
// weapon it replaces stays the one worn there, so neither its "unworn" nor its "equipped" again when fishing ends is
// written (a Peacemaker "equipped 4 times" on a bot's page); another weapon put in its place still ends its wear.
inline bool TrailSkipsWear(bool isFishingPole, uint8_t slot)
{
    return isFishingPole && slot == 15;
}
}

#endif
