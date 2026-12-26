/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "PlayerbotAI.h"
#include "BlackrockCavernsShared.h"
#include "CoaWorldItemOrigin.h"
#include "CoaBotRaces.h"
#include "CoaDispelHold.h"
#include "CoaIdlePullRules.h"
#include "CoaSelfArea.h"
#include "CoaSelfAreaRules.h"
#include "Config.h"
#include "CoaKeySpells.h"
#include "CoaManastormReflectRule.h"
#include "CoaManastormZones.h"
#include "CoaLiveMind.h"

#include "CoaLive.h"
#include "CoaCityLife.h"
#include "CoaChatRules.h"
#include "CoaPet.h"
#include "CoaHearthWithMaster.h"
#include "CoaBotMute.h"
#include "CoaBossMoves.h"
#include "CoaCounterRule.h"
#include "CoaStatWeightsRules.h"
#include "CoaAltGive.h"
#include "CoaEconomyRules.h"
#include "CoaWorldBots.h"
#include "CoaClassicBags.h"
#include "CoaQuestNotice.h"
#include "CoaFishingGear.h"
#include "CoaKnockbackCeilingRules.h"
#include "CoaSafeMoveRules.h"
#include "CoaBotWhy.h"
#include "CoaStranded.h"
#include "CoaMoveAudit.h"
#include "CoaDungeonLimitRules.h"
#include "CurrentTargetValue.h"

#include <set>
#include <functional>
#include "RaceMgr.h"
#include "CoaSpecialization.h"
#include "CoaAltBags.h"
#include "AutoMaintenanceOnLevelupAction.h"
#include "CoaWildcard.h"
#include "CoaReborn.h"
#include "CoaMissionMgr.h"
#include "AiClock.h"
#include "AiFactory.h"
#include "BudgetValues.h"
#include "CellImpl.h"
#include "ChannelMgr.h"
#include "CharacterPackets.h"
#include "ChatHelper.h"
#include "CheckMountStateAction.h"
#include "Common.h"
#include "CreatureData.h"
#include "CreatureGroups.h"
#include "DBCStores.h"
#include "EmoteAction.h"
#include "Engine.h"
#include "EventProcessor.h"
#include "ExternalEventHelper.h"
#include "GameObjectData.h"
#include "GameTime.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "GuildMgr.h"
#include "Helpers.h"
#include "LFGMgr.h"
#include "LastMovementValue.h"
#include "LastSpellCastValue.h"
#include "LogLevelAction.h"
#include "LootObjectStack.h"
#include "MapMgr.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "MoveSplineInit.h"
#include "NewRpgStrategy.h"
#include "ObjectGuid.h"
#include "ObjectMgr.h"
#include "PerfMonitor.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "PlayerbotGuildMgr.h"
#include "PlayerbotMgr.h"
#include "PlayerbotOperations.h"
#include "PlayerbotTextMgr.h"
#include "PlayerbotWorldThreadProcessor.h"
#include "CoaPlayerMainTank.h"
#include "CoaLootPetAction.h"
#include "CoaTotemRecall.h"
#include "CoaTankAction.h"
#include "Playerbots.h"
#include "PositionValue.h"
#include "RBAC.h"
#include "RandomBotLevelMgr.h"
#include "RandomPlayerbotMgr.h"
#include "SayAction.h"
#include "ScriptMgr.h"
#include "ServerFacade.h"
#include "SharedDefines.h"
#include "SocialMgr.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "Transport.h"
#include "Unit.h"
#include "UpdateTime.h"
#include "Vehicle.h"
#include "AscensionSpecialization.h"
#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <utility>

namespace
{
constexpr uint32 SPELL_TITAN_GRIP = 49152;
constexpr uint32 SPELL_DK_FROST_PRESENCE = 48263;
constexpr uint32 SPELL_GRAVITY_LAPSE_TK = 39432;
constexpr uint32 SPELL_GRAVITY_LAPSE_MGT = 44226;

// A creature an enemy area spell centred on (x, y, z) would hit although it isn't fighting yet:
// neutral or hostile, attackable, not a critter, totem, trigger or player-controlled unit.
// `seconds`: how long the area stays on the ground, when patrols that may walk into it count too.
class IdleCreatureInAoeCheck
{
public:
    IdleCreatureInAoeCheck(Player* bot, SpellInfo const* spellInfo, float x, float y, float z, float radius,
                           float margin, Unit const* skip, float seconds)
        : _bot(bot), _spellInfo(spellInfo), _x(x), _y(y), _z(z), _radius(radius), _margin(margin), _skip(skip),
          _seconds(seconds) {}

    bool operator()(Unit* unit)
    {
        Creature* creature = unit->ToCreature();
        if (!creature || creature == _skip || creature->IsInEvadeMode())
            return false;

        if (creature->IsCritter() || creature->IsTotem() || creature->IsTrigger() ||
            creature->IsControlledByPlayer() || !creature->IsVisible())
            return false;

        return CoaIdlePullRules::WouldPull(creature->IsAlive(), creature->IsInCombat(), creature->GetPositionX() - _x,
                                           creature->GetPositionY() - _y, creature->GetPositionZ() - _z,
                                           creature->GetObjectSize(), _radius, _margin + Walk(creature)) &&
               _bot->IsValidAttackTarget(creature, _spellInfo);
    }

private:
    float Walk(Creature const* creature) const
    {
        if (_seconds <= 0.0f)
            return 0.0f;

        return CoaIdlePullRules::PatrolWalk(CoaSelfArea::Patrols(creature),
                                            creature->GetSpeed(creature->IsWalking() ? MOVE_WALK : MOVE_RUN), _seconds,
                                            _radius);
    }

    Player* _bot;
    SpellInfo const* _spellInfo;
    float _x, _y, _z, _radius, _margin;
    Unit const* _skip;
    float _seconds;
};
}

// The key is read once: a change takes a restart.
bool CoaSelfArea::HoldsGroundAreas(Player const* bot)
{
    static bool const on = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaCombat.AreaSpellsHoldIdle.Enable", true);
    Map const* const map = bot->FindMap();
    return map && CoaIdlePullRules::HoldsGroundAreas(on, map->IsDungeon(), map->IsRaid());
}

float CoaSelfArea::GroundSeconds(SpellInfo const* info)
{
    if (!info || info->GetMaxDuration() <= 0)
        return 0.0f;

    // For enemies only: a grove that heals, or the mark under a tentacle, wakes nobody.
    auto const strikes = [](SpellImplicitTargetInfo const& target)
    {
        return target.GetTarget() == TARGET_DEST_DYNOBJ_ENEMY ||
               (target.IsArea() && target.GetCheckType() == TARGET_CHECK_ENEMY);
    };
    for (SpellEffectInfo const& effect : info->Effects)
        if (effect.IsEffect(SPELL_EFFECT_PERSISTENT_AREA_AURA) && (strikes(effect.TargetA) || strikes(effect.TargetB)))
            return info->GetMaxDuration() / 1000.0f;

    return 0.0f;
}

bool CoaSelfArea::Patrols(Creature const* creature)
{
    if (creature->GetDefaultMovementType() == WAYPOINT_MOTION_TYPE)
        return true;

    CreatureGroup const* const formation = creature->GetFormation();
    Creature const* const leader = formation ? formation->GetLeader() : nullptr;
    return leader && leader != creature && leader->IsAlive() &&
           leader->GetDefaultMovementType() == WAYPOINT_MOTION_TYPE;
}

bool PlayerbotAI::AoeWouldPullIdleCreature(SpellInfo const* spellInfo, float x, float y, float z, Unit const* skip,
                                           float margin, Unit** idle)
{
    // AiPlayerbot.CoaAoeNoIdlePull, in dungeons and raids only: outside, a pulled mob is one more mob, and the
    // grid search would run for every area spell of thousands of random bots.
    if (!sPlayerbotAIConfig.coaAoeNoIdlePull || !bot->GetMap() || !bot->GetMap()->IsDungeon())
        return false;

    if (!spellInfo || spellInfo->IsPositive() || !spellInfo->IsAffectingArea())
        return false;

    float radius = 0.0f;
    for (uint8 i = EFFECT_0; i < MAX_SPELL_EFFECTS; ++i)
    {
        SpellEffectInfo const& effect = spellInfo->Effects[i];
        if (!effect.IsEffect())
            continue;

        bool const enemyArea = (effect.TargetA.IsArea() && effect.TargetA.GetCheckType() == TARGET_CHECK_ENEMY) ||
                               (effect.TargetB.IsArea() && effect.TargetB.GetCheckType() == TARGET_CHECK_ENEMY);
        if (enemyArea || effect.IsEffect(SPELL_EFFECT_PERSISTENT_AREA_AURA))
            radius = std::max(radius, effect.CalcRadius(bot));
    }

    if (radius <= 0.0f)
        return false;

    Unit* found = nullptr;
    // An area that stays on the ground also takes the patrol that walks into it: a Conjure Storm of 12 seconds woke a
    // guard that came 5 seconds later (Shadowfang Keep, 26/12).
    float const seconds = CoaSelfArea::HoldsGroundAreas(bot) ? CoaSelfArea::GroundSeconds(spellInfo) : 0.0f;
    float const search = seconds > 0.0f ? std::max(radius, CoaIdlePullRules::PATROL_REACH) : radius;
    IdleCreatureInAoeCheck check(bot, spellInfo, x, y, z, radius, margin, skip, seconds);
    Acore::UnitSearcher<IdleCreatureInAoeCheck> searcher(bot, found, check);
    // The check adds each creature's own size, so search a little wider than the spell's radius.
    Cell::VisitObjects(x, y, bot->GetMap(), searcher, search + margin + 10.0f);
    if (idle)
        *idle = found;
    return found != nullptr;
}

// Read once, at the first area spell: a change takes a restart.
static bool SelfAreaSpellsOn()
{
    static bool const on = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaCombat.SelfAreaSpells.Enable", false);
    return on;
}

bool CoaSelfArea::LandsOnCaster(SpellInfo const* info)
{
    if (!info || !SelfAreaSpellsOn())
        return false;

    bool const strikesArea = std::any_of(info->Effects.begin(), info->Effects.end(), [](SpellEffectInfo const& effect)
        { return effect.IsEffect() && (effect.TargetA.IsArea() || effect.TargetB.IsArea()); });
    uint32 const needed = info->GetExplicitTargetMask();
    return CoaSelfAreaRules::LandsOnCaster(info->RangeEntry && info->RangeEntry->ID == 1,  // "Self Only"
                                           strikesArea, needed & TARGET_FLAG_DEST_LOCATION,
                                           needed & TARGET_FLAG_UNIT_MASK,
                                           info->Targets & TARGET_FLAG_DEST_LOCATION);
}

CoaSelfArea::Verdict CoaSelfArea::Judge(PlayerbotAI* botAI, SpellInfo const* info, Unit const* target)
{
    if (!LandsOnCaster(info))
        return Verdict::Other;

    Player* const bot = botAI->GetBot();
    float enemyRadius = 0.0f;
    float allyRadius = 0.0f;
    float healRadius = 0.0f;
    for (SpellEffectInfo const& effect : info->Effects)
    {
        if (!effect.IsEffect())
            continue;

        float const radius = effect.CalcRadius(bot);
        bool ally = false;
        for (SpellImplicitTargetInfo const* area : {&effect.TargetA, &effect.TargetB})
        {
            if (!area->IsArea())
                continue;
            if (area->GetCheckType() == TARGET_CHECK_ENEMY)
                enemyRadius = std::max(enemyRadius, radius);
            else
                ally = true;
        }
        if (!ally)
            continue;
        allyRadius = std::max(allyRadius, radius);
        if (effect.IsEffect(SPELL_EFFECT_HEAL) || effect.IsEffect(SPELL_EFFECT_HEAL_PCT) ||
            effect.IsAura(SPELL_AURA_PERIODIC_HEAL))
            healRadius = std::max(healRadius, radius);
    }

    // The core counts the size of a creature, not that of a player or its pet.
    bool reaches = !target || target == bot;
    uint32 hurt = 0;
    if (!reaches)
        reaches = CoaSelfAreaRules::Reaches(bot->GetExactDist(target),
                                            target->IsControlledByPlayer() ? 0.0f : target->GetCombatReach(),
                                            bot->IsFriendlyTo(target) ? allyRadius : enemyRadius);
    if (!reaches && healRadius > 0.0f)
        if (Group* const group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* const member = ref->GetSource())
                    if (member->IsAlive() && member->IsInMap(bot) &&
                        member->GetHealthPct() < sPlayerbotAIConfig.almostFullHealth &&
                        CoaSelfAreaRules::Reaches(bot->GetExactDist(member), 0.0f, healRadius))
                        ++hurt;
    if (!CoaSelfAreaRules::WorthCasting(reaches, hurt))
        return Verdict::TooFar;

    return botAI->AoeWouldPullIdleCreature(info, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), target)
               ? Verdict::WakesIdle
               : Verdict::Fine;
}

std::vector<std::string> PlayerbotAI::dispel_whitelist = {
    "mutating injection",
    "frostbolt",
};

std::vector<std::string>& split(std::string const s, char delim, std::vector<std::string>& elems);
std::vector<std::string> split(std::string const s, char delim);
char* strstri(char const* str1, char const* str2);
std::string& trim(std::string& s);

std::set<std::string> PlayerbotAI::unsecuredCommands;

PlayerbotChatHandler::PlayerbotChatHandler(Player* pMasterPlayer) : ChatHandler(pMasterPlayer->GetSession()) {}

uint32 PlayerbotChatHandler::extractQuestId(std::string const str)
{
    char* source = (char*)str.c_str();
    char* cId = extractKeyFromLink(source, "Hquest");
    return cId ? atol(cId) : 0;
}

namespace
{
std::array<std::map<uint16, std::string>, 3> const& PacketHandlerRegistry()
{
    static auto const registry = []
    {
        std::array<std::map<uint16, std::string>, 3> result;
    result[0][CMSG_GAMEOBJ_USE] = "use game object";
    result[0][CMSG_AREATRIGGER] = "area trigger";
    // result[0][CMSG_GAMEOBJ_USE] = "use game object";
    // result[0][CMSG_LOOT_ROLL] = "loot roll";
    result[0][CMSG_GOSSIP_HELLO] = "gossip hello";
    result[0][CMSG_QUESTGIVER_HELLO] = "gossip hello";
    result[0][CMSG_ACTIVATETAXI] = "activate taxi";
    result[0][CMSG_ACTIVATETAXIEXPRESS] = "activate taxi";
    result[0][CMSG_TAXICLEARALLNODES] = "taxi done";
    result[0][CMSG_TAXICLEARNODE] = "taxi done";
    result[0][CMSG_GROUP_UNINVITE] = "uninvite";
    result[0][CMSG_GROUP_UNINVITE_GUID] = "uninvite guid";
    result[0][CMSG_LFG_TELEPORT] = "lfg teleport";
    result[0][CMSG_CAST_SPELL] = "see spell";
    result[0][CMSG_REPOP_REQUEST] = "release spirit";
    result[0][CMSG_RECLAIM_CORPSE] = "revive from corpse";

    result[1][SMSG_PETITION_SHOW_SIGNATURES] = "petition offer";
    result[1][SMSG_GROUP_INVITE] = "group invite";
    result[1][SMSG_GUILD_INVITE] = "guild invite";
    result[1][BUY_ERR_NOT_ENOUGHT_MONEY] = "not enough money";
    result[1][BUY_ERR_REPUTATION_REQUIRE] = "not enough reputation";
    result[1][SMSG_GROUP_SET_LEADER] = "group set leader";
    result[1][SMSG_FORCE_RUN_SPEED_CHANGE] = "check mount state";
    result[1][SMSG_RESURRECT_REQUEST] = "resurrect request";
    result[1][SMSG_INVENTORY_CHANGE_FAILURE] = "cannot equip";
    result[1][SMSG_TRADE_STATUS] = "trade status";
    result[1][SMSG_TRADE_STATUS_EXTENDED] = "trade status extended";
    result[1][SMSG_LOOT_RESPONSE] = "loot response";
    result[1][SMSG_ITEM_PUSH_RESULT] = "item push result";
    result[1][SMSG_LOOT_ROLL_WON] = "loot roll won";
    result[1][SMSG_PARTY_COMMAND_RESULT] = "party command";
    result[1][SMSG_LEVELUP_INFO] = "levelup";
    result[1][SMSG_LOG_XPGAIN] = "xpgain";
    result[1][SMSG_CAST_FAILED] = "cast failed";
    result[1][SMSG_DUEL_REQUESTED] = "duel requested";
    result[1][SMSG_INVENTORY_CHANGE_FAILURE] = "inventory change failure";
    result[1][SMSG_BATTLEFIELD_STATUS] = "bg status";
    result[1][SMSG_LFG_ROLE_CHECK_UPDATE] = "lfg role check";
    result[1][SMSG_LFG_PROPOSAL_UPDATE] = "lfg proposal";
    result[1][SMSG_TEXT_EMOTE] = "receive text emote";
    result[1][SMSG_EMOTE] = "receive emote";
    result[1][SMSG_LOOT_START_ROLL] = "master loot roll";
    result[1][SMSG_ARENA_TEAM_INVITE] = "arena team invite";
    result[1][SMSG_GROUP_DESTROYED] = "group destroyed";
    result[1][SMSG_GROUP_LIST] = "group list";

    result[2][SMSG_PARTY_COMMAND_RESULT] = "party command";
    result[2][MSG_RAID_READY_CHECK] = "ready check";
    result[2][MSG_RAID_READY_CHECK_FINISHED] = "ready check finished";
    result[2][SMSG_QUESTGIVER_OFFER_REWARD] = "questgiver quest details";

    // quest packet
    result[0][CMSG_QUESTGIVER_COMPLETE_QUEST] = "complete quest";
    result[0][CMSG_QUESTGIVER_ACCEPT_QUEST] = "accept quest";
    // Auto-accept quests never send the accept opcode - the core takes them
    // inside the query handler. See AcceptAutoQuestAction.
    result[0][CMSG_QUESTGIVER_QUERY_QUEST] = "accept auto quest";
    result[0][CMSG_QUEST_CONFIRM_ACCEPT] = "confirm quest";
    result[0][CMSG_PUSHQUESTTOPARTY] = "quest share";
    result[1][SMSG_QUESTUPDATE_COMPLETE] = "quest update complete";
    result[1][SMSG_QUESTUPDATE_ADD_KILL] = "quest update add kill";
    // SMSG_QUESTUPDATE_ADD_ITEM no longer used
    // result[1][SMSG_QUESTUPDATE_ADD_ITEM] = "quest update add item";
    result[1][SMSG_QUEST_CONFIRM_ACCEPT] = "confirm quest";
        return result;
    }();
    return registry;
}
}

void PacketHandlingHelper::Handle(ExternalEventHelper& helper)
{
    for (;;)
    {
        WorldPacket packet;
        {
            std::lock_guard<std::mutex> lock(queueLock);
            if (queue.empty())
                return;
            packet = std::move(queue.top());
            queue.pop(); // remove first so handling can't modify the queue while we're using it
        }

        if (handlers)
            helper.HandlePacket(*handlers, packet);
    }
}

void PacketHandlingHelper::AddPacket(WorldPacket const& packet)
{
    if (packet.empty())
        return;
    // assert(handlers);
    // assert(packet);
    // assert(packet.GetOpcode());
    if (handlers && handlers->find(packet.GetOpcode()) != handlers->end())
    {
        std::lock_guard<std::mutex> lock(queueLock);
        queue.push(WorldPacket(packet));
    }
}

// The core turned the bot away from a dungeon for its hourly limit, at the door or on a summons (both go through
// MapMgr::PlayerCannotEnter, which sends the reason to the bot): it tells the players of its group, once per copy.
static void CoaTellDungeonLimit(PlayerbotAI* botAI, WorldPacket const& packet)
{
    static_assert(CoaDungeonLimitRules::TOO_MANY_INSTANCES == TRANSFER_ABORT_TOO_MANY_INSTANCES);
    static CoaDungeonLimitRules::Told told;

    if (packet.size() < sizeof(uint32) + sizeof(uint8))
        return;
    WorldPacket p(packet);
    p.rpos(0);
    uint32 mapId;
    uint8 reason;
    p >> mapId >> reason;
    Player* bot = botAI->GetBot();
    if (reason != CoaDungeonLimitRules::TOO_MANY_INSTANCES || IsSelfBot(bot))
        return;

    std::vector<Player*> const players = botAI->GetRealPlayersInGroup();
    if (players.empty())
        return;
    uint32 copy = 0;  // the one a player of the group is in
    for (Player* player : players)
        if (!copy && player->IsInWorld() && player->GetMapId() == mapId)
            copy = player->GetInstanceId();
    if (!told.Say(bot->GetGUID().GetRawValue(), mapId, copy, GameTime::GetGameTime().count()))
        return;

    std::string const text = PlayerbotTextMgr::instance().GetBotTextOrDefault(
        "coa_dungeon_limit", "I cannot come in: I have entered too many dungeons this hour.", {});
    if (bot->GetGroup()->isRaidGroup())
        botAI->SayToRaid(text);
    else
        botAI->SayToParty(text);
}

PlayerbotAI::PlayerbotAI()
    : PlayerbotAIBase(true),
      bot(nullptr),
      master(nullptr),
      accountId(0),
      aiObjectContext(nullptr),
      currentEngine(nullptr),
      currentState(BOT_STATE_NON_COMBAT),
      chatHelper(this),
      chatFilter(this),
      security(nullptr)
{
    for (uint8 i = 0; i < BOT_STATE_MAX; i++)
        engines[i] = nullptr;

    for (uint8 i = 0; i < MAX_ACTIVITY_TYPE; i++)
    {
        allowActiveCheckTimer[i] = 0;
        allowActive[i] = false;
    }
}

PlayerbotAI::PlayerbotAI(Player* bot)
    : PlayerbotAIBase(true),
      forceRebuff(bot),
      bot(bot),
      master(nullptr),
      chatHelper(this),
      chatFilter(this),
      security(bot)  // reorder args - whipowill
{
    if (!bot->isTaxiCheater() && HasCheat((BotCheatMask::taxi)))
        bot->SetTaxiCheater(true);

    for (uint8 i = 0; i < MAX_ACTIVITY_TYPE; i++)
    {
        allowActiveCheckTimer[i] = 0;
        allowActive[i] = false;
    }

    accountId = bot->GetSession()->GetAccountId();
    aiObjectContext = AiFactory::createAiObjectContext(bot, this);

    engines[BOT_STATE_COMBAT] = AiFactory::createCombatEngine(bot, this, aiObjectContext);
    engines[BOT_STATE_NON_COMBAT] = AiFactory::createNonCombatEngine(bot, this, aiObjectContext);
    engines[BOT_STATE_DEAD] = AiFactory::createDeadEngine(bot, this, aiObjectContext);

    if (sPlayerbotAIConfig.applyInstanceStrategies)
        ApplyInstanceStrategies(bot->GetMapId());

    currentEngine = engines[BOT_STATE_NON_COMBAT];
    currentState = BOT_STATE_NON_COMBAT;

    auto const& registry = PacketHandlerRegistry();
    masterIncomingPacketHandlers.SetHandlers(registry[0]);
    botOutgoingPacketHandlers.SetHandlers(registry[1]);
    masterOutgoingPacketHandlers.SetHandlers(registry[2]);
}

PlayerbotAI::~PlayerbotAI()
{
    for (uint8 i = 0; i < BOT_STATE_MAX; i++)
    {
        if (engines[i])
            delete engines[i];
    }

    if (aiObjectContext)
        delete aiObjectContext;

    if (bot)
        PlayerbotsMgr::instance().RemovePlayerBotData(bot->GetGUID(), true);
}

void PlayerbotAI::UpdateAI(uint32 elapsed, bool minimal)
{
    // Handle the AI check delay
    if (nextAICheckDelay > elapsed)
        nextAICheckDelay -= elapsed;
    else
        nextAICheckDelay = 0;

    // Early return if bot is in invalid state
    if (!bot || !bot->GetSession() || !bot->IsInWorld() || bot->IsBeingTeleported() ||
        bot->GetSession()->isLogingOut() || bot->IsDuringRemoveFromWorld())
        return;

    AiClock::Update const clock(getMSTime());  // the cached values of this update share one time

    if (coaTeamTimer > elapsed)
        coaTeamTimer -= elapsed;
    else
    {
        coaTeamTimer = CoaAltAddon::TEAM_TICK_MS;
        CoaAltAddon::TickTeam(this, coaTeamCache);
    }

    // A bot left with the taxi flag but no flight (flight path cut short, map change mid-flight) stays
    // mounted and frozen: clean up what the end of the flight should have.
    if (bot->HasUnitFlag(UNIT_FLAG_TAXI_FLIGHT) && !bot->IsInFlight() &&
        bot->GetMotionMaster()->GetCurrentMovementGeneratorType() != FLIGHT_MOTION_TYPE)
    {
        LOG_INFO("playerbots", "Bot {} stuck after taxi flight on map {} at {:.1f} {:.1f} {:.1f}, cleaning up",
                 bot->GetName(), bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        bot->GetMotionMaster()->MovementExpired();
        bot->CleanupAfterTaxiFlight();
    }

    // Bots send no movement opcodes, so m_lastFallZ stays frozen and Player::IsFalling() (a Z test
    // against it) blocks LFG teleports and other "falling" checks. Unit::IsFalling() is the flag test, so
    // real falls keep theirs.
    if (!bot->Unit::IsFalling())
        bot->SetFallInformation(0, bot->GetPositionZ());

    // Handle cheat options (set bot health and power if cheats are enabled)
    if (bot->IsAlive() &&
        (static_cast<uint32>(GetCheat()) > 0 || static_cast<uint32>(sPlayerbotAIConfig.botCheatMask) > 0))
    {
        if (HasCheat(BotCheatMask::health))
            bot->SetFullHealth();

        if (HasCheat(BotCheatMask::mana) && bot->getPowerType() == POWER_MANA)
            bot->SetPower(POWER_MANA, bot->GetMaxPower(POWER_MANA));

        if (HasCheat(BotCheatMask::power) && bot->getPowerType() != POWER_MANA)
            bot->SetPower(bot->getPowerType(), bot->GetMaxPower(bot->getPowerType()));
    }

    AllowActivity();

    if (!CanUpdateAI())
        return;

    // Under a mind control the charmer's AI drives the bot: its own engine kept casting and moving against it.
    if (bot->IsCharmed())
    {
        YieldThread(bot, GetReactDelay());
        return;
    }

    // The hearthstone used with the master (AiPlayerbot.CoaHearthWithMaster): before the cast wait below.
    CoaHearthWithMaster::Tick(this);

    // Handle a spell that is still in its preparing phase (including channeled spells).
    Spell* currentSpell = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    if (!currentSpell)
        currentSpell = bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL);

    if (currentSpell)
    {
        if (currentSpell->getState() == SPELL_STATE_PREPARING)
        {
            // Allow external scripts to interrupt a cast in progress
            if (spellInterruptRequested || BlackrockCavernsShared::MustDropCast(bot, currentSpell))
            {
                spellInterruptRequested = false;
                bot->InterruptSpell(currentSpell->GetCurrentContainer());
                YieldThread(bot, GetReactDelay());
                return;
            }

            SpellInfo const* spellInfo = currentSpell->GetSpellInfo();
            if (spellInfo)
            {
                Unit* spellTarget = currentSpell->m_targets.GetUnitTarget();
                // Interrupt if target is dead or spell can't target dead units
                if (spellTarget && !spellTarget->IsAlive() && !spellInfo->IsAllowingDeadTarget())
                {
                    bot->InterruptSpell(currentSpell->GetCurrentContainer());
                    YieldThread(bot, GetReactDelay());
                    return;
                }

                // The target raised a reflect during the cast: the spell would come back at the bot.
                if (spellTarget && WouldBeReflected(bot, spellInfo, spellTarget))
                {
                    bot->InterruptSpell(currentSpell->GetCurrentContainer());
                    YieldThread(bot, GetReactDelay());
                    return;
                }

                GameObject* goSpellTarget = currentSpell->m_targets.GetGOTarget();

                if (goSpellTarget && !goSpellTarget->isSpawned())
                {
                    bot->InterruptSpell(currentSpell->GetCurrentContainer());
                    YieldThread(bot, GetReactDelay());
                    return;
                }

                bool isHeal = false;
                bool isSingleTarget = true;

                for (uint8 i = 0; i < 3; ++i)
                {
                    if (!spellInfo->Effects[i].Effect)
                        continue;

                    // Check if spell is a heal
                    if (spellInfo->Effects[i].Effect == SPELL_EFFECT_HEAL ||
                        spellInfo->Effects[i].Effect == SPELL_EFFECT_HEAL_MAX_HEALTH ||
                        spellInfo->Effects[i].Effect == SPELL_EFFECT_HEAL_MECHANICAL)
                        isHeal = true;

                    // Check if spell is single-target
                    if ((spellInfo->Effects[i].TargetA.GetTarget() &&
                         spellInfo->Effects[i].TargetA.GetTarget() != TARGET_UNIT_TARGET_ALLY) ||
                        (spellInfo->Effects[i].TargetB.GetTarget() &&
                         spellInfo->Effects[i].TargetB.GetTarget() != TARGET_UNIT_TARGET_ALLY))
                    {
                        isSingleTarget = false;
                    }
                }

                // Interrupt if target ally has full health (heal by other member)
                if (isHeal && isSingleTarget && spellTarget && spellTarget->IsFullHealth())
                {
                    bot->InterruptSpell(currentSpell->GetCurrentContainer());
                    YieldThread(bot, GetReactDelay());
                    return;
                }

                // Ensure bot is facing target if necessary
                if (spellTarget && !bot->HasInArc(CAST_ANGLE_IN_FRONT, spellTarget) &&
                    (spellInfo->FacingCasterFlags & SPELL_FACING_FLAG_INFRONT))
                {
                    ServerFacade::instance().SetFacingTo(bot, spellTarget);
                }

                // Wait for spell cast
                YieldThread(bot, GetReactDelay());
                return;
            }
        }
    }

    if (spellInterruptRequested)
    {
        // At this point the preparing-cast branch above did not consume the request.
        // Interrupt a current channel if one still exists; otherwise, clear the stale request.
        if (bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL))
        {
            spellInterruptRequested = false;
            bot->InterruptSpell(CURRENT_CHANNELED_SPELL);
            YieldThread(bot, GetReactDelay());
            return;
        }

        spellInterruptRequested = false;
    }

    // Handle transport check delay
    if (nextTransportCheck > elapsed)
        nextTransportCheck -= elapsed;
    else
        nextTransportCheck = 0;

    if (!nextTransportCheck)
    {
        nextTransportCheck = 1000;
        Transport* newTransport = bot->GetMap()->GetTransportForPos(bot->GetPhaseMask(), bot->GetPositionX(),
                                                                    bot->GetPositionY(), bot->GetPositionZ(), bot);

        if (newTransport != bot->GetTransport())
        {
            LOG_DEBUG("playerbots", "Bot {} is on a transport", bot->GetName());

            if (bot->GetTransport())
                bot->GetTransport()->RemovePassenger(bot, true);

            if (newTransport)
                newTransport->AddPassenger(bot, true);

            bot->StopMovingOnCurrentPos();
        }
    }

    // Update the bot's group status (moved to helper function)
    UpdateAIGroupMaster();
    // The end of a Main Tank bar order and a stale main tank flag, before the engine runs (RC11).
    CoaTankOrderTick(this);
    // The loot pet of an alt (AiPlayerbot.AltLootCompanion).
    CoaLootCompanionTick(this);
    // The alt's class and craft books, used by themselves ("pet auto on", CoA Pets).
    CoaPet::Tick(this);
    // A fishing pole left in hand gives way to a weapon in a fight or a group (CoaFishingGear).
    CoaFishingGear::Tick(this);
    // The empty Portable Holes of a Classic realm's random bot give way to a Classic bag (CoaClassicBags).
    CoaClassicBags::Tick(this);
    // A group bot that does not follow its player's quest says why, a second after the others (CoaQuestNotice).
    CoaQuestNotice::Tick();
    // The night bench of the odd moves (AiPlayerbot.CoaMoveAudit, off by default): a sample of the bot.
    CoaMoveAudit::Tick(this);
    // ".squidbots why" (AiPlayerbot.CoaWhy.Enable): where the bot stands still since when.
    CoaBotWhy::Tick(this);
    // A random bot still for AiPlayerbot.CoaLive.StrandedMinutes with nothing to wait for: back to its own life.
    CoaStranded::Tick(this);
    // The CoA talents left by a capped rebuild (AiPlayerbot.CoaLive.TalentsPerUpdate).
    CoaTalentsTick(bot);
    // The level-up maintenance spread over the next updates (AiPlayerbot.CoaLive.MaintenanceSpread).
    AutoMaintenanceOnLevelupAction::Tick(this);
    // Totems put away after the fight (AiPlayerbot.CoaTotemRecall).
    CoaTotemRecallTick(this);

    // Update internal AI
    UpdateAIInternal(elapsed, minimal);
    YieldThread(bot, GetReactDelay());
}

// Helper function for UpdateAI to check group membership and handle removal if necessary
void PlayerbotAI::UpdateAIGroupMaster()
{
    if (!bot)
        return;

    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (!botAI)
        return;

    Group* group = bot->GetGroup();

    // If bot is not in group verify that for is RandomBot before clearing  master and resetting.
    if (!group)
    {
        if (master && sRandomPlayerbotMgr.IsRandomBot(bot))
        {
            SetMaster(nullptr);
            Reset(true);
            ResetStrategies();
        }
        return;
    }

    // A group of bots alone (the Dungeon Finder's, or its leader's by invitation) sets no strategy again when it forms.
    if (coaAvoidAoeOwed)
    {
        coaAvoidAoeOwed = false;
        if (sPlayerbotAIConfig.autoAvoidAoe)
            for (BotState const state : {BOT_STATE_COMBAT, BOT_STATE_NON_COMBAT})
                if (!HasStrategy("avoid aoe", state))
                    ChangeStrategy("+avoid aoe", state);
    }

    // Bot in BG, but master no longer part of a group: release master
    // Exclude alt and addclass bots as they rely on current (real player) master, security-wise.
    if (bot->InBattleground() && sRandomPlayerbotMgr.IsRandomBot(bot) && master && !master->GetGroup())
        SetMaster(nullptr);

    PlayerbotAI* masterBotAI = nullptr;
    if (master)
        masterBotAI = GET_PLAYERBOT_AI(master);

    // 3.3.1: a random bot of a group its player left gets no bot for master (it followed it and never left the
    // group); the group goes at the orphan release (AiPlayerbot.CoaOrphanGroupReleaseDelay).
    bool const orphanKept = !master && sRandomPlayerbotMgr.IsRandomBot(bot) &&
                            sPlayerbotAIConfig.coaOrphanGroupReleaseDelay && sRandomPlayerbotMgr.CoaIsOrphanGroup(group);
    if (!orphanKept && (!master || (masterBotAI && !IsSelfBot(master))))
    {
        Player* newMaster = FindNewMaster();
        if (newMaster)
        {
            master = newMaster;
            botAI->SetMaster(newMaster);
            botAI->ResetStrategies();

            if (!bot->InBattleground())
            {
                botAI->ChangeStrategy("+follow", BOT_STATE_NON_COMBAT);

                if (botAI->GetMaster() == botAI->GetGroupLeader())
                    botAI->TellMasterGreeting(PlayerbotTextMgr::instance().GetBotTextOrDefault(
                        "hello_follow", "Hello, I follow you!", {}));
                else
                    botAI->TellMasterGreeting(PlayerbotTextMgr::instance().GetBotTextOrDefault(
                        "hello", "Hello!", {}));
            }
            else
            {
                // we're in a battleground, stay with the pack and focus on objective
                botAI->ChangeStrategy("-follow", BOT_STATE_NON_COMBAT);
            }
        }
    }
}

