/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

/*
 * CoA World: a few level 60 bots live for PvP. RegularsPct of them, shared between the sides and the classes, always the
 * same: they take the places first in battlegrounds of bots, simulated or real, shop first and keep their honor for the
 * better pieces. The random bots wear the best rated arena title they earned; the core gives it (RatedSoloArena.Title.*),
 * nothing is given here.
 */

#include "CoaWorldPvpRegulars.h"
#include "CoaWorldPvpRegularsRules.h"

#include "CoaWorldBots.h"

#include "Config.h"
#include "DBCStores.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "Player.h"
#include "Playerbots.h"
#include "RandomPlayerbotMgr.h"
#include "ScriptMgr.h"
#include "Timer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <ctime>
#include <mutex>
#include <shared_mutex>
#include <unordered_set>
#include <utility>
#include <vector>

namespace
{
namespace Rules = CoaWorldPvpRegularsRules;

constexpr char const* PCT_KEY = "AiPlayerbot.CoaWorld.Pvp.RegularsPct";
constexpr uint32 FIRST_PASS_MS = 2 * MINUTE * IN_MILLISECONDS;  // the bot accounts are known by then
constexpr uint32 PASS_MS = HOUR * IN_MILLISECONDS;
// CharTitles.dbc, best first: Gladiator, Duelist, Rival, Challenger.
constexpr std::array<uint32, 4> ARENA_TITLES = { 42, 43, 44, 45 };

uint32 pct = 0;
uint32 timer = 0;
bool picked = false;  // once at least since the last settings
std::shared_mutex regularsLock;
std::unordered_set<uint32> regulars;
std::atomic<bool> anyRegular{ false };

void Set(std::unordered_set<uint32> guids)
{
    std::unique_lock<std::shared_mutex> guard(regularsLock);
    regulars = std::move(guids);
    anyRegular = !regulars.empty();
}

void PickRegulars()
{
    std::vector<uint32> const& accounts = sRandomPlayerbotMgr.CoaLoginAccounts();
    if (accounts.empty())
        return;  // not known yet: at the next short pass
    picked = true;
    std::unordered_set<uint32> const loginAccounts(accounts.begin(), accounts.end());
    std::vector<Rules::Candidate> all;
    // Online or not: a bot out of the rotation for a while stays one of them.
    if (QueryResult result = CharacterDatabase.Query("SELECT `guid`, `account`, `race`, `class` FROM `characters` WHERE `level` >= 60"))
        do
        {
            Field* fields = result->Fetch();
            if (loginAccounts.contains(fields[1].Get<uint32>()))
                all.push_back({ fields[0].Get<uint32>(),
                                uint8(Player::TeamIdForRace(fields[2].Get<uint8>()) == TEAM_ALLIANCE ? 0 : 1),
                                fields[3].Get<uint8>() });
        } while (result->NextRow());
    std::vector<uint32> const chosen = Rules::Pick(all, pct);
    LOG_INFO("playerbots.coa", "CoA World: {} PvP regulars among {} level 60 bots", chosen.size(), all.size());
    Set({ chosen.begin(), chosen.end() });
}

void WearTitles()
{
    std::vector<CharTitlesEntry const*> titles;
    for (uint32 id : ARENA_TITLES)
        if (CharTitlesEntry const* title = sCharTitlesStore.LookupEntry(id))
            titles.push_back(title);
    for (auto const& [guid, bot] : CoaWorld::RandomBots())
    {
        if (!bot || !bot->IsInWorld())
            continue;
        uint32 const chosen = bot->GetUInt32Value(PLAYER_CHOSEN_TITLE);
        bool const ours = !chosen || std::any_of(titles.begin(), titles.end(),
                                                 [chosen](CharTitlesEntry const* t) { return t->bit_index == chosen; });
        if (!ours)
            continue;  // another title it was given to wear
        for (CharTitlesEntry const* title : titles)
            if (bot->HasTitle(title))
            {
                if (title->bit_index != chosen)
                    bot->SetCurrentTitle(title);
                break;
            }
    }
}

void LoadSettings()
{
    pct = std::min<uint32>(sConfigMgr->GetOption<uint32>(PCT_KEY, Rules::DefaultPct, false), 100);
    if (!pct)
        Set({});
    timer = 0;
    picked = false;
}

class CoaWorldPvpRegularsWorldScript : public WorldScript
{
public:
    CoaWorldPvpRegularsWorldScript()
        : WorldScript("CoaWorldPvpRegularsWorldScript",
                      { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_UPDATE })
    {
    }

    void OnAfterConfigLoad(bool reload) override
    {
        if (reload)
            LoadSettings();
    }

    void OnStartup() override { LoadSettings(); }

    void OnUpdate(uint32 diff) override
    {
        if (!pct)
            return;
        timer += diff;
        if (timer < (picked ? PASS_MS : FIRST_PASS_MS))
            return;
        timer = 0;
        PickRegulars();
        WearTitles();
    }
};
}  // namespace

bool CoaWorldIsPvpRegular(uint32 guid)
{
    if (!anyRegular)
        return false;
    std::shared_lock<std::shared_mutex> guard(regularsLock);
    return regulars.contains(guid);
}

bool CoaWorldPvpRegularsFirst(uint32 guid, uint32 level)
{
    return Rules::TakesPlace(anyRegular, CoaWorldIsPvpRegular(guid), level, Rules::Turn(guid, uint32(time(nullptr) / MINUTE)));
}

void AddSC_coa_world_pvp_regulars() { new CoaWorldPvpRegularsWorldScript(); }
