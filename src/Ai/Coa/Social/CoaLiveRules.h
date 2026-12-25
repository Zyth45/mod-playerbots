/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COALIVERULES_H
#define PLAYERBOTS_COALIVERULES_H

#include <algorithm>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <regex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

// CoA Live (3.0): what bots say and do, by situation, from the bank of CoA IA MIND (tables playerbots_coa_live_*,
// spec BANQUE-LIVE-3.0). Pure rules: the bank, the draw, the pace, the human touch (typing time, typos, slang) and
// the reading of a whisper. No game object, so that they can be tested alone; CoaLive.cpp feeds them.

namespace CoaLive
{
enum Channel : uint8_t
{
    CH_NEAR = 0,     // /say or /emote next to the bot
    CH_GENERAL = 1,
    CH_TRADE = 2,
    CH_WORLD = 3,    // the world channel of the CoA client (ChatChannels id 1, "Ascension")
    CH_LFG = 4,
    CH_GUILD = 5,
    CH_WHISPER = 6,
    CH_PARTY = 10,
};

// A guild member who reads the guild chat at a client: no bot's session, no PlayerbotAI (a selfbot has one). The
// session is the proof during a login: a bot gets its PlayerbotAI only after OnPlayerLogin, so it passed for a player
// there (3.7: guildmates greeted every bot that came online, with nobody to read it, and no bot said its own hello).
inline bool ReadsGuildChat(bool botSession, bool hasBotAI) { return !botSession && !hasBotAI; }

// What the guild chat says of a member who comes online: a guildmate greets a real player; a random bot says hello
// itself, only while a real player of the guild is online to read it; the other bots (alts, class bots): nothing.
enum class GuildLogin : uint8_t { Nothing, Greeted, SaysHello };
inline GuildLogin OnGuildLogin(bool reader, bool randomBot, bool readerOnline)
{
    if (reader)
        return GuildLogin::Greeted;
    return randomBot && readerOnline ? GuildLogin::SaysHello : GuildLogin::Nothing;
}

// The channel a line is said on: the situation's, unless the caller asks another (whisper first, then party, then
// /say). 3.4.1: React set the situation's channel AFTER these options, so the bank's answer to a party or /say line
// (a "wh_" situation) went out as a whisper since 13/11.
inline uint8_t SaidOn(uint8_t situation, bool sayNear, bool sayParty, bool sayWhisper)
{
    if (sayWhisper)
        return CH_WHISPER;
    if (sayParty)
        return CH_PARTY;
    if (sayNear)
        return CH_NEAR;
    return situation;
}

// The soul of a bot (contract ACCROCHES-LLM-3.0); none: every weight is 10.
enum Archetype : uint8_t
{
    ARCH_LAZY = 0,
    ARCH_QUESTER,
    ARCH_WANDERER,
    ARCH_TRADER,
    ARCH_PVP,
    ARCH_COUNT,
    ARCH_NONE = ARCH_COUNT,
};

struct Line
{
    uint32_t id = 0;
    std::string situation;
    uint8_t channel = 0;
    uint8_t locale = 0;
    uint8_t levelBand = 0;  // 0 any, 1 = 1-19, 2 = 20-39, 3 = 40-59, 4 = 60
    uint32_t emote = 0;     // EmotesText id, 0 none
    std::string text;       // empty: the emote alone
    uint8_t weight[ARCH_COUNT] = {10, 10, 10, 10, 10};
    bool rare = false;
    uint8_t race = 0;   // night bank filters (0: any): the bot's race, class, zone
    uint8_t cls = 0;
    uint32_t zone = 0;
    uint8_t dayPart = 0;  // DayPart, read from the text when the bank takes the line
};

// The bot a line is drawn for (the night bank's filters), and the hour it speaks at.
struct Who
{
    uint8_t race = 0;
    uint8_t cls = 0;
    uint32_t zone = 0;
    int hour = -1;  // the server's local hour, 0-23; -1: not known, every line fits
};

// The hours a line makes sense at, from its own words ("evening all" was said at 9 in the morning, 3.7).
enum DayPart : uint8_t
{
    DAY_ANY = 0,
    DAY_MORNING = 1,  // "morning all": 5 to 11
    DAY_EVENING = 2,  // "evening all": 17 to 4
    DAY_NIGHT = 3,    // "gn": 20 to 5
    DAY_TONIGHT = 4,  // "a run tonight?": noon to 4
};

inline uint8_t DayPartOf(std::string const& text)
{
    // The words alone, one space around each: "Evening, %player!" is " evening player ".
    std::string words = " ";
    for (char const c : text)
    {
        unsigned char const u = static_cast<unsigned char>(c);
        if (u >= 'A' && u <= 'Z')
            words += char(u + 32);
        else if ((u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') || u >= 0x80)
            words += c;
        else if (words.back() != ' ')
            words += ' ';
    }
    if (words.back() != ' ')
        words += ' ';
    auto has = [&words](char const* w) { return words.find(w) != std::string::npos; };
    auto starts = [&words](char const* w) { return words.rfind(w, 0) == 0; };

    bool const morning = starts(" morning ") || has(" good morning ") || has(" guten morgen ") ||
                         (starts(" bonjour ") && has(" ce matin "));
    bool const evening = starts(" evening ") || has(" good evening ") || has(" bonsoir ") || starts(" abend ") ||
                         starts(" nabend ") || starts(" n abend ") || has(" guten abend ");
    // Both in one line, or "morning... or whatever time it is": the joke is that the speaker does not know.
    if ((morning && evening) || has(" whatever time ") || (evening && has(" bonjour ")))
        return DAY_ANY;
    if (morning)
        return DAY_MORNING;
    if (evening)
        return DAY_EVENING;
    // "night all", "nacht!"; not "night elves are...", "night shift reporting in".
    static char const* const notBye[] = {" night elf ", " night elves ", " night shift ", " night owls ", " night owl ", " night elfs "};
    bool night = starts(" night ") || starts(" nacht ");
    for (char const* other : notBye)
        night = night && !starts(other);
    if (night || has(" gn ") || has(" gn8 ") || has(" good night ") || has(" bonne nuit ") || has(" gute nacht "))
        return DAY_NIGHT;
    if (has(" tonight ") || has(" ce soir ") || has(" heute abend ") || has(" heut abend "))
        return DAY_TONIGHT;
    return DAY_ANY;
}

inline bool FitsHour(uint8_t dayPart, int hour)
{
    if (hour < 0)
        return true;
    switch (dayPart)
    {
        case DAY_MORNING:
            return hour >= 5 && hour < 12;
        case DAY_EVENING:
            return hour >= 17 || hour < 5;
        case DAY_NIGHT:
            return hour >= 20 || hour < 6;
        case DAY_TONIGHT:
            return hour >= 12 || hour < 5;
        default:
            return true;
    }
}

struct Rule
{
    uint32_t chancePct = 0;
    uint32_t delayMinMs = 0;
    uint32_t delayMaxMs = 0;
    uint32_t botCdS = 0;
    uint32_t scopeCdS = 0;
    uint32_t scopePer10Min = 0;  // 0 none
    bool needPlayer = true;
};

inline uint8_t LevelBand(uint32_t level)
{
    if (level < 20)
        return 1;
    if (level < 40)
        return 2;
    if (level < 60)
        return 3;
    return 4;
}

// AiPlayerbot.CoaLive.GuildLevelUpStep: the last round level passed between two levels, 0 for none. Several levels gained
// at once count: from 9 to 11 is level 10.
inline uint32_t GuildMilestone(uint32_t oldLevel, uint32_t newLevel, uint32_t step)
{
    if (!step || newLevel <= oldLevel)
        return 0;
    uint32_t const last = newLevel / step * step;
    return last > oldLevel ? last : 0;
}

// A small deterministic random source (the game side seeds it from urand), so that the rules can be tested.
struct Rng
{
    std::function<uint32_t(uint32_t, uint32_t)> between;  // inclusive
    bool Roll(uint32_t pct) const { return pct >= 100 || (pct > 0 && between(0, 99) < pct); }
};

// ---------------------------------------------------------------- text

// Every "%name" of the text, in order. A placeholder is '%' followed by lower-case letters.
inline std::vector<std::string> Placeholders(std::string const& text)
{
    std::vector<std::string> out;
    for (size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] != '%')
            continue;
        size_t j = i + 1;
        while (j < text.size() && text[j] >= 'a' && text[j] <= 'z')
            ++j;
        if (j > i + 1)
            out.push_back(text.substr(i + 1, j - i - 1));
        i = j - 1;
    }
    return out;
}

// The text with its placeholders filled; false when one of them has no value (the line is then skipped). A longer
// name wins ("%subzone" is not "%s" + "ubzone").
inline bool Fill(std::string const& text, std::map<std::string, std::string> const& values, std::string& out)
{
    out.clear();
    for (size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] != '%')
        {
            out += text[i];
            continue;
        }
        size_t j = i + 1;
        while (j < text.size() && text[j] >= 'a' && text[j] <= 'z')
            ++j;
        if (j == i + 1)
        {
            out += '%';
            continue;
        }
        auto it = values.find(text.substr(i + 1, j - i - 1));
        if (it == values.end() || it->second.empty())
            return false;
        out += it->second;
        i = j - 1;
    }
    return true;
}

