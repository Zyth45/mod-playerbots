/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaReagentMarket.h"

// What "auction first" would count in an internal ledger. The shipped module has none: nothing is counted.
namespace CoaEconomy::ReagentMarket::Count
{
void Moved(uint32 /*item*/, uint32 /*count*/, uint64 /*copper*/) { }
void Gone(Player* /*bot*/, uint64 /*copper*/) { }
void Made(uint32 /*item*/, uint32 /*count*/) { }
}
