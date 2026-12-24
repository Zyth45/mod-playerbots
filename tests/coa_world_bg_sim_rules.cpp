#include "CoaWorldBgSimRules.h"
#include "CoaEquipPickRules.h"

#include <cassert>
#include <string>

using namespace CoaWorldBgSimRules;

namespace
{
// A piece as the stat weights see it: its item level with its quality, its stats but resilience scored with the weights
// of the spec (Tinker Demolition), its resilience.
struct Scored
{
    float level, stats, resilience;
};
struct Offered
{
    uint32_t honor;
    Scored piece, worn;
};
constexpr float ScoreOf(Scored const& piece, float resilienceWeight)
{
    return piece.level * (piece.stats + piece.resilience * resilienceWeight);
}
}  // namespace

int main()
{
    // As the core: 1.55 honor per level per kill, rounded up, level capped at 80.
    assert(KillsHonor(60, 1.0f) == 93);
    assert(KillsHonor(69, 30.0f) == 3209);
    assert(KillsHonor(90, 1.0f) == 124);

    assert(AllianceWinPct(60, 60) == 50);
    assert(AllianceWinPct(62, 60) == 56);
    assert(AllianceWinPct(70, 55) == 70 && AllianceWinPct(40, 60) == 30);

    // A Warsong win at 60-69: 30 end kills, 3 captures (6), 6 HKs shared by 3.
    uint32_t const win = MatchHonor(69, 30, 6, 6, 3);
    assert(win == KillsHonor(69, 36.0f) + 6 * 107 / 3);
    // A loss gives far less.
    assert(MatchHonor(69, 5, 2, 6, 3) < win / 3);
    assert(MatchHonor(69, 5, 0, 0, 0) == KillsHonor(69, 5.0f));

    assert(ArathiTicks(1600) == 6 && ArathiTicks(259) == 0);
    assert(MatchMinutes(12, 25, 0) == 12 && MatchMinutes(12, 25, 100) == 25 && MatchMinutes(12, 25, 200) == 25 && MatchMinutes(5, 5, 50) == 5);
    assert(EnoughPerSide(5, 10) && !EnoughPerSide(4, 10) && EnoughPerSide(8, 15) && !EnoughPerSide(1, 2));

    // The honor shop ranks the affordable pieces with a gain, the best gain per point of honor first.
    auto yes = [](int) { return true; };
    assert(PickHonorPiece({}, 50000, 3, yes) == -1);
    std::vector<HonorPiece> const shop = {
        { 2500, 12.0f },   // 0: chest
        { 34100, 30.0f },  // 1: epic trinket, dear
        { 1500, 40.0f },   // 2: the best rate, but the bot's judgment will say no (other spec)
        { 2000, 12.0f },   // 3: same gain as 0, cheaper
        { 1000, 0.0f },    // 4: no gain
    };
    std::vector<int> const ranked = RankHonorPieces(shop, 50000);
    assert((ranked == std::vector<int>{ 2, 3, 0, 1 }));
    assert((RankHonorPieces(shop, 2400) == std::vector<int>{ 2, 3 }));
    assert(RankHonorPieces({ { 1000, -3.0f } }, 5000).empty());
    assert((RankHonorPieces({ { 1000, 5.0f }, { 2000, 10.0f } }, 5000) == std::vector<int>{ 1, 0 }));  // same rate: larger gain

    // The bot's judgment (ItemUsage) decides, asked of the best few only: no upgrade, skipped.
    auto notTwo = [](int i) { return i != 2; };
    assert(PickHonorPiece(shop, 50000, 3, notTwo) == 3);
    assert(PickHonorPiece(shop, 1999, 3, notTwo) == -1);
    assert(PickHonorPiece({ { 1500, 25.0f }, { 2000, 3.0f } }, 40000, 3, [](int) { return false; }) == -1);
    uint32_t asked = 0;
    assert(PickHonorPiece(shop, 50000, 2, [&](int) { ++asked; return false; }) == -1 && asked == 2);  // heavy: 2 at most
    assert(PickHonorPiece({ { 34100, 30.0f }, { 2500, 1.0f } }, 40000, 3, [](int i) { return i == 0; }) == 0);

    // Only honor is paid: arena points, a personal rating or an item asked keep the piece off the shop.
    assert(HonorOnlyCost(2500, 0, 0, false));
    assert(!HonorOnlyCost(0, 0, 0, false) && !HonorOnlyCost(2500, 500, 0, false) && !HonorOnlyCost(2500, 0, 1500, false) &&
           !HonorOnlyCost(2500, 0, 0, true));

    // What a player of this side could buy and wear, and nothing else.
    HonorOfferFacts const ok{ true, false, true, true, false, true, true };
    assert(HonorOfferAllowed(ok));
    HonorOfferFacts f = ok; f.vendorOfSide = false; assert(!HonorOfferAllowed(f));   // the other faction's vendor
    f = ok; f.honorRankAsked = true; assert(!HonorOfferAllowed(f));                  // an old honor rank piece
    f = ok; f.canUse = false; assert(!HonorOfferAllowed(f));                         // plate for a mage, race, level
    f = ok; f.reputationOk = false; assert(!HonorOfferAllowed(f));
    f = ok; f.owned = true; assert(!HonorOfferAllowed(f));                           // bought once
    f = ok; f.hasSlot = false; assert(!HonorOfferAllowed(f));
    f = ok; f.canEquip = false; assert(!HonorOfferAllowed(f));                       // a 2nd unique-equipped insignia

    // Never in combat, battleground or arena, never a character with a real-player master.
    assert(MayShopNow(true, true, false, false, false));
    assert(!MayShopNow(false, true, false, false, false) && !MayShopNow(true, false, false, false, false));
    assert(!MayShopNow(true, true, true, false, false) && !MayShopNow(true, true, false, true, false));
    assert(!MayShopNow(true, true, false, false, true));

    // The budget of a visit: ShopPieces at most, stops at the first "nothing worth it", at least one try.
    uint32_t calls = 0;
    assert(BuyUpTo(3, [&]() { ++calls; return true; }) == 3 && calls == 3);
    calls = 0;
    assert(BuyUpTo(3, [&]() { return ++calls < 2; }) == 1 && calls == 2);
    calls = 0;
    assert(BuyUpTo(0, [&]() { ++calls; return true; }) == 1 && calls == 1);

    // Nothing found: looked at again on more honor, a new level, or after the wait.
    assert(!ShopAgain(5000, 60, 1000, 5000, 60, 900, 21600));
    assert(ShopAgain(5001, 60, 1000, 5000, 60, 900, 21600));
    assert(ShopAgain(4000, 60, 1000, 5000, 59, 900, 21600));
    assert(ShopAgain(5000, 60, 900 + 21600, 5000, 60, 900, 21600));

    // The diagnostic line names the first refused fact, in the order of HonorOfferAllowed.
    assert(HonorOfferRefused(ok) == HONOR_OFFER_OK);
    f = ok; f.vendorOfSide = false; f.canUse = false; assert(HonorOfferRefused(f) == HONOR_OFFER_SIDE);
    f = ok; f.honorRankAsked = true; assert(HonorOfferRefused(f) == HONOR_OFFER_RANK);
    f = ok; f.canUse = false; f.owned = true; assert(HonorOfferRefused(f) == HONOR_OFFER_USE);
    f = ok; f.reputationOk = false; assert(HonorOfferRefused(f) == HONOR_OFFER_REPUTATION);
    f = ok; f.owned = true; assert(HonorOfferRefused(f) == HONOR_OFFER_OWNED);
    f = ok; f.hasSlot = false; f.canEquip = false; assert(HonorOfferRefused(f) == HONOR_OFFER_SLOT);
    f = ok; f.canEquip = false; assert(HonorOfferRefused(f) == HONOR_OFFER_EQUIP);
    for (int r = 0; r <= HONOR_OFFER_OK; ++r)  // every refusal has a name, and allowed == refused nothing
        assert(HonorOfferRefusalName(HonorOfferRefusal(r))[0] != '\0');
    assert(std::string(HonorOfferRefusalName(HONOR_OFFER_EQUIP)) == "equip");

    // At most perMinute diagnostic lines a minute, the count starting again the next minute.
    int64_t minute = 0;
    uint32_t written = 0;
    assert(DiagLineAllowed(1000, minute, written, 2) && minute == 1000);
    assert(DiagLineAllowed(1030, minute, written, 2));
    assert(!DiagLineAllowed(1059, minute, written, 2));
    assert(DiagLineAllowed(1060, minute, written, 2) && written == 1);

    // Back from a real battleground: shops within the window only.
    assert(AfterBattlegroundStillDue(1000, 1000, 600));
    assert(AfterBattlegroundStillDue(1000, 1599, 600));
    assert(!AfterBattlegroundStillDue(1000, 1600, 600));

    // The round's queue: skipped as busy last round first, then the highest level, the rest in its order.
    std::vector<ShopQueueEntry> queue = { { 1, 30, false }, { 2, 60, false }, { 3, 45, true }, { 4, 60, false },
                                          { 5, 20, true }, { 6, 45, false } };
    OrderShopQueue(queue);
    uint32_t const order[] = { 3, 5, 2, 4, 6, 1 };
    for (size_t i = 0; i < queue.size(); ++i)
        assert(queue[i].id == order[i]);
    std::vector<ShopQueueEntry> none;
    OrderShopQueue(none);
    assert(none.empty());

    // People: a random bot alone or in a group of bots shops; a group with a player, a player's alt, never.
    assert(PeopleLetShop(true, false, false, false));   // alone
    assert(PeopleLetShop(true, false, true, false));    // group of bots only
    assert(!PeopleLetShop(true, false, true, true));    // group with one human
    assert(!PeopleLetShop(false, true, false, false));  // a player's alt (not a random bot, a master)
    assert(!PeopleLetShop(false, false, false, false)); // not a random bot
    assert(!PeopleLetShop(true, true, false, false));   // a random bot a player took as master

    // ItemUsage: when the 3 best are refused, the 3 next are asked, 9 at most.
    std::vector<HonorPiece> many;
    for (int i = 0; i < 12; ++i)
        many.push_back({ uint32_t(100 + i * 100), 10.0f });  // the cheapest first in gain per point
    int usageAsked = 0;
    assert(PickHonorPiece(many, 50000, 9, [&](int i) { ++usageAsked; return i == 7; }) == 7 && usageAsked == 8);
    usageAsked = 0;
    assert(PickHonorPiece(many, 50000, 9, [&](int i) { ++usageAsked; return i == 10; }) == -1 && usageAsked == 9);

    // A level 60 PvP bot with 37468 honor bought nothing (bench of 24/12). Ranked with the weight of resilience of a PvE
    // bot, twelve pairs of old boots came before its first upgrade, and its judgment, with the PvP weight, was asked
    // about nine. Ranked with the PvP weight, an upgrade is first.
    constexpr Scored boots{ 83, 45.09f, 28 }, gloves{ 82, 85.0f, 0 }, cloak{ 70, 27.72f, 4 };
    std::vector<Offered> const vendor = {
        { 1500, { 75, 53.04f, 26 }, gloves },  // 0: Grunt's Felshroud Gloves, an upgrade
        { 1500, { 75, 50.57f, 26 }, gloves },  // 1: Grunt's Dreadweave Gloves, an upgrade
        { 1000, { 75, 60.63f, 12 }, cloak },   // 2: Challenger's Cloak of Subjugation, an upgrade
        { 300, { 57, 35.91f, 5 }, boots },     { 300, { 57, 35.91f, 5 }, boots }, { 400, { 70, 49.42f, 5 }, boots },
        { 400, { 70, 49.42f, 5 }, boots },     { 300, { 57, 29.49f, 5 }, boots }, { 400, { 70, 45.6f, 5 }, boots },
        { 300, { 57, 24.77f, 5 }, boots },     { 300, { 57, 23.29f, 5 }, boots }, { 400, { 70, 37.25f, 5 }, boots },
        { 400, { 70, 33.13f, 5 }, boots },     { 300, { 43, 18.17f, 5 }, boots }, { 300, { 43, 17.02f, 5 }, boots },
    };
    auto const gains = [&](float weight)
    {
        std::vector<HonorPiece> pieces;
        for (Offered const& offer : vendor)
            pieces.push_back({ offer.honor, ScoreOf(offer.piece, weight) - ScoreOf(offer.worn, weight) });
        return pieces;
    };
    float const pve = CoaEquipPickRules::PVE_RESILIENCE_WEIGHT, pvp = CoaEquipPickRules::PVP_RESILIENCE_WEIGHT;
    auto const usage = [&](int i)  // EquipUpgradeThreshold: 1.1
    { return ScoreOf(vendor[i].piece, pvp) > ScoreOf(vendor[i].worn, pvp) * 1.1f; };
    assert(usage(0) && usage(1) && usage(2) && !usage(3) && !usage(5));
    assert(PickHonorPiece(gains(pve), 37468, 9, usage) == -1);
    std::vector<int> const best = RankHonorPieces(gains(pvp), 37468);
    assert(!best.empty() && usage(best.front()) && PickHonorPiece(gains(pvp), 37468, 9, usage) == best.front());

    // No tap: with the same weights and honor without end, each piece bought beats the one worn, none is bought twice even
    // though what comes off is sold at once, and a bot that wears the best of the shop buys nothing any more.
    Scored worn[3] = { boots, gloves, cloak };
    auto const slotOf = [&](int i) { return i == 2 ? 2 : i < 2 ? 1 : 0; };
    std::vector<int> bought;
    for (int visit = 0; visit < 100; ++visit)
    {
        std::vector<HonorPiece> pieces;
        for (int i = 0; i < int(vendor.size()); ++i)
            pieces.push_back({ vendor[i].honor, ScoreOf(vendor[i].piece, pvp) - ScoreOf(worn[slotOf(i)], pvp) });
        auto const better = [&](int i)
        { return ScoreOf(vendor[i].piece, pvp) > ScoreOf(worn[slotOf(i)], pvp) * 1.1f; };
        int const pick = PickHonorPiece(pieces, 75000, 9, better);
        if (pick < 0)
            continue;
        assert(pieces[pick].gain > 0.0f);
        for (int const before : bought)
            assert(before != pick);
        bought.push_back(pick);
        worn[slotOf(pick)] = vendor[pick].piece;
    }
    assert(bought.size() == 2);  // the gloves and the cloak, on the first two of the hundred visits

    // The reputation shop: blues and epics asking honored or better, for gold only, at an unlimited stock.
    assert(GoldOfferListed(0, 4, 1500000, 0, 270, 6));
    assert(GoldOfferListed(0, 3, 400000, 0, 529, 5));          // a blue at honored
    assert(!GoldOfferListed(2966, 4, 1500000, 0, 270, 6));     // an extended cost (honor, tokens)
    assert(!GoldOfferListed(0, 5, 1500000, 0, 270, 7));        // never a legendary
    assert(!GoldOfferListed(0, 2, 15000, 0, 270, 7));          // a green
    assert(!GoldOfferListed(0, 4, 0, 0, 270, 7));              // free: not a sale
    assert(!GoldOfferListed(0, 4, 1500000, 2, 270, 7));        // a limited stock
    assert(!GoldOfferListed(0, 4, 6000000, 0, 0, 0));          // no reputation asked (Denman's rings, shops, vanity)
    assert(!GoldOfferListed(0, 4, 1500000, 0, 270, 4));        // friendly only
    // The item's level never above the bot's.
    assert(OfferLevelAllowed(60, 60) && OfferLevelAllowed(58, 60));
    assert(!OfferLevelAllowed(61, 60) && !OfferLevelAllowed(70, 60));

    // Gold: at most half its gold, and 100 gold kept (copper).
    uint64_t const g = 10000;
    assert(GoldAffordable(300 * g, 150 * g, 100 * g, 50));    // half, 150 left
    assert(!GoldAffordable(300 * g, 151 * g, 100 * g, 50));   // over half
    assert(!GoldAffordable(240 * g, 120 * g, 130 * g, 50));   // half, but under the floor after
    assert(!GoldAffordable(1000 * g, 600 * g, 100 * g, 50));  // Denman's ring at 600: more than half
    assert(!GoldAffordable(1000 * g, 0, 100 * g, 50));
    assert(GoldAffordable(1000 * g, 600 * g, 100 * g, 100));

    // The pace: one piece per bot in 7 days, 20 a day in all.
    assert(GoldBuyAllowed(1000000, 0, 7, 0, 20));                 // never bought
    assert(!GoldBuyAllowed(1000000, 1000000 - 86400, 7, 0, 20));  // a day ago
    assert(GoldBuyAllowed(1000000, 1000000 - 7 * 86400, 7, 0, 20));
    assert(!GoldBuyAllowed(1000000, 0, 7, 20, 20));               // the day's 20 sold
    return 0;
}
