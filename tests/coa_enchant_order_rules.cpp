// CoA 3.3.1: the enchantment orders' pure rules (CoaEnchantOrderRules.h).
#include "CoaEnchantOrderRules.h"

#include <cassert>
#include <cstdio>

using namespace CoaEnchantOrderRules;

int main()
{
    // Who orders.
    assert(Orders(20, 20, false));
    assert(!Orders(19, 20, false));
    assert(!Orders(60, 20, true));  // an enchanter enchants for itself

    // A level 60 bot orders twice as often.
    assert(IntervalSeconds(59, 8, 60) == 8 * 3600);
    assert(IntervalSeconds(60, 8, 60) == 4 * 3600);
    assert(IntervalSeconds(30, 0, 60) == 3600);  // never 0

    // Pieces: epic before rare before green; greens only close to the level (3.5.3: at 60 too).
    uint32_t const epic = PieceRank(QualityEpic, 66, 60);
    uint32_t const rare = PieceRank(QualityRare, 70, 60);
    uint32_t const green = PieceRank(QualityUncommon, 62, 60);
    assert(epic > rare && rare > green && green > 0);   // a green at 60 is enchanted, after the rare and epic pieces
    assert(PieceRank(QualityUncommon, 55, 60) > 0);      // close to the cap
    assert(PieceRank(QualityUncommon, 54, 60) == 0);     // a levelling green: replaced soon
    assert(PieceRank(QualityUncommon, 28, 30) > 0);      // close to its level
    assert(PieceRank(QualityUncommon, 20, 30) == 0);     // far below it
    assert(PieceRank(1, 60, 60) == 0);                    // white: never
    assert(PieceRank(QualityEpic, 70, 60) > PieceRank(QualityEpic, 66, 60));

    // Fee: a share of the reagents, at least a floor per level.
    assert(Fee(100000, 20, 60, 50) == 20000);
    assert(Fee(1000, 20, 60, 50) == 3000);

    // 3.3.2: why nothing was put on.
    assert(Failure(true, false, true) == Outcome::NoGold);
    assert(Failure(false, true, true) == Outcome::NoEnchanter);   // an enchantment fits: the enchanter was missing
    assert(Failure(false, false, true) == Outcome::NoSlot);       // nothing known fits its pieces (head, neck...)
    assert(Failure(false, false, false) == Outcome::NoEnchanter); // no enchanter online at all

    // Cap: never more than the share of its gold, nor its level's allowance.
    assert(SpendCap(1000000, 25, 60, 10000) == 250000);
    assert(SpendCap(10000000, 25, 60, 10000) == 600000);
    assert(SpendCap(0, 25, 60, 10000) == 0);
    assert(SpendCap(1000, 250, 60, 10000) == 1000);  // a share over 100 % is 100 %

    // The best enchantment it can pay for.
    assert(Better(10.0f, 500, 1000, 5.0f));
    assert(!Better(10.0f, 1500, 1000, 5.0f));  // too dear: a cheaper one may still win
    assert(!Better(4.0f, 500, 1000, 5.0f));
    assert(!Better(0.0f, 0, 1000, -1.0f));     // no gain

    std::puts("coa_enchant_order_rules: OK");
    return 0;
}
