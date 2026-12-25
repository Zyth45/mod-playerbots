/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaLive.h"
#include "CoaBotMute.h"
#include "CoaDungeonBags.h"
#include "CoaFishingGear.h"
#include "CoaQuickAsk.h"
#include "CoaNecroMinions.h"
#include "CoaPetRevive.h"
#include "CoaQuestTriggers.h"

#include "CoaSafeMove.h"
#include "AuctionHouseMgr.h"
#include "Bag.h"
#include "CellImpl.h"
#include "Channel.h"
#include "ChannelMgr.h"
#include "ChatHelper.h"
#include "Chat.h"
#include "AttackAction.h"
#include "CoaFreshStartRules.h"
#include "CoaCatchUp.h"
#include "CoaImmersionRules.h"
#include "CoaCleanWorld.h"
#include "CoaLiveRules.h"
#include "CoaLiveMind.h"
#include "CoaLiveMindRules.h"
#include "CoaMindCrowd.h"
#include "CoaMindChannelRules.h"
#include "CoaMindRules.h"
#include "ChatTriggerContext.h"
#include "CoaGroupEmoteRules.h"
#include "CoaChanAskRules.h"
#include "CoaGreetReplyRules.h"
#include "CoaDungeonChatRules.h"
#include "CoaPlayerReplyRules.h"
#include "CoaWhisperTalkRules.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "GroupScript.h"
#include "CoaWorldGuildRules.h"
#include "CoaGearScore.h"
#include "CoaChatRules.h"
#include "GameObject.h"
#include "LootObjectStack.h"
#include "CoaSheathRules.h"
#include "Chat.h"
#include "ChatCommand.h"
#include "CoaSoul.h"
#include "StringFormat.h"
#include "CoaPet.h"
#include "CoaWorldFile.h"
#include "FishingAction.h"
#include "NewRpgInfo.h"
#include "CoaSocial.h"
#include "CoaSocialRules.h"
#include "SpellAuras.h"
#include "CoaSessionRules.h"
#include "Timer.h"
#include "CoaMarketPrices.h"
#include "Creature.h"
#include "DBCStores.h"
#include "CoaDbCheck.h"
#include "CoaSellable.h"
#include "CoaSurnameRules.h"
#include "CharacterCache.h"
#include "ChatCommand.h"
#include "PlayerbotFactory.h"
#include "CoaSoulAddonRules.h"
#include "CoaSpecialization.h"
#include "AscensionSpecialization.h"
#include "DatabaseEnv.h"
#include "EmoteAction.h"
#include "GameTime.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Group.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "LFGMgr.h"
#include "Mail.h"
#include "Log.h"
#include "MapMgr.h"
#include "ObjectMgr.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "PlayerbotTextMgr.h"
#include "Playerbots.h"
#include "RandomPlayerbotMgr.h"
#include "ScriptMgr.h"
#include "Util.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <atomic>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <list>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <tuple>
#include <unordered_set>
#include <vector>

// CoaMindCrowd::ChatOf reads the core's chat types by value.
static_assert(CHAT_MSG_RAID == 3 && CHAT_MSG_RAID_LEADER == 39 && CHAT_MSG_RAID_WARNING == 40 &&
                  CHAT_MSG_BATTLEGROUND == 44 && CHAT_MSG_BATTLEGROUND_LEADER == 45,
              "CoaMindCrowd::ChatOf: the chat types changed");

using namespace CoaLive;

// IA MIND+ (L2/L4): defined in namespace CoaLive below, called from the scripts of the anonymous namespace.
namespace CoaLive
{
bool HearMindLine(Player* player, std::string const& msg, Group* group, uint32 chatType);
// A real player's guild line (AiPlayerbot.CoaMind.Guild, 3.5; world thread): the bot it names alone, else one or two
// free bots of the guild online (CoaMindCrowd::GuildReplies) answer it in guild chat, with the model, else the bank.
void HearGuildLine(Player* player, std::string const& msg);
void CrowdTick();
bool DoOrder(Player* bot, Player* player, std::string const& normalized, bool question);
CoaMindChannel::Outcome ChannelMind(Player* player, std::string const& channelName, std::string const& msg,
                                    bool question, std::vector<Player*> const& hearers);
void GreetPassings();
void GiveMindEvents();
}  // namespace CoaLive

namespace
{
constexpr uint32 SCAN_MS = 5000;        // how often a bot looks around
constexpr float HEAR_RANGE = 30.0f;      // a real player this close hears the bot's /say
constexpr uint32 GREET_PLAYER_CD_S = 3600;  // a bot greets the same player once an hour
constexpr uint32 RECALL_PLAYER_CD_S = 6 * 3600;  // and recalls a moment lived together every 6 hours at most
constexpr size_t QUEUE_MAX = 4096;

std::mutex liveLock;
// The whisper talks of the random bots with real players (CoaWhisperTalk), by bot and player; under liveLock.
std::unordered_map<uint64, CoaWhisperTalk::Pair> whisperTalks;

// The zones where a real player is, refreshed by the world thread every second: a bot's look (about every 5 s)
// stops at once in any other zone, so 2 000 bots cost a set lookup each, not a grid search.
std::shared_ptr<std::unordered_set<uint32> const> peopledZones = std::make_shared<std::unordered_set<uint32>>();
uint64 nextZonesRefresh = 0;

bool ZonePeopled(uint32 zoneId)
{
    std::shared_ptr<std::unordered_set<uint32> const> zones;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        zones = peopledZones;
    }
    return zones->count(zoneId) != 0;
}

void RefreshPeopledZones(uint64 nowMs)
{
    if (nowMs < nextZonesRefresh)
        return;
    nextZonesRefresh = nowMs + 1000;
    auto zones = std::make_shared<std::unordered_set<uint32>>();
    {
        std::shared_lock<std::shared_mutex> playersLock(*HashMapHolder<Player>::GetLock());
        for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
            if (player && player->IsInWorld() && IsRealPlayer(player))
                zones->insert(player->GetZoneId());
    }
    std::lock_guard<std::mutex> guard(liveLock);
    peopledZones = std::move(zones);
}

struct Pending
{
    uint64 dueMs = 0;
    ObjectGuid bot;
    ObjectGuid subject;  // the player the bot reacts to (emote target, whisper, invite)
    uint8 channel = CH_NEAR;
    uint32 emote = 0;
    std::string text;
    bool invite = false;
    ObjectGuid codItem;  // an item of the bot's bags mailed to the subject, cash on delivery
    uint32 cod = 0;
    std::string sayChannel;  // said in this public channel (its name) instead of the line's channel
    bool asked = false;      // an answer the player asked for (ReactOptions::asked)
    bool mind = false;       // an IA MIND+ answer: said on its channel even with the chat off
    uint64 answers = 0;      // IA MIND+: the number of the player's line it answers (CoaLiveMindRules::LineOrder)
    uint8 groupChat = 0;     // CH_PARTY: CoaMindCrowd::Chat, the player's chat (raid, battleground: the whole group)
};

// A Trade announce that a real player may answer (spec: never an announce that leads nowhere).
struct Offer
{
    bool wts = true;
    ObjectGuid item;      // WTS: the very item of the bot's bags
    uint32 itemId = 0;
    uint32 price = 0;     // the price said, for the whole stack
    uint64 expiresMs = 0;
    std::map<ObjectGuid, PriceSaid> told;  // the players it whispers its price to: a lone "ok" of theirs is then a yes
};
constexpr uint64 OFFER_MS = 15 * MINUTE * IN_MILLISECONDS;
std::unordered_map<uint64, Offer> offers;

// The offer is answered: the bot does not deal twice.
void ForgetOffer(Player* bot)
{
    std::lock_guard<std::mutex> guard(liveLock);
    offers.erase(bot->GetGUID().GetRawValue());
}

std::shared_ptr<Bank const> bank;
Pacer pacer;
std::unordered_map<uint64, Ring> botRings;
std::unordered_map<std::string, Ring> channelRings;
std::vector<Pending> liveQueue;

Rng const rng{[](uint32_t lo, uint32_t hi) { return urand(lo, hi); }};

bool Enabled() { return sPlayerbotAIConfig.coaLiveEnable; }

bool IsRandom(Player* bot) { return bot && sRandomPlayerbotMgr.IsRandomBot(bot); }

uint8 BotLocale()
{
    // -1: English (3.4.2, the user, 02/12: "par default = english et apres les gens peuvent swap").
    int32 const forced = sPlayerbotAIConfig.botTextLocale;
    return static_cast<uint8>(forced >= 0 && forced < TOTAL_LOCALES ? forced : LOCALE_enUS);
}

// "Tirage par bot" of the typing speed: the same for a bot at every line.
uint32 MsPerChar(Player* bot)
{
    uint32 const lo = sPlayerbotAIConfig.coaLiveTypingMsPerCharMin;
    uint32 const hi = std::max(lo, sPlayerbotAIConfig.coaLiveTypingMsPerCharMax);
    return lo + static_cast<uint32>(bot->GetGUID().GetCounter() * 2654435761u % (hi - lo + 1));
}

std::string AreaName(uint32 areaId, uint8 locale)
{
    AreaTableEntry const* area = sAreaTableStore.LookupEntry(areaId);
    if (!area)
        return "";
    char const* name = area->area_name[locale];
    if (!name || !*name)
        name = area->area_name[LOCALE_enUS];
    return name ? name : "";
}

bool InCapital(Player* bot)
{
    AreaTableEntry const* zone = sAreaTableStore.LookupEntry(bot->GetZoneId());
    return zone && (zone->flags & AREA_FLAG_CAPITAL);
}

std::list<Player*> RealPlayersNear(Player* bot, float range)
{
    std::list<Player*> players;
    Acore::AnyPlayerInObjectRangeCheck check(bot, range, true, true);
    Acore::PlayerListSearcher<Acore::AnyPlayerInObjectRangeCheck> searcher(bot, players, check);
    Cell::VisitObjects(bot, searcher, range);
    players.remove_if([bot](Player* p) { return p == bot || !IsRealPlayer(p) || !bot->CanSeeOrDetect(p); });
    return players;
}

bool GroupHasRealPlayer(Player* bot)
{
    Group* group = bot->GetGroup();
    if (!group)
        return false;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        if (Player* member = ref->GetSource())
            if (member != bot && IsRealPlayer(member))
                return true;
    return false;
}

// What the placeholders can say about this moment. A placeholder left out skips the lines that use it.
std::map<std::string, std::string> Values(Player* bot, Player* subject, Unit* boss, uint8 locale)
{
    std::map<std::string, std::string> v;
    if (subject)
        v["player"] = subject->GetName();
    v["zone"] = AreaName(bot->GetZoneId(), locale);
    if (bot->GetAreaId() != bot->GetZoneId())
        v["subzone"] = AreaName(bot->GetAreaId(), locale);
    if (InCapital(bot))
        v["city"] = v["zone"];
    v["level"] = std::to_string((subject ? subject : bot)->GetLevel());
    // %class: the speaker's own class, in the bots' language (the night bank's class lines).
    if (ChrClassesEntry const* cls = sChrClassesStore.LookupEntry(bot->getClass()))
        if (char const* name = cls->name[locale < TOTAL_LOCALES ? locale : 0]; name && *name)
            v["class"] = name;
        else if (cls->name[0] && *cls->name[0])
            v["class"] = cls->name[0];
    v["role"] = PlayerbotAI::IsTank(bot) ? "tank" : PlayerbotAI::IsHeal(bot) ? "heal" : "dps";
    if (boss)
        v["boss"] = boss->GetName();
    if (uint32 guildId = bot->GetGuildId())
        if (Guild* guild = sGuildMgr->GetGuildById(guildId))
            v["guild"] = guild->GetName();
    return v;
}

// The reaction of a bot to a situation: rolled, paced, drawn and typed now; played by the world thread later.
// scope: the place or the person the pace of the situation is counted on.
struct ReactOptions
{
    Unit* boss = nullptr;
    uint32 perSubjectCdS = 0;
    bool invite = false;
    float populationFactor = 1.0f;                 // the channel timers (1, 2, 4, 5)
    std::map<std::string, std::string> extra;      // %item, %price, %dungeon, %need...
    bool now = false;                              // no typing delay (a bot logging out)
    bool force = false;                            // the Trade pace: no roll, no scope limit (bot cooldown kept)
    ObjectGuid codItem;                            // mail this item to the subject, cash on delivery
    uint32 cod = 0;
    std::string sayChannel;                        // the public channel to answer in (its name), not the line's
    uint64 dueAtMs = 0;                            // said at this time (game ms) instead of after its typing
    bool sayNear = false;                          // said aloud (/say), whatever the line's channel
    bool sayParty = false;                         // said in party chat, whatever the line's channel
    bool sayWhisper = false;                       // whispered to the subject, whatever the line's channel
    bool sayGuild = false;                         // said in guild chat, whatever the line's channel (3.5)
    uint8 groupChat = 0;                           // with sayParty: CoaMindCrowd::Chat (raid, battleground)
    uint32 emote = 0;                              // a text emote played with the line (said aloud only)
    bool asked = false;  // an answer a real player asked for (a craft quote): whispered even with the chat off
    int16 locale = -1;   // the language of the player's line (LineLocaleOf); -1: the bot's (BotLocale)
    std::string avoidLead;                         // draw again a line naming this first (a second class answer)
    // 3.4.2-b, a test of 02/12: a line refused (a copy of a bot's recent answer to the player) or shorter
    // than minWords is drawn again (6 draws), else nothing is said; sayByMs: said by then at the latest (the typing
    // shortened), else nothing ("salut o/" 20 s after the player's line).
    std::function<bool(std::string const&)> reject;
    uint32 minWords = 0;
    uint64 sayByMs = 0;
    struct Said { uint64 dueMs = 0; std::string lead; std::string text; } * said = nullptr;  // filled when queued
};

// The server's local hour, for the lines that name a time of day (FitsHour).
int LocalHour()
{
    time_t const now = GameTime::GetGameTime().count();
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    return local.tm_hour;
}

bool React(Player* bot, std::string const& situation, Player* subject, std::string const& scope,
           ReactOptions const& opt = {})
{
    if (!bot || !bot->IsInWorld())
        return false;
    // Muted by its master (AiPlayerbot.CoaMute.Enable): only what a player asked.
    if (!opt.asked && CoaBotMute::IsMuted(bot))
        return false;

    std::shared_ptr<Bank const> current;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        current = bank;
    }
    if (!current)
        return false;
    Rule const* rule = current->RuleOf(situation);
    Archetype soulArch = ARCH_NONE;
    int32 sociability = -1;
    if (CoaSoul::Enabled() && IsRandom(bot))
    {
        CoaSoul::Soul const soul = CoaSoul::Get(bot);
        soulArch = Archetype(soul.archetype);
        sociability = soul.sociability;
    }
    if (!rule || (!opt.force && !rng.Roll(ReactPct(*rule, sociability, opt.populationFactor))))
        return false;
    Rule forced;
    if (opt.force)
    {
        forced = *rule;
        forced.scopeCdS = 0;
        forced.scopePer10Min = 0;
        // An answer to a real player's line (the model refused or failed): the bot's own wait on the situation does
        // not silence it either (3.4.2, the probes of 02/12: a bot named in /g, a raid line to everyone, 0 answers).
        forced.botCdS = 0;
        rule = &forced;
    }

    uint8 const locale = opt.locale >= 0 && opt.locale < TOTAL_LOCALES ? uint8(opt.locale) : BotLocale();
    std::map<std::string, std::string> values = Values(bot, subject, opt.boss, locale);
    for (auto const& [key, value] : opt.extra)
        values[key] = value;
    uint32 const perSubjectCdS = opt.perSubjectCdS;
    bool const invite = opt.invite;
    uint64 const botKey = bot->GetGUID().GetRawValue();
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    uint64 const nowS = nowMs / 1000;

    std::lock_guard<std::mutex> guard(liveLock);
    // The channel of the situation, from its first line (the bank keeps one channel per situation).
    std::vector<Line> const* lines = current->LinesOf(situation, locale);
    if (!lines)
        return false;
    uint8 const channel = lines->front().channel;
    std::string const channelScope = std::to_string(channel) + "|" + scope;

    if (!pacer.Allowed(*rule, botKey, situation, scope, channel, nowS))
        return false;
    std::string const subjectKey = subject ? situation + "@" + std::to_string(subject->GetGUID().GetCounter()) : "";
    Rule perSubject;
    perSubject.botCdS = perSubjectCdS;
    if (perSubjectCdS && subject && !pacer.Allowed(perSubject, botKey, subjectKey, scope, channel, nowS))
        return false;

    Ring& botRing = botRings.try_emplace(botKey, sPlayerbotAIConfig.coaLiveNoRepeatBot).first->second;
    uint32 const ringSize = channel == CH_TRADE && sPlayerbotAIConfig.coaLiveTradeMessagesPerMinute
                                ? std::max<uint32>(sPlayerbotAIConfig.coaLiveNoRepeatChannel, 30)
                                : sPlayerbotAIConfig.coaLiveNoRepeatChannel;
    Ring& channelRing = channelRings.try_emplace(channelScope, ringSize).first->second;
    bool const rareRoll = rng.Roll(sPlayerbotAIConfig.coaLiveRareChance);
    Who const who{bot->getRace(), bot->getClass(), bot->GetZoneId(), LocalHour()};
    Pick pick = Draw(*current, situation, locale, LevelBand(bot->GetLevel()), soulArch, rareRoll, &botRing,
                     &channelRing, values, rng, who);
    for (uint32 again = 0; again < 6 && pick.line && !opt.avoidLead.empty() &&
                           CoaChanAsk::Lead(pick.line->text) == opt.avoidLead; ++again)
        pick = Draw(*current, situation, locale, LevelBand(bot->GetLevel()), soulArch, rareRoll, &botRing,
                    &channelRing, values, rng, who);
    if (pick.line && !opt.avoidLead.empty() && CoaChanAsk::Lead(pick.line->text) == opt.avoidLead)
        return false;
    auto refused = [&opt](std::string const& line) {
        if (opt.minWords && uint32(std::count(line.begin(), line.end(), ' ') + 1) < opt.minWords)
            return true;
        return opt.reject && opt.reject(line);
    };
    for (uint32 again = 0; again < 6 && pick.line && refused(pick.line->text); ++again)
        pick = Draw(*current, situation, locale, LevelBand(bot->GetLevel()), soulArch, rareRoll, &botRing,
                    &channelRing, values, rng, who);
    if (pick.line && refused(pick.line->text))
        return false;
    if (!pick.line)
        return false;

    std::string text;
    if (!pick.line->text.empty() &&
        !Humanize(pick.line->text, values, current->SlangOf(locale), sPlayerbotAIConfig.coaLiveAbbrevChance,
                  sPlayerbotAIConfig.coaLiveTypoChance, locale == LOCALE_frFR, rng, text))
        return false;

    pacer.Said(botKey, situation, scope, channel, nowS);
    if (perSubjectCdS && subject)
        pacer.Said(botKey, subjectKey, scope, channel, nowS);
    botRing.Push(pick.line->id);
    channelRing.Push(pick.line->id);
    if (botRings.size() > 20000)
        botRings.clear();
    if (channelRings.size() > 20000)
        channelRings.clear();

    if (liveQueue.size() >= QUEUE_MAX)
        return false;
    Pending p;
    p.dueMs = opt.now ? 0 : nowMs + TypingMs(*rule, text.size(), text.empty() ? 0 : MsPerChar(bot), rng);
    if (opt.dueAtMs)
        p.dueMs = opt.dueAtMs;
    if (opt.sayByMs && p.dueMs > opt.sayByMs)
    {
        if (nowMs + 1000 > opt.sayByMs)
            return false;
        p.dueMs = opt.sayByMs;
    }
    // The situation's channel and emote, unless the options change them (SaidOn: the bank's answers to a party line
    // went out as whispers since 13/11).
    p.channel = opt.sayGuild ? uint8(CH_GUILD) : SaidOn(channel, opt.sayNear, opt.sayParty, opt.sayWhisper);
    p.emote = pick.line->emote;
    if (opt.emote)
        p.emote = opt.emote;
    p.asked = opt.asked;
    if (opt.said)
    {
        opt.said->dueMs = p.dueMs;
        opt.said->lead = CoaChanAsk::Lead(pick.line->text);
        opt.said->text = text;
    }
    p.bot = bot->GetGUID();
    p.subject = subject ? subject->GetGUID() : ObjectGuid::Empty;
    if (p.channel == CH_PARTY)
        p.groupChat = opt.groupChat;
    p.text = text;
    p.invite = invite;
    p.codItem = opt.codItem;
    p.cod = opt.cod;
    p.sayChannel = opt.sayChannel;
    liveQueue.push_back(std::move(p));
    return true;
}

void PlayEmote(Player* bot, uint32 emote, Player* target)
{
    if (!CoaLive::GroupEmoteAllowed(bot))
        return;
    WorldPacket data(CMSG_TEXT_EMOTE, 4 + 4 + 8);
    data << emote;
    data << EmoteAction::GetNumberOfEmoteVariants(static_cast<TextEmotes>(emote), bot->getRace(), bot->getGender());
    data << (target ? target->GetGUID() : ObjectGuid::Empty);
    bot->GetSession()->HandleTextEmoteOpcode(data);
}

// World thread: an item of the bot's bags by mail to a player, cash on delivery, with no delay. Its subject is the
// item's name and its body is empty: no text to translate.
void SendCod(Player* bot, Player* to, Item* item, uint32 price)
{
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    bot->MoveItemFromInventory(item->GetBagSlot(), item->GetSlot(), true);
    item->DeleteFromInventoryDB(trans);
    item->SetOwnerGUID(to->GetGUID());
    item->SaveToDB(trans);
    MailDraft(item->GetTemplate()->Name1, "")
        .AddItem(item)
        .AddCOD(price)
        // No delivery delay: the bot's whispers already play the time it takes (MailDeliveryDelay, 1 h on some
        // realms, held a craft order's mail that long).
        .SendMailTo(trans, MailReceiver(to), MailSender(bot), MAIL_CHECK_MASK_COPIED, 0);
    bot->SaveInventoryAndGoldToDB(trans);
    CharacterDatabase.CommitTransaction(trans);
}

std::unordered_map<std::string, WhisperHandler> whisperHandlers;  // other sessions' intents (under liveLock)
MindHandler mindHandler;      // IA MIND+ (CoaMind.cpp, AiPlayerbot.CoaMind.Enable), under liveLock
// The last line each real player handed to IA MIND+ (NormalizeWhisper), by player GUID, under liveLock: MindAct moves
// a bot (follow, wait) only when that line asks it.
std::unordered_map<uint64, std::string> mindLastLine;

void NoteMindLine(Player* player, std::string const& msg)
{
    std::string lowered = msg;
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    std::string normalized = NormalizeWhisper(WithoutLinks(lowered));  // its language, never an item name's
    std::lock_guard<std::mutex> guard(liveLock);
    if (mindLastLine.size() > CoaLiveMindRules::TABLE_MAX)
        mindLastLine.clear();
    mindLastLine[player->GetGUID().GetRawValue()] = std::move(normalized);
}

// The order of a player's lines to each bot (CoaLiveMindRules::LineOrder), under liveLock: a model answer to a line
// older than one the bank took is dropped (29/11: "hey there" after the bank's answer to "you want group?").
uint64 lineSeq = 0;
std::unordered_map<uint64, CoaLiveMindRules::LineOrder> lineOrders;

uint64 OrderKey(Player* bot, Player* player)
{
    return (uint64(bot->GetGUID().GetCounter()) << 32) | player->GetGUID().GetCounter();
}

// A new line of the player to the bot: its number.
uint64 NoteLineTo(Player* bot, Player* player)
{
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    std::lock_guard<std::mutex> guard(liveLock);
    if (lineOrders.size() > CoaLiveMindRules::TABLE_MAX)
        lineOrders.clear();
    CoaLiveMindRules::LineOrder& o = lineOrders[OrderKey(bot, player)];
    o.last = ++lineSeq;
    o.lastMs = nowMs;
    return o.last;
}

// The model takes the player's last line: its answer carries that number. Before the call, as the model may answer
// at once ("forget me"); `undo` puts the previous one back when it does not take the line.
uint64 MindTakes(Player* bot, Player* player)
{
    std::lock_guard<std::mutex> guard(liveLock);
    CoaLiveMindRules::LineOrder& o = lineOrders[OrderKey(bot, player)];
    uint64 const previous = o.ask;
    o.ask = o.last;
    return previous;
}

void MindRefused(Player* bot, Player* player, uint64 previous)
{
    std::lock_guard<std::mutex> guard(liveLock);
    auto it = lineOrders.find(OrderKey(bot, player));
    if (it != lineOrders.end())
        it->second.ask = previous;
}

bool AskMind(MindHandler const& mind, Player* player, Player* bot, std::string const& msg, std::string const& intent,
             MindChannel ch)
{
    uint64 const previous = MindTakes(bot, player);
    if (mind(player, bot, msg, intent, ch))
        return true;
    MindRefused(bot, player, previous);
    return false;
}

// Under liveLock: the number of the line the model's answer from `bot` to `player` answers, 0 when the answer is
// outdated (the bank took a later line within the minute).
uint64 MindAnswersLocked(ObjectGuid bot, ObjectGuid player, uint64 answers)
{
    auto it = lineOrders.find((uint64(bot.GetCounter()) << 32) | player.GetCounter());
    if (it == lineOrders.end())
        return answers ? answers : 1;
    if (!answers)
        answers = it->second.ask;
    return CoaLiveMindRules::Outdated(it->second, answers, GameTime::GetGameTimeMS().count()) ? 0 : (answers ? answers : 1);
}

std::string MindLastLine(Player* player)
{
    std::lock_guard<std::mutex> guard(liveLock);
    auto it = mindLastLine.find(player->GetGUID().GetRawValue());
    return it == mindLastLine.end() ? std::string() : it->second;
}
MindEventSink mindEventSink;  // IA MIND+: the moments noted by the code, under liveLock
MindLocaleSource mindLocaleSource;  // IA MIND+: the locale a language order asks for (bot, player), under liveLock

// The bank's locale for a bot's answer to a player: an IA MIND+ language order first (3.4.2: "speak english" held
// with the model off too), else the language of the player's line (`fallback`).
uint8 AnswerLocale(Player* bot, Player* to, uint8 fallback)
{
    MindLocaleSource source;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        source = mindLocaleSource;
    }
    int const ordered = source && to ? source(bot ? bot->GetGUID().GetCounter() : 0, to->GetGUID().GetCounter()) : -1;
    return ordered >= 0 && ordered < TOTAL_LOCALES ? uint8(ordered) : fallback;
}
std::atomic<std::thread::id> worldThread{};  // CoA Live's update thread, set at its first update
CoaMindCrowd::Crowd mindCrowd;  // IA MIND+: the bots that answer a raid or battleground line together, under liveLock
std::unordered_map<uint64, uint8> mindGroupChatOf;  // IA MIND+: the chat of the party line a bot answers (OrderKey), under liveLock
CoaLiveMindRules::Floor mindFloor;  // IA MIND+: the bot that has the floor with each player, under liveLock
CoaLiveMindRules::Pace mindPace;    // IA MIND+: one model answer per player's party lines, under liveLock
MindGreeter mindGreeter;  // IA MIND+ L4, under liveLock
MindMomentSource mindMoments;  // the moments lived together, under liveLock
MindReadyCheck mindReady;  // IA MIND+ in the channels: CoaMind's model ready (RegisterMindReady), under liveLock
struct Passing
{
    ObjectGuid bot, player;
};
std::vector<Passing> passings;  // IA MIND+ L4: noted on the bots' map threads, greeted on the world thread (liveLock)
constexpr size_t PASSINGS_MAX = 200;

// The Trade channel of the CoA client: ChatChannels.dbc id 4, named "Trade" (id 2 is "Newcomers" there, not the
// "Trade - City" of the stock client, so the stock Trade code never reached the players' /4). World thread.
constexpr uint32 COA_TRADE_CHANNEL_ID = 4;
constexpr uint32 COA_WORLD_CHANNEL_ID = 1;  // "Ascension", the world channel of the CoA client (night bank)
std::unordered_set<uint64> tradeJoined;  // bot raw guid -> joined Trade by CoA Live (world thread only)
std::unordered_set<uint64> worldJoined;  // the same for the world channel
// Both sets under this lock (set operations only): a bot logging out from its own update erases its guid on its map
// thread, two bots on two maps at once (3.1.7, the race review after the HasStockWork freeze).
std::mutex joinedLock;

bool SayInChannel(Player* bot, uint32 channelId, std::unordered_set<uint64>& joined, std::string const& text)
{
    if (!sPlayerbotAIConfig.coaLiveChatEnable)  // chat off (AiPlayerbot.CoaLive.Chat.Enable = 0)
        return false;
    ChannelMgr* cMgr = ChannelMgr::forTeam(bot->GetTeamId());
    if (!cMgr)
        return false;
    for (auto const& [key, channel] : cMgr->GetChannels())
    {
        if (!channel || channel->GetChannelId() != channelId || channel->GetName().empty())
            continue;
        uint64 const k = bot->GetGUID().GetRawValue();
        bool known = false;
        {
            std::lock_guard<std::mutex> guard(joinedLock);
            known = joined.count(k) != 0;
        }
        if (!known)
        {
            channel->JoinChannel(bot, "");
            std::lock_guard<std::mutex> guard(joinedLock);
            joined.insert(k);
            if (joined.size() > 20000)
                joined.clear();
        }
        channel->Say(bot->GetGUID(), text, LANG_UNIVERSAL);
        if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot))  // into Chat.log, as the other channels' lines
            botAI->LogChat("tells channel " + channel->GetName(), text);
        return true;
    }
    return false;  // no player has the channel open: nobody would read it
}

// Into the public channel of that name (the one a player asked in), joined first when the bot is not in it.
bool SayInNamedChannel(Player* bot, std::string const& name, std::string const& text)
{
    if (!sPlayerbotAIConfig.coaLiveChatEnable)
        return false;
    ChannelMgr* cMgr = ChannelMgr::forTeam(bot->GetTeamId());
    if (!cMgr)
        return false;
    for (auto const& [key, channel] : cMgr->GetChannels())
    {
        if (!channel || channel->GetName() != name)
            continue;
        static std::unordered_set<std::string> joined;  // world thread
        std::string const k = std::to_string(bot->GetGUID().GetRawValue()) + "|" + name;
        if (joined.insert(k).second)
            channel->JoinChannel(bot, "");
        if (joined.size() > 20000)
            joined.clear();
        channel->Say(bot->GetGUID(), text, LANG_UNIVERSAL);
        if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot))
            botAI->LogChat("tells channel " + channel->GetName(), text);
        return true;
    }
    return false;
}

