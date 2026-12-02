/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

// IA MIND+, the alts' little lines in party chat (3.4.1, AiPlayerbot.CoaMind.AltChatter; the user, 01/12: "des petit
// msg toutes les 5-10 minutes des bots en /p avec leur personnalite"). In a party (never a raid) where the player has
// one alt or more: every MinMinutes to MaxMinutes (drawn per group), ONE alt says a short line of its own, made by the
// model with its RP side and what the group does, in the player's language. Never in a fight, never within a minute
// of the player's own line, never with a cold model or a busy queue (the turn is skipped, no bank line), never the
// same alt twice in a row when there are several. Pure: no game types.

#ifndef _PLAYERBOT_COAMINDALTCHATTER_H
#define _PLAYERBOT_COAMINDALTCHATTER_H

#include <algorithm>
#include <cstdint>
#include <vector>

namespace CoaMindAltChatter
{
constexpr uint32_t MIN_MINUTES_LO = 1, MIN_MINUTES_HI = 60, MAX_MINUTES_HI = 120;
constexpr uint64_t QUIET_MS = 60000;  // the player spoke less than this ago: no line
constexpr uint64_t RETRY_MS = 30000;  // a due turn skipped (a fight, the player talking, the model busy): tried again
                                      // this much later, not a whole new wait (the test of 01/12: no line in 7 min)

// The conf's minutes, kept sane: Min in [1, 60], Max in [Min, 120].
inline void Bounds(uint32_t& minMinutes, uint32_t& maxMinutes)
{
    minMinutes = std::clamp(minMinutes, MIN_MINUTES_LO, MIN_MINUTES_HI);
    maxMinutes = std::clamp(maxMinutes, minMinutes, MAX_MINUTES_HI);
}

// The wait before a group's next line, in ms: between Min and Max minutes (`roll`: any number).
inline uint64_t DelayMs(uint32_t minMinutes, uint32_t maxMinutes, uint32_t roll)
{
    Bounds(minMinutes, maxMinutes);
    uint64_t const lo = uint64_t(minMinutes) * 60000, span = uint64_t(maxMinutes - minMinutes) * 60000;
    return lo + (span ? roll % (span + 1) : 0);
}

// A due turn speaks only out of a fight, a minute after the player's last line, with the model warm and no job
// waiting; else the turn is skipped (the next one is drawn all the same).
inline bool MaySpeak(bool raid, bool combat, uint64_t sincePlayerMs, bool modelReady, uint32_t waiting)
{
    return !raid && !combat && sincePlayerMs >= QUIET_MS && modelReady && waiting == 0;
}

// The groups AltChatter speaks in: a party; a raid only with AiPlayerbot.CoaMind.AltChatterRaid (3.4.2, off by
// default: the Pilote's call), never a battleground or an arena group.
inline bool GroupAllowed(bool raid, bool battleground, bool raidOn) { return !battleground && (!raid || raidOn); }

// In a raid, the wait is twice the party's (a raid talks more already; its own line comes in its own /p, the
// player's subgroup, from an alt of that subgroup).
inline uint64_t RaidDelayMs(uint32_t minMinutes, uint32_t maxMinutes, uint32_t roll)
{
    return 2 * DelayMs(minMinutes, maxMinutes, roll);
}

// The alt that speaks: any of them, but never the last one when there are several. 0: none.
inline uint32_t PickAlt(std::vector<uint32_t> const& alts, uint32_t last, uint32_t roll)
{
    std::vector<uint32_t> pool;
    for (uint32_t a : alts)
        if (a != last || alts.size() == 1)
            pool.push_back(a);
    return pool.empty() ? 0 : pool[roll % pool.size()];
}

inline constexpr char const* Ask_en =
    "Nobody spoke to you. Say ONE short spontaneous line to your party, in your character: about the zone, your "
    "level, or what the group is doing. No question to answer, no greeting, no request. Under 100 characters. "
    "\"action\" stays empty.";
inline constexpr char const* Ask_fr =
    "Personne ne t'a parl\xc3\xa9. Dis UNE courte phrase spontan\xc3\xa9""e \xc3\xa0 ton groupe, dans ton caract\xc3\xa8re : "
    "sur la zone, ton niveau ou ce que fait le groupe. Pas de question \xc3\xa0 laquelle r\xc3\xa9pondre, pas de salut, "
    "pas de demande. Moins de 100 caract\xc3\xa8res. \xc2\xab action \xc2\xbb reste vide.";
}  // namespace CoaMindAltChatter

#endif
