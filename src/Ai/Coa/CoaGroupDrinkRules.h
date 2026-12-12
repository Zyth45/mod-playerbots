/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COA_GROUP_DRINK_RULES_H
#define _PLAYERBOT_COA_GROUP_DRINK_RULES_H

#include <cstdint>

// In a dungeon a healer drinks while the group drinks, instead of waiting for its mana to run low and stopping the
// group on its own afterwards. Kept apart so that tests can check it.
namespace CoaGroupDrink
{
// Below this much mana a healer joins a group member who drinks or eats.
constexpr uint8_t TOP_UP_BELOW = 90;

inline bool Wants(bool enabled, bool inDungeon, bool healer, bool inCombat, bool alreadyDrinking, uint8_t manaPct,
                  bool memberDrinks)
{
    return enabled && inDungeon && healer && !inCombat && !alreadyDrinking && manaPct < TOP_UP_BELOW && memberDrinks;
}
}  // namespace CoaGroupDrink

#endif