// The Trade pace (AiPlayerbot.CoaLive.TradeMessagesPerMinute): when each faction's Trade last heard a line, who
// said the last ones. World thread.
std::unordered_map<uint32, uint64> tradeLastMs;
std::unordered_map<uint32, uint64> tradeGapMs;
uint64 tradeLookMs = 0;  // when TradePace may look at the world again
std::unordered_map<uint32, std::vector<uint64>> tradeSpeakers;

void NoteTrade(Player* speaker)
{
    if (!speaker)
        return;
    uint32 const team = speaker->GetTeamId();
    tradeLastMs[team] = GameTime::GetGameTimeMS().count();
    tradeGapMs[team] = TradeGapMs(sPlayerbotAIConfig.coaLiveTradeMessagesPerMinute, rng);
    std::vector<uint64>& last = tradeSpeakers[team];
    last.push_back(speaker->GetGUID().GetRawValue());
    if (last.size() > 5)
        last.erase(last.begin());
}

bool SayInTrade(Player* bot, std::string const& text)
{
    if (!SayInChannel(bot, COA_TRADE_CHANNEL_ID, tradeJoined, text))
        return false;
    NoteTrade(bot);
    return true;
}

// World thread: plays the lines the filter takes out of the queue.
template <class Due>
void Play(Due isDue)
{
    std::vector<Pending> due;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        if (liveQueue.empty())
            return;
        auto split = std::partition(liveQueue.begin(), liveQueue.end(), [&](Pending const& p) { return !isDue(p); });
        due.assign(std::make_move_iterator(split), std::make_move_iterator(liveQueue.end()));
        liveQueue.erase(split, liveQueue.end());
    }

    for (Pending const& p : due)
    {
        // IA MIND+: an answer to a line older than one the bank took meanwhile is not said.
        if (p.mind && p.answers)
        {
            std::lock_guard<std::mutex> guard(liveLock);
            if (!MindAnswersLocked(p.bot, p.subject, p.answers))
            {
                LOG_INFO("playerbots.coa", "CoaMind: bot {} -> player {}: an answer to an older line, not said",
                         p.bot.GetCounter(), p.subject.GetCounter());
                continue;
            }
        }
        Player* bot = ObjectAccessor::FindPlayer(p.bot);
        if (!bot || !bot->GetSession() || (p.channel == CH_NEAR && (!bot->IsInWorld() || !bot->IsAlive())))
            continue;
        PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
        Player* subject = p.subject ? ObjectAccessor::FindPlayer(p.subject) : nullptr;
        // The player went away, or went too far for an emote at them.
        if (p.subject && !subject && (p.channel == CH_WHISPER || p.invite))
            continue;
        Player* emoteTarget = subject && subject->IsInWorld() && subject->GetMapId() == bot->GetMapId() &&
                                      bot->IsWithinDist(subject, HEAR_RANGE)
                                  ? subject
                                  : nullptr;

        // Chat off (AiPlayerbot.CoaLive.Chat.Enable = 0): no text, the rest of the line still happens.
        // An answer a real player asked for by whisper is a function, not chat (as "heal please"): it is whispered.
        CoaChat::Parts parts = CoaChat::PartsOf(sPlayerbotAIConfig.coaLiveChatEnable);
        if ((p.asked && p.channel == CH_WHISPER) || p.mind)
            parts.text = true;
        if (parts.emote && p.emote && p.channel == CH_NEAR)
        {
            if (parts.emoteText)
                PlayEmote(bot, p.emote, emoteTarget);
            else if (EmotesTextEntry const* em = sEmotesTextStore.LookupEntry(p.emote); em && em->textid)
                bot->HandleEmoteCommand(em->textid);
        }

        if (parts.text && !p.text.empty() && !p.sayChannel.empty())
            SayInNamedChannel(bot, p.sayChannel, p.text);
        else if (parts.text && !p.text.empty())
        {
            switch (p.channel)
            {
                case CH_NEAR:
                    bot->Say(p.text, LANG_UNIVERSAL);
                    break;
                case CH_PARTY:
                    // The player's group when its roster has the bot (InPlayersGroup, 3.4.2-g), else the bot's own.
                    if (Group* group = subject && InPlayersGroup(bot, subject) ? subject->GetGroup() : bot->GetGroup())
                    {
                        // The player's chat: raid or battleground to the whole group, else the bot's subgroup.
                        auto const chat = CoaMindCrowd::Chat(p.groupChat);
                        bool const raid = chat == CoaMindCrowd::Chat::Raid && group->isRaidGroup();
                        bool const bg = chat == CoaMindCrowd::Chat::Battleground && group->isBGGroup();
                        WorldPacket data;
                        ChatHandler::BuildChatPacket(data, raid ? CHAT_MSG_RAID : bg ? CHAT_MSG_BATTLEGROUND : CHAT_MSG_PARTY,
                                                     LANG_UNIVERSAL, bot, nullptr, p.text);
                        if (raid || bg)
                            group->BroadcastPacket(&data, false);
                        else
                            group->BroadcastPacket(&data, false, group->GetMemberGroup(bot->GetGUID()));
                    }
                    break;
                case CH_WHISPER:
                    if (subject)
                        bot->Whisper(p.text, LANG_UNIVERSAL, subject);
                    break;
                case CH_GENERAL:
                    if (botAI)
                        botAI->SayToChannelNow(p.text, ChatChannelId::GENERAL);
                    break;
                case CH_TRADE:
                    SayInTrade(bot, p.text);
                    break;
                case CH_WORLD:
                    SayInChannel(bot, COA_WORLD_CHANNEL_ID, worldJoined, p.text);
                    break;
                case CH_LFG:
                    if (botAI)
                        botAI->SayToChannelNow(p.text, ChatChannelId::LOOKING_FOR_GROUP);
                    break;
                case CH_GUILD:
                    if (botAI)
                        botAI->SayToGuild(p.text);
                    break;
                default:
                    break;
            }
        }

        // "Sent you a COD": the item leaves the bot's bags by mail, cash on delivery at the price said, with the
        // delivery delay a player's mail to another account gets.
        if (parts.cod && p.codItem && p.cod && subject)
        {
            Item* item = bot->GetItemByGuid(p.codItem);
            if (item && !item->IsSoulBound() && !item->IsInTrade() && item->GetTemplate())
                SendCod(bot, subject, item, p.cod);
        }

        // "Sure, inviting": the real invite, as the client sends it (world thread opcode).
        if (parts.invite && p.invite && subject && !bot->GetGroup() && !subject->GetGroup())
        {
            WorldPacket invite;
            invite << subject->GetName();
            invite << uint32(0);
            bot->GetSession()->HandleGroupInviteOpcode(invite);
        }
    }
}


// ---------------------------------------------------------------- social bots (L2)

// The attack of the strategies, from outside them: the bot takes the enemy of the player it helps.
class CoaSocialHelp : public AttackAction
{
public:
    explicit CoaSocialHelp(PlayerbotAI* botAI) : AttackAction(botAI, "coa social help") {}
    bool Execute(Event /*event*/) override { return false; }
    bool Help(Unit* enemy) { return Attack(enemy); }
};

std::unordered_map<std::string, uint64> socialLast;  // "act@player" -> last time, any bot (under liveLock)

std::string SocialKey(CoaSocial::Act act, Player* p)
{
    return std::to_string(int(act)) + "@" + std::to_string(p->GetGUID().GetCounter());
}

bool SocialDue(CoaSocial::Act act, Player* p, uint64 nowS)
{
    std::lock_guard<std::mutex> guard(liveLock);
    auto it = socialLast.find(SocialKey(act, p));
    return it == socialLast.end() ||
           nowS >= it->second + CoaSocial::PlayerCooldownS(act, sPlayerbotAIConfig.coaLiveSocialInviteCooldownMinutes * 60);
}

void SocialDone(CoaSocial::Act act, Player* p, uint64 nowS)
{
    std::lock_guard<std::mutex> guard(liveLock);
    socialLast[SocialKey(act, p)] = nowS;
    if (socialLast.size() > 20000)
        socialLast.clear();
}

// A group invite with no line (the bank has none for it yet): the same delay a player takes to decide.
void QueueSilentInvite(Player* bot, Player* player)
{
    Pending p;
    p.dueMs = GameTime::GetGameTimeMS().count() + urand(2000, 6000);
    p.bot = bot->GetGUID();
    p.subject = player->GetGUID();
    p.channel = CH_WHISPER;
    p.invite = true;
    std::lock_guard<std::mutex> guard(liveLock);
    if (liveQueue.size() < QUEUE_MAX)
        liveQueue.push_back(std::move(p));
}

bool HasRule(std::string const& situation)
{
    std::lock_guard<std::mutex> guard(liveLock);
    return bank && bank->RuleOf(situation);
}

// A free random bot passing real players of its faction: one helping act per look at most, most needed first.
// The player talks with this bot by whisper (CoaWhisperTalk::TalkingNow): no greeting aloud meanwhile.
bool TalkingWith(Player* bot, Player* player)
{
    uint64 const key = (uint64(bot->GetGUID().GetCounter()) << 32) | player->GetGUID().GetCounter();
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    std::lock_guard<std::mutex> guard(liveLock);
    auto it = whisperTalks.find(key);
    return it != whisperTalks.end() && CoaWhisperTalk::TalkingNow(it->second, nowMs);
}

bool Social(Player* bot, PlayerbotAI* botAI, std::list<Player*> const& nearby)
{
    if (!sPlayerbotAIConfig.coaLiveSocialEnable)
        return false;

    using namespace CoaSocial;
    uint64 const nowS = GameTime::GetGameTime().count();
    BotView bv;
    bv.level = bot->GetLevel();
    bv.inGroup = bot->GetGroup() != nullptr;
    bv.inInstance = bot->GetMap()->Instanceable();
    bv.canHeal = PlayerbotAI::IsHeal(bot);

    for (Player* p : nearby)
    {
        PlayerView pv;
        pv.sameFaction = p->GetTeamId() == bot->GetTeamId();
        pv.alive = p->IsAlive();
        pv.ghost = p->HasPlayerFlag(PLAYER_FLAGS_GHOST);
        pv.resurrectAsked = p->isResurrectRequested();
        pv.inCombat = p->IsInCombat();
        pv.inGroup = p->GetGroup() != nullptr;
        pv.healthPct = static_cast<uint32>(p->GetHealthPct());
        {
            AreaTableEntry const* zone = sAreaTableStore.LookupEntry(p->GetZoneId());
            AreaTableEntry const* area = sAreaTableStore.LookupEntry(p->GetAreaId());
            pv.inSettlement = CoaSocial::IsSettlement(zone ? zone->flags : 0, area ? area->flags : 0,
                                                      p->HasPlayerFlag(PLAYER_FLAGS_RESTING));
        }
        pv.attackers = static_cast<uint32>(p->getAttackers().size());
        pv.level = p->GetLevel();
        pv.distance = bot->GetDistance(p);

        Act act = Decide(bv, pv);
        if (act == Act::Invite && !SocialDue(act, p, nowS))
            act = Act::Buff;  // asked lately: a buff in passing instead
        if (act == Act::None || !SocialDue(act, p, nowS) || !rng.Roll(ChancePct(act)))
            continue;

        bool done = false;
        std::string situation;
        switch (act)
        {
            case Act::Rez:
                done = CoaCastOnAlly(botAI, p, CoaAllyCast::Resurrect);
                situation = "social_rez";
                break;
            case Act::Help:
                if (bv.canHeal && pv.healthPct < 60)
                    done = CoaCastOnAlly(botAI, p, CoaAllyCast::Heal);
                if (!done)
                    if (Unit* enemy = p->GetVictim(); enemy && enemy->IsAlive() && bot->IsValidAttackTarget(enemy))
                    {
                        botAI->GetAiObjectContext()->GetValue<GuidVector>("prioritized targets")->Set({enemy->GetGUID()});
                        CoaSocialHelp attack(botAI);
                        done = attack.Help(enemy);
                    }
                situation = "social_help";
                break;
            case Act::Buff:
                done = CoaCastOnAlly(botAI, p, CoaAllyCast::Buff);
                situation = "social_buff";
                break;
            case Act::Invite:
            {
                ReactOptions opt;
                opt.invite = true;
                if (HasRule("social_invite"))
                    done = React(bot, "social_invite", p, "s" + std::to_string(p->GetGUID().GetCounter()), opt);
                else
                {
                    QueueSilentInvite(bot, p);
                    done = true;
                }
                break;
            }
            default:
                break;
        }
        if (!done)
            continue;
        SocialDone(act, p, nowS);
        if (act != Act::Invite)
            React(bot, situation, p, "s" + std::to_string(p->GetGUID().GetCounter()));  // a word, when the bank has one
        return true;
    }
    return false;
}


// ---------------------------------------------------------------- Immersion (L2): fishing on the shore

std::atomic<uint32> onlineRandomBots{0};  // refreshed by the world thread every 5 s while Immersion is on
uint64 nextOnlineCount = 0;
std::unordered_map<uint64, uint64> fishingUntil;  // bot -> end of its time at the water (map threads, under liveLock)

bool ImmersionEnabled() { return sPlayerbotAIConfig.coaLiveImmersionEnable; }

// 3.2.2 (the user: the battlegrounds' statistics on by default for the dashboard): the core never empties
// pvpstats_battlegrounds and pvpstats_players (thousands of bots: about 100,000 lines a day). Once a day, the lines of
// battlegrounds older than PvpStatsKeepDays days go, players' lines first, in one transaction (async).
uint64 nextPvpStatsPurge = 0;
void PurgePvpStats(uint64 nowMs)
{
    uint32 const days = sPlayerbotAIConfig.coaLivePvpStatsKeepDays;
    if (!days || nowMs < nextPvpStatsPurge)
        return;
    bool const first = !nextPvpStatsPurge;
    nextPvpStatsPurge = nowMs + (first ? 10 * MINUTE : DAY) * uint64(IN_MILLISECONDS);
    if (first)
        return;  // 10 minutes after the start, then once a day
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    trans->Append("DELETE p FROM pvpstats_players p JOIN pvpstats_battlegrounds b ON b.id = p.battleground_id "
                  "WHERE b.date < NOW() - INTERVAL {} DAY", days);
    trans->Append("DELETE FROM pvpstats_battlegrounds WHERE date < NOW() - INTERVAL {} DAY", days);
    CharacterDatabase.CommitTransaction(trans);
    LOG_INFO("playerbots.coa", "pvp stats: battlegrounds older than {} days purged", days);
}

// The random bots online, for the fishing cap: one pass every 5 s on the world thread, only while Immersion is on.
void CountOnlineRandomBots(uint64 nowMs)
{
    if (!ImmersionEnabled() || nowMs < nextOnlineCount)
        return;
    nextOnlineCount = nowMs + 5000;
    uint32 n = 0;
    std::shared_lock<std::shared_mutex> playersLock(*HashMapHolder<Player>::GetLock());
    for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
        if (player && player->IsInWorld() && IsRandom(player))
            ++n;
    onlineRandomBots.store(n, std::memory_order_relaxed);
}

// The "new rpg" holds the bot (REST, only the clock is reset: it does not sit) while the fishing strategy works.
void Fish(Player* bot, PlayerbotAI* botAI)
{
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    uint64 const key = bot->GetGUID().GetRawValue();
    NewRpgInfo& info = botAI->rpgInfo;
    uint64 endMs = 0;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        auto it = fishingUntil.find(key);
        if (it != fishingUntil.end())
            endMs = it->second;
    }

    if (endMs)
    {
        if (CoaImmersion::MustStop(nowMs, endMs, bot->IsInCombat(), bot->GetGroup() != nullptr,
                                   info.GetStatus() == RPG_REST))
        {
            botAI->ChangeStrategy("-master fishing", BOT_STATE_NON_COMBAT);
            CoaFishingGear::Restore(bot);  // the weapons back in hand
            if (info.GetStatus() == RPG_REST)
                info.ChangeToIdle();
            std::lock_guard<std::mutex> guard(liveLock);
            fishingUntil.erase(key);
        }
        else
            info.ChangeToRest();  // a few more seconds at the water
        return;
    }

    CoaImmersion::BotView view;
    view.randomBot = IsRandom(bot);
    view.ownedByPlayer = botAI->HasGameClientMaster();
    view.alive = bot->IsAlive();
    view.inCombat = bot->IsInCombat();
    view.inGroup = bot->GetGroup() != nullptr;
    // A capital's shore too (the canals of Stormwind): where the players are.
    view.inInstanceOrCity = bot->GetMap()->Instanceable() || bot->InBattleground();
    NewRpgStatus const status = info.GetStatus();
    view.idleStatus = status == RPG_IDLE || status == RPG_REST || status == RPG_WANDER_RANDOM;
    view.knowsFishing = bot->HasSkill(SKILL_FISHING);
    if (!CoaImmersion::MayStartFishing(view) || urand(1, 1000) > CoaImmersion::START_CHANCE_PER_MILLE)
        return;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        if (!CoaImmersion::FishingRoom(uint32(fishingUntil.size()), onlineRandomBots.load(std::memory_order_relaxed),
                                       sPlayerbotAIConfig.coaLiveImmersionFishingPerThousand))
            return;  // enough bots at the water already
    }

    // Water close by: the costly look, last.
    WorldPosition water = FindWaterRadial(bot, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
                                                bot->GetMap(), bot->GetPhaseMask(), 10.0f, 60.0f, 10.0f);
    if (!water.IsValid())
        return;

    info.ChangeToRest();
    botAI->ChangeStrategy("+master fishing", BOT_STATE_NON_COMBAT);
    std::lock_guard<std::mutex> guard(liveLock);
    fishingUntil[key] = nowMs + CoaImmersion::FishingMs(rng.between);
    if (fishingUntil.size() > 20000)
        fishingUntil.clear();
}


// ---------------------------------------------------------------- %place: "where is ...?"

// A name made comparable with a whisper: lower case (UTF-8, by the core), then NormalizeWhisper, without the spaces
// at both ends.
std::string Comparable(std::string const& name)
{
    std::wstring wide;
    std::string lowered = name;
    if (Utf8toWStr(name, wide))
    {
        wstrToLower(wide);
        WStrToUtf8(wide, lowered);
    }
    std::string n = NormalizeWhisper(lowered);
    size_t const a = n.find_first_not_of(' '), b = n.find_last_not_of(' ');
    return a == std::string::npos ? "" : n.substr(a, b - a + 1);
}

// Area and creature names, indexed once (world thread, at the first question): name -> area id / creature entry.
struct PlaceIndex
{
    std::unordered_map<std::string, uint32> areas;
    std::unordered_map<std::string, uint32> creatures;
};

PlaceIndex const& Places()
{
    static PlaceIndex const index = []()
    {
        PlaceIndex i;
        for (AreaTableEntry const* area : sAreaTableStore)
            for (uint8 loc = 0; loc < TOTAL_LOCALES; ++loc)
                if (area->area_name[loc] && *area->area_name[loc])
                    i.areas.emplace(Comparable(area->area_name[loc]), area->ID);
        for (auto const& [entry, creature] : *sObjectMgr->GetCreatureTemplates())
            if (!creature.Name.empty() && creature.Name.find('[') == std::string::npos)
                i.creatures.emplace(Comparable(creature.Name), entry);
        return i;
    }();
    return index;
}

std::string AreaAndZone(uint32 areaId, uint8 locale)
{
    AreaTableEntry const* area = sAreaTableStore.LookupEntry(areaId);
    if (!area)
        return "";
    std::string text = AreaName(areaId, locale);
    if (area->zone && area->zone != areaId)
    {
        std::string const zone = AreaName(area->zone, locale);
        if (!zone.empty() && zone != text)
            text += ", " + zone;
    }
    return text;
}

// The place of the first thing the words name: an area ("goldshire"), else a creature's first spawn ("hogger").
std::string FindPlace(std::vector<std::string> const& subjects, uint8 locale)
{
    PlaceIndex const& index = Places();
    for (std::string const& s : subjects)
    {
        if (auto it = index.areas.find(s); it != index.areas.end())
            return AreaAndZone(it->second, locale);
        if (auto it = index.creatures.find(s); it != index.creatures.end())
            for (auto const& [spawnId, data] : sObjectMgr->GetAllCreatureData())
                if (data.id == it->second)
                    return AreaAndZone(sMapMgr->GetAreaId(PHASEMASK_NORMAL, data.mapid, data.posX, data.posY, data.posZ),
                                       locale);
    }
    return "";
}


// ---------------------------------------------------------------- Immersion (L2): gathering trips

std::unordered_map<uint64, uint64> gatherUntil;  // bot -> end of its trip (map threads, under liveLock)

struct GatherNodeCheck
{
    Player* bot;
    bool operator()(GameObject* go) const
    {
        return go->GetGoType() == GAMEOBJECT_TYPE_CHEST && go->isSpawned() && go->GetGOInfo()->GetLockId() &&
               bot->IsWithinDistInMap(go, CoaImmersion::GATHER_MAX);
    }
};

// A free random bot idling out in the world with herbalism or mining now and then walks to a node out of its sight;
// once there, the "gather" strategy (every bot has it) gathers it. The rpg is held as for fishing.
void Gather(Player* bot, PlayerbotAI* botAI)
{
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    uint64 const key = bot->GetGUID().GetRawValue();
    NewRpgInfo& info = botAI->rpgInfo;
    uint64 endMs = 0;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        auto it = gatherUntil.find(key);
        if (it != gatherUntil.end())
            endMs = it->second;
    }
    if (endMs)
    {
        // Arrived (the gather strategy takes over), time is up, a fight, a group or another plan: the trip ends.
        if (nowMs >= endMs || bot->IsInCombat() || bot->GetGroup() || info.GetStatus() != RPG_REST || !bot->isMoving())
        {
            if (info.GetStatus() == RPG_REST && nowMs >= endMs)
                info.ChangeToIdle();
            std::lock_guard<std::mutex> guard(liveLock);
            gatherUntil.erase(key);
        }
        else
            info.ChangeToRest();
        return;
    }

    CoaImmersion::BotView view;
    view.randomBot = IsRandom(bot);
    view.ownedByPlayer = botAI->HasGameClientMaster();
    view.alive = bot->IsAlive();
    view.inCombat = bot->IsInCombat();
    view.inGroup = bot->GetGroup() != nullptr;
    view.inInstanceOrCity = bot->GetMap()->Instanceable() || bot->InBattleground() || InCapital(bot);
    NewRpgStatus const status = info.GetStatus();
    view.idleStatus = status == RPG_IDLE || status == RPG_REST || status == RPG_WANDER_RANDOM;
    view.knowsFishing = bot->HasSkill(SKILL_HERBALISM) || bot->HasSkill(SKILL_MINING);  // here: a gatherer
    if (!CoaImmersion::MayStartFishing(view) || urand(1, 1000) > CoaImmersion::START_CHANCE_PER_MILLE)
        return;

    // The nearest node it can gather, out of its sight (the costly look, after the roll).
    std::list<GameObject*> nodes;
    GatherNodeCheck check{bot};
    Acore::GameObjectListSearcher<GatherNodeCheck> searcher(bot, nodes, check);
    Cell::VisitObjects(bot, searcher, CoaImmersion::GATHER_MAX);
    GameObject* best = nullptr;
    float bestDist = 0.0f;
    for (GameObject* go : nodes)
    {
        LootObject loot(bot, go->GetGUID());
        float const d = bot->GetDistance(go);
        if (!CoaImmersion::WorthATrip(d, loot.skillId != SKILL_NONE && loot.IsLootPossible(bot)))
            continue;
        if (!best || d < bestDist)
        {
            best = go;
            bestDist = d;
        }
    }
    if (!best)
        return;
    if (!CoaSafeMove::MovePoint(bot, best->GetPositionX(), best->GetPositionY(), best->GetPositionZ()))
        return;
    info.ChangeToRest();
    std::lock_guard<std::mutex> guard(liveLock);
    gatherUntil[key] = nowMs + CoaImmersion::GATHER_TRIP_MS;
    if (gatherUntil.size() > 20000)
        gatherUntil.clear();
}

// The player replies (AiPlayerbot.CoaLive.PlayerReplies.Enable), defined further down.
bool PlayerRepliesOn();
bool ReplyAllowed(std::string const& key, uint32 cdS);
std::string PlayerKey(Player* p);
uint32 BotsReply(std::vector<Player*> bots, char const* situation, Player* subject, std::string const& scope,
                 uint32 count, ReactOptions base, bool inOrder = false);

// The pace of "greet_pass" (one bot greets a player at a time, a bot greets the same player once an hour), asked
// (mark false) before a greeting of IA MIND+ and kept (mark true) by it, so the bank's and the model's greetings
// share it.
bool GreetPace(Player* bot, Player* player, bool mark)
{
    std::shared_ptr<Bank const> current;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        current = bank;
    }
    Rule const* rule = current ? current->RuleOf("greet_pass") : nullptr;
    if (!rule)
        return false;
    uint64 const botKey = bot->GetGUID().GetRawValue();
    uint64 const nowS = uint64(GameTime::GetGameTimeMS().count()) / 1000;
    std::string const scope = "p" + std::to_string(player->GetGUID().GetCounter());
    std::string const subjectKey = "greet_pass@" + std::to_string(player->GetGUID().GetCounter());
    Rule perSubject;
    perSubject.botCdS = GREET_PLAYER_CD_S;
    std::lock_guard<std::mutex> guard(liveLock);
    std::vector<Line> const* lines = current->LinesOf("greet_pass", BotLocale());
    if (!lines)
        return false;
    uint8 const channel = lines->front().channel;
    if (mark)
    {
        pacer.Said(botKey, "greet_pass", scope, channel, nowS);
        pacer.Said(botKey, subjectKey, scope, channel, nowS);
        return true;
    }
    return pacer.Allowed(*rule, botKey, "greet_pass", scope, channel, nowS) &&
           pacer.Allowed(perSubject, botKey, subjectKey, scope, channel, nowS);
}

// The bot looks around: a real player to help or greet, or an inn or a capital to idle in.
void LookAround(Player* bot, PlayerbotAI* botAI)
{
    if (!ZonePeopled(bot->GetZoneId()) || !IsRandom(bot) || !bot->IsAlive() || bot->IsInCombat() ||
        bot->IsInFlight() || bot->InBattleground() || bot->InArena() || botAI->HasGameClientMaster())
        return;

    std::list<Player*> const nearby = RealPlayersNear(bot, HEAR_RANGE);
    if (nearby.empty())
        return;

    if (Social(bot, botAI, nearby))
        return;

    // A fine mount passing within 10 yards (AiPlayerbot.CoaLive.PlayerReplies.Enable): one bot says so.
    if (PlayerRepliesOn())
        for (Player* player : nearby)
            if (player->GetTeamId() == bot->GetTeamId() && bot->IsWithinDist(player, 10.0f) &&
                CoaPlayerReply::FineMount(player->IsMounted(),
                                          std::max(player->GetSpeedRate(MOVE_RUN), player->GetSpeedRate(MOVE_FLIGHT))) &&
                ReplyAllowed("m" + PlayerKey(player), CoaPlayerReply::MOUNT_CD_S))
            {
                ReactOptions opt;
                opt.sayNear = true;
                if (BotsReply({bot}, "mount_compliment", player, "m" + PlayerKey(player), 1, opt))
                    return;
            }

    float const greetRange = static_cast<float>(sPlayerbotAIConfig.coaLiveGreetRange);
    MindGreeter greeter;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        greeter = mindGreeter;
    }
    for (Player* player : nearby)
    {
        if (player->GetTeamId() != bot->GetTeamId() || !bot->IsWithinDist(player, greetRange) ||
            TalkingWith(bot, player))
            continue;
        // IA MIND+ L4: the greeting is decided on the world thread (GreetPassings), where CoaMind may be asked.
        if (greeter)
        {
            if (!GreetPace(bot, player, false))
                continue;
            std::lock_guard<std::mutex> guard(liveLock);
            bool const noted = std::any_of(passings.begin(), passings.end(),
                                           [player](Passing const& p) { return p.player == player->GetGUID(); });
            if (!noted && passings.size() < PASSINGS_MAX)
                passings.push_back({bot->GetGUID(), player->GetGUID()});
            return;
        }
        // Only one bot greets a player at a time (the scope is the player).
        ReactOptions opt;
        opt.perSubjectCdS = GREET_PLAYER_CD_S;
        if (React(bot, "greet_pass", player, "p" + std::to_string(player->GetGUID().GetCounter()), opt))
            return;
    }

    if (bot->isMoving())
        return;
    std::string const place = "z" + std::to_string(bot->GetZoneId());
    if (bot->HasRestFlag(REST_FLAG_IN_TAVERN))
        React(bot, "inn_idle", nullptr, place + "a" + std::to_string(bot->GetAreaId()));
    else if (InCapital(bot))
        React(bot, "city_idle", nullptr, place);
}

// ---------------------------------------------------------------- channels (brick 3b)

constexpr uint32 CHANNEL_TICK_MS = 20000;  // the channel timers look at the world this often
uint64 nextChannelTick = 0;

// The price of one item: the market's usual price (CoA Economy), else the lowest buyout per unit on the bot's auction
// house, else the vendor price x 3 (spec).
uint64 PriceOf(Player* bot, ItemTemplate const* proto)
{
    // The usual price the market paid, learned from real sales by CoA Economy (when it is on and knows the item).
    if (CoaEconomy::MarketPrices* market = CoaEconomy::MarketPrices::instance(); market && market->IsEnabled())
        if (CoaEconomy::MarketBand const* band = market->GetBand(proto->ItemId); band && band->Usual)
            return band->Usual;

    uint64 best = 0;
    if (AuctionHouseObject* house = sAuctionMgr->GetAuctionsMap(bot->GetFaction()))
            for (auto const& [id, auction] : house->GetAuctions())
                if (auction && auction->item_template == proto->ItemId && auction->buyout && auction->itemCount)
                {
                    uint64 const unit = auction->buyout / auction->itemCount;
                    if (!best || unit < best)
                        best = unit;
                }
    return best ? best : uint64(proto->SellPrice) * 3;
}

// Something the bot really carries and could sell: tradable, not a quest item, worth something, green or better
// (any trade good).
// An item worth naming in Trade: the rule of CoA Economy's bot auctions (one rule everywhere): never ammunition or a
// quiver (no use in CoA), an item of a later expansion CoA does not have, or a vendor good.
bool TradeWorthy(ItemTemplate const* proto) { return CoaEconomy::Sellable::BotMayList(proto, true); }