// The words of a template, placeholders and the rest kept apart: the human touch only changes plain words, never a
// filled placeholder, an item link or a name.
struct Token
{
    std::string text;
    bool word = false;  // plain letters, may be abbreviated or get a typo
};

inline bool AsciiLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

inline std::vector<Token> Tokenize(std::string const& text)
{
    std::vector<Token> out;
    size_t i = 0;
    while (i < text.size())
    {
        size_t j = i;
        if (text[i] == '%')
        {
            ++j;
            while (j < text.size() && text[j] >= 'a' && text[j] <= 'z')
                ++j;
            out.push_back({text.substr(i, j - i), false});
        }
        else if (AsciiLetter(text[i]) || static_cast<unsigned char>(text[i]) >= 0x80 || text[i] == '\'')
        {
            while (j < text.size() &&
                   (AsciiLetter(text[j]) || static_cast<unsigned char>(text[j]) >= 0x80 || text[j] == '\''))
                ++j;
            out.push_back({text.substr(i, j - i), true});
        }
        else
        {
            ++j;
            out.push_back({text.substr(i, 1), false});
        }
        i = j;
    }
    return out;
}

inline std::string Join(std::vector<Token> const& tokens)
{
    std::string out;
    for (Token const& t : tokens)
        out += t.text;
    return out;
}

inline std::string AsciiLower(std::string s)
{
    for (char& c : s)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return s;
}

// Slang: a whole word (or a phrase of whole words, "no problem") of the slang table becomes its short form, each
// at abbrevPct. Phrases are tried before single words.
inline void Abbreviate(std::vector<Token>& tokens, std::vector<std::pair<std::string, std::string>> const& slang,
                       uint32_t abbrevPct, Rng const& rng)
{
    if (slang.empty() || abbrevPct == 0)
        return;
    for (auto const& [full, shortForm] : slang)
    {
        // The phrase as tokens: words separated by single spaces.
        std::vector<std::string> words;
        size_t s = 0;
        while (s <= full.size())
        {
            size_t e = full.find(' ', s);
            if (e == std::string::npos)
                e = full.size();
            if (e > s)
                words.push_back(full.substr(s, e - s));
            s = e + 1;
        }
        if (words.empty())
            continue;
        size_t const span = words.size() * 2 - 1;  // word, space, word...
        for (size_t i = 0; i + span <= tokens.size(); ++i)
        {
            bool match = true;
            for (size_t k = 0; k < words.size() && match; ++k)
            {
                Token const& t = tokens[i + k * 2];
                match = t.word && AsciiLower(t.text) == words[k];
                if (match && k + 1 < words.size())
                    match = !tokens[i + k * 2 + 1].word && tokens[i + k * 2 + 1].text == " ";
            }
            if (!match || !rng.Roll(abbrevPct))
                continue;
            tokens[i] = {shortForm, false};
            tokens.erase(tokens.begin() + i + 1, tokens.begin() + i + span);
        }
    }
}

// The French letters a hurried player types without their accent (UTF-8, two bytes each).
inline bool StripOneAccent(std::string& word, size_t at)
{
    static std::pair<char const*, char> const accents[] = {
        {"\xC3\xA9", 'e'}, {"\xC3\xA8", 'e'}, {"\xC3\xAA", 'e'}, {"\xC3\xA0", 'a'}, {"\xC3\xA2", 'a'},
        {"\xC3\xB4", 'o'}, {"\xC3\xBB", 'u'}, {"\xC3\xB9", 'u'}, {"\xC3\xAE", 'i'}, {"\xC3\xA7", 'c'},
    };
    for (auto const& [utf8, plain] : accents)
        if (word.compare(at, 2, utf8) == 0)
        {
            word.replace(at, 2, 1, plain);
            return true;
        }
    return false;
}

// One typo at most in the line, in a plain word of 3 letters or more: two letters swapped, a letter dropped or
// doubled, an accent forgotten (French); or the capital or the final full stop of the line left out.
inline void Typo(std::vector<Token>& tokens, uint32_t typoPct, bool french, Rng const& rng)
{
    if (!rng.Roll(typoPct))
        return;

    uint32_t const kind = rng.between(0, french ? 5 : 4);
    if (kind == 4)  // the final full stop, or else the capital
    {
        if (!tokens.empty() && tokens.back().text == "." && !tokens.back().word)
        {
            tokens.pop_back();
            return;
        }
        for (Token& t : tokens)
            if (t.word && t.text[0] >= 'A' && t.text[0] <= 'Z')
            {
                t.text[0] = static_cast<char>(t.text[0] - 'A' + 'a');
                return;
            }
        return;
    }

    std::vector<size_t> candidates;
    for (size_t i = 0; i < tokens.size(); ++i)
        if (tokens[i].word && tokens[i].text.size() >= 3)
            candidates.push_back(i);
    if (candidates.empty())
        return;
    std::string& w = tokens[candidates[rng.between(0, static_cast<uint32_t>(candidates.size()) - 1)]].text;

    if (kind == 5)  // an accent forgotten
    {
        for (size_t i = 0; i + 1 < w.size(); ++i)
            if (StripOneAccent(w, i))
                return;
        return;
    }

    // Letters only (ASCII), never the first one: a name-like word keeps its look.
    std::vector<size_t> pos;
    for (size_t i = 1; i < w.size(); ++i)
        if (AsciiLetter(w[i]))
            pos.push_back(i);
    if (pos.empty())
        return;
    size_t const p = pos[rng.between(0, static_cast<uint32_t>(pos.size()) - 1)];
    switch (kind)
    {
        case 0:  // swapped with the next ASCII letter
            if (p + 1 < w.size() && AsciiLetter(w[p + 1]) && w[p] != w[p + 1])
                std::swap(w[p], w[p + 1]);
            else if (p > 1 && AsciiLetter(w[p - 1]) && w[p] != w[p - 1])
                std::swap(w[p], w[p - 1]);
            break;
        case 1:  // dropped
            w.erase(p, 1);
            break;
        default:  // doubled, unless it would make three in a row
            if (!(p + 1 < w.size() && w[p + 1] == w[p]) && !(w[p - 1] == w[p]))
                w.insert(p, 1, w[p]);
            break;
    }
}

