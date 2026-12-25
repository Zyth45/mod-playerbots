/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "ZGHelpers.h"
#include "AttackersValue.h"
#include "Player.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "CellImpl.h"
#include "DynamicObject.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"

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
    return target && target->GetMapId() == ZG_MAP_ID && ZgCoaFixesOn() &&
           LeavesTankFor(target->GetMapId(), target->GetEntry(), target->IsAlive(), PlayerbotAI::IsHeal(bot),
                         PlayerbotAI::IsTank(bot));
}

Unit* UnmarkedJindoTotem(PlayerbotAI* botAI, Player* bot)
{
    // The map first: this is asked at each choice of target.
    if (!botAI || bot->GetMapId() != ZG_MAP_ID || !ZgCoaFixesOn() || PlayerbotAI::IsHeal(bot) ||
        PlayerbotAI::IsTank(bot))
        return nullptr;

    AiObjectContext* const context = botAI->GetAiObjectContext();
    Unit* const current = AI_VALUE(Unit*, "current target");
    Unit* picked = nullptr;
    TotemPick best;
    for (ObjectGuid const guid : AI_VALUE(GuidVector, "possible targets no los"))
    {
        Unit* const unit = botAI->GetUnit(guid);
        if (!GoesForJindoTotem(bot, unit) || !AttackersValue::IsValidTarget(unit, bot))
            continue;
        TotemPick const totem{unit->GetEntry(), unit == current, bot->GetDistance(unit)};
        if (!PicksTotemOver(totem, best))
            continue;
        best = totem;
        picked = unit;
    }
    if (!picked)
        return nullptr;

    // A bot main tank marks them, and the whole raid follows the mark.
    if (Group* const group = bot->GetGroup())
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            if (Player* const member = ref->GetSource())
                if (member->IsAlive() && member->GetMapId() == ZG_MAP_ID && GET_PLAYERBOT_AI(member) &&
                    PlayerbotAI::IsMainTank(member))
                    return nullptr;

    Creature* const jindo = bot->FindNearestCreature(NPC_JINDO_THE_HEXXER, sPlayerbotAIConfig.sightDistance);
    return jindo && jindo->IsInCombat() ? picked : nullptr;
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