bool WtsValues(Player* bot, std::map<std::string, std::string>& extra, Offer& offer)
{
    std::vector<Item*> items;
    auto consider = [&](Item* item)
    {
        if (!item || item->IsSoulBound() || item->IsInTrade())
            return;
        ItemTemplate const* proto = item->GetTemplate();
        if (!proto || proto->Bonding == BIND_QUEST_ITEM || proto->Class == ITEM_CLASS_QUEST || !proto->SellPrice)
            return;
        if (!TradeWorthy(proto))
            return;
        if (proto->Quality >= ITEM_QUALITY_UNCOMMON || proto->Class == ITEM_CLASS_TRADE_GOODS)
            items.push_back(item);
    };
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        consider(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
        if (Bag* b = bot->GetBagByPos(bag))
            for (uint32 slot = 0; slot < b->GetBagSize(); ++slot)
                consider(b->GetItemByPos(slot));
    if (items.empty())
        return false;
    Item* item = items[urand(0, items.size() - 1)];
    ItemTemplate const* proto = item->GetTemplate();
    uint64 const unit = PriceOf(bot, proto);
    uint64 const total = std::min<uint64>(unit * item->GetCount(), MAX_MONEY_AMOUNT);
    extra["item"] = ChatHelper::FormatItem(proto, item->GetCount() > 1 ? item->GetCount() : 0);
    extra["price"] = FormatMoney(item->GetCount() > 1 ? total : unit);
    offer = {true, item->GetGUID(), proto->ItemId, static_cast<uint32>(total), 0};
    return true;
}

// Something on the bot's auction house that a bot of its level would want: a real listing, its real price.
bool WtbValues(Player* bot, std::map<std::string, std::string>& extra, Offer& offer)
{
    AuctionHouseObject* house = sAuctionMgr->GetAuctionsMap(bot->GetFaction());
    if (!house || house->GetAuctions().empty())
        return false;
    std::vector<AuctionEntry*> fit;
    for (auto const& [id, auction] : house->GetAuctions())
    {
        if (!auction || !auction->buyout || !auction->itemCount)
            continue;
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(auction->item_template);
        if (proto && proto->RequiredLevel <= bot->GetLevel() + 5 && proto->Quality >= ITEM_QUALITY_NORMAL &&
            proto->Quality <= ITEM_QUALITY_EPIC && TradeWorthy(proto))
            fit.push_back(auction);
        if (fit.size() >= 200)
            break;
    }
    if (fit.empty())
        return false;
    AuctionEntry* auction = fit[urand(0, fit.size() - 1)];
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(auction->item_template);
    extra["item"] = ChatHelper::FormatItem(proto);
    extra["price"] = FormatMoney(auction->buyout / auction->itemCount);
    offer = {false, ObjectGuid::Empty, proto->ItemId, auction->buyout / auction->itemCount, 0};
    return true;
}

// A real dungeon of the bot's level for its faction, and what a group built around the bot still needs.
bool LfgValues(Player* bot, uint8 locale, std::map<std::string, std::string>& extra)
{
    std::vector<LFGDungeonEntry const*> fit;
    for (uint32 id : sRandomPlayerbotMgr.LfgDungeons[bot->GetTeamId()])
        if (LFGDungeonEntry const* d = sLFGDungeonStore.LookupEntry(id))
        {
            // The highest level as the core holds it, as in LfgJoinAction::JoinLFG.
            lfg::LFGDungeonData const* held = sLFGMgr->GetLFGDungeon(id);
            uint32 const maxLevel = held ? held->maxlevel : d->MaxLevel;
            if (d->TypeID == lfg::LFG_TYPE_DUNGEON && d->Difficulty == 0 && bot->GetLevel() >= d->MinLevel &&
                bot->GetLevel() <= maxLevel)
                fit.push_back(d);
        }
    if (fit.empty())
        return false;
    LFGDungeonEntry const* dungeon = fit[urand(0, fit.size() - 1)];
    char const* name = dungeon->Name[locale];
    if (!name || !*name)
        name = dungeon->Name[LOCALE_enUS];
    if (!name || !*name)
        return false;
    extra["dungeon"] = name;

    // 1 tank, 1 heal, 3 dps, less the group as it is (the bot alone when it has none).
    int tanks = 1, heals = 1, dps = 3;
    auto count = [&](Player* member)
    {
        if (PlayerbotAI::IsTank(member))
            --tanks;
        else if (PlayerbotAI::IsHeal(member))
            --heals;
        else
            --dps;
    };
    if (Group* group = bot->GetGroup())
    {
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->GetSource())
                count(member);
    }
    else
        count(bot);
    std::string need;
    auto add = [&need](int n, char const* role)
    {
        if (n > 0)
            need += (need.empty() ? "" : " ") + std::to_string(n) + " " + role;
    };
    add(tanks, "tank");
    add(heals, "heal");
    add(dps, "dps");
    if (need.empty())
        return false;
    extra["need"] = "need " + need;
    return true;
}

bool FreeRandomBot(Player* p)
{
    if (!p || !p->IsInWorld() || !p->IsAlive() || p->IsInCombat() || !IsRandom(p) || p->InBattleground() ||
        p->InArena() || p->GetMap()->Instanceable())
        return false;
    PlayerbotAI* ai = GET_PLAYERBOT_AI(p);
    return ai && !ai->HasGameClientMaster();
}

// World thread, every CHANNEL_TICK_MS: in each zone with real players, one free random bot may talk in General,
// in Trade (capitals), in LookingForGroup; in each guild with real players online, one bot may talk in the guild.
// The rules of the bank pace them; the population factor keeps an empty channel calm.
bool NightOn() { return sPlayerbotAIConfig.coaLiveNightBankEnable; }

// A conversation of the night bank on a channel: 2 or 3 different bots of the zone (or the faction) answer each other,
// one step after another, each typing at its own pace. Paced as one line of the first bot ("night_thread").
void PlayThread(std::vector<Player*> const& bots, uint8 channel, std::string const& scope, float populationFactor)
{
    if (bots.size() < 2)
        return;
    std::shared_ptr<Bank const> current;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        current = bank;
    }
    Rule const* rule = current ? current->RuleOf("night_thread") : nullptr;
    if (!rule || !rng.Roll(ReactPct(*rule, -1, populationFactor)))
        return;

    uint8 const locale = BotLocale();
    Player* first = bots[urand(0, bots.size() - 1)];
    Who const who{first->getRace(), first->getClass(), first->GetZoneId()};
    Thread const* thread = DrawThread(*current, channel, locale, LevelBand(first->GetLevel()), who, bots.size(), rng);
    if (!thread)
        return;
    std::vector<Player*> cast{first};
    for (uint32 tries = 0; cast.size() < thread->Speakers() && tries < 20; ++tries)
    {
        Player* other = bots[urand(0, bots.size() - 1)];
        if (std::find(cast.begin(), cast.end(), other) == cast.end())
            cast.push_back(other);
    }
    if (cast.size() < thread->Speakers())
        return;

    // Every step typed first: a placeholder that does not fill drops the whole conversation.
    std::vector<std::pair<Player*, std::string>> said;
    for (ThreadStep const& step : thread->steps)
    {
        size_t const at = CastIndex(step.speaker, cast.size());
        Player* speaker = cast[at];
        int const answered = AnsweredIndex(at, cast.size());  // %player: the one answered; none with one speaker
        Player* other = answered < 0 ? nullptr : cast[answered];
        std::string text;
        if (!Humanize(step.text, Values(speaker, other, nullptr, locale), current->SlangOf(locale),
                      sPlayerbotAIConfig.coaLiveAbbrevChance, sPlayerbotAIConfig.coaLiveTypoChance,
                      locale == LOCALE_frFR, rng, text))
            return;
        said.emplace_back(speaker, std::move(text));
    }

    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    uint64 const firstKey = first->GetGUID().GetRawValue();
    std::lock_guard<std::mutex> guard(liveLock);
    if (!pacer.Allowed(*rule, firstKey, "night_thread", scope, channel, nowMs / 1000) ||
        liveQueue.size() + said.size() > QUEUE_MAX)
        return;
    pacer.Said(firstKey, "night_thread", scope, channel, nowMs / 1000);
    uint64 due = nowMs;
    for (auto& [speaker, text] : said)
    {
        due += TypingMs(*rule, text.size(), MsPerChar(speaker), rng);
        Pending p;
        p.dueMs = due;
        p.bot = speaker->GetGUID();
        p.channel = channel;
        p.text = std::move(text);
        liveQueue.push_back(std::move(p));
    }
}

// A dungeon group as the night bank sees it: its random bots on this map, and one of its real players there.
struct DungeonGroup
{
    std::vector<Player*> bots;
    Player* real = nullptr;
    std::string scope;
};

bool InDungeonGroup(Player* member, DungeonGroup& out)
{
    Group* group = member ? member->GetGroup() : nullptr;
    if (!group || !member->IsInWorld() || !member->GetMap()->IsDungeon())
        return false;
    uint32 const mapId = member->GetMapId();
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        if (Player* p = ref->GetSource(); p && p->IsInWorld() && p->GetMapId() == mapId)
        {
            if (IsRandom(p))
                out.bots.push_back(p);
            else if (IsRealPlayer(p))
                out.real = p;
        }
    out.scope = "g" + std::to_string(group->GetGUID().GetCounter());
    return !out.bots.empty() && out.real;
}

std::unordered_map<uint64, uint32> dungeonOf;  // random bot -> the dungeon it is in (night bank, under liveLock)

// Night bank: a fine drop (rare or better) in a dungeon group with a real player: the bot that got it shows it off,
// or a bot nods at the player's, with the item's real link.
void NightLoot(Player* looter, Item* item)
{
    if (!Enabled() || !NightOn() || !item || !item->GetTemplate() || item->GetTemplate()->Quality < ITEM_QUALITY_RARE)
        return;
    DungeonGroup g;
    if (!InDungeonGroup(looter, g))
        return;
    ReactOptions opt;
    opt.extra["item"] = ChatHelper::FormatItem(item->GetTemplate());
    if (IsRandom(looter))
        React(looter, "night_dgn_loot_self", g.real, g.scope, opt);
    else if (looter == g.real)
        React(g.bots[urand(0, g.bots.size() - 1)], "night_dgn_loot_good", g.real, g.scope, opt);
}

// One Trade line of a bot in a capital: a sale or a buy that follows the auction house (an offer a player can answer),
// or chatter. False: nothing said.
bool TradeLine(Player* bot, std::string const& scope, ReactOptions const& opt, uint64 nowMs)
{
    ReactOptions trade = opt;
    Offer offer;
    uint32 const roll = urand(0, 2);
    bool offered = false;
    bool said = false;
    if (roll == 0 && WtsValues(bot, trade.extra, offer))
        said = offered = React(bot, "trade_wts", nullptr, scope, trade);
    else if (roll == 1 && WtbValues(bot, trade.extra, offer))
        said = offered = React(bot, "trade_wtb", nullptr, scope, trade);
    if (!said)
    {
        ReactOptions chat = opt;
        said = React(bot, "trade_chat", nullptr, scope, chat);
    }
    if (offered)
    {
        offer.expiresMs = nowMs + OFFER_MS;
        std::lock_guard<std::mutex> guard(liveLock);
        offers[bot->GetGUID().GetRawValue()] = offer;
        if (offers.size() > 4096)
            offers.clear();
    }
    return said;
}

// The Trade pace (AiPlayerbot.CoaLive.TradeMessagesPerMinute): while a real player stands in a capital of a faction
// (or the bench key), its Trade never stays quiet longer than the gap drawn after the last line, whoever said it.
// The world is looked at only when a faction's gap is over, and at most once a second: with nobody in a capital the
// gap stays over, and every world update walked all the players for nothing. World thread.
void TradePace(uint64 nowMs)
{
    uint32 const perMinute = sPlayerbotAIConfig.coaLiveTradeMessagesPerMinute;
    if (!CoaChat::TradePaceRuns(sPlayerbotAIConfig.coaLiveChatEnable, perMinute))
        return;
    bool due = false;
    for (uint32 team : {uint32(TEAM_ALLIANCE), uint32(TEAM_HORDE)})
    {
        if (!tradeGapMs.count(team))
            tradeGapMs[team] = TradeGapMs(perMinute, rng);
        if (nowMs >= tradeLastMs[team] + tradeGapMs[team])
            due = true;
    }
    if (!due || nowMs < tradeLookMs)
        return;
    tradeLookMs = nowMs + IN_MILLISECONDS;

    std::unordered_map<uint32, bool> realInCapital;
    std::unordered_map<uint32, std::vector<Player*>> capitalBots;
    {
        std::shared_lock<std::shared_mutex> playersLock(*HashMapHolder<Player>::GetLock());
        for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
        {
            if (!player || !player->IsInWorld() || !InCapital(player))
                continue;
            if (IsRealPlayer(player))
                realInCapital[player->GetTeamId()] = true;
            else if (FreeRandomBot(player))
                capitalBots[player->GetTeamId()].push_back(player);
        }
    }
    for (auto& [team, bots] : capitalBots)
    {
        if (bots.empty() || nowMs < tradeLastMs[team] + tradeGapMs[team])
            continue;
        if (!realInCapital[team] && !sPlayerbotAIConfig.coaLiveDebugIgnoreRealPlayer)
            continue;
        std::vector<uint64> ids;
        for (Player* b : bots)
            ids.push_back(b->GetGUID().GetRawValue());
        ReactOptions opt;
        opt.force = true;
        // A few tries: a bot still in its own cooldown, or with nothing to say, hands over to another.
        for (int tries = 0; tries < 4; ++tries)
        {
            size_t const i = PickSpeaker(bots.size(), ids, tradeSpeakers[team], rng);
            if (i == SIZE_MAX)
                break;
            if (TradeLine(bots[i], "z" + std::to_string(bots[i]->GetZoneId()), opt, nowMs))
            {
                // Counted when it is said (SayInTrade); until then, no second line is forced.
                tradeLastMs[team] = nowMs + 15000;
                break;
            }
        }
    }
}

// AiPlayerbot.CoaLive.ChannelQuestions.Enable: the open questions real players asked in a public channel, heard by the
// chat hook (any thread) and answered by the world thread (one bot each). Under liveLock.
struct ChannelAsk
{
    ObjectGuid player;
    uint32 channelId = 0;
    std::string channelName;
    CoaChanAsk::Topic topic = CoaChanAsk::Topic::None;
    std::string msg;      // the line, for the model (AiPlayerbot.CoaMind.Channels)
    bool bank = true;     // the bank may answer it (its own pace passed; a line that is no question: never)
};
std::vector<ChannelAsk> channelAsks;
CoaMindChannel::Gate channelGate;  // IA MIND+ in the channels: the paces of the model's answers, under liveLock
// IA MIND+: the channel a model answer of a bot to a player goes to (OrderKey -> name), under liveLock
std::unordered_map<uint64, std::string> mindChannelOf;
std::unordered_map<uint64, uint64> channelAskLast;  // player -> when a bot last took one of their questions (s)
std::unordered_map<std::string, uint64> channelAnswerLast;  // "c<team>|<channel>" -> last answer (s), world thread

// AiPlayerbot.CoaLive.LootNeedAsk: the open asks of the bots on loot rolls (CoaLootAskRules.h). Under liveLock.
CoaLootAsk::Book lootAsks;

// The bench's stand-in (AiPlayerbot.CoaLive.LootNeedAsk.TestPlayer): a character by its name, or "@leader", the leader
// of the group (the bench's groups are drawn at random, led by their tank).
bool LootAskStandIn(Player* player, Group* group)
{
    std::string const& test = sPlayerbotAIConfig.coaLiveLootNeedAskTestPlayer;
    if (test.empty())
        return false;
    if (test == "@leader")
        return group && group->GetLeaderGUID() == player->GetGUID();
    return player->GetName() == test;
}

// A real player for the asks, or the bench's stand-in.
bool LootAskPlayer(Player* player, Group* group)
{
    return IsRealPlayer(player) || LootAskStandIn(player, group);
}

// A real player's party or raid line (receiver null), or whisper to a bot: an answer to the asks it is part of.
void HearLootAnswer(Player* player, std::string const& msg, Player* receiver)
{
    CoaLootAsk::Answer const answer = CoaLootAsk::Classify(msg);
    if (answer == CoaLootAsk::Answer::None)
        return;
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    std::lock_guard<std::mutex> guard(liveLock);
    for (auto& [roll, ask] : lootAsks.All())
        if (!receiver || ask.bot == receiver->GetGUID().GetRawValue())
            CoaLootAsk::Hear(ask, player->GetGUID().GetRawValue(), answer, nowMs);
}

// AiPlayerbot.CoaLive.GreetReplies.Enable: a real player's hello in /say or in the Zone channel, heard by the chat
// hooks (any thread) and answered by the world thread (CoaGreetReplyRules.h). Under liveLock.
// Where a hello was said: /say, party chat, or a public channel (its id and name).
constexpr uint32 GREET_SAY = 0;
constexpr uint32 GREET_PARTY = 100;
struct GreetHeard
{
    ObjectGuid player;
    uint32 place = GREET_SAY;  // GREET_SAY, GREET_PARTY, or the channel id (1 Ascension, 3 Zone)
    std::string channelName;
};
std::vector<GreetHeard> greetsHeard;
std::unordered_map<std::string, uint64> greetLast;  // "<player>|<place>" and "#<channel>" -> last hello answered (s)

// true when the line was a hello (heard or not): the channel question path leaves it alone.
bool HearGreeting(Player* player, std::string const& msg, uint32 place, std::string const& channelName)
{
    if (!CoaWorldGuildRules::IsGreeting(msg))
        return false;
    uint64 const nowS = uint64(GameTime::GetGameTime().count());
    std::string const key = std::to_string(player->GetGUID().GetCounter()) + "|" + std::to_string(place);
    std::string const channelKey = "#" + std::to_string(player->GetTeamId()) + "|" + channelName;
    bool const channel = place != GREET_SAY && place != GREET_PARTY;
    std::lock_guard<std::mutex> guard(liveLock);
    auto const last = greetLast.find(key);
    if (!CoaGreetReply::PlayerMayGreet(last == greetLast.end() ? 0 : last->second, nowS) || greetsHeard.size() >= 64)
        return true;
    // A public channel answers one hello in CHANNEL_GAP_S: many players saying hello at once make no burst.
    if (channel)
    {
        auto const chan = greetLast.find(channelKey);
        if (!CoaGreetReply::ChannelMayGreet(chan == greetLast.end() ? 0 : chan->second, nowS))
            return true;
        greetLast[channelKey] = nowS;
    }
    greetLast[key] = nowS;
    if (greetLast.size() > 20000)
        greetLast.clear();
    greetsHeard.push_back({player->GetGUID(), place, channelName});
    return true;
}

// Two bots answer (one when only one is there): in /say the free bots of the player's faction within SAY_RANGE yards,
// in party chat the bots of its group, in Zone the free bots of its zone, in Ascension those of its faction. The
// lines of say_greet_reply, party_greet_reply or zone_greet_reply when the bank has them, else the guild's hello back.
void AnswerGreetings()
{
    std::vector<GreetHeard> heard;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        heard.swap(greetsHeard);
    }
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    for (GreetHeard const& g : heard)
    {
        Player* player = ObjectAccessor::FindConnectedPlayer(g.player);
        if (!player || !player->IsInWorld())
            continue;
        std::vector<Player*> hearers;
        if (g.place == GREET_PARTY)
        {
            if (Group* group = player->GetGroup())
                for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                    if (Player* member = ref->GetSource(); member && member != player && member->IsInWorld() &&
                                                           member->IsAlive() && GET_PLAYERBOT_AI(member) &&
                                                           !IsRealPlayer(member))
                        hearers.push_back(member);
        }
        else
        {
            std::shared_lock<std::shared_mutex> playersLock(*HashMapHolder<Player>::GetLock());
            for (auto const& [guid, bot] : ObjectAccessor::GetPlayers())
            {
                if (!bot || !FreeRandomBot(bot) || bot->GetTeamId() != player->GetTeamId())
                    continue;
                if (g.place == GREET_SAY && (bot->GetMap() != player->GetMap() ||
                                             !bot->IsWithinDist(player, CoaGreetReply::SAY_RANGE)))
                    continue;
                if (g.place == 3 && bot->GetZoneId() != player->GetZoneId())
                    continue;
                hearers.push_back(bot);
            }
        }
        uint32 const wanted = CoaGreetReply::Answers(hearers.size());
        std::string const scope = g.place == GREET_SAY || g.place == GREET_PARTY
                                      ? "g" + std::to_string(player->GetGUID().GetCounter())
                                      : "g" + std::to_string(player->GetTeamId()) + "|" + g.channelName;
        char const* const own = g.place == GREET_SAY     ? "say_greet_reply"
                                : g.place == GREET_PARTY ? "party_greet_reply"
                                                         : "zone_greet_reply";
        uint64 due = CoaGreetReply::FirstDueMs(nowMs, urand(0, 0x7fffffff));
        uint32 answered = 0;
        for (uint32 tried = 0; tried < 5 * wanted && answered < wanted && !hearers.empty(); ++tried)
        {
            uint32 const i = urand(0, hearers.size() - 1);
            Player* const bot = hearers[i];
            hearers[i] = hearers.back();
            hearers.pop_back();
            ReactOptions opt;
            opt.force = true;
            opt.dueAtMs = due;
            if (g.place == GREET_SAY)
                opt.sayNear = true;
            else if (g.place == GREET_PARTY)
                opt.sayParty = true;
            else
                opt.sayChannel = g.channelName;
            if (React(bot, own, player, scope, opt) || React(bot, "guild_greet_reply", player, scope, opt))
            {
                ++answered;
                due = CoaGreetReply::NextDueMs(due, urand(0, 0x7fffffff));
            }
        }
    }
}

// AiPlayerbot.CoaLive.DungeonChat.Enable: the bots of a real player's dungeon group talk in party chat now and then
// (CoaDungeonChatRules.h). The runs, by real player, under liveLock.
struct DunRun
{
    uint32 instance = 0;
    uint64 enterMs = 0;
    uint64 nextIdleMs = 0;
    bool inside = false;
};
std::unordered_map<uint64, DunRun> dunRuns;

// The bots of the player's group (random bots and alts alike), alive and in the world.
std::vector<Player*> GroupBots(Player* player, bool sameMap)
{
    std::vector<Player*> bots;
    if (Group* group = player->GetGroup())
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->GetSource(); member && member != player && member->IsInWorld() &&
                                                   member->IsAlive() && GET_PLAYERBOT_AI(member) &&
                                                   !IsRealPlayer(member) &&
                                                   (!sameMap || member->GetMap() == player->GetMap()))
                bots.push_back(member);
    return bots;
}

// `count` bots of the group say a line of `situation` in party chat, 3 to 6 s on, then 3 to 10 s apart.
void SayInParty(Player* player, std::vector<Player*> bots, char const* situation, uint32 count)
{
    std::string const scope = "d" + std::to_string(player->GetGUID().GetCounter());
    uint64 due = CoaDungeonChat::FirstDueMs(GameTime::GetGameTimeMS().count(), urand(0, 0x7fffffff));
    uint32 said = 0;
    while (said < count && !bots.empty())
    {
        uint32 const i = urand(0, bots.size() - 1);
        Player* const bot = bots[i];
        bots[i] = bots.back();
        bots.pop_back();
        ReactOptions opt;
        opt.force = true;
        opt.sayParty = true;
        opt.dueAtMs = due;
        if (React(bot, situation, player, scope, opt))
        {
            ++said;
            due = CoaDungeonChat::NextDueMs(due, urand(0, 0x7fffffff));
        }
    }
}

// A real player changed map: into a dungeon (not a raid), two bots of its group say hello; out of it after a run, two
// say thanks. A ghost on its way back (a death, released) is still in the run.
void DungeonChatMapChanged(Player* player)
{
    Map* map = player->GetMap();
    uint64 const key = player->GetGUID().GetRawValue();
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    char const* say = nullptr;
    if (map && map->IsNonRaidDungeon())
    {
        std::lock_guard<std::mutex> guard(liveLock);
        DunRun& run = dunRuns[key];
        if (CoaDungeonChat::NewEntrance(run.instance, run.enterMs, map->GetInstanceId(), nowMs))
        {
            run.instance = map->GetInstanceId();
            run.enterMs = nowMs;
            run.nextIdleMs = CoaDungeonChat::FirstIdleMs(nowMs, urand(0, 0x7fffffff));
            say = "dun_enter";
        }
        run.inside = true;
        if (dunRuns.size() > 20000)
            dunRuns.clear();
    }
    else if (player->IsAlive())
    {
        std::lock_guard<std::mutex> guard(liveLock);
        auto it = dunRuns.find(key);
        if (it != dunRuns.end() && it->second.inside)
        {
            it->second.inside = false;
            if (CoaDungeonChat::EndDue(it->second.enterMs, nowMs))
            {
                say = "dun_end";
                it->second.enterMs = 0;  // the next entrance, even into the same instance, is a new run
            }
        }
    }
    if (!say)
        return;
    std::vector<Player*> const bots = GroupBots(player, false);
    SayInParty(player, bots, say, CoaDungeonChat::Speakers(bots.size()));
}

// World thread, every 30 s: in each run, a line now and then (one bot), never while a member of the group fights.
void DungeonChatTick(uint64 nowMs)
{
    static uint64 nextTick = 0;
    if (nowMs < nextTick)
        return;
    nextTick = nowMs + 30000;
    std::vector<std::pair<uint64, DunRun>> runs;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        for (auto const& [key, run] : dunRuns)
            if (run.inside)
                runs.push_back({key, run});
    }
    for (auto const& [key, run] : runs)
    {
        Player* player = ObjectAccessor::FindConnectedPlayer(ObjectGuid(key));
        if (!player || !player->IsInWorld() || !player->GetMap() || player->GetMap()->GetInstanceId() != run.instance ||
            !player->GetGroup())
            continue;
        bool fighting = player->IsInCombat();
        std::vector<Player*> const bots = GroupBots(player, true);
        for (Player* bot : bots)
            fighting = fighting || bot->IsInCombat();
        if (bots.empty() || !CoaDungeonChat::IdleDue(run.nextIdleMs, nowMs, fighting))
            continue;
        {
            std::lock_guard<std::mutex> guard(liveLock);
            auto it = dunRuns.find(key);
            if (it == dunRuns.end())
                continue;
            it->second.nextIdleMs = CoaDungeonChat::NextIdleMs(nowMs, urand(0, 0x7fffffff));
        }
        SayInParty(player, bots, "dun_idle", 1);
    }
}

// AiPlayerbot.CoaLive.PlayerReplies.Enable: the bots answer what a real player does (CoaPlayerReplyRules.h).
std::unordered_map<std::string, uint64> replyLast;  // "<kind><player or group>" -> last answer (s), under liveLock
std::unordered_map<uint64, uint64> fallAt;          // real player -> a deadly fall (game ms), under liveLock
std::unordered_map<uint64, uint64> afkSince;        // real player -> away since (s), 0 once answered; world thread

bool ChatFeature(bool featureOn)
{
    return CoaChat::ChatFeatureOn(Enabled(), sPlayerbotAIConfig.coaLiveChatEnable, featureOn);
}
bool PlayerRepliesOn() { return ChatFeature(sPlayerbotAIConfig.coaLivePlayerReplies); }
bool GreetRepliesOn() { return ChatFeature(sPlayerbotAIConfig.coaLiveGreetReplies); }
bool ChannelQuestionsOn() { return ChatFeature(sPlayerbotAIConfig.coaLiveChannelQuestions); }
bool DungeonChatOn() { return ChatFeature(sPlayerbotAIConfig.coaLiveDungeonChat); }
bool LootNeedAskOn() { return ChatFeature(sPlayerbotAIConfig.coaLiveLootNeedAsk); }

// true, and the time kept, when `key` has cooled down.
bool ReplyAllowed(std::string const& key, uint32 cdS)
{
    uint64 const nowS = uint64(GameTime::GetGameTime().count());
    std::lock_guard<std::mutex> guard(liveLock);
    auto const it = replyLast.find(key);
    if (!CoaPlayerReply::CooledDown(it == replyLast.end() ? 0 : it->second, nowS, cdS))
        return false;
    replyLast[key] = nowS;
    if (replyLast.size() > 50000)
        replyLast.clear();
    return true;
}

std::string PlayerKey(Player* p) { return std::to_string(p->GetGUID().GetCounter()); }

// The bots (random bots and alts) next to a real player, alive, in its map within `range` yards.
std::vector<Player*> BotsNear(Player* player, float range, bool notFighting)
{
    std::vector<Player*> bots;
    std::shared_lock<std::shared_mutex> playersLock(*HashMapHolder<Player>::GetLock());
    for (auto const& [guid, bot] : ObjectAccessor::GetPlayers())
        if (bot && bot != player && bot->IsInWorld() && bot->IsAlive() && bot->GetMap() == player->GetMap() &&
            GET_PLAYERBOT_AI(bot) && !IsRealPlayer(bot) && bot->IsWithinDist(player, range) &&
            (!notFighting || !bot->IsInCombat()))
            bots.push_back(bot);
    return bots;
}

// Another real player than `player` within `range` yards (a /say between players, not to the bots).
bool RealPlayerNear(Player* player, float range)
{
    std::shared_lock<std::shared_mutex> playersLock(*HashMapHolder<Player>::GetLock());
    for (auto const& [guid, other] : ObjectAccessor::GetPlayers())
        if (other && other != player && other->IsInWorld() && other->GetMap() == player->GetMap() &&
            IsRealPlayer(other) && other->IsWithinDist(player, range))
            return true;
    return false;
}

// `count` of `bots` (the first ones when `inOrder`, else drawn) say `situation` about `subject`, 3 to 6 s on, then 3 to
// 10 s apart, with the options of `base`.
uint32 BotsReply(std::vector<Player*> bots, char const* situation, Player* subject, std::string const& scope,
                 uint32 count, ReactOptions base, bool inOrder)
{
    uint64 due = CoaDungeonChat::FirstDueMs(GameTime::GetGameTimeMS().count(), urand(0, 0x7fffffff));
    uint32 said = 0;
    while (said < count && !bots.empty())
    {
        uint32 const i = inOrder ? 0 : urand(0, bots.size() - 1);
        Player* const bot = bots[i];
        bots.erase(bots.begin() + i);
        ReactOptions opt = base;
        opt.force = true;
        opt.dueAtMs = due;
        if (React(bot, situation, subject, scope, opt))
        {
            ++said;
            due = CoaDungeonChat::NextDueMs(due, urand(0, 0x7fffffff));
        }
    }
    return said;
}

// A wave, a hello, a bow, a thank-you, a cheer or a hug of a real player at a bot (or next to bots): two bots give it
// back, the one it was aimed at first, each with a line.
void EmoteAtBots(Player* player, uint32 textEmote, ObjectGuid target)
{
    uint32 const back = CoaPlayerReply::EmoteBack(textEmote);
    if (!back)
        return;
    std::vector<Player*> nearBots = BotsNear(player, 10.0f, true);
    if (nearBots.empty())
        return;
    std::stable_partition(nearBots.begin(), nearBots.end(), [&](Player* b) { return b->GetGUID() == target; });
    std::vector<Player*> bots;
    for (Player* b : nearBots)
        if (bots.size() < 2 && ReplyAllowed("eb" + PlayerKey(b), CoaPlayerReply::EMOTE_BOT_CD_S))
            bots.push_back(b);
    if (bots.empty() || !ReplyAllowed("e" + PlayerKey(player), CoaPlayerReply::EMOTE_PLAYER_CD_S))
        return;
    ReactOptions opt;
    opt.sayNear = true;
    opt.emote = back;
    BotsReply(bots, "emote_reply", player, "e" + PlayerKey(player), CoaPlayerReply::Speakers(bots.size(), false), opt,
              true);
}

