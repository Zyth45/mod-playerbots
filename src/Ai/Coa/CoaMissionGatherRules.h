/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COA_MISSION_GATHER_RULES_H
#define _PLAYERBOT_COA_MISSION_GATHER_RULES_H

#include <cstdint>

// The rules of a gathering mission that need no server: the tool each profession asks for. Kept apart so that
// tests can check them.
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
}  // namespace CoaMissionGather

#endif
