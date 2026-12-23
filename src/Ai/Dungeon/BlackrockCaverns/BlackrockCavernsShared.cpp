/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "BlackrockCavernsShared.h"

#include "CoaBlackrockCavernsRules.h"
#include "Creature.h"
#include "Group.h"
#include "Map.h"
#include "Player.h"
#include "Playerbots.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "Timer.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <list>
#include <unordered_map>
#include <vector>

namespace Rules = CoaBlackrockCavernsRules;

namespace BlackrockCavernsShared
{
namespace
{
constexpr uint32 NPC_ROMOGG = 39665;
constexpr uint32 NPC_CHAINS_OF_WOE = 40447;
constexpr uint32 SPELL_SKULLCRACKER = 5011002;
constexpr uint32 SPELL_SKULLCRACKER_MYTHIC = 5011003;
constexpr uint32 SPELL_CHAINS_OF_WOE_ROOT = 5011010;

constexpr uint32 NPC_KARSH = 39698;
constexpr uint32 SPELL_SUPERHEATED_ARMOR = 5011102;
constexpr float FOUNTAIN_X = 237.2951f;
constexpr float FOUNTAIN_Y = 784.7761f;

constexpr uint32 NPC_CORLA = 39679;
constexpr uint32 NPC_KNEELING_ZEALOT = 50284;  // an evolved one changes entry
constexpr uint32 SPELL_EVOLUTION_STACK = 5011069;
constexpr float BEAM_SOURCE_X = 573.602f;
constexpr float BEAM_SOURCE_Y = 910.006f;

constexpr float BOSS_RANGE = 80.0f;
constexpr uint32 CACHE_MS = 250;  // the multiplier asks for every action; the room is read four times a second

Creature* FightingBoss(Player* bot, uint32 entry)
{
    Creature* boss = bot->FindNearestCreature(entry, BOSS_RANGE);
    return boss && boss->IsInCombat() ? boss : nullptr;
}

// A spot `distance` yards from (x, y), towards `angle` or the nearest turn of it no wall blocks.
bool SpotAround(Player* bot, float x, float y, float angle, float distance, std::initializer_list<float> turns,
                Position& spot)
{
    for (float const turn : turns)
    {
        float destX = x + std::cos(angle + turn) * distance;
        float destY = y + std::sin(angle + turn) * distance;
        float destZ = bot->GetPositionZ();
        if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                            bot->GetPositionZ(), destX, destY, destZ))
            continue;
        spot.Relocate(destX, destY, destZ);
        return true;
    }
    return false;
}

Order RomoggOrder(Player* bot, Creature* romogg)
{
    Order order;
    Creature* living = romogg->FindNearestCreature(NPC_CHAINS_OF_WOE, BOSS_RANGE);
    // Broken chains leave their corpse on the spot the Skullcracker strikes.
    Creature* chains = living ? living : romogg->FindNearestCreature(NPC_CHAINS_OF_WOE, BOSS_RANGE, false);
    Spell* skullcracker = romogg->FindCurrentSpellBySpellId(SPELL_SKULLCRACKER);
    if (!skullcracker)
        skullcracker = romogg->FindCurrentSpellBySpellId(SPELL_SKULLCRACKER_MYTHIC);

    switch (Rules::Romogg(living != nullptr, chains != nullptr, bot->HasAura(SPELL_CHAINS_OF_WOE_ROOT),
                          skullcracker != nullptr, skullcracker ? skullcracker->GetCastTimeRemaining() : 0))
    {
        case Rules::RomoggOrder::BREAK_CHAINS:
            // Rom'ogg holds still meanwhile: the tank hits the chains too. The healer keeps everyone up.
            if (!PlayerbotAI::IsHeal(bot))
                order.attack = living->GetGUID();
            break;
        case Rules::RomoggOrder::LEAVE_CHAINS:
            order.hold = true;
            order.move = bot->GetExactDist2d(chains) < Rules::CHAINS_SAFE &&
                         SpotAround(bot, chains->GetPositionX(), chains->GetPositionY(), chains->GetAngle(bot),
                                    Rules::CHAINS_STEP_OUT, { 0.0f, 0.5f, -0.5f, 1.0f, -1.0f, 1.57f, -1.57f },
                                    order.spot);
            break;
        default:
            break;
    }
    return order;
}

