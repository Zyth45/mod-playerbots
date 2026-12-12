// CoA 3.4.9: a healer out of mana for its resurrections stays seated to drink (CoaResurrectRules.h).
#include "CoaResurrectRules.h"

#include <cassert>

using namespace CoaResurrect;

int main()
{
    // 6 % of 5000 mana: 300, a resurrection costing 900 cannot be paid, the healer keeps drinking.
    assert(!AffordsOne({900}, 300));
    // One of two it can pay, or one not paid in mana: it stands and casts.
    assert(AffordsOne({900, 250}, 300));
    assert(AffordsOne({0}, 0));
    assert(AffordsOne({300}, 300));
    // No resurrection known: nothing to stand up for.
    assert(!AffordsOne({}, 5000));
    return 0;
}
