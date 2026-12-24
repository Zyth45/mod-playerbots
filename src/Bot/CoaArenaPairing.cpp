/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaArenaPairing.h"

#include "ArenaSeasonMgr.h"
#include "ArenaTeam.h"
#include "ArenaTeamMgr.h"
#include "Battleground.h"
#include "BattlegroundMgr.h"
#include "CharacterCache.h"
#include "CoaArenaPairRules.h"
#include "CoaArenaRules.h"
#include "CoaBotLoan.h"
#include "CoaSpecialization.h"
#include "CoaWorldBots.h"
#include "DBCStores.h"
#include "GameTime.h"
#include "Group.h"
#include "LFGMgr.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "PlayerbotOperations.h"
#include "PlayerbotWorldThreadProcessor.h"
#include "Playerbots.h"
#include "RandomBotLevelMgr.h"
#include "RandomPlayerbotFactory.h"
#include "RandomPlayerbotMgr.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
constexpr uint32 PASS_MS = 5 * IN_MILLISECONDS;
constexpr int64 GATHER_SECONDS = 30;      // for the groups to be made and brought together
constexpr int64 JOIN_SECONDS = 15;        // for the core to take the packet
constexpr int64 RETRY_SECONDS = 60;       // a team whose group was not made, or that the core refused
constexpr int64 FRESH_SECONDS = 2 * MINUTE;  // for a captain that queues its team itself to do it, its group made
constexpr uint32 REFUSED_MS = 3 * MINUTE * IN_MILLISECONDS;
constexpr int64 REPORT_SECONDS = 10 * MINUTE;
constexpr uint32 LOGIN_DELAY_MS = 120 * IN_MILLISECONDS;  // as BGJoinAction

struct FormatOf
{
    ArenaType type;
    BattlegroundQueueTypeId queue;
    char const* name;
};
constexpr std::array<FormatOf, 3> FORMATS{{{ARENA_TYPE_2v2, BATTLEGROUND_QUEUE_2v2, "2v2"},
                                           {ARENA_TYPE_3v3, BATTLEGROUND_QUEUE_3v3, "3v3"},
                                           {ARENA_TYPE_5v5, BATTLEGROUND_QUEUE_5v5, "5v5"}}};

// Teams on their way to the queue: two that play each other, or one for a team that waits there.
struct Sent
{
    std::size_t format;
    std::vector<uint32> teams;
    std::vector<ObjectGuid> members;  // of all of them
    int64 at;
    bool forPlayer = false;  // a team that only plays against a player
    bool joined = false;     // their packets are sent
};

struct Report
{
    uint32 passes = 0;
    uint64 totalUs = 0;
    uint64 maxUs = 0;
    uint32 pairs = 0;
    uint32 forPlayers = 0;
    uint32 alone = 0;
    uint32 failed = 0;
};

// World thread only.
std::array<uint32, 3> matches{};
std::vector<Sent> sent;
std::unordered_map<uint32, int64> sentAt;   // team -> the last time it was sent
std::unordered_map<uint32, int64> retryAt;  // team -> not before, its group was not made
struct FormedGroup
{
    ObjectGuid group;
    int64 at = 0;
};
std::unordered_map<uint32, FormedGroup> formed;  // team -> the group made for its matches
Report report;
int64 reportedAt = 0;

std::mutex playingLock;
std::unordered_set<uint32> playing;  // the teams that play the matches of bots
std::unordered_map<uint32, uint32> refusedAtMs;  // team -> its group was not made
std::unordered_set<ObjectGuid> away;  // their members at an event or lent: they live by it meanwhile

bool IsBotAccount(ObjectGuid guid)
{
    return sPlayerbotAIConfig.IsInRandomAccountList(sCharacterCache->GetCharacterAccountIdByGuid(guid));
}

