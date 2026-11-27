/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "AcceptQuestAction.h"
#include "CoaLive.h"
#include "CoaAltAddon.h"
#include "CoaQuestNotice.h"
#include "Event.h"
#include "PlayerbotTextMgr.h"
#include "Playerbots.h"

#include <ctime>

bool AcceptAllQuestsAction::ProcessQuest(Quest const* quest, Object* questGiver)
{
    if (!AcceptQuest(quest, questGiver->GetGUID())) return false;

    auto text_quest = ChatHelper::FormatQuest(quest);
    bot->PlayDistanceSound(620);

    if (botAI->HasStrategy("debug quest", BotState::BOT_STATE_NON_COMBAT) || botAI->HasStrategy("debug rpg", BotState::BOT_STATE_COMBAT))
    {
        LOG_INFO("playerbots", "{} => Quest [{}] accepted", bot->GetName(), quest->GetTitle());
        std::string text = PlayerbotTextMgr::instance().GetBotTextOrDefault(
            "quest_accept_debug",
            "Quest [%quest] accepted",
            {{"%quest", text_quest}});
        bot->Say(text, LANG_UNIVERSAL);
    }

    return true;
}

bool AcceptQuestAction::Execute(Event event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    if (!requester)
        return false;

    Player* bot = botAI->GetBot();
    uint64_t guid = 0;
    uint32 quest = 0;

    std::string const text = event.getParam();
    PlayerbotChatHandler ch(requester);
    quest = ch.extractQuestId(text);

    bool hasAccept = false;

    if (event.getPacket().empty())
    {
        GuidVector npcs = AI_VALUE(GuidVector, "nearest npcs");
        for (auto i = npcs.begin(); i != npcs.end(); i++)
        {
            Unit* unit = botAI->GetUnit(*i);
            if (unit && quest && unit->hasQuest(quest))
            {
                guid = unit->GetGUID().GetRawValue();
                break;
            }
            if (unit && text == "*" && bot->GetDistance(unit) <= INTERACTION_DISTANCE)
                hasAccept |= QuestAction::ProcessQuests(unit);
        }
        GuidVector gos = AI_VALUE(GuidVector, "nearest game objects no los");
        for (auto i = gos.begin(); i != gos.end(); i++)
        {
            GameObject* go = botAI->GetGameObject(*i);
            if (go && quest && go->hasQuest(quest))
            {
                guid = go->GetGUID().GetRawValue();
                break;
            }
            if (go && text == "*" && bot->GetDistance(go) <= INTERACTION_DISTANCE)
                hasAccept |= QuestAction::ProcessQuests(go);
        }
    }
    else
    {
        WorldPacket& p = event.getPacket();
        p.rpos(0);
        p >> guid >> quest;
    }

    // These two used to return in silence, which made a bot that never even
    // saw the master's packet look exactly like a bot that refused the quest.
    // Every other way out of AcceptQuest tells the master what happened, so
    // these should too.
    if (!quest || !guid)
    {
        botAI->TellMaster("No quest giver or quest id in the request.");
        return false;
    }

    Quest const* qInfo = sObjectMgr->GetQuestTemplate(quest);
    if (!qInfo)
    {
        botAI->TellMaster("Quest " + std::to_string(quest) + " has no template.");
        return false;
    }

    // With the addon, the owner taking a quest only shows what each alt can do: it takes it on "alt take".
    if (!event.getPacket().empty() && CoaAltAddon::ToAddon(botAI))
    {
        CoaAltAddon::SendQuestState(botAI, qInfo);
        return false;
    }

    hasAccept |= AcceptQuest(qInfo, ObjectGuid(guid));

    if (hasAccept)
    {
        std::stringstream ss;
        ss << "AcceptQuestAction [" << qInfo->GetTitle() << "] - [" << std::to_string(qInfo->GetQuestId()) << "]";
        LOG_DEBUG("playerbots", "{}", ss.str().c_str());
        // botAI->TellMaster(ss.str());
    }

    return hasAccept;
}

bool AcceptAutoQuestAction::Execute(Event event)
{
    // CMSG_QUESTGIVER_QUERY_QUEST carries the same two fields as the accept
    // opcode: the quest giver and the quest.
    WorldPacket& p = event.getPacket();
    if (p.empty())
        return false;

    p.rpos(0);
    uint64_t guid = 0;
    uint32 questId = 0;
    p >> guid >> questId;

    if (!guid || !questId)
        return false;

    Quest const* quest = sObjectMgr->GetQuestTemplate(questId);
    if (!quest)
        return false;

    // The owner reads a quest at its giver: the addon shows what each alt can do before it is accepted.
    if (!quest->IsAutoAccept())
    {
        if (CoaAltAddon::ToAddon(botAI) && (questId != lastQueried || time(nullptr) - lastQueriedAt > 3))
        {
            lastQueried = questId;
            lastQueriedAt = time(nullptr);
            CoaAltAddon::SendQuestState(botAI, quest);
        }
        return false;   // an ordinary quest: wait for the master's accept
    }

    return AcceptQuest(quest, ObjectGuid(guid));
}

