#include "Bot/Engine/NameHash.h"
#include "Bot/Engine/Trigger/EventGate.h"
#include "Bot/Engine/Trigger/FiredList.h"

#include <cassert>
#include <string>
#include <string_view>

int main()
{
    // A trigger that reads the world is always checked; one that waits for an order only once it has come.
    EventGate world, order;
    order.driven = true;
    assert(!world.Waits() && order.Waits());
    order.Arrive();
    assert(!order.Waits() && order.pending);
    order.Arrive();  // twice before the pass: read once
    order.Clear();
    assert(order.Waits());
    order.Arrive();  // the next one is seen too
    assert(!order.Waits());

    // The triggers that fired: found by address, each with its own event.
    int triggers[3] = {};
    FiredList<int*, std::string> fired;
    assert(fired.Empty() && !fired.Find(&triggers[0]) && !fired.Find(nullptr));
    fired.Add(&triggers[2], "invite");
    fired.Add(&triggers[0], "");
    assert(!fired.Empty() && *fired.Find(&triggers[2]) == "invite");
    assert(fired.Find(&triggers[0]) && fired.Find(&triggers[0])->empty() && !fired.Find(&triggers[1]));

    // Names: the same object by literal, string and view, a view cut from a longer text included.
    NameMap<int> names;
    names.emplace("nearest non bot players", 1);
    names.emplace("item usage::1234", 2);
    names.emplace("", 3);
    std::string const text = "item usage::12345";
    assert(names.find("nearest non bot players")->second == 1);
    assert(names.find(std::string("item usage::1234"))->second == 2);
    assert(names.find(std::string_view(text).substr(0, 16))->second == 2);
    assert(names.find(text) == names.end() && names.find(std::string_view())->second == 3);
    return 0;
}