// Whether the bot may leave what it does for a match. Nothing a player counts on, and nothing the core refuses.
bool IsReady(Player* bot)
{
    if (!bot || !bot->IsInWorld() || !bot->IsAlive() || bot->IsInCombat() || bot->IsInFlight() ||
        bot->IsBeingTeleported() || bot->InBattleground() || bot->InBattlegroundQueue() ||
        !bot->HasFreeBattlegroundQueueId() || bot->GetLevel() < RandomPlayerbotFactory::ArenaTeamMinLevel())
        return false;
    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (!botAI || IsRealPlayer(botAI->GetMaster()) || botAI->HasGameClientMaster() ||
        CoaArenaPairing::InGroupOfPlayer(bot))
        return false;
    if (!bot->GetMap() || bot->GetMap()->Instanceable())
        return false;
    ObjectGuid const guid = bot->GetGUID();
    return sLFGMgr->GetState(guid) == lfg::LFG_STATE_NONE && !CoaLfgOfferedToOther(bot, nullptr) &&
           !CoaBotLoan::IsWorldBotLent(guid) && !CoaWorld::IsBorrowedBot(guid) &&
           !CoaWorld::IsHeld(guid.GetCounter()) && !RandomBotLevelMgr::IsHeld(guid);
}

// The members a team would play with now, its captain first; empty when it cannot.
std::vector<Player*> LineUp(ArenaTeam* team)
{
    Player* captain = ObjectAccessor::FindConnectedPlayer(team->GetCaptain());
    if (!IsReady(captain) ||
        getMSTimeDiff(captain->GetInGameTime(), GameTime::GetGameTimeMS().count()) < LOGIN_DELAY_MS)
        return {};
    std::vector<Player*> lineUp{captain};
    bool const grouped = CoaArenaPairing::LeadsTeamGroup(captain, team);
    for (ArenaTeamMember const& member : team->GetMembers())
    {
        if (lineUp.size() >= team->GetType())
            break;
        if (member.Guid == team->GetCaptain() || (grouped && !captain->GetGroup()->IsMember(member.Guid)))
            continue;
        if (Player* player = ObjectAccessor::FindConnectedPlayer(member.Guid); IsReady(player))
            lineUp.push_back(player);
    }
    if (lineUp.size() < team->GetType())
        return {};
    return lineUp;
}

// Its matchmaking rating in the queue (ArenaTeam::GetAverageMMR), with that line-up; without, of its first members.
uint32 RatingOf(ArenaTeam* team, std::vector<Player*> const& lineUp)
{
    uint32 sum = 0;
    uint32 count = 0;
    for (ArenaTeamMember const& member : team->GetMembers())
        if (lineUp.empty() ? count < team->GetType()
                           : std::any_of(lineUp.begin(), lineUp.end(),
                                         [&](Player* player) { return player->GetGUID() == member.Guid; }))
        {
            sum += member.MatchMakerRating;
            ++count;
        }
    return count ? sum / count : 0;
}

CoaArenaPairs::Team TeamOf(ArenaTeam* team, uint32 rating, bool forPlayers)
{
    auto const at = sentAt.find(team->GetId());
    return {team->GetId(), rating, team->GetPreviousOpponents(), at != sentAt.end() ? at->second : 0, forPlayers};
}

