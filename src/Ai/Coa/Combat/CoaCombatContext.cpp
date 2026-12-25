/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaCombatContext.h"

#include "CoaEscapeLeapStrategy.h"
#include "CoaFightCues.h"
#include "CoaGreenchLasso.h"
#include "Lust/CoaBossLust.h"
#include "CoaStuckCombat.h"
#include "CoaStuckCombatStrategy.h"
#include "CoaPursuitStrategy.h"
#include "CoaShrines.h"
#include "CoaTelegraph.h"
#include "Curse/CoaGraveCurse.h"
#include "Lava/CoaLava.h"

// No siblings: a bot holds all of these together. Declared as siblings, each one added took the others off, and only the
// last was left: "coa combat boss lust" in combat, "coa combat stuck combat nc" out of combat.
CoaCombatStrategyContext::CoaCombatStrategyContext() : NamedObjectContext<Strategy>(false, false)
{
    creators["coa combat escape leap"] = [](PlayerbotAI* ai) -> Strategy* { return new CoaEscapeLeapStrategy(ai, true); };
    creators["coa combat escape leap nc"] = [](PlayerbotAI* ai) -> Strategy* { return new CoaEscapeLeapStrategy(ai, false); };
    creators["coa combat stuck combat"] = [](PlayerbotAI* ai) -> Strategy* { return new CoaStuckCombatStrategy(ai, true); };
    creators["coa combat stuck combat nc"] = [](PlayerbotAI* ai) -> Strategy* { return new CoaStuckCombatStrategy(ai, false); };
    creators["coa combat telegraph"] = [](PlayerbotAI* ai) -> Strategy* { return new CoaTelegraphStrategy(ai); };
    creators["coa combat fight cues"] = [](PlayerbotAI* ai) -> Strategy* { return new CoaFightCuesStrategy(ai); };
    creators["coa combat greench"] = [](PlayerbotAI* ai) -> Strategy* { return new CoaGreenchStrategy(ai); };
    creators["coa combat shrines"] = [](PlayerbotAI* ai) -> Strategy* { return new CoaShrinesStrategy(ai); };
    creators["coa combat pursuit stop"] = [](PlayerbotAI* ai) -> Strategy* { return new CoaPursuitStrategy(ai); };
    creators["coa combat call of the grave"] = [](PlayerbotAI* ai) -> Strategy* { return new CoaGraveCurseStrategy(ai); };
    creators["coa combat boss lust"] = [](PlayerbotAI* ai) -> Strategy* { return new CoaBossLustStrategy(ai); };
}

CoaCombatTriggerContext::CoaCombatTriggerContext() : NamedObjectContext<Trigger>(false, true)
{
    creators["coa in lava"] = [](PlayerbotAI* ai) -> Trigger* { return new CoaLavaTrigger(ai); };
    creators["coa combat break stuck combat"] = [](PlayerbotAI* ai) -> Trigger* { return new CoaBreakStuckCombatTrigger(ai); };
    creators["coa combat telegraph"] = [](PlayerbotAI* ai) -> Trigger* { return new CoaTelegraphTrigger(ai); };
    creators["coa combat fight cues"] = [](PlayerbotAI* ai) -> Trigger* { return new CoaFightCuesTrigger(ai); };
    creators["coa combat greench"] = [](PlayerbotAI* ai) -> Trigger* { return new CoaGreenchTrigger(ai); };
    creators["coa combat shrines"] = [](PlayerbotAI* ai) -> Trigger* { return new CoaShrinesTrigger(ai); };
    creators["coa combat grave curse dispel"] = [](PlayerbotAI* ai) -> Trigger* { return new CoaGraveCurseDispelTrigger(ai); };
    creators["coa combat grave curse leave"] = [](PlayerbotAI* ai) -> Trigger* { return new CoaGraveCurseLeaveTrigger(ai); };
    creators["coa combat boss lust heroism"] = [](PlayerbotAI* ai) -> Trigger* { return new CoaBossLustTrigger(ai, "heroism"); };
    creators["coa combat boss lust bloodlust"] = [](PlayerbotAI* ai) -> Trigger* { return new CoaBossLustTrigger(ai, "bloodlust"); };
    creators["coa combat boss lust burst"] = [](PlayerbotAI* ai) -> Trigger* { return new CoaBossLustBurstTrigger(ai); };
}

CoaCombatActionContext::CoaCombatActionContext() : NamedObjectContext<Action>(false, true)
{
    creators["coa leave lava"] = [](PlayerbotAI* ai) -> Action* { return new CoaLeaveLavaAction(ai); };
    creators["coa combat break stuck combat"] = [](PlayerbotAI* ai) -> Action* { return new CoaBreakStuckCombatAction(ai); };
    creators["coa combat telegraph"] = [](PlayerbotAI* ai) -> Action* { return new CoaTelegraphAction(ai); };
    creators["coa combat fight cues"] = [](PlayerbotAI* ai) -> Action* { return new CoaFightCuesAction(ai); };
    creators["coa combat greench"] = [](PlayerbotAI* ai) -> Action* { return new CoaGreenchAction(ai); };
    creators["coa combat shrines"] = [](PlayerbotAI* ai) -> Action* { return new CoaShrinesAction(ai); };
    creators["coa combat grave curse dispel"] = [](PlayerbotAI* ai) -> Action* { return new CoaGraveCurseDispelAction(ai); };
    creators["coa combat grave curse leave"] = [](PlayerbotAI* ai) -> Action* { return new CoaGraveCurseLeaveAction(ai); };
    creators["coa combat boss lust burst"] = [](PlayerbotAI* ai) -> Action* { return new CoaBossLustBurstAction(ai); };
}
