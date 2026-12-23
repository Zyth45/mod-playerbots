#include "CoaEconomyRules.h"
#include "Ai/Coa/Social/CoaLiveRules.h"

#include <cassert>

using namespace CoaEconomyRules;

int main()
{
    // RpgSell: a vendor when the bags reach the threshold and something can be sold.
    assert(WantsVendor(true, 70, 70, true));
    assert(!WantsVendor(true, 69, 70, true));
    assert(!WantsVendor(true, 90, 70, false));
    assert(!WantsVendor(false, 100, 70, true));

    // 3.4.1, a player's gift: the window opens for a random bot with trading on, out of combat and instances.
    assert(GiftWindowOpens(true, true, false, false));
    assert(!GiftWindowOpens(false, true, false, false));  // not a random bot (an alt, an addclass bot)
    assert(!GiftWindowOpens(true, false, false, false));  // EnableRandomBotTrading = 0
    assert(!GiftWindowOpens(true, true, true, false));    // in combat
    assert(!GiftWindowOpens(true, true, false, true));    // battleground, arena, dungeon, raid
    // Accepted only when the bot gives nothing and gets something.
    assert(GiftTradeAccepted(0, 0, 1, 0) && GiftTradeAccepted(0, 0, 0, 5) && GiftTradeAccepted(0, 0, 6, 100000));
    assert(!GiftTradeAccepted(1, 0, 1, 0));   // an item on the bot's side
    assert(!GiftTradeAccepted(0, 1, 6, 0));   // a copper on the bot's side
    assert(!GiftTradeAccepted(0, 0, 0, 0));   // nothing given
    // 3.4.2: the trade statuses wait outside the engine's queue, 16 at most; the trace line.
    assert(TradeStatusQueued(0) && TradeStatusQueued(15) && !TradeStatusQueued(16) && !TradeStatusQueued(99));
    assert(TradeTraceText(1, true) == "status=1 action=ok" && TradeTraceText(4, false) == "status=4 action=no");
    // One window per player every 10 seconds, whatever the bot.
    {
        GiftPace pace;
        assert(pace.Take(7, 1000) && !pace.Take(7, 1005) && !pace.Take(7, 1009) && pace.Take(7, 1010));
        assert(pace.Take(8, 1010));            // another player: its own pace
        assert(GiftPace().Take(7, 0));        // a clock at 0 still stamps (0 is "never")
        GiftPace zero;
        assert(zero.Take(9, 0) && !zero.Take(9, 5));
        GiftPace many;                         // the table never grows past 4096 players
        for (std::uint64_t i = 0; i < 5000; ++i)
            assert(many.Take(i, 50));
    }

    // 3.4 final 8, the house's buy: a worn bound LQE rare or epic gives way to a lower quality only at 15 % or more.
    assert(WornBoeGuarded(true, true, 4, 2) && WornBoeGuarded(true, true, 3, 2) && WornBoeGuarded(true, true, 4, 3));
    assert(!WornBoeGuarded(true, true, 4, 4) && !WornBoeGuarded(true, true, 3, 4));  // same or better quality: as before
    assert(!WornBoeGuarded(false, true, 4, 2));  // bound when picked up
    assert(!WornBoeGuarded(true, true, 2, 1) && !WornBoeGuarded(true, true, 6, 2));
    assert(!BuyReplacesWorn(true, 5.0f) && !BuyReplacesWorn(true, 14.9f) && BuyReplacesWorn(true, 15.0f));
    assert(BuyReplacesWorn(false, 0.1f));        // not guarded: any gain
    // 3.4 final 8, the green pieces bound when equipped (not bound yet).
    assert(GreenBoe(true, false, 2));
    assert(!GreenBoe(true, true, 2) && !GreenBoe(false, false, 2) && !GreenBoe(true, false, 1) && !GreenBoe(true, false, 3));
    // a) A bag refresh keeps a green one, the protected ones, and still throws the rest away.
    assert(RefreshKeepsBoe(true, false, 2) && RefreshKeepsBoe(true, false, 3) && RefreshKeepsBoe(true, false, 4));
    assert(!RefreshKeepsBoe(true, true, 2));   // bound: worn once, no longer worth the house
    assert(!RefreshKeepsBoe(false, false, 2)); // bound when picked up, or no bond
    assert(!RefreshKeepsBoe(true, false, 1) && !RefreshKeepsBoe(false, false, 0) && !RefreshKeepsBoe(true, false, 6));
    // b) A listing turn: the protected ones, then the green ones, then the rest.
    assert(ListingPasses == 3);
    assert(ListingPass(true, false) == 0 && ListingPass(false, true) == 1 && ListingPass(false, false) == 2);
    assert(ListingPass(false, true) < ListingPass(false, false));
    // c) At a vendor with full bags the green ones go last, only as many as needed to fall under 95 %.
    assert(GreenBoeToVendor(96, 100, 0, 5) == 2);   // 96 used: 2 greens bring it to 94
    assert(GreenBoeToVendor(96, 100, 3, 5) == 0);   // the rest sold already brings it to 93
    assert(GreenBoeToVendor(100, 100, 2, 3) == 3);  // still full after the rest: every green, no more
    assert(GreenBoeToVendor(95, 100, 0, 1) == 1);
    assert(GreenBoeToVendor(94, 100, 0, 4) == 0);   // under 95 % already: none
    assert(GreenBoeToVendor(40, 40, 0, 10) == 3);   // 40 slots: under 95 % means 37 used or fewer (37 * 100 / 40 = 92)
    assert(GreenBoeToVendor(50, 0, 0, 5) == 0 && GreenBoeToVendor(50, 50, 0, 0) == 0);
    // c) and it never reopens the vendor loop: with the house on, a green one is still a vendor's only at 95 %.
    assert(!SellsAtVendor(false, true, true, 94, 2, false) && SellsAtVendor(false, true, true, 95, 2, false));

    // 3.4 fix, the vendor loop: canSell is what the sale would take (SellsAtVendor). Bags at 90 % of auction loot
    // only, with the bots' house on: the vendor takes none of it, so the bot no longer wants a vendor.
    {
        bool const canSell = SellsAtVendor(false, true, true, 90, 1, false) || SellsAtVendor(false, true, true, 90, 3);
        assert(!canSell && !WantsVendor(true, 90, 70, canSell));
        // A protected bind-on-equip piece never makes a vendor wanted, even at 99 %.
        assert(!WantsVendor(true, 99, 70, SellsAtVendor(true, true, true, 99, 4, true)));
        // At 95 % the common auction loot goes to the vendor: wanted again, the bags never stay stuck there.
        assert(WantsVendor(true, 95, 70, SellsAtVendor(false, true, true, 95, 2, false)));
        // Vendor trash is wanted as before.
        assert(WantsVendor(true, 80, 70, SellsAtVendor(true, false, true, 80, 0, false)));
    }
    // A vendor stop that sold nothing holds the next one off for 30 minutes.
    assert(EmptyVendorWaitSeconds == 1800);
    assert(!VendorVisitWaits(0, 5000, EmptyVendorWaitSeconds));     // no such stop
    assert(VendorVisitWaits(1000, 1000, EmptyVendorWaitSeconds));
    assert(VendorVisitWaits(1000, 2799, EmptyVendorWaitSeconds));
    assert(!VendorVisitWaits(1000, 2800, EmptyVendorWaitSeconds));  // 30 min later: wanted again
    assert(!VendorVisitWaits(5000, 1000, EmptyVendorWaitSeconds));  // a clock gone back never holds it
    // A full auctioneer queue: tried again 5 minutes later, whatever the visit cooldown.
    {
        std::uint32_t const cooldown = 45 * 60, now = 100000;
        std::uint32_t const last = QueueFullVisitStamp(now, cooldown, QueueFullRetrySeconds);
        assert(now < last + cooldown && now + QueueFullRetrySeconds - 1 < last + cooldown);
        assert(!(now + QueueFullRetrySeconds < last + cooldown));
        assert(QueueFullVisitStamp(now, 60, QueueFullRetrySeconds) == now);  // cooldown shorter than the retry
        assert(QueueFullVisitStamp(10, cooldown, QueueFullRetrySeconds) == 1);  // never 0
    }

    // Vendor goods always go; auction loot only without BotAuctions, or with bags 95 % full.
    assert(SellsAtVendor(true, false, true, 10));
    assert(SellsAtVendor(false, true, false, 10));
    assert(!SellsAtVendor(false, true, true, 94));
    assert(SellsAtVendor(false, true, true, 95));
    assert(!SellsAtVendor(false, false, false, 100));
    assert(SellsAtVendor(true, true, true, 10, 3));    // a rare recipe left for the vendor by the house: sold, as a vendor good
    assert(!SellsAtVendor(true, true, true, 10, 3, true));  // a protected piece: never
    // A piece the house left: auction loot is sold; a stock material only when idle and beyond the stock.
    assert(SellsLeftPiece(true, true, false, false) && !SellsLeftPiece(false, true, true, false));
    assert(SellsLeftPiece(true, false, true, false) && !SellsLeftPiece(true, false, true, true));
    assert(!SellsLeftPiece(true, false, false, false));  // needed by a quest, or worn since
    {
        LeftPieces pieces(3);
        pieces.Mark(1); pieces.Mark(2); pieces.Mark(3); pieces.Mark(3);
        assert(pieces.Has(1) && pieces.Has(2) && pieces.Has(3) && !pieces.Has(4));
        pieces.Forget(2);
        assert(!pieces.Has(2) && pieces.Has(1));
        pieces.Mark(4);
        assert(pieces.Has(1) && pieces.Has(4));
        pieces.Mark(5);  // full: it starts again
        assert(pieces.Has(5) && !pieces.Has(1) && !pieces.Has(4));
    }
    // 3.4: full bags never send a rare or epic piece of auction loot to the vendor while bots use the house.
    assert(SellsAtVendor(false, true, true, 95, 2));   // a green: still
    assert(!SellsAtVendor(false, true, true, 99, 3));  // a rare: listed instead
    assert(!SellsAtVendor(false, true, true, 100, 4)); // an epic
    assert(SellsAtVendor(false, true, false, 10, 4));  // no BotAuctions: the vendor, as before
    assert(SellsAtVendor(true, false, true, 10, 4));   // a vendor good (a soulbound epic it wore): the vendor
    // 3.4, the user's rule: a rare or epic bound when equipped, not bound yet, never goes to a vendor.
    assert(ProtectedBoe(true, false, 4) && ProtectedBoe(true, false, 3));
    assert(!ProtectedBoe(true, false, 2));                  // a green: as before
    assert(!ProtectedBoe(true, true, 4));                   // worn once, bound: a vendor good
    assert(!ProtectedBoe(false, false, 4));                 // bound when picked up: disenchanted or sold
    assert(!ProtectedBoe(true, false, 6) && !ProtectedBoe(true, false, 7));  // collection, heirloom
    assert(!SellsAtVendor(false, true, true, 100, 4, true));   // bots use the house: never, bags full or not
    assert(!SellsAtVendor(true, false, true, 100, 4, true));   // whatever its usage
    assert(SellsAtVendor(false, true, false, 70, 4, true));    // without BotAuctions the vendor is its only way out
    // The listing turn: protected pieces first, 4 on top of the places; the rest within the places.
    assert(TakesListingPlace(true, 0, 2, 2) && TakesListingPlace(true, 3, 2, 2) && !TakesListingPlace(true, 4, 0, 2));
    assert(TakesListingPlace(false, 4, 1, 2) && !TakesListingPlace(false, 0, 2, 2));
    assert(SellsAtVendor(false, true, false, 100, 4, false));

    // What a bot may list: no ammunition (Doomshot, quivers), no vendor good, no later expansion item
    // (Netherweave Bandage 21990: required level 58, item level 64), a consumable only when crafted.
    assert(IsAmmo(6) && IsAmmo(11) && !IsAmmo(2) && !IsAmmo(0));
    assert(!BotMayList(6, false, true, false));    // Doomshot, from a vendor
    assert(!BotMayList(6, true, false, false));    // even crafted ammunition
    assert(!BotMayList(11, false, false, false));  // a quiver
    assert(!BotMayList(0, false, false, false));   // a looted potion: the bot keeps it
    assert(BotMayList(0, true, false, false));     // a potion its artisan made
    assert(!BotMayList(7, false, true, false));    // a vendor reagent, resold
    assert(!BotMayList(0, true, false, true));     // Netherweave Bandage, crafted
    assert(BotMayList(4, false, false, false));    // looted armor
    assert(BotMayList(7, false, false, false));    // looted cloth

    // A vendor with a few Silk Cloth does not make it a vendor good; one that sells a reagent at will does.
    assert(!VendorGood(7, false, true, false) && VendorGood(7, false, true, true) && !VendorGood(7, false, false, false));
    assert(VendorGood(4, false, true, false));     // looted armor some vendor sells: as before
    assert(!VendorGood(0, true, true, false) && VendorGood(0, true, true, true));  // a craft: as before
    assert(IsLaterExpansion(21990, 58, 64, false));
    assert(!IsLaterExpansion(21990, 58, 64, true));
    assert(!IsLaterExpansion(20000, 60, 70, false)); // out of the later expansions' id range
    assert(!IsLaterExpansion(21500, 50, 50, false)); // low requirements: kept

    // Clickable links: a profession rank (spell) and a recipe (trade skill).
    assert(SpellChatLink(3910, "Tailoring", false) == "|cff71d5ff|Hspell:3910|h[Tailoring]|h|r");
    assert(SpellChatLink(3914, "Brown Linen Vest", true) == "|cffffd000|Henchant:3914|h[Brown Linen Vest]|h|r");

    // A line with %recipe is only said when the bot has a recipe to put in it (IA MIND's 3_0_07 lines).
    {
        std::map<std::string, std::string> values{{"item", "[Brown Linen Vest]"}, {"profession", "[Tailoring]"}};
        std::string out;
        assert(!CoaLive::Fill("LFW %profession, %recipe and more", values, out));
        values["recipe"] = "";
        assert(!CoaLive::Fill("LFW %profession, %recipe and more", values, out));
        values["recipe"] = "[Brown Linen Vest]";
        assert(CoaLive::Fill("LFW %profession, %recipe and more", values, out) && out == "LFW [Tailoring], [Brown Linen Vest] and more");
    }

    // A bot listing: 85 % (impatient) to 105 % (patient) of the reference, times the stack.
    assert(BotListingPrice(1000, 0.0f, 1) == 850);
    assert(BotListingPrice(1000, 1.0f, 1) == 1050);
    assert(BotListingPrice(1000, 1.0f, 20) == 21000);
    assert(BotListingPrice(0, 0.5f, 1) == 1);
    // The house walked from anywhere: every auction once, from the place drawn, and a stop is a stop.
    {
        std::map<std::uint32_t, int> const house = {{10, 0}, {20, 1}, {35, 2}, {50, 3}};
        auto const walk = [&](std::uint32_t from, std::size_t most)
        {
            std::vector<int> seen;
            WalkFrom(house, from, [&](int v) { seen.push_back(v); return seen.size() < most; });
            return seen;
        };
        assert((walk(0, 9) == std::vector<int>{0, 1, 2, 3}));
        assert((walk(21, 9) == std::vector<int>{2, 3, 0, 1}));
        assert((walk(50, 9) == std::vector<int>{3, 0, 1, 2}));
        assert((walk(99, 9) == std::vector<int>{0, 1, 2, 3}));
        assert((walk(35, 2) == std::vector<int>{2, 3}));
        assert((walk(35, 3) == std::vector<int>{2, 3, 0}));
        WalkFrom(std::map<std::uint32_t, int>{}, 5, [](int) { assert(false); return true; });
    }
    // At the auctioneer, never under what a vendor pays, bid included; a normal price is not touched.
    {
        AskedPrice const fallen = AskAboveVendor(1, 780, 1000000);
        assert(fallen.buyout == 780 && fallen.bid == 780);
        AskedPrice const close = AskAboveVendor(1000, 900, 1000000);
        assert(close.buyout == 1000 && close.bid == 900);
        AskedPrice const normal = AskAboveVendor(1000, 200, 1000000);
        assert(normal.buyout == 1000 && normal.bid == 750);
        AskedPrice const least = AskAboveVendor(1, 0, 1000000);
        assert(least.buyout == 1 && least.bid == 1);
        AskedPrice const capped = AskAboveVendor(5000, 9000, 4000);
        assert(capped.buyout == 4000 && capped.bid == 4000);
    }

    // From afar: the longest waiting first, a spare when one is gone, never more than the pass serves.
    {
        auto const served = [](std::vector<RemoteTurn> turns, std::uint32_t most, std::vector<std::uint64_t> const& gone)
        {
            RemotePass pass;
            assert(pass.Done());
            pass.Start(std::move(turns), most);
            std::vector<std::uint64_t> order;
            for (int guard = 0; !pass.Done(); ++guard)
            {
                assert(guard < 100);
                std::size_t const before = order.size();
                bool const one = pass.ServeOne([&](std::uint64_t guid)
                {
                    if (std::find(gone.begin(), gone.end(), guid) != gone.end())
                        return false;
                    order.push_back(guid);
                    return true;
                });
                assert(order.size() == before + (one ? 1 : 0));  // one bot per world update, or nobody left
            }
            return order;
        };
        std::vector<RemoteTurn> const turns = {{50, 1}, {10, 2}, {40, 3}, {20, 4}, {30, 5}, {20, 6}};
        assert((served(turns, 9, {}) == std::vector<std::uint64_t>{2, 4, 6, 5, 3, 1}));
        assert((served(turns, 2, {}) == std::vector<std::uint64_t>{2, 4}));
        assert((served(turns, 2, {2}) == std::vector<std::uint64_t>{4, 6}));
        assert((served(turns, 2, {2, 4, 6, 5}).empty()));  // the spares gone too: the pass ends
        assert(served({}, 5, {}).empty() && served(turns, 0, {}).empty());

        // More turns than a pass serves: every bot is reached, none waits for ever.
        std::map<std::uint64_t, std::uint32_t> due, times;
        for (std::uint64_t guid = 1; guid <= 300; ++guid)
            due[guid] = 0;
        for (std::uint32_t now = 1; now <= 100; ++now)
        {
            std::vector<RemoteTurn> waiting;
            for (auto const& [guid, when] : due)
                if (now >= when)
                    waiting.push_back({when, guid});
            for (std::uint64_t guid : served(waiting, 10, {}))
            {
                due[guid] = now + 5;
                ++times[guid];
            }
        }
        assert(times.size() == 300);
        for (auto const& [guid, count] : times)
            assert(count >= 3 && count <= 4);
    }
    // What a random bot sells is not archived; anyone else's is, whatever the setting.
    assert(!ArchivesItems(false, true) && ArchivesItems(true, true) && ArchivesItems(false, false) && ArchivesItems(true, false));

    // Budget: 30 % of its gold, down to 9 % for the most thrifty.
    assert(BotBudget(100000, 30, 0.0f) == 30000);
    assert(BotBudget(100000, 30, 1.0f) == 9000);
    assert(BotBudget(0, 30, 0.0f) == 0);

    // Artisans: at least 20 % over the materials, and never a loss.
    assert(IsProfitable(1200, 1000, 20));
    assert(!IsProfitable(1199, 1000, 20));
    assert(!IsProfitable(1000, 1000, 0));
    assert(IsProfitable(100, 0, 20));

    // An order price: market value, never under materials + 15 %, x 0.95 .. 1.10 with patience.
    assert(CraftQuote(5000, 1000, 15, 0.0f) == 4750);
    assert(CraftQuote(1000, 1000, 15, 0.0f) == 1092);
    std::uint64_t const patientQuote = CraftQuote(1000, 1000, 15, 1.0f);  // 1150 x 1.10, floating point
    assert(patientQuote >= 1264 && patientQuote <= 1265);
    // 3.2: a bot goes to buy with a budget of level x 500 copper, once an hour.
    assert(WantsToShop(10000, 20, 500));
    assert(!WantsToShop(9999, 20, 500));
    assert(!WantsToShop(0, 1, 0));
    assert(WantsToShop(1, 1, 0));
    assert(ShopThreshold(20, 200) == 4000);
    assert(ShopThreshold(5, 200) == 1000);
    assert(ShopDue(100, 0, 3600));
    // 3.2: a trade goal outlives the wander, for a while.
    assert(KeepsTradeGoal(true, false, 60000));
    assert(!KeepsTradeGoal(true, true, 60000));            // there already
    assert(!KeepsTradeGoal(false, false, 60000));          // any other NPC
    assert(!KeepsTradeGoal(true, false, KEEP_TRADE_GOAL_MS));  // long enough
    assert(!ShopDue(3000, 100, 3600));
    assert(ShopDue(3700, 100, 3600));
    // 3.2: from afar, only what beats the vendor after the cut (5 %).
    assert(RemoteSellBeatsVendor(1000, 5, 900));
    assert(!RemoteSellBeatsVendor(1000, 5, 950));
    assert(!RemoteSellBeatsVendor(1000, 200, 0));
    assert(FirstRemoteTurn(100, 0.0f, 3600) == 100);
    assert(FirstRemoteTurn(100, 0.5f, 3600) == 1900);
    assert(FirstRemoteTurn(100, 1.0f, 3600) < 3700);
    return 0;
}
