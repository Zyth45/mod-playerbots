/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

/*
 * CoA World: random bots borrowed by the living-world events (invasions, resource rushes...).
 *
 * One registry for all of them, so a bot is never borrowed twice and each event keeps to its own
 * budget. A borrowed bot near the spot walks there through its usual RPG travel (go grind); one
 * from farther away is brought to a gathering point, only when no real player sees it leave or
 * arrive. Released, it goes back to its usual life, and home if it was brought.
 *
 * World thread only (WorldScript::OnUpdate, commands).
 */

#ifndef COA_WORLD_BOTS_H
#define COA_WORLD_BOTS_H

#include "CoaWorldFreeRules.h"
#include "Define.h"
#include "Position.h"
#include "ObjectGuid.h"
#include "SharedDefines.h"

#include <ctime>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Player;
class Quest;
struct QuestStatusData;

namespace CoaWorld
{
    std::unordered_set<std::string> GoneNames();  // CoaWorldPopulation.cpp: names of deleted rerolls, not given again

    enum BotOwner : uint32
    {
        BOT_OWNER_INVASION_BASE = 100,  // + invasion index
        BOT_OWNER_RUSH = 200,
        BOT_OWNER_PVP_SKIRMISH = 300,
        BOT_OWNER_PVP_DEFENCE_BASE = 400,   // + capital index
        BOT_OWNER_TRAVEL_BASE = 500,        // + route * 2 + dock
        BOT_OWNER_DUNGEON_SIM_BASE = 1000,  // + run id
    };

    struct BorrowRequest
    {
        uint32 mapId = 0;
        Position goal;            // where the bots head for
        Position rally;           // where bots from afar arrive
        uint8 team = TEAM_NEUTRAL;  // TEAM_NEUTRAL: both sides
        bool balanceTeams = false;  // half Alliance, half Horde (when team is TEAM_NEUTRAL)
        uint32 minLevel = 1;
        uint32 maxLevel = 255;
        uint32 count = 0;
        float nearRadius = 500.0f;  // closer than this on the same map: they walk
        bool teleport = true;       // farther: brought to the rally point
        bool holdFar = false;       // farther, with teleport off: borrowed where they stand, for BringBot later
        bool (*filter)(Player*) = nullptr;  // extra condition on the bots (BorrowBots only)
        CoaWorldFreeRules::Purpose purpose = CoaWorldFreeRules::Purpose::Event;
    };

    // The random bots, read in place (RandomPlayerbotMgr::GetAllBots copies the whole map: 2000 nodes a call).
    // World thread only; the loop must not log a bot out while it runs.
    struct RandomBotRange
    {
        std::map<ObjectGuid, Player*>::const_iterator first, last;
        std::map<ObjectGuid, Player*>::const_iterator begin() const { return first; }
        std::map<ObjectGuid, Player*>::const_iterator end() const { return last; }
    };
    RandomBotRange RandomBots();

    // Random bots in the world now.
    uint32 OnlineRandomBots();

    // pct of OnlineRandomBots(), at most max.
    uint32 BotBudget(uint32 pct, uint32 max);

    // Borrows up to request.count bots for owner. Returns how many it got.
    uint32 BorrowBots(uint32 owner, BorrowRequest const& request);

    // Hands back every bot of owner. returnHome: those brought from afar go back where they were.
    void ReleaseBots(uint32 owner, bool returnHome);

    // A character under a PvP ruleset of CoA (High Risk, or War Mode without the PvE marker): the only
    // ones a bot starts an open-world fight with (EnemyPlayerValue, AiPlayerbot.CoaRulesetForBots).
    bool HasPvpRuleset(Player* player);

    // Free for an event: online random bot, alive, out of combat, group, battleground and instance,
    // without a real-player master and not borrowed already. For an event, nor a bot of the guild of a player online.
    bool IsFreeBot(Player* bot, CoaWorldFreeRules::Purpose purpose = CoaWorldFreeRules::Purpose::Event);

    // A bot of the guild of a player online (AiPlayerbot.CoaRecruit.KeepRealGuildBots): no event takes it. World thread
    // only, for what picks its bots without IsFreeBot (the duels before the capitals).
    bool IsLeftToItsPlayers(Player* bot);

