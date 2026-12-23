/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaBossMoves.h"

#include "CoaBossMovesRule.h"
#include "Log.h"
#include "PathGenerator.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Timer.h"

#include <map>
#include <mutex>
#include <utility>

namespace CoaBossMoves
{
bool WalksTo(Player* bot, float x, float y, float& z)
{
    PathGenerator path(bot);
    if (!path.CalculatePath(x, y, z, false) ||
        (path.GetPathType() & (PATHFIND_SHORTCUT | PATHFIND_INCOMPLETE | PATHFIND_NOPATH | PATHFIND_SHORT |
                               PATHFIND_FARFROMPOLY_END | PATHFIND_NOT_USING_PATH)))
        return false;
    G3D::Vector3 const& end = path.GetActualEndPosition();
    if (!CoaBossMovesRule::Arrives(x, y, end.x, end.y, path.getPathLength(), bot->GetExactDist2d(x, y)))
        return false;
    z = end.z;
    return true;
}

void HoldPlace(PlayerbotAI* botAI)
{
    botAI->coaHoldPlaceSinceMs = getMSTime();
}

bool HoldsPlace(PlayerbotAI* botAI)
{
    return botAI && botAI->coaHoldPlaceSinceMs && getMSTimeDiff(botAI->coaHoldPlaceSinceMs, getMSTime()) < 500;
}

void Sign(Player* bot, std::string const& what)
{
    static std::mutex guard;
    static std::map<std::pair<uint64, std::string>, uint32> said;
    uint32 const now = getMSTime();
    {
        std::lock_guard<std::mutex> lock(guard);
        if (said.size() > 2000)
            said.clear();
        uint32& last = said[{bot->GetGUID().GetRawValue(), what}];
        if (last && getMSTimeDiff(last, now) < 5000)
            return;
        last = now ? now : 1;
    }
    LOG_INFO("playerbots.coa", "coa boss sign: {} (map {}) {}", bot->GetName(), bot->GetMapId(), what);
}
}  // namespace CoaBossMoves
