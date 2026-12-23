/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "BlackrockCavernsShared.h"

#include "CoaBlackrockCavernsRules.h"
#include "Creature.h"
#include "Map.h"
#include "Player.h"
#include "Playerbots.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "Timer.h"

#include <cmath>
#include <initializer_list>
#include <unordered_map>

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

Order ComputeOrder(Player* bot)
{
    if (!bot->IsAlive() || !bot->IsInCombat())
        return {};
    if (Creature* romogg = FightingBoss(bot, NPC_ROMOGG))
        return RomoggOrder(bot, romogg);
    if (Creature* karsh = FightingBoss(bot, NPC_KARSH))
        return KarshOrder(bot, karsh);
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
