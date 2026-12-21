/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// The rules of a world bot lent to another module (CoaBotLoan.h): how long a loan lasts and when it ends by itself.
// Plain functions, unit tested (tests/coa_bot_loan_rules.cpp).

#ifndef PLAYERBOTS_COABOTLOANRULES_H
#define PLAYERBOTS_COABOTLOANRULES_H

#include <cstdint>

namespace CoaBotLoanRules
{
// A loan never given back ends by itself: a queue and a dungeon run fit well within two hours.
constexpr uint32_t DEFAULT_SECONDS = 2 * 60 * 60;
// Asked for longer, it still ends after six hours: a bot is never frozen for the rest of the day.
constexpr uint32_t MAX_SECONDS = 6 * 60 * 60;
// Shorter than a minute is a mistake of the caller: one minute.
constexpr uint32_t MIN_SECONDS = 60;

// The length of a loan asked for "asked" seconds (0: the default).
inline uint32_t Duration(uint32_t asked)
{
    if (!asked)
        return DEFAULT_SECONDS;
    if (asked < MIN_SECONDS)
        return MIN_SECONDS;
    return asked > MAX_SECONDS ? MAX_SECONDS : asked;
}

// A loan made at "lentAt" for "seconds" is over at "now" (its last second included).
inline bool Expired(int64_t now, int64_t lentAt, uint32_t seconds) { return now >= lentAt + int64_t(seconds); }
}  // namespace CoaBotLoanRules

#endif
