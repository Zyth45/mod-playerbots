/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA 3.4 (issue: "why did the bow vanish"): one events.jsonl line per step of a bot's bind-on-equip epic, so the
// dashboard shows what became of each find. See CoaItemTrail.h.

#include "CoaItemTrail.h"
#include "CoaFishingGear.h"
#include "CoaFishingHandRules.h"

#include "AuctionHouseMgr.h"
#include "CharacterCache.h"
#include "CoaAuctionHouseBot.h"
#include "CoaEconomyConf.h"
#include "CoaWorldBots.h"
#include "Item.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "RandomPlayerbotMgr.h"
#include "ScriptMgr.h"

#include <algorithm>
#include <atomic>
#include <mutex>

namespace
{
    using CoaItemTrailRules::Step;

    std::atomic<bool> enabled{true};
    std::atomic<uint32> minQuality{3};

    std::mutex wearLock;  // the equip checks and equips come from the map threads
    CoaItemTrailRules::FirstWear firstWear;
    CoaItemTrailRules::WornSlots wornSlots;  // under wearLock

    void LoadSettings()
    {
        enabled = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.ItemTrail.Enable", true);
        minQuality = std::clamp<uint32>(
            CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.ItemTrail.MinQuality", 3), 3, 5);
    }

    bool Followed(ItemTemplate const* proto)
    {
        return enabled && proto && CoaItemTrailRules::Tracked(proto->Quality, proto->Bonding, minQuality);
    }

    bool IsBotPlayer(Player* player)
    {
        PlayerbotAI* ai = player ? GET_PLAYERBOT_AI(player) : nullptr;
        return ai && ai->IsBotAI() && sRandomPlayerbotMgr.IsRandomBot(player);
    }

    // The followed piece of a random bot's auction, else nullptr (the template and the owner, nothing formatted).
    ItemTemplate const* FollowedAuction(AuctionEntry const* auction)
    {
        if (!enabled || !auction)
            return nullptr;
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(auction->item_template);
        if (!Followed(proto) || !sRandomPlayerbotMgr.IsRandomBot(auction->owner.GetCounter()))
            return nullptr;
        return proto;
    }

    void Line(std::string const& bot, Step step, ItemTemplate const* proto, uint64 guid, uint64 copper, char const* by)
    {
        CoaWorld::LogEvent("item", bot, CoaItemTrailRules::Text(step, proto->ItemId, guid, copper, by, proto->Name1,
                                                                 proto->Quality));
    }

    class CoaItemTrailPlayer : public PlayerScript
    {
    public:
        CoaItemTrailPlayer()
            : PlayerScript("CoaItemTrailPlayer", {PLAYERHOOK_ON_LOOT_ITEM, PLAYERHOOK_CAN_EQUIP_ITEM, PLAYERHOOK_ON_EQUIP,
                                                  PLAYERHOOK_ON_UNEQUIP_ITEM})
        {
        }

        void OnPlayerLootItem(Player* player, Item* item, uint32 /*count*/, ObjectGuid /*lootguid*/) override
        {
            CoaEconomy::ItemTrail::Note(player, item, Step::Looted);
        }

        // Arms the first wear (CoaItemTrailRules::FirstWear): never refuses.
        bool OnPlayerCanEquipItem(Player* player, uint8 /*slot*/, uint16& /*dest*/, Item* item, bool /*swap*/,
                                  bool notLoading) override
        {
            if (!enabled || !item || !notLoading)
                return true;
            if (!CoaItemTrailRules::ArmsFirstWear(Followed(item->GetTemplate()), item->IsSoulBound(), notLoading) ||
                !IsBotPlayer(player))
                return true;
            std::lock_guard<std::mutex> guard(wearLock);
            firstWear.Arm(item->GetGUID().GetCounter());
            return true;
        }

        void OnPlayerEquip(Player* player, Item* item, uint8 /*bag*/, uint8 slot, bool /*update*/) override
        {
            if (!enabled || !item || !player || slot >= CoaItemTrailRules::WornSlots::Slots || !IsBotPlayer(player))
                return;
            // A fishing pole is no wear: the weapon it replaces stays recorded, no unworn/equipped back and forth.
            if (CoaFishingHand::TrailSkipsWear(CoaFishingGear::IsFishingPole(item), slot))
                return;
            bool const followed = Followed(item->GetTemplate());
            bool first = false;
            CoaItemTrailRules::WornPiece ended;
            {
                std::lock_guard<std::mutex> guard(wearLock);
                // 3.4 final 8: the followed piece this slot held ends its wear (no hook for a swap).
                ended = wornSlots.Put(player->GetGUID().GetCounter(), slot, item->GetGUID().GetCounter(),
                                      item->GetEntry(), followed);
                // The first wear (not a login, the factory's piece), or a wear again after an "unworn".
                first = followed && (firstWear.Fire(item->GetGUID().GetCounter()) ||
                                     wornSlots.Rewears(item->GetGUID().GetCounter()));
            }
            if (ended.guid)
                if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(ended.entry))
                    Line(player->GetName(), Step::Unworn, proto, ended.guid, 0, nullptr);
            if (first)
                CoaEconomy::ItemTrail::Note(player, item, Step::Equipped);
        }

        // A worn piece moved to an empty bag slot (the core's only unequip hook).
        void OnPlayerUnequip(Player* player, Item* item) override
        {
            if (!enabled || !item || !player || !Followed(item->GetTemplate()) || !IsBotPlayer(player))
                return;
            bool taken = false;
            {
                std::lock_guard<std::mutex> guard(wearLock);
                taken = wornSlots.TakeOff(player->GetGUID().GetCounter(), item->GetGUID().GetCounter());
            }
            if (taken)
                CoaEconomy::ItemTrail::Note(player, item, Step::Unworn);
        }
    };

