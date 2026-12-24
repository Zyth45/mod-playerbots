#include "CoaGroupRunsRules.h"

#include <cassert>

using namespace CoaWorldFile;

int main()
{
    RunBook book;
    Run seen;
    seen.instance = 7;
    seen.map = 36;
    seen.name = "The Deadmines";
    seen.mix.Add(Kind::Player);
    seen.mix.Add(Kind::Bot);
    seen.leader = "Jaina";
    seen.bossesTotal = 6;
    seen.levelSum = 18 + 21;  // the mean level, rounded: 20
    seen.levelCount = 2;
    book.Seen(seen, 1000);
    book.Close(1000, 0);
    assert(book.Running() == 1);
    std::string j = book.Json();
    assert(j.find("\"running\":[{\"instance\":7,\"map\":36,\"dungeon\":null,\"dungeonName\":\"The Deadmines\",\"kind\":"
                  "\"dungeon\",\"difficulty\":0,\"players\":1,\"alts\":0,\"bots\":1,\"leader\":\"Jaina\","
                  "\"level\":20,\"startedAt\":1000,\"bossesKilled\":0,\"bossesTotal\":6,\"wipes\":0,\"dc\":null}]") !=
           std::string::npos);

    book.Kill(7, 639, false, 1100);
    book.Kill(7, 639, false, 1101);  // the same boss twice: one
    book.Wipe(7);
    book.Kill(99, 1, false, 1200);   // an instance not seen yet: nothing
    seen.levelSum = 60;              // a later pass at another level: the first one stays
    seen.levelCount = 1;
    book.Seen(seen, 1500);           // startedAt kept
    book.Close(1700, 0);
    assert(book.Running() == 1);     // gone less than 5 min
    book.Kill(7, 645, true, 1750);   // the last boss: cleared
    book.Close(1500 + RUN_GONE_S, 0);
    assert(book.Running() == 0);
    j = book.Json();
    assert(j.find("\"today\":{\"since\":0,\"runs\":1,\"cleared\":1,\"wipes\":1,\"bossKills\":2}") != std::string::npos);
    assert(j.find("\"last\":[{\"instance\":7,") != std::string::npos);
    assert(j.find("\"difficulty\":0,\"level\":20,\"startedAt\":1000,\"endedAt\":1500,") != std::string::npos);
    assert(MeanLevel(0, 0) == 0 && MeanLevel(59, 2) == 30 && MeanLevel(58, 2) == 29 && MeanLevel(300, 5) == 60);
    assert(j.find("\"startedAt\":1000,\"endedAt\":1500,\"result\":\"clear\",\"bossesKilled\":2,\"bossesTotal\":6,"
                  "\"wipes\":1,") != std::string::npos);
    assert(j.find("\"byDungeon\":[{\"dungeon\":null,\"map\":36,\"dungeonName\":\"The Deadmines\",\"runs\":1,"
                  "\"cleared\":1,\"wipes\":1,\"medianS\":500,\"bestS\":500}]") != std::string::npos);

    // A wipe and then the group gone: "wipe"; nothing: "left".
    Run other = seen;
    other.instance = 8;
    book.Seen(other, 5000);
    book.Wipe(8);
    other.instance = 9;
    book.Seen(other, 5000);
    book.Close(5000 + RUN_GONE_S, 0);
    j = book.Json();
    assert(j.find("\"instance\":8,") != std::string::npos && j.find("\"result\":\"wipe\"") != std::string::npos &&
           j.find("\"result\":\"left\"") != std::string::npos);

    // A new day: "today" starts again.
    book.Close(90000, 86400);
    assert(book.Json().find("\"today\":{\"since\":86400,\"runs\":0,") != std::string::npos);
    assert(TodaySince(86400, 90000) == 90000 && TodaySince(86400, 100) == 86400);

    // The last 8 runs only.
    for (uint32_t i = 100; i < 120; ++i)
    {
        Run r = seen;
        r.instance = i;
        book.Seen(r, 200000);
    }
    book.Close(200000 + RUN_GONE_S, 86400);
    std::string const k = book.Json();
    size_t const lastAt = k.find("\"last\":[");
    size_t count = 0;
    for (size_t at = k.find("\"result\"", lastAt); at != std::string::npos; at = k.find("\"result\"", at + 1))
        ++count;
    assert(count == RUNS_LAST);

    // The last encounters: the Dungeon Finder's own dungeon, or every wing's. Entries of instance_encounters.
    {
        Credit const vyletongue{ 0, 12236 }, razorlash{ 0, 12258 }, theradras{ 0, 12201 }, other{ 0, 13282 };
        std::vector<EncounterLine> const maraudon{ { other, 0 }, { razorlash, 26 }, { vyletongue, 272 }, { theradras, 273 } };
        assert((LastEncounters(maraudon, maraudon, 272) == std::set<Credit>{ vyletongue }));
        assert((LastEncounters(maraudon, maraudon, 0) == std::set<Credit>{ razorlash, vyletongue, theradras }));
        assert(LastEncounters(maraudon, maraudon, 6).size() == 3);  // the dungeon of another map
        assert(LastEncounters({}, {}, 272).empty() && LastEncounters({ { other, 0 } }, {}, 0).empty());
        // A line of a wing missing at this difficulty: the normal one asks for it.
        assert(LastEncounters({ { razorlash, 9026 } }, maraudon, 0).size() == 3);
        assert((LastEncounters({ { razorlash, 9026 } }, maraudon, 9026) == std::set<Credit>{ razorlash }));

        auto run = [&](uint32_t finder, std::vector<Credit> const& done, int32_t total = 0)
        {
            Run r;
            r.lasts = LastEncounters(maraudon, maraudon, finder);
            r.bossesTotal = total;
            r.done.insert(done.begin(), done.end());
            r.Judge();
            return r;
        };
        assert(run(272, { vyletongue }).cleared && run(272, { vyletongue }).Judged());
        assert(!run(272, { razorlash, other }).cleared && run(272, { razorlash }).Judged());  // not its wing: not cleared
        assert(!run(0, { other }).cleared && run(0, { other }).Judged());                    // no wing done: not cleared
        assert(!run(0, { razorlash }).cleared && !run(0, { razorlash }).Judged());           // one wing of three: not known
        assert(!run(0, { razorlash }, 23).Judged() && run(0, { razorlash }, 23).TotalShown() == 0);
        assert(run(272, { razorlash }, 8).TotalShown() == 8 && run(272, { vyletongue }, 8).TotalShown() == 8);
        assert(Run().TotalShown() == -1);  // a map with neither script nor table: null, as before
        assert(run(0, { razorlash, vyletongue, theradras }).cleared);
        Run none;
        none.bossesTotal = 0;
        none.Judge();
        assert(!none.cleared && !none.Judged());
        none.bossesTotal = 5;  // its script counts them, but its end is not known
        assert(!none.cleared && !none.Judged() && none.TotalShown() == 0);

        // No encounter at this difficulty: the core credits none, so nothing is asked and the run is not known.
        for (uint32_t finder : { 0u, 272u })
        {
            Run heroic;
            heroic.lasts = LastEncounters({}, maraudon, finder);
            heroic.bossesTotal = 8;
            heroic.Judge();
            assert(heroic.lasts.empty() && !heroic.cleared && !heroic.Judged() && heroic.TotalShown() == 0);
        }

        // Bosses down before the first pass that sees the group: not known, until the last one falls in this run.
        Run back = run(272, {}, 8);
        assert(back.Judged());
        back.before = true;
        assert(!back.cleared && !back.Judged() && back.TotalShown() == 0);
        back.done.insert(vyletongue);
        back.Judge();
        assert(back.cleared && back.Judged() && back.TotalShown() == 8);

        // A dungeon with one end (the Deadmines): the same for any group. An optional boss left alive changes nothing.
        {
            Credit const vancleef{ 0, 639 }, cookie{ 0, 645 };
            std::vector<EncounterLine> const deadmines{ { cookie, 0 }, { vancleef, 6 } };
            for (uint32_t finder : { 0u, 6u })
            {
                Run r;
                r.bossesTotal = 0;
                r.lasts = LastEncounters(deadmines, deadmines, finder);
                r.done.insert(cookie);
                r.Judge();
                assert(!r.cleared && r.Judged());
                r.done.insert(vancleef);
                r.Judge();
                assert(r.cleared && r.Judged() && std::string(r.Result()) == "clear");
            }
            // A wipe after the last boss does not take it back.
            RunBook book2;
            Run now;
            now.instance = 30;
            now.map = 36;
            now.bossesTotal = 0;
            now.lasts = LastEncounters(deadmines, deadmines, 0);
            book2.Seen(now, 1000);
            book2.Encounter(30, vancleef);
            book2.Wipe(30);
            now.lasts.clear();  // nor a later pass that knows nothing
            book2.Seen(now, 1100);
            book2.Close(1100 + RUN_GONE_S, 0);
            assert(book2.Json().find("\"result\":\"clear\"") != std::string::npos);
        }

        // The script says all done, but bosses were down before the run: its own last one clears it, not the script.
        for (bool before : { false, true })
        {
            RunBook spire;
            Run now;
            now.instance = 40;
            now.map = 229;
            now.bossesTotal = 23;
            now.lasts = { theradras };
            now.before = before;
            spire.Seen(now, 1000);
            spire.Kill(40, 1, true, 1005);
            if (before)
            {
                RunBook ended = spire;
                ended.Close(1000 + RUN_GONE_S, 0);
                assert(ended.Json().find("\"result\":\"left\",\"bossesKilled\":1,\"bossesTotal\":0,") != std::string::npos);
                spire.Encounter(40, theradras);
            }
            spire.Close(1000 + RUN_GONE_S, 0);
            assert(spire.Json().find("\"result\":\"clear\",\"bossesKilled\":1,\"bossesTotal\":23,") != std::string::npos);
        }

        // In the book: credited, then gone.
        RunBook wings;
        Run now;
        now.instance = 20;
        now.map = 349;
        now.name = "Maraudon";
        now.bossesTotal = 8;
        now.lasts = LastEncounters(maraudon, maraudon, 272);
        wings.Seen(now, 1000);
        wings.Encounter(20, vyletongue);
        wings.Encounter(99, vyletongue);  // an instance not seen yet: nothing
        now.instance = 21;
        now.lasts = LastEncounters(maraudon, maraudon, 0);
        wings.Seen(now, 1000);
        wings.Encounter(21, razorlash);
        now.instance = 22;  // the first pass alone says whether bosses were down before
        now.lasts = LastEncounters(maraudon, maraudon, 272);
        wings.Seen(now, 1000);
        now.before = true;
        wings.Seen(now, 1010);
        wings.Close(1010 + RUN_GONE_S, 0);
        std::string const w = wings.Json();
        assert(w.find("\"runs\":3,\"cleared\":1,\"wipes\":0,\"bossKills\":0}") != std::string::npos);
        assert(w.find("\"result\":\"clear\",\"bossesKilled\":0,\"bossesTotal\":8,") != std::string::npos);
        assert(w.find("\"result\":\"left\",\"bossesKilled\":0,\"bossesTotal\":0,") != std::string::npos);
        assert(w.find("\"result\":\"left\",\"bossesKilled\":0,\"bossesTotal\":8,") != std::string::npos);
    }
    return 0;
}
