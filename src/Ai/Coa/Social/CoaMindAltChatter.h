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
#include <string>
#include <vector>

namespace CoaMindAltChatter
{
constexpr uint32_t MIN_MINUTES_LO = 1, MIN_MINUTES_HI = 60, MAX_MINUTES_HI = 120;
constexpr uint64_t QUIET_MS = 60000;  // the player spoke less than this ago: no line
// A raid (3.4.2, the user of 02/12: "en raid [...] un msg entre 1-3 minutes par defaut ça donnera de la vie"): its
// own minutes (RaidChatterMin/MaxMinutes) and a shorter quiet after the player's line, so it stays alive as they talk.
constexpr uint32_t RAID_MIN_MINUTES = 1, RAID_MAX_MINUTES = 3;
constexpr uint64_t RAID_QUIET_MS = 25000;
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
// `quietMs`: QUIET_MS, a raid's RAID_QUIET_MS.
inline bool MaySpeak(bool raid, bool combat, uint64_t sincePlayerMs, bool modelReady, uint32_t waiting,
                     uint64_t quietMs = QUIET_MS)
{
    return !raid && !combat && sincePlayerMs >= quietMs && modelReady && waiting == 0;
}

// A line refused by a filter (a copy, the language): tried again RETRY_MS later, twice at most, rather than after a
// whole new wait (3.4.2-e, a test of 02/12: one line in 6 minutes in a raid).
constexpr uint32_t RETRIES_MAX = 2;
inline bool RetryAfterRefusal(uint32_t retries) { return retries < RETRIES_MAX; }

// A group fighting, for the chatter (3.4.2-f, the Pilote's rule): the player fights, or FIGHT_SHARE (a third) of the
// members, the player counted, do; one bot fighting far off no longer silences a raid of 13.
constexpr uint32_t FIGHT_SHARE_DIV = 3;
inline bool GroupFighting(bool playerFighting, uint32_t fighters, uint32_t members)
{
    return playerFighting || (members && fighters * FIGHT_SHARE_DIV >= members);
}

// The player fights (3.4.2-h, a test of 02/12: mobs attacked a player who did not hit back, a raid line came 19 s
// later): in combat, or the target of an attacker. Checked when the turn is drawn and again when the model's line
// comes back, before it is said.
inline bool PlayerFights(bool inCombat, uint32_t attackers) { return inCombat || attackers > 0; }

// The language of a group's chatter (3.4.2-e, the user of 02/12: "par défaut langue du serveur mais [...] je parle
// espagnol il parle espagnol avec moi jusqu'à ce que je leave le groupe"): the last sure language the player wrote
// since they are in this group (its /p or /raid, a whisper to one of its members). Another group (left, a raid formed
// again): forgotten. `group`: the group's guid, 0 none.
struct GroupLang
{
    uint64_t group = 0;
    int lang = -1;
};
inline void NoteGroupLine(GroupLang& g, uint64_t group, int said)
{
    if (!group)
        return;
    if (g.group != group)
        g = {group, -1};
    if (said >= 0)
        g.lang = said;
}
inline int LangOfGroup(GroupLang const& g, uint64_t group) { return group && g.group == group ? g.lang : -1; }

// The chatter's language: an order, else the group's (LangOfGroup), else the server's (BotTextLocale).
inline int ChatterLanguage(int ordered, int groupLang, int serverLang)
{
    return ordered >= 0 ? ordered : groupLang >= 0 ? groupLang : serverLang;
}

// Why a due turn is skipped, for the log (MaySpeak false): "" when it may speak. `fighter`: a member in a fight.
inline std::string SkipWhy(bool combat, std::string const& fighter, uint64_t sincePlayerMs, bool modelReady,
                           uint32_t waiting, uint64_t quietMs)
{
    if (combat)
        return "fight (" + (fighter.empty() ? std::string("someone") : fighter) + ")";
    if (sincePlayerMs < quietMs)
        return "the player talked";
    if (!modelReady)
        return "model not ready";
    if (waiting)
        return "queue busy";
    return "";
}

// The groups AltChatter speaks in: a party; a raid only with AiPlayerbot.CoaMind.AltChatterRaid (3.4.2, off by
// default: the Pilote's call), never a battleground or an arena group.
inline bool GroupAllowed(bool raid, bool battleground, bool raidOn) { return !battleground && (!raid || raidOn); }

// In a raid, the wait is drawn in the raid's own minutes (RaidChatterMin/MaxMinutes, 1 to 3 by default; 3.4.2: it was
// twice the party's, 10 to 20 min, "beaucoup trop rare").
inline uint64_t RaidDelayMs(uint32_t raidMinMinutes, uint32_t raidMaxMinutes, uint32_t roll)
{
    return DelayMs(raidMinMinutes, raidMaxMinutes, roll);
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
