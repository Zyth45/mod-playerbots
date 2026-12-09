/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAREAGENTMARKETRULES_H
#define PLAYERBOTS_COAREAGENTMARKETRULES_H

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

// CoA Economy 3.5, "auction first": an artisan short of a reagent buys it at the auction house before a vendor, and
// only then pays for one made from nothing (dearer). The rules, without the game: an offer book built from the house
// on the world thread, read and reserved by the artisans (map threads), settled once on the world thread.
namespace CoaReagentMarketRules
{
struct Offer
{
    std::uint32_t auction = 0;
    std::uint32_t house = 0;
    std::uint32_t item = 0;
    std::uint32_t count = 0;
    std::uint64_t buyout = 0;
    std::uint32_t owner = 0;         // the seller's character (guid counter)
    std::uint32_t ownerAccount = 0;  // the seller's account
    bool player = false;             // a player's offer, not a bot's nor the house's
    std::uint64_t bid = 0;           // someone bid on it: never bought here (the bidder's copper is held by the house)
};

// The price of one, rounded up (a stack of 3 at 10 copper costs 4 each).
inline std::uint64_t UnitPrice(Offer const& offer)
{
    return offer.count ? (offer.buyout + offer.count - 1) / offer.count : 0;
}

// The cheapest first; at the same price a player's offer before a bot's (the user's aim: the farmer sells); then the
// oldest auction.
inline bool Before(Offer const& a, Offer const& b)
{
    std::uint64_t const pa = UnitPrice(a);
    std::uint64_t const pb = UnitPrice(b);
    if (pa != pb)
        return pa < pb;
    if (a.player != b.player)
        return a.player;
    return a.auction < b.auction;
}

// A percent of a price (the cap over the market price, the made-from-nothing price), never 0 for a priced item.
inline std::uint64_t Percent(std::uint64_t price, std::uint32_t percent)
{
    if (!price || !percent)
        return 0;
    return std::max<std::uint64_t>(1, price * percent / 100);
}

// One auction taken: the whole stack is bought; `used` of it is consumed now, the rest is mailed to the buyer.
struct Take
{
    std::uint32_t auction = 0;
    std::uint32_t count = 0;
    std::uint32_t used = 0;
    std::uint64_t buyout = 0;
};

// What the house gives for a need: the auctions, the units used (at most the need) and the copper paid.
struct Pick
{
    std::uint32_t house = 0;
    std::uint32_t item = 0;
    std::vector<Take> takes;
    std::uint32_t units = 0;
    std::uint64_t copper = 0;
};

// Who buys and what it may pay.
struct Buyer
{
    std::uint32_t guid = 0;
    std::uint32_t account = 0;
    std::uint64_t maxUnit = 0;       // the cap per unit (MaxPricePercent of the market price); 0: buys nothing
    std::uint64_t budget = 0;        // the copper it may spend here
    std::uint32_t maxLeftover = 0;   // a stack is skipped when more than this would be left over
};

class OfferBook
{
public:
    // World thread: the house's offers, again. An offer still reserved (bought, not yet settled) is left out.
    void Rebuild(std::vector<Offer> offers)
    {
        book.clear();
        for (Offer const& offer : offers)
            if (offer.count && offer.buyout && !offer.bid && !reserved.count(offer.auction))
                book[{offer.house, offer.item}].push_back(offer);
        for (auto& [key, list] : book)
            std::sort(list.begin(), list.end(), Before);
    }

    // What the buyer would get, nothing reserved (a quote).
    Pick Peek(std::uint32_t house, std::uint32_t item, std::uint32_t need, Buyer const& buyer) const
    {
        std::vector<std::size_t> chosen;
        return Choose(house, item, need, buyer, chosen);
    }

    // The same, reserved: no one else gets these auctions until they are settled or released.
    Pick Reserve(std::uint32_t house, std::uint32_t item, std::uint32_t need, Buyer const& buyer)
    {
        std::vector<std::size_t> chosen;
        Pick const pick = Choose(house, item, need, buyer, chosen);
        if (chosen.empty())
            return pick;
        auto& list = book[{house, item}];
        for (Take const& take : pick.takes)
            reserved.insert(take.auction);
        // Out of the book, highest index first.
        std::sort(chosen.rbegin(), chosen.rend());
        for (std::size_t index : chosen)
            list.erase(list.begin() + std::ptrdiff_t(index));
        return pick;
    }

    // Not bought after all (the craft failed): the auctions may be offered again at the next rebuild.
    void Release(Pick const& pick)
    {
        for (Take const& take : pick.takes)
            reserved.erase(take.auction);
    }

    // World thread: true once for a reserved auction, then never again (no auction is settled twice).
    bool Settle(std::uint32_t auction)
    {
        return reserved.erase(auction) == 1;
    }

    std::size_t Offers() const
    {
        std::size_t n = 0;
        for (auto const& [key, list] : book)
            n += list.size();
        return n;
    }
    std::size_t Reserved() const { return reserved.size(); }

private:
    Pick Choose(std::uint32_t house, std::uint32_t item, std::uint32_t need, Buyer const& buyer,
                std::vector<std::size_t>& chosen) const
    {
        Pick pick;
        pick.house = house;
        pick.item = item;
        if (!need || !buyer.maxUnit)
            return pick;
        auto found = book.find({house, item});
        if (found == book.end())
            return pick;
        std::vector<Offer> const& list = found->second;
        for (std::size_t i = 0; i < list.size() && pick.units < need; ++i)
        {
            Offer const& offer = list[i];
            if (UnitPrice(offer) > buyer.maxUnit)
                break;  // sorted: the rest is dearer
            if (offer.owner == buyer.guid || (buyer.account && offer.ownerAccount == buyer.account))
                continue;  // never its own offer, nor one of its account's
            std::uint32_t const used = std::min(offer.count, need - pick.units);
            if (offer.count - used > buyer.maxLeftover)
                continue;
            if (pick.copper + offer.buyout > buyer.budget)
                continue;
            pick.takes.push_back({offer.auction, offer.count, used, offer.buyout});
            pick.units += used;
            pick.copper += offer.buyout;
            chosen.push_back(i);
        }
        return pick;
    }

    std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<Offer>> book;
    std::set<std::uint32_t> reserved;
};
}

#endif
