/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA World: every script of the session is registered here, in this order.
// Called once by AddPlayerbotsScripts (src/Script/Playerbots.cpp); a new script of the session goes here.

#include "CoaWorldInvasion.h"

void AddSC_coa_world_rush();
void AddSC_coa_world_dungeon_sim();
void AddSC_coa_world_pvp();
void AddSC_coa_world_recovery();
void AddSC_coa_world_travel();
void AddSC_coa_world_server_first();
void AddSC_coa_world_guilds();
void AddSC_coa_world_density();
void AddSC_coa_world_population();
void AddSC_coa_world_events();
void AddSC_coa_world_leveling();
void AddSC_coa_world_state();
void AddSC_coa_world_addon();
void AddSC_coa_world_bg_pace();
void AddSC_coa_flight_master();
void AddSC_coa_world_bg_sim();
void AddSC_coa_world_pvp_regulars();
void AddSC_coa_world_charters();
void AddSC_coa_world_raid_sim();
void AddSC_coa_world_raid_talk();
void AddSC_coa_world_guild_presence();
void AddSC_coa_world_ai_budget();
void AddSC_coa_world_guild_activities();
void AddSC_coa_world_capital_raid();
void AddSC_coa_world_config_reload();
void AddSC_coa_world_guild_ask();
void AddSC_coa_world_chatter();
void AddSC_coa_world_item_origin();
void AddSC_coa_world_quest_travel();
void AddSC_coa_world_smart_scale();

void AddCoaWorldScripts()
{
    AddSC_coa_world_state();  // first: its start-up is read by the others' (ServerFirst)
    AddSC_coa_world_invasions();
    AddSC_coa_world_rush();
    AddSC_coa_world_dungeon_sim();
    AddSC_coa_world_pvp();
    AddSC_coa_world_recovery();
    AddSC_coa_world_travel();
    AddSC_coa_world_server_first();
    AddSC_coa_world_guilds();
    AddSC_coa_world_density();
    AddSC_coa_world_population();
    AddSC_coa_world_quest_travel();
    AddSC_coa_world_smart_scale();
    AddSC_coa_world_events();
    AddSC_coa_world_leveling();
    AddSC_coa_world_addon();
    AddSC_coa_world_bg_pace();
    AddSC_coa_flight_master();
    AddSC_coa_world_bg_sim();
    AddSC_coa_world_pvp_regulars();
    AddSC_coa_world_charters();
    AddSC_coa_world_raid_sim();
    AddSC_coa_world_raid_talk();
    AddSC_coa_world_guild_presence();
    AddSC_coa_world_ai_budget();
    AddSC_coa_world_guild_activities();
    AddSC_coa_world_capital_raid();
    AddSC_coa_world_config_reload();
    AddSC_coa_world_guild_ask();
    AddSC_coa_world_chatter();
    AddSC_coa_world_item_origin();
}