// A bot sends no landing packet: a fall flag set by a dismount, a jump or a knockback stayed on it,
// and the dungeon finder refused to teleport it into the dungeon ("could NOT be teleported ... Error:
// 2", LFG_TELEPORTERROR_FALLING), leaving the player's own bots outside (jealous-sound #4299, #4818,
// #5372). Standing on the ground and on no falling path, it has landed.
void PlayerbotAI::ClearStaleFall()
{
    // Three marks of a fall, all cleared by the landing packet a bot never sends: the movement flags, the
    // jumping state, and the height the fall started at - a player is "falling" while below it, so a bot
    // that once walked down a slope stayed falling for good (Player::IsFalling).
    bool const falling = bot->HasUnitMovementFlag(MOVEMENTFLAG_FALLING | MOVEMENTFLAG_FALLING_FAR);
    bool const jumping = bot->HasUnitState(UNIT_STATE_JUMPING);
    if ((!falling && !jumping && !bot->IsFalling()) || bot->IsFlying() || bot->IsInFlight() || bot->IsInWater())
        return;
    if (bot->movespline->Initialized() && !bot->movespline->Finalized())
        return;

    float const ground = bot->GetMapHeight(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    if (ground <= INVALID_HEIGHT || bot->GetPositionZ() - ground > 2.0f)
        return;

    if (falling)
        bot->RemoveUnitMovementFlag(MOVEMENTFLAG_FALLING | MOVEMENTFLAG_FALLING_FAR);
    if (jumping)
        bot->ClearUnitState(UNIT_STATE_JUMPING);
    bot->SetFallInformation(0, bot->GetPositionZ());
}

// A bot of a dungeon finder group left outside its dungeon while the run goes on: dead or a ghost when
// the group was teleported ("Error: 1", the tank of a solo queue stayed at the graveyard), falling
// ("Error: 2"), or released at a graveyard after a death inside. It is brought back to life and sent
// into the dungeon the way the dungeon finder does it, as a player would walk back in.
void PlayerbotAI::RejoinLfgDungeon()
{
    Group* group = bot->GetGroup();
    if (!group || !group->isLFGGroup() || bot->IsBeingTeleported())
        return;

    time_t const now = time(nullptr);
    if (now - lfgRejoinAt < 5)
        return;

    uint32 const mapId = sLFGMgr->GetDungeonMapId(group->GetGUID());
    if (!mapId || bot->GetMapId() == mapId || sLFGMgr->GetState(group->GetGUID()) != lfg::LFG_STATE_DUNGEON)
        return;

    lfgRejoinAt = now;

    // The finder picks dungeons from the DBC level range while the entrance checks
    // dungeon_access_template: a bot below that level would be revived and sent to the door every
    // 5 seconds forever. It leaves the group instead, so the finder can offer the seat to someone else.
    if (DungeonProgressionRequirements const* access = sObjectMgr->GetAccessRequirement(mapId, group->GetDifficulty(false)))
        if ((access->levelMin && bot->GetLevel() < access->levelMin) || (access->levelMax && bot->GetLevel() > access->levelMax))
        {
            LOG_INFO("playerbots", "Bot {} (level {}) cannot enter dungeon map {} (levels {}-{}), leaving the finder group",
                     bot->GetName(), bot->GetLevel(), mapId, access->levelMin, access->levelMax);
            bot->RemoveFromGroup();
            return;
        }

    if (!bot->IsAlive())
    {
        bot->ResurrectPlayer(1.0f);
        bot->SpawnCorpseBones();
    }
    if (!bot->IsAlive())
        return;

    // Whatever it was doing on its own stops first: a dungeon finder bot kept roaming the world, the
    // core counts a slope it walks down as a fall, and the teleport was refused every time (Error 2).
    if (bot->IsFalling() || bot->HasUnitState(UNIT_STATE_JUMPING))
    {
        bot->StopMoving();
        bot->GetMotionMaster()->Clear();
        bot->RemoveUnitMovementFlag(MOVEMENTFLAG_FALLING | MOVEMENTFLAG_FALLING_FAR);
        bot->ClearUnitState(UNIT_STATE_JUMPING);
        bot->SetFallInformation(0, bot->GetPositionZ());
    }
    sLFGMgr->TeleportPlayer(bot, false);
}
// A bot alive when its master released was told to wait there, and only reclaiming the corpse near it
// brought it back to follow: bots dead by then, or a master raised by a spirit healer, a resurrection or a
// GM, kept "stay" for good (player report, Road to De Other Side, 24/10). The wait ends once the master lives.
void PlayerbotAI::ResumeFollowAfterMasterRevive()
{
    if (!waitingForMasterRevive)
        return;
    if (!HasStrategy("stay", BOT_STATE_NON_COMBAT))
    {
        waitingForMasterRevive = false;
        return;
    }
    if (!master || !master->IsInWorld() || !master->IsAlive())
        return;

    waitingForMasterRevive = false;
    ChangeStrategy("+follow,-stay", BOT_STATE_NON_COMBAT);
}

void PlayerbotAI::UpdateAIInternal([[maybe_unused]] uint32 elapsed, bool minimal)
{

    if (!bot || !bot->GetSession())
        return;

    if (!bot->IsInWorld() || bot->IsBeingTeleported() || bot->IsDuringRemoveFromWorld())
        return;

    if (!bot->GetMap())
        return; // instances are created and destroyed on demand

    ClearStaleFall();
    RejoinLfgDungeon();
    ResumeFollowAfterMasterRevive();

    // Only build the metric name when the profiler is enabled; start() returns nullptr otherwise.
    PerfMonitorOperation* pmo = nullptr;
    if (sPlayerbotAIConfig.perfMonEnabled)
    {
        std::string const mapString = WorldPosition(bot).isOverworld() ? std::to_string(bot->GetMapId()) : "I";
        pmo = sPerfMonitor.start(PERF_MON_TOTAL, "PlayerbotAI::UpdateAIInternal " + mapString);
    }

    ExternalEventHelper helper(aiObjectContext);

    std::vector<WorldPacket> heard;
    {
        std::lock_guard<std::mutex> lock(heardChatLock);
        heard.swap(heardChat);
    }
    for (WorldPacket const& packet : heard)
        HearChat(packet);

    // chat replies
    for (auto it = chatReplies.begin(); it != chatReplies.end();)
    {
        time_t checkTime = it->m_time;
        if (checkTime && time(0) < checkTime)
        {
            ++it;
            continue;
        }

        ChatReplyAction::ChatReplyDo(bot, it->m_type, it->m_guid1, it->m_msg, it->m_chanName, it->m_name);
        it = chatReplies.erase(it);
    }

    HandleCommands();
    CoaAltBags::Drain(this);
    // Items given by another alt of the master, stored here (AiPlayerbot.CoaGiveToAlt.Enable).
    CoaAltGive::Tick(this);
    // CoA Economy 3.4.2: a trade window's status, before anything can put the update off (IA MIND+'s hold).
    CoaRunTradeStatus();

    // logout if logout timer is ready or if instant logout is possible
    if (bot->GetSession()->isLogingOut())
    {
        WorldSession* botWorldSessionPtr = bot->GetSession();
        bool logout = botWorldSessionPtr->ShouldLogOut(time(nullptr));
        if (!master || !master->IsInWorld() || !master->GetSession() || !master->GetSession()->GetPlayer())
            logout = true;

        if (bot->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_RESTING) || bot->HasUnitState(UNIT_STATE_IN_FLIGHT) ||
            botWorldSessionPtr->HasPermission(rbac::RBAC_PERM_INSTANT_LOGOUT))
        {
            logout = true;
        }

        if (master && master->IsInWorld() &&
            (master->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_RESTING) || master->HasUnitState(UNIT_STATE_IN_FLIGHT) ||
             (master->GetSession() &&
              master->GetSession()->HasPermission(rbac::RBAC_PERM_INSTANT_LOGOUT))))
        {
            logout = true;
        }

        if (logout)
        {
            PlayerbotMgr* masterBotMgr = nullptr;
            if (master)
                masterBotMgr = GET_PLAYERBOT_MGR(master);
            if (masterBotMgr)
            {
                masterBotMgr->LogoutPlayerBot(bot->GetGUID());
            }
            else
            {
                sRandomPlayerbotMgr.LogoutPlayerBot(bot->GetGUID());
            }
            return;
        }

        SetNextCheckDelay(sPlayerbotAIConfig.reactDelay);
        return;
    }

    botOutgoingPacketHandlers.Handle(helper);
    masterIncomingPacketHandlers.Handle(helper);
    masterOutgoingPacketHandlers.Handle(helper);

    // IA MIND+ (AiPlayerbot.CoaMind.Hold): a random bot a real player talks with stays by them, facing them; never
    // in combat, and its own plans wait until the talk ends (CoaLiveMind.cpp).
    if (CoaLiveMind::HoldTick(bot))
    {
        SetNextCheckDelay(1000);
        return;
    }

    DoNextAction(minimal);

    if (pmo)
        pmo->finish();
}

// A command of the master (a real player): a list asked again within 2 s (SquidBots Lite refreshing) came back short,
// because TellMaster drops a line said less than 2 s before, so the master's list commands start from a clean slate;
// and a command waited for the next AI update, up to 18 s while the bot eats or drinks (as an invitation did), so the
// master's commands wake it, at most once a second.
// CoA Economy 3.4.2: the trade window's statuses of the bot, in order, as the "trade status" trigger ran them (accept
// trade, then equip upgrades), but at once: the trigger's action waited in the engine's queue and could expire there.
void PlayerbotAI::CoaRunTradeStatus()
{
    std::vector<WorldPacket> statuses;
    {
        std::lock_guard<std::mutex> lock(coaTradeLock);
        if (coaTradeStatus.empty())
            return;
        statuses.swap(coaTradeStatus);
    }
    for (WorldPacket const& received : statuses)
    {
        WorldPacket packet(received);
        packet.rpos(0);
        uint32 status = 0;
        if (packet.size() >= 4)
            packet >> status;
        packet.rpos(0);
        Event event("trade status", packet);
        bool const done = DoSpecificAction("accept trade", event, true);
        DoSpecificAction("equip upgrades packet action", event, true);
        CoaWorld::LogEvent("trade", bot->GetName(), CoaEconomyRules::TradeTraceText(status, done));
    }
}

void PlayerbotAI::OnMasterCommand(std::string const& filtered, Player* fromPlayer)
{
    if (!fromPlayer || fromPlayer != master || GET_PLAYERBOT_AI(fromPlayer))
        return;

    static std::set<std::string> const lists = {"c", "bank", "quests all", "mount ?", "talents ?", "co ?", "nc ?", "stats"};
    if (lists.contains(filtered))
        whispers.clear();

    time_t const now = time(nullptr);
    if (now != lastMasterWakeAt)
    {
        lastMasterWakeAt = now;
        SetNextCheckDelay(0);
    }
}

void PlayerbotAI::HandleCommands()
{
    ExternalEventHelper helper(aiObjectContext);

    for (auto it = chatCommands.begin(); it != chatCommands.end();)
    {
        time_t& checkTime = it->GetTime();
        if (checkTime && time(nullptr) < checkTime)
        {
            ++it;
            continue;
        }

        Player* owner = it->GetOwner();
        if (!owner)
        {
            it = chatCommands.erase(it);
            continue;
        }

        std::string const& command = it->GetCommand();
        if (command.empty())
        {
            it = chatCommands.erase(it);
            continue;
        }

        if (it->GetType() != CHAT_MSG_WHISPER && CoaStatWeightsRules::IsCommand(command))
        {
            it = chatCommands.erase(it);
            continue;
        }

        if (!helper.ParseChatCommand(command, owner, it->GetType() == CHAT_MSG_WHISPER) &&
            it->GetType() == CHAT_MSG_WHISPER)
        {
            // ostringstream out; out << "Unknown command " << command;
            // TellPlayer(out);
            // helper.ParseChatCommand("help");
        }

        it = chatCommands.erase(it);
    }
}

std::map<std::string, ChatMsg> chatMap;
void PlayerbotAI::HandleCommand(uint32 type, std::string const& text, Player& fromPlayer, const uint32 lang)
{
    if (!bot)
        return;

    std::string filtered = text;

    if (!IsAllowedCommand(filtered) && !GetSecurity()->CheckLevelFor(PlayerbotSecurityLevel::PLAYERBOT_SECURITY_INVITE,
                                                                     type != CHAT_MSG_WHISPER, &fromPlayer))
        return;

    if (type == CHAT_MSG_ADDON)
        return;

    if (filtered.find("BOT\t") == 0)  // Mangosbot has BOT prefix so we remove that.
        filtered = filtered.substr(4);
    else if (lang == LANG_ADDON)  // Other addon messages should not command bots.
        return;

    if (type == CHAT_MSG_SYSTEM)
        return;

    if (filtered.find(sPlayerbotAIConfig.commandSeparator) != std::string::npos)
    {
        std::vector<std::string> commands;
        split(commands, filtered, sPlayerbotAIConfig.commandSeparator.c_str());
        for (std::vector<std::string>::iterator i = commands.begin(); i != commands.end(); ++i)
        {
            HandleCommand(type, *i, fromPlayer);
        }
        return;
    }

    if (!sPlayerbotAIConfig.commandPrefix.empty())
    {
        if (filtered.find(sPlayerbotAIConfig.commandPrefix) != 0)
            return;

        filtered = filtered.substr(sPlayerbotAIConfig.commandPrefix.size());
    }

    if (chatMap.empty())
    {
        chatMap["#w "] = CHAT_MSG_WHISPER;
        chatMap["#p "] = CHAT_MSG_PARTY;
        chatMap["#r "] = CHAT_MSG_RAID;
        chatMap["#a "] = CHAT_MSG_ADDON;
        chatMap["#g "] = CHAT_MSG_GUILD;
    }
    currentChat = std::pair<ChatMsg, time_t>(CHAT_MSG_WHISPER, 0);
    if (!GET_PLAYERBOT_AI(&fromPlayer))
        lastCommandAt = time(nullptr);
    for (std::map<std::string, ChatMsg>::iterator i = chatMap.begin(); i != chatMap.end(); ++i)
    {
        if (filtered.find(i->first) == 0)
        {
            filtered = filtered.substr(3);
            currentChat = std::pair<ChatMsg, time_t>(i->second, time(0) + 2);
            break;
        }
    }

    filtered = chatFilter.Filter(trim((std::string&)filtered));
    if (filtered.empty())
        return;

    if (!IsAllowedCommand(filtered) &&
        !GetSecurity()->CheckLevelFor(PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, type != CHAT_MSG_WHISPER,
                                      &fromPlayer))
    {
        if (filtered == "summon")
            LOG_WARN("playerbots", "coa summon: {} refuses the summon of {} (its master: {})", bot->GetName(),
                     fromPlayer.GetName(), master ? master->GetName() : std::string("none"));
        return;
    }

    // "debug" answers with the bot's AI state: it goes through the same security gate as every other command
    // (a player at INVITE level read it before).
    if (filtered.substr(0, 6) == "debug ")
    {
        std::string response = HandleRemoteCommand(filtered.substr(6));
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_ADDON, LANG_ADDON, bot->GetGUID(), {}, response, CHAT_TAG_NONE,
                                     bot->GetName());
        ServerFacade::instance().SendPacket(&fromPlayer, &data);
        return;
    }

    OnMasterCommand(filtered, &fromPlayer);

    if (type == CHAT_MSG_RAID_WARNING && filtered.find(bot->GetName()) != std::string::npos &&
        filtered.find("award") == std::string::npos)
    {
        chatCommands.push_back(ChatCommandHolder("warning", &fromPlayer, type));
        return;
    }

    if ((filtered.size() > 2 && filtered.substr(0, 2) == "d ") ||
        (filtered.size() > 3 && filtered.substr(0, 3) == "do "))
    {
        Event event("do", "", &fromPlayer);
        std::string action = filtered.substr(filtered.find(" ") + 1);
        // A sentence in party chat that happens to begin with "do" is not a failed order: without
        // this, "do you remember the fight?" answers every player with one "unknown action" per bot.
        // A whisper still reports it, because there the word can only have been meant as one.
        DoSpecificAction(action, event, type != CHAT_MSG_WHISPER);
    }

    if (ChatHelper::parseValue("command", filtered).substr(0, 3) == "do ")
    {
        Event event("do", "", &fromPlayer);
        std::string action = ChatHelper::parseValue("command", filtered);
        action = action.substr(3);
        DoSpecificAction(action, event);
    }
    else if (type != CHAT_MSG_WHISPER && filtered.size() > 6 && filtered.substr(0, 6) == "queue ")
    {
        std::string remaining = filtered.substr(filtered.find(" ") + 1);
        int index = 1;
        Group* group = bot->GetGroup();
        if (group)
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                if (ref->GetSource() == master)
                    continue;

                if (ref->GetSource() == bot)
                    break;

                index++;
            }
        }

        chatCommands.push_back(ChatCommandHolder(remaining, &fromPlayer, type, time(0) + index));
    }
    else if (filtered == "reset")
    {
        Reset(true);
    }

    // TODO: missing implementation to port
    /*else if (filtered == "logout")
    {
        if (!(bot->IsStunnedByLogout() || bot->GetSession()->isLogingOut()))
        {
            if (type == CHAT_MSG_WHISPER)
                TellPlayer(&fromPlayer, BOT_TEXT("logout_start"));

            if (master && master->GetPlayerbotMgr())
                SetShouldLogOut(true);
        }
    }
    else if (filtered == "logout cancel")
    {
        if (bot->IsStunnedByLogout() || bot->GetSession()->isLogingOut())
        {
            if (type == CHAT_MSG_WHISPER)
                TellPlayer(&fromPlayer, BOT_TEXT("logout_cancel"));

            WorldPacket p;
            bot->GetSession()->HandleLogoutCancelOpcode(p);
            SetShouldLogOut(false);
        }
    }
    else if ((filtered.size() > 5) && (filtered.substr(0, 5) == "wait ") && (filtered.find("wait for attack") ==
    std::string::npos))
    {
        std::string remaining = filtered.substr(filtered.find(" ") + 1);
        uint32 delay = atof(remaining.c_str()) * IN_MILLISECONDS;
        if (delay > 20000)
        {
            bot->TellMaster(&fromPlayer, "Max wait time is 20 seconds!");
            return;
        }

        IncreaseAIInternalUpdateDelay(delay);
        isWaiting = true;
        TellPlayer(&fromPlayer, "Waiting for " + remaining + " seconds!");
        return;
    }*/

    else
    {
        chatCommands.push_back(ChatCommandHolder(filtered, &fromPlayer, type));
    }
}

void PlayerbotAI::HandleTeleportAck()
{
    if (!bot || !bot->GetSession())
        return;

    // Skip acknowledgment for selfbots. The player's client handles that.
    if (IsSelfBot(bot))
        return;

    /*
     * FAR TELEPORT (worldport / map change)
     * Player may NOT be in world or grid here.
     * Handle this FIRST.
     */
    if (bot->IsBeingTeleportedFar())
    {
        bot->GetSession()->HandleMoveWorldportAck();

        // after worldport ACK the player should be in a valid map
        if (!bot->GetMap())
        {
            LOG_ERROR("playerbot", "Bot {} has no map after worldport ACK", bot->GetGUID().ToString());
            return;
        }

        // apply instance-related strategies after map attach
        if (sPlayerbotAIConfig.applyInstanceStrategies)
            ApplyInstanceStrategies(bot->GetMapId(), true);

        if (sPlayerbotAIConfig.restrictHealerDPS)
            EvaluateHealerDpsStrategy();

        // reset AI state after teleport
        Reset(true);

        // clear movement only AFTER teleport is finalized and bot is in world. Skip during a taxi map-transfer
        if (bot->IsInWorld() && bot->GetMotionMaster() && !bot->IsInFlight())
        {
            bot->GetMotionMaster()->Clear(true);
            bot->StopMoving();
        }

        // simulate far teleport latency (cmangos-style)
        SetNextCheckDelay(urand(2000, 5000));
        return;
    }

    /*
     * NEAR TELEPORT (same map / instance)
     * Player MUST be in world (and in grid).
     */
    if (bot->IsBeingTeleportedNear())
    {
        if (!bot->IsInWorld())
            return;

        Player* plMover = bot->m_mover ? bot->m_mover->ToPlayer() : nullptr;
        if (!plMover)
            return;

        WorldPacket p(MSG_MOVE_TELEPORT_ACK, 20);
        p << plMover->GetPackGUID();
        p << uint32(0);  // flags
        p << uint32(0);  // time

        bot->GetSession()->HandleMoveTeleportAck(p);

        // clear movement after successful relocation
        if (bot->GetMotionMaster())
        {
            bot->GetMotionMaster()->Clear(true);
            bot->StopMoving();
        }

        // simulate near teleport latency
        SetNextCheckDelay(urand(1000, 2000));
        return;
    }
}

void PlayerbotAI::Reset(bool full)
{
    if (bot->HasUnitState(UNIT_STATE_IN_FLIGHT))
        return;

    WorldSession* botWorldSessionPtr = bot->GetSession();
    bool logout = botWorldSessionPtr->ShouldLogOut(time(nullptr));

    // cancel logout
    if (!logout && bot->GetSession()->isLogingOut())
    {
        WorldPackets::Character::LogoutCancel data = WorldPacket(CMSG_LOGOUT_CANCEL);
        bot->GetSession()->HandleLogoutCancelOpcode(data);
        TellMaster(PlayerbotTextMgr::instance().GetBotTextOrDefault(
            "logout_cancel", "Logout cancelled!", {}));
    }

    currentEngine = engines[BOT_STATE_NON_COMBAT];
    currentState = BOT_STATE_NON_COMBAT;
    nextAICheckDelay = 0;
    whispers.clear();

    aiObjectContext->GetValue<Unit*>("old target")->Set(nullptr);
    aiObjectContext->GetValue<Unit*>("current target")->Set(nullptr);
    aiObjectContext->GetValue<GuidVector>("prioritized targets")->Reset();
    aiObjectContext->GetValue<ObjectGuid>("pull target")->Set(ObjectGuid::Empty);
    aiObjectContext->GetValue<ObjectGuid>("pull strategy target")->Set(ObjectGuid::Empty);
    aiObjectContext->GetValue<GuidPosition>("rpg target")->Set(GuidPosition());
    aiObjectContext->GetValue<LootObject>("loot target")->Set(LootObject());
    // "lfg proposal" is kept: a bot waiting to accept (in combat, dead, teleported to a graveyard) must still answer.
    // LfgAcceptAction forgets it once the proposal ends or expires.
    bot->SetTarget();

    LastSpellCast& lastSpell = aiObjectContext->GetValue<LastSpellCast&>("last spell cast")->Get();
    lastSpell.Reset();

    if (full)
    {
        aiObjectContext->GetValue<LastMovement&>("last movement")->Get().Set(nullptr);
        aiObjectContext->GetValue<LastMovement&>("last area trigger")->Get().Set(nullptr);
        aiObjectContext->GetValue<LastMovement&>("last taxi")->Get().Set(nullptr);
        aiObjectContext->GetValue<TravelTarget*>("travel target")
            ->Get()
            ->setTarget(TravelMgr::instance().nullTravelDestination, TravelMgr::instance().nullWorldPosition, true);
        aiObjectContext->GetValue<TravelTarget*>("travel target")->Get()->setStatus(TRAVEL_STATUS_EXPIRED);
        aiObjectContext->GetValue<TravelTarget*>("travel target")->Get()->setExpireIn(1000);
        rpgInfo = NewRpgInfo();
    }

    aiObjectContext->GetValue<GuidSet&>("ignore rpg target")->Get().clear();

    bot->GetMotionMaster()->Clear();
    bot->CastStop();

    if (full)
    {
        for (uint8 i = 0; i < BOT_STATE_MAX; i++)
        {
            engines[i]->Init();
        }
    }
}

void PlayerbotAI::LeaveOrDisbandGroup()
{
    if (!bot || !bot->GetGroup() || IsSelfBot(bot))
        return;

    WorldPacket* packet = new WorldPacket(CMSG_GROUP_DISBAND);
    bot->GetSession()->QueuePacket(packet);
}

bool PlayerbotAI::IsAllowedCommand(std::string const text)
{
    if (unsecuredCommands.empty())
    {
        unsecuredCommands.insert("who");
        unsecuredCommands.insert("wts");
        unsecuredCommands.insert("sendmail");
        unsecuredCommands.insert("invite");
        unsecuredCommands.insert("leave");
        unsecuredCommands.insert("lfg");
        unsecuredCommands.insert("pvp stats");
        unsecuredCommands.insert("rpg status");
    }

    for (std::set<std::string>::iterator i = unsecuredCommands.begin(); i != unsecuredCommands.end(); ++i)
    {
        if (text.find(*i) == 0)
        {
            return true;
        }
    }

    return false;
}

void PlayerbotAI::HandleCommand(uint32 type, std::string const text, Player* fromPlayer)
{
    if (!GetSecurity()->CheckLevelFor(PLAYERBOT_SECURITY_INVITE, type != CHAT_MSG_WHISPER, fromPlayer))
        return;

    if (type == CHAT_MSG_ADDON)
        return;

    if (type == CHAT_MSG_SYSTEM)
        return;

    if (text.find(sPlayerbotAIConfig.commandSeparator) != std::string::npos)
    {
        std::vector<std::string> commands;
        split(commands, text, sPlayerbotAIConfig.commandSeparator.c_str());
        for (std::vector<std::string>::iterator i = commands.begin(); i != commands.end(); ++i)
        {
            HandleCommand(type, *i, fromPlayer);
        }

        return;
    }

    std::string filtered = text;
    if (!sPlayerbotAIConfig.commandPrefix.empty())
    {
        if (filtered.find(sPlayerbotAIConfig.commandPrefix) != 0)
            return;

        filtered = filtered.substr(sPlayerbotAIConfig.commandPrefix.size());
    }

    if (chatMap.empty())
    {
        chatMap["#w "] = CHAT_MSG_WHISPER;
        chatMap["#p "] = CHAT_MSG_PARTY;
        chatMap["#r "] = CHAT_MSG_RAID;
        chatMap["#a "] = CHAT_MSG_ADDON;
        chatMap["#g "] = CHAT_MSG_GUILD;
    }

    currentChat = std::pair<ChatMsg, time_t>(CHAT_MSG_WHISPER, 0);
    if (fromPlayer && !GET_PLAYERBOT_AI(fromPlayer))
        lastCommandAt = time(nullptr);
    for (std::map<std::string, ChatMsg>::iterator i = chatMap.begin(); i != chatMap.end(); ++i)
    {
        if (filtered.find(i->first) == 0)
        {
            filtered = filtered.substr(3);
            currentChat = std::pair<ChatMsg, time_t>(i->second, time(nullptr) + 2);
            break;
        }
    }

    filtered = chatFilter.Filter(trim(filtered));
    if (filtered.empty())
        return;

    if (!IsAllowedCommand(filtered) &&
        (!GetSecurity()->CheckLevelFor(PLAYERBOT_SECURITY_ALLOW_ALL, type != CHAT_MSG_WHISPER, fromPlayer)))
        return;

    // "debug" answers with the bot's AI state: it goes through the same security gate as every other command
    // (a player at INVITE level read it before).
    if (filtered.substr(0, 6) == "debug ")
    {
        std::string const response = HandleRemoteCommand(filtered.substr(6));
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, (ChatMsg)type, type == CHAT_MSG_ADDON ? LANG_ADDON : LANG_UNIVERSAL, bot,
                                     nullptr, response.c_str());
        fromPlayer->SendDirectMessage(&data);
        return;
    }

    OnMasterCommand(filtered, fromPlayer);

    if (type == CHAT_MSG_RAID_WARNING && filtered.find(bot->GetName()) != std::string::npos &&
        filtered.find("award") == std::string::npos)
    {
        chatCommands.push_back(ChatCommandHolder("warning", fromPlayer, type));
        return;
    }

    if ((filtered.size() > 2 && filtered.substr(0, 2) == "d ") ||
        (filtered.size() > 3 && filtered.substr(0, 3) == "do "))
    {
        std::string const action = filtered.substr(filtered.find(" ") + 1);
        // Same rule as the other HandleCommand: party chat goes through this one. The sender goes with the order, as
        // there: "do join" read the group of an owner that was not given.
        DoSpecificAction(action, Event("do", "", fromPlayer), type != CHAT_MSG_WHISPER);
    }
    else if (type != CHAT_MSG_WHISPER && filtered.size() > 6 && filtered.substr(0, 6) == "queue ")
    {
        std::string const remaining = filtered.substr(filtered.find(" ") + 1);
        uint32 index = 1;

        if (Group* group = bot->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                if (ref->GetSource() == master)
                    continue;

                if (ref->GetSource() == bot)
                    break;

                ++index;
            }
        }

        chatCommands.push_back(ChatCommandHolder(remaining, fromPlayer, type, time(nullptr) + index));
    }
    else if (filtered == "reset")
    {
        Reset(true);
    }
    else if (filtered == "logout")
    {
        if (bot->GetSession()->isLogingOut())
            return;

        // Verify the command came from this bot's master. Also handles nullptr
        if (fromPlayer != master)
        {
            if (type == CHAT_MSG_WHISPER)
            {
                std::string message = PlayerbotTextMgr::instance().GetBotTextOrDefault(
                    "bot_not_your_master", "You are not my master!", {});
                bot->Whisper(message, LANG_UNIVERSAL, fromPlayer);
            }
            return;
        }

        PlayerbotMgr* masterBotMgr = GET_PLAYERBOT_MGR(master);
        if (!masterBotMgr)
            return;

        // Only respond if this bot is in master's collection (alt/addclass)
        if (masterBotMgr->GetPlayerBot(bot->GetGUID()))
        {
            if (type == CHAT_MSG_WHISPER)
            {
                std::string message = PlayerbotTextMgr::instance().GetBotTextOrDefault(
                    "logout_start", "I'm logging out!", {});
                TellMaster(message);
            }

            masterBotMgr->LogoutPlayerBot(bot->GetGUID());
        }
        else if (type == CHAT_MSG_WHISPER)
        {
            std::string message = PlayerbotTextMgr::instance().GetBotTextOrDefault(
                "bot_rndbot_no_logout", "You can't command me to logout!", {});
            TellMaster(message);
        }
    }
    else if (filtered == "logout cancel")
    {
        if (!bot->GetSession()->isLogingOut())
            return;

        if (type == CHAT_MSG_WHISPER)
        {
            std::string message = PlayerbotTextMgr::instance().GetBotTextOrDefault(
                "logout_cancel", "Logout cancelled!", {});
            TellMaster(message);
        }

        WorldPackets::Character::LogoutCancel data = WorldPacket(CMSG_LOGOUT_CANCEL);
        bot->GetSession()->HandleLogoutCancelOpcode(data);
    }
    else
    {
        chatCommands.push_back(ChatCommandHolder(filtered, fromPlayer, type));
    }
}

// A quest a player of the group shares: the core offers it to the bot by sending it the quest's details,
// with the player as "divider". The bot takes it there. The share packet itself reaches the bots empty
// (the core reads it into its own structure first), so the "quest share" trigger never had a quest to
// take: the bots neither accepted nor declined, and a second share found them "busy" (#5074).
void PlayerbotAI::TakeSharedQuest(WorldPacket const& packet)
{
    ObjectGuid const dividerGuid = bot->GetDivider();
    if (dividerGuid.IsEmpty())
        return;
    Player* sharer = ObjectAccessor::FindPlayer(dividerGuid);
    if (!sharer || GET_PLAYERBOT_AI(sharer) || !bot->GetGroup() || bot->GetGroup() != sharer->GetGroup() ||
        bot->GetMap() != sharer->GetMap())
        return;

    WorldPacket details(packet);
    details.rpos(0);
    uint64 giver = 0, divider = 0;
    uint32 questId = 0;
    details >> giver >> divider >> questId;
    Quest const* quest = sObjectMgr->GetQuestTemplate(questId);
    if (!quest)
        return;

    bot->SetDivider(ObjectGuid::Empty);
    if (bot->HasQuest(questId) || !bot->CanTakeQuest(quest, false) || !bot->CanAddQuest(quest, false))
        return;

    sharer->SendPushToPartyResponse(bot, QUEST_PARTY_MSG_ACCEPT_QUEST);
    bot->AddQuestAndCheckCompletion(quest, sharer);
}

static constexpr std::size_t MAX_HEARD_CHAT = 32;

void PlayerbotAI::HearChat(WorldPacket const& packet)
{
    if (!AllowActivity())
        return;

    WorldPacket p(packet);
    if (!p.empty() && (p.GetOpcode() == SMSG_MESSAGECHAT || p.GetOpcode() == SMSG_GM_MESSAGECHAT))
    {
        p.rpos(0);
        uint8 msgtype, chatTag;
        uint32 lang, textLen, unused;
        ObjectGuid guid1, guid2;
        std::string name = "";
        std::string chanName = "";
        std::string message = "";

        p >> msgtype >> lang;
        p >> guid1 >> unused;
        if (guid1.IsEmpty() || p.size() > p.DEFAULT_SIZE)
            return;

        if (lang == LANG_ADDON)
                return;

        if (p.GetOpcode() == SMSG_GM_MESSAGECHAT)
        {
            p >> textLen;
            p >> name;
        }

        switch (msgtype)
        {
            case CHAT_MSG_CHANNEL:
                p >> chanName;
                [[fallthrough]];
            case CHAT_MSG_SAY:
            case CHAT_MSG_PARTY:
            case CHAT_MSG_YELL:
            case CHAT_MSG_WHISPER:
            case CHAT_MSG_GUILD:
                p >> guid2;
                p >> textLen >> message >> chatTag;
                break;
            default:
                return;
        }

        if (chanName == "World")
            return;

        // do not reply to self but always try to reply to real player
        if (guid1 != bot->GetGUID())
        {
            // CoA Live answers a stranger's whispers to a random bot from its bank (CoaLive::OnWhisper).
            if (msgtype == CHAT_MSG_WHISPER && CoaLive::AnswersWhispers(this, guid1))
                return;

            time_t lastChat = GetAiObjectContext()->GetValue<time_t>("last said", "chat")->Get();
            bool isPaused = time(0) < lastChat;
            bool isFromFreeBot = false;
            sCharacterCache->GetCharacterNameByGuid(guid1, name);
            uint32 accountId = sCharacterCache->GetCharacterAccountIdByGuid(guid1);
            isFromFreeBot = sPlayerbotAIConfig.IsInRandomAccountList(accountId);
            bool isMentioned = message.find(bot->GetName()) != std::string::npos;

            // ChatChannelSource chatChannelSource = GetChatChannelSource(bot, msgtype, chanName);

            // random bot speaks, chat CD
            if (isFromFreeBot && isPaused)
                return;

            // BG: react only if mentioned or if not channel and real player spoke
            if (bot->InBattleground() && !(isMentioned || (msgtype != CHAT_MSG_CHANNEL && !isFromFreeBot)))
                return;

            if (HasGameClientMaster() && guid1 != GetMaster()->GetGUID())
                return;

            // Chat off (AiPlayerbot.CoaLive.Chat.Enable = 0), or the living chat speaking without
            // AiPlayerbot.CoaLive.LegacyChat: no reply to chatter, only to the master.
            if (!CoaChat::ChatReplyAllowed(CoaLive::LegacyChatOn(), GetMaster() && guid1 == GetMaster()->GetGUID()))
                return;

            auto itemIds = GetChatHelper()->ExtractAllItemIds(message);
            if (message.starts_with(sPlayerbotAIConfig.toxicLinksPrefix) &&
                (itemIds.size() > 0 || GetChatHelper()->ExtractAllQuestIds(message).size() > 0) &&
                sPlayerbotAIConfig.toxicLinksRepliesChance)
            {
                if (urand(0, 50) > 0 || urand(1, 100) > sPlayerbotAIConfig.toxicLinksRepliesChance)
                    return;
            }
            else if (itemIds.count(19019) && sPlayerbotAIConfig.thunderfuryRepliesChance)
            {
                if (urand(0, 60) > 0 || urand(1, 100) > sPlayerbotAIConfig.thunderfuryRepliesChance)
                    return;
            }
            else
            {
                if (isFromFreeBot && urand(0, 20))
                    return;

                // if (msgtype == CHAT_MSG_GUILD && (!sPlayerbotAIConfig.guildRepliesRate || urand(1, 100) >=
                // sPlayerbotAIConfig.guildRepliesRate)) return;

                if (!isFromFreeBot)
                {
                    // A player writing in a channel is heard by every bot of the zone: answering one in five
                    // buries the player under answers. PublicReplyChance says how many of them may answer.
                    if (!isMentioned && urand(1, 100) > sPlayerbotAIConfig.publicReplyChance)
                        return;
                }
                else
                {
                    if (urand(0, 20 + 10 * isMentioned))
                        return;
                }
            }

            QueueChatResponse(ChatQueuedReply{msgtype, guid1.GetCounter(), guid2.GetCounter(), message,
                                              chanName, name,
                                              time(nullptr) + urand(inCombat ? 10 : 5, inCombat ? 25 : 15)});
            GetAiObjectContext()->GetValue<time_t>("last said", "chat")->Set(time(0) + urand(5, 25));
            return;
        }
    }
}

// 3.7.0: asked first for every packet sent, most of them (auras, moves, object updates) of no use to a bot. The two
// opcode tables come from the registry; the list below is what HandleBotOutgoingPacket reads by itself: an opcode
// added there is added here too (tests/coa_outgoing_opcodes.cpp compares them).
bool PlayerbotAI::ReadsOutgoingOpcode(uint16 opcode)
{
    static auto const read = []
    {
        auto opcodes = std::make_unique<std::bitset<0x10000>>();
        for (uint16 const own : {SMSG_QUESTGIVER_QUEST_DETAILS, SMSG_GROUP_INVITE, SMSG_TRADE_STATUS, SMSG_GROUP_DECLINE,
                                 SMSG_SPELL_FAILURE, SMSG_SPELL_DELAYED, SMSG_EMOTE, SMSG_MESSAGECHAT,
                                 SMSG_FORCE_MOVE_ROOT, SMSG_FORCE_MOVE_UNROOT, SMSG_MOVE_KNOCK_BACK, SMSG_DISMOUNT,
                                 SMSG_TRANSFER_ABORTED})
            opcodes->set(own);
        for (std::size_t const outgoing : {std::size_t(1), std::size_t(2)})
            for (auto const& handler : PacketHandlerRegistry()[outgoing])
                opcodes->set(handler.first);
        return opcodes;
    }();
    return read->test(opcode);
}

