/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAREBORNROLERULES_H
#define PLAYERBOTS_COAREBORNROLERULES_H

#include <array>
#include <cstdint>
#include <string>

// Classes whose tank tree the Warcraft Reborn bots never play (AiPlayerbot.CoaWcrNoTankClasses). A Death Knight bot
// tanked at 55 without Frost Presence, learned at 57, and held 47 % of the hits (Dungeon Clear bench, 19/12): it is
// no tank any more. Without the game objects, for the unit test.
namespace CoaRebornRoles
{
// Whether classId is in the list: class ids separated by commas, spaces or semicolons ("6", "6, 1"); empty: none.
inline bool ClassListed(std::string const& list, uint8_t classId)
{
    uint32_t value = 0;
    bool digits = false;
    for (size_t i = 0; i <= list.size(); ++i)
    {
        char const c = i < list.size() ? list[i] : ',';
        if (c >= '0' && c <= '9')
        {
            value = value * 10 + uint32_t(c - '0');
            digits = value < 1000;
            if (!digits)
                value = 1000;
            continue;
        }
        if (digits && value == classId)
            return true;
        value = 0;
        digits = false;
    }
    return false;
}

// A tree no bot of the class plays as itself: its role is tank and the class is listed.
inline bool Barred(bool classListed, bool treeIsTank)
{
    return classListed && treeIsTank;
}

// Whose tree the bar moves: a character of a random-bot account that is not an addclass one, in the random-bot
// rotation or not (Dungeon Clear logs its pool bots in outside the rotation). A player's own character and an addclass
// bot keep their tree.
// Account 0: a character the cache does not know keeps its tree.
inline bool RandomByAccount(uint32_t account, bool randomAccount, bool addclassAccount)
{
    return account && randomAccount && !addclassAccount;
}

// The tree a random bot moves to when its own is barred: the first tree of the class, in talent tab order, that is
// neither barred nor a healer's (a Blood Death Knight goes Frost); else the first one not barred; else its own.
inline uint8_t MovedSpec(uint8_t spec, std::array<bool, 3> const& barred, std::array<bool, 3> const& heal)
{
    if (spec >= barred.size() || !barred[spec])
        return spec;
    for (uint8_t i = 0; i < barred.size(); ++i)
        if (!barred[i] && !heal[i])
            return i;
    for (uint8_t i = 0; i < barred.size(); ++i)
        if (!barred[i])
            return i;
    return spec;
}
}  // namespace CoaRebornRoles

#endif
