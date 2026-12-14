/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaDungeonBags.h"

#include "Bag.h"
#include "CoaDungeonBagsRules.h"
#include "CoaItemTrail.h"
#include "Item.h"
#include "Map.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "RandomPlayerbotMgr.h"

#include <algorithm>
#include <vector>

namespace CoaDungeonBags
{
namespace
{
bool Sold(Item* item)
{
    ItemTemplate const* proto = item ? item->GetTemplate() : nullptr;
    return proto && SellsFromAfar(proto->Quality, proto->Class == ITEM_CLASS_QUEST, proto->StartQuest != 0,
                                  proto->Bonding == BIND_QUEST_ITEM, item->IsNotEmptyBag());
}
}  // namespace

void OnMapChanged(Player* bot)
{
    if (!bot || !bot->GetMap() ||
        !Applies(sPlayerbotAIConfig.coaLiveDungeonSellGrey, sRandomPlayerbotMgr.IsRandomBot(bot),
                 bot->GetMap()->IsDungeon()))
        return;

    std::vector<Item*> greys;
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot); Sold(item))
            greys.push_back(item);
    for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
        if (Bag* bag = bot->GetBagByPos(bagSlot))
            for (uint32 slot = 0; slot < bag->GetBagSize(); ++slot)
                if (Item* item = bag->GetItemByPos(slot); Sold(item))
                    greys.push_back(item);

    uint64 copper = 0;
    for (Item* item : greys)
    {
        uint64 const price = uint64(item->GetTemplate()->SellPrice) * item->GetCount();
        CoaEconomy::ItemTrail::Note(bot, item, CoaItemTrailRules::Step::Vendor, price, "dungeon bags");
        copper += price;
        bot->DestroyItem(item->GetBagSlot(), item->GetSlot(), true);
    }
    if (copper)
        bot->ModifyMoney(int32(std::min<uint64>(copper, INT32_MAX)));
}
}  // namespace CoaDungeonBags