// The time a player takes to think and type the line.
inline uint32_t TypingMs(Rule const& rule, size_t length, uint32_t msPerChar, Rng const& rng)
{
    uint32_t const lo = std::min(rule.delayMinMs, rule.delayMaxMs), hi = std::max(rule.delayMinMs, rule.delayMaxMs);
    return rng.between(lo, hi) + static_cast<uint32_t>(length) * msPerChar;
}

// ---------------------------------------------------------------- whispers

// Whether CoA Live takes a whisper. Off (AiPlayerbot.CoaLive.Enable = 0), never: every whisper goes exactly where
// it went before 3.0 (the commands, then the old free chat replies). On, only a real player's whisper to a random
// bot that is not its own master's.
inline bool TakesWhisper(bool enabled, bool fromRealPlayer, bool toRandomBot, bool fromIsMaster)
{
    return enabled && fromRealPlayer && toRandomBot && !fromIsMaster;
}

struct Intent
{
    uint32_t priority = 0;
    std::string intent;
    std::vector<std::string> keywords;  // each padded with spaces: " how much "
};

inline std::vector<std::string> SplitKeywords(std::string const& list)
{
    std::vector<std::string> out;
    size_t s = 0;
    while (s <= list.size())
    {
        size_t e = list.find(',', s);
        if (e == std::string::npos)
            e = list.size();
        std::string k = list.substr(s, e - s);
        size_t const a = k.find_first_not_of(' '), b = k.find_last_not_of(' ');
        if (a != std::string::npos)
            out.push_back(" " + k.substr(a, b - a + 1) + " ");
        s = e + 1;
    }
    return out;
}

// A whisper made ready for the keywords: already in lower case (the game side lowers UTF-8 with the core), every
// character that is neither a letter nor a digit becomes a space (the apostrophe too: "t'es" -> "t es"), bytes of a
// UTF-8 letter kept, single spaces, one at each end.
inline std::string NormalizeWhisper(std::string const& lowered)
{
    std::string out = " ";
    for (char c : lowered)
    {
        bool const keep = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || static_cast<unsigned char>(c) >= 0x80;
        if (keep)
            out += c;
        else if (out.back() != ' ')
            out += ' ';
    }
    if (out.back() != ' ')
        out += ' ';
    return out;
}

// A line without its links and colours, a space in their place: what the player wrote themself. An item's name is in
// the client's language, not the player's ("combien [Robe of the Magi] ?" was read as English). Any case of "|H".
inline std::string WithoutLinks(std::string const& line)
{
    auto mark = [&line](std::size_t from) {
        for (std::size_t i = from; i + 1 < line.size(); ++i)
            if (line[i] == '|' && (line[i + 1] == 'h' || line[i + 1] == 'H'))
                return i;
        return std::string::npos;
    };
    std::string out;
    for (std::size_t i = 0; i < line.size();)
    {
        if (line[i] != '|' || i + 1 >= line.size())
        {
            out += line[i++];
            continue;
        }
        char const kind = line[i + 1];
        std::size_t next = i + 2;
        if (kind == 'c' || kind == 'C')
            next = i + 10;  // |cAARRGGBB
        else if (kind == 'h' || kind == 'H')
        {
            // |Hdata|h[name]|h
            std::size_t const name = mark(i + 2);
            std::size_t const end = name == std::string::npos ? name : mark(name + 2);
            if (end != std::string::npos)
                next = end + 2;
        }
        out += ' ';
        i = std::min(next, line.size());
    }
    return out;
}

// The intent of a normalized whisper: the first intent (by priority) one of whose keywords is in it, else
// "fallback".
inline std::string Classify(std::string const& normalized, std::vector<Intent> const& intents)
{
    for (Intent const& intent : intents)
        for (std::string const& k : intent.keywords)
            if (normalized.find(k) != std::string::npos)
                return intent.intent;
    return "fallback";
}

// A bot's " Bot" surname is not the question "are you a bot?" (3.4.1: "hi Rowan Bot, how are you?" got the bank's
// "bot" lines). In a normalized line, " <word> bot " where isBotFirst(word) (a bot of that first name and that
// surname is online) becomes " <word> ": "Rowan Bot are you a bot?" still asks. isBotFirst gets the lower case word.
inline std::string DropBotSurnames(std::string const& normalized, std::function<bool(std::string const&)> const& isBotFirst)
{
    std::string out = normalized;
    for (size_t at = out.find(" bot "); at != std::string::npos; at = out.find(" bot ", at + 1))
    {
        if (at == 0)
            continue;  // "bot" first: no word before it
        size_t const start = out.rfind(' ', at - 1);
        if (start == std::string::npos)
            continue;
        std::string const word = out.substr(start + 1, at - start - 1);
        if (!word.empty() && isBotFirst(word))
            out.erase(at, 4);  // " bot": the space after it stays
    }
    return out;
}

// A line that asks to group, in either language and whatever the bot's locale ("tu veux grouper avec nous ?",
// "on groupe ?", "invite-moi", "wanna group up"): the bank's keywords are whole words ("groupe" is not "grouper"), and
// those of one locale only. The user's test of 29/11: the model promised a group the bot never sent.
inline bool AsksGroup(std::string const& normalized)
{
    // Forms of a request only: "je suis groupé", "en groupe avec mes potes", "mon groupe de raid est nul" ask nothing.
    static char const* const ask[] = {" grouper ", " groupe avec moi ", " groupe avec nous ", " on groupe ",
                                      " tu groupes ", " tu groupe ", " groupons ", " invite moi ", " inv moi ",
                                      " tu m invites ", " tu m invite ", " tu m inv ", " m inviter ",
                                      " tu viens avec moi ", " tu viens avec nous ", " viens avec moi ",
                                      " viens avec nous ", " rejoins moi ", " rejoins nous ", " tu nous rejoins ",
                                      " tu me rejoins ", " faire équipe ", " faire equipe ", " on fait équipe ",
                                      " on fait equipe ", " group up ", " wanna group ", " want to group ",
                                      " want group ", " join me ", " join us ", " inv me ", " invite me ",
                                      " come with me ", " come with us ", " can u inv ", " can you inv ",
                                      " can you invite ", " can u invite ", " inv pls ", " inv plz ", " inv please ",
                                      " invite pls ", " invite please ", " can i join ", " mind if i join ",
                                      " lets group ", " let s group ", " party up ", " need a group ", " group pls ",
                                      " grp pls ", " want a group ", " join you ", " join u ", " lfg ", " lfm ",
                                      " tu peux m inviter ", " inv stp ", " invite stp ", " je peux venir ",
                                      " je peux te rejoindre ", " je peux vous rejoindre ", " faire un donjon ",
                                      " do a dungeon ", " run a dungeon "};
    // A short line that is only the ask: "inv", "invite ?", "group?", "grp", "groupe ?".
    static char const* const alone[] = {" inv ", " invite ", " group ", " grp ", " groupe ", " party "};
    // A refusal that holds one of the forms ("je veux pas grouper", "don't invite me").
    static char const* const no[] = {" je veux pas grouper ", " j veux pas grouper ", " je ne veux pas grouper ",
                                     " pas besoin de grouper ", " m invite pas ", " m inv pas ", " ne m invite ",
                                     " pas m inviter ", " don t want to group ", " dont want to group ",
                                     " don t invite ", " dont invite ", " do not invite ", " not grouping "};
    for (char const* word : no)
        if (normalized.find(word) != std::string::npos)
            return false;
    for (char const* word : ask)
        if (normalized.find(word) != std::string::npos)
            return true;
    for (char const* word : alone)
        if (normalized == word)
            return true;
    return false;
}

