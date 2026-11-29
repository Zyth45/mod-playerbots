/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAITEMTRAIL_H
#define PLAYERBOTS_COAITEMTRAIL_H

#include "CoaItemTrailRules.h"
#include "Define.h"

class Item;
class Player;
struct AuctionEntry;

// CoA 3.5 (AiPlayerbot.CoaEconomy.ItemTrail.*): the trail of a bot's bind-on-equip epics in events.jsonl (kind
// "item", CoaItemTrailRules::Text). The core's hooks give looted, equipped, listed, sold (by a player or a bot),
// expired and sold to a vendor; the module's own paths call Note for what has no hook (the house's buyer, a
// disenchant, a destruction). Any thread.
namespace CoaEconomy::ItemTrail
{
// A step of a random bot's followed piece (nothing for another piece or a player's).
void Note(Player* owner, Item* item, CoaItemTrailRules::Step step, uint64 copper = 0, char const* by = nullptr);
// A step at the house, owner known by the auction only.
void NoteAuction(AuctionEntry const* auction, CoaItemTrailRules::Step step, uint64 copper, char const* by);
}

#endif
