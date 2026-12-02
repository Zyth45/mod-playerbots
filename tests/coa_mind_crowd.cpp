// CoA 3.4.1, IA MIND+ in raid and battleground chat (CoaMindCrowd.h).
#include "CoaMindCrowd.h"
#include "CoaMindRules.h"

#include <cassert>

using namespace CoaMindCrowd;

int main()
{
    // The chat of the line: raid, raid leader, raid warning; battleground and its leader; else party.
    assert(ChatOf(3) == Chat::Raid && ChatOf(39) == Chat::Raid && ChatOf(40) == Chat::Raid);
    assert(ChatOf(44) == Chat::Battleground && ChatOf(45) == Chat::Battleground);
    assert(ChatOf(2) == Chat::Party && ChatOf(51) == Chat::Party && ChatOf(0) == Chat::Party);

    // A party line in a raid: the player's subgroup only (3.4.2); raid and battleground lines, and a plain party: all.
    assert(HearsLine(Chat::Party, true, 1, 1) && !HearsLine(Chat::Party, true, 1, 2));
    assert(HearsLine(Chat::Party, false, 0, 3) && HearsLine(Chat::Raid, true, 1, 2) &&
           HearsLine(Chat::Battleground, true, 0, 4));

    // How many bots, by the crowd's size: under 10, one; 10 to 19, a second at 60 %; 20 and more, a third at 35 %.
    uint32_t const M = 3;
    assert(Replies(true, Chat::Raid, 9, false, false, M, 0, 0) == 1);
    assert(Replies(true, Chat::Raid, 10, false, false, M, 0, 0) == 2);
    assert(Replies(true, Chat::Raid, 10, false, false, M, 59, 0) == 2);
    assert(Replies(true, Chat::Raid, 10, false, false, M, 60, 0) == 1);
    assert(Replies(true, Chat::Battleground, 19, false, false, M, 0, 0) == 2);  // no third under 20
    assert(Replies(true, Chat::Battleground, 20, false, false, M, 0, 0) == 3);
    assert(Replies(true, Chat::Battleground, 20, false, false, M, 0, 35) == 2);
    assert(Replies(true, Chat::Raid, 40, false, false, M, 0, 34) == 3);
    assert(Replies(true, Chat::Raid, 40, false, false, M, 99, 0) == 1);  // no third without a second
    // Party chat, a line naming its bot or asking a role, a calm after a burst, the key at 1: one bot.
    assert(Replies(true, Chat::Party, 40, false, false, M, 0, 0) == 1);
    assert(Replies(true, Chat::Raid, 40, true, false, M, 0, 0) == 1);
    assert(Replies(true, Chat::Raid, 40, false, true, M, 0, 0) == 1);
    assert(Replies(true, Chat::Raid, 40, false, false, 1, 0, 0) == 1);
    // The hard cap: 3 whatever the key; 2 caps at 2.
    assert(Replies(true, Chat::Raid, 40, false, false, 9, 0, 0) == 3);
    assert(Replies(true, Chat::Raid, 40, false, false, 2, 0, 0) == 2);
    // RaidRepliesMin (3.4.2): 2 surely from 10, a third still at 35 % from 20; bounded by max; party, a named bot,
    // the calm: one, as before.
    assert(Replies(true, Chat::Raid, 10, false, false, M, 99, 0, 2) == 2);
    assert(Replies(true, Chat::Raid, 10, false, false, M, 0, 0, 2) == 2);  // no third under 20
    assert(Replies(true, Chat::Raid, 25, false, false, M, 99, 0, 2) == 3);
    assert(Replies(true, Chat::Raid, 25, false, false, M, 99, 99, 2) == 2);
    assert(Replies(true, Chat::Raid, 25, false, false, M, 99, 99, 3) == 3);
    assert(Replies(true, Chat::Raid, 25, false, false, 2, 0, 0, 3) == 2);  // never more than max
    assert(Replies(true, Chat::Raid, 9, false, false, M, 0, 0, 2) == 1);
    assert(Replies(true, Chat::Party, 25, false, false, M, 0, 0, 2) == 1);
    assert(Replies(true, Chat::Raid, 25, true, false, M, 0, 0, 2) == 1);
    assert(Replies(true, Chat::Raid, 25, false, true, M, 0, 0, 2) == 1);
    assert(Replies(true, Chat::Raid, 25, false, false, M, 99, 99, 0) == 1);  // 0 read as 1
    assert(CALM_MS == 15000);
    // A bot's line: no bot answers it.
    assert(Replies(false, Chat::Raid, 40, false, false, M, 0, 0) == 0);
    assert(Replies(false, Chat::Party, 5, true, false, M, 0, 0) == 0);

    // Followers: different bots, never the first, as many as there are.
    {
        auto const f = Followers({1, 2, 3, 4}, 2, 2, {0, 0});
        assert(f.size() == 2 && f[0] != 2 && f[1] != 2 && f[0] != f[1]);
        assert(Followers({1, 1, 2}, 2, 3, {5, 7, 9}).size() == 1);
        assert(Followers({2}, 2, 2, {}).empty());
    }
    assert(FollowDelayMs(0) == FOLLOW_MIN_MS && FollowDelayMs(999) == FOLLOW_MAX_MS);
    assert(FollowDelayMs(999, 2) == FOLLOW_LATER_MAX_MS && FollowDelayMs(0, 3) == FOLLOW_MIN_MS);
    {
        // 3.4.2: the third answer no longer comes 18 to 22 s after the line.
        Crowd late;
        Burst b;
        b.firstBot = 1;
        b.followers = {2, 3};
        late.Start(7, b, 0);
        assert(late.Said(7, 1, "A", "one", 3000, 999));        // the second asked at 11 s at most
        assert(late.Due(7, 11000, nullptr) == 2);
        assert(late.Said(7, 2, "B", "two", 11500, 999));       // the third would be asked at 15.5 s: no
        assert(late.Due(7, 15500, nullptr) == 0 && late.Due(7, 16000, nullptr) == 0);
        Crowd soon;
        soon.Start(8, b, 0);
        assert(soon.Said(8, 1, "A", "one", 2500, 0) && soon.Due(8, 5500, nullptr) == 2);
        assert(soon.Said(8, 2, "B", "two", 8000, 0) && soon.Due(8, 11000, nullptr) == 3);
    }

    // A burst: the follower waits for the first answer, then 3 to 8 s; it knows what was said.
    {
        Crowd c;
        uint64_t const P = 100, A = 1, B = 2, C = 3;
        Burst b;
        b.firstBot = A;
        b.followers = {B, C};
        b.line = "what's up team";
        c.Start(P, b, 1000);
        assert(c.Calm(P, 1000) && c.Calm(P, 1000 + CALM_MS - 1) && !c.Calm(P, 1000 + CALM_MS));
        assert(c.Due(P, 5000, nullptr) == 0);  // the first has not spoken
        assert(!c.Said(P, B, "Bee", "hi", 4000, 0));  // not its turn
        assert(c.Said(P, A, "Ay", "all good here", 4000, 0));
        assert(c.Due(P, 4000 + FOLLOW_MIN_MS - 1, nullptr) == 0);
        Burst seen;
        assert(c.Due(P, 4000 + FOLLOW_MIN_MS, &seen) == B);
        assert(c.IsFollower(P, B) && !c.IsFollower(P, A));
        assert(c.EchoFor(P, B) == "Ay: all good here" && c.EchoFor(P, C).empty());
        assert(c.Due(P, 9000, nullptr) == 0);  // B has not spoken yet
        // 3.4.2: after the second answer, 3 to 4 s (FOLLOW_LATER_MAX_MS), and no follower asked 12 s (LAST_ASK_MS)
        // after the line (1000 here): C at 12000.
        assert(c.Said(P, B, "Bee", "same, ready to go", 9000, 0));
        assert(c.Due(P, 9000 + FOLLOW_MIN_MS - 1, nullptr) == 0);
        assert(c.Due(P, 9000 + FOLLOW_MIN_MS, &seen) == C);
        assert(c.EchoFor(P, C) == "Ay: all good here | Bee: same, ready to go");
        assert(c.Said(P, C, "Cee", "lol", 18000, 0));
        // Three said: the burst is over, nobody else.
        assert(c.Due(P, 60000, nullptr) == 0 && c.Players().empty());
    }
    // The first never answered (the model failed): the burst ends, no follower speaks alone.
    {
        Crowd c;
        Burst b;
        b.firstBot = 1;
        b.followers = {2};
        c.Start(7, b, 0);
        assert(c.Due(7, WAIT_FIRST_MS - 1, nullptr) == 0 && !c.Players().empty());
        assert(c.Due(7, WAIT_FIRST_MS, nullptr) == 0 && c.Players().empty());
    }
    // A new line of the player stops the old burst; a follower that cannot speak: the next one.
    {
        Crowd c;
        Burst b;
        b.firstBot = 1;
        b.followers = {2, 3};
        c.Start(7, b, 0);
        c.Said(7, 1, "One", "yo", 100, 0);
        assert(c.Due(7, 100 + FOLLOW_MAX_MS, nullptr) == 2);
        c.Skip(7, 8000, 0);  // 3.4.2: asked before LAST_ASK_MS (12 s after the line)
        assert(c.Due(7, 8000 + FOLLOW_MIN_MS, nullptr) == 3);
        c.Stop(7);
        assert(c.Players().empty() && !c.Said(7, 3, "Three", "late", 20000, 0));
    }
    // A new burst: the bot asked last in the old one is not a follower of the new one (its first, say).
    {
        Crowd c;
        Burst b;
        b.firstBot = 1;
        b.followers = {2};
        c.Start(7, b, 0);
        c.Said(7, 1, "One", "yo", 100, 0);
        assert(c.Due(7, 100 + FOLLOW_MAX_MS, nullptr) == 2);
        Burst again;
        again.firstBot = 2;
        again.followers = {1};
        c.Start(7, again, 20000);
        assert(!c.IsFollower(7, 2) && c.EchoFor(7, 2).empty());
        assert(c.Said(7, 2, "Two", "hey", 21000, 0) && c.Due(7, 21000 + FOLLOW_MAX_MS, nullptr) == 1);
    }

    // Without the model, the bank follows only a line everyone can echo; else one bot answers (3.4.1).
    assert(BankFollows("hello") && BankFollows("howru") && BankFollows("thanks") && BankFollows("bye") &&
           BankFollows("laugh") && BankFollows("compliment"));
    assert(!BankFollows("fallback") && !BankFollows("fine") && !BankFollows("where") && !BankFollows("bot"));
    {
        // "anyone know a good spot ...?" (fallback) in a raid of 20: a burst of 3 is planned, the first bot answers,
        // the two followers say nothing (CrowdTick: no model, !BankFollows -> Skip), the burst ends: 1 answer.
        assert(Replies(true, Chat::Raid, 20, false, false, M, 0, 0) == 3);  // "what's up team": still up to 3
        Crowd c;
        Burst b;
        b.firstBot = 1;
        b.followers = {2, 3};
        b.intent = "fallback";
        c.Start(7, b, 0);
        assert(c.Said(7, 1, "One", "", 3000, 0));
        uint64_t const first = c.Due(7, 3000 + FOLLOW_MAX_MS, &b);
        assert(first == 2 && !BankFollows(b.intent));
        c.Skip(7, 11000, 0);
        // 3.4.2: the third would be asked 14 s after the line, past LAST_ASK_MS: none, the burst ends.
        assert(c.Due(7, 11000 + FOLLOW_MIN_MS, nullptr) == 0 && c.Players().empty());
    }

    // A copy, word for word (3.4.2): case and punctuation aside; a long line held whole in another; never a near one.
    assert(Copy("All good here!", "all good here") && Copy("Ready when you are.", "ready, when you are"));
    assert(Copy("ready when you are", "Yep, ready when you are, boss") && !Copy("ready now", "yep ready now boss"));
    assert(!Copy("all good here", "all good there") && !Copy("", "x") && !Copy("...", "!!!"));
    // The English probe of 02/12: "yeah" began 4 answers of 6; any language.
    {
        std::vector<std::string> const en = {"yeah alright, just chillin'. what's up?", "yeah, alright. just looting",
                                             "yeah i'm here. what's up?", "hi, what's up?", "good, you?"};
        assert(RepeatedFirstWords(en) == std::vector<std::string>{"yeah"});
        assert(RepeatedFirstWords({"tout va bien", "Tout va bien ici", "salut"}) == std::vector<std::string>{"tout"});
        assert(RepeatedFirstWords({"hola", "vale"}).empty() && RepeatedFirstWords({}).empty());
    }
    // StartOf: the first two words, not reused by the next spontaneous lines (18).
    assert(StartOf("Hey tout le monde, on y va ?") == "hey tout" && StartOf("sup") == "" &&
           StartOf("ça fait plaisir de te croiser") == StartOf("ça fait du bien"));
    // 3.4.2: the same end with another start (fictional lines).
    assert(Copy("Oh que c'est beau ici, explorons un peu la vall\xc3\xa9" "e, \xc3\xa7" "a te dit ?",
                "Salut ! Explorons un peu la vall\xc3\xa9" "e, \xc3\xa7" "a te dit ?"));
    assert(Copy("I love it, we should head to the camp", "Nice, we should head to the camp"));
    assert(!Copy("on part en donjon, \xc3\xa7" "a te dit ?", "une partie de p\xc3\xaa" "che, \xc3\xa7" "a te dit ?"));
    assert(!Copy("ready to go now", "i am ready to go later") && !Copy("we go now", "yes we go now"));
    assert(!Copy("je suis pr\xc3\xaat", "toi aussi je suis pr\xc3\xaat"));
    assert(Words("  Ça VA, toi ?  ") == "Ça va toi");
    {
        Crowd c;
        c.Heard(7, 1, "Ready when you are.", 1000);
        // The first bot of a burst: refused for a copy or near copy of another bot's answer (3.4.2-e: the bank answers
        // it then), never for the same start alone; its followers are, for all three.
        Burst b;
        b.firstBot = 2;
        b.followers = {3};
        c.Start(7, b, 1000);
        assert(c.Copies(7, 2, "ready when you are", 1500));  // the first, a copy
        assert(!c.Copies(7, 2, "ready when we pull the boss", 1500));  // the same start: fine for the first
        assert(!c.Copies(7, 1, "ready when you are", 1500));  // its own answer
        c.Said(7, 2, "Two", "hello", 1500, 0);
        c.Heard(7, 2, "hello", 1500);  // CoaLive::MindSay: Said and Heard together
        assert(c.Due(7, 1500 + FOLLOW_MAX_MS, nullptr) == 3);
        assert(c.Copies(7, 3, "ready when you are", 1000 + HEARD_MS - 1));
        assert(c.Copies(7, 3, "HELLO!", 20000));
        assert(!c.Copies(7, 3, "ready when you are", 1000 + HEARD_MS));  // 2 minutes later: no longer
        assert(!c.Copies(8, 3, "ready when you are", 2000));  // another player
        for (uint64_t i = 0; i < HEARD_MAX; ++i)
            c.Heard(7, 4, "line " + std::to_string(i), 3000);
        assert(!c.Copies(7, 3, "ready when you are", 4000));  // pushed out of the last HEARD_MAX
        assert(!Crowd().Copies(7, 3, "x", 0));  // no burst: never a copy
    }
    // 3.4.2-b, a test of 02/12: the same start in a burst, a bank line heard, SayBy.
    {
        Crowd c;
        Burst b;
        b.firstBot = 2;
        b.followers = {3};
        c.Start(7, b, 1000);
        c.Said(7, 2, "Two", "doing alright, just exploring. what about you?", 1500, 0);
        c.Heard(7, 2, "doing alright, just exploring. what about you?", 1500);
        assert(c.Due(7, 1500 + FOLLOW_MAX_MS, nullptr) == 3);
        assert(c.Copies(7, 3, "doing alright, just exploring the valley. it's pretty peaceful.", 9000));
        assert(!c.Copies(7, 3, "not bad, the valley is quiet today.", 9000));
        assert(c.SayBy(7, 3) == 1000 + SAY_LAST_MS && c.SayBy(7, 2) == 0 && c.SayBy(8, 3) == 0);
        c.Heard(7, 5, "salut, quoi de neuf ?", 9500);  // a bank line (CoaLive::BankTalk)
        std::vector<std::string> const heard = c.HeardTexts(7, 10000);
        assert(heard.size() == 2 && RepeatsHeard("Salut, quoi de neuf ?", heard) &&
               RepeatsHeard("salut, quoi de beau ?", heard) && !RepeatsHeard("salut, tu fais quoi ?", heard) && !RepeatsHeard("on continue la qu\xc3\xaate ?", heard));
        assert(c.HeardTexts(7, 1500 + HEARD_MS).size() == 1);
        // 3.4.2-g: a shared greeting is no repeat; the same start that says something still is.
        std::vector<std::string> const greeted = {"hey there, what's up?", "hi there, all good here."};
        assert(GreetingStart("hey there") && GreetingStart("salut tout") && !GreetingStart("doing alright") &&
               !GreetingStart(""));
        assert(!RepeatsHeard("hey there, heading somewhere?", greeted) &&
               !RepeatsHeard("hi there. exploring northshire valley for now.", greeted) &&
               RepeatsHeard("hey there, what's up?", greeted));
    }
    // Near the same in a burst (3.5): 60 % of the words, 3 words or more; a follower's near copy is refused.
    assert(Near("le paysage est beau aujourd'hui", "le paysage est sympa aujourd'hui"));
    assert(!Near("on part quand ?", "moi je suis pret") && !Near("lol oui", "lol oui ok"));
    // 3.4.2, the probe of 02/12: 70 % of the shorter answer's words.
    assert(Near("ouais ça roule, et toi ? toujours à vouloir tout faire, toi ?",
                "tout va bien, et toi ? toujours à vouloir tout faire, hein ?"));
    assert(Near("tout va bien pour moi, sondeur, tu fais quoi ?", "tout va bien, sondeur, toi aussi ? tu fais quoi là ?"));
    assert(!Near("prêt pour le boss, j'ai mes potions", "on attend le tank, il revient vite"));
    {
        Crowd c;
        Burst b;
        b.firstBot = 1;
        b.followers = {2};
        c.Start(7, b, 0);
        c.Said(7, 1, "One", "le paysage est beau aujourd'hui", 1000, 0);
        assert(c.Due(7, 1000 + FOLLOW_MAX_MS, nullptr) == 2);
        assert(c.Copies(7, 2, "Le paysage est sympa aujourd'hui !", 9500));
        assert(!c.Copies(7, 2, "ouais, il fait bon dehors", 9500));
    }
    // Guild chat (3.5): one bot; a line to everyone with 2 free bots or more, a second at 50 %; a named bot alone.
    assert(GuildReplies(false, 5, 0) == 2 && GuildReplies(false, 5, 49) == 2 && GuildReplies(false, 5, 50) == 1);
    assert(GuildReplies(true, 5, 0) == 1 && GuildReplies(false, 1, 0) == 1 && GuildReplies(false, 0, 0) == 1);
    assert(ChatOf(4) != Chat::Guild);  // CHAT_MSG_GUILD is never read as a group chat

    // A follower talking to a bot of the burst ("salut Feri"), not to the player: refused (3.5).
    assert(TalksToBot("salut Feri, bien vu", {"Feri"}) && TalksToBot("haha FERI", {"Feri Bot"}));
    assert(!TalksToBot("salut toi", {"Feri"}) && !TalksToBot("ferium", {"Feri"}) && !TalksToBot("al ok", {"Al"}));
    {
        Crowd c;
        Burst b;
        b.firstBot = 1;
        b.followers = {2};
        c.Start(7, b, 0);
        c.Said(7, 1, "Feri", "on y va", 1000, 0);
        assert(c.Due(7, 1000 + FOLLOW_MAX_MS, nullptr) == 2);
        assert(c.Copies(7, 2, "salut Feri !", 9500) && !c.Copies(7, 2, "carrement, je suis chaud", 9500));
        // A new line of the player: the follower's turn is over, its answer would come late (CoaMind drops it).
        c.Stop(7);
        assert(!c.IsFollower(7, 2));
    }
    // A follower refused: silent for a question, the bank for a hello; the first bot never (it falls on the bank),
    // so one bot always answers.
    {
        Crowd c;
        Burst b;
        b.firstBot = 1;
        b.followers = {2, 3};
        b.intent = "fallback";
        c.Start(7, b, 0);
        assert(!c.Quiet(7, 1));  // the first, before and after it spoke
        assert(c.Said(7, 1, "One", "all good", 1000, 0));
        assert(!c.Quiet(7, 1));
        assert(c.Due(7, 1000 + FOLLOW_MAX_MS, nullptr) == 2);
        assert(c.Quiet(7, 2) && !c.Quiet(7, 3));  // 3 is not asked yet
        c.Skip(7, 8000, 0);  // CoaLive::CrowdQuiet: the next one (3.4.2: within LAST_ASK_MS)
        assert(c.Due(7, 8000 + FOLLOW_MIN_MS, nullptr) == 3 && c.Quiet(7, 3));
        Crowd h;
        b.intent = "hello";
        h.Start(7, b, 0);
        h.Said(7, 1, "One", "hey", 1000, 0);
        assert(h.Due(7, 1000 + FOLLOW_MAX_MS, nullptr) == 2 && !h.Quiet(7, 2));  // the bank's short hello
        assert(!Crowd().Quiet(7, 2));  // no burst: the bank, as before
    }

    // A follower's answer later than SAY_LAST_MS after the player's line is dropped (3.4.2, the probe of 02/12: 19.6 s).
    {
        Crowd c;
        Burst b;
        b.firstBot = 1;
        b.followers = {2};
        b.chat = uint8_t(Chat::Guild);
        c.Start(9, b, 1000);
        c.Said(9, 1, "Ay", "salut toi", 3000, 0);
        uint64_t const asked = c.Due(9, 3000 + FOLLOW_MIN_MS, nullptr);
        assert(asked == 2 && c.FollowerInTime(9, 2, 1000 + SAY_LAST_MS) && !c.FollowerInTime(9, 2, 1001 + SAY_LAST_MS) &&
               !c.FollowerInTime(9, 1, 5000));
    }

    // A third answer too late for the model: the bank's short line, for a line everyone can echo only (3.4.2, the
    // probe of 02/12: RaidRepliesMax 3 and never a third answer with one worker).
    {
        for (char const* intent : {"howru", "fallback"})
        {
            Crowd c;
            Burst b;
            b.firstBot = 1;
            b.followers = {2, 3};
            b.intent = intent;
            b.chat = uint8_t(Chat::Raid);
            c.Start(9, b, 0);
            c.Said(9, 1, "Ay", "ça va bien", 4000, 0);
            Burst seen;
            assert(c.Due(9, 4000 + FOLLOW_MIN_MS, &seen) == 2 && !seen.bankOnly);
            c.Said(9, 2, "Bee", "tranquille ici", 12500, 0);
            uint64_t const third = c.Due(9, 12500 + FOLLOW_LATER_MAX_MS, &seen);
            if (std::string(intent) == "howru")
                assert(third == 3 && seen.bankOnly);
            else
                assert(third == 0);
        }
    }
    // The starts the next answer avoids: the other bots' last answers to the player, two words each.
    {
        Crowd c;
        c.Heard(9, 1, "Tout va bien pour moi, sondeur", 1000);
        c.Heard(9, 2, "salut Sondeur, tu fais quoi ?", 2000);
        c.Heard(9, 4, "tout va bien, et toi ?", 3000);
        std::vector<std::string> const s = c.Starts(9, 2, 4000);
        assert(s.size() == 2 && s[0] == "tout va" && s[1] == "tout");  // "tout" began 2 lines: alone too
        assert(c.Starts(9, 3, 4000).size() == 3 && c.Starts(9, 3, 1000 + HEARD_MS + 5000).empty());
        CoaMind::Sheet sh;
        sh.name = "Ay";
        sh.playerName = "Tester";
        sh.avoidStarts = s;
        assert(CoaMind::SheetText(sh, false).find("Others just started with \"tout va\"") != std::string::npos);
    }

    // The next bot's sheet: the answers said, in quotes, as data; one short line of its own.
    {
        std::string const t = CoaMind::CrowdText("Ay: all \"good\" here", false);
        assert(t.find("\"Ay: all good here\"") != std::string::npos && t.find("never repeat") != std::string::npos);
        assert(CoaMind::CrowdText("-", true).find("UNE phrase courte") != std::string::npos);
    }
    return 0;
}
