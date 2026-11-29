/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA 3.5 (issue: "why did the bow vanish"): one events.jsonl line per step of a bot's bind-on-equip epic, so the
// dashboard shows what became of each find. See CoaItemTrail.h.

#include "CoaItemTrail.h"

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

#include <atomic>

namespace
{
    using CoaItemTrailRules::Step;

    std::atomic<bool> enabled{true};
    std::atomic<uint32> minQuality{4};

    void LoadSettings()
    {
        enabled = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.ItemTrail.Enable", true);
        minQuality = CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.ItemTrail.MinQuality", 4);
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

    void Line(std::string const& bot, Step step, ItemTemplate const* proto, uint64 guid, uint64 copper, char const* by)
    {
        CoaWorld::LogEvent("item", bot, CoaItemTrailRules::Text(step, proto->ItemId, guid, copper, by, proto->Name1));
    }

    class CoaItemTrailPlayer : public PlayerScript
    {
    public:
        CoaItemTrailPlayer()
            : PlayerScript("CoaItemTrailPlayer", {PLAYERHOOK_ON_LOOT_ITEM, PLAYERHOOK_ON_EQUIP, PLAYERHOOK_CAN_SELL_ITEM})
        {
        }

        void OnPlayerLootItem(Player* player, Item* item, uint32 /*count*/, ObjectGuid /*lootguid*/) override
        {
            CoaEconomy::ItemTrail::Note(player, item, Step::Looted);
        }

        void OnPlayerEquip(Player* player, Item* item, uint8 /*bag*/, uint8 /*slot*/, bool /*update*/) override
        {
            CoaEconomy::ItemTrail::Note(player, item, Step::Equipped);
        }

        bool OnPlayerCanSellItem(Player* player, Item* item, Creature* /*creature*/) override
        {
            if (item && item->GetTemplate())
                CoaEconomy::ItemTrail::Note(player, item, Step::Vendor,
                                            uint64(item->GetTemplate()->SellPrice) * item->GetCount());
            return true;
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
            if (!entry)
                return;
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
    if (!enabled || !auction)
        return;
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(auction->item_template);
    if (!Followed(proto) || !sRandomPlayerbotMgr.IsRandomBot(auction->owner.GetCounter()))
        return;
    std::string name;
    if (!sCharacterCache->GetCharacterNameByGuid(auction->owner, name))
        name = "?";
    Line(name, step, proto, auction->item_guid.GetCounter(), copper, by);
}
}

void AddSC_coa_economy_item_trail()
{
    LoadSettings();
    new CoaItemTrailPlayer();
    new CoaItemTrailAuctions();
    new CoaItemTrailWorld();
}
