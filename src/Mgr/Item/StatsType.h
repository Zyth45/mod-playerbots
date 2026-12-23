/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// The stats a bot weighs gear by, apart from StatsCollector so that the CoA stat weight tables can be unit tested
// without the core (tests/coa_spec_stat_weights.cpp).

#ifndef PLAYERBOTS_STATSTYPE_H
#define PLAYERBOTS_STATSTYPE_H

#include <cstdint>

enum StatsType : std::uint8_t
{
    // Basic stats
    STATS_TYPE_AGILITY = 0,
    STATS_TYPE_STRENGTH,
    STATS_TYPE_INTELLECT,
    STATS_TYPE_SPIRIT,
    STATS_TYPE_STAMINA,
    STATS_TYPE_HIT,
    STATS_TYPE_CRIT,
    STATS_TYPE_HASTE,
    // Stats for tank
    STATS_TYPE_ARMOR,
    STATS_TYPE_DEFENSE,
    STATS_TYPE_DODGE,
    STATS_TYPE_PARRY,
    STATS_TYPE_BLOCK_VALUE,
    STATS_TYPE_BLOCK_RATING,
    STATS_TYPE_RESILIENCE,
    STATS_TYPE_HEALTH_REGENERATION,
    // Stats for spell damage
    STATS_TYPE_SPELL_POWER,
    STATS_TYPE_SPELL_PENETRATION,
    // Stats for heal
    STATS_TYPE_HEAL_POWER,
    STATS_TYPE_MANA_REGENERATION,
    // Stats for physical damage and melee
    STATS_TYPE_ATTACK_POWER,
    STATS_TYPE_ARMOR_PENETRATION,
    STATS_TYPE_EXPERTISE,
    // Stats for weapon dps
    STATS_TYPE_MELEE_DPS,
    STATS_TYPE_RANGED_DPS,
    // Bonus for unrecognized stats
    STATS_TYPE_BONUS,
    STATS_TYPE_MAX = 26
};

#endif
