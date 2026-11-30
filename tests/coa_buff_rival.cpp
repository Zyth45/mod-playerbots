// Two casters of one buff family on one raid member (src/Ai/Coa/Combat/CoaBuffRivalRule.h).
#include "Ai/Coa/Combat/CoaBuffRivalRule.h"

#include <cassert>

using namespace CoaBuffRivalRule;

namespace
{
    // The member wears one buff of the family at a time: the newest, as the server keeps it for a displacing rule.
    // Each caster runs the "coa buff" pass every tick: it waits while the member wears a sibling of another caster
    // when the rule displaces across casters (guard), puts its buff back at once when it was seen and is gone
    // unless a rival took its place (PutBackNow), and otherwise waits for its timer. Returns the casts made.
    int Casts(uint8_t rule, bool fixed, int ticks, int strength0 = 1, int strength1 = 1)
    {
        int worn = -1;  // caster whose buff the member wears, -1 none
        bool seen[2] = {false, false};
        int until[2] = {0, 0};
        int const strength[2] = {strength0, strength1};
        int casts = 0;
        for (int now = 0; now < ticks; ++now)
            for (int caster = 0; caster < 2; ++caster)
            {
                bool const mine = worn == caster;
                bool const rival = worn != -1 && !mine;
                bool const putBack = fixed ? PutBackNow(seen[caster], mine, rival) : (seen[caster] && !mine);
                if (putBack)
                    until[caster] = 0;
                seen[caster] = seen[caster] || mine;
                bool const stronger = rival && AtLeastAsStrong(strength[worn], strength[caster]);
                bool const guarded = fixed ? BlocksCast(rule, stronger) : rule == STACK_EXCLUSIVE;
                if (mine || (rival && guarded) || until[caster] > now)
                    continue;
                // The server refuses a weaker one of a HIGHEST group: the cast is spent for nothing.
                if (rival && rule == STACK_EXCLUSIVE_HIGHEST && strength[caster] < strength[worn])
                {
                    until[caster] = now + 1000;
                    ++casts;
                    continue;
                }
                worn = caster;
                seen[caster] = true;         // the caster sees it on the member before the other one acts
                until[caster] = now + 1000;  // 9/10 of the buff's duration, in ticks
                ++casts;
            }
        return casts;
    }
}

int main()
{
    // Which stack rules take another caster's buff off.
    assert(DisplacesOtherCasters(STACK_EXCLUSIVE) && DisplacesOtherCasters(STACK_EXCLUSIVE_HIGHEST));
    assert(!DisplacesOtherCasters(STACK_EXCLUSIVE_FROM_SAME_CASTER) && !DisplacesOtherCasters(STACK_EXCLUSIVE_SAME_EFFECT));
    assert(!DisplacesOtherCasters(STACK_DEFAULT));

    // Put back at once after a death or a dispel, never over a rival, never before it was seen.
    assert(PutBackNow(true, false, false));
    assert(!PutBackNow(true, false, true));
    assert(!PutBackNow(false, false, false));
    assert(!PutBackNow(true, true, false));

    // Before: two Rite casters (EXCLUSIVE_HIGHEST) took turns on every tick.
    assert(Casts(STACK_EXCLUSIVE_HIGHEST, false, 100) > 50);
    // After: the first buff stays, the other caster waits.
    assert(Casts(STACK_EXCLUSIVE_HIGHEST, true, 100) == 1);
    assert(Casts(STACK_EXCLUSIVE, true, 100) == 1);
    // HIGHEST with different strengths: the stronger caster replaces the weaker buff once, then both settle.
    assert(BlocksCast(STACK_EXCLUSIVE_HIGHEST, true) && !BlocksCast(STACK_EXCLUSIVE_HIGHEST, false));
    assert(BlocksCast(STACK_EXCLUSIVE, false));
    assert(AtLeastAsStrong(355, 95) && !AtLeastAsStrong(95, 355) && AtLeastAsStrong(-20, 20));
    assert(Casts(STACK_EXCLUSIVE_HIGHEST, true, 100, 95, 355) == 2);
    assert(Casts(STACK_EXCLUSIVE_HIGHEST, true, 100, 355, 95) == 1);
    // A family the guard does not know (one per caster on the server, or unknown): at most one cast per caster and
    // per buff duration, not one per tick.
    assert(Casts(STACK_EXCLUSIVE_FROM_SAME_CASTER, true, 100) == 2);
    assert(Casts(STACK_EXCLUSIVE_FROM_SAME_CASTER, true, 2500) <= 2 * 3);
    return 0;
}