    // The same as IsFreeBot for a bot already borrowed, asked again right before it is teleported or logged out for the
    // event: minutes after it was picked, a player or a Dungeon Clear group may have it.
    bool MayLeaveWorld(Player* bot);
    CoaWorldFreeRules::Member RunMember(Player* bot, bool atDoor);

    // Gives up the bots of owner that a player, a group, a queue or another module has taken since, or that a player of
    // their guild came online for. Returns them. The latter, if brought from afar and unseen, go back where they were.
    std::vector<ObjectGuid> ForgetTaken(uint32 owner);

    // Sends that bot (free, checked by the caller) as BorrowBots would. False if it could not go.
    bool SendBot(uint32 owner, Player* bot, BorrowRequest const& request);

    // Brings a bot of owner to "at" on mapId (a landing spot the caller chose), then it heads for goal on its own
    // feet or mount. Not in combat, an instance, a battleground or a group, nor under a real player's eyes where it
    // stands; ReleaseBots(owner, true) takes it back home. False: not now (the caller may try again later).
    bool BringBot(uint32 owner, ObjectGuid guid, uint32 mapId, Position const& at, Position const& goal);
    // Drops the bot from owner's list without touching it (it logs out, for example).
    void ForgetBot(uint32 owner, ObjectGuid guid);

    // The bots owner has now (online or not).
    std::vector<ObjectGuid> BorrowedBots(uint32 owner);

    // Offline holds: a bot logged out by an event (inside a dungeon, aboard a zeppelin) is not logged
    // back in by RandomPlayerbotMgr before HoldBot's time, or ReleaseHold. Memory only: a restart
    // clears them, and each ends by itself at its time.
    void HoldBot(uint32 lowGuid, time_t until);
    void ReleaseHold(uint32 lowGuid);
    bool IsHeld(uint32 lowGuid);

    // Lines of IA MIND's bank (playerbots_coa_live_*, through CoaLive), with our English text as fallback when
    // CoaLive is off or the bank has nothing for the situation.
    using Slots = std::unordered_map<std::string, std::string>;
    std::string WorldLine(Player* reader, char const* situation, Slots const& slots, std::string const& fallback);
    bool BotLine(Player* bot, char const* situation, Slots const& slots);
    // The bank has lines for the situation: BotLine refused by the pace then stays silent, no fixed text instead (3.7).
    bool BankHas(char const* situation);
    // The bank's placeholders for a battleground, its name as the bots say it in their language (CoaWorldBgTalk.h).
    Slots BgSlots(uint32 mapId);
    // A few of owner's bots borrowed since index "from" say a line of the situation (at most "most" of them).
    void BorrowedSay(uint32 owner, size_t from, char const* situation, Slots const& slots, uint32 most);
    // The bots speak French: AiPlayerbot.BotTextLocale = 2 (-1: English, as CoaLive's BotLocale). Tr: the text in
    // that language.
    bool BotsFrench();
    // The bots speak German: AiPlayerbot.BotTextLocale = 3 (the launcher's German, 3.6.1).
    bool BotsGerman();
    // The bots' chat is on (AiPlayerbot.CoaLive.Chat.Enable, the launcher's "Bot chat"): the lines CoA World writes
    // itself are said only then; the actions around them (events, mails) go on either way.
    bool BotChatOn();
    // Dungeon Clear's test-run driver (DungeonClear.TestRun.DriverCharacter, "Dcdriver"): a player session that is
    // not a person (level 1, always GM, invisible). Never counted as a real player here.
    bool IsTestDriver(Player* player);
    inline char const* Tr(char const* en, char const* fr) { return BotsFrench() ? fr : en; }
    // The same with German (AiPlayerbot.BotTextLocale = 3); English for -1, 0 and 2 as above.
    inline char const* Tr(char const* en, char const* fr, char const* de) { return BotsFrench() ? fr : BotsGerman() ? de : en; }
    // The invader of an event in the reader's language (IA MIND's %event, never at the start of a line).
    std::string EventName(Player* reader, std::string const& key);

    // events.jsonl for the dashboard (CoaWorldEvents.cpp): one line, from any thread. Off: returns at once.
    void LogEvent(char const* kind, std::string const& bot, std::string const& text);

