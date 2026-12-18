/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COAUNHEALABLETARGETRULES_H
#define _PLAYERBOT_COAUNHEALABLETARGETRULES_H

// A group member whose healing taken is cut by 100% or more (SPELL_AURA_MOD_HEALING_PCT, a boss debuff such as
// Necrotic Aura) gains nothing from a heal. Healers kept picking such a member as the lowest in health and spent
// every cast on it while the rest of the group went unhealed. Adapted from mod-playerbots #3106.
// Without the game objects, for the unit test.

namespace CoaUnhealable
{
// The healing taken multiplier of a unit: Unit::GetTotalAuraMultiplier(SPELL_AURA_MOD_HEALING_PCT), the product of
// (100 + amount) / 100 over its auras, the very factor the core applies to the heals it receives. At or below 0, no
// heal lands: a -100% aura gives exactly 0, two of them or a stronger one give 0 or less.
inline bool CannotBeHealed(float healingTakenMultiplier) { return healingTakenMultiplier <= 0.0f; }

// The target picker of a healer, fed candidate by candidate. The lowest score wins among the members who can be
// healed. A member who cannot is set aside as a last resort, kept only while nobody healable has been offered:
// the generic "party member to heal" still returns it when it is the only one hurt, so that a shield or a raid
// multiplier can use it (as upstream does); the CoA smart heal, whose casts are heals, never does.
template <typename T>
class TargetPick
{
public:
    // A score at or above `ceiling` is never picked.
    explicit TargetPick(float ceiling) : bestScore(ceiling), lastScore(ceiling) {}

    // Whether a candidate with this score could still win: asked before the costly tests (range, sight).
    bool Worth(float score, bool unhealable) const
    {
        if (score >= bestScore)
            return false;
        if (unhealable)
            return !hasBest && score < lastScore;
        return true;
    }

    void Offer(float score, T who, bool unhealable)
    {
        if (!Worth(score, unhealable))
            return;
        if (unhealable)
        {
            last = who;
            lastScore = score;
            hasLast = true;
        }
        else
        {
            best = who;
            bestScore = score;
            hasBest = true;
        }
    }

    bool HasBest() const { return hasBest; }

    // The member to heal: the best healable one, else the unhealable one when the caller accepts it, else `none`.
    T Get(bool lastResortAllowed, T none) const
    {
        if (hasBest)
            return best;
        return lastResortAllowed && hasLast ? last : none;
    }

private:
    T best{};
    T last{};
    float bestScore;
    float lastScore;
    bool hasBest = false;
    bool hasLast = false;
};
}  // namespace CoaUnhealable

#endif