Order KarshOrder(Player* bot, Creature* karsh)
{
    Order order;
    Aura* superheated = karsh->GetAura(SPELL_SUPERHEATED_ARMOR);
    uint32 const stacks = superheated ? superheated->GetStackAmount() : 0;
    int32 const left = superheated ? superheated->GetDuration() : 0;
    float const karshToFountain = karsh->GetExactDist2d(FOUNTAIN_X, FOUNTAIN_Y);

    if (karsh->GetVictim() != bot || !PlayerbotAI::IsTank(bot))
    {
        if (Rules::LeaveGrate(stacks, left, karshToFountain, bot->GetExactDist2d(FOUNTAIN_X, FOUNTAIN_Y)))
        {
            float const out = std::atan2(bot->GetPositionY() - FOUNTAIN_Y, bot->GetPositionX() - FOUNTAIN_X);
            order.hold = true;
            order.move = SpotAround(bot, FOUNTAIN_X, FOUNTAIN_Y, out, Rules::GRATE_STEP_OUT,
                                    { 0.0f, 0.5f, -0.5f, 1.0f, -1.0f }, order.spot);
        }
        return order;
    }

    switch (Rules::KarshTank(stacks, left, karshToFountain))
    {
        case Rules::KarshOrder::CROSS:
        {
            // Opposite him: his way to the tank goes over the fountain. A wider turn would lead him around it.
            float const across = std::atan2(FOUNTAIN_Y - karsh->GetPositionY(), FOUNTAIN_X - karsh->GetPositionX());
            order.hold = true;
            order.move = SpotAround(bot, FOUNTAIN_X, FOUNTAIN_Y, across, Rules::KARSH_TANK_SPOT,
                                    { 0.0f, 0.2f, -0.2f, 0.35f, -0.35f }, order.spot);
            break;
        }
        case Rules::KarshOrder::WAIT:
            order.hold = true;
            break;
        case Rules::KarshOrder::OUT:
        {
            float const out = std::atan2(bot->GetPositionY() - FOUNTAIN_Y, bot->GetPositionX() - FOUNTAIN_X);
            order.hold = true;
            order.move = SpotAround(bot, FOUNTAIN_X, FOUNTAIN_Y, out, Rules::KARSH_TANK_SPOT,
                                    { 0.0f, 0.5f, -0.5f, 1.0f, -1.0f }, order.spot);
            break;
        }
        default:
            break;
    }
    return order;
}

