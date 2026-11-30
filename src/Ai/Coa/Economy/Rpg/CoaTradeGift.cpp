/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaTradeGift.h"

#include "CoaEconomyRules.h"
#include "GameTime.h"
#include "Map.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "RandomPlayerbotMgr.h"

#include <mutex>

namespace CoaEconomy::Gift
{
namespace
{
    std::mutex paceLock;
    CoaEconomyRules::GiftPace pace;
}

bool Allows(Player* bot, Player* trader, std::uint32_t status)
{
    if (!bot || !trader || !bot->GetMap())
        return false;
    bool const randomBot = sRandomPlayerbotMgr.IsRandomBot(bot);
    bool const tradingOn = sPlayerbotAIConfig.enableRandomBotTrading != 0;
    bool const inInstance = bot->GetMap()->Instanceable();
    if (status != TRADE_STATUS_BEGIN_TRADE)
        return CoaEconomyRules::GiftWindowOpens(randomBot, tradingOn, false, inInstance);
    if (!CoaEconomyRules::GiftWindowOpens(randomBot, tradingOn, bot->IsInCombat(), inInstance))
        return false;
    std::lock_guard<std::mutex> lock(paceLock);
    return pace.Take(trader->GetGUID().GetRawValue(), uint32(GameTime::GetGameTime().count()));
}
} // namespace CoaEconomy::Gift
