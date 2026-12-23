#ifndef _PLAYERBOT_COACHATRULES_H
#define _PLAYERBOT_COACHATRULES_H

// AiPlayerbot.CoaLive.Chat.Enable (the launcher's "Bot chat" switch): what of a CoA Live line is played. Off, the
// bots write nothing (channels, say, party, guild, night bank, whisper answers, Trade), not even the chat line of a
// text emote ("X waves at you."), but what goes with a line still happens: the emote's animation, the group invite
// of a "sure, inviting", the COD mail of a sale. Pure rules (tests).
namespace CoaChat
{
struct Parts
{
    bool text = true;
    bool emote = true;
    bool emoteText = true;  // the emote as a text emote, with its chat line; false: its animation only
    bool invite = true;
    bool cod = true;
};

inline Parts PartsOf(bool chatOn)
{
    Parts p;
    p.text = chatOn;
    p.emoteText = chatOn;
    return p;
}

// The talking features (GreetReplies, ChannelQuestions, PlayerReplies, DungeonChat, LootNeedAsk, the lines other
// sessions say by CoaLive::SayLine): they run only while CoA Live and its chat are on. A player who turned the chat
// off before a feature came keeps the silence he chose.
inline bool ChatFeatureOn(bool liveOn, bool chatOn, bool featureOn) { return liveOn && chatOn && featureOn; }

// A goodbye at logout is said only by a bot still whole: in the world and not yet logging out. Once the core has
// begun its logout (OnPlayerLogout and after), its social list is freed and a guild line would read it.
inline bool GoodbyeNow(bool inWorld, bool sessionLoggingOut, bool playerLoggingOut)
{
    return inWorld && !sessionLoggingOut && !playerLoggingOut;
}

// The Trade pace only picks speakers for lines: off, it has nothing to do.
inline bool TradePaceRuns(bool chatOn, unsigned perMinute) { return chatOn && perMinute; }

// The module's older lines (broadcasts, suggestions, RandomBotTalk) go out by the guild, world and zone channels
// (PlayerbotAI::SayTo*): off, none of them. A bot's reply to what a player says near it or in a channel is
// kept for its master only (an order and its answer are not chat).
inline bool ChannelLineAllowed(bool chatOn) { return chatOn; }
inline bool ChatReplyAllowed(bool chatOn, bool fromMaster) { return chatOn || fromMaster; }

// 3.7.0: is a bot's guild line sent to this member? To anyone with a client (a player, a selfbot); to a bot without one
// only when it could answer it (ChatReplyAllowed: the older chat on, or its own master speaking).
inline bool HearsBotGuildLine(bool clientless, bool isBot, bool legacyChat, bool fromMaster)
{
    return !clientless || !isBot || ChatReplyAllowed(legacyChat, fromMaster);
}

// The module's older unsolicited lines (broadcasts, RandomBotTalk suggestions and replies to chatter): while the
// living chat speaks (CoaLive.Enable and CoaLive.Chat.Enable), its banks say these moments and the older lines
// stay silent, unless AiPlayerbot.CoaLive.LegacyChat = 1. With CoA Live off, they speak as before; with the chat
// off, never. EnableBroadcasts and RandomBotTalk keep the player's value.
inline bool LegacyLinesAllowed(bool liveOn, bool chatOn, bool legacyChat) { return chatOn && (!liveOn || legacyChat); }

// CoA Economy: the module's older "WTS [item] for <vendor price>" (SuggestTradeAction, suggest_sell) keeps no offer,
// so a player who whispers about it gets small talk, never a quote. While the living chat speaks, its own Trade WTS
// (with an offer, a quote and the COD) are the only ones, even with LegacyChat on; with CoA Live off, as before.
inline bool LegacySellAllowed(bool liveOn, bool chatOn, bool legacyChat)
{
    return LegacyLinesAllowed(liveOn, chatOn, legacyChat) && !(liveOn && chatOn);
}
}  // namespace CoaChat

#endif