// A team that only plays against a player, and none waits: its bots leave the queue, and once out of a match they go back
// to their lives, each on its own. A group they made themselves stays. leavesQueue: false for a team that plays, whose
// place in the queue is counted.
void Release(ArenaTeam* team, FormatOf const& of, bool leavesQueue = true)
{
    if (std::any_of(sent.begin(), sent.end(), [&](Sent const& way)
                    { return std::find(way.teams.begin(), way.teams.end(), team->GetId()) != way.teams.end(); }))
        return;
    // The group made for its matches, else the first one of its members.
    auto const made = formed.find(team->GetId());
    Group* group = nullptr;
    for (ArenaTeamMember const& member : team->GetMembers())
        if (Player* player = ObjectAccessor::FindConnectedPlayer(member.Guid))
            if (Group* its = player->GetGroup();
                its && (!group || (made != formed.end() && its->GetGUID() == made->second.group)))
                group = its;
    if (!group || group->isBGGroup() || group->GetMembersCount() > uint32(of.type) ||
        !std::all_of(group->GetMemberSlots().begin(), group->GetMemberSlots().end(),
                     [&](Group::MemberSlot const& slot)
                     { return team->IsMember(slot.guid) && IsBotAccount(slot.guid); }))
        return;

    BattlegroundQueue& queue = sBattlegroundMgr->GetBattlegroundQueue(of.queue);
    bool ready = true;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* player = ref->GetSource();
        GroupQueueInfo info;
        if (leavesQueue && player && player->InBattlegroundQueue() && queue.GetPlayerGroupInfoData(player->GetGUID(), &info) &&
            info.IsRated && !info.IsInvitedToBGInstanceGUID)
        {
            // As BGStatusAction leaves a queue.
            WorldPacket* packet = new WorldPacket(CMSG_BATTLEFIELD_PORT, 20);
            *packet << uint8(of.type) << uint8(0) << uint32(BattlegroundMgr::BGTemplateId(of.queue)) << uint16(0x1F90)
                    << uint8(0);
            player->GetSession()->QueuePacket(packet);
        }
        ready = ready && IsReady(player);
    }
    if (!ready || made == formed.end() || made->second.group != group->GetGUID())
        return;
    formed.erase(made);
    group->Disband();
}

// Queues a formed team, as its captain did at the battlemaster (BGJoinAction::JoinQueue).
void Join(ArenaTeam* team, Player* captain)
{
    for (GroupReference* ref = captain->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        if (Player* member = ref->GetSource())
            if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(member))
                botAI->CoaCheckGearSoon();
    // The core reads the battlemaster and does not look for it.
    ObjectGuid const master = sRandomPlayerbotMgr.GetBattleMasterGUID(captain, BATTLEGROUND_AA);
    WorldPacket* packet = new WorldPacket(CMSG_BATTLEMASTER_JOIN_ARENA, 20);
    *packet << (master ? master : captain->GetGUID()) << uint8(team->GetSlot()) << uint8(1) << uint8(1);
    captain->GetSession()->QueuePacket(packet);
}

// Whether a team with a player waits for a match in the queue of the format.
bool PlayerWaits(std::size_t format)
{
    BattlegroundQueue& queue = sBattlegroundMgr->GetBattlegroundQueue(FORMATS[format].queue);
    for (uint32 side : {BG_QUEUE_PREMADE_ALLIANCE, BG_QUEUE_PREMADE_HORDE})
        for (GroupQueueInfo const* group : queue.m_QueuedGroups[CoaArenaPairing::Bracket()][side])
            if (group->IsRated && group->Players.size() == uint32(FORMATS[format].type) &&
                !group->IsInvitedToBGInstanceGUID &&
                std::any_of(group->Players.begin(), group->Players.end(),
                            [](ObjectGuid const& guid) { return !IsBotAccount(guid); }))
                return true;
    return false;
}

// A player joined the team after its bots were grouped for a match: they no longer play without the player, and would stay
// in that group, out of the battlegrounds. One the player is in stays.
void ReleaseJoinedByPlayer()
{
    std::vector<uint32> teams;
    for (auto const& [teamId, group] : formed)
        teams.push_back(teamId);
    for (uint32 teamId : teams)
        if (ArenaTeam* team = sArenaTeamMgr->GetArenaTeamById(teamId); team && RandomPlayerbotFactory::HasPlayerMember(team))
            for (FormatOf const& of : FORMATS)
                if (uint32(of.type) == team->GetType())
                    Release(team, of);
}

