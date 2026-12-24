/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAKEPTGEAR_H
#define PLAYERBOTS_COAKEPTGEAR_H

#include "CoaKeptGearRules.h"
#include "ObjectGuid.h"
#include "StatsWeightCalculator.h"

#include <vector>

class Item;
class Player;
struct ItemTemplate;

// CoA 3.7: the pieces a random bot bought at the honor and the reputation shop. The change between its PvP and its PvE
// gear destroyed them with the pieces the factory had made, and the bot bought them again. They now wait in the bags,
// neither sold, disenchanted nor destroyed, and go back on when they beat what the factory found. Kept in
// playerbots_coa_kept_gear; nothing is kept with AiPlayerbot.CoaGearByContent off, as no bot changes its gear, nor
// when that table is missing (said in the log at start).
namespace CoaKeptGear
{
void Load();
// What a bot would do with a piece on sale, its kept pieces scored once for a visit of the shop.
class Buyer
{
public:
    explicit Buyer(Player* bot);
    // False for a piece the ones already kept beat in both profiles.
    bool WouldKeep(ItemTemplate const* proto);

private:
    bool _active;
    StatsWeightCalculator _pvp, _pve;
    std::vector<CoaKeptGearRules::Piece> _kept;
};
// A piece just bought. The pieces it makes useless in both profiles are released.
void Keep(Player* bot, Item* item);
bool IsKept(Item const* item);
// For the item usage, judged by item id.
bool IsKept(Player const* bot, uint32 entry);
// After a change of gear: the kept pieces of the bags that beat the one worn go back on, with the weights of the bot's
// present profile. itemLevelLimit: that of the player the bot is grouped with, 0 when alone.
void PutBack(Player* bot, uint32 itemLevelLimit);
// A deleted character, or a bot rebuilt from nothing.
void Forget(ObjectGuid guid);
}  // namespace CoaKeptGear

#endif
