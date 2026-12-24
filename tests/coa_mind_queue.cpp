// IA MIND+: the deadline of a job counts its wait in the queue (CoaMindQueue.h). No server: the calls are faked.
// g++ -std=c++20 -pthread -Isrc/Ai/Coa/Social tests/coa_mind_queue.cpp
#include "CoaMindQueue.h"

#include <cstdio>
#include <map>

using namespace CoaMind;
using Clock = std::chrono::steady_clock;

namespace
{
int failures = 0;
void Check(bool ok, char const* what)
{
    if (!ok)
        ++failures, std::printf("FAIL %s\n", what);
}
void Sleep(uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// A mute server: holds the call for its whole timeout. "ok": answers after 20 ms.
Done Fake(Job const& j, std::atomic<bool> const& cancel)
{
    Done d;
    if (j.body == "ok")
    {
        Sleep(20);
        d.status = 200;
        return d;
    }
    for (uint32_t ms = 0; ms < j.timeoutMs && !cancel; ms += 5)
        Sleep(5);
    d.error = cancel ? "cancelled" : "timeout";
    return d;
}

struct Seen
{
    std::string error;
    int status;
    long long ms;
};

std::map<uint64_t, Seen> Run(Queue& q, size_t want, Clock::time_point t0)
{
    std::map<uint64_t, Seen> seen;
    while (seen.size() < want && Clock::now() - t0 < std::chrono::seconds(20))
    {
        for (Done const& d : q.Drain())
            seen[d.job.token] = {d.error, d.status,
                                 std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count()};
        Sleep(5);
    }
    return seen;
}

Job Make(uint64_t id, char const* body, uint32_t timeoutMs, uint32_t totalMs)
{
    Job j;
    j.pair = j.token = id;
    j.body = body;
    j.timeoutMs = timeoutMs;
    j.totalMs = totalMs;
    return j;
}
}  // namespace

int main()
{
    {
        // One worker, a mute server, nine lines at 600 ms: none waits longer than its deadline (it was 9 x 600).
        Queue q;
        q.Start(1, 8, Fake);
        auto const t0 = Clock::now();
        Check(q.Push(Make(1, "", 600, 600)), "push 1");
        Sleep(50);
        for (uint64_t i = 2; i <= 9; ++i)
            Check(q.Push(Make(i, "", 600, 600)), "push");
        auto const seen = Run(q, 9, t0);
        Check(seen.size() == 9, "nine answers");
        Check(seen.count(1) && seen.at(1).error == "timeout", "the first one timed out");
        for (auto const& [id, s] : seen)
            Check(s.ms < 1000 && (id == 1 || s.error == "late"), "none older than its deadline");
        Check(q.Push(Make(5, "ok", 600, 600)), "the pair is free again");
    }
    {
        // A load holds the worker, with no deadline of its own: the line behind it is given back, the load goes on.
        Queue q;
        q.Start(1, 8, Fake);
        auto const t0 = Clock::now();
        q.Push(Make(1, "", 1000, 0));
        Sleep(20);
        q.Push(Make(2, "ok", 400, 400));
        auto const seen = Run(q, 2, t0);
        Check(seen.at(2).error == "late" && seen.at(2).ms < 500, "given back behind a load");
        Check(seen.at(1).error == "timeout" && seen.at(1).ms >= 900, "the load kept its time");
    }
    {
        // A short wait: answered as before; no deadline: waits as long as it takes.
        Queue q;
        q.Start(1, 8, Fake);
        auto const t0 = Clock::now();
        for (uint64_t i = 1; i <= 4; ++i)
            q.Push(Make(i, "ok", 2000, i == 4 ? 0 : 2000));
        auto const seen = Run(q, 4, t0);
        for (auto const& [id, s] : seen)
            Check(s.status == 200, "answered");
        Check(seen.size() == 4, "four answers");
    }
    std::printf("%s: %d failures\n", failures ? "FAILED" : "OK", failures);
    return failures ? 1 : 0;
}