// When the captains queue their teams themselves: the groups that have no match to go to are disbanded, or their captains
// would lead them for good, out of the battlegrounds. Not one just made, or just out of a match: its captain queues it on
// its next try.
void ReleaseIdle(int64 now)
{
    std::erase_if(formed, [](auto const& each) { return !sArenaTeamMgr->GetArenaTeamById(each.first); });
    for (auto& [teamId, group] : formed)
        if (Player* captain = ObjectAccessor::FindConnectedPlayer(sArenaTeamMgr->GetArenaTeamById(teamId)->GetCaptain());
            captain && captain->InBattleground())
            group.at = now;
    auto const settled = [now](ArenaTeam* team)
    {
        auto const made = formed.find(team->GetId());
        return made != formed.end() && now - made->second.at >= FRESH_SECONDS;
    };
    for (std::size_t format = 0; format < FORMATS.size(); ++format)
    {
        FormatOf const& of = FORMATS[format];
        if (!PlayerWaits(format))
            for (ArenaTeam* team : RandomPlayerbotFactory::ArenaTeamsForPlayers(of.type))
                if (settled(team))
                    Release(team, of);
        BattlegroundInfo const& info = sRandomPlayerbotMgr.BattlegroundData[of.queue][CoaArenaPairing::Bracket()];
        if (!CoaArenaRules::PlacesOpen(info.ratedArenaBotCount + info.ratedArenaPlayerCount, uint32(of.type),
                                       info.activeRatedArenaQueue, info.ratedArenaInstanceCount))
            for (ArenaTeam* team : RandomPlayerbotFactory::ArenaTeamsToPlay(of.type))
                if (settled(team))
                    Release(team, of, false);
    }
}

// Joins the teams of one Sent once all their groups are made. False: it is over, one way or the other.
bool Advance(Sent& way, int64 now)
{
    std::vector<std::pair<ArenaTeam*, Player*>> captains;
    bool ready = true;
    bool inQueue = true;
    for (uint32 teamId : way.teams)
    {
        ArenaTeam* team = sArenaTeamMgr->GetArenaTeamById(teamId);
        Player* captain = team ? ObjectAccessor::FindConnectedPlayer(team->GetCaptain()) : nullptr;
        inQueue = inQueue && captain && (captain->InBattlegroundQueue() || captain->InBattleground());
        ready = ready && captain && CoaArenaPairing::LeadsTeamGroup(captain, team) && !LineUp(team).empty();
        captains.emplace_back(team, captain);
    }
    if (way.joined && inQueue)
        return false;
    // The player it was sent for left the queue or has a match, or one joined a team meanwhile: who queues it is theirs
    // to say.
    if (!way.joined && ((way.forPlayer && !PlayerWaits(way.format)) ||
                        std::any_of(captains.begin(), captains.end(), [](auto const& each)
                                    { return each.first && RandomPlayerbotFactory::HasPlayerMember(each.first); })))
        return false;
    if (way.joined || !ready)
    {
        if (now - way.at < (way.joined ? JOIN_SECONDS : GATHER_SECONDS))
            return true;
        ++report.failed;
        for (uint32 teamId : way.teams)
            retryAt[teamId] = now + RETRY_SECONDS;
        return false;
    }
    for (auto const& [team, captain] : captains)
        Join(team, captain);
    way.joined = true;
    way.at = now;
    return true;
}

void Send(std::size_t format, std::vector<ArenaTeam*> const& teams, bool forPlayer, int64 now)
{
    Sent way{format, {}, {}, now, forPlayer};
    for (ArenaTeam* team : teams)
    {
        std::vector<Player*> const lineUp = LineUp(team);
        if (lineUp.empty())
            return;
        way.teams.push_back(team->GetId());
        std::vector<ObjectGuid> others;
        for (Player* member : lineUp)
        {
            way.members.push_back(member->GetGUID());
            if (member != lineUp.front())
                others.push_back(member->GetGUID());
        }
        if (!CoaArenaPairing::LeadsTeamGroup(lineUp.front(), team))
            PlayerbotWorldThreadProcessor::instance().QueueOperation(std::make_unique<ArenaGroupFormationOperation>(
                team->GetCaptain(), others, team->GetType(), team->GetId(), team->GetName()));
    }
    for (uint32 teamId : way.teams)
        sentAt[teamId] = now;
    if (Advance(way, now))
        sent.push_back(std::move(way));
}

