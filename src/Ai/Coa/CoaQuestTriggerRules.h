/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COAQUESTTRIGGERRULES_H
#define _PLAYERBOT_COAQUESTTRIGGERRULES_H

#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

// The quest objectives an area trigger gives (AiPlayerbot.CoaLive.QuestAreaTriggers): a player's client fires the
// trigger when it walks into it, a random bot has no client, and its quest never moved ("The Carrion Road": 532 bots
// of a 1 500-bot realm stuck on it, 05/12). The bot that walks into the trigger of a quest it has fires it, once, as a
// client would; the core checks the distance again. Pure rules, tested alone.
namespace CoaQuestTriggers
{
constexpr uint32_t PERIOD_MS = 2000;     // a bot is checked about every 2 s, spread over the bots
constexpr size_t FIRED_MAX = 20000;      // bots kept with their fired triggers before the table starts again

// The triggers of each quest: areatrigger_involvedrelation (an exploration), and the SmartAI of an area trigger
// that credits the quest (action 15, the quest itself; action 33, a creature the quest asks).
class Table
{
public:
    void Add(uint32_t quest, uint32_t trigger)
    {
        if (!quest || !trigger)
            return;
        std::vector<uint32_t>& triggers = byQuest_[quest];
        if (std::find(triggers.begin(), triggers.end(), trigger) == triggers.end())
            triggers.push_back(trigger);
    }

    std::vector<uint32_t> const& Of(uint32_t quest) const
    {
        static std::vector<uint32_t> const none;
        auto it = byQuest_.find(quest);
        return it == byQuest_.end() ? none : it->second;
    }

    size_t Quests() const { return byQuest_.size(); }
    bool Empty() const { return byQuest_.empty(); }

private:
    std::unordered_map<uint32_t, std::vector<uint32_t>> byQuest_;
};

// The triggers one bot fired, each for a quest still in its log: never again while that quest is open, so a
// trigger's script (a line, a summon) plays once and not at every check while the bot stands in it.
class Fired
{
public:
    bool Has(uint32_t trigger, uint32_t quest) const
    {
        return std::find(pairs_.begin(), pairs_.end(), std::make_pair(trigger, quest)) != pairs_.end();
    }

    void Mark(uint32_t trigger, uint32_t quest)
    {
        if (!Has(trigger, quest))
            pairs_.emplace_back(trigger, quest);
    }

    // The quests no longer open (done, handed in, dropped): their triggers may fire again if taken again.
    template <class Open>
    void Forget(Open const& open)
    {
        pairs_.erase(std::remove_if(pairs_.begin(), pairs_.end(),
                                    [&](std::pair<uint32_t, uint32_t> const& p) { return !open(p.second); }),
                     pairs_.end());
    }

    bool Empty() const { return pairs_.empty(); }
    size_t Size() const { return pairs_.size(); }

private:
    std::vector<std::pair<uint32_t, uint32_t>> pairs_;
};

// A condition on a trigger's SmartAI that a bot walking the open world may never meet: an instance's data (13), a
// map (22), a phase (26). Such a trigger is no travel goal (TriggerPoint).
inline bool OpenWorldCondition(uint32_t conditionType)
{
    return conditionType != 13 && conditionType != 22 && conditionType != 26;
}

// How far from a trigger's center a bot is surely inside it: its radius, else half the smallest side of its box.
inline float SafeRadius(float radius, float length, float width, float height)
{
    if (radius > 0.0f)
        return radius;
    float side = length < width ? length : width;
    side = height > 0.0f && height < side ? height : side;
    return side > 0.0f ? side / 2.0f : 0.0f;
}

// The bot's turn: when the clock, shifted by its guid, crosses a multiple of the period during this update.
inline bool Due(uint64_t nowMs, uint32_t guidLow, uint32_t diff, uint32_t period = PERIOD_MS)
{
    if (!period || !diff)
        return false;
    uint64_t const shifted = nowMs + uint64_t(guidLow) * 977u;
    return shifted % period < std::min<uint64_t>(diff, period);
}

// Whose triggers the code fires: a random bot with no real player as master. A bot with a real master gets its
// master's own triggers already (the playerbots relay), as before; a player's own bots are not random bots.
inline bool Fires(bool randomBot, bool hasRealMaster, bool alive, bool inFlight)
{
    return randomBot && !hasRealMaster && alive && !inFlight;
}
}  // namespace CoaQuestTriggers

#endif
