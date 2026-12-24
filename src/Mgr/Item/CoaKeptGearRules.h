/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAKEPTGEARRULES_H
#define PLAYERBOTS_COAKEPTGEARRULES_H

#include <cstddef>
#include <cstdint>
#include <vector>

// The choices of CoaKeptGear, apart from the game objects, so that tests/coa_kept_gear_rules.cpp can check them.
namespace CoaKeptGearRules
{
// A bought piece, with its score under the PvP and the PvE weights.
struct Piece
{
    std::uint32_t group;  // the pieces of a group compete for the same slots
    float pvp;
    float pve;
};

// Whether each piece is still worth its place: among the best of its group, as many as it has slots (two for rings,
// trinkets and weapons), with the PvP or with the PvE weights. A tie goes to the piece bought first. The others are
// ordinary pieces again, sold like any other: a bot keeps at most two sets.
template <class SlotsOf>
std::vector<bool> Needed(std::vector<Piece> const& pieces, SlotsOf slotsOf)
{
    std::vector<bool> needed(pieces.size(), false);
    for (float Piece::* score : { &Piece::pvp, &Piece::pve })
        for (std::size_t i = 0; i < pieces.size(); ++i)
        {
            if (pieces[i].*score <= 0.0f)
                continue;
            std::uint32_t ahead = 0;
            for (std::size_t j = 0; j < pieces.size(); ++j)
                if (j != i && pieces[j].group == pieces[i].group &&
                    (pieces[j].*score > pieces[i].*score || (pieces[j].*score == pieces[i].*score && j < i)))
                    ++ahead;
            if (ahead < slotsOf(pieces[i].group))
                needed[i] = true;
        }
    return needed;
}

// Whether a piece bought now would be kept: one that would not is released at once, destroyed at the next change of gear
// and bought again. The slot the shop looks at may wear a weak piece (the first trinket, which the factory sets in PvP)
// while better ones wait in the bags.
template <class SlotsOf>
bool WouldKeep(std::vector<Piece> kept, Piece const& fresh, SlotsOf slotsOf)
{
    kept.push_back(fresh);
    return Needed(kept, slotsOf).back();
}

// Where a kept piece goes back: among the slots it fits, the one wearing the lowest score, if the piece beats it; -1
// for none. An empty slot scores 0.
inline int SlotToTake(float score, std::vector<float> const& worn)
{
    int lowest = -1;
    for (std::size_t i = 0; i < worn.size(); ++i)
        if (lowest < 0 || worn[i] < worn[lowest])
            lowest = int(i);
    return lowest >= 0 && score > worn[lowest] ? lowest : -1;
}

// A bot grouped with a player is geared at the item level of that player (0 = alone, no limit): a piece above it waits.
inline bool FitsGroup(std::uint32_t itemLevel, std::uint32_t groupLimit) { return !groupLimit || itemLevel <= groupLimit; }
}  // namespace CoaKeptGearRules

#endif
