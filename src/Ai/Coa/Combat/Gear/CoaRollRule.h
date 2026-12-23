/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COA_ROLL_RULE_H
#define PLAYERBOTS_COA_ROLL_RULE_H

#include <string_view>

// The bots' manners at a loot roll (the user's rule), with no game types for the unit test.
//
// A bot that wants an item (an upgrade, or a raid token that gives one) only rolls Need when the realm allows it
// (AiPlayerbot.LootNeedRollLevel 2, "Bots need items"); at 1, the default, it rolls Greed; at 0, or on a unique item it
// already has, it passes. And it never rolls Need against a real player who rolled Need on the same item: it rolls
// Greed instead. A Greed is a Pass when greed rolls are off (AiPlayerbot.LootGreedRollLevel 0).
namespace CoaRollRule
{
    enum class Vote
    {
        Pass,
        Need,
        Greed
    };

    // A loot roll lasts 60 s; the wait always leaves the bot time to vote before it closes.
    inline constexpr unsigned ROLL_DURATION_MS = 60000;
    inline constexpr unsigned VOTE_MARGIN_MS = 10000;

    inline unsigned WaitCapMs(unsigned configuredMs)
    {
        return configuredMs < ROLL_DURATION_MS - VOTE_MARGIN_MS ? configuredMs : ROLL_DURATION_MS - VOTE_MARGIN_MS;
    }

    // Whether a bot that wants to roll Need holds its vote for now: only when the realm lets bots roll Need
    // (LootNeedRollLevel 2) and a real player who may roll on the item has not voted yet, for at most the wait. Every
    // other case votes at once, as before.
    inline bool HoldVote(Vote wanted, int needRollLevel, bool realPlayerStillToVote, unsigned waitedMs,
                         unsigned waitMs)
    {
        return wanted == Vote::Need && needRollLevel == 2 && realPlayerStillToVote && waitedMs < WaitCapMs(waitMs);
    }

    // Whether a weapon or a piece of armor is a Need. upgrade: its item usage says equip or replace; that usage goes by
    // the score alone where the slot is taken. badEquip: the usage of an item refused on its kind, for an empty slot:
    // so are rings, necks, trinkets and relics, whose subclass is no armor type. fits: of a kind the bot's class wears
    // (true for those). gains: it scores more than what is worn.
    inline bool GearNeed(bool upgrade, bool badEquip, bool fits, bool gains)
    {
        return fits && (upgrade || (badEquip && gains));
    }

    // Whether a passive that asks for these armor types (a bit for each, cloth 1 to plate 4) is for this type at the
    // heaviest: a spec that has it wears that type by choice, whatever its class may wear.
    // proficiency: the spell that lets a class wear a type (Cloth, Leather, Mail), known by all who wear a heavier one.
    inline bool AsksForLighter(unsigned typesMask, unsigned type, bool proficiency)
    {
        if (proficiency)
            return false;
        unsigned const armor = typesMask & 0x1E;
        return type >= 1 && type <= 4 && (armor & (1u << type)) && !(armor >> (type + 1));
    }

    // Whether a spec has a hand free for an item held in the off hand (no weapon, no shield). shape: the weapon shape
    // of CoaSpecStats, empty when unknown.
    inline bool HoldsInOffHand(std::string_view shape, bool caster)
    {
        return caster && shape != "twoHand" && shape != "dualWield" && shape != "shield" && shape != "ranged";
    }

    // Loot Need refined (AiPlayerbot.CoaCombat.LootNeedEpicOnly, LootNeedMinUpgradePct): whether a Need stays a Need.
    // The upgrade threshold only applies to gear (a weapon or a piece of armor), where the gain over the piece worn
    // is known; an empty slot is an upgrade of any size. Both settings off: every Need stays.
    inline bool KeepNeed(bool epicOrBetter, bool isGear, float upgradePct, bool emptySlot, bool epicOnly,
                         float minUpgradePct)
    {
        if (epicOnly && !epicOrBetter)
            return false;
        if (minUpgradePct > 0.0f && isGear && !emptySlot && upgradePct < minUpgradePct)
            return false;
        return true;
    }

    // 3.1.8 (AiPlayerbot.CoaSelfFound.Rolls, the user's go of 20/11): a self-found bot lives on what it loots, so it
    // rolls as at "Bots need items" with greed rolls on, whatever the realm's keys: Need on an upgrade (after the real
    // players' votes, HoldVote), Greed otherwise. Every other bot keeps the realm's keys.
    inline int NeedLevelFor(int configured, bool selfFound, bool selfFoundRolls)
    {
        return selfFound && selfFoundRolls ? 2 : configured;
    }
    inline bool GreedFor(bool configured, bool selfFound, bool selfFoundRolls)
    {
        return (selfFound && selfFoundRolls) || configured;
    }

    inline char const* VoteName(Vote v) { return v == Vote::Need ? "need" : v == Vote::Greed ? "greed" : "pass"; }

    inline Vote Polite(Vote wanted, int needRollLevel, bool uniqueAlreadyOwned, bool realPlayerRolledNeed,
                       bool greedAllowed)
    {
        if (wanted == Vote::Need)
        {
            if (needRollLevel == 0 || uniqueAlreadyOwned)
                return Vote::Pass;
            if (needRollLevel == 1 || realPlayerRolledNeed)
                wanted = Vote::Greed;
            else
                return Vote::Need;
        }
        if (wanted == Vote::Greed && !greedAllowed)
            return Vote::Pass;
        return wanted;
    }
}

#endif
