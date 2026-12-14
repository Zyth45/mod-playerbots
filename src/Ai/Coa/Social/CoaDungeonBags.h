/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COA_DUNGEON_BAGS_H
#define _PLAYERBOT_COA_DUNGEON_BAGS_H

class Player;

namespace CoaDungeonBags
{
// AiPlayerbot.CoaLive.DungeonSellGrey: called when a player changed map (in its own map's thread). A random bot that
// entered a dungeon sells its grey items from afar (CoaDungeonBagsRules.h).
void OnMapChanged(Player* player);
}  // namespace CoaDungeonBags

#endif
