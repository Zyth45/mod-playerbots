// IA MIND+ network and queue, against mind/faux_ollama.py on 127.0.0.1:<port> (argument 1).
//   python mind\faux_ollama.py 18434   (then)   coa_mind_net.exe 18434
#include "CoaMindHttp.h"
#include "CoaMindQueue.h"
#include "CoaMindRules.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

using namespace CoaMind;

namespace
{
int failures = 0;
void Check(bool ok, char const* what, std::string const& detail = "")
{
    if (!ok)
        ++failures, std::printf("FAIL %s %s\n", what, detail.c_str());
}

std::string ChatWith(std::string const& line)
{
    Sheet b;
    b.name = "Bollaine";
    b.playerName = "Thechicken";
    return ChatBody("qwen3:8b", b, Memory(), {}, line, false, 0);
}
}  // namespace

int main(int argc, char** argv)
{
    std::string const base = "http://127.0.0.1:" + std::string(argc > 1 ? argv[1] : "18434");

    Check(ParseUrl("http://192.168.1.199:11434").ok && ParseUrl("http://192.168.1.199:11434").port == "11434", "url");
    Check(!ParseUrl("https://x").ok && !ParseUrl("http://u:p@x").ok && !ParseUrl("http://x:ab").ok, "bad urls");

    HttpResult t = Request(base + "/api/tags", "", 3000);
    Check(t.status == 200 && Models(t.body).size() == 2, "tags", t.error + " " + t.body);

    HttpResult c = Request(base + "/api/chat", ChatWith("how are you"), 3000);
    Reply r = Clean(Content(c.body));
    Check(c.status == 200 && r.ok && r.say == "good u?" && r.emote == "wave", "chat", c.error + " " + c.body);

    HttpResult k = Request(base + "/api/chat", ChatWith("chunk please"), 3000);
    Check(k.status == 200 && Clean(Content(k.body)).ok, "chunked", k.body);

    HttpResult s = Request(base + "/api/chat", ChatWith("lent"), 1000);
    Check(s.status == 0 && s.error == "timeout" && s.ms >= 900 && s.ms < 1600, "deadline", s.error + " " + std::to_string(s.ms));

    HttpResult n = Request("http://127.0.0.1:1/api/tags", "", 1500);
    Check(n.status == 0 && !n.error.empty(), "refused", n.error);

    // Queue: one job per pair, full queue refused, answers drained by the "game thread"
    Queue q;
    q.Start(1, 2, [](Job const& j, std::atomic<bool> const& cancel) {
        HttpResult h = Request(j.url, j.body, j.timeoutMs, &cancel);
        Done d;
        d.status = h.status, d.body = h.body, d.error = h.error, d.ms = h.ms;
        return d;
    });
    Job a{1, base + "/api/chat", ChatWith("lent"), 5000, 11};
    Job b{2, base + "/api/chat", ChatWith("hi"), 5000, 12};
    Job dup{1, base + "/api/chat", ChatWith("again"), 5000, 13};
    Check(q.Push(a), "push a");
    for (int i = 0; i < 50 && q.Waiting(); ++i)  // the worker has taken a (in flight, no longer queued)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    Check(!q.Push(dup), "same pair refused");
    Check(q.Push(b), "push b");
    Job c3{3, base + "/api/chat", ChatWith("x"), 5000, 14};
    Job c4{4, base + "/api/chat", ChatWith("y"), 5000, 15};
    q.Push(c3);
    Check(!q.Push(c4), "full queue refused");
    std::vector<Done> got;
    for (int i = 0; i < 100 && got.size() < 3; ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        for (Done& d : q.Drain())
            got.push_back(std::move(d));
    }
    Check(got.size() == 3 && got[0].job.token == 11 && Clean(Content(got[1].body)).ok, "drained", std::to_string(got.size()));
    Check(q.Push(dup), "pair free again after drain");
    q.Stop();
    Check(!q.Push(b), "stopped refuses");

    // A stop cuts a call in flight: "lent" takes 3 s, the queue is idle well before.
    Queue q2;
    q2.Start(1, 2, [](Job const& j, std::atomic<bool> const& cancel) {
        HttpResult h = Request(j.url, j.body, j.timeoutMs, &cancel);
        Done d;
        d.status = h.status, d.error = h.error, d.ms = h.ms;
        return d;
    });
    Check(q2.Push(Job{9, base + "/api/chat", ChatWith("lent"), 5000, 21}), "push slow");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    auto const t0 = std::chrono::steady_clock::now();
    q2.RequestStop();
    for (int i = 0; i < 100 && !q2.Idle(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    long long const stopMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    Check(q2.Idle() && stopMs < 400, "stop cancels", std::to_string(stopMs));
    q2.Stop();

    std::printf("%s: %d failures (refused %llu)\n", failures ? "FAILED" : "OK", failures, (unsigned long long)q.Refused());
    return failures ? 1 : 0;
}
