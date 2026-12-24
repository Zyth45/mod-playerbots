/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COAGUILDRECRUITRULES_H
#define _PLAYERBOT_COAGUILDRECRUITRULES_H

#include <algorithm>
#include <cstdint>
#include <string>

// AiPlayerbot.CoaRecruit.KeepRealGuildBots: a recruit is made ready before it is even offered ("lfg bot"), so asking
// for a tank turned the level 24 damage dealer of a player's guild into a level 40 tank, for good, invited or not.
// Recruiting now takes a bot of a player's guild only when its level and specialization already suit. And no upkeep
// strips or rebuilds it any more, alone or grouped: it grows by playing, with the player (PlayerbotFactory).
namespace CoaGuildRecruitRules
{
constexpr uint32_t LEVEL_RANGE = 2;

// LocaleConstant values (fr, de); any other is English.
constexpr uint8_t FRENCH = 2;
constexpr uint8_t GERMAN = 3;

// Whether a bot keeps its level, its gear, its enchantments and its bags. keyOn: KeepRealGuildBots; botAccount: of a
// random bot account (never a player's own character); playerGuild: its guild has a player's character; ordered: a
// player asked for new gear (autogear, init=...), which is his to decide.
inline bool Kept(bool keyOn, bool botAccount, bool playerGuild, bool ordered)
{
    return keyOn && botAccount && playerGuild && !ordered;
}

// A kept bot is still dressed when it wears next to nothing: it can win nothing in its starting weapon alone.
inline bool MayDressKept(uint32_t level, uint32_t worn) { return level >= 10 && worn <= 1; }

// How far from the player's level a protected bot may be: a wider range set by the server is kept, as a bot inside it
// is not rebuilt either.
inline uint32_t LevelRange(uint32_t levelTolerance) { return std::max(levelTolerance, LEVEL_RANGE); }

// Whether a bot can be taken: a protected one only when nothing in it has to change.
inline bool MayTake(bool isProtected, bool playsRole, bool needsRebuild)
{
    return !isProtected || (playsRole && !needsRebuild);
}

// Said to the player whose invitation is declined, in the language of its client. atCap: the player is at the level
// cap, where the finder takes no one below; else the bot is under level 15.
inline std::string Refusal(std::string const& bot, uint32_t botLevel, bool atCap, uint8_t locale)
{
    std::string const level = std::to_string(botLevel);
    if (locale == FRENCH)
        return bot + " est de niveau " + level + " et les bots d'une guilde de joueurs gardent leur niveau : il " +
               "d\xC3\xA9" "cline, car la recherche de donjon n'accepte personne " +
               (atCap ? "en dessous de ton niveau." : "en dessous du niveau 15.");
    if (locale == GERMAN)
        return bot + " ist Stufe " + level + ", und Bots einer Spielergilde behalten ihre Stufe: Einladung " +
               "abgelehnt, denn der Dungeonbrowser nimmt niemanden unter " + (atCap ? "deiner Stufe." : "Stufe 15.");
    return bot + " is level " + level + " and the bots of a player's guild keep their level: it declines, as the " +
           "Dungeon Finder takes no one " + (atCap ? "below your level." : "under level 15.");
}
}  // namespace CoaGuildRecruitRules

#endif
