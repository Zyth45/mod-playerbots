/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_SCHOLOTRIGGERS_H
#define PLAYERBOTS_SCHOLOTRIGGERS_H

#include "DungeonBossHelpers.h"
#include "GenericTriggers.h"
#include "ScholoFrontalCones.h"
#include "Trigger.h"

// Scholomance (map 289).
class ScholoFrontalConeTrigger : public Trigger
{
public:
    ScholoFrontalConeTrigger(PlayerbotAI* ai) : Trigger(ai, "scholo frontal cone") {}
    bool IsActive() override;
};

#endif
