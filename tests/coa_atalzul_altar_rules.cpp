#include "CoaAtalzulAltarRules.h"

#include <cassert>

using namespace CoaAtalzulAltarRules;

int main()
{
    // The player holds altar 0; a tank, a healer and four damage dealers stand around. The three damage dealers of
    // the lowest guids take the three free altars, each the nearest still free; the others stay with the group.
    std::vector<bool> const held = { true, false, false, false };
    std::vector<Candidate> const group = {
        { 1, ROLE_TANK,   { 5, 10, 10, 10 } },
        { 2, ROLE_HEALER, { 5, 10, 10, 10 } },
        { 7, ROLE_DAMAGE, { 50, 5, 40, 40 } },   // next to altar 1
        { 3, ROLE_DAMAGE, { 50, 5, 30, 40 } },   // also next to 1, a lower guid: it wins 1
        { 9, ROLE_DAMAGE, { 50, 40, 40, 5 } },
        { 8, ROLE_DAMAGE, { 50, 40, 40, 5 } },
    };
    std::vector<int> const a = Assign(held, group);
    assert(a[0] == -1 && a[1] == -1);  // tank and healer stay
    assert(a[3] == 1);                 // guid 3: altar 1
    assert(a[2] == 2);                 // guid 7: 1 taken, 2 and 3 at 40: the first, 2
    assert(a[5] == 3);                 // guid 8: the last one free
    assert(a[4] == -1);                // guid 9: no altar left
    // Two bots never share an altar, and no bot takes the player's.
    for (size_t i = 0; i < a.size(); ++i)
        for (size_t j = i + 1; j < a.size(); ++j)
            assert(a[i] < 0 || a[i] != a[j]);
    for (int x : a)
        assert(x != 0);

    // AltarOf agrees with Assign, and a bot not in the list has none.
    assert(AltarOf(3, held, group) == 1);
    assert(AltarOf(42, held, group) == -1);

    // Not enough damage dealers: the healer, then the tank, take what is left.
    std::vector<Candidate> const small = {
        { 1, ROLE_TANK,   { 0, 9, 9, 9 } },
        { 2, ROLE_HEALER, { 0, 9, 9, 9 } },
        { 3, ROLE_DAMAGE, { 0, 1, 9, 9 } },
    };
    std::vector<int> const b = Assign(held, small);
    assert(b[2] == 1 && b[1] == 2 && b[0] == 3);

    // Every altar held: nobody moves. No candidate: nothing.
    assert(Assign({ true, true, true, true }, group) == std::vector<int>(group.size(), -1));
    assert(Assign(held, {}).empty());

    // Spectral Veil: all on the open vessel of the lowest guid; none open, none.
    assert(VesselToBreak({ 40, 12, 33 }) == 1);
    assert(VesselToBreak({}) == -1);
    return 0;
}
