/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_ATALZULSHARED_H
#define PLAYERBOTS_ATALZULSHARED_H

#include "Define.h"

class Creature;
class GameObject;
class Player;

// Atal'zul, the Soulreaver, and Zul'rogg (CoA world boss, map 890, boss_world_custom_coa.cpp). Both stay ghostly and
// untouchable until four different players channel the four Altars of the Soul Vessel at once; at 80/60/40/20% he
// channels the Spectral Veil and the four vessels open: breaking one ends it.
namespace AtalzulShared
{
constexpr uint32 ATALZUL_MAP_ID = 890;
constexpr uint32 NPC_ATALZUL = 67532;
constexpr uint32 NPC_SOUL_VESSEL = 67536;
constexpr uint32 GO_VESSEL_ALTAR = 978093;
constexpr uint32 SPELL_VESSEL_CHANNEL = 33827;  // the altar's channel, endless; moving breaks it

Creature* Boss(Player* bot);
// Ghostly and untouchable: waiting for the four altars.
bool Dormant(Creature* atalzul);
bool Channels(Player* player);
// The altar this bot takes while a real player of its group channels one and the boss sleeps, or null.
GameObject* AltarFor(Player* bot);
// The bot holds its altar: it channels while the boss sleeps, or walks to the altar it was given.
bool Holding(Player* bot);
// A channel to stop: the boss woke up, or no real player of the group channels any more.
bool ChannelToStop(Player* bot);
// The open vessel to break during a Spectral Veil, or null.
Creature* VesselToBreak(Player* bot);
}  // namespace AtalzulShared

#endif