// A real player died: two bots near it (out of a fight) say a word; a deadly fall has its own lines.
void PlayerDiedNear(Player* player)
{
    bool fall = false;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        auto const it = fallAt.find(player->GetGUID().GetRawValue());
        fall = it != fallAt.end() && GameTime::GetGameTimeMS().count() < it->second + 2000;
        if (it != fallAt.end())
            fallAt.erase(it);
    }
    char const* const situation = fall ? "fall_death" : "player_died_near";
    std::vector<Player*> const bots = BotsNear(player, 30.0f, true);
    if (bots.empty() ||
        !ReplyAllowed((fall ? "f" : "d") + PlayerKey(player), fall ? CoaPlayerReply::FALL_CD_S : CoaPlayerReply::DIED_CD_S))
        return;
    ReactOptions opt;
    opt.sayNear = true;
    BotsReply(bots, situation, player, "d" + PlayerKey(player), CoaPlayerReply::Speakers(bots.size(), false), opt);
}

// A member of a dungeon group with a real player died: when every member in the instance is dead, two bots say a word
// about the wipe in party chat.
void CheckWipe(Player* dead)
{
    Group* group = dead->GetGroup();
    Map* map = dead->GetMap();
    if (!group || !map || !map->IsNonRaidDungeon())
        return;
    Player* real = nullptr;
    std::vector<Player*> bots;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || !member->IsInWorld() || member->GetMap() != map)
            continue;
        if (member->IsAlive() && member != dead)
            return;  // someone stands: no wipe
        if (IsRealPlayer(member))
            real = member;
        else if (GET_PLAYERBOT_AI(member))
            bots.push_back(member);
    }
    if (!real || bots.empty() || !ReplyAllowed("w" + std::to_string(group->GetGUID().GetCounter()), CoaPlayerReply::WIPE_CD_S))
        return;
    ReactOptions opt;
    opt.sayParty = true;
    BotsReply(bots, "dun_wipe", real, "w" + std::to_string(group->GetGUID().GetCounter()),
              CoaPlayerReply::Speakers(bots.size(), false), opt);
}

// A fine drop of a real player in a group with bots: two bots congratulate it in party chat. True when said.
bool FineDropOfPlayer(Player* player, Item* item)
{
    ItemTemplate const* proto = item->GetTemplate();
    if (!CoaPlayerReply::FineDrop(proto->Quality, player->GetLevel()) || !player->GetGroup())
        return false;
    std::vector<Player*> const bots = GroupBots(player, true);
    if (bots.empty())
        return false;
    ReactOptions opt;
    opt.sayParty = true;
    opt.extra["item"] = ChatHelper::FormatItem(proto);
    return BotsReply(bots, "group_epic_loot", player, "l" + PlayerKey(player), CoaPlayerReply::Speakers(bots.size(), false),
                     opt) > 0;
}

// An insult of a real player at `bot`: one calm, dry whisper back, once in 30 minutes; the rest is ignored.
void InsultedBy(Player* bot, Player* player)
{
    if (!ReplyAllowed("i" + PlayerKey(player), CoaPlayerReply::INSULT_CD_S))
        return;
    ReactOptions opt;
    opt.sayWhisper = true;
    BotsReply({bot}, "insult_reply", player, "i" + PlayerKey(player), 1, opt);
}

// The real players away in a group with bots (every 30 s from the world thread): after 3 minutes, one bot of the
// group says it will wait, once per time away.
void AfkTick(uint64 nowMs)
{
    static uint64 nextTick = 0;
    if (nowMs < nextTick)
        return;
    nextTick = nowMs + 30000;
    uint64 const nowS = nowMs / 1000;
    std::vector<Player*> away;
    {
        std::shared_lock<std::shared_mutex> playersLock(*HashMapHolder<Player>::GetLock());
        for (auto const& [guid, p] : ObjectAccessor::GetPlayers())
            if (p && p->IsInWorld() && IsRealPlayer(p) && p->GetGroup())
            {
                uint64 const key = p->GetGUID().GetRawValue();
                if (!p->isAFK())
                    afkSince.erase(key);
                else if (!afkSince.count(key))
                    afkSince[key] = nowS;
                else if (afkSince[key] && nowS >= afkSince[key] + CoaPlayerReply::AFK_AFTER_S)
                {
                    afkSince[key] = 0;  // answered for this time away
                    away.push_back(p);
                }
            }
    }
    if (afkSince.size() > 20000)
        afkSince.clear();
    for (Player* p : away)
    {
        std::vector<Player*> const bots = GroupBots(p, false);
        ReactOptions opt;
        opt.sayParty = true;
        BotsReply(bots, "player_afk", p, "a" + PlayerKey(p), CoaPlayerReply::Speakers(bots.size(), true), opt);
    }
}

void HearChannelQuestion(Player* player, std::string const& msg, ::Channel* channel)
{
    uint32 const id = channel->GetChannelId();
    if (id != 1 && id != 2 && id != 3 && id != 26)  // Ascension, Newcomers, Zone, LookingForGroup
        return;
    CoaChanAsk::Topic const topic = CoaChanAsk::Classify(msg);
    // IA MIND+ (AiPlayerbot.CoaMind.Channels): a line that is no question may still name a bot (looked for once, at
    // the world update); the model's own paces are in AnswerChannelQuestions.
    bool const mindOn = sPlayerbotAIConfig.coaMindChannels;
    if (topic == CoaChanAsk::Topic::None && !mindOn)
        return;
    uint64 const nowS = uint64(GameTime::GetGameTime().count());
    uint64 const key = player->GetGUID().GetRawValue();
    std::lock_guard<std::mutex> guard(liveLock);
    if (!mindHandler && topic == CoaChanAsk::Topic::None)
        return;
    auto const last = channelAskLast.find(key);
    bool const bankMay = topic != CoaChanAsk::Topic::None &&
                         CoaChanAsk::PlayerMayAsk(last == channelAskLast.end() ? 0 : last->second, nowS);
    if ((!bankMay && !(mindOn && mindHandler)) || channelAsks.size() >= 64)
        return;
    if (bankMay)
    {
        channelAskLast[key] = nowS;
        if (channelAskLast.size() > 20000)
            channelAskLast.clear();
    }
    channelAsks.push_back({player->GetGUID(), id, channel->GetName(), topic, msg, bankMay});
}

// One bot of the player's faction that hears that channel (for Zone, one in the player's zone) answers.
void AnswerChannelQuestions()
{
    std::vector<ChannelAsk> asks;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        asks.swap(channelAsks);
    }
    for (ChannelAsk const& ask : asks)
    {
        Player* player = ObjectAccessor::FindConnectedPlayer(ask.player);
        if (!player || !player->IsInWorld())
            continue;
        std::vector<Player*> hearers;
        {
            std::shared_lock<std::shared_mutex> playersLock(*HashMapHolder<Player>::GetLock());
            for (auto const& [guid, bot] : ObjectAccessor::GetPlayers())
                if (bot && FreeRandomBot(bot) && bot->GetTeamId() == player->GetTeamId() &&
                    (ask.channelId != 3 || bot->GetZoneId() == player->GetZoneId()))
                    hearers.push_back(bot);
        }
        if (hearers.empty())
            continue;
        // IA MIND+ first (AiPlayerbot.CoaMind.Channels): one bot, the model; else the bank, as before.
        // A paced question while the model is ready gets no bank line (CoaMindChannel::BankAfter).
        if (sPlayerbotAIConfig.coaMindChannels &&
            !CoaMindChannel::BankAfter(
                ChannelMind(player, ask.channelName, ask.msg, ask.topic != CoaChanAsk::Topic::None, hearers)))
            continue;
        if (!ask.bank)
            continue;
        // A real player's question gets its answer: no chance roll, no scope pace of the bank (the player and the
        // channel have theirs, CoaChanAskRules.h), and the first of a few bots out of its own cooldown speaks.
        std::string const scope = "c" + std::to_string(player->GetTeamId()) + "|" + ask.channelName;
        uint64 const nowS = uint64(GameTime::GetGameTime().count());
        auto const last = channelAnswerLast.find(scope);
        if (!CoaChanAsk::ChannelMayAnswer(last == channelAnswerLast.end() ? 0 : last->second, nowS))
            continue;
        ReactOptions opt;
        opt.sayChannel = ask.channelName;
        opt.force = true;
        char const* situation = ask.topic == CoaChanAsk::Topic::Class ? "chan_class" : "chan_question";
        // The class question gets up to two answers (ClassAnswers), each from another bot: the second names another
        // class, 4 to 12 seconds after the first. A bank with "chan_class_2" lines gives the second its own lines,
        // which may name the first answer's class (%class1); without them it is a second opinion of "chan_class".
        uint32 const wanted = CoaChanAsk::AnswersWanted(ask.topic, sPlayerbotAIConfig.coaLiveChannelClassAnswers,
                                                        hearers.size());
        uint32 answered = 0;
        ReactOptions::Said first;
        for (uint32 tried = 0; tried < CoaChanAsk::BOTS_TRIED * wanted && answered < wanted && !hearers.empty();
             ++tried)
        {
            uint32 const i = urand(0, hearers.size() - 1);
            Player* const bot = hearers[i];
            hearers[i] = hearers.back();
            hearers.pop_back();
            bool said = false;
            if (!answered)
            {
                opt.said = &first;
                said = React(bot, situation, player, scope, opt);
            }
            else
            {
                ReactOptions second = opt;
                second.said = nullptr;
                second.avoidLead = first.lead;
                second.dueAtMs = CoaChanAsk::SecondDueMs(first.dueMs, urand(0, 0x7fffffff));
                second.extra["class1"] = first.lead;
                said = (ask.topic == CoaChanAsk::Topic::Class && React(bot, "chan_class_2", player, scope, second)) ||
                       React(bot, situation, player, scope, second);
            }
            if (said)
            {
                channelAnswerLast[scope] = nowS;
                ++answered;
            }
        }
    }
}

void ChannelTimers(uint64 nowMs)
{
    if (nowMs < nextChannelTick)
        return;
    nextChannelTick = nowMs + CHANNEL_TICK_MS;

    std::unordered_map<uint32, uint32> realByZone, realByGuild;
    std::unordered_map<uint32, std::vector<Player*>> botsByZone, botsByGuild;
    std::unordered_map<uint32, uint32> realByTeam;              // night bank: the world channel
    std::unordered_map<uint32, std::vector<Player*>> botsByTeam;
    std::shared_lock<std::shared_mutex> playersLock(*HashMapHolder<Player>::GetLock());
    for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
    {
        if (!player || !player->IsInWorld())
            continue;
        if (IsRealPlayer(player))
        {
            ++realByZone[player->GetZoneId()];
            ++realByTeam[player->GetTeamId()];
            if (player->GetGuildId())
                ++realByGuild[player->GetGuildId()];
        }
        else if (FreeRandomBot(player))
        {
            botsByZone[player->GetZoneId()].push_back(player);
            if (NightOn())
                botsByTeam[player->GetTeamId()].push_back(player);
            if (player->GetGuildId())
                botsByGuild[player->GetGuildId()].push_back(player);
        }
    }

    // Bench only (hidden key): a real player stands in every capital that has bots.
    if (sPlayerbotAIConfig.coaLiveDebugIgnoreRealPlayer)
        for (auto const& [zone, bots] : botsByZone)
            if (AreaTableEntry const* area = sAreaTableStore.LookupEntry(zone); area && (area->flags & AREA_FLAG_CAPITAL))
                realByZone.try_emplace(zone, 1);

    uint8 const locale = BotLocale();
    auto pick = [](std::vector<Player*> const& v) { return v[urand(0, v.size() - 1)]; };
    for (auto const& [zone, real] : realByZone)
    {
        auto it = botsByZone.find(zone);
        if (it == botsByZone.end() || it->second.empty())
            continue;
        ReactOptions opt;
        // A realm with one player is the usual case: the bots of the zone count too (ten for one player), or the
        // channels of a solo realm stayed at a third of their pace (a Trade line every 13 minutes).
        opt.populationFactor = PopulationFactor(real + uint32(it->second.size()) / 10);
        std::string const scope = "z" + std::to_string(zone);

        React(pick(it->second), "general_chat", nullptr, scope, opt);
        if (NightOn())
        {
            React(pick(it->second), "night_zone", nullptr, scope, opt);
            PlayThread(it->second, CH_GENERAL, scope, opt.populationFactor);
        }

        Player* bot = pick(it->second);
        if (InCapital(bot))
            TradeLine(bot, scope, opt, nowMs);

        bot = pick(it->second);
        ReactOptions lfg = opt;
        if (LfgValues(bot, locale, lfg.extra))
            React(bot, urand(0, 1) ? "lfg_lfm" : "lfg_lfg", nullptr, "lfg" + std::to_string(bot->GetTeamId()), lfg);
    }

    // Night bank: the world channel of each faction that has a real player online (or the bench key).
    for (auto const& [team, bots] : botsByTeam)
    {
        auto real = realByTeam.find(team);
        if (bots.empty() || (real == realByTeam.end() && !sPlayerbotAIConfig.coaLiveDebugIgnoreRealPlayer))
            continue;
        ReactOptions opt;
        opt.populationFactor = PopulationFactor((real == realByTeam.end() ? 1 : real->second) + uint32(bots.size()) / 10);
        std::string const scope = "w" + std::to_string(team);
        React(pick(bots), "night_world", nullptr, scope, opt);
        PlayThread(bots, CH_WORLD, scope, opt.populationFactor);
    }

    for (auto const& [guildId, real] : realByGuild)
    {
        auto it = botsByGuild.find(guildId);
        if (it == botsByGuild.end() || it->second.empty())
            continue;
        ReactOptions opt;
        opt.populationFactor = PopulationFactor(real);
        React(pick(it->second), "guild_idle", nullptr, "g" + std::to_string(guildId), opt);
    }
}

// ---------------------------------------------------------------- guild events

bool ReadsGuildChat(Player* player)
{
    return player && player->GetSession() &&
           CoaLive::ReadsGuildChat(player->GetSession()->IsBot(), GET_PLAYERBOT_AI(player) != nullptr);
}

uint32 RealOnlineInGuild(uint32 guildId, Player* except)
{
    uint32 n = 0;
    std::shared_lock<std::shared_mutex> playersLock(*HashMapHolder<Player>::GetLock());
    for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
        if (player && player != except && player->IsInWorld() && player->GetGuildId() == guildId && ReadsGuildChat(player))
            ++n;
    return n;
}

// Another random bot of the guild, online and free to type.
Player* GuildBot(uint32 guildId, Player* except)
{
    std::vector<Player*> bots;
    std::shared_lock<std::shared_mutex> playersLock(*HashMapHolder<Player>::GetLock());
    for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
        if (player && player != except && player->GetGuildId() == guildId && FreeRandomBot(player))
            bots.push_back(player);
    return bots.empty() ? nullptr : bots[urand(0, bots.size() - 1)];
}

// Guild events seen on a map thread wait for the world thread, where the guild's members can be looked at.
struct GuildEvent
{
    std::string situation;  // guild_levelup, guild_loot, guild_self_loot
    uint32 guildId = 0;
    ObjectGuid who;
    uint32 itemId = 0;
    uint32 level = 0;  // guild_levelup: the round level reached, not the one above it
};
std::vector<GuildEvent> guildEvents;

void NoteGuildEvent(GuildEvent e)
{
    std::lock_guard<std::mutex> guard(liveLock);
    if (guildEvents.size() < 256)
        guildEvents.push_back(std::move(e));
}

void PlayGuildEvents()
{
    std::vector<GuildEvent> events;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        events.swap(guildEvents);
    }
    for (GuildEvent const& e : events)
    {
        Player* who = ObjectAccessor::FindPlayer(e.who);
        if (!who || !RealOnlineInGuild(e.guildId, nullptr))
            continue;
        ReactOptions opt;
        if (ItemTemplate const* proto = e.itemId ? sObjectMgr->GetItemTemplate(e.itemId) : nullptr)
            opt.extra["item"] = ChatHelper::FormatItem(proto);
        if (e.level)
            opt.extra["level"] = std::to_string(e.level);
        std::string const scope = "g" + std::to_string(e.guildId);
        if (e.situation == "guild_self_loot")
            React(who, e.situation, nullptr, scope, opt);
        else if (Player* bot = GuildBot(e.guildId, who))
            React(bot, e.situation, who, scope, opt);
    }
}

void Load()
{
    // Off: nothing read at all, as before 3.0 (a database without the CoA Live tables starts the same).
    if (!sPlayerbotAIConfig.coaLiveEnable)
    {
        std::lock_guard<std::mutex> guard(liveLock);
        bank = nullptr;
        botRings.clear();
        channelRings.clear();
        return;
    }
    // On but a table or a column is missing (the 3.0 SQL not applied): the core would abort the server on the
    // query, so each table is checked first. No bank, said once, the bots stay quiet and the server starts.
    bool const tablesOk =
        CoaDbCheck::Require("CoA Live", "playerbots_coa_live_rules",
                            {"situation", "chance_pct", "delay_min_ms", "delay_max_ms", "bot_cd_s", "scope_cd_s",
                             "scope_per_10min", "need_player"}) &&
        CoaDbCheck::Require("CoA Live", "playerbots_coa_live_lines",
                            {"id", "situation", "channel", "locale", "level_band", "emote", "text", "w_lazy",
                             "w_quester", "w_wanderer", "w_trader", "w_pvp", "rare"}) &&
        CoaDbCheck::Require("CoA Live", "playerbots_coa_live_intents", {"locale", "priority", "intent", "keywords"}) &&
        CoaDbCheck::Require("CoA Live", "playerbots_coa_live_slang", {"locale", "full", "short"});
    if (!tablesOk)
    {
        std::lock_guard<std::mutex> guard(liveLock);
        bank = nullptr;
        return;
    }
    auto loaded = std::make_shared<Bank>();
    if (QueryResult r = PlayerbotsDatabase.Query(
            "SELECT situation, chance_pct, delay_min_ms, delay_max_ms, bot_cd_s, scope_cd_s, scope_per_10min, "
            "need_player FROM playerbots_coa_live_rules"))
        do
        {
            Field* f = r->Fetch();
            Rule rule;
            rule.chancePct = f[1].Get<uint8>();
            rule.delayMinMs = f[2].Get<uint16>();
            rule.delayMaxMs = f[3].Get<uint16>();
            rule.botCdS = f[4].Get<uint16>();
            rule.scopeCdS = f[5].Get<uint16>();
            rule.scopePer10Min = f[6].Get<uint8>();
            rule.needPlayer = f[7].Get<uint8>() != 0;
            loaded->rules[f[0].Get<std::string>()] = rule;
        } while (r->NextRow());

    if (QueryResult r = PlayerbotsDatabase.Query(
            "SELECT id, situation, channel, locale, level_band, emote, text, w_lazy, w_quester, w_wanderer, w_trader, "
            "w_pvp, rare FROM playerbots_coa_live_lines"))
        do
        {
            Field* f = r->Fetch();
            Line line;
            line.id = f[0].Get<uint32>();
            line.situation = f[1].Get<std::string>();
            line.channel = f[2].Get<uint8>();
            line.locale = f[3].Get<uint8>();
            line.levelBand = f[4].Get<uint8>();
            line.emote = f[5].Get<uint16>();
            line.text = f[6].Get<std::string>();
            for (uint8 i = 0; i < ARCH_COUNT; ++i)
                line.weight[i] = f[7 + i].Get<uint8>();
            line.rare = f[12].Get<uint8>() != 0;
            loaded->Add(std::move(line));
        } while (r->NextRow());

    if (QueryResult r = PlayerbotsDatabase.Query("SELECT locale, priority, intent, keywords FROM playerbots_coa_live_intents"))
        do
        {
            Field* f = r->Fetch();
            loaded->AddIntent(f[0].Get<uint8>(), f[1].Get<uint8>(), f[2].Get<std::string>(), f[3].Get<std::string>());
        } while (r->NextRow());

    if (QueryResult r = PlayerbotsDatabase.Query("SELECT locale, full, short FROM playerbots_coa_live_slang"))
        do
        {
            Field* f = r->Fetch();
            loaded->AddSlang(f[0].Get<uint8>(), f[1].Get<std::string>(), f[2].Get<std::string>());
        } while (r->NextRow());

    // The night bank (AiPlayerbot.CoaLive.NightBank.Enable): its single lines into the bank, its conversations aside.
    if (sPlayerbotAIConfig.coaLiveNightBankEnable &&
        CoaDbCheck::Require("CoA Live night bank", "playerbots_coa_night_lines",
                            {"id", "channel", "event", "locale", "race", "class", "level_band", "zone", "thread", "step",
                             "speaker", "weight", "text"}))
    {
        uint32 singles = 0;
        std::map<std::tuple<uint8, uint8, uint32>, Thread> threads;  // (channel, locale, thread) -> steps in order
        if (QueryResult r = PlayerbotsDatabase.Query(
                "SELECT id, channel, event, locale, race, class, level_band, zone, thread, step, speaker, weight, text "
                "FROM playerbots_coa_night_lines ORDER BY thread, step"))
            do
            {
                Field* f = r->Fetch();
                uint8 const channel = f[1].Get<uint8>();
                std::string const event = f[2].Get<std::string>();
                uint8 const locale = f[3].Get<uint8>();
                uint32 const thread = f[8].Get<uint32>();
                if (thread)
                {
                    Thread& t = threads[{channel, locale, thread}];
                    t.race = f[4].Get<uint8>();
                    t.cls = f[5].Get<uint8>();
                    t.levelBand = f[6].Get<uint8>();
                    t.zone = f[7].Get<uint32>();
                    t.steps.push_back({ThreadSpeaker(f[10].Get<uint8>()), f[12].Get<std::string>()});
                    continue;
                }
                std::string const situation = NightSituation(channel, event);
                if (situation.empty())
                    continue;
                Line line;
                line.id = 0x80000000u | f[0].Get<uint32>();  // apart from the live lines' ids (the no-repeat rings)
                line.situation = situation;
                line.channel = channel;
                line.locale = locale;
                line.race = f[4].Get<uint8>();
                line.cls = f[5].Get<uint8>();
                line.levelBand = f[6].Get<uint8>();
                line.zone = f[7].Get<uint32>();
                line.text = NightSelfLfg(event, f[12].Get<std::string>());
                uint8 const weight = f[11].Get<uint8>();
                for (uint8 i = 0; i < ARCH_COUNT; ++i)
                    line.weight[i] = weight;
                loaded->Add(std::move(line));
                ++singles;
            } while (r->NextRow());
        for (auto& [key, t] : threads)
            if (std::get<0>(key) == CH_GENERAL || std::get<0>(key) == CH_WORLD || std::get<0>(key) == CH_PARTY)
                loaded->threads[std::get<0>(key)][std::get<1>(key)].push_back(std::move(t));
        AddNightRules(*loaded);
        LOG_INFO("server.loading", ">> CoA Live night bank: {} lines, {} conversations", singles, threads.size());
    }

    LOG_INFO("server.loading", ">> CoA Live: {} lines, {} situations{}", loaded->LineCount(), loaded->rules.size(),
             sPlayerbotAIConfig.coaLiveEnable ? "" : " (off: AiPlayerbot.CoaLive.Enable = 0)");

    std::lock_guard<std::mutex> guard(liveLock);
    // Each new version of the bank deletes and inserts its lines again: their ids change, the rings start over.
    bank = loaded->LineCount() ? std::shared_ptr<Bank const>(std::move(loaded)) : nullptr;
    botRings.clear();
    channelRings.clear();
}

class CoaLivePlayerScript : public PlayerScript
{
public:
    CoaLivePlayerScript()
        : PlayerScript("CoaLivePlayerScript",
                       {PLAYERHOOK_ON_LEVEL_CHANGED, PLAYERHOOK_ON_DUEL_END, PLAYERHOOK_ON_PLAYER_ENTER_COMBAT,
                        PLAYERHOOK_ON_LOGIN, PLAYERHOOK_ON_LOGOUT, PLAYERHOOK_ON_LOOT_ITEM, PLAYERHOOK_ON_GIVE_EXP,
                        PLAYERHOOK_ON_CREATURE_KILL, PLAYERHOOK_ON_PLAYER_KILLED_BY_CREATURE,
                        PLAYERHOOK_ON_MAP_CHANGED, PLAYERHOOK_CAN_PLAYER_USE_CHANNEL_CHAT,
                        PLAYERHOOK_CAN_PLAYER_USE_GROUP_CHAT, PLAYERHOOK_CAN_PLAYER_USE_PRIVATE_CHAT,
                        PLAYERHOOK_CAN_PLAYER_USE_GUILD_CHAT,  // IA MIND+ in guild chat (never called without it)
                        PLAYERHOOK_CAN_PLAYER_USE_CHAT, PLAYERHOOK_ON_TEXT_EMOTE, PLAYERHOOK_ON_PLAYER_JUST_DIED,
                        PLAYERHOOK_ON_PLAYER_ENVIRONMENTAL_DAMAGE})
    {
    }

    // A bot dings in front of a real player; a real player dings next to random bots or in their group.
    void OnPlayerLevelChanged(Player* player, uint8 oldLevel) override
    {
        if (player && player->GetLevel() > oldLevel)
            CoaPet::OnLevelUp(player);  // an alt's class book ("pet auto on"), with or without CoA Live
        if (!Enabled() || !player || player->GetLevel() <= oldLevel)
            return;

        std::string const scope = "l" + std::to_string(player->GetGUID().GetCounter());
        if (uint32 guildId = player->GetGuildId())
            if (uint32 const milestone =
                    GuildMilestone(oldLevel, player->GetLevel(), sPlayerbotAIConfig.coaLiveGuildLevelUpStep))
                NoteGuildEvent({"guild_levelup", guildId, player->GetGUID(), 0, milestone});
        if (IsRandom(player))
        {
            // Night bank: a ding in a dungeon group with a real player is said to the group.
            if (NightOn() && player->GetMap()->IsDungeon() && GroupHasRealPlayer(player) &&
                React(player, "night_dgn_levelup", nullptr, scope))
                return;
            if (!RealPlayersNear(player, HEAR_RANGE).empty())
                React(player, "levelup_self", nullptr, scope);
            return;
        }
        if (!IsRealPlayer(player))
            return;

        std::list<Player*> bots;
        Acore::AnyPlayerInObjectRangeCheck check(player, HEAR_RANGE, true, true);
        Acore::PlayerListSearcher<Acore::AnyPlayerInObjectRangeCheck> searcher(player, bots, check);
        Cell::VisitObjects(player, searcher, HEAR_RANGE);
        for (Player* bot : bots)
            if (bot != player && IsRandom(bot) && !bot->IsInCombat() &&
                React(bot, "levelup_seen", player, scope))
                return;  // one congratulation is enough; the pace of the scope keeps the others quiet
    }

    void OnPlayerDuelEnd(Player* winner, Player* loser, DuelCompleteType type) override
    {
        if (!Enabled() || type != DUEL_WON || !winner || !loser)
            return;
        // Someone real must see it: one of the duellists, or a player watching.
        bool const watched = IsRealPlayer(winner) || IsRealPlayer(loser) || !RealPlayersNear(winner, HEAR_RANGE).empty();
        if (!watched)
            return;
        std::string const scope = "d" + std::to_string(winner->GetGUID().GetCounter());
        if (IsRandom(winner))
            React(winner, "duel_won", loser, scope + "w");
        if (IsRandom(loser))
            React(loser, "duel_lost", winner, scope + "l");
    }

    // World thread. A real player logs in: a bot of the guild says hello. A random bot logs in in front of the
    // guild's real players: it says hello itself (OnGuildLogin). A bot has no PlayerbotAI yet here.
    void OnPlayerLogin(Player* player) override
    {
        if (!Enabled() || !player || !player->GetGuildId())
            return;
        uint32 const guildId = player->GetGuildId();
        std::string const scope = "g" + std::to_string(guildId);
        bool const reader = ReadsGuildChat(player);
        bool const random = !reader && IsRandom(player);
        GuildLogin const says = OnGuildLogin(reader, random, random && RealOnlineInGuild(guildId, player));
        if (says == GuildLogin::Greeted)
        {
            if (Player* bot = GuildBot(guildId, player))
                React(bot, "guild_login", player, scope);
        }
        else if (says == GuildLogin::SaysHello)
        {
            // Logged in a moment ago: the line waits for the bot to be in the world (React needs it there).
            ReactOptions opt;
            React(player, "guild_self_login", nullptr, scope, opt);
        }
    }

    // Nothing is said from here: the core has already freed the player's social list (RemovePlayerSocial comes
    // before OnPlayerLogout), and a guild line read it for every member, the one leaving too (a server crash,
    // 14/11). The goodbye is said before the logout, by CoaLive::BeforeBotLogout.
    void OnPlayerLogout(Player* player) override
    {
        if (!player)
            return;
        {
            std::lock_guard<std::mutex> guard(liveLock);
            fishingUntil.erase(player->GetGUID().GetRawValue());  // a bot gone is no longer at the water
        }
        CoaPetRevive::Forget(player->GetGUID().GetCounter());  // its pet tries (PetRevive)
        CoaNecroMinions::Forget(player->GetGUID().GetCounter());
        {
            std::lock_guard<std::mutex> guard(joinedLock);  // a bot's logout runs on its map thread
            tradeJoined.erase(player->GetGUID().GetRawValue());
            worldJoined.erase(player->GetGUID().GetRawValue());  // its channels are left with it: join again next time
        }
    }

    // A guild member loots a rare item or better.
    void OnPlayerLootItem(Player* player, Item* item, uint32 /*count*/, ObjectGuid /*lootguid*/) override
    {
        // A fine drop of a real player: two bots of its group congratulate it, and the night bank's nod is not said
        // on top (AiPlayerbot.CoaLive.PlayerReplies.Enable).
        bool const congratulated = PlayerRepliesOn() && player && item && item->GetTemplate() && IsRealPlayer(player) &&
                                   FineDropOfPlayer(player, item);
        if (!congratulated)
            NightLoot(player, item);
        if (!Enabled() || !player || !item || !player->GetGuildId() || !item->GetTemplate() ||
            item->GetTemplate()->Quality < ITEM_QUALITY_RARE)
            return;
        bool const self = IsRandom(player);
        if (!self && !IsRealPlayer(player))
            return;
        NoteGuildEvent({self ? "guild_self_loot" : "guild_loot", player->GetGuildId(), player->GetGUID(),
                        item->GetEntry()});
    }

