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
constexpr uint32_t ABOMINATION = 500335;      // 3 s, 67% of base mana, 3 Life Force
constexpr uint32_t LIFE_FORCE = 805011;       // the class holds Life Force: stacks = its maximum
constexpr uint32_t FREE_LIFE_FORCE = 525004;  // stacks = what no minion takes; no aura when none is free

// AiPlayerbot.CoaLive.NecromancerMinions
constexpr uint32_t WARRIORS = 1;
constexpr uint32_t ABOMINATION_FIRST = 2;

constexpr float PLAYER_NEAR_RANGE = 150.0f;   // further than a player sees: the minions stand when one arrives
constexpr float FIRST_MANA_PCT = 50.0f;       // with no minion at all, from half its mana
constexpr float ABOMINATION_MANA_PCT = 75.0f;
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

// AiPlayerbot.CoaLive.NecromancerMinionsNeedPlayer: a random bot alone in the open world raises nothing between fights,
// nobody would see it and each minion is one more creature for the server. Dungeons, raids and battlegrounds are never
// concerned, a player may be on either side there. The two questions about players are asked last, and only if needed.
template <typename PlayerInGroup, typename PlayerNear>
inline bool HoldsBackAlone(bool enabled, bool randomBot, bool openWorld, PlayerInGroup&& playerInGroup,
                           PlayerNear&& playerNear)
{
    return enabled && randomBot && openWorld && !playerInGroup() && !playerNear();
}

// What a raise takes of the Life Force (AscensionNecromancerSummons.cpp of the core, Cost); 0: not a raise.
inline uint32_t LifeForceCost(uint32_t firstRankSpell, bool cheapBanshee = false)
{
    switch (firstRankSpell)
    {
        case 500329: case 500335: case 500989: case 803139: return 3;
        case 500331: return cheapBanshee ? 1 : 2;
        case 504859: case 504861: return 2;
        case 500969: case 500970: case 500971: case 504901: case 504682: case 600992: return 1;
        default: return 0;
    }
}

// The core dismisses the oldest minions to make room for a raise, and takes the mana of one the Life Force can never
// hold. Two lines of a rotation then undid each other for a whole fight (Abomination, two Skeletal Rogues, Abomination).
inline bool RaiseFits(uint32_t cost, uint32_t maximum, uint32_t free) { return !cost || !maximum || cost <= free; }

// The minion raised between fights; 0 for none.
inline uint32_t PickRaise(uint32_t mode, State const& s, bool knowsAbomination, bool knowsGreater, bool knowsLesser)
{
    if (mode == ABOMINATION_FIRST && knowsAbomination && s.maximum >= 3 && s.free >= s.maximum)
        return s.manaPct >= ABOMINATION_MANA_PCT ? ABOMINATION : 0;
    return knowsGreater ? GREATER_WARRIOR : knowsLesser ? LESSER_WARRIOR : 0;
}
}  // namespace CoaNecroMinions

#endif
