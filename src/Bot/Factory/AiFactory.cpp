/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "AiFactory.h"
#include "CoaSpecLookup.h"

#include <string_view>
#include "CoaSpecialization.h"
#include "CoaWildcard.h"
#include "CoaReborn.h"
#include "BattlegroundMgr.h"
#include "CoaSeasonalBg.h"
#include "DKAiObjectContext.h"
#include "DruidAiObjectContext.h"
#include "Engine.h"
#include "Group.h"
#include "HunterAiObjectContext.h"
#include "Item.h"
#include "MageAiObjectContext.h"
#include "PaladinAiObjectContext.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "PriestAiObjectContext.h"
#include "RogueAiObjectContext.h"
#include "ShamanAiObjectContext.h"
#include "SharedDefines.h"
#include "SpellInfo.h"
#include "CoaAiObjectContext.h"
#include "CoaMissionMgr.h"
#include "SpellMgr.h"
#include "WarlockAiObjectContext.h"
#include "WarriorAiObjectContext.h"
#include "AscensionSpecialization.h"

namespace
{
constexpr uint32 SPELL_FROSTFIRE_BOLT = 44614;
constexpr uint32 SPELL_ICE_SHARDS = 15047;
constexpr uint32 SPELL_WHIRLWIND = 1680;
constexpr uint32 SPELL_CAT_FORM = 768;
constexpr uint32 SPELL_DRUID_THICK_HIDE = 16931;
}

AiObjectContext* AiFactory::createAiObjectContext(Player* player, PlayerbotAI* botAI)
{
    switch (player->getClass())
    {
        case CLASS_PRIEST:
            return new PriestAiObjectContext(botAI);
        case CLASS_MAGE:
            return new MageAiObjectContext(botAI);
        case CLASS_WARLOCK:
            return new WarlockAiObjectContext(botAI);
        case CLASS_WARRIOR:
            return new WarriorAiObjectContext(botAI);
        case CLASS_SHAMAN:
            return new ShamanAiObjectContext(botAI);
        case CLASS_PALADIN:
            return new PaladinAiObjectContext(botAI);
        case CLASS_DRUID:
            return new DruidAiObjectContext(botAI);
        case CLASS_HUNTER:
            return new HunterAiObjectContext(botAI);
        case CLASS_ROGUE:
            return new RogueAiObjectContext(botAI);
        case CLASS_DEATH_KNIGHT:
            return new DKAiObjectContext(botAI);
    }

    // Conquest of Azeroth custom classes (12 and above) have no hand written context.
    // Without this they fall through to the plain context, which has no combat rotation:
    // the bot follows and quests but never fights.
    if (IsCoaBot(player))
        return new CoaAiObjectContext(botAI);

    return new AiObjectContext(botAI);
}

uint8 AiFactory::GetPlayerSpecTab(Player* bot)
{
    // A Warcraft Reborn character has no stock talents: its tree is the one its build was taken from.
    if (IsRebornBot(bot))
        return GetWcrSpec(bot);

    std::map<uint8, uint32> tabs = GetPlayerSpecTabs(bot);

    if (bot->GetLevel() >= 10 && ((tabs[0] + tabs[1] + tabs[2]) > 0))
    {
        int8 tab = -1;
        uint32 max = 0;
        for (uint32 i = 0; i < uint32(3); i++)
        {
            if (tab == -1 || max < tabs[i])
            {
                tab = i;
                max = tabs[i];
            }
        }
        return tab;
    }
    else
    {
        uint8 tab = 0;

        switch (bot->getClass())
        {
            case CLASS_MAGE:
                tab = MAGE_TAB_FROST;
                break;
            case CLASS_PALADIN:
                tab = PALADIN_TAB_RETRIBUTION;
                break;
            case CLASS_PRIEST:
                tab = PRIEST_TAB_HOLY;
                break;
            case CLASS_WARLOCK:
                tab = WARLOCK_TAB_DEMONOLOGY;
                break;
        }

        return tab;
    }
}

std::map<uint8, uint32> AiFactory::GetPlayerSpecTabs(Player* bot)
{
    std::map<uint8, uint32> tabs = {{0, 0}, {0, 0}, {0, 0}};
    PlayerTalentMap const& talentMap = bot->GetTalentMap();
    for (PlayerTalentMap::const_iterator i = talentMap.begin(); i != talentMap.end(); ++i)
    {
        uint32 spellId = i->first;
        if ((bot->GetActiveSpecMask() & i->second->specMask) == 0)
        {
            continue;
        }
        TalentSpellPos const* talentPos = GetTalentSpellPos(spellId);
        if (!talentPos)
            continue;
        TalentEntry const* talentInfo = sTalentStore.LookupEntry(talentPos->talent_id);
        if (!talentInfo)
            continue;

        uint32 const* talentTabIds = GetTalentTabPages(bot->getClass());

        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
        int rank = spellInfo ? spellInfo->GetRank() : 1;
        if (talentInfo->TalentTab == talentTabIds[0])
            tabs[0] += rank;
        if (talentInfo->TalentTab == talentTabIds[1])
            tabs[1] += rank;
        if (talentInfo->TalentTab == talentTabIds[2])
            tabs[2] += rank;
    }
    return tabs;
}

