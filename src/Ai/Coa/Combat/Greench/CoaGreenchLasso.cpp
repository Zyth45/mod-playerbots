/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaGreenchLasso.h"

#include "CoaBossMoves.h"
#include "CoaGreenchRule.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "GameObject.h"
#include "Group.h"
#include "Item.h"
#include "Player.h"
#include "Playerbots.h"
#include "WorldPacket.h"
#include "WorldSession.h"

namespace
{
    namespace Rule = CoaGreenchRule;

    // From the core's CoAWinterVeilGreench.h.
    constexpr uint32 ZONE_WINTERSPRING = 618;
    constexpr uint32 NPC_GREENCH = 9426000;
    constexpr uint32 NPC_REINDEER_FIRST = 9426003;  // Metzen, then the three Harnessed Reindeer
    constexpr uint32 NPC_REINDEER_LAST = 9426006;
    constexpr uint32 GO_LASSO_SACK = 9426001;
    constexpr uint32 ITEM_LASSO = 9426000;
    constexpr uint32 SPELL_LASSO = 9426006;
    constexpr uint32 DATA_SWOOPING = 1;
    constexpr uint32 DATA_PHASE = 2;
    constexpr uint32 PHASE_SLEIGH = 2;
    constexpr float SEARCH = 160.0f;

    struct Order
    {
        Rule::Step step = Rule::Step::NONE;
        Creature* reindeer = nullptr;
    };

    // With full bags the sack gives nothing: another bot throws.
    bool CanHoldLasso(Player* member)
    {
        if (member->HasItemCount(ITEM_LASSO, 1))
            return true;
        ItemPosCountVec dest;
        return member->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, ITEM_LASSO, 1) == EQUIP_ERR_OK;
    }

    bool Throws(Player* bot)
    {
        std::vector<Rule::Candidate> candidates;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (!member || !member->IsInWorld() || member->FindMap() != bot->FindMap() || !member->IsAlive() ||
                !GET_PLAYERBOT_AI(member) || PlayerbotAI::IsTank(member) || PlayerbotAI::IsHeal(member) ||
                !bot->IsWithinDist(member, SEARCH) || !CanHoldLasso(member))
                continue;
            candidates.push_back({member->GetGUID().GetRawValue(), PlayerbotAI::IsRanged(member)});
        }
        return Rule::IsThrower(std::move(candidates), bot->GetGUID().GetRawValue());
    }

    Order CurrentOrder(Player* bot)
    {
        if (!sPlayerbotAIConfig.coaCombatGreenchEnable ||
            !bot || !bot->IsAlive() || bot->GetZoneId() != ZONE_WINTERSPRING || !bot->GetGroup())
            return {};
        Creature* greench = bot->FindNearestCreature(NPC_GREENCH, SEARCH);
        if (!greench || !greench->AI() || greench->AI()->GetData(DATA_PHASE) != PHASE_SLEIGH || !Throws(bot))
            return {};

        Creature* nearest = nullptr;
        for (uint32 entry = NPC_REINDEER_FIRST; entry <= NPC_REINDEER_LAST; ++entry)
            if (Creature* reindeer = bot->FindNearestCreature(entry, SEARCH))
                if (!reindeer->HasUnitFlag(UNIT_FLAG_NOT_SELECTABLE) &&
                    (!nearest || bot->GetDistance(reindeer) < bot->GetDistance(nearest)))
                    nearest = reindeer;
        if (!nearest)
            return {};
        return {Rule::Decide(true, true, bot->HasItemCount(ITEM_LASSO, 1), greench->AI()->GetData(DATA_SWOOPING) != 0,
                             bot->GetDistance(nearest)),
                nearest};
    }
}

bool CoaGreenchTrigger::IsActive()
{
    return CurrentOrder(bot).step != Rule::Step::NONE;
}

bool CoaGreenchAction::Execute(Event /*event*/)
{
    Order const order = CurrentOrder(bot);
    switch (order.step)
    {
        case Rule::Step::FETCH:
            return Fetch();
        case Rule::Step::THROW:
            return Throw(order.reindeer);
        case Rule::Step::APPROACH:
        {
            // Under the sleigh: it flies 8 yd above the ground.
            float const x = order.reindeer->GetPositionX();
            float const y = order.reindeer->GetPositionY();
            float const z = bot->GetMapWaterOrGroundLevel(x, y, order.reindeer->GetPositionZ());
            if (z <= INVALID_HEIGHT)
                return false;
            return MoveTo(bot->GetMapId(), x, y, z, false, false, false, false, MovementPriority::MOVEMENT_FORCED);
        }
        default:
            return false;
    }
}

bool CoaGreenchAction::Fetch()
{
    GameObject* sack = bot->FindNearestGameObject(GO_LASSO_SACK, SEARCH);
    if (!sack)
        return false;
    if (!bot->IsWithinDistInMap(sack, INTERACTION_DISTANCE - 1.0f))
        return MoveNear(sack, 2.0f, MovementPriority::MOVEMENT_COMBAT);
    WorldPacket packet(CMSG_GAMEOBJ_USE);
    packet << sack->GetGUID();
    bot->GetSession()->HandleGameObjectUseOpcode(packet);
    if (!bot->HasItemCount(ITEM_LASSO, 1))
        return false;
    CoaBossMoves::Sign(bot, "took a lasso");
    return true;
}

bool CoaGreenchAction::Throw(Unit* reindeer)
{
    Item* lasso = bot->GetItemByEntry(ITEM_LASSO);
    if (!lasso || bot->HasSpellCooldown(SPELL_LASSO))
        return false;
    if (bot->IsNonMeleeSpellCast(false))
        bot->InterruptNonMeleeSpells(false);
    if (!bot->HasInArc(float(M_PI) * 0.5f, reindeer))
        bot->SetFacingToObject(reindeer);

    // Straight through the use packet: "use" first checks the spell on the bot itself, which this one refuses.
    uint8 const castCount = 1;
    uint32 const glyphIndex = 0;
    uint8 const castFlags = 0;
    WorldPacket packet(CMSG_USE_ITEM);
    packet << lasso->GetBagSlot() << lasso->GetSlot() << castCount << SPELL_LASSO << lasso->GetGUID() << glyphIndex
           << castFlags << uint32(TARGET_FLAG_UNIT) << reindeer->GetGUID().WriteAsPacked();
    bot->GetSession()->HandleUseItemOpcode(packet);
    CoaBossMoves::Sign(bot, "throws the lasso at a reindeer");
    return true;
}

void CoaGreenchStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    triggers.push_back(new TriggerNode("coa combat greench", {NextAction("coa combat greench", ACTION_EMERGENCY - 2.0f)}));
}
