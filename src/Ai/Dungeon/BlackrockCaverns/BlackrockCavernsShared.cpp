/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "BlackrockCavernsShared.h"

#include "CoaBlackrockCavernsRules.h"
#include "CoaBossMoves.h"
#include "CoaBossMovesRule.h"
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
#include <mutex>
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
constexpr float HEAL_MARGIN = 5.0f;  // a healer goes to a beam this much inside its range, and stays up to the range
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
        float const destX = x + std::cos(angle + turn) * distance;
        float const destY = y + std::sin(angle + turn) * distance;
        float destZ = bot->GetPositionZ();
        if (!CoaBossMoves::WalksTo(bot, destX, destY, destZ))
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
            {
                order.attack = living->GetGUID();
                order.sign = "attacks the Chains of Woe";
            }
            break;
        case Rules::RomoggOrder::LEAVE_CHAINS:
        {
            bool const inDanger = bot->GetExactDist2d(chains) < Rules::CHAINS_SAFE;
            order.sign = "leaves the chains before the Skullcracker";
            order.move = inDanger &&
                         SpotAround(bot, chains->GetPositionX(), chains->GetPositionY(), chains->GetAngle(bot),
                                    Rules::CHAINS_STEP_OUT,
                                    { 0.0f, 0.5f, -0.5f, 1.0f, -1.0f, 1.57f, -1.57f, 2.3f, -2.3f }, order.spot);
            order.hold = CoaBossMovesRule::Holds(inDanger, order.move);
            if (order.move)
                order.hitAtMs = std::max<uint32>(1, getMSTime() + skullcracker->GetCastTimeRemaining());
            break;
        }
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
        if (Rules::GrateErupts(stacks, left, karshToFountain))
        {
            float const out = std::atan2(bot->GetPositionY() - FOUNTAIN_Y, bot->GetPositionX() - FOUNTAIN_X);
            bool const inDanger = bot->GetExactDist2d(FOUNTAIN_X, FOUNTAIN_Y) < Rules::GRATE_SAFE;
            order.move = inDanger &&
                         SpotAround(bot, FOUNTAIN_X, FOUNTAIN_Y, out, Rules::GRATE_STEP_OUT,
                                    { 0.0f, 0.5f, -0.5f, 1.0f, -1.0f }, order.spot);
            order.hold = CoaBossMovesRule::Holds(inDanger, order.move);
            order.sign = "steps off the grate before it erupts";
        }
        return order;
    }

    switch (Rules::KarshTank(stacks, left, karshToFountain))
    {
        case Rules::KarshOrder::CROSS:
        {
            // Opposite him: his way to the tank goes over the fountain. A wider turn would lead him around it.
            order.sign = "takes Karsh through the lava fountain";
            float const across = std::atan2(FOUNTAIN_Y - karsh->GetPositionY(), FOUNTAIN_X - karsh->GetPositionX());
            order.move = SpotAround(bot, FOUNTAIN_X, FOUNTAIN_Y, across, Rules::KARSH_TANK_SPOT,
                                    { 0.0f, 0.2f, -0.2f, 0.35f, -0.35f }, order.spot);
            order.hold = order.move;
            break;
        }
        case Rules::KarshOrder::WAIT:
            order.hold = true;
            break;
        case Rules::KarshOrder::STEP_OUT:
        {
            order.sign = "takes Karsh away from the lava fountain";
            float const out = std::atan2(bot->GetPositionY() - FOUNTAIN_Y, bot->GetPositionX() - FOUNTAIN_X);
            order.move = SpotAround(bot, FOUNTAIN_X, FOUNTAIN_Y, out, Rules::KARSH_TANK_SPOT,
                                    { 0.0f, 0.5f, -0.5f, 1.0f, -1.0f }, order.spot);
            order.hold = order.move;
            break;
        }
        default:
            break;
    }
    return order;
}

// The zealot whose beam each bot was sent to. Shared by the threads: the instance may change of thread between ticks.
struct BeamErrand
{
    ObjectGuid zealot;
    uint32 since = 0;
};

constexpr uint32 BEAM_ERRAND_MS = 8000;   // longer, and something holds the bot back: another one goes
constexpr uint32 BEAM_EXCUSED_MS = 20000;  // and this one is not sent again before
std::mutex beamErrandsGuard;
std::unordered_map<uint64, BeamErrand> beamErrands;

ObjectGuid ErrandOf(Player* player)
{
    std::lock_guard<std::mutex> lock(beamErrandsGuard);
    auto const it = beamErrands.find(player->GetGUID().GetRawValue());
    if (it == beamErrands.end() || getMSTimeDiff(it->second.since, getMSTime()) >= BEAM_ERRAND_MS)
        return ObjectGuid::Empty;
    return it->second.zealot;
}

// Sent a moment ago, it never got there.
bool FailedErrand(Player* player, std::vector<Creature*> const& zealots)
{
    std::lock_guard<std::mutex> lock(beamErrandsGuard);
    auto const it = beamErrands.find(player->GetGUID().GetRawValue());
    // The zealot rose meanwhile: the bot is not to blame.
    if (it == beamErrands.end() || std::none_of(zealots.begin(), zealots.end(), [&](Creature* zealot)
                                                { return zealot->GetGUID() == it->second.zealot; }))
        return false;
    uint32 const age = getMSTimeDiff(it->second.since, getMSTime());
    return age >= BEAM_ERRAND_MS && age < BEAM_EXCUSED_MS;
}

void SetErrand(Player* bot, ObjectGuid zealot)
{
    std::lock_guard<std::mutex> lock(beamErrandsGuard);
    if (zealot.IsEmpty())
        beamErrands.erase(bot->GetGUID().GetRawValue());
    else
        beamErrands[bot->GetGUID().GetRawValue()] = {zealot, getMSTime()};
}

