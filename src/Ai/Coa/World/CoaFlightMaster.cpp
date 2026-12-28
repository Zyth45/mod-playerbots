/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// Bots leave the flight masters of the other faction alone (player report, Light's Hope Chapel, 28/12). A flight master
// that is hit calls two elite beasts, hostile to every player of the attacker's faction around, PvP or not. An area
// spell of a fight next to it was enough, and a group of bots could pick it.
// The rule is asked by the core on every attack (the area spells and the pets too), and by the bots' choice of a target
// (AttackersValue::IsPossibleTarget): refused at the attack alone, it would be picked again and again.

#include "CoaFlightMaster.h"

#include "CoaFlightMasterRules.h"
#include "Creature.h"
#include "Player.h"
#include "Playerbots.h"
#include "ScriptMgr.h"

bool CoaFlightMaster::Spared(Unit const* attacker, Unit const* target)
{
    // First, and nearly always the end: this runs at every attack test of the server.
    if (!target || !target->HasNpcFlag(UNIT_NPC_FLAG_FLIGHTMASTER) || !target->IsCreature() || !attacker)
        return false;

    Player* const bot = attacker->GetCharmerOrOwnerPlayerOrPlayerItself();
    PlayerbotAI* const botAI = bot ? GET_PLAYERBOT_AI(bot) : nullptr;
    if (!botAI)
        return false;

    Player* const master = botAI->GetMaster();
    return CoaFlightMasterRules::Spared({ true, true, master == bot || IsRealPlayer(master), bot->InBattleground(),
                                          target->IsInCombatWith(bot) || target->IsInCombatWith(attacker) });
}

class CoaFlightMasterUnitScript : public UnitScript
{
public:
    CoaFlightMasterUnitScript() : UnitScript("CoaFlightMasterUnitScript", true, { UNITHOOK_CAN_UNIT_ATTACK }) {}

    bool CanUnitAttack(Unit const* attacker, Unit const* target, SpellInfo const* /*spell*/) override
    {
        return !CoaFlightMaster::Spared(attacker, target);
    }
};

void AddSC_coa_flight_master() { new CoaFlightMasterUnitScript(); }
