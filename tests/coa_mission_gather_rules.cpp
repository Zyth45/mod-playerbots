// CoA 3.4.7: the tool a gathering profession asks for (CoaMissionGatherRules.h).
#include "CoaMissionGatherRules.h"

#include <cassert>

using namespace CoaMissionGather;

int main()
{
    // Tools by TotemCategory: 165 for a pick, 166 for a knife (The Skin-Peeler 9000, item 190191, is 166).
    assert(ToolCategoryFor(SKILL_MINING) == 165);
    assert(ToolCategoryFor(SKILL_SKINNING) == 166);
    assert(ToolCategoryFor(SKILL_HERBALISM) == 0);
    assert(ToolCategoryFor(SKILL_FISHING) == 0);
    assert(ToolCategoryFor(GATHER_CLOTH) == 0);
    return 0;
}
