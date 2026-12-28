/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA World: which flight masters a bot leaves alone (no game type, tested in tests/coa_flight_master_rules.cpp).

#ifndef PLAYERBOTS_COAFLIGHTMASTERRULES_H
#define PLAYERBOTS_COAFLIGHTMASTERRULES_H

namespace CoaFlightMasterRules
{
struct Facts
{
    bool flightMaster;    // the target
    bool bot;             // the attacker, or the owner of the attacking pet, guardian or totem
    bool ledByPlayer;     // its master has a game client: a player, who may run his own character as a bot
    bool battleground;
    bool alreadyFighting;  // the flight master is in combat with the bot, a member of its group, or a pet of theirs
};

// A bot on its own does not start a fight with a flight master. It still fights back, and helps its group.
inline bool Spared(Facts const& f)
{
    return f.flightMaster && f.bot && !f.ledByPlayer && !f.battleground && !f.alreadyFighting;
}
}  // namespace CoaFlightMasterRules

#endif
