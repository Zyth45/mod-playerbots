/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaReagentMarket.h"

#include "AuctionHouseMgr.h"
#include "CharacterCache.h"
#include "CoaEconomyConf.h"
#include "CoaAuctionHouseBot.h"
#include "DatabaseEnv.h"
#include "Item.h"
#include "Log.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "RandomPlayerbotMgr.h"
#include "ScriptMgr.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "World.h"
#include "WorldSession.h"

#include <algorithm>
#include <atomic>
#include <iterator>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace CoaEconomy::ReagentMarket
{
namespace
{
    namespace Rules = CoaReagentMarketRules;

    std::atomic<bool> enabled{false};
    std::atomic<uint32> maxPricePercent{125};
    std::atomic<uint32> fallbackPercent{150};
    std::atomic<uint32> maxLeftover{20};
    bool settling = false;  // world thread: an artisan's purchase is being settled (its hooks are running)
    uint32 refreshMs = 60 * IN_MILLISECONDS;
    uint32 settlePerUpdate = 200;

    // The book and the purchases waiting for the world thread, under one lock (map threads reserve, the world settles).
    struct Pending
    {
        ObjectGuid buyer;
        Pick pick;
    };
    std::mutex lock;
    Rules::OfferBook book;
    std::vector<Pending> pending;

    // The items some recipe uses (built once, on the world thread): only their offers go in the book.
    std::once_flag reagentsBuilt;
    std::unordered_set<uint32> reagents;

    void BuildReagents()
    {
        for (uint32 id = 0; id < sSpellMgr->GetSpellInfoStoreSize(); ++id)
        {
            SpellInfo const* spell = sSpellMgr->GetSpellInfo(id);
            if (!spell)
                continue;
            for (uint8 i = 0; i < MAX_SPELL_REAGENTS; ++i)
                if (spell->Reagent[i] > 0 && spell->ReagentCount[i])
                    reagents.insert(uint32(spell->Reagent[i]));
        }
    }

    // The bot's auction house, as the core picks it (both sides share the neutral one when the realm allows it).
    uint32 HouseOf(Player* bot)
    {
        if (sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_AUCTION))
            return uint32(AuctionHouseId::Neutral);
        return uint32(bot->GetTeamId() == TEAM_ALLIANCE ? AuctionHouseId::Alliance : AuctionHouseId::Horde);
    }

    Rules::Buyer BuyerOf(Player* bot, uint64 budget, uint64 marketUnit)
    {
        Rules::Buyer buyer;
        buyer.guid = bot->GetGUID().GetCounter();
        buyer.account = bot->GetSession() ? bot->GetSession()->GetAccountId() : 0;
        buyer.maxUnit = Rules::Percent(marketUnit, maxPricePercent);
        buyer.budget = budget;
        buyer.maxLeftover = maxLeftover;
        return buyer;
    }

    // World thread: the offers of the three houses for the reagents, the house's own and the bots' marked apart from
    // the players'.
    void Rebuild()
    {
        std::call_once(reagentsBuilt, BuildReagents);
        std::vector<Rules::Offer> offers;
        std::unordered_map<uint32, std::pair<uint32, bool>> owners;  // guid -> (account, a player)
        for (AuctionHouseId house : {AuctionHouseId::Alliance, AuctionHouseId::Horde, AuctionHouseId::Neutral})
        {
            AuctionHouseObject* ah = sAuctionMgr->GetAuctionsMapByHouseId(house);
            if (!ah)
                continue;
            for (auto const& [id, auction] : ah->GetAuctions())
            {
                if (!auction || !auction->buyout || !auction->itemCount || !reagents.count(auction->item_template))
                    continue;
                uint32 const owner = auction->owner.GetCounter();
                auto known = owners.find(owner);
                if (known == owners.end())
                {
                    uint32 const account = owner ? sCharacterCache->GetCharacterAccountIdByGuid(auction->owner) : 0;
                    // A player: neither the house nor a random bot (a logged-out one is known by its account).
                    bool const player = owner && !auctionbot->IsHouseCharacter(owner) &&
                                        !sRandomPlayerbotMgr.IsRandomBot(owner) &&
                                        !(account && sPlayerbotAIConfig.IsInRandomAccountList(account));
                    known = owners.emplace(owner, std::make_pair(account, player)).first;
                }
                Rules::Offer offer;
                offer.auction = auction->Id;
                offer.house = uint32(house);
                offer.item = auction->item_template;
                offer.count = auction->itemCount;
                offer.buyout = auction->buyout;
                offer.owner = owner;
                offer.ownerAccount = known->second.first;
                offer.player = known->second.second;
                offer.bid = auction->bidder ? std::max<uint64>(auction->bid, 1) : auction->bid;
                offers.push_back(offer);
            }
        }
        std::lock_guard<std::mutex> guard(lock);
        book.Rebuild(std::move(offers));
    }

    // A reserved auction that cannot be had any more: the artisan paid for a reagent made from nothing.
    void Lost(Rules::Take const& take, uint32 item)
    {
        Count::Gone(nullptr, take.buyout);
        Count::Made(item, take.used);
    }

    // World thread: one purchase. Each auction is settled at most once (the book says so before anything is done).
    void Settle(Pending const& purchase)
    {
        AuctionHouseObject* ah = sAuctionMgr->GetAuctionsMapByHouseId(AuctionHouseId(purchase.pick.house));
        for (Rules::Take const& take : purchase.pick.takes)
        {
            {
                std::lock_guard<std::mutex> guard(lock);
                if (!book.Settle(take.auction))
                    continue;
            }
            AuctionEntry* auction = ah ? ah->GetAuction(take.auction) : nullptr;
            Item* item = auction ? sAuctionMgr->GetAItem(auction->item_guid) : nullptr;
            // Someone bid on it since the book was read: left to the bidder (the house holds the bidder's copper).
            if (!auction || !item || auction->item_template != purchase.pick.item || auction->itemCount != take.count ||
                auction->buyout != take.buyout || item->GetCount() != take.count || auction->bidder || auction->bid)
            {
                Lost(take, purchase.pick.item);
                continue;
            }

            CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
            auction->bidder = purchase.buyer;
            auction->bid = auction->buyout;
            Count::Moved(auction->item_template, take.count, auction->bid);
            // As the core's buyout (AuctionHouseHandler): the seller's "sale pending" mail, then the money less the
            // house's cut (the ledger's hook counts the cut, or the house's whole sale), then the sale's hook (sales
            // counted, item trail, chatter...). The market's prices do not learn from it (Settling()): the artisans buy
            // under a cap over the market price, learning from them would raise it with every purchase.
            sAuctionMgr->SendAuctionSalePendingMail(auction, trans);
            sAuctionMgr->SendAuctionSuccessfulMail(auction, trans);
            settling = true;
            sScriptMgr->OnAuctionSuccessful(ah, auction);
            settling = false;
            if (take.used < take.count)
            {
                // What the craft did not use goes to the artisan by the usual mail.
                item->SetCount(take.count - take.used);
                item->FSetState(ITEM_CHANGED);
                item->SaveToDB(trans);
                sAuctionMgr->SendAuctionWonMail(auction, trans);
                sAuctionMgr->RemoveAItem(auction->item_guid);
            }
            else
                sAuctionMgr->RemoveAItem(auction->item_guid, true, &trans);  // used up: the item is gone
            auction->DeleteFromDB(trans);
            ah->RemoveAuction(auction);
            CharacterDatabase.CommitTransaction(trans);
        }
    }

    void LoadSettings()
    {
        enabled = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.Artisans.AuctionFirst.Enable", true);
        maxPricePercent = std::clamp<uint32>(
            CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.Artisans.AuctionFirst.MaxPricePercent", 125), 1, 1000);
        fallbackPercent = std::clamp<uint32>(
            CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.Artisans.AuctionFirst.FallbackPricePercent", 150), 100, 1000);
        maxLeftover = std::min<uint32>(
            CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.Artisans.AuctionFirst.MaxStackLeftover", 20), 1000);
        refreshMs = std::clamp<uint32>(
            CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.Artisans.AuctionFirst.RefreshSeconds", 60), 5, 3600) *
            IN_MILLISECONDS;
    }

    class CoaReagentMarketWorld : public WorldScript
    {
    public:
        CoaReagentMarketWorld()
            : WorldScript("CoaReagentMarketWorld", {WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_UPDATE})
        {
        }

        void OnAfterConfigLoad(bool /*reload*/) override { LoadSettings(); }

        void OnUpdate(uint32 diff) override
        {
            // The purchases first (even just turned off: they were paid), a bounded number per update.
            std::vector<Pending> todo;
            {
                std::lock_guard<std::mutex> guard(lock);
                std::size_t const n = std::min<std::size_t>(pending.size(), settlePerUpdate);
                todo.assign(std::make_move_iterator(pending.begin()), std::make_move_iterator(pending.begin() + n));
                pending.erase(pending.begin(), pending.begin() + n);
            }
            for (Pending const& purchase : todo)
                Settle(purchase);

            if (!enabled)
                return;
            sinceRefresh += diff;
            if (sinceRefresh < refreshMs && built)
                return;
            sinceRefresh = 0;
            built = true;
            Rebuild();
        }

    private:
        uint32 sinceRefresh = 0;
        bool built = false;
    };
}

bool Enabled()
{
    return enabled;
}

bool Settling()
{
    return settling;
}

uint32 FallbackPercent()
{
    return fallbackPercent;
}

Pick Peek(Player* bot, uint32 item, uint32 need, uint64 budget, uint64 marketUnit)
{
    if (!enabled || !bot || !item || !need)
        return {};
    std::lock_guard<std::mutex> guard(lock);
    return book.Peek(HouseOf(bot), item, need, BuyerOf(bot, budget, marketUnit));
}

Pick Reserve(Player* bot, uint32 item, uint32 need, uint64 budget, uint64 marketUnit)
{
    if (!enabled || !bot || !item || !need)
        return {};
    std::lock_guard<std::mutex> guard(lock);
    return book.Reserve(HouseOf(bot), item, need, BuyerOf(bot, budget, marketUnit));
}

void Release(Pick const& pick)
{
    if (pick.takes.empty())
        return;
    std::lock_guard<std::mutex> guard(lock);
    book.Release(pick);
}

void Commit(Player* bot, Pick const& pick)
{
    if (!bot || pick.takes.empty())
        return;
    std::lock_guard<std::mutex> guard(lock);
    pending.push_back({bot->GetGUID(), pick});
}
}

void AddSC_coa_economy_reagent_market()
{
    new CoaEconomy::ReagentMarket::CoaReagentMarketWorld();
}
