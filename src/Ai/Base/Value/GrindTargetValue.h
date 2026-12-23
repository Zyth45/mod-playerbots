/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_GRINDTARGETVALUE_H
#define PLAYERBOTS_GRINDTARGETVALUE_H

#include "TargetValue.h"

class PlayerbotAI;
class Unit;

class GrindTargetValue : public TargetValue
{
public:
    GrindTargetValue(PlayerbotAI* botAI, std::string const name = "grind target") : TargetValue(botAI, name) {}

    Unit* Get() override;
    void Reset() override;
    Unit* Calculate() override;

private:
    // Several triggers read the grind target per tick: keep one result per reaction cycle.
    ObjectGuid cachedTargetGuid;
    uint32 lastTargetCheckTime = 0;
    bool targetCacheInitialized = false;

    uint32 GetTargetingPlayerCount(Unit* unit);
    // targeted: set when a unit was left out because more than assistCount members of the group are on it.
    Unit* FindTargetForGrinding(GuidVector const& targets, uint32 assistCount, bool& targeted);
    bool needForQuest(Unit* target);
};

#endif
