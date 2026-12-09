// CoA Economy 3.5 (auction first): the offer book's rules. Build: cl /std:c++17 /EHsc /I src\Ai\Coa\Economy\Craft
#include "CoaReagentMarketRules.h"

#include <cassert>
#include <cstdio>

using namespace CoaReagentMarketRules;

namespace
{
    Offer Make(std::uint32_t auction, std::uint32_t item, std::uint32_t count, std::uint64_t buyout, std::uint32_t owner,
               bool player, std::uint32_t house = 2, std::uint32_t account = 0)
    {
        Offer offer;
        offer.auction = auction;
        offer.house = house;
        offer.item = item;
        offer.count = count;
        offer.buyout = buyout;
        offer.owner = owner;
        offer.ownerAccount = account ? account : owner + 1000;
        offer.player = player;
        return offer;
    }

    Buyer BuyerWith(std::uint64_t maxUnit, std::uint64_t budget = 1000000, std::uint32_t leftover = 20)
    {
        Buyer buyer;
        buyer.guid = 7;
        buyer.account = 1007;
        buyer.maxUnit = maxUnit;
        buyer.budget = budget;
        buyer.maxLeftover = leftover;
        return buyer;
    }
}

int main()
{
    // Prices: rounded up per unit; percents never 0 for a priced item.
    assert(UnitPrice(Make(1, 10, 3, 10, 1, false)) == 4 && UnitPrice(Make(1, 10, 0, 10, 1, false)) == 0);
    assert(Percent(100, 125) == 125 && Percent(1, 50) == 1 && Percent(0, 150) == 0 && Percent(100, 0) == 0);

    // Order: the cheapest first; at the same price, a player's offer before a bot's.
    OfferBook book;
    book.Rebuild({Make(1, 3859, 1, 50, 11, false), Make(2, 3859, 1, 40, 12, false), Make(3, 3859, 1, 40, 13, true),
                  Make(4, 3859, 1, 90, 14, true), Make(5, 2840, 5, 50, 15, true), Make(6, 3859, 1, 10, 16, true, 6)});
    Pick first = book.Peek(2, 3859, 1, BuyerWith(60));
    assert(first.units == 1 && first.takes.size() == 1 && first.takes[0].auction == 3 && first.copper == 40);
    Pick three = book.Peek(2, 3859, 5, BuyerWith(60));
    assert(three.units == 3 && three.copper == 130 && three.takes[1].auction == 2 && three.takes[2].auction == 1);
    // The cap stops the dearer ones (sorted); another house is another book.
    assert(book.Peek(2, 3859, 5, BuyerWith(45)).units == 2 && book.Peek(6, 3859, 5, BuyerWith(45)).units == 1);
    assert(book.Peek(2, 3859, 5, BuyerWith(0)).units == 0 && book.Peek(2, 9999, 5, BuyerWith(60)).units == 0);

    // Never its own offer, nor its account's.
    OfferBook own;
    own.Rebuild({Make(1, 10, 1, 10, 7, false), Make(2, 10, 1, 11, 8, false, 2, 1007), Make(3, 10, 1, 12, 9, true)});
    Pick other = own.Peek(2, 10, 3, BuyerWith(100));
    assert(other.units == 1 && other.takes[0].auction == 3);

    // A stack that would leave too much is skipped; the budget skips a stack it cannot pay.
    OfferBook stacks;
    stacks.Rebuild({Make(1, 20, 20, 200, 1, true), Make(2, 20, 5, 60, 2, true), Make(3, 20, 2, 26, 3, true)});
    Pick small = stacks.Peek(2, 20, 2, BuyerWith(100, 1000000, 2));
    assert(small.units == 2 && small.takes[0].auction == 3 && small.copper == 26);
    Pick whole = stacks.Peek(2, 20, 2, BuyerWith(100, 1000000, 20));  // the cheapest per unit: 20 for 200, 18 left over
    assert(whole.units == 2 && whole.takes[0].auction == 1 && whole.takes[0].used == 2 && whole.takes[0].count == 20);
    assert(stacks.Peek(2, 20, 2, BuyerWith(100, 100, 20)).takes[0].auction == 2);  // 200 is over the budget

    // Reserved: no one else gets it, a rebuild leaves it out while it is pending; settled once, never twice.
    Pick reserved = book.Reserve(2, 3859, 1, BuyerWith(60));
    assert(reserved.takes.size() == 1 && reserved.takes[0].auction == 3 && book.Reserved() == 1);
    assert(book.Peek(2, 3859, 1, BuyerWith(60)).takes[0].auction == 2);
    Pick second = book.Reserve(2, 3859, 1, BuyerWith(60));
    assert(second.takes[0].auction == 2 && book.Reserved() == 2);
    book.Rebuild({Make(1, 3859, 1, 50, 11, false), Make(2, 3859, 1, 40, 12, false), Make(3, 3859, 1, 40, 13, true)});
    assert(book.Offers() == 1 && book.Peek(2, 3859, 3, BuyerWith(60)).takes[0].auction == 1);
    assert(book.Settle(3) && !book.Settle(3));  // the world thread settles auction 3 once
    assert(!book.Settle(1));                    // never reserved: nothing to settle
    // Released (the craft failed): offered again at the next rebuild, and it cannot be settled any more.
    book.Release(second);
    assert(!book.Settle(2));
    book.Rebuild({Make(1, 3859, 1, 50, 11, false), Make(2, 3859, 1, 40, 12, false)});
    assert(book.Offers() == 2 && book.Peek(2, 3859, 1, BuyerWith(60)).takes[0].auction == 2);
    // Two buyers cannot both reserve the last offer.
    OfferBook last;
    last.Rebuild({Make(9, 30, 1, 10, 1, true)});
    assert(last.Reserve(2, 30, 1, BuyerWith(100)).units == 1 && last.Reserve(2, 30, 1, BuyerWith(100)).units == 0);

    // An auction someone bid on is never bought (the house holds the bidder's copper): the cheaper one stays out.
    OfferBook bids;
    Offer bidOn = Make(20, 40, 1, 10, 3, true);
    bidOn.bid = 8;
    bids.Rebuild({bidOn, Make(21, 40, 1, 30, 4, true)});
    assert(bids.Offers() == 1);
    Pick const bidPick = bids.Reserve(2, 40, 1, BuyerWith(100));
    assert(bidPick.units == 1 && bidPick.takes[0].auction == 21 && bidPick.copper == 30);

    std::puts("coa_reagent_market_rules: OK");
    return 0;
}
