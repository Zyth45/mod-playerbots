/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_STATSCOLLECTOR_H
#define PLAYERBOTS_STATSCOLLECTOR_H

#include "ItemTemplate.h"
#include "SpellInfo.h"
#include "StatsType.h"

enum CollectorType : uint8
{
    MELEE_DMG = 1,
    MELEE_TANK = 2,
    RANGED = 4,
    SPELL_DMG = 8,
    SPELL_HEAL = 16,
    MELEE = MELEE_DMG | MELEE_TANK,
    SPELL = SPELL_DMG | SPELL_HEAL
};

class StatsCollector
{
public:
    StatsCollector(CollectorType type, int32 cls = -1);
    StatsCollector(StatsCollector& stats) = default;
    void Reset();
    // scalingLevel: the wearer's level, which gives level-scaled (heirloom) items their real values.
    void CollectItemStats(ItemTemplate const* proto, uint32 scalingLevel = 0);
    void CollectSpellStats(uint32 spellId, float multiplier = 1.0f, Milliseconds spellCooldown = -1ms);
    void CollectEnchantStats(SpellItemEnchantmentEntry const* enchant, uint32 default_enchant_amount = 0);
    bool CanBeTriggeredByType(SpellInfo const* spellInfo, uint32 procFlags, bool strict = true);
    bool CheckSpellValidation(uint32 spellFamilyName, flag96 spelFalimyFlags, bool strict = true);

public:
    float stats[STATS_TYPE_MAX];
    // A CoA spec whose weights take attack power although its collector type is a caster or a healer (Cultist
    // Heretic, the hybrids): attack power from an "Equip:" spell counts. With countsRangedAttackPower, a caster that
    // shoots (Starcaller Sentinel) also counts ranged attack power, from the item and from its spells.
    bool countsAttackPower = false;
    bool countsRangedAttackPower = false;

private:
    void CollectByItemStatType(uint32 itemStatType, int32 val);
    bool SpecialSpellFilter(uint32 spellId);
    bool SpecialEnchantFilter(uint32 enchantSpellId);

    void HandleApplyAura(SpellEffectInfo const& effectInfo, float multiplier, bool canNextTrigger,
                         Milliseconds triggerCooldown);
    float AverageValue(SpellEffectInfo const& effectInfo);

private:
    CollectorType type_;
    uint32 cls_;
};

#endif
