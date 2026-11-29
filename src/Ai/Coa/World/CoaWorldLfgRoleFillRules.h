/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef MOD_PLAYERBOTS_COA_WORLD_LFG_ROLE_FILL_RULES_H
#define MOD_PLAYERBOTS_COA_WORLD_LFG_ROLE_FILL_RULES_H

#include <cstdint>
#include <ctime>

// A real party waits in the dungeon finder for a tank or a healer, and no free random bot of that role is near its
// level: RandomPlayerbotMgr::CheckLfgQueue takes one free online bot of a class that can play the role, gives it a
// specialization of the role, and rebuilds it at the party's level when it is too far from it. The "lfg role wanted"
// trigger then queues it. No bot is logged in for this.
namespace CoaWorldLfgRoleFillRules
{
// Defaults for AiPlayerbot.CoaLfgRoleFill.WaitSeconds (the party has waited this long, so the bots near its level
// had their chance) and AiPlayerbot.CoaLfgRoleFill.CooldownSeconds (at most one bot made for a party in this time).
constexpr time_t DEFAULT_WAIT_SECONDS = 30;
constexpr time_t DEFAULT_PARTY_COOLDOWN_SECONDS = 60;
// A bot this close to the party's level keeps its level (only its specialization may change).
constexpr uint32_t LEVEL_TOLERANCE = 2;

enum class Role : uint8_t
{
    None,
    Tank,
    Heal
};

// The role to make a bot for: the tank first, then the healer. missingX: no member of the party queued as one;
// coveredX: a bot of that role already waits in the queue near the party's levels.
inline Role WantedRole(bool missingTank, bool missingHeal, bool coveredTank, bool coveredHeal)
{
    if (missingTank && !coveredTank)
        return Role::Tank;
    if (missingHeal && !coveredHeal)
        return Role::Heal;
    return Role::None;
}

// Whether a party may get a made bot now. waited: its wait in the queue; lastMadeAt: when it last got one (0: never).
inline bool PartyMayGetBot(time_t waited, time_t lastMadeAt, time_t now, time_t waitSeconds, time_t cooldownSeconds)
{
    return waited >= waitSeconds && (!lastMadeAt || now - lastMadeAt >= cooldownSeconds);
}

// A free bot that could play the role. fits: it already holds a specialization of the role; levelGap: how far its
// level is from the party leader's.
struct Candidate
{
    bool fits;
    uint32_t levelGap;
};

// Whether a is a better pick than b: one that keeps its level first (a rebuild takes a bot away from the players of
// its own level), then one already of the role, then the nearest level.
inline bool Better(Candidate a, Candidate b)
{
    bool const aNear = a.levelGap <= LEVEL_TOLERANCE;
    bool const bNear = b.levelGap <= LEVEL_TOLERANCE;
    if (aNear != bNear)
        return aNear;
    if (a.fits != b.fits)
        return a.fits;
    return a.levelGap < b.levelGap;
}

enum class Fix : uint8_t
{
    None,        // already of the role and near the party: it queues by itself
    SwitchSpec,  // near the party: a specialization of the role, its level kept
    Rebuild      // too far: rebuilt at the leader's level with a specialization of the role
};

inline Fix FixFor(Candidate best)
{
    if (best.levelGap > LEVEL_TOLERANCE)
        return Fix::Rebuild;
    return best.fits ? Fix::None : Fix::SwitchSpec;
}
}  // namespace CoaWorldLfgRoleFillRules

#endif