    // The launch of a new realm: each random bot levels at a pace of its own (fast, mass, late), always the same,
    // and catches up with the human players when behind (CoaCatchUp). A bot in a group with a real player keeps
    // the normal rate and follows its group; never an alt nor an addclass bot. The simulated dungeons give their
    // experience through GiveXP, so this rule too.
    void OnPlayerGiveXP(Player* player, uint32& amount, Unit* /*victim*/, uint8 /*xpSource*/) override
    {
        if (!sPlayerbotAIConfig.coaFreshStartEnable || !player || !amount || !IsRandom(player) ||
            sRandomPlayerbotMgr.IsAddclassBot(player) || GroupHasRealPlayer(player))
            return;
        amount = static_cast<uint32>(uint64(amount) * CoaCatchUp::XpPercent(player) / 100);
    }

    // A bot pulls a boss in a group with a real player.
    void OnPlayerEnterCombat(Player* player, Unit* enemy) override
    {
        if (!Enabled() || !player || !enemy || !IsRandom(player))
            return;
        Creature* creature = enemy->ToCreature();
        if (!creature || !(creature->IsDungeonBoss() || creature->isWorldBoss()) || !GroupHasRealPlayer(player))
            return;
        ReactOptions opt;
        opt.boss = creature;
        std::string const scope = "g" + std::to_string(player->GetGroup()->GetGUID().GetCounter());
        if (!React(player, "boss_pull", nullptr, scope, opt) && NightOn())
            React(player, "night_dgn_pull_big", nullptr, scope, opt);
    }

    // The Trade pace counts the players' own Trade lines too (they are let through as before).
    // An open question of a real player in a public channel (AiPlayerbot.CoaLive.ChannelQuestions.Enable).
    bool OnPlayerCanUseChat(Player* player, uint32 /*type*/, uint32 lang, std::string& msg, ::Channel* channel) override
    {
        if (lang == LANG_ADDON)
            return true;  // an addon's message (DBM, SquidBotsLite...): never a line a player said
        if (Enabled() && player && channel && channel->GetChannelId() == COA_TRADE_CHANNEL_ID && IsRealPlayer(player))
            NoteTrade(player);
        // A hello in the Zone (id 3) or Ascension (id 1) channel gets a hello back (AiPlayerbot.CoaLive.GreetReplies).
        bool greeted = false;
        if (GreetRepliesOn() && player && channel &&
            (channel->GetChannelId() == 3 || channel->GetChannelId() == 1) && IsRealPlayer(player))
            greeted = HearGreeting(player, msg, channel->GetChannelId(), channel->GetName());
        if (!greeted && ChannelQuestionsOn() && player && channel &&
            IsRealPlayer(player))
            HearChannelQuestion(player, msg, channel);
        return true;
    }

    // A real player's hello in /say gets a hello back (AiPlayerbot.CoaLive.GreetReplies.Enable); an insult that names a
    // bot next to it gets that bot's whisper (AiPlayerbot.CoaLive.PlayerReplies.Enable).
    bool OnPlayerCanUseChat(Player* player, uint32 type, uint32 lang, std::string& msg) override
    {
        if (lang == LANG_ADDON)
            return true;  // an addon's message (DBM, SquidBotsLite...): never a line a player said
        // "heal please", "cc please", "taunt please" in /say, by a real player of a group (CoaQuickAsk).
        if (player && type == CHAT_MSG_SAY && player->GetGroup() && IsRealPlayer(player))
            CoaQuickAsk::HearChat(player, msg, CoaQuickAsk::Origin::Say, nullptr);
        bool const mind = player && type == CHAT_MSG_SAY && CoaLive::HearMindLine(player, msg, nullptr, type);
        if (!mind && GreetRepliesOn() && player && type == CHAT_MSG_SAY &&
            IsRealPlayer(player))
            HearGreeting(player, msg, GREET_SAY, std::string());
        if (PlayerRepliesOn() && player && type == CHAT_MSG_SAY && IsRealPlayer(player) &&
            CoaPlayerReply::IsInsult(msg))
        {
            std::string lowered = msg;
            std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            for (Player* bot : BotsNear(player, 20.0f, false))
            {
                // Its first name is enough ("Ardir" for "Ardir Bot"), as a word (CoaLiveMindRules::Names).
                if (CoaLiveMindRules::Names(lowered, bot->GetName()))
                {
                    InsultedBy(bot, player);
                    break;
                }
            }
        }
        return true;
    }

    // An emote of a real player at bots next to it.
    void OnPlayerTextEmote(Player* player, uint32 textEmote, uint32 /*emoteNum*/, ObjectGuid guid) override
    {
        if (PlayerRepliesOn() && player && IsRealPlayer(player))
            EmoteAtBots(player, textEmote, guid);
    }

    // A deadly fall of a real player: its death next has the fall's lines.
    bool OnPlayerEnvironmentalDamage(Player* player, uint32 type, uint32 damage) override
    {
        if (PlayerRepliesOn() && player && type == DAMAGE_FALL && IsRealPlayer(player) &&
            CoaPlayerReply::DeadlyFall(damage, player->GetHealth()))
        {
            std::lock_guard<std::mutex> guard(liveLock);
            fallAt[player->GetGUID().GetRawValue()] = GameTime::GetGameTimeMS().count();
            if (fallAt.size() > 20000)
                fallAt.clear();
        }
        return true;
    }

    // A death: of a real player, the bots near it say a word; of anyone in a dungeon group, maybe a wipe.
    void OnPlayerJustDied(Player* player) override
    {
        if (!PlayerRepliesOn() || !player)
            return;
        if (IsRealPlayer(player))
            PlayerDiedNear(player);
        CheckWipe(player);
    }

    // A real player answers a bot's loot ask (AiPlayerbot.CoaLive.LootNeedAsk) in party or raid chat, or by whisper.
    bool OnPlayerCanUseChat(Player* player, uint32 type, uint32 lang, std::string& msg, Group* group) override
    {
        if (lang == LANG_ADDON)
            return true;  // an addon's message (DBM, SquidBotsLite...): never a line a player said
        if (LootNeedAskOn() && player && group && IsRealPlayer(player))
            HearLootAnswer(player, msg, nullptr);
        bool const mind = player && group && CoaLive::HearMindLine(player, msg, group, type);
        if (!mind && GreetRepliesOn() && player && group && IsRealPlayer(player))
            HearGreeting(player, msg, GREET_PARTY, std::string());
        // "heal please", "cc please", "taunt please" (CoaQuickAsk).
        if (player && group && IsRealPlayer(player))
            CoaQuickAsk::HearChat(player, msg,
                                  type == CHAT_MSG_PARTY || type == CHAT_MSG_PARTY_LEADER ? CoaQuickAsk::Origin::Party
                                                                                          : CoaQuickAsk::Origin::Raid,
                                  nullptr);
        return true;
    }

    // IA MIND+ in guild chat (AiPlayerbot.CoaMind.Guild, 3.5): a real player's guild line, one or two bots of the guild.
    bool OnPlayerCanUseChat(Player* player, uint32 type, uint32 lang, std::string& msg, Guild* /*guild*/) override
    {
        if (lang == LANG_ADDON || type != CHAT_MSG_GUILD)
            return true;
        if (player && IsRealPlayer(player))
            CoaLive::HearGuildLine(player, msg);
        return true;
    }

    bool OnPlayerCanUseChat(Player* player, uint32 /*type*/, uint32 lang, std::string& msg, Player* receiver) override
    {
        if (lang == LANG_ADDON)
            return true;  // an addon's message (DBM, SquidBotsLite...): never a line a player said
        if (LootNeedAskOn() && player && receiver && IsRealPlayer(player) &&
            GET_PLAYERBOT_AI(receiver))
            HearLootAnswer(player, msg, receiver);
        if (player && receiver && IsRealPlayer(player) && GET_PLAYERBOT_AI(receiver))
            CoaQuickAsk::HearChat(player, msg, CoaQuickAsk::Origin::Whisper, receiver);
        return true;
    }

    using PlayerScript::OnPlayerCanUseChat;

    // Night bank: a boss down in a group with a real player: a bot says it, another may praise the player's role,
    // and now and then two or three bots chat a while (a group conversation).
    void OnPlayerCreatureKill(Player* killer, Creature* killed) override
    {
        CoaWorldFile::NoteBossKill(killer, killed);  // world.json "groups" (DataFile), with or without CoA Live
        if (!Enabled() || !NightOn() || !killed || !(killed->IsDungeonBoss() || killed->isWorldBoss()))
            return;
        DungeonGroup g;
        if (!InDungeonGroup(killer, g))
            return;
        ReactOptions opt;
        opt.boss = killed;
        Player* speaker = g.bots[urand(0, g.bots.size() - 1)];
        React(speaker, "night_dgn_boss_kill", g.real, g.scope, opt);
        Player* other = g.bots[urand(0, g.bots.size() - 1)];
        char const* praise = PlayerbotAI::IsTank(g.real)   ? "night_dgn_praise_tank"
                             : PlayerbotAI::IsHeal(g.real) ? "night_dgn_praise_heal"
                                                           : "night_dgn_praise_dps";
        React(other, praise, g.real, g.scope, opt);
        PlayThread(g.bots, CH_PARTY, g.scope, 1.0f);
    }

    // Night bank: a death in a dungeon group. Everyone down there: a wipe; the real player alone: a tease.
    void OnPlayerKilledByCreature(Creature* /*killer*/, Player* killed) override
    {
        CoaWorldFile::NoteDeath(killed);  // world.json "groups" (DataFile), with or without CoA Live
        if (!Enabled() || !NightOn())
            return;
        DungeonGroup g;
        if (!InDungeonGroup(killed, g))
            return;
        bool everyone = !g.real->IsAlive();
        for (Player* bot : g.bots)
            everyone = everyone && !bot->IsAlive();
        Player* speaker = g.bots[urand(0, g.bots.size() - 1)];
        if (everyone)
            React(speaker, "night_dgn_wipe", g.real, g.scope);
        else if (killed == g.real && speaker->IsAlive())
            React(speaker, "night_dgn_tease", g.real, g.scope);
    }

    // Night bank: a random bot of a group with a real player enters a dungeon (the group's hello) or leaves it (the
    // goodbye). One line per group, the pace of the scope keeps the others quiet.
    void OnPlayerMapChanged(Player* player) override
    {
        // AiPlayerbot.CoaLive.DungeonSellGrey: a random bot entering a dungeon makes room in its bags to loot there.
        CoaDungeonBags::OnMapChanged(player);
        // AiPlayerbot.CoaLive.DungeonChat.Enable: a real player in or out of a dungeon with its group's bots.
        if (DungeonChatOn() && player && IsRealPlayer(player))
            DungeonChatMapChanged(player);
        if (!Enabled() || !NightOn() || !player || !IsRandom(player))
            return;
        uint64 const key = player->GetGUID().GetRawValue();
        bool const inDungeon = player->GetMap() && player->GetMap()->IsDungeon();
        bool wasIn = false;
        {
            std::lock_guard<std::mutex> guard(liveLock);
            auto it = dungeonOf.find(key);
            wasIn = it != dungeonOf.end() && it->second != player->GetMapId();
            if (inDungeon)
                dungeonOf[key] = player->GetMapId();
            else if (it != dungeonOf.end())
                dungeonOf.erase(it);
            if (dungeonOf.size() > 20000)
                dungeonOf.clear();
        }
        Group* group = player->GetGroup();
        if (!group || !GroupHasRealPlayer(player))
            return;
        std::string const scope = "g" + std::to_string(group->GetGUID().GetCounter());
        // The dungeon chat has its own hello and thanks, by two bots: the night bank's are not said on top of them.
        if (DungeonChatOn())
            return;
        if (inDungeon)
        {
            DungeonGroup g;
            React(player, "night_dgn_enter", InDungeonGroup(player, g) ? g.real : nullptr, scope);
        }
        else if (wasIn)
            React(player, "night_dgn_end", nullptr, scope);
    }
};

class CoaLiveUnitScript : public UnitScript
{
public:
    CoaLiveUnitScript() : UnitScript("CoaLiveUnitScript", true, {UNITHOOK_ON_AURA_APPLY}) {}

    // Every aura of the realm passes here: leave at once unless it is a real player's buff on a random bot.
    void OnAuraApply(Unit* unit, Aura* aura) override
    {
        if (!Enabled() || !unit || !aura || unit->GetTypeId() != TYPEID_PLAYER)
            return;
        ObjectGuid const casterGuid = aura->GetCasterGUID();
        if (!casterGuid.IsPlayer() || casterGuid == unit->GetGUID() || aura->IsPassive() || !aura->GetSpellInfo() ||
            !aura->GetSpellInfo()->IsPositive() || aura->GetMaxDuration() < 60 * IN_MILLISECONDS)
            return;
        Player* bot = unit->ToPlayer();
        if (!IsRandom(bot))
            return;
        Player* caster = ObjectAccessor::GetPlayer(*bot, casterGuid);
        if (!caster || !IsRealPlayer(caster) || InPlayersGroup(bot, caster))
            return;
        ReactOptions opt;
        opt.perSubjectCdS = 600;  // one thanks per player and bot in 10 minutes
        React(bot, "buff_received", caster, "b" + std::to_string(caster->GetGUID().GetCounter()), opt);
    }
};

class CoaLiveWorldScript : public WorldScript
{
public:
    CoaLiveWorldScript() : WorldScript("CoaLiveWorldScript", {WORLDHOOK_ON_UPDATE, WORLDHOOK_ON_AFTER_CONFIG_LOAD}) {}

    // ".reload config" reads the CoA Live keys and the bank again (the conf.dist says so of each of them); before,
    // only ".playerbots bot reload", in game, did.
    void OnAfterConfigLoad(bool reload) override
    {
        if (!reload)
            return;
        sPlayerbotAIConfig.LoadCoaLiveConfig();
        LoadBank();
        LOG_INFO("server.loading", ">> CoA Live: settings read again (.reload config)");
    }

    void OnUpdate(uint32 /*diff*/) override
    {
        if (worldThread.load(std::memory_order_relaxed) != std::this_thread::get_id())
            worldThread.store(std::this_thread::get_id(), std::memory_order_relaxed);
        CoaWorldFile::Tick(GameTime::GetGameTimeMS().count());  // world.json, only while the dashboard watches
        CoaLive::GiveMindEvents();
        CoaLive::CrowdTick();
        CoaLive::GreetPassings();
        CountOnlineRandomBots(GameTime::GetGameTimeMS().count());
        PurgePvpStats(GameTime::GetGameTimeMS().count());
        CoaCatchUp::Tick(GameTime::GetGameTimeMS().count());  // the human front of a new living realm
        CoaSoul::Flush(GameTime::GetGameTimeMS().count());       // new souls into their table
        if (Enabled())
        {
            uint64 const nowMs = GameTime::GetGameTimeMS().count();
            RefreshPeopledZones(nowMs);
            Play([nowMs](Pending const& p) { return p.dueMs <= nowMs; });
            PlayGuildEvents();
            if (ChannelQuestionsOn())
                AnswerChannelQuestions();
            if (GreetRepliesOn())
                AnswerGreetings();
            if (DungeonChatOn())
                DungeonChatTick(nowMs);
            if (PlayerRepliesOn())
                AfkTick(nowMs);
            ChannelTimers(nowMs);
            TradePace(nowMs);
        }
    }
};
}  // namespace

namespace CoaLive
{
void InviteDeclined(Player* bot, std::string const& name)
{
    if (!PlayerRepliesOn() || !bot)
        return;
    Player* player = ObjectAccessor::FindPlayerByName(name, false);
    if (!player || !IsRealPlayer(player))
        return;
    ReactOptions opt;
    opt.sayWhisper = true;
    BotsReply({bot}, "group_invite_declined", player, "v" + PlayerKey(player), 1, opt);
}

void QuestShared(Player* bot, Player* sharer)
{
    if (!PlayerRepliesOn() || !bot || !sharer || !IsRealPlayer(sharer) || !bot->GetGroup())
        return;
    // Two bots of the group, the first two to take it, once in 5 minutes per player.
    uint64 const nowS = uint64(GameTime::GetGameTime().count());
    {
        std::lock_guard<std::mutex> guard(liveLock);
        std::string const key = "q" + PlayerKey(sharer);
        std::string const countKey = "qn" + PlayerKey(sharer);
        uint64& last = replyLast[key];
        uint64& count = replyLast[countKey];
        if (CoaPlayerReply::CooledDown(last, nowS, CoaPlayerReply::QUEST_CD_S))
        {
            last = nowS;
            count = 0;
        }
        else if (nowS > last + 60)
            return;
        if (count >= 2)
            return;
        ++count;
    }
    ReactOptions opt;
    opt.sayParty = true;
    BotsReply({bot}, "quest_shared", sharer, "q" + PlayerKey(sharer), 1, opt);
}

void MemberJoined(Group* group, ObjectGuid guid)
{
    if (!PlayerRepliesOn() || !group)
        return;
    Player* player = ObjectAccessor::FindConnectedPlayer(guid);
    if (!player || !IsRealPlayer(player))
        return;
    std::vector<Player*> const bots = GroupBots(player, false);
    // A group already formed: two bots or more were there before the player.
    if (bots.size() < 2 || !ReplyAllowed("j" + PlayerKey(player), CoaPlayerReply::JOIN_CD_S))
        return;
    ReactOptions opt;
    opt.sayParty = true;
    BotsReply(bots, "dun_member_join", player, "j" + PlayerKey(player), CoaPlayerReply::Speakers(bots.size(), false), opt);
}

CoaLootAsk::Outcome LootNeedAsk(Player* bot, ObjectGuid itemGuid, uint8 itemSlot, ItemTemplate const* proto,
                                int32 randomProperty, uint32 seenMs)
{
    using CoaLootAsk::Outcome;
    if (!LootNeedAskOn() || !bot || !proto || !bot->IsInWorld())
        return Outcome::NotAsked;
    uint64 const roll = itemGuid.GetRawValue() * 31 + itemSlot;
    uint64 const botKey = bot->GetGUID().GetRawValue();
    uint64 const nowMs = GameTime::GetGameTimeMS().count();

    // An ask already open on this roll: its answer, for the bot that asked; the other bots vote as usual.
    std::string say;
    ObjectGuid sayTo;
    Outcome outcome = Outcome::NotAsked;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        lootAsks.Forget(nowMs);
        if (CoaLootAsk::Ask* ask = lootAsks.Find(roll))
        {
            if (ask->bot != botKey)
                return Outcome::NotAsked;
            outcome = CoaLootAsk::Decide(*ask, nowMs);
            if (outcome != Outcome::Wait && !ask->decided)
            {
                ask->decided = true;
                LOG_INFO("playerbots", "coa loot ask: instance {} map {} bot {} item {} answer {} vote {}",
                         uint32(ask->instance & 0xFFFFFFFF), uint32(ask->instance >> 32), bot->GetName(), ask->itemId,
                         CoaLootAsk::AnswerName(*ask), outcome == Outcome::Need ? "need" : "greed");
                if (outcome == Outcome::Need)
                    say = "loot_need_thanks";
                else if (ask->no)
                    say = "loot_need_ok_pass";
                sayTo = ObjectGuid(*ask->players.begin());
            }
        }
    }
    if (outcome != Outcome::NotAsked)
    {
        if (!say.empty())
        {
            ReactOptions opt;
            opt.force = true;
            React(bot, say, ObjectAccessor::FindConnectedPlayer(sayTo), "lna", opt);
        }
        return outcome;
    }

    // A new ask: at the opening of the roll, in a dungeon (no raid yet), with a real player in the group, on gear
    // that is a real upgrade for the bot and none for any real player of the group.
    Group* group = bot->GetGroup();
    Map* map = bot->GetMap();
    if (seenMs > CoaLootAsk::ASK_WITHIN_MS || !group || !map || !map->IsNonRaidDungeon() ||
        proto->Quality < ITEM_QUALITY_UNCOMMON ||
        (proto->Class != ITEM_CLASS_WEAPON && proto->Class != ITEM_CLASS_ARMOR))
        return Outcome::NotAsked;
    bool emptySlot = false;
    float const pct = CoaGearScore::UpgradePct(bot, proto->ItemId, randomProperty, emptySlot);
    if (!emptySlot && pct < sPlayerbotAIConfig.coaLiveLootNeedAskMinPct)
        return Outcome::NotAsked;
    CoaLootAsk::Ask ask;
    ask.bot = botKey;
    ask.deadlineMs = nowMs - seenMs + CoaLootAsk::WINDOW_MS;
    ask.itemId = proto->ItemId;
    Player* first = nullptr;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == bot || !member->IsInWorld() || !LootAskPlayer(member, group))
            continue;
        // Never on an item a real player of the group would wear better than what it wears.
        if (member->CanUseItem(proto) == EQUIP_ERR_OK &&
            CoaGearScore::UpgradeGain(member, proto->ItemId, randomProperty) > 0.0f)
            return Outcome::NotAsked;
        ask.players.insert(member->GetGUID().GetRawValue());
        if (!first)
            first = member;
    }
    if (!first)
        return Outcome::NotAsked;
    uint64 const instance = (uint64(map->GetId()) << 32) | map->GetInstanceId();
    uint32 const perDungeon = sPlayerbotAIConfig.coaLiveLootNeedAskPerDungeon;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        if (!lootAsks.CanOpen(instance, roll, perDungeon))
            return Outcome::NotAsked;
    }
    ReactOptions opt;
    opt.force = true;
    opt.extra["item"] = ChatHelper::FormatItem(proto);
    if (!React(bot, "loot_need_ask", first, "lna", opt))
        return Outcome::NotAsked;  // no line in the bank: the usual vote
    ask.instance = instance;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        if (!lootAsks.Open(instance, roll, ask, perDungeon))
            return Outcome::NotAsked;
    }
    // Bench: the stand-in answers through the path of a real player's party line.
    std::string const& testName = sPlayerbotAIConfig.coaLiveLootNeedAskTestPlayer;
    std::string const& testAnswer = sPlayerbotAIConfig.coaLiveLootNeedAskTestAnswer;
    if (!testName.empty() && (testAnswer == "yes" || testAnswer == "no"))
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->GetSource(); member && member != bot && LootAskStandIn(member, group))
                HearLootAnswer(member, testAnswer, nullptr);
    return Outcome::Wait;
}

bool GroupEmoteAllowed(Player* bot)
{
    uint32 const perBot = sPlayerbotAIConfig.coaLiveGroupEmotesPerBot;
    uint32 const perGroup = sPlayerbotAIConfig.coaLiveGroupEmotesPerGroup;
    if (!bot || (!perBot && !perGroup) || !bot->GetGroup() || !GroupHasRealPlayer(bot))
        return true;
    static std::mutex capLock;
    static CoaGroupEmote::Cap cap;
    uint64 const nowS = uint64(GameTime::GetGameTime().count());
    std::lock_guard<std::mutex> guard(capLock);
    return cap.Take(bot->GetGUID().GetRawValue(), bot->GetGroup()->GetGUID().GetRawValue(), nowS, perBot, perGroup);
}

void LoadBank()
{
    CoaSoul::Load();
    Load();
}

void OnBotUpdate(Player* bot, PlayerbotAI* botAI, uint32 diff)
{
    if (!bot || !botAI || diff == 0)
        return;
    // The weapon drawn in a fight, put away out of it (#11610): every update, a compare when nothing changes.
    if (sPlayerbotAIConfig.coaLiveSheathEnable && bot->IsInWorld() && !IsSelfBot(bot))
    {
        Item* rangedItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED);
        uint8 const wanted = CoaSheath::Wanted(bot->IsInCombat(), bot->IsMounted(), bot->IsFlying() || bot->IsInFlight(),
                                               PlayerbotAI::IsRanged(bot), rangedItem != nullptr);
        if (bot->GetSheath() != SheathState(wanted))
            bot->SetSheath(SheathState(wanted));
    }
    CoaQuickAsk::Tick(bot, botAI);  // "heal please", "cc please", "taunt please" of its group
    CoaQuestTriggers::Tick(bot, botAI, diff);  // the area trigger of a quest it walks into (QuestAreaTriggers)
    CoaPetRevive::Tick(bot, botAI, diff);  // its dead pet raised (PetRevive)
    CoaNecroMinions::Tick(bot, botAI, diff);  // its Skeletal Warriors between fights (NecromancerMinions)
    if (!Enabled() && !ImmersionEnabled() && !sPlayerbotAIConfig.coaLiveCleanWorldEnable)
        return;
    // About every SCAN_MS per bot, spread over the bots, with no state: the bot's turn comes when the clock,
    // shifted by its guid, crosses a multiple of SCAN_MS during this update.
    uint64 const shifted = GameTime::GetGameTimeMS().count() + bot->GetGUID().GetCounter() * 977u;
    if (shifted % SCAN_MS >= std::min<uint64>(diff, SCAN_MS))
        return;
    if (ImmersionEnabled())
    {
        Fish(bot, botAI);
        if (!IsFishing(bot))
            Gather(bot, botAI);
    }
    if (!IsFishing(bot))
        CoaCleanWorld::LeaveWater(bot, botAI);
    if (Enabled())
        LookAround(bot, botAI);
}

bool ChatOn() { return sPlayerbotAIConfig.coaLiveChatEnable; }

uint8 LocaleOfLine(std::string const& normalized);  // below, with LineIntent

// The language (CoaMind's LANG_*: 0 English, 1 French, 2 Spanish, 3 German) of an answer the code writes itself (who
// tanks, the player's rank): a Spanish or German line in its language, else a language order first, else the line's.
int TalkLang(Player* bot, Player* player, std::string const& normalized)
{
    if (int const said = CoaMind::LineLanguage(normalized); CoaMind::ModelOnlyLanguage(said))
        return said;
    int const lang = CoaMind::LanguageOfLocale(AnswerLocale(bot, player, LocaleOfLine(normalized)));
    return lang >= 0 ? lang : 0;
}

// German or Spanish with no bank in it: the short coded lines answer (CoaMind::ModelOnlyFallback). A bank with lines in
// that locale (its keywords loaded: the German bank of 3.6.1) answers itself.
bool CodedLanguage(int lang)
{
    if (!CoaMind::ModelOnlyLanguage(lang))
        return false;
    std::shared_ptr<Bank const> current;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        current = bank;
    }
    return !current || current->IntentsOf(uint8(CoaMind::LocaleOfLanguage(lang))).empty();
}

uint8 LocaleFor(Player* player)
{
    if (!player)
        return BotLocale();
    std::string const last = MindLastLine(player);
    uint8 const own = last.empty() ? BotLocale() : LocaleOfLine(last);
    return AnswerLocale(nullptr, player, own);
}

bool MindGuildOn()
{
    if (!Enabled() || !sPlayerbotAIConfig.coaMindGuild)
        return false;
    std::lock_guard<std::mutex> guard(liveLock);
    return bool(mindHandler) && bool(bank);
}

void BeforeBotLogout(Player* bot)
{
    if (!bot || !bot->GetSession() ||
        !CoaChat::GoodbyeNow(bot->IsInWorld(), bot->GetSession()->isLogingOut(), bot->GetSession()->PlayerLogout()))
        return;
    if (!Enabled() || !bot->GetGuildId() || !IsRandom(bot) || !RealOnlineInGuild(bot->GetGuildId(), nullptr))
        return;
    ReactOptions opt;
    opt.now = true;
    ObjectGuid const guid = bot->GetGUID();
    if (React(bot, "guild_logout", nullptr, "g" + std::to_string(bot->GetGuildId()), opt))
        Play([guid](Pending const& p) { return p.bot == guid && p.dueMs == 0; });
}

bool LegacyChatOn()
{
    return CoaChat::LegacyLinesAllowed(sPlayerbotAIConfig.coaLiveEnable, sPlayerbotAIConfig.coaLiveChatEnable,
                                       sPlayerbotAIConfig.coaLiveLegacyChat);
}

bool LegacySellOn()
{
    return CoaChat::LegacySellAllowed(sPlayerbotAIConfig.coaLiveEnable, sPlayerbotAIConfig.coaLiveChatEnable,
                                      sPlayerbotAIConfig.coaLiveLegacyChat);
}

bool AnswersWhispers(PlayerbotAI* botAI, ObjectGuid from)
{
    // Off: decided before anything is looked up, so the old path is untouched.
    if (!Enabled() || !botAI)
        return false;
    Player* master = botAI->GetMaster();
    return TakesWhisper(true, IsRealPlayer(ObjectAccessor::FindConnectedPlayer(from)), IsRandom(botAI->GetBot()),
                        master && master->GetGUID() == from);
}

// The language of a player's line: IA MIND+'s own reading (CoaMind::LineLanguage, the model's answer language), so
// that the bank and the model answer alike; when it doubts, CoaLiveRules' LineLocaleOf, else the bot's locale.
uint8 LocaleOfLine(std::string const& normalized)
{
    // A German or Spanish line, or a line not sure on a German or Spanish server: that locale, never a French guess.
    return uint8(CoaMind::LocaleOfLineRule(CoaMind::SureLanguage(normalized, BotLocale()), BotLocale(),
                                           LineLocaleOf(normalized, BotLocale())));
}

// Lower case with the core (UTF-8: "OÙ" finds "où"), then the keywords of the line's language first (LineLocaleOf: a
// French line from an enUS client is read in French), the language the bank then answers in (lineLocale).
std::string LineIntent(Bank const& current, std::string const& msg, std::string& lowered, std::string& normalized,
                       uint8* lineLocale = nullptr)
{
    std::wstring wide;
    lowered = msg;
    if (Utf8toWStr(msg, wide))
    {
        wstrToLower(wide);
        WStrToUtf8(wide, lowered);
    }
    // A bot named in the line ("hi Rowan Bot"): its surname is not the "are you a bot?" question (DropBotSurnames).
    normalized = DropBotSurnames(NormalizeWhisper(lowered), [](std::string const& word) {
        std::wstring first;
        if (!Utf8toWStr(word, first) || first.empty())
            return false;
        first[0] = wcharToUpper(first[0]);
        std::string name;
        if (!WStrToUtf8(first, name))
            return false;
        Player* const bot = ObjectAccessor::FindPlayerByName(name + " Bot", true);
        return bot && GET_PLAYERBOT_AI(bot);
    });
    // The language of the player's own words: the name of a linked item is in the client's language.
    bool const linked = lowered.find('|') != std::string::npos;
    std::string const spoken = linked ? NormalizeWhisper(WithoutLinks(lowered)) : normalized;
    uint8 const own = LocaleOfLine(spoken);
    if (lineLocale)
        *lineLocale = own;
    // The line's own keywords first (English when its locale has none: German or Spanish before the bank had them),
    // then English, or French after English.
    uint8 const first = !current.IntentsOf(own).empty() ? own : uint8(LOCALE_enUS);
    std::string const intent = LineIntentOf(normalized, current.IntentsOf(first),
                                            current.IntentsOf(first == LOCALE_enUS ? LOCALE_frFR : LOCALE_enUS),
                                            msg.find('?') != std::string::npos);
    // A Spanish or German line: the bank has no keywords in it, so a hello, a how are you... read by the code (3.4.2-e,
    // German 3.6.1).
    if (intent == "fallback")
        if (std::string const own = CoaMind::ModelOnlyIntent(CoaMind::LineLanguage(spoken), normalized);
            !own.empty())
            return own;
    return intent;
}

