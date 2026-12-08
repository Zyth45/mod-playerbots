/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_BOT_UPKEEP_H
#define COA_BOT_UPKEEP_H

#include <cstdint>

class Player;
struct ItemTemplate;

// CoA Economy 3.4.6: a bot's upkeep. The module's free repairs and the factory's consumables go through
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

    // 3.4.6 (VendorSales.EquipmentPercent, 100 = off): call right after a bot's sale to a vendor, with the
    // item's template and the bot's money before the sale. A random bot that sold green or better equipment gives
    // back the part the vendor no longer pays.
    void VendorSaleCut(Player* bot, ItemTemplate const* proto, std::uint64_t moneyBefore);

    // 3.4.6 (LuxuryMounts.Enable, off): a rich random bot (MinLevel and up) buys the dearest ground mount it
    // can afford with its luxury budget (CoaBotUpkeepRules::LuxuryBudget) and does not know yet, from a vendor of
    // Kalimdor or the Eastern Kingdoms that is not hostile to it, sold for gold with no reputation asked. It learns
    // the mount, rides it from then on (its preferred mount) and pays its price.
    // Called at the bot's refresh; the purchase is simulated (the bot does not walk to the vendor).
    void LuxuryMount(Player* bot);
}

#endif
