/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// Atal'zul, the Soulreaver (CoA world boss, map 890): he and Zul'rogg wake only when four different players channel
// the four Altars of the Soul Vessel at once (GO 978093, spell 33827, boss_world_custom_coa.cpp). When a player
// channels one, the bots of the group take the free ones. Plain functions, unit tested
// (tests/coa_atalzul_altar_rules.cpp).

#ifndef PLAYERBOTS_COAATALZULALTARRULES_H
#define PLAYERBOTS_COAATALZULALTARRULES_H

#include <algorithm>
#include <cstdint>
#include <vector>

namespace CoaAtalzulAltarRules
{
enum Role : uint8_t
{
    ROLE_DAMAGE = 0,  // first: a damage dealer is missed least while it channels
    ROLE_HEALER = 1,
    ROLE_TANK = 2,
};

struct Candidate
{
    uint64_t guid;
    Role role;
    std::vector<float> distance;  // to each altar, in the order of the altars
};

// The altar each candidate takes (index into held), or -1: a free altar (not held) for each candidate in turn, damage
// dealers first, then healers, then tanks, ties by guid, each to the nearest altar still free. Every bot of the group
// reads the same group and finds the same answer, so two bots never go to the same altar.
inline std::vector<int> Assign(std::vector<bool> const& held, std::vector<Candidate> const& candidates)
{
    std::vector<size_t> order(candidates.size());
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b)
    {
        if (candidates[a].role != candidates[b].role)
            return candidates[a].role < candidates[b].role;
        return candidates[a].guid < candidates[b].guid;
    });

    std::vector<bool> taken = held;
    std::vector<int> result(candidates.size(), -1);
    for (size_t const index : order)
    {
        int best = -1;
        float bestDistance = 0.0f;
        for (size_t altar = 0; altar < taken.size(); ++altar)
        {
            if (taken[altar])
                continue;
            float const d = altar < candidates[index].distance.size() ? candidates[index].distance[altar] : 1e9f;
            if (best < 0 || d < bestDistance)
            {
                best = int(altar);
                bestDistance = d;
            }
        }
        if (best < 0)
            break;
        taken[best] = true;
        result[index] = best;
    }
    return result;
}

// The altar of one bot (by guid), or -1.
inline int AltarOf(uint64_t guid, std::vector<bool> const& held, std::vector<Candidate> const& candidates)
{
    std::vector<int> const assigned = Assign(held, candidates);
    for (size_t i = 0; i < candidates.size(); ++i)
        if (candidates[i].guid == guid)
            return assigned[i];
    return -1;
}

// The open vessel the damage dealers break during a Spectral Veil: all on the same one, the lowest guid.
inline int VesselToBreak(std::vector<uint64_t> const& openVessels)
{
    if (openVessels.empty())
        return -1;
    return int(std::min_element(openVessels.begin(), openVessels.end()) - openVessels.begin());
}
}  // namespace CoaAtalzulAltarRules

#endif
