/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "LfgActions.h"
#include "CoaLfgRules.h"
#include "CoaLfgGearRules.h"
#include "CoaWorldLfgLevelRules.h"
#include "AiFactory.h"
#include "ItemVisitors.h"
#include "LFGMgr.h"
#include "ObjectMgr.h"
#include "Opcodes.h"
#include "Playerbots.h"
#include "RandomPlayerbotMgr.h"
#include "World.h"
#include "WorldPacket.h"
#include "CoaSpecialization.h"
#include "CoaWildcard.h"
#include "CoaReborn.h"
#include "AscensionSpecialization.h"

using namespace lfg;

bool LfgJoinAction::Execute(Event /*event*/) { return JoinLFG(); }

uint32 LfgJoinAction::CoaWornPieces(Player* bot)
{
    uint32 worn = 0;
    for (uint8 slot : {EQUIPMENT_SLOT_HEAD, EQUIPMENT_SLOT_SHOULDERS, EQUIPMENT_SLOT_CHEST, EQUIPMENT_SLOT_WAIST,
                       EQUIPMENT_SLOT_LEGS, EQUIPMENT_SLOT_FEET, EQUIPMENT_SLOT_WRISTS, EQUIPMENT_SLOT_HANDS,
                       EQUIPMENT_SLOT_BACK, EQUIPMENT_SLOT_MAINHAND})
        if (bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            ++worn;
    return worn;
}

uint32 LfgJoinAction::GetRoles()
{
    // Conquest of Azeroth classes have no talent tabs: their role comes from the specialization.
    if (IsCoaBot(bot))
    {
        switch (GetCoaRole(bot))
        {
            case CoaRole::Tank: return PLAYER_ROLE_TANK;
            case CoaRole::Heal: return PLAYER_ROLE_HEALER;
            default:            return PLAYER_ROLE_DAMAGE;
        }
    }

    // A Warcraft Reborn character's role is its build's tree, not stock talents it does not have.
    if (IsRebornBot(bot))
    {
        switch (GetWcrRole(bot))
        {
            case CoaRole::Tank: return PLAYER_ROLE_TANK;
            case CoaRole::Heal: return PLAYER_ROLE_HEALER;
            default:            return PLAYER_ROLE_DAMAGE;
        }
    }

    if (!RandomPlayerbotMgr::instance().IsRandomBot(bot))
    {
        if (botAI->IsTank(bot))
            return PLAYER_ROLE_TANK;
        if (botAI->IsHeal(bot))
            return PLAYER_ROLE_HEALER;
        else
            return PLAYER_ROLE_DAMAGE;
    }

    uint8 spec = AiFactory::GetPlayerSpecTab(bot);
    switch (bot->getClass())
    {
        case CLASS_DRUID:
            if (spec == 2)
                return PLAYER_ROLE_HEALER;
            else if (spec == 1 && bot->HasAura(16931) /* thick hide */)
                return PLAYER_ROLE_TANK;
            else
                return PLAYER_ROLE_DAMAGE;
            break;
        case CLASS_PALADIN:
            if (spec == 1)
                return PLAYER_ROLE_TANK;
            else if (!spec)
                return PLAYER_ROLE_HEALER;
            else
                return PLAYER_ROLE_DAMAGE;
            break;
        case CLASS_PRIEST:
            if (spec != 2)
                return PLAYER_ROLE_HEALER;
            else
                return PLAYER_ROLE_DAMAGE;
            break;
        case CLASS_SHAMAN:
            if (spec == 2)
                return PLAYER_ROLE_HEALER;
            else
                return PLAYER_ROLE_DAMAGE;
            break;
        case CLASS_WARRIOR:
            if (spec == 2)
                return PLAYER_ROLE_TANK;
            else
                return PLAYER_ROLE_DAMAGE;
            break;
        case CLASS_DEATH_KNIGHT:
            if (spec == 0)
                return PLAYER_ROLE_TANK;
            else
                return PLAYER_ROLE_DAMAGE;
            break;

        default:
            return PLAYER_ROLE_DAMAGE;
            break;
    }

    return PLAYER_ROLE_DAMAGE;
}

bool LfgJoinAction::JoinLFG()
{
    // check if already in lfg
    LfgState state = sLFGMgr->GetState(bot->GetGUID());
    if (state != LFG_STATE_NONE)
        return false;

    /*ItemCountByQuality visitor;
    IterateItems(&visitor, ITERATE_ITEMS_IN_EQUIP);
    bool random = urand(0, 100) < 20;
    bool heroic = urand(0, 100) < 50 &&
                  (visitor.count[ITEM_QUALITY_EPIC] >= 3 || visitor.count[ITEM_QUALITY_RARE] >= 10) &&
                  bot->GetLevel() >= 70;
    bool rbotAId = !heroic && (urand(0, 100) < 50 && visitor.count[ITEM_QUALITY_EPIC] >= 5 &&
                               (bot->GetLevel() == 60 || bot->GetLevel() == 70 || bot->GetLevel() == 80));*/

    LfgDungeonSet list;
    std::vector<uint32> selected;

    std::vector<uint32> dungeons = RandomPlayerbotMgr::instance().LfgDungeons[bot->GetTeamId()];
    if (!dungeons.size())
        return false;

    // A tank kept to normal dungeons (AiPlayerbot.CoaTankNormalDungeonOnly) queues for no heroic and no raid.
    bool const normalOnly = IsCoaBot(bot) && CoaTankNormalDungeonOnly(bot);

    for (std::vector<uint32>::iterator i = dungeons.begin(); i != dungeons.end(); ++i)
    {
        LFGDungeonEntry const* dungeon = sLFGDungeonStore.LookupEntry(*i);
        if (!dungeon || (dungeon->TypeID != LFG_TYPE_RANDOM && dungeon->TypeID != LFG_TYPE_DUNGEON &&
                         dungeon->TypeID != LFG_TYPE_HEROIC && dungeon->TypeID != LFG_TYPE_RAID))
            continue;
        if (normalOnly && (dungeon->TypeID == LFG_TYPE_RAID || dungeon->TypeID == LFG_TYPE_HEROIC ||
                           dungeon->Difficulty != DUNGEON_DIFFICULTY_NORMAL))
            continue;

        auto const& botLevel = bot->GetLevel();

        // The highest level as the core holds it: it raises the one of a client whose Classic dungeons end at 59.
        LFGDungeonData const* held = sLFGMgr->GetLFGDungeon(dungeon->ID);
        uint32 const maxLevel = held ? held->maxlevel : dungeon->MaxLevel;
        if (!CoaWorldLfgLevelRules::BotLevelFits(
                botLevel, dungeon->MinLevel, maxLevel, dungeon->TypeID == LFG_TYPE_DUNGEON,
                RandomPlayerbotMgr::instance().NearLfgPlayerLevels(bot->GetTeamId(), dungeon->ID, botLevel)))
            continue;

        // The finder range comes from the DBC, the entrance checks dungeon_access_template: a bot below
        // that level was offered, could never zone in, and kept being revived and sent back.
        if (dungeon->TypeID != LFG_TYPE_RANDOM)
            if (DungeonProgressionRequirements const* access =
                    sObjectMgr->GetAccessRequirement(dungeon->MapID, Difficulty(dungeon->Difficulty)))
                if ((access->levelMin && botLevel < access->levelMin) || (access->levelMax && botLevel > access->levelMax))
                    continue;

        selected.push_back(dungeon->ID);
    }

    if (!selected.size())
        return false;

    // The core refuses a join that holds more than one random dungeon or mixes raids with dungeons:
    // queue for one random dungeon alone, else the specific dungeons, else the raids.
    std::vector<uint32> randoms, instances, raids;
    for (uint32 id : selected)
    {
        LFGDungeonEntry const* entry = sLFGDungeonStore.LookupEntry(id);
        if (entry->TypeID == LFG_TYPE_RANDOM)
            randoms.push_back(id);
        else if (entry->TypeID == LFG_TYPE_RAID)
            raids.push_back(id);
        else
            instances.push_back(id);
    }

    if (!randoms.empty() && (instances.empty() || urand(0, 1)))
        list.insert(randoms[urand(0, randoms.size() - 1)]);
    else if (!instances.empty())
        list.insert(instances.begin(), instances.end());
    else
        list.insert(raids.begin(), raids.end());

    if (list.empty())
        return false;

    uint32 roleMask = GetRoles();

    // A random bot too poorly geared for its level does not take the tank or healer seat on its own
    // (AiPlayerbot.CoaLfgRoleMinGear): it queues as a damage dealer.
    if ((roleMask & (PLAYER_ROLE_TANK | PLAYER_ROLE_HEALER)) && RandomPlayerbotMgr::instance().IsRandomBot(bot))
    {
        uint32 const worn = CoaWornPieces(bot);
        if (!CoaLfgGearRules::MayTankOrHeal(bot->GetLevel(), worn, sPlayerbotAIConfig.coaLfgRoleMinGear))
        {
            LOG_INFO("playerbots", "Bot {} {}:{} <{}>: wears {} of {} pieces, queues LFG as DPS instead of {}",
                     bot->GetGUID().ToString().c_str(), bot->GetTeamId() == TEAM_ALLIANCE ? "A" : "H", bot->GetLevel(),
                     bot->GetName().c_str(), worn, CoaLfgGearRules::COUNTED_PIECES,
                     (roleMask & PLAYER_ROLE_TANK) ? "tank" : "healer");
            roleMask = PLAYER_ROLE_DAMAGE;
        }
    }

    // While a queued player still lacks a tank or a healer, damage dealers mostly stay out so the
    // tanks and healers get the seats; a few still come to fill the damage slots. Not on a Wildcard
    // realm: there players waited for damage dealers with tanks and healers plentiful.
    if (roleMask == PLAYER_ROLE_DAMAGE && !IsWildcardRealm() && RandomPlayerbotMgr::instance().IsRandomBot(bot) &&
        RandomPlayerbotMgr::instance().LfgNeedTankOrHeal[bot->GetTeamId()] && urand(0, 99) >= 20)
        return false;

    bool many = list.size() > 1;
    LFGDungeonEntry const* dungeon = sLFGDungeonStore.LookupEntry(*list.begin());

    // check role for console msg
    std::string _roles = "multiple roles";
    if (roleMask & PLAYER_ROLE_TANK)
        _roles = "TANK";

    if (roleMask & PLAYER_ROLE_HEALER)
        _roles = "HEAL";

    if (roleMask & PLAYER_ROLE_DAMAGE)
        _roles = "DPS";

    LOG_INFO("playerbots", "Bot {} {}:{} <{}>: queues LFG, Dungeon as {} ({})", bot->GetGUID().ToString().c_str(),
             bot->GetTeamId() == TEAM_ALLIANCE ? "A" : "H", bot->GetLevel(), bot->GetName().c_str(), _roles,
             many ? "several dungeons" : dungeon->Name[0]);

    // Set RbotAId Browser comment
    std::string const _gs = std::to_string(botAI->GetEquipGearScore(bot/*, false, false*/));

    // JoinLfg is not threadsafe, so make packet and queue into session
    // sLFGMgr->JoinLfg(bot, roleMask, list, _gs);

    WorldPacket* data = new WorldPacket(CMSG_LFG_JOIN);
    *data << (uint32)roleMask;
    *data << (bool)false;
    *data << (bool)false;
    // Slots
    *data << (uint8)(list.size());
    for (uint32 dungeon : list)
        *data << (uint32)dungeon;
    // Needs
    *data << (uint8)3 << (uint8)0 << (uint8)0 << (uint8)0;
    *data << _gs;
    bot->GetSession()->QueuePacket(data);

    return true;
}

bool LfgRoleCheckAction::Execute(Event /*event*/)
{
    if (bot->GetGroup())
    {
        uint32 newRoles = GetRoles();
        // if (currentRoles == newRoles)
        //     return false;

        WorldPacket* packet = new WorldPacket(CMSG_LFG_SET_ROLES);
        *packet << (uint8)newRoles;
        bot->GetSession()->QueuePacket(packet);
        // sLFGMgr->SetRoles(bot->GetGUID(), newRoles);
        // sLFGMgr->UpdateRoleCheck(group->GetGUID(), bot->GetGUID(), newRoles);

        LOG_INFO("playerbots", "Bot {} {}:{} <{}>: LFG roles checked", bot->GetGUID().ToString().c_str(),
                 bot->GetTeamId() == TEAM_ALLIANCE ? "A" : "H", bot->GetLevel(), bot->GetName().c_str());

        return true;
    }

    return false;
}

bool LfgAcceptAction::Execute(Event event)
{
    uint32 id = AI_VALUE(uint32, "lfg proposal");

    if (!event.getPacket().empty())
    {
        WorldPacket p(event.getPacket());
        uint32 dungeonId;
        uint8 state;
        uint32 packetId;
        p >> dungeonId >> state >> packetId;

        // The proposal ended (failed or done): forget it.
        if (state != lfg::LFG_PROPOSAL_INITIATING)
        {
            if (packetId && (packetId == id || packetId == pendingProposalId))
                ForgetProposal();
            return false;
        }
        if (packetId)
            id = packetId;
    }

    if (!id)
        return false;

    uint32 const now = getMSTime();
    if (id != pendingProposalId)
    {
        pendingProposalId = id;
        pendingSinceMs = now;
    }
    uint32 const waited = getMSTimeDiff(pendingSinceMs, now);
    uint32 const proposalMs = uint32(lfg::LFG_TIME_PROPOSAL) * IN_MILLISECONDS;
    if (CoaLfgProposalExpired(waited, proposalMs))
    {
        ForgetProposal();
        return false;
    }

    // Never decline: a decline cancels the dungeon for the whole group.
    CoaLfgProposalAnswer const answer =
        CoaLfgProposalDecision(IsRealPlayer(bot) || IsSelfBot(bot), bot->InBattleground() || bot->InArena(),
                               bot->IsInCombat(), bot->isDead(), waited, proposalMs);
    if (answer != CoaLfgProposalAnswer::Accept)
    {
        // Kept so that "lfg proposal active" brings the bot back here.
        botAI->GetAiObjectContext()->GetValue<uint32>("lfg proposal")->Set(id);
        return false;
    }

    ForgetProposal();
    // Accepted at the deadline while still fighting or dead: leave its unit states alone.
    if (!bot->IsInCombat() && bot->IsAlive())
        bot->ClearUnitState(UNIT_STATE_ALL_STATE);

    WorldPacket* packet = new WorldPacket(CMSG_LFG_PROPOSAL_RESULT);
    *packet << id << true;
    bot->GetSession()->QueuePacket(packet);

    if (RandomPlayerbotMgr::instance().IsRandomBot(bot) && !bot->GetGroup())
    {
        RandomPlayerbotMgr::instance().Refresh(bot);
        botAI->ResetStrategies();
    }

    botAI->Reset();
    return true;
}

void LfgAcceptAction::ForgetProposal()
{
    botAI->GetAiObjectContext()->GetValue<uint32>("lfg proposal")->Set(0);
    pendingProposalId = 0;
    pendingSinceMs = 0;
}


bool LfgLeaveAction::Execute(Event /*event*/)
{
    // Don't leave if lfg strategy enabled
    // if (botAI->HasStrategy("lfg", BOT_STATE_NON_COMBAT))
    //    return false;

    // Don't leave if already invited / in dungeon
    if (sLFGMgr->GetState(bot->GetGUID()) > LFG_STATE_QUEUED)
        return false;

    // Don't drop a queue we deliberately joined. The "seldom" tick (RandomTrigger, ~300s)
    // otherwise pulls random bots straight back out, so LFGQueue::CheckCompatibility never
    // sees a role-complete pool that holds still long enough to form a group. Turning
    // RandomBotJoinLfg off still lets whoever is mid-queue fall through and leave.
    // Config bool is tested first so the O(currentBots) IsRandomBot() scan is skipped
    // whenever the feature is disabled.
    // Stay while a real player of our team still waits for one of our dungeons; once nobody does,
    // leave so the bot is free for the next queue.
    if (sPlayerbotAIConfig.randomBotJoinLfg && RandomPlayerbotMgr::instance().IsRandomBot(bot))
    {
        std::vector<uint32> const& wanted = RandomPlayerbotMgr::instance().LfgDungeons[bot->GetTeamId()];
        for (uint32 id : sLFGMgr->GetSelectedDungeons(bot->GetGUID()))
            if (std::find(wanted.begin(), wanted.end(), id) != wanted.end())
                return false;
    }

    WorldPacket* packet = new WorldPacket(CMSG_LFG_LEAVE);
    bot->GetSession()->QueuePacket(packet);
    // sLFGMgr->LeaveLfg(bot->GetGUID());
    return true;
}

bool LfgLeaveAction::isUseful() { return true; }

bool LfgTeleportAction::Execute(Event event)
{
    bool out = false;

    WorldPacket p(event.getPacket());
    if (!p.empty())
    {
        p.rpos(0);
        p >> out;
    }

    bot->ClearUnitState(UNIT_STATE_ALL_STATE);

    WorldPacket* packet = new WorldPacket(CMSG_LFG_TELEPORT);
    *packet << out;
    bot->GetSession()->QueuePacket(packet);
    // sLFGMgr->TeleportPlayer(bot, out);

    return true;
}

bool LfgJoinAction::isUseful()
{
    if (!sPlayerbotAIConfig.randomBotJoinLfg)
    {
        // botAI->ChangeStrategy("-lfg", BOT_STATE_NON_COMBAT);
        return false;
    }

    if (bot->GetLevel() < 15)
        return false;

    // Don't use for selfbots (a real player is at the keyboard).
    if (IsSelfBot(bot))
        return false;

    if (bot->GetGroup() && bot->GetGroup()->GetLeaderGUID() != bot->GetGUID())
    {
        // botAI->ChangeStrategy("-lfg", BOT_STATE_NON_COMBAT);
        return false;
    }

    if (bot->IsBeingTeleported())
        return false;

    if (bot->InBattleground())
        return false;

    if (bot->InBattlegroundQueue())
        return false;

    if (bot->isDead())
        return false;

    if (!RandomPlayerbotMgr::instance().IsRandomBot(bot))
        return false;

    Map* map = bot->GetMap();
    if (map && map->Instanceable())
        return false;

    LfgState state = sLFGMgr->GetState(bot->GetGUID());
    if (state != LFG_STATE_NONE)
        return false;

    return true;
}