bool BankTalk(Player* bot, Player* to, std::string const& intent, std::string const& normalized, MindChannel ch,
              uint8 groupChat);

bool OnWhisper(Player* from, Player* to, std::string const& msg)
{
    if (!Enabled() || !from || !to)
        return false;
    PlayerbotAI* botAI = GET_PLAYERBOT_AI(to);
    if (!botAI)
        return false;
    Player* master = botAI->GetMaster();
    static std::set<std::string> const commands = ChatTriggerContext().supports();
    // A playerbots command (BotQuery: the command table; SquidBots Lite's "co ?" to every member of unknown role):
    // never talk, from anyone to any bot (3.4: 9 random bots of a Warsong raid answered it). The commands take it when
    // the player may command the bot; else nothing at all: no "I have a master already" whispered every 30 s.
    {
        std::string lowered = msg;
        std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (CoaLiveMindRules::BotQuery(lowered, commands))
            return !botAI->GetSecurity()->CheckLevelFor(PLAYERBOT_SECURITY_INVITE, true, from);
    }
    // "forget me" to a random bot, even one of the player's own group (its master then): IA MIND+ forgets and says so,
    // never a playerbots command (29/11: no answer from a bot of the group).
    // A random bot, or the player's own alt (AiPlayerbot.CoaMind.IncludeAlts, CoaLiveMindRules::MindBot).
    if (Enabled() && IsRealPlayer(from) &&
        CoaLiveMindRules::MindBot(IsRandom(to), sPlayerbotAIConfig.coaMindIncludeAlts,
                                  master && master->GetGUID() == from->GetGUID()))
    {
        NoteLineTo(to, from);  // its number: a model answer to an older line is dropped (LineOrder)
        std::string lowered = msg;
        std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (CoaMind::ForgetAsked(lowered))
        {
            MindHandler mind;
            {
                std::lock_guard<std::mutex> guard(liveLock);
                mind = mindHandler;
            }
            if (mind && AskMind(mind, from, to, msg, "forget", MindChannel::Whisper))
                return true;
            // 3.4.2-g, a test of 02/12: a "forget me" to an alt with no answer and no trace.
            LOG_INFO("playerbots.coa", "CoaMind: {} -> {}: \"forget me\" not taken by IA MIND+ ({})", to->GetName(),
                     from->GetName(), mind ? "it refused the line" : "no handler");
        }
        // A talk line whispered to a random bot of the player's own group: IA MIND+ answers it by whisper. Anything
        // that could be a playerbots command (a command word, a filter, a link) stays with the commands.
        if (master && master->GetGUID() == from->GetGUID() && !CoaBotMute::IsMuted(to) &&
            CoaLiveMindRules::TalkToOwnBot(lowered, commands))
        {
            MindHandler mind;
            std::shared_ptr<Bank const> current;
            {
                std::lock_guard<std::mutex> guard(liveLock);
                mind = mindHandler;
                current = bank;
            }
            if (mind && current)
            {
                std::string low;
                std::string normalized;
                std::string const intent = LineIntent(*current, msg, low, normalized);
                // "suis-moi" whispered: the bot does it, whatever the model says next.
                DoOrder(to, from, normalized, low.find('?') != std::string::npos);
                if (CoaMind::MindIntent(intent))
                {
                    NoteMindLine(from, msg);
                    if (AskMind(mind, from, to, msg, intent, MindChannel::Whisper))
                        return true;
                    // The model did not take it (Ollama down, the model still loading): the bank answers the
                    // whisper, as in group chat (3.6.1, the bench of 22/12: "wie geht's?" whispered to a bot of the
                    // group with no model got nothing, the bank's whisper path skips the player's own bots).
                    if (BankTalk(to, from, intent, normalized, MindChannel::Whisper, 0))
                        return true;
                    LOG_INFO("playerbots.coa", "CoaMind: {} -> {}: whisper of its group not answered ({})",
                             to->GetName(), from->GetName(), intent);
                }
            }
        }
    }
    if (!TakesWhisper(Enabled(), IsRealPlayer(from), IsRandom(to), master && master->GetGUID() == from->GetGUID()))
        return false;
    // An insult: one calm whisper back in 30 minutes, then nothing (AiPlayerbot.CoaLive.PlayerReplies.Enable).
    if (PlayerRepliesOn() && IsRealPlayer(from) && CoaPlayerReply::IsInsult(msg))
    {
        InsultedBy(to, from);
        return true;
    }

    std::shared_ptr<Bank const> current;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        current = bank;
    }
    if (!current)
        return false;

    // Lower case with the core (UTF-8: "OÙ" finds "où"), then the keywords of the line's language, the language of
    // the bank's answer (a French line from an enUS client: French).
    std::string lowered;
    std::string normalized;
    uint8 lineLocale = BotLocale();
    std::string const intent = LineIntent(*current, msg, lowered, normalized, &lineLocale);

    // An intent another session answers itself (CoA Economy: "craft"): it takes the whisper when it says so.
    // "*": a deal another session is waiting on (an artisan's quote): it sees every whisper first.
    WhisperHandler pending;
    WhisperHandler handler;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        auto it = whisperHandlers.find("*");
        if (it != whisperHandlers.end())
            pending = it->second;
        it = whisperHandlers.find(intent);
        if (it != whisperHandlers.end())
            handler = it->second;
    }
    if (pending || handler)
        // The language of their answer (SayLine); an "ok" or a link alone keeps the last one.
        if (CoaMind::LineLanguage(NormalizeWhisper(WithoutLinks(lowered))) >= 0)
            NoteMindLine(from, msg);
    if (pending && pending(from, to, lowered, intent))
        return true;
    if (handler && handler(from, to, lowered, intent))
        return true;

    // An answer to the bot's own Trade announce: the deal is done for real (WTS: the item by mail, cash on
    // delivery at the price said), or politely turned down (the item is gone; a WTB: "found one already"). Only on a
    // clear yes (AnswerToOffer): a price question or the item named ("which item?" -> "[Linen Cloth]") gets the price
    // of the stack (wh_offer_price, nothing is sent) and the offer waits for a yes; any other whisper gets the usual
    // answer. These answers are forced: a deal never stays unanswered because of a chance roll (the soul's
    // sociability scales the rule's chance).
    bool offerLive = false;
    // A refusal is read in every line: "ok no thanks" is a "thanks".
    if ((intent != "bot" && intent != "hello" && intent != "thanks") || DeclinesDeal(normalized))
    {
        Offer offer;
        bool live = false;
        bool priceQueued = false;  // its price for this player is still being typed
        bool priceHeard = false;
        OfferAnswer answer = OfferAnswer::Other;
        {
            std::lock_guard<std::mutex> guard(liveLock);
            auto it = offers.find(to->GetGUID().GetRawValue());
            if (it != offers.end() && it->second.expiresMs > GameTime::GetGameTimeMS().count())
            {
                offer = it->second;
                live = true;
                if (auto told = offer.told.find(from->GetGUID()); told != offer.told.end())
                {
                    priceQueued = std::any_of(liveQueue.begin(), liveQueue.end(), [&](Pending const& p) {
                        return p.bot == to->GetGUID() && p.subject == from->GetGUID() && p.dueMs == told->second.dueMs;
                    });
                    priceHeard = PriceHeard(told->second, priceQueued, GameTime::GetGameTimeMS().count());
                }
            }
        }
        offerLive = live;
        if (live)
        {
            ReactOptions opt;
            opt.force = true;
            opt.locale = lineLocale;
            Item* item = offer.wts ? to->GetItemByGuid(offer.item) : nullptr;
            // Nothing to sell (a WTB, the item gone): no price to tell first, a yes gets its polite no.
            answer = AnswerToOffer(normalized, lowered, offer.itemId, !item || priceHeard);
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(offer.itemId);
            if (proto)
                opt.extra["item"] = ChatHelper::FormatItem(proto, item && item->GetCount() > 1 ? item->GetCount() : 0);
            opt.extra["price"] = FormatMoney(offer.price);
            std::string const scope = "w" + std::to_string(to->GetGUID().GetCounter());
            if (answer == OfferAnswer::Quote)
            {
                // The price is on its way: it answers this line too.
                if (item && priceQueued)
                    return true;
                ReactOptions::Said said;
                opt.said = &said;
                if (item && React(to, "wh_offer_price", from, scope, opt))
                {
                    std::lock_guard<std::mutex> guard(liveLock);
                    auto it = offers.find(to->GetGUID().GetRawValue());
                    if (it != offers.end() && it->second.item == offer.item && it->second.price == offer.price)
                        NotePrice(it->second.told[from->GetGUID()], priceHeard, said.dueMs);
                    return true;
                }
            }
            else if (answer == OfferAnswer::No)
            {
                // Turned down: a later "ok" gets the price again. The offer stays open to the others.
                std::lock_guard<std::mutex> guard(liveLock);
                auto it = offers.find(to->GetGUID().GetRawValue());
                if (it != offers.end())
                    it->second.told.erase(from->GetGUID());
            }
            else if (answer == OfferAnswer::Yes)
            {
                if (offer.wts && item && !item->IsSoulBound() && from->GetTeamId() == to->GetTeamId())
                {
                    opt.codItem = offer.item;
                    opt.cod = offer.price;
                    if (React(to, "wh_offer_cod", from, scope, opt))
                        return ForgetOffer(to), true;
                }
                else if (React(to, "wh_offer_gone", from, scope, opt))
                    return ForgetOffer(to), true;
            }
        }
    }

    // A long talk ends on an excuse that fits what the bot is doing, then the bot is silent a while for that player
    // (AiPlayerbot.CoaLive.WhisperEscape.Enable). A deal or a handled intent above is never cut, nor a request that
    // acts (group, guild, where, a live offer), nor a talk IA MIND+ serves (CoaWhisperTalk::MayEscape).
    std::string const scope = "w" + std::to_string(to->GetGUID().GetCounter());
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    uint64 const key = (uint64(to->GetGUID().GetCounter()) << 32) | from->GetGUID().GetCounter();
    {
        std::lock_guard<std::mutex> guard(liveLock);
        whisperTalks[key].talkMs = nowMs;  // a talk by whisper: no /say greeting meanwhile (TalkingWith)
    }
    std::string place;
    if (intent == "where")
    {
        // The words after the "where" keyword, looked up as an area or a creature of the world.
        std::vector<std::string> keywords;
        for (Intent const& i : current->IntentsOf(lineLocale))
            if (i.intent == "where")
                keywords = i.keywords;
        place = FindPlace(WhereSubjects(normalized, keywords), lineLocale);
    }
    // IA MIND+ (CoaMind.cpp): the player's own Ollama answers in character, later, from its worker. It takes the
    // whisper only when its job is queued; a deadline, a full queue or a refused line falls back on the bank
    // (AnswerFromBank). Never for the answers that do something (group, guild, a place found): the bank keeps them.
    // A "where" that names no place of the world ("where did you get that sword?") is a talk line (29/11).
    bool const placeAsked = intent == "where" && !place.empty();
    if (intent != "group" && intent != "guild" && !placeAsked)
    {
        MindHandler mind;
        {
            std::lock_guard<std::mutex> guard(liveLock);
            mind = mindHandler;
        }
        if (mind)
            NoteMindLine(from, msg);
        if (mind && !CoaBotMute::IsMuted(to) &&
            AskMind(mind, from, to, msg, intent == "where" ? std::string("fallback") : intent, MindChannel::Whisper))
        {
            std::lock_guard<std::mutex> guard(liveLock);
            CoaWhisperTalk::MindAnswered(whisperTalks[key], nowMs);
            return true;
        }
    }
    bool mindServes = false;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        auto it = whisperTalks.find(key);
        mindServes = it != whisperTalks.end() && CoaWhisperTalk::MindServes(it->second, nowMs);
    }
    if (ChatFeature(sPlayerbotAIConfig.coaLiveWhisperEscape) && CoaWhisperTalk::MayEscape(intent, offerLive, mindServes))
    {
        CoaWhisperTalk::Step step;
        {
            std::lock_guard<std::mutex> guard(liveLock);
            if (whisperTalks.size() > CoaWhisperTalk::PRUNE_ABOVE)
                for (auto it = whisperTalks.begin(); it != whisperTalks.end();)
                    it = CoaWhisperTalk::Stale(it->second, nowMs) ? whisperTalks.erase(it) : std::next(it);
            step = CoaWhisperTalk::Next(whisperTalks[key], nowMs,
                                        rng.between(CoaWhisperTalk::MIN_ANSWERS, CoaWhisperTalk::MAX_ANSWERS),
                                        rng.between(CoaWhisperTalk::SILENCE_MIN_MS, CoaWhisperTalk::SILENCE_MAX_MS));
        }
        if (step == CoaWhisperTalk::Step::Silent)
            return true;
        if (step == CoaWhisperTalk::Step::Escape)
        {
            Map* map = to->GetMap();
            ReactOptions escape;
            escape.force = true;
            escape.locale = lineLocale;
            char const* const excuse =
                CoaWhisperTalk::EscapeSituation(to->GetLevel(), map && map->Instanceable(), to->IsInCombat(),
                                                to->GetGroup() != nullptr, rng.between(0, 1) == 1);
            if (React(to, excuse, from, scope, escape))
            {
                LOG_INFO("playerbots.coa", "CoaLive: {} ends its whisper talk with {} ({}), then stays silent for them",
                         to->GetName(), from->GetName(), excuse);
                return true;
            }
            // No excuse line in the bank (or the chat is off): the talk goes on as before.
            std::lock_guard<std::mutex> guard(liveLock);
            whisperTalks[key] = CoaWhisperTalk::Pair();
        }
    }

    // A German or Spanish talk (the line's language, an order, BotTextLocale): the bank has no lines in it, so the
    // short coded line, never the bank's English or French (3.6.1, the test of 23/12: "Hallo, wie geht es dir?"
    // whispered to a random bot got "parfait"). A group or guild ask, a place found, an offer keep the bank's answer.
    if (int const lang = TalkLang(to, from, normalized); CodedLanguage(lang) && intent != "group" &&
                                                         intent != "guild" && !placeAsked && !offerLive)
    {
        std::string const text = CoaMind::ModelOnlyFallback(lang, intent, uint32(rng.between(0, 999)));
        uint64 const previous = MindTakes(to, from);
        if (!text.empty() && MindSay(to, from, text, 0, MindChannel::Whisper))
            return true;
        MindRefused(to, from, previous);
    }

    std::string situation = "wh_" + intent;
    bool invite = false;
    if (intent == "group")
    {
        // Yes when the bot is free: no group, not in an instance or a fight, level within 5 of the player's. Else its
        // reason; the player in a group with room gets "invite me" when the bot would accept (GroupAnswer).
        Group* playerGroup = from->GetGroup();
        situation = GroupAnswer(to->GetGroup() != nullptr, to->GetMap()->Instanceable(), to->IsInCombat(),
                                int32(to->GetLevel()) - int32(from->GetLevel()), playerGroup != nullptr,
                                playerGroup && playerGroup->IsFull(),
                                botAI->GetSecurity()->CheckLevelFor(PLAYERBOT_SECURITY_INVITE, true, from, true));
        // A reason the bank has no line for yet: the plain "not now".
        if (!current->LinesOf(situation, lineLocale))
            situation = "wh_group_no";
        invite = situation == "wh_group_yes";
    }
    if (intent == "guild")
    {
        // The same checks as a guild invite of this player (GuildAcceptAction): a "why not" is never a lie.
        bool const wouldAccept = from->GetGuildId() &&
                                 botAI->GetSecurity()->CheckLevelFor(PLAYERBOT_SECURITY_INVITE, true, from, true);
        situation = GuildAnswer(to->GetGuildId() != 0, wouldAccept);
    }
    if (intent == "where")
        situation = place.empty() ? "wh_where_unknown" : "wh_where_known";

    // "ça va" answered by "ça va": a "fine" this time (CoaWhisperTalk::Answered).
    {
        std::lock_guard<std::mutex> guard(liveLock);
        if (whisperTalks.size() > CoaWhisperTalk::PRUNE_ABOVE)
            for (auto it = whisperTalks.begin(); it != whisperTalks.end();)
                it = CoaWhisperTalk::Stale(it->second, nowMs) ? whisperTalks.erase(it) : std::next(it);
        situation = CoaWhisperTalk::Answered(whisperTalks[key], situation, nowMs);
    }

    ReactOptions opt;
    opt.invite = invite;
    opt.locale = lineLocale;
    if (!place.empty())
        opt.extra["place"] = place;
    React(to, situation, from, scope, opt);
    return true;
}

bool SessionsEnabled() { return sPlayerbotAIConfig.coaLiveSessionsEnable; }

bool IsFishing(Player* bot)
{
    if (!bot)
        return false;
    std::lock_guard<std::mutex> guard(liveLock);
    return fishingUntil.count(bot->GetGUID().GetRawValue()) != 0;
}

bool FishInCity(Player* bot, PlayerbotAI* botAI)
{
    if (!bot || !botAI || !ImmersionEnabled() || !IsRandom(bot) || botAI->HasGameClientMaster() || !bot->IsAlive() ||
        bot->IsInCombat() || bot->GetGroup() || !bot->HasSkill(SKILL_FISHING))
        return false;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        if (fishingUntil.count(bot->GetGUID().GetRawValue()) ||
            !CoaImmersion::FishingRoom(uint32(fishingUntil.size()), onlineRandomBots.load(std::memory_order_relaxed),
                                       sPlayerbotAIConfig.coaLiveImmersionFishingPerThousand))
            return false;
    }
    WorldPosition water = FindWaterRadial(bot, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
                                          bot->GetMap(), bot->GetPhaseMask(), 10.0f, 60.0f, 10.0f);
    if (!water.IsValid())
        return false;
    // As Fish: the "new rpg" rests while the fishing strategy works, and Fish stops it at the end.
    botAI->rpgInfo.ChangeToRest();
    botAI->ChangeStrategy("+master fishing", BOT_STATE_NON_COMBAT);
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    std::lock_guard<std::mutex> guard(liveLock);
    fishingUntil[bot->GetGUID().GetRawValue()] = nowMs + CoaImmersion::FishingMs(rng.between);
    return true;
}

bool IsGathering(Player* bot)
{
    if (!bot)
        return false;
    std::lock_guard<std::mutex> guard(liveLock);
    return gatherUntil.count(bot->GetGUID().GetRawValue()) != 0;
}

uint32 SessionSeconds() { return SessionsEnabled() ? CoaSessions::SessionSeconds(rng.between) : 0; }

uint32 OfflineSeconds() { return SessionsEnabled() ? CoaSessions::OfflineSeconds(rng.between) : 0; }

bool HasLines(std::string const& situation)
{
    if (!Enabled())
        return false;
    std::shared_ptr<Bank const> current;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        current = bank;
    }
    return current && current->RuleOf(situation) && current->LinesOf(situation, BotLocale());
}

bool SayLine(Player* bot, std::string const& situation, std::unordered_map<std::string, std::string> const& slots)
{
    if (!ChatFeature(true) || !bot)  // AiPlayerbot.CoaLive.Chat.Enable = 0: no line
        return false;
    ReactOptions opt;
    opt.extra.insert(slots.begin(), slots.end());
    // Paced per place: the bot's zone.
    return React(bot, situation, nullptr, situation + "@z" + std::to_string(bot->GetZoneId()), opt);
}

bool SayLine(Player* bot, std::string const& situation, std::unordered_map<std::string, std::string> const& slots,
             ObjectGuid to, bool force)
{
    if (!bot)
        return false;
    Player* subject = to ? ObjectAccessor::FindConnectedPlayer(to) : nullptr;
    if (to && !subject)
        return false;
    // A forced whisper to a real player answers what they asked (a craft quote): it goes out with the chat off too,
    // like "heal please" (AiPlayerbot.CoaLive.Chat.Enable = 0 silences talk, not answers).
    bool const asked = force && subject && IsRealPlayer(subject);
    if (asked ? !Enabled() : !ChatFeature(true))
        return false;
    ReactOptions opt;
    opt.force = force;
    opt.asked = asked;
    // The player's language: a language order given to this bot, their last line, else the bots' (3.7: an artisan
    // quoted in English to a player who had written in French).
    if (asked)
    {
        std::string const last = MindLastLine(subject);
        opt.locale = AnswerLocale(bot, subject, last.empty() ? BotLocale() : LocaleOfLine(last));
    }
    opt.extra.insert(slots.begin(), slots.end());
    return React(bot, situation, subject, situation + "@w" + std::to_string(bot->GetGUID().GetCounter()), opt);
}

bool SayOffer(Player* bot, std::string const& situation, ObjectGuid item, uint32 price,
              std::unordered_map<std::string, std::string> const& slots)
{
    if (!Enabled() || !bot || !price)
        return false;
    Item* carried = bot->GetItemByGuid(item);
    if (!carried || carried->IsSoulBound() || !carried->GetTemplate())
        return false;
    ReactOptions opt;
    opt.extra.insert(slots.begin(), slots.end());
    if (!opt.extra.count("item"))
        opt.extra["item"] = ChatHelper::FormatItem(carried->GetTemplate(), carried->GetCount() > 1 ? carried->GetCount() : 0);
    if (!opt.extra.count("price"))
        opt.extra["price"] = FormatMoney(price);
    if (!React(bot, situation, nullptr, situation + "@z" + std::to_string(bot->GetZoneId()), opt))
        return false;
    std::lock_guard<std::mutex> guard(liveLock);
    offers[bot->GetGUID().GetRawValue()] = {true, item, carried->GetEntry(), price,
                                            uint64(GameTime::GetGameTimeMS().count()) + OFFER_MS};
    return true;
}

void RegisterWhisperHandler(std::string const& intent, WhisperHandler handler)
{
    std::lock_guard<std::mutex> guard(liveLock);
    whisperHandlers[intent] = std::move(handler);
}

bool OnWorldThread() { return worldThread.load(std::memory_order_relaxed) == std::this_thread::get_id(); }

void RegisterMindHandler(MindHandler handler)
{
    std::lock_guard<std::mutex> guard(liveLock);
    mindHandler = std::move(handler);
}

void SetMindGroupChat(Player* bot, Player* to, uint8 chat)
{
    if (!bot || !to)
        return;
    std::lock_guard<std::mutex> guard(liveLock);
    if (mindGroupChatOf.size() > CoaLiveMindRules::TABLE_MAX)
        mindGroupChatOf.clear();
    mindGroupChatOf[OrderKey(bot, to)] = chat;
}

bool InPlayersGroup(Player* bot, Player* player)
{
    if (!bot || !player)
        return false;
    Group* const group = player->GetGroup();
    return group && group->IsMember(bot->GetGUID());
}

bool MindSay(Player* bot, Player* to, std::string const& text, uint32 textEmote, MindChannel ch)
{
    if (!OnWorldThread() || !Enabled() || !bot || !to || text.empty() || !bot->IsInWorld())
        return false;
    if (ch == MindChannel::Party && !InPlayersGroup(bot, to))
    {
        LOG_INFO("playerbots.coa", "CoaMind: {} -> {}: not said, not in the player's group (bot's group {}, player's {})",
                 bot->GetName(), to->GetName(), bot->GetGroup() ? bot->GetGroup()->GetGUID().GetCounter() : 0,
                 to->GetGroup() ? to->GetGroup()->GetGUID().GetCounter() : 0);
        return false;
    }
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    Rule typing;
    typing.delayMinMs = 1500;
    typing.delayMaxMs = 3500;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        // An answer to a line older than one the bank took meanwhile: not said, and taken (no bank answer for it).
        uint64 const answers = MindAnswersLocked(bot->GetGUID(), to->GetGUID(), 0);
        if (!answers)
        {
            LOG_INFO("playerbots.coa", "CoaMind: {} -> {}: an answer to an older line, not said", bot->GetName(),
                     to->GetName());
            return true;
        }
        if (liveQueue.size() + 2 > QUEUE_MAX)
        {
            LOG_INFO("playerbots.coa", "CoaMind: {} -> {}: not said, the chat queue is full ({})", bot->GetName(),
                     to->GetName(), liveQueue.size());
            return false;
        }
        // A party line in a raid reaches the bot's subgroup only: never said by a bot of another subgroup than the
        // player's (3.4.2-g: InPlayersGroup holds for the whole raid). Before the emote, never an emote alone.
        if (ch == MindChannel::Party)
            if (Group* const group = to->GetGroup())
            {
                auto const chat = mindGroupChatOf.find(OrderKey(bot, to));
                if (!CoaMindCrowd::HearsLine(CoaMindCrowd::Chat(chat == mindGroupChatOf.end() ? 0 : chat->second),
                                             group->isRaidGroup(), group->GetMemberGroup(to->GetGUID()),
                                             group->GetMemberGroup(bot->GetGUID())))
                {
                    LOG_INFO("playerbots.coa", "CoaMind: {} -> {}: not said, a party line in a raid, another subgroup",
                             bot->GetName(), to->GetName());
                    return false;
                }
            }
        Pending p;
        p.bot = bot->GetGUID();
        p.subject = to->GetGUID();
        p.mind = true;
        p.answers = answers;
        // A channel line (AiPlayerbot.CoaMind.Channels): said in that channel, 3 to 8 s on, no emote, no hold.
        if (ch == MindChannel::Channel)
        {
            auto const where = mindChannelOf.find(OrderKey(bot, to));
            if (where == mindChannelOf.end())
                return false;
            p.sayChannel = where->second;
            p.channel = CH_NEAR;
            p.dueMs = nowMs + CoaMindChannel::TypingMs(rng.between(0, 1000));
            p.text = text;
            liveQueue.push_back(std::move(p));
            mindFloor.Give(to->GetGUID().GetRawValue(), bot->GetGUID().GetRawValue(), nowMs,
                           sPlayerbotAIConfig.coaMindFloorSeconds);
            return true;
        }
        if (textEmote && ch != MindChannel::Guild)  // at the player, when near (Play checks the range)
        {
            p.dueMs = nowMs + 400;
            p.channel = CH_NEAR;
            p.emote = textEmote;
            liveQueue.push_back(p);
        }
        // An answer to the player's line: quick (AnswerTypingMs); CoaMind's greeting, asked by no line: the bank's pace.
        auto const order = lineOrders.find(OrderKey(bot, to));
        p.dueMs = nowMs + (order != lineOrders.end() && CoaLiveMindRules::Asked(order->second, nowMs)
                               ? CoaLiveMindRules::AnswerTypingMs(text.size(), MsPerChar(bot), rng.between(0, 1000))
                               : TypingMs(typing, text.size(), MsPerChar(bot), rng));
        p.channel = ch == MindChannel::Party   ? CH_PARTY
                    : ch == MindChannel::Say   ? CH_NEAR
                    : ch == MindChannel::Guild ? CH_GUILD
                                               : CH_WHISPER;
        p.emote = 0;
        p.text = text;
        bool follower = false;
        if (ch == MindChannel::Party || ch == MindChannel::Guild)
        {
            auto const chat = mindGroupChatOf.find(OrderKey(bot, to));
            p.groupChat = ch == MindChannel::Guild || chat == mindGroupChatOf.end() ? 0 : chat->second;
            // A raid or battleground burst (CoaMindCrowd): the next bot speaks after this answer; the floor stays
            // with the first one.
            follower = mindCrowd.IsFollower(to->GetGUID().GetRawValue(), bot->GetGUID().GetRawValue());
            // A follower's answer heard by its burst's last moment, the typing shortened (3.4.2-b: 18.9 and 20.3 s).
            if (uint64 const sayBy = mindCrowd.SayBy(to->GetGUID().GetRawValue(), bot->GetGUID().GetRawValue());
                sayBy && p.dueMs > sayBy)
            {
                if (nowMs + 1000 > sayBy)
                {
                    LOG_INFO("playerbots.coa", "CoaMind: {} -> {}: not said, a follower's answer past its burst",
                             bot->GetName(), to->GetName());
                    return false;
                }
                p.dueMs = sayBy;
            }
            mindCrowd.Said(to->GetGUID().GetRawValue(), bot->GetGUID().GetRawValue(), bot->GetName(), text, p.dueMs,
                           uint32(rng.between(0, 999)));
            mindCrowd.Heard(to->GetGUID().GetRawValue(), bot->GetGUID().GetRawValue(), text, nowMs);
        }
        liveQueue.push_back(std::move(p));
        if (!follower)
            mindFloor.Give(to->GetGUID().GetRawValue(), bot->GetGUID().GetRawValue(), nowMs,
                           sPlayerbotAIConfig.coaMindFloorSeconds);
    }
    if (ch != MindChannel::Party && ch != MindChannel::Guild)
        CoaLiveMind::StartHold(bot, to);  // after liveLock: it asks the random bot manager
    return true;
}

bool DropMindLine(Player* bot, Player* to)
{
    if (!bot || !to)
        return false;
    bool dropped = false;
    std::lock_guard<std::mutex> guard(liveLock);
    liveQueue.erase(std::remove_if(liveQueue.begin(), liveQueue.end(),
                                   [&](Pending const& p) {
                                       bool const mine = p.mind && p.bot == bot->GetGUID() && p.subject == to->GetGUID();
                                       dropped = dropped || (mine && !p.text.empty());
                                       return mine;
                                   }),
                    liveQueue.end());
    return dropped;
}

// The orders the code did (DoOrder), by bot and player, under liveLock.
struct OrderDone
{
    CoaLiveMindRules::Act act = CoaLiveMindRules::Act::None;
    uint64 ms = 0;
};
std::unordered_map<uint64, OrderDone> ordersDone;

// A clear order of the player to a bot of its group (CoaLiveMindRules::OrderOf): done now, as if typed, whatever the
// model says next. False: no order, or not the player's group.
bool DoOrder(Player* bot, Player* player, std::string const& normalized, bool question)
{
    using namespace CoaLiveMindRules;
    Act const act = OrderOf(normalized, question);
    if (act == Act::None || !sPlayerbotAIConfig.coaMindActions || !InPlayersGroup(bot, player))
        return false;
    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (!botAI)
        return false;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        if (ordersDone.size() > TABLE_MAX)
            ordersDone.clear();
        ordersDone[OrderKey(bot, player)] = {act, uint64(GameTime::GetGameTimeMS().count())};
    }
    botAI->HandleCommand(CHAT_MSG_WHISPER, CommandOf(act), player);
    return true;
}

