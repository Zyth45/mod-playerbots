/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COANECROMINIONSRULES_H
#define _PLAYERBOT_COANECROMINIONSRULES_H

#include <cstdint>

// A Necromancer bot fills its Life Force with Skeletal Warriors between fights (AiPlayerbot.CoaLive.NecromancerMinions).
// Its rotation raises one in a fight and no more, where the class holds two and more with its talents. Pure rules,
// tested alone.
namespace CoaNecroMinions
{
constexpr uint32_t LESSER_WARRIOR = 500970;   // level 1, 2 s, 32% of base mana, 1 Life Force
constexpr uint32_t GREATER_WARRIOR = 504901;  // its level 14 rank, 38% of base mana, 1 Life Force
constexpr uint32_t LIFE_FORCE = 805011;       // the class holds Life Force: stacks = its maximum
constexpr uint32_t FREE_LIFE_FORCE = 525004;  // stacks = what no minion takes; no aura when none is free
constexpr float FIRST_MANA_PCT = 50.0f;       // with no minion at all, from half its mana
constexpr float MORE_MANA_PCT = 90.0f;        // the others only on mana it has no other use for

struct State
{
    bool alive = false;
    bool inCombat = false;
    bool busy = false;  // moving, sitting (it drinks), mounted, in flight, in a vehicle or casting
    bool idleInTown = false;  // a random bot without a player in its group, in a rest area or a sanctuary
    uint32_t maximum = 0;
    uint32_t free = 0;
    float manaPct = 0.0f;
};

inline bool Wants(State const& s)
{
    if (!s.alive || s.inCombat || s.busy || s.idleInTown || !s.maximum || !s.free)
        return false;
    return s.manaPct >= (s.free >= s.maximum ? FIRST_MANA_PCT : MORE_MANA_PCT);
}
}  // namespace CoaNecroMinions

#endif
