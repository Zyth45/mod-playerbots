/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaFightCues.h"

#include "CoaFightCuesRule.h"
#include "CoaTelegraph.h"
#include "Group.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"

#include <cmath>

namespace
{
    namespace Rule = CoaFightCuesRule;

    struct Cue
    {
        enum class Kind : uint8
        {
            None,
            Spread,
            Stack,
            KeepAway
        };
        Kind kind = Kind::None;
        Unit* unit = nullptr;  // whom to join or to leave
        float distance = 0.0f;
        bool moving = false;   // not there yet
    };

    template <class Do>
    void ForEachAlly(Player* bot, Do&& act)
    {
        Group* group = bot->GetGroup();
        if (!group)
            return;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (member && member != bot && member->IsInWorld() && member->FindMap() == bot->FindMap() &&
                member->IsAlive())
                act(member);
        }
    }

    Cue KeepAwayCue(Player* bot, GuidVector const& attackers)
    {
        for (ObjectGuid const& guid : attackers)
        {
            Unit* enemy = ObjectAccessor::GetUnit(*bot, guid);
            if (!enemy || !enemy->IsAlive())
                continue;
            for (Rule::KeepAway const& row : Rule::KEEP_AWAYS)
            {
                if (!enemy->HasAura(row.aura) || !Rule::FindKeepAway(row.aura, enemy->GetEntry()))
                    continue;
                float const distance = bot->GetExactDist2d(enemy);
                // Well clear of it: nothing to hold either.
                if (distance < row.distance + 10.0f)
                    return {Cue::Kind::KeepAway, enemy, row.distance, distance < row.distance};
            }
        }
        return {};
    }

    Cue StackCue(Player* bot)
    {
        for (Rule::Stack const& row : Rule::STACKS)
        {
            if (row.onSelf && !bot->HasAura(row.aura))
                continue;
            Player* nearest = nullptr;
            ForEachAlly(bot, [&](Player* ally)
            {
                if ((row.onSelf || ally->HasAura(row.aura)) &&
                    (!nearest || bot->GetExactDist2d(ally) < bot->GetExactDist2d(nearest)))
                    nearest = ally;
            });
            if (nearest)
                return {Cue::Kind::Stack, nearest, row.distance, bot->GetExactDist2d(nearest) > row.distance};
        }
        return {};
    }

    Cue SpreadCue(Player* bot)
    {
        for (Rule::Spread const& row : Rule::SPREADS)
        {
            if (!bot->HasAura(row.aura))
                continue;
            bool crowded = false;
            ForEachAlly(bot, [&](Player* ally) { crowded |= bot->GetExactDist2d(ally) < row.distance; });
            return {Cue::Kind::Spread, nullptr, row.distance, crowded};
        }
        return {};
    }

    Cue CurrentCue(PlayerbotAI* botAI, Player* bot)
    {
        if (!sPlayerbotAIConfig.coaCombatFightCuesEnable || !bot || !bot->IsAlive() || !bot->IsInCombat() ||
            !bot->GetGroup() || !bot->GetMap()->IsDungeon())
            return {};
        Cue cue = KeepAwayCue(bot, botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get());
        // The other two leave the tank with its boss: walking off would drag it through the group.
        if (cue.kind == Cue::Kind::None && !PlayerbotAI::IsTank(bot))
        {
            cue = SpreadCue(bot);
            if (cue.kind == Cue::Kind::None)
                cue = StackCue(bot);
        }
        return cue;
    }
}

bool CoaFightCuesTrigger::IsActive()
{
    return CurrentCue(botAI, bot).moving;
}

bool CoaFightCuesAction::StepTo(float x, float y)
{
    float const wantedX = x;
    float const wantedY = y;
    float z = bot->GetPositionZ();
    if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                        bot->GetPositionZ(), x, y, z))
        return false;
    if (std::hypot(x - wantedX, y - wantedY) > 1.5f)
        return false;  // a wall in between
    return MoveTo(bot->GetMapId(), x, y, z, false, false, true, false, MovementPriority::MOVEMENT_FORCED);
}

bool CoaFightCuesAction::Execute(Event /*event*/)
{
    Cue const cue = CurrentCue(botAI, bot);
    if (!cue.moving)
        return false;

    float const x = bot->GetPositionX();
    float const y = bot->GetPositionY();
    if (cue.kind == Cue::Kind::Stack)
        return MoveNear(cue.unit, cue.distance * 0.5f, MovementPriority::MOVEMENT_FORCED);

    std::vector<Rule::Spot> others;
    if (cue.kind == Cue::Kind::KeepAway)
        others.push_back({cue.unit->GetPositionX(), cue.unit->GetPositionY()});
    else
        ForEachAlly(bot, [&](Player* ally)
        {
            if (bot->GetExactDist2d(ally) < cue.distance * 3.0f)
                others.push_back({ally->GetPositionX(), ally->GetPositionY()});
        });

    // The first few only: each one costs a collision check.
    uint32 tries = 0;
    for (Rule::Spot const& spot : Rule::SpreadSpots(others, x, y, cue.distance + 0.5f))
    {
        if (++tries > 12)
            break;
        if (StepTo(spot.x, spot.y))
            return true;
    }
    return false;
}

float CoaFightCuesMultiplier::GetValue(Action* action)
{
    if (!action || !sPlayerbotAIConfig.coaCombatFightCuesEnable || !CoaTelegraph::IsApproachMove(action))
        return 1.0f;
    Cue const cue = CurrentCue(botAI, bot);
    return cue.kind == Cue::Kind::KeepAway || cue.kind == Cue::Kind::Spread ? 0.0f : 1.0f;
}

void CoaFightCuesStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    triggers.push_back(new TriggerNode("coa combat fight cues", {NextAction("coa combat fight cues", ACTION_EMERGENCY)}));
}

void CoaFightCuesStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new CoaFightCuesMultiplier(botAI));
}
