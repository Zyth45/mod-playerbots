/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAHIGHRISKREWARDRULES_H
#define PLAYERBOTS_COAHIGHRISKREWARDRULES_H

#include <algorithm>
#include <cstdint>
#include <vector>

// CoA 3.3.2 (issue #63): a small reward for killing an enemy bot that is in High-Risk. The core's High-Risk chest leaves
// bots out on purpose (unlimited bots would make gold and gear out of nothing); this pays a little instead: the gold of
// one creature of the bot's level and a grey item of its level, never the bot's own gear, with a daily cap per account
// kept in the database. Pure rules, tested apart from the server.
namespace CoaHighRiskRewardRules
{
constexpr uint32_t DaySeconds = 86400;

struct Settings
{
    uint32_t killsPerDay = 10;            // rewarded kills per account and day
    uint32_t copperPerLevelPerDay = 100;  // gold per account and day: at most this x the killed bot's level
    uint32_t rekillSeconds = 1800;        // the same bot pays the same account once in this window
};

// The config's bounds (the launcher's too): no value turns the reward off or opens a farm; Enable is the only off switch.
constexpr uint32_t MinKillsPerDay = 1, MaxKillsPerDay = 100;
constexpr uint32_t MinCopperPerLevelPerDay = 1, MaxCopperPerLevelPerDay = 1000;
constexpr uint32_t MinRekillMinutes = 5, MaxRekillMinutes = 1440;

// The settings from the config's values, each brought within its bounds. clamped = a value was out of them.
inline Settings Bounded(uint32_t killsPerDay, uint32_t copperPerLevelPerDay, uint32_t rekillMinutes, bool& clamped)
{
    Settings s;
    s.killsPerDay = std::clamp(killsPerDay, MinKillsPerDay, MaxKillsPerDay);
    s.copperPerLevelPerDay = std::clamp(copperPerLevelPerDay, MinCopperPerLevelPerDay, MaxCopperPerLevelPerDay);
    uint32_t const minutes = std::clamp(rekillMinutes, MinRekillMinutes, MaxRekillMinutes);
    s.rekillSeconds = minutes * 60;
    clamped = s.killsPerDay != killsPerDay || s.copperPerLevelPerDay != copperPerLevelPerDay || minutes != rekillMinutes;
    return s;
}

// An account's day: kills rewarded and copper paid since the day began (realm time, UTC days).
struct Daily
{
    uint32_t day = 0;
    uint32_t kills = 0;
    uint32_t copper = 0;
};

inline uint32_t DayOf(uint32_t unixSeconds)
{
    return unixSeconds / DaySeconds;
}

// A new day starts the counts again.
inline Daily Today(Daily daily, uint32_t day)
{
    if (daily.day != day)
        daily = Daily{day, 0, 0};
    return daily;
}

// Who is paid: a real player (not a bot) who killed an enemy bot in High-Risk, in the open world, on an honorable kill
// (the bot above the killer's grey level), and the bot neither the killer's own (same account, its master) nor in its
// group. minLevel = High-Risk's own minimum (15).
struct Kill
{
    bool killerIsBot = false;
    bool victimIsBot = false;
    bool victimHighRisk = false;
    bool openWorld = false;
    bool sameTeam = false;
    bool sameAccount = false;
    bool killerIsMaster = false;
    bool sameGroup = false;
    uint32_t victimLevel = 0;
    uint32_t killerGrayLevel = 0;
    uint32_t minLevel = 15;
};

inline bool Rewarded(Kill const& k)
{
    return !k.killerIsBot && k.victimIsBot && k.victimHighRisk && k.openWorld && !k.sameTeam && !k.sameAccount &&
           !k.killerIsMaster && !k.sameGroup && k.victimLevel >= k.minLevel && k.victimLevel > k.killerGrayLevel;
}

// The same bot paid this account a short while ago: no new reward (killing it again and again pays nothing).
inline bool Recent(uint32_t lastAt, uint32_t now, uint32_t windowSeconds)
{
    return lastAt && now >= lastAt && now - lastAt < windowSeconds;
}

// The copper of one kill: one creature's gold at the bot's level, within what the account has left today. 0 once the
// day's kills are used.
inline uint32_t Copper(uint32_t creatureCopper, uint32_t victimLevel, Daily const& today, Settings const& s)
{
    if (today.kills >= s.killsPerDay)
        return 0;
    uint64_t const ceiling = uint64_t(victimLevel) * s.copperPerLevelPerDay;
    if (today.copper >= ceiling)
        return 0;
    return uint32_t(std::min<uint64_t>(creatureCopper, ceiling - today.copper));
}

// One kill paid: the day's counts.
inline Daily Pay(Daily today, uint32_t copper)
{
    ++today.kills;
    today.copper += copper;
    return today;
}

// A creature template, for its gold: normal rank only (no elite, rare or boss gold).
struct CreatureGold
{
    uint32_t minLevel = 0;
    uint32_t maxLevel = 0;
    uint32_t rank = 0;
    uint32_t minGold = 0;
    uint32_t maxGold = 0;
};

// The gold of one creature at each level 1..maxLevel: the mean of (minGold + maxGold) / 2 over the normal creatures
// that carry gold and can be of that level. A level without one takes the nearest level below (0 below the first).
inline std::vector<uint32_t> GoldByLevel(std::vector<CreatureGold> const& creatures, uint32_t maxLevel)
{
    std::vector<uint64_t> sum(maxLevel + 1, 0), count(maxLevel + 1, 0);
    for (CreatureGold const& c : creatures)
    {
        if (c.rank != 0 || !c.maxGold || !c.minLevel || c.minLevel > c.maxLevel)
            continue;
        uint64_t const mean = (uint64_t(c.minGold) + c.maxGold) / 2;
        for (uint32_t l = c.minLevel; l <= std::min(c.maxLevel, maxLevel); ++l)
        {
            sum[l] += mean;
            ++count[l];
        }
    }
    std::vector<uint32_t> out(maxLevel + 1, 0);
    for (uint32_t l = 1; l <= maxLevel; ++l)
        out[l] = count[l] ? uint32_t(sum[l] / count[l]) : out[l - 1];
    return out;
}

// An item template, for the grey item.
struct ItemInfo
{
    uint32_t entry = 0;
    uint32_t quality = 0;
    uint32_t itemClass = 0;
    uint32_t subClass = 0;
    uint32_t itemLevel = 0;
    uint32_t sellPrice = 0;
    bool questOrUnique = false;
};

// Grey junk of the original game only: quality 0, class 15 subclass 0 ("Junk"), sold to a vendor, no quest item, no
// unique, and an id below the later expansions' (21000): never gear, never a later expansion item.
inline bool Junk(ItemInfo const& i)
{
    return i.quality == 0 && i.itemClass == 15 && i.subClass == 0 && i.sellPrice > 0 && !i.questOrUnique &&
           i.entry > 0 && i.entry < 21000;
}

// The junk of a level: item level within margin of it; the nearest item level when none is.
inline std::vector<uint32_t> JunkFor(std::vector<ItemInfo> const& items, uint32_t level, uint32_t margin)
{
    std::vector<uint32_t> out;
    uint32_t bestGap = UINT32_MAX;
    std::vector<uint32_t> nearest;
    for (ItemInfo const& i : items)
    {
        if (!Junk(i))
            continue;
        uint32_t const gap = i.itemLevel > level ? i.itemLevel - level : level - i.itemLevel;
        if (gap <= margin)
            out.push_back(i.entry);
        if (gap < bestGap)
        {
            bestGap = gap;
            nearest.clear();
        }
        if (gap == bestGap)
            nearest.push_back(i.entry);
    }
    return out.empty() ? nearest : out;
}
}  // namespace CoaHighRiskRewardRules

#endif
