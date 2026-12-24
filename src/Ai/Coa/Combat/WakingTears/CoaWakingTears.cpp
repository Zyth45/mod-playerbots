/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaWakingTears.h"

#include "Config.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "Timer.h"

#include <mutex>

namespace
{
    namespace Rule = CoaWakingTearsRule;

    // The maps are updated on several threads.
    std::mutex TearsLock;
    std::vector<Rule::Tear> Tears;

    class CoaWakingTearsScript : public AllSpellScript
    {
    public:
        CoaWakingTearsScript()
            : AllSpellScript("CoaWakingTearsScript", {ALLSPELLHOOK_ON_PREPARE, ALLSPELLHOOK_ON_CAST})
        {
        }

        void OnSpellPrepare(Spell* spell, Unit* caster, SpellInfo const* spellInfo) override
        {
            if (!Watched(caster, spellInfo))
                return;
            Unit* target = spell->m_targets.GetUnitTarget();
            if (!target)
                return;
            std::lock_guard<std::mutex> guard(TearsLock);
            Rule::Begin(Tears,
                        {caster->GetInstanceId(), caster->GetGUID().GetRawValue(), spellInfo->Id, target->GetPositionX(),
                         target->GetPositionY(), target->GetPositionZ(), 0, false},
                        getMSTime());
        }

        void OnSpellCast(Spell* /*spell*/, Unit* caster, SpellInfo const* spellInfo, bool /*skipCheck*/) override
        {
            if (!Watched(caster, spellInfo))
                return;
            std::lock_guard<std::mutex> guard(TearsLock);
            Rule::Open(Tears, caster->GetInstanceId(), caster->GetGUID().GetRawValue(), spellInfo->Id, getMSTime());
        }

    private:
        static bool Watched(Unit* caster, SpellInfo const* spellInfo)
        {
            return spellInfo && Rule::IsTear(spellInfo->Id) && sPlayerbotAIConfig.coaCombatWakingTearsEnable && caster &&
                   caster->GetMapId() == Rule::MAP_ID;
        }
    };
}

bool CoaWakingTears::InUse(Player* bot)
{
    return sPlayerbotAIConfig.coaCombatWakingTearsEnable && bot && bot->GetMapId() == Rule::MAP_ID;
}

std::vector<CoaWakingTearsRule::Tear> CoaWakingTears::Around(Player* bot)
{
    if (!InUse(bot))
        return {};
    std::vector<Rule::Tear> tears;
    {
        std::lock_guard<std::mutex> guard(TearsLock);
        tears = Rule::Of(Tears, bot->GetInstanceId(), getMSTime());
    }
    // The boss closes its tears when the fight ends, won or lost.
    std::erase_if(tears,
                  [&](Rule::Tear const& tear)
                  {
                      Unit* caster = ObjectAccessor::GetUnit(*bot, ObjectGuid(tear.caster));
                      return !caster || !caster->IsAlive() || !caster->IsInCombat();
                  });
    return tears;
}

void CoaWakingTears::AddScripts()
{
    // Only with its option on (restart): it hears of every cast.
    if (sConfigMgr->GetOption<bool>("AiPlayerbot.CoaCombat.WakingTears.Enable", false))
        new CoaWakingTearsScript();
}
