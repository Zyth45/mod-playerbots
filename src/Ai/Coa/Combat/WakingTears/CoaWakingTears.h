/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_WAKING_TEARS_H
#define PLAYERBOTS_COA_WAKING_TEARS_H

#include "CoaWakingTearsRule.h"

class Player;

// The tears open or about to open around a bot (CoaWakingTearsRule.h). Two readers: the ground hazards guard
// (CoaHazard::Sample), which walks the bots out, and CoaHostileGround, which keeps them from walking back in. Nothing
// unless AiPlayerbot.CoaCombat.WakingTears.Enable is 1.
namespace CoaWakingTears
{
    bool InUse(Player* bot);
    std::vector<CoaWakingTearsRule::Tear> Around(Player* bot);

    void AddScripts();
}

#endif
