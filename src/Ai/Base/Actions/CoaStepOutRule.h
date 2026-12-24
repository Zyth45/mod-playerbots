/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_STEP_OUT_RULE_H
#define PLAYERBOTS_COA_STEP_OUT_RULE_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// Where "avoid aoe" steps to when the bot stands in a ground cloud (a DynamicObject area aura). The stock flee walked a
// fixed step from the bot left or right of its target and never checked the spot against the cloud: from near the
// centre it ended inside it, or inside the next cloud, and the bot fled again every second. Here the spots lie on rings
// around the cloud's centre, past its reach, and a spot counts only if it is outside every known circle (the other
// clouds, the telegraph markers) and reached without walking through a circle the bot is not already in.
// Adapted from mod-playerbots #3090 (StepOutOfArea). Pure geometry, no game state: tests/coa_step_out_of_cloud.cpp.
// Walls, slopes, the body pull guard and the ground hazards registry are the caller's (MovementAction::StepOutOfCloud).
namespace CoaStepOutRule
{
    // Whether "avoid aoe" stops the bot's channel: only once it has a move that ends out of the effect (`leaves`; a bot
    // out of danger makes none, and the old flee may stop short, still inside), only if the channel is what holds that move (`held`; some channels allow moving), and only a
    // spell of its own (`ownSpell`): a channel started by clicking an object (Atal'zul's altars, a Magtheridon cube, a
    // battleground flag) is the encounter's, and the group needs it kept.
    inline bool StopsChannel(bool leaves, bool held, bool ownSpell) { return leaves && held && ownSpell; }

    // A keep-out circle: `r` is measured from the centre and already holds the aura's reach and any margin.
    struct Circle
    {
        float x, y, r;
    };

    // Whether a move that ends at (x, y) leaves the circle.
    inline bool EndsOutside(Circle const& c, float x, float y) { return std::hypot(x - c.x, y - c.y) > c.r; }

    struct Spot
    {
        float x, y;
        int tier;    // -1: takes the boss out too (bossRoom), 0: fits the bot's role toward its target, 1: out only
        float walk;  // straight distance from the bot
    };

    enum class Role
    {
        None,    // no target: any spot out of the clouds
        Tank,    // stays on its side of the target and steps no closer to it (the target follows; never through it)
        Melee,   // stays on its side of the target and within melee reach
        Ranged,  // stays between minRange and maxRange of the target
    };

    struct Target
    {
        bool present = false;
        float x = 0.0f, y = 0.0f;
        float meleeReach = 0.0f;
        float minRange = 0.0f, maxRange = 0.0f;
        // For the tank who holds the boss: how far behind the tank the boss may stop (its melee reach), to take it out
        // of the cloud as well. 0: only the tank's own way out counts.
        float bossRoom = 0.0f;
    };

    // Gehennas' Rain of Fire (10 yd): the tank stepped just out of it, the boss stopped inside, and the melee had
    // nowhere to stand but in front of him. CoA casts 2105407 to 2105410, by difficulty, at the tank for 20 s
    // (coa_boss_schedule); 19717 is the stock script's. Only this rain and this boss: dragging a boss
    // further is not safe everywhere (idle packs, a boss that must stay put).
    constexpr bool TakesBossOut(std::uint32_t spell, std::uint32_t bossEntry, bool holdsBoss)
    {
        return holdsBoss && bossEntry == 12259 && (spell == 19717 || (spell >= 2105407 && spell <= 2105410));
    }

    // Past the cloud's reach by this much, so a wall that cuts the step a little short still leaves the bot out.
    inline constexpr float EXIT_MARGIN = 1.5f;
    // A second ring this much farther out, for clouds that overlap the first ring.
    inline constexpr float SECOND_RING = 5.0f;
    // The ring from which the boss, `bossRoom` or less behind the tank, is out of the cloud too.
    constexpr float BossOutRing(float cloudReach, float bossRoom) { return cloudReach + bossRoom; }
    // A bot this close to the centre has no direction of its own: the caller's fallback angle is used.
    inline constexpr float ON_CENTRE = 0.5f;
    // Turned from the way straight out of the centre through the bot.
    inline constexpr float ANGLES[] = {0.0f,         0.78539816f,  -0.78539816f, 1.57079633f,
                                       -1.57079633f, 2.35619449f, -2.35619449f, 3.14159265f};

    inline bool Inside(Circle const& c, float x, float y) { return std::hypot(x - c.x, y - c.y) < c.r; }

    inline bool InsideAny(std::vector<Circle> const& circles, float x, float y)
    {
        for (Circle const& c : circles)
            if (Inside(c, x, y))
                return true;
        return false;
    }

