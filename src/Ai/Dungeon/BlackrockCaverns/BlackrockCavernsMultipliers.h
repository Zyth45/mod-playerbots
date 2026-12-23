/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_BLACKROCKCAVERNSMULTIPLIERS_H
#define PLAYERBOTS_BLACKROCKCAVERNSMULTIPLIERS_H

#include "Multiplier.h"

class BlackrockCavernsOrderMultiplier : public Multiplier
{
public:
    BlackrockCavernsOrderMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "blackrock caverns order") {}
    float GetValue(Action* action) override;
};

#endif
