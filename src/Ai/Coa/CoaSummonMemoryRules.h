/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COASUMMONMEMORYRULES_H
#define _PLAYERBOT_COASUMMONMEMORYRULES_H

#include <cstdint>

// A "can cast" line for a summon looks for the bot's own creature around it and keeps the answer 3 seconds. Kept while
// the summon was on its way, "nothing stands" sent the bot to cast again: a second Build: Sentry Turret takes the
// first one down. Pure, for the tests.
namespace CoaSummonMemory
{
constexpr uint32_t KEPT_MS = 3000;
constexpr uint32_t ARRIVAL_MS = 5000;  // after a try: the cast, the flight of the spell and the creature

struct Answer
{
    bool known = false;       // the bot looked at least once
    uint32_t ageMs = 0;
    bool standing = false;
    bool tried = false;       // the line's summon was cast since the bot entered the world
    uint32_t sinceTryMs = 0;
    bool undoes = false;      // the next cast would take the standing one down
};

// False: look again.
inline bool Usable(Answer const& a)
{
    if (!a.known || a.ageMs >= KEPT_MS)
        return false;
    return a.standing || (!a.undoes && (!a.tried || a.sinceTryMs >= ARRIVAL_MS));
}
}  // namespace CoaSummonMemory

#endif
