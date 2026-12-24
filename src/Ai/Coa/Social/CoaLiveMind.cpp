/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaLiveMind.h"
#include "CoaWorldFile.h"
#include "CoaLive.h"

#include "CoaLiveMindRules.h"
#include "DBCStores.h"
#include "GameTime.h"
#include "Group.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "RandomPlayerbotMgr.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "World.h"

#include <atomic>
#include <mutex>
#include <unordered_map>

namespace
{
struct Held
{
    ObjectGuid player;
    uint64 untilMs = 0;
};

// Written on the world thread (StartHold), read by the bots' map threads (HoldTick): nothing is called under it.
std::mutex holdLock;
std::unordered_map<uint64, Held> holds;  // by the bot's raw guid
std::atomic<uint32> holdCount{0};        // no lock at all for the bots nobody talks with

std::mutex eventLock;
std::vector<CoaLiveMind::Event> events;
constexpr size_t EVENTS_MAX = 2000;

uint64 NowMs() { return uint64(GameTime::GetGameTimeMS().count()); }

bool Random(Player* p) { return p && sRandomPlayerbotMgr.IsRandomBot(p); }

std::string ZoneName(Player* p)
{
    AreaTableEntry const* zone = sAreaTableStore.LookupEntry(p->GetZoneId());
    return zone ? std::string(zone->area_name[sWorld->GetDefaultDbcLocale()]) : std::string();
}

// A bot and a real player: the bot first; false when it is not such a pair.
bool Pair(Player* a, Player* b, Player*& bot, Player*& player)
{
    if (Random(a) && IsRealPlayer(b))
        bot = a, player = b;
    else if (Random(b) && IsRealPlayer(a))
        bot = b, player = a;
    else
        return false;
    return true;
}

bool EventsOn() { return sPlayerbotAIConfig.coaMindEvents; }
}  // namespace

namespace CoaLiveMind
{
void StartHold(Player* bot, Player* player)
{
    if (!bot || !player)
        return;
    bool const sameGroup = CoaLive::InPlayersGroup(bot, player);
    if (!CoaLiveMindRules::MayHold(sPlayerbotAIConfig.coaMindHold && sPlayerbotAIConfig.coaMindHoldSeconds, Random(bot),
                                   sameGroup, false))
        return;
    std::lock_guard<std::mutex> guard(holdLock);
    if (holds.size() > CoaLiveMindRules::TABLE_MAX)
        holds.clear();
    holds[bot->GetGUID().GetRawValue()] = {player->GetGUID(), NowMs() + uint64(sPlayerbotAIConfig.coaMindHoldSeconds) * 1000};
    holdCount.store(uint32(holds.size()), std::memory_order_relaxed);
}

bool HoldTick(Player* bot)
{
    if (!bot || !holdCount.load(std::memory_order_relaxed))
        return false;
    Held held;
    {
        std::lock_guard<std::mutex> guard(holdLock);
        auto it = holds.find(bot->GetGUID().GetRawValue());
        if (it == holds.end())
            return false;
        held = it->second;
    }
    // The player is read only when on the bot's map, so on this thread.
    Player* player = ObjectAccessor::FindPlayer(held.player);
    CoaLiveMindRules::HoldState s;
    s.on = sPlayerbotAIConfig.coaMindHold;
    s.inCombat = bot->IsInCombat();
    s.alive = bot->IsAlive();
    s.playerThere = player && player->IsInWorld() && bot->IsInWorld() && player->GetMapId() == bot->GetMapId() &&
                    player->GetInstanceId() == bot->GetInstanceId();
    s.inPlayersGroup = s.playerThere && CoaLive::InPlayersGroup(bot, player);
    s.distance = s.playerThere ? bot->GetDistance(player) : 0.0f;
    s.travelling = bot->IsInFlight() || bot->IsBeingTeleported() || bot->HasUnitState(UNIT_STATE_IN_FLIGHT);
    s.ordered = bot->GetGroup() != nullptr;  // it joined a group: what the group asks comes first
    if (CoaLiveMindRules::Check(s, NowMs(), held.untilMs) != CoaLiveMindRules::Hold::Keep)
    {
        std::lock_guard<std::mutex> guard(holdLock);
        auto it = holds.find(bot->GetGUID().GetRawValue());
        if (it != holds.end() && it->second.untilMs == held.untilMs)
            holds.erase(it);
        holdCount.store(uint32(holds.size()), std::memory_order_relaxed);
        return false;
    }
    if (bot->isMoving())
        bot->StopMoving();
    if (!bot->HasInArc(float(M_PI) / 6.0f, player))
        bot->SetFacingToObject(player);
    return true;
}

void QueueEvent(uint32 botGuid, uint32 playerGuid, std::string const& key, std::string const& detail)
{
    if (!botGuid || !playerGuid || !CoaLiveMindRules::EventKey(key) || !EventsOn())
        return;
    std::lock_guard<std::mutex> guard(eventLock);
    if (events.size() < EVENTS_MAX)
        events.push_back({botGuid, playerGuid, key, detail.substr(0, 80)});
}

std::vector<Event> TakeEvents()
{
    std::vector<Event> out;
    std::lock_guard<std::mutex> guard(eventLock);
    out.swap(events);
    return out;
}
}  // namespace CoaLiveMind

