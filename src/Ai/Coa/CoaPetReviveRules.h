/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COAPETREVIVERULES_H
#define _PLAYERBOT_COAPETREVIVERULES_H

#include <algorithm>
#include <cstdint>

// A dead pet brought back (AiPlayerbot.CoaLive.PetRevive). Since the Witch Hunter conformance pass (core, 17/11),
// Houndmaster's Whistle is refused while the Shadow Hound is dead, alive or kept at 0 health in the stable: the
// player casts Call From The Shadows (RESURRECT_PET) first. The bots had no line for it, and a Houndmaster stood
// without its hound for good, a relog included (player report, 05/12). Pure rules, tested alone.
namespace CoaPetRevive
{
constexpr uint32_t HOUND_WHISTLE = 801343;          // Houndmaster's Whistle: summons the Shadow Hound (50124)
constexpr uint32_t CALL_FROM_THE_SHADOWS = 578118;  // RESURRECT_PET, 2 s, 5% of base mana, no reagent
constexpr uint32_t PERIOD_MS = 2000;          // a bot is looked at about every 2 s, spread over the bots
constexpr uint32_t RETRY_MS = 10000;           // after a try, the next one 10 s later at the soonest
constexpr uint32_t GIVE_UP_TRIES = 3;          // three tries and the pet still dead...
constexpr uint32_t GIVE_UP_MS = 10 * 60 * 1000;  // ...nothing more for 10 minutes

// The bot's turn: when the clock, shifted by its guid, crosses a multiple of the period during this update.
inline bool Due(uint64_t nowMs, uint32_t guidLow, uint32_t diff, uint32_t period = PERIOD_MS)
{
    if (!period || !diff)
        return false;
    uint64_t const shifted = nowMs + uint64_t(guidLow) * 977u;
    return shifted % period < std::min<uint64_t>(diff, period);
}

// A bot with no pet at all (none out, none kept in its stable): the very first test, then nothing (user, 05/12:
// a class without a pet must not feel the fix).
inline bool HasAnyPet(bool petOut, bool petKept)
{
    return petOut || petKept;
}

// When the cast fits: alive, on foot, not already casting; in a fight only while nothing hits the bot (a 2 s
// cast that movement breaks). Never without a dead pet or a spell to raise it.
inline bool Wants(bool petDead, bool knowsRevive, bool alive, bool mounted, bool inFlight, bool casting,
                  bool inCombat, bool beingHit)
{
    if (!petDead || !knowsRevive || !alive || mounted || inFlight || casting)
        return false;
    return !inCombat || !beingHit;
}

// The tries of one bot: never twice within RETRY_MS, and after GIVE_UP_TRIES with the pet still dead, a pause of
// GIVE_UP_MS (a pet the spell cannot reach). Tries older than GIVE_UP_MS no longer count.
class Tries
{
public:
    bool May(uint64_t nowMs) const { return nowMs >= nextMs_; }

    void Tried(uint64_t nowMs)
    {
        // An old entry (a pet dead long ago, raised since): its tries no longer count.
        if (nextMs_ && nowMs > nextMs_ + GIVE_UP_MS)
            count_ = 0;
        ++count_;
        nextMs_ = nowMs + (count_ >= GIVE_UP_TRIES ? GIVE_UP_MS : RETRY_MS);
        if (count_ >= GIVE_UP_TRIES)
            count_ = 0;
    }

    // A dead pet and no spell to raise it (a warlock's demon, a tamed pet of a class without one): the long pause at
    // once, so that the bot's spells are not read again every 2 s.
    void Pause(uint64_t nowMs)
    {
        count_ = 0;
        nextMs_ = nowMs + GIVE_UP_MS;
    }

    uint32_t Count() const { return count_; }

private:
    uint64_t nextMs_ = 0;
    uint32_t count_ = 0;
};
}  // namespace CoaPetRevive

#endif
