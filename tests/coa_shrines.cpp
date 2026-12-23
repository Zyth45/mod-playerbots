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
    for (Boss const& a : BOSSES)
        for (Boss const& b : BOSSES)
            assert(&a == &b || (a.bossMap != b.bossMap && a.enter != b.enter && a.leave != b.leave));
    return 0;
}
