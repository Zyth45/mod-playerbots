/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COAQUESTNOTICE_H
#define _PLAYERBOT_COAQUESTNOTICE_H

#include <string>

class Player;
class Quest;

// CoA 3.3.2 (AiPlayerbot.CoaLive.QuestFollowNotice): a bot of a player's group tells that player why it does not take
// the quest, or cannot hand it in (CoaQuestNoticeRules).
namespace CoaQuestNotice
{
// The cause as CoaAltAddon::StateOf names it ("level", "missing_prev"...), or "log_full", "bags_full", "other".
void Refused(Player* bot, Player* player, Quest const* quest, std::string const& state, std::string const& detail,
             bool turnIn);
// The cause read from the bot as it stands (CoaAltAddon::StateOf).
void Refused(Player* bot, Player* player, Quest const* quest, bool turnIn);
// From every bot's update: sends the group's lines a second after the first answer.
void Tick();
}  // namespace CoaQuestNotice

#endif
