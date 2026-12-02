#include "CoaWorldBgSimRules.h"

#include <cassert>
#include <string>

using namespace CoaWorldBgSimRules;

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
    return 0;
}
