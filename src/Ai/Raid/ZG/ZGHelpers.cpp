/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "ZGHelpers.h"
#include "AttackersValue.h"
#include "Player.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "CellImpl.h"
#include "DynamicObject.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Group.h"
#include "HakkarAddRule.h"
#include "JindoCurseRule.h"
#include "JindoWalkValue.h"
#include "Log.h"
#include "MovementActions.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "RtiTargetValue.h"
#include "TemporarySummon.h"
#include "Timer.h"

namespace ZulGurubHelpers
{
bool IsGazedByMandokir(Player* bot)
{
    uint32 const gaze = static_cast<uint32>(ZulGurubSpells::SPELL_THREATENING_GAZE);
    if (bot->HasAura(gaze))
        return true;
    // CoA: both gazes are triggered auras, with no cast to read.
    if (ZgCoaFixesOn() && (bot->HasAura(SPELL_COA_THREATENING_GAZE) || bot->HasAura(SPELL_COA_MENACING_GAZE)))
        return true;

    for (auto const& [guid, ref] : bot->GetThreatMgr().GetThreatenedByMeList())
    {
        Unit* unit = ref->GetOwner();
        if (!unit || unit->GetEntry() != static_cast<uint32>(ZulGurubNpcs::NPC_BLOODLORD_MANDOKIR))
            continue;

        Spell const* spell = unit->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        return spell && spell->GetSpellInfo()->Id == gaze && spell->m_targets.GetUnitTargetGUID() == bot->GetGUID();
    }

    return false;
}

bool ZgCoaFixesOn()
{
    return sPlayerbotAIConfig.coaCombatZulGurubEnable;
}

bool GoesForJindoTotem(Player* bot, Unit const* target)
{
    // The map first: this is asked in every dungeon fight, and the roles cost more.
    if (!target || target->GetMapId() != ZG_MAP_ID || !ZgCoaFixesOn())
        return false;

    bool const healer = PlayerbotAI::IsHeal(bot);
    bool const tank = PlayerbotAI::IsTank(bot);
    return LeavesTankFor(target->GetMapId(), target->GetEntry(), target->IsAlive(), healer, tank) ||
           TakesShade(target->GetMapId(), target->GetEntry(), target->IsAlive(), healer, tank,
                      bot->HasAura(SPELL_DELUSIONS_VISION));
}

namespace
{
bool IsZgDamageDealer(PlayerbotAI* botAI, Player* bot)
{
    // The map first: this is asked at each choice of target.
    return botAI && bot->GetMapId() == ZG_MAP_ID && ZgCoaFixesOn() && !PlayerbotAI::IsHeal(bot) &&
           !PlayerbotAI::IsTank(bot);
}

// Asked last: it searches the creatures around.
bool JindoFights(Player* bot)
{
    Creature* const jindo = bot->FindNearestCreature(NPC_JINDO_THE_HEXXER, sPlayerbotAIConfig.sightDistance);
    return jindo && jindo->IsInCombat();
}

bool HasLivingBotMainTank(Player* bot)
{
    if (Group* const group = bot->GetGroup())
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            if (Player* const member = ref->GetSource())
                if (member->IsAlive() && member->GetMapId() == ZG_MAP_ID && GET_PLAYERBOT_AI(member) &&
                    PlayerbotAI::IsMainTank(member))
                    return true;
    return false;
}

// The Shade this cursed damage dealer goes for: among those in sight, or among those out of sight.
Unit* PickShade(PlayerbotAI* botAI, Player* bot, bool inSight)
{
    if (!bot->HasAura(SPELL_DELUSIONS_VISION))
        return nullptr;

    AiObjectContext* const context = botAI->GetAiObjectContext();
    Unit* const current = AI_VALUE(Unit*, "current target");
    Unit* picked = nullptr;
    ShadePick best;
    for (ObjectGuid const guid : AI_VALUE(GuidVector, "possible targets no los"))
    {
        Unit* const unit = botAI->GetUnit(guid);
        if (!unit || !TakesShade(unit->GetMapId(), unit->GetEntry(), unit->IsAlive(), false, false, true) ||
            !AttackersValue::IsPossibleTarget(unit, bot) || bot->IsWithinLOSInMap(unit) != inSight)
            continue;
        // The core makes the cursed player the summoner of the Shade.
        TempSummon const* const summon = unit->ToTempSummon();
        ShadePick const shade{true, summon && summon->GetSummonerGUID() == bot->GetGUID(), unit == current,
                              bot->GetDistance(unit)};
        if (!PicksShadeOver(shade, best))
            continue;
        best = shade;
        picked = unit;
    }
    return picked;
}

// The totem this damage dealer goes for: among those in sight, or among those out of sight.
Unit* PickTotem(PlayerbotAI* botAI, Player* bot, bool inSight)
{
    AiObjectContext* const context = botAI->GetAiObjectContext();
    Unit* const current = AI_VALUE(Unit*, "current target");
    Unit* picked = nullptr;
    TotemPick best;
    for (ObjectGuid const guid : AI_VALUE(GuidVector, "possible targets no los"))
    {
        Unit* const unit = botAI->GetUnit(guid);
        if (!unit || !LeavesTankFor(unit->GetMapId(), unit->GetEntry(), unit->IsAlive(), false, false) ||
            !AttackersValue::IsPossibleTarget(unit, bot) || bot->IsWithinLOSInMap(unit) != inSight)
            continue;
        TotemPick const totem{unit->GetEntry(), unit == current, bot->GetDistance(unit)};
        if (!PicksTotemOver(totem, best))
            continue;
        best = totem;
        picked = unit;
    }
    return picked;
}
}  // namespace

Unit* JindoTargetBeforeMark(PlayerbotAI* botAI, Player* bot)
{
    if (!IsZgDamageDealer(botAI, bot))
        return nullptr;

    Unit* picked = PickShade(botAI, bot, true);
    if (!picked)
        picked = PickTotem(botAI, bot, true);
    if (!picked || !JindoFights(bot))
        return nullptr;
    // Without a bot main tank a player leads: the skull comes before the totems (UnmarkedJindoTotem).
    return picked->GetEntry() == NPC_SHADE_OF_JINDO || HasLivingBotMainTank(bot) ? picked : nullptr;
}

Unit* UnmarkedJindoTotem(PlayerbotAI* botAI, Player* bot)
{
    if (!IsZgDamageDealer(botAI, bot))
        return nullptr;

    Unit* const totem = PickTotem(botAI, bot, true);
    return totem && JindoFights(bot) ? totem : nullptr;
}

SonsTurn HakkarSonsTurn(PlayerbotAI* botAI, Player* bot)
{
    if (!botAI || bot->GetMapId() != ZG_MAP_ID || !ZgCoaFixesOn() ||
        !sPlayerbotAIConfig.coaCombatZulGurubHakkarSonsEnable)
        return SonsTurn::AfterHeart;

    AiObjectContext* const context = botAI->GetAiObjectContext();
    uint32 sons = 0;
    Unit* son = nullptr;
    LoneSon state;
    for (ObjectGuid const guid : AI_VALUE(GuidVector, "possible targets no los"))
    {
        Unit* const unit = botAI->GetUnit(guid);
        if (!unit || !unit->IsAlive() || !unit->IsInCombat() ||
            unit->GetEntry() != static_cast<uint32>(ZulGurubNpcs::NPC_SON_OF_HAKKAR))
            continue;
        ++sons;
        son = unit;
        Unit* const victim = unit->GetVictim();
        Player* const player = victim ? victim->ToPlayer() : nullptr;
        state.endangers |= player && !PlayerbotAI::IsTank(player) && player->GetHealthPct() < SON_VICTIM_SAFE_PCT;
    }
    // The searches around the bot last, and only for a lone Son.
    if (sons != 1)
        return SonsTurn::AfterHeart;
    Creature* const hakkar = bot->FindNearestCreature(static_cast<uint32>(ZulGurubNpcs::NPC_HAKKAR),
                                                      sPlayerbotAIConfig.sightDistance);
    if (!hakkar || !hakkar->IsInCombat())
        return SonsTurn::AfterHeart;

    // The skull is the same for the whole raid. Without one each damage dealer finishes the Son it is on; a tank's
    // target says nothing, it holds the Son while the raid waits.
    Group* const group = bot->GetGroup();
    state.started = (group && group->GetTargetIcon(RtiTargetValue::skullIndex) == son->GetGUID()) ||
                    (!PlayerbotAI::IsTank(bot) && AI_VALUE(Unit*, "current target") == son);
    Unit* const tank = AI_VALUE(Unit*, "main tank");
    if (tank && tank->IsAlive() && tank->GetMapId() == bot->GetMapId())
        state.inReach = SonInReach(tank->GetExactDist(son), botAI->GetRange("heal"), state.started);
    bool const siphon = CoaHakkarSiphon(bot);
    return SonsTurnFor(sons, state, siphon, siphon && FindPoisonPool(bot, 60.0f));
}

Unit* UnmarkedHakkarAdd(PlayerbotAI* botAI, Player* bot)
{
    if (!IsZgDamageDealer(botAI, bot))
        return nullptr;

    AiObjectContext* const context = botAI->GetAiObjectContext();
    Unit* const current = AI_VALUE(Unit*, "current target");
    // As in ReachTargetAction::IsChaseLeashed for a damage dealer.
    Unit* const tank = sPlayerbotAIConfig.coaChaseLeash ? AI_VALUE(Unit*, "main tank") : nullptr;
    bool const leash = tank && tank != bot && tank->IsAlive() && tank->GetMapId() == bot->GetMapId();
    Unit* picked = nullptr;
    HakkarAddPick best;
    SonsTurn const turn = HakkarSonsTurn(botAI, bot);
    for (ObjectGuid const guid : AI_VALUE(GuidVector, "possible targets no los"))
    {
        Unit* const unit = botAI->GetUnit(guid);
        if (!unit)
            continue;
        bool const leashed = leash && tank->GetExactDist(unit) > botAI->GetRange("heal");
        int const rank = HakkarAddRank(unit->GetEntry(), unit->IsInCombat(), leashed, turn);
        if (!rank || !AttackersValue::IsValidTarget(unit, bot))
            continue;
        HakkarAddPick const add{rank, unit == current, bot->GetDistance(unit)};
        if (!PicksHakkarAddOver(add, best))
            continue;
        best = add;
        picked = unit;
    }
    if (!picked)
        return nullptr;
    Creature* const hakkar = bot->FindNearestCreature(static_cast<uint32>(ZulGurubNpcs::NPC_HAKKAR),
                                                      sPlayerbotAIConfig.sightDistance);
    return hakkar && hakkar->IsInCombat() ? picked : nullptr;
}

Unit* HiddenJindoTarget(PlayerbotAI* botAI, Player* bot)
{
    if (!IsZgDamageDealer(botAI, bot) || PickShade(botAI, bot, true))
        return nullptr;

    // Its Shade stands where it appeared, 15 to 30 yd from Jin'do, and only the cursed can kill it.
    Unit* target = PickShade(botAI, bot, false);
    if (!target)
    {
        target = PickTotem(botAI, bot, false);
        if (!target)
            return nullptr;
        Unit* const seen = PickTotem(botAI, bot, true);
        // A player main tank's skull may hold the raid on Jin'do: only a bot's raid walks to a totem out of sight.
        if (!WalksToTotem(target->GetEntry(), seen ? seen->GetEntry() : 0) || !HasLivingBotMainTank(bot))
            return nullptr;
    }
    if (!JindoFights(bot))
        return nullptr;

    JindoWalk& walk = botAI->GetAiObjectContext()->GetValue<JindoWalk&>("jindo walk")->RefGet();
    bool const rested = walk.resting;
    std::uint32_t const since = walk.since;
    bool const may = MayWalk(walk, getMSTime());
    if (may ? (walk.since != since || rested) : !rested)
        LOG_DEBUG("playerbots.coa", "[zg:{}] Jin'do: {} the walk to {} out of sight, {:.0f} yd away", bot->GetName(),
                  may ? "starts" : "gives up", target->GetEntry(), bot->GetDistance(target));
    return may ? target : nullptr;
}

uint32 JindoCurseMs(Player* bot)
{
    if (bot->GetMapId() != ZG_MAP_ID || !ZgCoaFixesOn())
        return 0;

    for (uint32 spellId = SPELL_DELUSIONS_DAMAGE_FIRST; spellId <= SPELL_DELUSIONS_DAMAGE_LAST; ++spellId)
        if (Aura const* const curse = bot->GetAura(spellId))
            return uint32(std::max(0, curse->GetMaxDuration() - curse->GetDuration()));
    return 0;
}

bool LacksPoisonousBlood(Player* bot)
{
    return !bot->HasAura(static_cast<uint32>(ZulGurubSpells::SPELL_POISONOUS_BLOOD)) &&
           !bot->HasAura(static_cast<uint32>(ZulGurubSpells::SPELL_POOL_OF_POISONED_BLOOD));
}

DynamicObject* FindPoisonPool(Player* bot, float range)
{
    std::list<WorldObject*> objs;
    Acore::AllWorldObjectsInRange check(bot, range);
    Acore::WorldObjectListSearcher<Acore::AllWorldObjectsInRange> searcher(bot, objs, check,
                                                                          GRID_MAP_TYPE_MASK_DYNAMICOBJECT);
    Cell::VisitObjects(bot, searcher, range);

    DynamicObject* best = nullptr;
    for (WorldObject* obj : objs)
    {
        DynamicObject* pool = obj->ToDynObject();
        if (!pool || !pool->IsInWorld())
            continue;
        uint32 const id = pool->GetSpellId();
        if (id != static_cast<uint32>(ZulGurubSpells::SPELL_POOL_OF_POISONED_BLOOD) && id != 24320)
            continue;
        if (!best || bot->GetExactDist2d(pool) < bot->GetExactDist2d(best))
            best = pool;
    }
    return best;
}
}  // namespace ZulGurubHelpers
