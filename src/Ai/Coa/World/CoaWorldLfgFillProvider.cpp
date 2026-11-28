/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// Dungeon finder: random bots fill a real player's queue, so tell the core a bot fill provider is there.
//
// mod-coa-content-scaling keeps a character's "BotFill" dungeon finder mode only while some module answers
// HasLfgAutoFillProvider(). With no answer it turns BotFill into "current party", which bypasses matchmaking: the
// players enter alone, and every random bot that queues gets a proposal of its own and enters alone too. Only the
// Companions module (mod-coa-playerbots) answered, and it can't run beside this one.
//
// The hook exists on cores with that module (Corfirean's coa-bots core). mod-playerbots.cmake defines
// COA_CORE_HAS_LFG_AUTO_FILL_PROVIDER when the core declares it; elsewhere this file adds nothing.

#include "Playerbots.h"
#include "ScriptMgr.h"

#ifdef COA_CORE_HAS_LFG_AUTO_FILL_PROVIDER
namespace
{
class CoaLfgFillProviderScript : public GlobalScript
{
public:
    CoaLfgFillProviderScript() : GlobalScript("CoaLfgFillProviderScript", {GLOBALHOOK_HAS_LFG_AUTO_FILL_PROVIDER}) {}

    bool HasLfgAutoFillProvider() const override
    {
        return sPlayerbotAIConfig.enabled && sPlayerbotAIConfig.randomBotJoinLfg;
    }
};
}  // namespace
#endif

void AddSC_coa_world_lfg_fill_provider()
{
#ifdef COA_CORE_HAS_LFG_AUTO_FILL_PROVIDER
    new CoaLfgFillProviderScript();
#endif
}
