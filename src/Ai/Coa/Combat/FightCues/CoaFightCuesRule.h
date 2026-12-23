/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_FIGHT_CUES_RULE_H
#define PLAYERBOTS_COA_FIGHT_CUES_RULE_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// Fight cues: what an aura tells the group to do, whatever the boss. The pure half, read by the standalone test.
// A new fight of one of these three shapes is one more row.
//
// Radii are those of the hit itself (Spell.dbc, or the boss script when it measures the distance), plus a margin.
namespace CoaFightCuesRule
{
    // The bearer hurts whoever stands near it: it walks off until nobody of its group is within `distance`.
    struct Spread
    {
        std::uint32_t aura;
        float distance;
    };

    inline constexpr Spread SPREADS[] = {
        {92604, 12.0f},    // Living Bomb, Emperor Thaurissan: 5,000 fire within 10 yd, 4 s after it lands
        {2102217, 12.0f},  // Mother's Milk, Mother Smolderweb: a web around the bearer every 5 s, 10 yd
        {2119204, 17.0f},  // DOOM!, Lord Kazzak: explodes after 4 s, 15 yd
        {2119312, 7.0f},   // Visions of Ny'alotha, Will of Soggoth: the whole raid is marked, 5 yd each after 6 s
        {26556, 7.0f},     // Plague, Anubisath Defender: a nature hit every 3 s, 5 yd
    };

    // The hit is shared or spares those who stand together: the others join the bearer.
    struct Stack
    {
        std::uint32_t aura;
        float distance;     // close enough
        bool onSelf;        // every player bears it: join the nearest ally instead of the bearer
    };

    inline constexpr Stack STACKS[] = {
        {2119015, 7.0f, false},  // Meteor, Setis: 18,000 alone, shared within 10 yd
        {2119777, 3.5f, true},   // Steal Warmth, Korrim Snowgrave: no ally within 5 yd for 10 s is a freeze
    };

    // An enemy that hits all around it for as long as it carries an aura: everyone stays out, its tank included.
    struct KeepAway
    {
        std::uint32_t aura;
        std::uint32_t entry;  // the creature, 0 for any
        float distance;
    };

    inline constexpr KeepAway KEEP_AWAYS[] = {
        {40417, 11622, 11.0f},  // Rattlegore's bone fury: 2,000 a second within 8 yd for 10 s, slowed by half
        {25698, 0, 22.0f},      // Explode, Anubisath: 20 yd, 6 s after it starts
    };

    inline KeepAway const* FindKeepAway(std::uint32_t aura, std::uint32_t entry)
    {
        for (KeepAway const& k : KEEP_AWAYS)
            if (k.aura == aura && (!k.entry || k.entry == entry))
                return &k;
        return nullptr;
    }

    struct Spot
    {
        float x;
        float y;
    };

    // How far the nearest of `others` is from (x, y).
    inline float Clearance(std::vector<Spot> const& others, float x, float y)
    {
        float nearest = 1000.0f;
        for (Spot const& o : others)
            nearest = std::min(nearest, std::hypot(o.x - x, o.y - y));
        return nearest;
    }

    // Where a bearer at (x, y) may walk to be `distance` from all the others: the spots around it that clear them, the
    // nearest first; then, when none does, those that at least gain room, the clearest first. The caller takes the
    // first one it can reach.
    inline std::vector<Spot> SpreadSpots(std::vector<Spot> const& others, float x, float y, float distance)
    {
        constexpr int DIRECTIONS = 16;
        constexpr float STEP = 3.0f;
        struct Candidate
        {
            Spot spot;
            float walk;
            float clearance;
        };
        std::vector<Candidate> clear;
        std::vector<Candidate> better;
        float const now = Clearance(others, x, y);
        for (float walk = STEP; walk <= distance + 2.0f * STEP; walk += STEP)
            for (int i = 0; i < DIRECTIONS; ++i)
            {
                float const angle = 6.2831853f * float(i) / float(DIRECTIONS);
                Spot const spot{x + std::cos(angle) * walk, y + std::sin(angle) * walk};
                float const clearance = Clearance(others, spot.x, spot.y);
                if (clearance >= distance)
                    clear.push_back({spot, walk, clearance});
                else if (clearance > now + 1.0f)
                    better.push_back({spot, walk, clearance});
            }
        std::stable_sort(clear.begin(), clear.end(), [](Candidate const& a, Candidate const& b)
            { return a.walk != b.walk ? a.walk < b.walk : a.clearance > b.clearance; });
        std::stable_sort(better.begin(), better.end(),
                         [](Candidate const& a, Candidate const& b) { return a.clearance > b.clearance; });
        std::vector<Spot> spots;
        spots.reserve(clear.size() + better.size());
        for (Candidate const& c : clear)
            spots.push_back(c.spot);
        for (Candidate const& c : better)
            spots.push_back(c.spot);
        return spots;
    }
}

#endif