void PlayerbotAI::HandleBotOutgoingPacket(WorldPacket const& packet)
{
    if (packet.empty())
        return;

    if (!bot || !bot->IsInWorld() || bot->IsDuringRemoveFromWorld())
        return;

    if (packet.GetOpcode() == SMSG_QUESTGIVER_QUEST_DETAILS)
        TakeSharedQuest(packet);

    // An invitation is answered on the bot's next AI update, and a bot eating or drinking after a
    // fight puts that update off for as long as 18 seconds: the player who invited it waited that
    // long for an answer. Take it now; the meal can wait.
    if (packet.GetOpcode() == SMSG_GROUP_INVITE)
        SetNextCheckDelay(0);

    if (packet.GetOpcode() == SMSG_TRANSFER_ABORTED)
        CoaTellDungeonLimit(this, packet);

    // CoA Economy 3.4.2: a trade window's status is run at the next update, outside the engine's queue, where
    // "accept trade" lost its turn and expired (a random bot never opened a player's window). CoaRunTradeStatus.
    if (packet.GetOpcode() == SMSG_TRADE_STATUS)
    {
        {
            std::lock_guard<std::mutex> lock(coaTradeLock);
            if (CoaEconomyRules::TradeStatusQueued(uint32(coaTradeStatus.size())))
                coaTradeStatus.push_back(packet);
        }
        SetNextCheckDelay(0);
        return;
    }

    // A real player turned down the bot's invite: a word back (AiPlayerbot.CoaLive.PlayerReplies.Enable).
    if (packet.GetOpcode() == SMSG_GROUP_DECLINE)
    {
        WorldPacket p(packet);
        p.rpos(0);
        std::string name;
        p >> name;
        CoaLive::InviteDeclined(bot, name);
    }

    switch (packet.GetOpcode())
    {
        case SMSG_SPELL_FAILURE:
        {
            WorldPacket p(packet);
            p.rpos(0);
            ObjectGuid casterGuid;
            p >> casterGuid.ReadAsPacked();
            if (casterGuid != bot->GetGUID())
                return;
            uint8 count, result;
            uint32 spellId;
            p >> count >> spellId >> result;
            SpellInterrupted(spellId);
            return;
        }
        case SMSG_SPELL_DELAYED:
        {
            WorldPacket p(packet);
            p.rpos(0);
            ObjectGuid casterGuid;
            p >> casterGuid.ReadAsPacked();
            if (casterGuid != bot->GetGUID())
                return;

            uint32 delaytime;
            p >> delaytime;
            if (delaytime <= 1000)
                IncreaseNextCheckDelay(delaytime);
            return;
        }
        case SMSG_EMOTE:  // do not react to NPC emotes
        {
            WorldPacket p(packet);
            ObjectGuid source;
            uint32 emoteId;
            p.rpos(0);
            p >> emoteId >> source;
            if (source.IsPlayer())
                botOutgoingPacketHandlers.AddPacket(packet);

            return;
        }
        case SMSG_MESSAGECHAT:  // do not react to self or if not ready to reply
        {
            if (!sPlayerbotAIConfig.randomBotTalk)
                return;

            {
                std::lock_guard<std::mutex> lock(heardChatLock);
                if (heardChat.size() < MAX_HEARD_CHAT)
                    heardChat.push_back(packet);
            }
            return;
        }
        case SMSG_FORCE_MOVE_ROOT:      // CMSG_FORCE_MOVE_ROOT_ACK
        case SMSG_FORCE_MOVE_UNROOT:    // CMSG_FORCE_MOVE_UNROOT_ACK
        {
            // Quick fix for CMSG_FORCE_MOVE_ROOT_ACK and CMSG_FORCE_MOVE_UNROOT_ACK:
            // this should resolve issues with MOVEMENTFLAG_ROOT being permanently set
            // when rooted during lost client control (charm + root effects)
            // @see https://github.com/azerothcore/azerothcore-wotlk/pull/23147
            bool forceRoot = (packet.GetOpcode() == SMSG_FORCE_MOVE_ROOT);
            if (forceRoot)
            {
                bot->m_movementInfo.RemoveMovementFlag(MOVEMENTFLAG_MASK_MOVING_FLY);
                bot->m_movementInfo.AddMovementFlag(MOVEMENTFLAG_ROOT);
                bot->StopMoving();
            }
            else
                bot->m_movementInfo.RemoveMovementFlag(MOVEMENTFLAG_ROOT);

            return;
        }
        case SMSG_MOVE_KNOCK_BACK:      // CMSG_MOVE_KNOCK_BACK_ACK
        {
            WorldPacket p(packet);
            p.rpos(0);

            ObjectGuid guid;
            uint32 counter;
            float vcos, vsin, horizontalSpeed, verticalSpeed = 0.f;

            p >> guid.ReadAsPacked() >> counter >> vcos >> vsin >> horizontalSpeed >> verticalSpeed;
            if (horizontalSpeed <= 0.1f)
                horizontalSpeed = 0.11f;
            verticalSpeed = -verticalSpeed;

            // A client stops at a ceiling; a bot's spline has no collision and went through it, up to the floor
            // above. The rise is kept under the first model straight above the bot's head (static and dynamic trees).
            if (verticalSpeed > 0.0f && bot->GetMap())
            {
                float const gravity = float(Movement::gravity);
                float const x = bot->GetPositionX();
                float const y = bot->GetPositionY();
                float const headZ = bot->GetPositionZ() + bot->GetCollisionHeight();
                float const topZ = headZ + CoaKnockbackCeiling::FreeRise(verticalSpeed, gravity);
                float ceilingZ = topZ;
                float hitX, hitY, hitZ;
                MapCollisionData& collision = bot->GetMap()->GetMapCollisionData();
                if (collision.GetStaticTree().GetObjectHitPos(x, y, headZ, x, y, topZ, hitX, hitY, hitZ, 0.0f))
                    ceilingZ = std::min(ceilingZ, hitZ);
                if (collision.GetDynamicTree().GetObjectHitPos(bot->GetPhaseMask(), x, y, headZ, x, y, topZ, hitX, hitY,
                                                               hitZ, 0.0f))
                    ceilingZ = std::min(ceilingZ, hitZ);
                if (ceilingZ < topZ)
                    verticalSpeed = CoaKnockbackCeiling::CappedVerticalSpeed(verticalSpeed, gravity, ceilingZ - headZ);
            }

            bot->CastStop();
            bot->StopMoving();
            bot->GetMotionMaster()->Clear();

            // Unit* currentTarget = GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
            bot->GetMotionMaster()->MoveKnockbackFromForPlayer(bot->GetPositionX() - vcos, bot->GetPositionY() - vsin,
                                                               horizontalSpeed, verticalSpeed);

            // bot->AddUnitMovementFlag(MOVEMENTFLAG_FALLING);
            // bot->AddUnitMovementFlag(MOVEMENTFLAG_FORWARD);
            // bot->m_movementInfo.AddMovementFlag(MOVEMENTFLAG_PENDING_STOP);
            // if (bot->m_movementInfo.HasMovementFlag(MOVEMENTFLAG_SPLINE_ELEVATION))
            //     bot->m_movementInfo.RemoveMovementFlag(MOVEMENTFLAG_SPLINE_ELEVATION);
            // bot->GetMotionMaster()->MoveIdle();
            // Position dest = bot->GetPosition();
            // float moveTimeHalf = verticalSpeed / Movement::gravity;
            // float dist = 2 * moveTimeHalf * horizontalSpeed;
            // float max_height = -Movement::computeFallElevation(moveTimeHalf, false, -verticalSpeed);

            // Use a mmap raycast to get a valid destination.
            // bot->GetMotionMaster()->MoveKnockbackFrom(fx, fy, horizontalSpeed, verticalSpeed);

            // // set delay based on actual distance
            // float newdis = sqrt(ServerFacade::instance().GetDistance2d(bot, fx, fy));
            // SetNextCheckDelay((uint32)((newdis / dis) * moveTimeHalf * 4 * IN_MILLISECONDS));

            // // add moveflags

            // // copy MovementInfo
            // MovementInfo movementInfo = bot->m_movementInfo;

            // // send ack
            // WorldPacket ack(CMSG_MOVE_KNOCK_BACK_ACK);
            // // movementInfo.jump.cosAngle = vcos;
            // // movementInfo.jump.sinAngle = vsin;
            // // movementInfo.jump.zspeed = -verticalSpeed;
            // // movementInfo.jump.xyspeed = horizontalSpeed;
            // ack << bot->GetGUID().WriteAsPacked();
            // // bot->m_mover->BuildMovementPacket(&ack);
            // ack << (uint32)0;
            // bot->BuildMovementPacket(&ack);
            // // ack << movementInfo.jump.sinAngle;
            // // ack << movementInfo.jump.cosAngle;
            // // ack << movementInfo.jump.xyspeed;
            // // ack << movementInfo.jump.zspeed;
            // bot->GetSession()->HandleMoveKnockBackAck(ack);

            // // // set jump destination for MSG_LAND packet
            // SetJumpDestination(Position(x, y, z, bot->GetOrientation()));

            // bot->Heart();

            // */
            return;
        }
        case SMSG_DISMOUNT:
        {
            WorldPacket p(packet);
            p.rpos(0);
            ObjectGuid guid;
            p >> guid.ReadAsPacked();
            if (guid != bot->GetGUID())
                return;
            CheckMountStateAction::CompleteDismount(bot);
            return;
        }
        default:
            botOutgoingPacketHandlers.AddPacket(packet);
    }
}

void PlayerbotAI::SpellInterrupted(uint32 spellid)
{
    for (uint8 type = CURRENT_MELEE_SPELL; type <= CURRENT_CHANNELED_SPELL; type++)
    {
        Spell* spell = bot->GetCurrentSpell((CurrentSpellTypes)type);
        if (!spell)
            continue;

        SpellInfo const* spellInfo = spell->GetSpellInfo();
        if (!spellInfo)
            continue;

        if (spellInfo->Id == spellid)
            bot->InterruptSpell((CurrentSpellTypes)type);
    }
    // LastSpellCast& lastSpell = aiObjectContext->GetValue<LastSpellCast&>("last spell cast")->Get();
    // lastSpell.id = 0;
}

int32 PlayerbotAI::CalculateGlobalCooldown(uint32 spellid)
{
    if (!spellid)
        return 0;

    if (bot->HasSpellCooldown(spellid))
        return sPlayerbotAIConfig.globalCoolDown;

    return sPlayerbotAIConfig.reactDelay;
}

void PlayerbotAI::HandleMasterIncomingPacket(WorldPacket const& packet)
{
    // Talking to a quest giver is the master asking as surely as a typed order is: what the bot
    // reports back belongs to that click. Without this the quest lines - which quests it can take,
    // which it just handed in - are dropped as unasked-for chatter wherever BotsWhisperPublic is
    // off. Spells and movement are left out on purpose; those are the chatter that setting exists
    // to stop.
    switch (packet.GetOpcode())
    {
        case CMSG_QUESTGIVER_HELLO:
        case CMSG_GOSSIP_HELLO:
        case CMSG_GAMEOBJ_USE:
        case CMSG_QUESTGIVER_QUERY_QUEST:
        case CMSG_QUESTGIVER_ACCEPT_QUEST:
        case CMSG_QUESTGIVER_COMPLETE_QUEST:
        case CMSG_QUEST_CONFIRM_ACCEPT:
        case CMSG_PUSHQUESTTOPARTY:
            if (Player* master = GetMaster())
                if (!GET_PLAYERBOT_AI(master))
                    lastCommandAt = time(nullptr);
            break;
        default:
            break;
    }

    masterIncomingPacketHandlers.AddPacket(packet);
}

void PlayerbotAI::HandleMasterOutgoingPacket(WorldPacket const& packet)
{
    masterOutgoingPacketHandlers.AddPacket(packet);
}

void PlayerbotAI::ChangeEngine(BotState type)
{
    Engine* engine = engines[type];

    if (currentEngine != engine)
    {
        if (CoaLogsTargets(bot))
        {
            Unit* target = aiObjectContext->GetValue<Unit*>("current target")->Get();
            LOG_INFO("playerbots", "coa engine: {} {} -> {} (in combat {}, attackers {}, target {})", bot->GetName(),
                     currentState == BOT_STATE_COMBAT ? "combat" : currentState == BOT_STATE_DEAD ? "dead" : "non-combat",
                     type == BOT_STATE_COMBAT ? "combat" : type == BOT_STATE_DEAD ? "dead" : "non-combat",
                     bot->IsInCombat() ? 1 : 0, aiObjectContext->GetValue<GuidVector>("attackers")->Get().size(),
                     target ? target->GetName() : "none");
        }
        currentEngine = engine;
        currentState = type;
        ReInitCurrentEngine();

        switch (type)
        {
            case BOT_STATE_COMBAT:
                ChangeEngineOnCombat();
                break;
            case BOT_STATE_NON_COMBAT:
                ChangeEngineOnNonCombat();
                break;
            case BOT_STATE_DEAD:
                // LOG_DEBUG("playerbots",  "=== {} DEAD ===", bot->GetName().c_str());
                break;
            default:
                break;
        }
    }
}

void PlayerbotAI::ChangeEngineOnCombat()
{
    CoaRestoreAncestralCombat(bot);
    coaAncestralCombatCheckedAt = getMSTime();

    if (HasStrategy("wait for attack", BOT_STATE_COMBAT))
        aiObjectContext->GetValue<time_t>("combat start time")->Set(time(nullptr));

    if (HasStrategy("stay", BOT_STATE_COMBAT))
    {
        aiObjectContext->GetValue<PositionInfo>("pos", "stay")
            ->Set(PositionInfo(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetMapId()));
    }
}

void PlayerbotAI::ChangeEngineOnNonCombat()
{
    if (HasStrategy("wait for attack", BOT_STATE_COMBAT))
        aiObjectContext->GetValue<time_t>("combat start time")->Set(0);

    if (HasStrategy("stay", BOT_STATE_NON_COMBAT))
    {
        aiObjectContext->GetValue<PositionInfo>("pos", "stay")->Reset();
    }

    // A Wildcard Hero drafted in combat takes its stat path now, with the role and range that come with it.
    if (TakeDueWildcardPath(bot) && DraftWildcardBuild(bot))
        ResetStrategies();
}

void PlayerbotAI::DoNextAction(bool min)
{
    // Only a far teleport of the master holds its bots: Blink and the like are near ones.
    if (!bot->IsInWorld() || bot->IsBeingTeleported() || (GetMaster() && GetMaster()->IsBeingTeleportedFar()))
    {
        SetNextCheckDelay(sPlayerbotAIConfig.globalCoolDown);
        return;
    }

    // Change engine if just died
    bool isBotAlive = bot->IsAlive();
    if (currentEngine != engines[BOT_STATE_DEAD] && !isBotAlive)
    {
        // Death Count to prevent skeleton piles
        // Player* master = GetMaster();  // warning here - whipowill
        if (!IsRealPlayer(master) && !bot->InBattleground())
        {
            uint32 dCount = aiObjectContext->GetValue<uint32>("death count")->Get();
            aiObjectContext->GetValue<uint32>("death count")->Set(++dCount);
        }

        aiObjectContext->GetValue<Unit*>("current target")->Set(nullptr);
        aiObjectContext->GetValue<Unit*>("enemy player target")->Set(nullptr);
        aiObjectContext->GetValue<ObjectGuid>("pull target")->Set(ObjectGuid::Empty);
        aiObjectContext->GetValue<ObjectGuid>("pull strategy target")->Set(ObjectGuid::Empty);
        aiObjectContext->GetValue<LootObject>("loot target")->Set(LootObject());

        ChangeEngine(BOT_STATE_DEAD);
        return;
    }

    // Change engine if just ressed (no movement update when rooted)
    if (currentEngine == engines[BOT_STATE_DEAD] && isBotAlive && !bot->IsRooted())
    {
        bot->SendMovementFlagUpdate();

        ChangeEngine(BOT_STATE_NON_COMBAT);
        return;
    }

    // Clear targets if in combat but sticking with old data
    if (currentEngine == engines[BOT_STATE_NON_COMBAT] && bot->IsInCombat())
    {
        Unit* currentTarget = aiObjectContext->GetValue<Unit*>("current target")->Get();
        if (currentTarget != nullptr)
        {
            aiObjectContext->GetValue<Unit*>("current target")->Set(nullptr);
        }

        if (sPlayerbotAIConfig.coaKeepCombatEngine && !aiObjectContext->GetValue<GuidVector>("attackers")->Get().empty())
        {
            ChangeEngine(BOT_STATE_COMBAT);
            return;
        }
    }

    // AiPlayerbot.Coa.AncestralCombatFix: a Barbarian that stays in combat from one pack to the next, or
    // changes form, loses the aura without a new start of fight; looked at again every 5 seconds.
    if (sPlayerbotAIConfig.coaAncestralCombatFix && currentEngine == engines[BOT_STATE_COMBAT] &&
        GetMSTimeDiffToNow(coaAncestralCombatCheckedAt) >= 5000)
    {
        coaAncestralCombatCheckedAt = getMSTime();
        CoaRestoreAncestralCombat(bot);
    }

    // AiPlayerbot.CoaCursedFormUpkeep: a Bloodmage Eternal tank keeps its Cursed Form, looked at every 2 seconds.
    if (sPlayerbotAIConfig.coaCursedFormUpkeep && GetMSTimeDiffToNow(coaCursedFormCheckedAt) >= 2000)
    {
        coaCursedFormCheckedAt = getMSTime();
        CoaKeepCursedForm(this, bot);
    }

    if (!bot->IsInCombat() && GetMSTimeDiffToNow(coaGearCheckedAt) >= 10000)
    {
        coaGearCheckedAt = getMSTime();
        if (sPlayerbotAIConfig.coaGearByContent)
            sRandomPlayerbotMgr.CoaUpdateGear(bot);

        CoaTankThreatBonus(bot);
        CoaTankThreatBuffs(this, bot);

        // In a group with a tank, the pet of a bot that is no tank leaves its taunt (Growl, Torment) to the tank; on its
        // own it casts it again, to hold the mobs off its master. Only in dungeons before: since pets assist in 2.0, they
        // took the boss off a bench tank in the open world up to 10 times a fight (10/10).
        if (Pet* pet = bot->GetPet(); pet && GetCoaRole(bot) != CoaRole::Tank)
        {
            bool instance = bot->GetMap()->IsDungeon();
            if (Group* group = bot->GetGroup(); group && !instance)
                for (GroupReference* ref = group->GetFirstMember(); ref && !instance; ref = ref->next())
                    if (Player* member = ref->GetSource(); member && member != bot && member->IsAlive() && IsTank(member))
                        instance = true;
            for (auto const& [spellId, petSpell] : pet->m_spells)
                if (SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
                    petSpell.state != PETSPELL_REMOVED && info && info->IsAutocastable() && CoaTankOnlySpell(bot, info, pet) &&
                    (petSpell.active == ACT_ENABLED) == instance)
                    pet->ToggleAutocast(info, !instance);
        }

        // A bot indoors gets off its mount: one stayed mounted in the Scarlet Raven Tavern
        // (jealous-sound/azerothcore-wotlk-coa#6802). 3.2.3 (the user: bots riding inside inns): walking too, so it
        // walks in (CoaSafeMove::IndoorDismount); CheckMountState never mounts it again indoors.
        // In a dungeon or a raid, still only, as in 3.2.2.
        if (CoaSafeMove::IndoorDismount(bot->IsMounted(), bot->IsOutdoors(), bot->IsInFlight(), bot->GetTransport(),
                                        bot->InBattleground()) &&
            (!bot->GetMap()->Instanceable() || !bot->isMoving()))
            bot->RemoveAurasByType(SPELL_AURA_MOUNTED);

        // CoA 3.3.1: the end of a flight, for the landing below (LandsAfterTaxi) and the RPG's flight status.
        if (bot->IsInFlight())
            coaTaxiFlightMs = std::max<uint32>(1, getMSTime());
        uint32 const sinceFlight = coaTaxiFlightMs ? getMSTimeDiff(coaTaxiFlightMs, getMSTime()) : UINT32_MAX;
        if (coaTaxiFlightMs && !bot->IsInFlight() && !bot->IsBeingTeleported() &&
            bot->GetMotionMaster()->GetCurrentMovementGeneratorType() != FLIGHT_MOTION_TYPE)
        {
            // Landed, the RPG still "in flight" (its status update may come minutes later): idle now, a new plan.
            if (rpgInfo.GetStatus() == RPG_TRAVEL_FLIGHT)
                if (auto const* flight = std::get_if<NewRpgInfo::TravelFlight>(&rpgInfo.data); flight && flight->inFlight)
                    rpgInfo.ChangeToIdle();
            if (sinceFlight > CoaSafeMove::TAXI_LANDING_MS)
                coaTaxiFlightMs = 0;
        }
        // A bot out of a taxi kept its flying or gravity flag and floated over the flight master: it sends no landing
        // packet (Orgrimmar, jealous-sound/azerothcore-wotlk-coa#6261).
        if (!bot->IsInFlight() && !bot->GetTransport() && !bot->IsInWater() && !bot->HasAuraType(SPELL_AURA_FLY) &&
            !bot->HasAuraType(SPELL_AURA_MOD_INCREASE_MOUNTED_FLIGHT_SPEED) &&
            (bot->HasUnitMovementFlag(MOVEMENTFLAG_FLYING) || bot->HasUnitMovementFlag(MOVEMENTFLAG_DISABLE_GRAVITY)))
        {
            bot->SetDisableGravity(false);
            bot->RemoveUnitMovementFlag(MOVEMENTFLAG_FLYING);
            bot->GetMotionMaster()->MoveFall();
        }
        // 3.1.8 (move audit of 20/11): off a taxi without those flags, a bot still stood at the height of the path's
        // last node, up to a few yards over the ground, for minutes (Morgan's Vigil, Darkshire, Thelsamar). A still
        // bot out of flight, out of water and transport, outdoors, over its floor (CoaSafeMove::DropsToFloor) falls.
        else if (!bot->IsInFlight() && !bot->GetTransport() && !bot->GetVehicle() && !bot->IsInWater() &&
                 !bot->IsFlying() && !bot->IsFalling() && !bot->isMoving() && bot->IsAlive() &&
                 !bot->IsBeingTeleported() && !bot->HasAuraType(SPELL_AURA_FLY) &&
                 // Levitation and hover keep it up on purpose.
                 !bot->HasAuraType(SPELL_AURA_HOVER) && !bot->HasUnitMovementFlag(MOVEMENTFLAG_HOVER))
        {
            // Every 2 s per bot at most: the floor under it is a query. Per map thread, no lock; bounded.
            static thread_local std::unordered_map<uint64, uint32> nextDropCheck;
            if (nextDropCheck.size() > 4096)
                nextDropCheck.clear();
            uint32 const nowMs = getMSTime();
            uint32& next = nextDropCheck[bot->GetGUID().GetRawValue()];
            if (!next || getMSTimeDiff(next, nowMs) < 0x80000000u)
            {
                next = nowMs + 2000;
                float const floorZ = bot->GetFloorZ();
                LiquidData const& liquid = bot->GetLiquidData();
                bool const waterBelow = liquid.Level > INVALID_HEIGHT && liquid.Level >= floorZ;
                if (CoaSafeMove::DropsToFloor(bot->GetPositionZ(), floorZ, bot->IsOutdoors(), waterBelow) ||
                    CoaSafeMove::LandsAfterTaxi(bot->GetPositionZ(), floorZ, waterBelow, sinceFlight))
                    bot->GetMotionMaster()->MoveFall();
            }
        }
    }

    bool minimal = !this->AllowActivity();

    currentEngine->DoNextAction(nullptr, 0, (minimal || min));

    if (minimal)
    {
        // CoA Live (AiPlayerbot.CoaLive.NoAwayFlag): a bot resting its turn of the BotActiveAlone rotation is not
        // shown <Away>: it still talks (channels, trade, whispers), and the chat was full of <Away> bots.
        if (sPlayerbotAIConfig.coaLiveNoAwayFlag)
        {
            if (bot->isAFK() && !IsSelfBot(bot))
                bot->ToggleAFK();
        }
        else if (!bot->isAFK() && !bot->InBattleground() && !HasGameClientMaster())
            bot->ToggleAFK();

        SetNextCheckDelay(sPlayerbotAIConfig.passiveDelay);
        return;
    }
    else if (bot->isAFK() && !IsSelfBot(bot))
        bot->ToggleAFK();

    if (master && master->IsInWorld())
    {
        float distance = ServerFacade::instance().GetDistance2d(bot, master);

        if (master->m_movementInfo.HasMovementFlag(MOVEMENTFLAG_WALKING) && distance < 20.0f)
            bot->m_movementInfo.AddMovementFlag(MOVEMENTFLAG_WALKING);
        else
            bot->m_movementInfo.RemoveMovementFlag(MOVEMENTFLAG_WALKING);

        if (master->IsSitState() && nextAICheckDelay < 1000)
        {
            if (!bot->isMoving() && distance < 10.0f)
                bot->SetStandState(UNIT_STAND_STATE_SIT);
        }
        // Not out of an aura that seats its wearer: Rejuvenating Rays sat the bot again every tick
        // (jealous-sound/azerothcore-wotlk-coa#4572).
        else if (nextAICheckDelay < 1000 && !(bot->GetInterruptMask() & AURA_INTERRUPT_FLAG_NOT_SEATED))
            bot->SetStandState(UNIT_STAND_STATE_STAND);
    }
    else if (bot->m_movementInfo.HasMovementFlag(MOVEMENTFLAG_WALKING))
        bot->m_movementInfo.RemoveMovementFlag(MOVEMENTFLAG_WALKING);
    // CoA 3.2.2 (the user: bots standing on chairs): not out of its City Life seat while it holds it.
    else if ((nextAICheckDelay < 1000) && bot->IsSitState() && !(bot->GetInterruptMask() & AURA_INTERRUPT_FLAG_NOT_SEATED) &&
             !CoaCityLife::KeepsSeated(this))
        bot->SetStandState(UNIT_STAND_STATE_STAND);

    bool hasMountAura = bot->HasAuraType(SPELL_AURA_MOD_INCREASE_MOUNTED_SPEED) ||
                        bot->HasAuraType(SPELL_AURA_MOD_INCREASE_MOUNTED_FLIGHT_SPEED);
    if (hasMountAura && !bot->IsMounted())
    {
        bot->RemoveAurasByType(SPELL_AURA_MOD_INCREASE_MOUNTED_SPEED);
        bot->RemoveAurasByType(SPELL_AURA_MOD_INCREASE_MOUNTED_FLIGHT_SPEED);
    }
}

void PlayerbotAI::ReInitCurrentEngine()
{
    currentEngine->Init();
}

void PlayerbotAI::ChangeStrategy(std::string const names, BotState type)
{
    Engine* e = engines[type];
    if (!e)
        return;

    e->ChangeStrategy(names);
}

void PlayerbotAI::ClearStrategies(BotState type)
{
    Engine* e = engines[type];
    if (!e)
        return;

    e->removeAllStrategies();
}

// Resets only the combat or non-combat engine: wipe strategies, repopulate with class/spec defaults,
// re-apply current map's instance strategy (if any), and call Init() to rebuild trigger/action lists.
void PlayerbotAI::SelectiveResetStrategies(BotState type)
{
    Engine* e = engines[type];
    if (!e)
        return;

    e->removeAllStrategies();

    if (type == BOT_STATE_COMBAT)
        AiFactory::AddDefaultCombatStrategies(bot, this, e);
    else if (type == BOT_STATE_NON_COMBAT)
        AiFactory::AddDefaultNonCombatStrategies(bot, this, e);

    if (sPlayerbotAIConfig.applyInstanceStrategies)
        ApplyInstanceStrategies(bot->GetMapId());

    e->Init();
}

std::vector<std::string> PlayerbotAI::GetStrategies(BotState type)
{
    Engine* e = engines[type];
    if (!e)
        return std::vector<std::string>();

    return e->GetStrategies();
}

void PlayerbotAI::ApplyInstanceStrategies(uint32 mapId, bool tellMaster)
{
    static const std::vector<std::string> allInstanceStrategies =
    {
        "aq20", "aq40", "blacktemple", "bwl", "coa-atalzul", "coa-blackrock-caverns", "coa-other-side", "coa-vaults", "gruulslair", "hyjal", "icc", "karazhan", "magtheridon", "moltencore", "naxx",
        "onyxia", "rs", "ssc", "sunwell", "tbc-ac", "tbc-mech", "tbc-mgt", "tbc-seth", "tbc-ub", "tempestkeep", "ulduar",
        "vanilla-bfd", "vanilla-brd", "vanilla-brs", "vanilla-dm", "vanilla-mara", "vanilla-rfc", "vanilla-rfd", "vanilla-rfk",
        "vanilla-scholo", "vanilla-sfk", "vanilla-sm", "vanilla-st", "vanilla-strat", "vanilla-ulda", "vanilla-wc", "voa", "wotlk-an",
        "wotlk-cos", "wotlk-dtk", "wotlk-eoe",
        "wotlk-fos", "wotlk-gd", "wotlk-hol", "wotlk-hos", "wotlk-nex", "wotlk-occ", "wotlk-ok", "wotlk-os",
        "wotlk-pos", "wotlk-toc", "wotlk-uk", "wotlk-up", "wotlk-vh", "zulaman", "zulgurub"
    };

    for (std::string const& strat : allInstanceStrategies)
    {
        engines[BOT_STATE_COMBAT]->removeStrategy(strat);
        engines[BOT_STATE_NON_COMBAT]->removeStrategy(strat);
    }

    std::string strategyName;
    switch (mapId)
    {
        case 33:
            strategyName = "vanilla-sfk";  // Shadowfang Keep
            break;
        case 43:
            strategyName = "vanilla-wc";  // Wailing Caverns
            break;
        case 47:
            strategyName = "vanilla-rfk";  // Razorfen Kraul
            break;
        case 48:
            strategyName = "vanilla-bfd";  // Blackfathom Deeps
            break;
        case 70:
            strategyName = "vanilla-ulda";  // Uldaman
            break;
        case 109:
            strategyName = "vanilla-st";  // Sunken Temple
            break;
        case 129:
            strategyName = "vanilla-rfd";  // Razorfen Downs
            break;
        case 189:
            strategyName = "vanilla-sm";  // Scarlet Monastery
            break;
        case 229:
            strategyName = "vanilla-brs";  // Blackrock Spire
            break;
        case 230:
            strategyName = "vanilla-brd";  // Blackrock Depths
            break;
        case 249:
            strategyName = "onyxia";  // Onyxia's Lair
            break;
        case 289:
            strategyName = "vanilla-scholo";  // Scholomance
            break;
        case 309:
            strategyName = "zulgurub";  // Zul'Gurub
            break;
        case 329:
            strategyName = "vanilla-strat";  // Stratholme
            break;
        case 349:
            strategyName = "vanilla-mara";  // Maraudon
            break;
        case 389:
            strategyName = "vanilla-rfc";  // Ragefire Chasm
            break;
        case 409:
            strategyName = "moltencore";  // Molten Core
            break;
        case 429:
            strategyName = "vanilla-dm";  // Dire Maul
            break;
        case 469:
            strategyName = "bwl";  // Blackwing Lair
            break;
        case 509:
            strategyName = "aq20";  // Ruins of Ahn'Qiraj
            break;
        case 531:
            strategyName = "aq40";  // Temple of Ahn'Qiraj
            break;
        case 532:
            strategyName = "karazhan";  // Karazhan
            break;
        case 533:
            strategyName = "naxx";  // Naxxramas
            break;
        case 534:
            strategyName = "hyjal";  // The Battle for Mount Hyjal (Hyjal Summit)
            break;
        case 544:
            strategyName = "magtheridon";  // Magtheridon's Lair
            break;
        case 546:
            strategyName = "tbc-ub";  // Coilfang Reservoir: The Underbog
            break;
        case 548:
            strategyName = "ssc";  // Serpentshrine Cavern
            break;
        case 550:
            strategyName = "tempestkeep";  // Tempest Keep: The Eye
            break;
        case 556:
            strategyName = "tbc-seth";  // Auchindoun: Sethekk Halls
            break;
        case 554:
            strategyName = "tbc-mech";  // Tempest Keep: The Mechanar
            break;
        case 558:
            strategyName = "tbc-ac";  // Auchindoun: Auchenai Crypts
            break;
        case 564:
            strategyName = "blacktemple";  // Black Temple
            break;
        case 565:
            strategyName = "gruulslair";  // Gruul's Lair
            break;
        case 568:
            strategyName = "zulaman";  // Zul'Aman
            break;
        case 574:
            strategyName = "wotlk-uk";  // Utgarde Keep
            break;
        case 575:
            strategyName = "wotlk-up";  // Utgarde Pinnacle
            break;
        case 576:
            strategyName = "wotlk-nex";  // The Nexus
            break;
        case 578:
            strategyName = "wotlk-occ";  // The Oculus
            break;
        case 580:
            strategyName = "sunwell";  // The Sunwell Plateau
            break;
        case 585:
            strategyName = "tbc-mgt";  // Magisters' Terrace
            break;
        case 595:
            strategyName = "wotlk-cos";  // The Culling of Stratholme
            break;
        case 599:
            strategyName = "wotlk-hos";  // Halls of Stone
            break;
        case 600:
            strategyName = "wotlk-dtk";  // Drak'Tharon Keep
            break;
        case 601:
            strategyName = "wotlk-an";  // Azjol-Nerub
            break;
        case 602:
            strategyName = "wotlk-hol";  // Halls of Lightning
            break;
        case 603:
            strategyName = "ulduar";  // Ulduar
            break;
        case 604:
            strategyName = "wotlk-gd";  // Gundrak
            break;
        case 608:
            strategyName = "wotlk-vh";  // Violet Hold
            break;
        case 615:
            strategyName = "wotlk-os";  // Obsidian Sanctum
            break;
        case 616:
            strategyName = "wotlk-eoe";  // Eye Of Eternity
            break;
        case 619:
            strategyName = "wotlk-ok";  // Ahn'kahet: The Old Kingdom
            break;
        case 624:
            strategyName = "voa";  // Vault of Archavon
            break;
        case 631:
            strategyName = "icc";  // Icecrown Citadel
            break;
        case 632:
            strategyName = "wotlk-fos";  // The Forge of Souls
            break;
        case 650:
            strategyName = "wotlk-toc";  // Trial of the Champion
            break;
        case 658:
            strategyName = "wotlk-pos";  // Pit of Saron
            break;
        case 724:
            strategyName = "rs";  // Ruby Sanctum
            break;
        case 936:
            strategyName = "coa-vaults";  // Vaults of the Inquisition
            break;
        case 937:
            strategyName = "coa-other-side";  // Road to De Other Side
            break;
        case 890:
            // Atal'zul, the Soulreaver (CoA world boss map)
            if (sPlayerbotAIConfig.coaCombatAtalzulEnable)
                strategyName = "coa-atalzul";
            break;
        case 645:
            // Blackrock Caverns: nothing to add, nor to tell the master, with its options off.
            if (sPlayerbotAIConfig.coaCombatBlackrockCavernsEnable || sPlayerbotAIConfig.coaCombatKillOrderEnable)
                strategyName = "coa-blackrock-caverns";
            break;
        default:
            break;
    }

    if (strategyName.empty())
        return;

    engines[BOT_STATE_COMBAT]->addStrategy(strategyName);
    engines[BOT_STATE_NON_COMBAT]->addStrategy(strategyName);

    if (tellMaster && !strategyName.empty())
    {
        std::ostringstream out;
        out << "Added " << strategyName << " instance strategy";
        TellMasterNoFacing(out.str());
    }
}

bool PlayerbotAI::IsInNonRaidDungeon() const
{
    MapEntry const* mapEntry = sMapStore.LookupEntry(bot->GetMapId());
    return mapEntry && mapEntry->IsNonRaidDungeon();
}

bool PlayerbotAI::HasTargetExclusions() const
{
    return engines[BOT_STATE_COMBAT] && engines[BOT_STATE_COMBAT]->HasTargetExclusions();
}

bool PlayerbotAI::DoSpecificAction(std::string const name, Event event, bool silent, std::string const qualifier)
{
    std::ostringstream out;

    for (uint8 i = 0; i < BOT_STATE_MAX; i++)
    {
        ActionResult res = engines[i]->ExecuteAction(name, event, qualifier);
        switch (res)
        {
            case ACTION_RESULT_UNKNOWN:
                continue;
            case ACTION_RESULT_OK:
                if (!silent)
                {
                    PlaySound(TEXT_EMOTE_NOD);
                }
                return true;
            case ACTION_RESULT_IMPOSSIBLE:
                out << name << ": impossible";
                if (!silent)
                {
                    TellError(out.str());
                    PlaySound(TEXT_EMOTE_NO);
                }
                return false;
            case ACTION_RESULT_USELESS:
                out << name << ": useless";
                if (!silent)
                {
                    TellError(out.str());
                    PlaySound(TEXT_EMOTE_NO);
                }
                return false;
            case ACTION_RESULT_FAILED:
                if (!silent)
                {
                    out << name << ": failed";
                    TellError(out.str());
                }
                return false;
        }
    }

    if (!silent)
    {
        out << name << ": unknown action";
        TellError(out.str());
    }

    return false;
}

