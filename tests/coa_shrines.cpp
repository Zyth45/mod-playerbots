// The shrines of the world bosses (src/Ai/Coa/Combat/Shrines/CoaShrinesRule.h).
#include "Ai/Coa/Combat/Shrines/CoaShrinesRule.h"

#include <cassert>

using namespace CoaShrinesRule;

int main()
{
    // In after the player, and out again.
    assert(ShrineTo(0, 882) == 280137 && ShrineTo(882, 0) == 978075);
    assert(ShrineTo(1, 883) == 280144 && ShrineTo(883, 1) == 978079);
    // Together, or on the wrong continent, or in an ordinary raid: nothing to touch.
    assert(!ShrineTo(883, 883) && !ShrineTo(0, 883) && !ShrineTo(883, 0) && !ShrineTo(0, 409));
    assert(IsLair(882) && IsLair(890) && !IsLair(0) && !IsLair(409));
    for (Boss const& a : BOSSES)
        for (Boss const& b : BOSSES)
            assert(&a == &b || (a.bossMap != b.bossMap && a.enter != b.enter && a.leave != b.leave));

    // After its player, and nobody else.
    Follower const bot{true, false, false};
    Leader const player{true, true, true};
    assert(Follows(bot, player));
    assert(!Follows({false, false, false}, player));  // dead, fighting, or already on its way
    assert(!Follows({true, true, false}, player));    // a player's own character
    assert(!Follows({true, false, true}, player));    // told to stay
    assert(!Follows(bot, {false, true, true}));       // a bot leads
    assert(!Follows(bot, {true, false, true}));       // the player is still in its loading screen
    assert(!Follows(bot, {true, true, false}));       // of another group

    // Refused three times, ten seconds apart: given up, for as long as the bot wants through.
    Tries tries;
    assert(MayTouch(tries, 280137, 1000) && !Refused(tries, 1000));
    assert(!MayTouch(tries, 280137, 10999) && MayTouch(tries, 280137, 11000) && !Refused(tries, 11000));
    assert(MayTouch(tries, 280137, 21000) && Refused(tries, 21000));
    for (std::uint32_t now = 22000; now < 200000; now += 1000)
        assert(!MayTouch(tries, 280137, now));
    // The player came back, then went in again; or another shrine.
    assert(MayTouch(tries, 280137, 230001));
    Refused(tries, 230001);
    assert(!MayTouch(tries, 280137, 230002) && MayTouch(tries, 978075, 230003));
    return 0;
}
