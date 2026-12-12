/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA World: which bots join a real player's dungeon queue, by level (no game type, tested in
// tests/coa_world_lfg_level_rules.cpp).

#ifndef PLAYERBOTS_COAWORLDLFGLEVELRULES_H
#define PLAYERBOTS_COAWORLDLFGLEVELRULES_H

#include <cstdint>
#include <ctime>
#include <optional>

namespace CoaWorldLfgLevelRules
{
// Bots within NEAR_SPREAD levels of the players first; when the players have waited WIDE_AFTER_SECONDS, within
// WIDE_SPREAD (seen: a level 60 player in Blackrock Depths with four bots of level 55).
constexpr uint32_t NEAR_SPREAD = 2;
constexpr uint32_t WIDE_SPREAD = 5;
constexpr time_t WIDE_AFTER_SECONDS = 120;

inline uint32_t Spread(time_t waited) { return waited >= WIDE_AFTER_SECONDS ? WIDE_SPREAD : NEAR_SPREAD; }

// minLevel, maxLevel: the lowest and highest level of the real players in that queue; waited: the longest wait among
// them. The dungeon's own level range is checked apart.
inline bool NearPlayers(uint32_t botLevel, uint32_t minLevel, uint32_t maxLevel, time_t waited)
{
    uint32_t const spread = Spread(waited);
    return botLevel + spread >= minLevel && botLevel <= maxLevel + spread;
}

// Whether a bot's level lets it queue for one dungeon finder entry. dungeonMin, dungeonMax: the entry's range (0: no
// range). specificDungeon: a named dungeon, not a random one. nearPlayers: NearPlayers for the real players waiting for
// that entry, empty when none of their levels is known. When the players' levels are known they decide alone:
// Conquest of Azeroth lists its classic dungeons as 15-59, and the stock cap of 10 levels above a named dungeon's
// minimum kept every bot above level 25 out of them, whatever the players' levels.
inline bool BotLevelFits(uint32_t botLevel, uint32_t dungeonMin, uint32_t dungeonMax, bool specificDungeon,
                         std::optional<bool> nearPlayers)
{
    if (dungeonMin && (botLevel < dungeonMin || botLevel > dungeonMax))
        return false;
    if (nearPlayers)
        return *nearPlayers;
    return !specificDungeon || botLevel <= dungeonMin + 10;
}
}  // namespace CoaWorldLfgLevelRules

#endif
