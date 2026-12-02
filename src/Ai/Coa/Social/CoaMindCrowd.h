/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

// IA MIND+ in raid and battleground chat (3.4.1, AiPlayerbot.CoaMind.RaidRepliesMax): the answer goes back in the
// player's own chat (party, raid, battleground), to the whole raid or battleground group. A line to everyone in a
// crowd of 10 or more gets up to 3 bots: one sure, a second at 60 %, a third (20 or more, after a second) at 35 %;
// the next ones know the player's line and the answers already said. A line that names a bot or asks a role: that
// bot alone. After a burst, the player's open lines for CALM_MS get one bot (the floor's). Never a bot to a bot.
// Pure: no game types.

#ifndef _PLAYERBOT_COAMINDCROWD_H
#define _PLAYERBOT_COAMINDCROWD_H

#include <algorithm>
#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

namespace CoaMindCrowd
{
enum class Chat : uint8_t
{
    Party,         // party chat: the bot's own subgroup, as before
    Raid,          // /raid, /rl, /rw: CHAT_MSG_RAID to the whole raid
    Battleground,  // /bg: CHAT_MSG_BATTLEGROUND to the whole battleground group
    Guild,         // /g: the guild chat (3.5, AiPlayerbot.CoaMind.Guild)
};

constexpr uint32_t CROWD_MIN = 10;     // members from which a line to everyone may get more than one bot
constexpr uint32_t CROWD_BIG = 20;     // members from which a third bot may join
constexpr uint32_t REPLIES_HARD_MAX = 3;
constexpr uint32_t SECOND_PCT = 60;
constexpr uint32_t THIRD_PCT = 35;
constexpr uint64_t CALM_MS = 15000;     // after a burst: one bot per open line of the player (25 s before 3.4.2)
constexpr uint64_t WAIT_FIRST_MS = 20000;  // the first answer never came (the model failed): no follower
constexpr uint32_t FOLLOW_MIN_MS = 3000;
constexpr uint32_t FOLLOW_MAX_MS = 8000;
constexpr uint32_t FOLLOW_LATER_MAX_MS = 4000;  // after the second answer: 3 to 4 s (3.4.2)
constexpr uint64_t LAST_ASK_MS = 12000;  // no follower asked later than this after the player's line (3.4.2: a third
                                         // answer came 18 to 22 s after it, the talk had moved on)
constexpr uint64_t SAY_LAST_MS = 17000;  // a follower's answer said later than this after the player's line: dropped
                                         // (3.4.2, the probe of 02/12: one came 19.6 s after, behind the queue)
constexpr size_t ECHO_MAX = 400;       // the answers said, as the followers' context
constexpr size_t HEARD_MAX = 10;       // the bots' last answers to a player, to refuse a copy (3.4.2; 10: 3.4.2-b)
constexpr uint64_t HEARD_MS = 120000;

// The chat a player's group line was said in, from its message type (the core's ChatMsg values: RAID 3,
// RAID_LEADER 39, RAID_WARNING 40, BATTLEGROUND 44, BATTLEGROUND_LEADER 45; anything else is party chat).
inline Chat ChatOf(uint32_t type)
{
    switch (type)
    {
        case 3:
        case 39:
        case 40:
            return Chat::Raid;
        case 44:
        case 45:
            return Chat::Battleground;
        default:
            return Chat::Party;
    }
}

// A bot that hears the player's line: in a raid, a party line (/p) reaches the player's own subgroup only, so only
// its bots answer it (their answer goes to their subgroup). Raid and battleground lines: everyone.
inline bool HearsLine(Chat chat, bool raidGroup, uint8_t playerSub, uint8_t memberSub)
{
    return chat != Chat::Party || !raidGroup || playerSub == memberSub;
}

// The number of bots that answer one line of the player. `realPlayer`: the line is a real player's (0 for a bot's:
// a bot never answers a bot). `directed`: the line names a bot or asks a role. `calm`: a burst of this player within
// CALM_MS. `max`: AiPlayerbot.CoaMind.RaidRepliesMax (1: one bot, as before); `min`: .RaidRepliesMin. Rolls in 0..99.
inline uint32_t Replies(bool realPlayer, Chat chat, uint32_t members, bool directed, bool calm, uint32_t max,
                        uint32_t roll2, uint32_t roll3, uint32_t min = 1)
{
    if (!realPlayer)
        return 0;
    max = std::min(max, REPLIES_HARD_MAX);
    if (chat == Chat::Party || directed || calm || max <= 1 || members < CROWD_MIN)
        return 1;
    // AiPlayerbot.CoaMind.RaidRepliesMin (3.4.2, 2 by default): this many bots surely, within max.
    uint32_t const sure = std::clamp<uint32_t>(min, 1, max);
    bool const second = sure >= 2 || roll2 % 100 < SECOND_PCT;
    uint32_t n = second ? 2 : 1;
    if (second && max >= 3 && members >= CROWD_BIG && roll3 % 100 < THIRD_PCT)
        n = 3;
    return std::max(n, sure);
}

// The number of bots that answer a guild line (3.5): one; for a line to everyone with 2 free bots of the guild or
// more, a second at GUILD_SECOND_PCT. A line that names its bot: that bot alone. `roll2` in 0..99.
constexpr uint32_t GUILD_SECOND_PCT = 50;
inline uint32_t GuildReplies(bool directed, uint32_t freeBots, uint32_t roll2)
{
    return !directed && freeBots >= 2 && roll2 % 100 < GUILD_SECOND_PCT ? 2 : 1;
}

// The followers: `count` bots of `free` other than `first`, all different, drawn from `draw` (one value per pick).
inline std::vector<uint64_t> Followers(std::vector<uint64_t> freeBots, uint64_t first, uint32_t count,
                                       std::vector<uint32_t> const& draw)
{
    freeBots.erase(std::remove(freeBots.begin(), freeBots.end(), first), freeBots.end());
    std::sort(freeBots.begin(), freeBots.end());
    freeBots.erase(std::unique(freeBots.begin(), freeBots.end()), freeBots.end());
    std::vector<uint64_t> out;
    for (uint32_t i = 0; i < count && !freeBots.empty(); ++i)
    {
        size_t const at = (i < draw.size() ? draw[i] : 0) % freeBots.size();
        out.push_back(freeBots[at]);
        freeBots.erase(freeBots.begin() + at);
    }
    return out;
}

// The pause before the next follower, after the answer before it is said: 3 to 8 s; after the second answer (`said`
// 2 or more), 3 to 4 s. `roll` in 0..999.
inline uint32_t FollowDelayMs(uint32_t roll, uint32_t said = 1)
{
    uint32_t const top = said >= 2 ? FOLLOW_LATER_MAX_MS : FOLLOW_MAX_MS;
    return FOLLOW_MIN_MS + (roll % 1000) * (top - FOLLOW_MIN_MS) / 999;
}

// A follower without the model (off, cold or busy): the bank's short line only for a line everyone can echo, a hello,
// a how are you, a thanks, a bye, a laugh, a compliment. Else it says nothing and the burst ends with the first bot
// (3.4.1: a question got "nice", then "same here", "glad to hear" from the next bots).
inline bool BankFollows(std::string const& intent)
{
    return intent == "hello" || intent == "howru" || intent == "thanks" || intent == "bye" || intent == "laugh" ||
           intent == "compliment";
}

// A text's words, folded: ASCII lower case, letters and digits (any byte from 0x80 kept), one space between.
inline std::string Words(std::string const& text)
{
    std::string out;
    for (char ch : text)
    {
        unsigned char const u = (unsigned char)ch;
        char const c = (u >= 'A' && u <= 'Z') ? char(u - 'A' + 'a') : ch;
        bool const letter = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || u >= 0x80;
        if (letter)
            out += c;
        else if (!out.empty() && out.back() != ' ')
            out += ' ';
    }
    if (!out.empty() && out.back() == ' ')
        out.pop_back();
    return out;
}

// One bot's answer copies another's word for word (3.4.2, the user's raid of 01/12: two bots said the same line):
// the same words in the same order, case and punctuation aside; or, for 4 words or more, one held whole in the other.
inline bool Copy(std::string const& say, std::string const& before)
{
    std::string const a = Words(say);
    std::string const b = Words(before);
    if (a.empty() || b.empty())
        return false;
    if (a == b)
        return true;
    std::string const& shorter = a.size() < b.size() ? a : b;
    std::string const& longer = a.size() < b.size() ? b : a;
    if (std::count(shorter.begin(), shorter.end(), ' ') >= 3 &&
        (" " + longer + " ").find(" " + shorter + " ") != std::string::npos)
        return true;
    // The same end (3.4.2, the raid of 01/12: "... explorons un peu la vallée, ça te dit ?" from two bots with their
    // own start): 5 last words in common, or 4 that are half the shorter line. "ça te dit ?" alone is no copy.
    size_t tail = 0, ia = a.size(), ib = b.size();
    while (ia && ib)
    {
        size_t const sa = a.rfind(' ', ia - 1), sb = b.rfind(' ', ib - 1);
        size_t const fa = sa == std::string::npos ? 0 : sa + 1, fb = sb == std::string::npos ? 0 : sb + 1;
        if (a.compare(fa, ia - fa, b, fb, ib - fb) != 0)
            break;
        ++tail;
        ia = sa == std::string::npos ? 0 : sa;
        ib = sb == std::string::npos ? 0 : sb;
    }
    size_t const words = size_t(std::count(shorter.begin(), shorter.end(), ' ')) + 1;
    return tail >= 5 || (tail >= 4 && tail * 2 >= words);
}

// Near the same in a burst (3.5, the probe of 01/12: "le paysage est beau aujourd'hui" then "le paysage est sympa
// aujourd'hui"): 3 words or more each, and 60 % of their words in common (as CoaMind::Repeats for one bot's answers).
// The first words that began 2 of `texts` or more ("yeah" 4 times in 6, the English probe of 02/12; "tout" for "tout
// va bien"): the next line starts another way, in any language. A one-word line counts too.
inline std::vector<std::string> RepeatedFirstWords(std::vector<std::string> const& texts)
{
    std::vector<std::string> seen, out;
    for (std::string const& t : texts)
    {
        std::string const w = Words(t);
        std::string const first = w.substr(0, w.find(' '));
        if (first.empty())
            continue;
        if (std::find(seen.begin(), seen.end(), first) != seen.end())
        {
            if (std::find(out.begin(), out.end(), first) == out.end())
                out.push_back(first);
        }
        else
            seen.push_back(first);
    }
    return out;
}

// A line's first two words (Words), the start the next lines should not reuse; empty: a line of one word.
inline std::string StartOf(std::string const& text)
{
    std::string const w = Words(text);
    size_t const one = w.find(' ');
    if (one == std::string::npos)
        return "";
    return w.substr(0, w.find(' ', one + 1));
}

inline bool Near(std::string const& say, std::string const& before)
{
    auto set = [](std::string const& text) {
        std::vector<std::string> out;
        std::string const w = Words(text);
        size_t at = 0;
        while (at < w.size())
        {
            size_t const end = w.find(' ', at);
            std::string const one = w.substr(at, end == std::string::npos ? std::string::npos : end - at);
            if (std::find(out.begin(), out.end(), one) == out.end())
                out.push_back(one);
            at = end == std::string::npos ? w.size() : end + 1;
        }
        return out;
    };
    std::vector<std::string> const a = set(say);
    std::vector<std::string> const b = set(before);
    if (a.size() < 3 || b.size() < 3)
        return false;
    size_t common = 0;
    for (std::string const& w : a)
        common += std::count(b.begin(), b.end(), w);
    size_t const all = a.size() + b.size() - common;
    // Or 70 % of the shorter one's words, 5 words or more (3.4.2, the probe of 02/12: "ouais ça roule, et toi ?
    // toujours à vouloir tout faire, toi ?" then "tout va bien, et toi ? toujours à vouloir tout faire, hein ?").
    size_t const fewer = std::min(a.size(), b.size());
    return common * 10 >= all * 6 || (fewer >= 5 && common * 10 >= fewer * 7);
}

// A start that is only a greeting ("hey there", "hi all", "salut tout"): shared by many lines that say different
// things after it (3.4.2-g, a test of 02/12: "hey there, heading somewhere?" refused after "hey there, what's up?").
inline bool GreetingStart(std::string const& start)
{
    static char const* const greets[] = {"hi",    "hey",  "hello",   "heya",    "hiya",  "yo",    "howdy",
                                         "sup",   "salut", "coucou", "bonjour", "bonsoir", "hola", "buenas"};
    std::string const first = start.substr(0, start.find(' '));
    for (char const* g : greets)
        if (first == g)
            return true;
    return false;
}

// An answer that repeats one of the bots' recent answers to the player (3.4.2-b, a test of 02/12): a copy,
// near the same, or the same first two words ("doing alright, just ..."), unless they are only a greeting
// (GreetingStart, 3.4.2-g).
inline bool RepeatsHeard(std::string const& say, std::vector<std::string> const& heard)
{
    std::string start = StartOf(say);
    if (GreetingStart(start))
        start.clear();
    for (std::string const& h : heard)
        if (Copy(say, h) || Near(say, h) || (!start.empty() && StartOf(h) == start))
            return true;
    return false;
}

// A follower's answer that talks to a bot of the burst ("salut Feri", 3.5, the probe of 01/12) instead of the
// player: a name that spoke before it (its first word, 3 letters or more) as a word of the answer.
inline bool TalksToBot(std::string const& say, std::vector<std::string> const& names)
{
    std::string const words = " " + Words(say) + " ";
    for (std::string const& n : names)
    {
        std::string first = Words(n);
        first = first.substr(0, first.find(' '));
        if (first.size() >= 3 && words.find(" " + first + " ") != std::string::npos)
            return true;
    }
    return false;
}

// One burst per player: its line, the bots still to answer, the answers said. The first bot's answer opens the way
// (Said); each follower then speaks FollowDelayMs after the one before, none asked LAST_ASK_MS after the line. CALM_MS
// after the burst began: calm.
struct Burst
{
    uint64_t firstBot = 0;
    std::vector<uint64_t> followers;  // in their order, the ones still to speak
    std::string line;                 // the player's line
    std::string intent;
    uint8_t chat = 0;                 // Chat
    std::string echo;                 // the answers said so far ("Name: text | Name: text")
    std::vector<std::string> texts;   // the same, the texts alone (Near)
    std::vector<std::string> names;   // the bots that spoke (TalksToBot)
    uint64_t startMs = 0;
    uint64_t nextMs = 0;              // 0: the first bot has not spoken yet
    uint32_t said = 0;                // answers said (the first one included)
    bool bankOnly = false;            // this follower answers with the bank's short line (asked too late for the model)
};

class Crowd
{
public:
    // Calm: a burst of this player began within CALM_MS.
    bool Calm(uint64_t player, uint64_t nowMs) const
    {
        auto it = calm_.find(player);
        return it != calm_.end() && nowMs < it->second + CALM_MS;
    }

