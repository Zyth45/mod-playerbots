/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA World: rules of the self-found population balance (CoaWorldPopulation.cpp), no game type, tested in
// tests/coa_world_population_rules.cpp.
//
// A self-found realm's bots level in one wave and, after some days, the levels behind it have no bot online. A
// bot's level and gear are never touched: only which bots are online changes. Each leveling band (1-9, 10-19, ...,
// 50-59) keeps FloorPct of the bots online, taken from the offline reserve of that band; a band above its floor
// sends a few bots offline (hibernation). The level 60 bots are one more band, sent offline only when the leveling
// bands have no bot to spare. Once the floors hold, the hibernating bots come back in turns, each in place of a bot
// of its band.
// With the rerolls on, 1-19 is one band with a floor of its own (LowLevelPct); when it has neither bots nor reserve
// enough, a level 60 bot starts a new level 1 character on its own account (WantsReroll), and the ordinary level 60
// bots are the first to go offline.

#ifndef PLAYERBOTS_COAWORLDPOPULATIONRULES_H
#define PLAYERBOTS_COAWORLDPOPULATIONRULES_H

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstddef>
#include <functional>
#include <utility>
#include <string>
#include <vector>

namespace CoaWorldPopulationRules
{
// 1-9, 10-19, 20-29, 30-39, 40-49, 50-59: leveling; 60 and above: the cap. With the rerolls on (lowTogether), 1-19 is
// all in the first band and the second one stays empty, with no floor.
constexpr std::size_t LevelingBands = 6;
constexpr std::size_t Bands = LevelingBands + 1;
constexpr std::size_t CapBand = LevelingBands;
using Counts = std::array<std::uint32_t, Bands>;

inline std::size_t BandOf(std::uint32_t level, bool lowTogether = false)
{
    if (lowTogether && level < 20)
        return 0;
    return level >= 60 ? CapBand : std::min<std::size_t>(level / 10, LevelingBands - 1);
}

// Defaults of AiPlayerbot.CoaWorld.Population.* and their bounds.
constexpr std::uint32_t FloorPct = 7;        // of the bots online, for each leveling band (6 x 7 = 42 %)
constexpr std::uint32_t TopKeepPct = 10;     // the highest bots under 60 never go offline
// With the rerolls on.
constexpr std::uint32_t LowLevelPct = 10;       // of the bots online, for 1-19
constexpr std::uint32_t Top60KeepPct = 30;      // the best geared level 60 bots never go offline
constexpr std::int32_t MaxRerolls = -1;         // rerolls existing at once; -1: as many as MaxRandomBots, 0: no limit
constexpr std::uint32_t RecyclePerDayPct = 10;   // rerolls deleted a day at most, in percent of the bots online
constexpr std::uint32_t RecycleHoursAt60 = 24;   // hours played at 60 before a reroll may be deleted
constexpr std::uint32_t RecycleOfflineHours = 3;  // offline that long first (less than HibernateHours, its turn to be back)
constexpr std::uint32_t RecycleSpacingWithPlayers = 15 * 60;  // seconds between two deletions with a real player online
constexpr std::uint32_t HistoryDays = 180;      // the hourly rows of coa_world_population are kept this long
constexpr std::uint32_t TopGearKeepHours = 24;  // a level 60 bot once among the best geared stays so this long
constexpr std::uint32_t RerollsPerDayPct = 10;  // new characters a day at most, in percent of the bots online
constexpr std::uint32_t SwapPerMinute = 5;
constexpr std::uint32_t CheckMinutes = 5;
inline std::uint32_t ClampLowLevelPct(std::uint32_t v) { return std::min<std::uint32_t>(v, 30); }
inline std::uint32_t ClampFloorPct(std::uint32_t v) { return std::min<std::uint32_t>(v, 15); }
inline std::uint32_t ClampTop60KeepPct(std::uint32_t v) { return std::min<std::uint32_t>(v, 100); }
inline std::uint32_t ClampRerollsPerDayPct(std::uint32_t v) { return std::clamp<std::uint32_t>(v, 1, 1000); }
inline std::uint32_t ClampTopKeepPct(std::uint32_t v) { return std::min<std::uint32_t>(v, 50); }
inline std::uint32_t ClampSwapPerMinute(std::uint32_t v) { return std::min<std::uint32_t>(v, 100); }
inline std::uint32_t ClampCheckMinutes(std::uint32_t v) { return std::clamp<std::uint32_t>(v, 1, 60); }

// No back and forth: a bot logged in less than this ago does not go offline, one sent offline less than this ago
// is logged in again only when no other character can be.
constexpr std::uint32_t RejoinGuardSeconds = 30 * 60;

// The turns: a bot offline for more than HibernateHours comes back in place of a bot online of its band, at most
// one a minute and only in a pass with no floor to fill. A bot sent offline is remembered KeepHibernatedDays.
constexpr std::uint32_t HibernateHours = 6;
constexpr std::uint32_t KeepHibernatedDays = 7;

// An offline character counts in its band's reserve only if AddRandomBots can log it in: an account of the RNDbot
// type (the AddClass accounts are never logged in by the rotation), a race allowed for bots, and not a death knight
// while their login is disabled.
inline bool InReserve(bool loginAccount, bool raceAllowed, bool deathKnight, bool deathKnightLoginDisabled)
{
    return loginAccount && raceAllowed && !(deathKnight && deathKnightLoginDisabled);
}

// The bots a band keeps online: pct of the bots the realm has online (MaxRandomBots).
inline std::uint32_t Floor(std::uint32_t target, std::uint32_t pct) { return target * pct / 100; }

// The floors of every band; the cap band has none. lowTogether: 1-19 as one band.
inline Counts Floors(std::uint32_t target, std::uint32_t pct, bool lowTogether = false, std::uint32_t lowPct = 0)
{
    Counts floors{};
    for (std::size_t b = 0; b < LevelingBands; ++b)
        floors[b] = Floor(target, pct);
    if (lowTogether)
    {
        floors[0] = Floor(target, lowPct);
        floors[1] = 0;
    }
    return floors;
}

// Seconds between two rerolls at most often: the pace follows the number of bots, so a realm of 3000 fills 1-19 as
// fast as one of 1000. A pass makes one character at most, whatever this gives.
inline std::int64_t RerollSeconds(std::uint32_t target, std::uint32_t perDayPct)
{
    std::uint64_t const perDay = std::max<std::uint64_t>(1, std::uint64_t(target) * perDayPct / 100);
    return std::int64_t(86400 / perDay);
}

// A reroll is due: 1-19 has fewer characters, online and in reserve, than its floor, and the last one is old enough.
inline bool WantsReroll(std::uint32_t lowOnline, std::uint32_t lowReserve, std::uint32_t lowFloor,
                        std::int64_t sinceLast, std::int64_t every)
{
    return lowOnline + lowReserve < lowFloor && sinceLast >= every;
}

// The free places of a bot account: up to the server's CharactersPerAccount, and at most perAccount rerolls (0: no
// other limit).
inline std::uint32_t FreePlaces(std::uint32_t characters, std::uint32_t rerolls, std::uint32_t accountLimit,
                                std::uint32_t perAccount)
{
    std::uint32_t const room = characters < accountLimit ? accountLimit - characters : 0;
    if (!perAccount)
        return room;
    return std::min(room, rerolls < perAccount ? perAccount - rerolls : 0u);
}

// What keeps a bot online, whatever its band needs. arenaTeam, recentRaid, exalted and gear: with the rerolls on.
struct Ties
{
    bool busy = false;           // a group, a master, a battleground or its queue, an instance, a fight, an event
    bool nearPlayer = false;
    bool friendOfPlayer = false;
    bool playerGuild = false;    // a guild with a character of a real player
    bool arenaTeam = false;
    bool recentLogin = false;
    bool recentRaid = false;     // an evening raid within RaidKeepDays
    bool exalted = false;        // with any faction
    bool topGear = false;        // among the best geared level 60 bots within TopGearKeepHours
    std::uint32_t level = 1;
    std::uint32_t gear = 0;      // the item levels it wears, added up
};
constexpr std::uint32_t RaidKeepDays = 7;

// topLevel: KeepFrom of the levels under 60; topGear: KeepFrom of the gear of the level 60 bots; 0: none kept.
inline bool MayRest(Ties const& t, std::uint32_t topLevel, std::uint32_t topGear)
{
    if (t.busy || t.nearPlayer || t.friendOfPlayer || t.playerGuild || t.arenaTeam || t.recentLogin || t.recentRaid ||
        t.exalted || t.topGear)
        return false;
    if (t.level >= 60)
        return !topGear || t.gear < topGear;
    return !topLevel || t.level < topLevel;
}

// The lowest value of the pct highest ones; 0: none kept. Ties at that value are all kept.
inline std::uint32_t KeepFrom(std::vector<std::uint32_t> values, std::uint32_t pct)
{
    std::size_t const keep = values.size() * pct / 100;
    if (!keep)
        return 0;
    std::nth_element(values.begin(), values.begin() + (keep - 1), values.end(), std::greater<std::uint32_t>());
    return values[keep - 1];
}

// A bot at the edge of the best geared does not change sides at each pass: once above the line (topGear, 0: none
// kept) it is kept TopGearKeepHours after the last pass it was. lastTop: that pass, 0 for never; updated here.
inline bool KeptForGear(std::uint32_t gear, std::uint32_t topGear, std::int64_t now, std::int64_t& lastTop)
{
    if (!topGear)
        return false;
    if (gear >= topGear)
        lastTop = now;
    return lastTop && now - lastTop < std::int64_t(TopGearKeepHours) * 3600;
}

// KeepFrom of the levels under 60 (every level given, any order).
inline std::uint32_t TopKeepLevel(std::vector<std::uint32_t> levels, std::uint32_t pct)
{
    levels.erase(std::remove_if(levels.begin(), levels.end(), [](std::uint32_t l) { return l >= 60; }), levels.end());
    return KeepFrom(std::move(levels), pct);
}

// One pass: how many bots of each band go offline now.
//  online: bots online by band; reserve: characters offline by band that may log in; spare: bots online by band
//  allowed to go offline (MayRest); floors: Floors(); most: SwapPerMinute x CheckMinutes.
// As many as the leveling bands below their floor can take from their reserve, at most "most". Taken first from
// the leveling band furthest above its floor (never below it), then from the cap band; capFirst (the rerolls on):
// from the cap band before the leveling bands.
inline Counts PlanPass(Counts const& online, Counts const& reserve, Counts const& spare, Counts const& floors,
                       std::uint32_t most, bool capFirst = false)
{
    Counts retire{};
    std::uint32_t need = 0;
    for (std::size_t b = 0; b < LevelingBands; ++b)
        if (online[b] < floors[b])
            need += std::min(floors[b] - online[b], reserve[b]);
    std::uint32_t left = std::min(need, most);
    if (capFirst)
    {
        retire[CapBand] = std::min(left, spare[CapBand]);
        left -= retire[CapBand];
    }
    while (left)
    {
        std::size_t best = Bands;
        std::uint32_t bestOver = 0;
        for (std::size_t b = 0; b < LevelingBands; ++b)
        {
            std::uint32_t const now = online[b] - retire[b];
            if (now > floors[b] && retire[b] < spare[b] && now - floors[b] > bestOver)
            {
                best = b;
                bestOver = now - floors[b];
            }
        }
        if (best == Bands)
        {
            if (retire[CapBand] >= spare[CapBand])
                break;
            best = CapBand;
        }
        ++retire[best];
        --left;
    }
    return retire;
}

// The turns of a pass: due = bots of each band offline for more than HibernateHours; spare = bots online of each
// band allowed to go offline; budget = what the pass may still move (one a minute). One band after the other, so no
// band takes the whole budget.
inline Counts PlanTurns(Counts const& due, Counts const& spare, std::uint32_t budget)
{
    Counts turns{};
    bool moved = true;
    while (budget && moved)
    {
        moved = false;
        for (std::size_t b = 0; b < Bands && budget; ++b)
            if (turns[b] < due[b] && turns[b] < spare[b])
            {
                ++turns[b];
                --budget;
                moved = true;
            }
    }
    return turns;
}

// Goes last in LoginOrder: sent offline a moment ago, or in the world already. The caller lists every character of the
// accounts: one already in the world cannot log in, and took the place of the character its band waits for.
inline bool LoginLast(bool recentlySent, bool inWorld) { return recentlySent || inWorld; }

// A character logging in right now, chosen by an earlier draw: its band has it already. A start draws hundreds
// before the first is in the world, all from the bands that missed some. Not one held away (a simulated dungeon
// run), nor one between two maps: the pass does not count them either.
inline bool LoggingIn(bool chosen, bool loaded, bool held) { return chosen && !loaded && !held; }

// How long it counts, from the first login order that saw it so. A login that fails leaves the bot chosen and never in
// the world: it must not keep its band's place. 1500 bots, chosen and loaded at a start, took less than two minutes.
constexpr std::int64_t LoggingInSeconds = 5 * 60;
inline bool LoggingInCounts(std::int64_t seconds) { return seconds < LoggingInSeconds; }

// The order in which characters log in (their levels, already shuffled): first, band by band, those a leveling band
// below its floor needs (online by band given); then those whose turn has come (back from hibernation); then the
// others as they come; last, those of `recent` (LoginLast). Returns the indexes in that order.
inline std::vector<std::size_t> LoginOrder(std::vector<std::uint32_t> const& levels, std::vector<bool> const& recent,
                                           Counts const& online, Counts const& floors,
                                           std::vector<bool> const& returning = {}, bool lowTogether = false)
{
    Counts missing{};
    for (std::size_t b = 0; b < LevelingBands; ++b)
        missing[b] = online[b] < floors[b] ? floors[b] - online[b] : 0;
    std::vector<std::size_t> first, back, then, last;
    for (std::size_t i = 0; i < levels.size(); ++i)
    {
        std::size_t const band = BandOf(levels[i], lowTogether);
        if (i < recent.size() && recent[i])
            last.push_back(i);
        else if (missing[band])
        {
            --missing[band];
            first.push_back(i);
        }
        else if (i < returning.size() && returning[i])
            back.push_back(i);
        else
            then.push_back(i);
    }
    first.insert(first.end(), back.begin(), back.end());
    first.insert(first.end(), then.begin(), then.end());
    first.insert(first.end(), last.begin(), last.end());
    return first;
}

// Rerolls: 1 on, and only on a self-found realm (CoaSelfFound = 1, up to 59 or to 60). 0 and -1 off: -1, the shipped value,
// says that nobody chose. Squid World gets its 1 from the launcher, a realm built by hand from its owner.
inline bool RerollsOn(std::int32_t key, bool selfFound) { return selfFound && key > 0; }

// RecycleRerolls, with the rerolls on: they go together (-1, 1) unless it is 0.
inline bool RecycleOn(std::int32_t key) { return key != 0; }

// The limit of rerolls existing at once; 0: none but the accounts' places. target: MaxRandomBots.
inline std::uint32_t RerollLimit(std::int32_t maxRerolls, std::uint32_t target)
{
    return maxRerolls >= 0 ? std::uint32_t(maxRerolls) : std::max<std::uint32_t>(1, target);
}

inline std::uint32_t RecyclesPerDay(std::uint32_t target, std::uint32_t perDayPct)
{
    return std::max<std::uint32_t>(1, std::uint32_t(std::uint64_t(target) * perDayPct / 100));
}

// A character that may be deleted to make room for a new one, as a player deletes a reroll grown to 60 and keeps the
// main. Every field starts at the value that keeps it.
struct Recyclable
{
    std::uint32_t guid = 0;
    bool born = false;           // its own row says a bot started it, same account, made at the same time
    bool linked = true;          // a real player's guild, friend, group, mail or trade, now or ever; exalted
    bool inUse = true;           // online, about to log in, held, lent, grouped, a leader, a captain, recent raid
    std::uint32_t level = 0;
    std::uint32_t gear = 0;      // item levels worn, added up; 0: not known, kept
    std::uint32_t played = 0;    // seconds
    std::uint32_t at60 = 0;      // seconds played at 60
};

// topGear: KeepFrom of the gear of the level 60 bots online; 0: not known, none may go.
inline bool MayRecycle(Recyclable const& r, std::uint32_t topGear)
{
    return r.guid && r.born && !r.linked && !r.inUse && r.level >= 60 && r.gear &&
           r.at60 >= RecycleHoursAt60 * 3600 && r.gear < topGear;
}

// What a reroll and a real player are in together when one joins the other. The raid the game makes of each side of a
// battleground is no company the player chose: up to 40 strangers. An arena team is, whoever made it.
enum class Company { Group, Battleground, Arena, Battlefield };

// The raid of a battleground's side (battleRaid, wintergrasp: the core's two kinds) and what its battle is known to be:
// a battle not found (known = false) is taken for an arena, the side that keeps the bot.
inline Company CompanyOf(bool battleRaid, bool wintergrasp, bool known, bool arena)
{
    if (battleRaid)
        return known && !arena ? Company::Battleground : Company::Arena;
    return wintergrasp ? Company::Battlefield : Company::Group;
}

// It links the reroll for good, or not at all.
inline bool CompanyLinks(Company company) { return company != Company::Battleground; }

// What `tied` holds. A sale or a purchase concluded with a player has a mark of its own: SaleProtects says whether it
// keeps the reroll, and may change its mind later. Any other link keeps it for good, whatever the sale.
constexpr std::uint8_t TiedNot = 0;
constexpr std::uint8_t TiedForGood = 1;
constexpr std::uint8_t TiedBySale = 2;
inline std::uint8_t TiedAfter(std::uint8_t tied, bool sale)
{
    return sale ? (tied == TiedNot ? TiedBySale : tied) : TiedForGood;
}
inline bool TiedKeeps(std::uint8_t tied, bool saleProtects)
{
    return tied == TiedBySale ? saleProtects : tied != TiedNot;
}

// An auction under way keeps the bot it is of until it ends: one with a player on the other side (the seller of what the bot bids
// on, or the bidder on what it sells), or an epic, or better, bound when equipped that it sells. quality and bonding as
// in item_template.
inline bool AuctionKeeps(bool sells, bool playerOpposite, std::uint32_t quality, std::uint32_t bonding)
{
    return playerOpposite || (sells && quality >= 4 && bonding == 2);
}

// Those that may, the plainest first: the worst geared, then the least played, then the longest at 60.
inline std::vector<Recyclable> RecycleOrder(std::vector<Recyclable> all, std::uint32_t topGear)
{
    all.erase(std::remove_if(all.begin(), all.end(), [topGear](Recyclable const& r) { return !MayRecycle(r, topGear); }),
              all.end());
    std::sort(all.begin(), all.end(), [](Recyclable const& a, Recyclable const& b) {
        if (a.gear != b.gear)
            return a.gear < b.gear;
        if (a.played != b.played)
            return a.played < b.played;
        if (a.at60 != b.at60)
            return a.at60 > b.at60;
        return a.guid < b.guid;
    });
    return all;
}

// The links with real players are watched while the realm runs with the rerolls on. A real player seen in a time
// nobody watched may have met any reroll: all of them count as linked then. watched: the last check, 0: never (not
// known); gap: the realm ran with the rerolls off since, in which case no delay is granted.
constexpr std::int64_t WatchSeconds = 300;
inline bool MayHaveMissed(std::int64_t watched, bool gap, std::int64_t now)
{
    return gap || !watched || now - watched > 2 * WatchSeconds;
}
// A player seen after this was not watched.
inline std::int64_t UnwatchedFrom(std::int64_t watched, bool gap)
{
    return !watched ? 0 : gap ? std::max<std::int64_t>(0, watched - WatchSeconds) : watched + 2 * WatchSeconds;
}

// A key that is -1, 0 or 1 and nothing else. False: not one of them, value is 0.
inline bool ReadSwitch(std::string text, std::int32_t& value)
{
    std::erase_if(text, [](char c) { return c == ' ' || c == '\t' || c == '\r'; });
    value = text == "-1" ? -1 : text == "1" ? 1 : 0;
    return value || text == "0";
}
}

#endif
