/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// What a guild hears of its bots' evening raid, and when. No core, for tests/coa_world_raid_talk.cpp.

#ifndef PLAYERBOTS_COAWORLDRAIDTALKRULES_H
#define PLAYERBOTS_COAWORLDRAIDTALKRULES_H

#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

namespace CoaWorldRaidTalkRules
{
inline constexpr uint32_t GUILD_MIN = 3;      // raiders of one guild before it is that guild's raid
inline constexpr uint32_t GUILD_STORIES = 2;  // raids a guild hears of in an evening: a few lines, never a running thread

struct Raid
{
    uint32_t mapId;
    char const* name;                 // as the bots say it, the same in every language
    std::vector<char const*> bosses;  // in order, the last one ends the raid
};

inline Raid const* RaidOf(uint32_t mapId)
{
    static Raid const raids[] = {
        { 409, "MC", { "Lucifron", "Magmadar", "Gehennas", "Garr", "Geddon", "Shazzrah", "Sulfuron", "Golemagg", "Ragnaros" } },
        { 309, "ZG", { "Jeklik", "Venoxis", "Mar'li", "Mandokir", "Gahz'ranka", "Thekal", "Arlokk", "Jin'do", "Hakkar" } },
        { 469, "BWL", { "Razorgore", "Vaelastrasz", "Broodlord", "Firemaw", "Ebonroc", "Flamegor", "Chromaggus", "Nefarian" } },
        { 249, "Onyxia", { "Onyxia" } },
    };
    for (Raid const& raid : raids)
        if (raid.mapId == mapId)
            return &raid;
    return nullptr;
}

struct Line
{
    std::string situation;
    std::string boss;
    uint32_t after;  // seconds from the start
};

// A raid of one boss (Onyxia): its name is the raid's, a line never says both.
inline bool OneBoss(Raid const& raid) { return raid.bosses.size() == 1; }

// An evening in 3 or 4 lines: the start, a boss on the way (two evenings in three), the last boss, the end (with a piece
// of loot when a raider of the guild got one). roll(n): 0 to n - 1.
template <class Roll>
std::vector<Line> Evening(Raid const& raid, bool loot, Roll&& roll)
{
    std::vector<Line> lines;
    lines.push_back({ "raidsim_start", "", 20 + uint32_t(roll(70)) });
    uint32_t const last = uint32_t(raid.bosses.size()) - 1;
    // 50 to 70 minutes, 15 to 25 for one boss.
    uint32_t const length = OneBoss(raid) ? 900 + uint32_t(roll(600)) : 3000 + uint32_t(roll(1200));
    if (last > 1 && roll(3))
    {
        uint32_t const boss = 1 + uint32_t(roll(last - 1));  // never the first pull nor the last boss
        lines.push_back({ "raidsim_boss", raid.bosses[boss], length * (boss + 1) / (last + 2) });
    }
    lines.push_back({ "raidsim_last", raid.bosses[last], length });
    lines.push_back({ loot ? "raidsim_loot" : "raidsim_end", "", length + 120 + uint32_t(roll(180)) });
    return lines;
}
}  // namespace CoaWorldRaidTalkRules

#endif
