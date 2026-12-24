#include "Bot/Engine/AiClock.h"

#include <cassert>
#include <thread>

int main()
{
    int reads = 0;
    auto const clock = [&reads] { ++reads; return std::uint32_t(5000); };

    // Outside an update, the clock itself.
    assert(AiClock::Now(clock) == 5000 && reads == 1);
    {
        // In an update, its own time, the clock no longer read; another bot's update inside has its own.
        AiClock::Update const outer(1000);
        assert(AiClock::Now(clock) == 1000 && AiClock::Now(clock) == 1000 && reads == 1);
        {
            AiClock::Update const inner(1007);
            assert(AiClock::Now(clock) == 1007);
        }
        assert(AiClock::Now(clock) == 1000);
        // Another map's thread is not in that update.
        std::uint32_t other = 0;
        std::thread([&other] { other = AiClock::Now([] { return std::uint32_t(77); }); }).join();
        assert(other == 77);
    }
    assert(AiClock::Now(clock) == 5000 && reads == 2);

    assert(AiClock::Elapsed(1000, 1500) == 500 && AiClock::Elapsed(1000, 1000) == 0);
    assert(AiClock::Elapsed(1007, 1000) == 0);               // stamped by an update begun later
    assert(AiClock::Elapsed(0xFFFFFFF0u, 0x10u) == 0x20);    // over the wrap
    assert(AiClock::Elapsed(1, 3000000000u) == 2999999999u);  // unread for 34 days
    return 0;
}
