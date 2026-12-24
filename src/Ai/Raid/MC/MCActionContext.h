/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_MCACTIONCONTEXT_H
#define PLAYERBOTS_MCACTIONCONTEXT_H

#include "Action.h"
#include "BossAuraActions.h"
#include "MCActions.h"
#include "MCHelpers.h"
#include "NamedObjectContext.h"
#include "RaidBossScripts.h"

class RaidMcActionContext : public NamedObjectContext<Action>
{
public:
    RaidMcActionContext()
    {
        creators["mc lucifron shadow resistance"] = &RaidMcActionContext::lucifron_shadow_resistance;
        creators["mc magmadar fire resistance"] = &RaidMcActionContext::magmadar_fire_resistance;
        creators["mc gehennas shadow resistance"] = &RaidMcActionContext::gehennas_shadow_resistance;
        creators["mc garr fire resistance"] = &RaidMcActionContext::garr_fire_resistance;
        creators["mc baron geddon fire resistance"] = &RaidMcActionContext::baron_geddon_fire_resistance;
        creators["mc move from group"] = &RaidMcActionContext::check_should_move_from_group;
        creators["mc move from baron geddon"] = &RaidMcActionContext::move_from_baron_geddon;
        creators["mc shazzrah move away"] = &RaidMcActionContext::shazzrah_move_away;
        creators["mc move from shazzrah reflection"] = &RaidMcActionContext::move_from_shazzrah_reflection;
        creators["mc shazzrah tank move from reflection"] = &RaidMcActionContext::shazzrah_tank_move_from_reflection;
        creators["mc attack sacrificial chains"] = &RaidMcActionContext::attack_sacrificial_chains;
        creators["mc sulfuron harbinger fire resistance"] = &RaidMcActionContext::sulfuron_harbinger_fire_resistance;
        creators["mc golemagg fire resistance"] = &RaidMcActionContext::golemagg_fire_resistance;
        creators["mc golemagg mark boss"] = &RaidMcActionContext::golemagg_mark_boss;
        creators["mc golemagg main tank attack golemagg"] = &RaidMcActionContext::golemagg_main_tank_attack_golemagg;
        creators["mc golemagg assist tank attack core rager"] = &RaidMcActionContext::golemagg_assist_tank_attack_core_rager;
        creators["mc majordomo shadow resistance"] = &RaidMcActionContext::majordomo_shadow_resistance;
        creators["mc ragnaros fire resistance"] = &RaidMcActionContext::ragnaros_fire_resistance;
        creators["mc core hound mark"] = &RaidMcActionContext::core_hound_mark;
        creators["mc move from lava"] = &RaidMcActionContext::move_from_lava;
        creators["mc golemagg back off"] = &RaidMcActionContext::golemagg_back_off;
        creators["mc golemagg healer position"] = &RaidMcActionContext::golemagg_healer_position;
        creators["mc majordomo stop attack"] = &RaidMcActionContext::majordomo_stop_attack;
        creators["mc magmadar backup taunt"] = &RaidMcActionContext::magmadar_backup_taunt;
        creators["mc move from ground effect"] = &RaidMcActionContext::move_from_ground_effect;
        creators["mc gehennas mark"] = &RaidMcActionContext::gehennas_mark;
        creators["mc lucifron mark"] = &RaidMcActionContext::lucifron_mark;
        creators["mc ragnaros sons mark"] = &RaidMcActionContext::ragnaros_sons_mark;
        creators["mc garr firesworn mark"] = &RaidMcActionContext::garr_firesworn_mark;
        creators["mc raid dispel"] = &RaidMcActionContext::raid_dispel;
        creators["mc garr move from firesworn"] = &RaidMcActionContext::garr_move_from_firesworn;
        creators["mc sulfuron mark"] = &RaidMcActionContext::sulfuron_mark;
        creators["mc magmadar mark"] = &RaidMcActionContext::magmadar_mark;
        creators["mc gehennas clear flame orb spawn"] = &RaidMcActionContext::gehennas_clear_flame_orb_spawn;
        creators["mc gehennas move from flame orb"] = &RaidMcActionContext::gehennas_move_from_flame_orb;
        creators["mc shazzrah backup taunt"] = &RaidMcActionContext::shazzrah_backup_taunt;
        creators["mc magmadar leave head breath"] = &RaidMcActionContext::magmadar_leave_head_breath;
    }

private:
    static Action* lucifron_shadow_resistance(PlayerbotAI* botAI) { return new BossShadowResistanceAction(botAI, "lucifron"); }
    static Action* magmadar_fire_resistance(PlayerbotAI* botAI) { return new BossFireResistanceAction(botAI, "magmadar"); }
    static Action* gehennas_shadow_resistance(PlayerbotAI* botAI) { return new BossShadowResistanceAction(botAI, "gehennas"); }
    static Action* garr_fire_resistance(PlayerbotAI* botAI) { return new BossFireResistanceAction(botAI, "garr"); }
    static Action* baron_geddon_fire_resistance(PlayerbotAI* botAI) { return new BossFireResistanceAction(botAI, "baron geddon"); }
    static Action* check_should_move_from_group(PlayerbotAI* botAI) { return new McMoveFromGroupAction(botAI); }
    static Action* move_from_baron_geddon(PlayerbotAI* botAI) { return new McMoveFromBaronGeddonAction(botAI); }
    static Action* shazzrah_move_away(PlayerbotAI* botAI) { return new McShazzrahMoveAwayAction(botAI); }
    static Action* move_from_shazzrah_reflection(PlayerbotAI* botAI) { return new McMoveFromShazzrahReflectionAction(botAI); }
    static Action* shazzrah_tank_move_from_reflection(PlayerbotAI* botAI) { return new McShazzrahTankMoveFromReflectionAction(botAI); }
    static Action* attack_sacrificial_chains(PlayerbotAI* botAI) { return new McAttackSacrificialChainsAction(botAI); }
    static Action* sulfuron_harbinger_fire_resistance(PlayerbotAI* botAI) { return new BossFireResistanceAction(botAI, "sulfuron harbinger"); }
    static Action* golemagg_fire_resistance(PlayerbotAI* botAI) { return new BossFireResistanceAction(botAI, "golemagg the incinerator"); }
    static Action* golemagg_mark_boss(PlayerbotAI* botAI) { return new McGolemaggMarkBossAction(botAI); }
    static Action* golemagg_main_tank_attack_golemagg(PlayerbotAI* botAI) { return new McGolemaggMainTankAttackGolemaggAction(botAI); }
    static Action* golemagg_assist_tank_attack_core_rager(PlayerbotAI* botAI) { return new McGolemaggAssistTankAttackCoreRagerAction(botAI); }
    static Action* majordomo_shadow_resistance(PlayerbotAI* botAI) { return new BossShadowResistanceAction(botAI, "majordomo executus"); }
    static Action* ragnaros_fire_resistance(PlayerbotAI* botAI) { return new BossFireResistanceAction(botAI, "ragnaros"); }
    static Action* core_hound_mark(PlayerbotAI* botAI) { return new McCoreHoundMarkAction(botAI); }
    static Action* move_from_lava(PlayerbotAI* botAI) { return new McMoveFromLavaAction(botAI); }
    static Action* golemagg_back_off(PlayerbotAI* botAI) { return new McGolemaggBackOffAction(botAI); }
    static Action* golemagg_healer_position(PlayerbotAI* botAI) { return new McGolemaggHealerPositionAction(botAI); }
    static Action* majordomo_stop_attack(PlayerbotAI* botAI) { return new McMajordomoStopAttackAction(botAI); }
    static Action* magmadar_backup_taunt(PlayerbotAI* botAI) { return new RaidBackupTauntAction(botAI, "mc magmadar backup taunt", "magmadar"); }
    static Action* move_from_ground_effect(PlayerbotAI* botAI) { return new RaidMoveFromGroundEffectAction(botAI, "mc move from ground effect"); }
    static Action* magmadar_mark(PlayerbotAI* botAI)
    {
        return new RaidKillOrderMarkAction(botAI, "mc magmadar mark", "magmadar", {});
    }
    static Action* gehennas_mark(PlayerbotAI* botAI)
    {
        return new RaidKillOrderMarkAction(botAI, "mc gehennas mark", "gehennas", { MoltenCoreHelpers::NPC_FLAMEWAKER });
    }
    static Action* ragnaros_sons_mark(PlayerbotAI* botAI) { return new McRagnarosSonsMarkAction(botAI); }
    static Action* garr_firesworn_mark(PlayerbotAI* botAI) { return new McGarrFireswornMarkAction(botAI); }
    static Action* raid_dispel(PlayerbotAI* botAI) { return new McRaidDispelAction(botAI); }
    static Action* garr_move_from_firesworn(PlayerbotAI* botAI) { return new McGarrMoveFromFireswornAction(botAI); }
    // CoA Combat: the Shadow first (it gives Lucifron +39 % shadow damage), then the Protectors (Dominate Mind).
    static Action* lucifron_mark(PlayerbotAI* botAI)
    {
        return new RaidKillOrderMarkAction(botAI, "mc lucifron mark", "lucifron",
                                           { MoltenCoreHelpers::NPC_SHADOW_OF_LUCIFRON,
                                             MoltenCoreHelpers::NPC_FLAMEWAKER_PROTECTOR });
    }
    // CoA Combat: Sulfuron's healers and cursers before him (they heal each other and stack -51 % healing, +99 %).
    static Action* sulfuron_mark(PlayerbotAI* botAI)
    {
        return new RaidKillOrderMarkAction(botAI, "mc sulfuron mark", "sulfuron harbinger",
                                           { MoltenCoreHelpers::NPC_FLAMEWAKER_PRIEST,
                                             MoltenCoreHelpers::NPC_COA_EBON_THE_CRUEL,
                                             MoltenCoreHelpers::NPC_COA_CULL_THE_DESTROYER,
                                             MoltenCoreHelpers::NPC_COA_PROXIMA_THE_OPRESSOR });
    }
    static Action* gehennas_clear_flame_orb_spawn(PlayerbotAI* botAI)
    {
        return new RaidStandoffAction(botAI, "mc gehennas clear flame orb spawn", "gehennas",
                                      MoltenCoreHelpers::FLAME_ORB_CAST_CLEAR_DISTANCE);
    }
    static Action* gehennas_move_from_flame_orb(PlayerbotAI* botAI)
    {
        return new RaidMoveFromCreatureAction(botAI, "mc gehennas move from flame orb", MoltenCoreHelpers::NPC_COA_GEHENNAS_FLAME_ORB,
                                              MoltenCoreHelpers::FLAME_ORB_AVOID_DISTANCE);
    }
    static Action* shazzrah_backup_taunt(PlayerbotAI* botAI) { return new RaidBackupTauntAction(botAI, "mc shazzrah backup taunt", "shazzrah"); }
    static Action* magmadar_leave_head_breath(PlayerbotAI* botAI) { return new McMagmadarLeaveHeadBreathAction(botAI); }
};

#endif
