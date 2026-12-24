/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_ATALZULTRIGGERS_H
#define PLAYERBOTS_ATALZULTRIGGERS_H

#include "Trigger.h"

class AtalzulAltarToHoldTrigger : public Trigger
{
public:
    AtalzulAltarToHoldTrigger(PlayerbotAI* botAI) : Trigger(botAI, "atalzul altar to hold") {}
    bool IsActive() override;
};

class AtalzulChannelToStopTrigger : public Trigger
{
public:
    AtalzulChannelToStopTrigger(PlayerbotAI* botAI) : Trigger(botAI, "atalzul channel to stop") {}
    bool IsActive() override;
};

class AtalzulVesselOpenTrigger : public Trigger
{
public:
    AtalzulVesselOpenTrigger(PlayerbotAI* botAI) : Trigger(botAI, "atalzul vessel open") {}
    bool IsActive() override;
};

#endif
