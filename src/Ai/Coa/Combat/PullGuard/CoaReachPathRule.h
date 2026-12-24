/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAREACHPATHRULE_H
#define PLAYERBOTS_COAREACHPATHRULE_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

// The way to an engaged enemy in a five-man dungeon (MovementAction::ReachCombatTo), with
// AiPlayerbot.CoaReachPathGuard.Enable. The body pull guard looks at where a move ends; a melee chasing its target ran
// past a second pack on the way there. Here the stretch it is about to walk is looked at, again at each step (half of
// the way while the target is far), and the bot waits, for a bounded time, while it
// comes within an idle pack's aggro. Idea: mod-playerbots #3161 (Prowlin). Pure rule: tests/coa_reach_path.cpp.
namespace CoaReachPathRule
{
    struct Point
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;
    };

    struct Pack
    {
        Point at;
        float reach = 0.0f;   // its aggro distance against the bot
        float height = 0.0f;  // it does not start a fight with who stands higher or lower than this; 0: it flies
    };

    inline constexpr float STEP = 1.5f;
    inline constexpr std::size_t MAX_SAMPLES = 40;  // 60 yd: farther is judged again on the next step
    // A target that stays behind the pack is not left alone for ever: past this wait the bot goes.
    inline constexpr uint32_t MAX_WAIT_MS = 5000;
    // No way refused for this long: the next refusal starts a new wait.
    inline constexpr uint32_t FORGET_MS = 10000;

    inline float Distance(Point const& a, Point const& b)
    {
        return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
    }

    // The way cut every STEP yards, its corners and its end included, the start left out.
    inline std::vector<Point> Samples(std::vector<Point> const& way)
    {
        std::vector<Point> samples;
        for (std::size_t i = 1; i < way.size(); ++i)
        {
            Point const& a = way[i - 1];
            Point const& b = way[i];
            int const parts = std::max(1, int(std::ceil(Distance(a, b) / STEP)));
            for (int k = 1; k <= parts; ++k)
            {
                if (samples.size() >= MAX_SAMPLES)
                    return samples;
                float const t = float(k) / float(parts);
                samples.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t});
            }
        }
        return samples;
    }

    // Whether this pack would start a fight with a bot at `p`, its sight aside; only a point closer to it than the bot
    // already stands counts (the way out of its reach is free).
    inline bool Reaches(Pack const& pack, Point const& bot, Point const& p)
    {
        if (pack.height > 0.0f && std::fabs(p.z - pack.at.z) > pack.height)
            return false;
        float const distance = Distance(pack.at, p);
        return distance < pack.reach && distance < Distance(pack.at, bot);
    }

    // A mob near the way, as Creature::CanStartAttack sees it.
    struct Mob
    {
        bool target = false;      // the enemy the bot goes to
        bool alive = true;
        bool inCombat = false;
        bool aggressive = true;   // REACT_AGGRESSIVE
        bool peaceful = false;    // neutral to all, or a civilian
        bool hostile = true;      // to the bot
    };

    // Whether it is part of an idle pack the way must keep clear of.
    inline bool Watched(Mob const& mob)
    {
        return !mob.target && mob.alive && !mob.inCombat && mob.aggressive && !mob.peaceful && mob.hostile;
    }

    // One per bot, whatever its target and the action that moves it: a bot that changed target every few seconds
    // would start its wait again each time and never fight.
    struct Wait
    {
        bool started = false;
        uint32_t since = 0;
        uint32_t last = 0;
    };

    // A way refused now: whether the bot waits (true) or has waited long enough (false).
    inline bool KeepsWaiting(Wait& wait, uint32_t now)
    {
        if (!wait.started || now - wait.last > FORGET_MS)
            wait = {true, now, now};
        wait.last = now;
        return now - wait.since < MAX_WAIT_MS;
    }
}

#endif