    uint32 BorrowedCount(uint32 owner);
    // Borrowed by any CoA World event now (world thread).
    bool IsBorrowedBot(ObjectGuid guid);
    uint32 BorrowedTotal();
}

// For RandomPlayerbotMgr::ProcessBot: a bot held offline by a CoA World event (see HoldBot).
bool CoaWorldIsBotHeld(uint32 lowGuid);

// For RandomPlayerbotMgr::RandomTeleport: a bot moving to a new home in sight of a real player casts its
// hearthstone (the real 10 s spell, to the home just set) instead of not moving. True if it does.
// With AiPlayerbot.CoaWorld.Travel.Enable or .Hearthstone off: a plain bool, false.
bool CoaWorldHearthInstead(Player* bot);

// For the NewRpg quest choice (NewRpgBaseAction, map threads): a quest this bot got stuck on is left aside until its
// quarantine ends (CoaWorldRecovery). With nothing in quarantine: an atomic bool, false.
bool CoaWorldQuestQuarantined(uint32 botLowGuid, uint32 questId);

// For RandomPlayerbotMgr::RandomTeleportForLevel (map threads): narrows the spots of the bot's level to the zones of
// its side's levelling route, mostly on its continent (CoaWorldLeveling). Off, or no spot on the route: unchanged.
void CoaWorldLevelingFilter(Player* bot, std::vector<WorldLocation>& locs);
// For the NewRpg grind spots and quest places (map threads): the subzone there is for levels well above the bot's
// (AreaTable's exploration level above its level + Leveling.AreaGuardLevels): a level 10 bot from Mulgore no longer
// walks into the Barrens' level 20 packs. Off (Leveling.AreaGuard 0), or a subzone without a level: false.
bool CoaWorldAreaTooHigh(Player* bot, uint32 mapId, float x, float y, float z);

// For NewRpgBaseAction::GetQuestPOIPosAndObjectiveIdx (AiPlayerbot.CoaWorld.QuestTriggers): the places of the area
// triggers that give an objective of this quest still to do, near the bot; their objective then goes there instead of
// its POI. within: how near the centre the bot walks. objectiveIdx: the creature objective, or the exploration.
struct CoaWorldTriggerPoi
{
    float x, y, z, within;
    int32 objectiveIdx;
};
void CoaWorldQuestTriggerPois(Player* bot, Quest const* quest, QuestStatusData const& status,
                              std::vector<CoaWorldTriggerPoi>& out);
// The objective index of an exploration given by a trigger (done when the quest is explored).
bool CoaWorldQuestExploreObjective(int32 objectiveIdx);
// AiPlayerbot.CoaWorld.QuestNoProgressSeconds in ms; 0: off.
uint32 CoaWorldQuestNoProgressMs();
// SmartScale's tick time: the AiPlayerbot.CoaWorld.SmartScalePercentile of the core's last ticks (100: the slowest).
uint32 CoaWorldSmartScaleDiff();

// For RandomPlayerbotMgr::AddRandomBots: the accounts with a character in a real player's zone go first
// (AiPlayerbot.CoaWorld.Density). Off: returns at once.
void CoaWorldDensityOrderAccounts(std::vector<uint32>& accounts);

// For RandomPlayerbotMgr::AddRandomBots: the order in which these characters (levels, guids, already shuffled) log
// in on a self-found realm: the leveling bands below their floor first (AiPlayerbot.CoaWorld.Population), those
// already in the world last. Empty: keep the order (off, or not a self-found realm).
std::vector<std::size_t> CoaWorldPopulationLoginOrder(std::vector<uint32> const& levels,
                                                      std::vector<uint32> const& guids,
                                                      std::vector<bool> const& inWorld);

// This bot is a character another bot started (Rerolls on): it keeps its level at its first login.
bool CoaWorldPopulationIsReroll(Player* bot);

// The XP rate of this random bot: `rate` (AiPlayerbot.RandomBotXPRate), or Population.RerollXpRateBelow20 for a
// character a bot started (Rerolls on) under level 20. Map threads.
float CoaWorldPopulationXpRate(Player* bot, float rate);

// A bot Population sent offline (Rerolls on) is in a fight or a battleground: its logout waits.
bool CoaWorldPopulationStillBusy(Player* bot);

#endif