// A line about guilds that asks something done: the player offers their guild ("join my guild", "tu veux rejoindre
// ma guilde", "je recrute") or asks into the bot's ("invite me to your guild", "tu peux m'inviter dans ta guilde",
// "are you recruiting?"). "your guild is cool?" or "is your guild a good place?" ask nothing: a talk line (29/11).
inline bool AsksGuild(std::string const& normalized)
{
    static char const* const ask[] = {
        " join my guild ", " join our guild ", " in my guild ", " in our guild ", " to my guild ", " my guild is recruiting ",
        " recruiting ", " recruit ", " looking for a guild ", " lf guild ", " lfguild ", " need a guild ",
        " want a guild ", " looking for guild ", " invite me to your guild ", " inv me to your guild ",
        " invite me in your guild ", " can i join your guild ", " join your guild ", " ginv ", " guild invite ",
        " guild inv ", " rejoindre ma guilde ", " rejoins ma guilde ", " dans ma guilde ", " dans notre guilde ",
        " rejoindre notre guilde ", " je recrute ", " on recrute ", " recrute ", " recrutes ", " recrutez ",
        " recrutement ", " cherches une guilde ", " cherche une guilde ", " sans guilde ", " m inviter dans ta guilde ",
        " invite moi dans ta guilde ", " inv moi dans ta guilde ", " m invites dans ta guilde ",
        " m invite dans ta guilde ", " rejoindre ta guilde ", " entrer dans ta guilde ", " rentrer dans ta guilde "};
    for (char const* word : ask)
        if (normalized.find(word) != std::string::npos)
            return true;
    return false;
}

// A line about buying or selling: a trade word, or a "how much" / "combien" about a price. "and you have how much
// ilevel?" or "combien de temps tu joues ?" ask about the bot, a talk line for IA MIND+ (29/11: the bank's "maybe, what
// do you need" to an item level question).
inline bool AsksTrade(std::string const& normalized)
{
    static char const* const trade[] = {" wts ", " wtb ", " buy ", " sell ", " selling ", " buying ", " price ",
                                        " cost ", " costs ", " for sale ", " vds ", " ach ", " vends ", " vendre ",
                                        " achète ", " achete ", " acheter ", " prix ", " coute ", " coûte ",
                                        " à vendre ", " a vendre "};
    for (char const* word : trade)
        if (normalized.find(word) != std::string::npos)
            return true;
    if (normalized.find(" how much ") == std::string::npos && normalized.find(" combien ") == std::string::npos)
        return false;
    // "how much" about the bot or its gear, not a price.
    static char const* const about[] = {
        " ilevel ", " ilvl ", " ilv ", " item level ", " level ", " lvl ", " lv ", " gs ", " gearscore ", " hp ",
        " health ", " dps ", " mana ", " armor ", " crit ", " haste ", " xp ", " exp ", " played ", " time ", " old ",
        " years ", " you have ", " u have ", " do you have ", " have you ", " ans ", " niveau ", " lvl ", " vie ",
        " temps ", " tu as ", " t as ", " vous avez ", " tu fais ", " t fais ", " de dps ", " d heures ", " heures ",
        " hours ", " kills ", " morts ", " deaths "};
    for (char const* word : about)
        if (normalized.find(word) != std::string::npos)
            return false;
    return true;
}

// Keywords, but a "group" or "guild" intent only on a request form (AsksGroup, AsksGuild): the bank's words
// ("group", "dungeon", "guild") also catch "my group sucks" or "your guild is cool?", which go to the talk.
inline std::string ClassifyAsked(std::string const& normalized, std::vector<Intent> const& intents, bool asksGroup,
                                 bool asksGuild)
{
    for (Intent const& intent : intents)
    {
        if ((intent.intent == "group" && !asksGroup) || (intent.intent == "guild" && !asksGuild) ||
            (intent.intent == "trade" && !AsksTrade(normalized)))
            continue;
        for (std::string const& k : intent.keywords)
            if (normalized.find(k) != std::string::npos)
                return intent.intent;
    }
    return "fallback";
}

// The intent of a line: the line's language first, the other language when it finds nothing, and a request to group
// whatever the keywords said after the bot and guild intents. "group" and "guild" only on a request form, in both
// languages (29/11: "your guild is cool?" was taken for a recruiting offer).
// A question is never "fine", the player's own answer ("good", "yes, all good"): 3.4.1, "anyone know a good spot to
// level around here?" got "nice" / "awesome" from three bots (question: the line holds a '?').
inline std::string LineIntentOf(std::string const& normalized, std::vector<Intent> const& own,
                                std::vector<Intent> const& other, bool question = false)
{
    bool const asks = AsksGroup(normalized);
    bool const guild = AsksGuild(normalized);
    std::string intent = ClassifyAsked(normalized, own, asks, guild);
    if (intent == "fallback")
        intent = ClassifyAsked(normalized, other, asks, guild);
    if (question && intent == "fine")
        intent = "fallback";
    if (intent != "bot" && intent != "guild" && asks)
        return "group";
    return intent;
}

// The answer to a request to group, with its reason (29/11: "tu veux grouper ?" got "not now, sorry" twice, no
// reason given). Never a draw: only a hard reason refuses. The player already in a group with room, and the bot that
// would accept the invite (PlayerbotSecurity: PLAYERBOT_SECURITY_INVITE): "invite me", the player invites.
// wh_group_yes (the bot invites), wh_group_invite_me, wh_group_no_busy (the bot in a group, an instance, a fight),
// wh_group_no_level (more than 5 levels apart), wh_group_no_full. Without lines in the bank: wh_group_no.
inline char const* GroupAnswer(bool botGrouped, bool instance, bool combat, int32_t levelGap, bool playerGrouped,
                               bool playerGroupFull, bool botAcceptsInvite)
{
    if (botGrouped || instance || combat)
        return "wh_group_no_busy";
    if (levelGap > 5 || levelGap < -5)
        return "wh_group_no_level";
    if (!playerGrouped)
        return "wh_group_yes";
    if (playerGroupFull)
        return "wh_group_no_full";
    return botAcceptsInvite ? "wh_group_invite_me" : "wh_group_no";
}

