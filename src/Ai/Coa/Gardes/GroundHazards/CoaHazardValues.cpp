/*
 * Copyright (C) 2026+ Jared Wright and contributors
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU Affero
 * General Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version. This program is distributed WITHOUT ANY WARRANTY; see <https://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "CoaHazardValues.h"

#include "CoaGroupTank.h"

#include "CellImpl.h"
#include "CoaHazardRegistry.h"
#include "CoaManastormZones.h"
#include "CoaManastormZonesRule.h"
#include "DynamicObject.h"
#include "GameObject.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"

namespace
{
    // A row of the boss pools counts only with its switch on.
    bool InUse(uint32 mapId, uint32 id)
    {
        return sPlayerbotAIConfig.coaCombatBossPoolsEnable || !CoaHazardRegistry::IsBossPool(mapId, id);
    }

    bool Registered(Unit const* u, bool manastorm)
    {
        if (CoaHazardRegistry::Find(u->GetMapId(), u->GetEntry()))
            return InUse(u->GetMapId(), u->GetEntry());
        return manastorm && CoaManastormZonesRule::Find(u->GetEntry());
    }

    float HazardRange() { return sPlayerbotAIConfig.sightDistance; }

    struct RegisteredHazardInRangeCheck
    {
        RegisteredHazardInRangeCheck(WorldObject const* source, float range, bool manastorm)
            : _source(source), _range(range), _manastorm(manastorm)
        {
        }

        bool operator()(Unit* u) const
        {
            return u && u->IsCreature() && Registered(u, _manastorm) && u->IsAlive() &&
                   _source->IsWithinDistInMap(u, _range);
        }

        WorldObject const* _source;
        float _range;
        bool _manastorm;
    };

    struct AnyDynamicObjectInRangeCheck
    {
        AnyDynamicObjectInRangeCheck(WorldObject const* source, float range) : _source(source), _range(range) {}

        bool operator()(WorldObject* obj) const
        {
            return obj && _source->IsWithinDist(obj, _range, /*is3D*/ false, /*incOwnRadius*/ false,
                                                /*incTargetRadius*/ false);
        }

        WorldObject const* _source;
        float _range;
    };
}

CoaHazardsValue::CoaHazardsValue(PlayerbotAI* botAI)
    : NearestUnitsValue(botAI, CoaHazardKey::Hazards, HazardRange(), /*ignoreLos*/ true, 500)
{
}

void CoaHazardsValue::FindUnits(std::list<Unit*>& targets)
{
    bool const manastorm = CoaManastormZones::InUse(bot);
    if (!manastorm && !CoaHazardRegistry::HasEmitters(bot->GetMapId(), sPlayerbotAIConfig.coaCombatBossPoolsEnable))
        return;

    RegisteredHazardInRangeCheck check(bot, range, manastorm);
    Acore::UnitListSearcher<RegisteredHazardInRangeCheck> searcher(bot, targets, check);
    Cell::VisitObjects(bot, searcher, range);
}

bool CoaHazardsValue::AcceptUnit(Unit* unit)
{
    return unit && unit->IsCreature() && Registered(unit, CoaManastormZones::InUse(bot));
}

CoaGroundHazardsValue::CoaGroundHazardsValue(PlayerbotAI* botAI)
    : ObjectGuidListCalculatedValue(botAI, CoaHazardKey::GroundHazards, 500), range(HazardRange())
{
}

GuidVector CoaGroundHazardsValue::Calculate()
{
    GuidVector results;
    if (!CoaGroupTank::GuardScope(bot) ||
        !CoaHazardRegistry::HasGroundHazards(bot->GetMapId(), sPlayerbotAIConfig.coaCombatBossPoolsEnable))
        return results;

    std::list<WorldObject*> found;
    AnyDynamicObjectInRangeCheck check(bot, range);
    Acore::WorldObjectListSearcher<AnyDynamicObjectInRangeCheck> searcher(bot, found, check,
                                                                          GRID_MAP_TYPE_MASK_DYNAMICOBJECT);
    Cell::VisitObjects(bot, searcher, range);

    for (WorldObject* obj : found)
    {
        if (!obj || !obj->IsDynamicObject())
            continue;

        DynamicObject* dynObj = obj->ToDynObject();
        if (!dynObj || !CoaHazardRegistry::FindGround(bot->GetMapId(), dynObj->GetSpellId()) ||
            !InUse(bot->GetMapId(), dynObj->GetSpellId()))
            continue;

        if (bot->GetMap()->GetDifficulty() == DUNGEON_DIFFICULTY_NORMAL &&
            CoaHazardRegistry::SparesNormal(bot->GetMapId(), dynObj->GetSpellId()))
            continue;

        results.push_back(dynObj->GetGUID());
    }

    return results;
}

CoaTrapHazardsValue::CoaTrapHazardsValue(PlayerbotAI* botAI)
    : ObjectGuidListCalculatedValue(botAI, CoaHazardKey::TrapHazards, 500), range(HazardRange())
{
}

GuidVector CoaTrapHazardsValue::Calculate()
{
    GuidVector results;
    if (!CoaGroupTank::GuardScope(bot))
        return results;

    std::vector<uint32> const entries = CoaHazardRegistry::TrapEntries(bot->GetMapId());
    if (entries.empty())
        return results;

    std::list<GameObject*> found;
    bot->GetGameObjectListWithEntryInGrid(found, entries, range);

    for (GameObject* go : found)
    {
        if (!go || !go->IsInWorld() || !CoaHazardRegistry::FindTrap(go->GetMapId(), go->GetEntry()))
            continue;
        results.push_back(go->GetGUID());
    }

    return results;
}
