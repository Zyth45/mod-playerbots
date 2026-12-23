/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_ATALZULACTIONS_H
#define PLAYERBOTS_ATALZULACTIONS_H

#include "AttackAction.h"
#include "MovementActions.h"

class AtalzulHoldAltarAction : public MovementAction
{
public:
    AtalzulHoldAltarAction(PlayerbotAI* botAI) : MovementAction(botAI, "atalzul hold altar") {}
    bool Execute(Event event) override;
};

class AtalzulStopChannelAction : public Action
{
public:
    AtalzulStopChannelAction(PlayerbotAI* botAI) : Action(botAI, "atalzul stop channel") {}
    bool Execute(Event event) override;
};

class AtalzulBreakVesselAction : public AttackAction
{
public:
    AtalzulBreakVesselAction(PlayerbotAI* botAI) : AttackAction(botAI, "atalzul break vessel") {}
    bool Execute(Event event) override;
};

#endif
