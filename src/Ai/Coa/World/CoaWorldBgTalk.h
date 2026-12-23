/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// What the bots call a battleground, and the placeholders of the bank's lines about it. No core, for
// tests/coa_world_bg_talk.cpp.

#ifndef PLAYERBOTS_COAWORLDBGTALK_H
#define PLAYERBOTS_COAWORLDBGTALK_H

#include <cstdint>
#include <string>
#include <unordered_map>

namespace CoaWorldBgTalk
{
enum class Lang : uint8_t { En, Fr, De };
enum class Goal : uint8_t { Flags, Bases, Army, Other };

struct Known
{
    uint32_t mapId;
    char const* en;
    char const* fr;
    char const* de;
    Goal goal;
    bool winter;
};
inline constexpr Known MAPS[] = {
    { 30, "AV", "Alterac", "Alterac", Goal::Army, false },
    { 489, "WSG", "Warsong", "Warsong", Goal::Flags, false },
    { 529, "AB", "Arathi", "Arathi", Goal::Bases, false },
    { 566, "EotS", "EOTS", "AdS", Goal::Other, false },  // both flags and bases, none of the lines' places
    { 1911, "Akhen", "Akhen", "Akhen", Goal::Flags, false },  // Akhen City Ruins (836 is its battlemaster id)
    { 1681, "AB", "Arathi", "Arathi", Goal::Bases, true },    // Arathi Basin (Winter)
    { 1682, "WSG", "Warsong", "Warsong", Goal::Flags, true },  // Warsong Gulch (Winter)
};

// %bg on every map known; %flagbg, %basebg, %armybg, %winterbg only where the line makes sense (a line whose placeholder
// has no value is not drawn). Empty: a map not known, only the lines with no name.
inline std::unordered_map<std::string, std::string> SlotsOf(uint32_t mapId, Lang lang)
{
    std::unordered_map<std::string, std::string> slots;
    for (Known const& k : MAPS)
        if (k.mapId == mapId)
        {
            std::string const name = lang == Lang::Fr ? k.fr : lang == Lang::De ? k.de : k.en;
            slots["bg"] = name;
            if (k.goal != Goal::Other)
                slots[k.goal == Goal::Flags ? "flagbg" : k.goal == Goal::Bases ? "basebg" : "armybg"] = name;
            if (k.winter)
                slots["winterbg"] = name;
        }
    return slots;
}
}  // namespace CoaWorldBgTalk

#endif