// The teams of the format in the queue, with the matches running there.
void ReadQueue(FormatOf const& of, CoaArenaPairs::Format& format, std::unordered_set<uint32>& instances)
{
    BattlegroundQueue& queue = sBattlegroundMgr->GetBattlegroundQueue(of.queue);
    uint32 const bracket = CoaArenaPairing::Bracket();
    uint32 const now = GameTime::GetGameTimeMS().count();
    for (uint32 side : {BG_QUEUE_PREMADE_ALLIANCE, BG_QUEUE_PREMADE_HORDE})
        for (GroupQueueInfo const* group : queue.m_QueuedGroups[bracket][side])
        {
            // The rated solo queue goes its own way.
            if (!group->IsRated || group->Players.size() != uint32(of.type))
                continue;
            if (group->IsInvitedToBGInstanceGUID)
            {
                instances.insert(group->IsInvitedToBGInstanceGUID);
                continue;
            }
            CoaArenaPairs::Queued queued;
            queued.team = {group->ArenaTeamId, group->ArenaMatchmakerRating, group->PreviousOpponentsTeamId};
            queued.withPlayer = std::any_of(group->Players.begin(), group->Players.end(),
                                            [](ObjectGuid const& guid) { return !IsBotAccount(guid); });
            queued.seconds = getMSTimeDiff(group->JoinTime, now) / IN_MILLISECONDS;
            format.queued.push_back(queued);
        }
}

