// Two casters of one buff family on one raid member (src/Ai/Coa/Combat/CoaBuffRivalRule.h).
#include "Ai/Coa/Combat/CoaBuffRivalRule.h"

#include <cassert>
#include <vector>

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
                // The server refuses a weaker one of a HIGHEST or STRONGEST group: the cast is spent for nothing.
                if (rival && (rule == STACK_EXCLUSIVE_HIGHEST || rule == STACK_EXCLUSIVE_STRONGEST) &&
                    strength[caster] < strength[worn])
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

    struct Effect
    {
        uint32_t type;
        int32_t misc;
        int32_t amount;
    };

    // As CoaAiObjectContext.cpp weighs a worn buff against the one the bot would cast.
    Weighing Weigh(std::vector<Effect> const& worn, std::vector<Effect> const& mine)
    {
        Weighing weighing;
        for (Effect const& m : mine)
            for (Effect const& w : worn)
                if (SameForm(w.type, w.misc, m.type, m.misc))
                    weighing.Add(w.amount, m.amount);
        return weighing;
    }

    bool Blocked(std::vector<Effect> const& worn, std::vector<Effect> const& mine)
    {
        return BlocksCast(STACK_EXCLUSIVE_STRONGEST, Weigh(worn, mine).WornAtLeastAsStrong());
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

    // EXCLUSIVE_STRONGEST, the class buff categories. The core numbers it 5.
    static_assert(STACK_EXCLUSIVE_STRONGEST == 5);
    assert(DisplacesOtherCasters(STACK_EXCLUSIVE_STRONGEST));
    // Before: two equal buffs of a category took turns on every tick. After: the first one stays.
    assert(Casts(STACK_EXCLUSIVE_STRONGEST, false, 100) > 50);
    assert(Casts(STACK_EXCLUSIVE_STRONGEST, true, 100) == 1);
    assert(Casts(STACK_EXCLUSIVE_STRONGEST, true, 100, 4, 77) == 2);
    assert(Casts(STACK_EXCLUSIVE_STRONGEST, true, 100, 77, 4) == 1);

    // Agility: Brutal Shout 4, Greater Inquisitor's Edict and Greater Spider Pheromones 77.
    std::vector<Effect> const agilityWeak = {{29, 1, 4}};
    std::vector<Effect> const agilityStrong = {{29, 1, 77}};
    assert(Blocked(agilityStrong, agilityWeak) && Weigh(agilityStrong, agilityWeak).wornStronger);
    assert(Blocked(agilityStrong, agilityStrong) && !Weigh(agilityStrong, agilityStrong).wornStronger);
    assert(!Blocked(agilityWeak, agilityStrong));

    // Another stat is not weighed. Alone, the first buff stays: the server would let the newest take its place.
    std::vector<Effect> const stamina = {{29, 2, 8}};
    assert(!SameForm(29, 2, 29, 1) && SameForm(29, 1, 29, 1) && !SameForm(22, 1, 143, 1));
    assert(!Weigh(stamina, agilityStrong).mineStronger && !Weigh(stamina, agilityStrong).wornStronger);
    assert(Blocked(stamina, agilityStrong) && Blocked(agilityStrong, stamina));
    // Beside a shared form, only the shared form decides: Earthen Endurance (armor, all stats, resistances) and its
    // Greater form. By aura type alone, 150 armor would weigh more than 20 resistances and go over the Greater one.
    std::vector<Effect> const earthen = {{143, 1, 150}, {29, -1, 6}, {143, 126, 5}};
    std::vector<Effect> const greaterEarthen = {{143, 1, 285}, {29, -1, 12}, {143, 126, 20}};
    assert(Blocked(greaterEarthen, earthen) && !Weigh(greaterEarthen, earthen).mineStronger);
    assert(!Blocked(earthen, greaterEarthen) && !Weigh(earthen, greaterEarthen).wornStronger);
    // Stronger in one form, weaker in another: the server refuses it, the bot does not try.
    assert(Blocked({{22, 1, 285}, {29, -1, 4}}, {{22, 1, 105}, {29, -1, 12}}));
    // The misc value of attack power, crit and haste does not count; a cost reduction is negative.
    assert(SameForm(99, 0, 99, 1) && SameForm(290, 0, 290, 3));
    assert(Blocked({{72, 127, -5}}, {{72, 127, -5}}) && !Blocked({{72, 127, -5}}, {{72, 127, -10}}));

    // A family the guard does not know (one per caster on the server, or unknown): at most one cast per caster and
    // per buff duration, not one per tick.
    assert(Casts(STACK_EXCLUSIVE_FROM_SAME_CASTER, true, 100) == 2);
    assert(Casts(STACK_EXCLUSIVE_FROM_SAME_CASTER, true, 2500) <= 2 * 3);
    return 0;
}
