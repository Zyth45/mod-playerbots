/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COASELFAREA_H
#define PLAYERBOTS_COASELFAREA_H

class Creature;
class Player;
class PlayerbotAI;
class SpellInfo;
class Unit;

// Area spells of range "Self Only" whose area lies around a spot: a Seismic Wave ("around you", 10 yards) given the
// bot's target went off around that target, up to 111 yards away, and woke Garr. In PlayerbotAI.cpp.
namespace CoaSelfArea
{
    enum class Verdict
    {
        Other,     // not such a spell, or the key is off: as before
        Fine,
        TooFar,    // it would reach neither its target nor enough hurt allies
        WakesIdle  // it would strike a creature that does not fight yet
    };

    // Whether the bot casts this spell around itself.
    bool LandsOnCaster(SpellInfo const* info);
    Verdict Judge(PlayerbotAI* botAI, SpellInfo const* info, Unit const* target);

    // Whether this bot holds the areas that stay on the ground, where it is (AiPlayerbot.CoaCombat.AreaSpellsHoldIdle).
    bool HoldsGroundAreas(Player const* bot);
    // Seconds this spell's area against enemies stays on the ground, 0 when it strikes once.
    float GroundSeconds(SpellInfo const* info);
    // Whether this creature walks a round when at rest, on its own or behind the leader of its group.
    bool Patrols(Creature const* creature);

    inline bool Held(PlayerbotAI* botAI, SpellInfo const* info, Unit const* target)
    {
        Verdict const verdict = Judge(botAI, info, target);
        return verdict == Verdict::TooFar || verdict == Verdict::WakesIdle;
    }
}

#endif