    void Start(uint64_t player, Burst burst, uint64_t nowMs)
    {
        if (bursts_.size() > 5000)
            bursts_.clear();
        if (calm_.size() > 5000)
            calm_.clear();
        if (lastAsked_.size() > 5000)
            lastAsked_.clear();
        burst.startMs = nowMs;
        burst.nextMs = 0;
        burst.said = 0;
        bursts_[player] = std::move(burst);
        calm_[player] = nowMs;
        lastAsked_.erase(player);  // a bot asked in an older burst is not this one's
    }

    // A new line of the player: the burst of an older line stops (its followers would answer a line gone by).
    void Stop(uint64_t player)
    {
        bursts_.erase(player);
        lastAsked_.erase(player);
    }

    // A bot of the burst said its answer at `saidAtMs`: the next follower speaks FollowDelayMs after it. False: the bot
    // is not in a burst for this player.
    bool Said(uint64_t player, uint64_t bot, std::string const& name, std::string const& text, uint64_t saidAtMs,
              uint32_t roll)
    {
        auto it = bursts_.find(player);
        if (it == bursts_.end())
            return false;
        Burst& b = it->second;
        bool const first = bot == b.firstBot && b.said == 0;
        bool const follower = !first && bot == lastAsked_[player];
        if (!first && !follower)
            return false;
        ++b.said;
        if (!text.empty())
        {
            std::string const one = name + ": " + text;
            b.echo = b.echo.empty() ? one : b.echo + " | " + one;
            b.texts.push_back(text);
            b.names.push_back(name);
            if (b.echo.size() > ECHO_MAX)
                b.echo = b.echo.substr(b.echo.size() - ECHO_MAX);
        }
        b.nextMs = saidAtMs + FollowDelayMs(roll, b.said);
        if (b.followers.empty() || b.said >= REPLIES_HARD_MAX)
            bursts_.erase(it);
        return true;
    }