void Pass(std::size_t which, int64 now, std::unordered_set<uint32>& plays, std::unordered_set<ObjectGuid>& gone)
{
    FormatOf const& of = FORMATS[which];
    CoaArenaPairs::Format format;
    std::unordered_set<uint32> instances;
    ReadQueue(of, format, instances);
    bool const players = std::any_of(format.queued.begin(), format.queued.end(),
                                     [](CoaArenaPairs::Queued const& queued) { return queued.withPlayer; });
    bool const onWay = std::any_of(sent.begin(), sent.end(), [&](Sent const& way) { return way.format == which; });
    std::vector<ArenaTeam*> const others = RandomPlayerbotFactory::ArenaTeamsForPlayers(of.type);
    if (!players)
        for (ArenaTeam* team : others)
            Release(team, of);
    if (!matches[which] && !players && !onWay && format.queued.empty())
        return;

    format.target = CoaArenaPairs::Target(matches[which]);
    std::vector<ArenaTeam*> free;
    std::vector<ArenaTeam*> teams = RandomPlayerbotFactory::ArenaTeamsToPlay(of.type);
    std::size_t const toPlay = teams.size();
    if (players)
        teams.insert(teams.end(), others.begin(), others.end());
    for (std::size_t i = 0; i < teams.size(); ++i)
    {
        ArenaTeam* team = teams[i];
        bool const forPlayers = i >= toPlay;
        uint32 const teamId = team->GetId();
        if (matches[which] && !forPlayers)
        {
            plays.insert(teamId);
            for (ArenaTeamMember const& member : team->GetMembers())
                if (CoaWorld::IsBorrowedBot(member.Guid) || CoaBotLoan::IsWorldBotLent(member.Guid))
                    gone.insert(member.Guid);
        }
        for (ArenaTeamMember const& member : team->GetMembers())
            if (Player* player = ObjectAccessor::FindConnectedPlayer(member.Guid))
                if (Battleground* bg = player->GetBattleground(); bg && bg->isArena() && bg->isRated() &&
                    bg->GetArenaType() == of.type && bg->GetStatus() < STATUS_WAIT_LEAVE)
                    instances.insert(bg->GetInstanceID());

        std::vector<Player*> const lineUp = LineUp(team);
        CoaArenaPairs::Team const one = TeamOf(team, RatingOf(team, lineUp), forPlayers);
        if (!forPlayers)
            format.teams.push_back(one);
        auto const inQueue = [&] { return std::any_of(format.queued.begin(), format.queued.end(),
            [&](CoaArenaPairs::Queued const& queued) { return queued.team.id == teamId; }); };
        if (std::any_of(sent.begin(), sent.end(), [&](Sent const& way)
                        { return std::find(way.teams.begin(), way.teams.end(), teamId) != way.teams.end(); }))
        {
            if (!inQueue())
                format.queued.push_back({one});
            continue;
        }
        auto const retry = retryAt.find(teamId);
        // A bot of a team of another format too, on its way to a match there.
        bool const taken = std::any_of(lineUp.begin(), lineUp.end(), [](Player* player)
        {
            return std::any_of(sent.begin(), sent.end(), [&](Sent const& way)
            { return std::find(way.members.begin(), way.members.end(), player->GetGUID()) != way.members.end(); });
        });
        if (lineUp.empty() || taken || (retry != retryAt.end() && retry->second > now))
            continue;
        format.free.push_back(one);
        free.push_back(team);
    }
    format.running = instances.size();

    CoaArenaPairs::Limits const limits{
        sBattlegroundMgr->GetMaxRatingDifference(), sBattlegroundMgr->GetRatingDiscardTimer() / IN_MILLISECONDS,
        sWorld->getIntConfig(CONFIG_ARENA_PREV_OPPONENTS_DISCARD_TIMER) / IN_MILLISECONDS};
    std::vector<ArenaTeam*> chosen;
    bool forPlayer = false;
    for (std::size_t team : CoaArenaPairs::Choose(format, limits))
    {
        chosen.push_back(free[team]);
        forPlayer = forPlayer || format.free[team].forPlayers;
    }
    if (chosen.empty())
        return;
    ++(chosen.size() == 2 ? report.pairs : players ? report.forPlayers : report.alone);
    LOG_DEBUG("playerbots.coa", "coa arenas: {} {}{}{} sent to the queue, {} matches of {}", of.name,
              chosen.front()->GetName(), chosen.size() == 2 ? " and " : "",
              chosen.size() == 2 ? chosen.back()->GetName() : "", format.running, format.target);
    Send(which, chosen, forPlayer, now);
}
}  // namespace

