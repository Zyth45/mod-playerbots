/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA World: who the PvP regulars are (CoaWorldPvpRegulars.cpp). No core type here: tests/coa_world_pvp_regulars_rules.cpp.

#ifndef PLAYERBOTS_COAWORLDPVPREGULARSRULES_H
#define PLAYERBOTS_COAWORLDPVPREGULARSRULES_H

#include <algorithm>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace CoaWorldPvpRegularsRules
{
constexpr std::uint32_t DefaultPct = 5;
constexpr std::uint32_t OthersPassPct = 20;  // of the other level 60 bots, each minute, for a battleground of bots
constexpr std::uint32_t MinItemLevel = 65;   // the pieces under it are not worth a regular's honor

struct Candidate
{
    std::uint32_t guid;
    std::uint8_t team;   // 0 Alliance, 1 Horde
    std::uint8_t clazz;
};

// The same order for a bot whatever the others and the day: nothing to store, the same regulars after a restart.
inline std::uint32_t Rank(std::uint32_t guid)
{
    std::uint32_t h = guid * 2654435761u;
    h ^= h >> 16;
    h *= 2246822519u;
    return h ^ (h >> 13);
}

// pct of all, rounded, shared between the sides and the classes by their numbers (largest remainders); in each, the
// first ones by Rank.
inline std::vector<std::uint32_t> Pick(std::vector<Candidate> const& all, std::uint32_t pct)
{
    std::map<std::pair<std::uint8_t, std::uint8_t>, std::vector<std::uint32_t>> groups;
    for (Candidate const& c : all)
        groups[{ c.team, c.clazz }].push_back(c.guid);
    pct = std::min<std::uint32_t>(pct, 100);
    std::uint64_t left = (std::uint64_t(all.size()) * pct + 50) / 100;
    struct Share
    {
        std::vector<std::uint32_t>* guids;
        std::uint64_t whole, rest;
    };
    std::vector<Share> shares;
    for (auto& [key, guids] : groups)
    {
        std::sort(guids.begin(), guids.end(),
                  [](std::uint32_t a, std::uint32_t b) { return std::pair(Rank(a), a) < std::pair(Rank(b), b); });
        std::uint64_t const part = std::uint64_t(guids.size()) * pct;
        shares.push_back({ &guids, part / 100, part % 100 });
        left -= std::min(left, part / 100);
    }
    std::stable_sort(shares.begin(), shares.end(), [](Share const& a, Share const& b) { return a.rest > b.rest; });
    std::vector<std::uint32_t> picked;
    for (Share const& share : shares)
    {
        std::uint64_t count = share.whole;
        if (left && share.rest)
        {
            ++count;
            --left;
        }
        picked.insert(picked.end(), share.guids->begin(), share.guids->begin() + std::min<std::uint64_t>(count, share.guids->size()));
    }
    return picked;
}

// The others' turn, 0 to 99: the same for a whole minute and for every queue. The bots ask every few seconds and for each
// battleground: drawn at each ask, nearly all of them passed at once.
inline std::uint32_t Turn(std::uint32_t guid, std::uint32_t minute) { return Rank(Rank(guid) + minute) % 100; }

// Does the bot take a place in a battleground of bots only? turn: Turn().
inline bool TakesPlace(bool anyRegular, bool regular, std::uint32_t level, std::uint32_t turn)
{
    return !anyRegular || regular || level < 60 || turn < OthersPassPct;
}

// A regular keeps its honor for the better pieces (neck, back, rings, shoulders, legs, wrists, weapons); an empty slot
// takes anything, and near the most honor the core keeps (9/10 of it) every gain is good: more would be lost.
inline bool WorthHonor(bool regular, std::uint32_t itemLevel, bool slotEmpty, std::uint32_t honor, std::uint32_t maxHonor)
{
    return !regular || slotEmpty || itemLevel >= MinItemLevel || std::uint64_t(honor) * 10 >= std::uint64_t(maxHonor) * 9;
}
}  // namespace CoaWorldPvpRegularsRules

#endif