bool PlayerbotAI::PlaySound(uint32 emote)
{
    if (EmotesTextSoundEntry const* soundEntry = FindTextSoundEmoteFor(emote, bot->getRace(), bot->getGender()))
    {
        bot->PlayDistanceSound(soundEntry->SoundId);
        return true;
    }

    return false;
}

bool PlayerbotAI::PlayEmote(uint32 emote)
{
    if (!CoaLive::GroupEmoteAllowed(bot))
        return false;
    WorldPacket data(SMSG_TEXT_EMOTE);
    data << (TextEmotes)emote;
    data << EmoteAction::GetNumberOfEmoteVariants((TextEmotes)emote, bot->getRace(), bot->getGender());
    data << ((master && (ServerFacade::instance().GetDistance2d(bot, master) < 30.0f) && urand(0, 1)) ? master->GetGUID()
             : (bot->GetTarget() && urand(0, 1))                                            ? bot->GetTarget()
                                                                                            : ObjectGuid::Empty);
    bot->GetSession()->HandleTextEmoteOpcode(data);

    return false;
}

bool PlayerbotAI::ContainsStrategy(StrategyType type)
{
    for (uint8 i = 0; i < BOT_STATE_MAX; i++)
    {
        if (engines[i]->HasStrategyType(type))
            return true;
    }

    return false;
}

bool PlayerbotAI::HasStrategy(std::string const name, BotState type) { return engines[type]->HasStrategy(name); }

Strategy* PlayerbotAI::GetStrategy(std::string const name, BotState type)
{
    return engines[type] ? engines[type]->GetStrategy(name) : nullptr;
}

void PlayerbotAI::ResetStrategies(bool /*load*/)
{
    for (uint8 i = 0; i < BOT_STATE_MAX; i++)
        engines[i]->removeAllStrategies();

    AiFactory::AddDefaultCombatStrategies(bot, this, engines[BOT_STATE_COMBAT]);
    AiFactory::AddDefaultNonCombatStrategies(bot, this, engines[BOT_STATE_NON_COMBAT]);
    AiFactory::AddDefaultDeadStrategies(bot, this, engines[BOT_STATE_DEAD]);
    if (sPlayerbotAIConfig.applyInstanceStrategies)
        ApplyInstanceStrategies(bot->GetMapId());

    for (uint8 i = 0; i < BOT_STATE_MAX; i++)
        engines[i]->Init();

    coaAvoidAoeOwed = !bot->GetGroup() && !HasGameClientMaster();

    // if (load)
    //     PlayerbotRepository::instance().Load(this);
}

bool PlayerbotAI::IsRanged(Player* player, bool bySpec)
{
    PlayerbotAI* botAi = GET_PLAYERBOT_AI(player);
    if (!bySpec && botAi)
        return botAi->ContainsStrategy(STRATEGY_TYPE_RANGED);

    if (IsCoaBot(player))
        return !IsCoaMeleeHealer(player) && GetCoaStyle(player) != CoaStyle::Melee;

    if (IsRebornBot(player))
        return IsWcrRanged(player);

    int tab = AiFactory::GetPlayerSpecTab(player);
    switch (player->getClass())
    {
        case CLASS_DEATH_KNIGHT:
        case CLASS_WARRIOR:
        case CLASS_ROGUE:
            return false;
            break;
        case CLASS_DRUID:
            if (tab == 1)
            {
                return false;
            }
            break;
        case CLASS_PALADIN:
            if (tab != 0)
            {
                return false;
            }
            break;
        case CLASS_SHAMAN:
            if (tab == 1)
            {
                return false;
            }
            break;
    }

    return true;
}

bool PlayerbotAI::IsMelee(Player* player, bool bySpec) { return !IsRanged(player, bySpec); }

bool PlayerbotAI::IsCaster(Player* player, bool bySpec)
{
    // CoA specializations that shoot on agility are ranged without being casters.
    if (IsCoaBot(player))
        return IsRanged(player, bySpec) && GetCoaStyle(player) == CoaStyle::Caster;

    return IsRanged(player, bySpec) && player->getClass() != CLASS_HUNTER;
}

bool PlayerbotAI::IsCombo(Player* player)
{
    // int tab = AiFactory::GetPlayerSpecTab(player);
    return player->getClass() == CLASS_ROGUE ||
           (player->getClass() == CLASS_DRUID && HasAuraOrTwin(player, 768));  // cat druid
}

bool PlayerbotAI::IsRangedDps(Player* player, bool bySpec)
{
    return IsRanged(player, bySpec) && IsDps(player, bySpec);
}

// If true, indexLivingOnly excludes dead group members from the index, meaning living members shift
// up to fill the gap. Example: if assist heal 0 dies, then assist heal 1 becomes assist heal 0.
// By default, it is false, meaning roles remain stable across deaths.
bool PlayerbotAI::IsAssistHealOfIndex(Player* player, uint8 index, bool indexLivingOnly)
{
    if (!IsHeal(player))
        return false;

    if (indexLivingOnly && !player->IsAlive())
        return false;

    Group* group = player->GetGroup();
    if (!group)
        return false;

    uint8 totalAssistants = 0;
    uint8 assistantsBeforePlayer = 0;
    uint8 nonAssistantsBeforePlayer = 0;
    bool playerFound = false;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || (indexLivingOnly && !member->IsAlive()) || !IsHeal(member))
            continue;

        bool isAssistant = group->IsAssistant(member->GetGUID());

        if (isAssistant)
            totalAssistants++;

        if (member == player)
            playerFound = true;
        else if (!playerFound)
        {
            if (isAssistant)
                assistantsBeforePlayer++;
            else
                nonAssistantsBeforePlayer++;
        }
    }

    if (!playerFound)
        return false;

    // If the player is an assistant, their index is just the number of assistants before them.
    // If they are a non-assistant, their index is shifted by the total number of assistants.
    uint8 playerIndex = group->IsAssistant(player->GetGUID())
        ? assistantsBeforePlayer : (totalAssistants + nonAssistantsBeforePlayer);

    return playerIndex == index;
}

// If true, indexLivingOnly excludes dead group members from the index, meaning living members shift
// up to fill the gap. Example: if assist ranged dps 0 dies, then assist ranged dps 1 becomes assist
// ranged dps 0. By default, it is false, meaning roles remain stable across deaths.
bool PlayerbotAI::IsAssistRangedDpsOfIndex(Player* player, uint8 index, bool indexLivingOnly)
{
    if (!IsRangedDps(player))
        return false;

    if (indexLivingOnly && !player->IsAlive())
        return false;

    Group* group = player->GetGroup();
    if (!group)
        return false;

    uint8 totalAssistants = 0;
    uint8 assistantsBeforePlayer = 0;
    uint8 nonAssistantsBeforePlayer = 0;
    bool playerFound = false;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || (indexLivingOnly && !member->IsAlive()) || !IsRangedDps(member))
            continue;

        bool isAssistant = group->IsAssistant(member->GetGUID());

        if (isAssistant)
            totalAssistants++;

        if (member == player)
            playerFound = true;
        else if (!playerFound)
        {
            if (isAssistant)
                assistantsBeforePlayer++;
            else
                nonAssistantsBeforePlayer++;
        }
    }

    if (!playerFound)
        return false;

    // If the player is an assistant, their index is just the number of assistants before them.
    // If they are a non-assistant, their index is shifted by the total number of assistants.
    uint8 playerIndex = group->IsAssistant(player->GetGUID())
        ? assistantsBeforePlayer : (totalAssistants + nonAssistantsBeforePlayer);

    return playerIndex == index;
}

bool PlayerbotAI::HasAggro(Unit* unit)
{
    if (!IsValidUnit(unit))
        return false;

    // A player main tank ("tank main on") holds what is on the player, in any spec and even when the group's main
    // tank flag is on a bot; under the rescue health, the bots take it back (06/11 review, points 2 and 3).
    Unit* victim = unit->GetVictim();
    if (!victim)
        return false;
    Player* victimPlayer = victim->ToPlayer();
    return CoaHasAggro(victim->GetGUID() == bot->GetGUID(), CoaPlayerMainTank::Hold(bot, unit),
                       victimPlayer && IsTank(victimPlayer), IsExplicitMainTank(bot));
}

bool PlayerbotAI::IsMovementImpaired(Unit* unit)
{
    return unit && (unit->HasAuraType(SPELL_AURA_MOD_ROOT) || unit->IsRooted() || unit->GetSpeedRate(MOVE_RUN) < 1.0f);
}

int32 PlayerbotAI::GetAssistTankIndex(Player* player)
{
    Group* group = player->GetGroup();
    if (!group)
    {
        return -1;
    }

    int counter = 0;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member)
        {
            continue;
        }

        if (player == member)
        {
            return counter;
        }

        if (IsTank(member, true) && group->IsAssistant(member->GetGUID()))
        {
            counter++;
        }
    }

    return 0;
}

int32 PlayerbotAI::GetGroupSlotIndex(Player* player)
{
    Group* group = bot->GetGroup();
    if (!group)
    {
        return -1;
    }
    int counter = 0;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();

        if (!member)
        {
            continue;
        }

        if (player == member)
        {
            return counter;
        }
        counter++;
    }
    return 0;
}

int32 PlayerbotAI::GetRangedIndex(Player* player)
{
    if (!IsRanged(player))
    {
        return -1;
    }
    Group* group = bot->GetGroup();
    if (!group)
    {
        return -1;
    }
    int counter = 0;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();

        if (!member)
        {
            continue;
        }

        if (player == member)
        {
            return counter;
        }
        if (IsRanged(member))
        {
            counter++;
        }
    }
    return 0;
}

int32 PlayerbotAI::GetClassIndex(Player* player, uint8 cls)
{
    if (player->getClass() != cls)
    {
        return -1;
    }
    Group* group = bot->GetGroup();
    if (!group)
    {
        return -1;
    }
    int counter = 0;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();

        if (!member)
        {
            continue;
        }

        if (player == member)
        {
            return counter;
        }
        if (member->getClass() == cls)
        {
            counter++;
        }
    }
    return 0;
}
int32 PlayerbotAI::GetRangedDpsIndex(Player* player)
{
    if (!IsRangedDps(player))
    {
        return -1;
    }
    Group* group = bot->GetGroup();
    if (!group)
    {
        return -1;
    }
    int counter = 0;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();

        if (!member)
        {
            continue;
        }

        if (player == member)
        {
            return counter;
        }
        if (IsRangedDps(member))
        {
            counter++;
        }
    }
    return 0;
}

int32 PlayerbotAI::GetMeleeIndex(Player* player)
{
    if (IsRanged(player))
    {
        return -1;
    }
    Group* group = bot->GetGroup();
    if (!group)
    {
        return -1;
    }
    int counter = 0;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();

        if (!member)
        {
            continue;
        }

        if (player == member)
        {
            return counter;
        }
        if (!IsRanged(member))
        {
            counter++;
        }
    }
    return 0;
}

// Whether the spell hurts its target, itself or by a spell it triggers.
static bool HurtsItsTarget(SpellInfo const* info, uint8 depth = 0)
{
    for (SpellEffectInfo const& effect : info->Effects)
    {
        switch (effect.Effect)
        {
            case SPELL_EFFECT_SCHOOL_DAMAGE:
            case SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL:
            case SPELL_EFFECT_WEAPON_PERCENT_DAMAGE:
            case SPELL_EFFECT_WEAPON_DAMAGE:
            case SPELL_EFFECT_NORMALIZED_WEAPON_DMG:
            case SPELL_EFFECT_HEALTH_LEECH:
            case SPELL_EFFECT_POWER_BURN:
                return true;
            default:
                break;
        }
        if (effect.IsAura() && (effect.ApplyAuraName == SPELL_AURA_PERIODIC_DAMAGE ||
                                effect.ApplyAuraName == SPELL_AURA_PERIODIC_DAMAGE_PERCENT ||
                                effect.ApplyAuraName == SPELL_AURA_PERIODIC_LEECH))
            return true;
        bool const triggers = effect.Effect == SPELL_EFFECT_TRIGGER_SPELL ||
                              effect.Effect == SPELL_EFFECT_TRIGGER_MISSILE ||
                              effect.ApplyAuraName == SPELL_AURA_PERIODIC_TRIGGER_SPELL;
        if (depth < 2 && triggers && effect.TriggerSpell && effect.TriggerSpell != info->Id)
            if (SpellInfo const* triggered = sSpellMgr->GetSpellInfo(effect.TriggerSpell))
                if (HurtsItsTarget(triggered, depth + 1))
                    return true;
    }
    return false;
}

// Spell::Spell's m_canReflect rule, then the chance Unit::SpellHitResult rolls. Under half, the bot casts anyway: a
// passive 10 % reflect must not stop it fighting. Before 2.5 nothing looked: in the Steamvault two bots started 100
// casts on Kalithresh during his 6 s full reflect (player report, 16/10).
bool PlayerbotAI::WouldBeReflected(Unit* caster, SpellInfo const* spellInfo, Unit* target)
{
    if (!caster || !spellInfo || !target || target == caster || !caster->IsValidAttackTarget(target))
        return false;

    // Manastorm, Reflecting: a dummy aura, the module throws the damage back itself. A dispel or a spell steal may take
    // it off.
    if (Player* player = caster->ToPlayer(); player && CoaManastormZones::InUse(player) &&
        target->HasAura(CoaManastormReflectRule::AURA))
    {
        bool const stops = spellInfo->HasEffect(SPELL_EFFECT_INTERRUPT_CAST) ||
                           spellInfo->HasEffect(SPELL_EFFECT_ATTACK_ME) || spellInfo->HasAura(SPELL_AURA_MOD_TAUNT);
        bool const dispels = spellInfo->HasEffect(SPELL_EFFECT_DISPEL) ||
                             spellInfo->HasEffect(SPELL_EFFECT_STEAL_BENEFICIAL_BUFF);
        bool const needed = CoaManastormReflectRule::Needed(stops, dispels, dispels && HurtsItsTarget(spellInfo));
        if (CoaManastormReflectRule::HoldsFire(IsTank(player), needed, player->GetHealthPct()))
            return true;
    }

    if (!target->HasAuraType(SPELL_AURA_REFLECT_SPELLS) && !target->HasAuraType(SPELL_AURA_REFLECT_SPELLS_SCHOOL))
        return false;

    std::function<bool(SpellInfo const*, uint8)> reflected = [&](SpellInfo const* info, uint8 depth)
    {
        bool const canReflect = info->DmgClass == SPELL_DAMAGE_CLASS_MAGIC &&
                                !info->HasAttribute(SPELL_ATTR0_IS_ABILITY) &&
                                !info->HasAttribute(SPELL_ATTR1_NO_REFLECTION) &&
                                !info->HasAttribute(SPELL_ATTR0_NO_IMMUNITIES) && !info->IsPassive() &&
                                (!info->IsPositive() || info->HasEffect(SPELL_EFFECT_DISPEL));
        if (canReflect)
        {
            int32 chance = target->GetTotalAuraModifier(SPELL_AURA_REFLECT_SPELLS);
            chance += target->GetTotalAuraModifierByMiscMask(SPELL_AURA_REFLECT_SPELLS_SCHOOL, info->GetSchoolMask());
            if (chance >= 50)
                return true;
        }

        if (depth >= 2)
            return false;

        for (SpellEffectInfo const& effect : info->Effects)
        {
            bool const triggers = effect.Effect == SPELL_EFFECT_TRIGGER_SPELL ||
                                  effect.Effect == SPELL_EFFECT_TRIGGER_MISSILE ||
                                  effect.ApplyAuraName == SPELL_AURA_PERIODIC_TRIGGER_SPELL;
            if (!triggers || !effect.TriggerSpell || effect.TriggerSpell == info->Id)
                continue;
            if (SpellInfo const* triggered = sSpellMgr->GetSpellInfo(effect.TriggerSpell))
                if (reflected(triggered, depth + 1))
                    return true;
        }
        return false;
    };

    return reflected(spellInfo, 0);
}

bool PlayerbotAI::WouldBeCountered(Player* caster, SpellInfo const* spellInfo, Unit* target)
{
    if (!sPlayerbotAIConfig.coaCombatCounterHoldEnable || !caster || !spellInfo || !target || !target->IsCreature() ||
        !caster->GetMap()->IsDungeon())
        return false;

    CoaCounterRule::Row const* row = CoaCounterRule::Find(caster->GetMapId(), target->GetEntry(),
                                                          static_cast<uint8>(caster->GetMap()->GetDifficulty()));
    if (!row || !CoaCounterRule::Holds(spellInfo->DmgClass == SPELL_DAMAGE_CLASS_MELEE, IsTank(caster),
                                       target->HasAura(row->aura)))
        return false;
    CoaBossMoves::Sign(caster, "holds its melee specials");
    return true;
}

bool PlayerbotAI::IsTank(Player* player, bool bySpec)
{
    PlayerbotAI* botAi = GET_PLAYERBOT_AI(player);
    if (!bySpec && botAi)
        return botAi->ContainsStrategy(STRATEGY_TYPE_TANK);

    if (IsCoaBot(player))
        return GetCoaRole(player) == CoaRole::Tank;

    if (IsRebornBot(player))
        return GetWcrRole(player) == CoaRole::Tank;

    int tab = AiFactory::GetPlayerSpecTab(player);
    switch (player->getClass())
    {
        case CLASS_DEATH_KNIGHT:
            if (tab == DEATH_KNIGHT_TAB_BLOOD || player->HasAura(SPELL_DK_FROST_PRESENCE))
            {
                return true;
            }
            break;
        case CLASS_PALADIN:
            if (tab == PALADIN_TAB_PROTECTION)
            {
                return true;
            }
            break;
        case CLASS_WARRIOR:
            if (tab == WARRIOR_TAB_PROTECTION)
            {
                return true;
            }
            break;
        case CLASS_DRUID:
            if (tab == DRUID_TAB_FERAL && (player->GetShapeshiftForm() == FORM_BEAR ||
                                           player->GetShapeshiftForm() == FORM_DIREBEAR || player->HasAura(16931)))
            {
                return true;
            }
            break;
    }
    return false;
}

bool PlayerbotAI::IsHeal(Player* player, bool bySpec)
{
    PlayerbotAI* botAi = GET_PLAYERBOT_AI(player);
    if (!bySpec && botAi)
        return botAi->ContainsStrategy(STRATEGY_TYPE_HEAL);

    if (IsCoaBot(player))
        return GetCoaRole(player) == CoaRole::Heal;

    if (IsRebornBot(player))
        return GetWcrRole(player) == CoaRole::Heal;

    int tab = AiFactory::GetPlayerSpecTab(player);
    switch (player->getClass())
    {
        case CLASS_PRIEST:
            if (tab == PRIEST_TAB_DISCIPLINE || tab == PRIEST_TAB_HOLY)
            {
                return true;
            }
            break;
        case CLASS_DRUID:
            if (tab == DRUID_TAB_RESTORATION)
            {
                return true;
            }
            break;
        case CLASS_SHAMAN:
            if (tab == SHAMAN_TAB_RESTORATION)
            {
                return true;
            }
            break;
        case CLASS_PALADIN:
            if (tab == PALADIN_TAB_HOLY)
            {
                return true;
            }
            break;
    }
    return false;
}

bool PlayerbotAI::IsDps(Player* player, bool bySpec)
{
    PlayerbotAI* botAi = GET_PLAYERBOT_AI(player);
    if (!bySpec && botAi)
        return botAi->ContainsStrategy(STRATEGY_TYPE_DPS);

    if (IsCoaBot(player))
        return GetCoaRole(player) == CoaRole::Dps;

    if (IsRebornBot(player))
        return GetWcrRole(player) == CoaRole::Dps;

    int tab = AiFactory::GetPlayerSpecTab(player);
    switch (player->getClass())
    {
        case CLASS_MAGE:
        case CLASS_WARLOCK:
        case CLASS_HUNTER:
        case CLASS_ROGUE:
            return true;
        case CLASS_PRIEST:
            if (tab == PRIEST_TAB_SHADOW)
            {
                return true;
            }
            break;
        case CLASS_DRUID:
            if (tab == DRUID_TAB_BALANCE)
            {
                return true;
            }
            if (tab == DRUID_TAB_FERAL && !IsTank(player, bySpec))
            {
                return true;
            }
            break;
        case CLASS_SHAMAN:
            if (tab != SHAMAN_TAB_RESTORATION)
            {
                return true;
            }
            break;
        case CLASS_PALADIN:
            if (tab == PALADIN_TAB_RETRIBUTION)
            {
                return true;
            }
            break;
        case CLASS_DEATH_KNIGHT:
            if (tab != DEATH_KNIGHT_TAB_BLOOD)
            {
                return true;
            }
            break;
        case CLASS_WARRIOR:
            if (tab != WARRIOR_TAB_PROTECTION)
            {
                return true;
            }
            break;
    }
    return false;
}

ObjectGuid PlayerbotAI::GetMainTankGuid(Group* group)
{
    if (!group)
        return ObjectGuid::Empty;

    // CoA Combat, the player leads (AiPlayerbot.CoaCombat.PlayerLed.Enable, CoaPlayerLedRule::ChooseMainTank): the
    // player who opened the Main Tank bar is the main tank, as for CoaGroupTank::Reference; then the stock order.
    if (sPlayerbotAIConfig.coaCombatPlayerLedEnable)
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (member && member->IsAlive() && member->IsInWorld() && CoaPlayerMainTank::IsSet(member))
                return member->GetGUID();
        }

    Group::MemberSlotList const& slots = group->GetMemberSlots();
    for (Group::member_citerator itr = slots.begin(); itr != slots.end(); ++itr)
    {
        // A main tank set by the raid frame but dead stayed main tank: nobody took Maulgar after she died and he
        // roamed 2:50, his Arcing Smash on the damage dealers (report, Gruul 2.5). The next living tank takes over.
        if (itr->flags & MEMBER_FLAG_MAINTANK)
        {
            Player* flagged = ObjectAccessor::FindPlayer(itr->guid);
            if (flagged && flagged->IsAlive())
                return itr->guid;
        }
    }

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (member && IsTank(member) && member->IsAlive())
            return member->GetGUID();
    }

    return ObjectGuid::Empty;
}

bool PlayerbotAI::IsMainTank(Player* player)
{
    Group* group = player->GetGroup();
    if (!group)
        return IsTank(player);

    ObjectGuid const mainTankGuid = GetMainTankGuid(group);
    return !mainTankGuid.IsEmpty() && player->GetGUID() == mainTankGuid;
}

bool PlayerbotAI::IsExplicitMainTank(Player* player)
{
    Group* group = player->GetGroup();
    if (!group)
        return false;

    for (Group::member_citerator itr = group->GetMemberSlots().begin(); itr != group->GetMemberSlots().end(); ++itr)
    {
        if (itr->flags & MEMBER_FLAG_MAINTANK)
            return player->GetGUID() == itr->guid;
    }
    return false;
}

bool PlayerbotAI::IsBotMainTank(Player* player)
{
    if (!player || !player->IsInWorld() || player->IsDuringRemoveFromWorld())
        return false;

    WorldSession* session = player->GetSession();
    if (!session || !session->IsBot())
        return false;

    if (!IsTank(player))
        return false;

    if (IsMainTank(player))
        return true;

    Group* group = player->GetGroup();
    if (!group)
        return true;

    int32 botAssistTankIndex = GetAssistTankIndex(player);
    if (botAssistTankIndex == -1)
        return false;

    for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
    {
        Player* member = gref->GetSource();
        if (!member)
            continue;

        int32 memberAssistTankIndex = GetAssistTankIndex(member);
        if (memberAssistTankIndex == -1)
            continue;

        if (memberAssistTankIndex == botAssistTankIndex && player == member)
            return true;

        if (memberAssistTankIndex < botAssistTankIndex && member->GetSession()->IsBot())
            return false;
    }

    return false;
}

uint32 PlayerbotAI::GetGroupTankNum(Player* player)
{
    Group* group = player->GetGroup();
    if (!group)
        return 0;

    uint32 result = 0;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();

        if (!member)
            continue;

        if (IsTank(member) && member->IsAlive())
            result++;
    }

    return result;
}

bool PlayerbotAI::IsAssistTank(Player* player)
{
    if (!IsTank(player))
        return false;

    Group* group = player->GetGroup();
    if (!group)
        return false;

    return player->GetGUID() != GetMainTankGuid(group);
}

// If true, indexLivingOnly excludes dead group members from the index, meaning living members shift
// up to fill the gap. Example: if assist tank 0 dies, then assist tank 1 becomes assist tank 0.
// By default, it is false, meaning roles remain stable across deaths.
bool PlayerbotAI::IsAssistTankOfIndex(Player* player, uint8 index, bool indexLivingOnly)
{
    if (!IsTank(player))
        return false;

    Group* group = player->GetGroup();
    if (!group)
        return false;

    ObjectGuid const mainTankGuid = GetMainTankGuid(group);

    if (player->GetGUID() == mainTankGuid)
        return false;

    if (indexLivingOnly && !player->IsAlive())
        return false;

    uint8 totalAssistants = 0;
    uint8 assistantsBeforePlayer = 0;
    uint8 nonAssistantsBeforePlayer = 0;
    bool playerFound = false;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || (indexLivingOnly && !member->IsAlive()) || !IsTank(member) ||
            member->GetGUID() == mainTankGuid)
        {
            continue;
        }

        bool isAssistant = group->IsAssistant(member->GetGUID());

        if (isAssistant)
            totalAssistants++;

        if (member == player)
            playerFound = true;
        else if (!playerFound)
        {
            if (isAssistant)
                assistantsBeforePlayer++;
            else
                nonAssistantsBeforePlayer++;
        }
    }

    if (!playerFound)
        return false;

    // If the player is an assistant, their index is just the number of assistants before them.
    // If they are a non-assistant, their index is shifted by the total number of assistants.
    uint8 playerIndex = group->IsAssistant(player->GetGUID())
        ? assistantsBeforePlayer : (totalAssistants + nonAssistantsBeforePlayer);

    return playerIndex == index;
}

namespace acore
{
class UnitByGuidInRangeCheck
{
public:
    UnitByGuidInRangeCheck(WorldObject const* obj, ObjectGuid guid, float range)
        : i_obj(obj), i_range(range), i_guid(guid)
    {
    }
    WorldObject const& GetFocusObject() const { return *i_obj; }
    bool operator()(Unit* u) { return u->GetGUID() == i_guid && i_obj->IsWithinDistInMap(u, i_range); }

private:
    WorldObject const* i_obj;
    float i_range;
    ObjectGuid i_guid;
};

class GameObjectByGuidInRangeCheck
{
public:
    GameObjectByGuidInRangeCheck(WorldObject const* obj, ObjectGuid guid, float range)
        : i_obj(obj), i_range(range), i_guid(guid)
    {
    }
    WorldObject const& GetFocusObject() const { return *i_obj; }
    bool operator()(GameObject* u)
    {
        if (u && i_obj->IsWithinDistInMap(u, i_range) && u->isSpawned() && u->GetGOInfo() && u->GetGUID() == i_guid)
            return true;

        return false;
    }

private:
    WorldObject const* i_obj;
    float i_range;
    ObjectGuid i_guid;
};
};  // namespace acore

Unit* PlayerbotAI::GetUnit(ObjectGuid guid)
{
    if (!guid)
        return nullptr;

    return ObjectAccessor::GetUnit(*bot, guid);
}

Player* PlayerbotAI::GetPlayer(ObjectGuid guid)
{
    Unit* unit = GetUnit(guid);
    return unit ? unit->ToPlayer() : nullptr;
}

uint32 GetCreatureIdForCreatureTemplateId(uint32 creatureTemplateId)
{
    // Map-thread safe: resolve from memory, never the world DB.
    for (auto const& [spawnId, creatureData] : sObjectMgr->GetAllCreatureData())
    {
        if (creatureData.id == creatureTemplateId)
            return spawnId;
    }

    return 0;
}

Unit* PlayerbotAI::GetUnit(CreatureData const* creatureData)
{
    if (!creatureData)
        return nullptr;

    Map* map = sMapMgr->FindMap(creatureData->mapid, 0);
    if (!map)
        return nullptr;

    uint32 spawnId = creatureData->spawnId;
    if (!spawnId)  // workaround for CreatureData with missing spawnId (this just uses first matching creatureId in DB,
                   // but thats ok this method is only used for battlemasters and theres only 1 of each type)
        spawnId = GetCreatureIdForCreatureTemplateId(creatureData->id);
    auto creatureBounds = map->GetCreatureBySpawnIdStore().equal_range(spawnId);
    if (creatureBounds.first == creatureBounds.second)
        return nullptr;

    return creatureBounds.first->second;
}

Creature* PlayerbotAI::GetCreature(ObjectGuid guid)
{
    if (!guid)
        return nullptr;

    return ObjectAccessor::GetCreature(*bot, guid);
}

GameObject* PlayerbotAI::GetGameObject(ObjectGuid guid)
{
    if (!guid)
        return nullptr;

    return ObjectAccessor::GetGameObject(*bot, guid);
}

// GameObject* PlayerbotAI::GetGameObject(GameObjectData const* gameObjectData)
// {
//     if (!gameObjectData)
//         return nullptr;

//     Map* map = sMapMgr->FindMap(gameObjectData->mapid, 0);
//     if (!map)
//         return nullptr;

//     auto gameobjectBounds = map->GetGameObjectBySpawnIdStore().equal_range(gameObjectData->spawnId);
//     if (gameobjectBounds.first == gameobjectBounds.second)
//         return nullptr;

//     return gameobjectBounds.first->second;
// }

WorldObject* PlayerbotAI::GetWorldObject(ObjectGuid guid)
{
    if (!guid)
        return nullptr;

    return ObjectAccessor::GetWorldObject(*bot, guid);
}

AreaTableEntry const* PlayerbotAI::GetCurrentArea()
{
    return sAreaTableStore.LookupEntry(
        bot->GetMap()->GetAreaId(bot->GetPhaseMask(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()));
}

AreaTableEntry const* PlayerbotAI::GetCurrentZone()
{
    return sAreaTableStore.LookupEntry(
        bot->GetMap()->GetZoneId(bot->GetPhaseMask(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()));
}

std::string PlayerbotAI::GetLocalizedAreaName(AreaTableEntry const* entry)
{
    std::string name;
    if (entry)
    {
        name = entry->area_name[sWorld->GetDefaultDbcLocale()];
        if (name.empty())
            name = entry->area_name[LOCALE_enUS];
    }

    return name;
}

std::string PlayerbotAI::GetLocalizedCreatureName(uint32 entry)
{
    std::string name;
    CreatureLocale const* cl = sObjectMgr->GetCreatureLocale(entry);
    if (cl)
        ObjectMgr::GetLocaleString(cl->Name, sWorld->GetDefaultDbcLocale(), name);
    if (name.empty())
    {
        CreatureTemplate const* ct = sObjectMgr->GetCreatureTemplate(entry);
        if (ct)
            name = ct->Name;
    }
    return name;
}

std::string PlayerbotAI::GetLocalizedGameObjectName(uint32 entry)
{
    std::string name;
    GameObjectLocale const* gl = sObjectMgr->GetGameObjectLocale(entry);
    if (gl)
        ObjectMgr::GetLocaleString(gl->Name, sWorld->GetDefaultDbcLocale(), name);
    if (name.empty())
    {
        GameObjectTemplate const* gt = sObjectMgr->GetGameObjectTemplate(entry);
        if (gt)
            name = gt->name;
    }
    return name;
}

std::vector<Player*> PlayerbotAI::GetRealPlayersInGroup()
{
    std::vector<Player*> members;

    Group* group = bot->GetGroup();

    if (!group)
        return members;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();

        if (!member)
        {
            continue;
        }

        if (GET_PLAYERBOT_AI(member) && !IsSelfBot(member))
            continue;

        members.push_back(ref->GetSource());
    }

    return members;
}

std::vector<Player*> PlayerbotAI::GetAllPlayersInGroup()
{
    std::vector<Player*> members;

    Group* group = bot->GetGroup();

    if (!group)
        return members;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();

        if (!member)
        {
            continue;
        }

        members.push_back(ref->GetSource());
    }

    return members;
}

// AzerothCore's own chat log hangs off the packet the client sends, and a bot never sends one:
// whatever the bots say would never be written anywhere. So write it here instead, in the shape
// that log uses, on the "playerbots.chat" logger. Nothing is written unless worldserver.conf
// gives that logger an appender.
void PlayerbotAI::LogChat(std::string_view how, std::string const& msg) const
{
    LOG_INFO("playerbots.chat", "Player {} {}: {}", bot->GetName(), how, msg);
}

bool PlayerbotAI::SayToGuild(std::string const& msg)
{
    if (!CoaChat::ChannelLineAllowed(CoaLive::ChatOn()))  // AiPlayerbot.CoaLive.Chat.Enable = 0
        return false;
    if (msg.empty())
    {
        return false;
    }

    if (bot->GetGuildId())
    {
        if (Guild* guild = sGuildMgr->GetGuildById(bot->GetGuildId()))
        {
            if (!guild->HasRankRight(bot, GR_RIGHT_GCHATSPEAK))
            {
                return false;
            }
            // As Guild::BroadcastToGuild, but not to the bots without a client that would drop the line in HearChat:
            // with the older chat off, a bot only answers its own master.
            WorldPacket data;
            ChatHandler::BuildChatPacket(data, CHAT_MSG_GUILD, LANG_UNIVERSAL, bot, nullptr, msg);
            bool const botsListen = CoaLive::LegacyChatOn();
            auto deliver = [&](Player* member)
            {
                PlayerbotAI* memberAI = GET_PLAYERBOT_AI(member);
                if (!CoaChat::HearsBotGuildLine(member->GetSession()->IsHeadlessBot(), memberAI != nullptr, botsListen,
                                                memberAI && memberAI->GetMaster() == bot))
                    return;
                if (guild->HasRankRight(member, GR_RIGHT_GCHATLISTEN) && !member->GetSocial()->HasIgnore(bot->GetGUID()))
                    member->SendDirectMessage(&data);
            };
            guild->BroadcastWorker(deliver);
            LogChat("says in guild", msg);
            return true;
        }
    }

    return false;
}

bool PlayerbotAI::SayToWorld(std::string const& msg)
{
    if (!CoaChat::ChannelLineAllowed(CoaLive::ChatOn()))  // AiPlayerbot.CoaLive.Chat.Enable = 0
        return false;
    if (msg.empty())
        return false;

    return PlayerbotWorldThreadProcessor::instance().QueueOperation(std::make_unique<BotChannelOperation>(
        bot->GetGUID(), "say to world", [msg](Player* speaker) { return GET_PLAYERBOT_AI(speaker)->SayToWorldNow(msg); }));
}

bool PlayerbotAI::SayToWorldNow(std::string const& msg)
{
    if (!CoaChat::ChannelLineAllowed(CoaLive::ChatOn()))  // AiPlayerbot.CoaLive.Chat.Enable = 0
        return false;
    if (msg.empty())
    {
        return false;
    }

    ChannelMgr* cMgr = ChannelMgr::forTeam(bot->GetTeamId());
    if (!cMgr)
        return false;

    // The channel every player of the realm is in. Its name is not "World" everywhere: Conquest of
    // Azeroth calls it "Ascension", and with the wrong name every broadcast meant for it is dropped
    // in silence, which is most of what a bot would have said.
    // no zone
    if (Channel* worldChannel = cMgr->GetChannel(sPlayerbotAIConfig.broadcastWorldChannelName, bot))
    {
        worldChannel->Say(bot->GetGUID(), msg.c_str(), LANG_UNIVERSAL);
        LogChat("tells channel " + worldChannel->GetName(), msg);
        return true;
    }

    return false;
}

bool PlayerbotAI::SayToChannel(std::string const& msg, ChatChannelId const& chanId)
{
    if (!CoaChat::ChannelLineAllowed(CoaLive::ChatOn()))  // AiPlayerbot.CoaLive.Chat.Enable = 0
        return false;
    if (msg.empty())
        return false;

    return PlayerbotWorldThreadProcessor::instance().QueueOperation(std::make_unique<BotChannelOperation>(
        bot->GetGUID(), "say to channel",
        [msg, chanId](Player* speaker) { return GET_PLAYERBOT_AI(speaker)->SayToChannelNow(msg, chanId); }));
}

