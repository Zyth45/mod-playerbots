/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAITEMTRAILRULES_H
#define PLAYERBOTS_COAITEMTRAILRULES_H

#include <cstdint>
#include <string>

// CoA 3.5 (AiPlayerbot.CoaEconomy.ItemTrail.*): what becomes of a bot's bind-on-equip epics (and rares, with
// MinQuality = 3), one events.jsonl line per step, by item guid, for the dashboard: looted, equipped, listed,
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
    }
    return "?";
}

// Who bought it at the house: the house's own buyer (AHBot), a bot, a real player.
inline char const* BuyerKind(bool houseCharacter, bool bot)
{
    return houseCharacter ? "ahbot" : bot ? "bot" : "player";
}

// The text of the line (events.jsonl "text"): key=value fields, the name last since it holds spaces.
//   step=sold id=2825 guid=4812345 copper=325000 by=player name=Bow of Searing Arrows
inline std::string Text(Step s, uint32_t itemId, uint64_t itemGuid, uint64_t copper, char const* by,
                        std::string const& name)
{
    std::string out = "step=";
    out += StepName(s);
    out += " id=" + std::to_string(itemId) + " guid=" + std::to_string(itemGuid) + " copper=" + std::to_string(copper) +
           " by=" + (by && *by ? by : "-") + " name=" + name;
    return out;
}
}  // namespace CoaItemTrailRules

#endif