BotRoles AiFactory::GetPlayerRoles(Player* player)
{
    BotRoles role = BOT_ROLE_NONE;
    uint8 tab = GetPlayerSpecTab(player);

    switch (player->getClass())
    {
        case CLASS_PRIEST:
            if (tab == PRIEST_TAB_SHADOW)
                role = BOT_ROLE_DPS;
            else
                role = BOT_ROLE_HEALER;
            break;
        case CLASS_SHAMAN:
            if (tab == SHAMAN_TAB_RESTORATION)
                role = BOT_ROLE_HEALER;
            else
                role = BOT_ROLE_DPS;
            break;
        case CLASS_WARRIOR:
            if (tab == WARRIOR_TAB_PROTECTION)
                role = BOT_ROLE_TANK;
            else
                role = BOT_ROLE_DPS;
            break;
        case CLASS_PALADIN:
            if (tab == PALADIN_TAB_HOLY)
                role = BOT_ROLE_HEALER;
            else if (tab == PALADIN_TAB_PROTECTION)
                role = BOT_ROLE_TANK;
            else if (tab == PALADIN_TAB_RETRIBUTION)
                role = BOT_ROLE_DPS;
            break;
        case CLASS_DRUID:
            if (tab == DRUID_TAB_BALANCE)
                role = BOT_ROLE_DPS;
            else if (tab == DRUID_TAB_FERAL)
                role = (BotRoles)(BOT_ROLE_TANK | BOT_ROLE_DPS);
            else if (tab == DRUID_TAB_RESTORATION)
                role = BOT_ROLE_HEALER;
            break;
        default:
            role = BOT_ROLE_DPS;
            break;
    }

    return role;
}

std::string AiFactory::GetPlayerSpecName(Player* player)
{
    std::string specName;
    int tab = GetPlayerSpecTab(player);
    switch (player->getClass())
    {
        case CLASS_PRIEST:
            if (tab == PRIEST_TAB_SHADOW)
                specName = "shadow";
            else if (tab == PRIEST_TAB_HOLY)
                specName = "holy";
            else
                specName = "disc";
            break;
        case CLASS_SHAMAN:
            if (tab == SHAMAN_TAB_RESTORATION)
                specName = "resto";
            else if (tab == SHAMAN_TAB_ENHANCEMENT)
                specName = "enhance";
            else
                specName = "elem";
            break;
        case CLASS_WARRIOR:
            if (tab == WARRIOR_TAB_PROTECTION)
                specName = "prot";
            else if (tab == WARRIOR_TAB_FURY)
                specName = "fury";
            else
                specName = "arms";
            break;
        case CLASS_PALADIN:
            if (tab == PALADIN_TAB_HOLY)
                specName = "holy";
            else if (tab == PALADIN_TAB_PROTECTION)
                specName = "prot";
            else if (tab == PALADIN_TAB_RETRIBUTION)
                specName = "retrib";
            break;
        case CLASS_DRUID:
            if (tab == DRUID_TAB_BALANCE)
                specName = "balance";
            else if (tab == DRUID_TAB_FERAL)
                specName = "feraldps";
            else if (tab == DRUID_TAB_RESTORATION)
                specName = "resto";
            break;
        case CLASS_ROGUE:
            if (tab == ROGUE_TAB_ASSASSINATION)
                specName = "assas";
            else if (tab == ROGUE_TAB_COMBAT)
                specName = "combat";
            else if (tab == ROGUE_TAB_SUBTLETY)
                specName = "subtle";
            break;
        case CLASS_HUNTER:
            if (tab == HUNTER_TAB_BEAST_MASTERY)
                specName = "beast";
            else if (tab == HUNTER_TAB_MARKSMANSHIP)
                specName = "marks";
            else if (tab == HUNTER_TAB_SURVIVAL)
                specName = "surv";
            break;
        case CLASS_DEATH_KNIGHT:
            if (tab == DEATH_KNIGHT_TAB_BLOOD)
                specName = "blooddps";
            else if (tab == DEATH_KNIGHT_TAB_FROST)
                specName = "frostdps";
            else if (tab == DEATH_KNIGHT_TAB_UNHOLY)
                specName = "unholydps";
            break;
        case CLASS_MAGE:
            if (tab == MAGE_TAB_ARCANE)
                specName = "arcane";
            else if (tab == MAGE_TAB_FIRE)
                specName = "fire";
            else if (tab == MAGE_TAB_FROST)
                specName = "frost";
            break;
        case CLASS_WARLOCK:
            if (tab == WARLOCK_TAB_AFFLICTION)
                specName = "afflic";
            else if (tab == WARLOCK_TAB_DEMONOLOGY)
                specName = "demo";
            else if (tab == WARLOCK_TAB_DESTRUCTION)
                specName = "destro";
            break;
        default:
            break;
    }

    return specName;
}