bool PlayerbotAI::SayToChannelNow(std::string const& msg, ChatChannelId chanId)
{
    if (!CoaChat::ChannelLineAllowed(CoaLive::ChatOn()))  // AiPlayerbot.CoaLive.Chat.Enable = 0
        return false;
    // Checks whether the message or ChannelMgr is valid
    if (msg.empty())
        return false;

    ChannelMgr* cMgr = ChannelMgr::forTeam(bot->GetTeamId());
    if (!cMgr)
        return false;

    AreaTableEntry const* current_zone = GetCurrentZone();
    if (!current_zone)
        return false;

    const auto current_str_zone = GetLocalizedAreaName(current_zone);
    // The client's own channel carries the area name where it differs from the zone ("Northshire
    // Valley" inside Elwynn Forest), so either name makes this the right channel to speak in.
    AreaTableEntry const* current_area = GetCurrentArea();
    std::string const current_str_area = current_area ? GetLocalizedAreaName(current_area) : "";

    for (auto const& [key, channel] : cMgr->GetChannels())
    {
        // Checks if the channel pointer is valid
        if (!channel)
            continue;

        // Checks if the channel matches the specified ChatChannelId
        uint32 const wanted = chanId == ChatChannelId::GENERAL ? sPlayerbotAIConfig.zoneChannelId : uint32(chanId);
        if (channel->GetChannelId() == wanted)
        {
            // If the channel name is empty, skip it to avoid access problems
            if (channel->GetName().empty())
                continue;

            // Checks if the channel name contains the current zone
            const auto does_contains = channel->GetName().find(current_str_zone) != std::string::npos ||
                (!current_str_area.empty() && channel->GetName().find(current_str_area) != std::string::npos);
            if (chanId != ChatChannelId::LOOKING_FOR_GROUP && chanId != ChatChannelId::WORLD_DEFENSE && !does_contains)
            {
                continue;
            }
            else if (chanId == ChatChannelId::LOOKING_FOR_GROUP || chanId == ChatChannelId::WORLD_DEFENSE)
            {
                // Here you can add the capital check if necessary
            }

            // Final check to ensure the channel is correct before trying to say something
            if (channel)
            {
                channel->Say(bot->GetGUID(), msg.c_str(), LANG_UNIVERSAL);
                LogChat("tells channel " + channel->GetName(), msg);
                return true;
            }
        }
    }

    std::string seen;
    for (auto const& [key, channel] : cMgr->GetChannels())
        if (channel && !channel->GetName().empty())
            seen += (seen.empty() ? "" : ", ") + std::to_string(channel->GetChannelId()) + ":" + channel->GetName();

    LOG_DEBUG("playerbots", "{}: no channel {} carrying \"{}\" or \"{}\" to speak in, channels are [{}]",
              bot->GetName(), uint32(chanId), current_str_zone, current_str_area, seen);
    return false;
}

bool PlayerbotAI::SayToParty(std::string const& msg)
{
    if (!bot->GetGroup())
        return false;

    WorldPacket data;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_PARTY, LANG_UNIVERSAL, bot->GetGUID(), {}, msg, CHAT_TAG_NONE,
                                 bot->GetName());

    for (auto receiver : GetRealPlayersInGroup())
    {
        ServerFacade::instance().SendPacket(receiver, &data);
    }

    LogChat("says in party", msg);
    return true;
}

bool PlayerbotAI::SayToRaid(std::string const& msg)
{
    if (!bot->GetGroup() || !bot->GetGroup()->isRaidGroup())
        return false;

    WorldPacket data;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_RAID, LANG_UNIVERSAL, bot->GetGUID(), {}, msg, CHAT_TAG_NONE,
                                 bot->GetName());

    for (auto receiver : GetRealPlayersInGroup())
    {
        ServerFacade::instance().SendPacket(receiver, &data);
    }

    LogChat("says in raid", msg);
    return true;
}

bool PlayerbotAI::Yell(std::string const& msg)
{
    if (bot->GetTeamId() == TeamId::TEAM_ALLIANCE)
    {
        bot->Yell(msg, LANG_COMMON);
    }
    else
    {
        bot->Yell(msg, LANG_ORCISH);
    }

    LogChat("yells", msg);
    return true;
}

bool PlayerbotAI::Say(std::string const& msg)
{
    if (bot->GetTeamId() == TeamId::TEAM_ALLIANCE)
    {
        bot->Say(msg, LANG_COMMON);
    }
    else
    {
        bot->Say(msg, LANG_ORCISH);
    }

    LogChat("says", msg);
    return true;
}

bool PlayerbotAI::Whisper(std::string const& msg, std::string const& receiverName)
{
    const auto receiver = ObjectAccessor::FindPlayerByName(receiverName);
    if (!receiver)
    {
        return false;
    }

    if (bot->GetTeamId() == TeamId::TEAM_ALLIANCE)
    {
        bot->Whisper(msg, LANG_COMMON, receiver);
    }
    else
    {
        bot->Whisper(msg, LANG_ORCISH, receiver);
    }

    return true;
}

bool PlayerbotAI::TellMasterNoFacing(std::ostringstream& stream, PlayerbotSecurityLevel securityLevel)
{
    return TellMasterNoFacing(stream.str(), securityLevel);
}

bool PlayerbotAI::TellMasterNoFacing(std::string const text, PlayerbotSecurityLevel securityLevel)
{
    Player* master = GetMaster();
    PlayerbotAI* masterBotAI = nullptr;
    if (master)
        masterBotAI = GET_PLAYERBOT_AI(master);

    if ((!master || (masterBotAI && !IsSelfBot(master))) &&
        (sPlayerbotAIConfig.randomBotSayWithoutMaster || HasStrategy("debug", BOT_STATE_NON_COMBAT)))
    {
        bot->Say(text, (bot->GetTeamId() == TEAM_ALLIANCE ? LANG_COMMON : LANG_ORCISH));
        return true;
    }

    if (!IsTellAllowed(securityLevel) || !MasterWantsThis())
        return false;

    time_t lastSaid = whispers[text];

    if (!lastSaid || (time(nullptr) - lastSaid) >= sPlayerbotAIConfig.repeatDelay / 1000)
    {
        whispers[text] = time(nullptr);

        ChatMsg type = CHAT_MSG_WHISPER;
        if (currentChat.second - time(nullptr) >= 1)
            type = currentChat.first;

        WorldPacket data;
        ChatHandler::BuildChatPacket(data, type == CHAT_MSG_ADDON ? CHAT_MSG_PARTY : type,
                                     type == CHAT_MSG_ADDON ? LANG_ADDON : LANG_UNIVERSAL, bot, nullptr, text.c_str());
        master->SendDirectMessage(&data);
    }

    return true;
}

bool PlayerbotAI::TellError(std::string const text, PlayerbotSecurityLevel securityLevel)
{
    Player* master = GetMaster();
    if (!IsTellAllowed(securityLevel) || !master || GET_PLAYERBOT_AI(master) || !MasterWantsThis())
        return false;

    if (PlayerbotMgr* mgr = GET_PLAYERBOT_MGR(master))
        mgr->TellError(bot->GetName(), text);

    return false;
}

// A bot reports to its master what it does unasked: a potion drunk, a buff cast, out of mana... With
// AiPlayerbot.BotsWhisperPublic off, only answers to its commands, sent in the seconds after one, and
// greetings reach a real master.
bool PlayerbotAI::MasterWantsThis()
{
    // Muted by its master (AiPlayerbot.CoaMute.Enable): only the answers to his commands, no greeting.
    if (CoaBotMute::IsMuted(bot))
        return time(nullptr) - lastCommandAt <= 10;
    if (sPlayerbotAIConfig.botsWhisperPublic || greeting)
        return true;
    Player* master = GetMaster();
    if (!master || GET_PLAYERBOT_AI(master))
        return true;
    return time(nullptr) - lastCommandAt <= 10;
}

bool PlayerbotAI::TellMasterGreeting(std::string const text, PlayerbotSecurityLevel securityLevel)
{
    // AiPlayerbot.EnableGreet = 0: no "Hello" whispered on joining a group, a dungeon or coming back to life.
    if (!sPlayerbotAIConfig.enableGreet)
        return false;
    greeting = true;
    bool const told = TellMaster(text, securityLevel);
    greeting = false;
    return told;
}

bool PlayerbotAI::IsTellAllowed(PlayerbotSecurityLevel securityLevel)
{
    Player* master = GetMaster();
    if (!master || master->IsBeingTeleported())
        return false;

    if (!GetSecurity()->CheckLevelFor(securityLevel, true, master))
        return false;

    if (sPlayerbotAIConfig.whisperDistance && !bot->GetGroup() && sRandomPlayerbotMgr.IsRandomBot(bot) &&
        !master->CanBeGameMaster() &&
        (bot->GetMapId() != master->GetMapId() ||
         ServerFacade::instance().GetDistance2d(bot, master) > sPlayerbotAIConfig.whisperDistance))
        return false;

    return true;
}

void PlayerbotAI::HushNextAck() { coaAckHush.Arm(GameTime::GetGameTimeMS().count()); }

bool PlayerbotAI::TakeAckHush() { return coaAckHush.Take(GameTime::GetGameTimeMS().count()); }

bool PlayerbotAI::TellMaster(std::ostringstream& stream, PlayerbotSecurityLevel securityLevel)
{
    return TellMaster(stream.str(), securityLevel);
}

bool PlayerbotAI::TellMaster(std::string const text, PlayerbotSecurityLevel securityLevel)
{
    if (!master)
    {
        if (sPlayerbotAIConfig.randomBotSayWithoutMaster)
            return TellMasterNoFacing(text, securityLevel);

        return false;
    }
    if (!TellMasterNoFacing(text, securityLevel))
        return false;

    if (!bot->isMoving() && !bot->IsInCombat() && bot->GetMapId() == master->GetMapId() &&
        !bot->HasUnitState(UNIT_STATE_IN_FLIGHT) && !bot->IsFlying())
    {
        if (!bot->HasInArc(EMOTE_ANGLE_IN_FRONT, master, sPlayerbotAIConfig.sightDistance))
            bot->SetFacingToObject(master);

        bot->HandleEmoteCommand(EMOTE_ONESHOT_TALK);
    }

    return true;
}

bool IsRealAura(Player* bot, AuraEffect const* aurEff, Unit const* unit)
{
    if (!unit || !unit->IsInWorld() || unit->IsDuringRemoveFromWorld())
        return false;

    if (!aurEff)
        return false;

    if (!unit->IsHostileTo(bot))
        return true;

    SpellInfo const* spellInfo = aurEff->GetSpellInfo();
    if (!spellInfo)
        return false;

    uint32 stacks = aurEff->GetBase()->GetStackAmount();
    if (stacks >= spellInfo->StackAmount)
        return true;

    if (aurEff->GetCaster() == bot || spellInfo->IsPositive() ||
        spellInfo->Effects[aurEff->GetEffIndex()].IsAreaAuraEffect())
        return true;

    return false;
}

bool PlayerbotAI::HasAura(std::string const name, Unit* unit, bool maxStack, bool checkIsOwner, int maxAuraAmount,
                          bool checkDuration)
{
    if (!IsValidUnit(unit))
        return false;

    std::wstring const wnamepart = CoaNameKey(name);
    if (wnamepart.empty())
        return false;

    int auraAmount = 0;

    // Iterate through all aura types
    for (uint32 auraType = SPELL_AURA_BIND_SIGHT; auraType < TOTAL_AURAS; auraType++)
    {
        Unit::AuraEffectList const& auras = unit->GetAuraEffectsByType((AuraType)auraType);
        if (auras.empty())
            continue;

        // Iterate through each aura effect
        for (AuraEffect const* aurEff : auras)
        {
            if (!aurEff)
                continue;

            SpellInfo const* spellInfo = aurEff->GetSpellInfo();
            if (!spellInfo)
                continue;

            // Check if the aura name matches
            std::string_view const auraName = spellInfo->SpellName[0];
            if (!CoaNameIs(auraName, wnamepart))
                continue;

            // Check if this is a valid aura for the bot
            if (IsRealAura(bot, aurEff, unit))
            {
                // Check caster if necessary
                if (checkIsOwner && aurEff->GetCasterGUID() != bot->GetGUID())
                    continue;

                // Check aura duration if necessary
                if (checkDuration && aurEff->GetBase()->GetDuration() == -1)
                    continue;

                // Count stacks and charges
                uint32 maxStackAmount = spellInfo->StackAmount;
                uint32 maxProcCharges = spellInfo->ProcCharges;

                // Count the aura based on max stack and proc charges
                if (maxStack)
                {
                    if (maxStackAmount && aurEff->GetBase()->GetStackAmount() >= maxStackAmount)
                        auraAmount++;

                    if (maxProcCharges && aurEff->GetBase()->GetCharges() >= maxProcCharges)
                        auraAmount++;
                }
                else
                {
                    auraAmount++;
                }

                // Early exit if maxAuraAmount is reached
                if (maxAuraAmount < 0 && auraAmount > 0)
                    return true;
            }
        }
    }

    // Return based on the maximum aura amount conditions
    if (maxAuraAmount >= 0)
    {
        return auraAmount == maxAuraAmount || (auraAmount > 0 && auraAmount <= maxAuraAmount);
    }

    return false;
}

bool PlayerbotAI::HasSpell(std::string const spellName) const
{
    uint32 const spellId = aiObjectContext->GetValue<uint32>("spell id", spellName)->Get();
    return spellId && bot->HasSpell(spellId);
}

Aura* PlayerbotAI::GetAura(std::string const name, Unit* unit, bool checkIsOwner, bool checkDuration, int checkStack)
{
    if (!IsValidUnit(unit))
        return nullptr;

    std::wstring const wnamepart = CoaNameKey(name);
    if (wnamepart.empty())
        return nullptr;

    for (uint32 auraType = SPELL_AURA_BIND_SIGHT; auraType < TOTAL_AURAS; ++auraType)
    {
        Unit::AuraEffectList const& auras = unit->GetAuraEffectsByType((AuraType)auraType);
        if (auras.empty())
            continue;

        for (AuraEffect const* aurEff : auras)
        {
            SpellInfo const* spellInfo = aurEff->GetSpellInfo();
            if (!spellInfo)
                continue;

            std::string const& auraName = spellInfo->SpellName[0];

            // Directly skip if name mismatch (both length and content)
            if (!CoaNameIs(auraName, wnamepart))
                continue;

            if (!IsRealAura(bot, aurEff, unit))
                continue;

            // Check owner if necessary
            if (checkIsOwner && aurEff->GetCasterGUID() != bot->GetGUID())
                continue;

            // Check duration if necessary
            if (checkDuration && aurEff->GetBase()->GetDuration() == -1)
                continue;

            // Check stack if necessary
            if (checkStack != -1 && aurEff->GetBase()->GetStackAmount() < checkStack)
                continue;

            return aurEff->GetBase();
        }
    }

    return nullptr;
}

bool PlayerbotAI::HasAnyAuraOf(Unit* player, ...)
{
    if (!player)
        return false;

    va_list vl;
    va_start(vl, player);

    char const* cur;
    while ((cur = va_arg(vl, char const*)) != nullptr)
    {
        if (HasAura(cur, player))
        {
            va_end(vl);
            return true;
        }
    }

    va_end(vl);
    return false;
}

bool PlayerbotAI::CanCastSpell(std::string const name, Unit* target, Item* itemTarget)
{
    return CanCastSpell(aiObjectContext->GetValue<uint32>("spell id", name)->Get(), target, true, itemTarget);
}

bool PlayerbotAI::CanCastSpell(uint32 spellid, Unit* target, bool checkHasSpell, Item* itemTarget, Item* castItem)
{
    if (!spellid)
    {
        if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
            LOG_DEBUG("playerbots", "Can cast spell failed. No spellid. - spellid: {}, bot name: {}", spellid, bot->GetName());

        return false;
    }

    // ASCENSION SWAPS SPELLS AT RUNTIME - THE BOT HAS TO FOLLOW THE SWAP.
    //
    // Malefic Wrath becomes Malefic Arrow, Reclamation becomes Spirit Volley,
    // Hex of Malice becomes Umbral Glaive. The core resolves this in
    // WorldSession::HandleCastSpellOpcode - so ONLY for casts that arrive as a
    // client packet. A bot calls Player::CastSpell directly and never passes
    // through there.
    //
    // Without this, two routes remain and both are wrong: cast the base spell
    // and the replacement never reaches the bot, or cast the replacement
    // directly and the proc is never consumed. Umbral Glaive has no global
    // cooldown and could then be repeated without end.
    if (uint32 const replacement = bot->GetTemporarySpellReplacement(spellid); replacement && replacement != spellid)
        spellid = replacement;

    // CoA: a spell whose cooldown the player keeps (addon key spells bar) is cast on a "cast" whisper only.
    if (!coaCastOrdered && CoaKeySpells::Kept(this, spellid))
        return false;

    if (bot->HasUnitState(UNIT_STATE_LOST_CONTROL))
    {
        if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
            LOG_DEBUG("playerbots", "Can cast spell failed. Unit state lost control. - spellid: {}, bot name: {}", spellid, bot->GetName());

        return false;
    }

    if (!target)
        target = bot;

     if (!IsValidUnit(target))
        return false;

    if (CoaTankOnlySpell(bot, sSpellMgr->GetSpellInfo(spellid), target))
        return false;

    if (CoaRivalBuffBlocks(bot, sSpellMgr->GetSpellInfo(spellid), target))
        return false;

    // A purge on an enemy wearing nothing it can take off: a Felsworn Tyrant cast Consume Magic 20 times every 2
    // minutes on a boss with no magic buff, global cooldowns its threat lacked (bench, 10/10).
    if (target != bot && bot->IsValidAttackTarget(target))
        if (SpellInfo const* info = sSpellMgr->GetSpellInfo(spellid))
        {
            uint32 mask = 0;
            bool otherEffect = false;
            for (SpellEffectInfo const& effect : info->Effects)
            {
                if (effect.Effect == SPELL_EFFECT_DISPEL || effect.Effect == SPELL_EFFECT_STEAL_BENEFICIAL_BUFF)
                    mask |= SpellInfo::GetDispelMask(DispelType(effect.MiscValue));
                else if (effect.IsEffect())
                    otherEffect = true;
            }
            if (mask && !otherEffect)
            {
                bool dispellable = false;
                for (auto const& [id, application] : target->GetAppliedAuras())
                    if (application->IsPositive() && (application->GetBase()->GetSpellInfo()->GetDispelMask() & mask))
                    {
                        dispellable = true;
                        break;
                    }
                if (!dispellable)
                    return false;
            }
        }

    if (CoaCarriesBotAway(bot, sSpellMgr->GetSpellInfo(spellid)))
        return false;

    // A spell that deals no damage is not cast again on an enemy still wearing the bot's own aura of it for more than
    // 3 seconds: a spec rotation recast Cripple 28 times in a 3 minute fight on a boss already slowed, global cooldowns
    // its tank lacked for threat (Felsworn Tyrant, bench, 10/10).
    if (target != bot)
        if (SpellInfo const* info = sSpellMgr->GetSpellInfo(spellid); info && !info->IsPositive())
            if (Aura const* worn = target->GetAura(spellid, bot->GetGUID()); worn && worn->GetDuration() > 3000)
            {
                bool damages = false;
                for (SpellEffectInfo const& effect : info->Effects)
                    if (effect.Effect == SPELL_EFFECT_SCHOOL_DAMAGE || effect.Effect == SPELL_EFFECT_WEAPON_DAMAGE ||
                        effect.Effect == SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL || effect.Effect == SPELL_EFFECT_NORMALIZED_WEAPON_DMG ||
                        effect.Effect == SPELL_EFFECT_WEAPON_PERCENT_DAMAGE || effect.Effect == SPELL_EFFECT_HEALTH_LEECH ||
                        effect.Effect == SPELL_EFFECT_TRIGGER_SPELL || effect.Effect == SPELL_EFFECT_TRIGGER_MISSILE ||
                        (effect.IsAura() && (effect.ApplyAuraName == SPELL_AURA_PERIODIC_DAMAGE ||
                                             effect.ApplyAuraName == SPELL_AURA_PERIODIC_LEECH ||
                                             effect.ApplyAuraName == SPELL_AURA_PERIODIC_DAMAGE_PERCENT)))
                        damages = true;
                // A debuff that stacks (Sunder) still climbs to its top.
                if (!damages && (info->StackAmount <= 1 || worn->GetStackAmount() >= info->StackAmount))
                    return false;
            }

    if (Pet* pet = bot->GetPet())
        if (pet->HasSpell(spellid))
            return true;

    if (checkHasSpell && !bot->HasSpell(spellid))
    {
        if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
            LOG_DEBUG("playerbots", "Can cast spell failed. Bot not has spell. - target name: {}, spellid: {}, bot name: {}",
                target->GetName(), spellid, bot->GetName());

        return false;
    }

    // What the core lets through without breaking the bot's channel (Unit::SetCurrentCastedSpell) stays
    // possible with AiPlayerbot.CoaKeepChannels: a spell the class may cast during it (Brine during a
    // Stormbringer's Stormflow, Unit::CanCastDuringChannel), or any spell but another channel during a
    // channel that allows actions (a Barbarian's Berserker). The rotation line that names it is how the bot
    // weaves it in.
    Spell const* const channel = bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
    SpellInfo const* const info = sSpellMgr->GetSpellInfo(spellid);
    if (channel && !(sPlayerbotAIConfig.coaKeepChannels && info && !info->IsChanneled() &&
                     (channel->GetSpellInfo()->IsActionAllowedChannel() || bot->CanCastDuringChannel(info))))
    {
        if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
            LOG_DEBUG("playerbots", "CanCastSpell() target name: {}, spellid: {}, bot name: {}, failed because has current channeled spell",
                target->GetName(), spellid, bot->GetName());

        return false;
    }

    if (bot->HasSpellCooldown(spellid))
    {
        if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
            LOG_DEBUG("playerbots", "Can cast spell failed. Spell not has cooldown. - target name: {}, spellid: {}, bot name: {}",
                target->GetName(), spellid, bot->GetName());

        return false;
    }

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellid);
    if (!spellInfo)
    {
        if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
            LOG_DEBUG("playerbots", "Can cast spell failed. No spellInfo. - target name: {}, spellid: {}, bot name: {}",
                target->GetName(), spellid, bot->GetName());

        return false;
    }

    if ((bot->GetShapeshiftForm() == FORM_FLIGHT || bot->GetShapeshiftForm() == FORM_FLIGHT_EPIC) && !bot->IsInCombat())
    {
        if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
            LOG_DEBUG("playerbots", "Can cast spell failed. In flight form (not in combat). - target name: {}, spellid: {}, bot name: {}",
                target->GetName(), spellid, bot->GetName());

        return false;
    }

    // Area spells land around the bot unless they are aimed at a unit or a spot (then around the target).
    // Don't pull creatures that aren't fighting yet with them: a tank's Thunder Clap pulled the Ring of Law
    // spectators in Blackrock Depths, and the group's area spells kept pulling more.
    // AiPlayerbot.CoaCombat.SelfAreaSpells.Enable: one of range "Self Only" lands around the bot all the same.
    CoaSelfArea::Verdict const selfArea = CoaSelfArea::Judge(this, spellInfo, target);
    if (selfArea == CoaSelfArea::Verdict::TooFar || selfArea == CoaSelfArea::Verdict::WakesIdle)
        return false;

    Unit* aoeCenter =
        (spellInfo->GetExplicitTargetMask() & (TARGET_FLAG_DEST_LOCATION | TARGET_FLAG_UNIT_MASK)) ? target : bot;
    if (selfArea == CoaSelfArea::Verdict::Other &&
        AoeWouldPullIdleCreature(spellInfo, aoeCenter->GetPositionX(), aoeCenter->GetPositionY(),
                                 aoeCenter->GetPositionZ(), target))
    {
        if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
            LOG_DEBUG("playerbots", "Can cast spell failed. Area spell would pull an idle creature. - target name: {}, spellid: {}, bot name: {}",
                target->GetName(), spellid, bot->GetName());

        return false;
    }

    uint32 CastingTime = !spellInfo->IsChanneled() ? spellInfo->CalcCastTime(bot) : spellInfo->GetDuration();
    // bool interruptOnMove = spellInfo->InterruptFlags & SPELL_INTERRUPT_FLAG_MOVEMENT;
    if ((CastingTime || spellInfo->IsAutoRepeatRangedSpell()) && bot->isMoving())
    {
        if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
            LOG_DEBUG("playerbots", "Casting time and bot is moving - target name: {}, spellid: {}, bot name: {}",
                target->GetName(), spellid, bot->GetName());

        return false;
    }

    // CoA: no cast bar while standing in an enemy ground effect the bot can step out of: "avoid aoe" goes first.
    // Healers stood in raid ground effects to cast slow heals (player report, 21/10).
    if (CastingTime && sPlayerbotAIConfig.autoAvoidAoe && bot->GetGroup())
        if (Aura* ground = GetAiObjectContext()->GetValue<Aura*>("area debuff")->Get())
            if (ground->GetType() == DYNOBJ_AURA_TYPE && !ground->IsRemoved())
                if (DynamicObject* area = ground->GetDynobjOwner(); area && area->IsInWorld() && area->GetRadius() > 0.0f &&
                    area->GetRadius() <= sPlayerbotAIConfig.maxAoeAvoidRadius &&
                    !sPlayerbotAIConfig.aoeAvoidSpellWhitelist.count(ground->GetId()))
                    return false;

    if (!itemTarget)
    {
        // Exception for Deep Freeze (44572) - allow cast for damage on immune targets (e.g., bosses)
        if (target->IsImmunedToSpell(spellInfo))
        {
            if (spellid != 44572)  // Deep Freeze
            {
                if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
                    LOG_DEBUG("playerbots", "target is immuned to spell - target name: {}, spellid: {}, bot name: {}",
                        target->GetName(), spellid, bot->GetName());

                return false;
            }
            // Otherwise, allow Deep Freeze even if immune
        }

        if (WouldBeReflected(bot, spellInfo, target) || WouldBeCountered(bot, spellInfo, target))
            return false;

        if (bot != target && ServerFacade::instance().GetDistance2d(bot, target) > sPlayerbotAIConfig.sightDistance)
        {
            if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
                LOG_DEBUG("playerbots", "target is out of sight distance - target name: {}, spellid: {}, bot name: {}",
                    target->GetName(), spellid, bot->GetName());

            return false;
        }
    }

    Unit* oldSel = bot->GetSelectedUnit();
    // TRIGGERED_IGNORE_POWER_AND_REAGENT_COST flag for not calling CheckPower in check
    // which avoids buff charge to be ineffectively reduced (e.g. dk freezing fog for howling blast)
    /// @TODO: Fix all calls to ApplySpellMod
    Spell* spell = new Spell(bot, spellInfo, TRIGGERED_IGNORE_POWER_AND_REAGENT_COST);

    spell->m_targets.SetUnitTarget(target);
    spell->m_CastItem = castItem;
    if (itemTarget == nullptr)
    {
        itemTarget = aiObjectContext->GetValue<Item*>("item for spell", spellid)->Get();
        ;
    }
    spell->m_targets.SetItemTarget(itemTarget);
    SpellCastResult result = spell->CheckCast(true);
    delete spell;

    // if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
    // {
    //     if (result != SPELL_FAILED_NOT_READY && result != SPELL_CAST_OK)
    //         LOG_DEBUG("playerbots", "CanCastSpell - target name: {}, spellid: {}, bot name: {}, result: {}",
    //             target->GetName(), spellid, bot->GetName(), result);
    // }

    if (oldSel)
        bot->SetSelection(oldSel->GetGUID());

    switch (result)
    {
        case SPELL_FAILED_NOT_INFRONT:
        case SPELL_FAILED_NOT_STANDING:
        case SPELL_FAILED_UNIT_NOT_INFRONT:
        case SPELL_FAILED_MOVING:
        case SPELL_FAILED_TRY_AGAIN:
        case SPELL_CAST_OK:
        case SPELL_FAILED_NOT_SHAPESHIFT:
        case SPELL_FAILED_OUT_OF_RANGE:
            return true;
        default:
            if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
                LOG_DEBUG("playerbots", "CanCastSpell Check Failed. - target name: {}, spellid: {}, bot name: {}, result: {}",
                    target->GetName(), spellid, bot->GetName(), result);

            return false;
    }
}

bool PlayerbotAI::CanCastSpell(uint32 spellid, GameObject* goTarget, bool checkHasSpell)
{
    if (!spellid)
        return false;

    if (bot->HasUnitState(UNIT_STATE_LOST_CONTROL))
        return false;

    Pet* pet = bot->GetPet();
    if (pet && pet->HasSpell(spellid))
        return true;

    if (checkHasSpell && !bot->HasSpell(spellid))
        return false;

    if (bot->HasSpellCooldown(spellid))
        return false;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellid);
    if (!spellInfo)
        return false;

    int32 CastingTime = !spellInfo->IsChanneled() ? spellInfo->CalcCastTime(bot) : spellInfo->GetDuration();
    if (CastingTime > 0 && bot->isMoving())
        return false;

    if (ServerFacade::instance().GetDistance2d(bot, goTarget) > sPlayerbotAIConfig.sightDistance)
        return false;

    // ObjectGuid oldSel = bot->GetTarget();
    // bot->SetTarget(goTarget->GetGUID());
    Spell* spell = new Spell(bot, spellInfo, TRIGGERED_NONE);

    spell->m_targets.SetGOTarget(goTarget);
    Item* item = aiObjectContext->GetValue<Item*>("item for spell", spellid)->Get();
    spell->m_targets.SetItemTarget(item);

    SpellCastResult result = spell->CheckCast(true);
    delete spell;
    // if (oldSel)
    //     bot->SetTarget(oldSel);

    switch (result)
    {
        case SPELL_FAILED_NOT_INFRONT:
        case SPELL_FAILED_NOT_STANDING:
        case SPELL_FAILED_UNIT_NOT_INFRONT:
        case SPELL_FAILED_MOVING:
        case SPELL_FAILED_TRY_AGAIN:
        case SPELL_CAST_OK:
            return true;
        default:
            break;
    }

    return false;
}

bool PlayerbotAI::CanCastSpell(uint32 spellid, float x, float y, float z, bool checkHasSpell, Item* itemTarget)
{
    if (!spellid)
        return false;

    if (CoaTankOnlySpell(bot, sSpellMgr->GetSpellInfo(spellid), nullptr))
        return false;

    Pet* pet = bot->GetPet();
    if (pet && pet->HasSpell(spellid))
        return true;

    if (checkHasSpell && !bot->HasSpell(spellid))
        return false;

    if (bot->HasSpellCooldown(spellid))
        return false;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellid);
    if (!spellInfo)
        return false;

    if (!itemTarget)
    {
        if (bot->GetDistance(x, y, z) > sPlayerbotAIConfig.sightDistance)
            return false;
    }

    if (AoeWouldPullIdleCreature(spellInfo, x, y, z))
        return false;

    Spell* spell = new Spell(bot, spellInfo, TRIGGERED_NONE);

    spell->m_targets.SetDst(x, y, z, 0.f);

    Item* item = itemTarget ? itemTarget : aiObjectContext->GetValue<Item*>("item for spell", spellid)->Get();
    spell->m_targets.SetItemTarget(item);

    SpellCastResult result = spell->CheckCast(true);
    delete spell;

    switch (result)
    {
        case SPELL_FAILED_NOT_INFRONT:
        case SPELL_FAILED_NOT_STANDING:
        case SPELL_FAILED_UNIT_NOT_INFRONT:
        case SPELL_FAILED_MOVING:
        case SPELL_FAILED_TRY_AGAIN:
        case SPELL_CAST_OK:
            return true;
        default:
            return false;
    }
}

bool PlayerbotAI::CastSpell(std::string const name, Unit* target, Item* itemTarget)
{
    if (!IsValidUnit(target))
        return false;

    bool result = CastSpell(aiObjectContext->GetValue<uint32>("spell id", name)->Get(), target, itemTarget);
    if (result)
    {
        aiObjectContext->GetValue<time_t>("last spell cast time", name)->Set(time(nullptr));
    }

    return result;
}

