/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaPetRevive.h"

#include <mutex>
#include <unordered_map>

#include "CoaPetReviveRules.h"
#include "GameTime.h"
#include "Pet.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "SpellInfo.h"
#include "SpellMgr.h"

namespace CoaPetRevive
{
namespace
{
std::mutex triesLock;
std::unordered_map<uint32, Tries> tries;  // by bot guid (low), only bots that had a dead pet, under triesLock

// The pet is dead: out and dead, or kept as the current pet at 0 health (it died, then the bot logged out or the
// pet was put away). The pet of the current slot is the one the spell raises (Spell::EffectResurrectPet).
bool PetDead(Player* bot)
{
    if (Pet* pet = bot->GetPet())
        return !pet->IsAlive();
    PetStable const* stable = bot->GetPetStable();
    return stable && stable->CurrentPet && !stable->CurrentPet->Health;
}

// The spell the bot knows that raises its pet, active in its spec, off cooldown: 0 when none.
uint32 ReviveSpell(Player* bot)
{
    for (auto const& [spellId, spell] : bot->GetSpellMap())
    {
        if (!spell || spell->State == PLAYERSPELL_REMOVED || !spell->Active ||
            !spell->IsInSpec(bot->GetActiveSpec()))
            continue;
        SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
        if (info && info->HasEffect(SPELL_EFFECT_RESURRECT_PET) && !info->IsPassive() &&
            !bot->HasSpellCooldown(spellId))
            return spellId;
    }
    return 0;
}
}  // namespace

void Tick(Player* bot, PlayerbotAI* botAI, uint32_t diff)
{
    if (!sPlayerbotAIConfig.coaLivePetRevive || !bot || !botAI || !bot->IsInWorld())
        return;
    // A hunter has its own Revive Pet in its non-combat strategy, as before.
    if (bot->getClass() == CLASS_HUNTER)
        return;
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    uint32 const guid = bot->GetGUID().GetCounter();
    if (!Due(nowMs, guid, diff))
        return;

    bool const dead = PetDead(bot);
    if (!dead)
    {
        std::lock_guard<std::mutex> guard(triesLock);
        tries.erase(guid);
        return;
    }
    if (!Wants(dead, true, bot->IsAlive(), bot->IsMounted(), bot->IsInFlight(), bot->IsNonMeleeSpellCast(false),
               bot->IsInCombat(), !bot->getAttackers().empty()))
        return;
    {
        std::lock_guard<std::mutex> guard(triesLock);
        if (!tries[guid].May(nowMs))
            return;
    }
    uint32 const spellId = ReviveSpell(bot);
    if (!spellId)
        return;
    {
        std::lock_guard<std::mutex> guard(triesLock);
        tries[guid].Tried(nowMs);
    }
    botAI->CastSpell(spellId, bot);
}
}  // namespace CoaPetRevive
