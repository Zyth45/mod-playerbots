/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// Guildmates across factions: where the core lets the two factions group (AllowTwoSide.Interaction.Group), a bot no
// longer refuses the invitations and commands of a guildmate of the other faction. Any other player of the other faction
// is refused as before. Plain function, unit tested (tests/coa_two_side_guild_rules.cpp).

#ifndef PLAYERBOTS_COATWOSIDEGUILDRULES_H
#define PLAYERBOTS_COATWOSIDEGUILDRULES_H

#include <cstdint>

namespace CoaTwoSideGuildRules
{
// The bot refuses the player as an opponent: the two are of opposite factions, unless the core allows mixed groups and
// both are in the same guild.
inline bool Refuses(bool oppositeFactions, bool twoSideGroups, uint32_t botGuildId, uint32_t playerGuildId)
{
    return oppositeFactions && !(twoSideGroups && botGuildId && botGuildId == playerGuildId);
}
}  // namespace CoaTwoSideGuildRules

#endif
