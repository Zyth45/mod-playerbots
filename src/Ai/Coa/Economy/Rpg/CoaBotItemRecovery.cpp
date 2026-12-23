/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA Economy 3.7.0 (AiPlayerbot.CoaEconomy.BotItemRecovery): the Item Recovery service writes each item sold to a
// vendor, or destroyed, into recovery_item_snapshot, for its owner to get it back. A random bot never asks for one: on
// a realm of 1,500 bots its loot made 130,000 rows a day, and all but one row of 1.5 million. Its items are no longer
// written; players, selfbots, alt-bots and addclass bots keep the service.

#include "AscensionItemRecovery.h"
#include "CoaEconomyConf.h"
#include "CoaEconomyRules.h"
#include "Player.h"
#include "RandomPlayerbotMgr.h"
#include "ScriptMgr.h"

#include <atomic>

namespace
{
    std::atomic<bool> archiveBots{false};
    bool (*coreCapture)(Player*, Item*, std::uint32_t, AscensionItemRecovery::Source, std::uint32_t) = nullptr;

    bool CaptureUnlessBot(Player* player, Item* item, std::uint32_t count, AscensionItemRecovery::Source source,
                          std::uint32_t price)
    {
        // "true": taken care of. "false" would have the core write the item to its older table, recovery_item.
        bool const archive = archiveBots.load(std::memory_order_relaxed);
        if (!archive && player && !CoaEconomyRules::ArchivesItems(archive, sRandomPlayerbotMgr.IsRandomBot(player)))
            return true;
        return coreCapture(player, item, count, source, price);
    }

    class CoaBotItemRecoveryWorld : public WorldScript
    {
    public:
        CoaBotItemRecoveryWorld()
            : WorldScript("CoaBotItemRecoveryWorld", {WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP}) { }

        void OnAfterConfigLoad(bool /*reload*/) override
        {
            archiveBots = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.BotItemRecovery", false);
        }

        // Every module's scripts are registered by then, so the service is in place, and no bot is in the world yet.
        void OnStartup() override
        {
            if (!AscensionItemRecovery::Capture || coreCapture)
                return;
            coreCapture = AscensionItemRecovery::Capture;
            AscensionItemRecovery::Capture = CaptureUnlessBot;
        }
    };
}

void AddSC_coa_economy_bot_item_recovery()
{
    new CoaBotItemRecoveryWorld();
}
