/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// The specializations whose stat weights (CoaSpecStatWeights.h) changed in 3.7.0. A random bot of one of them is geared
// again once (RandomPlayerbotMgr, mark "coaGearedWeights370"): it wore what the old weights chose. A self-found bot is
// not, for as long as it is self-found. Kept here alone, unit tested (tests/coa_spec_stat_weights.cpp).

#ifndef PLAYERBOTS_COASPECSTATWEIGHTFIXES_H
#define PLAYERBOTS_COASPECSTATWEIGHTFIXES_H

#include <cstdint>

// The gear target (bot value "coaGearScore") a bot is set to so CoaUpdateGear gears it again: no item level target
// ever has it, 0 included (a bot on its own in PvE). It fits the signed INT column of playerbots_random_bots.
inline constexpr uint32_t COA_GEAR_SCORE_REGEAR = 999999;

// Nearly all bots are online (as for the battlegrounds): the lines about the regear wait for that.
inline constexpr bool CoaWeightRegearAllIn(uint32_t online, uint32_t wanted)
{
    return online && uint64_t(online) * 100 >= uint64_t(wanted) * 95;
}

// The line about the regear, once per start; after StillWaiting the end is said as well.
enum class CoaWeightRegearLine : uint8_t
{
    None,
    Nothing,       // no bot online had to be geared again
    StillWaiting,  // some cannot be geared now, and nobody was for 15 minutes
    Over           // everyone was
};

// said: the last line written. waiting: bots online still to gear. quiet: seconds since the last one geared, or since
// nearly all bots are online when that is later.
inline constexpr CoaWeightRegearLine CoaWeightRegearSays(CoaWeightRegearLine said, uint32_t done, uint32_t waiting,
                                                         uint32_t quiet)
{
    using Line = CoaWeightRegearLine;
    if (said == Line::Nothing || said == Line::Over || quiet < 60)
        return Line::None;
    if (!waiting)
        return done ? Line::Over : said == Line::None ? Line::Nothing : Line::None;
    return said == Line::None && quiet >= 15 * 60 ? Line::StillWaiting : Line::None;
}

// What a login does about it.
enum class CoaWeightRegearStep : uint8_t
{
    Nothing,  // done, asked for already, or the specialization is not chosen yet: looked at again next login
    Done,     // the weights of its specialization did not change
    Ask       // the gear target is set to COA_GEAR_SCORE_REGEAR; "done" is marked once the bot is geared
};

inline constexpr CoaWeightRegearStep CoaWeightRegearAtLogin(bool done, bool asked, bool specKnown, bool changed)
{
    if (done || asked || !specKnown)
        return CoaWeightRegearStep::Nothing;
    return changed ? CoaWeightRegearStep::Ask : CoaWeightRegearStep::Done;
}

// Whether a bot asked for is geared again now. One that is not keeps its turn for the day it can be (self-found or
// AiPlayerbot.CoaGearByContent switched, level 10 reached), and nobody waits for it meanwhile.
inline constexpr bool CoaWeightRegearPossible(bool asked, bool gearByContent, bool selfFound, uint32_t level)
{
    return asked && gearByContent && !selfFound && level >= 10;
}

struct CoaSpecWeightFix
{
    uint8_t classId;
    uint16_t specId;
};

inline constexpr CoaSpecWeightFix CoaSpecWeightFixes370[] = {
    { 25, 40 },  // Cultist / Heretic
    { 26, 44 },  // Starcaller / Sentinel
    { 20, 25 },  // Bloodmage / Fleshweaver
    { 20, 26 },  // Bloodmage / Sanguine
    { 29, 53 },  // Venomancer / Stalking
    { 25, 41 },  // Cultist / Corruption
    { 32, 62 },  // Runemaster / Glyphic
    { 14, 7 },   // Felsworn / Infernal
    { 12, 3 },   // Barbarian / Ancestry
    { 12, 1 },   // Barbarian / Headhunting
    { 13, 4 },   // Witch Doctor / Shadowhunting
    { 13, 5 },   // Witch Doctor / Voodoo
    { 15, 10 },  // Witch Hunter / Boltslinger
    { 15, 97 },  // Witch Hunter / Black Knight
    { 18, 19 },  // Guardian / Gladiator
    { 18, 20 },  // Guardian / Inspiration
    { 22, 32 },  // Chronomancer / Infinite
    { 25, 42 },  // Cultist / Godblade
    { 26, 43 },  // Starcaller / Moon Priest
    { 26, 45 },  // Starcaller / Warden
    { 26, 100 }, // Starcaller / Moon Guard
    { 30, 55 },  // Reaper / Soul
    { 30, 56 },  // Reaper / Harvest
    { 28, 50 },  // Tinker / Mechanics
    { 29, 52 },  // Venomancer / Fortitude
    { 14, 9 },  // Felsworn / Tyrant
    { 12, 2 },  // Barbarian / Brutality
    { 15, 12 },  // Witch Hunter / Inquisition
    { 17, 16 },  // Knight of Xoroth / Hellfire
    { 17, 17 },  // Knight of Xoroth / Defiance
    { 18, 21 },  // Guardian / Vanguard
    { 19, 22 },  // Templar / Oathkeeper
    { 20, 99 },  // Bloodmage / Eternal
    { 22, 33 },  // Chronomancer / Artificer
    { 25, 96 },  // Cultist / Dreadnought
    { 27, 48 },  // Sun Cleric / Seraphim
    { 27, 47 },  // Sun Cleric / Valkyrie
    { 30, 57 },  // Reaper / Domination
    { 31, 95 },  // Primalist / Geomancy
    { 31, 58 },  // Primalist / Grovekeeper
    { 31, 60 },  // Primalist / Mountain King
};

inline bool CoaSpecWeightsChanged370(uint8_t classId, uint16_t specId)
{
    for (CoaSpecWeightFix const& fix : CoaSpecWeightFixes370)
        if (fix.classId == classId && fix.specId == specId)
            return true;
    return false;
}

#endif
