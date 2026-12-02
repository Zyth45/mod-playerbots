/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaQuestNotice.h"

#include "Chat.h"
#include "CoaAltAddon.h"
#include "CoaQuestNoticeRules.h"
#include "DBCStores.h"
#include "GameTime.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "QuestDef.h"
#include "WorldSession.h"
#include <atomic>
#include <mutex>

namespace
{
std::mutex noticeLock;
CoaQuestNoticeRules::Batcher batcher;
std::atomic<bool> pending{ false };

std::string QuestTitle(uint32 questId)
{
    Quest const* quest = questId ? sObjectMgr->GetQuestTemplate(questId) : nullptr;
    return quest ? quest->GetTitle() : "";
}

// What the cause is about: a quest's title, a profession and its rank, a faction.
std::string NameOf(std::string const& state, std::string const& detail)
{
    if (state == "missing_prev" || state == "exclusive")
        return QuestTitle(CoaQuestNoticeRules::FirstId(detail));
    if (state == "skill")
    {
        size_t const colon = detail.find(':');
        uint32 const skill = CoaQuestNoticeRules::FirstId(detail.substr(0, colon));
        SkillLineEntry const* entry = skill ? sSkillLineStore.LookupEntry(skill) : nullptr;
        if (!entry)
            return "";
        return std::string(entry->name[0]) + (colon == std::string::npos ? "" : " " + detail.substr(colon + 1));
    }
    if (state == "reputation")
    {
        uint32 const faction = CoaQuestNoticeRules::FirstId(detail);
        FactionEntry const* entry = faction ? sFactionStore.LookupEntry(faction) : nullptr;
        return entry ? std::string(entry->name[0]) : "";
    }
    return "";
}
}  // namespace

void CoaQuestNotice::Refused(Player* bot, Player* player, Quest const* quest, std::string const& state,
                             std::string const& detail, bool turnIn)
{
    if (!sPlayerbotAIConfig.coaLiveQuestFollowNotice || !bot || !player || !quest || bot == player ||
        !IsRealPlayer(player) || !player->GetSession() || state == "in_log")
        return;
    // A bot of the player's group only: the random bots questing on their own say nothing.
    Group* group = bot->GetGroup();
    if (!group || group != player->GetGroup())
        return;
    std::string const cause = CoaQuestNoticeRules::Cause(state, detail, NameOf(state, detail), bot->GetLevel());
    std::lock_guard<std::mutex> guard(noticeLock);
    if (batcher.Add(player->GetGUID().GetRawValue(), quest->GetQuestId(), turnIn, quest->GetTitle(),
                    bot->GetGUID().GetRawValue(), bot->GetName(), cause, GameTime::GetGameTimeMS().count()))
        pending = true;
}

void CoaQuestNotice::Refused(Player* bot, Player* player, Quest const* quest, bool turnIn)
{
    // The same checks as below, before the quest's state is worked out: a bot of a real player's group only.
    if (!sPlayerbotAIConfig.coaLiveQuestFollowNotice || !bot || !player || !quest || bot == player ||
        !IsRealPlayer(player) || !player->GetSession() || !player->GetGroup() || !player->GetGroup()->IsMember(bot->GetGUID()))
        return;
    CoaAltAddon::QuestState const state = CoaAltAddon::StateOf(bot, quest);
    Refused(bot, player, quest, state.state, state.detail, turnIn);
}

void CoaQuestNotice::Tick()
{
    if (!pending)
        return;
    std::vector<CoaQuestNoticeRules::Batch> due;
    {
        std::lock_guard<std::mutex> guard(noticeLock);
        due = batcher.Due(GameTime::GetGameTimeMS().count());
        pending = !batcher.Empty();
    }
    for (CoaQuestNoticeRules::Batch const& batch : due)
    {
        Player* player = ObjectAccessor::FindConnectedPlayer(ObjectGuid(batch.player));
        if (!player || !player->GetSession())
            continue;
        ChatHandler handler(player->GetSession());
        handler.SendNotification(CoaQuestNoticeRules::Notice(batch.title, batch.turnIn, batch.bots));
        handler.SendSysMessage("|cffff8000[SquidBots]|r " + CoaQuestNoticeRules::Line(batch.title, batch.turnIn, batch.bots));
    }
}