// The language of a player's line, for the bank's answer: French (2) or English (0) by its common words and accents,
// else `fallback` (the bot's locale). A French player with an enUS client gets French lines (29/11: "salut, tu fais
// quoi de beau ?" got "killing stuff, the usual"). Words in both languages ("on", "me", "a") count for neither.
// normalized: NormalizeWhisper.
inline uint8_t LineLocaleOf(std::string const& normalized, uint8_t fallback)
{
    static char const* const fr[] = {
        " je ", " j ", " tu ", " il ", " elle ", " nous ", " vous ", " est ", " es ", " suis ", " sont ",
        " pas ", " ne ", " ça ", " ca ", " quoi ", " qui ", " que ", " qu ", " le ", " les ", " une ", " des ",
        " du ", " de ", " et ", " avec ", " pour ", " dans ", " sur ", " mais ", " où ", " oui ", " non ",
        " bonjour ", " salut ", " merci ", " moi ", " toi ", " fais ", " fait ", " veux ", " peux ", " bien ",
        " beau ", " coucou ", " stp ", " svp ", " groupe ", " donjon ", " cc ", " slt ", " bjr ", " mdr "};
    static char const* const en[] = {
        " the ", " you ", " your ", " is ", " are ", " am ", " not ", " what ", " who ", " with ", " for ",
        " my ", " it ", " to ", " and ", " do ", " does ", " doing ", " how ", " hi ", " hello ", " hey ",
        " thanks ", " thx ", " yes ", " no ", " can ", " want ", " wanna ", " lets ", " let ", " group ",
        " dungeon ", " i ", " im ", " where ", " why ", " up ", " sup ", " ty ", " lol "};
    int score = 0;
    for (char const* w : fr)
        if (normalized.find(w) != std::string::npos)
            ++score;
    for (char const* w : en)
        if (normalized.find(w) != std::string::npos)
            --score;
    static char const* const accents[] = {"é", "è", "ê", "à", "ç", "ù", "û", "ô", "î"};
    for (char const* a : accents)
        if (normalized.find(a) != std::string::npos)
        {
            ++score;
            break;
        }
    return score > 0 ? uint8_t(2) : score < 0 ? uint8_t(0) : fallback;
}

// A whisper that asks the price ("how much?", "price?", "combien ?"): a question, never a yes.
// normalized: NormalizeWhisper.
inline bool AsksPrice(std::string const& normalized)
{
    static char const* const price[] = {" how much ", " price ", " pc ", " cost ", " costs ", " how many g ",
                                        " what do you want for ", " what u want for ", " hm ", " combien ", " prix ",
                                        " coute ", " coûte ", " tu le vends ", " tu la vends ", " tu en veux ",
                                        " wie viel ", " wieviel ", " kostet ", " wie teuer ", " preis "};
    for (char const* word : price)
        if (normalized.find(word) != std::string::npos)
            return true;
    return false;
}

// The words that agree to a deal even next to a question: "send it", "deal", "je prends".
inline bool SaysSendIt(std::string const& normalized)
{
    static char const* const strong[] = {" deal ", " take it ", " ill take it ", " send it ", " cod ", " buy it ",
                                         " je prends ", " je le prends ", " je la prends ", " envoie ",
                                         " marche conclu ", " marché conclu "};
    for (char const* word : strong)
        if (normalized.find(word) != std::string::npos)
            return true;
    return false;
}

// A whisper that links the item of the deal ("[Linen Cloth]", "[Linen Cloth] ?"): it names the item, it does not
// buy it. lowered: the whisper in lower case, item links kept ("|hitem:<id>:").
inline bool NamesItem(std::string const& lowered, uint32_t itemId)
{
    return itemId && lowered.find("|hitem:" + std::to_string(itemId) + ":") != std::string::npos;
}

// A yes to a deal the bot offered (its WTS, an artisan's quote): only a clear one. SaysSendIt counts even next to a
// question ("how much? ok send it"); "ok", "sure", "oui" only without a price question ("ok how much?" is a
// question). A link of the item alone is not a yes (a player's report: "which item?" -> "[Linen Cloth]" got the
// cloth COD): it names the item, the bot quotes and waits. A trade or craft word alone ("wts", "how much", "do you
// sell") is never a yes either.
// normalized: NormalizeWhisper; lowered: the whisper in lower case, item links kept ("|hitem:<id>:").
inline bool PlainYes(std::string const& normalized)
{
    if (SaysSendIt(normalized))
        return true;
    if (AsksPrice(normalized))
        return false;
    static char const* const yes[] = {" yes ", " yep ", " yeah ", " ya ", " sure ", " ok ", " okay ", " k ",
                                      " oui ", " ouais ", " d accord ", " dac ", " ca marche ", " ça marche "};
    for (char const* word : yes)
        if (normalized.find(word) != std::string::npos)
            return true;
    return false;
}

// A German yes ("sag ja und ich schick's", the bank's craft quotes): "ja" opens the answer; inside a line it is a mere
// filler ("das ist ja teuer"), and "ja, warte" is not yet one.
inline bool GermanYes(std::string const& normalized)
{
    if (normalized.rfind(" ja ", 0) != 0 || AsksPrice(normalized))
        return false;
    for (char const* word : {" aber ", " nicht ", " teuer ", " nein ", " nee ", " moment ", " warte ", " später ", " spater ",
                             " gleich ", " kein ", " keine ", " vielleicht ", " sehen ", " wer ", " was "})
        if (normalized.find(word) != std::string::npos)
            return false;
    return true;
}

// The answer to a quote the bot whispered to this very player (CoA Economy keeps it 5 minutes): a yes in any language.
inline bool ConfirmsDeal(std::string const& normalized, std::string const& /*lowered*/, uint32_t /*itemId*/)
{
    return PlainYes(normalized) || GermanYes(normalized);
}

// A clear no to a deal ("no", "too much", "non", "trop cher"): the bot forgets it.
inline bool DeclinesDeal(std::string const& normalized)
{
    static char const* const no[] = {" no ", " nah ", " nope ", " no thanks ", " too much ", " too expensive ",
                                     " pass ", " nvm ", " non ", " trop cher ", " laisse tomber ", " tant pis ",
                                     " nein ", " nee ", " zu teuer "};
    for (char const* word : no)
        if (normalized.find(word) != std::string::npos)
            return true;
    return false;
}

// What a whisper to a bot with a live offer (its WTS) does: a clear yes closes the deal; a price question or the
// item named gets the price and the offer stays open, waiting for a yes; anything else gets the usual answer.
// No: a refusal, even after an "ok" ("ok too expensive"): nothing is sold, the usual answer.
enum class OfferAnswer : uint8_t { Yes, Quote, No, Other };
// priceTold: the bot whispered its price to this very player. The announce was made to all: before that, a lone "ok" may
// answer something else, so it gets the price first (3.7: an "ok" in a chat mailed the item, cash on delivery). The
// strong words ("send it", "deal") and a yes that links the item need no price told.
inline OfferAnswer AnswerToOffer(std::string const& normalized, std::string const& lowered, uint32_t itemId,
                                 bool priceTold = true)
{
    if (DeclinesDeal(normalized))
        return AsksPrice(normalized) ? OfferAnswer::Quote : OfferAnswer::No;
    if (SaysSendIt(normalized))
        return OfferAnswer::Yes;
    if (PlainYes(normalized) || GermanYes(normalized))
        return priceTold || NamesItem(lowered, itemId) ? OfferAnswer::Yes : OfferAnswer::Quote;
    if (AsksPrice(normalized) || NamesItem(lowered, itemId))
        return OfferAnswer::Quote;
    return OfferAnswer::Other;
}

