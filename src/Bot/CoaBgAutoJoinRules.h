/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_BG_AUTO_JOIN_RULES_H
#define COA_BG_AUTO_JOIN_RULES_H

#include <algorithm>
#include <cstdint>

// The battles bots keep going on their own (RandomPlayerbotMgr::CheckBgQueue): whether Akhen City Ruins, then the Eye
// of the Storm, start one more, with AiPlayerbot.RandomBotAutoJoinBGMaxSharePct. Warsong Gulch, Arathi Basin and the
// others of the configuration are served first and never held back. Pure rule: tests/coa_bg_auto_join_rules.cpp.
namespace CoaBgAutoJoinRules
{
// alliance, horde: random bots online of the level bracket. taken: the places a side fills in the battles already
// planned there. teamSize x battles: those asked for. maxPct: of the smaller side, the most in battlegrounds; 0: no limit.
inline bool Fits(std::uint32_t alliance, std::uint32_t horde, std::uint32_t taken, std::uint32_t teamSize,
                 std::uint32_t battles, std::uint32_t maxPct)
{
    if (!maxPct)
        return true;
    std::uint64_t const places = std::uint64_t(taken) + std::uint64_t(teamSize) * battles;
    return places * 100 <= std::uint64_t(std::min(alliance, horde)) * maxPct;
}

// The bots a side needs for Fits() to agree.
inline std::uint32_t Needed(std::uint32_t taken, std::uint32_t teamSize, std::uint32_t battles, std::uint32_t maxPct)
{
    if (!maxPct)
        return 0;
    std::uint64_t const places = std::uint64_t(taken) + std::uint64_t(teamSize) * battles;
    return std::uint32_t((places * 100 + maxPct - 1) / maxPct);
}

// The limit holds back our default of one battle. More than one is the server owner's own choice: no limit. A 1 they
// wrote themselves reads as the default.
inline std::uint32_t LimitFor(std::uint32_t battles, std::uint32_t maxPct)
{
    return battles > 1 ? 0 : maxPct;
}

// One that is open closes a quarter above the limit only: a few bots logging in and out opened and closed it in turn.
inline std::uint32_t LimitWhenOpen(std::uint32_t maxPct)
{
    return maxPct ? std::min<std::uint32_t>(maxPct + maxPct / 4, 100) : 0;
}
}  // namespace CoaBgAutoJoinRules

#endif
