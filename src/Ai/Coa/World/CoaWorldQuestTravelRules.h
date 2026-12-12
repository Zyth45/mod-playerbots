/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// CoA World: rules of the quest area triggers as travel destinations (CoaWorldQuestTravel.cpp), no game type, tested
// in tests/coa_world_quest_travel_rules.cpp.
//
// Some quest objectives are given by walking into an area trigger: an exploration (areatrigger_involvedrelation), or
// a creature's kill credit given by the trigger's SmartAI. The quest's POI only shows the area, often far wider than
// the trigger, so a bot stood in the area for the POI's time, saw no progress and dropped the quest. The trigger's own
// place becomes the destination of that objective; the bot walks into it and the trigger fires (CoaQuestTriggers).

#ifndef PLAYERBOTS_COAWORLDQUESTTRAVELRULES_H
#define PLAYERBOTS_COAWORLDQUESTTRAVELRULES_H

#include <algorithm>
#include <cstdint>

namespace CoaWorldQuestTravelRules
{
// The objective index of an exploration in the bot's quest walk (past the 4 creature and 6 item objectives).
constexpr std::int32_t ExploreObjective = 100;
constexpr std::int32_t NoObjective = -1;
constexpr std::uint32_t CreatureObjectives = 4;

// The objective a trigger gives, still to do: the creature objective its kill credit counts for, else the exploration
// of an exploration quest; NoObjective when it gives nothing left to do.
inline std::int32_t TriggerObjective(std::int32_t const required[CreatureObjectives],
                                     std::uint32_t const requiredCount[CreatureObjectives],
                                     std::uint32_t const count[CreatureObjectives], std::uint32_t creditEntry,
                                     bool exploration, bool explored)
{
    if (creditEntry)
    {
        for (std::uint32_t i = 0; i < CreatureObjectives; ++i)
            if (required[i] > 0 && std::uint32_t(required[i]) == creditEntry && count[i] < requiredCount[i])
                return std::int32_t(i);
        return NoObjective;
    }
    return exploration && !explored ? ExploreObjective : NoObjective;
}

// How near the trigger's centre the bot walks: well inside the trigger (radius: the trigger's, or half the smaller
// side of a box), never further than the usual 10 yards of a POI.
inline float ArriveWithin(float radius) { return std::clamp(radius * 0.6f, 1.0f, 10.0f); }

// A trigger farther than this from the bot is not offered (the quest POIs' own limit).
constexpr float MaxDistance = 1500.0f;

// A walk to a quest's place counts as progress when the bot comes this much nearer than its best so far; with none for
// AiPlayerbot.CoaWorld.QuestNoProgressSeconds, the quest is set aside.
constexpr float ProgressYards = 20.0f;
inline bool CameNearer(float distance, float best) { return distance + ProgressYards < best; }
// A gap longer than this between two steps of the walk is time spent on something else (a fight, loot, rest), and
// does not count toward QuestNoProgressSeconds.
constexpr unsigned WalkGapMs = 5000;
}  // namespace CoaWorldQuestTravelRules

#endif
