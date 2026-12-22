/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COALIVEMINDRULES_H
#define _PLAYERBOT_COALIVEMINDRULES_H

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

// IA MIND+ L2 (3.4), the game side kept by CoA Live (CoaLiveMind.cpp), pure: which bot answers a party line or a
// targeted /say, the floor (one bot per player), the party pace, the bot that stays by its player while they talk,
// and the actions the model may propose (the code checks them). AiPlayerbot.CoaMind.Group, .Hold, .Actions, .Events.
namespace CoaLiveMindRules
{
constexpr float HOLD_RANGE = 30.0f;  // the player walked away: the bot goes on with its day
constexpr float SAY_RANGE = 20.0f;   // a /say reaches the bot the player targets within this
constexpr size_t TABLE_MAX = 20000;

// A bot IA MIND+ talks for: a random bot; with AiPlayerbot.CoaMind.IncludeAlts (3.5, issue #72) also a bot this
// real player is the master of and that is not random (the player's own alt). Off: the random bots only, as before.
inline bool MindBot(bool randomBot, bool includeAlts, bool playersOwn) { return randomBot || (includeAlts && playersOwn); }

// The line's first word is a playerbots command ("follow", "stay", "attack"...): the bots of the group do it, the
// model does not answer it.
inline bool IsCommand(std::string const& lowered, std::set<std::string> const& commands)
{
    size_t const start = lowered.find_first_not_of(' ');
    if (start == std::string::npos)
        return false;
    if (commands.count(lowered.substr(start)))
        return true;
    size_t const end = lowered.find(' ', start);
    return commands.count(lowered.substr(start, end == std::string::npos ? std::string::npos : end - start)) != 0;
}

// A whisper of the player to a random bot of its own group (its master): talk for IA MIND+ only when it can be no
// playerbots command. Not a command word ("follow", "stay", "q 123"), not a filter ("@tank attack", "#a stay",
// "+dps"), no link ("|Hitem"), no command separator. Else the commands take it as before.
inline bool TalkToOwnBot(std::string const& lowered, std::set<std::string> const& commands)
{
    size_t const start = lowered.find_first_not_of(' ');
    if (start == std::string::npos)
        return false;
    char const first = lowered[start];
    if (first == '@' || first == '#' || first == '+' || first == '-' || first == '!' || first == '.' || first == '~')
        return false;
    if (lowered.find('|') != std::string::npos || lowered.find('\\') != std::string::npos)
        return false;
    return !IsCommand(lowered, commands);
}

// A whisper in the form of a playerbots command, from anyone to any bot: never talk for IA MIND+ nor the bank. A word
// of the module's own command table (ChatTriggerContext::supports) alone ("stats", "wcr", "c"), or followed by command
// arguments only: "?", an item or spell link, a strategy (+x, -x, ~x), a number, a known word ("co ?", "quests all",
// "talents spec list", "nc +loot", "e |Hitem...", "cast |Hspell... on Tester"); or a filter first ("@tank ...", "#2
// ...", "+dps"). 3.4: SquidBots Lite whispers "co ?" to every member of unknown role, again every 30 s; in a Warsong
// raid 9 random bots (not the player's own) took it for talk and whispered back, wave after wave (the model: "co?
// sure, up for it"; Ollama off, the bank: "hm?", "sorry, was afk"). Its own whispers: "co ?", "stats", "wcr",
// "talents spec list". A sentence is talk even when its first word is a command: "who are you?", "stay safe",
// "follow me to the inn?" (a stranger's bot refuses the command: the line would get nothing). "go", "ready" alone too.
inline bool BotQuery(std::string const& lowered, std::set<std::string> const& commands)
{
    size_t const start = lowered.find_first_not_of(' ');
    if (start == std::string::npos)
        return false;
    char const first = lowered[start];
    if (first == '@' || first == '#' || first == '+' || first == '-' || first == '~')
        return true;
    std::vector<std::string> words;
    for (size_t i = start; i < lowered.size();)
    {
        size_t end = lowered.find(' ', i);
        if (end == std::string::npos)
            end = lowered.size();
        if (end > i)
            words.push_back(lowered.substr(i, end - i));
        i = end + 1;
    }
    // "co?", "nc?": the "?" glued to the command word.
    std::string head = words[0];
    if (words.size() == 1 && head.size() > 1 && head.back() == '?')
        head.pop_back();
    if (words.size() == 1 && (head == "go" || head == "ready"))
        return false;
    if (!commands.count(head))
        return false;
    if (lowered.find("|h") != std::string::npos)  // a link after a command word: "e |Hitem...", "cast |Hspell..."
        return true;
    static std::set<std::string> const args = {"?",       "all",   "tree",  "spec",  "list",    "options",
                                               "autopick", "clear", "learn", "watch", "unwatch", "stop",
                                               "can",      "order", "gather", "risk", "on",      "id"};
    for (size_t i = 1; i < words.size(); ++i)
    {
        std::string const& w = words[i];
        bool const number = w.find_first_not_of("0123456789") == std::string::npos;
        if (!args.count(w) && !number && w[0] != '+' && w[0] != '-' && w[0] != '~' && w[0] != ',')
            return false;
    }
    return true;
}

// A group line (party, raid, battleground) whose first word is one of playerbots' report commands, the ones each bot
// answers with a whisper ("dps", "stats", "los", "who"...), but in a sentence, not in a command's form (BotQuery):
// "dps meter ?", "stats are low", "who is in ?". 3.5, the probe of 01/12: "dps meter ?" in a raid of 27 got 26 whispers
// "Estimated Group DPS: ...". Talk: a random bot does not take it as a command (the player's own bots still do), and
// IA MIND+ may answer it. "dps", "dps ?", "stats" alone, or with command arguments: the command, as before.
inline bool ReportTalk(std::string const& lowered, std::set<std::string> const& commands)
{
    static std::set<std::string> const reports = {"dps",   "stats",     "los",    "rep",   "reputation", "quests",
                                                  "talents", "spells",  "attackers", "position", "range", "who",
                                                  "co",    "nc",        "aura",   "items", "inventory",  "inv",
                                                  "help",  "log",       "emblems", "glyphs", "mana",     "status"};
    size_t const start = lowered.find_first_not_of(' ');
    if (start == std::string::npos)
        return false;
    size_t const end = lowered.find_first_of(" ,?!", start);
    std::string const head = lowered.substr(start, end == std::string::npos ? std::string::npos : end - start);
    return reports.count(head) && !BotQuery(lowered, commands);
}

inline bool Letter(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (unsigned char)c >= 0x80; }

// Latin letters with an accent (UTF-8, either case) as the plain lower-case letter, ASCII upper case too: "Ardír",
// "ARDIR" and "ardir" are the same name for the player typing it (29/11: "Ardir tu es là ?" went to another bot).
inline std::string FoldName(std::string const& text)
{
    // The second byte after 0xC3, from 0x80 (À) to 0xBF (ÿ).
    static char const fold[] = "aaaaaaaceeeeiiiidnooooo*ouuuuyts" "aaaaaaaceeeeiiiidnooooo/ouuuuyty";
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i)
    {
        unsigned char const c = (unsigned char)text[i];
        if (c == 0xC3 && i + 1 < text.size() && (unsigned char)text[i + 1] >= 0x80 && (unsigned char)text[i + 1] <= 0xBF)
        {
            out += fold[(unsigned char)text[++i] - 0x80];
            continue;
        }
        out += (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : char(c);
    }
    return out;
}

// The name as a word of the line ("lyra, ça va ?" names Lyra; "lyrandor" does not), FoldName on both.
inline bool NamesWord(std::string const& lowered, std::string const& lowerName)
{
    if (lowerName.empty())
        return false;
    for (size_t at = lowered.find(lowerName); at != std::string::npos; at = lowered.find(lowerName, at + 1))
    {
        size_t const after = at + lowerName.size();
        if ((at == 0 || !Letter(lowered[at - 1])) && (after >= lowered.size() || !Letter(lowered[after])))
            return true;
    }
    return false;
}

// A line naming a bot: its whole name, or its first name alone. A random bot's name is one first name, plus " Bot"
// (CoaBotSurname 1) or a family name (2): the player writes "Ardir", the bot is "Ardir Bot" (29/11: "Ardir tu es
// là ?" went to another bot of the group). Accents and case aside (FoldName).
inline bool Names(std::string const& line, std::string const& name)
{
    std::string const lowered = FoldName(line);
    std::string const whole = FoldName(name);
    if (NamesWord(lowered, whole))
        return true;
    size_t const space = whole.find(' ');
    return space != std::string::npos && space >= 2 && NamesWord(lowered, whole.substr(0, space));
}

// A line to the whole group: a question, or a hello, a how are you, a thanks, a goodbye.
inline bool ToGroup(std::string const& lowered, std::string const& intent)
{
    return lowered.find('?') != std::string::npos || intent == "hello" || intent == "howru" || intent == "thanks" ||
           intent == "bye";
}

enum : uint8_t
{
    ROLE_NONE = 0,
    ROLE_TANK = 1,
    ROLE_HEAL = 2,
    ROLE_DPS = 3
};

struct Member
{
    uint64_t guid = 0;
    std::string lowerName;
    bool eligible = false;  // a random bot in the world, near enough to hear, not muted
    uint8_t role = ROLE_NONE;  // PlayerbotAI::IsTank / IsHeal, else ROLE_DPS (3.4.2)
};

// A party line that asks who holds a role ("quelqu'un joue tank ?", "one of you is tank?", "qui heal ?", "on a un
// soigneur ?", "who tanks?"): the user's rule of 29/11, the one with the right spec answers. normalized: the line as
// CoaLiveRules::NormalizeWhisper makes it. A question or a "who/anyone" form only ("passe en tank stp" asks nobody).
// The Spanish opening marks ("¿", "¡") as spaces: NormalizeWhisper keeps them stuck to the next word (3.4.2-b, a
// test of 02/12: "¿quién cura?" not read as a question about the healer).
inline std::string NoOpeningMarks(std::string s)
{
    for (char const* mark : {"\xc2\xbf", "\xc2\xa1"})
        for (size_t at = s.find(mark); at != std::string::npos; at = s.find(mark, at))
            s.replace(at, 2, " ");
    return s;
}

inline uint8_t AsksRole(std::string const& normalizedLine, bool question)
{
    std::string const normalized = NoOpeningMarks(normalizedLine);
    static char const* const tank[] = {" tank ", " tanks ", " tanker ", " tanking ", " tankeur ", " tankes ",
                                       " tankez ", " tanque ", " tanquea ", " tankt ", " tanken "};
    static char const* const heal[] = {" heal ", " heals ", " healer ", " healers ", " healeur ", " heals ",
                                       " soigneur ", " soigneurs ", " soigneuse ", " soin ", " soins ", " healing ",
                                       " sanador ", " sanadora ", " cura ", " heiler ", " heilerin ",
                                       " heilt ", " heilen "};
    static char const* const ask[] = {" qui ", " who ", " quelqu un ", " quelqu ", " anyone ", " anybody ",
                                      " someone ", " somebody ", " one of you ", " any of you ", " on a ",
                                      " y a ", " ya ", " il y a ", " vous avez ", " any ", " is there ",
                                      " quien ", " qui\xc3\xa9n ", " alguien ", " hay ", " wer ", " jemand ",
                                      " gibt es ", " habt ihr "};
    bool asks = question;
    for (char const* w : ask)
        asks = asks || normalized.find(w) != std::string::npos;
    if (!asks)
        return ROLE_NONE;
    for (char const* w : tank)
        if (normalized.find(w) != std::string::npos)
            return ROLE_TANK;
    for (char const* w : heal)
        if (normalized.find(w) != std::string::npos)
            return ROLE_HEAL;
    return ROLE_NONE;
}

// A guild line that asks the player's own rank ("what is my rank here?", "je suis quel rang ici ?", "c'est quoi mon
// rang", "cual es mi rango"): the code answers (3.4.2-b, a test of 02/12: the guild master was told "just a
// plain member, like me" twice, the model mixing the bot's rank in). normalized: as for AsksRole.
inline bool AsksRank(std::string const& normalizedLine, bool question)
{
    std::string const normalized = NoOpeningMarks(normalizedLine);
    static char const* const mine[] = {" my rank ", " my guild rank ", " rank am i ", " mon rang ", " quel rang ",
                                       " mi rango ", " que rango ", " qu\xc3\xa9 rango ", " what rank ",
                                       " mein rang ", " meinen rang ", " welchen rang ", " welcher rang "};
    bool own = false;
    for (char const* w : mine)
        own = own || normalized.find(w) != std::string::npos;
    if (!own)
        return false;
    // "quel rang" / "what rank" ask the player's own only with "je", "suis", "i", "am", "me", "moi".
    if (normalized.find(" my ") == std::string::npos && normalized.find(" mon ") == std::string::npos &&
        normalized.find(" mi ") == std::string::npos &&
        normalized.find(" mein ") == std::string::npos && normalized.find(" meinen ") == std::string::npos)
    {
        static char const* const self[] = {" je ", " suis ", " i ", " am ", " me ", " moi ", " soy ", " tengo ",
                                           " ich ", " bin ", " habe "};
        bool me = false;
        for (char const* w : self)
            me = me || normalized.find(w) != std::string::npos;
        if (!me)
            return false;
    }
    return question || normalized.find(" what ") != std::string::npos || normalized.find(" quel ") != std::string::npos ||
           normalized.find(" quoi ") != std::string::npos || normalized.find(" cual ") != std::string::npos ||
           normalized.find(" cu\xc3\xa1l ") != std::string::npos || normalized.find(" welchen ") != std::string::npos ||
           normalized.find(" welcher ") != std::string::npos;
}

// The answer to AsksRank: rank 0 the guild master, 1 an officer, else a member. lang: 0 English, 1 French, 2 Spanish,
// 3 German.
inline std::string RankAnswer(int rank, int lang)
{
    bool const fr = lang == 1;
    bool const es = lang == 2;
    if (lang == 3)
        return rank == 0 ? "du bist der Gildenmeister, klar" : rank == 1 ? "du bist Offizier der Gilde"
                                                                   : "du bist Mitglied der Gilde";
    if (rank == 0)
        return fr ? "tu es le chef de la guilde, bien s\xc3\xbbr" : es ? "eres el l\xc3\xad" "der de la hermandad, claro"
                                                                   : "you're the guild master, of course";
    if (rank == 1)
        return fr ? "tu es officier de la guilde" : es ? "eres oficial de la hermandad" : "you're an officer of the guild";
    return fr ? "tu es membre de la guilde" : es ? "eres miembro de la hermandad" : "you're a member of the guild";
}

// "who is the guild master?", "c'est qui le chef ?", "¿quién es el líder?" (3.4.2-e, a test of 02/12:
// "that's boss, right?"): the code answers with the guild's leader (LeaderAnswer). Padded normalized line.
inline bool AsksLeader(std::string const& normalizedLine)
{
    std::string const n = NoOpeningMarks(normalizedLine);
    static char const* const who[] = {" who ", " whos ", " qui ", " quien ", " qui\xc3\xa9n ", " wer "};
    static char const* const head[] = {" guild master ", " guildmaster ", " gm ", " guild leader ", " leader ",
                                       " leads the guild ", " runs the guild ", " chef ", " maitre de guilde ",
                                       " ma\xc3\xaetre de guilde ", " meneur ", " lider ", " l\xc3\xad" "der ",
                                       " jefe ", " gildenmeister ", " gildenleiter ", " gildenchef "};
    bool w = false, h = false;
    for (char const* x : who)
        w = w || n.find(x) != std::string::npos;
    for (char const* x : head)
        h = h || n.find(x) != std::string::npos;
    return w && h;
}

// The answer to AsksLeader: `leader` the guild master's name; the asker or the bot that answers may be it.
// lang: 0 English, 1 French, 2 Spanish, 3 German.
inline std::string LeaderAnswer(std::string const& leader, bool askerIs, bool selfIs, int lang)
{
    bool const fr = lang == 1;
    bool const es = lang == 2;
    if (lang == 3)
        return askerIs ? "du, nat\xc3\xbcrlich" : selfIs ? "ich" : leader.empty() ? "" : "das ist " + leader;
    if (askerIs)
        return fr ? "c'est toi, bien s\xc3\xbbr" : es ? "eres t\xc3\xba, claro" : "you are, of course";
    if (selfIs)
        return fr ? "c'est moi" : es ? "soy yo" : "that's me";
    if (leader.empty())
        return "";
    return fr ? "c'est " + leader : es ? "es " + leader : "that's " + leader;
}

// A guild member the line names who is not online (3.4.2-e, the probe of 02/12: "and you Lettles, doing well?",
// Lettles offline, and the bot called the player "Lettles"): one bot says so, the model aside.
inline std::string AwayAnswer(std::string const& name, int lang)
{
    bool const fr = lang == 1;
    bool const es = lang == 2;
    if (lang == 3)
        return name + " ist gerade nicht online";
    return fr ? name + " n'est pas connect\xc3\xa9 l\xc3\xa0" : es ? name + " no est\xc3\xa1 conectado ahora"
                                                               : name + "'s not online right now";
}

// The answer to AsksRole, by the code (3.4.2, the Pilote's raid of 01/12: "qui tank ?" got "je vois pas ce que tu veux
// dire" from the bank): the bot that answers says who holds the role in the whole group. self: the bot holds it;
// others: the other members that hold it (the asker aside, 4 names at most); asker: the asker holds it.
// lang: 0 English, 1 French, 2 Spanish, 3 German (CoaMind's LANG_*). Nobody holding the role: a careful line, never a flat "no
// tank" (3.4.2-b, a test of 02/12: a "no healer" in a raid of 26 was not believable), "in the raid" in one.
inline std::string RoleAnswer(uint8_t role, bool self, std::vector<std::string> const& others, bool asker, int lang,
                              bool raid)
{
    if (role != ROLE_TANK && role != ROLE_HEAL)
        return "";
    bool const tank = role == ROLE_TANK;
    bool const fr = lang == 1;
    bool const es = lang == 2;
    bool const de = lang == 3;
    char const* const andWord = fr ? " et " : es ? " y " : de ? " und " : " and ";
    std::string names;
    size_t const n = std::min<size_t>(others.size(), 4);
    for (size_t i = 0; i < n; ++i)
        names += (i == 0 ? "" : i + 1 == n && others.size() == n ? andWord : ", ") + others[i];
    if (others.size() > n)
        names += fr ? " et d'autres" : es ? " y m\xc3\xa1s" : de ? " und andere" : " and more";
    if (self && names.empty())
        return tank ? (fr ? "c'est moi qui tank" : es ? "yo hago de tanque" : de ? "ich tanke" : "I'm tanking")
                    : (fr ? "c'est moi qui soigne" : es ? "yo curo" : de ? "ich heile" : "I'm healing");
    if (self)
        return fr ? "moi, avec " + names : es ? "yo, con " + names : de ? "ich, mit " + names : "me, with " + names;
    if (!names.empty())
    {
        bool const many = others.size() > 1;
        if (fr)
            return tank ? (many ? "les tanks : " : "le tank, c'est ") + names
                        : (many ? "les soigneurs : " : "le soigneur, c'est ") + names;
        if (es)
            return tank ? (many ? "tanques: " : "el tanque es ") + names
                        : (many ? "sanadores: " : "el sanador es ") + names;
        if (de)
            return tank ? (many ? "Tanks: " : "Tank ist ") + names : (many ? "Heiler: " : "Heiler ist ") + names;
        return tank ? (many ? "tanks: " : "tank: ") + names : (many ? "healers: " : "healer: ") + names;
    }
    if (asker && de)
        return tank ? "du bist der Tank!" : "du bist der Heiler!";
    if (asker)
        return tank ? (fr ? "c'est toi le tank !" : es ? "\xc2\xa1" "el tanque eres t\xc3\xba!" : "you're the tank!")
                    : (fr ? "c'est toi qui soignes !" : es ? "\xc2\xa1t\xc3\xba eres quien cura!" : "you're the healer!");
    if (fr)
        return std::string("personne n'est en ") + (tank ? "tank" : "soin") + (raid ? " dans le raid" : "") +
               " pour l'instant";
    if (es)
        return std::string("nadie va de ") + (tank ? "tanque" : "sanador") + (raid ? " en la banda" : "") +
               " por ahora";
    if (de)
        return std::string(raid ? "im Raid ist gerade niemand als " : "gerade ist niemand als ") +
               (tank ? "Tank" : "Heiler") + " eingeteilt";
    return std::string(raid ? "nobody in the raid is set as " : "nobody's set as ") + (tank ? "tank" : "healer") +
           " right now";
}

inline std::string RoleAnswer(uint8_t role, bool self, std::vector<std::string> const& others, bool asker, bool fr)
{
    return RoleAnswer(role, self, others, asker, fr ? 1 : 0, false);
}

// A line to the bots of a role ("les tanks ça va ?", "the healers, all good?", "dps, on me", "hey heals"), the user's
// raid of 01/12: every free bot of the role answers (RoleAnswerers). The noun after "les", "the" (the singular too:
// "les tank"), or the plural after "all", "hey", "yo", "ok". Opening the line, the plural only when a comma, a lone
// "?" or "!", or a word to them follows ("tanks ready?", "heals, mana ?", "dps on me"): "dps meter ?", "dps check",
// "heals trop bas", "tank le boss" are not to them (the Pilote's review, 01/12). "who tanks?", "qui heal ?" are not
// either: AsksRole's one bot. line: the player's line as typed.
inline uint8_t AddressedRole(std::string const& line)
{
    struct Noun
    {
        char const* word;
        uint8_t role;
        bool plural;
    };
    static Noun const nouns[] = {{"tanks", ROLE_TANK, true},      {"tank", ROLE_TANK, false},
                                 {"heals", ROLE_HEAL, true},      {"heal", ROLE_HEAL, false},
                                 {"healers", ROLE_HEAL, true},    {"healer", ROLE_HEAL, false},
                                 {"healeurs", ROLE_HEAL, true},   {"healeur", ROLE_HEAL, false},
                                 {"soigneurs", ROLE_HEAL, true},  {"soigneuses", ROLE_HEAL, true},
                                 {"soigneur", ROLE_HEAL, false},  {"dps", ROLE_DPS, true},
                                 {"dpss", ROLE_DPS, true},        {"deeps", ROLE_DPS, true}};
    static char const* const articles[] = {" les ", " the "};
    static char const* const calls[] = {" all ", " hey ", " yo ", " ok "};
    // Words to them after the noun opening the line.
    static char const* const toThem[] = {" ca va ", " ready ", " rdy ", " ok ", " prets ", " pret ", " prete ",
                                         " pretes ", " go ", " on ", " vous ", " you ", " mana ", " still ", " all ",
                                         " status ", " stop ", " attention ", " listen ", " ecoutez ", " how ",
                                         " comment ", " c est ", " are ", " u ", " tout ", " good ", " bien "};
    std::string const folded = FoldName(line);
    auto words = [](std::string const& text) {
        std::string out = " ";
        for (char c : text)
            if (Letter(c))
                out += c;
            else if (out.back() != ' ')
                out += ' ';
        if (out.back() != ' ')
            out += ' ';
        return out;
    };
    std::string const normalized = words(folded);
    size_t const start = folded.find_first_not_of(" 	");
    for (Noun const& n : nouns)
    {
        std::string const word = std::string(n.word) + " ";
        for (char const* a : articles)
            if (normalized.find(a + word) != std::string::npos)
                return n.role;
        if (!n.plural)
            continue;
        for (char const* c : calls)
            if (normalized.find(c + word) != std::string::npos)
                return n.role;
        if (start == std::string::npos || folded.compare(start, std::string(n.word).size(), n.word) != 0)
            continue;
        std::string const rest = folded.substr(start + std::string(n.word).size());
        if (!rest.empty() && Letter(rest[0]))
            continue;  // "tankss", "healerz": another word
        size_t const next = rest.find_first_not_of(" 	");
        if (next == std::string::npos || rest[next] == ',')
            return n.role;
        if (rest.find_first_not_of(" 	?!.") == std::string::npos)
            return n.role;  // "dps ?", "tanks!"
        std::string const after = words(rest);
        for (char const* t : toThem)
            if (after.rfind(t, 0) == 0)
                return n.role;
    }
    return ROLE_NONE;
}

// The bots that answer a line to a role: every free one holding it, at most `max` (RaidRepliesMax, within the
// crowd's hard cap), in an order drawn by `draw` (one value per pick). The first answers, the others follow.
inline std::vector<uint64_t> RoleAnswerers(std::vector<Member> const& members, uint8_t role, uint32_t max,
                                           std::vector<uint32_t> const& draw)
{
    std::vector<uint64_t> pool;
    for (Member const& m : members)
        if (m.eligible && m.role == role && role != ROLE_NONE)
            pool.push_back(m.guid);
    std::vector<uint64_t> out;
    for (uint32_t i = 0; i < std::max<uint32_t>(max, 1) && !pool.empty(); ++i)
    {
        size_t const at = (i < draw.size() ? draw[i] : 0) % pool.size();
        out.push_back(pool[at]);
        pool.erase(pool.begin() + at);
    }
    return out;
}

// The one bot of the party that answers: the one named, else (a line asking a role) the first able one holding it,
// else the one with the floor, else (a line to the group) one drawn by `draw`. 0: none, the bank's party ways stay
// as they are. `crowd`: a raid or battleground line in a group of CoaMindCrowd::CROWD_MIN or more (3.5, the probe of
// 01/12: the same bot first 9 times in 9): a line to the group draws its first bot, the floor's holder or not.
inline uint64_t PartyTarget(std::string const& lowered, std::string const& intent, std::vector<Member> const& members,
                            uint64_t floorHolder, uint32_t draw, uint8_t askedRole = ROLE_NONE, bool crowd = false,
                            bool holderNamed = false)
{
    for (Member const& m : members)
        if (Names(lowered, m.lowerName))
            return m.eligible ? m.guid : 0;  // a bot named but unable to answer: no other answers for it
    if (askedRole != ROLE_NONE)
        for (Member const& m : members)
            if (m.eligible && m.role == askedRole)
                return m.guid;
    bool const toGroup = ToGroup(lowered, intent);
    // A line to the whole party: the bot holding the floor takes it one draw in two, else any free bot (3.4.2, the
    // probe of 02/12: in a party of 5, the floor gave 9 lines of 9 to 2 bots, the other 2 never spoke).
    // `holderNamed`: the player's last line named the holder (Pace::LastNamed): it goes on with it, raid included.
    bool const floorTakes = !toGroup || holderNamed || (!crowd && (draw / 7) % 2 == 0);
    if (floorTakes)
        for (Member const& m : members)
            if (m.eligible && m.guid == floorHolder)
                return m.guid;
    if (!toGroup)
        return 0;
    // The draw: never the floor's holder again when another bot is free (3.4.2-e, a test of 02/12: in a
    // party of 5, the same bot answered 7 lines of 8).
    std::vector<uint64_t> eligible;
    for (Member const& m : members)
        if (m.eligible && m.guid != floorHolder)
            eligible.push_back(m.guid);
    if (eligible.empty())
        for (Member const& m : members)
            if (m.eligible)
                eligible.push_back(m.guid);
    return eligible.empty() ? 0 : eligible[draw % eligible.size()];
}

// The floor: the bot that answered a player keeps it FloorSeconds after its last line.
class Floor
{
public:
    void Give(uint64_t player, uint64_t bot, uint64_t nowMs, uint32_t seconds)
    {
        if (held_.size() > TABLE_MAX)
            held_.clear();
        held_[player] = {bot, nowMs + uint64_t(seconds) * 1000};
    }
    uint64_t Holder(uint64_t player, uint64_t nowMs) const
    {
        auto it = held_.find(player);
        return it == held_.end() || nowMs >= it->second.untilMs ? 0 : it->second.bot;
    }
    // Another bot has the floor with this player: it does not answer with the model.
    bool Blocks(uint64_t player, uint64_t bot, uint64_t nowMs) const
    {
        uint64_t const holder = Holder(player, nowMs);
        return holder && holder != bot;
    }

private:
    struct Held
    {
        uint64_t bot = 0;
        uint64_t untilMs = 0;
    };
    std::unordered_map<uint64_t, Held> held_;
};

// One model answer to a player's party lines per `seconds` (0: no limit). Two kinds of lines pass within the pace
// (29/11, the user's test: "un", "deux", "Wadron tu as faim ?" got "un quoi ?" and the line naming Wadron no answer;
// "Nobumos tu es quel race ?" just after Wadron's answer, none either): a line to the bot that took the last one (a
// burst: CoaMind answers once, the last line), and a line that names its bot or asks its role (`directed`). bot 0:
// the pace alone, as before.
constexpr uint32_t PENDING_FLOOR_SECONDS = 20;
constexpr uint32_t NAMED_FLOOR_SECONDS = 15;  // a bot named keeps the player's next line this long (raid too)

class Pace
{
public:
    bool Take(uint64_t player, uint64_t nowMs, uint32_t seconds, uint64_t bot = 0, bool directed = false)
    {
        if (!seconds)
            return true;
        if (last_.size() > TABLE_MAX)
            last_.clear();
        auto it = last_.find(player);
        if (it != last_.end() && nowMs < it->second.ms + uint64_t(seconds) * 1000 && !directed &&
            (!bot || bot != it->second.bot))
            return false;
        last_[player] = {nowMs, bot, directed};
        return true;
    }
    // The bot the player's last paced line named (or asked by its role), less than `seconds` ago: in a raid, the
    // player's next line goes on to it (3.4.2, the probe of 02/12: "salut Ruahuun", then "tu viens d'où ?" 3 s later
    // went to another bot). 0: none.
    uint64_t LastNamed(uint64_t player, uint64_t nowMs, uint32_t seconds) const
    {
        auto it = last_.find(player);
        return it == last_.end() || !it->second.directed || nowMs >= it->second.ms + uint64_t(seconds) * 1000
                   ? 0
                   : it->second.bot;
    }
    // The bot the player's last paced line went to, less than `seconds` ago (0: none): it holds the floor while it has
    // not answered yet (3.4.2, the test of 01/12: a line 3 s after "salut <bot>" went nowhere, 0 answers in 40 s:
    // the floor came only with the answer). PENDING_FLOOR_SECONDS: about the model's longest answer.
    uint64_t LastBot(uint64_t player, uint64_t nowMs, uint32_t seconds) const
    {
        auto it = last_.find(player);
        return it == last_.end() || !seconds || nowMs >= it->second.ms + uint64_t(seconds) * 1000 ? 0 : it->second.bot;
    }

private:
    struct Last
    {
        uint64_t ms = 0;
        uint64_t bot = 0;
        bool directed = false;
    };
    std::unordered_map<uint64_t, Last> last_;
};

// The bot that stays by its player while they talk.
enum class Hold
{
    Keep,
    Off,       // AiPlayerbot.CoaMind.Hold = 0, or the player's own group bot (it follows)
    Combat,
    Dead,
    Away,      // another map, too far, the player gone
    Travel,    // in a flight, a teleport, a queue's call: its own plans take it
    Order,     // a command it was given
    Expired
};

struct HoldState
{
    bool on = true;
    bool inPlayersGroup = false;
    bool inCombat = false;
    bool alive = true;
    bool playerThere = true;  // in the world, same map
    float distance = 0.0f;
    bool travelling = false;
    bool ordered = false;
};

inline Hold Check(HoldState const& s, uint64_t nowMs, uint64_t untilMs)
{
    if (!s.on || s.inPlayersGroup)
        return Hold::Off;
    if (s.inCombat)
        return Hold::Combat;
    if (!s.alive)
        return Hold::Dead;
    if (!s.playerThere || s.distance > HOLD_RANGE)
        return Hold::Away;
    if (s.travelling)
        return Hold::Travel;
    if (s.ordered)
        return Hold::Order;
    return nowMs >= untilMs ? Hold::Expired : Hold::Keep;
}

// Who may be held: a random bot, out of the player's group, that answered on a whisper or a /say.
inline bool MayHold(bool holdOn, bool randomBot, bool inPlayersGroup, bool party)
{
    return holdOn && randomBot && !inPlayersGroup && !party;
}

// The actions the model may propose. Anything else does nothing ("forget" stays with CoaMind).
enum class Act
{
    None,
    Invite,
    Follow,
    Wait
};

inline Act ActOf(std::string const& action)
{
    if (action == "invite")
        return Act::Invite;
    if (action == "follow")
        return Act::Follow;
    if (action == "wait")
        return Act::Wait;
    return Act::None;
}

// The same test as the bank's "wh_group_yes": no group on either side, not in an instance or a fight, level within 5.
inline bool FreeToGroup(bool botGrouped, bool playerGrouped, bool instance, bool combat, uint32_t botLevel,
                        uint32_t playerLevel)
{
    int32_t const gap = int32_t(botLevel) - int32_t(playerLevel);
    return !botGrouped && !playerGrouped && !instance && !combat && gap <= 5 && gap >= -5;
}

// Follow and wait: a bot of the player's group only; the command then checks its own rights, as when typed.
inline bool ActAllowed(Act act, bool actionsOn, bool freeToGroup, bool sameGroup)
{
    if (!actionsOn)
        return false;
    switch (act)
    {
        case Act::Invite:
            return freeToGroup;
        case Act::Follow:
        case Act::Wait:
            return sameGroup;
        default:
            return false;
    }
}

// Follow and wait move a bot of the player's group: only when the player's line asks it, whatever the model says
// ("Yaesha, what's your class?" got "wait", and the bot stayed: a test, 29/11). normalized: the line as
// CoaLiveRules::NormalizeWhisper makes it (lower case, words between spaces).
inline bool HasAny(std::string const& normalized, std::vector<char const*> const& words)
{
    for (char const* w : words)
        if (normalized.find(w) != std::string::npos)
            return true;
    return false;
}

inline bool AsksFollow(std::string const& normalized)
{
    static std::vector<char const*> const words = {
        // Never " suis " ("je suis mage") nor " viens " / " come " alone ("tu viens d'où ?", "where do you come from").
        " follow ", " suis moi ", " suis nous ", " suivez moi ", " viens avec ", " viens ici ", " viens là ",
        " venez ", " come with ", " come here ", " come on ", " on y va ", " let s go ", " lets go ", " with me ",
        " avec moi ", " on bouge "};
    return HasAny(normalized, words);
}

inline bool AsksWait(std::string const& normalized)
{
    static std::vector<char const*> const words = {
        " wait ", " stay ", " hold ", " stop ", " attends ", " attend ", " attendez ", " reste ", " restez ",
        " bouge pas ", " bougez pas ", " ne bouge ", " pause ", " pas bouger ", " un instant ", " une seconde ",
        " sec ", " brb "};
    return HasAny(normalized, words);
}

// The player's last line to the bot asks what the model proposes. asksGroup: CoaLiveRules::AsksGroup of that line
// (a request form, never the bank's broad "group" words), on top of FreeToGroup and CoaMind's "group" intent.
inline bool ActAsked(Act act, std::string const& normalized, bool asksGroup)
{
    if (act == Act::Follow)
        return AsksFollow(normalized);
    if (act == Act::Wait)
        return AsksWait(normalized);
    if (act == Act::Invite)
        return asksGroup;
    return false;
}

// A clear order to one bot of the player's group, never left to the model's choice (29/11: "Wadron Bot suis-moi"
// got "je suis déjà avec toi" and no "Following"): the code does it, the model may still talk. A party line must
// name the bot; a whisper is to it. Not a question ("tu me suis ?"), never both orders. normalized: NormalizeWhisper.
inline Act OrderOf(std::string const& normalized, bool question)
{
    if (question)
        return Act::None;
    static std::vector<char const*> const follow = {
        " suis moi ", " suivez moi ", " suis nous ", " suivez nous ", " viens avec moi ", " venez avec moi ",
        " follow ", " follow me ", " follow us ", " come with me ", " come with us "};
    static std::vector<char const*> const wait = {
        " attends moi ", " attendez moi ", " attends ici ", " attend ici ", " attendez ici ", " reste ici ",
        " restez ici ", " reste là ", " restez là ", " bouge pas ", " bougez pas ", " stay ", " stay here ",
        " wait here ", " wait for me "};
    bool const f = HasAny(normalized, follow);
    bool const w = HasAny(normalized, wait);
    return f == w ? Act::None : f ? Act::Follow : Act::Wait;
}

// A party line to every bot of the group ("all of you stay here", "tout le monde me suit"). `normalized`: the line
// with spaces around its words, as for OrderOf.
inline bool ToEveryone(std::string const& normalized)
{
    static std::vector<char const*> const everyone = {" all ",        " all of you ", " everyone ", " everybody ",
                                                      " you guys ",   " guys ",       " tous ",     " tout le monde ",
                                                      " vous tous ",  " les gars "};
    return HasAny(normalized, everyone);
}

// The bots that do a party order (29/11: "all of you stay here" and "brb" made one bot stay, the one that
// answered): the bots the line names, unless it speaks to everyone; no bot named: every bot of the group.
inline std::vector<uint64_t> OrderedBots(std::string const& lowered, std::string const& normalized,
                                         std::vector<Member> const& members)
{
    std::vector<uint64_t> named, all;
    for (Member const& m : members)
    {
        all.push_back(m.guid);
        if (Names(lowered, m.lowerName))
            named.push_back(m.guid);
    }
    return named.empty() || ToEveryone(normalized) ? all : named;
}

// The playerbots party commands that move a bot or send it to fight (29/11, final 8: "follow me <name>" in party chat
// made every bot of the group follow). A closed list: a command with a free argument ("q <quest>", "u <item>",
// "cast <spell>") is never cut by a name it happens to hold. lowered: the line in lower case.
inline bool OrderCommand(std::string const& lowered)
{
    static char const* const orders[] = {"follow", "stay",        "flee", "runaway",        "grind",
                                         "attack", "tank attack", "pull", "move from group"};
    size_t const start = lowered.find_first_not_of(' ');
    if (start == std::string::npos)
        return false;
    for (char const* o : orders)
    {
        std::string const order(o);
        if (lowered.compare(start, order.size(), order) == 0 &&
            (start + order.size() == lowered.size() || lowered[start + order.size()] == ' '))
            return true;
    }
    return false;
}

// Which bots of the group take a party line as a playerbots command: every one, as before, unless the line is an
// order (OrderCommand) that names some of them ("follow me lyra"): those only. "all", "tous"... (ToEveryone): every
// one. botNames: the bots' names, in the group's order.
inline std::vector<bool> NativeTakers(std::string const& line, std::vector<std::string> const& botNames)
{
    std::vector<bool> take(botNames.size(), true);
    std::string const lowered = FoldName(line);
    if (!OrderCommand(lowered))
        return take;
    std::string normalized = " ";
    for (char c : lowered)
    {
        if (Letter(c))
            normalized += c;
        else if (normalized.back() != ' ')
            normalized += ' ';
    }
    if (normalized.back() != ' ')
        normalized += ' ';
    if (ToEveryone(normalized))
        return take;
    std::vector<bool> named(botNames.size(), false);
    bool any = false;
    for (size_t i = 0; i < botNames.size(); ++i)
        any = (named[i] = Names(lowered, botNames[i])) || any;
    return any ? named : take;
}

// The code did this order for this pair a moment ago: the model's same action is not typed again ("Following" twice).
constexpr uint64_t ORDER_DONE_MS = 15 * 1000;

// The playerbots command the action types, as the player would.
inline char const* CommandOf(Act act) { return act == Act::Follow ? "follow" : act == Act::Wait ? "stay" : ""; }

// The order of a player's lines to one bot (29/11: "hey" to the model, then "you want group?" to the bank; the
// model's "hey there" came after the bank's answer). Every line gets a number; the model's answer carries the number
// of the line it answers. A later line the model never saw (the bank took it) makes that answer outdated: dropped,
// within a minute (a greeting long after a talk is no answer to it).
constexpr uint64_t OUTDATED_WINDOW_MS = 60 * 1000;

struct LineOrder
{
    uint64_t last = 0;    // the number of the player's last line to the bot
    uint64_t lastMs = 0;  // when
    uint64_t ask = 0;     // the number of the last line the model took
};

inline bool Outdated(LineOrder const& o, uint64_t answered, uint64_t nowMs)
{
    return answered && o.last > answered && nowMs - o.lastMs < OUTDATED_WINDOW_MS;
}

// The typing time of a model answer to a line the player said (whisper, bot named, party, targeted /say), the
// user's wish of 29/11 ("un peu mou", then "on part sur 2 secondes"): about 2 s, 1.4 to 2.5 s by the line's length,
// never 4 to 7 s. A wait, then a third of the bot's typing speed per character, capped. A line the player did not
// ask (CoaMind's greeting of a known player) keeps the bank's pace (the caller's rule). draw: any number.
constexpr uint32_t ANSWER_WAIT_MIN_MS = 1200;
constexpr uint32_t ANSWER_WAIT_MAX_MS = 1500;
constexpr uint32_t ANSWER_TYPING_MAX_MS = 1000;
constexpr uint64_t ASKED_WINDOW_MS = 30 * 1000;  // the player's line this recent: the answer was asked

inline bool Asked(LineOrder const& o, uint64_t nowMs) { return o.lastMs && nowMs - o.lastMs < ASKED_WINDOW_MS; }

inline uint32_t AnswerTypingMs(size_t length, uint32_t msPerChar, uint32_t draw)
{
    uint64_t const typing = uint64_t(length) * msPerChar / 3;
    return ANSWER_WAIT_MIN_MS + draw % (ANSWER_WAIT_MAX_MS - ANSWER_WAIT_MIN_MS + 1) +
           uint32_t(typing < ANSWER_TYPING_MAX_MS ? typing : ANSWER_TYPING_MAX_MS);
}

// The moments the code notes (CoaLive::NoteEvent).
inline bool EventKey(std::string const& key)
{
    return key == "dungeon" || key == "rez" || key == "duel_won" || key == "duel_lost" || key == "order";
}
}  // namespace CoaLiveMindRules

#endif
