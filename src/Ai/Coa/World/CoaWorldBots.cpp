/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaWorldBots.h"
#include "CoaWorldBgTalk.h"

#include "CoaLive.h"
#include "CoaPlayerGuilds.h"
#include "CoaSpecialization.h"
#include "PlayerbotFactory.h"
#include "RandomPlayerbotFactory.h"
#include "WorldSession.h"

#include "Config.h"
#include "LFGMgr.h"
#include "Map.h"
#include "MapMgr.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "PlayerbotTextMgr.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "RandomBotLevelMgr.h"
#include "RandomPlayerbotMgr.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace CoaWorld
{
    namespace
    {
        // A bot appearing or vanishing closer than this to a real player would be seen.
        constexpr float UNSEEN_RANGE = 150.0f;
        constexpr float ARRIVAL_UNSEEN_RANGE = 80.0f;

        struct Borrowed
        {
            ObjectGuid guid;
            WorldLocation home;
            bool teleported = false;
        };

        std::unordered_map<uint32, std::vector<Borrowed>> g_borrowed;
        std::unordered_set<ObjectGuid> g_borrowedSet;  // every bot of g_borrowed, for IsBorrowed

        // World thread only (events' OnUpdate and RandomPlayerbotMgr::UpdateAIInternal).
        std::unordered_map<uint32, time_t> g_held;
        bool g_anyHeld = false;

        bool IsBorrowed(ObjectGuid guid)
        {
            return g_borrowedSet.count(guid) != 0;
        }

        bool RealPlayerNear(uint32 mapId, Position const& pos, float range)
        {
            Map* map = sMapMgr->FindBaseMap(mapId);
            if (!map)
                return false;
            for (MapReference const& ref : map->GetPlayers())
            {
                Player* player = ref.GetSource();
                if (player && !GET_PLAYERBOT_AI(player) && player->GetExactDist(&pos) < range)
                    return true;
            }
            return false;
        }

        CoaWorldFreeRules::Doing DoingOf(Player* bot)
        {
            CoaWorldFreeRules::Doing doing;
            if (!bot || !bot->IsInWorld())
                return doing;
            doing.inWorld = true;
            doing.alive = bot->IsAlive();
            doing.combat = bot->IsInCombat();
            doing.moving = bot->IsInFlight() || bot->IsBeingTeleported();
            doing.grouped = bot->GetGroup() || bot->GetGroupInvite() || CoaLfgOfferedToOther(bot, nullptr);
            doing.trade = bot->GetTrader() || bot->duel;
            doing.pvp = bot->InBattleground() || bot->InArena() || bot->InBattlegroundQueue();
            doing.instance = !bot->GetMap() || bot->GetMap()->Instanceable();
            // 3.6.1: a bot waiting in the Dungeon Finder, or held by another brick (a Dungeon Clear loan, a city duel, a
            // bench: RandomBotLevelMgr::SetHeld), is not free for an event or a simulated run.
            // Queued, role check or proposal only: a state left behind after a dungeon never keeps a bot out for good.
            lfg::LfgState const lfgState = sLFGMgr->GetState(bot->GetGUID());
            doing.lfg = lfgState != lfg::LFG_STATE_NONE && lfgState < lfg::LFG_STATE_DUNGEON;
            PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
            doing.mastered = !botAI || botAI->GetMaster();
            doing.lent = RandomBotLevelMgr::IsHeld(bot->GetGUID());
            return doing;
        }

        // World thread only: the bots told in the log as left to their players, once while one of them stays online.
        std::unordered_set<ObjectGuid> g_leftToPlayers;

        // AiPlayerbot.CoaRecruit.KeepRealGuildBots: a bot of the guild of a player online.
        bool LeftToItsPlayers(Player* bot, CoaWorldFreeRules::Purpose purpose)
        {
            if (purpose != CoaWorldFreeRules::Purpose::Event || !bot->GetGuildId())
                return false;
            if (!CoaWorldFreeRules::LeftToItsPlayers(PlayerbotFactory::IsGuildKeptBot(bot),
                                                     CoaPlayerGuilds::PlayerOnline(bot->GetGuildId()), purpose))
            {
                g_leftToPlayers.erase(bot->GetGUID());
                return false;
            }
            if (g_leftToPlayers.insert(bot->GetGUID()).second)
                LOG_INFO("playerbots.coa", "CoA World: {} stays out of the events, a player of its guild is online",
                         bot->GetName());
            return true;
        }

        bool IsFreeImpl(Player* bot, CoaWorldFreeRules::Purpose purpose)
        {
            if (!bot || IsBorrowed(bot->GetGUID()) || !CoaWorldFreeRules::Free(DoingOf(bot)))
                return false;
            if (LeftToItsPlayers(bot, purpose))
                return false;
            // A team mate gone for a simulated battle or an event keeps its arena team from playing. Asked when it is
            // picked only: a bot in a team is not busy, it may still go home or leave with its run.
            return !RandomPlayerbotFactory::KeptForArena(bot);
        }

        // Near: walks there through its usual travel. Far: brought to the rally point, never under the
        // eyes of a real player.
        bool SendOne(uint32 owner, Player* bot, BorrowRequest const& request, float dist, bool arrivalSeen)
        {
            WorldPosition goal(request.mapId, request.goal.GetPositionX(), request.goal.GetPositionY(),
                request.goal.GetPositionZ());
            PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
            Borrowed borrowed{ bot->GetGUID(), bot->GetWorldLocation(), false };

            if (dist <= request.nearRadius)
            {
                // Near: walks there through its usual travel.
                botAI->rpgInfo.ChangeToGoGrind(goal);
            }
            else if (request.holdFar && !request.teleport)
            {
                // Far, held: stays where it is until the event brings it (BringBot).
            }
            else
            {
                // Far: brought to the rally point, never under the eyes of a real player.
                if (!request.teleport || arrivalSeen || botAI->HasPlayerNearby(UNSEEN_RANGE))
                    return false;

                float angle = frand(0.0f, 2.0f * float(M_PI));
                float spread = frand(0.0f, 8.0f);
                float x = request.rally.GetPositionX() + spread * std::cos(angle);
                float y = request.rally.GetPositionY() + spread * std::sin(angle);

                bot->GetMotionMaster()->Clear();
                botAI->Reset(true);
                bot->RemoveAurasWithInterruptFlags(AURA_INTERRUPT_FLAG_TELEPORTED | AURA_INTERRUPT_FLAG_CHANGE_MAP);
                if (!bot->TeleportTo(request.mapId, x, y, request.rally.GetPositionZ(), request.rally.GetOrientation()))
                    return false;
                botAI->rpgInfo.ChangeToGoGrind(goal);
                borrowed.teleported = true;
            }

            g_borrowed[owner].push_back(borrowed);
            g_borrowedSet.insert(borrowed.guid);
            return true;
        }

        // Brought from afar and free: back where it was, never under the eyes of a real player.
        void SendHome(Borrowed const& b, Player* bot, PlayerbotAI* botAI)
        {
            if (!b.teleported || !MayLeaveWorld(bot) || botAI->HasPlayerNearby(UNSEEN_RANGE) ||
                RealPlayerNear(b.home.GetMapId(), b.home, ARRIVAL_UNSEEN_RANGE))
                return;
            bot->GetMotionMaster()->Clear();
            botAI->Reset(true);
            bot->TeleportTo(b.home);
        }
    }

    // Same auras as the core's rulesets (AscensionRulesets.cpp) and EnemyPlayerValue's check.
    bool HasPvpRuleset(Player* player)
    {
        return player && (player->HasAura(1004019) || (player->HasAura(1004119) && !player->HasAura(9931032)));
    }

    RandomBotRange RandomBots()
    {
        return { sRandomPlayerbotMgr.GetPlayerBotsBegin(), sRandomPlayerbotMgr.GetPlayerBotsEnd() };
    }

    uint32 OnlineRandomBots()
    {
        uint32 online = 0;
        for (auto const& [guid, bot] : RandomBots())
            if (bot && bot->IsInWorld())
                ++online;
        return online;
    }

    uint32 BotBudget(uint32 pct, uint32 max)
    {
        return std::min<uint32>(max, OnlineRandomBots() * std::min<uint32>(pct, 100) / 100);
    }

    uint32 BorrowBots(uint32 owner, BorrowRequest const& request)
    {
        if (!request.count)
            return 0;

        struct Candidate
        {
            Player* bot;
            float dist;
        };
        std::vector<Candidate> candidates;
        for (auto const& [guid, bot] : RandomBots())
        {
            if (!IsFreeImpl(bot, request.purpose))
                continue;
            if (bot->GetLevel() < request.minLevel || bot->GetLevel() > request.maxLevel)
                continue;
            if (request.team != TEAM_NEUTRAL && bot->GetTeamId() != request.team)
                continue;
            if (request.filter && !request.filter(bot))
                continue;
            float dist = bot->GetMapId() == request.mapId ? bot->GetExactDist(&request.goal) : 1e9f;
            candidates.push_back({ bot, dist });
        }

        std::sort(candidates.begin(), candidates.end(),
            [](Candidate const& a, Candidate const& b) { return a.dist < b.dist; });

        // Half and half when both sides should come (the rounding goes to whoever has more bots).
        uint32 perTeam[2] = { request.count, request.count };
        if (request.team == TEAM_NEUTRAL && request.balanceTeams)
        {
            perTeam[TEAM_ALLIANCE] = (request.count + 1) / 2;
            perTeam[TEAM_HORDE] = request.count / 2;
        }

        bool arrivalSeen = RealPlayerNear(request.mapId, request.rally, ARRIVAL_UNSEEN_RANGE);
        uint32 got = 0;

        for (Candidate const& c : candidates)
        {
            if (got >= request.count)
                break;

            Player* bot = c.bot;
            TeamId team = bot->GetTeamId();
            if (team > TEAM_HORDE || !perTeam[team])
                continue;

            if (!SendOne(owner, bot, request, c.dist, arrivalSeen))
                continue;

            --perTeam[team];
            ++got;
        }
        return got;
    }

    void ReleaseBots(uint32 owner, bool returnHome)
    {
        auto itr = g_borrowed.find(owner);
        if (itr == g_borrowed.end())
            return;

        for (Borrowed const& b : itr->second)
        {
            g_borrowedSet.erase(b.guid);
            Player* bot = ObjectAccessor::FindPlayer(b.guid);
            if (!bot || !bot->IsInWorld())
                continue;
            PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
            if (!botAI || botAI->GetMaster())
                continue;

            // Still heading there or wandering about the spot: something else to do.
            NewRpgStatus status = botAI->rpgInfo.GetStatus();
            if (status == RPG_GO_GRIND || status == RPG_WANDER_RANDOM)
                botAI->rpgInfo.ChangeToIdle();

            if (returnHome)
                SendHome(b, bot, botAI);
        }
        g_borrowed.erase(itr);
    }

    bool IsFreeBot(Player* bot, CoaWorldFreeRules::Purpose purpose)
    {
        return IsFreeImpl(bot, purpose);
    }

    bool IsLeftToItsPlayers(Player* bot)
    {
        return bot && LeftToItsPlayers(bot, CoaWorldFreeRules::Purpose::Event);
    }

    bool MayLeaveWorld(Player* bot)
    {
        return CoaWorldFreeRules::Free(DoingOf(bot));
    }

    CoaWorldFreeRules::Member RunMember(Player* bot, bool atDoor)
    {
        CoaWorldFreeRules::Doing const doing = DoingOf(bot);
        // The players near it are looked for only when it is free: it is in the world then, with its AI.
        return { doing, atDoor, !CoaWorldFreeRules::Free(doing) || GET_PLAYERBOT_AI(bot)->HasPlayerNearby(UNSEEN_RANGE) };
    }

    bool SendBot(uint32 owner, Player* bot, BorrowRequest const& request)
    {
        if (!IsFreeImpl(bot, request.purpose))
            return false;
        float dist = bot->GetMapId() == request.mapId ? bot->GetExactDist(&request.goal) : 1e9f;
        return SendOne(owner, bot, request, dist, RealPlayerNear(request.mapId, request.rally, ARRIVAL_UNSEEN_RANGE));
    }

    bool BringBot(uint32 owner, ObjectGuid guid, uint32 mapId, Position const& at, Position const& goal)
    {
        auto itr = g_borrowed.find(owner);
        if (itr == g_borrowed.end())
            return false;
        auto b = std::find_if(itr->second.begin(), itr->second.end(), [guid](Borrowed const& x) { return x.guid == guid; });
        if (b == itr->second.end())
            return false;
        Player* bot = ObjectAccessor::FindPlayer(guid);
        if (!MayLeaveWorld(bot))
            return false;
        PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
        if (botAI->HasPlayerNearby(UNSEEN_RANGE))
            return false;

        float const facing = std::atan2(goal.GetPositionY() - at.GetPositionY(), goal.GetPositionX() - at.GetPositionX());
        bot->GetMotionMaster()->Clear();
        botAI->Reset(true);
        bot->RemoveAurasWithInterruptFlags(AURA_INTERRUPT_FLAG_TELEPORTED | AURA_INTERRUPT_FLAG_CHANGE_MAP);
        if (!bot->TeleportTo(mapId, at.GetPositionX(), at.GetPositionY(), at.GetPositionZ(), facing))
            return false;
        botAI->rpgInfo.ChangeToGoGrind(WorldPosition(mapId, goal.GetPositionX(), goal.GetPositionY(), goal.GetPositionZ()));
        b->teleported = true;
        return true;
    }

    void ForgetBot(uint32 owner, ObjectGuid guid)
    {
        auto itr = g_borrowed.find(owner);
        if (itr == g_borrowed.end())
            return;
        std::erase_if(itr->second, [guid](Borrowed const& b) { return b.guid == guid; });
        g_borrowedSet.erase(guid);
        if (itr->second.empty())
            g_borrowed.erase(itr);
    }

    std::vector<ObjectGuid> ForgetTaken(uint32 owner)
    {
        std::vector<ObjectGuid> taken;
        auto const itr = g_borrowed.find(owner);
        if (itr == g_borrowed.end())
            return taken;
        std::vector<Borrowed> const borrowed = itr->second;  // a copy: ForgetBot takes them out one by one
        for (Borrowed const& b : borrowed)
        {
            ObjectGuid const guid = b.guid;
            Player* bot = ObjectAccessor::FindPlayer(guid);
            // A player of its guild came online before it left: it stays too.
            if (!CoaWorldFreeRules::Taken(DoingOf(bot)) && !IsLeftToItsPlayers(bot))
                continue;
            // It no longer heads for the event; one that follows a player is that player's to lead.
            PlayerbotAI* const botAI = GET_PLAYERBOT_AI(bot);
            if (botAI && !botAI->GetMaster())
                if (NewRpgStatus const status = botAI->rpgInfo.GetStatus(); status == RPG_GO_GRIND || status == RPG_WANDER_RANDOM)
                    botAI->rpgInfo.ChangeToIdle();
            ForgetBot(owner, guid);
            // Left to its players, not taken: it does not stay at the door it was brought to.
            if (botAI)
                SendHome(b, bot, botAI);
            taken.push_back(guid);
        }
        return taken;
    }

    std::vector<ObjectGuid> BorrowedBots(uint32 owner)
    {
        std::vector<ObjectGuid> out;
        auto itr = g_borrowed.find(owner);
        if (itr != g_borrowed.end())
            for (Borrowed const& b : itr->second)
                out.push_back(b.guid);
        return out;
    }

    void HoldBot(uint32 lowGuid, time_t until)
    {
        g_held[lowGuid] = until;
        g_anyHeld = true;
    }

    void ReleaseHold(uint32 lowGuid)
    {
        g_held.erase(lowGuid);
        g_anyHeld = !g_held.empty();
    }

    bool IsHeld(uint32 lowGuid)
    {
        if (!g_anyHeld)
            return false;
        auto itr = g_held.find(lowGuid);
        if (itr == g_held.end())
            return false;
        if (itr->second > time(nullptr))
            return true;
        g_held.erase(itr);
        g_anyHeld = !g_held.empty();
        return false;
    }

    std::string WorldLine(Player* reader, char const* situation, Slots const& slots, std::string const& fallback)
    {
        std::string line = reader ? CoaLive::SystemLine(reader, situation, slots) : std::string();
        return line.empty() ? fallback : line;
    }

    bool BotLine(Player* bot, char const* situation, Slots const& slots)
    {
        return bot && CoaLive::SayLine(bot, situation, slots);
    }

    bool BankHas(char const* situation) { return CoaLive::HasLines(situation); }

    Slots BgSlots(uint32 mapId)
    {
        using CoaWorldBgTalk::Lang;
        return CoaWorldBgTalk::SlotsOf(mapId, BotsFrench() ? Lang::Fr : BotsGerman() ? Lang::De : Lang::En);
    }

    void BorrowedSay(uint32 owner, size_t from, char const* situation, Slots const& slots, uint32 most)
    {
        auto itr = g_borrowed.find(owner);
        if (itr == g_borrowed.end())
            return;
        uint32 said = 0;
        for (size_t i = from; i < itr->second.size() && said < most; ++i)
            if (Player* bot = ObjectAccessor::FindPlayer(itr->second[i].guid))
                if (bot->IsInWorld() && BotLine(bot, situation, slots))
                    ++said;
    }

    bool BotChatOn() { return CoaLive::ChatOn(); }

    bool IsTestDriver(Player* player)
    {
        // Read once (the name of a character is enough: unique on the realm, no database query from a map thread).
        static std::string const driver =
            sConfigMgr->GetOption<std::string>("DungeonClear.TestRun.DriverCharacter", "Dcdriver", false);
        if (!player || driver.empty())
            return false;
        std::string const& name = player->GetName();
        return name.size() == driver.size() &&
               std::equal(name.begin(), name.end(), driver.begin(),
                          [](char a, char b) { return std::tolower(uint8(a)) == std::tolower(uint8(b)); });
    }

    bool BotsFrench()
    {
        int32 const forced = sPlayerbotAIConfig.botTextLocale;
        uint32 const locale = forced >= 0 && forced < TOTAL_LOCALES ? uint32(forced) : uint32(LOCALE_enUS);  // -1: English
        return locale == LOCALE_frFR;
    }

    bool BotsGerman() { return sPlayerbotAIConfig.botTextLocale == LOCALE_deDE; }

    // System lines to a real player: in that player's own language (not the bots').
    std::string EventName(Player* reader, std::string const& key)
    {
        bool fr = reader && reader->GetSession() && reader->GetSession()->GetSessionDbLocaleIndex() == LOCALE_frFR;
        if (key == "scourge")
            return fr ? "le Fl\u00e9au" : "the Scourge";
        if (key == "legion")
            return fr ? "la L\u00e9gion ardente" : "the Burning Legion";
        return fr ? "l'essaim qiraji" : "the Qiraji swarm";
    }

    uint32 BorrowedCount(uint32 owner)
    {
        auto itr = g_borrowed.find(owner);
        return itr != g_borrowed.end() ? uint32(itr->second.size()) : 0;
    }

    uint32 BorrowedTotal()
    {
        uint32 n = 0;
        for (auto const& [owner, bots] : g_borrowed)
            n += bots.size();
        return n;
    }
}

// Called for every random bot on every cycle of RandomPlayerbotMgr (world thread): with nobody held,
// a plain bool and nothing else.
bool CoaWorld::IsBorrowedBot(ObjectGuid guid)
{
    return IsBorrowed(guid);
}

bool CoaWorldIsBotHeld(uint32 lowGuid)
{
    return CoaWorld::IsHeld(lowGuid);
}
