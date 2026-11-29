/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COAMINDCHANNELRULES_H
#define _PLAYERBOT_COAMINDCHANNELRULES_H

// IA MIND+ in the public channels (3.4, AiPlayerbot.CoaMind.Channels): a real player's line in Zone, the realm's
// channel, Newcomers or LookingForGroup that names a bot of their faction, or a question, gets ONE bot's answer from
// the model. Trade and the group ads stay with the bank. Pure rules (no game types), tested in coa_mind_rules.cpp.
// The idea of a governor per bot, per channel and per minute comes from other playerbots LLM modules; no code of
// theirs is used.

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>

namespace CoaMindChannel
{
struct Limits
{
    uint32_t playerSeconds = 20;  // AiPlayerbot.CoaMind.ChannelPlayerSeconds: one model answer per player
    uint32_t channelSeconds = 10;  // one per channel and faction ("c<team>|<channel>")
    uint32_t botSeconds = 60;      // AiPlayerbot.CoaMind.ChannelBotSeconds: a bot answers once in this time
    uint32_t perMinute = 6;        // AiPlayerbot.CoaMind.ChannelPerMinute: every channel answer of the realm to Ollama
};

// Whispers and party lines first: a channel line is asked only while fewer than this many jobs wait.
constexpr size_t QUEUE_ROOM = 2;
// A model answer that comes this long after the line is not said (the bank answers instead): never a late answer.
constexpr uint64_t FRESH_MS = 8000;
// The bots drawn for an answer when no bot is named and none has the floor.
constexpr uint32_t BOTS_DRAWN = 5;
// Typing in a channel: slower than a whisper (3 to 8 s).
constexpr uint32_t TYPING_MIN_MS = 3000;
constexpr uint32_t TYPING_MAX_MS = 8000;

inline bool QueueHasRoom(size_t waiting) { return waiting < QUEUE_ROOM; }

inline bool Fresh(uint64_t askedMs, uint64_t nowMs) { return nowMs <= askedMs + FRESH_MS; }

// draw: 0 to 1000.
inline uint32_t TypingMs(uint32_t draw)
{
    return TYPING_MIN_MS + uint32_t(uint64_t(TYPING_MAX_MS - TYPING_MIN_MS) * (draw > 1000 ? 1000 : draw) / 1000);
}

// The bot that answers: the one the line names; else the one with the floor while out of its own pace; else 0 (one
// of BOTS_DRAWN is drawn). EXE final 8: the floor's bot, in its 60 s, took every question and lost them all.
inline uint64_t Speaker(uint64_t named, uint64_t holder, bool holderFree)
{
    return named ? named : (holder && holderFree) ? holder : 0;
}

// What became of a channel line on the model's side (ChannelMind).
enum class Outcome
{
    Answered,  // the model takes it
    Paced,     // the model is ready but a pace refuses (player, channel, bot, the realm's minute)
    NoModel    // no model now (off, cold, loading, busy queue) or the line is not for the bots
};

// The bank answers a channel question only when the model could not: a paced line stays unanswered (EXE final 8: the
// bank's English line, off topic, to a player writing French).
inline bool BankAfter(Outcome o) { return o == Outcome::NoModel; }

// The governor: Allow checks, Take counts an answer the model took. Under the caller's lock.
class Gate
{
public:
    bool BotFree(uint64_t bot, uint64_t nowMs, Limits const& l) const { return Free(bots_, bot, nowMs, l.botSeconds); }

    // named: the line names the bot, the player talks to it; only its own 60 s is skipped (EXE final 8: "Dunok tu
    // es ou ?" then "Dunok tu joues quoi ?" 30 s on got nothing), the player's, the channel's and the realm's stay.
    bool Allow(uint64_t player, std::string const& scope, uint64_t bot, uint64_t nowMs, Limits const& l,
               bool named = false)
    {
        Expire(nowMs);
        return Free(players_, player, nowMs, l.playerSeconds) && Free(channels_, scope, nowMs, l.channelSeconds) &&
               (named || BotFree(bot, nowMs, l)) && (l.perMinute == 0 || minute_.size() < l.perMinute);
    }

    void Take(uint64_t player, std::string const& scope, uint64_t bot, uint64_t nowMs)
    {
        if (players_.size() > TABLE_MAX)
            players_.clear();
        if (channels_.size() > TABLE_MAX)
            channels_.clear();
        if (bots_.size() > TABLE_MAX)
            bots_.clear();
        players_[player] = nowMs;
        channels_[scope] = nowMs;
        bots_[bot] = nowMs;
        minute_.push_back(nowMs);
    }

private:
    static constexpr size_t TABLE_MAX = 20000;

    template <typename Map, typename Key>
    static bool Free(Map const& map, Key const& key, uint64_t nowMs, uint32_t seconds)
    {
        auto it = map.find(key);
        return it == map.end() || nowMs >= it->second + uint64_t(seconds) * 1000;
    }

    void Expire(uint64_t nowMs)
    {
        while (!minute_.empty() && nowMs >= minute_.front() + 60000)
            minute_.pop_front();
    }

    std::unordered_map<uint64_t, uint64_t> players_;
    std::unordered_map<std::string, uint64_t> channels_;
    std::unordered_map<uint64_t, uint64_t> bots_;
    std::deque<uint64_t> minute_;
};
}  // namespace CoaMindChannel

#endif
