/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAHEALERHEAVYATTACKRULES_H
#define PLAYERBOTS_COAHEALERHEAVYATTACKRULES_H

#include <cstdint>

// A healer's attack that costs a large share of its maximum mana, held back once the healer is no longer above
// AiPlayerbot.HighMana, without the game objects, for the unit test.
//
// Starcaller Moon Priest, Road to De Other Side (18/12): Huntress Shot drains 20% of maximum mana per 2 s shot. The
// Moon Priest is an offensive healer (AiPlayerbot.CoaOffensiveHealerSpecs), so it keeps no reserve outside a raid,
// and the runtime classifier fired the shot 40 to 48 times in a run whether or not its rotation line waited for
// "enough mana": about ten full mana bars, the group waiting for it to drink.
namespace CoaHealerHeavyAttack
{
// heavyPct: AiPlayerbot.CoaHealerHeavyAttackPct, the share of maximum mana from which an attack counts as heavy
// (15: Huntress Shot, 20%, is; a 10% spell is not). 0 turns the rule off.
inline bool IsHeavy(uint32_t cost, uint32_t maxMana, uint32_t heavyPct)
{
    return heavyPct && maxMana && uint64_t(cost) * 100 >= uint64_t(maxMana) * heavyPct;
}

// healer: the bot's specialization heals. withAllies: it is in a group with at least one other living member on
// its map; alone it keeps every attack, or a healer levelling alone whose attacks are all heavy would stop killing.
// manaPct: its mana now, 0 to 100. highMana: AiPlayerbot.HighMana. The rule does not look at the target's health
// nor at who is hurt: the Moon Priest drained itself while nobody needed a heal, and out of combat it does not
// attack, so its mana comes back there anyway.
inline bool HoldBack(bool healer, bool withAllies, uint32_t cost, uint32_t maxMana, uint32_t heavyPct, float manaPct,
                     uint32_t highMana)
{
    return healer && withAllies && IsHeavy(cost, maxMana, heavyPct) && manaPct <= float(highMana);
}
}

#endif
