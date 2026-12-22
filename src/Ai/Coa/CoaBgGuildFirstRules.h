/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// AiPlayerbot.CoaBgGuildFirstSeconds ("Play with your guild", battlegrounds): while a real player waits in a
// battleground queue, the random bots of the player's guild queue at once on the player's side; the other bots of that
// side wait this many seconds after the bots first see the player queued or in the battle. Plain functions, unit
// tested (tests/coa_bg_guild_first_rules.cpp).

#ifndef PLAYERBOTS_COABGGUILDFIRSTRULES_H
#define PLAYERBOTS_COABGGUILDFIRSTRULES_H

#include <cstdint>

namespace CoaBgGuildFirstRules
{
// The guild whose bots go first for a queued player, or 0 (no wait for anyone): the delay is set, the realm keeps the
// bots' levels (Squid World or self-found, as the "lfg" help's guild first), the player has a guild, and at least one
// bot of that guild is online in the bracket on the player's side.
inline uint32_t FavouredGuild(uint32_t delaySeconds, bool realmKeepsLevels, uint32_t playerGuildId,
                              uint32_t guildBotsInBracket)
{
    return delaySeconds && realmKeepsLevels && playerGuildId && guildBotsInBracket ? playerGuildId : 0;
}

// Milliseconds a bot still waits before it queues on the favoured side: 0 for a bot of the favoured guild, or when no
// guild is favoured; else what is left of the delay since the bots first saw the player.
inline uint32_t WaitMs(uint32_t delaySeconds, uint32_t favouredGuildId, uint32_t botGuildId, uint32_t sinceSeenMs)
{
    if (!favouredGuildId || botGuildId == favouredGuildId)
        return 0;
    uint32_t const delayMs = delaySeconds * 1000;
    return sinceSeenMs >= delayMs ? 0 : delayMs - sinceSeenMs;
}
}  // namespace CoaBgGuildFirstRules

#endif
