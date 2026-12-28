/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA World: rules of the simulated battlegrounds (no game type, tested in tests/coa_world_bg_sim_rules.cpp).
// The honor follows the core's battlegrounds (Battleground::GetBonusHonorFromKill, Acore::Honor::hk_honor_at_level).

#ifndef PLAYERBOTS_COAWORLDBGSIMRULES_H
#define PLAYERBOTS_COAWORLDBGSIMRULES_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>
#include <unordered_map>

namespace CoaWorldBgSimRules
{
// Acore::Honor::hk_honor_at_level: honor of "kills" kills at the battleground's highest level (capped at 80).
inline uint32_t KillsHonor(uint32_t maxLevel, float kills)
{
    return uint32_t(std::ceil(kills * float(std::min<uint32_t>(maxLevel, 80)) * 1.55f));
}

// The Alliance's chance (percent) to win: even, a little more for the higher average level, 30 to 70.
inline uint32_t AllianceWinPct(float allianceLevel, float hordeLevel)
{
    float const pct = 50.0f + (allianceLevel - hordeLevel) * 3.0f;
    return uint32_t(std::clamp(pct, 30.0f, 70.0f));
}

// Honor of one player at the end of a simulated match.
// endKills: CONFIG_BG_REWARD_WINNER/LOSER_HONOR_FIRST or _LAST, as the core gives at the end.
// objectives: the team's bonus "kills" during the match (a Warsong flag capture is 2, an Arathi tick of 260
// resources is 1). hks / share: the player's honorable kills, each shared with share players.
inline uint32_t MatchHonor(uint32_t maxLevel, uint32_t endKills, uint32_t objectives, uint32_t hks, uint32_t share)
{
    uint32_t const perKill = KillsHonor(maxLevel, 1.0f);
    return KillsHonor(maxLevel, float(endKills + objectives)) + hks * perKill / std::max<uint32_t>(1, share);
}

// Arathi Basin: honor ticks of a final score (one per 260 resources, as BG_AB_HONOR_TICK_NORMAL).
inline uint32_t ArathiTicks(uint32_t score) { return score / 260; }

// A minute count between min and max from a roll in [0, 100].
inline uint32_t MatchMinutes(uint32_t min, uint32_t max, uint32_t roll)
{
    if (max <= min)
        return min;
    return min + (max - min) * std::min<uint32_t>(roll, 100) / 100;
}

// The battleground of a draw (roll: any number) among these weights, -1 when all are 0.
inline int PickWeighted(std::vector<uint32_t> const& weights, uint32_t roll)
{
    uint32_t total = 0;
    for (uint32_t w : weights)
        total += w;
    if (!total)
        return -1;
    roll %= total;
    for (int i = 0; i < int(weights.size()); ++i)
    {
        if (roll < weights[i])
            return i;
        roll -= weights[i];
    }
    return -1;
}

// A side has enough players: at least half of the team size, and at least 2.
inline bool EnoughPerSide(uint32_t have, uint32_t teamSize) { return have >= std::max<uint32_t>(2, (teamSize + 1) / 2); }
// An extended cost the PvP shop pays: honor, arena points or both, no item asked. The personal rating it may ask is the
// bot's (PointsAfford).
inline bool PointsOnlyCost(uint32_t honor, uint32_t arenaPoints, bool itemsAsked)
{
    return (honor || arenaPoints) && !itemsAsked;
}

inline bool PointsAfford(uint32_t honor, uint32_t arenaPoints, uint32_t rating, uint32_t botHonor, uint32_t botArenaPoints,
                         uint32_t botRating)
{
    return honor <= botHonor && arenaPoints <= botArenaPoints && rating <= botRating;
}

// The two currencies on one scale, for the ranking: the ten-thousandths of the most a character keeps of each.
inline uint32_t PointsCost(uint32_t honor, uint32_t maxHonor, uint32_t arenaPoints, uint32_t maxArenaPoints)
{
    uint64_t const cost = uint64_t(honor) * 10000 / std::max<uint32_t>(1, maxHonor) +
                          uint64_t(arenaPoints) * 10000 / std::max<uint32_t>(1, maxArenaPoints);
    return uint32_t(std::clamp<uint64_t>(cost, 1, 1000000000));
}

// The pieces bought for arena points: the bots saved these points for months with nothing to buy, spent at once they would
// lift every level 60 bot in a day. perWeek for each bot, twice that for a PvP regular, evenly spaced: never closer than
// their share of a week, so never more in any seven days. The first one waits for a moment of the bot's own (rank: any
// number that stays the same for it) in the first share after start, when the shop opened on the realm, or opened again
// (ArenaShopReopens). last: 0, none.
constexpr int64_t WEEK_SECONDS = 7 * 86400;
inline bool ArenaShopDue(int64_t now, int64_t last, int64_t start, uint32_t rank, uint32_t perWeek, bool regular)
{
    uint32_t const pieces = regular ? perWeek * 2 : perWeek;
    if (!pieces || !start)
        return false;
    int64_t const share = WEEK_SECONDS / pieces;
    return now >= start + int64_t(rank) % share && (!last || now >= last + share);
}

// The shop was closed more than a week (the server off, the key at 0), so every bot is due: they start again, each at its
// own moment. open: the last time it was seen open, 0 not known.
inline bool ArenaShopReopens(int64_t now, int64_t open)
{
    return open && now > open + WEEK_SECONDS;
}

// The table coa_world_arena_shop. Two rows are no bot's: guid 0, when the shop opened, and ARENA_SHOP_OPEN, when it was last
// seen open.
constexpr uint32_t ARENA_SHOP_OPEN = 4294967295;
struct ArenaShopTable
{
    int64_t start = 0;  // 0: not read
    int64_t open = 0;
    std::unordered_map<uint32_t, int64_t> boughtAt;  // bot -> its last piece for arena points