    class CoaItemTrailAuctions : public AuctionHouseScript
    {
    public:
        CoaItemTrailAuctions()
            : AuctionHouseScript("CoaItemTrailAuctions", {AUCTIONHOUSEHOOK_ON_AUCTION_ADD,
                                                          AUCTIONHOUSEHOOK_ON_AUCTION_SUCCESSFUL,
                                                          AUCTIONHOUSEHOOK_ON_AUCTION_EXPIRE})
        {
        }

        void OnAuctionAdd(AuctionHouseObject* /*ah*/, AuctionEntry* entry) override
        {
            if (entry)
                CoaEconomy::ItemTrail::NoteAuction(entry, Step::Listed, entry->buyout, nullptr);
        }

        void OnAuctionSuccessful(AuctionHouseObject* /*ah*/, AuctionEntry* entry) override
        {
            if (!FollowedAuction(entry))
                return;  // the buyer is looked up for a followed piece only
            uint32 const buyer = entry->bidder.GetCounter();
            char const* kind = CoaItemTrailRules::BuyerKind(auctionbot->IsHouseCharacter(buyer),
                                                            sRandomPlayerbotMgr.IsRandomBot(buyer));
            CoaEconomy::ItemTrail::NoteAuction(entry, Step::Sold, entry->bid, kind);
        }

        void OnAuctionExpire(AuctionHouseObject* /*ah*/, AuctionEntry* entry) override
        {
            if (entry)
                CoaEconomy::ItemTrail::NoteAuction(entry, Step::Expired, 0, nullptr);
        }
    };

    class CoaItemTrailWorld : public WorldScript
    {
    public:
        CoaItemTrailWorld() : WorldScript("CoaItemTrailWorld", {WORLDHOOK_ON_AFTER_CONFIG_LOAD}) { }
        void OnAfterConfigLoad(bool /*reload*/) override { LoadSettings(); }
    };
}

namespace CoaEconomy::ItemTrail
{
void Note(Player* owner, Item* item, Step step, uint64 copper, char const* by)
{
    if (!enabled || !owner || !item)
        return;
    ItemTemplate const* proto = item->GetTemplate();
    if (!Followed(proto) || !IsBotPlayer(owner))
        return;
    Line(owner->GetName(), step, proto, item->GetGUID().GetCounter(), copper, by);
}

void NoteAuction(AuctionEntry const* auction, Step step, uint64 copper, char const* by)
{
    ItemTemplate const* proto = FollowedAuction(auction);
    if (!proto)
        return;
    std::string name;
    if (!sCharacterCache->GetCharacterNameByGuid(auction->owner, name))
        name = "?";
    Line(name, step, proto, auction->item_guid.GetCounter(), copper, by);
}

VendorSale::VendorSale(Player* seller, Item* item)
{
    if (!enabled || !seller || !item || !Followed(item->GetTemplate()) || !IsBotPlayer(seller))
        return;
    bot = seller;
    itemId = item->GetEntry();
    guid = item->GetGUID().GetRawValue();
    moneyBefore = seller->GetMoney();
}

void VendorSale::Done()
{
    if (!bot)
        return;
    uint32 const money = bot->GetMoney();
    if (money <= moneyBefore || bot->GetItemByGuid(ObjectGuid(guid)))
        return;  // refused after the core's hook (owner, refund, gold cap, durability): no sale
    if (ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId))
        Line(bot->GetName(), Step::Vendor, proto, ObjectGuid(guid).GetCounter(), money - moneyBefore, nullptr);
}
}

void AddSC_coa_economy_item_trail()
{
    LoadSettings();
    new CoaItemTrailPlayer();
    new CoaItemTrailAuctions();
    new CoaItemTrailWorld();
}
