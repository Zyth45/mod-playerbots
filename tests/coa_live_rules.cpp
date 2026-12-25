#include "CoaLiveRules.h"

#include <cassert>
#include <random>
#include <set>

using namespace CoaLive;

namespace
{
std::mt19937 gen(42);
Rng const rng{[](uint32_t lo, uint32_t hi) { return std::uniform_int_distribution<uint32_t>(lo, hi)(gen); }};
Rng const always{[](uint32_t lo, uint32_t) { return lo; }};  // every roll succeeds, the first choice

Line L(uint32_t id, std::string situation, uint8_t locale, std::string text, uint8_t band = 0, bool rare = false)
{
    Line l;
    l.id = id;
    l.situation = std::move(situation);
    l.locale = locale;
    l.text = std::move(text);
    l.levelBand = band;
    l.rare = rare;
    return l;
}
}  // namespace

int main()
{
    // Placeholders and filling: a line with an empty placeholder is not said.
    assert((Placeholders("hey %player, %subzone is nice 100%") == std::vector<std::string>{"player", "subzone"}));
    std::string out;
    assert(Fill("hey %player in %subzone", {{"player", "Arthas"}, {"subzone", "Goldshire"}}, out) &&
           out == "hey Arthas in Goldshire");
    assert(!Fill("wts %item", {}, out));
    assert(!Fill("wts %item", {{"item", ""}}, out));
    assert(Fill("100% sure", {}, out) && out == "100% sure");

    // The bank: French first, English when the situation has no French line.
    Bank bank;
    bank.rules["greet_pass"] = {25, 600, 2500, 600, 20, 6, true};
    bank.Add(L(1, "greet_pass", 0, "hey"));
    bank.Add(L(2, "greet_pass", 0, "hi %player"));
    bank.Add(L(3, "greet_pass", 2, "salut"));
    bank.Add(L(4, "duel_won", 0, "gg"));
    bank.Add(L(5, "trade_wts", 0, "wts %item %price"));
    bank.Add(L(6, "greet_pass", 0, "lol", 0, true));
    bank.Add(L(7, "greet_pass", 0, "grats on 60", 4));
    assert(bank.LinesOf("greet_pass", 2)->size() == 1);
    assert(bank.LinesOf("duel_won", 2)->front().id == 4);
    assert(bank.LinesOf("nothing", 0) == nullptr);
    assert(bank.LineCount() == 7);

    // The draw skips a line whose placeholder has no value, rare lines without the rare roll, other level bands,
    // and the lines of the rings.
    for (int i = 0; i < 200; ++i)
    {
        Pick p = Draw(bank, "greet_pass", 0, 2, ARCH_NONE, false, nullptr, nullptr, {}, rng);
        assert(p.line && p.line->id == 1);
    }
    assert(!Draw(bank, "trade_wts", 0, 4, ARCH_NONE, false, nullptr, nullptr, {{"item", "[Linen]"}}, rng).line);
    std::set<uint32_t> seen;
    for (int i = 0; i < 400; ++i)
        seen.insert(Draw(bank, "greet_pass", 0, 4, ARCH_NONE, true, nullptr, nullptr, {{"player", "Jaina"}}, rng).line->id);
    assert((seen == std::set<uint32_t>{1, 2, 6, 7}));
    Ring botRing(2), channelRing(200);
    botRing.Push(1);
    channelRing.Push(2);
    // Both lines said already: the one said the longest ago, never silence for good (3.7).
    channelRing.Push(1);
    assert(channelRing.Age(1) == 0 && channelRing.Age(2) == 1 && channelRing.Age(3) == SIZE_MAX);
    {
        Ring const none(50);
        for (int i = 0; i < 50; ++i)
            assert(Draw(bank, "greet_pass", 0, 2, ARCH_NONE, false, &none, &channelRing, {{"player", "Jaina"}}, rng)
                       .line->id == 2);
    }
    // A place with 20 lines and a ring of 200: 500 draws, all said, and no line again within the 9 before it.
    {
        Bank twenty;
        for (uint32_t id = 1; id <= 20; ++id)
            twenty.Add(L(id, "dsim_lfm", 0, "line"));
        Ring place(200);
        for (int i = 0; i < 500; ++i)
        {
            Pick const p = Draw(twenty, "dsim_lfm", 0, 2, ARCH_NONE, false, nullptr, &place, {}, rng);
            assert(p.line && place.Age(p.line->id) >= 9);
            place.Push(p.line->id);
        }
    }

    // A new line that cannot be filled does not keep the situation silent.
    {
        Bank two;
        two.Add(L(1, "s", 0, "hey"));
        two.Add(L(2, "s", 0, "%subzone is nice"));
        Ring place(200);
        place.Push(1);
        assert(Draw(two, "s", 0, 2, ARCH_NONE, false, nullptr, &place, {}, rng).line->id == 1);
    }

    // The hour: "evening all" in the evening, "gn" at night, "morning" in the morning; "tonight" from noon.
    assert(DayPartOf("evening all") == DAY_EVENING && DayPartOf("Evening, %player!") == DAY_EVENING);
    assert(DayPartOf("bonsoir la guilde") == DAY_EVENING && DayPartOf("abend, was ist der plan?") == DAY_EVENING);
    assert(DayPartOf("LFG %dungeon, %role, free all evening") == DAY_ANY);
    assert(DayPartOf("morning all") == DAY_MORNING && DayPartOf("guten morgen ironforge") == DAY_MORNING);
    assert(DayPartOf("morning... or whatever time it is") == DAY_ANY);
    assert(DayPartOf("bonjour... ou bonsoir, je sais plus") == DAY_ANY);
    assert(DayPartOf("time for bed, gn") == DAY_NIGHT && DayPartOf("bonne nuit !") == DAY_NIGHT);
    for (char const* s : {"night all", "night!", "night all o/", "night %player", "nacht!", "nacht alle o/", "night night"})
        assert(DayPartOf(s) == DAY_NIGHT);
    for (char const* s : {"night elves are the best", "Night elf haben die besten ohren", "night shift reporting in", "night owls unite",
                          "nachtschicht meldet sich", "nachts farmen ist das beste", "bonjour la guilde"})
        assert(DayPartOf(s) == DAY_ANY);
    assert(DayPartOf("bonjour la guilde, qui est debout ce matin ?") == DAY_MORNING);
    assert(DayPartOf("what's the plan tonight?") == DAY_TONIGHT && DayPartOf("wer macht heut abend brd") == DAY_TONIGHT);
    assert(DayPartOf("razorfen downs morgen, lf heal") == DAY_ANY && DayPartOf("signed up") == DAY_ANY);
    assert(DayPartOf("") == DAY_ANY);
    assert(!FitsHour(DAY_EVENING, 9) && FitsHour(DAY_EVENING, 17) && FitsHour(DAY_EVENING, 4) && !FitsHour(DAY_EVENING, 5));
    assert(FitsHour(DAY_MORNING, 5) && !FitsHour(DAY_MORNING, 12) && !FitsHour(DAY_NIGHT, 19) && FitsHour(DAY_NIGHT, 5));
    assert(!FitsHour(DAY_TONIGHT, 11) && FitsHour(DAY_TONIGHT, 12) && FitsHour(DAY_EVENING, -1));
    {
        Bank hours;
        hours.Add(L(1, "guild_login", 0, "evening all"));
        hours.Add(L(2, "guild_login", 0, "hey all"));
        for (int i = 0; i < 100; ++i)
            assert(Draw(hours, "guild_login", 0, 2, ARCH_NONE, false, nullptr, nullptr, {}, rng, Who{0, 0, 0, 9}).line->id == 2);
        std::set<uint32_t> late;
        for (int i = 0; i < 100; ++i)
            late.insert(Draw(hours, "guild_login", 0, 2, ARCH_NONE, false, nullptr, nullptr, {}, rng, Who{0, 0, 0, 21}).line->id);
        assert(late.size() == 2);
    }
    botRing.Push(9);
    botRing.Push(10);  // the ring forgets the oldest id
    assert(!botRing.Has(1) && botRing.Size() == 2);

    // Soul weights: the trader says its typical line far more often.
    Bank souls;
    Line typical = L(1, "s", 0, "a");
    typical.weight[ARCH_TRADER] = 18;
    typical.weight[ARCH_QUESTER] = 3;
    souls.Add(typical);
    souls.Add(L(2, "s", 0, "b"));
    int trader = 0, quester = 0;
    for (int i = 0; i < 2000; ++i)
    {
        trader += Draw(souls, "s", 0, 1, ARCH_TRADER, false, nullptr, nullptr, {}, rng).line->id == 1;
        quester += Draw(souls, "s", 0, 1, ARCH_QUESTER, false, nullptr, nullptr, {}, rng).line->id == 1;
    }
    assert(trader > 1150 && quester < 500);

    // Slang: whole words and phrases only, never inside a placeholder.
    std::vector<std::pair<std::string, std::string>> slang;
    Bank sb;
    sb.AddSlang(0, "thanks", "thx");
    sb.AddSlang(0, "no problem", "np");
    sb.AddSlang(0, "congratulations", "gz");
    assert(sb.SlangOf(0).front().first == "congratulations");
    assert(Humanize("Thanks %player, no problem", {{"player", "Thanksgiver"}}, sb.SlangOf(0), 100, 0, false, always, out) &&
           out == "thx Thanksgiver, np");
    assert(Humanize("thanksgiving", {}, sb.SlangOf(0), 100, 0, false, always, out) && out == "thanksgiving");
    assert(Humanize("no problemo", {}, sb.SlangOf(0), 100, 0, false, always, out) && out == "no problemo");

    // Typos: at most one change, never in a filled placeholder, never three letters in a row.
    for (int i = 0; i < 2000; ++i)
    {
        assert(Humanize("Good luck with %item out there.", {{"item", "[Thunderfury]"}}, {}, 0, 100, false, rng, out));
        assert(out.find("[Thunderfury]") != std::string::npos);
        int diff = static_cast<int>(out.size()) - static_cast<int>(std::string("Good luck with [Thunderfury] out there.").size());
        assert(diff >= -1 && diff <= 1);
        for (size_t k = 2; k < out.size(); ++k)
            assert(!(out[k] == out[k - 1] && out[k] == out[k - 2] && AsciiLetter(out[k])));
    }
    // French: an accent may be forgotten.
    bool unaccented = false;
    for (int i = 0; i < 2000 && !unaccented; ++i)
    {
        assert(Humanize("bien jou\xC3\xA9 %player", {{"player", "\xC3\x89lodie"}}, {}, 0, 100, true, rng, out));
        assert(out.find("\xC3\x89lodie") != std::string::npos);
        unaccented = out == "bien joue \xC3\x89lodie";
    }
    assert(unaccented);
    assert(Humanize("hey", {}, {}, 0, 0, false, rng, out) && out == "hey");

    // Typing time: the rule's thinking time plus the length.
    Rule r{100, 1000, 2000, 0, 0, 0, true};
    for (int i = 0; i < 100; ++i)
    {
        uint32_t t = TypingMs(r, 10, 60, rng);
        assert(t >= 1600 && t <= 2600);
    }

    // Whispers: lower case already, punctuation and apostrophes become spaces, whole words only, by priority.
    Bank ib;
    ib.AddIntent(0, 70, "hello", "hi,hey,hello");
    ib.AddIntent(0, 10, "bot", "are you a bot,bot,npc");
    ib.AddIntent(0, 20, "group", "inv,group");
    ib.AddIntent(2, 10, "bot", "t es un bot,bot");
    assert(NormalizeWhisper("hey, are you a bot?!") == " hey are you a bot ");
    assert(Classify(NormalizeWhisper("hey, are you a bot?!"), ib.IntentsOf(0)) == "bot");
    assert(Classify(NormalizeWhisper("hi can u inv"), ib.IntentsOf(0)) == "group");
    assert(Classify(NormalizeWhisper("this is nice"), ib.IntentsOf(0)) == "fallback");  // "this" is not "hi"
    assert(Classify(NormalizeWhisper("botany"), ib.IntentsOf(0)) == "fallback");
    // A bot's " Bot" surname is not the question (3.4.1): only after a bot's first name, the real question stays.
    {
        auto const isBot = [](std::string const& w) { return w == "rowan"; };
        auto const intent = [&](char const* line) {
            return LineIntentOf(DropBotSurnames(NormalizeWhisper(line), isBot), ib.IntentsOf(0), ib.IntentsOf(2));
        };
        assert(DropBotSurnames(" hi rowan bot how are you ", isBot) == " hi rowan how are you ");
        assert(intent("hi rowan bot, how are you?") == "hello");
        assert(intent("are you a bot?") == "bot");
        assert(intent("rowan bot are you a bot?") == "bot");
        assert(intent("lol bot") == "bot");  // "lol" is no bot's name
        assert(intent("bot?") == "bot");
        assert(DropBotSurnames(" rowan bot rowan bot ", isBot) == " rowan rowan ");
        assert(DropBotSurnames(" rowan bots ", isBot) == " rowan bots ");
    }
    // A question is never "fine" (3.4.1: "a good spot ... ?" got "nice"); the player's "good" / "yes, all good" is.
    {
        Bank fb;
        fb.AddIntent(0, 30, "where", "where,how do i get,how to get,how do i find,how to find");
        fb.AddIntent(0, 62, "howru", "how are you,you good,u good");
        fb.AddIntent(0, 70, "hello", "hi,hey,hello,yo,sup");
        fb.AddIntent(0, 75, "fine", "fine,good,great,all good,yes,ok,nice");
        auto const intent = [&](char const* line, bool q) {
            return LineIntentOf(NormalizeWhisper(line), fb.IntentsOf(0), fb.IntentsOf(2), q);
        };
        assert(intent("anyone know a good spot to level around here?", true) == "fallback");
        assert(intent("anyone know a good spot to level around here", false) == "fine");  // no '?': as before
        assert(intent("good", false) == "fine" && intent("yes, all good", false) == "fine");
        assert(intent("you good?", true) == "howru");  // only "fine" changes
        assert(intent("hey, all good?", true) == "hello");
        assert(LineIntentOf(NormalizeWhisper("good"), fb.IntentsOf(0), fb.IntentsOf(2)) == "fine");  // default: no '?'
    }
    assert(Classify(NormalizeWhisper("t'es un bot ?"), ib.IntentsOf(2)) == "bot");
    assert(Classify(NormalizeWhisper("hello"), ib.IntentsOf(3)) == "hello");  // no locale 3: English

    // "where": the subject, longest first, without the little words.
    std::vector<std::string> const where{" where ", " how do i get "};
    std::vector<std::string> subj = WhereSubjects(NormalizeWhisper("hey where is the goldshire inn?"), where);
    assert((subj == std::vector<std::string>{"goldshire inn", "goldshire"}));
    subj = WhereSubjects(NormalizeWhisper("how do i get to stormwind"), where);
    assert((subj == std::vector<std::string>{"stormwind"}));
    subj = WhereSubjects(NormalizeWhisper("where is hogger the big bad gnoll"), where);
    assert(subj.size() == 4 && subj.front() == "hogger the big bad" && subj.back() == "hogger");
    assert(WhereSubjects(NormalizeWhisper("where?"), where).empty());
    assert(WhereSubjects(NormalizeWhisper("hello"), where).empty());
    std::vector<std::string> const ou{" ou est ", " où "};
    subj = WhereSubjects(NormalizeWhisper("ou est la forge"), ou);
    assert((subj == std::vector<std::string>{"forge"}));

    // A Trade announce of the bot (WTS item 2589): only a clear yes buys it.
    Bank ob;
    ob.AddIntent(0, 25, "craft", "can you make,craft,crafter,make me");
    ob.AddIntent(0, 40, "trade", "wts,wtb,buy,sell,selling,buying,price,how much");
    ob.AddIntent(0, 50, "where", "where,how do i get");
    ob.AddIntent(0, 70, "hello", "hi,hey,hello");
    auto buys = [&ob](std::string const& said)
    {
        std::string const n = NormalizeWhisper(said);
        return AcceptsOffer(Classify(n, ob.IntentsOf(0)), n, said, 2589);
    };
    assert(!buys("looking for a guild ?"));
    assert(!buys("where is stormwind ?"));
    assert(!buys("what level are you ?"));
    assert(!buys("lol"));
    assert(!buys("need help with a quest"));
    assert(!buys("|cffffffff|hitem:2590:0:0:0:0:0:0:0:0|h[linen cloth]|h|r ?"));  // another item
    assert(buys("wts? i'll take it"));
    assert(!buys("|cffffffff|hitem:2589:0:0:0:0:0:0:0:0|h[linen cloth]|h|r"));  // names the item, no yes
    assert(buys("how much ? sure send it"));
    assert(buys("ok envoie") && buys("oui je prends") && buys("deal"));
    // A price question is a question (a player's report: "how much was the wand?" got the wand COD).
    assert(!buys("how much ?") && !buys("how much for the wand?") && !buys("price?") && !buys("whats the price"));
    assert(!buys("ok how much?") && !buys("sure, how much is it?") && !buys("how much does it cost"));
    assert(!buys("|cffffffff|hitem:2589:0:0:0:0:0:0:0:0|h[linen cloth]|h|r ?"));
    assert(!buys("|cffffffff|hitem:2589:0:0:0:0:0:0:0:0|h[linen cloth]|h|r how much"));
    assert(!buys("combien ?") && !buys("c'est combien ?") && !buys("quel prix ?") && !buys("ça coûte combien ?"));
    assert(!buys("ok combien ?") && !buys("tu le vends combien ?"));
    assert(!buys("wts?") && !buys("do you sell it") && !buys("wtb"));        // a trade word alone
    assert(buys("ok") && buys("yes please") && buys("d'accord") && buys("ça marche"));
    assert(buys("combien ? ok je prends") && buys("how much? ok send it COD"));
    // A player's report (a61): "WTS [Linen Cloth]x7, 1s" -> "how much ?" -> "[Linen Cloth]" got the cloth COD. Now
    // the question and the link each get the price, and only a yes sends it.
    auto answer = [](std::string const& said)
    { return AnswerToOffer(NormalizeWhisper(said), said, 2589); };
    assert(answer("how much ?") == OfferAnswer::Quote);
    assert(answer("|cffffffff|hitem:2589:0:0:0:0:0:0:0:0|h[linen cloth]|h|r") == OfferAnswer::Quote);
    assert(answer("yes") == OfferAnswer::Yes);
    assert(answer("|cffffffff|hitem:2589:0:0:0:0:0:0:0:0|h[linen cloth]|h|r ?") == OfferAnswer::Quote);
    assert(answer("|cffffffff|hitem:2589:0:0:0:0:0:0:0:0|h[linen cloth]|h|r send it") == OfferAnswer::Yes);
    assert(answer("combien ?") == OfferAnswer::Quote && answer("oui") == OfferAnswer::Yes);
    assert(answer("|cffffffff|hitem:2590:0:0:0:0:0:0:0:0|h[wool cloth]|h|r") == OfferAnswer::Other);
    assert(answer("lol") == OfferAnswer::Other && answer("looking for a guild ?") == OfferAnswer::Other);
    {
        // A request to group in French on an English bank, and English on a French one (29/11)
        std::vector<Intent> en = {{10, "bot", SplitKeywords("bot")}, {20, "group", SplitKeywords("group,inv,join")},
                                  {70, "hello", SplitKeywords("hello,hi")}};
        std::vector<Intent> fr = {{20, "group", SplitKeywords("groupe,inv")}, {70, "hello", SplitKeywords("salut")}};
        assert(LineIntentOf(NormalizeWhisper("tu veux grouper avec nous ?"), en, fr) == "group");
        assert(LineIntentOf(NormalizeWhisper("salut, on groupe ?"), en, fr) == "group");
        assert(LineIntentOf(NormalizeWhisper("invite-moi stp"), en, fr) == "group");
        assert(LineIntentOf(NormalizeWhisper("tu viens avec moi ?"), en, fr) == "group");
        assert(LineIntentOf(NormalizeWhisper("salut"), en, fr) == "hello");
        assert(LineIntentOf(NormalizeWhisper("t es un bot ? invite moi"), en, fr) == "bot");
        assert(LineIntentOf(NormalizeWhisper("you want group with me ?"), fr, en) == "group");
        assert(LineIntentOf(NormalizeWhisper("c est quoi ton nom"), en, fr) == "fallback");
        // Not a request: the other bank's broad "group" keywords stay out, and /say never invites for these.
        assert(LineIntentOf(NormalizeWhisper("mon groupe de raid est nul"), en, fr) == "fallback");
        assert(LineIntentOf(NormalizeWhisper("mon groupe de raid est nul"), fr, en) == "fallback");  // own bank too now
        assert(LineIntentOf(NormalizeWhisper("my group sucks"), en, fr) == "fallback");
        assert(LineIntentOf(NormalizeWhisper("inv"), en, fr) == "group" && LineIntentOf(NormalizeWhisper("inv pls"), en, fr) == "group");
        assert(LineIntentOf(NormalizeWhisper("hi can u inv"), en, fr) == "group" && LineIntentOf(NormalizeWhisper("group?"), en, fr) == "group");
        // "guild" only on a request form (29/11, Thestin: two questions about its guild got a recruiting answer).
        std::vector<Intent> eng = {{15, "guild", SplitKeywords("guild,guilds,lf guild,join my guild,recruiting")},
                                   {20, "group", SplitKeywords("group,inv,join")}};
        std::vector<Intent> frg = {{15, "guild", SplitKeywords("guilde,guild,rejoindre ma guilde,recrute")},
                                   {20, "group", SplitKeywords("groupe,inv")}};
        assert(LineIntentOf(NormalizeWhisper("ahah this one look good ! your guild is cool ?"), eng, frg) == "fallback");
        assert(LineIntentOf(NormalizeWhisper("nah does your guild is a good place to be ?"), eng, frg) == "fallback");
        assert(LineIntentOf(NormalizeWhisper("ta guilde est sympa ?"), frg, eng) == "fallback");
        assert(LineIntentOf(NormalizeWhisper("c est quoi ta guilde ?"), frg, eng) == "fallback");
        assert(LineIntentOf(NormalizeWhisper("join my guild?"), eng, frg) == "guild");
        assert(LineIntentOf(NormalizeWhisper("are you recruiting?"), eng, frg) == "guild");
        assert(LineIntentOf(NormalizeWhisper("invite me to your guild"), eng, frg) == "guild");
        assert(LineIntentOf(NormalizeWhisper("tu veux rejoindre ma guilde ?"), frg, eng) == "guild");
        assert(LineIntentOf(NormalizeWhisper("je recrute pour ma guilde"), frg, eng) == "guild");
        assert(LineIntentOf(NormalizeWhisper("tu peux m'inviter dans ta guilde ?"), frg, eng) == "guild");
        // "trade" only about a price (29/11, Ardir: "and you have how much ilevel ?" got the bank's trade answer).
        std::vector<Intent> ent = {{40, "trade", SplitKeywords("wts,wtb,buy,sell,selling,buying,price,how much")}};
        std::vector<Intent> frt = {{40, "trade", SplitKeywords("vds,ach,wts,wtb,vends,vendre,achète,achete,acheter,prix,combien")}};
        auto talk = [&](char const* line) { return LineIntentOf(NormalizeWhisper(line), ent, frt) == "fallback"; };
        auto deal = [&](char const* line) { return LineIntentOf(NormalizeWhisper(line), ent, frt) == "trade"; };
        assert(talk("and you have how much ilevel ?") && talk("how much ilvl do you have?") && talk("how much hp u have"));
        assert(talk("how much time have you played?") && talk("how much dps do you do?") && talk("how old are you, how much years"));
        assert(talk("tu as combien de niveau ?") && talk("combien de temps tu joues ?") && talk("t as combien d ilvl ?"));
        assert(talk("combien de dps tu fais ?") && talk("you best item equip is ?"));
        assert(deal("how much for this?") && deal("how much ?") && deal("wts linen cloth") && deal("do you sell bags?"));
        assert(deal("combien pour ton sac ?") && deal("tu vends quoi ?") && deal("je vends du lin"));
        assert(deal("what's the price?") && deal("prix ?"));
        assert(!AsksGroup(NormalizeWhisper("mon groupe de raid est nul")));
        assert(!AsksGroup(NormalizeWhisper("je suis déjà groupé")));
        assert(!AsksGroup(NormalizeWhisper("je suis en groupe avec mes potes")));
        assert(!AsksGroup(NormalizeWhisper("j ai quitté mon groupe")));
        assert(!AsksGroup(NormalizeWhisper("je veux pas grouper")) && !AsksGroup(NormalizeWhisper("don't invite me")));
        // B (29/11, EXE final 5): the leader proposes a dungeon to its own party: no request to group, the model talks.
        assert(!AsksGroup(NormalizeWhisper("d accord et vous voulez faire une donjon ?")));
        assert(!AsksGroup(NormalizeWhisper("my raid group sucks")));
        assert(AsksGroup(NormalizeWhisper("tu veux pas grouper ?")) && AsksGroup(NormalizeWhisper("wanna group up?")));
        assert(AsksGroup(NormalizeWhisper("tu veux faire groupe avec moi ?")));
    }
    assert(AsksPrice(NormalizeWhisper("how much")) && AsksPrice(NormalizeWhisper("combien")) &&
           !AsksPrice(NormalizeWhisper("send it")));
    assert(DeclinesDeal(NormalizeWhisper("no thanks")) && DeclinesDeal(NormalizeWhisper("trop cher")) &&
           !DeclinesDeal(NormalizeWhisper("ok")));
    // German: the quotes ask for a "ja" (3.7: it sold nothing).
    for (char const* line : {"ja", "Ja!", "ja bitte", "ja, schick's"})
    {
        std::string low = line;
        low[0] = low[0] == 'J' ? 'j' : low[0];
        assert(ConfirmsDeal(NormalizeWhisper(low), low, 1) && !DeclinesDeal(NormalizeWhisper(low)));
    }
    for (char const* line : {"das ist ja teuer", "ja aber zu teuer", "ja nicht", "ja, was kostet das?", "naja", "nein",
                             "ja wie viel denn", "ok wie teuer?", "ok was kostet das", "ja moment", "ja warte mal",
                             "ja später", "ja gleich", "ja danke, kein interesse", "ja vielleicht", "ja mal sehen",
                             "ja wer bist du", "ja was denn", "ja keine lust"})
        assert(!ConfirmsDeal(NormalizeWhisper(line), line, 1));
    // A Trade offer is made to all: a lone yes takes it only once the bot told this player its price.
    {
        std::string const cloth = "|cffffffff|hitem:2589:0:0:0:0:0:0:0:0|h[linen cloth]|h|r";
        auto offer = [](std::string const& line, bool told) {
            return AnswerToOffer(NormalizeWhisper(line), line, 2589, told);
        };
        for (char const* line : {"ok", "yes", "oui", "sure", "k", "ja", "ja bitte"})
            assert(offer(line, false) == OfferAnswer::Quote && offer(line, true) == OfferAnswer::Yes);
        for (char const* line : {"send it", "deal", "je prends"})
            assert(offer(line, false) == OfferAnswer::Yes);
        assert(offer("ja " + cloth, false) == OfferAnswer::Yes && offer("ok " + cloth, false) == OfferAnswer::Yes);
        assert(offer("ja, was kostet das?", true) == OfferAnswer::Quote && offer("nein", true) == OfferAnswer::No);
        // A refusal wins over the "ok" before it, and over the strong words.
        for (char const* line : {"ok too expensive", "ok no thanks", "ok trop cher", "ok, zu teuer", "no deal", "nah",
                                 "yes but too much"})
            assert(offer(line, true) == OfferAnswer::No && offer(line, false) == OfferAnswer::No);
        assert(offer("no thanks " + cloth, true) == OfferAnswer::No);
        assert(offer("no, how much ?", true) == OfferAnswer::Quote);
        // The price counts once said, for 5 minutes.
        PriceSaid said;
        assert(!PriceHeard(said, false, 1000));
        NotePrice(said, false, 5000);
        assert(!PriceHeard(said, true, 4000) && !PriceHeard(said, false, 4999));
        assert(!PriceHeard(said, true, 5100));  // due, its line not played yet
        assert(PriceHeard(said, false, 5000) && PriceHeard(said, false, 5000 + PRICE_HOLDS_MS - 1));
        assert(!PriceHeard(said, false, 5000 + PRICE_HOLDS_MS));
        NotePrice(said, true, 100000);  // asked again: the first one still counts, for longer
        assert(PriceHeard(said, false, 50000) && PriceHeard(said, false, 100000 + PRICE_HOLDS_MS - 1));
        NotePrice(said, false, 900000);  // asked again too late: from the new one only
        assert(!PriceHeard(said, false, 899999) && PriceHeard(said, false, 900000));
        assert(offer("lol", false) == OfferAnswer::Other && offer("ja vielleicht", true) == OfferAnswer::Other);
    }
    for (char const* line : {"nein", "nee danke", "zu teuer"})
        assert(DeclinesDeal(NormalizeWhisper(line)));
    // An artisan's quote: "can you make it?" is not a yes; only the strong words ship at once.
    assert(!SaysSendIt(NormalizeWhisper("can you make a wand?")) && !SaysSendIt(NormalizeWhisper("ok how much")));
    assert(SaysSendIt(NormalizeWhisper("make me one, send it cod")) && SaysSendIt(NormalizeWhisper("fais-m'en une, envoie")));

    // "looking for a guild?": the answer matches what an invite would do.
    assert(GuildAnswer(true, true) == "wh_guild_has" && GuildAnswer(true, false) == "wh_guild_has");
    assert(GuildAnswer(false, true) == "wh_guild_free");
    assert(GuildAnswer(false, false) == "wh_guild_neutral");
    ob.AddIntent(0, 15, "guild", "guild,looking for a guild,want to join,recruiting");
    assert(Classify(NormalizeWhisper("looking for a guild ?"), ob.IntentsOf(0)) == "guild");
    assert(!buys("looking for a guild ?"));

    // Off, no whisper is ever taken: the 2.9.5 path (commands, free chat replies) stays exactly as it was.
    for (int mask = 0; mask < 8; ++mask)
        assert(!TakesWhisper(false, mask & 1, mask & 2, mask & 4));
    // On, only a real player's whisper to a random bot, never its master's, never a bot's.
    assert(TakesWhisper(true, true, true, false));
    assert(!TakesWhisper(true, true, true, true));
    assert(!TakesWhisper(true, false, true, false));
    assert(!TakesWhisper(true, true, false, false));

    // Pace: the bot's cooldown, the scope's cooldown and the cap per 10 minutes of a channel.
    Pacer pacer;
    Rule g{100, 0, 0, 600, 20, 3, true};
    assert(pacer.Allowed(g, 1, "greet_pass", "zone1", 0, 1000));
    pacer.Said(1, "greet_pass", "zone1", 0, 1000);
    assert(!pacer.Allowed(g, 1, "greet_pass", "zone1", 0, 1100));   // bot cooldown
    assert(!pacer.Allowed(g, 2, "greet_pass", "zone1", 0, 1010));   // scope cooldown
    assert(pacer.Allowed(g, 2, "greet_pass", "zone1", 0, 1020));
    assert(pacer.Allowed(g, 2, "greet_pass", "zone2", 0, 1010));    // another place
    pacer.Said(2, "greet_pass", "zone1", 0, 1020);
    pacer.Said(3, "greet_pass", "zone1", 0, 1040);
    assert(!pacer.Allowed(g, 4, "greet_pass", "zone1", 0, 1060));   // 3 in 10 minutes
    assert(pacer.Allowed(g, 4, "greet_pass", "zone1", 0, 1601));    // the first one is 10 minutes old
    assert(pacer.Allowed(g, 1, "greet_pass", "zone1", 0, 1601));
    pacer.Prune(1000 + 86400 + 100);
    assert(pacer.Size() == 0);

    // Chance to react.
    assert(ReactPct(r, -1, 1.0f) == 100);
    Rule c{40, 0, 0, 0, 0, 0, true};
    assert(ReactPct(c, -1, 1.0f) == 40);
    assert(ReactPct(c, 50, 1.0f) == 40);
    assert(ReactPct(c, 100, 1.0f) == 60);
    assert(ReactPct(c, -1, PopulationFactor(0)) == 8);
    assert(PopulationFactor(3) == 1.0f && PopulationFactor(30) == 1.0f);
    assert(FormatMoney(125000) == "12g 50s" && FormatMoney(120000) == "12g" && FormatMoney(7500) == "75s" &&
           FormatMoney(8) == "8c" && FormatMoney(0) == "0c" && FormatMoney(10099) == "1g");
    assert(LevelBand(1) == 1 && LevelBand(19) == 1 && LevelBand(20) == 2 && LevelBand(59) == 3 && LevelBand(60) == 4);
    // Night bank: situations, filters, rules, conversations.
    {
        assert(NightSituation(CH_GENERAL, "idle_class") == "night_zone");
        assert(NightSituation(CH_WORLD, "idle_lfg") == "night_world");
        assert(NightSituation(CH_PARTY, "dgn_boss_kill") == "night_dgn_boss_kill");
        assert(NightSituation(CH_GENERAL, "thread").empty() && NightSituation(7, "idle_general").empty());

        Bank night;
        Line mage = L(900001, "night_zone", 2, "Les mages ont froid");
        mage.channel = CH_GENERAL;
        mage.cls = 8;
        night.Add(mage);
        Line elwynn = L(900002, "night_zone", 2, "Encore les kobolds de %zone");
        elwynn.channel = CH_GENERAL;
        elwynn.zone = 12;
        night.Add(elwynn);
        Who const warriorInDurotar{2, 1, 14};
        assert(!Draw(night, "night_zone", 2, 1, ARCH_NONE, false, nullptr, nullptr, {{"zone", "Durotar"}}, rng,
                     warriorInDurotar).line);
        Who const mageInElwynn{1, 8, 12};
        std::set<uint32_t> got;
        for (int i = 0; i < 50; ++i)
            got.insert(Draw(night, "night_zone", 2, 1, ARCH_NONE, false, nullptr, nullptr, {{"zone", "Elwynn"}}, rng,
                            mageInElwynn).line->id);
        assert(got.size() == 2);
        // Without a Who (the old callers), the filtered lines stay out.
        assert(!Draw(night, "night_zone", 2, 1, ARCH_NONE, false, nullptr, nullptr, {{"zone", "Elwynn"}}, rng).line);

        Line pull = L(900003, "night_dgn_pull_big", 0, "big pull");
        pull.channel = CH_PARTY;
        night.Add(pull);
        night.rules["general_chat"] = Rule{40, 1, 2, 3, 4, 0, true};
        night.rules["night_world"] = Rule{5, 1, 2, 3, 4, 0, true};  // the bank's own rule wins
        AddNightRules(night);
        assert(night.RuleOf("night_zone")->chancePct == 40 && night.RuleOf("night_thread")->chancePct == 40);
        assert(night.RuleOf("night_world")->chancePct == 5 && night.RuleOf("night_dgn_pull_big"));

        Thread tank;
        tank.levelBand = 1;
        tank.steps = {{1, "Je cherche un tank pour Deadmines"}, {2, "je peux tanker"}};
        night.threads[CH_GENERAL][2].push_back(tank);
        Thread trio;
        trio.steps = {{1, "a"}, {2, "b"}, {3, "c"}};
        night.threads[CH_GENERAL][0].push_back(trio);
        assert(DrawThread(night, CH_GENERAL, 2, 1, mageInElwynn, 2, rng)->Speakers() == 2);
        assert(!DrawThread(night, CH_GENERAL, 2, 3, mageInElwynn, 5, rng));  // the French one is of band 1
        assert(DrawThread(night, CH_GENERAL, 0, 3, mageInElwynn, 3, rng) == &night.threads[CH_GENERAL][0][0]);
        assert(!DrawThread(night, CH_GENERAL, 0, 3, mageInElwynn, 2, rng));  // three speakers, two bots
        assert(!DrawThread(night, CH_WORLD, 0, 3, mageInElwynn, 3, rng));

        // A conversation of one speaker (11 in the 3.0.17 night bank): drawn, but no bot is answered (%player), and
        // no step reads the cast past its end (3.1.3 to 3.4: the world crashed in Values on cast[1]).
        Thread alone;
        alone.steps = {{1, "anyone knows a good spot for farming gold in %zone?"}, {1, "ty, ill check it out."}};
        Bank solo;
        solo.threads[CH_GENERAL][0].push_back(alone);
        Thread const* drawn = DrawThread(solo, CH_GENERAL, 0, 3, mageInElwynn, 4, rng);
        assert(drawn && drawn->Speakers() == 1);
        for (ThreadStep const& step : drawn->steps)
        {
            size_t const at = CastIndex(step.speaker, 1);
            assert(at == 0 && AnsweredIndex(at, 1) == -1);
        }
        // Every speaker of every cast stays inside it; the one answered is another bot of the cast.
        for (size_t cast = 1; cast <= 3; ++cast)
            for (uint32_t raw : {0u, 1u, 2u, 3u, 4u, 255u})
            {
                uint8_t const speaker = ThreadSpeaker(raw);
                assert(speaker >= 1 && speaker <= THREAD_SPEAKERS_MAX);
                size_t const at = CastIndex(uint8_t(raw), cast);
                assert(at < cast);
                int const answered = AnsweredIndex(at, cast);
                assert(cast == 1 ? answered == -1 : (answered >= 0 && size_t(answered) < cast && size_t(answered) != at));
            }
        assert(ThreadSpeaker(0) == 1 && ThreadSpeaker(2) == 2 && ThreadSpeaker(9) == 3);
        assert(CastIndex(0, 2) == 0 && CastIndex(3, 2) == 1 && CastIndex(2, 3) == 1);
    }

    // Trade pace: 30 to 90 s for one a minute, never under 5 s; a speaker not heard lately.
    {
        assert(TradeGapMs(0, rng) == 0);
        for (int k = 0; k < 200; ++k)
        {
            uint32_t const gap = TradeGapMs(1, rng);
            assert(gap >= 30000 && gap <= 90000);
            uint32_t const g3 = TradeGapMs(3, rng);
            assert(g3 >= 10000 && g3 <= 30000);
        }
        assert(TradeGapMs(100, rng) >= 5000);
        std::vector<uint64_t> const ids{11, 22, 33};
        for (int k = 0; k < 50; ++k)
            assert(PickSpeaker(3, ids, {11, 33}, rng) == 1);
        assert(PickSpeaker(3, ids, {11, 22, 33}, rng) < 3);  // everyone heard lately: anyone
        assert(PickSpeaker(0, {}, {}, rng) == SIZE_MAX);
    }

// 29/11: a French line from an enUS client gets French; a request to group gets its reason, never a draw.
    {
        auto nw = [](char const* line) { return NormalizeWhisper(line); };
        // The language of a line, never of the item it links (3.7: "combien [robe of the magi]" read as English).
        {
            std::string const robe = "|cff1eff00|hitem:14152:0:0:0:0:0:0:0:60|h[robe of the magi and you]|h|r";
            assert(WithoutLinks("kannst du mir " + robe + " machen?") == "kannst du mir     machen?");
            assert(WithoutLinks("|cff1eff00|Hitem:14152:0|h[Robe of the Magi]|h|r x2") == "    x2");
            assert(WithoutLinks("no link") == "no link" && WithoutLinks("").empty() && WithoutLinks("a|") == "a|");
            assert(WithoutLinks("|cff") == " " && WithoutLinks("|hitem:1") == " item:1");
            assert(NormalizeWhisper(WithoutLinks("tu peux faire " + robe + " ?")) == " tu peux faire ");
            assert(LineLocaleOf(NormalizeWhisper("tu fais " + robe), 0) == 0 && LineLocaleOf(NormalizeWhisper(WithoutLinks("tu fais " + robe)), 0) == 2);
            assert(NormalizeWhisper(WithoutLinks(robe)) == " ");
            assert(NormalizeWhisper(WithoutLinks("combien " + robe + " ?")) == " combien ");
            // The deal itself reads the whole line, its link kept.
            std::string const send = "make me " + robe + ", send it cod";
            assert(SaysSendIt(NormalizeWhisper(send)) && ConfirmsDeal(" oui ", "oui", 14152));
        }
        assert(LineLocaleOf(nw("salut, tu fais quoi de beau ?"), 0) == 2 && LineLocaleOf(nw("on groupe ?"), 0) == 2);
        assert(LineLocaleOf(nw("tu veux grouper ?"), 0) == 2 && LineLocaleOf(nw("ça va ?"), 0) == 2);
        assert(LineLocaleOf(nw("what's your class?"), 2) == 0 && LineLocaleOf(nw("hey, wanna group?"), 2) == 0);
        assert(LineLocaleOf(nw("don't know"), 0) == 0 && LineLocaleOf(nw("ok"), 2) == 2 && LineLocaleOf(nw("ok"), 0) == 0);
        std::vector<Intent> const none;
        assert(AsksGroup(nw("tu veux grouper ?")) && AsksGroup(nw("on groupe ?")));
        assert(LineIntentOf(nw("tu veux grouper ?"), none, none) == "group" &&
               LineIntentOf(nw("on groupe ?"), none, none) == "group");
        assert(std::string(GroupAnswer(false, false, false, 2, false, false, false)) == "wh_group_yes");
        assert(std::string(GroupAnswer(true, false, false, 0, false, false, true)) == "wh_group_no_busy");
        assert(std::string(GroupAnswer(false, true, false, 0, false, false, true)) == "wh_group_no_busy");
        assert(std::string(GroupAnswer(false, false, true, 0, false, false, true)) == "wh_group_no_busy");
        assert(std::string(GroupAnswer(false, false, false, -6, false, false, true)) == "wh_group_no_level");
        assert(std::string(GroupAnswer(false, false, false, 0, true, false, true)) == "wh_group_invite_me");
        assert(std::string(GroupAnswer(false, false, false, 0, true, true, true)) == "wh_group_no_full");
        assert(std::string(GroupAnswer(false, false, false, 0, true, false, false)) == "wh_group_no");
    }

    // The channel a line is said on: the caller's option over the situation's (the bank's "wh_" answer to a party
    // line went out as a whisper since 13/11).
    assert(SaidOn(CH_WHISPER, false, true, false) == CH_PARTY);
    assert(SaidOn(CH_WHISPER, true, false, false) == CH_NEAR);
    assert(SaidOn(CH_PARTY, false, false, true) == CH_WHISPER);
    assert(SaidOn(CH_TRADE, false, false, false) == CH_TRADE);
    assert(SaidOn(CH_NEAR, true, true, false) == CH_PARTY);
    // Night bank LFG lines: the level and class named are the speaker's own (a level 34 Necromancer said "33 paladin").
    assert(NightSelfLfg("idle_lfg", "lfg razorfen kraul, 33 paladin, 2 heals") == "lfg razorfen kraul, %level %class, 2 heals");
    assert(NightSelfLfg("idle_lfg", "lfg stockade, 35 mage lvl, ty") == "lfg stockade, %level %class, ty");
    assert(NightSelfLfg("idle_lfg", "zul'farrak lfg, anyone need a lvl 48 druid") ==
           "zul'farrak lfg, anyone need a %level %class");
    assert(NightSelfLfg("idle_lfg", "53 warr lfg 40+ group") == "%level %class lfg 40+ group");
    // 3.6.2: the class first ("druid lvl 50", the night bank's lines 5035 and 5042).
    assert(NightSelfLfg("idle_lfg", "lfg blackrock depths, druid lvl 50, hi there everyone") ==
           "lfg blackrock depths, %level %class, hi there everyone");
    assert(NightSelfLfg("idle_lfg", "hi, hunter lvl 50 lfg, need healers") == "hi, %level %class lfg, need healers");
    assert(NightSelfLfg("idle_lfg", "lfg, mage level 30 here") == "lfg, %level %class here");
    assert(NightSelfLfg("idle_lfg", "lfg, rogue lvl, need tank") == "lfg, rogue lvl, need tank");
    // Counts and other events stay: "3 dps", "2 heals", someone else's level and class.
    assert(NightSelfLfg("idle_lfg", "lfg deadmines, need 3 dps") == "lfg deadmines, need 3 dps");
    assert(NightSelfLfg("idle_server", "just lost a duel to a level 5 rogue") == "just lost a duel to a level 5 rogue");
    assert(NightSelfLfg("idle_lfg", "lfg any, 30 mages wanted") == "lfg any, 30 mages wanted");
    // The guild congratulates at the round levels only, even when several levels come at once.
    assert(GuildMilestone(9, 10, 10) == 10);
    assert(GuildMilestone(9, 11, 10) == 10);
    assert(GuildMilestone(8, 31, 10) == 30);
    assert(GuildMilestone(10, 11, 10) == 0);
    assert(GuildMilestone(11, 19, 10) == 0);
    assert(GuildMilestone(1, 2, 10) == 0);
    assert(GuildMilestone(20, 19, 10) == 0);
    assert(GuildMilestone(11, 12, 1) == 12);
    assert(GuildMilestone(9, 10, 0) == 0);
    // A guild member comes online (3.7). A bot has no PlayerbotAI yet at its login: only its session tells it from a
    // player. "No PlayerbotAI" alone (the rule before) made it a player: greeted, and counted as a reader.
    {
        bool const player = ReadsGuildChat(false, false);
        bool const botAtLogin = ReadsGuildChat(true, false);
        assert(player && !botAtLogin && !ReadsGuildChat(true, true) && !ReadsGuildChat(false, true));
        assert(OnGuildLogin(player, false, false) == GuildLogin::Greeted);
        assert(OnGuildLogin(player, false, true) == GuildLogin::Greeted);
        assert(OnGuildLogin(botAtLogin, true, false) == GuildLogin::Nothing);  // nobody to read it
        assert(OnGuildLogin(botAtLogin, true, true) == GuildLogin::SaysHello);
        assert(OnGuildLogin(botAtLogin, false, true) == GuildLogin::Nothing);  // an alt or a class bot
    }
    return 0;
}