void AiFactory::AddDefaultCombatStrategies(Player* player, PlayerbotAI* const facade, Engine* engine)
{
    EnsureWcrBuild(player);
    uint8 tab = GetPlayerSpecTab(player);
    bool const reborn = IsRebornBot(player);

    if (!player->InBattleground())
    {
        engine->addStrategiesNoInit("racials", "chat", "default", "cast time", "potions", "duel", "boost", nullptr);
        // Threat lead and assist on the tank's fight, which came from Dungeon Clear (CoaGardesMenaceStrategy).
        engine->addStrategy("coa gardes menace", false);
        // Regroup, room boss, Lyceum, Iron Hall, ground hazards and target exclusion guards (Dungeon Clear
        // session's port).
        engine->addStrategiesNoInit("coa gardes combat", "coa ground hazards", "coa target exclusion", nullptr);
        // CoA Combat guards (src/Ai/Coa/Combat).
        engine->addStrategy("coa combat escape leap", false);
        // "coa combat stuck combat" stays off, as in 3.6.1: freeing from the combat engine too took bots out of fights
        // whose enemy was still alive (Scholomance). Its non-combat half runs (AddDefaultNonCombatStrategies).
        engine->addStrategy("coa combat telegraph", false);
        // Only with their option on (restart): with it off, nothing of them runs.
        if (sPlayerbotAIConfig.coaCombatFightCuesEnable)
            engine->addStrategy("coa combat fight cues", false);
        if (sPlayerbotAIConfig.coaCombatGreenchEnable)
            engine->addStrategy("coa combat greench", false);
        engine->addStrategy("coa combat pursuit stop", false);
        // Only with its option on (restart): with it off, no bot evaluates its triggers.
        if (sPlayerbotAIConfig.coaCombatCallOfTheGraveEnable)
            engine->addStrategy("coa combat call of the grave", false);
        // Group bursts kept for bosses in a group: a shaman's Bloodlust and Heroism, a CoA class burst (CoaBossLust).
        engine->addStrategy("coa combat boss lust", false);
    }

    // CoA: a grouped bot steps out of ground effects too, not only one a real player leads: in headless dungeon runs
    // (11/12/10) two bots stood in Ramstein's Venom Belch down to 19-24 % health.
    if (sPlayerbotAIConfig.autoAvoidAoe && (facade->HasGameClientMaster() || player->GetGroup()))
        engine->addStrategy("avoid aoe", false);

    engine->addStrategy("formation", false);

    switch (player->getClass())
    {
        case CLASS_PRIEST:
            if (tab == PRIEST_TAB_SHADOW)
                engine->addStrategiesNoInit("dps", "shadow debuff", "shadow aoe", nullptr);
            else if (tab == PRIEST_TAB_DISCIPLINE)
                engine->addStrategy("heal", false);
            else // if (tab == PRIEST_TAB_HOLY)
                engine->addStrategy("holy heal", false);

            engine->addStrategiesNoInit("dps assist", "cure", nullptr);
            break;
        case CLASS_MAGE:
            if (tab == MAGE_TAB_ARCANE)
                engine->addStrategiesNoInit("arcane", "bdps", nullptr);
            else if (tab == MAGE_TAB_FIRE)
            {
                if (KnowsSpellOrTwin(player, SPELL_FROSTFIRE_BOLT) && HasAuraOrTwin(player, SPELL_ICE_SHARDS))
                    engine->addStrategiesNoInit("frostfire", "bdps", nullptr);
                else
                    engine->addStrategiesNoInit("fire", "bdps", nullptr);
            }
            else // if (tab == MAGE_TAB_FROST)
                engine->addStrategiesNoInit("frost", "bmana", nullptr);

            engine->addStrategiesNoInit("dps", "dps assist", "cure", "cc", "aoe", nullptr);
            break;
        case CLASS_WARRIOR:
            if (tab == WARRIOR_TAB_PROTECTION)
                engine->addStrategiesNoInit("tank", "tank assist", "pull", "pull back", "aoe", nullptr);
            else if (tab == WARRIOR_TAB_ARMS || !KnowsSpellOrTwin(player, SPELL_WHIRLWIND))
                engine->addStrategiesNoInit("arms", "aoe", "dps assist", nullptr);
            else // if (tab == WARRIOR_TAB_FURY)
                engine->addStrategiesNoInit("fury", "aoe", "dps assist", nullptr);
            break;
        case CLASS_SHAMAN:
            if (tab == SHAMAN_TAB_ELEMENTAL)
                engine->addStrategiesNoInit("ele", "stoneskin", "wrath", "mana spring", "wrath of air", nullptr);
            else if (tab == SHAMAN_TAB_RESTORATION)
                engine->addStrategiesNoInit("resto", "stoneskin", "flametongue", "mana spring", "wrath of air", nullptr);
            else // if (tab == SHAMAN_TAB_ENHANCEMENT)
                engine->addStrategiesNoInit("enh", "strength of earth", "magma", "healing stream", "windfury", nullptr);

            engine->addStrategiesNoInit("dps assist", "cure", "aoe", nullptr);
            break;
        case CLASS_PALADIN:
            if (tab == PALADIN_TAB_PROTECTION)
                engine->addStrategiesNoInit("tank", "tank assist", "pull", "pull back", "bthreat", "barmor", "cure", nullptr);
            else if (tab == PALADIN_TAB_HOLY)
                engine->addStrategiesNoInit("heal", "dps assist", "cure", "bcast", nullptr);
            else // if (tab == PALADIN_TAB_RETRIBUTION)
                engine->addStrategiesNoInit("dps", "dps assist", "cure", "baoe", nullptr);
            break;
        case CLASS_DRUID:
            if (tab == DRUID_TAB_BALANCE)
            {
                engine->addStrategiesNoInit("balance", "cure", "aoe", "cc", "dps assist", nullptr);
            }
            else if (tab == DRUID_TAB_RESTORATION)
                engine->addStrategiesNoInit("resto", "cure", "dps assist", "tranquility", nullptr);
            else
            {
                if (reborn ? GetWcrRole(player) != CoaRole::Tank
                           : player->HasSpell(SPELL_CAT_FORM) && !player->HasAura(SPELL_DRUID_THICK_HIDE))
                    engine->addStrategiesNoInit("cat", "aoe", "cc", "dps assist", "feral charge", nullptr);
                else
                    engine->addStrategiesNoInit("bear", "tank assist", "pull", "pull back", "feral charge", nullptr);
            }
            break;
        case CLASS_HUNTER:
            if (tab == HUNTER_TAB_BEAST_MASTERY)
                engine->addStrategy("bm", false);
            else if (tab == HUNTER_TAB_MARKSMANSHIP)
                engine->addStrategy("mm", false);
            else // if (tab == HUNTER_TAB_SURVIVAL)
                engine->addStrategy("surv", false);

            engine->addStrategiesNoInit("cc", "dps assist", "aoe", "bdps", nullptr);
            break;
        case CLASS_ROGUE:
            if (tab == ROGUE_TAB_ASSASSINATION || tab == ROGUE_TAB_SUBTLETY)
                engine->addStrategiesNoInit("melee", "dps assist", "aoe", nullptr);
            else // if (tab == ROGUE_TAB_COMBAT)
                engine->addStrategiesNoInit("dps", "dps assist", "aoe", nullptr);
            break;
        case CLASS_WARLOCK:
            if (tab == WARLOCK_TAB_AFFLICTION)
                engine->addStrategiesNoInit("affli", "curse of agony", nullptr);
            else if (tab == WARLOCK_TAB_DEMONOLOGY)
                engine->addStrategiesNoInit("demo", "curse of agony", "meta melee", nullptr);
            else // if (tab == WARLOCK_TAB_DESTRUCTION)
                engine->addStrategiesNoInit("destro", "curse of elements", nullptr);

            engine->addStrategiesNoInit("cc", "dps assist", "aoe", nullptr);
            break;
        case CLASS_DEATH_KNIGHT:
            // A Reborn Blood Death Knight whose tree is barred as a tank (AiPlayerbot.CoaWcrNoTankClasses, a
            // player's own one) fights as Frost: no Blood tank rotation, Frost Presence, taunt nor pull.
            if (tab == DEATH_KNIGHT_TAB_BLOOD && (!reborn || GetWcrRole(player) == CoaRole::Tank))
                engine->addStrategiesNoInit("blood", "tank assist", "pull", "pull back", nullptr);
            else if (tab == DEATH_KNIGHT_TAB_FROST || tab == DEATH_KNIGHT_TAB_BLOOD)
                engine->addStrategiesNoInit("frost", "frost aoe", "dps assist", nullptr);
            else // if (tab == DEATH_KNIGHT_TAB_UNHOLY)
                engine->addStrategiesNoInit("unholy", "unholy aoe", "dps assist", nullptr);
            break;
    }

    // Conquest of Azeroth custom classes never appear in the switch above, so they
    // would enter combat with no rotation strategy at all. "coa" chooses spells at
    // runtime from what the bot actually knows; see CoaAiObjectContext.
    if (IsCoaBot(player))
    {
        // A Wildcard Hero rolls what it has earned and takes the stat path its build suits.
        DraftWildcardBuild(player);
        // Random bots take a specialization from level 10; its role picks the rotation.
        EnsureCoaSpecialization(player);
        // Catch up on points earned before bots spent talents (or while this build was not live).
        // Capped by AiPlayerbot.CoaLive.TalentsPerUpdate (0: all now, as before); the rest on its next updates.
        ApplyCoaTalents(player, CoaTalentsPerUpdate());
        switch (GetCoaRole(player))
        {
            case CoaRole::Tank:
                engine->addStrategiesNoInit("coa tank", "tank assist", nullptr);
                break;
            case CoaRole::Heal:
                engine->addStrategiesNoInit("coa heal", "dps assist", nullptr);
                // A melee healer heals by hitting: on the tank's target, with the plain swing.
                if (IsCoaMeleeHealer(player))
                    engine->addStrategiesNoInit("close", "coa basic attack", nullptr);
                break;
            default:
                engine->addStrategiesNoInit(GetCoaStyle(player) == CoaStyle::Melee ? "coa" : "coa ranged",
                                            "dps assist", nullptr);
                break;
        }

        // On top of the runtime classifier above: the authored rotation for
        // this specialization, from playerbots_custom_strategy. The classifier
        // keeps what it alone can do - interrupts, defensive cooldowns, and a
        // fallback attack for any spec that has no rotation row.
        //
        // The rows are generated from mod-playerbots-coa out of
        // ascensionsidekick's spec guides; without the Ai/Coa triggers and
        // actions the engine rejects every one of them.
        //
        // Off by default: the classifier on its own already plays every CoA
        // class, and the authored rotations are only confirmed in play up to
        // level 40. Switching them off leaves the classifier untouched.
        CoaSpecStrategy const* coa =
            sPlayerbotAIConfig.coaSpecRotations ? GetCoaSpecStrategyFor(player) : nullptr;
        if (coa)
        {
            engine->addStrategy(IsCoaMeleeHealer(player) ? "close" : coa->position, false);
            engine->addStrategy(coa->combat, false);

            // The plain swing. Every class strategy brings its own
            // NextAction("melee", ACTION_DEFAULT); `close` does not.
            if (std::string_view(coa->position) == "close" || IsCoaMeleeHealer(player))
                engine->addStrategy("coa basic attack", false);
        }

        if (sPlayerbotAIConfig.coaBossKnowledge)
            engine->addStrategy("coa boss dodge", false);

        // Arenas, duels and battlegrounds; its actions do nothing anywhere else (CoaPvpTactics.cpp).
        engine->addStrategy("coa pvp", false);
    }

    if (PlayerbotAI::IsTank(player, true))
        engine->addStrategy("tank face", false);

    if (PlayerbotAI::IsMelee(player, true) && PlayerbotAI::IsDps(player, true))
        engine->addStrategy("behind", false);

    if (PlayerbotAI::IsHeal(player, true))
    {
        // Healer placement and heal target guards that came from Dungeon Clear (CoaGardesSoins), for every healer
        // outside battlegrounds and arenas (the guards themselves act in dungeons and raids only).
        if (!player->InBattleground())
            engine->addStrategy("coa gardes soins", false);
        if (sPlayerbotAIConfig.autoSaveMana)
            engine->addStrategy("save mana", false);
        if (!sPlayerbotAIConfig.IsRestrictedHealerDPSMap(player->GetMapId()))
            engine->addStrategy("healer dps", false);
    }

    if (IsSelfBot(player) || sRandomPlayerbotMgr.IsRandomBot(player))
    {
        if (!player->GetGroup())
        {
            // change for heal spec
            engine->addStrategy("boost", false);
            engine->addStrategy("dps assist", false);
            engine->removeStrategy("threat", false);

            switch (player->getClass())
            {
                case CLASS_PRIEST:
                {
                    if (tab != PRIEST_TAB_SHADOW)
                        engine->addStrategiesNoInit("holy dps", "shadow debuff", "shadow aoe", nullptr);
                    break;
                }
                case CLASS_DRUID:
                {
                    if (tab == DRUID_TAB_RESTORATION)
                    {
                        engine->addStrategiesNoInit("aoe", nullptr);
                    }
                    break;
                }
                case CLASS_SHAMAN:
                {
                    if (tab == SHAMAN_TAB_RESTORATION)
                        engine->addStrategiesNoInit("caster", "caster aoe", nullptr);
                    break;
                }
                case CLASS_PALADIN:
                {
                    if (tab == PALADIN_TAB_HOLY)
                        engine->addStrategiesNoInit("dps", "dps assist", "baoe", nullptr);
                    break;
                }
                default:
                    break;
            }
        }
    }
    if (sRandomPlayerbotMgr.IsRandomBot(player))
        engine->ChangeStrategy(sPlayerbotAIConfig.randomBotCombatStrategies);
    else
        engine->ChangeStrategy(sPlayerbotAIConfig.combatStrategies);

    // Battleground switch
    if (player->InBattleground() && player->GetBattleground())
    {
        BattlegroundTypeId bgType = player->GetBattlegroundTypeId();
        if (bgType == BATTLEGROUND_RB)
            bgType = player->GetBattleground()->GetBgTypeID(true);
        bgType = CoaBaseBgType(bgType);

        if (bgType == BATTLEGROUND_WS)
            engine->addStrategy("warsong", false);

        if (bgType == BATTLEGROUND_AB)
            engine->addStrategy("arathi", false);

        if (bgType == BATTLEGROUND_AV)
            engine->addStrategy("alterac", false);

        if (bgType == BATTLEGROUND_EY)
            engine->addStrategy("eye", false);

        if (bgType == BATTLEGROUND_IC)
            engine->addStrategy("isle", false);

        if (player->InArena())
        {
            engine->addStrategy("arena", false);
            engine->addStrategiesNoInit("boost", "racials", "chat", "default", "aoe", "cast time", "dps assist", nullptr);
        }
        else
            engine->addStrategiesNoInit("boost", "racials", "chat", "default", "aoe", "potions", "cast time", "dps assist", nullptr);

        engine->removeStrategy("custom::say", false);
        engine->removeStrategy("flee", false);
        engine->removeStrategy("threat", false);
        engine->addStrategy("boost", false);
    }
}

