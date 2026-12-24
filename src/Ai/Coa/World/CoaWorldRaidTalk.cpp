/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

/*
 * CoA World: the evening raid told in guild chat.
 *
 * CoaWorldRaidSim settles a raid at once; the guild that had GUILD_MIN raiders or more in it hears of it as it would of
 * a real one: the start, a boss or two, the end and its loot, 3 or 4 lines in an hour (CoaWorldRaidTalkRules.h). Only
 * the bank's lines (raidsim_*), and only while a real player of the guild is online. Memory only: a restart in the
 * middle of the evening ends the story there. World thread only.
 */

#include "CoaWorldRaidTalk.h"
#include "CoaWorldBots.h"
#include "CoaWorldRaidTalkRules.h"

#include "ChatHelper.h"
#include "Config.h"
#include "GameTime.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Playerbots.h"
#include "Random.h"
#include "ScriptMgr.h"

#include <algorithm>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace
{
    using namespace CoaWorld;

    constexpr time_t LATE = 10 * MINUTE;       // a line that could not be said by then is dropped
    constexpr time_t ONE_STORY = 12 * HOUR;    // one raid an evening for a guild, whatever the groups and the raids it had

    struct Pending
    {
        uint32 guildId;
        std::string situation;
        Slots slots;
        std::vector<ObjectGuid> speakers;  // tried in order: the bank may refuse one (its soul, a pace)
        time_t at;
    };
    std::vector<Pending> pending;
    std::map<uint32, time_t> told;  // guild -> when its story began

    // Read again at each line: a story under way stops when either is turned off.
    bool Announced()
    {
        return BotChatOn() && sConfigMgr->GetOption<bool>("AiPlayerbot.CoaWorld.RaidSim.Announce", true, false);
    }

    bool HumanOnline(uint32 guildId)
    {
        for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
            if (player && player->IsInWorld() && player->GetGuildId() == guildId && !GET_PLAYERBOT_AI(player) &&
                !IsTestDriver(player))
                return true;
        return false;
    }

    // False: nobody could say it now, tried again until LATE.
    bool Tell(Pending const& line)
    {
        if (!Announced() || !HumanOnline(line.guildId))
            return true;  // turned off since, or nobody to hear it
        for (ObjectGuid const& guid : line.speakers)
            if (Player* bot = ObjectAccessor::FindPlayer(guid); bot && bot->IsInWorld() && bot->GetGuildId() == line.guildId)
                if (BotLine(bot, line.situation.c_str(), line.slots))
                    return true;
        return false;
    }

    class CoaWorldRaidTalkWorldScript : public WorldScript
    {
    public:
        CoaWorldRaidTalkWorldScript() : WorldScript("CoaWorldRaidTalkWorldScript", { WORLDHOOK_ON_UPDATE }) {}
        void OnUpdate(uint32 diff) override
        {
            if (pending.empty() || (_timer += diff) < 5 * IN_MILLISECONDS)
                return;
            _timer = 0;
            time_t const now = GameTime::GetGameTime().count();
            std::erase_if(pending, [now](Pending const& line)
                          { return line.at <= now && (Tell(line) || line.at + LATE < now); });
        }

    private:
        uint32 _timer = 0;
    };
}  // namespace

void CoaWorld::TellRaid(uint32 mapId, std::vector<ObjectGuid> const& raiders,
                        std::vector<std::pair<ObjectGuid, uint32>> const& loot)
{
    CoaWorldRaidTalkRules::Raid const* const raid = CoaWorldRaidTalkRules::RaidOf(mapId);
    if (!raid || !Announced())
        return;
    std::map<uint32, std::vector<ObjectGuid>> guilds;
    for (ObjectGuid const& guid : raiders)
        if (Player* bot = ObjectAccessor::FindPlayer(guid); bot && bot->GetGuildId())
            guilds[bot->GetGuildId()].push_back(guid);

    time_t const now = GameTime::GetGameTime().count();
    std::erase_if(told, [now](auto const& story) { return story.second + ONE_STORY < now; });
    for (auto& [guildId, bots] : guilds)
    {
        if (bots.size() < CoaWorldRaidTalkRules::GUILD_MIN || !told.emplace(guildId, now).second)
            continue;
        std::vector<std::pair<ObjectGuid, uint32>> won;
        for (auto const& piece : loot)
            if (std::find(bots.begin(), bots.end(), piece.first) != bots.end() && sObjectMgr->GetItemTemplate(piece.second))
                won.push_back(piece);
        for (CoaWorldRaidTalkRules::Line const& line :
             CoaWorldRaidTalkRules::Evening(*raid, !won.empty(), [](uint32 n) { return n ? urand(0, n - 1) : 0; }))
        {
            std::shuffle(bots.begin(), bots.end(), std::mt19937(urand(0, 0x7FFFFFFF)));
            Pending next{ guildId, line.situation, { { "raid", raid->name } }, bots, now + time_t(line.after) };
            if (!line.boss.empty())
            {
                next.slots["boss"] = line.boss;
                if (CoaWorldRaidTalkRules::OneBoss(*raid))
                    next.slots.erase("raid");  // never "Onyxia is dead, Onyxia cleared"
            }
            if (line.situation == "raidsim_loot")
            {
                auto const& [winner, itemId] = won[urand(0, won.size() - 1)];
                next.slots["item"] = ChatHelper::FormatItem(sObjectMgr->GetItemTemplate(itemId));
                next.speakers = { winner };  // "got it": only the one who did
            }
            pending.push_back(std::move(next));
        }
    }
}

void AddSC_coa_world_raid_talk() { new CoaWorldRaidTalkWorldScript(); }
