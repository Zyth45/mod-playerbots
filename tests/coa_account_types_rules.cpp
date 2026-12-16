// CoA 3.5.2: the bot account types kept in memory. Build: cl /std:c++20 /EHsc /I src\Bot
#include "CoaAccountTypes.h"

#undef NDEBUG
#include <atomic>
#include <cassert>
#include <cstdio>
#include <thread>
#include <vector>

int main()
{
    CoaAccountTypes types;

    // Before the first Store the caller has to ask the database: no answer, not "false".
    assert(!types.Is(10, 2).has_value());

    types.Store({{10, 2}, {11, 1}, {12, 0}});
    assert(types.Is(10, 2) == true);
    assert(types.Is(10, 1) == false);
    assert(types.Is(11, 1) == true);
    assert(types.Is(12, 0) == true);
    // An account without a row (a player's) has no type, not even "unassigned", as the query answered.
    assert(types.Is(99, 2) == false);
    assert(types.Is(99, 0) == false);

    // A new assignment replaces the old one: a changed type, a removed row.
    types.Store({{10, 0}, {11, 1}});
    assert(types.Is(10, 2) == false);
    assert(types.Is(10, 0) == true);
    assert(types.Is(12, 0) == false);

    // An empty table is an answer too.
    types.Store({});
    assert(types.Is(11, 1) == false);

    // Map threads read while the world thread stores again: account 1 is of type 2 in every version.
    types.Store({{1, 2}});
    std::atomic<bool> stop{false};
    std::atomic<int> wrong{0};
    std::vector<std::thread> readers;
    for (int i = 0; i < 4; ++i)
        readers.emplace_back([&]
        {
            while (!stop)
                if (types.Is(1, 2) != true || types.Is(1, 1) != false)
                    ++wrong;
        });
    for (std::uint32_t i = 0; i < 2000; ++i)
        types.Store({{1, 2}, {2 + i, 1}});
    stop = true;
    for (std::thread& reader : readers)
        reader.join();
    assert(wrong == 0);

    std::puts("coa_account_types_rules OK");
    return 0;
}