bool PlayerbotAI::CastSpell(uint32 spellId, Unit* target, Item* itemTarget)
{
    if (!spellId)
        return false;

    // ASCENSION SWAPS SPELLS AT RUNTIME - THE BOT HAS TO FOLLOW THE SWAP.
    //
    // Malefic Wrath becomes Malefic Arrow, Reclamation becomes Spirit Volley,
    // Hex of Malice becomes Umbral Glaive. The core resolves this in
    // WorldSession::HandleCastSpellOpcode - so ONLY for casts that arrive as a
    // client packet. A bot calls Player::CastSpell directly and never passes
    // through there.
    //
    // Without this, two routes remain and both are wrong: cast the base spell
    // and the replacement never reaches the bot, or cast the replacement
    // directly and the proc is never consumed. Umbral Glaive has no global
    // cooldown and could then be repeated without end.
    if (uint32 const replacement = bot->GetTemporarySpellReplacement(spellId); replacement && replacement != spellId)
    {
        spellId = replacement;

        // A swapped-in spell that only puts back a permanent aura the bot already wears won the turn at every tick:
        // a Knight of Xoroth tank's rotation asked for Call: Hellfire Imp, swapped for Impcaller, and cast it 299
        // times in a 3 minute fight and almost nothing else (bench, 10/10).
        if (SpellInfo const* swapped = sSpellMgr->GetSpellInfo(spellId);
            swapped && swapped->GetMaxDuration() == -1 && bot->HasAura(spellId, bot->GetGUID()))
        {
            bool selfOnly = true;
            for (SpellEffectInfo const& effect : swapped->Effects)
                if (effect.IsEffect() && effect.TargetA.GetTarget() != TARGET_UNIT_CASTER && effect.TargetA.GetTarget() != 0)
                    selfOnly = false;
            if (selfOnly)
                return false;
        }
    }

    // The swapped-in spell may taunt where the one checked did not.
    if (CoaTankOnlySpell(bot, sSpellMgr->GetSpellInfo(spellId), target ? target : bot))
        return false;

    if (CoaCarriesBotAway(bot, sSpellMgr->GetSpellInfo(spellId)))
        return false;

    if (!target)
        target = bot;

    if (!IsValidUnit(target))
        return false;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
    if (!spellInfo)
        return false;

    if (WouldBeReflected(bot, spellInfo, target) || WouldBeCountered(bot, spellInfo, target))
        return false;

    Pet* pet = bot->GetPet();
    if (pet && pet->HasSpell(spellId))
    {
        // List of spell IDs for which we do NOT want to toggle auto-cast or send message
        // We are excluding Spell Lock and Devour Magic because they are casted in the GenericWarlockStrategy
        // Without this exclusion, the skill would be togged for auto-cast and the player would
        // be spammed with messages about enabling/disabling auto-cast
        switch (spellId)
        {
            case 19244:  // Spell Lock rank 1
            case 19647:  // Spell Lock rank 2
            case 19505:  // Devour Magic rank 1
            case 19731:  // Devour Magic rank 2
            case 19734:  // Devour Magic rank 3
            case 19736:  // Devour Magic rank 4
            case 27276:  // Devour Magic rank 5
            case 27277:  // Devour Magic rank 6
            case 48011:  // Devour Magic rank 7
                // No message - just break out of the switch and let normal cast logic continue
                break;
            default:
                bool autocast = false;
                for (unsigned int& m_autospell : pet->m_autospells)
                {
                    if (m_autospell == spellId)
                    {
                        autocast = true;
                        break;
                    }
                }

                pet->ToggleAutocast(spellInfo, !autocast);
                std::ostringstream out;
                out << (autocast ? "|cffff0000|Disabling" : "|cFF00ff00|Enabling") << " pet auto-cast for ";
                out << chatHelper.FormatSpell(spellInfo);
                TellMaster(out);
                return true;
        }
    }

    // aiObjectContext->GetValue<LastMovement&>("last movement")->Get().Set(nullptr);
    // aiObjectContext->GetValue<time_t>("stay time")->Set(0);

    if ((bot->IsFlying() && !bot->HasAura(SPELL_GRAVITY_LAPSE_TK) && !bot->HasAura(SPELL_GRAVITY_LAPSE_MGT)) ||
        bot->HasUnitState(UNIT_STATE_IN_FLIGHT))
    {
        return false;
    }

    // bot->ClearUnitState(UNIT_STATE_CHASE);
    // bot->ClearUnitState(UNIT_STATE_FOLLOW);

    // CoA 3.2.2 (bench of 3606e5be: 3 seat holders of 4 stood up): out of a fight, a bot seated at its City Life
    // station casts nothing (its buffs wait for the end of its stay) instead of standing up for the spell.
    if (!bot->IsInCombat() && !bot->IsStandState() && CoaCityLife::KeepsSeated(this))
        return false;
    bool failWithDelay = false;
    if (!bot->IsStandState())
    {
        bot->SetStandState(UNIT_STAND_STATE_STAND);
        failWithDelay = true;
    }

    ObjectGuid oldSel = bot->GetSelectedUnit() ? bot->GetSelectedUnit()->GetGUID() : ObjectGuid();
    bot->SetSelection(target->GetGUID());
    WorldObject* faceTo = target;
    if (!bot->HasInArc(CAST_ANGLE_IN_FRONT, faceTo) && (spellInfo->FacingCasterFlags & SPELL_FACING_FLAG_INFRONT))
    {
        ServerFacade::instance().SetFacingTo(bot, faceTo);
        // failWithDelay = true;
    }

    if (failWithDelay)
    {
        SetNextCheckDelay(sPlayerbotAIConfig.reactDelay);
        return false;
    }

    // A spell with a cast time waits until the bot stands still, tested before the Spell is built: Spell::GetCastTime is
    // only set by prepare(), so the test made after it never held, and cancel() on a spell never prepared is not safe.
    // The core's own condition (Spell::prepare): CoA lets some spells be cast on the move.
    if (bot->isMoving() && (spellInfo->InterruptFlags & SPELL_INTERRUPT_FLAG_MOVEMENT) && spellInfo->CalcCastTime(bot) &&
        !bot->HasManastormMovementGrace() && !bot->CanCastSpellWhileMoving(spellInfo))
    {
        if (HasStrategy("debug spell", BOT_STATE_NON_COMBAT))
            TellMasterNoFacing("Cannot cast " + ChatHelper::FormatSpell(spellInfo) + " while moving");
        SetNextCheckDelay(sPlayerbotAIConfig.reactDelay);
        return false;
    }

    Spell* spell = new Spell(bot, spellInfo, TRIGGERED_NONE);

    SpellCastTargets targets;
    if (spellInfo->Effects[0].Effect != SPELL_EFFECT_OPEN_LOCK &&
        (spellInfo->Targets & TARGET_FLAG_ITEM || spellInfo->Targets & TARGET_FLAG_GAMEOBJECT_ITEM))
    {
        Item* item = itemTarget ? itemTarget : aiObjectContext->GetValue<Item*>("item for spell", spellId)->Get();
        targets.SetItemTarget(item);

        if (bot->GetTradeData())
        {
            bot->GetTradeData()->SetSpell(spellId);
            delete spell;
            // if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
            //     LOG_DEBUG("playerbots", "Spell cast no item - target name: {}, spellid: {}, bot name: {}",
            //         target->GetName(), spellId, bot->GetName());

            return true;
        }
    }
    else if (spellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
    {
        // WorldLocation aoe = aiObjectContext->GetValue<WorldLocation>("aoe position")->Get();
        // targets.SetDst(aoe);
        targets.SetDst(*target);
    }
    else if (CoaSelfArea::LandsOnCaster(spellInfo))
    {
        // Given the target, the core would lay the area around it, however far: "Self Only" has no range check.
        targets.SetDst(*bot);
    }
    else if (spellInfo->Targets & TARGET_FLAG_SOURCE_LOCATION)
    {
        targets.SetDst(*bot);
    }
    else
    {
        targets.SetUnitTarget(target);
    }

    if (spellInfo->Effects[0].Effect == SPELL_EFFECT_OPEN_LOCK || spellInfo->Effects[0].Effect == SPELL_EFFECT_SKINNING)
    {
        LootObject loot = *aiObjectContext->GetValue<LootObject>("loot target");
        GameObject* go = GetGameObject(loot.guid);
        if (go && go->isSpawned())
        {
            WorldPacket packetgouse(CMSG_GAMEOBJ_USE, 8);
            packetgouse << loot.guid;
            bot->GetSession()->HandleGameObjectUseOpcode(packetgouse);
            targets.SetGOTarget(go);
            faceTo = go;
        }
        else if (itemTarget)
        {
            Player* trader = bot->GetTrader();
            if (trader)
            {
                targets.SetTradeItemTarget(bot);
                targets.SetUnitTarget(bot);
                faceTo = trader;
            }
            else
            {
                targets.SetItemTarget(itemTarget);
            }
        }
        else
        {
            if (Unit* creature = GetUnit(loot.guid))
            {
                targets.SetUnitTarget(creature);
                faceTo = creature;
            }
        }
    }

    // spell->m_targets.SetUnitTarget(target);
    // SpellCastResult spellSuccess = spell->CheckCast(true);
    // if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
    //     LOG_DEBUG("playerbots", "Spell cast result - target name: {}, spellid: {}, bot name: {}, result: {}",
    //         target->GetName(), spellId, bot->GetName(), spellSuccess);

    // if (spellSuccess != SPELL_CAST_OK)
    //     return false;

    SpellCastResult result = spell->prepare(&targets);

    if (result != SPELL_CAST_OK)
    {
        // if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
        //     LOG_DEBUG("playerbots", "Spell cast failed. - target name: {}, spellid: {}, bot name: {}, result: {}",
        //         target->GetName(), spellId, bot->GetName(), result);

        if (HasStrategy("debug spell", BOT_STATE_NON_COMBAT))
        {
            std::ostringstream out;
            out << "Spell cast failed - ";
            out << "Spell ID: " << spellId << " (" << ChatHelper::FormatSpell(spellInfo) << "), ";
            out << "Error Code: " << static_cast<int>(result) << " (0x" << std::hex << static_cast<int>(result)
                << std::dec << "), ";
            out << "Bot: " << bot->GetName() << ", ";

            // Check spell target type
            if (targets.GetUnitTarget())
            {
                out << "Target: Unit (" << targets.GetUnitTarget()->GetName()
                    << ", Low GUID: " << targets.GetUnitTarget()->GetGUID().GetCounter()
                    << ", High GUID: " << static_cast<uint32>(targets.GetUnitTarget()->GetGUID().GetHigh()) << "), ";
            }

            if (targets.GetGOTarget())
            {
                out << "Target: GameObject (Low GUID: " << targets.GetGOTarget()->GetGUID().GetCounter()
                    << ", High GUID: " << static_cast<uint32>(targets.GetGOTarget()->GetGUID().GetHigh()) << "), ";
            }

            if (targets.GetItemTarget())
            {
                out << "Target: Item (Low GUID: " << targets.GetItemTarget()->GetGUID().GetCounter()
                    << ", High GUID: " << static_cast<uint32>(targets.GetItemTarget()->GetGUID().GetHigh()) << "), ";
            }

            // Check if bot is in trade mode
            if (bot->GetTradeData())
            {
                out << "Trade Mode: Active, ";
                Item* tradeItem = bot->GetTradeData()->GetTraderData()->GetItem(TRADE_SLOT_NONTRADED);
                if (tradeItem)
                {
                    out << "Trade Item: " << tradeItem->GetEntry()
                        << " (Low GUID: " << tradeItem->GetGUID().GetCounter()
                        << ", High GUID: " << static_cast<uint32>(tradeItem->GetGUID().GetHigh()) << "), ";
                }
                else
                {
                    out << "Trade Item: None, ";
                }
            }
            else
            {
                out << "Trade Mode: Inactive, ";
            }

            TellMasterNoFacing(out);
        }

        return false;
    }
    // if (spellInfo->Effects[0].Effect == SPELL_EFFECT_OPEN_LOCK || spellInfo->Effects[0].Effect ==
    // SPELL_EFFECT_SKINNING)
    // {
    //     LootObject loot = *aiObjectContext->GetValue<LootObject>("loot target");
    //     if (!loot.IsLootPossible(bot))
    //     {
    //         spell->cancel();
    //         delete spell;
    //         if (!sPlayerbotAIConfig.logInGroupOnly || (bot->GetGroup() && HasGameClientMaster()))
    //             LOG_DEBUG("playerbots", "Spell cast loot - target name: {}, spellid: {}, bot name: {}",
    //                 target->GetName(), spellId, bot->GetName());

    //         return false;
    //     }
    // }

    // WaitForSpellCast(spell);

    aiObjectContext->GetValue<LastSpellCast&>("last spell cast")->Get().Set(spellId, target->GetGUID(), time(nullptr));

    aiObjectContext->GetValue<PositionMap&>("position")->Get()["random"].Reset();

    if (oldSel)
        bot->SetSelection(oldSel);

    if (HasStrategy("debug spell", BOT_STATE_NON_COMBAT))
    {
        std::ostringstream out;
        out << "Casting " << ChatHelper::FormatSpell(spellInfo);
        TellMasterNoFacing(out);
    }

    forceRebuff.NoteCast(spellInfo);

    return true;
}

bool PlayerbotAI::CastSpell(uint32 spellId, float x, float y, float z, Item* itemTarget)
{
    if (!spellId)
        return false;

    if (CoaTankOnlySpell(bot, sSpellMgr->GetSpellInfo(spellId), nullptr))
        return false;

    Pet* pet = bot->GetPet();
    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
    if (pet && pet->HasSpell(spellId))
    {
        bool autocast = false;
        for (unsigned int& m_autospell : pet->m_autospells)
        {
            if (m_autospell == spellId)
            {
                autocast = true;
                break;
            }
        }

        pet->ToggleAutocast(spellInfo, !autocast);
        std::ostringstream out;
        out << (autocast ? "|cffff0000|Disabling" : "|cFF00ff00|Enabling") << " pet auto-cast for ";
        out << chatHelper.FormatSpell(spellInfo);
        TellMaster(out);
        return true;
    }

    // aiObjectContext->GetValue<LastMovement&>("last movement")->Get().Set(nullptr);
    // aiObjectContext->GetValue<time_t>("stay time")->Set(0);

    // MotionMaster& mm = *bot->GetMotionMaster();

    if ((bot->IsFlying() && !bot->HasAura(SPELL_GRAVITY_LAPSE_TK) && !bot->HasAura(SPELL_GRAVITY_LAPSE_MGT)) ||
        bot->HasUnitState(UNIT_STATE_IN_FLIGHT))
    {
        return false;
    }

    // bot->ClearUnitState(UNIT_STATE_CHASE);
    // bot->ClearUnitState(UNIT_STATE_FOLLOW);

    // CoA 3.2.2 (bench of 3606e5be: 3 seat holders of 4 stood up): out of a fight, a bot seated at its City Life
    // station casts nothing (its buffs wait for the end of its stay) instead of standing up for the spell.
    if (!bot->IsInCombat() && !bot->IsStandState() && CoaCityLife::KeepsSeated(this))
        return false;
    bool failWithDelay = false;
    if (!bot->IsStandState())
    {
        bot->SetStandState(UNIT_STAND_STATE_STAND);
        failWithDelay = true;
    }

    ObjectGuid oldSel = bot->GetSelectedUnit() ? bot->GetSelectedUnit()->GetGUID() : ObjectGuid();

    if (!bot->isMoving())
        bot->SetFacingTo(bot->GetAngle(x, y));

    if (failWithDelay)
    {
        SetNextCheckDelay(sPlayerbotAIConfig.globalCoolDown);
        return false;
    }

    Spell* spell = new Spell(bot, spellInfo, TRIGGERED_NONE);

    SpellCastTargets targets;
    if (spellInfo->Targets & TARGET_FLAG_ITEM || spellInfo->Targets & TARGET_FLAG_GAMEOBJECT_ITEM)
    {
        Item* item = itemTarget ? itemTarget : aiObjectContext->GetValue<Item*>("item for spell", spellId)->Get();
        targets.SetItemTarget(item);

        if (bot->GetTradeData())
        {
            bot->GetTradeData()->SetSpell(spellId);
            delete spell;
            return true;
        }
    }
    else if (spellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
    {
        // WorldLocation aoe = aiObjectContext->GetValue<WorldLocation>("aoe position")->Get();
        targets.SetDst(x, y, z, 0.f);
    }
    else if (spellInfo->Targets & TARGET_FLAG_SOURCE_LOCATION)
    {
        targets.SetDst(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), 0.f);
    }
    else
    {
        delete spell;  // never prepared: still ours
        return false;
    }

    if (spellInfo->Effects[0].Effect == SPELL_EFFECT_OPEN_LOCK || spellInfo->Effects[0].Effect == SPELL_EFFECT_SKINNING)
    {
        delete spell;  // never prepared: still ours
        return false;
    }

    if (bot->isMoving() && spellInfo->CalcCastTime(bot))
    {
        SetNextCheckDelay(sPlayerbotAIConfig.reactDelay);
        delete spell;
        return false;
    }

    // From prepare() on, the Spell belongs to the caster's SpellEvent, which deletes it: never delete it here. (A test
    // after this point for opening and skinning cancelled and deleted it; it could not be reached, the same effects
    // return above, but it was a double delete waiting.)
    spell->prepare(&targets);

    // WaitForSpellCast(spell);
    aiObjectContext->GetValue<LastSpellCast&>("last spell cast")->Get().Set(spellId, bot->GetGUID(), time(nullptr));
    aiObjectContext->GetValue<PositionMap&>("position")->Get()["random"].Reset();

    if (oldSel)
        bot->SetSelection(oldSel);

    if (HasStrategy("debug spell", BOT_STATE_NON_COMBAT))
    {
        std::ostringstream out;
        out << "Casting " << ChatHelper::FormatSpell(spellInfo);
        TellMasterNoFacing(out);
    }

    return true;
}

bool PlayerbotAI::CanCastVehicleSpell(uint32 spellId, Unit* target)
{
    if (!spellId)
        return false;

    // No target is allowed: a siege weapon aims at the vehicle's own spot or at the "bg siege" position (a gate is a
    // game object, not a unit). Only a target that is gone stops the cast (CoA Combat, Isle of Conquest).
    if (target && !IsValidUnit(target))
        return false;

    Vehicle* vehicle = bot->GetVehicle();
    if (!vehicle)
        return false;

    // do not allow if no spells
    VehicleSeatEntry const* seat = vehicle->GetSeatForPassenger(bot);
    if (!seat || !(seat->m_flags & VEHICLE_SEAT_FLAG_CAN_CAST))
        return false;

    Unit* vehicleBase = vehicle->GetBase();
    Unit* spellTarget = target;

    if (!spellTarget)
        spellTarget = vehicleBase;

    if (!IsValidUnit(spellTarget))
        return false;

    if (vehicleBase->HasSpellCooldown(spellId))
        return false;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
    if (!spellInfo)
        return false;

    // check BG siege position set in BG Tactics
    PositionInfo siegePos = GetAiObjectContext()->GetValue<PositionMap&>("position")->Get()["bg siege"];

    // do not cast spell on self if spell is location based
    if (!(siegePos.isSet() || spellTarget != vehicleBase) && spellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
        return false;

    uint32 CastingTime = !spellInfo->IsChanneled() ? spellInfo->CalcCastTime(vehicleBase) : spellInfo->GetDuration();
    if (CastingTime && vehicleBase->isMoving())
        return false;

    if (vehicleBase != spellTarget && ServerFacade::instance().GetDistance2d(vehicleBase, spellTarget) > 120.0f)
        return false;

    if (!target && siegePos.isSet())
    {
        if (ServerFacade::instance().GetDistance2d(vehicleBase, siegePos.x, siegePos.y) > 120.0f)
            return false;
    }

    Spell* spell = new Spell(vehicleBase, spellInfo, TRIGGERED_NONE);

    WorldLocation dest;
    if (siegePos.isSet())
        dest = WorldLocation(bot->GetMapId(), siegePos.x, siegePos.y, siegePos.z, 0);
    else if (spellTarget != vehicleBase)
        dest = WorldLocation(spellTarget->GetMapId(), spellTarget->GetPosition());

    if (spellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
        spell->m_targets.SetDst(dest);
    else if (spellTarget != vehicleBase)
        spell->m_targets.SetUnitTarget(spellTarget);

    SpellCastResult result = spell->CheckCast(true);
    delete spell;

    switch (result)
    {
        case SPELL_FAILED_NOT_INFRONT:
        case SPELL_FAILED_NOT_STANDING:
        case SPELL_FAILED_UNIT_NOT_INFRONT:
        case SPELL_FAILED_MOVING:
        case SPELL_FAILED_TRY_AGAIN:
        case SPELL_CAST_OK:
            return true;
        default:
            return false;
    }

    return false;
}

bool PlayerbotAI::CastVehicleSpell(uint32 spellId, Unit* target)
{
    if (!spellId)
        return false;

    // No target is allowed: a siege weapon aims at the vehicle's own spot or at the "bg siege" position (a gate is a
    // game object, not a unit). Only a target that is gone stops the cast (CoA Combat, Isle of Conquest).
    if (target && !IsValidUnit(target))
        return false;

    Vehicle* vehicle = bot->GetVehicle();
    if (!vehicle)
        return false;

    // do not allow if no spells
    VehicleSeatEntry const* seat = vehicle->GetSeatForPassenger(bot);
    if (!seat || !(seat->m_flags & VEHICLE_SEAT_FLAG_CAN_CAST))
        return false;

    Unit* vehicleBase = vehicle->GetBase();
    Unit* spellTarget = target;

    if (!spellTarget)
        spellTarget = vehicleBase;

    if (!IsValidUnit(spellTarget))
        return false;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
    if (!spellInfo)
        return false;

    // check BG siege position set in BG Tactics
    PositionInfo siegePos = GetAiObjectContext()->GetValue<PositionMap&>("position")->Get()["bg siege"];
    if (!target && siegePos.isSet())
    {
        if (ServerFacade::instance().GetDistance2d(vehicleBase, siegePos.x, siegePos.y) > 120.0f)
            return false;
    }

    // do not cast spell on self if spell is location based
    if (!(siegePos.isSet() || spellTarget != vehicleBase) && (spellInfo->Targets & TARGET_FLAG_DEST_LOCATION) != 0)
        return false;

    if (seat->CanControl())
    {
        // aiObjectContext->GetValue<LastMovement&>("last movement")->Get().Set(nullptr);
        // aiObjectContext->GetValue<time_t>("stay time")->Set(0);
    }

    // bot->clearUnitState(UNIT_STAT_CHASE);
    // bot->clearUnitState(UNIT_STAT_FOLLOW);

    // ObjectGuid oldSel = bot->GetSelectionGuid();
    // bot->SetSelectionGuid(target->GetGUID());

    // turn vehicle if target is not in front
    bool failWithDelay = false;
    if (spellTarget != vehicleBase && (seat->CanControl() || (seat->m_flags & VEHICLE_SEAT_FLAG_ALLOW_TURNING)))
    {
        if (!vehicleBase->HasInArc(CAST_ANGLE_IN_FRONT, spellTarget, 100.0f))
        {
            vehicleBase->SetFacingToObject(spellTarget);
            failWithDelay = true;
        }
    }

    if (siegePos.isSet() && (seat->CanControl() || (seat->m_flags & VEHICLE_SEAT_FLAG_ALLOW_TURNING)))
    {
        vehicleBase->SetFacingTo(vehicleBase->GetAngle(siegePos.x, siegePos.y));
    }

    if (failWithDelay)
    {
        SetNextCheckDelay(sPlayerbotAIConfig.reactDelay);
        return false;
    }

    Spell* spell = new Spell(vehicleBase, spellInfo, TRIGGERED_NONE);

    SpellCastTargets targets;
    if ((spellTarget != vehicleBase || siegePos.isSet()) && (spellInfo->Targets & TARGET_FLAG_DEST_LOCATION))
    {
        WorldLocation dest;
        if (spellTarget != vehicleBase)
            dest = WorldLocation(spellTarget->GetMapId(), spellTarget->GetPosition());
        else if (siegePos.isSet())
            dest = WorldLocation(bot->GetMapId(), siegePos.x + frand(-5.0f, 5.0f), siegePos.y + frand(-5.0f, 5.0f),
                                 siegePos.z, 0.0f);
        else
            return false;

        targets.SetDst(dest);
        targets.SetSpeed(30.0f);
        float dist = vehicleBase->GetPosition().GetExactDist(dest);
        // very much an approximation of the real projectile arc
        float elev = dist >= 110.0f ? 1.0f : pow(((dist + 10.0f) / 120.0f), 2.0f);
        targets.SetElevation(elev);
    }

    if (spellInfo->Targets & TARGET_FLAG_SOURCE_LOCATION)
    {
        targets.SetSrc(vehicleBase->GetPositionX(), vehicleBase->GetPositionY(), vehicleBase->GetPositionZ());
    }

    if (target && !(spellInfo->Targets & TARGET_FLAG_DEST_LOCATION))
    {
        targets.SetUnitTarget(spellTarget);
    }

    spell->prepare(&targets);

    if (seat->CanControl() && vehicleBase->isMoving() && spell->GetCastTime())
    {
        vehicleBase->StopMoving();
        SetNextCheckDelay(sPlayerbotAIConfig.globalCoolDown);
        spell->cancel();
        // delete spell;
        return false;
    }

    // WaitForSpellCast(spell);

    // aiObjectContext->GetValue<LastSpellCast&>("last spell cast")->Get().Set(spellId, target->GetGUID(), time(0));
    // aiObjectContext->GetValue<botAI::PositionMap&>("position")->Get()["random"].Reset();

    if (HasStrategy("debug spell", BOT_STATE_NON_COMBAT))
    {
        std::ostringstream out;
        out << "Casting Vehicle Spell" << ChatHelper::FormatSpell(spellInfo);
        TellMasterNoFacing(out);
    }

    return true;
}

bool PlayerbotAI::IsInVehicle(bool canControl, bool canCast, bool canAttack, bool canTurn, bool fixed)
{
    Vehicle* vehicle = bot->GetVehicle();
    if (!vehicle)
        return false;

    // get vehicle
    Unit* vehicleBase = vehicle->GetBase();
    if (!vehicleBase || !vehicleBase->IsAlive())
        return false;

    if (!vehicle->GetVehicleInfo())
        return false;

    // get seat
    VehicleSeatEntry const* seat = vehicle->GetSeatForPassenger(bot);
    if (!seat)
        return false;

    if (!(canControl || canCast || canAttack || canTurn || fixed))
        return true;

    if (canControl)
        return seat->CanControl() && !(vehicle->GetVehicleInfo()->m_flags & VEHICLE_FLAG_FIXED_POSITION);

    if (canCast)
        return (seat->m_flags & VEHICLE_SEAT_FLAG_CAN_CAST) != 0;

    if (canAttack)
        return (seat->m_flags & VEHICLE_SEAT_FLAG_CAN_ATTACK) != 0;

    if (canTurn)
        return (seat->m_flags & VEHICLE_SEAT_FLAG_ALLOW_TURNING) != 0;

    if (fixed)
        return (vehicle->GetVehicleInfo()->m_flags & VEHICLE_FLAG_FIXED_POSITION) != 0;

    return false;
}

void PlayerbotAI::WaitForSpellCast(Spell* spell)
{
    if (!spell)
        return;

    SpellInfo const* spellInfo = spell->GetSpellInfo();
    uint32 castTime = spell->GetCastTime();

    if (spellInfo && spellInfo->IsChanneled())
    {
        int32 duration = spellInfo->GetDuration();
        bot->ApplySpellMod(spellInfo->Id, SPELLMOD_DURATION, duration);
        if (duration > 0)
            castTime += duration;
    }

    SetNextCheckDelay(castTime + sPlayerbotAIConfig.reactDelay);
}

void PlayerbotAI::RemoveAura(std::string const name)
{
    uint32 spellid = aiObjectContext->GetValue<uint32>("spell id", name)->Get();
    if (spellid && bot->HasAura(spellid))
        bot->RemoveAurasDueToSpell(spellid);
}

void PlayerbotAI::RequestSpellInterrupt()
{
    Spell* currentSpell = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    if (currentSpell && currentSpell->getState() == SPELL_STATE_PREPARING)
    {
        spellInterruptRequested = true;
        return;
    }

    if (bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL))
        spellInterruptRequested = true;
}

bool PlayerbotAI::IsInterruptableSpellCasting(Unit* target, std::string const spell)
{
    if (!IsValidUnit(target))
        return false;

    uint32 spellid = aiObjectContext->GetValue<uint32>("spell id", spell)->Get();
    if (!spellid || !target->IsNonMeleeSpellCast(true))
        return false;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellid);
    if (!spellInfo)
        return false;

    for (uint8 i = EFFECT_0; i <= EFFECT_2; i++)
    {
        if ((spellInfo->InterruptFlags & SPELL_INTERRUPT_FLAG_INTERRUPT) &&
            spellInfo->PreventionType == SPELL_PREVENTION_TYPE_SILENCE)
            return true;

        if (spellInfo->Effects[i].Effect == SPELL_EFFECT_INTERRUPT_CAST &&
            !target->IsImmunedToSpellEffect(spellInfo, i))
            return true;

        if ((spellInfo->Effects[i].Effect == SPELL_EFFECT_APPLY_AURA) &&
            spellInfo->Effects[i].ApplyAuraName == SPELL_AURA_MOD_SILENCE)
            return true;
    }

    return false;
}

bool PlayerbotAI::HasAuraToDispel(Unit* target, uint32 dispelType)
{
    if (!IsValidUnit(target) || !target->IsAlive())
        return false;

    if (!IsValidPlayer(bot))
        return false;

    // A group member under an enemy's mind control (Dominate Mind 20604 at Lucifron, 14515 in Razorgore's room)
    // is still dispelled as a friend, as the core does (Unit::GetDispellableAuraList, original faction).
    bool isFriend =
        bot->IsFriendlyTo(target) || (target->IsCharmed() && target->GetReactionTo(bot, true) >= REP_FRIENDLY);

    Unit::VisibleAuraMap const* visibleAuras = target->GetVisibleAuras();
    if (!visibleAuras)
        return false;

    for (Unit::VisibleAuraMap::const_iterator itr = visibleAuras->begin(); itr != visibleAuras->end(); ++itr)
    {
        if (!itr->second)
            continue;

        Aura* aura = itr->second->GetBase();
        if (!aura || aura->IsPassive() || aura->IsRemoved())
            continue;

        if (sPlayerbotAIConfig.dispelAuraDuration && aura->GetDuration() &&
            aura->GetDuration() < (int32)sPlayerbotAIConfig.dispelAuraDuration)
            continue;

        SpellInfo const* spellInfo = aura->GetSpellInfo();
        if (!spellInfo)
            continue;

        bool isPositiveSpell = spellInfo->IsPositive();
        if (isPositiveSpell && isFriend)
            continue;

        if (!isPositiveSpell && !isFriend)
            continue;

        // On an enemy the same call looks for a buff to purge: the hold is for the harmful auras of a friend.
        if (canDispel(spellInfo, dispelType) && !(isFriend && CoaDispelHold::Keeps(target, spellInfo->Id)))
            return true;
    }

    return false;
}

#ifndef WIN32
inline int strcmpi(char const* s1, char const* s2)
{
    for (; *s1 && *s2 && (toupper(*s1) == toupper(*s2)); ++s1, ++s2)
    {
    }
    return *s1 - *s2;
}
#endif

bool PlayerbotAI::canDispel(SpellInfo const* spellInfo, uint32 dispelType)
{
    if (spellInfo->Dispel != dispelType)
        return false;

    if (!spellInfo->SpellName[0])
    {
        return true;
    }

    for (std::string& wl : dispel_whitelist)
    {
        if (strcmpi((char const*)spellInfo->SpellName[0], wl.c_str()) == 0)
        {
            return false;
        }
    }

    return !spellInfo->SpellName[0] || (strcmpi((char const*)spellInfo->SpellName[0], "demon skin") &&
                                        strcmpi((char const*)spellInfo->SpellName[0], "mage armor") &&
                                        strcmpi((char const*)spellInfo->SpellName[0], "frost armor") &&
                                        strcmpi((char const*)spellInfo->SpellName[0], "wavering will") &&
                                        strcmpi((char const*)spellInfo->SpellName[0], "chilled") &&
                                        strcmpi((char const*)spellInfo->SpellName[0], "ice armor"));
}

bool IsRealPlayer(Player* player)
{
    // No PlayerbotAI attached means this is not a bot of any kind, including selfbots. This is an actual person
    // controlling their character manually through the client.
    // "player" check needed, otherwise GET_PLAYERBOT_AI(nullptr) reads as a "real player".
    return player && !GET_PLAYERBOT_AI(player);
}

bool IsSelfBot(Player* player)
{
    // Selfbot: "player" has PlayerbotAI attached, and it has a master who is itself (player).
    PlayerbotAI* botAI = GET_PLAYERBOT_AI(player);
    return botAI && botAI->GetMaster() == player;
}

ChatCommandHolder::ChatCommandHolder(std::string const command, Player* owner, uint32 type, time_t time)
    : command(command), ownerGuid(owner ? owner->GetGUID() : ObjectGuid::Empty), type(type), time(time)
{
}

Player* ChatCommandHolder::GetOwner() { return ownerGuid ? ObjectAccessor::FindConnectedPlayer(ownerGuid) : nullptr; }

bool IsAlliance(uint8 race)
{
    if (race == RACE_HUMAN || race == RACE_DWARF || race == RACE_NIGHTELF || race == RACE_GNOME || race == RACE_DRAENEI)
        return true;

    // Races a realm adds (Worgen, Vrykul, Saberon 97...) take their side from ChrRaces.dbc: they all counted as Horde
    // (idea of rrawnsley, Zyth45/mod-playerbots#17). Not the race mask, which stops at id 32.
    if (race <= RACE_DRAENEI)
        return false;

    // The server's AiPlayerbot.BotRace.<id> line may set the side of an added race (side=alliance or side=horde).
    ChrRacesEntry const* entry = sChrRacesStore.LookupEntry(race);
    return CoaBotRace::IsAllianceWith(CoaBotRaces::Get(race), race, entry && entry->TeamID == 7);
}

Player* PlayerbotAI::FindNewMaster()
{
    // Ideally we want to have the leader as master.
    Group* group = bot->GetGroup();
    // Only allow real players as masters unless in battleground.
    if (!group)
        return nullptr;

    Player* groupLeader = GetGroupLeader();
    if (sPlayerbotAIConfig.coaOrphanGroupReleaseDelay)
    {
        // A leader who logged out leaves GetGroupLeader() on the master, null since that logout: another player of
        // the group is looked for below. A master who is no longer in the group is not kept either.
        if (groupLeader && !bot->InBattleground() && groupLeader->GetGroup() != group &&
            groupLeader->GetOriginalGroup() != group)
            groupLeader = nullptr;
        if (!groupLeader && bot->InBattleground())
            return nullptr;
        if (groupLeader && (!GET_PLAYERBOT_AI(groupLeader) || IsSelfBot(groupLeader)))
            return groupLeader;
    }
    else
    {
        PlayerbotAI* leaderBotAI = GET_PLAYERBOT_AI(groupLeader);
        if (!leaderBotAI || IsSelfBot(groupLeader))
            return groupLeader;
    }

    // Find the real player in group
    for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
    {
        Player* member = gref->GetSource();
        if (!member || member == bot || !member->IsInWorld() || !member->IsInSameRaidWith(bot))
            continue;

        PlayerbotAI* memberBotAI = GET_PLAYERBOT_AI(member);
        if ((!memberBotAI || IsSelfBot(member)) && !bot->InBattleground())
            return member;

        if (bot->InBattleground() && bot->GetBattleground() &&
            bot->GetBattleground()->GetBgTypeID(true) == BATTLEGROUND_AV && !GET_PLAYERBOT_AI(member) &&
            member->InBattleground() && bot->GetMapId() == member->GetMapId())
        {
            // Skip if same BG but same subgroup or lower level
            if (!group->SameSubGroup(bot, member) || member->GetLevel() < bot->GetLevel())
                continue;

            // Follow real player only if higher honor points
            uint32 honorpts = member->GetHonorPoints();
            if (bot->GetHonorPoints() && honorpts < bot->GetHonorPoints())
                continue;

            return member;
        }
    }
    return nullptr;
}

// An altbot is a bot whose master is client-based (a regular player or a selfbot), and is not a randombot, and is not a selfbot.
// For the purpose of this bool, all addclassbots return true for IsAltBot, but not all altbots return true for IsAddClassBot, since
// IsAddClassBot requires the bot to come from a type 2 account in playerbots_account_type.
bool PlayerbotAI::IsAltBot() { return HasGameClientMaster() && !sRandomPlayerbotMgr.IsRandomBot(bot) && !IsSelfBot(bot); }

// True when the bot's master is driven by a player with a game client: a regular player (no bot AI) or a selfbot player.
bool PlayerbotAI::HasGameClientMaster() { return IsRealPlayer(master) || IsSelfBot(master); }

Player* PlayerbotAI::GetGroupLeader()
{
    if (!bot->InBattleground())
        if (Group* group = bot->GetGroup())
            if (Player* player = ObjectAccessor::FindPlayer(group->GetLeaderGUID()))
                return player;

    return master;
}

uint32 PlayerbotAI::GetFixedBotNumber(uint32 maxNum)
{
    if (maxNum == 0)
        return 0;

    // Deterministic pseudo-random hash based on the bot GUID evenly distributed across active slots
    uint32 id = bot->GetGUID().GetCounter();
    uint32 h = id;
    h ^= h >> 16;
    h *= 0x7feb352d;
    h ^= h >> 15;
    h *= 0x846ca68b;
    h ^= h >> 16;

    // Current time slot
    uint32 timeSlot = (getMSTime() / 1000) / sPlayerbotAIConfig.BotActiveAloneDurationSeconds;

    // Mix timeSlot into the hash to reshuffle every rotation window
    uint32 mixed = h ^ (timeSlot * 0x9e3779b9);  // with multiplicative constant

    return mixed % maxNum;
}

/*
enum GrouperType
{
    SOLO = 0,
    MEMBER = 1,
    LEADER_2 = 2,
    LEADER_3 = 3,
    LEADER_4 = 4,
    LEADER_5 = 5
};
*/

GrouperType PlayerbotAI::GetGrouperType()
{
    uint32 grouperNumber = GetFixedBotNumber(100);

    if (grouperNumber < 20 && !HasGameClientMaster())
        return GrouperType::SOLO;

    if (grouperNumber < 80)
        return GrouperType::MEMBER;

    if (grouperNumber < 85)
        return GrouperType::LEADER_2;

    if (grouperNumber < 90)
        return GrouperType::LEADER_3;

    if (grouperNumber < 95)
        return GrouperType::LEADER_4;

    return GrouperType::LEADER_5;
}

GuilderType PlayerbotAI::GetGuilderType()
{
    uint32 grouperNumber = GetFixedBotNumber(100);

    if (grouperNumber < 20 && !HasGameClientMaster())
        return GuilderType::SOLO;

    if (grouperNumber < 30)
        return GuilderType::TINY;

    if (grouperNumber < 40)
        return GuilderType::SMALL;

    if (grouperNumber < 60)
        return GuilderType::MEDIUM;

    if (grouperNumber < 80)
        return GuilderType::LARGE;

    return GuilderType::VERY_LARGE;
}

bool PlayerbotAI::HasPlayerNearby(WorldPosition* pos, float range)
{
    float sqRange = range * range;
    for (auto& player : sRandomPlayerbotMgr.GetPlayers())
    {
        if (!player->IsGameMaster() || player->isGMVisible())
        {
            if (player->GetMapId() != bot->GetMapId())
                continue;

            if (pos->sqDistance(WorldPosition(player)) < sqRange)
                return true;

            WorldObject* viewObj = player->GetViewpoint();
            if (viewObj && viewObj != player)
            {
                if (pos->sqDistance(WorldPosition(viewObj)) < sqRange)
                    return true;
            }
        }
    }

    return false;
}

bool PlayerbotAI::HasPlayerNearby(float range)
{
    WorldPosition botPos(bot);
    return HasPlayerNearby(&botPos, range);
};

bool PlayerbotAI::AllowActive(ActivityType activityType)
{
    // bot is in an invalid state, not safe to process
    if (!bot || !bot->GetSession() || !bot->IsInWorld() || bot->IsBeingTeleported() ||
        bot->GetSession()->isLogingOut() || bot->IsDuringRemoveFromWorld())
        return false;

    // always allow packet handling (e.g. group invites, trade, loot, friend requests etc)
    if (activityType == PACKET_ACTIVITY)
        return true;

    // CoA World (SlowIdleTriggers): forced active unless the rotation below decides.
    if (activityType == ALL_ACTIVITY)
        coaForcedActive = true;

    // all bots forced active, no rotation or scaling needed
    if (sPlayerbotAIConfig.botActiveAlone >= 100 && !sPlayerbotAIConfig.botActiveAloneSmartScale)
        return true;

    // bot is in combat, always defend yourself
    if (activityType != OUT_OF_PARTY_ACTIVITY && activityType != PACKET_ACTIVITY)
    {
        if (bot->IsInCombat())
            return true;

        // A member of its group fights nearby: asleep, the bot saw no enemy and never joined the fight that would
        // have woken it, standing 30 yards away while the others fought (measured in our test arena, 23/09).
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->GetSource(); member && member != bot && member->IsInCombat() &&
                                                        member->IsInMap(bot) && bot->IsWithinDistInMap(member, 60.0f))
                    return true;
    }

    // bot is inside a BG, dungeon, or raid — always active
    if (!WorldPosition(bot).isOverworld())
        return true;

    // bot is waiting in a BG queue — stay active to speed up join
    if (bot->InBattlegroundQueue())
        return true;

    // captain of an arena team of bots: awake between its matches, alive and out of combat for the next
    if (coaArenaCaptain)
        return true;

    // a dungeon finder proposal is pending: the bot must answer before it expires
    if (sLFGMgr->GetState(bot->GetGUID()) == lfg::LFG_STATE_PROPOSAL)
        return true;

    // bot is gathering on a mission — far from any player, it still has to walk and gather
    if (sCoaMissionMgr.IsOnMission(bot))
        return true;

    // bot is in a guild that contains a real player
    if (sPlayerbotAIConfig.BotActiveAloneForceWhenInGuild)
    {
        if (IsInRealGuild())  // checks cache list
            return true;
    }

    // a real player is in the same zone (e.g. Elwynn Forest), same continent or within configured yard radius
    // combined into a single loop to multiple iterations since this function is called so often
    bool checkMap = sPlayerbotAIConfig.BotActiveAloneForceWhenInMap;
    bool checkZone = sPlayerbotAIConfig.BotActiveAloneForceWhenInZone;
    bool checkRadius = sPlayerbotAIConfig.BotActiveAloneForceWhenInRadius > 0;
    if (checkMap || checkZone || checkRadius)
    {
        uint32 botMapId = bot->GetMapId();
        uint32 botZoneId = checkZone ? bot->GetZoneId() : 0;
        float sqRange = 0.0f;
        WorldPosition botPos(bot);
        if (checkRadius)
        {
            float range = static_cast<float>(sPlayerbotAIConfig.BotActiveAloneForceWhenInRadius);
            sqRange = range * range;
        }

        for (auto& player : sRandomPlayerbotMgr.GetPlayers())
        {
            if (!player || player->GetMapId() != botMapId)
                continue;

            bool isGM = player->IsGameMaster();

            // map check
            if (checkMap && !(isGM && !player->IsVisible()))
                return true;

            // zone check
            if (checkZone && !(isGM && !player->IsVisible()) && player->GetZoneId() == botZoneId)
                return true;

            // radius check
            if (checkRadius && (!isGM || player->isGMVisible()))
            {
                if (botPos.sqDistance(WorldPosition(player)) < sqRange)
                    return true;

                WorldObject* viewObj = player->GetViewpoint();
                if (viewObj && viewObj != player && botPos.sqDistance(WorldPosition(viewObj)) < sqRange)
                    return true;
            }
        }
    }

    // bot has a real player master (not another bot)
    if (GetMaster())
    {
        PlayerbotAI* masterBotAI = GET_PLAYERBOT_AI(GetMaster());
        if (!masterBotAI || IsSelfBot(GetMaster()))
            return true;
    }

    // bot is grouped with a real player (or a bot owned by one)
    Group* group = bot->GetGroup();
    if (group)
    {
        for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
        {
            Player* member = gref->GetSource();
            if (!member || !member->IsInWorld() || member->GetMapId() != bot->GetMapId())
                continue;

            if (member == bot)
                continue;

            PlayerbotAI* memberBotAI = GET_PLAYERBOT_AI(member);

            // group member is a real player or owned by one — stay active
            if (!memberBotAI || memberBotAI->HasGameClientMaster())
                return true;

            // if group leader (bot) is inactive, follow suit
            if (group->IsLeader(member->GetGUID()))
            {
                if (!memberBotAI->AllowActivity(PARTY_ACTIVITY))
                    return false;
            }
        }
    }

    // bot is in LFG queue — stay active
    bool isLFG = false;
    if (group)
    {
        if (sLFGMgr->GetState(group->GetGUID()) != lfg::LFG_STATE_NONE)
            isLFG = true;
    }
    if (sLFGMgr->GetState(bot->GetGUID()) != lfg::LFG_STATE_NONE)
        isLFG = true;

    if (isLFG)
        return true;

    // a real player has this bot on their friends list
    if (sPlayerbotAIConfig.BotActiveAloneForceWhenIsFriend)
    {
        // shouldnt be needed analyse in future
        if (!bot->GetGUID())
            return false;

        for (auto& player : sRandomPlayerbotMgr.GetPlayers())
        {
            if (!player || !player->GetSession() || !player->IsInWorld() || player->IsDuringRemoveFromWorld() ||
                player->GetSession()->isLogingOut())
                continue;

            PlayerbotAI* playerAI = GET_PLAYERBOT_AI(player);
            if (!playerAI || !IsSelfBot(player))
                continue;

            PlayerSocial* social = player->GetSocial();
            if (social && social->HasFriend(bot->GetGUID()))
                return true;
        }
    }

    // CoA World (SlowIdleTriggers): nothing above forces this bot to stay active.
    if (activityType == ALL_ACTIVITY)
        coaForcedActive = false;

    // pathfinding only runs for bots forced active by the rules above —
    // skip it for bots that would only be active via random rotation
    if (activityType == DETAILED_MOVE_ACTIVITY)
        return false;

    // #######################################################################################
    // Acitivity throttling logic
    // #######################################################################################
    if (sPlayerbotAIConfig.botActiveAlone <= 0)
        return false;

    // base threshold capped at 100
    uint32 mod = sPlayerbotAIConfig.botActiveAlone > 100 ? 100 : sPlayerbotAIConfig.botActiveAlone;

    // reduce threshold based on server tick time when SmartScale is enabled
    if (sPlayerbotAIConfig.botActiveAloneSmartScale &&
        bot->GetLevel() >= sPlayerbotAIConfig.botActiveAloneSmartScaleWhenMinLevel &&
        bot->GetLevel() <= sPlayerbotAIConfig.botActiveAloneSmartScaleWhenMaxLevel)
    {
        mod = AutoScaleActivity(mod);
    }

    // deterministic rotation — bot is active if its hash falls below the threshold
    uint32 ActivityNumber = GetFixedBotNumber(100);
    return ActivityNumber < mod;
}