Order CorlaOrder(Player* bot, Creature* corla)
{
    std::list<Creature*> found;
    corla->GetCreatureListWithEntryInGrid(found, NPC_KNEELING_ZEALOT, BOSS_RANGE);
    std::vector<Creature*> zealots;
    for (Creature* zealot : found)
        if (zealot->IsAlive())
            zealots.push_back(zealot);
    if (zealots.empty())
        return {};
    std::sort(zealots.begin(), zealots.end(),
              [](Creature* a, Creature* b) { return a->GetGUID().GetCounter() < b->GetGUID().GetCounter(); });

    std::vector<uint32> stacks;
    for (Creature* zealot : zealots)
        stacks.push_back(zealot->GetAuraCount(SPELL_EVOLUTION_STACK));

    auto const project = [&](size_t beam, Position const& who)
    {
        return Rules::Project(BEAM_SOURCE_X, BEAM_SOURCE_Y, zealots[beam]->GetPositionX(),
                              zealots[beam]->GetPositionY(), who.GetPositionX(), who.GetPositionY());
    };

    size_t self = 0;
    bool seen = false;
    std::vector<Rules::Member> members;
    for (auto const& ref : bot->GetMap()->GetPlayers())
    {
        Player* player = ref.GetSource();
        if (!player || !player->IsInWorld() || !player->IsAlive())
            continue;
        if (player == bot)
        {
            self = members.size();
            seen = true;
        }
        Rules::Member member;
        member.guid = player->GetGUID().GetRawValue();
        member.role = PlayerbotAI::IsTank(player)     ? Rules::ROLE_TANK
                      : PlayerbotAI::IsHeal(player)   ? Rules::ROLE_HEALER
                      : PlayerbotAI::IsRanged(player) ? Rules::ROLE_RANGED
                                                      : Rules::ROLE_MELEE;
        member.bot = GET_PLAYERBOT_AI(player) && !IsRealPlayer(player) && player->GetGroup() == bot->GetGroup() &&
                     player->IsWithinDist(corla, BOSS_RANGE);
        member.stacks = player->GetAuraCount(SPELL_EVOLUTION_STACK);
        member.beam = -1;
        for (size_t beam = 0; beam < zealots.size() && member.beam < 0; ++beam)
            if (Rules::InBeam(project(beam, *player)))
                member.beam = int(beam);
        members.push_back(member);
    }
    if (!seen)
        return {};

    Order order;
    Rules::BeamOrder const decided =
        Rules::Corla(self, members, stacks, corla->GetMap()->GetDifficulty() != DUNGEON_DIFFICULTY_NORMAL);
    if (decided.action == Rules::BeamAction::NONE)
        return order;

    order.hold = true;
    Creature* zealot = zealots[decided.beam];
    float const toZealot = std::atan2(zealot->GetPositionY() - BEAM_SOURCE_Y, zealot->GetPositionX() - BEAM_SOURCE_X);
    if (decided.action == Rules::BeamAction::ENTER)
    {
        order.move = true;
        order.spot.Relocate(zealot->GetPositionX() - std::cos(toZealot) * Rules::BEAM_BEFORE_ZEALOT,
                            zealot->GetPositionY() - std::sin(toZealot) * Rules::BEAM_BEFORE_ZEALOT,
                            zealot->GetPositionZ());
    }
    else if (decided.action == Rules::BeamAction::LEAVE)
    {
        // Straight aside, to the side farther from the other beams, or the other one if a wall blocks it.
        Rules::OnLine const at = project(decided.beam, *bot);
        float const footX = BEAM_SOURCE_X + std::cos(toZealot) * at.along;
        float const footY = BEAM_SOURCE_Y + std::sin(toZealot) * at.along;
        float const left = toZealot + float(M_PI) / 2.0f;
        auto const room = [&](float angle)
        {
            Position const spot(footX + std::cos(angle) * Rules::BEAM_STEP_ASIDE,
                                footY + std::sin(angle) * Rules::BEAM_STEP_ASIDE);
            float nearest = 1000.0f;
            for (size_t beam = 0; beam < zealots.size(); ++beam)
                if (int(beam) != decided.beam)
                    nearest = std::min(nearest, std::fabs(project(beam, spot).aside));
            return nearest;
        };
        float const first = room(left) >= room(left + float(M_PI)) ? left : left + float(M_PI);
        order.move = SpotAround(bot, footX, footY, first, Rules::BEAM_STEP_ASIDE, { 0.0f, float(M_PI) }, order.spot);
    }
    return order;
}

Order ComputeOrder(Player* bot)
{
    if (!bot->IsAlive() || !bot->IsInCombat())
        return {};
    if (Creature* romogg = FightingBoss(bot, NPC_ROMOGG))
        return RomoggOrder(bot, romogg);
    if (Creature* karsh = FightingBoss(bot, NPC_KARSH))
        return KarshOrder(bot, karsh);
    if (Creature* corla = FightingBoss(bot, NPC_CORLA))
        return CorlaOrder(bot, corla);
    return {};
}

struct CachedOrder
{
    uint32 at = 0;
    Order order;
};
}  // namespace

Order CurrentOrder(Player* bot)
{
    if (bot->GetMapId() != BLACKROCK_CAVERNS_MAP_ID)
        return {};
    // One map thread per instance: a cache per thread needs no lock.
    thread_local std::unordered_map<uint64, CachedOrder> cache;
    CachedOrder& entry = cache[bot->GetGUID().GetRawValue()];
    uint32 const now = getMSTime();
    if (!entry.at || getMSTimeDiff(entry.at, now) >= CACHE_MS)
    {
        entry.at = now ? now : 1;
        entry.order = ComputeOrder(bot);
    }
    return entry.order;
}
}  // namespace BlackrockCavernsShared
