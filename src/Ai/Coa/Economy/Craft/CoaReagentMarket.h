/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAREAGENTMARKET_H
#define PLAYERBOTS_COAREAGENTMARKET_H

#include "CoaReagentMarketRules.h"
#include "Define.h"

class Player;

// CoA Economy 3.5, "auction first" (user, 08/12: the farmer's goods sell, making reagents from nothing is the last
// resort). An artisan short of a reagent buys it at its faction's auction house, the cheapest offer under
// MaxPricePercent of the market price (never its own, a player's first at the same price), before a vendor; what is
// still missing is made from nothing at FallbackPricePercent of the market price.
// The house is only touched on the world thread: it rebuilds an offer book every RefreshSeconds; an artisan (map
// thread) reserves offers in it and pays at once; the purchases are settled on the next world update (the seller's
// mail less the cut, the stack's leftover mailed to the artisan). An auction gone in between is a reagent made from
// nothing (the copper is gone). AiPlayerbot.CoaEconomy.Artisans.AuctionFirst.Enable (0): off, nothing changes.
namespace CoaEconomy::ReagentMarket
{
using Pick = CoaReagentMarketRules::Pick;

bool Enabled();
// World thread: true while an artisan's purchase runs the sale's hooks (the market's prices do not learn from it).
bool Settling();
// The price of a reagent made from nothing, in percent of its market price (150).
uint32 FallbackPercent();

// Map thread. What the house would sell the bot for `need` of `item` (nothing reserved), within budget, each unit
// under the cap over marketUnit.
Pick Peek(Player* bot, uint32 item, uint32 need, uint64 budget, uint64 marketUnit);
// The same, reserved for the bot: Commit once paid, else Release.
Pick Reserve(Player* bot, uint32 item, uint32 need, uint64 budget, uint64 marketUnit);
void Release(Pick const& pick);
// The bot paid pick.copper: the purchase is settled on the world thread.
void Commit(Player* bot, Pick const& pick);

// What the realm's internal ledger counts, when the module carries one (CoaReagentMarketCount.cpp); nothing otherwise.
namespace Count
{
void Moved(uint32 item, uint32 count, uint64 copper);  // copper paid to a seller at the house (not gone)
void Gone(Player* bot, uint64 copper);                 // copper paid to no one (a reagent made from nothing)
void Made(uint32 item, uint32 count);                  // reagents made from nothing
}
}

#endif