bool PlayerbotAI::AllowActivity(ActivityType activityType, bool checkNow)
{
    const int activityIndex = static_cast<int>(activityType);

    if (!allowActiveCheckTimer[activityIndex])
        allowActiveCheckTimer[activityIndex] = getMSTime();

    // 4500ms base + 0–499ms per-bot offset = 4500–4999ms, capping at just under 5 seconds
    uint32 offset = bot->GetGUID().GetCounter() % 500;

    if (!checkNow && getMSTimeDiff(allowActiveCheckTimer[activityIndex], getMSTime()) < 4500 + offset)
        return allowActive[activityIndex];

    const bool allowed = AllowActive(activityType);
    allowActive[activityIndex] = allowed;
    allowActiveCheckTimer[activityIndex] = getMSTime();

    return allowed;
}

uint32 PlayerbotAI::AutoScaleActivity(uint32 mod)
{
    // Current max server update time (ms), and the configured floor/ceiling values for bot scaling
    // CoA World: a percentile of the last ticks (AiPlayerbot.CoaWorld.SmartScalePercentile; 100: the slowest).
    uint32 maxDiff = CoaWorldSmartScaleDiff();
    uint32 diffLimitFloor = sPlayerbotAIConfig.botActiveAloneSmartScaleDiffLimitfloor;
    uint32 diffLimitCeiling = sPlayerbotAIConfig.botActiveAloneSmartScaleDiffLimitCeiling;

    if (diffLimitCeiling <= diffLimitFloor)
    {
        // Perfrom binary decision if ceiling <= floor: Either all bots are active or none are
        return (maxDiff > diffLimitCeiling) ? 0 : mod;
    }

    if (maxDiff > diffLimitCeiling)
        return 0;

    if (maxDiff <= diffLimitFloor)
        return mod;

    // Calculate lag progress from floor to ceiling (0 to 1)
    double lagProgress = (maxDiff - diffLimitFloor) / (double)(diffLimitCeiling - diffLimitFloor);

    // Apply the percentage of active bots (the complement of lag progress) to the mod value
    return static_cast<uint32>(mod * (1 - lagProgress));
}

bool PlayerbotAI::IsOpposing(Player* player) { return IsOpposing(player->getRace(), bot->getRace()); }

bool PlayerbotAI::IsOpposing(uint8 race1, uint8 race2)
{
    return (IsAlliance(race1) && !IsAlliance(race2)) || (!IsAlliance(race1) && IsAlliance(race2));
}

void PlayerbotAI::RemoveShapeshift()
{
    RemoveAura("bear form");
    RemoveAura("dire bear form");
    RemoveAura("moonkin form");
    RemoveAura("travel form");
    RemoveAura("cat form");
    RemoveAura("flight form");
    bot->RemoveAura(33943);  // The latter added for now as RemoveAura("flight form") currently does not work.
    RemoveAura("swift flight form");
    RemoveAura("aquatic form");
    RemoveAura("ghost wolf");
    // RemoveAura("tree of life");
}

// Mirrors Blizzard’s GetAverageItemLevel rules :
// https://wowpedia.fandom.com/wiki/API_GetAverageItemLevel
uint32 PlayerbotAI::GetEquipGearScore(Player* player)
{
    constexpr uint8 TOTAL_SLOTS = 17;  // every slot except Body & Tabard
    uint32 sumLevel = 0;

    /* ---------- 0.  Detect “ignore off-hand” situations --------- */
    Item* main = player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
    Item* off = player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND);

    bool ignoreOffhand = false;  // true → divisor = 16
    if (main)
    {
        bool twoHand = (main->GetTemplate()->InventoryType == INVTYPE_2HWEAPON);
        if (twoHand && !HasAuraOrTwin(player, SPELL_TITAN_GRIP))
            ignoreOffhand = true;  // classic 2-hander
    }
    else if (!off)  // both hands empty
        ignoreOffhand = true;

    /* ---------- 1.  Sum up item-levels -------------------------- */
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD)
            continue;  // Blizzard never counts these

        if (ignoreOffhand && slot == EQUIPMENT_SLOT_OFFHAND)
            continue;  // skip off-hand in 2-H case

        if (Item* it = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            sumLevel += it->GetTemplate()->ItemLevel;  // missing items add 0
    }

    /* ---------- 2.  Divide by 17 or 16 -------------------------- */
    const uint8 divisor = ignoreOffhand ? TOTAL_SLOTS - 1 : TOTAL_SLOTS;  // 16 or 17
    return sumLevel / divisor;
}

// NOTE : function rewritten as flags "withBags" and "withBank" not used, and _fillGearScoreData sometimes attribute
// one-hand/2H Weapon in wrong slots
/*uint32 PlayerbotAI::GetEquipGearScore(Player* player)
{
    // This function aims to calculate the equipped gear score

    uint32 sum = 0;
    uint8 count = EQUIPMENT_SLOT_END - 2;  // ignore body and tabard slots
    uint8 mh_type = 0;

    for (uint8 i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
    {
        Item* item =player->GetItemByPos(INVENTORY_SLOT_BAG_0, i);
        if (item && i != EQUIPMENT_SLOT_BODY && i != EQUIPMENT_SLOT_TABARD)
        {
            ItemTemplate const* proto = item->GetTemplate();
            sum += proto->ItemLevel;

            // If character is not warfury and have 2 hand weapon equipped, main hand will be counted twice
            if (i == SLOT_MAIN_HAND)
                mh_type = item->GetTemplate()->InventoryType;
            if (!HasAuraOrTwin(player, SPELL_TITAN_GRIP) && mh_type == INVTYPE_2HWEAPON && i == SLOT_MAIN_HAND)
                sum += item->GetTemplate()->ItemLevel;
        }
    }

    uint32 gs = uint32(sum / count);
    return gs;
}*/

/*uint32 PlayerbotAI::GetEquipGearScore(Player* player, bool withBags, bool withBank)
{
    std::vector<uint32> gearScore(EQUIPMENT_SLOT_END);
    uint32 twoHandScore = 0;

    for (uint8 i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
    {
        if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            _fillGearScoreData(player, item, &gearScore, twoHandScore);
    }

    if (withBags)
    {
        // check inventory
        for (uint8 i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
        {
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
                _fillGearScoreData(player, item, &gearScore, twoHandScore);
        }

        // check bags
        for (uint8 i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
        {
            if (Bag* pBag = (Bag*)player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            {
                for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
                {
                    if (Item* item2 = pBag->GetItemByPos(j))
                        _fillGearScoreData(player, item2, &gearScore, twoHandScore);
                }
            }
        }
    }

    if (withBank)
    {
        for (uint8 i = BANK_SLOT_ITEM_START; i < BANK_SLOT_ITEM_END; ++i)
        {
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
                _fillGearScoreData(player, item, &gearScore, twoHandScore);
        }

        for (uint8 i = BANK_SLOT_BAG_START; i < BANK_SLOT_BAG_END; ++i)
        {
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            {
                if (item->IsBag())
                {
                    Bag* bag = (Bag*)item;
                    for (uint8 j = 0; j < bag->GetBagSize(); ++j)
                    {
                        if (Item* item2 = bag->GetItemByPos(j))
                            _fillGearScoreData(player, item2, &gearScore, twoHandScore);
                    }
                }
            }
        }
    }

    uint8 count = EQUIPMENT_SLOT_END - 2;  // ignore body and tabard slots
    uint32 sum = 0;

    // check if 2h hand is higher level than main hand + off hand
    if (gearScore[EQUIPMENT_SLOT_MAINHAND] + gearScore[EQUIPMENT_SLOT_OFFHAND] < twoHandScore * 2)
    {
        gearScore[EQUIPMENT_SLOT_OFFHAND] = 0;  // off hand is ignored in calculations if 2h weapon has higher score
        --count;
        gearScore[EQUIPMENT_SLOT_MAINHAND] = twoHandScore;
    }

    for (uint8 i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
    {
        sum += gearScore[i];
    }

    if (count)
    {
        uint32 res = uint32(sum / count);
        return res;
    }

    return 0;
}*/
uint32 PlayerbotAI::GetMixedGearScore(Player* player, bool withBags, bool withBank, uint32 topN)
{
    std::vector<uint32> gearScore(EQUIPMENT_SLOT_END);
    uint32 twoHandScore = 0;

    for (uint8 i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
    {
        if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            _fillGearScoreData(player, item, &gearScore, twoHandScore, true);
    }

    if (withBags)
    {
        // check inventory
        for (uint8 i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
        {
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
                _fillGearScoreData(player, item, &gearScore, twoHandScore, true);
        }

        // check bags
        for (uint8 i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
        {
            if (Bag* pBag = (Bag*)player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            {
                for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
                {
                    if (Item* item2 = pBag->GetItemByPos(j))
                        _fillGearScoreData(player, item2, &gearScore, twoHandScore, true);
                }
            }
        }
    }

    if (withBank)
    {
        for (uint8 i = BANK_SLOT_ITEM_START; i < BANK_SLOT_ITEM_END; ++i)
        {
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
                _fillGearScoreData(player, item, &gearScore, twoHandScore, true);
        }

        for (uint8 i = BANK_SLOT_BAG_START; i < BANK_SLOT_BAG_END; ++i)
        {
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            {
                if (item->IsBag())
                {
                    Bag* bag = (Bag*)item;
                    for (uint8 j = 0; j < bag->GetBagSize(); ++j)
                    {
                        if (Item* item2 = bag->GetItemByPos(j))
                            _fillGearScoreData(player, item2, &gearScore, twoHandScore, true);
                    }
                }
            }
        }
    }
    if (!topN)
    {
        uint8 count = EQUIPMENT_SLOT_END - 2;  // ignore body and tabard slots
        uint32 sum = 0;

        // check if 2h hand is higher level than main hand + off hand
        if (gearScore[EQUIPMENT_SLOT_MAINHAND] + gearScore[EQUIPMENT_SLOT_OFFHAND] < twoHandScore * 2)
        {
            gearScore[EQUIPMENT_SLOT_OFFHAND] = 0;  // off hand is ignored in calculations if 2h weapon has higher score
            --count;
            gearScore[EQUIPMENT_SLOT_MAINHAND] = twoHandScore;
        }

        for (uint8 i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
        {
            sum += gearScore[i];
        }

        if (count)
        {
            uint32 res = uint32(sum / count);
            return res;
        }

        return 0;
    }
    // topN != 0
    if (gearScore[EQUIPMENT_SLOT_MAINHAND] + gearScore[EQUIPMENT_SLOT_OFFHAND] < twoHandScore * 2)
    {
        gearScore[EQUIPMENT_SLOT_OFFHAND] = twoHandScore;
        gearScore[EQUIPMENT_SLOT_MAINHAND] = twoHandScore;
    }
    std::vector<uint32> topGearScore;
    for (uint8 i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
    {
        topGearScore.push_back(gearScore[i]);
    }
    std::sort(topGearScore.begin(), topGearScore.end(), [&](const uint32 lhs, const uint32 rhs) { return lhs > rhs; });
    uint32 sum = 0;
    for (uint32 i = 0; i < std::min((uint32)topGearScore.size(), topN); i++)
    {
        sum += topGearScore[i];
    }
    return sum / topN;
}

void PlayerbotAI::_fillGearScoreData(Player* player, Item* item, std::vector<uint32>* gearScore, uint32& twoHandScore,
                                     bool mixed)
{
    if (!item)
        return;

    ItemTemplate const* proto = item->GetTemplate();
    if (player->CanUseItem(proto) != EQUIP_ERR_OK)
        return;

    uint8 type = proto->InventoryType;
    uint32 level = mixed ? proto->ItemLevel * PlayerbotAI::GetItemScoreMultiplier(ItemQualities(proto->Quality))
                         : proto->ItemLevel;

    switch (type)
    {
        case INVTYPE_2HWEAPON:
            twoHandScore = std::max(twoHandScore, level);
            break;
        case INVTYPE_WEAPON:
        case INVTYPE_WEAPONMAINHAND:
            (*gearScore)[SLOT_MAIN_HAND] = std::max((*gearScore)[SLOT_MAIN_HAND], level);
            break;
        case INVTYPE_SHIELD:
        case INVTYPE_WEAPONOFFHAND:
            (*gearScore)[EQUIPMENT_SLOT_OFFHAND] = std::max((*gearScore)[EQUIPMENT_SLOT_OFFHAND], level);
            break;
        case INVTYPE_THROWN:
        case INVTYPE_RANGEDRIGHT:
        case INVTYPE_RANGED:
        case INVTYPE_QUIVER:
        case INVTYPE_RELIC:
            (*gearScore)[EQUIPMENT_SLOT_RANGED] = std::max((*gearScore)[EQUIPMENT_SLOT_RANGED], level);
            break;
        case INVTYPE_HEAD:
            (*gearScore)[EQUIPMENT_SLOT_HEAD] = std::max((*gearScore)[EQUIPMENT_SLOT_HEAD], level);
            break;
        case INVTYPE_NECK:
            (*gearScore)[EQUIPMENT_SLOT_NECK] = std::max((*gearScore)[EQUIPMENT_SLOT_NECK], level);
            break;
        case INVTYPE_SHOULDERS:
            (*gearScore)[EQUIPMENT_SLOT_SHOULDERS] = std::max((*gearScore)[EQUIPMENT_SLOT_SHOULDERS], level);
            break;
        case INVTYPE_BODY:  // Shouldn't be considered when calculating average ilevel
            (*gearScore)[EQUIPMENT_SLOT_BODY] = std::max((*gearScore)[EQUIPMENT_SLOT_BODY], level);
            break;
        case INVTYPE_CHEST:
            (*gearScore)[EQUIPMENT_SLOT_CHEST] = std::max((*gearScore)[EQUIPMENT_SLOT_CHEST], level);
            break;
        case INVTYPE_WAIST:
            (*gearScore)[EQUIPMENT_SLOT_WAIST] = std::max((*gearScore)[EQUIPMENT_SLOT_WAIST], level);
            break;
        case INVTYPE_LEGS:
            (*gearScore)[EQUIPMENT_SLOT_LEGS] = std::max((*gearScore)[EQUIPMENT_SLOT_LEGS], level);
            break;
        case INVTYPE_FEET:
            (*gearScore)[EQUIPMENT_SLOT_FEET] = std::max((*gearScore)[EQUIPMENT_SLOT_FEET], level);
            break;
        case INVTYPE_WRISTS:
            (*gearScore)[EQUIPMENT_SLOT_WRISTS] = std::max((*gearScore)[EQUIPMENT_SLOT_WRISTS], level);
            break;
        case INVTYPE_HANDS:
            (*gearScore)[EQUIPMENT_SLOT_HANDS] = std::max((*gearScore)[EQUIPMENT_SLOT_HANDS], level);
            break;
        // equipped gear score check uses both rings and trinkets for calculation, assume that for bags/banks it is the
        // same with keeping second highest score at second slot
        case INVTYPE_FINGER:
        {
            if ((*gearScore)[EQUIPMENT_SLOT_FINGER1] < level)
            {
                (*gearScore)[EQUIPMENT_SLOT_FINGER2] = (*gearScore)[EQUIPMENT_SLOT_FINGER1];
                (*gearScore)[EQUIPMENT_SLOT_FINGER1] = level;
            }
            else if ((*gearScore)[EQUIPMENT_SLOT_FINGER2] < level)
                (*gearScore)[EQUIPMENT_SLOT_FINGER2] = level;
            break;
        }
        case INVTYPE_TRINKET:
        {
            if ((*gearScore)[EQUIPMENT_SLOT_TRINKET1] < level)
            {
                (*gearScore)[EQUIPMENT_SLOT_TRINKET2] = (*gearScore)[EQUIPMENT_SLOT_TRINKET1];
                (*gearScore)[EQUIPMENT_SLOT_TRINKET1] = level;
            }
            else if ((*gearScore)[EQUIPMENT_SLOT_TRINKET2] < level)
                (*gearScore)[EQUIPMENT_SLOT_TRINKET2] = level;
            break;
        }
        case INVTYPE_CLOAK:
            (*gearScore)[EQUIPMENT_SLOT_BACK] = std::max((*gearScore)[EQUIPMENT_SLOT_BACK], level);
            break;
        default:
            break;
    }
}

std::string const PlayerbotAI::HandleRemoteCommand(std::string const command)
{
    if (command == "state")
    {
        switch (currentState)
        {
            case BOT_STATE_COMBAT:
                return "combat";
            case BOT_STATE_DEAD:
                return "dead";
            case BOT_STATE_NON_COMBAT:
                return "non-combat";
            default:
                return "unknown";
        }
    }
    else if (command == "position")
    {
        std::ostringstream out;
        out << bot->GetPositionX() << " " << bot->GetPositionY() << " " << bot->GetPositionZ() << " " << bot->GetMapId()
            << " " << bot->GetOrientation();

        if (AreaTableEntry const* zoneEntry = sAreaTableStore.LookupEntry(bot->GetZoneId()))
            out << " |" << zoneEntry->area_name[0] << "|";

        return out.str();
    }
    else if (command == "tpos")
    {
        Unit* target = *GetAiObjectContext()->GetValue<Unit*>("current target");
        if (!target)
        {
            return "";
        }

        std::ostringstream out;
        out << target->GetPositionX() << " " << target->GetPositionY() << " " << target->GetPositionZ() << " "
            << target->GetMapId() << " " << target->GetOrientation();
        return out.str();
    }
    else if (command == "movement")
    {
        LastMovement& data = *GetAiObjectContext()->GetValue<LastMovement&>("last movement");
        std::ostringstream out;
        out << data.lastMoveShort.GetPositionX() << " " << data.lastMoveShort.GetPositionY() << " "
            << data.lastMoveShort.GetPositionZ() << " " << data.lastMoveShort.GetMapId() << " "
            << data.lastMoveShort.GetOrientation();
        return out.str();
    }
    else if (command == "target")
    {
        Unit* target = *GetAiObjectContext()->GetValue<Unit*>("current target");
        if (!target)
        {
            return "";
        }

        return target->GetName();
    }
    else if (command == "hp")
    {
        uint32 pct = static_cast<uint32>(bot->GetHealthPct());
        std::ostringstream out;
        out << pct << "%";

        Unit* target = *GetAiObjectContext()->GetValue<Unit*>("current target");
        if (!target)
        {
            return out.str();
        }

        pct = static_cast<uint32>(target->GetHealthPct());
        out << " / " << pct << "%";
        return out.str();
    }
    else if (command == "strategy")
    {
        return currentEngine->ListStrategies();
    }
    else if (command == "action")
    {
        return currentEngine->GetLastAction();
    }
    else if (command == "values")
    {
        return GetAiObjectContext()->FormatValues();
    }
    else if (command == "travel")
    {
        std::ostringstream out;

        TravelTarget* target = GetAiObjectContext()->GetValue<TravelTarget*>("travel target")->Get();
        if (target->getDestination())
        {
            out << "Destination = " << target->getDestination()->getName();

            out << ": " << target->getDestination()->getTitle();

            out << " v: " << target->getDestination()->getVisitors();

            if (!(*target->getPosition() == WorldPosition()))
            {
                out << "(" << target->getPosition()->getAreaName() << ")";
                out << " distance: " << target->getPosition()->distance(bot) << "y";
                out << " v: " << target->getPosition()->getVisitors();
            }
        }

        out << " Status = ";

        if (target->getStatus() == TRAVEL_STATUS_NONE)
            out << " none";
        else if (target->getStatus() == TRAVEL_STATUS_PREPARE)
            out << " prepare";
        else if (target->getStatus() == TRAVEL_STATUS_TRAVEL)
            out << " travel";
        else if (target->getStatus() == TRAVEL_STATUS_WORK)
            out << " work";
        else if (target->getStatus() == TRAVEL_STATUS_COOLDOWN)
            out << " cooldown";
        else if (target->getStatus() == TRAVEL_STATUS_EXPIRED)
            out << " expired";

        if (target->getStatus() != TRAVEL_STATUS_EXPIRED)
            out << " Expire in " << (target->getTimeLeft() / 1000) << "s";

        out << " Retry " << target->getRetryCount(true) << "/" << target->getRetryCount(false);

        return out.str();
    }
    else if (command == "budget")
    {
        std::ostringstream out;

        AiObjectContext* context = GetAiObjectContext();

        out << "Current money: " << ChatHelper::formatMoney(bot->GetMoney()) << " free to use:"
            << ChatHelper::formatMoney(AI_VALUE2(uint32, "free money for", (uint32)NeedMoneyFor::anything)) << "\n";
        out << "Purpose | Available / Needed \n";

        for (uint32 i = 1; i < (uint32)NeedMoneyFor::anything; i++)
        {
            NeedMoneyFor needMoneyFor = NeedMoneyFor(i);

            switch (needMoneyFor)
            {
                case NeedMoneyFor::none:
                    out << "nothing";
                    break;
                case NeedMoneyFor::repair:
                    out << "repair";
                    break;
                case NeedMoneyFor::ammo:
                    out << "ammo";
                    break;
                case NeedMoneyFor::spells:
                    out << "spells";
                    break;
                case NeedMoneyFor::travel:
                    out << "travel";
                    break;
                case NeedMoneyFor::consumables:
                    out << "consumables";
                    break;
                case NeedMoneyFor::gear:
                    out << "gear";
                    break;
                case NeedMoneyFor::guild:
                    out << "guild";
                    break;
                default:
                    break;
            }

            out << " | " << ChatHelper::formatMoney(AI_VALUE2(uint32, "free money for", i)) << " / "
                << ChatHelper::formatMoney(AI_VALUE2(uint32, "money needed for", i)) << "\n";
        }

        return out.str();
    }

    std::ostringstream out;
    out << "invalid command: " << command;
    return out.str();
}

bool PlayerbotAI::HasSkill(SkillType skill) { return bot->HasSkill(skill) && bot->GetSkillValue(skill) > 0; }

float PlayerbotAI::GetRange(std::string const type)
{
    float val = 0;
    if (aiObjectContext)
        val = aiObjectContext->GetValue<float>("range", type)->Get();

    if (abs(val) >= 0.1f)
        return val;

    if (type == "spell")
        return sPlayerbotAIConfig.spellDistance;

    if (type == "shoot")
        return sPlayerbotAIConfig.shootDistance;

    if (type == "flee")
        return sPlayerbotAIConfig.fleeDistance;

    if (type == "heal")
        return sPlayerbotAIConfig.healDistance;

    if (type == "melee")
        return sPlayerbotAIConfig.meleeDistance;

    return 0;
}

void PlayerbotAI::Ping(float x, float y)
{
    WorldPacket data(MSG_MINIMAP_PING, (8 + 4 + 4));
    data << bot->GetGUID();
    data << x;
    data << y;

    if (bot->GetGroup())
    {
        bot->GetGroup()->BroadcastPacket(&data, true, -1, bot->GetGUID());
    }
    else
    {
        bot->GetSession()->SendPacket(&data);
    }
}

// Helper function to iterate through items in the inventory and bags
Item* PlayerbotAI::FindItemInInventory(std::function<bool(ItemTemplate const*)> checkItem) const
{
    // List out items in the main backpack
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
    {
        if (Item* const pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
        {
            ItemTemplate const* pItemProto = pItem->GetTemplate();
            if (pItemProto && bot->CanUseItem(pItemProto) == EQUIP_ERR_OK && checkItem(pItemProto))
                return pItem;
        }
    }

    // List out items in other removable backpacks
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
    {
        if (Bag const* const pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, bag))
        {
            for (uint8 slot = 0; slot < pBag->GetBagSize(); ++slot)
            {
                if (Item* const pItem = bot->GetItemByPos(bag, slot))
                {
                    ItemTemplate const* pItemProto = pItem->GetTemplate();
                    if (pItemProto && bot->CanUseItem(pItemProto) == EQUIP_ERR_OK && checkItem(pItemProto))
                        return pItem;
                }
            }
        }
    }

    return nullptr;
}

// Find Poison
Item* PlayerbotAI::FindPoison() const
{
    return FindItemInInventory([](ItemTemplate const* pItemProto) -> bool
                               { return pItemProto->Class == ITEM_CLASS_CONSUMABLE && pItemProto->SubClass == 6; });
}

// Find Ammo
Item* PlayerbotAI::FindAmmo() const
{
    // Get equipped ranged weapon
    if (Item* rangedWeapon = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED))
    {
        uint32 weaponSubClass = rangedWeapon->GetTemplate()->SubClass;
        uint32 requiredAmmoType = 0;

        // Determine the correct ammo type based on the weapon
        switch (weaponSubClass)
        {
            case ITEM_SUBCLASS_WEAPON_GUN:
                requiredAmmoType = ITEM_SUBCLASS_BULLET;
                break;
            case ITEM_SUBCLASS_WEAPON_BOW:
            case ITEM_SUBCLASS_WEAPON_CROSSBOW:
                requiredAmmoType = ITEM_SUBCLASS_ARROW;
                break;
            default:
                return nullptr;  // Not a ranged weapon that requires ammo
        }

        // Search inventory for the correct ammo type
        return FindItemInInventory(
            [requiredAmmoType](ItemTemplate const* pItemProto) -> bool
            { return pItemProto->Class == ITEM_CLASS_PROJECTILE && pItemProto->SubClass == requiredAmmoType; });
    }

    return nullptr;  // No ranged weapon equipped
}

// Find Consumable
Item* PlayerbotAI::FindConsumable(uint32 itemId) const
{
    return FindItemInInventory(
        [itemId](ItemTemplate const* pItemProto) -> bool
        {
            return (pItemProto->Class == ITEM_CLASS_CONSUMABLE || pItemProto->Class == ITEM_CLASS_TRADE_GOODS) &&
                   pItemProto->ItemId == itemId;
        });
}

// Find Bandage
Item* PlayerbotAI::FindBandage() const
{
    return FindItemInInventory(
        [](ItemTemplate const* pItemProto) -> bool
        { return pItemProto->Class == ITEM_CLASS_CONSUMABLE && pItemProto->SubClass == ITEM_SUBCLASS_BANDAGE; });
}

Item* PlayerbotAI::FindOpenableItem() const
{
    return FindItemInInventory(
        [this](ItemTemplate const* itemTemplate) -> bool
        {
            // A container with its own item script (CoA Adventurer's Satchel / Cache) is opened by using it:
            // opening it as a plain loot container bypasses the script (suspected cause of autosave crashes on a freed item).
            return itemTemplate->HasFlag(ITEM_FLAG_HAS_LOOT) && !itemTemplate->ScriptId &&
                   (itemTemplate->LockID == 0 || !this->bot->GetItemByEntry(itemTemplate->ItemId)->IsLocked());
        });
}

Item* PlayerbotAI::FindLockedItem() const
{
    return FindItemInInventory(
        [this](ItemTemplate const* itemTemplate) -> bool
        {
            if (!this->bot->HasSkill(SKILL_LOCKPICKING))  // Ensure bot has Lockpicking skill
                return false;

            if (itemTemplate->LockID == 0)  // Ensure the item is actually locked
                return false;

            Item* item = this->bot->GetItemByEntry(itemTemplate->ItemId);
            if (!item || !item->IsLocked())  // Ensure item instance is locked
                return false;

            // Check if bot has enough Lockpicking skill
            LockEntry const* lockInfo = sLockStore.LookupEntry(itemTemplate->LockID);
            if (!lockInfo)
                return false;

            for (uint8 j = 0; j < 8; ++j)
            {
                if (lockInfo->Type[j] == LOCK_KEY_SKILL)
                {
                    uint32 skillId = SkillByLockType(LockType(lockInfo->Index[j]));
                    if (skillId == SKILL_LOCKPICKING)
                    {
                        uint32 requiredSkill = lockInfo->Skill[j];
                        uint32 botSkill = this->bot->GetSkillValue(SKILL_LOCKPICKING);
                        return botSkill >= requiredSkill;
                    }
                }
            }

            return false;
        });
}

Item* PlayerbotAI::FindStoneFor(Item* weapon) const
{
    if (!weapon)
        return nullptr;

    ItemTemplate const* item_template = weapon->GetTemplate();
    if (!item_template)
        return nullptr;

    static const std::vector<uint32_t> uPrioritizedSharpStoneIds = {
        ADAMANTITE_SHARPENING_STONE, FEL_SHARPENING_STONE,   ELEMENTAL_SHARPENING_STONE, DENSE_SHARPENING_STONE,
        SOLID_SHARPENING_STONE,      HEAVY_SHARPENING_STONE, COARSE_SHARPENING_STONE,    ROUGH_SHARPENING_STONE};

    static const std::vector<uint32_t> uPrioritizedWeightStoneIds = {
        ADAMANTITE_WEIGHTSTONE, FEL_WEIGHTSTONE,    ELEMENTAL_SHARPENING_STONE, DENSE_WEIGHTSTONE, SOLID_WEIGHTSTONE,
        HEAVY_WEIGHTSTONE,      COARSE_WEIGHTSTONE, ROUGH_WEIGHTSTONE};

    Item* stone = nullptr;
    ItemTemplate const* pProto = weapon->GetTemplate();
    if (pProto && (pProto->SubClass == ITEM_SUBCLASS_WEAPON_SWORD || pProto->SubClass == ITEM_SUBCLASS_WEAPON_SWORD2 ||
                   pProto->SubClass == ITEM_SUBCLASS_WEAPON_AXE || pProto->SubClass == ITEM_SUBCLASS_WEAPON_AXE2 ||
                   pProto->SubClass == ITEM_SUBCLASS_WEAPON_DAGGER || pProto->SubClass == ITEM_SUBCLASS_WEAPON_POLEARM))
    {
        for (uint8 i = 0; i < std::size(uPrioritizedSharpStoneIds); ++i)
        {
            stone = FindConsumable(uPrioritizedSharpStoneIds[i]);
            if (stone)
            {
                return stone;
            }
        }
    }
    else if (pProto &&
             (pProto->SubClass == ITEM_SUBCLASS_WEAPON_MACE || pProto->SubClass == ITEM_SUBCLASS_WEAPON_MACE2 ||
              pProto->SubClass == ITEM_SUBCLASS_WEAPON_STAFF || pProto->SubClass == ITEM_SUBCLASS_WEAPON_FIST))
    {
        for (uint8 i = 0; i < std::size(uPrioritizedWeightStoneIds); ++i)
        {
            stone = FindConsumable(uPrioritizedWeightStoneIds[i]);
            if (stone)
            {
                return stone;
            }
        }
    }

    return stone;
}

Item* PlayerbotAI::FindOilFor(Item* weapon) const
{
    if (!weapon)
        return nullptr;

    ItemTemplate const* item_template = weapon->GetTemplate();
    if (!item_template)
        return nullptr;

    static const std::vector<uint32_t> uPrioritizedWizardOilIds = {
        BRILLIANT_WIZARD_OIL, SUPERIOR_WIZARD_OIL, WIZARD_OIL,      LESSER_WIZARD_OIL, MINOR_WIZARD_OIL,
        BRILLIANT_MANA_OIL,   SUPERIOR_MANA_OIL,   LESSER_MANA_OIL, MINOR_MANA_OIL};

    static const std::vector<uint32_t> uPrioritizedManaOilIds = {
        BRILLIANT_MANA_OIL,  SUPERIOR_MANA_OIL, LESSER_MANA_OIL,   MINOR_MANA_OIL,  BRILLIANT_WIZARD_OIL,
        SUPERIOR_WIZARD_OIL, WIZARD_OIL,        LESSER_WIZARD_OIL, MINOR_WIZARD_OIL};

    Item* oil = nullptr;
    int botClass = bot->getClass();
    int specTab = AiFactory::GetPlayerSpecTab(bot);

    std::vector<uint32_t> const* prioritizedOils = nullptr;
    switch (botClass)
    {
        case CLASS_PRIEST:
            prioritizedOils = (specTab == 2) ? &uPrioritizedWizardOilIds : &uPrioritizedManaOilIds;
            break;
        case CLASS_MAGE:
            prioritizedOils = &uPrioritizedWizardOilIds;
            break;
        case CLASS_DRUID:
            if (specTab == 0)  // Balance
                prioritizedOils = &uPrioritizedWizardOilIds;
            else if (specTab == 1)  // Feral
                prioritizedOils = nullptr;
            else  // Restoration (specTab == 2) or any other/unspecified spec
                prioritizedOils = &uPrioritizedManaOilIds;
            break;
        case CLASS_HUNTER:
            prioritizedOils = &uPrioritizedManaOilIds;
            break;
        case CLASS_PALADIN:
            if (specTab == 1)  // Protection
                prioritizedOils = &uPrioritizedWizardOilIds;
            else if (specTab == 2)  // Retribution
                prioritizedOils = nullptr;
            else  // Holy (specTab == 0) or any other/unspecified spec
                prioritizedOils = &uPrioritizedManaOilIds;
            break;
        default:
            prioritizedOils = &uPrioritizedManaOilIds;
            break;
    }

    if (prioritizedOils)
    {
        for (auto const& id : *prioritizedOils)
        {
            oil = FindConsumable(id);
            if (oil)
            {
                return oil;
            }
        }
    }

    return oil;
}

std::vector<Item*> PlayerbotAI::GetInventoryAndEquippedItems()
{
    std::vector<Item*> items;

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
            {
                if (Item* pItem = pBag->GetItemByPos(j))
                {
                    items.push_back(pItem);
                }
            }
        }
    }

    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            items.push_back(pItem);
        }
    }

    for (int i = KEYRING_SLOT_START; i < KEYRING_SLOT_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            items.push_back(pItem);
        }
    }

    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; slot++)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
        {
            items.push_back(pItem);
        }
    }

    return items;
}

