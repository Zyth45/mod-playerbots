/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COASTATWEIGHTS_H
#define PLAYERBOTS_COASTATWEIGHTS_H

#include "ObjectGuid.h"
#include "StatsType.h"

#include <utility>
#include <vector>

class Player;

// CoA 3.6.2 (AiPlayerbot.CoaStatWeights.Enable): the stat weights a player sets for one alt with the chat command
// "weights". They replace, stat by stat, those of the alt's specialization wherever it judges a piece of gear
// (StatsWeightCalculator). Kept per character and per specialization in playerbots_coa_stat_weights. Never a random bot.
namespace CoaStatWeights
{
using Weights = std::vector<std::pair<StatsType, float>>;

void Load();
// The specialization the weights of this character are kept under.
uint32 SpecKey(Player* player);
// What its player set for its current specialization; empty for a random bot, or with the option off.
Weights Of(Player* player);
void Set(Player* player, StatsType stat, float weight);
void Reset(Player* player, StatsType stat);
void ResetAll(Player* player);
// A deleted character's weights, all specializations.
void Forget(ObjectGuid guid);
}  // namespace CoaStatWeights

#endif
