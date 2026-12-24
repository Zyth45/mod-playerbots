/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COALIVE_H
#define PLAYERBOTS_COALIVE_H

#include "Common.h"
#include "ObjectGuid.h"
#include "CoaLootAskRules.h"

#include <functional>
#include <string>
#include <unordered_map>

class Player;
class PlayerbotAI;
struct ItemTemplate;
class Group;

// CoA Live (3.0, AiPlayerbot.CoaLive.Enable): random bots react like people around real players, with the lines and
// emotes of the bank of CoA IA MIND (playerbots_coa_live_*, CoaLiveRules.h). Every reaction is drawn, paced and
// typed with a human delay, then played by the world thread. Nothing runs, and nothing costs, when it is off.
namespace CoaLive
{
// The bank, from the playerbots database (at startup and on each config load). Empties the no-repeat rings.
void LoadBank();

// A text emote of this bot now, under AiPlayerbot.CoaLive.GroupEmotes.* (a group with a real player): true, and counted,
// when it may go. Any thread.
bool GroupEmoteAllowed(Player* bot);

// AiPlayerbot.CoaLive.PlayerReplies.Enable: a real player declined `bot`'s group invite (by its name); a real player
// shared a quest `bot` took; a real player joined a group of bots.
void InviteDeclined(Player* bot, std::string const& name);
void QuestShared(Player* bot, Player* sharer);
void MemberJoined(Group* group, ObjectGuid guid);

// AiPlayerbot.CoaLive.LootNeedAsk: a bot about to roll Need on `proto` in a dungeon with a real player may ask it
// first in party chat ("can i need on that? its bis for me"). NotAsked: vote as usual; Wait: hold the vote; Need: the
// players said yes; Greed: a no, or no answer in time. The bot's map thread.
CoaLootAsk::Outcome LootNeedAsk(Player* bot, ObjectGuid itemGuid, uint8 itemSlot, ItemTemplate const* proto,
                                int32 randomProperty, uint32 seenMs);

// Every bot's update (map thread): about every 5 s, a random bot looks for a real player to greet, or idles at the
// inn or in a capital in front of one.
void OnBotUpdate(Player* bot, PlayerbotAI* botAI, uint32 diff);

// A real player whispers a random bot that is not its own: the bot answers from the bank, after a human delay.
// True when the whisper was taken (the bot then does not read it as a command).
bool OnWhisper(Player* from, Player* to, std::string const& msg);
// The old free chat replies leave such whispers to the bank (PlayerbotAI::HearChat).
bool AnswersWhispers(PlayerbotAI* botAI, ObjectGuid from);

// AiPlayerbot.CoaLive.Chat.Enable (the launcher's "Bot chat" switch): false, no bot line is written. Other sessions
// writing their own lines ask it too.
bool ChatOn();
// IA MIND+ takes a real player's guild lines (AiPlayerbot.CoaMind.Guild, HearGuildLine), hellos and goodbyes
// included: CoaWorldGuilds then leaves them to it (3.4.2, the probe of 02/12: two answers from one bot).
bool MindGuildOn();
// The language to speak to this real player (3.4.2, the user's rule of 02/12): an order kept for every bot of the
// player first, else the language of the player's last line to the bots (a sure one), else BotTextLocale.
uint8 LocaleFor(Player* player);
// The module's older unsolicited lines (broadcasts, RandomBotTalk): false while the living chat speaks, unless
// AiPlayerbot.CoaLive.LegacyChat (CoaChatRules.h).
bool LegacyChatOn();
// The older "WTS [item] for <vendor price>" (suggest_sell): false while the living chat speaks (CoaChatRules.h).
bool LegacySellOn();

// The bot accepted a resurrection cast by "by".
void OnResurrectAccepted(Player* bot, ObjectGuid by);

// Sessions (AiPlayerbot.CoaLive.Sessions.Enable, RandomPlayerbotMgr): a session in the world and a break away, in
// seconds (0 when off: the old values). The bots online stay the bot count set: one leaves, another comes in.
uint32 SessionSeconds();
uint32 OfflineSeconds();
bool SessionsEnabled();
// The bot is at the water (Immersion), for world.json.
bool IsFishing(Player* bot);
// City Life (3.1.6): a random bot on a city visit goes fishing at the water of the city (within 60 yd), with the
// Immersion cap (AiPlayerbot.CoaLive.Immersion.FishingPerThousand). True when it does.
bool FishInCity(Player* bot, PlayerbotAI* botAI);
// A random bot on a gathering trip (herbs, ore) of CoA Live Immersion (world.json).
bool IsGathering(Player* bot);

// For the other sessions (CoA World...): their own situations of the bank, said the CoA Live way. Both cost nothing
// and give nothing when AiPlayerbot.CoaLive.Enable is 0 (the caller keeps its own text).
// SayLine: the bot draws a line of the situation (rules, chance, soul, no-repeat), filled with the bot's values and
// the slots ("city" fills %city), and says it on the line's channel after a human typing delay. False when the rule
// or the chance says no, or the bank has nothing to say. Any thread; played by the world thread.
bool SayLine(Player* bot, std::string const& situation, std::unordered_map<std::string, std::string> const& slots);
// HasLines: CoA Live is on and the bank has a rule and lines for the situation. SayLine's refusal is then its pace.
bool HasLines(std::string const& situation);
// BeforeBotLogout: a random bot's goodbye to its guild, said while it is still whole, just before its logout
// (PlayerbotHolder::LogoutPlayerBot). World thread. Never from OnPlayerLogout: its social list is freed by then.
void BeforeBotLogout(Player* bot);
// SystemLine: a line of the situation in the reader's language (English when it has none), filled with the slots
// only, for a system announce: no pace, no typo, no slang. Empty when there is none or a slot is missing.
std::string SystemLine(Player* reader, std::string const& situation,
                       std::unordered_map<std::string, std::string> const& slots);

// SayLine to one player: a whisper line (channel 6) of the situation goes to "to". False when "to" is not online.
// force: no chance roll and no scope limit (the bot's cooldown kept), for a line a deal waits on (CoA Economy: the
// artisan's "sent, COD 12g" and its thanks). A forced line to a real player answers what they asked: it is whispered
// even with the chat off (AiPlayerbot.CoaLive.Chat.Enable = 0), like "heal please"; CoA Live off, nothing.
bool SayLine(Player* bot, std::string const& situation, std::unordered_map<std::string, std::string> const& slots,
             ObjectGuid to, bool force = false);

// For CoA Economy (artisans): an announce that leads somewhere. Says the line (slots, plus %item and %price from
// the item and the price when absent) and keeps the offer 15 minutes, as a Trade WTS: a real player who answers
// gets the item by mail, cash on delivery at that price (wh_offer_cod), or a polite no (wh_offer_gone).
bool SayOffer(Player* bot, std::string const& situation, ObjectGuid item, uint32 price,
              std::unordered_map<std::string, std::string> const& slots);

// A whisper intent another session answers (the bank's intents table holds its keywords). Called before the
// default answer, on the world thread, with the whisper in lower case; true takes the whisper. Intent "*": a deal
// awaiting the player's answer (an artisan's quote); it sees every whisper first.
using WhisperHandler =
    std::function<bool(Player* from, Player* to, std::string const& lowered, std::string const& intent)>;
void RegisterWhisperHandler(std::string const& intent, WhisperHandler handler);
// ---- IA MIND+ (3.4): the interface between CoA Live (this file, CoA SquidBot) and CoaMind (IA MIND).
// Every call below is for the WORLD THREAD only: CoaMind calls them from its update (the drain of its workers'
// answers), never from a worker. Each returns false (or does nothing) when called from another thread.
// CoA Live calls CoaMind's handler and sink with no lock of its own held.
enum class MindChannel : uint8
{
    Whisper,  // a whisper to the bot
    Party,    // a party or raid line: the one bot that has the floor answers
    Say,      // a /say line of a player who targets the bot
    Channel,  // a line in a public channel (AiPlayerbot.CoaMind.Channels): the answer goes back in that channel
    Guild     // a guild line (AiPlayerbot.CoaMind.Guild, 3.5): one or two bots of the guild answer in guild chat
};
// CoaMind's answer to a conversation line (CoaMind::MindIntent) of a real player `from` to the random bot `to`. CoA
// Live has already chosen the bot (one per line), the floor and the party pace. True takes the line: CoaMind answers
// later with MindSay, or with AnswerFromBank when its model failed. False: the bank and the whisper talk's escape
// answer as with CoaMind off.
using MindHandler = std::function<bool(Player* from, Player* to, std::string const& msg, std::string const& intent,
                                       MindChannel ch)>;
void RegisterMindHandler(MindHandler handler);
// A free text of `bot` to `to` on `ch`, after a human typing delay, with a text emote at `to` first when near. It
// gives the bot the floor with `to` and holds it by them (AiPlayerbot.CoaMind.FloorSeconds, .HoldSeconds). False
// when CoA Live is off, its queue is full, or off the world thread.
bool MindSay(Player* bot, Player* to, std::string const& text, uint32 textEmote, MindChannel ch);
// `bot` in `player`'s group, read in that group's own roster (3.4.2-g, a test of 02/12: a bot in the
// roster, hearing /p, whose GetGroup() was another group, its answer dropped). Never two GetGroup() pointers compared.
bool InPlayersGroup(Player* bot, Player* player);
// The group chat (CoaMindCrowd::Chat) of `bot`'s next MindSay to `to` on MindChannel::Party: a raid line said in /raid
// (CoaMind's raid lines, 3.4.2).
void SetMindGroupChat(Player* bot, Player* to, uint8 chat);
// World thread: the MindSay lines of `bot` to `to` still being typed are dropped (the player said more meanwhile:
// never an answer after the player moved on). True when a text was dropped.
bool DropMindLine(Player* bot, Player* to);
// A raid or battleground burst (CoaMindCrowd): the answers the other bots already gave to the line `bot` answers
// now ("Name: text | ..."; "-": none kept, the bank's), empty when `bot` is not a burst's next bot for `player`.
std::string CrowdEcho(Player* bot, Player* player);
// The starts of the other bots' last answers to this player (two words each, 2 min): the model avoids them (3.4.2).
std::vector<std::string> CrowdStarts(Player* bot, Player* player);
// `say` copies word for word an answer another bot gave `player` within 2 minutes (CoaMindCrowd::Copy, 3.4.2).
bool CrowdCopies(Player* bot, Player* player, std::string const& say);
// `bot`, a burst's follower, had its answer refused: true when it says nothing (the line is not one everyone can
// echo); the burst goes on with its next bot. False: the bank answers, as for any bot.
bool CrowdQuiet(Player* bot, Player* player);
// `bot` is the burst's follower asked now for `player`'s line (false: the player said more, a new burst began, or
// the follower's turn passed): a follower's answer that comes after is never said (3.5).
bool CrowdFollower(Player* bot, Player* player);
// The model's proposed action ("invite", "follow", "wait"; anything else does nothing), checked here before it is
// done, with the rights the player has when typing the command (AiPlayerbot.CoaMind.Actions). True when done.
bool MindAct(Player* bot, Player* player, std::string const& action, MindChannel ch);
// The bank's answer of an intent ("wh_<intent>"), forced (no chance roll), on the line's channel.
// `locale`: the bank's language (the answer's, an order kept: 3.4.2); -1: the player's last line's.
bool AnswerFromBank(Player* bot, Player* to, std::string const& intent, MindChannel ch = MindChannel::Whisper,
                    int locale = -1);
// Moments a bot and a real player lived together, noted by the code with no model call: "dungeon" (detail: the
// dungeon's name), "rez" (the zone), "duel_won" and "duel_lost" (the zone; won or lost by the bot), "order" (the
// item's name). CoaMind keeps them in its memory of the pair.
using MindEventSink =
    std::function<void(uint32 botGuid, uint32 playerGuid, std::string const& key, std::string const& detail)>;
void RegisterMindEventSink(MindEventSink sink);
// The bank's locale an IA MIND+ language order asks for a bot and a player (an order, the alt's flag; 3.4.2); -1: none.
using MindLocaleSource = std::function<int(uint32 botGuid, uint32 playerGuid)>;
void RegisterMindLocaleSource(MindLocaleSource source);
// Notes a moment (AiPlayerbot.CoaMind.Events): any thread; CoA Live gives it to the sink at its next world update.
void NoteEvent(Player* bot, Player* player, std::string const& key, std::string const& detail);
// IA MIND+ L4 (Approach): a bot passing a real player it knows may greet them first. The bot's own update (its map
// thread) only notes the passing; CoA Live asks the greeter at its next update, on the WORLD THREAD, with no CoA
// Live lock held, when the greet pace still allows a greeting (one bot greets a player at a time, a bot greets the
// same player once an hour), the two still near each other. Taken: the greeter has queued its model call and
// answers later with MindSay.
enum class MindGreet : uint8
{
    None,   // not known: the bank's "greet_pass", as with CoaMind off
    Bank,   // known: the bank's "greet_known" (with %player), else "greet_pass"
    Taken   // known: CoaMind greets with MindSay(..., MindChannel::Say) once its model answers
};
using MindGreeter = std::function<MindGreet(Player* bot, Player* player)>;
void RegisterMindGreeter(MindGreeter greeter);
// A moment the bot remembers with the player (its key, "dungeon", and its detail, the dungeon's name), for a greeting of
// the bank ("greet_dungeon"): no model needed (3.7). False: none. World thread, CoaMind's own lock.
using MindMomentSource = std::function<bool(uint32 botGuid, uint32 playerGuid, std::string& key, std::string& detail)>;
void RegisterMindMomentSource(MindMomentSource source);
// IA MIND+ in the channels: true while CoaMind's model is on, reachable and warm. A channel question its paces refuse
// then gets no bank answer (CoaMindChannel::BankAfter); any thread, CoaMind's own lock.
using MindReadyCheck = std::function<bool()>;
void RegisterMindReady(MindReadyCheck ready);
// True on the world thread (CoA Live's update thread).
bool OnWorldThread();

// World thread: the item of the bot's bags by mail to "to", cash on delivery (the delivery delay of a player's
// mail to another account). False when the bot no longer has a tradable item under that guid.
bool MailCod(Player* bot, Player* to, ObjectGuid item, uint32 price);
}  // namespace CoaLive

void AddSC_coa_live();

#endif