// The price a bot whispers to one player for its Trade offer. It counts once it is said (the bot types it first: two
// quick "ok" bought before the price was read), and for 5 minutes, as an artisan's quote.
constexpr uint64_t PRICE_HOLDS_MS = 5 * 60 * 1000;
struct PriceSaid
{
    uint64_t dueMs = 0;    // when the price is said (its line of the queue); 0: never asked
    uint64_t untilMs = 0;  // a yes counts until then
};
// queued: that line still waits in the queue.
inline bool PriceHeard(PriceSaid const& said, bool queued, uint64_t nowMs)
{
    return said.dueMs && !queued && nowMs >= said.dueMs && nowMs < said.untilMs;
}
// The price goes out again: one already heard still counts meanwhile, for longer.
inline void NotePrice(PriceSaid& said, bool heard, uint64_t dueMs)
{
    if (!heard)
        said.dueMs = dueMs;
    said.untilMs = dueMs + PRICE_HOLDS_MS;
}

// A whisper that says yes to the bot's own Trade announce (WTS: the item goes by mail, cash on delivery): only a
// clear yes (ConfirmsDeal). Anything else ("how much?", "looking for a guild?", "lol") is answered as a whisper (a
// price question: with the price) and the offer stays open. The intent no longer decides.
inline bool AcceptsOffer(std::string const& /*intent*/, std::string const& normalized, std::string const& lowered,
                         uint32_t itemId)
{
    return AnswerToOffer(normalized, lowered, itemId) == OfferAnswer::Yes;
}

// A whisper about guilds ("looking for a guild?", "want to join?"): the answer says what the bot would really do.
// In a guild: "already in one". Free, and a guild invite from this player would be accepted (the player is in a
// guild, the bot's invite rules let it): "why not, send an invite". Free but it would decline: a neutral line.
inline std::string GuildAnswer(bool botInGuild, bool wouldAccept)
{
    if (botInGuild)
        return "wh_guild_has";
    return wouldAccept ? "wh_guild_free" : "wh_guild_neutral";
}

// "where is goldshire?": the words asked about after the "where" keyword that matched (padded " where "), longest
// first, at most four words, leading little words left out ("is the", "est le"...). Empty when nothing follows.
inline std::vector<std::string> WhereSubjects(std::string const& normalized, std::vector<std::string> const& keywords)
{
    static char const* const little[] = {"is", "s", "are", "the", "a", "an", "to", "get", "find", "i", "can", "u",
                                         "est", "se", "trouve", "le", "la", "les", "l", "un", "une", "du", "de", "des",
                                         "d", "on", "va", "aller", "trouver"};
    size_t best = std::string::npos, after = 0;
    for (std::string const& k : keywords)
    {
        size_t const at = normalized.find(k);
        if (at != std::string::npos && (best == std::string::npos || at < best))
        {
            best = at;
            after = at + k.size();
        }
    }
    std::vector<std::string> out;
    if (best == std::string::npos)
        return out;
    std::vector<std::string> words;
    size_t i = after;
    while (i < normalized.size())
    {
        size_t const j = normalized.find(' ', i);
        std::string const w = normalized.substr(i, (j == std::string::npos ? normalized.size() : j) - i);
        if (!w.empty())
            words.push_back(w);
        if (j == std::string::npos)
            break;
        i = j + 1;
    }
    size_t start = 0;
    while (start < words.size() &&
           std::find_if(std::begin(little), std::end(little), [&](char const* l) { return words[start] == l; }) !=
               std::end(little))
        ++start;
    size_t const n = std::min<size_t>(4, words.size() - start);
    for (size_t k = n; k > 0; --k)
    {
        std::string s;
        for (size_t w = start; w < start + k; ++w)
            s += (w > start ? " " : "") + words[w];
        out.push_back(s);
    }
    return out;
}

// ---------------------------------------------------------------- bank

// A conversation of the night bank: its steps in order, said by 2 or 3 different bots (speaker 1, 2, 3).
struct ThreadStep
{
    uint8_t speaker = 1;
    std::string text;
};

struct Thread
{
    uint8_t levelBand = 0;
    uint8_t race = 0;
    uint8_t cls = 0;
    uint32_t zone = 0;
    std::vector<ThreadStep> steps;

    uint8_t Speakers() const
    {
        uint8_t n = 0;
        for (ThreadStep const& s : steps)
            n = std::max(n, s.speaker);
        return n;
    }
};

// The speaker of a step as the bank gives it: 1, 2 or 3 (0 or more read as the nearest).
constexpr uint8_t THREAD_SPEAKERS_MAX = 3;
inline uint8_t ThreadSpeaker(uint32_t raw)
{
    return uint8_t(std::min<uint32_t>(std::max<uint32_t>(raw, 1), THREAD_SPEAKERS_MAX));
}

// The bot of the cast that says a step (an index of the cast, never out of it; the cast is never empty).
inline size_t CastIndex(uint8_t speaker, size_t cast)
{
    return std::min<size_t>(std::max<size_t>(speaker, 1), cast) - 1;
}

// The bot answered by the step's speaker (%player): the first bot, or the second when the first speaks; -1 when the
// cast has a single bot (a conversation of one speaker: no %player, a step that names it drops the conversation).
// 3.1.3 to 3.4: 11 one-speaker conversations of the night bank read the cast's second bot past its end, and the
// world crashed in Values on its name.
inline int AnsweredIndex(size_t speakerIndex, size_t cast)
{
    if (cast < 2)
        return -1;
    return speakerIndex == 0 ? 1 : 0;
}

struct Bank
{
    // channel -> locale -> conversations (night bank)
    std::map<uint8_t, std::map<uint8_t, std::vector<Thread>>> threads;
    std::map<std::string, Rule> rules;
    // situation -> locale -> lines
    std::map<std::string, std::map<uint8_t, std::vector<Line>>> lines;
    std::map<uint8_t, std::vector<Intent>> intents;  // sorted by priority
    std::map<uint8_t, std::vector<std::pair<std::string, std::string>>> slang;  // longest phrases first

    void Add(Line line)
    {
        line.dayPart = DayPartOf(line.text);
        lines[line.situation][line.locale].push_back(std::move(line));
    }

    void AddIntent(uint8_t locale, uint32_t priority, std::string const& intent, std::string const& keywords)
    {
        auto& v = intents[locale];
        v.push_back({priority, intent, SplitKeywords(keywords)});
        std::sort(v.begin(), v.end(), [](Intent const& a, Intent const& b) { return a.priority < b.priority; });
    }

    void AddSlang(uint8_t locale, std::string const& full, std::string const& shortForm)
    {
        auto& v = slang[locale];
        v.emplace_back(AsciiLower(full), shortForm);
        std::stable_sort(v.begin(), v.end(), [](auto const& a, auto const& b) { return a.first.size() > b.first.size(); });
    }

    Rule const* RuleOf(std::string const& situation) const
    {
        auto it = rules.find(situation);
        return it == rules.end() ? nullptr : &it->second;
    }

    // The lines of the situation in this locale, or in English when the locale has none (spec §6).
    std::vector<Line> const* LinesOf(std::string const& situation, uint8_t locale) const
    {
        auto s = lines.find(situation);
        if (s == lines.end())
            return nullptr;
        auto l = s->second.find(locale);
        if (l != s->second.end() && !l->second.empty())
            return &l->second;
        l = s->second.find(0);
        return l != s->second.end() && !l->second.empty() ? &l->second : nullptr;
    }

