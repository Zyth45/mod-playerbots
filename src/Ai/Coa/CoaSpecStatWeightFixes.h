/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// The specializations whose stat weights (CoaSpecStatWeights.h) changed in 3.6.2. A random bot of one of them, out of
// the self-found share, is geared again once at its next login (RandomPlayerbotMgr, mark "coaWeights362"): it wore
// what the old weights chose. Kept here alone, unit tested (tests/coa_spec_stat_weights.cpp).

#ifndef PLAYERBOTS_COASPECSTATWEIGHTFIXES_H
#define PLAYERBOTS_COASPECSTATWEIGHTFIXES_H

#include <cstdint>

struct CoaSpecWeightFix
{
    uint8_t classId;
    uint16_t specId;
};

inline constexpr CoaSpecWeightFix CoaSpecWeightFixes362[] = {
    { 25, 40 },  // Cultist / Heretic
    { 26, 44 },  // Starcaller / Sentinel
};

inline bool CoaSpecWeightsChanged362(uint8_t classId, uint16_t specId)
{
    for (CoaSpecWeightFix const& fix : CoaSpecWeightFixes362)
        if (fix.classId == classId && fix.specId == specId)
            return true;
    return false;
}

#endif