bool MindAct(Player* bot, Player* player, std::string const& action, MindChannel ch)
{
    using namespace CoaLiveMindRules;
    if (!OnWorldThread() || !Enabled() || !bot || !player || !bot->IsInWorld() || !IsRealPlayer(player))
        return false;
    Act const act = ActOf(action);
    bool const sameGroup = InPlayersGroup(bot, player);
    bool const free = FreeToGroup(bot->GetGroup(), player->GetGroup(), bot->GetMap()->Instanceable(), bot->IsInCombat(),
                                  bot->GetLevel(), player->GetLevel());
    // Never an action the player's own last line does not ask (29/11: "what's your class?" made a bot stay).
    std::string const asked = MindLastLine(player);
    if (!ActAllowed(act, sPlayerbotAIConfig.coaMindActions, free, sameGroup) ||
        !ActAsked(act, asked, AsksGroup(asked)))
        return false;
    if (act == Act::Invite)
    {
        // As the bank's "wh_group_yes": the bot invites after its line (Play checks the groups again then).
        std::lock_guard<std::mutex> guard(liveLock);
        if (liveQueue.size() >= QUEUE_MAX)
            return false;
        Pending p;
        p.bot = bot->GetGUID();
        p.subject = player->GetGUID();
        p.channel = CH_WHISPER;
        p.invite = true;
        p.dueMs = uint64(GameTime::GetGameTimeMS().count()) + 5000;
        liveQueue.push_back(std::move(p));
        return true;
    }
    {
        // The code already did this order (DoOrder): not twice.
        std::lock_guard<std::mutex> guard(liveLock);
        auto it = ordersDone.find(OrderKey(bot, player));
        if (it != ordersDone.end() && it->second.act == act &&
            uint64(GameTime::GetGameTimeMS().count()) - it->second.ms < ORDER_DONE_MS)
            return true;
    }
    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (!botAI)
        return false;
    // A party line ("brb i go smoke"): the order is the group's, every bot of it unless the line names some
    // (OrderedBots, 29/11: only the bot that answered stayed).
    if (ch == MindChannel::Party && sameGroup)
    {
        std::vector<Member> members;
        for (GroupReference* ref = player->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->GetSource(); member && member != player && GET_PLAYERBOT_AI(member))
                members.push_back({member->GetGUID().GetRawValue(), member->GetName(), true, ROLE_NONE});
        std::string lowered = asked;
        std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        uint64 const nowMs = GameTime::GetGameTimeMS().count();
        for (uint64 const guid : OrderedBots(lowered, NormalizeWhisper(lowered), members))
        {
            Player* member = ObjectAccessor::FindPlayer(ObjectGuid(guid));
            PlayerbotAI* memberAI = member ? GET_PLAYERBOT_AI(member) : nullptr;
            if (!memberAI)
                continue;
            {
                std::lock_guard<std::mutex> guard(liveLock);
                auto it = ordersDone.find(OrderKey(member, player));
                if (it != ordersDone.end() && it->second.act == act && nowMs - it->second.ms < ORDER_DONE_MS)
                    continue;  // the code already did it for this bot (DoOrder)
                ordersDone[OrderKey(member, player)] = {act, nowMs};
            }
            memberAI->HushNextAck();  // the model's party line answers the order (CoaAckHush)
            memberAI->HandleCommand(CHAT_MSG_WHISPER, CommandOf(act), player);
        }
        return true;
    }
    // As if the player typed it: the command checks the player's rights on this bot. The model's line answers it:
    // no "Following"/"Staying" whisper on top (3.4.2-g, a test of 02/12: "Staying" whispered after "on attend un peu
    // ici" in a raid, the old group check sending the order here).
    botAI->HushNextAck();
    botAI->HandleCommand(CHAT_MSG_WHISPER, CommandOf(act), player);
    return true;
}

// The model did not take a party line or a /say it was asked (its model still loading, Ollama down, the end of a
// long talk): the bank answers it there, as CoaMind wants (29/11: "tu connais un bon coin pour pêcher ?" in /say got
// no answer, the same line again got one). The line's own language.
bool BankTalk(Player* bot, Player* to, std::string const& intent, std::string const& normalized, MindChannel ch,
              uint8 groupChat = 0)
{
    if (!bot || !to || intent == "note")
        return false;
    // A Spanish or German line: the bank has no lines in it, so the short one (CoaMind::ModelOnlyFallback), for a line
    // not understood only when it asks something (3.4.2-e, a test of 02/12: the followers of "¿qué tal?"
    // and the bank's answers in /p said nothing; German 3.6.1).
    // The talk's language: the line's, an order, BotTextLocale (German or Spanish chosen in the launcher, 3.6.1).
    int const lineLang = TalkLang(bot, to, normalized);
    if (CodedLanguage(lineLang) &&
        (intent != "fallback" || normalized.find("\xc2\xbf") != std::string::npos ||  // "¿": normalized has no "?"
         (lineLang == CoaMind::LANG_DE && CoaMind::GermanAsks(normalized))))
    {
        if (ch == MindChannel::Party && groupChat)
        {
            std::lock_guard<std::mutex> guard(liveLock);
            mindGroupChatOf[OrderKey(bot, to)] = groupChat;
        }
        uint64 const previous = MindTakes(bot, to);
        if (MindSay(bot, to, CoaMind::ModelOnlyFallback(lineLang, intent, uint32(rng.between(0, 999))), 0, ch))
            return true;
        MindRefused(bot, to, previous);
        return false;
    }
    ReactOptions opt;
    opt.force = true;
    opt.sayParty = ch == MindChannel::Party;
    opt.sayNear = ch == MindChannel::Say;
    opt.sayGuild = ch == MindChannel::Guild;
    opt.groupChat = groupChat;
    opt.locale = AnswerLocale(bot, to, LocaleOfLine(normalized));
    ReactOptions::Said said;
    opt.said = &said;
    uint64 const playerKey = to->GetGUID().GetRawValue();
    uint64 const botKey = bot->GetGUID().GetRawValue();
    bool const group = ch == MindChannel::Party || ch == MindChannel::Guild;
    if (group)
    {
        // 3.4.2-b, a test of 02/12: in group and guild chat, never a line that repeats one of the bots'
        // recent answers to the player ("salut, quoi de neuf ?" twice), a follower's line no shorter than 4 words
        // ("yo", "good u?") and said by its burst's last moment (SayBy), else nothing.
        uint64 const nowMs = GameTime::GetGameTimeMS().count();
        std::vector<std::string> heard;
        bool follower = false;
        {
            std::lock_guard<std::mutex> guard(liveLock);
            heard = mindCrowd.HeardTexts(playerKey, nowMs);
            opt.sayByMs = mindCrowd.SayBy(playerKey, botKey);
            follower = mindCrowd.IsFollower(playerKey, botKey);
        }
        opt.reject = [heard](std::string const& line) { return CoaMindCrowd::RepeatsHeard(line, heard); };
        opt.minWords = follower ? 4 : 0;
        // Not understood, in a group: no "pardon ?" (3.4.2-b: a bot named answered "ça se passe bien ?" so).
        if (intent == "fallback")
        {
            LOG_INFO("playerbots.coa", "CoaMind: {} -> {}: line not understood, no bank answer in group chat",
                     bot->GetName(), to->GetName());
            return false;
        }
    }
    if (!React(bot, "wh_" + intent, to, "w" + std::to_string(bot->GetGUID().GetCounter()), opt))
        return false;
    if (group)
    {
        // A raid or battleground burst: the next bot speaks after this line (the bank's text is not kept as the next
        // one's context, only the model's answers); the line joins the answers a later one must not repeat.
        std::lock_guard<std::mutex> guard(liveLock);
        if (ch == MindChannel::Party)
            mindCrowd.Said(playerKey, botKey, bot->GetName(), std::string(), said.dueMs, uint32(rng.between(0, 999)));
        mindCrowd.Heard(playerKey, botKey, said.text, GameTime::GetGameTimeMS().count());
    }
    return true;
}

// Free to talk in the player's group chat: in the world, out of combat, not muted, alive (in a battleground a dead
// bot waiting for its rez talks too: the natural moment).
bool FreeInGroupChat(Player* member, Player* player)
{
    if (!member)
        return false;
    // A random bot, or the player's own alt (AiPlayerbot.CoaMind.IncludeAlts).
    PlayerbotAI* const memberAI = GET_PLAYERBOT_AI(member);
    Player* const master = memberAI ? memberAI->GetMaster() : nullptr;
    if (!CoaLiveMindRules::MindBot(IsRandom(member), sPlayerbotAIConfig.coaMindIncludeAlts,
                                   player && master == player))
        return false;
    if (!member->IsInWorld() || member->IsInCombat() || CoaBotMute::IsMuted(member))
        return false;
    return member->IsAlive() || member->InBattleground();
}

// Why a member is not free to talk (FreeInGroupChat false), for the log.
char const* NotFreeWhy(Player* member, Player* player)
{
    PlayerbotAI* const memberAI = GET_PLAYERBOT_AI(member);
    Player* const master = memberAI ? memberAI->GetMaster() : nullptr;
    if (!CoaLiveMindRules::MindBot(IsRandom(member), sPlayerbotAIConfig.coaMindIncludeAlts, player && master == player))
        return "not a mind bot";
    if (!member->IsInWorld())
        return "not in the world";
    if (member->IsInCombat())
        return "in combat";
    if (CoaBotMute::IsMuted(member))
        return "muted";
    if (!member->IsAlive() && !member->InBattleground())
        return "dead";
    return "free";
}

// A member's role for the bots' talk: its strategies (what it does in a fight) or its active specialization (3.4.2-b,
// a test of 02/12: "pas de soigneur" in a raid of 26; a bot just invited may not have its strategies yet).
uint8 TalkRole(Player* member)
{
    using namespace CoaLiveMindRules;
    if (PlayerbotAI::IsTank(member) || PlayerbotAI::IsTank(member, true))
        return ROLE_TANK;
    if (PlayerbotAI::IsHeal(member) || PlayerbotAI::IsHeal(member, true))
        return ROLE_HEAL;
    return ROLE_DPS;
}

// Free to talk in guild chat: as in group chat, but a fight or death far away does not stop a line typed in /g (3.4.2,
// the test of 01/12: "et toi Neliasto la forme ?" in /g, the bot named was busy and no one answered).
bool FreeInGuildChat(Player* member, Player* player)
{
    if (!member)
        return false;
    PlayerbotAI* const memberAI = GET_PLAYERBOT_AI(member);
    Player* const master = memberAI ? memberAI->GetMaster() : nullptr;
    if (!CoaLiveMindRules::MindBot(IsRandom(member), sPlayerbotAIConfig.coaMindIncludeAlts,
                                   player && master == player))
        return false;
    return member->IsInWorld() && !CoaBotMute::IsMuted(member);
}

// A party line or a /say of a real player (AiPlayerbot.CoaMind.Group): one bot answers it with the model, the one
// named, targeted or holding the floor, or for a line to the whole group one bot of it, at the party's pace. False:
// the bank's ways stay as they are.
bool HearMindLine(Player* player, std::string const& msg, Group* group, uint32 chatType)
{
    using namespace CoaLiveMindRules;
    if (!OnWorldThread() || !Enabled() || !sPlayerbotAIConfig.coaMindGroup || !player || !IsRealPlayer(player) ||
        msg.empty())
        return false;
    MindHandler mind;
    std::shared_ptr<Bank const> current;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        mind = mindHandler;
        current = bank;
    }
    if (!mind || !current)
        return false;
    std::string lowered;
    std::string normalized;
    std::string const intent = LineIntent(*current, msg, lowered, normalized);
    // A request to group in /say: the bank's whisper answer, which invites when the bot is free (never the model,
    // which would promise a group the bot does not send). In the group, the player is already grouped. A request
    // form only: the bank's "group" keywords ("groupe", "donjon", "party") also catch "mon groupe de raid est nul".
    bool const sayGroup = !group && intent == "group" && AsksGroup(normalized);
    if (!sayGroup && !CoaMind::MindIntent(intent))
    {
        // A group line the model does not take (a command, trade, group...): said in the log (3.4.2-e, a test
        // of 02/12: "ça va ?" in a raid, no answer and no trace).
        if (group)
            LOG_INFO("playerbots.coa", "CoaMind: group line of {}: intent {}, not a talk line (the bank's own replies)",
                     player->GetName(), intent);
        return false;
    }
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    uint64 const playerKey = player->GetGUID().GetRawValue();

    Player* bot = nullptr;
    if (group)
    {
        // A playerbots command ("follow", "stay"...) is the group's to do, not to talk about.
        static std::set<std::string> const commands = ChatTriggerContext().supports();
        // A report command in a sentence ("dps meter ?") is talk (ReportTalk, 3.5): the random bots no longer take it.
        if (IsCommand(lowered, commands) && !ReportTalk(lowered, commands))
        {
            LOG_INFO("playerbots.coa", "CoaMind: group line of {}: a bot command, no talk", player->GetName());
            return false;
        }
        auto const chat = CoaMindCrowd::ChatOf(chatType);
        uint8 const playerSub = group->GetMemberGroup(player->GetGUID());
        std::vector<Member> members;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (!member || member == player || !GET_PLAYERBOT_AI(member))
                continue;
            // A party line in a raid reaches the player's subgroup only: a bot of another one answers where the
            // player never sees it (3.4.2, the user's raid of 10: "Sannise nods at you", no text, three times).
            if (!CoaMindCrowd::HearsLine(chat, group->isRaidGroup(), playerSub,
                                         group->GetMemberGroup(member->GetGUID())))
                continue;
            std::string name = member->GetName();
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            members.push_back({member->GetGUID().GetRawValue(), name, FreeInGroupChat(member, player), TalkRole(member)});
        }
        uint64 holder = 0;
        bool calm = false;
        bool holderNamed = false;
        {
            std::lock_guard<std::mutex> guard(liveLock);
            // The bot the player's last line named, 15 s at most: the next line is its own (raid included, 3.4.2).
            if (uint64 const named = mindPace.LastNamed(playerKey, nowMs, CoaLiveMindRules::NAMED_FLOOR_SECONDS))
                holder = named, holderNamed = true;
            if (!holder)
                holder = mindFloor.Holder(playerKey, nowMs);
            if (!holder)  // the bot of the last line, still typing its answer, has the floor already (Pace::LastBot)
                holder = mindPace.LastBot(playerKey, nowMs,
                                          std::min<uint32>(sPlayerbotAIConfig.coaMindFloorSeconds, CoaLiveMindRules::PENDING_FLOOR_SECONDS));
            // A new line of the player: the followers of the line before say nothing more.
            mindCrowd.Stop(playerKey);
            calm = mindCrowd.Calm(playerKey, nowMs);
        }
        // "quelqu'un joue tank ?": the bot with the role answers (the user's rule, 29/11).
        uint8 const role = AsksRole(normalized, lowered.find('?') != std::string::npos);
        // "les tanks ça va ?": every free bot of the role answers, one after the other (3.4.2, the user's raid of
        // 01/12); a line that names a bot: that bot alone.
        bool anyNamed = false;
        for (Member const& m : members)
            anyNamed = anyNamed || Names(lowered, m.lowerName);
        uint8 const addressed = anyNamed ? uint8(ROLE_NONE) : AddressedRole(msg);
        std::vector<uint64_t> roleBots;
        if (addressed != ROLE_NONE)
            roleBots = RoleAnswerers(
                members, addressed,
                std::min<uint32>(sPlayerbotAIConfig.coaMindRaidRepliesMax, CoaMindCrowd::REPLIES_HARD_MAX),
                {uint32(rng.between(0, 1000)), uint32(rng.between(0, 1000)), uint32(rng.between(0, 1000))});
        uint64 target = !roleBots.empty()
                            ? roleBots.front()
                            : PartyTarget(lowered, intent, members, holder, uint32(rng.between(0, 1000)), role,
                                          chat != CoaMindCrowd::Chat::Party &&
                                              group->GetMembersCount() >= CoaMindCrowd::CROWD_MIN,
                                          holderNamed);
        // A language order or its lifting is always answered by one free bot, in any form: the draw of a raid took
        // none for "/raid hablad español" (3.4.2-g, a test of 02/12: the order taken silently, never acknowledged).
        if (!target && (CoaMind::LanguageOrder(lowered) >= 0 || CoaMind::LanguageFree(lowered)))
            for (Member const& m : members)
                if (m.eligible)
                {
                    target = m.guid;
                    break;
                }
        if (!target)
        {
            // A bot named but not free to answer: said in the log, with why (3.4.2-b, the probe of 02/12: "hello
            // Gustavos Bot" in a raid, no answer and no trace).
            for (Member const& m : members)
                if (Names(lowered, m.lowerName))
                    if (Player* named = ObjectAccessor::FindPlayer(ObjectGuid(m.guid)))
                        LOG_INFO("playerbots.coa", "CoaMind: group line of {} names {}, who may not answer ({})",
                                 player->GetName(), named->GetName(), NotFreeWhy(named, player));
            // No bot free (a fight): said in the log; a language order ("/p parlez anglais") or its lifting is still
            // taken, by any bot of the group, silently (3.4.2-b, the probe of 02/12: the order lost in a fight).
            std::string why;
            for (Member const& m : members)
                if (Player* b = ObjectAccessor::FindPlayer(ObjectGuid(m.guid)))
                    why += (why.empty() ? "" : ", ") + b->GetName() + " " + NotFreeWhy(b, player);
            LOG_INFO("playerbots.coa", "CoaMind: group line of {}: no bot may answer ({})", player->GetName(),
                     why.empty() ? "no bot hears it" : why);
            if (!members.empty() &&
                (CoaMind::LanguageOrder(lowered) >= 0 || CoaMind::LanguageFree(lowered)))
                if (Player* b = ObjectAccessor::FindPlayer(ObjectGuid(members.front().guid)))
                    mind(player, b, msg, "note", MindChannel::Party);
            return false;
        }
        // The line names its bot or asks its role: it is answered within the pace.
        bool named = false;
        bool directed = false;
        for (Member const& m : members)
            if (m.guid == target)
            {
                named = Names(lowered, m.lowerName);
                directed = named || (role != ROLE_NONE && m.role == role) || !roleBots.empty();
            }
        bool paced;
        {
            std::lock_guard<std::mutex> guard(liveLock);
            paced = mindPace.Take(playerKey, nowMs, sPlayerbotAIConfig.coaMindPartyPaceSeconds, target, directed);
        }
        bot = ObjectAccessor::FindPlayer(ObjectGuid(target));
        // "Wadron Bot suis-moi": the bot named does it, whatever the model says next; "all of you stay here" or an
        // order naming no bot: every bot of the group (OrderedBots, 29/11).
        std::vector<Player*> orderedNow;
        if (bool const question = lowered.find('?') != std::string::npos; OrderOf(normalized, question) != Act::None)
            for (uint64 const guid : OrderedBots(lowered, normalized, members))
                if (Player* ordered = ObjectAccessor::FindPlayer(ObjectGuid(guid)))
                    if (DoOrder(ordered, player, normalized, question))
                        orderedNow.push_back(ordered);
        NoteMindLine(player, msg);
        // Too soon after the last answer: no answer, but the line enters the bot's talk ("note"), for the next answers
        // and the memory ("call me Alex" lost in a group, 29/11).
        if (!paced)
        {
            LOG_INFO("playerbots.coa", "CoaMind: group line of {}: too soon after the last one (PartyPaceSeconds {}), "
                     "only heard by {}", player->GetName(), sPlayerbotAIConfig.coaMindPartyPaceSeconds,
                     bot ? bot->GetName() : std::string("nobody"));
            if (bot)
                mind(player, bot, msg, "note", MindChannel::Party);
            return false;
        }
        if (!bot)
            return false;
        {
            // The player's chat, and (a line to everyone in a raid or battleground of 10 or more) the bots that
            // answer after this one (CoaMindCrowd, AiPlayerbot.CoaMind.RaidRepliesMax).
            std::lock_guard<std::mutex> guard(liveLock);
            if (mindGroupChatOf.size() > TABLE_MAX)
                mindGroupChatOf.clear();
            mindGroupChatOf[OrderKey(bot, player)] = uint8(chat);
            uint32 const replies = CoaMindCrowd::Replies(true, chat, group->GetMembersCount(), directed, calm,
                                                         sPlayerbotAIConfig.coaMindRaidRepliesMax,
                                                         uint32(rng.between(0, 99)), uint32(rng.between(0, 99)),
                                                         sPlayerbotAIConfig.coaMindRaidRepliesMin);
            if (roleBots.size() > 1)
            {
                // A line to a role: the role's other free bots follow, in their drawn order.
                CoaMindCrowd::Burst burst;
                burst.firstBot = target;
                burst.followers.assign(roleBots.begin() + 1, roleBots.end());
                burst.line = msg;
                burst.intent = intent;
                burst.chat = uint8(chat);
                mindCrowd.Start(playerKey, std::move(burst), nowMs);
            }
            else if (replies > 1)
            {
                std::vector<uint64_t> freeBots;
                for (Member const& m : members)
                    if (m.eligible)
                        freeBots.push_back(m.guid);
                CoaMindCrowd::Burst burst;
                burst.firstBot = target;
                burst.followers = CoaMindCrowd::Followers(
                    freeBots, target, replies - 1, {uint32(rng.between(0, 1000)), uint32(rng.between(0, 1000))});
                burst.line = msg;
                burst.intent = intent;
                burst.chat = uint8(chat);
                if (!burst.followers.empty())
                    mindCrowd.Start(playerKey, std::move(burst), nowMs);
            }
        }
        NoteLineTo(bot, player);
        // "qui tank ?": the code says who holds the role in the whole group (RoleAnswer, 3.4.2), the model and the
        // bank aside (the bank had no such line: "je vois pas ce que tu veux dire").
        if (role != ROLE_NONE && roleBots.empty())
        {
            std::vector<std::string> others;
            bool askerHas = false;
            uint32 counts[3] = {0, 0, 0};  // tanks, healers, dps: CoaBots.log, to check the answer (3.4.2-b)
            std::string held;
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* m = ref->GetSource(); m && m->IsInWorld())
                {
                    uint8 const r = TalkRole(m);
                    ++counts[r == ROLE_TANK ? 0 : r == ROLE_HEAL ? 1 : 2];
                    if (r != role)
                        continue;
                    held += (held.empty() ? "" : ", ") + m->GetName();
                    if (m == bot)
                        continue;
                    if (m == player)
                        askerHas = true;
                    else
                        others.push_back(m->GetName());
                }
            LOG_INFO("playerbots.coa", "CoaMind: {} asks who {} in {} of {}: {} tanks, {} healers, {} dps; {} answers ({})",
                     player->GetName(), role == ROLE_TANK ? "tanks" : "heals", group->isRaidGroup() ? "the raid" : "the group",
                     group->GetMembersCount(), counts[0], counts[1], counts[2], bot->GetName(),
                     held.empty() ? "nobody" : held);
            std::string const text = RoleAnswer(role, TalkRole(bot) == role, others, askerHas,
                                                TalkLang(bot, player, normalized), group->isRaidGroup());
            // The line's ticket first, as AskMind takes it: MindSay swallows an answer to no line taken (3.4.2, the
            // probe of 02/12: "qui tank ?" 8 times, 0 answers).
            uint64 const previous = MindTakes(bot, player);
            if (!text.empty() && MindSay(bot, player, text, 0, MindChannel::Party))
                return true;
            MindRefused(bot, player, previous);
        }
        if (AskMind(mind, player, bot, msg, intent, MindChannel::Party))
        {
            // The model answers the order in party chat: no "Following"/"Staying" whisper on top (CoaAckHush).
            for (Player* ordered : orderedNow)
                if (PlayerbotAI* orderedAI = GET_PLAYERBOT_AI(ordered))
                    orderedAI->HushNextAck();
            return true;
        }
        if (BankTalk(bot, player, intent, normalized, MindChannel::Party, uint8(chat)))
            return true;
        LOG_INFO("playerbots.coa", "CoaMind: group line of {} to {}: neither the model nor the bank answered (intent {})",
                 player->GetName(), bot->GetName(), intent);
        return false;
    }

    // /say: the random bot the player targets, near enough to hear it.
    auto hears = [player](Player* b) {
        return b && IsRandom(b) && b->IsInWorld() && b->IsAlive() && !b->IsInCombat() &&
               b->GetMapId() == player->GetMapId() && b->IsWithinDist(player, SAY_RANGE) && !CoaBotMute::IsMuted(b);
    };
    bot = ObjectAccessor::FindPlayer(player->GetTarget());
    if (!hears(bot))
    {
        // No bot targeted (29/11: "c'est qui le plus beau ?" in /say got nothing twice): ONE random bot of the
        // player's faction within SAY_RANGE, alive and out of combat, answers: the one the line names, else the one
        // that holds the floor, else the nearest. With another real player within SAY_RANGE, only a named bot or the
        // floor holder: two players talking get no bot at each line. And the party's pace.
        bot = nullptr;
        uint64 holder = 0;
        {
            std::lock_guard<std::mutex> guard(liveLock);
            holder = mindFloor.Holder(playerKey, nowMs);
        }
        std::vector<Player*> hearing;
        for (Player* b : BotsNear(player, SAY_RANGE, true))
            if (hears(b) && b->GetTeamId() == player->GetTeamId())
                hearing.push_back(b);
        Player* nearest = nullptr;
        for (Player* b : hearing)
        {
            if (Names(lowered, b->GetName()))
            {
                bot = b;
                break;
            }
            if (b->GetGUID().GetRawValue() == holder)
                bot = b;
            if (!nearest || player->GetExactDistSq(b) < player->GetExactDistSq(nearest))
                nearest = b;
        }
        if (!bot && nearest && !RealPlayerNear(player, SAY_RANGE))
            bot = nearest;
        if (!bot)
            return false;
        // A bot the line does not name keeps the old ways for a hello (the greeting replies of HearGreeting, two bots)
        // and a group ask (no invite from a bot nobody asked; SquidBot's review, 29/11).
        bool const named = Names(lowered, bot->GetName());
        if (!named && (sayGroup || intent == "hello"))
            return false;
        bool paced;
        {
            std::lock_guard<std::mutex> guard(liveLock);
            paced = mindPace.Take(playerKey, nowMs, sPlayerbotAIConfig.coaMindPartyPaceSeconds,
                                  bot->GetGUID().GetRawValue(), named || bot->GetGUID().GetRawValue() == holder);
        }
        if (!paced)
            return false;
    }
    if (sayGroup)
        return OnWhisper(player, bot, msg);
    NoteMindLine(player, msg);
    NoteLineTo(bot, player);
    return AskMind(mind, player, bot, msg, intent, MindChannel::Say) ||
           BankTalk(bot, player, intent, normalized, MindChannel::Say);
}

// A real player's guild line (AiPlayerbot.CoaMind.Guild, 3.5, the user: "en /G par contre pas de reponse"): the bot
// the line names alone; else the one that holds the floor with the player, else (a line to everyone) one drawn among
// the free bots of the guild online, and now and then a second one (GuildReplies). The party's pace. With the model,
// else the bank, in guild chat. A playerbots command to the player's own bots: theirs, as before.
void HearGuildLine(Player* player, std::string const& msg)
{
    using namespace CoaLiveMindRules;
    if (!OnWorldThread() || !Enabled() || !sPlayerbotAIConfig.coaMindGuild || !player || !IsRealPlayer(player) ||
        !player->GetGuildId() || msg.empty())
        return;
    MindHandler mind;
    std::shared_ptr<Bank const> current;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        mind = mindHandler;
        current = bank;
    }
    if (!mind || !current)
        return;
    std::string lowered;
    std::string normalized;
    std::string const intent = LineIntent(*current, msg, lowered, normalized);
    if (!CoaMind::MindIntent(intent))
        return;
    static std::set<std::string> const commands = ChatTriggerContext().supports();
    if (IsCommand(lowered, commands) && !ReportTalk(lowered, commands))
        return;
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    uint64 const playerKey = player->GetGUID().GetRawValue();
    uint32 const guildId = player->GetGuildId();
    std::vector<Member> members;
    {
        std::shared_lock<std::shared_mutex> playersLock(*HashMapHolder<Player>::GetLock());
        for (auto const& [guid, member] : ObjectAccessor::GetPlayers())
        {
            if (!member || member == player || member->GetGuildId() != guildId || !GET_PLAYERBOT_AI(member) ||
                !member->IsInWorld())
                continue;
            std::string name = member->GetName();
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            members.push_back({member->GetGUID().GetRawValue(), name, FreeInGuildChat(member, player), ROLE_NONE});
        }
    }
    uint64 holder = 0;
    bool guildNamed = false;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        holder = mindFloor.Holder(playerKey, nowMs);
        if (!holder)
            holder = mindPace.LastBot(playerKey, nowMs,
                                          std::min<uint32>(sPlayerbotAIConfig.coaMindFloorSeconds, CoaLiveMindRules::PENDING_FLOOR_SECONDS));
        mindCrowd.Stop(playerKey);
        // A bot named keeps the player's next line (NAMED_FLOOR_SECONDS), as in a raid.
        if (uint64 const named = mindPace.LastNamed(playerKey, nowMs, CoaLiveMindRules::NAMED_FLOOR_SECONDS))
            holder = named, guildNamed = true;
    }
    // A line to the whole guild draws its first bot each time, as in a raid (3.4.2, the probe of 02/12: the same bot
    // first 11 times in 16): `crowd`; a line not to everyone keeps the floor's holder.
    uint64 const target = PartyTarget(lowered, intent, members, holder, uint32(rng.between(0, 1000)), ROLE_NONE, true,
                                      guildNamed);
    if (!target)
    {
        // A bot named but not free to answer (not a mind bot, muted): said in the log (3.4.2, the probe of 02/12).
        for (Member const& m : members)
            if (Names(lowered, m.lowerName))
                LOG_INFO("playerbots.coa", "CoaMind: guild line of {} names {}, who may not answer (not a mind bot, or muted)",
                         player->GetName(), m.lowerName);
        return;
    }
    bool named = false;
    std::vector<uint64_t> freeBots;
    for (Member const& m : members)
    {
        if (m.guid == target)
            named = Names(lowered, m.lowerName);
        if (m.eligible)
            freeBots.push_back(m.guid);
    }
    bool paced;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        paced = mindPace.Take(playerKey, nowMs, sPlayerbotAIConfig.coaMindPartyPaceSeconds, target, named);
    }
    Player* bot = ObjectAccessor::FindPlayer(ObjectGuid(target));
    if (!bot)
        return;
    NoteMindLine(player, msg);
    if (!paced)
    {
        mind(player, bot, msg, "note", MindChannel::Guild);
        return;
    }
    // "je suis quel rang ici ?": the code answers, one bot, the model aside (RankAnswer, 3.4.2-b).
    if (AsksRank(normalized, lowered.find('?') != std::string::npos))
    {
        NoteLineTo(bot, player);
        uint64 const previous = MindTakes(bot, player);
        if (MindSay(bot, player, RankAnswer(int(player->GetRank()), TalkLang(bot, player, normalized)), 0,
                    MindChannel::Guild))
            return;
        MindRefused(bot, player, previous);
    }
    // "who is the guild master?" (LeaderAnswer) and a line to a member who is not online (AwayAnswer): the code
    // answers, one bot, the model aside (3.4.2-e, a test of 02/12).
    if (Guild* const guild = sGuildMgr->GetGuildById(guildId))
    {
        std::string text;
        if (AsksLeader(normalized))
        {
            Guild::Member const* const leader = guild->GetMember(guild->GetLeaderGUID());
            text = LeaderAnswer(leader ? leader->GetName() : std::string(), guild->GetLeaderGUID() == player->GetGUID(),
                                guild->GetLeaderGUID() == bot->GetGUID(), TalkLang(bot, player, normalized));
        }
        else if (!named)
        {
            std::string word;
            for (size_t i = 0; i <= lowered.size() && text.empty(); ++i)
            {
                char const c = i < lowered.size() ? lowered[i] : ' ';
                if (c >= 'a' && c <= 'z')
                {
                    word += c;
                    continue;
                }
                if (word.size() >= 3)
                {
                    std::string name = word;
                    name[0] = char(name[0] - 'a' + 'A');
                    // A random bot's name ends with " Bot" (CoaBotNames): "Ruahuun how are you?" names "Ruahuun Bot"
                    // (3.4.2-g, a test of 02/12: two offline bots of the guild, another bot answered for them).
                    Guild::Member* m = guild->GetMember(name);
                    if (!m)
                        m = guild->GetMember(name + " Bot");
                    if (m && m->GetGUID() != player->GetGUID() && !m->FindPlayer())
                        text = AwayAnswer(name, TalkLang(bot, player, normalized));
                }
                word.clear();
            }
        }
        if (!text.empty())
        {
            NoteLineTo(bot, player);
            uint64 const previous = MindTakes(bot, player);
            if (MindSay(bot, player, text, 0, MindChannel::Guild))
                return;
            MindRefused(bot, player, previous);
        }
    }
    if (CoaMindCrowd::GuildReplies(named || target == holder, uint32(freeBots.size()), uint32(rng.between(0, 99))) > 1)
    {
        CoaMindCrowd::Burst burst;
        burst.firstBot = target;
        burst.followers = CoaMindCrowd::Followers(freeBots, target, 1, {uint32(rng.between(0, 1000))});
        burst.line = msg;
        burst.intent = intent;
        burst.chat = uint8(CoaMindCrowd::Chat::Guild);
        std::lock_guard<std::mutex> guard(liveLock);
        if (!burst.followers.empty())
            mindCrowd.Start(playerKey, std::move(burst), nowMs);
    }
    NoteLineTo(bot, player);
    if (!AskMind(mind, player, bot, msg, intent, MindChannel::Guild) &&
        !BankTalk(bot, player, intent, normalized, MindChannel::Guild))
        LOG_INFO("playerbots.coa", "CoaMind: guild line of {} to {}: neither the model nor the bank answered (intent {})",
                 player->GetName(), bot->GetName(), intent);
}

