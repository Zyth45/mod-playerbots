/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA World: rules of the self-found population balance (CoaWorldPopulation.cpp), no game type, tested in
// tests/coa_world_population_rules.cpp.
//
// A self-found realm's bots level in one wave and, after some days, the levels behind it have no bot online. A
// bot's level and gear are never touched: only which bots are online changes. Each leveling band (1-9, 10-19, ...,
// 50-59) keeps FloorPct of the bots online, taken from the offline reserve of that band; a band above its floor
// sends a few bots offline (hibernation). The level 60 bots are one more band, sent offline only when the leveling
// bands have no bot to spare. Once the floors hold, the hibernating bots come back in turns, each in place of a bot
// of its band.

#ifndef PLAYERBOTS_COAWORLDPOPULATIONRULES_H
#define PLAYERBOTS_COAWORLDPOPULATIONRULES_H

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstddef>
#include <functional>
#include <vector>

namespace CoaWorldPopulationRules
{
// 1-9, 10-19, 20-29, 30-39, 40-49, 50-59: leveling; 60 and above: the cap.
constexpr std::size_t LevelingBands = 6;
constexpr std::size_t Bands = LevelingBands + 1;
constexpr std::size_t CapBand = LevelingBands;
using Counts = std::array<std::uint32_t, Bands>;

inline std::size_t BandOf(std::uint32_t level)
{
    return level >= 60 ? CapBand : std::min<std::size_t>(level / 10, LevelingBands - 1);
}

// Defaults of AiPlayerbot.CoaWorld.Population.* and their bounds.
constexpr std::uint32_t FloorPct = 7;        // of the bots online, for each leveling band (6 x 7 = 42 %)
constexpr std::uint32_t TopKeepPct = 10;     // the highest bots under 60 never go offline
constexpr std::uint32_t SwapPerMinute = 5;
constexpr std::uint32_t CheckMinutes = 5;
inline std::uint32_t ClampFloorPct(std::uint32_t v) { return std::min<std::uint32_t>(v, 15); }
inline std::uint32_t ClampTopKeepPct(std::uint32_t v) { return std::min<std::uint32_t>(v, 50); }
inline std::uint32_t ClampSwapPerMinute(std::uint32_t v) { return std::min<std::uint32_t>(v, 100); }
inline std::uint32_t ClampCheckMinutes(std::uint32_t v) { return std::clamp<std::uint32_t>(v, 1, 60); }

// No back and forth: a bot logged in less than this ago does not go offline, one sent offline less than this ago
// is logged in again only when no other character can be.
constexpr std::uint32_t RejoinGuardSeconds = 30 * 60;

// The turns: a bot offline for more than HibernateHours comes back in place of a bot online of its band, at most
// one a minute and only in a pass with no floor to fill. A bot sent offline is remembered KeepHibernatedDays.
constexpr std::uint32_t HibernateHours = 6;
constexpr std::uint32_t KeepHibernatedDays = 7;

// An offline character counts in its band's reserve only if AddRandomBots can log it in: an account of the RNDbot
// type (the AddClass accounts are never logged in by the rotation), a race allowed for bots, and not a death knight
// while their login is disabled.
inline bool InReserve(bool loginAccount, bool raceAllowed, bool deathKnight, bool deathKnightLoginDisabled)
{
    return loginAccount && raceAllowed && !(deathKnight && deathKnightLoginDisabled);
}

// The bots each leveling band keeps online: pct of the bots the realm has online (MaxRandomBots).
inline std::uint32_t Floor(std::uint32_t target, std::uint32_t pct) { return target * pct / 100; }

// The lowest level of the TopKeepPct highest bots under 60 (their levels given, any order); 0: none kept. Ties at
// that level are all kept.
inline std::uint32_t TopKeepLevel(std::vector<std::uint32_t> levels, std::uint32_t pct)
{
    levels.erase(std::remove_if(levels.begin(), levels.end(), [](std::uint32_t l) { return l >= 60; }), levels.end());
    std::size_t const keep = levels.size() * pct / 100;
    if (!keep)
        return 0;
    std::nth_element(levels.begin(), levels.begin() + (keep - 1), levels.end(), std::greater<std::uint32_t>());
    return levels[keep - 1];
}

// One pass: how many bots of each band go offline now.
//  online: bots online by band; reserve: characters offline by band that may log in; spare: bots online by band
//  allowed to go offline (not exempt, not kept); floor: Floor(); most: SwapPerMinute x CheckMinutes.
// As many as the leveling bands below their floor can take from their reserve, at most "most". Taken first from
// the leveling band furthest above its floor (never below it), then from the cap band.
inline Counts PlanPass(Counts const& online, Counts const& reserve, Counts const& spare, std::uint32_t floor,
                       std::uint32_t most)
{
    Counts retire{};
    std::uint32_t need = 0;
    for (std::size_t b = 0; b < LevelingBands; ++b)
        if (online[b] < floor)
            need += std::min(floor - online[b], reserve[b]);
    std::uint32_t left = std::min(need, most);
    while (left)
    {
        std::size_t best = Bands;
        std::uint32_t bestOver = 0;
        for (std::size_t b = 0; b < LevelingBands; ++b)
        {
            std::uint32_t const now = online[b] - retire[b];
            if (now > floor && retire[b] < spare[b] && now - floor > bestOver)
            {
                best = b;
                bestOver = now - floor;
            }
        }
        if (best == Bands)
        {
            if (retire[CapBand] >= spare[CapBand])
                break;
            best = CapBand;
        }
        ++retire[best];
        --left;
    }
    return retire;
}

// The turns of a pass: due = bots of each band offline for more than HibernateHours; spare = bots online of each
// band allowed to go offline; budget = what the pass may still move (one a minute). One band after the other, so no
// band takes the whole budget.
inline Counts PlanTurns(Counts const& due, Counts const& spare, std::uint32_t budget)
{
    Counts turns{};
    bool moved = true;
    while (budget && moved)
    {
        moved = false;
        for (std::size_t b = 0; b < Bands && budget; ++b)
            if (turns[b] < due[b] && turns[b] < spare[b])
            {
                ++turns[b];
                --budget;
                moved = true;
            }
    }
    return turns;
}

// The order in which characters log in (their levels, already shuffled): first, band by band, those a leveling band
// below its floor needs (online by band given); then those whose turn has come (back from hibernation); then the
// others as they come; last, those sent offline recently. Returns the indexes in that order.
inline std::vector<std::size_t> LoginOrder(std::vector<std::uint32_t> const& levels, std::vector<bool> const& recent,
                                           Counts const& online, std::uint32_t floor,
                                           std::vector<bool> const& returning = {})
{
    Counts missing{};
    for (std::size_t b = 0; b < LevelingBands; ++b)
        missing[b] = online[b] < floor ? floor - online[b] : 0;
    std::vector<std::size_t> first, back, then, last;
    for (std::size_t i = 0; i < levels.size(); ++i)
    {
        std::size_t const band = BandOf(levels[i]);
        if (i < recent.size() && recent[i])
            last.push_back(i);
        else if (missing[band])
        {
            --missing[band];
            first.push_back(i);
        }
        else if (i < returning.size() && returning[i])
            back.push_back(i);
        else
            then.push_back(i);
    }
    first.insert(first.end(), back.begin(), back.end());
    first.insert(first.end(), then.begin(), then.end());
    first.insert(first.end(), last.begin(), last.end());
    return first;
}
}

#endif
