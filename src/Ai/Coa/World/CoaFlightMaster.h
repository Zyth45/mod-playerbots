/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAFLIGHTMASTER_H
#define PLAYERBOTS_COAFLIGHTMASTER_H

class Unit;

namespace CoaFlightMaster
{
// `target` is a flight master that `attacker`, a bot on its own or its pet, leaves alone (CoaFlightMasterRules).
bool Spared(Unit const* attacker, Unit const* target);
}

#endif
