/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_TRADE_GIFT_H
#define COA_TRADE_GIFT_H

#include <cstdint>

class Player;

// CoA Economy 3.4.1: a random bot takes a gift from a player who is neither its master nor in its group, through the
// trade window. It gives nothing back: TradeStatusAction accepts the trade only when the bot's side is empty
// (CoaEconomyRules::GiftTradeAccepted), then the bot treats what it got as its own loot.
namespace CoaEconomy::Gift
{
    // TradeStatusAction, for such a player: true when the bot lets the trade go on as a gift. At the window's opening
    // (TRADE_STATUS_BEGIN_TRADE) this also takes the player's pace; later statuses only check the bot.
    bool Allows(Player* bot, Player* trader, std::uint32_t status);
}

#endif
