/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COADUNGEONLIMITRULES_H
#define _PLAYERBOT_COADUNGEONLIMITRULES_H

#include <cstdint>
#include <iterator>
#include <map>
#include <mutex>
#include <utility>

// CoA 3.7: the core turns a character away from a new dungeon copy once it has entered AccountInstancesPerHour of them
// in the hour. A player reads it on the screen; a bot stayed at the door, or did not answer the summons, without a word.
namespace CoaDungeonLimitRules
{
// SMSG_TRANSFER_ABORTED: the map (4 bytes) and the reason (1 byte), TRANSFER_ABORT_TOO_MANY_INSTANCES.
constexpr std::uint8_t TOO_MANY_INSTANCES = 0x04;

// Which refusals were told: one per bot, dungeon and copy. The copy is the one the player is in, 0 while no player of
// the group has entered: the bot turned away at the door is turned away again once the player is in, the same refusal.
class Told
{
public:
    static constexpr std::int64_t SAME_DOOR_SECONDS = 10 * 60;
    static constexpr std::int64_t KEPT_SECONDS = 3 * 3600;  // a refusal lasts an hour at most

    // Whether the bot says it now; noted as told.
    bool Say(std::uint64_t bot, std::uint32_t map, std::uint32_t copy, std::int64_t now)
    {
        std::lock_guard<std::mutex> guard(lock);  // the bots are teleported from the map threads
        for (auto itr = told.begin(); itr != told.end();)
            itr = now - itr->second.at >= KEPT_SECONDS ? told.erase(itr) : std::next(itr);
        auto [itr, added] = told.try_emplace({bot, map}, Last{copy, now});
        if (added)
            return true;
        Last& last = itr->second;
        bool const same = last.copy == copy ? copy != 0 || now - last.at < SAME_DOOR_SECONDS
                                            : last.copy == 0 && now - last.at < SAME_DOOR_SECONDS;
        // A try that says nothing keeps the time of what was said; only the copy becomes known.
        if (same)
            last.copy = copy;
        else
            last = {copy, now};
        return !same;
    }

private:
    struct Last
    {
        std::uint32_t copy;
        std::int64_t at;
    };
    std::mutex lock;
    std::map<std::pair<std::uint64_t, std::uint32_t>, Last> told;
};
}  // namespace CoaDungeonLimitRules

#endif
