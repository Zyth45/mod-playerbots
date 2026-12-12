/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

/*
 * CoA World: SmartScale reads a percentile of the world's tick times (AiPlayerbot.CoaWorld.SmartScalePercentile).
 *
 * SmartScale put bots to sleep from the slowest tick of the core's last 500 (UpdateTime): one isolated spike (a save,
 * a map loading its grids) slowed every lone bot until it left the table. A percentile needs the slowness to last:
 * at 95, 25 slow ticks of the 500. The core's own percentile sorts its table, so it is read here once a second on the
 * world thread, where the table is written, and the bots' threads read the cached value.
 */

#include "CoaWorldBots.h"

#include "PlayerbotAIConfig.h"
#include "ScriptMgr.h"
#include "UpdateTime.h"

#include <atomic>

namespace
{
std::atomic<uint32> scaleDiff{0};
uint32 sinceMs = 0;
}  // namespace

uint32 CoaWorldSmartScaleDiff()
{
    uint8 const percentile = sPlayerbotAIConfig.coaSmartScalePercentile;
    if (percentile >= 100)
        return sWorldUpdateTime.GetMaxUpdateTimeOfCurrentTable();
    return scaleDiff.load(std::memory_order_relaxed);
}

class CoaWorldSmartScaleWorldScript : public WorldScript
{
public:
    CoaWorldSmartScaleWorldScript() : WorldScript("CoaWorldSmartScaleWorldScript", { WORLDHOOK_ON_UPDATE }) { }

    void OnUpdate(uint32 diff) override
    {
        uint8 const percentile = sPlayerbotAIConfig.coaSmartScalePercentile;
        if (percentile >= 100 || !sWorldUpdateTime.GetDatasetSize())
            return;
        sinceMs += diff;
        if (sinceMs < 1000 && scaleDiff.load(std::memory_order_relaxed))
            return;
        sinceMs = 0;
        scaleDiff.store(sWorldUpdateTime.GetPercentile(percentile), std::memory_order_relaxed);
    }
};

void AddSC_coa_world_smart_scale() { new CoaWorldSmartScaleWorldScript(); }