std::vector<Item*> PlayerbotAI::GetInventoryItems()
{
    std::vector<Item*> items;

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
            {
                if (Item* pItem = pBag->GetItemByPos(j))
                {
                    items.push_back(pItem);
                }
            }
        }
    }

    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            items.push_back(pItem);
        }
    }

    for (int i = KEYRING_SLOT_START; i < KEYRING_SLOT_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            items.push_back(pItem);
        }
    }

    return items;
}

uint32 PlayerbotAI::GetInventoryItemsCountWithId(uint32 itemId)
{
    uint32 count = 0;

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
            {
                if (Item* pItem = pBag->GetItemByPos(j))
                {
                    if (pItem->GetTemplate()->ItemId == itemId)
                    {
                        count += pItem->GetCount();
                    }
                }
            }
        }
    }

    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (pItem->GetTemplate()->ItemId == itemId)
            {
                count += pItem->GetCount();
            }
        }
    }

    for (int i = KEYRING_SLOT_START; i < KEYRING_SLOT_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (pItem->GetTemplate()->ItemId == itemId)
            {
                count += pItem->GetCount();
            }
        }
    }

    return count;
}

bool PlayerbotAI::HasItemInInventory(uint32 itemId)
{
    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
            {
                if (Item* pItem = pBag->GetItemByPos(j))
                {
                    if (pItem->GetTemplate()->ItemId == itemId)
                    {
                        return true;
                    }
                }
            }
        }
    }

    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (pItem->GetTemplate()->ItemId == itemId)
            {
                return true;
            }
        }
    }

    for (int i = KEYRING_SLOT_START; i < KEYRING_SLOT_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (pItem->GetTemplate()->ItemId == itemId)
            {
                return true;
            }
        }
    }

    return false;
}

std::vector<std::pair<Quest const*, uint32>> PlayerbotAI::GetCurrentQuestsRequiringItemId(uint32 itemId)
{
    std::vector<std::pair<Quest const*, uint32>> result;

    if (!itemId)
    {
        return result;
    }

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
            continue;

        // QuestStatus status = bot->GetQuestStatus(questId);
        Quest const* quest = sObjectMgr->GetQuestTemplate(questId);
        for (uint8 i = 0; i < std::size(quest->RequiredItemId); ++i)
        {
            if (quest->RequiredItemId[i] == itemId)
            {
                result.push_back(std::pair(quest, quest->RequiredItemId[i]));
                break;
            }
        }
    }

    return result;
}

//  on self
void PlayerbotAI::ImbueItem(Item* item) { ImbueItem(item, TARGET_FLAG_NONE, ObjectGuid::Empty); }

//  item on unit
void PlayerbotAI::ImbueItem(Item* item, Unit* target)
{
    if (!IsValidUnit(target))
        return;

    ImbueItem(item, TARGET_FLAG_UNIT, target->GetGUID());
}

//  item on equipped item
void PlayerbotAI::ImbueItem(Item* item, uint8 targetInventorySlot)
{
    if (targetInventorySlot >= EQUIPMENT_SLOT_END)
        return;

    Item* const targetItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, targetInventorySlot);
    if (!targetItem)
        return;

    ImbueItem(item, TARGET_FLAG_ITEM, targetItem->GetGUID());
}

// generic item use method
void PlayerbotAI::ImbueItem(Item* item, uint32 targetFlag, ObjectGuid targetGUID)
{
    if (!item)
        return;

    uint32 glyphIndex = 0;
    uint8 castFlags = 0;
    uint8 bagIndex = item->GetBagSlot();
    uint8 slot = item->GetSlot();
    uint8 cast_count = 0;
    ObjectGuid item_guid = item->GetGUID();

    uint32 spellId = 0;
    for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
    {
        if (item->GetTemplate()->Spells[i].SpellId > 0)
        {
            spellId = item->GetTemplate()->Spells[i].SpellId;
            break;
        }
    }

    WorldPacket* packet = new WorldPacket(CMSG_USE_ITEM);
    *packet << bagIndex;
    *packet << slot;
    *packet << cast_count;
    *packet << spellId;
    *packet << item_guid;
    *packet << glyphIndex;
    *packet << castFlags;
    *packet << targetFlag;

    if (targetFlag & (TARGET_FLAG_UNIT | TARGET_FLAG_ITEM | TARGET_FLAG_GAMEOBJECT))
        *packet << targetGUID.WriteAsPacked();

    bot->GetSession()->QueuePacket(packet);
}

void PlayerbotAI::EnchantItemT(uint32 spellid, uint8 slot)
{
    Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
    if (!pItem || !pItem->IsInWorld() || !pItem->GetOwner() || !pItem->GetOwner()->IsInWorld() ||
        !pItem->GetOwner()->GetSession())
        return;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellid);
    if (!spellInfo)
        return;

    uint32 enchantid = spellInfo->Effects[0].MiscValue;
    if (!enchantid)
    {
        // LOG_ERROR("playerbots", "{}: Invalid enchantid ", enchantid, " report to devs", bot->GetName().c_str());
        return;
    }

    if (!((1 << pItem->GetTemplate()->SubClass) & spellInfo->EquippedItemSubClassMask) &&
        !((1 << pItem->GetTemplate()->InventoryType) & spellInfo->EquippedItemInventoryTypeMask))
    {
        // LOG_ERROR("playerbots", "{}: items could not be enchanted, wrong item type equipped",
        // bot->GetName().c_str());
        return;
    }

    CoaWorld::SetEnchant(bot, pItem, PERM_ENCHANTMENT_SLOT, enchantid, ObjectGuid::Empty, "bot");

    LOG_INFO("playerbots", "{}: items was enchanted successfully!", bot->GetName().c_str());
}

int32 PlayerbotAI::GetNearGroupMemberCount(float dis)
{
    int count = 1;  // yourself
    if (Group* group = bot->GetGroup())
    {
        for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
        {
            Player* member = gref->GetSource();
            if (member == bot)  // calculated
                continue;

            if (!member || !member->IsInWorld())
                continue;

            if (member->GetMapId() != bot->GetMapId())
                continue;

            if (member->GetExactDist(bot) > dis)
                continue;

            count++;
        }
    }
    return count;
}

bool PlayerbotAI::CanMove()
{
    // Most common checks: confused, stunned, fleeing, jumping, charging. All these
    // states are set when handling certain aura effects. We don't check against
    // UNIT_STATE_ROOT here, because this state is used by vehicles.
    if (bot->HasUnitState(UNIT_STATE_LOST_CONTROL))
        return false;

    // Death state (w/o spirit release) and Spirit of Redemption aura (priest)
    if ((bot->isDead() && !bot->HasPlayerFlag(PLAYER_FLAGS_GHOST)) || bot->HasSpiritOfRedemptionAura())
        return false;

    // Common CC effects, ordered by frequency: rooted > charmed > frozen > polymorphed.
    // NOTE: Can't find proper way to check if bot is rooted or charmed w/o additional
    // vehicle check -- when a passenger is added, they become rooted and charmed.
    if (!bot->GetVehicle() && (bot->IsRooted() || bot->IsCharmed()))
        return false;
    if (bot->isFrozen() || bot->IsPolymorphed())
        return false;

    // Check for the MM controlled slot types: feared, confused, fleeing, etc.
    if (bot->GetMotionMaster()->GetMotionSlotType(MOTION_SLOT_CONTROLLED) != NULL_MOTION_TYPE)
        return false;

    // Traveling state: taxi flight and being teleported (relatively rare)
    if (bot->IsInFlight() || bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == FLIGHT_MOTION_TYPE ||
        bot->IsBeingTeleported())
        return false;

    // Vehicle state: is in the vehicle and can control it (rare, content-specific)
    if ((bot->GetVehicle() && !IsInVehicle(true)))
        return false;

    return true;
}

bool PlayerbotAI::IsInRealGuild()
{
    if (!bot->GetGuildId())
        return false;

    return PlayerbotGuildMgr::instance().IsRealGuild(bot->GetGuildId());
}

void PlayerbotAI::QueueChatResponse(const ChatQueuedReply chatReply) { chatReplies.push_back(std::move(chatReply)); }

bool PlayerbotAI::EqualLowercaseName(std::string s1, std::string s2)
{
    if (s1.length() != s2.length())
    {
        return false;
    }
    for (std::string::size_type i = 0; i < s1.length(); i++)
    {
        if (tolower(s1[i]) != tolower(s2[i]))
        {
            return false;
        }
    }
    return true;
}

// A custom CanEquipItem (remove AutoUnequipOffhand in FindEquipSlot to prevent unequip on `item usage` calculation)
InventoryResult PlayerbotAI::CanEquipItem(uint8 slot, uint16& dest, Item* pItem, bool swap, bool not_loading) const
{
    dest = 0;
    if (pItem)
    {
        LOG_DEBUG("entities.player.items", "STORAGE: CanEquipItem slot = {}, item = {}, count = {}", slot,
                  pItem->GetEntry(), pItem->GetCount());
        ItemTemplate const* pProto = pItem->GetTemplate();
        if (pProto)
        {
            if (!sScriptMgr->OnPlayerCanEquipItem(bot, slot, dest, pItem, swap, not_loading))
                return EQUIP_ERR_CANT_DO_RIGHT_NOW;

            // item used
            if (pItem->m_lootGenerated)
                return EQUIP_ERR_ALREADY_LOOTED;

            if (pItem->IsBindedNotWith(bot))
                return EQUIP_ERR_DONT_OWN_THAT_ITEM;

            InventoryResult res = bot->CanTakeMoreSimilarItems(pItem);
            if (res != EQUIP_ERR_OK)
                return res;

            ScalingStatDistributionEntry const* ssd =
                pProto->ScalingStatDistribution
                    ? sScalingStatDistributionStore.LookupEntry(pProto->ScalingStatDistribution)
                    : 0;
            // check allowed level (extend range to upper values if MaxLevel more or equal max player level, this let GM
            // set high level with 1...max range items)
            if (ssd && ssd->MaxLevel < DEFAULT_MAX_LEVEL && ssd->MaxLevel < bot->GetLevel())
                return EQUIP_ERR_ITEM_CANT_BE_EQUIPPED;

            uint8 eslot = FindEquipSlot(pProto, slot, swap);
            if (eslot == NULL_SLOT)
                return EQUIP_ERR_ITEM_CANT_BE_EQUIPPED;

            // Xinef: dont allow to equip items on disarmed slot
            if (!bot->CanUseAttackType(bot->GetAttackBySlot(eslot)))
                return EQUIP_ERR_NOT_WHILE_DISARMED;

            res = bot->CanUseItem(pItem, not_loading);
            if (res != EQUIP_ERR_OK)
                return res;

            if (!swap && bot->GetItemByPos(INVENTORY_SLOT_BAG_0, eslot))
                return EQUIP_ERR_NO_EQUIPMENT_SLOT_AVAILABLE;

            // if we are swapping 2 equiped items, CanEquipUniqueItem check
            // should ignore the item we are trying to swap, and not the
            // destination item. CanEquipUniqueItem should ignore destination
            // item only when we are swapping weapon from bag
            uint8 ignore = uint8(NULL_SLOT);
            switch (eslot)
            {
                case EQUIPMENT_SLOT_MAINHAND:
                    ignore = EQUIPMENT_SLOT_OFFHAND;
                    break;
                case EQUIPMENT_SLOT_OFFHAND:
                    ignore = EQUIPMENT_SLOT_MAINHAND;
                    break;
                case EQUIPMENT_SLOT_FINGER1:
                    ignore = EQUIPMENT_SLOT_FINGER2;
                    break;
                case EQUIPMENT_SLOT_FINGER2:
                    ignore = EQUIPMENT_SLOT_FINGER1;
                    break;
                case EQUIPMENT_SLOT_TRINKET1:
                    ignore = EQUIPMENT_SLOT_TRINKET2;
                    break;
                case EQUIPMENT_SLOT_TRINKET2:
                    ignore = EQUIPMENT_SLOT_TRINKET1;
                    break;
            }

            if (ignore == uint8(NULL_SLOT) || pItem != bot->GetItemByPos(INVENTORY_SLOT_BAG_0, ignore))
                ignore = eslot;

            InventoryResult res2 = bot->CanEquipUniqueItem(pItem, swap ? ignore : uint8(NULL_SLOT));
            if (res2 != EQUIP_ERR_OK)
                return res2;

            // check unique-equipped special item classes
            if (pProto->Class == ITEM_CLASS_QUIVER)
                for (uint8 i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
                    if (Item* pBag = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
                        if (pBag != pItem)
                            if (ItemTemplate const* pBagProto = pBag->GetTemplate())
                                if (pBagProto->Class == pProto->Class && (!swap || pBag->GetSlot() != eslot))
                                    return (pBagProto->SubClass == ITEM_SUBCLASS_AMMO_POUCH)
                                               ? EQUIP_ERR_CAN_EQUIP_ONLY1_AMMOPOUCH
                                               : EQUIP_ERR_CAN_EQUIP_ONLY1_QUIVER;

            uint32 type = pProto->InventoryType;

            if (eslot == EQUIPMENT_SLOT_OFFHAND)
            {
                // Do not allow polearm to be equipped in the offhand (rare case for the only 1h polearm 41750)
                // xinef: same for fishing poles
                if (type == INVTYPE_WEAPON && (pProto->SubClass == ITEM_SUBCLASS_WEAPON_POLEARM ||
                                               pProto->SubClass == ITEM_SUBCLASS_WEAPON_FISHING_POLE))
                    return EQUIP_ERR_ITEM_DOESNT_GO_TO_SLOT;

                else if (type == INVTYPE_WEAPON || type == INVTYPE_WEAPONOFFHAND)
                {
                    if (!bot->CanDualWield())
                        return EQUIP_ERR_CANT_DUAL_WIELD;
                }
                else if (type == INVTYPE_2HWEAPON)
                {
                    if (!bot->CanDualWield() || !bot->CanTitanGrip())
                        return EQUIP_ERR_CANT_DUAL_WIELD;
                }

                if (bot->IsTwoHandUsed())
                    return EQUIP_ERR_CANT_EQUIP_WITH_TWOHANDED;
            }

            // equip two-hand weapon case (with possible unequip 2 items)
            if (type == INVTYPE_2HWEAPON)
            {
                if (eslot == EQUIPMENT_SLOT_OFFHAND)
                {
                    if (!bot->CanTitanGrip())
                        return EQUIP_ERR_ITEM_CANT_BE_EQUIPPED;
                }
                else if (eslot != EQUIPMENT_SLOT_MAINHAND)
                    return EQUIP_ERR_ITEM_CANT_BE_EQUIPPED;

                if (!bot->CanTitanGrip())
                {
                    // offhand item must can be stored in inventory for offhand item and it also must be unequipped
                    Item* offItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND);
                    ItemPosCountVec off_dest;
                    if (offItem && (!not_loading ||
                                    bot->CanUnequipItem(uint16(INVENTORY_SLOT_BAG_0) << 8 | EQUIPMENT_SLOT_OFFHAND,
                                                        false) != EQUIP_ERR_OK ||
                                    bot->CanStoreItem(NULL_BAG, NULL_SLOT, off_dest, offItem, false) != EQUIP_ERR_OK))
                        return swap ? EQUIP_ERR_ITEMS_CANT_BE_SWAPPED : EQUIP_ERR_INVENTORY_FULL;
                }
            }
            dest = ((INVENTORY_SLOT_BAG_0 << 8) | eslot);
            return EQUIP_ERR_OK;
        }
    }

    return !swap ? EQUIP_ERR_ITEM_NOT_FOUND : EQUIP_ERR_ITEMS_CANT_BE_SWAPPED;
}

uint8 PlayerbotAI::FindEquipSlot(ItemTemplate const* proto, uint32 slot, bool swap) const
{
    uint8 slots[4];
    slots[0] = NULL_SLOT;
    slots[1] = NULL_SLOT;
    slots[2] = NULL_SLOT;
    slots[3] = NULL_SLOT;
    switch (proto->InventoryType)
    {
        case INVTYPE_HEAD:
            slots[0] = EQUIPMENT_SLOT_HEAD;
            break;
        case INVTYPE_NECK:
            slots[0] = EQUIPMENT_SLOT_NECK;
            break;
        case INVTYPE_SHOULDERS:
            slots[0] = EQUIPMENT_SLOT_SHOULDERS;
            break;
        case INVTYPE_BODY:
            slots[0] = EQUIPMENT_SLOT_BODY;
            break;
        case INVTYPE_CHEST:
        case INVTYPE_ROBE:
            slots[0] = EQUIPMENT_SLOT_CHEST;
            break;
        case INVTYPE_WAIST:
            slots[0] = EQUIPMENT_SLOT_WAIST;
            break;
        case INVTYPE_LEGS:
            slots[0] = EQUIPMENT_SLOT_LEGS;
            break;
        case INVTYPE_FEET:
            slots[0] = EQUIPMENT_SLOT_FEET;
            break;
        case INVTYPE_WRISTS:
            slots[0] = EQUIPMENT_SLOT_WRISTS;
            break;
        case INVTYPE_HANDS:
            slots[0] = EQUIPMENT_SLOT_HANDS;
            break;
        case INVTYPE_FINGER:
            slots[0] = EQUIPMENT_SLOT_FINGER1;
            slots[1] = EQUIPMENT_SLOT_FINGER2;
            break;
        case INVTYPE_TRINKET:
            slots[0] = EQUIPMENT_SLOT_TRINKET1;
            slots[1] = EQUIPMENT_SLOT_TRINKET2;
            break;
        case INVTYPE_CLOAK:
            slots[0] = EQUIPMENT_SLOT_BACK;
            break;
        case INVTYPE_WEAPON:
        {
            slots[0] = EQUIPMENT_SLOT_MAINHAND;

            // suggest offhand slot only if know dual wielding
            // (this will be replace mainhand weapon at auto equip instead unwonted "you don't known dual wielding" ...
            if (bot->CanDualWield())
                slots[1] = EQUIPMENT_SLOT_OFFHAND;
            break;
        }
        case INVTYPE_SHIELD:
        case INVTYPE_WEAPONOFFHAND:
        case INVTYPE_HOLDABLE:
            slots[0] = EQUIPMENT_SLOT_OFFHAND;
            break;
        case INVTYPE_RANGED:
        case INVTYPE_RANGEDRIGHT:
        case INVTYPE_THROWN:
            slots[0] = EQUIPMENT_SLOT_RANGED;
            break;
        case INVTYPE_2HWEAPON:
            slots[0] = EQUIPMENT_SLOT_MAINHAND;
            if (Item* mhWeapon = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND))
            {
                if (ItemTemplate const* mhWeaponProto = mhWeapon->GetTemplate())
                {
                    if (mhWeaponProto->SubClass == ITEM_SUBCLASS_WEAPON_POLEARM ||
                        mhWeaponProto->SubClass == ITEM_SUBCLASS_WEAPON_STAFF)
                    {
                        bot->AutoUnequipOffhandIfNeed(true);
                        break;
                    }
                }
            }

            if (bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND))
            {
                if (proto->SubClass == ITEM_SUBCLASS_WEAPON_POLEARM || proto->SubClass == ITEM_SUBCLASS_WEAPON_STAFF)
                {
                    break;
                }
            }
            if (bot->CanDualWield() && bot->CanTitanGrip() && proto->SubClass != ITEM_SUBCLASS_WEAPON_POLEARM &&
                proto->SubClass != ITEM_SUBCLASS_WEAPON_STAFF && proto->SubClass != ITEM_SUBCLASS_WEAPON_FISHING_POLE)
                slots[1] = EQUIPMENT_SLOT_OFFHAND;
            break;
        case INVTYPE_TABARD:
            slots[0] = EQUIPMENT_SLOT_TABARD;
            break;
        case INVTYPE_WEAPONMAINHAND:
            slots[0] = EQUIPMENT_SLOT_MAINHAND;
            break;
        case INVTYPE_BAG:
            slots[0] = INVENTORY_SLOT_BAG_START + 0;
            slots[1] = INVENTORY_SLOT_BAG_START + 1;
            slots[2] = INVENTORY_SLOT_BAG_START + 2;
            slots[3] = INVENTORY_SLOT_BAG_START + 3;
            break;
        case INVTYPE_RELIC:
        {
            switch (proto->SubClass)
            {
                case ITEM_SUBCLASS_ARMOR_LIBRAM:
                    if (bot->IsClass(CLASS_PALADIN, CLASS_CONTEXT_EQUIP_RELIC))
                        slots[0] = EQUIPMENT_SLOT_RANGED;
                    break;
                case ITEM_SUBCLASS_ARMOR_IDOL:
                    if (bot->IsClass(CLASS_DRUID, CLASS_CONTEXT_EQUIP_RELIC))
                        slots[0] = EQUIPMENT_SLOT_RANGED;
                    break;
                case ITEM_SUBCLASS_ARMOR_TOTEM:
                    if (bot->IsClass(CLASS_SHAMAN, CLASS_CONTEXT_EQUIP_RELIC))
                        slots[0] = EQUIPMENT_SLOT_RANGED;
                    break;
                case ITEM_SUBCLASS_ARMOR_MISC:
                    if (bot->IsClass(CLASS_WARLOCK, CLASS_CONTEXT_EQUIP_RELIC))
                        slots[0] = EQUIPMENT_SLOT_RANGED;
                    break;
                case ITEM_SUBCLASS_ARMOR_SIGIL:
                    if (bot->IsClass(CLASS_DEATH_KNIGHT, CLASS_CONTEXT_EQUIP_RELIC))
                        slots[0] = EQUIPMENT_SLOT_RANGED;
                    break;
            }
            break;
        }
        default:
            return NULL_SLOT;
    }

    if (slot != NULL_SLOT)
    {
        if (swap || !bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            for (uint8 i = 0; i < 4; ++i)
                if (slots[i] == slot)
                    return slot;
    }
    else
    {
        // search free slot at first
        for (uint8 i = 0; i < 4; ++i)
            if (slots[i] != NULL_SLOT && !bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slots[i]))
                // in case 2hand equipped weapon (without titan grip) offhand slot empty but not free
                if (slots[i] != EQUIPMENT_SLOT_OFFHAND || !bot->IsTwoHandUsed())
                    return slots[i];

        // if not found free and can swap return first appropriate from used
        for (uint8 i = 0; i < 4; ++i)
            if (slots[i] != NULL_SLOT && swap)
                return slots[i];
    }

    // no free position
    return NULL_SLOT;
}

bool PlayerbotAI::IsSafe(Player* player)
{
    return player && player->GetMapId() == bot->GetMapId() && player->GetInstanceId() == bot->GetInstanceId() &&
           !player->IsBeingTeleported();
}
bool PlayerbotAI::IsSafe(WorldObject* obj)
{
    return obj && obj->GetMapId() == bot->GetMapId() && obj->GetInstanceId() == bot->GetInstanceId() &&
           (!obj->IsPlayer() || !((Player*)obj)->IsBeingTeleported());
}
ChatChannelSource PlayerbotAI::GetChatChannelSource(Player* bot, uint32 type, std::string channelName)
{
    if (type == CHAT_MSG_CHANNEL)
    {
        if (channelName == "World")
            return ChatChannelSource::SRC_WORLD;
        else
        {
            ChannelMgr* cMgr = ChannelMgr::forTeam(bot->GetTeamId());
            if (!cMgr)
            {
                return ChatChannelSource::SRC_UNDEFINED;
            }

            Channel const* channel = cMgr->GetChannel(channelName, bot);
            if (channel)
            {
                switch (channel->GetChannelId())
                {
                    case ChatChannelId::GENERAL:
                    {
                        return ChatChannelSource::SRC_GENERAL;
                    }
                    case ChatChannelId::TRADE:
                    {
                        return ChatChannelSource::SRC_TRADE;
                    }
                    case ChatChannelId::LOCAL_DEFENSE:
                    {
                        return ChatChannelSource::SRC_LOCAL_DEFENSE;
                    }
                    case ChatChannelId::WORLD_DEFENSE:
                    {
                        return ChatChannelSource::SRC_WORLD_DEFENSE;
                    }
                    case ChatChannelId::LOOKING_FOR_GROUP:
                    {
                        return ChatChannelSource::SRC_LOOKING_FOR_GROUP;
                    }
                    case ChatChannelId::GUILD_RECRUITMENT:
                    {
                        return ChatChannelSource::SRC_GUILD_RECRUITMENT;
                    }
                    default:
                    {
                        return ChatChannelSource::SRC_UNDEFINED;
                    }
                }
            }
        }
    }
    else
    {
        switch (type)
        {
            case CHAT_MSG_WHISPER:
            {
                return ChatChannelSource::SRC_WHISPER;
            }
            case CHAT_MSG_SAY:
            {
                return ChatChannelSource::SRC_SAY;
            }
            case CHAT_MSG_YELL:
            {
                return ChatChannelSource::SRC_YELL;
            }
            case CHAT_MSG_GUILD:
            {
                return ChatChannelSource::SRC_GUILD;
            }
            case CHAT_MSG_PARTY:
            {
                return ChatChannelSource::SRC_PARTY;
            }
            case CHAT_MSG_RAID:
            {
                return ChatChannelSource::SRC_RAID;
            }
            case CHAT_MSG_EMOTE:
            {
                return ChatChannelSource::SRC_EMOTE;
            }
            case CHAT_MSG_TEXT_EMOTE:
            {
                return ChatChannelSource::SRC_TEXT_EMOTE;
            }
            default:
            {
                return ChatChannelSource::SRC_UNDEFINED;
            }
        }
    }
    return ChatChannelSource::SRC_UNDEFINED;
}

bool PlayerbotAI::StarterLevelDistanceCheck(Player* player, WorldLocation const& loc, bool fromStartUp)
{
    if (player->GetLevel() > 16)
        return true;

    float dis = 0.0f;
    if (fromStartUp)
    {
        PlayerInfo const* pInfo = RandomBotLevelMgr::AssignedStart(player->GetGUID().GetCounter());
        if (!pInfo)
            pInfo = sObjectMgr->GetPlayerInfo(player->getRace(true), player->getClass());
        if (!pInfo)
            return true;
        if (loc.GetMapId() != pInfo->mapId)
            return false;
        dis = loc.GetExactDist(pInfo->positionX, pInfo->positionY, pInfo->positionZ);
    }
    else
    {
        if (loc.GetMapId() != player->GetMapId())
            return false;
        dis = loc.GetExactDist(player);
    }

    float bound = 10000.0f;
    if (player->GetLevel() <= 4)
        bound = 500.0f;
    else if (player->GetLevel() <= 10)
        bound = 2500.0f;

    return dis <= bound;
}

std::vector<Quest const*> PlayerbotAI::GetAllCurrentQuests()
{
    std::vector<Quest const*> result;

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
        {
            continue;
        }

        result.push_back(sObjectMgr->GetQuestTemplate(questId));
    }

    return result;
}

std::vector<Quest const*> PlayerbotAI::GetCurrentIncompleteQuests()
{
    std::vector<Quest const*> result;

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
        {
            continue;
        }

        QuestStatus status = bot->GetQuestStatus(questId);
        if (status == QUEST_STATUS_INCOMPLETE || status == QUEST_STATUS_NONE)
        {
            result.push_back(sObjectMgr->GetQuestTemplate(questId));
        }
    }

    return result;
}

std::set<uint32> PlayerbotAI::GetAllCurrentQuestIds()
{
    std::set<uint32> result;

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
        {
            continue;
        }

        result.insert(questId);
    }

    return result;
}

std::set<uint32> PlayerbotAI::GetCurrentIncompleteQuestIds()
{
    std::set<uint32> result;

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
        {
            continue;
        }

        QuestStatus status = bot->GetQuestStatus(questId);
        if (status == QUEST_STATUS_INCOMPLETE || status == QUEST_STATUS_NONE)
        {
            result.insert(questId);
        }
    }

    return result;
}

uint32 PlayerbotAI::GetReactDelay()
{
    uint32 base = sPlayerbotAIConfig.reactDelay;  // Default 100(ms)

    // If dynamic react delay is disabled, use a static calculation
    if (!sPlayerbotAIConfig.dynamicReactDelay)
    {
        if (HasGameClientMaster())
            return base;

        bool inBG = bot->InBattleground() || bot->InArena();

        if (sPlayerbotAIConfig.fastReactInBG && inBG)
            return base;

        bool inCombat = bot->IsInCombat();

        if (!inCombat)
            return base * 10;

        else if (inCombat)
            return static_cast<uint32>(base * 2.5f);

        return base;
    }

    // Dynamic react delay calculation:

    if (HasGameClientMaster())
        return base;

    bool inBG = bot->InBattleground() || bot->InArena();

    if (inBG)
    {
        if (bot->IsInCombat() || currentState == BOT_STATE_COMBAT)
        {
            return static_cast<uint32>(base * (sPlayerbotAIConfig.fastReactInBG ? 2.5f : 5.0f));
        }
        else
        {
            return static_cast<uint32>(base * (sPlayerbotAIConfig.fastReactInBG ? 1.0f : 10.0f));
        }
    }

    // When in combat, return 5 times the base
    if (bot->IsInCombat() || currentState == BOT_STATE_COMBAT)
        return base * 5;

    // When not resting, return 10-30 times the base
    if (!bot->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_RESTING))
        return base * urand(10, 30);

    // In other cases, return 20-200 times the base
    return base * urand(20, 200);
}

void PlayerbotAI::PetFollow()
{
    Pet* pet = bot->GetPet();
    if (!pet)
        return;
    pet->AttackStop();
    pet->CastStop();
    pet->ClearInPetCombat();
    pet->GetMotionMaster()->MoveFollow(bot, PET_FOLLOW_DIST, pet->GetFollowAngle());
    if (pet->ToPet())
        pet->ToPet()->ClearCastWhenWillAvailable();
    CharmInfo* charmInfo = pet->GetCharmInfo();
    if (!charmInfo)
        return;
    charmInfo->SetCommandState(COMMAND_FOLLOW);

    charmInfo->SetIsCommandAttack(false);
    charmInfo->SetIsAtStay(false);
    charmInfo->SetIsReturning(true);
    charmInfo->SetIsCommandFollow(true);
    charmInfo->SetIsFollowing(false);
    charmInfo->RemoveStayPosition();
    charmInfo->SetForcedSpell(0);
    charmInfo->SetForcedTargetGUID();
}

float PlayerbotAI::GetItemScoreMultiplier(ItemQualities quality)
{
    switch (quality)
    {
        // each quality increase 1.1x
        case ITEM_QUALITY_POOR:
            return 1.0f;
            break;
        case ITEM_QUALITY_NORMAL:
            return 1.1f;
            break;
        case ITEM_QUALITY_UNCOMMON:
            return 1.21f;
            break;
        case ITEM_QUALITY_RARE:
            return 1.331f;
            break;
        case ITEM_QUALITY_EPIC:
            return 1.4641f;
            break;
        case ITEM_QUALITY_LEGENDARY:
            return 1.61051f;
            break;
        default:
            break;
    }
    return 1.0f;
}

bool PlayerbotAI::IsHealingSpell(uint32 spellFamilyName, flag96 spellFamilyFlags)
{
    if (!spellFamilyName)
        return false;
    flag96 healingFlags;
    switch (spellFamilyName)
    {
        case SPELLFAMILY_DRUID:
        {
            uint32 healingFlagsA = 0x10 | 0x40 | 0x20 | 0x80;  // rejuvenation | regrowth | healing touch | tranquility
            uint32 healingFlagsB = 0x4000000 | 0x2000000 | 0x2 | 0x10;  // wild growth | nourish | swiftmend | lifebloom
            uint32 healingFlagsC = 0x0;
            healingFlags = {healingFlagsA, healingFlagsB, healingFlagsC};
            break;
        }
        case SPELLFAMILY_PALADIN:
        {
            uint32 healingFlagsA = 0x80000000 | 0x40000000 | 0x8000 |
                                   0x80000;  // holy light | flash of light | lay on hands | judgement of light
            uint32 healingFlagsB = 0x10000;  // holy shock
            uint32 healingFlagsC = 0x0;
            healingFlags = {healingFlagsA, healingFlagsB, healingFlagsC};
            break;
        }
        case SPELLFAMILY_SHAMAN:
        {
            uint32 healingFlagsA = 0x80 | 0x40 | 0x100;  // lesser healing wave | healing wave | chain heal
            uint32 healingFlagsB = 0x400;                // earth shield
            uint32 healingFlagsC = 0x10;                 // riptide
            healingFlags = {healingFlagsA, healingFlagsB, healingFlagsC};
            break;
        }
        case SPELLFAMILY_PRIEST:
        {
            uint32 healingFlagsA = 0x40 | 0x200 | 0x40000 | 0x1000 | 0x800 | 0x400 |
                                   0x10000000;  // renew | prayer of healing | lesser heal | greater heal | flash heal |
                                                // heal | circle of healing
            uint32 healingFlagsB = 0x800000 | 0x20 | 0x4;  // penance | prayer of mending | binding heal
            uint32 healingFlagsC = 0x0;
            healingFlags = {healingFlagsA, healingFlagsB, healingFlagsC};
            break;
        }
        default:
            break;
    }
    return spellFamilyFlags & healingFlags;
}

SpellFamilyNames PlayerbotAI::Class2SpellFamilyName(uint8 cls)
{
    switch (cls)
    {
        case CLASS_WARRIOR:
            return SPELLFAMILY_WARRIOR;
        case CLASS_PALADIN:
            return SPELLFAMILY_PALADIN;
        case CLASS_HUNTER:
            return SPELLFAMILY_HUNTER;
        case CLASS_ROGUE:
            return SPELLFAMILY_ROGUE;
        case CLASS_PRIEST:
            return SPELLFAMILY_PRIEST;
        case CLASS_DEATH_KNIGHT:
            return SPELLFAMILY_DEATHKNIGHT;
        case CLASS_SHAMAN:
            return SPELLFAMILY_SHAMAN;
        case CLASS_MAGE:
            return SPELLFAMILY_MAGE;
        case CLASS_WARLOCK:
            return SPELLFAMILY_WARLOCK;
        case CLASS_DRUID:
            return SPELLFAMILY_DRUID;
        default:
            break;
    }
    return SPELLFAMILY_GENERIC;
}

void PlayerbotAI::AddTimedEvent(std::function<void()> callback, uint32 delayMs)
{
    class LambdaEvent final : public BasicEvent
    {
        std::function<void()> _cb;

    public:
        explicit LambdaEvent(std::function<void()> cb) : _cb(std::move(cb)) {}
        bool Execute(uint64 /*execTime*/, uint32 /*diff*/) override
        {
            _cb();
            return true;  // remove after execution
        }
    };

    // Every Player already owns an EventMap called m_Events
    bot->m_Events.AddEvent(new LambdaEvent(std::move(callback)), bot->m_Events.CalculateTime(delayMs));
}

void PlayerbotAI::EvaluateHealerDpsStrategy()
{
    if (!IsHeal(bot, true))
        return;

    if (sPlayerbotAIConfig.IsRestrictedHealerDPSMap(bot->GetMapId()))
        ChangeStrategy("-healer dps", BOT_STATE_COMBAT);
    else
        ChangeStrategy("+healer dps", BOT_STATE_COMBAT);
}
