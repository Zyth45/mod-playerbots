// Waking Tear (src/Ai/Coa/Combat/WakingTears/CoaWakingTearsRule.h).
#include "Ai/Coa/Combat/WakingTears/CoaWakingTearsRule.h"

#include <cassert>

using namespace CoaWakingTearsRule;

int main()
{
    assert(IsTear(2119315) && IsTear(2119373) && !IsTear(2119316));

    std::vector<Tear> tears;
    Tear const spot{7, 100, 2119315, 1.0f, 2.0f, 3.0f, 0, false};
    // Known from the start of the cast, for the raid of that instance alone.
    Begin(tears, spot, 1000);
    assert(Of(tears, 7, 1000).size() == 1 && Of(tears, 8, 1000).empty());
    // Open 20 s once cast; another caster or spell opens nothing.
    assert(!Open(tears, 7, 101, 2119315, 4000) && !Open(tears, 7, 100, 2119373, 4000));
    assert(Open(tears, 7, 100, 2119315, 4000) && !Open(tears, 7, 100, 2119315, 4000));
    assert(Of(tears, 7, 24000).size() == 1 && Of(tears, 7, 24500).empty());

    // An interrupted cast leaves nothing, and gives way to the next one.
    tears.clear();
    Begin(tears, spot, 1000);
    Begin(tears, spot, 2000);
    assert(tears.size() == 1 && Of(tears, 7, 6999).size() == 1 && Of(tears, 7, 7000).empty());

    // Two tears at once; a new cast sweeps those that closed.
    tears.clear();
    Begin(tears, spot, 1000);
    Open(tears, 7, 100, 2119315, 4000);
    Begin(tears, spot, 23000);
    assert(Of(tears, 7, 23000).size() == 2);
    Begin(tears, spot, 60000);
    assert(tears.size() == 1);

    // The clock wraps around.
    tears.clear();
    Begin(tears, spot, 0xFFFFFF00u);
    assert(Of(tears, 7, 100u).size() == 1 && Of(tears, 7, 5000u).empty());
    return 0;
}
