/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */
#include "CoaShrines.h"

#include "CoaBossMoves.h"
#include "CoaShrinesRule.h"
#include "GameObject.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "Timer.h"
#include "WorldPacket.h"
#include "WorldSession.h"

namespace
{
    constexpr float SEARCH = 80.0f;

    GameObject* Shrine(PlayerbotAI* botAI, Player* bot)
    {
        if (!sPlayerbotAIConfig.coaCombatWorldBossShrinesEnable || !bot || !bot->IsAlive() || bot->IsInCombat() ||
            bot->IsBeingTeleported() || !bot->GetGroup() || IsSelfBot(bot) ||
            botAI->HasStrategy("stay", BOT_STATE_NON_COMBAT))
            return nullptr;
        Player* master = botAI->GetMaster();
        if (!master || master == bot || !master->IsInWorld() || master->IsBeingTeleported() || !IsRealPlayer(master) ||
            !bot->GetGroup()->IsMember(master->GetGUID()))
            return nullptr;
        uint32 const entry = CoaShrinesRule::ShrineTo(bot->GetMapId(), master->GetMapId());
        return entry ? bot->FindNearestGameObject(entry, SEARCH) : nullptr;
    }
}

bool CoaShrinesTrigger::IsActive()
{
    return Shrine(botAI, bot) != nullptr;
}

bool CoaShrinesAction::Execute(Event /*event*/)
{
    GameObject* shrine = Shrine(botAI, bot);
    if (!shrine || (nextTouchMs && int32(getMSTime() - nextTouchMs) < 0))
        return false;
    if (!shrine->IsWithinDistInMap(bot, shrine->GetInteractionDistance()))
        return MoveNear(shrine, INTERACTION_DISTANCE - 1.0f, MovementPriority::MOVEMENT_COMBAT);

    ObjectGuid const guid = shrine->GetGUID();
    bot->PlayerTalkClass->ClearMenus();
    WorldPacket use(CMSG_GAMEOBJ_USE);
    use << guid;
    bot->GetSession()->HandleGameObjectUseOpcode(use);
    // The shrine of the boss' map takes the bot out at once; the other one asks first, "Challenge" on top.
    GossipMenu& menu = bot->PlayerTalkClass->GetGossipMenu();
    if (!bot->IsBeingTeleported() && menu.GetItem(0) && menu.GetSenderGUID() == guid)
    {
        WorldPacket select(CMSG_GOSSIP_SELECT_OPTION);
        select << guid << uint32(menu.GetMenuId()) << uint32(0) << std::string();
        bot->GetSession()->HandleGossipSelectOptionOpcode(select);
    }
    nextTouchMs = getMSTime() + 10000;
    CoaBossMoves::Sign(bot, "touches the shrine after its player");
    return true;
}

void CoaShrinesStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    triggers.push_back(new TriggerNode("coa combat shrines", {NextAction("coa combat shrines", ACTION_HIGH)}));
}