    // Whether the straight walk from (x0, y0) to (x1, y1) passes within the circle.
    inline bool SegmentCrosses(Circle const& c, float x0, float y0, float x1, float y1)
    {
        float const dx = x1 - x0, dy = y1 - y0;
        float const len2 = dx * dx + dy * dy;
        float t = len2 > 0.0f ? ((c.x - x0) * dx + (c.y - y0) * dy) / len2 : 0.0f;
        t = std::clamp(t, 0.0f, 1.0f);
        return std::hypot(x0 + t * dx - c.x, y0 + t * dy - c.y) < c.r;
    }

    // A spot out of the cloud and of every other circle (checked again by the caller once a wall moved it).
    inline bool Clear(Circle const& cloud, std::vector<Circle> const& others, float x, float y)
    {
        return !Inside(cloud, x, y) && !InsideAny(others, x, y);
    }

    inline bool FitsRole(Role role, Target const& target, float botX, float botY, float x, float y)
    {
        if (role == Role::None || !target.present)
            return true;
        float const spotDist = std::hypot(x - target.x, y - target.y);
        if (role == Role::Ranged)
            return spotDist >= target.minRange && spotDist <= target.maxRange;
        // Melee and tank keep to their side of the target: within 90 degrees of the bot, seen from the target.
        float const dot = (x - target.x) * (botX - target.x) + (y - target.y) * (botY - target.y);
        float const botDist = std::hypot(botX - target.x, botY - target.y);
        if (dot < -0.01f * spotDist * botDist)
            return false;
        if (role == Role::Tank)
            return spotDist >= botDist - 0.01f;
        return spotDist <= target.meleeReach;
    }

    // Every spot out of `cloud` the bot at (botX, botY) can step to, best first: those that fit its role before the
    // others, then the shorter walk. A spot inside `cloud` or any of `others`, or whose straight walk crosses one of
    // `others` the bot is not standing in, is left out. Empty when no spot is clear (the caller keeps its old flee).
    inline std::vector<Spot> StepOutSpots(Circle const& cloud, std::vector<Circle> const& others, float botX,
                                          float botY, float fallbackAngle, Role role, Target const& target)
    {
        float const dx = botX - cloud.x, dy = botY - cloud.y;
        bool const onCentre = std::hypot(dx, dy) < ON_CENTRE;
        float const base = onCentre ? fallbackAngle : std::atan2(dy, dx);
        float const ring = cloud.r + EXIT_MARGIN;

        std::vector<Spot> spots;
        // The tank who takes the boss along: past the cloud by the boss's room, first of all. Never back across the
        // cloud, and only spots that fit the role: the others stay as they were for when none of these is free.
        if (role == Role::Tank && target.present && target.bossRoom > 0.0f)
        {
            float const distance = BossOutRing(cloud.r, target.bossRoom);
            for (float turn : ANGLES)
            {
                float const x = cloud.x + std::cos(base + turn) * distance;
                float const y = cloud.y + std::sin(base + turn) * distance;
                bool blocked = (!onCentre && std::fabs(turn) > 1.6f) || !Clear(cloud, others, x, y) ||
                               !FitsRole(role, target, botX, botY, x, y);
                for (Circle const& c : others)
                    blocked = blocked || (!Inside(c, botX, botY) && SegmentCrosses(c, botX, botY, x, y));
                if (!blocked)
                    spots.push_back({x, y, -1, onCentre ? distance : std::hypot(x - botX, y - botY)});
            }
        }
        for (float distance : {ring, ring + SECOND_RING})
        {
            for (float turn : ANGLES)
            {
                float const x = cloud.x + std::cos(base + turn) * distance;
                float const y = cloud.y + std::sin(base + turn) * distance;
                if (!Clear(cloud, others, x, y))
                    continue;
                bool crosses = false;
                for (Circle const& c : others)
                    if (!Inside(c, botX, botY) && SegmentCrosses(c, botX, botY, x, y))
                        crosses = true;
                if (crosses)
                    continue;
                // On the centre every spot of a ring is the same walk: the ring's own radius keeps the fallback
                // angle first (the stable sort keeps ANGLES' order).
                spots.push_back({x, y, FitsRole(role, target, botX, botY, x, y) ? 0 : 1,
                                 onCentre ? distance : std::hypot(x - botX, y - botY)});
            }
        }
        std::stable_sort(spots.begin(), spots.end(), [](Spot const& a, Spot const& b)
                         { return a.tier != b.tier ? a.tier < b.tier : a.walk < b.walk; });
        return spots;
    }
}

#endif
