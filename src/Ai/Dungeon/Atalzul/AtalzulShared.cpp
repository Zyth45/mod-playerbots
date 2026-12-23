/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "AtalzulShared.h"

#include "CoaAtalzulAltarRules.h"
#include "GameObject.h"
#include "Group.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Playerbots.h"
#include "Spell.h"
#include "Timer.h"

#include <algorithm>
#include <list>
#include <unordered_map>
#include <vector>

namespace AtalzulShared
{
namespace
{
constexpr float AREA = 250.0f;          // from Atal'zul: his pyramid and the four altars, some 40 to 50 yards around it
constexpr float VESSEL_AT_ALTAR = 8.0f; // a vessel stands on its altar
constexpr uint32 CACHE_MS = 1000;       // the multiplier asks for every action; the group is read once a second

// The vessel the player channels, or null.
Creature* ChannelTarget(Player* player)
{
    Spell* channel = player->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
    if (!channel || channel->GetSpellInfo()->Id != SPELL_VESSEL_CHANNEL)
        return nullptr;
    return ObjectAccessor::GetCreature(*player, channel->m_targets.GetUnitTargetGUID());
}

// Only members in the bot's own map: another map runs on another thread, its spells are not ours to read.
bool RealPlayerChannels(Group* group, Player* bot)
{
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        if (Player* member = ref->GetSource())
            if (member->IsInWorld() && member->GetMap() == bot->GetMap() && IsRealPlayer(member) && Channels(member))
                return true;
    return false;
}

GameObject* ComputeAltar(Player* bot)
{
    if (bot->GetMapId() != ATALZUL_MAP_ID || !bot->IsAlive() || Channels(bot))
        return nullptr;
    Group* group = bot->GetGroup();
    Creature* atalzul = Boss(bot);
    if (!group || !atalzul || !Dormant(atalzul) || !RealPlayerChannels(group, bot))
        return nullptr;

    // The same altars in the same order for every bot: read from the boss, sorted by spawn.
    std::list<GameObject*> found;
    atalzul->GetGameObjectListWithEntryInGrid(found, GO_VESSEL_ALTAR, AREA);
    std::vector<GameObject*> altars(found.begin(), found.end());
    std::sort(altars.begin(), altars.end(),
              [](GameObject* a, GameObject* b) { return a->GetSpawnId() < b->GetSpawnId(); });
    if (altars.empty())
        return nullptr;

    // An altar is held while anyone in the map channels its vessel (the script counts any player).
    std::vector<bool> held(altars.size(), false);
    for (auto const& ref : bot->GetMap()->GetPlayers())
        if (Player* player = ref.GetSource())
            if (Creature* vessel = ChannelTarget(player))
                for (size_t i = 0; i < altars.size(); ++i)
                    if (vessel->IsWithinDist(altars[i], VESSEL_AT_ALTAR))
                        held[i] = true;

    std::vector<CoaAtalzulAltarRules::Candidate> candidates;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || !member->IsInWorld() || member->GetMap() != bot->GetMap() || !member->IsAlive() ||
            !GET_PLAYERBOT_AI(member) || Channels(member) || !member->IsWithinDist(atalzul, AREA))
            continue;
        CoaAtalzulAltarRules::Candidate candidate;
        candidate.guid = member->GetGUID().GetRawValue();
        candidate.role = PlayerbotAI::IsTank(member) ? CoaAtalzulAltarRules::ROLE_TANK
                         : PlayerbotAI::IsHeal(member) ? CoaAtalzulAltarRules::ROLE_HEALER
                                                       : CoaAtalzulAltarRules::ROLE_DAMAGE;
        for (GameObject* altar : altars)
            candidate.distance.push_back(member->GetDistance(altar));
        candidates.push_back(candidate);
    }

    int const index = CoaAtalzulAltarRules::AltarOf(bot->GetGUID().GetRawValue(), held, candidates);
    return index >= 0 ? altars[index] : nullptr;
}

struct CachedAltar
{
    uint32 at = 0;
    ObjectGuid altar;
};
}  // namespace

Creature* Boss(Player* bot)
{
    if (bot->GetMapId() != ATALZUL_MAP_ID)
        return nullptr;
    Creature* atalzul = bot->FindNearestCreature(NPC_ATALZUL, 400.0f);
    return atalzul && atalzul->IsAlive() ? atalzul : nullptr;
}

bool Dormant(Creature* atalzul)
{
    return atalzul && atalzul->HasUnitFlag(UNIT_FLAG_NON_ATTACKABLE);
}

bool Channels(Player* player)
{
    Spell* channel = player->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
    return channel && channel->GetSpellInfo()->Id == SPELL_VESSEL_CHANNEL;
}

GameObject* AltarFor(Player* bot)
{
    if (bot->GetMapId() != ATALZUL_MAP_ID)
        return nullptr;
    // One map thread per instance: a cache per thread needs no lock.
    thread_local std::unordered_map<uint64, CachedAltar> cache;
    CachedAltar& entry = cache[bot->GetGUID().GetRawValue()];
    uint32 const now = getMSTime();
    if (!entry.at || getMSTimeDiff(entry.at, now) >= CACHE_MS)
    {
        GameObject* altar = ComputeAltar(bot);
        entry.at = now ? now : 1;
        entry.altar = altar ? altar->GetGUID() : ObjectGuid::Empty;
    }
    return entry.altar ? bot->GetMap()->GetGameObject(entry.altar) : nullptr;
}

bool Holding(Player* bot)
{
    if (bot->GetMapId() != ATALZUL_MAP_ID)
        return false;
    if (Channels(bot))
        return Dormant(Boss(bot));
    return AltarFor(bot) != nullptr;
}

bool ChannelToStop(Player* bot)
{
    if (bot->GetMapId() != ATALZUL_MAP_ID || !Channels(bot) || IsRealPlayer(bot))
        return false;
    Creature* atalzul = Boss(bot);
    Group* group = bot->GetGroup();
    return !Dormant(atalzul) || !group || !RealPlayerChannels(group, bot);
}

Creature* VesselToBreak(Player* bot)
{
    Creature* atalzul = Boss(bot);
    if (!atalzul || Dormant(atalzul))
        return nullptr;
    std::list<Creature*> found;
    atalzul->GetCreatureListWithEntryInGrid(found, NPC_SOUL_VESSEL, AREA);
    std::vector<Creature*> open;
    std::vector<uint64_t> guids;
    for (Creature* vessel : found)
        if (vessel->IsAlive() && vessel->IsVisible() && !vessel->HasUnitFlag(UNIT_FLAG_NON_ATTACKABLE) &&
            !vessel->HasUnitFlag(UNIT_FLAG_NOT_SELECTABLE))
        {
            open.push_back(vessel);
            guids.push_back(vessel->GetGUID().GetCounter());
        }
    int const index = CoaAtalzulAltarRules::VesselToBreak(guids);
    return index >= 0 ? open[index] : nullptr;
}
}  // namespace AtalzulShared
