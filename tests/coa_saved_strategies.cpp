// A player's saved strategy list and the defaults added since (src/Ai/Coa/CoaSavedStrategiesRules.h).
#include "Ai/Coa/CoaSavedStrategiesRules.h"

#undef NDEBUG
#include <cassert>
#include <initializer_list>

using namespace CoaSavedStrategies;

int main()
{
    Names const today = {"avoid aoe", "chat", "coa auto pull", "coa gardes combat", "coa ground hazards",
                         "custom::a", "heal"};

    assert(Parse("+a b,+c") == (Names{"a b", "c"}));
    assert(Parse("").empty() && Parse("+").empty() && Parse("+a,") == Names{"a"});

    // No base: the guards come in, never the older defaults, a rotation or a role.
    assert(NewDefaults(Fight::Combat, today, {"chat"}, std::nullopt, false) ==
           (Names{"coa gardes combat", "coa ground hazards"}));
    // "avoid aoe" out of combat follows the combat list; in combat its absence is a choice.
    assert(NewDefaults(Fight::NonCombat, {"avoid aoe"}, {"chat"}, std::nullopt, true) == Names{"avoid aoe"});
    assert(NewDefaults(Fight::NonCombat, {"avoid aoe"}, {"chat"}, std::nullopt, false).empty());
    assert(NewDefaults(Fight::Combat, {"avoid aoe"}, {"chat"}, std::nullopt, true).empty());
    // A guard that is no default today (its key at 0, not a healer) does not come in.
    assert(NewDefaults(Fight::Combat, {"chat"}, {}, std::nullopt, true).empty());

    // With its base: what the player removed stays removed, what came later comes in, once.
    Names const base = BaseOf(Fight::Combat, today, false);
    assert(base == (Names{"avoid aoe", "coa auto pull", "coa gardes combat", "coa ground hazards"}));
    Names const saved = {"chat", "coa ground hazards", "custom::b"};
    assert(NewDefaults(Fight::Combat, today, saved, base, false).empty());
    Names later = today;
    later.push_back("coa later guard");
    later.push_back("custom::later");
    assert(NewDefaults(Fight::Combat, later, saved, base, false) == Names{"coa later guard"});
    // A base saved empty is a base: everything tracked is new.
    assert(NewDefaults(Fight::Combat, {"coa x"}, {}, Names{}, false) == Names{"coa x"});

    // Never a role, whatever the base says: adding one takes the player's off.
    for (char const* role : {"coa", "coa ranged", "coa tank", "coa heal"})
    {
        assert(!Tracked(role));
        assert(NewDefaults(Fight::Combat, {role}, {"chat"}, Names{}, false).empty());
    }

    // Saved in a battleground, where the defaults have no guards: a removed guard does not come back outside.
    Names const inBg = BaseOf(Fight::Combat, {"avoid aoe", "chat"}, true);
    assert(NewDefaults(Fight::Combat, {"avoid aoe", "coa gardes combat"}, {"chat"}, inBg, false).empty());

    // The retired half leaves a saved combat list; its non-combat half and every other list are left as they were.
    assert(WithoutRetired("+chat,+coa combat stuck combat,+dps") == "+chat,+dps");
    assert(WithoutRetired("+coa combat stuck combat").empty());
    assert(WithoutRetired("+chat,+coa combat stuck combat nc") == "+chat,+coa combat stuck combat nc");
    assert(WithoutRetired("+chat,-x").compare("+chat,-x") == 0 && WithoutRetired("").empty());

    // The two lists hold tracked names only.
    for (std::string_view const name : COMBAT_SINCE_295)
        assert(Tracked(name));
    for (std::string_view const name : NON_COMBAT_SINCE_295)
        assert(Tracked(name));
}
