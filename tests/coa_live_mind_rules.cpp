// CoA 3.4, IA MIND+ L2: the game side kept by CoA Live (CoaLiveMindRules.h).
#include "CoaLiveMindRules.h"

#include <cassert>

using namespace CoaLiveMindRules;

int main()
{
    // A playerbots command stays a command.
    std::set<std::string> const commands = {"follow", "stay", "attack", "q", "summon"};
    assert(IsCommand("follow", commands) && IsCommand("  stay here please", commands) && IsCommand("q 123", commands));
    assert(!IsCommand("how are you?", commands) && !IsCommand("", commands) && !IsCommand("following you!", commands));

    // A whisper to a bot of the player's own group: talk only when it can be no command.
    assert(TalkToOwnBot("salut !", commands) && TalkToOwnBot("what is your class ?", commands));
    assert(!TalkToOwnBot("follow", commands) && !TalkToOwnBot("q 123", commands) && !TalkToOwnBot("@tank attack", commands));
    assert(!TalkToOwnBot("#a stay", commands) && !TalkToOwnBot("+dps", commands) && !TalkToOwnBot("-loot", commands));
    assert(!TalkToOwnBot("u |cffffffff|hitem:2590|h[wool]|h|r", commands) && !TalkToOwnBot("  ", commands));
    assert(!TalkToOwnBot("follow\\\\stay", commands));

    // Named, as a word.
    assert(Names("lyra, ça va ?", "lyra") && Names("hey lyra!", "lyra") && Names("lyra", "lyra"));
    assert(!Names("lyrandor ?", "lyra") && !Names("malyra", "lyra") && !Names("anything", ""));
    assert(Names("salut éloïse", "éloïse"));

    // The one bot that answers a party line.
    std::vector<Member> const group = {{1, "lyra", true}, {2, "borin", true}, {3, "kael", false}};
    assert(PartyTarget("borin, tu viens ?", "fallback", group, 1, 0) == 2);  // named beats the floor
    assert(PartyTarget("kael tu es là ?", "fallback", group, 1, 0) == 0);    // named, unable: nobody
    assert(PartyTarget("on y va", "fallback", group, 1, 0) == 1);            // the floor
    assert(PartyTarget("on y va", "fallback", group, 3, 0) == 0);            // the floor's bot unable, not to the group
    assert(PartyTarget("on y va", "fallback", group, 0, 0) == 0);            // not to the group: the bank only
    assert(PartyTarget("ça va tout le monde ?", "howru", group, 0, 1) == 2);  // to the group: one drawn
    assert(PartyTarget("hello", "hello", group, 0, 2) == 1);
    assert(PartyTarget("hello", "hello", {{3, "kael", false}}, 0, 0) == 0);

    // The floor.
    Floor floor;
    floor.Give(100, 1, 1000, 60);
    assert(floor.Holder(100, 1000) == 1 && floor.Holder(100, 60999) == 1 && floor.Holder(100, 61000) == 0);
    assert(floor.Blocks(100, 2, 5000) && !floor.Blocks(100, 1, 5000) && !floor.Blocks(200, 2, 5000));
    floor.Give(100, 2, 70000, 60);
    assert(floor.Holder(100, 70000) == 2);

    // The party pace.
    Pace pace;
    assert(pace.Take(100, 1000, 10) && !pace.Take(100, 10999, 10) && pace.Take(100, 11000, 10));
    assert(pace.Take(200, 1000, 10) && pace.Take(300, 1, 0) && pace.Take(300, 2, 0));

    // The bot that stays.
    HoldState s;
    assert(Check(s, 1000, 2000) == Hold::Keep && Check(s, 2000, 2000) == Hold::Expired);
    HoldState g = s;
    g.inPlayersGroup = true;
    assert(Check(g, 1000, 2000) == Hold::Off);
    HoldState c = s;
    c.inCombat = true;
    assert(Check(c, 1000, 2000) == Hold::Combat);
    HoldState far = s;
    far.distance = 31.0f;
    assert(Check(far, 1000, 2000) == Hold::Away);
    HoldState t = s;
    t.travelling = true;
    assert(Check(t, 1000, 2000) == Hold::Travel);
    HoldState o = s;
    o.ordered = true;
    assert(Check(o, 1000, 2000) == Hold::Order);
    assert(MayHold(true, true, false, false) && !MayHold(true, true, false, true) && !MayHold(true, false, false, false) &&
           !MayHold(true, true, true, false) && !MayHold(false, true, false, false));

    // The actions: the model proposes, the code checks.
    assert(ActOf("invite") == Act::Invite && ActOf("follow") == Act::Follow && ActOf("wait") == Act::Wait);
    assert(ActOf("forget") == Act::None && ActOf("attack") == Act::None && ActOf("") == Act::None);
    assert(FreeToGroup(false, false, false, false, 20, 25) && !FreeToGroup(false, false, false, false, 20, 26));
    assert(!FreeToGroup(true, false, false, false, 20, 20) && !FreeToGroup(false, false, true, false, 20, 20));
    assert(ActAllowed(Act::Invite, true, true, false) && !ActAllowed(Act::Invite, true, false, false));
    assert(ActAllowed(Act::Follow, true, false, true) && !ActAllowed(Act::Follow, true, true, false));
    assert(ActAllowed(Act::Wait, true, false, true) && !ActAllowed(Act::Wait, false, false, true));
    assert(!ActAllowed(Act::None, true, true, true));
    assert(std::string(CommandOf(Act::Follow)) == "follow" && std::string(CommandOf(Act::Wait)) == "stay");

    // Follow and wait only when the player's line asks it (29/11: "what's your class?" made the bot stay).
    auto n = [](char const* s) {
        std::string out = " ";
        for (char const* c = s; *c; ++c)
        {
            unsigned char const u = (unsigned char)*c;
            if ((u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') || u >= 0x80)
                out += *c;
            else if (out.back() != ' ')
                out += ' ';
        }
        if (out.back() != ' ')
            out += ' ';
        return out;
    };
    assert(!ActAsked(Act::Wait, n("yaesha bot , what's your class?"), false) &&
           !ActAsked(Act::Follow, n("yaesha bot , what's your class?"), false));
    assert(ActAsked(Act::Wait, n("attends-moi 2 min"), false) && ActAsked(Act::Wait, n("wait here"), false) &&
           ActAsked(Act::Wait, n("bouge pas"), false));
    assert(ActAsked(Act::Follow, n("suis-moi"), false) && ActAsked(Act::Follow, n("follow me"), false) &&
           ActAsked(Act::Follow, n("on y va ?"), false));
    assert(!ActAsked(Act::Follow, n("je suis mage"), false) && !ActAsked(Act::Follow, n("tu viens d'où ?"), false) &&
           !ActAsked(Act::Follow, n("where do you come from?"), false) && !ActAsked(Act::Wait, n(""), false));
    assert(ActAsked(Act::Invite, n("anything"), true) && !ActAsked(Act::Invite, n("on groupe ?"), false) &&
           !ActAsked(Act::None, n("wait"), true));

    assert(EventKey("dungeon") && EventKey("order") && !EventKey("loot"));
    return 0;
}