Engine* AiFactory::createCombatEngine(Player* player, PlayerbotAI* const facade, AiObjectContext* aiObjectContext)
{
    Engine* engine = new Engine(facade, aiObjectContext);
    AddDefaultCombatStrategies(player, facade, engine);
    engine->Init();
    return engine;
}

void AiFactory::AddDefaultNonCombatStrategies(Player* player, PlayerbotAI* const facade, Engine* nonCombatEngine)
{
    uint8 tab = GetPlayerSpecTab(player);

    // CoA: out of a fight too: two bots died eating and resurrecting in Nightbane's Charred Earth after the kill
    // (player report, Karazhan 20/10), others ate in lava (player report, 21/10).
    if (sPlayerbotAIConfig.autoAvoidAoe && (facade->HasGameClientMaster() || player->GetGroup()))
        nonCombatEngine->addStrategy("avoid aoe", false);

    switch (player->getClass())
    {
        case CLASS_PRIEST:
            nonCombatEngine->addStrategiesNoInit("dps assist", "cure", "rshadow", nullptr);
            break;
        case CLASS_PALADIN:
            if (tab == PALADIN_TAB_PROTECTION)
            {
                nonCombatEngine->addStrategiesNoInit("bthreat", "tank assist", "pull", "barmor", nullptr);
                if (player->GetLevel() >= 20)
                    nonCombatEngine->addStrategy("bsanc", false);
                else
                    nonCombatEngine->addStrategy("bmight", false);
            }
            else if (tab == PALADIN_TAB_HOLY)
                nonCombatEngine->addStrategiesNoInit("dps assist", "bwisdom", "bcast", nullptr);
            else
                nonCombatEngine->addStrategiesNoInit("dps assist", "bmight", "baoe", nullptr);

            nonCombatEngine->addStrategiesNoInit("cure", nullptr);
            break;
        case CLASS_HUNTER:
            nonCombatEngine->addStrategiesNoInit("bdps", "dps assist", "pet", nullptr);
            break;
        case CLASS_SHAMAN:
            nonCombatEngine->addStrategiesNoInit("dps assist", "cure", nullptr);
            break;
        case CLASS_MAGE:
            if (tab == MAGE_TAB_ARCANE || tab == MAGE_TAB_FIRE)
                nonCombatEngine->addStrategy("bdps", false);
            else
                nonCombatEngine->addStrategy("bmana", false);

            nonCombatEngine->addStrategiesNoInit("dps assist", "cure", nullptr);
            break;
        case CLASS_DRUID:
            if (tab == DRUID_TAB_FERAL)
            {
                if (IsRebornBot(player) ? GetWcrRole(player) != CoaRole::Tank
                                        : player->GetLevel() >= 20 && !player->HasAura(SPELL_DRUID_THICK_HIDE))
                    nonCombatEngine->addStrategy("dps assist", false);
                else
                    nonCombatEngine->addStrategiesNoInit("tank assist", "pull", nullptr);
            }
            else
                nonCombatEngine->addStrategiesNoInit("dps assist", "cure", nullptr);
            break;
        case CLASS_WARRIOR:
            if (tab == WARRIOR_TAB_PROTECTION)
                nonCombatEngine->addStrategiesNoInit("tank assist", "pull", nullptr);
            else
                nonCombatEngine->addStrategy("dps assist", false);
            break;
        case CLASS_WARLOCK:
            if (tab == WARLOCK_TAB_AFFLICTION)
                nonCombatEngine->addStrategiesNoInit("felhunter", "spellstone", nullptr);
            else if (tab == WARLOCK_TAB_DEMONOLOGY)
                nonCombatEngine->addStrategiesNoInit("felguard", "spellstone", nullptr);
            else if (tab == WARLOCK_TAB_DESTRUCTION)
                nonCombatEngine->addStrategiesNoInit("imp", "firestone", nullptr);

            nonCombatEngine->addStrategiesNoInit("dps assist", "ss self", nullptr);
            break;
        case CLASS_DEATH_KNIGHT:
            if (tab == DEATH_KNIGHT_TAB_BLOOD && (!IsRebornBot(player) || GetWcrRole(player) == CoaRole::Tank))
                nonCombatEngine->addStrategiesNoInit("tank assist", "pull", nullptr);
            else
                nonCombatEngine->addStrategy("dps assist", false);
            break;
        default:
            // Conquest of Azeroth classes: party buffs, and tanks take the lead like the vanilla tanks.
            if (IsCoaBot(player))
            {
                nonCombatEngine->addStrategiesNoInit(GetCoaRole(player) == CoaRole::Tank ? "tank assist" : "dps assist",
                                                     "coa buff", "coa pvp", nullptr);
                // Pulls on its own once the group of a real player is ready ("nc -coa auto pull" stops it).
                if (GetCoaRole(player) == CoaRole::Tank)
                    nonCombatEngine->addStrategy("coa auto pull", false);
            }
            else
                nonCombatEngine->addStrategy("dps assist", false);
            break;
    }

    if (!player->InBattleground())
    {
        nonCombatEngine->addStrategiesNoInit("nc", "food", "chat", "follow", "default", "force rebuff", "quest", "loot",
                                            "gather", "duel", "pvp", "buff", "mount", "emote", nullptr);
        nonCombatEngine->addStrategy("coa gardes menace nc", false);
        nonCombatEngine->addStrategiesNoInit("coa gardes noncombat", "coa ground hazards", nullptr);
        // CoA Combat guards (src/Ai/Coa/Combat).
        nonCombatEngine->addStrategy("coa combat escape leap nc", false);
        nonCombatEngine->addStrategy("coa combat stuck combat nc", false);
        if (sPlayerbotAIConfig.coaCombatGreenchEnable)
            nonCombatEngine->addStrategy("coa combat greench", false);
        if (sPlayerbotAIConfig.coaCombatWorldBossShrinesEnable)
            nonCombatEngine->addStrategy("coa combat shrines", false);
    }

    if (sPlayerbotAIConfig.autoSaveMana && PlayerbotAI::IsHeal(player, true))
        nonCombatEngine->addStrategy("save mana", false);
    if (PlayerbotAI::IsHeal(player, true) && !player->InBattleground())
        nonCombatEngine->addStrategy("coa gardes soins", false);

    if ((sRandomPlayerbotMgr.IsRandomBot(player)) && !player->InBattleground())
    {
        Player* master = facade->GetMaster();

        // let 25% of free bots start duels.
        if (!urand(0, 3))
            nonCombatEngine->addStrategy("start duel", false);

        if (sPlayerbotAIConfig.randomBotJoinLfg)
            nonCombatEngine->addStrategy("lfg", false);

        if (!player->GetGroup() || player->GetGroup()->GetLeaderGUID() == player->GetGUID())
        {
            // let 25% of random not grouped (or grp leader) bots help other players
            // if (!urand(0, 3))
            //     nonCombatEngine->addStrategy("attack tagged");

            // nonCombatEngine->addStrategy("pvp", false);
            // nonCombatEngine->addStrategy("collision");
            // nonCombatEngine->addStrategy("group");
            // nonCombatEngine->addStrategy("guild");
            nonCombatEngine->addStrategy("grind", false);

            if (sPlayerbotAIConfig.enableNewRpgStrategy)
                nonCombatEngine->addStrategy("new rpg", false);
            else if (sPlayerbotAIConfig.autoDoQuests)
            {
                // nonCombatEngine->addStrategy("travel");
                nonCombatEngine->addStrategy("rpg", false);
            }
            else
                nonCombatEngine->addStrategy("move random", false);

            if (sPlayerbotAIConfig.randomBotJoinBG)
                nonCombatEngine->addStrategy("bg", false);

            // if (!master || GET_PLAYERBOT_AI(master))
            //     nonCombatEngine->addStrategy("maintenance");

            nonCombatEngine->ChangeStrategy(sPlayerbotAIConfig.randomBotNonCombatStrategies);
        }
        else
        {
            if (facade)
            {
                if (master)
                {
                    PlayerbotAI* masterBotAI = GET_PLAYERBOT_AI(master);
                    if (masterBotAI || sRandomPlayerbotMgr.IsRandomBot(player))
                    {
                        // nonCombatEngine->addStrategy("pvp", false);
                        // nonCombatEngine->addStrategy("collision");
                        // nonCombatEngine->addStrategy("group");
                        // nonCombatEngine->addStrategy("guild");

                        // if (sPlayerbotAIConfig.autoDoQuests)
                        // {
                        //     // nonCombatEngine->addStrategy("travel");
                        //     nonCombatEngine->addStrategy("rpg");
                        // }
                        // else
                        // {
                        //     nonCombatEngine->addStrategy("move random");
                        // }

                        // if (masterBotAI)
                        //     nonCombatEngine->addStrategy("maintenance");

                        nonCombatEngine->ChangeStrategy(sPlayerbotAIConfig.randomBotNonCombatStrategies);
                    }
                    else
                    {
                        // nonCombatEngine->addStrategy("pvp", false);
                        nonCombatEngine->ChangeStrategy(sPlayerbotAIConfig.nonCombatStrategies);
                    }
                }
            }
        }
    }
    else
        nonCombatEngine->ChangeStrategy(sPlayerbotAIConfig.nonCombatStrategies);

    // Battleground switch
    if (player->InBattleground() && player->GetBattleground())
    {
        nonCombatEngine->addStrategiesNoInit("nc", "chat", "default", "force rebuff", "buff", "food", "mount", "pvp",
                                       "dps assist", "attack tagged", "emote", nullptr);
        nonCombatEngine->removeStrategy("custom::say", false);
        nonCombatEngine->removeStrategy("travel", false);
        nonCombatEngine->removeStrategy("rpg", false);
        nonCombatEngine->removeStrategy("grind", false);

        BattlegroundTypeId bgType = player->GetBattlegroundTypeId();
        if (bgType == BATTLEGROUND_RB)
            bgType = player->GetBattleground()->GetBgTypeID(true);
        bgType = CoaBaseBgType(bgType);

        if ((bgType <= BATTLEGROUND_EY || bgType == BATTLEGROUND_IC) &&
            !player->InArena())  // do not add for not supported bg or arena
            nonCombatEngine->addStrategy("battleground", false);

        if (bgType == BATTLEGROUND_WS)
            nonCombatEngine->addStrategy("warsong", false);

        if (bgType == BATTLEGROUND_AV)
            nonCombatEngine->addStrategy("alterac", false);

        if (bgType == BATTLEGROUND_AB)
            nonCombatEngine->addStrategy("arathi", false);

        if (bgType == BATTLEGROUND_EY)
            nonCombatEngine->addStrategy("eye", false);

        if (bgType == BATTLEGROUND_IC)
            nonCombatEngine->addStrategy("isle", false);

        if (player->InArena())
        {
            nonCombatEngine->addStrategy("arena", false);
            nonCombatEngine->removeStrategy("mount", false);
        }
    }

    // An alt on a gathering mission keeps its mission strategies through every reset.
    if (!player->InBattleground() && sCoaMissionMgr.IsOnMission(player))
        CoaMissionMgr::ApplyEngineStrategies(nonCombatEngine, sCoaMissionMgr.IsBench(player));
}

Engine* AiFactory::createNonCombatEngine(Player* player, PlayerbotAI* const facade, AiObjectContext* aiObjectContext)
{
    Engine* nonCombatEngine = new Engine(facade, aiObjectContext);

    AddDefaultNonCombatStrategies(player, facade, nonCombatEngine);
    nonCombatEngine->Init();
    return nonCombatEngine;
}

void AiFactory::AddDefaultDeadStrategies(Player* player, PlayerbotAI* const facade, Engine* deadEngine)
{
    (void)facade;  // unused and remove warning
    deadEngine->addStrategiesNoInit("dead", "stay", "chat", "default", "follow", nullptr);

    if (sRandomPlayerbotMgr.IsRandomBot(player) && !player->GetGroup())
        deadEngine->removeStrategy("follow", false);
}

Engine* AiFactory::createDeadEngine(Player* player, PlayerbotAI* const facade, AiObjectContext* AiObjectContext)
{
    Engine* deadEngine = new Engine(facade, AiObjectContext);
    AddDefaultDeadStrategies(player, facade, deadEngine);
    deadEngine->Init();
    return deadEngine;
}