    // The follower due now, taken from the burst (0: none). The burst ends with its last follower, its hard cap, or
    // WAIT_FIRST_MS with no first answer.
    uint64_t Due(uint64_t player, uint64_t nowMs, Burst* out)
    {
        auto it = bursts_.find(player);
        if (it == bursts_.end())
            return 0;
        Burst& b = it->second;
        if (!b.nextMs)
        {
            if (nowMs >= b.startMs + WAIT_FIRST_MS)
                bursts_.erase(it);
            return 0;
        }
        if (nowMs < b.nextMs)
            return 0;
        // Too late for the model (one worker: a third answer would come 18 s or more after the line): a line everyone
        // can echo still gets its third answer, the bank's short line, until SAY_LAST_MS (3.4.2, the probe of 02/12:
        // RaidRepliesMax 3 and never a third answer).
        bool const late = nowMs >= b.startMs + LAST_ASK_MS;
        bool const bankThird = late && b.said >= 2 && BankFollows(b.intent) && nowMs < b.startMs + SAY_LAST_MS;
        if (b.followers.empty() || b.said >= REPLIES_HARD_MAX || (late && !bankThird))
        {
            bursts_.erase(it);
            return 0;
        }
        uint64_t const bot = b.followers.front();
        b.followers.erase(b.followers.begin());
        b.nextMs = nowMs + WAIT_FIRST_MS;  // until it speaks (Said); never: the burst ends
        b.bankOnly = bankThird;
        lastAsked_[player] = bot;
        if (out)
            *out = b;
        return bot;
    }

