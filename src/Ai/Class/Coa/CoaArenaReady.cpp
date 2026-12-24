/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

// Arena ready pylon, as on the original CoA realm: one clickable object in each starting room. Clicking it marks
// the player ready; bots mark themselves ready once they are settled. When every combatant is ready the preparation
// countdown drops to a few seconds instead of running the full minute and a half.

#include "Battleground.h"
#include "Chat.h"
#include "Config.h"
#include "Engine.h"
#include "GameObject.h"
#include "GameTime.h"
#include "LastMovementValue.h"
#include "Log.h"
#include "Map.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "ScriptMgr.h"
#include "World.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace
{
    struct ArenaReadyState
    {
        std::unordered_set<ObjectGuid> ready;
        std::unordered_map<ObjectGuid, uint32> arrival;
        std::vector<ObjectGuid> pylons;
        uint32 announced = 0;
        int32 lastCount = 0;
        uint32 tick = 0;
        bool spawned = false;
        bool shortened = false;
    };

    struct KnownSpot
    {
        uint32 map;
        float x, y, z;
    };

    constexpr KnownSpot KnownSpots[] = {
        {559, 4088.977f, 2875.548f, 12.185f},
        {559, 4023.170f, 2966.881f, 12.165f},
        {562, 6287.254f, 287.938f, 5.281f},
        {572, 1275.171f, 1733.021f, 31.605f},
    };

    std::mutex StatesLock;
    std::unordered_map<uint32, ArenaReadyState> States;

    // Read once and again on ".reload config": these run every second in each arena, and a missing key
    // makes the core log a warning at every read.
    struct ArenaReadySettings
    {
        bool loaded = false;
        bool enabled = true;
        uint32 entry = 184615;
        uint32 display = 0;
        float distance = 6.0f;
        float side = 3.0f;
        float height = 1.2f;
        float scale = 0.5f;
        int32 countdownMs = 5 * IN_MILLISECONDS;
        int32 botSettleMs = 10 * IN_MILLISECONDS;
    } Settings;

    ArenaReadySettings const& Get()
    {
        if (!Settings.loaded)
        {
            Settings.enabled = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaArenaReady", true);
            Settings.entry = sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaArenaReadyEntry", 184615);
            Settings.display = sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaArenaReadyDisplay", 0);
            Settings.distance = sConfigMgr->GetOption<float>("AiPlayerbot.CoaArenaReadyDistance", 6.0f);
            Settings.side = sConfigMgr->GetOption<float>("AiPlayerbot.CoaArenaReadySide", 3.0f);
            Settings.height = sConfigMgr->GetOption<float>("AiPlayerbot.CoaArenaReadyHeight", 1.2f);
            Settings.scale = sConfigMgr->GetOption<float>("AiPlayerbot.CoaArenaReadyScale", 0.5f);
            Settings.countdownMs = int32(sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaArenaReadyCountdown", 5)) * IN_MILLISECONDS;
            Settings.botSettleMs = int32(sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaArenaReadyBotDelay", 10)) * IN_MILLISECONDS;
            Settings.loaded = true;
        }
        return Settings;
    }

    bool Enabled() { return Get().enabled; }
    uint32 PylonEntry() { return Get().entry; }
    uint32 PylonDisplay() { return Get().display; }
    float PylonDistance() { return Get().distance; }
    float PylonSide() { return Get().side; }
    float PylonHeight() { return Get().height; }
    float PylonScale() { return Get().scale; }
    int32 CountdownMs() { return Get().countdownMs; }
    int32 BotSettleMs() { return Get().botSettleMs; }

    void Announce(Battleground* bg, std::string const& text, ChatMsg type = CHAT_MSG_RAID_BOSS_EMOTE)
    {
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, type, LANG_UNIVERSAL, nullptr, nullptr, text);
        bg->SendPacketToAll(&data);
    }

    // Issue #3: StatesLock is held for every read and write of an arena's state, and only for that. The update runs
    // on the world thread and the pylon gossip on the arena's map thread: what they decide under the lock is written
    // here, and done on the core (packets, pylons) after it.
    struct ArenaReadyWork
    {
        std::vector<std::pair<std::string, ChatMsg>> announces;
        std::vector<ObjectGuid> despawn;
        bool spawn = false;
        int32 startIn = 0;  // > 0: every combatant is ready, the gates open in that many ms
        uint32 expected = 0;
    };

    void Countdown(Battleground* bg, ArenaReadyState& state, ArenaReadyWork& work)
    {
        int32 const left = (bg->GetStartDelayTime() + IN_MILLISECONDS - 1) / IN_MILLISECONDS;
        if (left < 1 || left > 5 || left == state.lastCount)
            return;
        state.lastCount = left;
        work.announces.emplace_back(std::to_string(left), CHAT_MSG_RAID_WARNING);
    }

    uint32 Expected(Battleground* bg) { return uint32(bg->GetArenaType()) * 2; }

    uint32 ReadyPresent(Battleground* bg, ArenaReadyState const& state)
    {
        uint32 count = 0;
        for (auto const& [guid, player] : bg->GetPlayers())
            if (state.ready.count(guid))
                ++count;
        return count;
    }

    void Despawn(Battleground* bg, std::vector<ObjectGuid> const& pylons)
    {
        if (BattlegroundMap* map = bg->FindBgMap())
            for (ObjectGuid const& guid : pylons)
                if (GameObject* go = map->GetGameObject(guid))
                {
                    go->SetRespawnTime(0);
                    go->Delete();
                }
    }

    // Called without StatesLock: the caller stores the pylons' guids under it.
    std::vector<ObjectGuid> SpawnPylons(Battleground* bg)
    {
        std::vector<ObjectGuid> pylons;
        BattlegroundMap* map = bg->FindBgMap();
        if (!map)
            return pylons;
        uint32 const display = PylonDisplay();
        Position const* starts[2] = { bg->GetTeamStartPosition(TEAM_ALLIANCE), bg->GetTeamStartPosition(TEAM_HORDE) };
        KnownSpot const* nearest[2] = { nullptr, nullptr };
        for (int team = 0; team < 2; ++team)
            for (KnownSpot const& spot : KnownSpots)
                if (spot.map == bg->GetMapId() && starts[team] &&
                    (!nearest[team] || starts[team]->GetExactDist2d(spot.x, spot.y) <
                                           starts[team]->GetExactDist2d(nearest[team]->x, nearest[team]->y)))
                    nearest[team] = &spot;
        bool const bothKnown = nearest[0] && nearest[1] && nearest[0] != nearest[1];
        KnownSpot const* known = nullptr;
        int knownTeam = -1;
        float knownForward = 0.0f, knownLeft = 0.0f;
        if (!bothKnown && nearest[0] && starts[0] && starts[1])
        {
            known = nearest[0];
            knownTeam = starts[0]->GetExactDist2d(known->x, known->y) <= starts[1]->GetExactDist2d(known->x, known->y) ? 0 : 1;
            Position const* own = starts[knownTeam];
            float const a = own->GetAbsoluteAngle(starts[1 - knownTeam]);
            float const dx = known->x - own->GetPositionX();
            float const dy = known->y - own->GetPositionY();
            knownForward = dx * std::cos(a) + dy * std::sin(a);
            knownLeft = -dx * std::sin(a) + dy * std::cos(a);
        }
        for (int team = 0; team < 2; ++team)
        {
            Position const* start = starts[team];
            if (!start || (!start->GetPositionX() && !start->GetPositionY()))
                continue;
            Position const* other = starts[1 - team];
            float o = start->GetOrientation();
            if (other && (other->GetPositionX() || other->GetPositionY()))
                o = start->GetAbsoluteAngle(other);
            float x, y, z;
            if (bothKnown || team == knownTeam)
            {
                KnownSpot const* spot = bothKnown ? nearest[team] : known;
                x = spot->x;
                y = spot->y;
                z = spot->z;
            }
            else
            {
                float forward = PylonDistance();
                float left = -PylonSide();
                if (knownTeam >= 0)
                {
                    forward = knownForward;
                    left = knownLeft;
                }
                x = start->GetPositionX() + forward * std::cos(o) - left * std::sin(o);
                y = start->GetPositionY() + forward * std::sin(o) + left * std::cos(o);
                z = map->GetHeight(x, y, start->GetPositionZ() + 2.0f);
                if (z <= INVALID_HEIGHT)
                    z = start->GetPositionZ();
            }
            z += PylonHeight();
            GameObject* go = map->SummonGameObject(PylonEntry(), x, y, z, o, 0.0f, 0.0f, 0.0f, 0.0f, 0, false);
            if (!go)
                continue;
            if (display)
                go->SetDisplayId(display);
            go->SetObjectScale(PylonScale());
            go->SetUInt32Value(GAMEOBJECT_FACTION, 0);
            go->RemoveGameObjectFlag(GameObjectFlags(GO_FLAG_LOCKED | GO_FLAG_INTERACT_COND | GO_FLAG_NOT_SELECTABLE));
            pylons.push_back(go->GetGUID());
        }
        return pylons;
    }

    void Evaluate(Battleground* bg, ArenaReadyState& state, ArenaReadyWork& work)
    {
        uint32 const expected = Expected(bg);
        uint32 const ready = ReadyPresent(bg, state);
        if (ready != state.announced)
        {
            state.announced = ready;
            work.announces.emplace_back("Players Ready: " + std::to_string(ready) + "/" + std::to_string(expected),
                                        CHAT_MSG_RAID_BOSS_EMOTE);
        }
        if (state.shortened || !expected || ready < expected || bg->GetPlayersSize() < expected)
            return;
        state.shortened = true;
        int32 const countdown = CountdownMs();
        if (bg->GetStartDelayTime() <= countdown)
            return;
        work.startIn = countdown;
        work.expected = expected;
    }

    // After StatesLock.
    void Apply(Battleground* bg, ArenaReadyWork const& work)
    {
        if (!work.despawn.empty())
            Despawn(bg, work.despawn);
        for (auto const& [text, type] : work.announces)
            Announce(bg, text, type);
        if (work.startIn <= 0)
            return;
        bg->SetStartDelayTime(work.startIn);
        bg->AddStartingEventFlag(BG_STARTING_EVENT_1 | BG_STARTING_EVENT_2 | BG_STARTING_EVENT_3);
        Announce(bg, "Prepare for Battle! Arena will start in " + std::to_string(work.startIn / IN_MILLISECONDS) +
                         " Seconds!");
        LOG_INFO("playerbots.coa", "coa arena ready: arena {} all {} ready, start in {} s", bg->GetInstanceID(),
                 work.expected, work.startIn / IN_MILLISECONDS);
    }
}

namespace
{
    constexpr uint32 LONG_MATCH_MS = 3 * MINUTE * IN_MILLISECONDS;

    // A match that lasts: where each bot alive is and what it does, every three minutes (three of them stayed one against
    // one until the core's limit on the Ruins of Lordaeron, and nothing said why). World thread, the maps are done.
    void SayLongMatch(Battleground* bg)
    {
        for (auto const& [guid, player] : bg->GetPlayers())
        {
            PlayerbotAI* botAI = player && player->IsInWorld() && player->IsAlive() ? GET_PLAYERBOT_AI(player) : nullptr;
            if (!botAI)
                continue;
            Player* enemy = nullptr;
            for (auto const& [other, foe] : bg->GetPlayers())
                if (foe && foe->IsInWorld() && foe->IsAlive() && foe->GetBgTeamId() != player->GetBgTeamId() &&
                    (!enemy || player->GetExactDist(foe) < player->GetExactDist(enemy)))
                    enemy = foe;
            AiObjectContext* context = botAI->GetAiObjectContext();
            Unit* target = context->GetValue<Unit*>("current target")->Get();
            LastMovement const& move = context->GetValue<LastMovement&>("last movement")->Get();
            Engine* engine = botAI->GetEngine(botAI->GetState());
            LOG_INFO("playerbots.coa", "coa arena long: arena {} map {} after {} s, {} side {} at {:.1f} {:.1f} {:.1f}, {}{}{}, "
                     "victim {}, target {}, nearest enemy {} at {:.0f} yd {}{}, {} possible targets, last action {}, last "
                     "move to {:.1f} {:.1f} {:.1f} {} s ago",
                     bg->GetInstanceID(), bg->GetMapId(), bg->GetStartTime() / IN_MILLISECONDS, player->GetName(),
                     uint32(player->GetBgTeamId()), player->GetPositionX(), player->GetPositionY(), player->GetPositionZ(),
                     player->isMoving() ? "moving" : "standing", player->IsInCombat() ? " in combat" : "",
                     player->HasStealthAura() ? " stealthed" : "", player->GetVictim() ? player->GetVictim()->GetName() : "none",
                     target ? target->GetName() : "none", enemy ? enemy->GetName() : "none",
                     enemy ? player->GetExactDist(enemy) : 0.0f, enemy && player->IsWithinLOSInMap(enemy) ? "in sight" : "out of sight",
                     enemy && !player->CanSeeOrDetect(enemy) ? " unseen" : "",
                     context->GetValue<GuidVector>("possible targets")->Get().size(),
                     engine ? engine->GetLastExecutedAction() : "none", move.lastMoveToX, move.lastMoveToY, move.lastMoveToZ,
                     move.msTime ? getMSTimeDiff(move.msTime, getMSTime()) / IN_MILLISECONDS : 0);
        }
    }
}

class CoaArenaReadyBattleground : public AllBattlegroundScript
{
public:
    CoaArenaReadyBattleground()
        : AllBattlegroundScript("coa_arena_ready_bg",
                                { ALLBATTLEGROUNDHOOK_ON_BATTLEGROUND_UPDATE, ALLBATTLEGROUNDHOOK_ON_BATTLEGROUND_DESTROY,
                                  ALLBATTLEGROUNDHOOK_ON_BATTLEGROUND_REMOVE_PLAYER_AT_LEAVE,
                                  ALLBATTLEGROUNDHOOK_ON_BATTLEGROUND_END,
                                  ALLBATTLEGROUNDHOOK_ON_BATTLEGROUND_ADD_PLAYER })
    {
    }

    void OnBattlegroundUpdate(Battleground* bg, uint32 diff) override
    {
        if (!bg || !bg->isArena())
            return;
        if (uint32 const at = bg->GetStartTime(); bg->GetStatus() == STATUS_IN_PROGRESS &&
                                                  at / LONG_MATCH_MS != (at - std::min(at, diff)) / LONG_MATCH_MS)
            SayLongMatch(bg);

        ArenaReadyWork work;
        {
            std::lock_guard<std::mutex> lock(StatesLock);
            auto found = States.find(bg->GetInstanceID());
            if (bg->GetStatus() != STATUS_WAIT_JOIN)
            {
                if (found == States.end())
                    return;
                work.despawn = std::move(found->second.pylons);
                States.erase(found);
            }
            else if (Enabled() && bg->GetPlayersSize())
            {
                ArenaReadyState& state = found != States.end() ? found->second : States[bg->GetInstanceID()];
                state.tick += diff;
                if (state.tick < 1000)
                    return;
                state.tick = 0;
                if (!state.spawned && bg->FindBgMap())
                    state.spawned = work.spawn = true;
                Countdown(bg, state, work);
            }
            else
                return;
        }
        if (bg->GetStatus() != STATUS_WAIT_JOIN)
        {
            Apply(bg, work);
            return;
        }

        if (work.spawn)
        {
            std::vector<ObjectGuid> pylons = SpawnPylons(bg);
            bool kept = false;
            {
                std::lock_guard<std::mutex> lock(StatesLock);
                auto found = States.find(bg->GetInstanceID());
                if (found != States.end())
                {
                    found->second.pylons.insert(found->second.pylons.end(), pylons.begin(), pylons.end());
                    kept = true;
                }
            }
            if (!kept)
                Despawn(bg, pylons);
        }

        uint32 const now = GameTime::GetGameTimeMS().count();
        // Nobody should be dead before the gates open: a combatant who arrives dead or falls in the starting
        // room would stay a corpse for the whole match.
        for (auto const& [guid, player] : bg->GetPlayers())
            if (player && player->IsInWorld() && !player->IsAlive() && !player->IsBeingTeleported())
            {
                LOG_INFO("playerbots.coa", "coa arena ready: {} dead in the starting room of arena {} at {:.1f} {:.1f} {:.1f}, raised",
                         player->GetName(), bg->GetInstanceID(), player->GetPositionX(), player->GetPositionY(),
                         player->GetPositionZ());
                player->ResurrectPlayer(1.0f);
                player->SpawnCorpseBones();
            }

        {
            std::lock_guard<std::mutex> lock(StatesLock);
            auto found = States.find(bg->GetInstanceID());
            if (found == States.end())
                return;
            ArenaReadyState& state = found->second;
            for (auto const& [guid, player] : bg->GetPlayers())
            {
                if (state.ready.count(guid) || !player || !player->IsInWorld() || !player->IsAlive())
                    continue;
                auto arrived = state.arrival.find(guid);
                if (arrived == state.arrival.end())
                    arrived = state.arrival.emplace(guid, now).first;
                int32 const elapsed = int32(now - arrived->second);
                bool const settled = elapsed >= BotSettleMs();
                bool const overdue = elapsed >= BotSettleMs() + 12 * IN_MILLISECONDS;
                if (!settled)
                    continue;
                if (!GET_PLAYERBOT_AI(player) || player->IsBeingTeleported() ||
                    (!overdue && player->IsNonMeleeSpellCast(false)))
                    continue;
                state.ready.insert(guid);
            }
            Evaluate(bg, state, work);
        }
        Apply(bg, work);
    }

    void OnBattlegroundAddPlayer(Battleground* bg, Player* player) override
    {
        if (!bg || !player || !bg->isArena())
            return;
        // Solo queues mix the factions in one team: a combatant on the other faction's side takes that side's player
        // faction for the match, so his team mates see him friendly (the arena is free for all, foes stay hostile).
        if (player->GetTeamId(true) != player->GetBgTeamId())
            player->SetFaction(player->GetBgTeamId() == TEAM_ALLIANCE ? 1 : 2);
        {
            std::lock_guard<std::mutex> lock(StatesLock);
            States[bg->GetInstanceID()].arrival[player->GetGUID()] = GameTime::GetGameTimeMS().count();
        }
        LOG_INFO("playerbots.coa",
                 "coa arena join: {} ({}) arena {} map {} type {} status {}, arena side {}, faction {}, alliance {} "
                 "horde {} in the arena, alive {}, health {}/{}, at {:.1f} {:.1f} {:.1f}",
                 player->GetName(), GET_PLAYERBOT_AI(player) ? "bot" : "player", bg->GetInstanceID(), bg->GetMapId(),
                 uint32(bg->GetArenaType()), uint32(bg->GetStatus()), uint32(player->GetBgTeamId()),
                 uint32(player->GetTeamId(true)), bg->GetPlayersCountByTeam(TEAM_ALLIANCE),
                 bg->GetPlayersCountByTeam(TEAM_HORDE), player->IsAlive(), player->GetHealth(), player->GetMaxHealth(),
                 player->GetPositionX(), player->GetPositionY(), player->GetPositionZ());
    }

    void OnBattlegroundRemovePlayerAtLeave(Battleground* bg, Player* player) override
    {
        if (!bg || !player || !bg->isArena())
            return;
        if (player->GetTeamId(true) != player->GetBgTeamId())
            player->SetFactionForRace(player->getRace(true));
        LOG_INFO("playerbots.coa",
                 "coa arena leave: {} ({}) arena {} map {} type {} status {} after {} s, alive {}, health {}/{}, "
                 "in world {}, teleporting {}",
                 player->GetName(), GET_PLAYERBOT_AI(player) ? "bot" : "player", bg->GetInstanceID(), bg->GetMapId(),
                 uint32(bg->GetArenaType()), uint32(bg->GetStatus()), bg->GetStartTime() / IN_MILLISECONDS,
                 player->IsAlive(), player->GetHealth(), player->GetMaxHealth(), player->IsInWorld(),
                 player->IsBeingTeleported());
    }

    void OnBattlegroundEnd(Battleground* bg, TeamId winner) override
    {
        if (!bg || !bg->isArena())
            return;
        std::string roster;
        for (auto const& [guid, player] : bg->GetPlayers())
            if (player)
                roster += " " + player->GetName() + (player->IsAlive() ? "(alive)" : "(dead)");
        LOG_INFO("playerbots.coa", "coa arena end: arena {} map {} type {} winner {} after {} s, alliance alive {}, "
                 "horde alive {}, players{}",
                 bg->GetInstanceID(), bg->GetMapId(), uint32(bg->GetArenaType()), uint32(winner),
                 bg->GetStartTime() / IN_MILLISECONDS, bg->GetAlivePlayersCountByTeam(TEAM_ALLIANCE),
                 bg->GetAlivePlayersCountByTeam(TEAM_HORDE), roster);
    }

    void OnBattlegroundDestroy(Battleground* bg) override
    {
        if (!bg)
            return;
        std::lock_guard<std::mutex> lock(StatesLock);
        States.erase(bg->GetInstanceID());
    }
};

class CoaArenaReadyPylon : public AllGameObjectScript
{
public:
    CoaArenaReadyPylon() : AllGameObjectScript("coa_arena_ready_pylon") {}

    bool CanGameObjectGossipHello(Player* player, GameObject* go) override
    {
        if (!player || !go || go->GetEntry() != PylonEntry())
            return false;
        Battleground* bg = player->GetBattleground();
        if (!bg || !bg->isArena() || bg->GetStatus() != STATUS_WAIT_JOIN)
            return false;

        ArenaReadyWork work;
        bool already = false;
        {
            std::lock_guard<std::mutex> lock(StatesLock);
            auto found = States.find(bg->GetInstanceID());
            if (found == States.end())
                return false;
            ArenaReadyState& state = found->second;
            if (std::find(state.pylons.begin(), state.pylons.end(), go->GetGUID()) == state.pylons.end())
                return false;
            already = !state.ready.insert(player->GetGUID()).second;
            if (!already)
                Evaluate(bg, state, work);
        }
        if (already)
        {
            ChatHandler(player->GetSession()).SendSysMessage("You are already ready.");
            return true;
        }
        Apply(bg, work);
        return true;
    }
};

void CoaPvpOptionsReload();

namespace
{
    std::string ArenaRoster(Battleground* bg)
    {
        std::string roster;
        for (auto const& [guid, player] : bg->GetPlayers())
            if (player)
                roster += " " + player->GetName() + "(side " + std::to_string(uint32(player->GetBgTeamId())) +
                          (player->IsAlive() ? " alive " : " dead ") + std::to_string(player->GetHealth()) + "/" +
                          std::to_string(player->GetMaxHealth()) + " form " +
                          std::to_string(uint32(player->GetShapeshiftForm())) + ")";
        return roster;
    }
}

// Why an arena ends: the state of everyone when the core weighs the winner, and each player kill.
class CoaArenaEndWatch : public ArenaScript
{
public:
    CoaArenaEndWatch() : ArenaScript("coa_arena_end_watch", { ARENAHOOK_ON_BEFORE_CHECK_WIN_CONDITION }) {}

    bool OnBeforeArenaCheckWinConditions(Battleground* const bg) override
    {
        if (bg && bg->GetStatus() == STATUS_IN_PROGRESS &&
            (!bg->GetAlivePlayersCountByTeam(TEAM_ALLIANCE) || !bg->GetAlivePlayersCountByTeam(TEAM_HORDE)))
            LOG_INFO("playerbots.coa", "coa arena win check: arena {} after {} s, alliance alive {}/{}, horde alive {}/{},{}",
                     bg->GetInstanceID(), bg->GetStartTime() / IN_MILLISECONDS, bg->GetAlivePlayersCountByTeam(TEAM_ALLIANCE),
                     bg->GetPlayersCountByTeam(TEAM_ALLIANCE), bg->GetAlivePlayersCountByTeam(TEAM_HORDE),
                     bg->GetPlayersCountByTeam(TEAM_HORDE), ArenaRoster(bg));
        return true;
    }
};

class CoaArenaKillWatch : public PlayerScript
{
public:
    CoaArenaKillWatch() : PlayerScript("coa_arena_kill_watch", { PLAYERHOOK_ON_PVP_KILL }) {}

    void OnPlayerPVPKill(Player* killer, Player* killed) override
    {
        if (!killer || !killed || !killed->InArena())
            return;
        LOG_INFO("playerbots.coa", "coa arena kill: {} killed {} (alive {}, health {}/{}, form {})", killer->GetName(),
                 killed->GetName(), killed->IsAlive(), killed->GetHealth(), killed->GetMaxHealth(),
                 uint32(killed->GetShapeshiftForm()));
    }
};

class CoaArenaReadySettings : public WorldScript
{
public:
    CoaArenaReadySettings() : WorldScript("coa_arena_ready_settings", { WORLDHOOK_ON_AFTER_CONFIG_LOAD }) {}

    void OnAfterConfigLoad(bool /*reload*/) override
    {
        Settings.loaded = false;
        CoaPvpOptionsReload();
    }
};

void AddSC_coa_arena_ready()
{
    new CoaArenaReadySettings();
    new CoaArenaEndWatch();
    new CoaArenaKillWatch();
    new CoaArenaReadyBattleground();
    new CoaArenaReadyPylon();
}
