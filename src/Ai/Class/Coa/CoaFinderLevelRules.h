/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COAFINDERLEVELRULES_H
#define _PLAYERBOT_COAFINDERLEVELRULES_H

#include <cstdint>
#include <string>

// CoA 3.3.2 (AiPlayerbot.CoaLive.InviteFinderLevel): a bot invited by hand that would keep its player's group out of
// the Dungeon Finder. A level 18 player had a level 1 tank in the group and an empty dungeon list (Discord, 27/11):
// the finder takes no one under level 15, and at the level cap no one below the player's level. The bots of the
// SquidBots bar are rebuilt at the player's level before they join (PrepareCoaRecruit); one invited by hand was not.
namespace CoaFinderLevelRules
{
constexpr uint32_t FINDER_MIN_LEVEL = 15;

inline bool BlocksFinder(uint32_t playerLevel, uint32_t botLevel, uint32_t maxLevel)
{
    return (playerLevel >= FINDER_MIN_LEVEL && botLevel < FINDER_MIN_LEVEL) ||
           (playerLevel >= maxLevel && botLevel < playerLevel);
}

enum class Invited
{
    Accept,   // nothing in the way
    Rebuild,  // a random bot: rebuilt at the player's level, as a bot of the bar
    Refuse,   // a random bot on a realm where bots keep their level (self-found, fresh start): it declines
    Warn      // the player's own character: never changed, the player is told
};

inline Invited ForInvite(bool blocks, bool randomBot, bool keepsLevel)
{
    if (!blocks)
        return Invited::Accept;
    if (!randomBot)
        return Invited::Warn;
    return keepsLevel ? Invited::Refuse : Invited::Rebuild;
}

inline std::string Why(uint32_t playerLevel, uint32_t maxLevel)
{
    return playerLevel >= maxLevel && playerLevel >= FINDER_MIN_LEVEL ? "the Dungeon Finder takes no one below your level"
                                                                        : "the Dungeon Finder takes no one under level 15";
}

// keptMode: "in self-found mode", "on this live server".
inline std::string Text(Invited what, std::string const& bot, uint32_t botLevel, uint32_t playerLevel, uint32_t maxLevel,
                        std::string const& keptMode)
{
    std::string const level = bot + " is level " + std::to_string(botLevel);
    switch (what)
    {
        case Invited::Rebuild:
            return bot + " was level " + std::to_string(botLevel) + ": brought to your level, as " +
                   Why(playerLevel, maxLevel) + ".";
        case Invited::Refuse:
            return level + " and bots keep their level " + keptMode + ": it declines, as " + Why(playerLevel, maxLevel) +
                   ".";
        case Invited::Warn:
            return level + ": " + Why(playerLevel, maxLevel) + " in your group.";
        default:
            return "";
    }
}
}  // namespace CoaFinderLevelRules

#endif