    // A follower that could not speak (gone, in combat, nothing to say): the next one in FollowDelayMs.
    void Skip(uint64_t player, uint64_t nowMs, uint32_t roll)
    {
        auto it = bursts_.find(player);
        if (it == bursts_.end())
            return;
        if (it->second.followers.empty())
            bursts_.erase(it);
        else
            it->second.nextMs = nowMs + FollowDelayMs(roll, it->second.said);
    }

    // The answers said before this follower's turn (its context), empty when `bot` is not the follower asked now.
    std::string EchoFor(uint64_t player, uint64_t bot) const
    {
        auto last = lastAsked_.find(player);
        if (last == lastAsked_.end() || last->second != bot)
            return "";
        auto it = bursts_.find(player);
        return it == bursts_.end() ? "" : it->second.echo;
    }

    bool IsFollower(uint64_t player, uint64_t bot) const
    {
        auto last = lastAsked_.find(player);
        return last != lastAsked_.end() && last->second == bot && bursts_.count(player);
    }

    // The follower may still say its answer: asked, and the player's line less than SAY_LAST_MS old.
    bool FollowerInTime(uint64_t player, uint64_t bot, uint64_t nowMs) const
    {
        auto it = bursts_.find(player);
        return IsFollower(player, bot) && it != bursts_.end() && nowMs <= it->second.startMs + SAY_LAST_MS;
    }

