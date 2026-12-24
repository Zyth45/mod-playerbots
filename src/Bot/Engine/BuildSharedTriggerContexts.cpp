/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "AiObjectContext.h"
#include "CoaCombatContext.h"
#include "STContexts.h"
#include "CoaGardesContext.h"
#include "Aq20TriggerContext.h"
#include "Aq40TriggerContext.h"
#include "BTTriggerContext.h"
#include "BWLTriggerContext.h"
#include "ChatTriggerContext.h"
#include "EoETriggerContext.h"
#include "GruulTriggerContext.h"
#include "HyjalTriggerContext.h"
#include "ICCTriggerContext.h"
#include "KaraTriggerContext.h"
#include "MCTriggerContext.h"
#include "MagTriggerContext.h"
#include "NaxxTriggerContext.h"
#include "OSTriggerContext.h"
#include "OnyTriggerContext.h"
#include "RSTriggerContext.h"
#include "SSCTriggerContext.h"
#include "SunwellTriggerContext.h"
#include "TKTriggerContext.h"
#include "TbcDungeonTriggerContext.h"
#include "VanillaDungeonTriggerContext.h"
#include "TriggerContext.h"
#include "UldTriggerContext.h"
#include "VoATriggerContext.h"
#include "WorldPacketTriggerContext.h"
#include "WotlkDungeonTriggerContext.h"
#include "ZATriggerContext.h"
#include "ZGTriggerContext.h"
#include "CoaGenericContext.h"

void AiObjectContext::BuildSharedTriggerContexts(SharedNamedObjectContextList<Trigger>& triggerContexts)
{
    triggerContexts.Add(new TriggerContext());
    triggerContexts.Add(new ChatTriggerContext());
    triggerContexts.Add(new WorldPacketTriggerContext());
    triggerContexts.Add(new RaidAq20TriggerContext());
    triggerContexts.Add(new RaidAq40TriggerContext());
    triggerContexts.Add(new RaidMcTriggerContext());
    triggerContexts.Add(new RaidBwlTriggerContext());
    triggerContexts.Add(new RaidZulGurubTriggerContext());
    triggerContexts.Add(new RaidKarazhanTriggerContext());
    triggerContexts.Add(new RaidGruulsLairTriggerContext());
    triggerContexts.Add(new RaidMagtheridonTriggerContext());
    triggerContexts.Add(new RaidNaxxTriggerContext());
    triggerContexts.Add(new RaidSSCTriggerContext());
    triggerContexts.Add(new RaidTempestKeepTriggerContext());
    triggerContexts.Add(new RaidHyjalSummitTriggerContext());
    triggerContexts.Add(new RaidBlackTempleTriggerContext());
    triggerContexts.Add(new RaidZulAmanTriggerContext());
    triggerContexts.Add(new RaidSunwellPlateauTriggerContext());
    triggerContexts.Add(new RaidOsTriggerContext());
    triggerContexts.Add(new RaidEoETriggerContext());
    triggerContexts.Add(new RaidVoATriggerContext());
    triggerContexts.Add(new RaidUlduarTriggerContext());
    triggerContexts.Add(new RaidOnyxiaTriggerContext());
    triggerContexts.Add(new RaidIccTriggerContext());
    triggerContexts.Add(new RaidRsTriggerContext());
    triggerContexts.Add(new VanillaDungeonRFCTriggerContext());
    triggerContexts.Add(new VanillaDungeonSFKTriggerContext());
    triggerContexts.Add(new VanillaDungeonSMTriggerContext());
    triggerContexts.Add(new VanillaDungeonBFDTriggerContext());
    triggerContexts.Add(new VanillaDungeonUldaTriggerContext());
    triggerContexts.Add(new VanillaDungeonWCTriggerContext());
    triggerContexts.Add(new VanillaDungeonRFKTriggerContext());
    triggerContexts.Add(new VanillaDungeonRFDTriggerContext());
    triggerContexts.Add(new VanillaDungeonBRSTriggerContext());
    triggerContexts.Add(new VanillaDungeonBRDTriggerContext());
    triggerContexts.Add(new VanillaDungeonSTTriggerContext());
    triggerContexts.Add(new VanillaDungeonScholoTriggerContext());
    triggerContexts.Add(new VanillaDungeonStratTriggerContext());
    triggerContexts.Add(new VanillaDungeonMaraTriggerContext());
    triggerContexts.Add(new CoaDungeonOtherSideTriggerContext());
    triggerContexts.Add(new CoaDungeonVaultsTriggerContext());
    triggerContexts.Add(new CoaAtalzulTriggerContext());
    triggerContexts.Add(new CoaBlackrockCavernsTriggerContext());
    triggerContexts.Add(new VanillaDungeonDMTriggerContext());
    triggerContexts.Add(new TbcDungeonAuchenaiCryptsTriggerContext());
    triggerContexts.Add(new TbcDungeonSethekkHallsTriggerContext());
    triggerContexts.Add(new TbcDungeonMechanarTriggerContext());
    triggerContexts.Add(new TbcDungeonUnderbogTriggerContext());
    triggerContexts.Add(new TbcDungeonMagistersTerraceTriggerContext());
    triggerContexts.Add(new WotlkDungeonUKTriggerContext());
    triggerContexts.Add(new WotlkDungeonNexTriggerContext());
    triggerContexts.Add(new WotlkDungeonANTriggerContext());
    triggerContexts.Add(new WotlkDungeonOKTriggerContext());
    triggerContexts.Add(new WotlkDungeonDTKTriggerContext());
    triggerContexts.Add(new WotlkDungeonVHTriggerContext());
    triggerContexts.Add(new WotlkDungeonGDTriggerContext());
    triggerContexts.Add(new WotlkDungeonHoSTriggerContext());
    triggerContexts.Add(new WotlkDungeonHoLTriggerContext());
    triggerContexts.Add(new WotlkDungeonOccTriggerContext());
    triggerContexts.Add(new WotlkDungeonUPTriggerContext());
    triggerContexts.Add(new WotlkDungeonCoSTriggerContext());
    triggerContexts.Add(new WotlkDungeonFoSTriggerContext());
    triggerContexts.Add(new WotlkDungeonPoSTriggerContext());
    triggerContexts.Add(new WotlkDungeonToCTriggerContext());

    // CoA: generische, parametrisierbare Bausteine (GenericTrigger)
    // machen Kampfverhalten zu Daten - siehe Ai/Coa/CoaGenericContext.h
    triggerContexts.Add(new CoaGenericTriggerContext());
    triggerContexts.Add(new CoaGardesTriggerContext());
    // CoA Combat
    triggerContexts.Add(new CoaCombatTriggerContext());
}
