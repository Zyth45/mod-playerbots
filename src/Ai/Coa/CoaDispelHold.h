/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COADISPELHOLD_H
#define PLAYERBOTS_COADISPELHOLD_H

#include "Define.h"

class Unit;

namespace CoaDispelHold
{
    // Whether this harmful aura is left on its carrier for now (CoaDispelHoldRules.h), with the option of its raid on.
    bool Keeps(Unit* carrier, uint32 spellId);
}

#endif
