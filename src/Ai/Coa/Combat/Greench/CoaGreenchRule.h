/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_GREENCH_RULE_H
#define PLAYERBOTS_COA_GREENCH_RULE_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

// The Greench's sleigh (Winter Veil, Winterspring): he flies out of reach until four reindeer are freed with a Candy
// Cane Lasso, taken from the sacks by the trees and thrown while the sleigh swoops low, ten seconds after each wave.
// The pure half, read by the standalone test.
namespace CoaGreenchRule
{
    // Of a raid, these few throw the lasso: one hit ends the swoop, the others keep fighting the waves.
    inline constexpr std::size_t THROWERS = 3;
    // The lasso reaches 40 yd (spell range 5); the sleigh moves on while the bot throws.
    inline constexpr float THROW_RANGE = 33.0f;

    enum class Step
    {
        NONE,
        FETCH,     // no lasso: go to a sack
        APPROACH,  // the sleigh is low but far
        THROW
    };

    inline Step Decide(bool sleighPhase, bool thrower, bool hasLasso, bool swooping, float distance)
    {
        if (!sleighPhase || !thrower)
            return Step::NONE;
        if (!hasLasso)
            return Step::FETCH;
        if (!swooping)
            return Step::NONE;
        return distance <= THROW_RANGE ? Step::THROW : Step::APPROACH;
    }

    struct Candidate
    {
        std::uint64_t guid;
        bool ranged;
    };

    // Whether `guid` is one of the throwers: the ranged damage dealers first, then the others, by guid, so that every
    // bot of the group finds the same answer.
    inline bool IsThrower(std::vector<Candidate> candidates, std::uint64_t guid)
    {
        std::sort(candidates.begin(), candidates.end(), [](Candidate const& a, Candidate const& b)
            { return a.ranged != b.ranged ? a.ranged : a.guid < b.guid; });
        for (std::size_t i = 0; i < candidates.size() && i < THROWERS; ++i)
            if (candidates[i].guid == guid)
                return true;
        return false;
    }
}

#endif
