/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaKeptGear.h"

#include "CoaMissionMgr.h"
#include "DatabaseEnv.h"
#include "Item.h"
#include "Log.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "RandomPlayerbotMgr.h"

#include <algorithm>
#include <atomic>
#include <iterator>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
struct Kept
{
    ObjectGuid::LowType item;
    uint32 entry;
};
// Owner -> its kept pieces, in the order they were bought. Read on every map thread by the item usage.
std::shared_mutex lock;
std::unordered_map<ObjectGuid::LowType, std::vector<Kept>> all;
std::atomic<bool> any{false};
// Whether the table is there: a query on a missing one stops the server.
std::atomic<bool> stored{false};

bool Active() { return any.load(std::memory_order_relaxed) && sPlayerbotAIConfig.coaGearByContent; }

std::vector<Kept> Of(Player const* bot)
{
    std::shared_lock<std::shared_mutex> guard(lock);
    auto const found = all.find(bot->GetGUID().GetCounter());
    return found != all.end() ? found->second : std::vector<Kept>();
}

// Weapons stay apart by hand: a two-hander is never judged against a dagger.
uint32 GroupOf(ItemTemplate const* proto)
{
    switch (proto->InventoryType)
    {
        case INVTYPE_ROBE:
            return INVTYPE_CHEST;
        case INVTYPE_WEAPONMAINHAND:
            return INVTYPE_WEAPON;
        case INVTYPE_WEAPONOFFHAND:
        case INVTYPE_HOLDABLE:
            return INVTYPE_SHIELD;
        case INVTYPE_RANGEDRIGHT:
        case INVTYPE_THROWN:
            return INVTYPE_RANGED;
        default:
            return proto->InventoryType;
    }
}

uint32 SlotsOf(uint32 group)
{
    return group == INVTYPE_FINGER || group == INVTYPE_TRINKET || group == INVTYPE_WEAPON || group == INVTYPE_2HWEAPON ? 2 : 1;
}

// As ItemUsageValue scores a piece.
void SetUp(StatsWeightCalculator& calculator, bool pvp)
{
    calculator.SetItemSetBonus(false);
    calculator.SetOverflowPenalty(false);
    calculator.SetPvpSpec(pvp);
}

float ScoreOf(StatsWeightCalculator& calculator, Item const* item)
{
    return item ? calculator.CalculateItem(item->GetEntry(), item->GetItemRandomPropertyId()) : 0.0f;
}

Item* Find(Player* bot, Kept const& kept)
{
    Item* item = bot->GetItemByGuid(ObjectGuid::Create<HighGuid::Item>(kept.item));
    return item && item->GetEntry() == kept.entry ? item : nullptr;
}

// Drops the pieces the bot no longer has and those beaten in both profiles.
void Review(Player* bot)
{
    std::vector<Kept> const kept = Of(bot);
    if (kept.empty())
        return;
    StatsWeightCalculator pvp(bot);
    StatsWeightCalculator pve(bot);
    SetUp(pvp, true);
    SetUp(pve, false);
    std::vector<Kept> held;
    std::vector<CoaKeptGearRules::Piece> pieces;
    for (Kept const& entry : kept)
        if (Item const* item = Find(bot, entry))
        {
            held.push_back(entry);
            pieces.push_back({ GroupOf(item->GetTemplate()), ScoreOf(pvp, item), ScoreOf(pve, item) });
        }
    std::vector<bool> const needed = CoaKeptGearRules::Needed(pieces, SlotsOf);
    std::vector<Kept> left;
    for (size_t i = 0; i < held.size(); ++i)
        if (needed[i])
            left.push_back(held[i]);
    if (left.size() == kept.size())
        return;
    std::string gone;
    for (Kept const& entry : kept)
        if (std::none_of(left.begin(), left.end(), [&entry](Kept const& other) { return other.item == entry.item; }))
            gone += (gone.empty() ? "" : ",") + std::to_string(entry.item);
    {
        std::unique_lock<std::shared_mutex> guard(lock);
        if (left.empty())
            all.erase(bot->GetGUID().GetCounter());
        else
            all[bot->GetGUID().GetCounter()] = left;
        any.store(!all.empty(), std::memory_order_relaxed);
    }
    // The owner too: the id of an item gone may be another bot's piece by now.
    PlayerbotsDatabase.Execute("DELETE FROM `playerbots_coa_kept_gear` WHERE `owner` = {} AND `item` IN ({})",
                               bot->GetGUID().GetCounter(), gone);
}
// At start, under the lock: the marks whose piece is gone or changed hands (destroyed, sold, disenchanted, mailed, traded,
// its owner deleted). By item id, 500 at a time. Returns how many went.
uint32 DropOrphans()
{
    std::vector<ObjectGuid::LowType> items;
    for (auto const& [owner, kept] : all)
        for (Kept const& entry : kept)
            items.push_back(entry.item);
    std::unordered_map<ObjectGuid::LowType, std::pair<ObjectGuid::LowType, uint32>> held;  // item -> owner, entry
    for (size_t i = 0; i < items.size(); i += 500)
    {
        std::string ids;
        for (size_t j = i; j < std::min(items.size(), i + 500); ++j)
            ids += (ids.empty() ? "" : ",") + std::to_string(items[j]);
        if (QueryResult result = CharacterDatabase.Query(
                "SELECT `guid`, `owner_guid`, `itemEntry` FROM `item_instance` WHERE `guid` IN ({})", ids))
            do
            {
                Field* fields = result->Fetch();
                held[fields[0].Get<uint32>()] = { fields[1].Get<uint32>(), fields[2].Get<uint32>() };
            } while (result->NextRow());
    }
    std::string gone;
    uint32 count = 0;
    for (auto itr = all.begin(); itr != all.end();)
    {
        ObjectGuid::LowType const owner = itr->first;
        std::erase_if(itr->second, [&](Kept const& kept)
        {
            auto const found = held.find(kept.item);
            if (found != held.end() && found->second.first == owner && found->second.second == kept.entry)
                return false;
            gone += (gone.empty() ? "" : ",") + std::to_string(kept.item);
            ++count;
            return true;
        });
        itr = itr->second.empty() ? all.erase(itr) : std::next(itr);
    }
    if (count)
        PlayerbotsDatabase.Execute("DELETE FROM `playerbots_coa_kept_gear` WHERE `item` IN ({})", gone);
    return count;
}
}  // namespace

