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

// CoA 3.4 (AiPlayerbot.CoaEconomy.ItemTrail.*): the trail of a bot's bind-on-equip epics in events.jsonl (kind
// "item", CoaItemTrailRules::Text). The core's hooks give looted, equipped (the first wear only, see
// CoaItemTrailRules::FirstWear), listed, sold (by a player or a bot) and expired; the module's own paths call Note for
// what has no hook or whose hook is only a check: the house's buyer, a sale to a vendor (after the sale, by its paths
// SellAction, CoaRpgTrade, CoaAltBags), a disenchant, a destruction. Any thread.
namespace CoaEconomy::ItemTrail
{
// A step of a random bot's followed piece (nothing for another piece or a player's).
void Note(Player* owner, Item* item, CoaItemTrailRules::Step step, uint64 copper = 0, char const* by = nullptr);
// A step at the house, owner known by the auction only.
void NoteAuction(AuctionEntry const* auction, CoaItemTrailRules::Step step, uint64 copper, char const* by);

// A bot's sale to a vendor through WorldSession::HandleSellItemOpcode, whose script hook comes before the checks that
// may still refuse it: taken before the call, noted after it only when the piece left the bags and the bot was paid.
class VendorSale
{
public:
    VendorSale(Player* bot, Item* item);
    void Done();

private:
    Player* bot = nullptr;
    uint32 itemId = 0;
    uint64 guid = 0;
    uint32 moneyBefore = 0;
};
}

#endif
