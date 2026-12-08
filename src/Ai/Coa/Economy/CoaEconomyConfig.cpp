/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA Economy: its settings kept in PlayerbotAIConfig. Called by PlayerbotAIConfig::Initialize();
// a new CoA Economy setting goes here (its member in the "CoA Economy" block of PlayerbotAIConfig.h).
// The auction house bot reads its own AiPlayerbot.CoaEconomy.* keys (AuctionHouse/, Market/, Launch/).

#include "Config.h"

#include "CoaEconomyConf.h"
#include "CoaRealPrices.h"
#include "PlayerbotAIConfig.h"
#include "ScriptMgr.h"

void PlayerbotAIConfig::LoadCoaEconomyConfig()
{
    coaEconomyRpgSellEnable = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.RpgSell.Enable", true);
    coaEconomyRpgSellBagPercent =
        std::min<uint32>(100, CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.RpgSell.BagPercent", 70));
    coaEconomyBotRepairsPaid = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.BotRepairs.Paid", true);
    coaEconomyBotRepairsFreeBelowLevel =
        CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.BotRepairs.FreeBelowLevel", 20);
    coaEconomyBotRepairsReservePerLevel =
        CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.BotRepairs.ReserveCopperPerLevel", 1000);
    coaEconomyFactoryConsumablePercent =
        std::min<uint32>(100, CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.FactoryConsumables.Percent", 50));
    coaEconomyVendorEquipmentPercent =
        std::min<uint32>(100, CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.VendorSales.EquipmentPercent", 100));
    coaEconomyLuxuryMountsEnable = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.LuxuryMounts.Enable", false);
    coaEconomyLuxuryMountsMinLevel = CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.LuxuryMounts.MinLevel", 40);
    coaEconomyLuxuryMountsReserveCopper =
        CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.LuxuryMounts.ReserveCopper", 500000);
    coaEconomyLuxuryMountsReservePerLevel =
        CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.LuxuryMounts.ReserveCopperPerLevel", 10000);
    coaEconomyLuxuryMountsSurplusPercent = std::min<uint32>(
        100, CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.LuxuryMounts.SurplusPercent", 50));
}

namespace
{
    // ".reload config" reloads the files but not PlayerbotAIConfig: the CoA Economy keys are read again here.
    class CoaEconomyConfigWorld : public WorldScript
    {
    public:
        CoaEconomyConfigWorld() : WorldScript("CoaEconomyConfigWorld", {WORLDHOOK_ON_AFTER_CONFIG_LOAD}) { }

        void OnAfterConfigLoad(bool reload) override
        {
            if (reload)
                sPlayerbotAIConfig.LoadCoaEconomyConfig();
            CoaEconomy::RealPrices::LoadPriceScale();
        }
    };
}

void AddSC_coa_economy_config()
{
    CoaEconomy::RealPrices::LoadPriceScale();
    new CoaEconomyConfigWorld();
}
