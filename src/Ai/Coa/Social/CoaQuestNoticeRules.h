/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COAQUESTNOTICERULES_H
#define _PLAYERBOT_COAQUESTNOTICERULES_H

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

// CoA 3.3.2 (AiPlayerbot.CoaLive.QuestFollowNotice): a bot of the player's group that cannot take the quest the player
// takes or shares, or cannot hand in the one the player hands in because it never had it, says why, once per quest:
// one line in the middle of the screen and in the chat for all the group's bots (player report, 28/11: one or two alts
// stuck at level 1-2 while the group levels, with nothing said). The causes are those CoaAltAddon::StateOf
// sends the addon.
namespace CoaQuestNoticeRules
{
constexpr uint64_t WAIT_MS = 1000;        // the group's answers to one quest come together
constexpr size_t NOTICE_MAX_CHARS = 120;  // longer: a short line in the middle, the whole one in the chat
constexpr size_t TOLD_MAX = 20000;

// name: what the cause is about, resolved by the caller (a quest's title, "Herbalism 50", a faction's name).
inline std::string Cause(std::string const& state, std::string const& detail, std::string const& name, uint32_t botLevel)
{
    if (state == "level")
    {
        size_t const dash = detail.find('-');
        std::string const minLevel = detail.substr(0, dash);
        std::string const maxLevel = dash == std::string::npos ? "" : detail.substr(dash + 1);
        uint32_t const min = minLevel.empty() ? 0 : uint32_t(std::stoul(minLevel));
        if (botLevel < min || maxLevel.empty() || maxLevel == "0")
            return "needs level " + minLevel;
        return "too high level (max " + maxLevel + ")";
    }
    if (state == "missing_prev")
        return name.empty() ? "needs an earlier quest first" : "needs [" + name + "] first";
    if (state == "done")
        return "already done";
    if (state == "class_race")
        return "wrong class or race";
    if (state == "skill")
        return name.empty() ? "needs a profession" : "needs " + name;
    if (state == "reputation")
        return name.empty() ? "needs more reputation" : "needs reputation with " + name;
    if (state == "exclusive")
        return name.empty() ? "took another quest instead" : "took [" + name + "] instead";
    if (state == "log_full")
        return "quest log full";
    if (state == "bags_full")
        return "bags full";
    if (state == "can_take")
        return "did not take it";
    return "can't take it";
}

// The first quest id of a missing_prev or exclusive detail ("792,794": the one to do first).
inline uint32_t FirstId(std::string const& detail)
{
    std::string const first = detail.substr(0, detail.find(','));
    return first.empty() || first.find_first_not_of("0123456789") != std::string::npos ? 0 : uint32_t(std::stoul(first));
}

using Bots = std::vector<std::pair<std::string, std::string>>;  // name, cause

inline std::string Line(std::string const& title, bool turnIn, Bots const& bots)
{
    std::string line = std::string(turnIn ? "Not handing in [" : "Not taking [") + title + "]: ";
    for (size_t i = 0; i < bots.size(); ++i)
        line += (i ? ", " : "") + bots[i].first + " (" + (turnIn ? "never had it: " : "") + bots[i].second + ")";
    return line;
}

inline std::string Notice(std::string const& title, bool turnIn, Bots const& bots)
{
    std::string const line = Line(title, turnIn, bots);
    if (line.size() <= NOTICE_MAX_CHARS)
        return line;
    return std::string(turnIn ? "Not handing in [" : "Not taking [") + title + "]: " + std::to_string(bots.size()) +
           (bots.size() == 1 ? " bot" : " bots") + ", see the chat";
}

struct Batch
{
    uint64_t player = 0;
    uint32_t quest = 0;
    bool turnIn = false;
    std::string title;
    Bots bots;
    uint64_t sinceMs = 0;
};

// The answers of the bots of a group, one batch per player, quest and kind, sent WAIT_MS after the first.
class Batcher
{
public:
    // False when this bot already said it for this quest (and kind): nothing is added.
    bool Add(uint64_t player, uint32_t quest, bool turnIn, std::string const& title, uint64_t bot, std::string const& botName,
             std::string const& cause, uint64_t nowMs)
    {
        if (told_.size() > TOLD_MAX)
            told_.clear();
        if (!told_.emplace(bot, quest, turnIn).second)
            return false;
        Batch& batch = pending_[std::make_tuple(player, quest, turnIn)];
        if (batch.bots.empty())
        {
            batch.player = player;
            batch.quest = quest;
            batch.turnIn = turnIn;
            batch.title = title;
            batch.sinceMs = nowMs;
        }
        batch.bots.emplace_back(botName, cause);
        return true;
    }

    std::vector<Batch> Due(uint64_t nowMs)
    {
        std::vector<Batch> due;
        for (auto it = pending_.begin(); it != pending_.end();)
            if (nowMs >= it->second.sinceMs + WAIT_MS)
            {
                due.push_back(std::move(it->second));
                it = pending_.erase(it);
            }
            else
                ++it;
        return due;
    }

    bool Empty() const { return pending_.empty(); }

private:
    std::set<std::tuple<uint64_t, uint32_t, bool>> told_;
    std::map<std::tuple<uint64_t, uint32_t, bool>, Batch> pending_;
};
}  // namespace CoaQuestNoticeRules

#endif
