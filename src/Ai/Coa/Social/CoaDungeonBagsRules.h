/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COA_DUNGEON_BAGS_RULES_H
#define _PLAYERBOT_COA_DUNGEON_BAGS_RULES_H

#include <cstdint>

/*
 * AiPlayerbot.CoaLive.DungeonSellGrey: a random bot entering a dungeon sells its grey items "from afar" (their vendor
 * price is paid, the items are gone), so that it has room to loot there. Players were told "my inventory is full" by
 * the bots of their dungeon group (14/12).
 */
namespace CoaDungeonBags
{
constexpr uint32_t QUALITY_POOR = 0;

// Sold: a grey item. Kept, as by AiPlayerbot.CoaLootMakeRoom: a quest item, one that starts a quest, one bound to a
// quest, and a bag that holds something.
inline bool SellsFromAfar(uint32_t quality, bool questClass, bool startsQuest, bool questBound, bool notEmptyBag)
{
    return quality == QUALITY_POOR && !questClass && !startsQuest && !questBound && !notEmptyBag;
}

// Whose bags: a random bot's only, never the bags of a real player's own bots (alts), with the option on, on the way
// into a dungeon (not out of one, not between two maps of the open world).
inline bool Applies(bool enabled, bool randomBot, bool intoDungeon) { return enabled && randomBot && intoDungeon; }
}  // namespace CoaDungeonBags

#endif
