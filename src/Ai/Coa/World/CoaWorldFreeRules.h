/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA World: what a bot must not be doing to be picked for an event or a simulated run, and again when it is teleported
// or logged out for it, minutes later. No game type; tested in tests/coa_world_free_rules.cpp.

#ifndef PLAYERBOTS_COAWORLDFREERULES_H
#define PLAYERBOTS_COAWORLDFREERULES_H

#include <cstddef>
#include <vector>

namespace CoaWorldFreeRules
{
// Every field starts at the value that leaves the bot alone.
struct Doing
{
    bool inWorld = false;
    bool alive = false;
    bool combat = true;
    bool moving = true;      // on a taxi or being teleported
    bool grouped = true;     // in a group, a player's or a bots' one, invited to one, or offered to a player by "lfg"
    bool trade = true;       // trading or in a duel, soon over
    bool pvp = true;         // in a battleground or an arena, or in the queue of one
    bool instance = true;    // in a dungeon or a raid, or no map
    bool lfg = true;         // waiting in the Dungeon Finder
    bool mastered = true;    // follows a real player
    bool lent = true;        // held by another module (a Dungeon Clear loan, a city duel)
};

inline bool Free(Doing const& d)
{
    return d.inWorld && d.alive && !d.combat && !d.moving && !d.grouped && !d.trade && !d.pvp && !d.instance &&
           !d.lfg && !d.mastered && !d.lent;
}

// Who asks for a bot: an event or a simulated run; a player who gathers the guild; the evening raid, told in the chat
// of the guild while a player of it is online.
enum class Purpose
{
    Event,
    PlayerGather,
    EveningRaid
};

// kept: a bot of a player's guild (PlayerbotFactory::IsGuildKeptBot). While a player of that guild is online it is
// there for the player; with all of them away it goes on with its runs, which equip it. Asked when it is picked, and
// again until a simulated dungeon or a ship leaves. One already gone, or at an event, finishes it; a stuck one is freed
// whatever this says.
inline bool LeftToItsPlayers(bool kept, bool playerOnline, Purpose purpose)
{
    return kept && playerOnline && purpose == Purpose::Event;
}

// Someone else has it now: a player or a group above all, who come before the simulation. It is given up for good,
// where a fight, a trade, a duel, a death or a flight on the way only waits.
inline bool Taken(Doing const& d)
{
    return d.inWorld && (d.grouped || d.pvp || d.instance || d.lfg || d.mastered || d.lent);
}

// A simulated run needs that many bots to go in.
constexpr std::size_t RUN_MIN = 3;

// A picked bot when its run goes in. seen: a real player near it; the portal hides those at the door.
struct Member
{
    Doing doing;
    bool atDoor = false;
    bool seen = true;
};

inline bool MayGoIn(Member const& m) { return Free(m.doing) && (m.atDoor || !m.seen); }

// Who goes in, by index: the others keep what they are doing. Fewer than RUN_MIN: nobody, the run is called off.
inline std::vector<std::size_t> GoIn(std::vector<Member> const& members)
{
    std::vector<std::size_t> in;
    for (std::size_t i = 0; i < members.size(); ++i)
        if (MayGoIn(members[i]))
            in.push_back(i);
    if (in.size() < RUN_MIN)
        in.clear();
    return in;
}
}  // namespace CoaWorldFreeRules

#endif
