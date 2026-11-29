/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COALIVEMINDRULES_H
#define _PLAYERBOT_COALIVEMINDRULES_H

#include <cstdint>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

// IA MIND+ L2 (3.4), the game side kept by CoA Live (CoaLiveMind.cpp), pure: which bot answers a party line or a
// targeted /say, the floor (one bot per player), the party pace, the bot that stays by its player while they talk,
// and the actions the model may propose (the code checks them). AiPlayerbot.CoaMind.Group, .Hold, .Actions, .Events.
namespace CoaLiveMindRules
{
constexpr float HOLD_RANGE = 30.0f;  // the player walked away: the bot goes on with its day
constexpr float SAY_RANGE = 20.0f;   // a /say reaches the bot the player targets within this
constexpr size_t TABLE_MAX = 20000;

// The line's first word is a playerbots command ("follow", "stay", "attack"...): the bots of the group do it, the
// model does not answer it.
inline bool IsCommand(std::string const& lowered, std::set<std::string> const& commands)
{
    size_t const start = lowered.find_first_not_of(' ');
    if (start == std::string::npos)
        return false;
    if (commands.count(lowered.substr(start)))
        return true;
    size_t const end = lowered.find(' ', start);
    return commands.count(lowered.substr(start, end == std::string::npos ? std::string::npos : end - start)) != 0;
}

// A whisper of the player to a random bot of its own group (its master): talk for IA MIND+ only when it can be no
// playerbots command. Not a command word ("follow", "stay", "q 123"), not a filter ("@tank attack", "#a stay",
// "+dps"), no link ("|Hitem"), no command separator. Else the commands take it as before.
inline bool TalkToOwnBot(std::string const& lowered, std::set<std::string> const& commands)
{
    size_t const start = lowered.find_first_not_of(' ');
    if (start == std::string::npos)
        return false;
    char const first = lowered[start];
    if (first == '@' || first == '#' || first == '+' || first == '-' || first == '!' || first == '.' || first == '~')
        return false;
    if (lowered.find('|') != std::string::npos || lowered.find('\\') != std::string::npos)
        return false;
    return !IsCommand(lowered, commands);
}

inline bool Letter(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (unsigned char)c >= 0x80; }

// "lyra, ça va ?" names Lyra; "lyrandor" does not.
inline bool Names(std::string const& lowered, std::string const& lowerName)
{
    if (lowerName.empty())
        return false;
    for (size_t at = lowered.find(lowerName); at != std::string::npos; at = lowered.find(lowerName, at + 1))
    {
        size_t const after = at + lowerName.size();
        if ((at == 0 || !Letter(lowered[at - 1])) && (after >= lowered.size() || !Letter(lowered[after])))
            return true;
    }
    return false;
}

// A line to the whole group: a question, or a hello, a how are you, a thanks, a goodbye.
inline bool ToGroup(std::string const& lowered, std::string const& intent)
{
    return lowered.find('?') != std::string::npos || intent == "hello" || intent == "howru" || intent == "thanks" ||
           intent == "bye";
}

struct Member
{
    uint64_t guid = 0;
    std::string lowerName;
    bool eligible = false;  // a random bot in the world, near enough to hear, not muted
};

// The one bot of the party that answers: the one named, else the one with the floor, else (a line to the group) one
// drawn by `draw`. 0: none, the bank's party ways stay as they are.
inline uint64_t PartyTarget(std::string const& lowered, std::string const& intent, std::vector<Member> const& members,
                            uint64_t floorHolder, uint32_t draw)
{
    for (Member const& m : members)
        if (Names(lowered, m.lowerName))
            return m.eligible ? m.guid : 0;  // a bot named but unable to answer: no other answers for it
    for (Member const& m : members)
        if (m.eligible && m.guid == floorHolder)
            return m.guid;
    if (!ToGroup(lowered, intent))
        return 0;
    std::vector<uint64_t> eligible;
    for (Member const& m : members)
        if (m.eligible)
            eligible.push_back(m.guid);
    return eligible.empty() ? 0 : eligible[draw % eligible.size()];
}

// The floor: the bot that answered a player keeps it FloorSeconds after its last line.
class Floor
{
public:
    void Give(uint64_t player, uint64_t bot, uint64_t nowMs, uint32_t seconds)
    {
        if (held_.size() > TABLE_MAX)
            held_.clear();
        held_[player] = {bot, nowMs + uint64_t(seconds) * 1000};
    }
    uint64_t Holder(uint64_t player, uint64_t nowMs) const
    {
        auto it = held_.find(player);
        return it == held_.end() || nowMs >= it->second.untilMs ? 0 : it->second.bot;
    }
    // Another bot has the floor with this player: it does not answer with the model.
    bool Blocks(uint64_t player, uint64_t bot, uint64_t nowMs) const
    {
        uint64_t const holder = Holder(player, nowMs);
        return holder && holder != bot;
    }

private:
    struct Held
    {
        uint64_t bot = 0;
        uint64_t untilMs = 0;
    };
    std::unordered_map<uint64_t, Held> held_;
};

// One model answer to a player's party lines per `seconds` (0: no limit).
class Pace
{
public:
    bool Take(uint64_t player, uint64_t nowMs, uint32_t seconds)
    {
        if (!seconds)
            return true;
        if (last_.size() > TABLE_MAX)
            last_.clear();
        auto it = last_.find(player);
        if (it != last_.end() && nowMs < it->second + uint64_t(seconds) * 1000)
            return false;
        last_[player] = nowMs;
        return true;
    }

private:
    std::unordered_map<uint64_t, uint64_t> last_;
};

// The bot that stays by its player while they talk.
enum class Hold
{
    Keep,
    Off,       // AiPlayerbot.CoaMind.Hold = 0, or the player's own group bot (it follows)
    Combat,
    Dead,
    Away,      // another map, too far, the player gone
    Travel,    // in a flight, a teleport, a queue's call: its own plans take it
    Order,     // a command it was given
    Expired
};

struct HoldState
{
    bool on = true;
    bool inPlayersGroup = false;
    bool inCombat = false;
    bool alive = true;
    bool playerThere = true;  // in the world, same map
    float distance = 0.0f;
    bool travelling = false;
    bool ordered = false;
};

inline Hold Check(HoldState const& s, uint64_t nowMs, uint64_t untilMs)
{
    if (!s.on || s.inPlayersGroup)
        return Hold::Off;
    if (s.inCombat)
        return Hold::Combat;
    if (!s.alive)
        return Hold::Dead;
    if (!s.playerThere || s.distance > HOLD_RANGE)
        return Hold::Away;
    if (s.travelling)
        return Hold::Travel;
    if (s.ordered)
        return Hold::Order;
    return nowMs >= untilMs ? Hold::Expired : Hold::Keep;
}

// Who may be held: a random bot, out of the player's group, that answered on a whisper or a /say.
inline bool MayHold(bool holdOn, bool randomBot, bool inPlayersGroup, bool party)
{
    return holdOn && randomBot && !inPlayersGroup && !party;
}

// The actions the model may propose. Anything else does nothing ("forget" stays with CoaMind).
enum class Act
{
    None,
    Invite,
    Follow,
    Wait
};

inline Act ActOf(std::string const& action)
{
    if (action == "invite")
        return Act::Invite;
    if (action == "follow")
        return Act::Follow;
    if (action == "wait")
        return Act::Wait;
    return Act::None;
}

// The same test as the bank's "wh_group_yes": no group on either side, not in an instance or a fight, level within 5.
inline bool FreeToGroup(bool botGrouped, bool playerGrouped, bool instance, bool combat, uint32_t botLevel,
                        uint32_t playerLevel)
{
    int32_t const gap = int32_t(botLevel) - int32_t(playerLevel);
    return !botGrouped && !playerGrouped && !instance && !combat && gap <= 5 && gap >= -5;
}

// Follow and wait: a bot of the player's group only; the command then checks its own rights, as when typed.
inline bool ActAllowed(Act act, bool actionsOn, bool freeToGroup, bool sameGroup)
{
    if (!actionsOn)
        return false;
    switch (act)
    {
        case Act::Invite:
            return freeToGroup;
        case Act::Follow:
        case Act::Wait:
            return sameGroup;
        default:
            return false;
    }
}

// Follow and wait move a bot of the player's group: only when the player's line asks it, whatever the model says
// ("Yaesha, what's your class?" got "wait", and the bot stayed: the Pilote's test, 29/11). normalized: the line as
// CoaLiveRules::NormalizeWhisper makes it (lower case, words between spaces).
inline bool HasAny(std::string const& normalized, std::vector<char const*> const& words)
{
    for (char const* w : words)
        if (normalized.find(w) != std::string::npos)
            return true;
    return false;
}

inline bool AsksFollow(std::string const& normalized)
{
    static std::vector<char const*> const words = {
        // Never " suis " ("je suis mage") nor " viens " / " come " alone ("tu viens d'où ?", "where do you come from").
        " follow ", " suis moi ", " suis nous ", " suivez moi ", " viens avec ", " viens ici ", " viens là ",
        " venez ", " come with ", " come here ", " come on ", " on y va ", " let s go ", " lets go ", " with me ",
        " avec moi ", " on bouge "};
    return HasAny(normalized, words);
}

inline bool AsksWait(std::string const& normalized)
{
    static std::vector<char const*> const words = {
        " wait ", " stay ", " hold ", " stop ", " attends ", " attend ", " attendez ", " reste ", " restez ",
        " bouge pas ", " bougez pas ", " ne bouge ", " pause ", " pas bouger ", " un instant ", " une seconde ",
        " sec ", " brb "};
    return HasAny(normalized, words);
}

// The player's last line to the bot asks what the model proposes. asksGroup: CoaLiveRules::AsksGroup of that line
// (a request form, never the bank's broad "group" words), on top of FreeToGroup and CoaMind's "group" intent.
inline bool ActAsked(Act act, std::string const& normalized, bool asksGroup)
{
    if (act == Act::Follow)
        return AsksFollow(normalized);
    if (act == Act::Wait)
        return AsksWait(normalized);
    if (act == Act::Invite)
        return asksGroup;
    return false;
}

// The playerbots command the action types, as the player would.
inline char const* CommandOf(Act act) { return act == Act::Follow ? "follow" : act == Act::Wait ? "stay" : ""; }

// The moments the code notes (CoaLive::NoteEvent).
inline bool EventKey(std::string const& key)
{
    return key == "dungeon" || key == "rez" || key == "duel_won" || key == "duel_lost" || key == "order";
}
}  // namespace CoaLiveMindRules

#endif