void CoaKeptGear::Load()
{
    std::unique_lock<std::shared_mutex> guard(lock);
    all.clear();
    any.store(false, std::memory_order_relaxed);
    stored.store(PlayerbotsDatabase.Query("SELECT 1 FROM information_schema.tables WHERE table_schema = DATABASE() AND "
                                          "table_name = 'playerbots_coa_kept_gear'") != nullptr);
    if (!stored.load())
    {
        LOG_ERROR("server.loading", "Table playerbots_coa_kept_gear is missing (2026_12_24_01_coa_kept_gear.sql not applied): "
                                    "the bots lose the pieces they bought when they change gear");
        return;
    }
    uint32 pieces = 0;
    auto read = [&pieces](QueryResult result)
    {
        do
        {
            Field* fields = result->Fetch();
            all[fields[1].Get<uint32>()].push_back({ fields[0].Get<uint32>(), fields[2].Get<uint32>() });
            ++pieces;
        } while (result->NextRow());
    };
    if (QueryResult result =
            PlayerbotsDatabase.Query("SELECT `item`, `owner`, `entry` FROM `playerbots_coa_kept_gear` ORDER BY `item`"))
    {
        read(result);
        pieces -= DropOrphans();
    }
    // An empty table: the honor pieces bought before it existed, as the dashboard's origins tell them (detail 0,
    // "honor", or "vendor" up to 3.6).
    else if (CharacterDatabase.Query("SELECT 1 FROM information_schema.tables WHERE table_schema = DATABASE() AND "
                                     "table_name = 'coa_item_origin'"))
        if (QueryResult result = CharacterDatabase.Query(
                "SELECT o.`item`, o.`owner`, o.`entry` FROM `coa_item_origin` o JOIN `item_instance` i ON i.`guid` = o.`item` "
                "AND i.`owner_guid` = o.`owner` AND i.`itemEntry` = o.`entry` "
                "WHERE o.`source` IN ('honor', 'vendor') AND o.`detail` = 0 ORDER BY o.`item`"))
        {
            read(result);
            std::string rows;
            uint32 count = 0;
            for (auto const& [owner, kept] : all)
                for (Kept const& entry : kept)
                {
                    rows += (rows.empty() ? "(" : ",(") + std::to_string(entry.item) + "," + std::to_string(owner) + "," +
                            std::to_string(entry.entry) + ")";
                    if (++count % 500 && count != pieces)
                        continue;
                    PlayerbotsDatabase.Execute("REPLACE INTO `playerbots_coa_kept_gear` (`item`, `owner`, `entry`) VALUES {}",
                                               rows);
                    rows.clear();
                }
        }
    any.store(!all.empty(), std::memory_order_relaxed);
    LOG_INFO("server.loading", ">> Loaded {} bought pieces kept by {} bots", pieces, all.size());
}