    std::vector<Intent> const& IntentsOf(uint8_t locale) const
    {
        static std::vector<Intent> const none;
        auto it = intents.find(locale);
        if (it != intents.end() && !it->second.empty())
            return it->second;
        it = intents.find(0);
        return it != intents.end() ? it->second : none;
    }

    std::vector<std::pair<std::string, std::string>> const& SlangOf(uint8_t locale) const
    {
        static std::vector<std::pair<std::string, std::string>> const none;
        auto it = slang.find(locale);
        return it != slang.end() ? it->second : none;
    }

    size_t LineCount() const
    {
        size_t n = 0;
        for (auto const& [s, byLocale] : lines)
            for (auto const& [l, v] : byLocale)
                n += v.size();
        return n;
    }
};

// A ring of the last line ids said (by a bot, or in a channel): a line in it is left out of the draw.
class Ring
{
public:
    explicit Ring(size_t size = 50) : size_(size) {}
    void SetSize(size_t size)
    {
        size_ = size;
        while (ids_.size() > size_)
            ids_.pop_front();
    }
    bool Has(uint32_t id) const { return std::find(ids_.begin(), ids_.end(), id) != ids_.end(); }
    void Push(uint32_t id)
    {
        if (size_ == 0)
            return;
        ids_.push_back(id);
        while (ids_.size() > size_)
            ids_.pop_front();
    }
    size_t Size() const { return ids_.size(); }
    // How many lines were said since this one: 0 the last said, SIZE_MAX not in the ring.
    size_t Age(uint32_t id) const
    {
        auto const it = std::find(ids_.rbegin(), ids_.rend(), id);
        return it == ids_.rend() ? SIZE_MAX : size_t(it - ids_.rbegin());
    }

private:
    size_t size_;
    std::deque<uint32_t> ids_;
};

struct Pick
{
    Line const* line = nullptr;
    std::string text;  // filled, before the human touch
};

// The draw: the lines of the situation (locale, then English), of the bot's level band or of any band, outside both
// rings, rare lines only when rareRoll; weighted by the bot's soul. A line whose placeholders do not all fill is
// skipped and the draw goes on with the others.
// Every line of the situation in a ring: the half said the longest ago is drawn from. The ring of a place (200 lines)
// is longer than most situations (20 lines), which went silent there for good, until the next start (3.7).
inline Pick Draw(Bank const& bank, std::string const& situation, uint8_t locale, uint8_t levelBand, Archetype soul,
                 bool rareRoll, Ring const* botRing, Ring const* channelRing,
                 std::map<std::string, std::string> const& values, Rng const& rng, Who const& who = Who{})
{
    Pick pick;
    std::vector<Line> const* all = bank.LinesOf(situation, locale);
    if (!all)
        return pick;

    std::vector<Line const*> pool;
    std::vector<std::pair<size_t, Line const*>> said;  // its age in the rings, the line
    for (Line const& line : *all)
    {
        if (line.levelBand && line.levelBand != levelBand)
            continue;
        if ((line.race && line.race != who.race) || (line.cls && line.cls != who.cls) ||
            (line.zone && line.zone != who.zone))
            continue;
        if (line.rare && !rareRoll)
            continue;
        if (!FitsHour(line.dayPart, who.hour))
            continue;
        size_t const age = std::min(botRing ? botRing->Age(line.id) : SIZE_MAX,
                                    channelRing ? channelRing->Age(line.id) : SIZE_MAX);
        if (age != SIZE_MAX)
            said.emplace_back(age, &line);
        else
            pool.push_back(&line);
    }

    auto drawFrom = [&](std::vector<Line const*> from) {
        while (!from.empty())
        {
            uint32_t total = 0;
            for (Line const* l : from)
                total += soul == ARCH_NONE ? 10u : l->weight[soul];
            if (total == 0)
                return;
            uint32_t roll = rng.between(0, total - 1);
            size_t chosen = 0;
            for (; chosen < from.size(); ++chosen)
            {
                uint32_t const w = soul == ARCH_NONE ? 10u : from[chosen]->weight[soul];
                if (roll < w)
                    break;
                roll -= w;
            }
            Line const* line = from[std::min(chosen, from.size() - 1)];
            std::string filled;
            if (Fill(line->text, values, filled))
            {
                pick.line = line;
                pick.text = filled;
                return;
            }
            from.erase(std::find(from.begin(), from.end(), line));
        }
    };
    drawFrom(std::move(pool));
    if (pick.line)
        return pick;

    // Nothing new to say: the lines whose placeholders fill, the oldest half.
    std::string filled;
    std::erase_if(said, [&](auto const& s) { return !Fill(s.second->text, values, filled); });
    std::stable_sort(said.begin(), said.end(), [](auto const& a, auto const& b) { return a.first > b.first; });
    said.resize((said.size() + 1) / 2);
    std::vector<Line const*> oldest;
    for (auto const& [age, line] : said)
        oldest.push_back(line);
    drawFrom(std::move(oldest));
    return pick;
}

// ---------------------------------------------------------------- Trade pace

// AiPlayerbot.CoaLive.TradeMessagesPerMinute: the gap before the next Trade line, 30 to 90 s for one a minute (the
// mean is 60 s / rate), never under 5 s.
inline uint32_t TradeGapMs(uint32_t perMinute, Rng const& rng)
{
    if (!perMinute)
        return 0;
    uint32_t const lo = std::max<uint32_t>(5000, 30000 / perMinute);
    uint32_t const hi = std::max<uint32_t>(lo, 90000 / perMinute);
    return rng.between(lo, hi);
}

// A speaker for the next Trade line: not one of the last ones heard (recent, newest last), else anyone.
inline size_t PickSpeaker(size_t candidates, std::vector<uint64_t> const& ids, std::vector<uint64_t> const& recent,
                          Rng const& rng)
{
    if (!candidates)
        return SIZE_MAX;
    std::vector<size_t> fresh;
    for (size_t i = 0; i < candidates && i < ids.size(); ++i)
        if (std::find(recent.begin(), recent.end(), ids[i]) == recent.end())
            fresh.push_back(i);
    if (fresh.empty())
        return rng.between(0, uint32_t(candidates - 1));
    return fresh[rng.between(0, uint32_t(fresh.size() - 1))];
}

// ---------------------------------------------------------------- night bank

// The night bank (playerbots_coa_night_lines, AiPlayerbot.CoaLive.NightBank.Enable) speaks on CoA Live's channels
// (1 zone, 3 world, 10 group). Its single lines go into the bank under a situation of their own; "": not used.
inline std::string NightSituation(uint8_t channel, std::string const& event)
{
    if (event == "thread")
        return "";
    if (channel == CH_GENERAL)
        return "night_zone";
    if (channel == CH_WORLD)
        return "night_world";
    if (channel == CH_PARTY && event.rfind("dgn_", 0) == 0)
        return "night_" + event;
    return "";
}

