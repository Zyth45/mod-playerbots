// Unit test of CoaRebornRoleRules.h: the classes whose tank tree the Warcraft Reborn bots never play.
#include "CoaRebornRoleRules.h"

#include <cassert>
#include <cstdio>

using namespace CoaRebornRoles;

int main()
{
    // The list: "6" (the default) is the Death Knight only; empty is nobody; separators and other classes.
    assert(ClassListed("6", 6) && !ClassListed("6", 1) && !ClassListed("6", 16) && !ClassListed("16", 6));
    assert(!ClassListed("", 6) && !ClassListed(" , ;", 6));
    assert(ClassListed("1, 6", 6) && ClassListed("1;6", 1) && ClassListed(" 6 ", 6) && !ClassListed("1,11", 6));
    assert(!ClassListed("abc", 6) && !ClassListed("99999999999", 6) && ClassListed("x6", 6));

    // Barred: a tank tree of a listed class only.
    assert(Barred(true, true) && !Barred(true, false) && !Barred(false, true) && !Barred(false, false));

    // The Death Knight (Blood tank, Frost and Unholy damage): a Blood bot goes Frost; Frost and Unholy stay.
    std::array<bool, 3> const dkBarred = {true, false, false};
    std::array<bool, 3> const dkHeal = {false, false, false};
    assert(MovedSpec(0, dkBarred, dkHeal) == 1 && MovedSpec(1, dkBarred, dkHeal) == 1 &&
           MovedSpec(2, dkBarred, dkHeal) == 2);
    // A class with a healer tree first: not to the healer, to the damage tree (a Paladin listed: Protection to
    // Retribution, Holy kept for the healers).
    std::array<bool, 3> const palBarred = {false, true, false};
    std::array<bool, 3> const palHeal = {true, false, false};
    assert(MovedSpec(1, palBarred, palHeal) == 2 && MovedSpec(0, palBarred, palHeal) == 0);
    // Only a healer left: to it; nothing left: its own.
    assert(MovedSpec(1, {false, true, true}, {true, false, false}) == 0);
    assert(MovedSpec(1, {true, true, true}, {false, false, false}) == 1);
    // Not listed: nothing moves; a spec out of range stays.
    assert(MovedSpec(0, {false, false, false}, dkHeal) == 0 && MovedSpec(7, dkBarred, dkHeal) == 7);

    // An empty key is the behaviour before the option: no class listed, no tree barred, every bot keeps its tree.
    for (uint8_t classId = 0; classId < 32; ++classId)
    {
        assert(!ClassListed("", classId));
        std::array<bool, 3> barred{};
        for (uint8_t tree = 0; tree < 3; ++tree)
        {
            barred[tree] = Barred(ClassListed("", classId), tree == 0);
            assert(!barred[tree]);
        }
        for (uint8_t spec = 0; spec < 3; ++spec)
            assert(MovedSpec(spec, barred, {true, false, false}) == spec);
    }

    // Whose tree moves: a random-bot account's character only. A player's alt (its own account) and an addclass bot
    // (an addclass account, also listed among the random-bot accounts) stay intact.
    assert(RandomByAccount(7, true, false));
    assert(!RandomByAccount(7, false, false));  // a player's alt
    assert(!RandomByAccount(7, true, true));    // an addclass bot
    assert(!RandomByAccount(7, false, true));
    assert(!RandomByAccount(0, true, false));   // a character the cache does not know

    std::puts("coa_reborn_role_rules: OK");
    return 0;
}