    void Row(uint32_t guid, int64_t at)
    {
        if (!guid)
            start = at;
        else if (guid == ARENA_SHOP_OPEN)
            open = at;
        else
            boughtAt[guid] = at;
    }
    int64_t Last(uint32_t guid) const
    {
        auto const last = boughtAt.find(guid);
        return last == boughtAt.end() ? 0 : last->second;
    }
};

// The sale lists a vendor opens to a player: its own, and those its gossip opens, through its sub-menus too. options, by
// menu: OptionType 3 opens the list ActionMenuID, OptionType 1 the menu ActionMenuID.
struct GossipOpens
{
    uint32_t type;
    uint32_t action;
    int32_t event = 0;  // the option is there while this game event runs only
};
struct VendorList
{
    uint32_t list;
    int32_t event = 0;

    bool operator==(VendorList const& other) const { return list == other.list && event == other.event; }
};
inline std::vector<VendorList> VendorLists(uint32_t vendor, uint32_t menu,
                                           std::unordered_map<uint32_t, std::vector<GossipOpens>> const& options)
{
    std::vector<VendorList> lists{ { vendor } }, menus{ { menu } };
    for (size_t i = 0; i < menus.size(); ++i)
    {
        VendorList const from = menus[i];
        auto const found = options.find(from.list);
        if (!from.list || found == options.end())
            continue;
        for (GossipOpens const& option : found->second)
        {
            // Two events on the way to a list: none today, left out.
            if (!option.action || (option.type != 1 && option.type != 3) ||
                (from.event && option.event && from.event != option.event))
                continue;
            VendorList const opened{ option.action, from.event ? from.event : option.event };
            std::vector<VendorList>& to = option.type == 3 ? lists : menus;
            if (std::find(to.begin(), to.end(), opened) == to.end())
                to.push_back(opened);
        }
    }
    return lists;
}

// The conditions of a menu's option (`conditions` 15): none, always there (0). "This game event runs" alone (12, as the
// PvP vendors' phases since the core of December 28), there while it runs: the event. Anything else, a player may be
// refused it: left out (no value).
struct OptionCondition
{
    uint32_t type;
    uint32_t value1;
    bool negative;
};
inline std::optional<int32_t> OptionEvent(std::vector<OptionCondition> const& conditions)
{
    if (conditions.empty())
        return 0;
    OptionCondition const& only = conditions.front();
    if (conditions.size() > 1 || only.type != 12 || only.negative || !only.value1)
        return std::nullopt;
    return int32_t(only.value1);
}

// A spawn is in the world: all year (0), while its event runs, or (negative) while it does not.
template <class IsActive>
bool SpawnedNow(int32_t event, IsActive isActive)
{
    return !event || (event > 0 ? isActive(uint32_t(event)) : !isActive(uint32_t(-event)));
}

// What a player of this bot's side could buy and wear: a vendor of its side, the item's class,
// race and level (CanUseItem), its reputation, not owned already, a slot to wear it in, and wearable there now
// (CanEquipNewItem: unique-equipped and item limit categories, so a second insignia is never paid for the bag).
struct HonorOfferFacts
{
    bool vendorOfSide;
    bool canUse;
    bool reputationOk;
    bool owned;
    bool hasSlot;
    bool canEquip;
};
inline bool HonorOfferAllowed(HonorOfferFacts const& f)
{
    return f.vendorOfSide && f.canUse && f.reputationOk && !f.owned && f.hasSlot && f.canEquip;
}

// Why an offer is refused, for the shop's diagnostic line: the first fact that fails, in HonorOfferRefusalName's
// order, or HONOR_OFFER_OK when HonorOfferAllowed.
enum HonorOfferRefusal
{
    HONOR_OFFER_SIDE,
    HONOR_OFFER_USE,
    HONOR_OFFER_REPUTATION,
    HONOR_OFFER_OWNED,
    HONOR_OFFER_SLOT,
    HONOR_OFFER_EQUIP,
    HONOR_OFFER_OK,
    HONOR_OFFER_REFUSALS = HONOR_OFFER_OK
};
inline HonorOfferRefusal HonorOfferRefused(HonorOfferFacts const& f)
{
    if (!f.vendorOfSide)
        return HONOR_OFFER_SIDE;
    if (!f.canUse)
        return HONOR_OFFER_USE;
    if (!f.reputationOk)
        return HONOR_OFFER_REPUTATION;
    if (f.owned)
        return HONOR_OFFER_OWNED;
    if (!f.hasSlot)
        return HONOR_OFFER_SLOT;
    if (!f.canEquip)
        return HONOR_OFFER_EQUIP;
    return HONOR_OFFER_OK;
}
inline char const* HonorOfferRefusalName(HonorOfferRefusal r)
{
    static char const* const names[] = { "side", "use", "rep", "owned", "slot", "equip", "ok" };
    return names[r];
}

// The diagnostic line of a bot that bought nothing is rate-limited: at most perMinute lines in a minute.
// True when this one may be written (and counted).
inline bool DiagLineAllowed(int64_t now, int64_t& minuteStart, uint32_t& written, uint32_t perMinute)
{
    if (now >= minuteStart + 60)
    {
        minuteStart = now;
        written = 0;
    }
    if (written >= perMinute)
        return false;
    ++written;
    return true;
}

// The reputation shop (3.4.2, the pre-raid gear a player gets the honest way): a blue or an epic (never a legendary)
// that asks a reputation of honored or better, sold for gold only (no extended cost) by a vendor, its stock unlimited
// (a limited stock is the vendor's, not ours to empty). Asking a reputation keeps out the shop, vanity and test
// vendors: only the factions' quartermasters remain. The bot's own rank, class, side and slot are HonorOfferFacts'.
constexpr uint32_t GOLD_OFFER_MIN_RANK = 5;  // honored
inline bool GoldOfferListed(uint32_t extendedCost, uint32_t quality, uint32_t buyPrice, uint32_t maxCount,
                            uint32_t reputationFaction, uint32_t reputationRank)
{
    return extendedCost == 0 && (quality == 3 || quality == 4) && buyPrice > 0 && maxCount == 0 && reputationFaction &&
           reputationRank >= GOLD_OFFER_MIN_RANK;
}

// The item's level, never above the bot's (CanUseItem says it too; kept as a rule of its own).
inline bool OfferLevelAllowed(uint32_t requiredLevel, uint32_t botLevel)
{
    return requiredLevel <= botLevel;
}

// The gold a bot spends there (CoA Economie's floor): the price at most maxPercent of its money, and floor kept after
// (repairs, the auction house budget, enchanting orders). In copper.
inline bool GoldAffordable(uint64_t money, uint64_t price, uint64_t floor, uint32_t maxPercent)
{
    return price > 0 && price * 100 <= money * maxPercent && money >= price + floor;
}

// The pace (CoA Economie): one gold piece per bot every botDays days (lastBuyAt 0: never), perDay in all a day.
inline bool GoldBuyAllowed(int64_t now, int64_t lastBuyAt, uint32_t botDays, uint32_t boughtToday, uint32_t perDay)
{
    return (lastBuyAt <= 0 || now >= lastBuyAt + int64_t(botDays) * 86400) && boughtToday < perDay;
}

// A round's queue: the PvP regulars first, then the bots skipped as busy in the last round (they waited a whole round
// already), then the highest level first (the level 60 bots hold the most honor and the biggest gap); the rest keeps
// its order.
struct ShopQueueEntry
{
    uint32_t id;
    uint32_t level;
    bool skippedBefore;
    bool regular = false;
};
inline void OrderShopQueue(std::vector<ShopQueueEntry>& queue)
{
    std::stable_sort(queue.begin(), queue.end(), [](ShopQueueEntry const& a, ShopQueueEntry const& b)
    {
        if (a.regular != b.regular)
            return a.regular;
        if (a.skippedBefore != b.skippedBefore)
            return a.skippedBefore;
        return a.level > b.level;
    });
}

// Who may shop as far as people go: a random bot only (never a player's character or alt), without a real-player
// master, alone or in a group of bots only; a group with a real player in it (or a player's alt bot), never.
inline bool PeopleLetShop(bool randomBot, bool hasPlayerMaster, bool inGroup, bool playerInGroup)
{
    return randomBot && !hasPlayerMaster && (!inGroup || !playerInGroup);
}

// A bot that left a real battleground shops once it is free again, within windowSeconds of leaving.
inline bool AfterBattlegroundStillDue(int64_t leftAt, int64_t now, int64_t windowSeconds)
{
    return now < leftAt + windowSeconds;
}

// A bot shops (and wears at once) only when nothing is going on: in the world, alive, out of combat, out of
// battlegrounds and arenas, and no real-player master (a player's character or alt is never one of them).
inline bool MayShopNow(bool inWorld, bool alive, bool inCombat, bool inBattlegroundOrArena, bool hasMaster)
{
    return inWorld && alive && !inCombat && !inBattlegroundOrArena && !hasMaster;
}

// One visit: buyOne() until it finds nothing or maxPieces (at least 1) are bought. The pieces bought.
template <class BuyOne>
uint32_t BuyUpTo(uint32_t maxPieces, BuyOne buyOne)
{
    uint32_t bought = 0;
    while (bought < std::max<uint32_t>(1, maxPieces) && buyOne())
        ++bought;
    return bought;
}

// A piece a vendor sells for honor, as one bot sees it: its price and the stat-weight gain over the piece it would
// replace.
struct HonorPiece
{
    uint32_t honor;
    float gain;
    bool clears = true;  // the gain passes EquipUpgradeThreshold: worth asking the bot's judgment first
};

// A gain the bot's judgment can accept: ItemUsage wants score > worn * threshold (1.1). worn 0: any gain.
inline bool ClearsThreshold(float gain, float wornScore, float threshold)
{
    return gain > 0.0f && gain + wornScore > wornScore * threshold;
}

// A ring or a trinket has two places: the piece is measured against the lower of the two worn (0 first, 1 second).
// Measured against the first only, the second one was never replaced.
inline int LowerOfPair(float first, float second) { return second < first ? 1 : 0; }

// The affordable pieces with a gain, the best gain per point of honor first, then the larger gain. Per point and not
// the largest gain: the largest gain first spends a whole stock of honor on one epic trinket and leaves the other
// slots as they were; per point, the cheap blues come first and the epics when the honor is there again.
inline std::vector<int> RankHonorPieces(std::vector<HonorPiece> const& pieces, uint32_t honorPoints)
{
    std::vector<int> order;
    for (int i = 0; i < int(pieces.size()); ++i)
        if (pieces[i].honor <= honorPoints && pieces[i].gain > 0.0f)
            order.push_back(i);
    std::stable_sort(order.begin(), order.end(), [&pieces](int a, int b)
    {
        // Else a handful of cheap pieces with a gain too small to be worn use up the checks.
        if (pieces[a].clears != pieces[b].clears)
            return pieces[a].clears;
        float const left = pieces[a].gain * float(std::max<uint32_t>(1, pieces[b].honor));
        float const right = pieces[b].gain * float(std::max<uint32_t>(1, pieces[a].honor));
        return left > right || (left == right && pieces[a].gain > pieces[b].gain);
    });
    return order;
}

// The piece to buy, -1 for none: the first of the ranking that the bot's own judgment calls an upgrade
// (isUpgrade(i): ItemUsage, heavy, so asked of the maxChecks best ones only).
template <class IsUpgrade>
int PickHonorPiece(std::vector<HonorPiece> const& pieces, uint32_t honorPoints, uint32_t maxChecks, IsUpgrade isUpgrade)
{
    uint32_t checks = 0;
    for (int i : RankHonorPieces(pieces, honorPoints))
    {
        if (checks++ >= maxChecks)
            break;
        if (isUpgrade(i))
            return i;
    }
    return -1;
}

// A bot that found nothing worth buying is looked at again when its honor or its level grew, or after retryAfter
// seconds (a reputation gained opens pieces too).
inline bool ShopAgain(uint32_t honorNow, uint32_t levelNow, int64_t now, uint32_t honorThen, uint32_t levelThen,
                      int64_t then, int64_t retryAfter)
{
    return honorNow > honorThen || levelNow != levelThen || now >= then + retryAfter;
}
}  // namespace CoaWorldBgSimRules

#endif