bool AcceptQuestShareAction::Execute(Event event)
{
    Player* master = GetMaster();
    Player* bot = botAI->GetBot();

    WorldPacket& p = event.getPacket();
    p.rpos(0);
    uint32 quest;
    p >> quest;

    Quest const* qInfo = sObjectMgr->GetQuestTemplate(quest);
    if (!qInfo || !bot->GetDivider())
        return false;

    quest = qInfo->GetQuestId();

    if (bot->HasQuest(quest) && CoaAltAddon::ToAddon(botAI))
    {
        bot->SetDivider(ObjectGuid::Empty);
        CoaAltAddon::SendQuestState(botAI, qInfo);
        return false;
    }

    if (bot->HasQuest(quest))
    {
        bot->SetDivider(ObjectGuid::Empty);
        botAI->TellError(PlayerbotTextMgr::instance().GetBotTextOrDefault(
            "quest_already_have_error", "I have this quest", {}));
        return false;
    }

    if (!bot->CanTakeQuest(qInfo, false))
        CoaAltAddon::CatchUp(botAI, qInfo);

    if (!bot->CanTakeQuest(qInfo, false))
    {
        // CoA 3.3.2: the bot tells the player who shared it why it cannot take it (CoaQuestNotice).
        CoaQuestNotice::Refused(bot, ObjectAccessor::FindPlayer(bot->GetDivider()), qInfo, false);
        // can't take quest
        bot->SetDivider(ObjectGuid::Empty);
        if (CoaAltAddon::ToAddon(botAI))
        {
            CoaAltAddon::SendQuestState(botAI, qInfo);
            return false;
        }
        botAI->TellError(PlayerbotTextMgr::instance().GetBotTextOrDefault(
            "quest_cant_take_error", "I can't take this quest", {}));

        return false;
    }

    // The answer goes to whoever shared the quest: a bot of the dungeon finder has no master.
    Player* sharer = ObjectAccessor::FindPlayer(bot->GetDivider());
    if (!bot->GetDivider().IsEmpty())
    {
        // send msg to quest giving player
        if (sharer)
            sharer->SendPushToPartyResponse(bot, QUEST_PARTY_MSG_ACCEPT_QUEST);
        bot->SetDivider(ObjectGuid::Empty);
    }

    if (bot->CanAddQuest(qInfo, false))
    {
        bot->AddQuest(qInfo, sharer ? sharer : master);

        if (bot->CanCompleteQuest(quest))
            bot->CompleteQuest(quest);

        // Runsttren: did not add typeid switch from WorldSession::HandleQuestgiverAcceptQuestOpcode!
        // I think it's not needed, cause typeid should be TYPEID_PLAYER - and this one is not handled
        // there and there is no default case also.

        if (qInfo->GetSrcSpell() > 0)
        {
            bot->CastSpell(bot, qInfo->GetSrcSpell(), true);
        }

        if (CoaAltAddon::AddonSeen(botAI))
            CoaAltAddon::SendToMaster(botAI, "QR\t" + std::to_string(quest) + "\ttaken\t");
        CoaLive::QuestShared(bot, sharer);  // a word in party chat (AiPlayerbot.CoaLive.PlayerReplies.Enable)
        if (!CoaAltAddon::ToAddon(botAI))
            botAI->TellMaster(PlayerbotTextMgr::instance().GetBotTextOrDefault(
                "quest_accept", "Quest accepted", {}));
        return true;
    }

    CoaQuestNotice::Refused(bot, sharer ? sharer : master, qInfo, bot->SatisfyQuestLog(false) ? "bags_full" : "log_full",
                            "", false);
    return false;
}

bool ConfirmQuestAction::Execute(Event event)
{
    Player* bot = botAI->GetBot();
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();

    WorldPacket& p = event.getPacket();
    p.rpos(0);
    uint32 quest;
    p >> quest;
    Quest const* qInfo = sObjectMgr->GetQuestTemplate(quest);

    if (!qInfo)
        return false;

    quest = qInfo->GetQuestId();
    // The core made the accepting player this bot's "divider" when it offered the quest and only clears it on
    // an answer: left set, every later share found the bot busy (jealous-sound/azerothcore-wotlk-coa#5606).
    bot->SetDivider(ObjectGuid::Empty);

    if (!bot->CanTakeQuest(qInfo, false))
    {
        // can't take quest
        // botAI->TellError("quest_cant_take");
        return false;
    }

    if (bot->CanAddQuest(qInfo, false))
    {
        bot->AddQuest(qInfo, requester);

        if (bot->CanCompleteQuest(quest))
            bot->CompleteQuest(quest);

        if (qInfo->GetSrcSpell() > 0)
        {
            bot->CastSpell(bot, qInfo->GetSrcSpell(), true);
        }

        // botAI->TellMaster("quest_accept");
        return true;
    }

    return false;
}
