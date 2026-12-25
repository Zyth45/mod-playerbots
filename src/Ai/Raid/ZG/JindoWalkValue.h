/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_JINDOWALKVALUE_H
#define PLAYERBOTS_JINDOWALKVALUE_H

#include "JindoTotemRule.h"
#include "Value.h"

// "jindo walk": the bot's walk to a Shade or a totem of Jin'do's out of its sight, shared by the trigger, the action
// and the combat regroup.
class JindoWalkValue : public ManualSetValue<ZulGurubHelpers::JindoWalk&>
{
public:
    JindoWalkValue(PlayerbotAI* botAI) : ManualSetValue<ZulGurubHelpers::JindoWalk&>(botAI, data, "jindo walk") {}

    void Reset() override { data = ZulGurubHelpers::JindoWalk(); }

private:
    ZulGurubHelpers::JindoWalk data;
};

#endif