    // A bot's answer to the player, said: kept HEARD_MS, the last HEARD_MAX, to refuse another bot's copy of it.
    void Heard(uint64_t player, uint64_t bot, std::string const& text, uint64_t nowMs)
    {
        if (heard_.size() > 5000)
            heard_.clear();
        auto& ring = heard_[player];
        ring.push_back({bot, nowMs, text});
        while (ring.size() > HEARD_MAX)
            ring.pop_front();
    }

    // `say` of a burst's follower copies an answer another bot gave the player within HEARD_MS (Copy). The first bot
    // is never refused for a copy (3.5: its refusal left a burst with no answer at all).
    bool Copies(uint64_t player, uint64_t bot, std::string const& say, uint64_t nowMs) const
    {
        if (!IsFollower(player, bot))
        {
            // The first bot: never word for word, or near, another bot's recent answer (3.4.2-e, a test
            // of 02/12: "ça roule, et toi ?" by two bots of a raid); the same start alone stays a follower's rule.
            auto it = heard_.find(player);
            if (it != heard_.end())
                for (Heard_ const& h : it->second)
                    if (h.bot != bot && nowMs < h.atMs + HEARD_MS && (Copy(say, h.text) || Near(say, h.text)))
                        return true;
            return false;
        }
        // Near the same as an answer of this burst, or to a bot of it rather than the player (3.5).
        if (auto b = bursts_.find(player); b != bursts_.end())
        {
            for (std::string const& t : b->second.texts)
                if (Near(say, t))
                    return true;
            if (TalksToBot(say, b->second.names))
                return true;
        }
        auto it = heard_.find(player);
        if (it == heard_.end())
            return false;
        // Another bot's recent answer, the bank's too (3.4.2-b, the probe of 02/12: "doing alright, just ..." twice in
        // a burst, "salut, quoi de neuf ?" twice a minute apart): the same words, near the same, or the same start.
        std::vector<std::string> others;
        for (Heard_ const& h : it->second)
            if (h.bot != bot && nowMs < h.atMs + HEARD_MS)
                others.push_back(h.text);
        return RepeatsHeard(say, others);
    }

