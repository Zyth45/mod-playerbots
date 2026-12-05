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
std::unordered_map<uint32, Tries> tries;  // by bot guid (low), only bots that had a dead pet, under triesLock;
                                          // dropped at the bot's logout (Forget)

// The pet is dead: out and dead, or kept at 0 health. With no pet out, the spell loads the current pet, else the
// first one out of the slots (Spell::EffectResurrectPet, Player::SummonPet, Pet::GetLoadPetInfo): a dead Shadow
// Hound is kept out of the slots (slot 100), all 30 Houndmaster bots of a 1 500-bot realm had theirs so (05/12).
bool PetDead(Player* bot)
{
    if (Pet* pet = bot->GetPet())
        return !pet->IsAlive();
    PetStable const* stable = bot->GetPetStable();
    if (!stable)
        return false;
    if (stable->CurrentPet)
        return !stable->CurrentPet->Health;
    return !stable->UnslottedPets.empty() && !stable->UnslottedPets.front().Health;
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
    // Out of the world (teleport, loading): GetPet reads the current map, so nothing before IsInWorld.
    if (!sPlayerbotAIConfig.coaLivePetRevive || !bot || !bot->IsInWorld())
        return;
    // A bot without any pet (most classes): out here, before anything else; no lock, no table, no spell read.
    PetStable const* stable = bot->GetPetStable();
    if (!HasAnyPet(bot->GetPet() != nullptr,
                   stable && (stable->CurrentPet || !stable->UnslottedPets.empty())))
        return;
    if (!botAI)
        return;
    // A hunter has its own Revive Pet in its non-combat strategy, as before.
    if (bot->getClass() == CLASS_HUNTER)
        return;
    uint64 const nowMs = GameTime::GetGameTimeMS().count();
    uint32 const guid = bot->GetGUID().GetCounter();
    if (!Due(nowMs, guid, diff))
        return;

    // The common case, no dead pet (most bots have no pet at all): no lock, nothing kept. An entry is only made
    // for a bot with a dead pet, and dropped at its logout (Forget).
    bool const dead = PetDead(bot);
    if (!Wants(dead, true, bot->IsAlive(), bot->IsMounted(), bot->IsInFlight(), bot->IsNonMeleeSpellCast(false),
               bot->IsInCombat(), !bot->getAttackers().empty()))
        return;
    {
        std::lock_guard<std::mutex> guard(triesLock);
        if (!tries[guid].May(nowMs))
            return;
    }
    uint32 spellId = ReviveSpell(bot);
    // The core teaches Call From The Shadows with the Whistle, for the Houndmaster spec, at each progression sync
    // (login, level, spec) and only for the session; a bot the sync missed has the Whistle alone: taught here the
    // same way, for the session.
    if (!spellId && bot->HasSpell(HOUND_WHISTLE) && !bot->HasSpell(CALL_FROM_THE_SHADOWS) &&
        sSpellMgr->GetSpellInfo(CALL_FROM_THE_SHADOWS))
    {
        bot->learnSpell(CALL_FROM_THE_SHADOWS, true);
        spellId = ReviveSpell(bot);
    }
    {
        std::lock_guard<std::mutex> guard(triesLock);
        if (!spellId)
        {
            tries[guid].Pause(nowMs);
            return;
        }
        tries[guid].Tried(nowMs);
    }
    botAI->CastSpell(spellId, bot);
}

void Forget(uint32_t guidLow)
{
    std::lock_guard<std::mutex> guard(triesLock);
    tries.erase(guidLow);
}
}  // namespace CoaPetRevive
