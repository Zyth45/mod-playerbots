/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COA_MISSION_GATHER_RULES_H
#define _PLAYERBOT_COA_MISSION_GATHER_RULES_H

#include <cstdint>
#include <vector>

// The rules of a gathering mission that need no server: what an ordered item is gathered from, and the tool each
// profession asks for. Kept apart so that tests can check them.
namespace CoaMissionGather
{
constexpr uint32_t SKILL_HERBALISM = 182;
constexpr uint32_t SKILL_MINING = 186;
constexpr uint32_t SKILL_FISHING = 356;
constexpr uint32_t SKILL_SKINNING = 393;
constexpr uint32_t GATHER_CLOTH = 60000;  // TravelMgr::GATHER_CLOTH

// TotemCategory.dbc: any item of the category serves (Skinning Knife, Finkle's Skinner, The Skin-Peeler 9000...).
constexpr uint32_t TOTEM_MINING_PICK = 165;
constexpr uint32_t TOTEM_SKINNING_KNIFE = 166;

// The tool category a profession asks for, 0 for none.
constexpr uint32_t ToolCategoryFor(uint32_t skillId)
{
    return skillId == SKILL_MINING ? TOTEM_MINING_PICK : skillId == SKILL_SKINNING ? TOTEM_SKINNING_KNIFE : 0;
}

enum class Source : uint8_t
{
    Node,   // herb and ore nodes
    Skin,   // beasts to skin
    Cloth,  // humanoids that drop cloth
    Fish    // waters and pools
};

// The sources an ordered item is looked for in, in turn; the first that has it wins. A profession asked for keeps
// to its own source. Cloth is looked for on humanoids before skins: Wool Cloth also comes from skinning a Sheep, and
// an alt without Skinning was told "I don't know skinning" for wool.
inline std::vector<Source> OrderSources(uint32_t askedSkill, bool clothItem)
{
    switch (askedSkill)
    {
        case SKILL_HERBALISM:
        case SKILL_MINING:
            return {Source::Node};
        case SKILL_SKINNING:
            return {Source::Skin};
        case GATHER_CLOTH:
            return {Source::Cloth};
        case SKILL_FISHING:
            return {Source::Fish};
        default:
            break;
    }
    if (clothItem)
        return {Source::Node, Source::Cloth, Source::Skin, Source::Fish};
    return {Source::Node, Source::Skin, Source::Cloth, Source::Fish};
}

// A herb or ore node serves the order when no profession was asked, or when it is the one asked.
constexpr bool NodeFits(uint32_t askedSkill, uint32_t nodeSkill) { return !askedSkill || askedSkill == nodeSkill; }

// Cloth: a free mission leaves the humanoids more than 8 levels below the alt (poorer cloth). An order keeps them: Wool
// Cloth drops at levels 15 to 30, and a level 60 alt ordered wool answered "I know no spot for that" (user, 10/12:
// "Oui, commandes seules").
constexpr bool ClothSpotTooLow(uint32_t spotLevel, uint32_t level, bool order) { return !order && spotLevel + 8 < level; }
}  // namespace CoaMissionGather

#endif