// The beam from where a healer last reached the group. Shared by the threads, as the errands are.
struct BeamReach
{
    ObjectGuid zealot;
    uint32 at = 0;
};

std::mutex beamReachGuard;
std::unordered_map<uint64, BeamReach> beamReach;

// For a healer in a beam or on its way to it: `now`, or a moment ago. A pillar passed on the way does not turn it back.
bool KeepsReach(Player* healer, ObjectGuid zealot, bool now)
{
    std::lock_guard<std::mutex> lock(beamReachGuard);
    BeamReach& last = beamReach[healer->GetGUID().GetRawValue()];
    if (now)
        last = {zealot, getMSTime()};
    return now || (last.zealot == zealot && Rules::KeepsReach(getMSTimeDiff(last.at, getMSTime())));
}

// In front of the zealot, on the line of its beam.
Position BeamSpot(Creature* zealot)
{
    float const angle = std::atan2(zealot->GetPositionY() - BEAM_SOURCE_Y, zealot->GetPositionX() - BEAM_SOURCE_X);
    return Position(zealot->GetPositionX() - std::cos(angle) * Rules::BEAM_BEFORE_ZEALOT,
                    zealot->GetPositionY() - std::sin(angle) * Rules::BEAM_BEFORE_ZEALOT, zealot->GetPositionZ());
}

// Whether a healer standing at `spot` heals the tanks of its group and its real players, those of the room.
bool HealsFrom(Player* healer, Position const& spot, float range, Creature* corla)
{
    for (auto const& ref : healer->GetMap()->GetPlayers())
    {
        Player* player = ref.GetSource();
        if (!player || player == healer || !player->IsInWorld() || !player->IsAlive() ||
            player->GetGroup() != healer->GetGroup() || !player->IsWithinDist(corla, BOSS_RANGE) ||
            (!PlayerbotAI::IsTank(player) && !IsRealPlayer(player)))
            continue;
        if (player->GetExactDist(&spot) > range ||
            !player->IsWithinLOS(spot.GetPositionX(), spot.GetPositionY(), spot.GetPositionZ()))
            return false;
    }
    return true;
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
        if (ObjectGuid const errand = ErrandOf(player); !errand.IsEmpty())
            for (size_t beam = 0; beam < zealots.size(); ++beam)
                if (zealots[beam]->GetGUID() == errand)
                    member.going = int(beam);
        member.excused = FailedErrand(player, zealots);
        if (member.bot && member.role == Rules::ROLE_HEALER)
        {
            member.reaches = 0;
            for (size_t beam = 0; beam < zealots.size(); ++beam)
            {
                bool const there = (member.going >= 0 ? member.going : member.beam) == int(beam);
                float const range = sPlayerbotAIConfig.healDistance - (there ? 0.0f : HEAL_MARGIN);
                bool const now = HealsFrom(player, BeamSpot(zealots[beam]), range, corla);
                if (there ? KeepsReach(player, zealots[beam]->GetGUID(), now) : now)
                    member.reaches |= 1u << beam;
            }
        }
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
    if (decided.action != Rules::BeamAction::ENTER)
        SetErrand(bot, ObjectGuid::Empty);
    else if (members[self].going != decided.beam)
        SetErrand(bot, zealot->GetGUID());
    order.stays = decided.action == Rules::BeamAction::HOLD;
    order.sign = decided.action == Rules::BeamAction::ENTER  ? "goes into a nether beam"
                 : decided.action == Rules::BeamAction::HOLD ? "stands in a nether beam"
                                                             : "leaves a nether beam";
    float const toZealot = std::atan2(zealot->GetPositionY() - BEAM_SOURCE_Y, zealot->GetPositionX() - BEAM_SOURCE_X);
    if (decided.action == Rules::BeamAction::ENTER)
    {
        order.move = true;
        order.spot = BeamSpot(zealot);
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
        order.hold = order.move;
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
    if (bot->GetMapId() != BLACKROCK_CAVERNS_MAP_ID || !sPlayerbotAIConfig.coaCombatBlackrockCavernsEnable)
        return {};
    // One map thread per instance: a cache per thread needs no lock.
    thread_local std::unordered_map<uint64, CachedOrder> cache;
    CachedOrder& entry = cache[bot->GetGUID().GetRawValue()];
    uint32 const now = getMSTime();
    if (!entry.at || getMSTimeDiff(entry.at, now) >= CACHE_MS)
    {
        entry.at = now ? now : 1;
        entry.order = ComputeOrder(bot);
        // The moves and the attacks sign for themselves, once done.
        if (entry.order.sign && entry.order.stays)
            CoaBossMoves::Sign(bot, entry.order.sign);
    }
    return entry.order;
}

bool MustDropCast(Player* bot, Spell* cast)
{
    if (!sPlayerbotAIConfig.coaCombatBlackrockCavernsEnable || !cast || bot->GetMapId() != BLACKROCK_CAVERNS_MAP_ID)
        return false;
    Order const order = CurrentOrder(bot);
    if (!order.hitAtMs)
        return false;
    // The hit takes three quarters of a health bar: a healer ends the heal that saves somebody first.
    Unit* target = cast->m_targets.GetUnitTarget();
    if (PlayerbotAI::IsHeal(bot) && target && target->IsAlive() && target->IsFriendlyTo(bot) &&
        target->HealthBelowPct(50))
        return false;
    return Rules::DropsCast(cast->GetCastTimeRemaining(), int32(order.hitAtMs - getMSTime()));
}
}  // namespace BlackrockCavernsShared
