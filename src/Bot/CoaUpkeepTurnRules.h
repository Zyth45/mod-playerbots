/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_UPKEEP_TURN_RULES_H
#define COA_UPKEEP_TURN_RULES_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

// The upkeep of the online random bots (RandomPlayerbotMgr::ProcessBot) handles a set number of them a pass
// (AiPlayerbot.RandomBotsPerInterval). Every pass began at the head of the list: past some 400 bots, those at its end
// were never reached. With AiPlayerbot.CoaUpkeepInTurn.Enable a pass goes on where the last one stopped.
// Pure rules: tests/coa_upkeep_turn_rules.cpp.
namespace CoaUpkeepTurnRules
{
// The bots in the order of this pass: by id, those after the last one looked at first, then round to it. An id and not
// a place in the list: bots come and go between two passes.
inline std::vector<std::uint32_t> InTurn(std::vector<std::uint32_t> bots, std::uint32_t last)
{
    std::sort(bots.begin(), bots.end());
    std::rotate(bots.begin(), std::upper_bound(bots.begin(), bots.end(), last), bots.end());
    return bots;
}

// How many bots a pass looks after. A share under one bot (a small RandomBotsPerInterval) is one: at none, no bot
// would ever be revived or moved, and counting down from none had no end, so the pass took them all.
inline std::uint32_t Share(std::uint32_t asked) { return std::max<std::uint32_t>(asked, 1); }

// Since when each online bot has waited for its upkeep. One the upkeep leaves alone (in a group, in flight, lent...)
// does not wait: Seen with free false forgets it.
class Waits
{
public:
    // For each bot online, at each count, then EndPass: those not seen in it are dropped.
    void Seen(std::uint32_t bot, bool free, std::int64_t now)
    {
        if (!free)
            return;
        auto const known = _since.find(bot);
        _next.emplace(bot, known != _since.end() ? known->second : now);
    }

    void EndPass() { _since.swap(_next); _next.clear(); }

    void Done(std::uint32_t bot, std::int64_t now)
    {
        if (auto itr = _since.find(bot); itr != _since.end())
            itr->second = now;
    }

    // The longest wait, in seconds.
    std::int64_t Longest(std::int64_t now) const
    {
        std::int64_t longest = 0;
        for (auto const& [bot, since] : _since)
            longest = std::max(longest, now - since);
        return longest;
    }

    std::size_t Over(std::int64_t now, std::int64_t seconds) const
    {
        return std::count_if(_since.begin(), _since.end(), [&](auto const& wait) { return now - wait.second > seconds; });
    }

    std::size_t Size() const { return _since.size(); }

private:
    std::unordered_map<std::uint32_t, std::int64_t> _since;
    std::unordered_map<std::uint32_t, std::int64_t> _next;
};
}  // namespace CoaUpkeepTurnRules

#endif
