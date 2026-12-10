// CoA 3.4.7: what an ordered item is gathered from, and the tool a profession asks for (CoaMissionGatherRules.h).
#include "CoaMissionGatherRules.h"

#include <cassert>
#include <vector>

using namespace CoaMissionGather;

int main()
{
    using V = std::vector<Source>;

    // Wool Cloth also comes from skinning a Sheep (skinning_loot_template 1933): cloth is looked for before skins, so
    // an order for wool is a cloth job, not "I don't know skinning".
    assert((OrderSources(0, true) == V{Source::Node, Source::Cloth, Source::Skin, Source::Fish}));
    // Any other item: skins before cloth, as before.
    assert((OrderSources(0, false) == V{Source::Node, Source::Skin, Source::Cloth, Source::Fish}));

    // A profession asked for is kept: wool asked as skinning stays skinning, wool asked as cloth stays cloth.
    assert((OrderSources(SKILL_SKINNING, true) == V{Source::Skin}));
    assert((OrderSources(GATHER_CLOTH, true) == V{Source::Cloth}));
    assert((OrderSources(GATHER_CLOTH, false) == V{Source::Cloth}));
    assert((OrderSources(SKILL_MINING, false) == V{Source::Node}));
    assert((OrderSources(SKILL_HERBALISM, false) == V{Source::Node}));
    assert((OrderSources(SKILL_FISHING, false) == V{Source::Fish}));

    // Herb and ore nodes: any profession when none was asked, else only the one asked.
    assert(NodeFits(0, SKILL_MINING) && NodeFits(0, SKILL_HERBALISM));
    assert(NodeFits(SKILL_MINING, SKILL_MINING));
    assert(!NodeFits(SKILL_HERBALISM, SKILL_MINING));

    // Cloth spots far below the alt: left on a free mission, kept for an order (wool for a level 60 alt).
    assert(ClothSpotTooLow(20, 60, false));
    assert(!ClothSpotTooLow(20, 60, true));
    assert(!ClothSpotTooLow(52, 60, false));
    assert(!ClothSpotTooLow(55, 60, true));

    // Tools by TotemCategory: 165 for a pick, 166 for a knife (The Skin-Peeler 9000, item 190191, is 166).
    assert(ToolCategoryFor(SKILL_MINING) == 165);
    assert(ToolCategoryFor(SKILL_SKINNING) == 166);
    assert(ToolCategoryFor(SKILL_HERBALISM) == 0);
    assert(ToolCategoryFor(SKILL_FISHING) == 0);
    assert(ToolCategoryFor(GATHER_CLOTH) == 0);
    return 0;
}
