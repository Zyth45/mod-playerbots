/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_MANASTORM_REFLECT_RULE_H
#define PLAYERBOTS_COA_MANASTORM_REFLECT_RULE_H

#include <cstdint>

// Reflecting, a Manastorm affix: for 5 s in every 12 a creature throws back a share of the damage it takes (30% at the
// first rank). A bot in good health goes on, a hurt one waits for the aura to end. The pure half, read by the test.
namespace CoaManastormReflectRule
{
    inline constexpr std::uint32_t AURA = 93361;
    inline constexpr float HURT_PCT = 60.0f;

    // stops: an interrupt or a taunt. dispels: a dispel or a spell steal, but not one that hurts: that comes back too.
    inline bool Needed(bool stops, bool dispels, bool hurts) { return stops || (dispels && !hurts); }

    inline bool HoldsFire(bool tank, bool needed, float healthPct) { return !tank && !needed && healthPct < HURT_PCT; }
}

#endif
