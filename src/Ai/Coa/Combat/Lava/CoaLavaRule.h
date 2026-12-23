/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_LAVA_RULE_H
#define PLAYERBOTS_COA_LAVA_RULE_H

#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

// A bot in lava (AiPlayerbot.CoaAvoidLava.Enable): the core takes 600 to 700 health every 2 seconds. Whether it lets
// its present move go on, and else which bank it goes to. Pure rule: tests/coa_lava_rule.cpp.
namespace CoaLavaRule
{
    struct Spot
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;
    };

    inline float Yards(Spot const& a, Spot const& b)
    {
        return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
    }

    // What the bot is doing when the lava is noticed.
    struct Now
    {
        bool moving = false;
        bool endsDry = false;      // its present move ends out of the lava
        float yardsLeft = 0.0f;    // to the end of that move
        bool inCombat = false;
        bool behindPlayer = false; // it follows a player
    };

    // Out of a fight a bot under way crosses: turned back to the near bank, it would step in again after its leader, or
    // on its route, for ever. In a fight only a few last yards.
    inline constexpr float CROSSING_YARDS = 80.0f;
    inline constexpr float CROSSING_IN_COMBAT_YARDS = 8.0f;

    inline bool GoesOn(Now const& now)
    {
        if (!now.moving)
            return false;
        if (now.behindPlayer && !now.inCombat)
            return true;
        return now.endsDry && now.yardsLeft <= (now.inCombat ? CROSSING_IN_COMBAT_YARDS : CROSSING_YARDS);
    }

    inline constexpr float STRIDE = 2.5f;
    inline constexpr float REACH = 50.0f;
    inline constexpr float CLIMB = 3.0f;  // the most a bank rises, or the ground falls, over one stride
    inline constexpr int HEADINGS = 12;

    // The ground at a place, looked for from a height: nothing walkable, burning (with the level of the lava), or dry.
    struct Ground
    {
        bool found = false;
        float floor = 0.0f;
        bool burns = false;
        float level = 0.0f;
    };

    // Straight on from `from` until the first dry ground. Over lava the bot is at its surface, whatever the depth.
    template <class Probe>
    std::optional<Spot> Bank(Spot const& from, float heading, Probe&& probe)
    {
        float height = from.z;
        for (float gone = STRIDE; gone <= REACH; gone += STRIDE)
        {
            float const x = from.x + std::cos(heading) * gone;
            float const y = from.y + std::sin(heading) * gone;
            Ground const ground = probe(x, y, height + CLIMB);
            if (!ground.found)
                return std::nullopt;
            if (!ground.burns)
            {
                if (std::fabs(ground.floor - height) > CLIMB)
                    return std::nullopt;  // a wall, or a ledge down to another floor
                return Spot{x, y, ground.floor};
            }
            height = ground.level > ground.floor ? ground.level : ground.floor;
        }
        return std::nullopt;
    }

    // The bank to leave by. In a fight the nearest. Out of it the one on the way to `goal` (its leader): the yards in
    // the lava and those left after it count alike, so a bot half way across does not come back.
    inline std::optional<Spot> Choose(Spot const& bot, std::vector<Spot> const& banks, bool inCombat,
                                      std::optional<Spot> const& goal)
    {
        std::optional<Spot> best;
        float least = 0.0f;
        for (Spot const& bank : banks)
        {
            float cost = Yards(bot, bank);
            if (goal && !inCombat)
                cost += Yards(bank, *goal);
            if (!best || cost < least)
            {
                best = bank;
                least = cost;
            }
        }
        return best;
    }
}

#endif
