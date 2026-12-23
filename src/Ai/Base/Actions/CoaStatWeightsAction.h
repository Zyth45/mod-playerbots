/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COASTATWEIGHTSACTION_H
#define PLAYERBOTS_COASTATWEIGHTSACTION_H

#include "Action.h"

class PlayerbotAI;

// The chat command "weights" of an alt, from its own player (CoaStatWeights).
class CoaStatWeightsAction : public Action
{
public:
    CoaStatWeightsAction(PlayerbotAI* botAI) : Action(botAI, "weights") {}

    bool Execute(Event event) override;

private:
    void Show();
};

#endif