// World thread, each update: the next bot of a raid or battleground burst (CoaMindCrowd) answers the player's line,
// with the model when its queue is free (CoaMind), else the bank's short line. A bot no longer free: the next one.
void CrowdTick()
{
    if (!OnWorldThread() || !Enabled())
        return;
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    MindHandler mind;
    std::shared_ptr<Bank const> current;
    std::vector<std::pair<uint64, CoaMindCrowd::Burst>> due;
    std::vector<uint64> bots;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        mind = mindHandler;
        current = bank;
        for (uint64 const player : mindCrowd.Players())
        {
            CoaMindCrowd::Burst b;
            if (uint64 const bot = mindCrowd.Due(player, nowMs, &b))
            {
                due.emplace_back(player, std::move(b));
                bots.push_back(bot);
            }
        }
    }
    for (size_t i = 0; i < due.size(); ++i)
    {
        uint64 const playerKey = due[i].first;
        CoaMindCrowd::Burst const& b = due[i].second;
        Player* player = ObjectAccessor::FindPlayer(ObjectGuid(playerKey));
        Player* bot = ObjectAccessor::FindPlayer(ObjectGuid(bots[i]));
        bool spoke = false;
        bool const guild = b.chat == uint8(CoaMindCrowd::Chat::Guild);
        if (guild)
        {
            // A guild burst (3.5): the follower, still in the player's guild and free, answers in guild chat; without
            // the model, the bank's short line for a hello or a thanks only.
            if (mind && current && player && bot && player->GetGuildId() && bot->GetGuildId() == player->GetGuildId() &&
                FreeInGroupChat(bot, player))
            {
                std::string lowered;
                std::string normalized;
                LineIntent(*current, b.line, lowered, normalized);
                NoteLineTo(bot, player);
                spoke = (!b.bankOnly && AskMind(mind, player, bot, b.line, b.intent, MindChannel::Guild)) ||
                        (CoaMindCrowd::BankFollows(b.intent) &&
                         BankTalk(bot, player, b.intent, normalized, MindChannel::Guild));
            }
        }
        else if (mind && current && player && bot && InPlayersGroup(bot, player) &&
                 FreeInGroupChat(bot, player))
        {
            {
                std::lock_guard<std::mutex> guard(liveLock);
                mindGroupChatOf[OrderKey(bot, player)] = b.chat;
            }
            std::string lowered;
            std::string normalized;
            LineIntent(*current, b.line, lowered, normalized);
            NoteLineTo(bot, player);
            // Without the model, the bank follows only a hello, a how are you, a thanks... (CoaMindCrowd::BankFollows).
            spoke = (!b.bankOnly && AskMind(mind, player, bot, b.line, b.intent, MindChannel::Party)) ||
                    (CoaMindCrowd::BankFollows(b.intent) &&
                     BankTalk(bot, player, b.intent, normalized, MindChannel::Party, b.chat));
        }
        if (!spoke)
        {
            std::lock_guard<std::mutex> guard(liveLock);
            mindCrowd.Skip(playerKey, nowMs, uint32(rng.between(0, 999)));
        }
    }
}

bool CrowdCopies(Player* bot, Player* player, std::string const& say)
{
    if (!bot || !player)
        return false;
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    std::lock_guard<std::mutex> guard(liveLock);
    return mindCrowd.Copies(player->GetGUID().GetRawValue(), bot->GetGUID().GetRawValue(), say, nowMs);
}

bool CrowdFollower(Player* bot, Player* player)
{
    if (!bot || !player)
        return false;
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    std::lock_guard<std::mutex> guard(liveLock);
    return mindCrowd.FollowerInTime(player->GetGUID().GetRawValue(), bot->GetGUID().GetRawValue(), nowMs);
}

bool CrowdQuiet(Player* bot, Player* player)
{
    if (!bot || !player)
        return false;
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    std::lock_guard<std::mutex> guard(liveLock);
    uint64 const playerKey = player->GetGUID().GetRawValue();
    if (!mindCrowd.Quiet(playerKey, bot->GetGUID().GetRawValue()))
        return false;
    mindCrowd.Skip(playerKey, nowMs, uint32(rng.between(0, 999)));
    return true;
}

std::string CrowdEcho(Player* bot, Player* player)
{
    if (!bot || !player)
        return "";
    std::lock_guard<std::mutex> guard(liveLock);
    if (!mindCrowd.IsFollower(player->GetGUID().GetRawValue(), bot->GetGUID().GetRawValue()))
        return "";
    std::string const echo = mindCrowd.EchoFor(player->GetGUID().GetRawValue(), bot->GetGUID().GetRawValue());
    return echo.empty() ? std::string("-") : echo;
}

std::vector<std::string> CrowdStarts(Player* bot, Player* player)
{
    if (!bot || !player)
        return {};
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    std::lock_guard<std::mutex> guard(liveLock);
    return mindCrowd.Starts(player->GetGUID().GetRawValue(), bot->GetGUID().GetRawValue(), nowMs);
}

// A real player's line in a public channel (AiPlayerbot.CoaMind.Channels; AnswerChannelQuestions, world thread):
// ONE bot of `hearers` (free, of the player's faction, in their zone for Zone) answers it with the model. The bot
// the line names; else, for a question, the one that has the floor with the player, else one of BOTS_DRAWN drawn
// out of its own pace. The paces of CoaMindChannel::Gate (player, channel and faction, bot, the realm's minute).
// NoModel: the bank answers as before (the model off, cold or busy, the line not for the bots). Paced: the model is
// ready but a pace refuses, and the bank says nothing (CoaMindChannel::BankAfter).
CoaMindChannel::Outcome ChannelMind(Player* player, std::string const& channelName, std::string const& msg,
                                    bool question, std::vector<Player*> const& hearers)
{
    using namespace CoaLiveMindRules;
    using CoaMindChannel::Outcome;
    if (!OnWorldThread() || !Enabled() || !player || msg.empty() || hearers.empty())
        return Outcome::NoModel;
    MindHandler mind;
    MindReadyCheck ready;
    std::shared_ptr<Bank const> current;
    uint64 holder = 0;
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    uint64 const playerKey = player->GetGUID().GetRawValue();
    {
        std::lock_guard<std::mutex> guard(liveLock);
        mind = mindHandler;
        ready = mindReady;
        current = bank;
        holder = mindFloor.Holder(playerKey, nowMs);
    }
    if (!mind || !current)
        return Outcome::NoModel;
    std::string lowered;
    std::string normalized;
    std::string intent = LineIntent(*current, msg, lowered, normalized);
    CoaMindChannel::Limits limits;
    limits.playerSeconds = sPlayerbotAIConfig.coaMindChannelPlayerSeconds;
    limits.botSeconds = sPlayerbotAIConfig.coaMindChannelBotSeconds;
    limits.perMinute = sPlayerbotAIConfig.coaMindChannelPerMinute;
    Player* named = nullptr;
    for (Player* b : hearers)
        if (Names(lowered, b->GetName()))
        {
            named = b;
            break;
        }
    if (!named && !question)
        return Outcome::NoModel;  // no question, no bot named: the line is not for the bots
    Player* floorBot = nullptr;
    if (!named)
        for (Player* b : hearers)
            if (b->GetGUID().GetRawValue() == holder)
                floorBot = b;
    // Asked before the paces (CoaMind's own lock, never under liveLock): a paced line is silent only with a model
    // ready to answer the next one.
    bool const modelReady = ready && ready();
    std::string const scope = "c" + std::to_string(player->GetTeamId()) + "|" + channelName;
    Player* bot = nullptr;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        // The floor's bot only out of its own pace; else one of BOTS_DRAWN (EXE final 8: it lost every question).
        uint64 const speaker = CoaMindChannel::Speaker(
            named ? named->GetGUID().GetRawValue() : 0, floorBot ? floorBot->GetGUID().GetRawValue() : 0,
            floorBot && channelGate.BotFree(floorBot->GetGUID().GetRawValue(), nowMs, limits));
        bot = named ? named : (speaker ? floorBot : nullptr);
        if (!bot)
        {
            std::vector<Player*> drawn;
            for (uint32 i = 0; i < CoaMindChannel::BOTS_DRAWN * 4 && drawn.size() < CoaMindChannel::BOTS_DRAWN; ++i)
            {
                Player* b = hearers[rng.between(0, uint32(hearers.size() - 1))];
                if (channelGate.BotFree(b->GetGUID().GetRawValue(), nowMs, limits))
                    drawn.push_back(b);
            }
            if (!drawn.empty())
                bot = drawn[rng.between(0, uint32(drawn.size() - 1))];
        }
        if (!bot || !channelGate.Allow(playerKey, scope, bot->GetGUID().GetRawValue(), nowMs, limits, named != nullptr))
            return modelReady ? Outcome::Paced : Outcome::NoModel;
        mindChannelOf[OrderKey(bot, player)] = channelName;
        if (mindChannelOf.size() > 20000)
            mindChannelOf.clear();
    }
    // A greeting, a trade or a group line never reaches here as a question (CoaChanAsk::Classify); a named bot's line
    // is talk to the model.
    if (!CoaMind::MindIntent(intent))
        intent = "fallback";
    NoteMindLine(player, msg);
    NoteLineTo(bot, player);
    if (!AskMind(mind, player, bot, msg, intent, MindChannel::Channel))
        return Outcome::NoModel;
    std::lock_guard<std::mutex> guard(liveLock);
    channelGate.Take(playerKey, scope, bot->GetGUID().GetRawValue(), nowMs);
    return Outcome::Answered;
}

// The moments noted since the last update, to CoaMind's sink (world thread, no CoA Live lock held).
void GiveMindEvents()
{
    std::vector<CoaLiveMind::Event> noted = CoaLiveMind::TakeEvents();
    if (noted.empty())
        return;
    MindEventSink sink;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        sink = mindEventSink;
    }
    if (!sink)
        return;
    for (CoaLiveMind::Event const& e : noted)
        sink(e.bot, e.player, e.key, e.detail);
}

bool AnswerFromBank(Player* bot, Player* to, std::string const& intent, MindChannel ch, int locale)
{
    if (!OnWorldThread() || !Enabled() || !bot || !to)
        return false;
    ReactOptions opt;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        if (!MindAnswersLocked(bot->GetGUID(), to->GetGUID(), 0))
        {
            // The player said more meanwhile, the bank took it: no answer to the old line.
            LOG_INFO("playerbots.coa", "CoaMind: {} -> {}: the bank's answer to an older line, not said",
                     bot->GetName(), to->GetName());
            return true;
        }
        // A raid or battleground line: the bank's answer goes back in the player's chat, as the model's would (3.5:
        // it went to the bot's own subgroup, unseen by a player of another one: a burst with no answer at all).
        if (ch == MindChannel::Party)
        {
            auto const chat = mindGroupChatOf.find(OrderKey(bot, to));
            opt.groupChat = chat == mindGroupChatOf.end() ? 0 : chat->second;
        }
    }
    opt.force = true;
    opt.sayParty = ch == MindChannel::Party;
    opt.sayNear = ch == MindChannel::Say;
    opt.sayGuild = ch == MindChannel::Guild;
    // The answer's language when the model's side knows it (an order: "speak english"), else the language of the
    // player's last line to the model (NoteMindLine). A locale the bank has no line in: English (LinesOf).
    opt.locale = locale >= 0 ? locale : AnswerLocale(bot, to, LocaleOfLine(MindLastLine(to)));
    // A channel line the model did not take (busy, late, refused): the bank's channel answer, in that channel.
    if (ch == MindChannel::Channel)
    {
        {
            std::lock_guard<std::mutex> guard(liveLock);
            auto const where = mindChannelOf.find(OrderKey(bot, to));
            if (where == mindChannelOf.end())
                return false;
            opt.sayChannel = where->second;
        }
        return React(bot, "chan_question", to, "c" + std::to_string(to->GetTeamId()) + "|" + opt.sayChannel, opt);
    }
    return React(bot, "wh_" + intent, to, "w" + std::to_string(bot->GetGUID().GetCounter()), opt);
}

// World thread: the passings noted by the bots' updates. The greeter (CoaMind) first; else, or for "Bank" when
// the bank has no greet_known line, the bank's greet_pass as with CoaMind off.
void GreetPassings()
{
    std::vector<Passing> noted;
    MindGreeter greeter;
    MindMomentSource moments;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        noted.swap(passings);
        greeter = mindGreeter;
        moments = mindMoments;
    }
    float const greetRange = static_cast<float>(sPlayerbotAIConfig.coaLiveGreetRange);
    for (Passing const& p : noted)
    {
        Player* bot = ObjectAccessor::FindPlayer(p.bot);
        Player* player = ObjectAccessor::FindPlayer(p.player);
        if (!bot || !player || !bot->IsInWorld() || !player->IsInWorld() || !bot->IsAlive() || bot->IsInCombat() ||
            bot->GetMapId() != player->GetMapId() || bot->GetInstanceId() != player->GetInstanceId() ||
            !bot->IsWithinDist(player, greetRange) || TalkingWith(bot, player) || !GreetPace(bot, player, false))
            continue;
        std::string const scope = "p" + std::to_string(player->GetGUID().GetCounter());
        MindGreet const how = greeter ? greeter(bot, player) : MindGreet::None;
        if (how == MindGreet::Taken)
        {
            GreetPace(bot, player, true);
            continue;
        }
        // A moment lived together ("still thinking about our Deadmines run"): the bank's chance decides, the same bot
        // recalls one to the same player at most every 6 hours.
        std::string key, detail;
        static std::unordered_map<uint64, uint64> recalled;  // bot and player -> when (world thread)
        uint64 const recallNow = GameTime::GetGameTime().count();
        uint64 const recallPair = (uint64(bot->GetGUID().GetCounter()) << 32) | player->GetGUID().GetCounter();
        if (recalled.size() > 5000)
            std::erase_if(recalled, [&](auto const& r) { return r.second + RECALL_PLAYER_CD_S <= recallNow; });
        auto const lastRecall = recalled.find(recallPair);
        if (how == MindGreet::Bank && moments &&
            (lastRecall == recalled.end() || lastRecall->second + RECALL_PLAYER_CD_S <= recallNow) &&
            moments(bot->GetGUID().GetCounter(), player->GetGUID().GetCounter(), key, detail))
        {
            ReactOptions recall;
            recall.perSubjectCdS = GREET_PLAYER_CD_S;
            recall.sayWhisper = true;  // between the two of them, not for everyone around
            recall.extra["place"] = detail;
            if (React(bot, "greet_" + key, player, scope, recall))
            {
                recalled[recallPair] = recallNow;
                GreetPace(bot, player, true);
                continue;
            }
        }
        ReactOptions opt;
        opt.perSubjectCdS = GREET_PLAYER_CD_S;
        if (how == MindGreet::Bank && React(bot, "greet_known", player, scope, opt))
        {
            GreetPace(bot, player, true);
            continue;
        }
        React(bot, "greet_pass", player, scope, opt);
    }
}

void RegisterMindGreeter(MindGreeter greeter)
{
    std::lock_guard<std::mutex> guard(liveLock);
    mindGreeter = std::move(greeter);
}

void RegisterMindMomentSource(MindMomentSource source)
{
    std::lock_guard<std::mutex> guard(liveLock);
    mindMoments = std::move(source);
}

void RegisterMindReady(MindReadyCheck ready)
{
    std::lock_guard<std::mutex> guard(liveLock);
    mindReady = std::move(ready);
}

void RegisterMindEventSink(MindEventSink sink)
{
    std::lock_guard<std::mutex> guard(liveLock);
    mindEventSink = std::move(sink);
}

void RegisterMindLocaleSource(MindLocaleSource source)
{
    std::lock_guard<std::mutex> guard(liveLock);
    mindLocaleSource = std::move(source);
}

void NoteEvent(Player* bot, Player* player, std::string const& key, std::string const& detail)
{
    if (!bot || !player)
        return;
    CoaLiveMind::QueueEvent(bot->GetGUID().GetCounter(), player->GetGUID().GetCounter(), key, detail);
}

bool MailCod(Player* bot, Player* to, ObjectGuid item, uint32 price)
{
    if (!bot || !to || !price)
        return false;
    Item* carried = bot->GetItemByGuid(item);
    if (!carried || carried->IsSoulBound() || carried->IsInTrade() || !carried->GetTemplate())
        return false;
    SendCod(bot, to, carried, price);
    return true;
}

std::string SystemLine(Player* reader, std::string const& situation,
                       std::unordered_map<std::string, std::string> const& slots)
{
    if (!Enabled())
        return "";
    std::shared_ptr<Bank const> current;
    {
        std::lock_guard<std::mutex> guard(liveLock);
        current = bank;
    }
    if (!current)
        return "";
    uint8 locale = LOCALE_enUS;
    if (reader && reader->GetSession())
        locale = static_cast<uint8>(reader->GetSession()->GetSessionDbLocaleIndex());
    std::map<std::string, std::string> const values(slots.begin(), slots.end());
    Pick const pick = Draw(*current, situation, locale, reader ? LevelBand(reader->GetLevel()) : 0, ARCH_NONE,
                           rng.Roll(sPlayerbotAIConfig.coaLiveRareChance), nullptr, nullptr, values, rng);
    return pick.line ? pick.text : "";
}

void OnResurrectAccepted(Player* bot, ObjectGuid by)
{
    if (!Enabled() || !IsRandom(bot))
        return;
    Player* caster = ObjectAccessor::FindPlayer(by);
    if (caster && IsRealPlayer(caster))
        React(bot, "rez_received", caster, "r" + std::to_string(bot->GetGUID().GetCounter()));
}
}  // namespace CoaLive


using Acore::ChatCommands::ChatCommandTable;
using Acore::ChatCommands::Console;

// SquidBots Lite asks the soul of a bot (WORLD-PROTOCOLE-3.0 §0, §3): "SQBW\tSOUL?" whispered (addon) to the bot,
// or "SQBW\tSOUL?\t<name>" whispered to oneself. Only a bot of the asker's group, of the asker's account or under the
// asker's command; anyone else gets "notyours". Only this request word is stopped; any other SQBW word goes on to
// the other bricks' handlers.
std::mutex soulAddonLock;
CoaSoulAddon::Throttle soulAddonThrottle;

class CoaSoulAddonScript : public PlayerScript
{
public:
    CoaSoulAddonScript() : PlayerScript("CoaSoulAddonScript", {PLAYERHOOK_CAN_PLAYER_USE_PRIVATE_CHAT}) {}

    bool OnPlayerCanUseChat(Player* player, uint32 type, uint32 lang, std::string& msg, Player* receiver) override
    {
        std::string name;
        if (type != CHAT_MSG_WHISPER || lang != LANG_ADDON || !player || !receiver ||
            !CoaSoulAddon::ParseRequest(msg, name))
            return true;
        // Off: as before, no answer (the addon takes the feature as off after 6 s).
        if (!sPlayerbotAIConfig.coaSoulEnable || !sPlayerbotAIConfig.coaSoulAddon)
            return true;

        bool const toSelf = receiver == player;
        Player* bot = toSelf ? (name.empty() ? nullptr : ObjectAccessor::FindPlayerByName(name, true)) : receiver;
        {
            std::lock_guard<std::mutex> guard(soulAddonLock);
            if (!soulAddonThrottle.Allow(player->GetGUID().GetRawValue(), bot ? bot->GetGUID().GetRawValue() : 0,
                                         GameTime::GetGameTimeMS().count()))
                return false;  // too many: dropped, no answer
        }

        PlayerbotAI* botAI = bot ? GET_PLAYERBOT_AI(bot) : nullptr;
        bool mine = false;
        if (botAI && bot != player)
        {
            mine = InPlayersGroup(bot, player) || botAI->GetMaster() == player ||
                   (bot->GetSession() && player->GetSession() &&
                    bot->GetSession()->GetAccountId() == player->GetSession()->GetAccountId());
        }

        // The answer comes from where the question went: the bot, or the asker itself.
        Player* from = toSelf ? player : receiver;
        std::string const line = mine ? CoaSoulAddon::Line(bot->GetName(), CoaSoul::Get(bot)) : CoaSoulAddon::NotYours();
        from->Whisper(std::string(CoaSoulAddon::PREFIX) + line, LANG_ADDON, player);
        from->Whisper(std::string(CoaSoulAddon::PREFIX) + "-", LANG_ADDON, player);
        return false;
    }
};

// A bot's full name in any GM command (".guild invite \"Tianor Bot\" ..."): the core turned it into "Tianorbot",
// nobody. The quoted name of a character becomes its guid, which every player argument takes, and the command runs
// again with it; any other command goes on untouched.
class CoaBotNameCommandScript : public AllCommandScript
{
public:
    CoaBotNameCommandScript() : AllCommandScript("CoaBotNameCommandScript", {ALLCOMMANDHOOK_ON_TRY_EXECUTE_COMMAND}) {}

    bool OnTryExecuteCommand(ChatHandler& handler, std::string_view cmdStr) override
    {
        if (cmdStr.find('"') == std::string_view::npos)
            return true;
        std::string const rewritten = CoaQuotedNamesToGuids(std::string(cmdStr), [](std::string const& name) -> uint64_t
        {
            ObjectGuid guid = sCharacterCache->GetCharacterGuidByName(name);
            if (guid.IsEmpty())
            {
                // "tianor bot": each word with a capital, as the bots' names are written.
                std::string capitals = name;
                bool start = true;
                for (char& c : capitals)
                {
                    if (c == ' ')
                        start = true;
                    else if (start)
                    {
                        c = char(std::toupper(static_cast<unsigned char>(c)));
                        start = false;
                    }
                    else
                        c = char(std::tolower(static_cast<unsigned char>(c)));
                }
                guid = sCharacterCache->GetCharacterGuidByName(capitals);
            }
            return guid.IsEmpty() ? 0 : guid.GetCounter();
        });
        if (rewritten.empty())
            return true;
        Acore::ChatCommands::TryExecuteCommand(handler, rewritten);
        return false;  // done with the guid
    }
};

class CoaSoulCommandScript : public CommandScript
{
public:
    CoaSoulCommandScript() : CommandScript("CoaSoulCommandScript") {}

    // ".bot coatalents": the CoA random bots online, and those still short of their build's talents (a capped
    // rebuild in progress, or a difference to look at).
    static bool HandleCoaTalents(ChatHandler* handler)
    {
        uint32 bots = 0, incomplete = 0, entries = 0;
        std::string sample;
        std::shared_lock<std::shared_mutex> lock(*HashMapHolder<Player>::GetLock());
        for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
        {
            if (!player || !player->IsInWorld() || !IsRandom(player) || !IsAscensionCustomClassId(player->getClass()))
                continue;
            ++bots;
            if (uint32 const missing = CoaTalentsMissing(player))
            {
                ++incomplete;
                entries += missing;
                if (incomplete <= 5)
                    sample += " " + player->GetName() + "(" + std::to_string(missing) + ")";
            }
        }
        handler->PSendSysMessage("CoA talents: {} CoA random bots online, {} short of their build ({} entries):{}",
                                 bots, incomplete, entries, sample);
        return true;
    }

    // ".bot trainercheck": the random bots online that a trainer could still teach something (AiPlayerbot.CoaLive.
    // TrainerDedup must leave the same share as without it).
    static bool HandleTrainerCheck(ChatHandler* handler)
    {
        uint32 bots = 0, behind = 0, spells = 0;
        std::shared_lock<std::shared_mutex> lock(*HashMapHolder<Player>::GetLock());
        for (auto const& [guid, player] : ObjectAccessor::GetPlayers())
        {
            if (!player || !player->IsInWorld() || !IsRandom(player))
                continue;
            ++bots;
            if (uint32 const n = PlayerbotFactory::CountTeachableSpells(player))
            {
                ++behind;
                spells += n;
            }
        }
        handler->PSendSysMessage("Trainers: {} random bots online, {} could still learn something ({} spells)",
                                 bots, behind, spells);
        return true;
    }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable soulTable = {
            {"set", HandleSoulSet, SEC_GAMEMASTER, Console::Yes},
            {"", HandleSoul, SEC_GAMEMASTER, Console::Yes},
        };
        static ChatCommandTable botTable = {
            {"soul", soulTable},
            {"coatalents", HandleCoaTalents, SEC_GAMEMASTER, Console::Yes},
            {"trainercheck", HandleTrainerCheck, SEC_GAMEMASTER, Console::Yes},
        };
        static ChatCommandTable commandTable = {
            {"bot", botTable},
        };
        return commandTable;
    }

    // "Kegarink Bot", Kegarink Bot or kegarink bot: quotes dropped, the name as written first, then each word with
    // a capital (normalizePlayerName lowers the surname: "Kegarink bot" is nobody).
    static std::string Unquoted(std::string text)
    {
        text = Acore::String::Trim(text);
        if (text.size() >= 2 && text.front() == '"' && text.back() == '"')
            text = Acore::String::Trim(text.substr(1, text.size() - 2));
        return text;
    }

    static Player* Bot(ChatHandler* handler, std::string const& written)
    {
        std::string const name = Unquoted(written);
        Player* bot = name.empty() ? nullptr : ObjectAccessor::FindPlayerByName(name, true);
        if (!bot && !name.empty())
        {
            std::string capitals = name;
            bool start = true;
            for (char& c : capitals)
            {
                if (c == ' ')
                    start = true;
                else if (start)
                {
                    c = char(std::toupper(static_cast<unsigned char>(c)));
                    start = false;
                }
                else
                    c = char(std::tolower(static_cast<unsigned char>(c)));
            }
            bot = ObjectAccessor::FindPlayerByName(capitals, true);
        }
        if (!bot || !sRandomPlayerbotMgr.IsRandomBot(bot))
        {
            handler->PSendSysMessage("No random bot named {} online.", name);
            return nullptr;
        }
        return bot;
    }

    // .bot soul <name>: the soul of a random bot (drawn even when the souls are off, to see what it would be).
    static bool HandleSoul(ChatHandler* handler, char const* args)
    {
        std::string const name = args ? Acore::String::Trim(std::string(args)) : "";
        if (name.empty())
        {
            handler->SendSysMessage("Usage: .bot soul <name> | .bot soul set <name> <lazy|quester|wanderer|trader|pvp>");
            return true;
        }
        Player* bot = Bot(handler, name);
        if (!bot)
            return true;
        CoaSoul::Soul const s = CoaSoul::Get(bot);
        handler->PSendSysMessage("{}: {} (pace {}, sociability {}, curiosity {}, greed {}, aggression {}){}",
                                 bot->GetName(), CoaSoul::ArchetypeName(s.archetype), s.pace, s.sociability,
                                 s.curiosity, s.greed, s.aggression,
                                 CoaSoul::Enabled() ? "" : " - souls are off (AiPlayerbot.CoaSoul.Enable = 0)");
        return true;
    }

    // .bot soul set <name> <archetype>: for the benches.
    static bool HandleSoulSet(ChatHandler* handler, char const* args)
    {
        std::string const text = args ? std::string(args) : "";
        size_t const space = text.find_last_of(' ');
        if (space == std::string::npos)
        {
            handler->SendSysMessage("Usage: .bot soul set <name> <lazy|quester|wanderer|trader|pvp>");
            return true;
        }
        std::string const name = Unquoted(text.substr(0, space));
        std::string const kind = Acore::String::Trim(text.substr(space + 1));
        uint8 archetype = CoaSoul::ARCHETYPE_COUNT;
        for (uint8 a = 0; a < CoaSoul::ARCHETYPE_COUNT; ++a)
            if (kind == CoaSoul::ArchetypeName(a))
                archetype = a;
        if (archetype == CoaSoul::ARCHETYPE_COUNT)
        {
            handler->SendSysMessage("Archetype: lazy, quester, wanderer, trader or pvp.");
            return true;
        }
        Player* bot = Bot(handler, name);
        if (!bot)
            return true;
        CoaSoul::SetArchetype(bot, archetype);
        handler->PSendSysMessage("{} is now {}.", bot->GetName(), kind);
        return true;
    }
};

namespace
{
class CoaLiveGroupScript : public GroupScript
{
public:
    CoaLiveGroupScript() : GroupScript("CoaLiveGroupScript", {GROUPHOOK_ON_ADD_MEMBER}) {}
    void OnAddMember(Group* group, ObjectGuid guid) override { CoaLive::MemberJoined(group, guid); }
};
}  // namespace

void AddSC_coa_live()
{
    new CoaLiveGroupScript();
    new CoaSoulCommandScript();
    new CoaBotNameCommandScript();
    new CoaSoulAddonScript();
    new CoaLivePlayerScript();
    new CoaLiveWorldScript();
    new CoaLiveUnitScript();
}