namespace
{
// A duel between a bot and a real player, won by one of them (not fled, not stopped).
class CoaLiveMindPlayerScript : public PlayerScript
{
public:
    CoaLiveMindPlayerScript()
        : PlayerScript("CoaLiveMindPlayerScript", {PLAYERHOOK_ON_DUEL_END, PLAYERHOOK_ON_SPELL_CAST})
    {
    }

    void OnPlayerDuelEnd(Player* winner, Player* loser, DuelCompleteType type) override
    {
        Player* bot = nullptr;
        Player* player = nullptr;
        if (type != DUEL_WON || !EventsOn() || !winner || !loser || !Pair(winner, loser, bot, player))
            return;
        CoaLiveMind::QueueEvent(bot->GetGUID().GetCounter(), player->GetGUID().GetCounter(),
                                bot == winner ? "duel_won" : "duel_lost", ZoneName(bot));
    }

    // A real player casts a resurrection on a dead bot.
    void OnPlayerSpellCast(Player* player, Spell* spell, bool /*skipCheck*/) override
    {
        if (!EventsOn() || !player || !spell || !IsRealPlayer(player))
            return;
        SpellInfo const* info = spell->GetSpellInfo();
        if (!info || !(info->HasEffect(SPELL_EFFECT_RESURRECT) || info->HasEffect(SPELL_EFFECT_RESURRECT_NEW)))
            return;
        Unit* target = spell->m_targets.GetUnitTarget();
        Player* bot = target ? target->ToPlayer() : nullptr;
        if (!Random(bot) || bot->IsAlive())
            return;
        CoaLiveMind::QueueEvent(bot->GetGUID().GetCounter(), player->GetGUID().GetCounter(), "rez", ZoneName(bot));
    }
};

// The last encounter of a dungeon: each real player of the map and the random bots of its group there.
class CoaLiveMindGlobalScript : public GlobalScript
{
public:
    CoaLiveMindGlobalScript() : GlobalScript("CoaLiveMindGlobalScript", {GLOBALHOOK_ON_AFTER_UPDATE_ENCOUNTER_STATE}) {}

    void OnAfterUpdateEncounterState(Map* map, EncounterCreditType type, uint32 creditEntry, Unit* /*source*/,
                                     Difficulty /*difficulty*/, std::list<DungeonEncounter const*> const* /*encounters*/,
                                     uint32 dungeonCompleted, bool /*updated*/) override
    {
        CoaWorldFile::NoteEncounter(map, uint32(type), creditEntry);  // world.json "groups", with or without CoA Mind
        if (!dungeonCompleted || !map || !map->IsDungeon() || !EventsOn())
            return;
        std::string const name = map->GetMapName();
        for (auto const& ref : map->GetPlayers())
        {
            Player* player = ref.GetSource();
            Group* group = player ? player->GetGroup() : nullptr;
            if (!group || !IsRealPlayer(player))
                continue;
            for (GroupReference* m = group->GetFirstMember(); m; m = m->next())
            {
                Player* bot = m->GetSource();
                if (Random(bot) && bot->GetMap() == map)
                    CoaLiveMind::QueueEvent(bot->GetGUID().GetCounter(), player->GetGUID().GetCounter(), "dungeon", name);
            }
        }
    }
};
}  // namespace

void AddSC_coa_live_mind()
{
    new CoaLiveMindPlayerScript();
    new CoaLiveMindGlobalScript();
}
