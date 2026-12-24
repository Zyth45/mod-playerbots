/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_FIGHT_CUES_RULE_H
#define PLAYERBOTS_COA_FIGHT_CUES_RULE_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

// Fight cues: what an aura tells the group to do, whatever the boss. The pure half, read by the standalone test.
// A new fight of one of these three shapes is one more row.
//
// Radii are those of the hit itself (Spell.dbc, or the boss script when it measures the distance), plus a margin.
namespace CoaFightCuesRule
{
    // The bearer hurts whoever stands near it: it walks off until nobody of its group is within `distance`. A `lasting`
    // mark (40 s and more) comes back before it ends: only a ranged bearer steps aside, and it goes on with its fight;
    // a melee one would never strike again. The short ones also send the group away from a bearer that stays (the tank,
    // a player).
    struct Spread
    {
        std::uint32_t aura;
        float distance;
        bool lasting;
        std::uint32_t belowMana = 0;  // 0: at once; else only once the bearer has less mana than this left
    };

    inline constexpr Spread SPREADS[] = {
        // Living Bomb, Emperor Thaurissan, left by his Dark Iron Hammer (92603): 5,000 fire within 10 yd, 4 s after it lands
        {92604, 12.0f, false},
        {2102217, 12.0f, true},   // Mother's Milk, Mother Smolderweb: a web around the bearer every 5 s, 10 yd
        {2119204, 17.0f, false},  // DOOM!, Lord Kazzak: explodes after 4 s, 15 yd
        // Mark of Kazzak: 250 mana a second for 60 s, and the same blast on the bearer who runs dry: 5 s ahead of it.
        // A bearer without mana explodes within the second: no time to walk off, and nothing is tried.
        {2119203, 17.0f, false, 1250},
        {2119722, 7.0f, true},    // Volatile Infection, Emeriss: a plague hit every 5 s, 5 yd. An infected
                                  // tank or melee stays, and nobody leaves it: the healers carry those hits
        {2119312, 7.0f, false},   // Visions of Ny'alotha, Will of Soggoth: the whole raid is marked, 5 yd each after 6 s
        {9985023, 10.0f, false},  // Stomp Target, Thermaplugg: he leaps on it after 5 s, 2,058 within 8 yd
        {26556, 7.0f, true},      // Plague, Anubisath Defender: a nature hit every 3 s, 5 yd
        {22997, 7.0f, true},      // Plague, Anubisath Guardian (Ruins of Ahn'Qiraj): the same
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

    // Whether the mark is a threat yet.
    inline bool Due(Spread const& row, bool usesMana, std::uint32_t mana)
    {
        return !row.belowMana || (usesMana && mana < row.belowMana);
    }

    // Whether a bearer walks off: a tank never does (it would drag its boss through the group), a melee one only for a
    // short mark.
    inline bool BearerLeaves(Spread const& row, bool tank, bool ranged) { return !tank && (ranged || !row.lasting); }

    // Whether the others leave a bearer that stays where it is.
    inline bool GroupLeaves(Spread const& row, bool bearerStays) { return bearerStays && !row.lasting; }

    // Where a bot at (x, y) may walk to be `distance` from all the others, in the order to try them: in each direction
    // the nearest spot that clears them, the shortest walk first; then, for a bot with its back to a wall, two spots
    // per direction that at least gain room (the clearest, and one halfway), the clearest first. One wall takes out
    // the directions behind it, never the whole list.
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
        for (int i = 0; i < DIRECTIONS; ++i)
        {
            float const angle = 6.2831853f * float(i) / float(DIRECTIONS);
            std::vector<Candidate> gains;
            for (float walk = STEP; walk <= distance + 2.0f * STEP; walk += STEP)
            {
                Spot const spot{x + std::cos(angle) * walk, y + std::sin(angle) * walk};
                float const clearance = Clearance(others, spot.x, spot.y);
                if (clearance >= distance)
                {
                    clear.push_back({spot, walk, clearance});
                    break;
                }
                if (clearance > now + 1.0f)
                    gains.push_back({spot, walk, clearance});
            }
            if (gains.empty())
                continue;
            auto const best = std::max_element(gains.begin(), gains.end(), [](Candidate const& a, Candidate const& b)
                { return a.clearance < b.clearance; });
            better.push_back(*best);
            if (gains.size() > 1)
                better.push_back(gains[std::size_t(best - gains.begin()) / 2]);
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

    // Where to stand within `distance` of (toX, toY): the near side first, then around it.
    inline std::vector<Spot> StackSpots(float toX, float toY, float x, float y, float distance)
    {
        constexpr int DIRECTIONS = 8;
        float const from = std::atan2(y - toY, x - toX);
        std::vector<Spot> spots;
        for (int i = 0; i < DIRECTIONS; ++i)
        {
            // 0, +1, -1, +2, -2...
            int const turn = (i + 1) / 2 * (i % 2 ? 1 : -1);
            float const angle = from + 6.2831853f * float(turn) / float(DIRECTIONS);
            spots.push_back({toX + std::cos(angle) * distance, toY + std::sin(angle) * distance});
        }
        return spots;
    }
}

#endif
