/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaManastormZones.h"

#include "CoaHazardValues.h"
#include "CoaManastormZonesRule.h"
#include "ObjectAccessor.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"

bool CoaManastormZones::InUse(Player const* bot)
{
    if (!sPlayerbotAIConfig.coaCombatManastormEnable || !bot)
        return false;
    Map const* map = bot->FindMap();
    return map && map->IsScriptedPrivateInstance();
}

std::vector<CoaManastormZones::Spot> CoaManastormZones::Around(Player* bot)
{
    std::vector<Spot> spots;
    if (!InUse(bot))
        return spots;
    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    AiObjectContext* context = botAI ? botAI->GetAiObjectContext() : nullptr;
    if (!context)
        return spots;

    bool const usesMana = bot->getPowerType() == POWER_MANA;
    for (ObjectGuid const guid : context->GetValue<GuidVector>(CoaHazardKey::Hazards)->Get())
    {
        Unit* marker = ObjectAccessor::GetUnit(*bot, guid);
        if (!marker || !marker->IsAlive())
            continue;
        CoaManastormZonesRule::Zone const* zone = CoaManastormZonesRule::Find(marker->GetEntry());
        if (zone && CoaManastormZonesRule::Concerns(*zone, usesMana))
            spots.push_back({marker->GetPositionX(), marker->GetPositionY(), marker->GetPositionZ(), zone->hit});
    }
    return spots;
}