namespace CoaArenaPairing
{
bool Enabled() { return sPlayerbotAIConfig.randomBotArenaPairing; }

void SetMatches(uint32 twos, uint32 threes, uint32 fives) { matches = {twos, threes, fives}; }

void Update()
{
    static uint32 passAt = 0;
    if (passAt && GetMSTimeDiffToNow(passAt) < PASS_MS)
        return;
    passAt = getMSTime();
    ReleaseJoinedByPlayer();
    if (!Enabled())
    {
        // Turned off by a reload: no team of it stays on its way or kept.
        sent.clear();
        ReleaseIdle(GameTime::GetGameTime().count());
        std::lock_guard<std::mutex> guard(playingLock);
        playing.clear();
        away.clear();
        return;
    }
    auto const start = std::chrono::steady_clock::now();
    int64 const now = GameTime::GetGameTime().count();

    std::unordered_set<uint32> plays;
    std::unordered_set<ObjectGuid> gone;
    if (sArenaSeasonMgr->GetSeasonState() != ARENA_SEASON_STATE_DISABLED)
    {
        std::erase_if(sent, [now](Sent& way) { return !Advance(way, now); });
        for (std::size_t format = 0; format < FORMATS.size(); ++format)
            Pass(format, now, plays, gone);
    }
    {
        std::lock_guard<std::mutex> guard(playingLock);
        playing = std::move(plays);
        away = std::move(gone);
    }

    auto const spent = std::chrono::steady_clock::now() - start;
    uint64 const us = std::chrono::duration_cast<std::chrono::microseconds>(spent).count();
    ++report.passes;
    report.totalUs += us;
    report.maxUs = std::max(report.maxUs, us);
    if (!reportedAt)
        reportedAt = now;
    if (now - reportedAt < REPORT_SECONDS)
        return;
    if (report.pairs + report.forPlayers + report.alone + report.failed)
        LOG_INFO("playerbots.coa", "coa arenas: {} pairs of bot teams sent to the queue, {} teams for a player, {} for a "
                 "team that waited alone, {} not queued; {} passes, {} us each, {} us at most", report.pairs,
                 report.forPlayers, report.alone, report.failed, report.passes, report.totalUs / report.passes,
                 report.maxUs);
    report = {};
    reportedAt = now;

    // The teams that are gone, and what is over.
    std::erase_if(retryAt, [now](auto const& each) { return each.second <= now; });
    std::erase_if(sentAt, [](auto const& each) { return !sArenaTeamMgr->GetArenaTeamById(each.first); });
    std::erase_if(formed, [](auto const& each) { return !sArenaTeamMgr->GetArenaTeamById(each.first); });
}

bool Ready(Player* bot) { return IsReady(bot); }

void Refused(uint32 teamId)
{
    std::lock_guard<std::mutex> guard(playingLock);
    refusedAtMs[teamId] = getMSTime();
}

bool JustRefused(uint32 teamId)
{
    std::lock_guard<std::mutex> guard(playingLock);
    auto const at = refusedAtMs.find(teamId);
    return at != refusedAtMs.end() && GetMSTimeDiffToNow(at->second) < REFUSED_MS;
}

void Formed(uint32 teamId, ObjectGuid group) { formed[teamId] = {group, GameTime::GetGameTime().count()}; }

bool Plays(Player* bot)
{
    std::array<uint32, CoaArenaRules::TEAM_SLOTS> teams{};
    bool any = false;
    for (uint8 slot = 0; slot < CoaArenaRules::TEAM_SLOTS; ++slot)
        any = (teams[slot] = bot->GetArenaTeamId(slot)) || any;
    if (!any)
        return false;
    std::lock_guard<std::mutex> guard(playingLock);
    if (away.contains(bot->GetGUID()))
        return false;
    return std::any_of(teams.begin(), teams.end(), [](uint32 team) { return team && playing.contains(team); });
}

uint32 Bracket()
{
    if (RandomPlayerbotFactory::ArenaTeamMinLevel() < 70)
        if (Battleground* bg =
                sBattlegroundMgr->GetBattlegroundTemplate(BattlegroundMgr::BGTemplateId(BATTLEGROUND_QUEUE_2v2)))
            if (PvPDifficultyEntry const* range =
                    GetBattlegroundBracketByLevel(bg->GetMapId(), RandomPlayerbotFactory::ArenaTeamMinLevel()))
                return range->GetBracketId();
    return std::min<uint32>(sPlayerbotAIConfig.randomBotAutoJoinArenaBracket, MAX_BATTLEGROUND_BRACKETS - 1);
}

bool InGroupOfPlayer(Player* bot) { return RandomPlayerbotFactory::GroupedWithPlayer(bot); }

bool LeadsTeamGroup(Player* bot, ArenaTeam* team)
{
    Group* group = bot->GetGroup();
    if (!team || !group || !group->IsLeader(bot->GetGUID()) || group->GetMembersCount() != uint32(team->GetType()))
        return false;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        if (Player* member = ref->GetSource(); member && !team->IsMember(member->GetGUID()))
            return false;
    return true;
}

bool LeadsTeamGroup(Player* bot)
{
    for (ArenaType type : {ARENA_TYPE_2v2, ARENA_TYPE_3v3, ARENA_TYPE_5v5})
        if (LeadsTeamGroup(bot, sArenaTeamMgr->GetArenaTeamByCaptain(bot->GetGUID(), type)))
            return true;
    return false;
}
}  // namespace CoaArenaPairing