CoaKeptGear::Buyer::Buyer(Player* bot)
    : _active(stored.load(std::memory_order_relaxed) && sPlayerbotAIConfig.coaGearByContent), _pvp(bot), _pve(bot)
{
    SetUp(_pvp, true);
    SetUp(_pve, false);
    if (!_active)
        return;
    for (Kept const& entry : Of(bot))
        if (Item const* item = Find(bot, entry))
            _kept.push_back({ GroupOf(item->GetTemplate()), ScoreOf(_pvp, item), ScoreOf(_pve, item) });
}

bool CoaKeptGear::Buyer::WouldKeep(ItemTemplate const* proto)
{
    return !_active || CoaKeptGearRules::WouldKeep(
                           _kept, { GroupOf(proto), _pvp.CalculateItem(proto->ItemId), _pve.CalculateItem(proto->ItemId) }, SlotsOf);
}

void CoaKeptGear::Keep(Player* bot, Item* item)
{
    if (!bot || !item || !stored.load(std::memory_order_relaxed))
        return;
    ObjectGuid::LowType const owner = bot->GetGUID().GetCounter();
    ObjectGuid::LowType const guid = item->GetGUID().GetCounter();
    {
        std::unique_lock<std::shared_mutex> guard(lock);
        all[owner].push_back({ guid, item->GetEntry() });
        any.store(true, std::memory_order_relaxed);
    }
    PlayerbotsDatabase.Execute("REPLACE INTO `playerbots_coa_kept_gear` (`item`, `owner`, `entry`) VALUES ({}, {}, {})", guid,
                               owner, item->GetEntry());
    Review(bot);
}

bool CoaKeptGear::IsKept(Item const* item)
{
    if (!item || !Active())
        return false;
    std::shared_lock<std::shared_mutex> guard(lock);
    auto const found = all.find(item->GetOwnerGUID().GetCounter());
    return found != all.end() && std::any_of(found->second.begin(), found->second.end(), [item](Kept const& kept)
                                             { return kept.item == item->GetGUID().GetCounter() && kept.entry == item->GetEntry(); });
}

bool CoaKeptGear::IsKept(Player const* bot, uint32 entry)
{
    if (!bot || !Active())
        return false;
    std::shared_lock<std::shared_mutex> guard(lock);
    auto const found = all.find(bot->GetGUID().GetCounter());
    return found != all.end() && std::any_of(found->second.begin(), found->second.end(),
                                             [entry](Kept const& kept) { return kept.entry == entry; });
}

void CoaKeptGear::PutBack(Player* bot, uint32 itemLevelLimit)
{
    if (!bot || !Active())
        return;
    Review(bot);
    bool const pvp = sRandomPlayerbotMgr.IsSpecPvp(bot->GetGUID().GetCounter(), bot->getClass());
    StatsWeightCalculator calculator(bot);
    SetUp(calculator, pvp);
    std::vector<std::pair<float, Item*>> waiting;
    for (Kept const& kept : Of(bot))
        if (Item* item = Find(bot, kept); item && !item->IsEquipped() &&
                                          CoaKeptGearRules::FitsGroup(item->GetTemplate()->ItemLevel, itemLevelLimit))
            waiting.emplace_back(ScoreOf(calculator, item), item);
    // The best first: of three rings, the two best are worn.
    std::stable_sort(waiting.begin(), waiting.end(), [](auto const& a, auto const& b) { return a.first > b.first; });
    for (auto const& [score, item] : waiting)
    {
        std::vector<uint8> slots;
        std::vector<float> worn;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            // In PvP the factory puts the trinket that breaks a control in the first slot: it stays.
            if (pvp && slot == EQUIPMENT_SLOT_TRINKET1)
                continue;
            uint16 dest = 0;
            if (bot->CanEquipItem(slot, dest, item, true) != EQUIP_ERR_OK || uint8(dest & 255) != slot)
                continue;
            float held = ScoreOf(calculator, bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
            // A two-hander takes the place of both hands.
            if (slot == EQUIPMENT_SLOT_MAINHAND && item->GetTemplate()->InventoryType == INVTYPE_2HWEAPON &&
                !bot->CanTitanGrip())
                held += ScoreOf(calculator, bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND));
            slots.push_back(slot);
            worn.push_back(held);
        }
        if (int const pick = CoaKeptGearRules::SlotToTake(score, worn); pick >= 0)
            CoaMissionMgr::EquipItem(bot, item, slots[pick]);
    }
}

void CoaKeptGear::Forget(ObjectGuid guid)
{
    ObjectGuid::LowType const owner = guid.GetCounter();
    {
        std::unique_lock<std::shared_mutex> guard(lock);
        if (!all.erase(owner))
            return;
        any.store(!all.empty(), std::memory_order_relaxed);
    }
    PlayerbotsDatabase.Execute("DELETE FROM `playerbots_coa_kept_gear` WHERE `owner` = {}", owner);
}
