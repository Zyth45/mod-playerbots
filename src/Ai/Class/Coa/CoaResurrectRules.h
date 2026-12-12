/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COA_RESURRECT_RULES_H
#define _PLAYERBOT_COA_RESURRECT_RULES_H

#include <cstdint>
#include <vector>

// Whether a healer at a corpse can pay for one of its resurrections. When it cannot, it must not stand up to try:
// standing ends the drink that would give it the mana, and it stood up every tick (ZG after Hakkar, 6 % mana, 181 s).
// Kept apart so that tests can check it.
namespace CoaResurrect
{
// manaCosts: the mana cost of each resurrection the bot knows (0 for one paid otherwise).
inline bool AffordsOne(std::vector<int32_t> const& manaCosts, uint32_t mana)
{
    for (int32_t cost : manaCosts)
        if (cost <= 0 || uint32_t(cost) <= mana)
            return true;
    return false;
}
}  // namespace CoaResurrect

#endif
