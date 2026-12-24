/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaFightCues.h"

#include "CoaBossMoves.h"
#include "CoaFightCuesRule.h"
#include "CoaTelegraph.h"
#include "CoaWorldBosses.h"
#include "GenericSpellActions.h"
#include "Group.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "Timer.h"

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
        bool holds = true;     // it stays there; a lasting mark lets it go on with its fight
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
            {
                bool const moving = bot->GetExactDist2d(nearest) > row.distance;
                // The melee keep up with the boss together: held in place, they would only stop striking.
                bool const holds = moving || !row.onSelf || !PlayerbotAI::IsMelee(bot);
                return {Cue::Kind::Stack, nearest, row.distance, moving, holds};
            }
        }
        return {};
    }

    bool Bears(Player* player, Rule::Spread const& row)
    {
        return player->HasAura(row.aura) &&
               Rule::Due(row, player->getPowerType() == POWER_MANA, player->GetPower(POWER_MANA));
    }

    Cue SpreadCue(Player* bot)
    {
        bool const ranged = PlayerbotAI::IsRanged(bot) || PlayerbotAI::IsHeal(bot);
        for (Rule::Spread const& row : Rule::SPREADS)
        {
            if (!Bears(bot, row) || !Rule::BearerLeaves(row, false, ranged))
                continue;
            bool crowded = false;
            ForEachAlly(bot, [&](Player* ally) { crowded |= bot->GetExactDist2d(ally) < row.distance; });
            return {Cue::Kind::Spread, nullptr, row.distance, crowded, !row.lasting};
        }
        return {};
    }

    // A bearer that stays where it is, the tank or a player: the bots leave it.
    Cue LeaveBearerCue(Player* bot)
    {
        for (Rule::Spread const& row : Rule::SPREADS)
        {
            Player* nearest = nullptr;
            ForEachAlly(bot, [&](Player* ally)
            {
                if (Rule::GroupLeaves(row, PlayerbotAI::IsTank(ally) || IsRealPlayer(ally)) && Bears(ally, row) &&
                    (!nearest || bot->GetExactDist2d(ally) < bot->GetExactDist2d(nearest)))
                    nearest = ally;
            });
            float const distance = nearest ? bot->GetExactDist2d(nearest) : 0.0f;
            if (nearest && distance < row.distance + 10.0f)
                return {Cue::Kind::KeepAway, nearest, row.distance, distance < row.distance};
        }
        return {};
    }

    Cue CurrentCue(PlayerbotAI* botAI, Player* bot)
    {
        if (!sPlayerbotAIConfig.coaCombatFightCuesEnable || !bot || !bot->IsAlive() || !bot->IsInCombat() ||
            !bot->GetGroup() ||
            // Emeriss and the other dragons are met by a raid in the open world.
            !(bot->GetMap()->IsDungeon() || bot->GetGroup()->isRaidGroup()) || CoaWorldBosses::OffHere(bot))
            return {};
        Cue cue = KeepAwayCue(bot, botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get());
        // The other two leave the tank with its boss: walking off would drag it through the group.
        if (cue.kind == Cue::Kind::None && !PlayerbotAI::IsTank(bot))
        {
            cue = SpreadCue(bot);
            if (cue.kind == Cue::Kind::None)
                cue = LeaveBearerCue(bot);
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

bool CoaFightCuesAction::Execute(Event /*event*/)
{
    Cue const cue = CurrentCue(botAI, bot);
    // On its way already, or no way out a moment ago.
    if (!cue.moving || IsWaitingForLastMove(MovementPriority::MOVEMENT_FORCED) ||
        (nextSearchMs && int32(getMSTime() - nextSearchMs) < 0))
        return false;

    float const x = bot->GetPositionX();
    float const y = bot->GetPositionY();
    std::vector<Rule::Spot> others;
    if (cue.kind == Cue::Kind::KeepAway)
        others.push_back({cue.unit->GetPositionX(), cue.unit->GetPositionY()});
    else if (cue.kind == Cue::Kind::Spread)
        ForEachAlly(bot, [&](Player* ally)
        {
            if (bot->GetExactDist2d(ally) < cue.distance * 3.0f)
                others.push_back({ally->GetPositionX(), ally->GetPositionY()});
        });

    std::vector<Rule::Spot> const spots =
        cue.kind == Cue::Kind::Stack
            ? Rule::StackSpots(cue.unit->GetPositionX(), cue.unit->GetPositionY(), x, y, cue.distance * 0.5f)
            : Rule::SpreadSpots(others, x, y, cue.distance + 0.5f);
    // A forced move skips the two guards of MoveTo: no pack pulled on the way out of a blast, no walk into a pool.
    std::vector<CoaGround> const ground = CoaHostileGround(bot, true);
    bool const burning = CoaInGround(ground, x, y, 0.0f);
    for (Rule::Spot const& spot : spots)
    {
        if (CoaInGround(ground, spot.x, spot.y) ||
            (!burning && CoaSegmentCrossesGround(ground, x, y, spot.x, spot.y)))
            continue;
        float z = bot->GetPositionZ();
        if (!CoaBossMoves::WalksTo(bot, spot.x, spot.y, z) || IsBodyPullRisk(spot.x, spot.y, z, true) ||
            !MoveTo(bot->GetMapId(), spot.x, spot.y, z, false, false, true, false, MovementPriority::MOVEMENT_FORCED))
            continue;
        if (cue.kind == Cue::Kind::Stack)
            CoaBossMoves::Sign(bot, "joins " + cue.unit->GetName());
        else if (cue.kind == Cue::Kind::KeepAway)
            CoaBossMoves::Sign(bot, "keeps away from " + cue.unit->GetName());
        else
            CoaBossMoves::Sign(bot, "takes its mark away from the group");
        return true;
    }
    nextSearchMs = getMSTime() + 1000;
    CoaBossMoves::Sign(bot, "finds no way out");
    return false;
}

float CoaFightCuesMultiplier::GetValue(Action* action)
{
    if (!action || !sPlayerbotAIConfig.coaCombatFightCuesEnable)
        return 1.0f;
    bool const approach = CoaTelegraph::IsApproachMove(action);
    if (!approach && !dynamic_cast<CastSpellAction*>(action) && action->getName().rfind("coa ", 0) != 0)
        return 1.0f;
    Cue const cue = CurrentCue(botAI, bot);
    if (cue.kind == Cue::Kind::None || !cue.holds)
        return 1.0f;
    CoaBossMoves::HoldPlace(botAI);  // a charge would bring it back as well
    return approach ? 0.0f : 1.0f;
}

void CoaFightCuesStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    triggers.push_back(new TriggerNode("coa combat fight cues", {NextAction("coa combat fight cues", ACTION_EMERGENCY)}));
}

void CoaFightCuesStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new CoaFightCuesMultiplier(botAI));
}