// A night-bank LFG line that names its speaker's level and class ("lfg razorfen kraul, 33 paladin, 2 heals") was said
// word for word by a level 34 Necromancer: the level and class become the speaker's own (%level %class). Only the
// "idle_lfg" lines: elsewhere a level and a class are as often someone else's ("lost a duel to a level 5 rogue").
inline std::string NightSelfLfg(std::string const& event, std::string const& text)
{
    if (event != "idle_lfg")
        return text;
    static std::regex const self(
        R"(\b(?:(?:(?:lvl|level|lv)\s*)?\d{1,2}\s+(?:warrior|warr|paladin|pala|pally|priest|rogue|hunter|mage|warlock|)"
        R"(lock|druid|shaman|death knight|dk)\b(?:\s+lvl\b)?|(?:warrior|warr|paladin|pala|pally|priest|rogue|hunter|)"
        R"(mage|warlock|lock|druid|shaman|death knight|dk)\s+(?:lvl|level|lv)\s*\d{1,2}\b))",  // or "druid lvl 50"
        std::regex::icase);
    return std::regex_replace(text, self, "%level %class");
}

// The pace of the night situations: the bank's rule when it has one, else the zone chatter's ("general_chat") for
// the channels and the boss pull's for the group.
inline void AddNightRules(Bank& bank)
{
    Rule chatter{100, 2000, 6000, 600, 120, 0, true};
    if (Rule const* r = bank.RuleOf("general_chat"))
        chatter = *r;
    Rule party{50, 1500, 4000, 300, 60, 0, true};
    if (Rule const* r = bank.RuleOf("boss_pull"))
        party = *r;
    for (char const* s : {"night_zone", "night_world", "night_thread"})
        bank.rules.emplace(s, chatter);
    for (auto const& [situation, byLocale] : bank.lines)
        if (situation.rfind("night_dgn_", 0) == 0)
            bank.rules.emplace(situation, party);
}

// A conversation for these bots: their locale (else English), their band, zone, race and class, no more speakers
// than bots at hand. Null: none.
inline Thread const* DrawThread(Bank const& bank, uint8_t channel, uint8_t locale, uint8_t levelBand, Who const& who,
                                size_t bots, Rng const& rng)
{
    auto c = bank.threads.find(channel);
    if (c == bank.threads.end())
        return nullptr;
    auto l = c->second.find(locale);
    if (l == c->second.end() || l->second.empty())
        l = c->second.find(0);
    if (l == c->second.end())
        return nullptr;
    std::vector<Thread const*> pool;
    for (Thread const& t : l->second)
    {
        if (t.steps.empty() || t.Speakers() < 1 || t.Speakers() > bots)
            continue;
        if ((t.levelBand && t.levelBand != levelBand) || (t.zone && t.zone != who.zone) ||
            (t.race && t.race != who.race) || (t.cls && t.cls != who.cls))
            continue;
        pool.push_back(&t);
    }
    return pool.empty() ? nullptr : pool[rng.between(0, uint32_t(pool.size() - 1))];
}

// The human touch on a line template: slang, then at most one typo, then the placeholders filled. False when a
// placeholder has no value.
inline bool Humanize(std::string const& text, std::map<std::string, std::string> const& values,
                     std::vector<std::pair<std::string, std::string>> const& slang, uint32_t abbrevPct, uint32_t typoPct,
                     bool french, Rng const& rng, std::string& out)
{
    std::vector<Token> tokens = Tokenize(text);
    Abbreviate(tokens, slang, abbrevPct, rng);
    Typo(tokens, typoPct, french, rng);
    return Fill(Join(tokens), values, out);
}

// ---------------------------------------------------------------- pace

// The cooldowns of the rules: a bot does not repeat a situation within botCdS; in one scope (a channel and a place),
// two lines of a situation are scopeCdS apart, and a channel says at most scopePer10Min lines in 10 minutes.
class Pacer
{
public:
    bool Allowed(Rule const& rule, uint64_t bot, std::string const& situation, std::string const& scope,
                 uint8_t channel, uint64_t nowS) const
    {
        if (rule.botCdS)
        {
            auto it = botLast_.find(Key(bot, situation));
            if (it != botLast_.end() && nowS < it->second + rule.botCdS)
                return false;
        }
        if (rule.scopeCdS)
        {
            auto it = scopeLast_.find(situation + "|" + scope);
            if (it != scopeLast_.end() && nowS < it->second + rule.scopeCdS)
                return false;
        }
        if (rule.scopePer10Min)
        {
            auto it = scopeCount_.find(std::to_string(channel) + "|" + scope);
            if (it != scopeCount_.end())
            {
                uint32_t recent = 0;
                for (uint64_t t : it->second)
                    if (t + 600 > nowS)
                        ++recent;
                if (recent >= rule.scopePer10Min)
                    return false;
            }
        }
        return true;
    }

    void Said(uint64_t bot, std::string const& situation, std::string const& scope, uint8_t channel, uint64_t nowS)
    {
        botLast_[Key(bot, situation)] = nowS;
        scopeLast_[situation + "|" + scope] = nowS;
        auto& q = scopeCount_[std::to_string(channel) + "|" + scope];
        q.push_back(nowS);
        while (!q.empty() && q.front() + 600 <= nowS)
            q.pop_front();
        if (++said_ % 4096 == 0)
            Prune(nowS);
    }

    size_t Size() const { return botLast_.size() + scopeLast_.size() + scopeCount_.size(); }

    // Drops what no rule can still use (a day old).
    void Prune(uint64_t nowS)
    {
        for (auto it = botLast_.begin(); it != botLast_.end();)
            it = it->second + 86400 <= nowS ? botLast_.erase(it) : std::next(it);
        for (auto it = scopeLast_.begin(); it != scopeLast_.end();)
            it = it->second + 86400 <= nowS ? scopeLast_.erase(it) : std::next(it);
        for (auto it = scopeCount_.begin(); it != scopeCount_.end();)
        {
            while (!it->second.empty() && it->second.front() + 600 <= nowS)
                it->second.pop_front();
            it = it->second.empty() ? scopeCount_.erase(it) : std::next(it);
        }
    }

private:
    static std::string Key(uint64_t bot, std::string const& situation) { return std::to_string(bot) + "|" + situation; }

    std::unordered_map<std::string, uint64_t> botLast_;
    std::unordered_map<std::string, uint64_t> scopeLast_;
    std::unordered_map<std::string, std::deque<uint64_t>> scopeCount_;
    uint64_t said_ = 0;
};

// The chance that a bot reacts: the rule's, times the soul's sociability (spec §3), times the population factor of
// the channel timers (1, 2, 4 and 5).
inline uint32_t ReactPct(Rule const& rule, int32_t sociability /* -1: no soul */, float populationFactor)
{
    float pct = static_cast<float>(rule.chancePct);
    if (sociability >= 0)
        pct *= 0.5f + static_cast<float>(sociability) / 100.0f;
    pct *= populationFactor;
    return pct <= 0.0f ? 0u : std::min<uint32_t>(100u, static_cast<uint32_t>(pct + 0.5f));
}

// "12g 50s", "75s", "8c": how players write a price (copper below a silver only).
inline std::string FormatMoney(uint64_t copper)
{
    uint64_t const g = copper / 10000, s = (copper / 100) % 100, c = copper % 100;
    if (g)
        return std::to_string(g) + "g" + (s ? " " + std::to_string(s) + "s" : "");
    if (s)
        return std::to_string(s) + "s";
    return std::to_string(c) + "c";
}

// min(1, real players / 3), floor 0.2 (spec §4).
inline float PopulationFactor(uint32_t realPlayers) { return std::max(0.2f, std::min(1.0f, realPlayers / 3.0f)); }
}  // namespace CoaLive

#endif