    // The bots' last answers to the player within HEARD_MS, the model's and the bank's (3.4.2-b: a bank line drawn
    // again when it repeats one of them, RepeatsHeard).
    std::vector<std::string> HeardTexts(uint64_t player, uint64_t nowMs) const
    {
        std::vector<std::string> out;
        if (auto it = heard_.find(player); it != heard_.end())
            for (Heard_ const& h : it->second)
                if (nowMs < h.atMs + HEARD_MS)
                    out.push_back(h.text);
        return out;
    }

    // The latest time a follower of the player's burst may still be heard (its line + SAY_LAST_MS), 0 without one
    // (3.4.2-b, the probe of 02/12: a third answer typed on until 20 s after the line).
    uint64_t SayBy(uint64_t player, uint64_t bot) const
    {
        auto it = bursts_.find(player);
        return it != bursts_.end() && IsFollower(player, bot) ? it->second.startMs + SAY_LAST_MS : 0;
    }

    // The first two words of the bots' last answers to the player (HEARD_MS), other bots than `bot`, each once: the
    // starts the next answer avoids (3.4.2, the probe of 02/12: "tout va bien" 5 times, "salut tester" 4 times).
    std::vector<std::string> Starts(uint64_t player, uint64_t bot, uint64_t nowMs) const
    {
        std::vector<std::string> out;
        auto it = heard_.find(player);
        if (it == heard_.end())
            return out;
        std::vector<std::string> recent;
        for (Heard_ const& h : it->second)
        {
            if (nowMs >= h.atMs + HEARD_MS)
                continue;
            recent.push_back(h.text);  // the bot's own lines too, for the repeated first words
            if (h.bot == bot)
                continue;
            std::string const start = StartOf(h.text);
            if (!start.empty() && std::find(out.begin(), out.end(), start) == out.end())
                out.push_back(start);
        }
        for (std::string const& w : RepeatedFirstWords(recent))
            if (std::find(out.begin(), out.end(), w) == out.end())
                out.push_back(w);
        return out;
    }

    // A follower whose answer was refused (a copy, a filter, the model failed) says nothing, unless the line is one
    // everyone can echo (BankFollows: the bank's short line). Only a follower: another bot of the burst has already
    // answered, so the player is never left without an answer (the first bot falls back on the bank, as before).
    bool Quiet(uint64_t player, uint64_t bot) const
    {
        auto it = bursts_.find(player);
        if (it == bursts_.end() || it->second.said == 0 || !IsFollower(player, bot))
            return false;
        return !BankFollows(it->second.intent);
    }

    std::vector<uint64_t> Players() const
    {
        std::vector<uint64_t> out;
        for (auto const& [player, b] : bursts_)
            out.push_back(player);
        return out;
    }

private:
    std::unordered_map<uint64_t, Burst> bursts_;
    std::unordered_map<uint64_t, uint64_t> calm_;       // the start of the player's last burst
    std::unordered_map<uint64_t, uint64_t> lastAsked_;  // the follower asked last, by player
    struct Heard_
    {
        uint64_t bot = 0;
        uint64_t atMs = 0;
        std::string text;
    };
    std::unordered_map<uint64_t, std::deque<Heard_>> heard_;  // the bots' last answers, by player
};
}  // namespace CoaMindCrowd

#endif
