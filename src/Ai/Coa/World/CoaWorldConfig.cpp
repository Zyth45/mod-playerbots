/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA World: the session's settings kept in PlayerbotAIConfig. Called by PlayerbotAIConfig::Initialize();
// a new setting of the session goes here (its member in the "CoA World" block of PlayerbotAIConfig.h).
// Most AiPlayerbot.CoaWorld.* are read by their own bricks (src/Ai/Coa/World).

#include "CoaWorldLfgLevelRules.h"
#include "Config.h"
#include "PlayerbotAIConfig.h"
#include "ScriptMgr.h"

#include <algorithm>

void PlayerbotAIConfig::LoadCoaWorldConfig()
{
    coaDpsTargetCache = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaWorld.DpsTargetCache", false, false);
    coaSlowIdleTriggers = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaWorld.SlowIdleTriggers", true, false);
    coaRpgTargetSearchDistance = std::clamp(
        sConfigMgr->GetOption<float>("AiPlayerbot.CoaWorld.RpgTargetSearchDistance", 75.0f, false), 30.0f, 300.0f);
    coaSmartScalePercentile =
        uint8(std::clamp(sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaWorld.SmartScalePercentile", 100, false), 50u, 100u));
    coaLfgBotLevelWindow =
        CoaWorldLfgLevelRules::Window(sConfigMgr->GetOption<int32>("AiPlayerbot.CoaWorld.LfgBotLevelWindow", 0, false));
}

// ".reload config" re-reads these keys too (PlayerbotAIConfig::Initialize runs only at start-up and on the
// playerbots' own reload). SlowIdleTriggers applies at once; DpsTargetCache to the bots whose AI is made afterwards.
class CoaWorldConfigReloadScript : public WorldScript
{
public:
    CoaWorldConfigReloadScript() : WorldScript("CoaWorldConfigReloadScript", { WORLDHOOK_ON_AFTER_CONFIG_LOAD }) { }

    void OnAfterConfigLoad(bool reload) override
    {
        if (reload)
            sPlayerbotAIConfig.LoadCoaWorldConfig();
    }
};

void AddSC_coa_world_config_reload() { new CoaWorldConfigReloadScript(); }
