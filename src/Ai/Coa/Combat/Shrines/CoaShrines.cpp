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
        if (!sPlayerbotAIConfig.coaCombatWorldBossShrinesEnable || !bot)
            return nullptr;
        Player* master = botAI->GetMaster();
        if (!master || master == bot)
            return nullptr;
        CoaShrinesRule::Follower follower;
        follower.ready = bot->IsAlive() && !bot->IsInCombat() && !bot->IsBeingTeleported();
        follower.ownCharacter = IsSelfBot(bot);
        follower.toldToStay = botAI->HasStrategy("stay", BOT_STATE_NON_COMBAT);
        CoaShrinesRule::Leader leader;
        leader.player = IsRealPlayer(master);
        leader.arrived = master->IsInWorld() && !master->IsBeingTeleported();
        leader.sameGroup = bot->GetGroup() && bot->GetGroup()->IsMember(master->GetGUID());
        if (!CoaShrinesRule::Follows(follower, leader))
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
    if (!shrine || !CoaShrinesRule::MayTouch(tries, shrine->GetEntry(), getMSTime()))
        return false;
    if (!shrine->IsWithinDistInMap(bot, shrine->GetInteractionDistance()))
        return MoveNear(shrine, INTERACTION_DISTANCE - 1.0f, MovementPriority::MOVEMENT_COMBAT);

    ObjectGuid const guid = shrine->GetGUID();
    uint32 const from = bot->GetMapId();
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
    CoaBossMoves::Sign(bot, "touches the shrine after its player");
    // Taken in, the bot is on its way at once.
    if (!bot->IsBeingTeleported() && bot->GetMapId() == from && CoaShrinesRule::Refused(tries, getMSTime()))
        CoaBossMoves::Sign(bot, "gives the shrine up: it does not let the bot in");
    return true;
}

void CoaShrinesStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    triggers.push_back(new TriggerNode("coa combat shrines", {NextAction("coa combat shrines", ACTION_HIGH)}));
}
