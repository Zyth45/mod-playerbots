/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_BOT_UPKEEP_H
#define COA_BOT_UPKEEP_H

#include <cstdint>

class Player;

// CoA Economy 3.4.6 (A/B bench): a bot's upkeep. The module's free repairs and the factory's consumables go through
// here; both keys off (Paid 0, Percent 100) keep the old behaviour. Random bots only: a player's own bots never pay.
namespace CoaEconomy::Upkeep
{
    // Repairs all of the bot's items, as the module always did; with BotRepairs.Paid, the bot pays when its
    // safety net allows it (CoaBotUpkeepRules::RepairIsPaid), else it is repaired for free.
    void Repair(Player* bot);

    // What Player::DurabilityRepairAll would charge, without discount (read only).
    std::uint64_t RepairCost(Player* bot);

    // How many of a consumable the factory gives the bot, out of count (FactoryConsumables.Percent).
    std::uint32_t ConsumableCount(Player* bot, std::uint32_t count);
}

#endif
