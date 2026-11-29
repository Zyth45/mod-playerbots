/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAITEMTRAILRULES_H
#define PLAYERBOTS_COAITEMTRAILRULES_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>

// CoA 3.4 (AiPlayerbot.CoaEconomy.ItemTrail.*): what becomes of a bot's bind-on-equip rares and epics (epics only
// with MinQuality = 4), one events.jsonl line per step, by item guid, for the dashboard: looted, equipped, listed,
// sold at the house (to whom), expired, sold to a vendor, disenchanted, destroyed. Pure rules, no game types.
namespace CoaItemTrailRules
{
// The pieces followed: bound when equipped (bonding 2) and at least minQuality; never the collection or heirloom
// qualities (6, 7). The template's bonding: a piece the bot wore (bound now) is still followed to its end.
inline bool Tracked(uint32_t quality, uint32_t bonding, uint32_t minQuality)
{
    return bonding == 2 && quality >= minQuality && quality <= 5;
}

enum class Step : uint32_t
{
    Looted,
    Equipped,
    Listed,
    Sold,
    Expired,
    Vendor,
    Disenchanted,
    Destroyed,
    Unworn,  // 3.4 final 8: a worn piece left its slot (another put on it, or taken off to the bags)
};

inline char const* StepName(Step s)
{
    switch (s)
    {
        case Step::Looted: return "looted";
        case Step::Equipped: return "equipped";
        case Step::Listed: return "listed";
        case Step::Sold: return "sold";
        case Step::Expired: return "expired";
        case Step::Vendor: return "vendor";
        case Step::Disenchanted: return "disenchanted";
        case Step::Destroyed: return "destroyed";
        case Step::Unworn: return "unworn";
    }
    return "?";
}

// The first wear only. The core binds a bind-on-equip piece in Player::VisualizeItem, before its equip hook runs
// (EquipItem, QuickEquipItem), so the hook cannot tell a first wear from a login or a re-equip by the piece's bond.
// The piece is armed instead at the check before (CanEquipItem with not_loading, the piece not yet bound) and noted at
// the equip of the same guid, once. The login's check (_LoadInventory) is a loading one and never arms; a piece worn
// before is bound and never arms; the factory's new piece is checked under a probe's guid (CanEquipNewItem) and never
// arms. Armed guids that are never worn are dropped all at once past Cap, so the set stays small.
inline bool ArmsFirstWear(bool tracked, bool soulbound, bool notLoading)
{
    return tracked && !soulbound && notLoading;
}

class FirstWear
{
public:
    static constexpr std::size_t Cap = 4096;
    void Arm(uint64_t guid)
    {
        if (armed.size() >= Cap)
            armed.clear();
        armed.insert(guid);
    }
    // True once for an armed guid, then false until it is armed again.
    bool Fire(uint64_t guid) { return armed.erase(guid) > 0; }
    std::size_t Size() const { return armed.size(); }

private:
    std::unordered_set<uint64_t> armed;
};

// The followed pieces a bot wears, by slot (key: the bot's guid << 8 | the slot). The core has no hook when a worn
// piece is swapped out (Player::OnPlayerUnequip runs only for a move to an empty bag slot), so each equip of a slot
// ends the wear of the followed piece that held it, and a move to the bags ends it too. The login's equips fill the
// table without a line (the slot held nothing yet).
struct WornPiece
{
    uint64_t guid = 0;
    uint32_t entry = 0;
};

class WornSlots
{
public:
    static constexpr uint32_t Slots = 19;  // EQUIPMENT_SLOT_END
    static uint64_t Key(uint64_t bot, uint32_t slot) { return (bot << 8) | slot; }

    // A piece put on a slot: the followed piece whose wear it ends (guid 0: none). followed: the new piece is one.
    WornPiece Put(uint64_t bot, uint32_t slot, uint64_t guid, uint32_t entry, bool followed)
    {
        WornPiece ended;
        auto it = worn.find(Key(bot, slot));
        if (it != worn.end())
        {
            if (it->second.guid != guid)
                ended = it->second;
            worn.erase(it);
        }
        if (ended.guid)
            Off(ended.guid);
        if (followed)
            worn[Key(bot, slot)] = WornPiece{guid, entry};
        return ended;
    }

    // A piece taken off to the bags: true when it was a worn followed piece (its wear ends).
    bool TakeOff(uint64_t bot, uint64_t guid)
    {
        for (uint32_t slot = 0; slot < Slots; ++slot)
        {
            auto it = worn.find(Key(bot, slot));
            if (it != worn.end() && it->second.guid == guid)
            {
                worn.erase(it);
                Off(guid);
                return true;
            }
        }
        return false;
    }

    // A followed piece put on again after its wear ended: true once (the trail writes "equipped" again, so the
    // dashboard no longer shows it taken off). Not across a restart (the table lives in memory).
    bool Rewears(uint64_t guid) { return off.erase(guid) > 0; }

    std::size_t Size() const { return worn.size(); }

private:
    static constexpr std::size_t OffCap = 4096;
    void Off(uint64_t guid)
    {
        if (off.size() >= OffCap)
            off.clear();
        off.insert(guid);
    }
    std::unordered_map<uint64_t, WornPiece> worn;
    std::unordered_set<uint64_t> off;  // pieces taken off, until put on again
};

// Who bought it at the house: the house's own buyer (AHBot), a bot, a real player.
inline char const* BuyerKind(bool houseCharacter, bool bot)
{
    return houseCharacter ? "ahbot" : bot ? "bot" : "player";
}

// The text of the line (events.jsonl "text"): key=value fields, the name last since it holds spaces. q= is the
// piece's quality (3 rare, 4 epic, 5 legendary; left out when 0), so the dashboard knows which qualities are followed.
//   step=sold id=2825 guid=4812345 copper=325000 by=player q=4 name=Bow of Searing Arrows
inline std::string Text(Step s, uint32_t itemId, uint64_t itemGuid, uint64_t copper, char const* by,
                        std::string const& name, uint32_t quality = 0)
{
    std::string out = "step=";
    out += StepName(s);
    out += " id=" + std::to_string(itemId) + " guid=" + std::to_string(itemGuid) + " copper=" + std::to_string(copper) +
           " by=" + (by && *by ? by : "-");
    if (quality)
        out += " q=" + std::to_string(quality);
    out += " name=" + name;
    return out;
}
}  // namespace CoaItemTrailRules

#endif
