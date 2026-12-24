// CoA 3.4, IA MIND+ L2: the game side kept by CoA Live (CoaLiveMindRules.h).
#include "CoaAckHush.h"
#include "CoaLiveMindRules.h"

#include <cassert>
#include <cctype>

using namespace CoaLiveMindRules;

int main()
{
    // A playerbots command stays a command.
    std::set<std::string> const commands = {"follow", "stay", "attack", "q", "summon"};
    assert(IsCommand("follow", commands) && IsCommand("  stay here please", commands) && IsCommand("q 123", commands));
    // 3.4.2: "qui tank ?" answered by the code (fictional names).
    assert(RoleAnswer(ROLE_TANK, true, {}, false, true) == "c'est moi qui tank");
    assert(RoleAnswer(ROLE_TANK, true, {"Kael"}, false, false) == "me, with Kael");
    assert(RoleAnswer(ROLE_TANK, false, {"Kael", "Alex"}, false, true) == "les tanks : Kael et Alex");
    assert(RoleAnswer(ROLE_HEAL, false, {"Mira"}, false, false) == "healer: Mira");
    assert(RoleAnswer(ROLE_HEAL, false, {"A", "B", "C", "D", "E"}, false, false) == "healers: A, B, C, D and more");
    assert(RoleAnswer(ROLE_TANK, false, {}, true, true) == "c'est toi le tank !");
    // 3.4.2-b: nobody holding the role, a careful line, "in the raid" in one; Spanish too.
    assert(RoleAnswer(ROLE_HEAL, false, {}, false, false) == "nobody's set as healer right now");
    assert(RoleAnswer(ROLE_HEAL, false, {}, false, 1, true) == "personne n'est en soin dans le raid pour l'instant");
    assert(RoleAnswer(ROLE_TANK, false, {}, false, 0, true) == "nobody in the raid is set as tank right now");
    assert(RoleAnswer(ROLE_TANK, false, {}, false, 2, false) == "nadie va de tanque por ahora");
    assert(RoleAnswer(ROLE_HEAL, false, {"Mira", "Alex"}, false, 2, true) == "sanadores: Mira y Alex");
    assert(RoleAnswer(ROLE_TANK, true, {}, false, 2, true) == "yo hago de tanque");
    assert(AsksRole(" quien es el tanque ", true) == ROLE_TANK && AsksRole(" hay sanador ", true) == ROLE_HEAL);
    assert(AsksRole(" \xc2\xbfqui\xc3\xa9n cura ", true) == ROLE_HEAL);
    // German (3.6.1): asked and answered by the code.
    assert(AsksRole(" wer tankt ", false) == ROLE_TANK && AsksRole(" gibt es einen heiler ", false) == ROLE_HEAL);
    assert(RoleAnswer(ROLE_TANK, true, {}, false, 3, false) == "ich tanke");
    assert(RoleAnswer(ROLE_HEAL, false, {"Mira", "Alex"}, false, 3, true) == "Heiler: Mira und Alex");
    assert(RoleAnswer(ROLE_TANK, false, {}, false, 3, true) == "im Raid ist gerade niemand als Tank eingeteilt");
    assert(RoleAnswer(ROLE_HEAL, false, {}, true, 3, false) == "du bist der Heiler!");
    assert(AsksRank(" was ist mein rang ", true) && AsksRank(" welchen rang habe ich ", false));
    assert(RankAnswer(0, 3) == "du bist der Gildenmeister, klar" && RankAnswer(2, 3) == "du bist Mitglied der Gilde");
    assert(AsksLeader(" wer ist der gildenmeister ") && LeaderAnswer("Rowan", false, false, 3) == "das ist Rowan");
    assert(AwayAnswer("Rowan", 3) == "Rowan ist gerade nicht online");
    assert(AsksRank(" \xc2\xbfqu\xc3\xa9 rango tengo aqu\xc3\xad ", true));
    // 3.4.2-b: "what is my rank here?" answered by the code, the player's rank (the probe's master got "plain member").
    assert(AsksRank(" what is my rank here ", true) && AsksRank(" je suis quel rang ici ", true));
    assert(AsksRank(" c est quoi mon rang ", false) && AsksRank(" cual es mi rango ", true));
    assert(!AsksRank(" quel rang a kael ", true) && !AsksRank(" nice rank up ", false) && !AsksRank(" hello ", true));
    // 3.4.2-e B2/B1: who leads the guild, a member not online.
    assert(AsksLeader(" who is the guild master ") && AsksLeader(" c est qui le chef ") &&
           AsksLeader(" \xc2\xbfqui\xc3\xa9n es el l\xc3\xad" "der ") && AsksLeader(" whos the gm "));
    assert(!AsksLeader(" who wants to tank ") && !AsksLeader(" le chef est cool ") && !AsksLeader(" what rank am i "));
    assert(LeaderAnswer("Kael", false, false, 0) == "that's Kael" && LeaderAnswer("Kael", true, false, 1) ==
           "c'est toi, bien s\xc3\xbbr" && LeaderAnswer("Kael", false, true, 2) == "soy yo" && LeaderAnswer("", false, false, 0).empty());
    assert(AwayAnswer("Mira", 0) == "Mira's not online right now");
    assert(RankAnswer(0, 0) == "you're the guild master, of course");
    assert(RankAnswer(0, 1) == "tu es le chef de la guilde, bien s\xc3\xbbr");
    assert(RankAnswer(1, 2) == "eres oficial de la hermandad" && RankAnswer(4, 0) == "you're a member of the guild");
    assert(RoleAnswer(ROLE_DPS, true, {}, false, false).empty());
    assert(!IsCommand("how are you?", commands) && !IsCommand("", commands) && !IsCommand("following you!", commands));

    // A whisper to a bot of the player's own group: talk only when it can be no command.
    assert(TalkToOwnBot("salut !", commands) && TalkToOwnBot("what is your class ?", commands));
    assert(!TalkToOwnBot("follow", commands) && !TalkToOwnBot("q 123", commands) && !TalkToOwnBot("@tank attack", commands));
    assert(!TalkToOwnBot("#a stay", commands) && !TalkToOwnBot("+dps", commands) && !TalkToOwnBot("-loot", commands));
    assert(!TalkToOwnBot("u |cffffffff|hitem:2590|h[wool]|h|r", commands) && !TalkToOwnBot("  ", commands));
    assert(!TalkToOwnBot("follow\\\\stay", commands));

    // 3.4, a Warsong raid of 9 random bots: SquidBots Lite whispers "co ?" to each member of unknown role, again every
    // 30 s; no whisper of the addon is talk (every form it sends, SquidBotsLite a42b7aa), so no bot answers it with the
    // model or the bank. The table: ChatTriggerContext::supports() of the module (its creators' keys).
    {
        std::set<std::string> const table = {
            "open items", "unlock items", "unlock traded item", "quests", "stats", "mount", "leave", "rep",
            "reputation", "pvp stats", "log", "los", "rpg status", "rpg do quest", "aura", "drop", "share", "q",
            "ll", "ss", "loot all", "add all loot", "release", "teleport", "taxi", "repair", "emblems", "u", "use",
            "c", "items", "inventory", "inv", "e", "equip", "ue", "s", "b", "r", "t", "nt", "talents", "wcr",
            "mission", "alt", "tank", "loot pet", "wildcard", "spells", "co", "nc", "de", "trainer", "maintenance",
            "remove glyph", "autogear", "autogear bis", "equip upgrade", "attack", "pull", "pull back", "pull rti",
            "chat", "accept", "home", "reset botAI", "destroy", "emote", "buff", "help", "gb", "gbank", "bank",
            "follow", "move from group", "stay", "flee", "grind", "tank attack", "talk", "enter vehicle",
            "leave vehicle", "cast", "castnc", "invite", "lfg", "spell", "rti", "revive", "runaway", "warning",
            "position", "summon", "who", "save mana", "max dps", "attackers", "target", "formation", "stance",
            "cancel tree form", "cancel travel form", "cancel bear form", "cancel dire bear form", "cancel cat form",
            "cancel moonkin form", "cancel aquatic form", "sendmail", "mail", "outfit", "go", "ready", "rebuff",
            "debug", "cdebug", "cs", "wts", "hire", "craft", "flag", "range", "ra", "give leader", "cheat",
            "ginvite", "guild promote", "guild demote", "guild remove", "guild leave", "rtsc", "drink", "dps",
            "disperse", "calc", "qi", "wipe", "tame", "glyphs", "glyph equip", "pet", "pet attack", "roll",
            "wait for attack time", "focus heal"};
        std::vector<std::string> const addon = {
            "co ?", "nc ?", "co?", "nc?", "talents?", "CO ?", "  co ?  ", "co +dps", "co -aoe", "nc +loot", "nc -loot", "talents ?",
            "talents options", "talents tree", "talents autopick", "talents learn 1 2 3", "mount ?", "mount 12345",
            "mount clear", "quests all", "stats", "c", "bank", "bank -|cff1eff00|hitem:2589|h[linen cloth]|h|r",
            "bank |hitem:2589|h[linen cloth]|h", "e |hitem:2589|h[x]|h", "u |hitem:2589|h[x]|h", "ue |hitem:1|h[x]|h",
            "t |hitem:2589|h[linen cloth]|h", "drop |hquest:12|h[x]|h", "destroy |hitem:1|h[x]|h",
            "autogear", "follow", "stay", "summon", "cast |hspell:2061|h[flash heal]|h on tester",
            "mission watch", "mission unwatch", "mission stop", "mission can", "mission order 2589 20",
            "wcr", "talents spec list", "@tank co ?", "#2 follow", "+dps", "~aoe"};
        int talk = 0;
        for (int bot = 0; bot < 9; ++bot)        // the raid's 9 bots
            for (int wave = 0; wave < 3; ++wave)  // join, "2 players have joined", "begins in 1 minute"
                for (std::string p : addon)
                {
                    for (char& ch : p)
                        ch = char(std::tolower((unsigned char)ch));
                    talk += !BotQuery(p, table);
                }
        assert(talk == 0);
        // 3.5, issue #72 (AiPlayerbot.CoaMind.IncludeAlts): a whisper to the player's own alt reaches the model only
        // when it is no command (OnWhisper: BotQuery, then MindBot, then TalkToOwnBot), never a command of the table.
        {
            auto const toModel = [&](std::string const& line, bool randomBot, bool alts, bool own) {
                return !BotQuery(line, table) && MindBot(randomBot, alts, own) && own && TalkToOwnBot(line, table);
            };
            for (std::string const& command : table)
            {
                assert(!toModel(command, false, true, true));
                if (command.find(' ') == std::string::npos)  // "co ?", "stats ?": a one-word command and its "?"
                    assert(!toModel(command + " ?", false, true, true));
            }
            for (char const* command : {"follow me", "stay here", "attack", "q 123", "@tank attack", "#2 follow",
                                        "+dps", "-loot", "cast |hspell:2061|h[flash heal]|h on tester",
                                        "u |cffffffff|hitem:2590|h[wool]|h|r", "co ?", "summon", "follow\\stay"})
                assert(!toModel(command, false, true, true));
            for (char const* line : {"how are you doing?", "salut, ça va ?", "what is your class ?", "tu fais quoi ?"})
            {
                assert(toModel(line, false, true, true));    // the alt, the option on: the model
                assert(!toModel(line, false, false, true));  // the option off: the commands, as before 3.5
                assert(!toModel(line, false, true, false));  // a bot of another player: never
                assert(toModel(line, true, false, true));    // a random bot of the group: as before, either way
            }
            // The option off changes nothing for anyone: only the random bots, as before.
            for (bool own : {false, true})
            {
                assert(MindBot(true, false, own) && MindBot(true, true, own));
                assert(!MindBot(false, false, own));
            }
            assert(MindBot(false, true, true) && !MindBot(false, true, false));
        }
        // What a player types to talk stays talk.
        assert(!BotQuery("salut, tu viens ?", table) && !BotQuery("t'es où ?", table));
        assert(!BotQuery("c'est quoi ta spé ?", table) && !BotQuery("on fait le drapeau ?", table));
        assert(!BotQuery("how much for |cffffffff|hitem:2589|h[linen cloth]|h|r ?", table));
        assert(!BotQuery("can you make [linen bag]?", table) && !BotQuery("forget me", table));
        for (char const* said : {"ok", "ok?", "gg", "lol", "yo", "ty", "go", "ready", "here", "right here", "hi",
                                 "salut", "merci", "re", "o/", "ok !", "  go  ", "go?", "ready?", "?", "", "   "})
            assert(!BotQuery(said, table));
        // A sentence starting with a command word is talk for a bot not the player's: its command would be refused,
        // and the line would get nothing (3.4.1: "how much is a mount here ?" went unanswered).
        for (char const* said : {"who are you?", "who are you ?", "follow me to the inn?", "stay safe",
                                 "stats look good on you", "how much is a mount here ?", "help me with this quest",
                                 "mount ? what mount do you ride", "co ? c'est quoi", "stay safe out there",
                                 "talk to me", "home is far"})
            assert(!BotQuery(said, table));
        // The player's own bots: unchanged since 3.4, every line starting with a command word is a command (the
        // addon's clicks: "s linen cloth", "mission gather 30 mining risk").
        assert(IsCommand("s linen cloth", table) && IsCommand("mission gather 30 mining risk", table) &&
               !TalkToOwnBot("who are you?", table));
    }

    // Named, as a word.
    assert(Names("lyra, ça va ?", "lyra") && Names("hey lyra!", "lyra") && Names("lyra", "lyra"));
    assert(!Names("lyrandor ?", "lyra") && !Names("malyra", "lyra") && !Names("anything", ""));
    assert(Names("salut éloïse", "éloïse"));
    // Accents and case aside (29/11: "Ardir tu es là ?" went to another bot of the group).
    assert(Names("ardir tu es la ?", "Ardír") && Names("ARDIR tu es bien spé tank ?", "Ardir") && Names("salut eloise", "Éloïse"));
    assert(!Names("ardirion ?", "Ardir") && FoldName("ÀÉÎÕÜÇ àéîõüç Z") == "aeiouc aeiouc z");
    {
        std::vector<Member> const party = {{1, "iresera bot", true}, {2, "ardir bot", true}, {3, "treca bot", true}};
        assert(PartyTarget("ardir tu es bien spé tank pourtant ?", "fallback", party, 1, 0) == 2);  // named beats the floor
        assert(PartyTarget("ardir tu es la ?", "fallback", party, 1, 0) == 2);
        assert(PartyTarget("Ardir Bot, tu tank ?", "fallback", party, 1, 0) == 2);
        assert(PartyTarget("treca, ça va ?", "fallback", party, 1, 0) == 3);
        assert(PartyTarget("on y va", "fallback", party, 1, 0) == 1);  // no name: the floor
        assert(PartyTarget("le bot tank ?", "fallback", party, 1, 0) == 1);  // "bot" alone names nobody
        std::vector<Member> const family = {{4, "lyra stormwind", true}, {5, "bôrin ironhand", true}};
        assert(PartyTarget("borin tu viens ?", "fallback", family, 4, 0) == 5);
        assert(PartyTarget("lyra stormwind ?", "fallback", family, 5, 0) == 4);
        assert(PartyTarget("stormwind c est loin ?", "fallback", family, 5, 0) == 5);  // a family name alone names nobody
        assert(Names("salut Ardir", "Ardir Bot") && !Names("ardirion", "Ardir Bot") && !Names("bot ?", "Ardir Bot"));
    }

    // A line asking a role: the bot holding it answers, before the floor (the user's rule, 29/11).
    {
        auto nw = [](char const* line) {
            std::string out = " ";
            for (char const* c = line; *c; ++c)
            {
                unsigned char const u = (unsigned char)*c;
                if ((u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') || u >= 0x80)
                    out += *c;
                else if (out.back() != ' ')
                    out += ' ';
            }
            if (out.back() != ' ')
                out += ' ';
            return out;
        };
        auto role = [&](char const* line) { return AsksRole(nw(line), std::string(line).find('?') != std::string::npos); };
        assert(role("quelqu'un joue tank ?") == ROLE_TANK && role("one of you is tank ?") == ROLE_TANK);
        assert(role("who tanks") == ROLE_TANK && role("anyone can tank") == ROLE_TANK);
        assert(role("qui heal ?") == ROLE_HEAL && role("on a un soigneur ?") == ROLE_HEAL && role("who heals") == ROLE_HEAL);
        assert(role("y a un healer") == ROLE_HEAL && role("is there a healer?") == ROLE_HEAL);
        assert(role("passe en tank stp") == ROLE_NONE && role("on y va") == ROLE_NONE && role("qui vient ?") == ROLE_NONE);
        std::vector<Member> party = {{1, "iresera bot", true, ROLE_NONE}, {2, "ardir bot", true, ROLE_TANK},
                                     {3, "treca bot", true, ROLE_NONE}};
        assert(PartyTarget("quelqu'un joue tank ?", "fallback", party, 1, 0, role("quelqu'un joue tank ?")) == 2);
        assert(PartyTarget("one of you is tank ?", "fallback", party, 1, 0, role("one of you is tank ?")) == 2);
        assert(PartyTarget("treca, qui tank ?", "fallback", party, 1, 0, role("treca, qui tank ?")) == 3);  // named first
        assert(PartyTarget("qui heal ?", "fallback", party, 1, 0, role("qui heal ?")) == 1);  // no healer: the floor
        party[1].eligible = false;  // the tank cannot answer (in a fight): as before
        assert(PartyTarget("who tanks?", "fallback", party, 3, 0, role("who tanks?")) == 3);
        party.push_back({4, "lyra bot", true, ROLE_HEAL});
        assert(PartyTarget("on a un soigneur ?", "fallback", party, 1, 0, role("on a un soigneur ?")) == 4);
        // A raid line to everyone (crowd, 3.5): the first bot is drawn, never the floor's holder each time; a line not
        // to the group keeps the holder; a name or a role first, as before.
        {
            std::vector<Member> r = {{1, "aa bot", true, ROLE_NONE}, {2, "bb bot", true, ROLE_NONE},
                                     {3, "cc bot", true, ROLE_TANK}};
            assert(PartyTarget("ça va tout le monde ?", "howru", r, 1, 1, ROLE_NONE, false) == 1);  // the floor
            // ...one draw in two: else any free bot (3.4.2, a party of 5 where 2 bots never spoke).
            // 3.4.2-e: the draw leaves the holder out when another bot is free (bb, cc).
            assert(PartyTarget("ça va tout le monde ?", "howru", r, 1, 7, ROLE_NONE, false) == 3);   // 7 % 2: cc
            assert(PartyTarget("ça va tout le monde ?", "howru", r, 1, 8, ROLE_NONE, false) == 2);   // 8 % 2: bb
            {
                std::vector<Member> alone = {{1, "aa bot", true, ROLE_NONE}, {2, "bb bot", false, ROLE_NONE}};
                assert(PartyTarget("ça va tout le monde ?", "howru", alone, 1, 7, ROLE_NONE, false) == 1);  // only one
            }
            assert(PartyTarget("on y va", "fallback", r, 1, 7, ROLE_NONE, false) == 1);  // not to the group: the floor
            assert(PartyTarget("ça va tout le monde ?", "howru", r, 1, 1, ROLE_NONE, true) == 3);   // drawn
            assert(PartyTarget("ça va tout le monde ?", "howru", r, 1, 2, ROLE_NONE, true) == 2);
            assert(PartyTarget("on y va", "fallback", r, 1, 1, ROLE_NONE, true) == 1);  // not to the group
            assert(PartyTarget("bb ça va ?", "howru", r, 1, 0, ROLE_NONE, true) == 2);
            // 13 (3.4.2, the probe of 02/12): "salut bb", then "tu viens d'où ?" in the raid goes on to bb, even a
            // line to the group; never past a name or a role asked.
            assert(PartyTarget("ça va tout le monde ?", "howru", r, 2, 0, ROLE_NONE, true, true) == 2);
            assert(PartyTarget("ça va tout le monde ?", "howru", r, 2, 2, ROLE_NONE, true, true) == 2);
            assert(PartyTarget("aa ça va ?", "howru", r, 2, 0, ROLE_NONE, true, true) == 1);
            assert(PartyTarget("qui tank ?", "fallback", r, 2, 0, ROLE_TANK, true, true) == 3);
            // 12 (regression of 02/12, "qui tank ?" / "qui heal ?" / "who tanks?" never answered): the line, the
            // bot of the role, its answer, and the answer passes (MindTakes' ticket before MindSay).
            {
                std::vector<Member> rr = {{1, "aa bot", true, ROLE_DPS}, {2, "bb bot", true, ROLE_HEAL},
                                          {3, "cc bot", true, ROLE_TANK}};
                struct Case { char const* line; uint8_t role; uint64_t bot; bool fr; };
                for (Case const& c : {Case{"qui tank ?", ROLE_TANK, 3, true}, Case{"qui heal ?", ROLE_HEAL, 2, true},
                                      Case{"who tanks?", ROLE_TANK, 3, false}})
                {
                    uint8_t const asked = role(c.line);
                    assert(asked == c.role);
                    assert(PartyTarget(c.line, "fallback", rr, 1, 0, asked, true) == c.bot);
                    assert(!RoleAnswer(asked, true, {}, false, c.fr).empty());
                    // The ticket: an earlier line to the bot (ask 1), this one is line 2. Without MindTakes the
                    // answer checks the old ticket and is dropped as outdated; with it, it passes.
                    LineOrder o;
                    o.last = 2, o.lastMs = 1000, o.ask = 1;
                    assert(Outdated(o, o.ask, 2000));
                    o.ask = o.last;
                    assert(!Outdated(o, o.ask, 2000));
                }
            }
            // "qui tank ?" (the probe of 01/12, no answer in 20 s): the chain picks the tank, the floor elsewhere.
            // So the silence was after the pick: its refused answer's bank line went to the tank's own subgroup
            // (AnswerFromBank without the player's chat, fixed in 66e4b6cc).
            assert(role("qui tank ?") == ROLE_TANK && AddressedRole("qui tank ?") == ROLE_NONE);
            assert(PartyTarget("qui tank ?", "fallback", r, 1, 0, role("qui tank ?"), true) == 3);
        }

        // A line to a role's bots (3.4.2, the user's raid of 01/12: "les tanks ça va ?"): all of them answer.
        auto to = [&](char const* line) { return AddressedRole(line); };
        assert(to("les tanks ça va ?") == ROLE_TANK && to("the tanks, all good?") == ROLE_TANK &&
               to("tanks ready?") == ROLE_TANK && to("ok tanks on y va") == ROLE_TANK && to("les tank go") == ROLE_TANK);
        assert(to("les heals ça va ?") == ROLE_HEAL && to("les healers vous gérez") == ROLE_HEAL &&
               to("les soigneurs merci") == ROLE_HEAL && to("hey healers") == ROLE_HEAL &&
               to("thanks the heals") == ROLE_HEAL && to("heals mana ?") == ROLE_HEAL);
        assert(to("les dps vous êtes où ?") == ROLE_DPS && to("dps on me") == ROLE_DPS && to("all dps stop") == ROLE_DPS);
        // A question for one ("who tanks?", "qui heal ?"), a role in passing, a plain line: not to a role's bots.
        assert(to("who tanks?") == ROLE_NONE && to("qui heal ?") == ROLE_NONE && to("passe en tank stp") == ROLE_NONE &&
               to("on y va") == ROLE_NONE && to("mon dps est nul") == ROLE_NONE && to("on a un soigneur ?") == ROLE_NONE);
        // Opening the line, the role's word alone is not to them (the Pilote's review, 01/12): a comma, a lone "?"/"!",
        // or a word to them must follow.
        assert(to("dps meter ?") == ROLE_NONE && to("dps check") == ROLE_NONE && to("dps trop bas") == ROLE_NONE);
        assert(to("heal me") == ROLE_NONE && to("heals trop bas") == ROLE_NONE && to("tank le boss") == ROLE_NONE);
        assert(to("Tanks trop loin") == ROLE_NONE && to("healers needed in trade") == ROLE_NONE);
        assert(to("DPS, focus the add") == ROLE_DPS && to("dps ?") == ROLE_DPS && to("Tanks!") == ROLE_TANK &&
               to("heals, mana ?") == ROLE_HEAL && to("Soigneurs prêts ?") == ROLE_HEAL && to("dps ça va ?") == ROLE_DPS);
        std::vector<Member> raid = {{10, "a bot", true, ROLE_TANK}, {11, "b bot", true, ROLE_TANK},
                                    {12, "c bot", false, ROLE_TANK}, {13, "d bot", true, ROLE_HEAL},
                                    {14, "e bot", true, ROLE_HEAL}, {15, "f bot", true, ROLE_HEAL},
                                    {16, "g bot", true, ROLE_HEAL}, {17, "h bot", true, ROLE_DPS}};
        // Every free tank (the busy one: never), all different, in the drawn order.
        auto tanks = RoleAnswerers(raid, ROLE_TANK, 3, {1, 0, 0});
        assert(tanks.size() == 2 && tanks[0] == 11 && tanks[1] == 10);
        // Four healers, RaidRepliesMax 3: three; max 1: one; max 0 read as 1.
        auto heals = RoleAnswerers(raid, ROLE_HEAL, 3, {0, 0, 0});
        assert(heals.size() == 3 && heals[0] != heals[1] && heals[1] != heals[2] && heals[0] != heals[2]);
        assert(RoleAnswerers(raid, ROLE_HEAL, 1, {}).size() == 1 && RoleAnswerers(raid, ROLE_HEAL, 0, {}).size() == 1);
        assert(RoleAnswerers(raid, ROLE_DPS, 3, {}) == std::vector<uint64_t>{17});
        assert(RoleAnswerers(raid, ROLE_NONE, 3, {}).empty());
        raid[0].eligible = raid[1].eligible = false;
        assert(RoleAnswerers(raid, ROLE_TANK, 3, {}).empty());  // no free tank: the usual way (PartyTarget)
    }

    // The order of the player's lines (29/11: the model's "hey there" after the bank's answer to "you want group?").
    {
        LineOrder o;
        o.last = 5, o.lastMs = 1000, o.ask = 5;
        assert(!Outdated(o, 5, 2000));                       // the model answers the last line
        o.last = 6, o.lastMs = 3000;                         // the bank took a later line
        assert(Outdated(o, 5, 3500) && !Outdated(o, 6, 3500));
        assert(!Outdated(o, 5, 3000 + OUTDATED_WINDOW_MS));  // a minute later: no longer an answer race
        assert(!Outdated(o, 0, 3500));                       // not numbered: said
    }

    // The one bot that answers a party line.
    std::vector<Member> const group = {{1, "lyra", true}, {2, "borin", true}, {3, "kael", false}};
    assert(PartyTarget("borin, tu viens ?", "fallback", group, 1, 0) == 2);  // named beats the floor
    assert(PartyTarget("kael tu es là ?", "fallback", group, 1, 0) == 0);    // named, unable: nobody
    assert(PartyTarget("on y va", "fallback", group, 1, 0) == 1);            // the floor
    assert(PartyTarget("on y va", "fallback", group, 3, 0) == 0);            // the floor's bot unable, not to the group
    assert(PartyTarget("on y va", "fallback", group, 0, 0) == 0);            // not to the group: the bank only
    assert(PartyTarget("ça va tout le monde ?", "howru", group, 0, 1) == 2);  // to the group: one drawn
    assert(PartyTarget("hello", "hello", group, 0, 2) == 1);
    assert(PartyTarget("hello", "hello", {{3, "kael", false}}, 0, 0) == 0);

    // The floor.
    Floor floor;
    floor.Give(100, 1, 1000, 60);
    assert(floor.Holder(100, 1000) == 1 && floor.Holder(100, 60999) == 1 && floor.Holder(100, 61000) == 0);
    assert(floor.Blocks(100, 2, 5000) && !floor.Blocks(100, 1, 5000) && !floor.Blocks(200, 2, 5000));
    floor.Give(100, 2, 70000, 60);
    assert(floor.Holder(100, 70000) == 2);

    // The party pace.
    Pace pace;
    assert(pace.Take(100, 1000, 10) && !pace.Take(100, 10999, 10) && pace.Take(100, 11000, 10));
    assert(pace.Take(200, 1000, 10) && pace.Take(300, 1, 0) && pace.Take(300, 2, 0));

    // The bot that stays.
    HoldState s;
    assert(Check(s, 1000, 2000) == Hold::Keep && Check(s, 2000, 2000) == Hold::Expired);
    HoldState g = s;
    g.inPlayersGroup = true;
    assert(Check(g, 1000, 2000) == Hold::Off);
    HoldState c = s;
    c.inCombat = true;
    assert(Check(c, 1000, 2000) == Hold::Combat);
    HoldState far = s;
    far.distance = 31.0f;
    assert(Check(far, 1000, 2000) == Hold::Away);
    HoldState t = s;
    t.travelling = true;
    assert(Check(t, 1000, 2000) == Hold::Travel);
    HoldState o = s;
    o.ordered = true;
    assert(Check(o, 1000, 2000) == Hold::Order);
    assert(MayHold(true, true, false, false) && !MayHold(true, true, false, true) && !MayHold(true, false, false, false) &&
           !MayHold(true, true, true, false) && !MayHold(false, true, false, false));

    // The actions: the model proposes, the code checks.
    assert(ActOf("invite") == Act::Invite && ActOf("follow") == Act::Follow && ActOf("wait") == Act::Wait);
    assert(ActOf("forget") == Act::None && ActOf("attack") == Act::None && ActOf("") == Act::None);
    assert(FreeToGroup(false, false, false, false, 20, 25) && !FreeToGroup(false, false, false, false, 20, 26));
    assert(!FreeToGroup(true, false, false, false, 20, 20) && !FreeToGroup(false, false, true, false, 20, 20));
    assert(ActAllowed(Act::Invite, true, true, false) && !ActAllowed(Act::Invite, true, false, false));
    assert(ActAllowed(Act::Follow, true, false, true) && !ActAllowed(Act::Follow, true, true, false));
    assert(ActAllowed(Act::Wait, true, false, true) && !ActAllowed(Act::Wait, false, false, true));
    assert(!ActAllowed(Act::None, true, true, true));
    assert(std::string(CommandOf(Act::Follow)) == "follow" && std::string(CommandOf(Act::Wait)) == "stay");

    // Follow and wait only when the player's line asks it (29/11: "what's your class?" made the bot stay).
    auto n = [](char const* s) {
        std::string out = " ";
        for (char const* c = s; *c; ++c)
        {
            unsigned char const u = (unsigned char)*c;
            if ((u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') || u >= 0x80)
                out += *c;
            else if (out.back() != ' ')
                out += ' ';
        }
        if (out.back() != ' ')
            out += ' ';
        return out;
    };
    assert(!ActAsked(Act::Wait, n("yaesha bot , what's your class?"), false) &&
           !ActAsked(Act::Follow, n("yaesha bot , what's your class?"), false));
    assert(ActAsked(Act::Wait, n("attends-moi 2 min"), false) && ActAsked(Act::Wait, n("wait here"), false) &&
           ActAsked(Act::Wait, n("bouge pas"), false));
    assert(ActAsked(Act::Follow, n("suis-moi"), false) && ActAsked(Act::Follow, n("follow me"), false) &&
           ActAsked(Act::Follow, n("on y va ?"), false));
    assert(!ActAsked(Act::Follow, n("je suis mage"), false) && !ActAsked(Act::Follow, n("tu viens d'où ?"), false) &&
           !ActAsked(Act::Follow, n("where do you come from?"), false) && !ActAsked(Act::Wait, n(""), false));
    assert(ActAsked(Act::Invite, n("anything"), true) && !ActAsked(Act::Invite, n("on groupe ?"), false) &&
           !ActAsked(Act::None, n("wait"), true));

    // A clear order to a bot of the group is the code's (29/11, EXE final 5: "Wadron Bot suis-moi" got "je suis déjà
    // avec toi" and no Following, after "attends-moi ici").
    assert(OrderOf(n("bram bot suis-moi"), false) == Act::Follow && OrderOf(n("bram bot attends-moi ici"), false) == Act::Wait);
    assert(OrderOf(n("follow me"), false) == Act::Follow && OrderOf(n("stay here"), false) == Act::Wait &&
           OrderOf(n("reste là"), false) == Act::Wait && OrderOf(n("bouge pas"), false) == Act::Wait);
    assert(OrderOf(n("tu me suis ?"), true) == Act::None && OrderOf(n("bram bot suis-moi"), true) == Act::None);
    assert(OrderOf(n("je suis mage"), false) == Act::None && OrderOf(n("bram tu va bien"), false) == Act::None &&
           OrderOf(n("d'accord et vous voulez faire une donjon"), false) == Act::None &&
           OrderOf(n("suis-moi puis attends ici"), false) == Act::None);

    // Who does a party order (29/11, EXE final 7: "all of you stay here" and "brb" made only the bot that answered
    // stay): the bot named only; "all", "everyone", "tous"... or no name: every bot of the group.
    {
        std::vector<Member> const party = {{1, "aldo", true, ROLE_NONE}, {2, "bram", true, ROLE_TANK},
                                           {3, "cora", true, ROLE_NONE}};
        auto who = [&](char const* line) { return OrderedBots(line, n(line), party); };
        std::vector<uint64_t> const all = {1, 2, 3}, aldo = {1};
        assert(who("ok all stay here") == all && who("all of you stay here") == all && who("brb i go smoke") == all);
        assert(who("everyone follow me") == all && who("tout le monde me suit") == all && who("restez ici tous") == all);
        assert(who("stay here") == all && who("attendez ici les gars") == all);
        assert(who("follow me aldo") == aldo && who("aldo come") == aldo && who("Aldo Bot reste ici") == aldo);
        assert(who("aldo and all of you stay") == all);
        assert(OrderedBots("stay", n("stay"), {}).empty());
    }

    // The user's party of 29/11 (EXE final 5): Wadron Bot and Nobumos Bot dps, Relari Bot heal.
    {
        std::vector<Member> const p5 = {{10, "bram bot", true, ROLE_NONE}, {11, "cora bot", true, ROLE_NONE},
                                        {12, "relari bot", true, ROLE_HEAL}};
        assert(PartyTarget("cora tu est quel race ?", "fallback", p5, 10, 0) == 11);
        assert(PartyTarget("bram tu as faim ?", "fallback", p5, 12, 0) == 10);
        assert(PartyTarget("wardon tu va bien ?", "howru", p5, 12, 0) == 12);  // a typo names nobody: the floor
        assert(PartyTarget("un", "fallback", p5, 10, 0) == 10 && PartyTarget("deux", "fallback", p5, 10, 0) == 10);
        // A: "Wadron tu va bien ?" answered, then "Nobumos tu est quel race ?" names its bot: answered in the pace.
        Pace a;
        assert(a.Take(1, 1000, 10, 10, true) && a.Take(1, 4000, 10, 11, true));
        assert(!a.Take(1, 5000, 10, 12, false));  // a line to the group drawn to another bot: the pace
        // C: "un", "deux", "Wadron tu as faim ?" to the floor's bot: all passed, CoaMind answers the last one.
        Pace c5;
        assert(c5.Take(2, 1000, 10, 10, false) && c5.Take(2, 1800, 10, 10, false) && c5.Take(2, 2600, 10, 10, true));
        assert(!c5.Take(2, 3000, 10, 11, false) && c5.Take(2, 12600, 10, 11, false));
    }

    // A model answer the player asked is typed in about 2 s (29/11, the user: "on part sur 2 secondes").
    {
        assert(AnswerTypingMs(40, 60, 0) == 2000 && AnswerTypingMs(40, 90, 300) == 2500);
        assert(AnswerTypingMs(12, 60, 0) == 1440 && AnswerTypingMs(12, 90, 300) == 1860);
        assert(AnswerTypingMs(400, 90, 300) == ANSWER_WAIT_MAX_MS + ANSWER_TYPING_MAX_MS);  // a long line: 2.5 s at most
        assert(AnswerTypingMs(0, 60, 0) == ANSWER_WAIT_MIN_MS && AnswerTypingMs(40, 75, 999) <= 2500);
        LineOrder said;
        assert(!Asked(said, 5000));  // no line of the player (CoaMind's greeting): the bank's pace
        said.last = 1, said.lastMs = 5000;
        assert(Asked(said, 5450) && !Asked(said, 5000 + ASKED_WINDOW_MS));
        // The party pace's default (AiPlayerbot.CoaMind.PartyPaceSeconds = 3): a line to the group 3 s later is answered.
        Pace d;
        assert(d.Take(3, 1000, 3, 10, false) && !d.Take(3, 3999, 3, 11, false) && d.Take(3, 4000, 3, 11, false));
        // 3.4.2: the bot of the last line holds the floor before its answer ("salut Kael", then a line 3 s later).
        Pace e;
        assert(e.LastBot(4, 1000, PENDING_FLOOR_SECONDS) == 0 && e.Take(4, 1000, 3, 10, true));
        assert(e.LastBot(4, 4000, PENDING_FLOOR_SECONDS) == 10 && e.LastBot(4, 21000, PENDING_FLOOR_SECONDS) == 0);
        assert(e.LastBot(4, 4000, 0) == 0 && e.Take(4, 4000, 3, e.LastBot(4, 4000, PENDING_FLOOR_SECONDS), false));
        // 13: LastNamed, the bot the last line named, for NAMED_FLOOR_SECONDS; a line not naming it ends it.
        Pace f;
        assert(f.LastNamed(5, 1000, NAMED_FLOOR_SECONDS) == 0 && f.Take(5, 1000, 3, 10, true));
        assert(f.LastNamed(5, 4000, NAMED_FLOOR_SECONDS) == 10 && f.LastNamed(5, 16000, NAMED_FLOOR_SECONDS) == 0);
        assert(f.Take(5, 5000, 3, 10, false) && f.LastNamed(5, 6000, NAMED_FLOOR_SECONDS) == 0);
        {
            std::vector<Member> g = {{10, "kael bot", true, ROLE_DPS}, {11, "alex bot", true, ROLE_DPS}};
            assert(PartyTarget("je vais a la forge", "fallback", g, e.LastBot(4, 5000, PENDING_FLOOR_SECONDS), 1) == 10);
        }
    }

    // A playerbots order in party chat goes to the bots it names (29/11, final 8: "follow me <name>" made the three
    // bots follow); every bot for "all", no name, or a command out of the order list.
    {
        std::vector<std::string> const names = {"Lyra Bot", "Borin Bot", "Kael Bot"};
        using Takers = std::vector<bool>;
        Takers const all = {true, true, true};
        assert(NativeTakers("follow me lyra", names) == (Takers{true, false, false}));        // one named
        assert(NativeTakers("Follow me Lyra", names) == (Takers{true, false, false}));        // case aside
        assert(NativeTakers("stay borin kael", names) == (Takers{false, true, true}));        // two named
        assert(NativeTakers("attack lyra bot", names) == (Takers{true, false, false}));       // the whole name
        assert(NativeTakers("tank attack kael", names) == (Takers{false, false, true}));
        assert(NativeTakers("follow me all", names) == all && NativeTakers("stay here everyone", names) == all);
        assert(NativeTakers("follow tous lyra", names) == all);                               // to everyone
        assert(NativeTakers("follow", names) == all && NativeTakers("stay", names) == all);  // no name: as before
        assert(NativeTakers("follow me", names) == all);
        assert(NativeTakers("q lyra's lost necklace", names) == all);  // out of the list: a free argument
        assert(NativeTakers("u borin's brew", names) == all && NativeTakers("cast kael", names) == all);
        assert(NativeTakers("attackers lyra", names) == all);  // "attackers" is not "attack"
        assert(NativeTakers("lyra follow", names) == all);     // not a command first: the commands see it as before
        assert(NativeTakers("@heal follow lyra", names) == all && NativeTakers("", names).empty() == false);
        assert(NativeTakers("follow me lyra", {}) .empty());
        assert(OrderCommand("  stay") && OrderCommand("pull back") && !OrderCommand("stayed") && !OrderCommand(""));
    }

    // The order's acknowledgment hushed once (29/11, final 8: "Staying" whispered on top of the model's party line).
    {
        CoaAckHush::Token typed;
        assert(!typed.Take(1000));  // a command the player typed, or no IA MIND+: "Following" as before
        CoaAckHush::Token armed;
        armed.Arm(1000);
        assert(armed.Take(1200) && !armed.Take(1300));  // once: the next follow or stay is whispered again
        CoaAckHush::Token stale;
        stale.Arm(1000);
        assert(!stale.Take(1000 + CoaAckHush::WINDOW_MS));  // never used in time: no lasting silence
    }

    // A report command in a sentence in group chat: talk, not a command for the random bots (3.5, "dps meter ?").
    {
        std::set<std::string> const cmds = {"dps", "stats", "los", "who", "follow", "attack", "co", "talents", "spec"};
        assert(ReportTalk("dps meter ?", cmds) && ReportTalk("dps check", cmds) && ReportTalk("dps trop bas", cmds));
        assert(ReportTalk("stats are low lol", cmds) && ReportTalk("who is in ?", cmds) && ReportTalk("dps, on y va ?", cmds));
        assert(!ReportTalk("dps", cmds) && !ReportTalk("dps ?", cmds) && !ReportTalk("stats", cmds) &&
               !ReportTalk("co ?", cmds) && !ReportTalk("talents spec list", cmds));
        // An action ("follow me", "attack my target") is not a report: the commands, as before.
        assert(ReportTalk("stats du boss ?", cmds) && ReportTalk("who is Kael", cmds));  // the Pilote's review
        assert(!ReportTalk("follow me", cmds) && !ReportTalk("attack my target", cmds) && !ReportTalk("on y va", cmds));
    }

    assert(EventKey("dungeon") && EventKey("order") && !EventKey("loot"));
    return 0;
}
