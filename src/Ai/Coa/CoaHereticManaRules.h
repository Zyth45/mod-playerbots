/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COAHERETICMANARULES_H
#define _PLAYERBOT_COAHERETICMANARULES_H

#include <cstdint>

// When a Cultist Heretic, in a dungeon, keeps its mana from damage (AiPlayerbot.CoaHereticDungeonManaReserve). Its
// damage heals one ally only, the one bound by its Abyssal Covenant: with that ally healthy, or none bound, Gaze of
// C'Thun on an enemy (15% of base mana, no cooldown) healed nobody and emptied it. Pure rules, tested alone.
namespace CoaHereticMana
{
constexpr uint32_t HERETIC = 40;              // its specialization; the Moon Priest (43) is not concerned
constexpr uint32_t ABYSSAL_COVENANT = 500751;

// covenantHurt: an ally bound by its Covenant is below the line where this healer heals.
inline bool KeepsManaFromDamage(uint32_t specialization, bool dungeon, bool raid, bool inCombat, float manaPct,
                                uint32_t reservePct, bool covenantHurt)
{
    return specialization == HERETIC && dungeon && !raid && inCombat && reservePct && manaPct < float(reservePct) &&
           !covenantHurt;
}
}  // namespace CoaHereticMana

#endif
