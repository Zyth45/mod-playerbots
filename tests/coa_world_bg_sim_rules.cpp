#include "CoaWorldBgSimRules.h"

#include <cassert>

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

    // The honor shop: only an upgrade the bot can afford, the best gain per point of honor first, the larger gain on a tie.
    assert(PickHonorPiece({}, 50000) == -1);
    std::vector<HonorPiece> const shop = {
        { 2500, true, 12.0f },   // chest, upgrade
        { 34100, true, 30.0f },  // epic trinket, upgrade, dear
        { 1500, false, 40.0f },  // the bot's judgment says no (other spec): never
        { 2000, true, 12.0f },   // same gain, cheaper
        { 1000, true, 0.0f },    // no gain
    };
    assert(PickHonorPiece(shop, 50000) == 3);  // 12 for 2 000 before 30 for 34 100
    assert(PickHonorPiece(shop, 30000) == 3);
    assert(PickHonorPiece(shop, 2400) == 3 && PickHonorPiece(shop, 2600) == 3);
    assert(PickHonorPiece({ { 34100, true, 30.0f }, { 2500, true, 1.0f } }, 40000) == 0);  // the epic, when it is worth it
    assert(PickHonorPiece({ { 1000, true, 5.0f }, { 2000, true, 10.0f } }, 5000) == 1);    // same rate: the larger gain
    assert(PickHonorPiece(shop, 1999) == -1);
    assert(PickHonorPiece({ { 1000, true, -3.0f } }, 5000) == -1);

    // Only honor is paid: arena points, a personal rating or an item asked keep the piece off the shop.
    assert(HonorOnlyCost(2500, 0, 0, false));
    assert(!HonorOnlyCost(0, 0, 0, false) && !HonorOnlyCost(2500, 500, 0, false) && !HonorOnlyCost(2500, 0, 1500, false) &&
           !HonorOnlyCost(2500, 0, 0, true));

    // What a player of this side could buy, and nothing else.
    HonorOfferFacts const ok{ true, false, true, true, false, true };
    assert(HonorOfferAllowed(ok));
    HonorOfferFacts f = ok; f.vendorOfSide = false; assert(!HonorOfferAllowed(f));   // the other faction's vendor
    f = ok; f.honorRankAsked = true; assert(!HonorOfferAllowed(f));                  // an old honor rank piece
    f = ok; f.canUse = false; assert(!HonorOfferAllowed(f));                         // plate for a mage, race, level
    f = ok; f.reputationOk = false; assert(!HonorOfferAllowed(f));
    f = ok; f.owned = true; assert(!HonorOfferAllowed(f));                           // unique: bought once
    f = ok; f.hasSlot = false; assert(!HonorOfferAllowed(f));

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

    // No upgrade: skipped even when it is the only piece and affordable.
    assert(PickHonorPiece({ { 1500, false, 25.0f }, { 2000, false, 3.0f } }, 40000) == -1);
    return 0;
}
