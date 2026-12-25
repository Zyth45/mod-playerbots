// The auras a dispel is held back from (src/Ai/Coa/CoaDispelHoldRules.h).
#include "Ai/Coa/CoaDispelHoldRules.h"

#include <cassert>
#include <initializer_list>

using namespace CoaDispelHoldRules;

static bool Kept(std::uint32_t spell, bool crowded, bool tank, bool blessed)
{
    Row const* row = Find(spell);
    return row && Keeps(row->hold, crowded, tank, blessed);
}

int main()
{
    // Burning Adrenaline's stacks and Delusions: never, whoever carries them.
    for (std::uint32_t spell : { 2110622u, 2110623u, 2110624u, 2110625u, 2118511u })
    {
        assert(Kept(spell, false, false, false));
        assert(Kept(spell, true, true, true));
    }

    // Combustion, every difficulty: only while somebody stands near.
    for (std::uint32_t spell = 2110858; spell <= 2110861; ++spell)
    {
        assert(Kept(spell, true, false, false));
        assert(!Kept(spell, false, true, true));
    }

    // And only for the time it takes to walk clear: 12 yd at 7 yd/s, with a second to spare.
    assert(WaitsForRoom(true, 0) && WaitsForRoom(true, 2999));
    assert(!WaitsForRoom(true, 3000) && !WaitsForRoom(false, 0));
    static_assert(CROWD_WAIT_MS > 12000 / 7 + 1000 && CROWD_WAIT_MS < 8000 / 2);

    // Mark of Arlokk: only on a tank, so it does not stay on a healer.
    assert(Kept(2118311, false, true, false));
    assert(!Kept(2118311, true, false, true));

    // The afflictions: only under the blessing of their own colour.
    for (std::uint32_t colour = 0; colour < 4; ++colour)
    {
        assert(Kept(2111012 + colour, false, false, true));
        assert(!Kept(2111012 + colour, true, true, false));
        assert(Find(2111012 + colour)->blessing == 2111007 + colour);
    }

    // The raid whose option each one follows.
    assert(Find(2110858)->raid == Raid::BlackwingLair && Find(2111015)->raid == Raid::BlackwingLair);
    assert(Find(2118511)->raid == Raid::ZulGurub && Find(2118311)->raid == Raid::ZulGurub);

    // Nothing else is held: the neighbours of each row, and auras that must go (Impending Doom, Ignite Powers).
    for (std::uint32_t spell : { 0u, 2110621u, 2110626u, 2110857u, 2110862u, 2111011u, 2111016u, 2111019u, 2118310u,
                                 2118312u, 2118510u, 2118512u, 2105201u, 2105718u })
        assert(!Find(spell));
    return 0;
}
