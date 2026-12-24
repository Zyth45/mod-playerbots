#include "CoaChatRules.h"

#include <cassert>

int main()
{
    CoaChat::Parts on = CoaChat::PartsOf(true);
    assert(on.text && on.emote && on.emoteText && on.invite && on.cod);
    // Chat off: no line by any channel, no text emote line; the animation, the invite and the COD stay.
    CoaChat::Parts off = CoaChat::PartsOf(false);
    assert(!off.text && !off.emoteText && off.emote && off.invite && off.cod);
    // The 3.1 talking features follow the chat switch: off, none of them runs, whatever its own key says.
    assert(CoaChat::ChatFeatureOn(true, true, true));
    assert(!CoaChat::ChatFeatureOn(true, false, true) && !CoaChat::ChatFeatureOn(false, true, true) &&
           !CoaChat::ChatFeatureOn(true, true, false) && !CoaChat::ChatFeatureOn(false, false, false));
    assert(CoaChat::TradePaceRuns(true, 2) && !CoaChat::TradePaceRuns(false, 2) && !CoaChat::TradePaceRuns(true, 0));
    assert(CoaChat::ChannelLineAllowed(true) && !CoaChat::ChannelLineAllowed(false));
    assert(CoaChat::ChatReplyAllowed(true, false) && CoaChat::ChatReplyAllowed(false, true) &&
           !CoaChat::ChatReplyAllowed(false, false));
    // Older lines: silent while the living chat speaks, unless LegacyChat; as before with CoA Live off.
    assert(!CoaChat::LegacyLinesAllowed(true, true, false));
    assert(CoaChat::LegacyLinesAllowed(true, true, true));
    assert(CoaChat::LegacyLinesAllowed(false, true, false));
    assert(!CoaChat::LegacyLinesAllowed(false, false, true) && !CoaChat::LegacyLinesAllowed(true, false, true));
    // The older WTS (no offer behind it): never while the living chat speaks, LegacyChat or not (a player's report:
    // "how much?" to such a seller got "i'd check the AH first", never a quote); as before with CoA Live off.
    assert(!CoaChat::LegacySellAllowed(true, true, true) && !CoaChat::LegacySellAllowed(true, true, false));
    assert(CoaChat::LegacySellAllowed(false, true, false) && CoaChat::LegacySellAllowed(false, true, true));
    assert(!CoaChat::LegacySellAllowed(false, false, true) && !CoaChat::LegacySellAllowed(true, false, true));
    // The goodbye at logout: only before the core's logout begins (crash 14/11, a freed social list).
    assert(CoaChat::GoodbyeNow(true, false, false));
    assert(!CoaChat::GoodbyeNow(false, false, false) && !CoaChat::GoodbyeNow(true, true, false) &&
           !CoaChat::GoodbyeNow(true, false, true));

    // A bot's guild line: every client, a clientless bot only when it could answer.
    assert(CoaChat::HearsBotGuildLine(false, false, false, false));  // a player
    assert(CoaChat::HearsBotGuildLine(false, true, false, false));   // a selfbot
    assert(!CoaChat::HearsBotGuildLine(true, true, false, false));   // a bot: it would drop it
    assert(CoaChat::HearsBotGuildLine(true, true, false, true));     // its master speaks
    assert(CoaChat::HearsBotGuildLine(true, true, true, false));     // CoaLive.LegacyChat
    assert(CoaChat::HearsBotGuildLine(true, false, false, false));   // no AI yet: as before
    return 0;
}
