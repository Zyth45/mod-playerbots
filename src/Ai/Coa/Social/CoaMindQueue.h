/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// IA MIND+: the worker pool between the game and Ollama. The game thread only ever does Push() and Drain(), each a
// short lock on the queue and NOTHING called while it is held; the network call runs on the workers. A job that
// cannot be queued (full, stopped, one already in flight for this pair) is refused at once: the caller says a bank
// line instead, so a bot is never silent and never waits.
//
// A job with a deadline (Job::totalMs) waits in the queue for half of it at most, then comes back with the error "late"
// (Drain, so even while every worker is held by a long call); its call gets only the time left. An answer is never
// older than the deadline (3.7: nine lines behind a mute server waited 54 s).

#ifndef PLAYERBOTS_COAMINDQUEUE_H
#define PLAYERBOTS_COAMINDQUEUE_H

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace CoaMind
{
struct Job
{
    uint64_t pair = 0;   // bot guid << 32 | player guid: one job in flight per pair
    std::string url;     // full endpoint (".../api/chat")
    std::string body;    // request JSON
    uint32_t timeoutMs = 6000;
    uint64_t token = 0;  // the caller's id for the answer
    uint32_t totalMs = 0;  // from Push to the answer; 0: no deadline (a load, a summary)
    std::chrono::steady_clock::time_point queuedAt{};  // set by Push
};

struct Done
{
    Job job;
    int status = 0;
    std::string body, error;
    uint32_t ms = 0;
};

class Queue
{
public:
    // The network call (CoaMindHttp's Request in the game, a fake in tests). `cancel` is set when the queue stops:
    // the call gives up within ~100 ms.
    using Call = std::function<Done(Job const&, std::atomic<bool> const& cancel)>;

    // Once per Queue. To change the workers, the game makes a new Queue and retires this one (RequestStop, then
    // Stop when Idle): the world thread never waits for a call in flight.
    void Start(uint32_t workers, size_t maxQueued, Call call)
    {
        std::lock_guard<std::mutex> g(lock_);
        if (!threads_.empty())
            return;
        maxQueued_ = maxQueued ? maxQueued : 1;
        call_ = std::move(call);
        stopping_ = false;
        cancel_ = false;
        uint32_t const n = workers ? workers : 1;
        running_ = n;
        for (uint32_t i = 0; i < n; ++i)
            threads_.emplace_back([this] { Run(); });
    }

    // No wait: refuses new jobs, cancels the calls in flight; the workers end on their own.
    void RequestStop()
    {
        {
            std::lock_guard<std::mutex> g(lock_);
            stopping_ = true;
        }
        cancel_ = true;
        wake_.notify_all();
    }

    // Every worker has ended (Stop then joins at once).
    bool Idle() const { return running_.load() == 0; }

    void Stop()
    {
        RequestStop();
        for (std::thread& t : threads_)
            if (t.joinable())
                t.join();
        threads_.clear();
        std::lock_guard<std::mutex> g(lock_);
        waiting_.clear();
        busy_.clear();
    }

    ~Queue() { Stop(); }

    // false = refused now (full, stopped, already one for this pair): the caller falls back to the bank.
    bool Push(Job job)
    {
        {
            std::lock_guard<std::mutex> g(lock_);
            if (stopping_ || threads_.empty() || waiting_.size() >= maxQueued_ || busy_.count(job.pair))
            {
                ++refused_;
                return false;
            }
            busy_.insert(job.pair);
            job.queuedAt = std::chrono::steady_clock::now();
            waiting_.push_back(std::move(job));
        }
        wake_.notify_one();
        return true;
    }

    // Answers ready since the last call; the game thread handles them with no lock held.
    std::vector<Done> Drain()
    {
        std::vector<Done> out;
        std::lock_guard<std::mutex> g(lock_);
        for (auto it = waiting_.begin(); it != waiting_.end();)
            if (Late(*it))
            {
                Done d;
                d.error = "late";
                d.job = std::move(*it);
                ready_.push_back(std::move(d));
                it = waiting_.erase(it);
            }
            else
                ++it;
        out.swap(ready_);
        for (Done const& d : out)
            busy_.erase(d.job.pair);
        return out;
    }

    size_t Waiting()
    {
        std::lock_guard<std::mutex> g(lock_);
        return waiting_.size();
    }
    uint64_t Refused() const { return refused_.load(); }

private:
    static uint32_t WaitedMs(Job const& job)
    {
        return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - job.queuedAt).count());
    }
    static bool Late(Job const& job) { return job.totalMs && WaitedMs(job) > job.totalMs / 2; }

    void Run()
    {
        for (;;)
        {
            Job job;
            Call call;
            {
                std::unique_lock<std::mutex> g(lock_);
                wake_.wait(g, [this] { return stopping_ || !waiting_.empty(); });
                if (stopping_)
                {
                    --running_;
                    return;
                }
                job = std::move(waiting_.front());
                waiting_.pop_front();
                call = call_;
            }
            Done d;
            if (Late(job))
                d.error = "late";
            else
            {
                uint32_t const waited = job.totalMs ? WaitedMs(job) : 0;
                if (job.totalMs)
                    job.timeoutMs = std::max<uint32_t>(1, std::min(job.timeoutMs, job.totalMs - std::min(waited, job.totalMs)));
                d = call(job, cancel_);  // no lock held here
                // Cut before its whole time: the queue was slow, not surely the model.
                if (d.error == "timeout" && waited > job.totalMs / 10)
                    d.error = "late";
            }
            d.job = std::move(job);
            std::lock_guard<std::mutex> g(lock_);
            ready_.push_back(std::move(d));
        }
    }

    std::mutex lock_;
    std::condition_variable wake_;
    std::deque<Job> waiting_;
    std::vector<Done> ready_;
    std::set<uint64_t> busy_;
    std::vector<std::thread> threads_;
    Call call_;
    size_t maxQueued_ = 8;
    bool stopping_ = true;
    std::atomic<uint64_t> refused_{0};
    std::atomic<bool> cancel_{false};
    std::atomic<uint32_t> running_{0};
};
}  // namespace CoaMind

#endif
