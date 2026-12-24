/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_WORLD_BOSSES_H
#define PLAYERBOTS_COA_WORLD_BOSSES_H

#include "CoaShrinesRule.h"
#include "Map.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"

// The world bosses, in the open world or in their lairs, share the tables of the dungeons and raids (fight cues, kill
// first) but have a switch of their own: AiPlayerbot.CoaCombat.WorldBosses.Enable.
namespace CoaWorldBosses
{
    // The bot stands where one is fought, and the switch is off.
    inline bool OffHere(Player* bot)
    {
        return !sPlayerbotAIConfig.coaCombatWorldBossesEnable &&
               (!bot->GetMap()->IsDungeon() || CoaShrinesRule::IsLair(bot->GetMapId()));
    }
}

#endif
