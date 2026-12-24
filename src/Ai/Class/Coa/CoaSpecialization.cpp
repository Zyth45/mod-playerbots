/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaSpecialization.h"
#include "CoaFinderLevelRules.h"
#include "CoaGuildRecruitRules.h"
#include "CoaMainTankRules.h"
#include "CoaLfgChatRules.h"
#include "CoaTalentOfferRules.h"
#include "PlayerbotOperations.h"
#include "PlayerbotWorldThreadProcessor.h"
#include "CoaLevelBuildData.h"
#include "CoaSpecLookup.h"
#include "CoaWildcard.h"
#include "CoaRaidRoles.h"
#include "CoaReborn.h"
#include "CoaTankDifficultyRules.h"
#include "Channel.h"
#include "Chat.h"
#include "Config.h"
#include "ScriptMgr.h"

#include "AiFactory.h"
#include "BattlegroundMgr.h"
#include "CharacterCache.h"
#include "DBCStores.h"
#include "LFGMgr.h"
#include "Group.h"
#include "InstanceSaveMgr.h"
#include "GroupMgr.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "Player.h"
#include "Playerbots.h"
#include "GameTime.h"
#include "PlayerbotAIConfig.h"
#include "PlayerbotFactory.h"
#include "Random.h"
#include "RandomBotLevelMgr.h"
#include "RandomPlayerbotMgr.h"
#include "SharedDefines.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "World.h"
#include "WorldSession.h"
#include "WorldSessionMgr.h"
#include "AscensionSpecialization.h"
#include "AscensionCoATalentData.h"
#include "AscensionCoATalentState.h"
#include "AscensionSpellProgressionData.h"
#include "AscensionCustomClassData.h"
#include "AscensionLiveBaselineData.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <random>
#include <iterator>
#include <cstdlib>
#include <array>
#include <set>
#include <vector>
#include <ctime>
#include <mutex>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace
{

constexpr uint8 SpecializationLevel = 10;

// Nothing in the specialization data names a role. These come from the live tier lists,
// matched to the CoA specialization ids through the heals, taunts and mitigation each
// specialization's spells carry.
CoaRole RoleOf(uint32 specializationId)
{
    switch (specializationId)
    {
        case 6:   // Witch Doctor, Brewing
        case 25:  // Bloodmage, Fleshweaver
        case 31:  // Chronomancer, Time
        case 37:  // Pyromancer, Flameweaving
        case 40:  // Cultist, Heretic
        case 43:  // Starcaller, Moon Priest
        case 51:  // Tinker, Invention
        case 98:  // Sun Cleric, Blessings
        case 101: // Venomancer, Vizier
            return CoaRole::Heal;
        case 9:   // Felsworn, Tyrant
        case 17:  // Knight of Xoroth, Defiance
        case 21:  // Guardian, Vanguard
        case 22:  // Templar, Oathkeeper
        case 48:  // Sun Cleric, Seraphim
        case 52:  // Venomancer, Fortitude
        case 57:  // Reaper, Domination
        case 60:  // Primalist, Mountain King
        case 96:  // Cultist, Dreadnought
        case 97:  // Witch Hunter, Black Knight
        case 99:  // Bloodmage, Eternal
        case 100: // Starcaller, Moon Guard
            return CoaRole::Tank;
        default:
            return CoaRole::Dps;
    }
}

char const* RoleName(CoaRole role)
{
    switch (role)
    {
        case CoaRole::Tank: return "tank";
        case CoaRole::Heal: return "heal";
        default:            return "dps";
    }
}

// Specializations bots never play. Venomancer Vizier (101) heals from a scarab form that blocks its
// heals: in dungeons such a healer did nothing at all. Tinker Invention (51) knows its heals and the
// AI recognises them, but in a Razorfen Downs run at level 40 it cast its heal over time and one
// Zap!, nothing else: 27 healing a second where a Sun Cleric seven levels lower did 47, the tank
// healing itself almost as much. Out until its heals are understood.
bool IsExcludedSpecialization(uint32 specializationId)
{
    return sPlayerbotAIConfig.coaExcludedSpecializations.count(specializationId) != 0;
}

// Specializations of a class grouped by role, without those bots never play. For a heroic or mythic dungeon or a
// raid (hardContent), without the tanks of AiPlayerbot.CoaTankNormalDungeonOnly either.
std::array<std::vector<uint32>, 3> SpecializationsByRole(uint8 classId, bool hardContent = false)
{
    std::set<uint32> specializations;
    for (AscensionClassAbility const& learnable : GetAscensionClassAbilities(classId))
        if (learnable.SpecId && !IsExcludedSpecialization(learnable.SpecId))
            specializations.insert(learnable.SpecId);

    std::array<std::vector<uint32>, 3> byRole;
    for (uint32 specializationId : specializations)
    {
        CoaRole const role = RoleOf(specializationId);
        if (role == CoaRole::Tank &&
            !CoaTankDifficulty::MayTank(sPlayerbotAIConfig.coaTankNormalDungeonOnly, specializationId, hardContent))
            continue;
        byRole[uint8(role)].push_back(specializationId);
    }

    return byRole;
}

struct SpecializationProfile
{
    uint16 SpecId;
    uint8 ClassId;
    CoaStyle Style;
    uint8 Stats;
};

constexpr uint8 STR = COA_STAT_STRENGTH;
constexpr uint8 AGI = COA_STAT_AGILITY;
constexpr uint8 INT = COA_STAT_INTELLECT;
constexpr uint8 SPI = COA_STAT_SPIRIT;
constexpr uint8 STA = COA_STAT_STAMINA;
constexpr CoaStyle MELEE = CoaStyle::Melee;
constexpr CoaStyle RANGED = CoaStyle::Ranged;
constexpr CoaStyle CASTER = CoaStyle::Caster;

// Roles and primary stats as ascensionsidekick.com lists them (coaSpecRoles). Healers cast from
// range; tanks and "Melee DPS" fight in melee; "Ranged DPS" on agility shoot, the others cast.
constexpr SpecializationProfile Profiles[] =
{
    { 1, 12, RANGED, AGI },       { 2, 12, MELEE, AGI },        { 3, 12, MELEE, AGI },         // Barbarian
    { 4, 13, RANGED, AGI },       { 5, 13, CASTER, INT | SPI }, { 6, 13, CASTER, SPI },        // Witch Doctor
    { 7, 14, CASTER, SPI | INT }, { 8, 14, MELEE, AGI },        { 9, 14, MELEE, AGI | STA },   // Felsworn
    { 10, 15, RANGED, AGI | INT }, { 11, 15, RANGED, AGI | INT }, { 12, 15, MELEE, AGI | INT }, // Witch Hunter
    { 97, 15, MELEE, AGI | STA },
    { 13, 16, CASTER, INT },      { 14, 16, CASTER, INT },      { 15, 16, CASTER, INT },       // Stormbringer
    { 16, 17, MELEE, STR | INT }, { 17, 17, MELEE, STR | STA }, { 18, 17, MELEE, STR },        // Knight of Xoroth
    { 19, 18, MELEE, STR },       { 20, 18, MELEE, STR },       { 21, 18, MELEE, STR | STA },  // Guardian
    { 22, 19, MELEE, AGI | STA }, { 23, 19, MELEE, AGI },       { 24, 19, MELEE, AGI },        // Templar
    { 25, 20, CASTER, SPI },      { 26, 20, CASTER, SPI | STA }, { 27, 20, MELEE, AGI },       // Bloodmage
    { 99, 20, MELEE, AGI | STA },
    { 28, 21, RANGED, AGI },      { 29, 21, RANGED, AGI },      { 30, 21, MELEE, AGI },        // Ranger
    { 31, 22, CASTER, SPI },      { 32, 22, CASTER, SPI },      { 33, 22, CASTER, SPI },       // Chronomancer
    { 34, 23, CASTER, INT },      { 35, 23, CASTER, INT },      { 36, 23, CASTER, INT },       // Necromancer
    { 37, 24, CASTER, SPI },      { 38, 24, CASTER, INT },      { 39, 24, CASTER, INT },       // Pyromancer
    { 40, 25, CASTER, INT | STR }, { 41, 25, CASTER, INT },     { 42, 25, MELEE, STR },        // Cultist
    { 96, 25, MELEE, STR | STA },
    { 43, 26, CASTER, INT },      { 44, 26, CASTER, INT },      { 45, 26, MELEE, INT },        // Starcaller
    { 100, 26, MELEE, INT | STA },
    { 46, 27, CASTER, INT },      { 47, 27, MELEE, STR },       { 48, 27, MELEE, STR | STA },  // Sun Cleric
    { 98, 27, CASTER, INT },
    { 49, 28, RANGED, AGI | INT }, { 50, 28, RANGED, AGI | INT }, { 51, 28, CASTER, INT },     // Tinker
    { 52, 29, MELEE, AGI | STA }, { 53, 29, MELEE, INT },       { 54, 29, CASTER, INT },       // Venomancer
    { 101, 29, CASTER, INT },
    { 55, 30, MELEE, STR },       { 56, 30, MELEE, STR },       { 57, 30, MELEE, STR | STA },  // Reaper
    { 58, 31, MELEE, STR | INT },  { 59, 31, MELEE, STR },      { 60, 31, MELEE, STR | STA },  // Primalist
    { 95, 31, CASTER, INT },
    { 61, 32, MELEE, AGI },       { 62, 32, CASTER, INT | SPI }, { 63, 32, MELEE, AGI },       // Runemaster
};

SpecializationProfile const* FindProfile(uint32 specializationId)
{
    for (SpecializationProfile const& profile : Profiles)
        if (profile.SpecId == specializationId)
            return &profile;

    return nullptr;
}

// The style most specializations of the class share (melee on a tie), with their stats.
CoaStyle ClassStyle(uint8 classId, uint8& stats)
{
    std::array<uint8, 3> counts = { 0, 0, 0 };
    for (SpecializationProfile const& profile : Profiles)
        if (profile.ClassId == classId)
            ++counts[uint8(profile.Style)];

    uint8 best = 0;
    for (uint8 style = 1; style < 3; ++style)
        if (counts[style] > counts[best])
            best = style;

    stats = 0;
    for (SpecializationProfile const& profile : Profiles)
        if (profile.ClassId == classId && uint8(profile.Style) == best)
            stats |= profile.Stats & ~STA;

    return CoaStyle(best);
}

}  // namespace

// Armor proficiencies of the 21 CoA classes, read from the proficiency spells CoA grants at
// character creation: acore_world.playercreateinfo_spell_custom, spells 750 (plate), 8737 (mail),
// 9077 (leather), 9078 (cloth) and 9116 (shield). Cross-checked against the skills the live
// characters actually carry (character_skills, skills 293/413/414/415/433): the two sources agree
// on all 21 classes, on every character, from level 1.
//
// The fallback_class of acore_world.ascension_custom_class is NOT usable here: Starcaller falls
// back to druid but wears plate and a shield, Stormbringer falls back to shaman but wears cloth
// only.
CoaArmorProficiency const* GetCoaArmorProficiency(uint8 playerClass)
{
    static constexpr CoaArmorProficiency Plate       = {ITEM_SUBCLASS_ARMOR_PLATE, false};
    static constexpr CoaArmorProficiency PlateShield = {ITEM_SUBCLASS_ARMOR_PLATE, true};
    static constexpr CoaArmorProficiency Mail        = {ITEM_SUBCLASS_ARMOR_MAIL, false};
    static constexpr CoaArmorProficiency MailShield  = {ITEM_SUBCLASS_ARMOR_MAIL, true};
    static constexpr CoaArmorProficiency Leather     = {ITEM_SUBCLASS_ARMOR_LEATHER, false};
    static constexpr CoaArmorProficiency Cloth       = {ITEM_SUBCLASS_ARMOR_CLOTH, false};

    switch (playerClass)
    {
        case CLASS_FLESHWARDEN:   return &PlateShield;  // Knight of Xoroth
        case CLASS_GUARDIAN:      return &PlateShield;
        case CLASS_CULTIST:       return &PlateShield;
        case CLASS_STARCALLER:    return &PlateShield;
        case CLASS_SUN_CLERIC:    return &PlateShield;
        case CLASS_REAPER:        return &Plate;
        case CLASS_WILDWALKER:    return &Plate;        // Primalist
        case CLASS_TINKER:        return &MailShield;
        case CLASS_WITCH_DOCTOR:  return &Mail;
        case CLASS_WITCH_HUNTER:  return &Mail;
        case CLASS_MONK:          return &Mail;         // Templar
        case CLASS_PROPHET:       return &Mail;         // Venomancer
        case CLASS_BARBARIAN:     return &Leather;
        case CLASS_DEMON_HUNTER:  return &Leather;      // Felsworn
        case CLASS_SON_OF_ARUGAL: return &Leather;      // Bloodmage
        case CLASS_RANGER:        return &Leather;
        case CLASS_SPIRIT_MAGE:   return &Leather;      // Runemaster
        case CLASS_STORMBRINGER:  return &Cloth;
        case CLASS_CHRONOMANCER:  return &Cloth;
        case CLASS_NECROMANCER:   return &Cloth;
        case CLASS_PYROMANCER:    return &Cloth;
        case CLASS_HERO:          return &PlateShield;  // every armor type (playercreateinfo_spell_custom)
        default:                  return nullptr;
    }
}

bool IsCoaMeleeHealer(Player const* player)
{
    return player && IsAscensionCustomClassId(player->getClass()) && GetCoaRole(player) == CoaRole::Heal &&
           sPlayerbotAIConfig.coaMeleeHealerSpecs.count(GetAscensionActiveSpecialization(player));
}

CoaRole GetCoaRole(Player const* player)
{
    if (IsWildcardHeroBot(player))
        return GetWildcardRole(player);
    if (!player || !IsAscensionCustomClassId(player->getClass()))
        return CoaRole::Dps;

    return RoleOf(GetAscensionActiveSpecialization(player));
}

CoaStyle GetCoaStyle(Player const* player)
{
    if (IsWildcardHeroBot(player))
        return GetWildcardStyle(player);
    // A Warcraft Reborn tree fights at its spec's range: the benches placed and scored every Reborn
    // caster and hunter as a melee (all classes but CoA's fell through to Melee below).
    if (IsRebornBot(player))
    {
        if (!IsWcrRanged(player))
            return CoaStyle::Melee;
        return player->getClass() == CLASS_HUNTER ? CoaStyle::Ranged : CoaStyle::Caster;
    }
    if (!player || !IsAscensionCustomClassId(player->getClass()))
        return CoaStyle::Melee;

    if (SpecializationProfile const* profile = FindProfile(GetAscensionActiveSpecialization(player)))
        return profile->Style;

    uint8 stats = 0;
    return ClassStyle(player->getClass(), stats);
}

uint8 GetCoaPrimaryStats(Player const* player)
{
    if (IsWildcardHeroBot(player))
        return GetWildcardPrimaryStats(player);
    if (!player || !IsAscensionCustomClassId(player->getClass()))
        return 0;

    if (SpecializationProfile const* profile = FindProfile(GetAscensionActiveSpecialization(player)))
        return profile->Stats;

    uint8 stats = 0;
    ClassStyle(player->getClass(), stats);
    return stats;
}

// A stable number per bot and purpose, so the same bot keeps the same role and specialization
// across logins and restarts (splitmix64's finaliser, cut to 32 bits).
static uint32 Hash(uint32 value, uint32 salt)
{
    uint64 x = (uint64(value) << 32) ^ salt;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return uint32((x ^ (x >> 31)) & 0xFFFFFFFFu);
}

bool EnsureCoaSpecialization(Player* bot)
{
    if (!bot || !IsAscensionCustomClassId(bot->getClass()) || bot->GetLevel() < SpecializationLevel)
        return false;

    // Characters of real players, even played through the bot AI, keep their own choice.
    if (!sRandomPlayerbotMgr.IsRandomBot(bot))
        return false;

    // Explicit "talents spec <name>" choice.
    //
    // Random CoA bots normally receive a deterministic role/spec based on
    // their GUID. Once the player explicitly selects a specialization,
    // preserve that choice instead of allowing the automatic role picker
    // to overwrite it.
    uint32 const manualSpec = sRandomPlayerbotMgr.GetValue(bot, "coa_manual_spec");

    if (manualSpec)
    {
        uint32 const current = GetAscensionActiveSpecialization(bot);

        // Normally the CoA core has already persisted this specialization.
        // Reapply it only if something rebuilt/reloaded the bot with another one.
        if (current != manualSpec)
            return SwitchAscensionSpecialization(bot, manualSpec);

        return false;
    }

    std::array<std::vector<uint32>, 3> const byRole = SpecializationsByRole(bot->getClass());

    // Dungeon groups need a tank and a healer. Only 8 of the 21 classes can heal, so healing
    // weighs more than tanking to reach about one healer in eight specialized bots overall.
    // A role the class cannot fill gives its share to the others.
    std::array<uint32, 3> const shares = { 50, 20, 30 };
    uint32 total = 0;
    for (uint8 role = 0; role < 3; ++role)
        if (!byRole[role].empty())
            total += shares[role];

    if (!total)
        return false;

    // The role follows the bot's own guid, not a die: a character creation already gives every CoA
    // character a specialization, so without this the shares below would almost never apply - and a
    // die would hand the same bot a different role at every login, undoing its talents each time.
    uint32 roll = 1 + Hash(bot->GetGUID().GetCounter(), 0x5350454Cu) % total;   // 'SPEC'
    uint8 chosenRole = 0;
    for (uint8 role = 0; role < 3; ++role)
    {
        if (byRole[role].empty())
            continue;

        if (roll <= shares[role])
        {
            chosenRole = role;
            break;
        }
        roll -= shares[role];
    }

    std::vector<uint32> const& candidates = byRole[chosenRole];
    if (candidates.empty())
        return false;
    uint32 const specializationId = candidates[Hash(bot->GetGUID().GetCounter(), 0x50494B4Bu) % candidates.size()];   // 'PIKK'

    // The specialization a character is created with decides nothing about the group: keep it only
    // when it already plays the role this bot was given.
    uint32 const current = GetAscensionActiveSpecialization(bot);
    if (current == specializationId ||
        (current && !IsExcludedSpecialization(current) && uint8(RoleOf(current)) == chosenRole))
        return false;

    if (!SwitchAscensionSpecialization(bot, specializationId))
        return false;

    LOG_INFO("playerbots", "coa: {} (class {}, level {}) took specialization {} as {}",
             bot->GetName(), bot->getClass(), bot->GetLevel(), specializationId, RoleName(CoaRole(chosenRole)));
    return true;
}

namespace
{
// The entries by id and the free-choice groups by entry, built once (InitTalents: a linear search per build pick
// and per entry made every refresh scan the whole table hundreds of times). Rebuilt if the data ever changes.
std::mutex coaIndexLock;
std::unordered_map<uint32, AscensionCompatData::CoATalentEntry const*> coaEntryIndex;
std::unordered_map<uint32, uint32> coaFreeGroupIndex;
void const* coaIndexedData = nullptr;
size_t coaIndexedSize = 0;
size_t coaIndexedFree = 0;

void IndexCoaEntries()
{
    auto const& entries = AscensionCompatData::CoATalentEntries;
    auto const& free = AscensionCompatData::CoASelectableFreeEntries;
    if (coaIndexedData == entries.data() && coaIndexedSize == entries.size() && coaIndexedFree == free.size())
        return;
    coaEntryIndex.clear();
    for (AscensionCompatData::CoATalentEntry const& entry : entries)
        coaEntryIndex.emplace(entry.EntryId, &entry);  // the first of an id wins, as the linear search did
    coaFreeGroupIndex.clear();
    for (AscensionCompatData::CoASelectableFreeEntry const& f : free)
        coaFreeGroupIndex.emplace(f.EntryId, f.GroupId);
    coaIndexedData = entries.data();
    coaIndexedSize = entries.size();
    coaIndexedFree = free.size();
}
}  // namespace

AscensionCompatData::CoATalentEntry const* FindCoaEntry(uint32 entryId)
{
    std::lock_guard<std::mutex> guard(coaIndexLock);
    IndexCoaEntries();
    auto it = coaEntryIndex.find(entryId);
    return it == coaEntryIndex.end() ? nullptr : it->second;
}

namespace
{
uint32 FreeGroupOf(uint32 entryId);
}

// The entries of the bot's class it may hold now, in its class tree and its active specialization's tree: the paid
// ones, and the free choices of the six support specializations (no cost, one entry of each free-choice group),
// which were refused for having no cost, so an alt never took them and the addon never drew them.
bool CoaEntryOffered(Player* bot, AscensionCompatData::CoATalentEntry const& entry)
{
    return CoaTalentEntryOffered(entry.ClassId, bot->getClass(), entry.AECost, entry.TECost, entry.SpellCount,
                                 FreeGroupOf(entry.EntryId), entry.SpecId, GetAscensionActiveSpecialization(bot));
}

CoaPoints PointsOf(Player* bot)
{
    CoaPoints points;
    AscensionCompatData::GetCoATalentBudget(bot->getClass(), bot->GetLevel(), points.classBudget, points.specBudget);
    AscensionCoATalentState::SpentPoints const spent =
        AscensionCoATalentState::Spent(GetAscensionKnownTalentEntries(bot));
    points.classSpent = spent.AE;
    points.specSpent = spent.TE;
    return points;
}

// Why the next rank of this entry cannot be taken now, or empty: the rules the core applies to a player
// learning it from the talent frame (AscensionCompat SetTalentRank), which SetAscensionTalentRank leaves out.
std::string RefusalFor(Player* bot, AscensionCompatData::CoATalentEntry const& entry, uint32 rank)
{
    if (!CoaEntryOffered(bot, entry))
        return "not a talent of my class or of my active specialization";
    if (rank > entry.SpellCount)
        return "already at its highest rank";
    if (bot->GetLevel() < entry.RequiredLevel)
        return "requires level " + std::to_string(uint32(entry.RequiredLevel));
    for (uint32 const required : entry.RequiredEntryIds)
        if (required && !GetAscensionTalentRank(bot, required))
        {
            AscensionCompatData::CoATalentEntry const* before = FindCoaEntry(required);
            SpellInfo const* info = before && before->SpellIds[0] ? sSpellMgr->GetSpellInfo(before->SpellIds[0]) : nullptr;
            return "requires " + (info ? std::string(info->SpellName[0]) : std::to_string(required));
        }
    CoaPoints const points = PointsOf(bot);
    bool const classTree = !entry.SpecId;
    uint32 const cost = classTree ? entry.AECost : entry.TECost;
    if ((classTree ? points.classSpent : points.specSpent) + cost > (classTree ? points.classBudget : points.specBudget))
        return std::string("not enough ") + (classTree ? "class" : "specialization") + " points";
    return "";
}


namespace
{
// The free-choice group of an entry, or 0: entries of one group exclude each other, the core removes the others
// when one is set.
uint32 FreeGroupOf(uint32 entryId)
{
    std::lock_guard<std::mutex> guard(coaIndexLock);
    IndexCoaEntries();
    auto it = coaFreeGroupIndex.find(entryId);
    return it == coaFreeGroupIndex.end() ? 0 : it->second;
}

// Rank each entry should hold at the bot's level, in the order of the build: the build's picks up to that level,
// never an entry the Character Advancement does not offer yet at that level, never a rank the entry does not have,
// and one entry per free-choice group (the build's last).
std::vector<std::pair<uint32, uint8>> BuildRanksAtLevel(Player* bot, uint32 specializationId)
{
    // The build lists some end-game abilities early, and the core does not check the level when a rank is set:
    // level 10 bots cast Brutal Shot (spell level 59) for 2000 on a 548 health player (PvP bench, 28/09). Never a
    // rank the entry does not have either: the core refuses it, and a bot made above that pick had no rank at all.
    std::vector<std::pair<uint32, uint8>> wanted;
    for (CoaLevelBuildData::Pick const& pick : CoaLevelBuildData::Picks)
    {
        if (pick.ClassId != bot->getClass() || pick.SpecId != specializationId || pick.Level > bot->GetLevel())
            continue;
        AscensionCompatData::CoATalentEntry const* entry = FindCoaEntry(pick.EntryId);
        if (!entry || entry->RequiredLevel > bot->GetLevel())
            continue;

        uint8 const rank = std::min(pick.Rank, entry->SpellCount);
        auto itr = std::find_if(wanted.begin(), wanted.end(),
            [&pick](std::pair<uint32, uint8> const& w) { return w.first == pick.EntryId; });
        if (itr == wanted.end())
            wanted.emplace_back(pick.EntryId, rank);
        else if (itr->second < rank)
            itr->second = rank;
    }

    // Keeping two entries of one free-choice group in the build made the bot swap them back and forth on every
    // refresh.
    for (size_t i = wanted.size(); i-- > 0;)
    {
        uint32 const group = FreeGroupOf(wanted[i].first);
        if (!group)
            continue;
        for (size_t j = 0; j < i; ++j)
            if (FreeGroupOf(wanted[j].first) == group)
            {
                wanted.erase(wanted.begin() + j);
                --i;
                --j;
            }
    }
    return wanted;
}
}  // namespace

uint32 CoaFreeGroupOf(uint32 entryId)
{
    return FreeGroupOf(entryId);
}

namespace
{
std::mutex pendingTalentsLock;
std::unordered_map<uint64, uint64> pendingTalents;  // bot -> next try (ms): raises left for its next updates
}  // namespace

uint32 ApplyCoaTalents(Player* bot, uint32 maxRaises)
{
    if (!bot || !IsAscensionCustomClassId(bot->getClass()) || !sRandomPlayerbotMgr.IsRandomBot(bot))
        return 0;

    // A random bot brought back below the specialization level kept its whole tree (a level 1 Venomancer with
    // the tree nearly full): under that level it is only taken down, to what the build holds there, or to
    // nothing without a specialization; nothing is raised before the specialization level.
    bool const belowSpecialization = bot->GetLevel() < SpecializationLevel;
    uint32 const specializationId = GetAscensionActiveSpecialization(bot);
    if (!specializationId && !belowSpecialization)
        return 0;

    std::vector<std::pair<uint32, uint8>> const wanted =
        specializationId ? BuildRanksAtLevel(bot, specializationId) : std::vector<std::pair<uint32, uint8>>();

    // The core teaches the class baseline again right after any change (SynchronizeProgression), so
    // lowering an entry whose spell is part of that baseline never sticks and was redone every refresh.
    auto const coreGrants = [bot](uint32 spellId)
    {
        for (AscensionLiveBaseline::Spell const& spell : AscensionLiveBaseline::Spells)
            if (spell.ClassId == bot->getClass() && spell.SpellId == spellId &&
                (!spell.RaceId || spell.RaceId == bot->getRace()))
                return true;
        for (AscensionCompatData::ClassSpell const& spell : AscensionCompatData::ClassSpells)
            if (spell.ClassId == bot->getClass() && spell.SpellId == spellId && spell.RequiredLevel <= bot->GetLevel())
                return true;
        return false;
    };

    // Two entries can hold the same spell: taking it away from the one the build does not want took it
    // from the wanted one too, which was raised again next time, for ever.
    std::unordered_set<uint32> wantedSpells;
    for (auto const& [entryId, rank] : wanted)
        if (AscensionCompatData::CoATalentEntry const* entry = FindCoaEntry(entryId))
            for (uint32 r = 0; r < rank && r < entry->SpellIds.size(); ++r)
                if (entry->SpellIds[r])
                    wantedSpells.insert(entry->SpellIds[r]);

    // Down first: a bot brought down in level kept the entries of the level it had, the core only ever
    // raises them (Fiery Judgement, spell level 31, on a level 3 Witch Hunter). Every entry of its class
    // above what the build holds at this level goes back down, to 0 when the build has none of it yet.
    uint32 lowered = 0;
    std::string changes;
    for (AscensionCompatData::CoATalentEntry const& entry : AscensionCompatData::CoATalentEntries)
    {
        if (entry.ClassId != bot->getClass())
            continue;
        auto itr = std::find_if(wanted.begin(), wanted.end(),
            [&entry](std::pair<uint32, uint8> const& w) { return w.first == entry.EntryId; });
        uint32 const allowed = itr == wanted.end() ? 0 : itr->second;
        uint32 const current = GetAscensionTalentRank(bot, entry.EntryId);
        if (current <= allowed || coreGrants(entry.SpellIds[current - 1]) || wantedSpells.count(entry.SpellIds[current - 1]))
            continue;
        if (SetAscensionTalentRank(bot, entry.EntryId, allowed) && GetAscensionTalentRank(bot, entry.EntryId) < current)
        {
            ++lowered;
            changes += " -" + std::to_string(entry.EntryId);
        }
    }
    // The higher ranks of an ability taken away stay otherwise: the rank table learns rank 2+ from the
    // first one, and nothing removes them with it.
    uint32 orphans = 0;
    if (lowered)
        for (AscensionProgression::Rank const& rank : AscensionProgression::Ranks)
            if (rank.ClassId == bot->getClass() && bot->HasSpell(rank.SpellId) && !bot->HasSpell(rank.FirstSpellId))
            {
                bot->removeSpell(rank.SpellId, SPEC_MASK_ALL, false);
                ++orphans;
            }
    // A rank left below one taken away stays inactive otherwise (see ReactivateHighestRanks).
    if (lowered)
        PlayerbotFactory::ReactivateHighestRanks(bot);

    // Each raise is a full SynchronizeProgression of the core (2 to 5 ms): a bot rebuilt 40 levels higher made
    // 30 to 50 of them in one go on the world thread. With a cap (AiPlayerbot.CoaLive.TalentsPerUpdate), the rest
    // is raised on the bot's next updates, in the same order, to the same end.
    uint32 raised = 0;
    bool more = false;
    for (auto const& [entryId, rank] : wanted)
    {
        if (belowSpecialization || GetAscensionTalentRank(bot, entryId) >= rank)
            continue;
        if (maxRaises && raised >= maxRaises)
        {
            more = true;
            break;
        }
        if (SetAscensionTalentRank(bot, entryId, rank) && GetAscensionTalentRank(bot, entryId) >= rank)
        {
            ++raised;
            changes += " +" + std::to_string(entryId);
        }
    }
    {
        std::lock_guard<std::mutex> guard(pendingTalentsLock);
        if (more)
        {
            if (pendingTalents.size() > 20000)  // bots logged out mid-way: they rebuild again anyway
                pendingTalents.clear();
            pendingTalents[bot->GetGUID().GetRawValue()] = 0;
        }
        else
            pendingTalents.erase(bot->GetGUID().GetRawValue());
    }

    if (raised || lowered)
        LOG_INFO("playerbots", "coa: {} (class {}, level {}, specialization {}) raised {}, lowered {} talent entries ({} orphan ranks):{}",
                 bot->GetName(), bot->getClass(), bot->GetLevel(), specializationId, raised, lowered, orphans, changes);
    return raised;
}

uint32 CoaTalentsPerUpdate() { return sPlayerbotAIConfig.coaLiveTalentsPerUpdate; }

void CoaTalentsTick(Player* bot)
{
    if (!bot || !CoaTalentsPerUpdate())
        return;
    uint64 const key = bot->GetGUID().GetRawValue();
    uint64 const now = GameTime::GetGameTimeMS().count();
    {
        std::lock_guard<std::mutex> guard(pendingTalentsLock);
        auto it = pendingTalents.find(key);
        if (it == pendingTalents.end() || now < it->second)
            return;
        it->second = now + 1000;  // a few raises a second, never all on one update
    }
    if (bot->IsInWorld() && !bot->IsInCombat())
        ApplyCoaTalents(bot, CoaTalentsPerUpdate());
}

uint32 CoaTalentsMissing(Player* bot)
{
    if (!bot || !IsAscensionCustomClassId(bot->getClass()) || bot->GetLevel() < SpecializationLevel)
        return 0;
    uint32 const specializationId = GetAscensionActiveSpecialization(bot);
    if (!specializationId)
        return 0;
    uint32 missing = 0;
    for (auto const& [entryId, rank] : BuildRanksAtLevel(bot, specializationId))
        if (GetAscensionTalentRank(bot, entryId) < rank)
            ++missing;
    return missing;
}

uint32 SpendCoaTalentPoints(Player* bot)
{
    if (!bot || !IsAscensionCustomClassId(bot->getClass()) || bot->GetLevel() < SpecializationLevel)
        return 0;

    uint32 const specializationId = GetAscensionActiveSpecialization(bot);
    if (!specializationId)
        return 0;

    uint32 raised = 0;
    std::string changes;
    for (auto const& [entryId, wantedRank] : BuildRanksAtLevel(bot, specializationId))
    {
        AscensionCompatData::CoATalentEntry const* entry = FindCoaEntry(entryId);
        if (!entry)
            continue;

        // The owner already chose another entry of this free-choice group: setting this one would take theirs away.
        if (uint32 const group = FreeGroupOf(entryId))
        {
            bool const otherChosen = std::any_of(AscensionCompatData::CoATalentEntries.begin(),
                AscensionCompatData::CoATalentEntries.end(),
                [bot, entryId, group](AscensionCompatData::CoATalentEntry const& other)
                {
                    return other.ClassId == bot->getClass() && other.EntryId != entryId &&
                        FreeGroupOf(other.EntryId) == group && GetAscensionTalentRank(bot, other.EntryId) > 0;
                });
            if (otherChosen)
                continue;
        }

        // One rank at a time, as the talent frame would: RefusalFor stops at the first rank the level, the
        // required entries or the points left do not allow.
        for (uint32 rank = GetAscensionTalentRank(bot, entryId) + 1; rank <= wantedRank; ++rank)
        {
            if (!RefusalFor(bot, *entry, rank).empty() || !SetAscensionTalentRank(bot, entryId, rank) ||
                GetAscensionTalentRank(bot, entryId) != rank)
                break;
            ++raised;
            changes += " +" + std::to_string(entryId) + "/" + std::to_string(rank);
        }
    }

    if (raised)
        LOG_INFO("playerbots", "coa: alt {} (class {}, level {}, specialization {}) spent {} talent ranks:{}",
                 bot->GetName(), bot->getClass(), bot->GetLevel(), specializationId, raised, changes);
    return raised;
}

bool SpendAltBotTalentPoints(Player* bot)
{
    if (!bot || !sPlayerbotAIConfig.autoPickTalentsAltBots)
        return false;

    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (!botAI || !botAI->IsAltBot())
        return false;

    if (IsAscensionCustomClassId(bot->getClass()))
        return SpendCoaTalentPoints(bot) > 0;

    // Warcraft Reborn: the talents of a player's character are its Character Advancement, chosen by its owner; the
    // tree below would apply the guide build over it.
    if (IsRebornBot(bot))
        return false;

    if (bot->GetFreeTalentPoints() <= 0)
        return false;

    // Incremental and without reset: the points the owner already spent stay where they are.
    PlayerbotFactory factory(bot, bot->GetLevel());
    factory.InitTalentsTree(true, true, false);
    factory.InitPetTalents();
    return true;
}

namespace
{
// The classes of the original game, on a Warcraft Reborn realm (anywhere else they are no recruit): their role is
// the tree of their Character Advancement build, which they change through the tree's build.
bool IsStockClass(uint8 classId)
{
    return IsRebornRealm() && IsRebornClass(classId);
}

CoaRole StockRole(Player* bot)
{
    return GetWcrRole(bot);
}

CoaRole RoleOfMember(Player* player)
{
    return IsStockClass(player->getClass()) ? StockRole(player) : GetCoaRole(player);
}

bool ClassCanPlay(uint8 classId, CoaRole role, bool hardContent = false)
{
    if (IsRebornRealm())
        return WcrClassCanPlay(classId, role);
    // A Wildcard Hero plays any role: a random one drafts a build of the role it is recruited for.
    if (classId == CLASS_HERO && IsWildcardRealm())
        return true;
    return IsAscensionCustomClassId(classId) && !SpecializationsByRole(classId, hardContent)[uint8(role)].empty();
}

bool FitsRole(Player* bot, CoaRole role, bool hardContent = false)
{
    // A Wildcard Hero plays the role of its stat path and has no specialization to switch to.
    if (IsWildcardHeroBot(bot))
        return GetCoaRole(bot) == role;
    if (IsStockClass(bot->getClass()))
        return StockRole(bot) == role;
    uint32 const specialization = GetAscensionActiveSpecialization(bot);
    return specialization && !IsExcludedSpecialization(specialization) && GetCoaRole(bot) == role &&
           (role != CoaRole::Tank ||
            CoaTankDifficulty::MayTank(sPlayerbotAIConfig.coaTankNormalDungeonOnly, specialization, hardContent));
}

std::string ClassName(uint8 classId)
{
    if (char const* coaName = CoaClassName(classId))
        return coaName;
    ChrClassesEntry const* entry = sChrClassesStore.LookupEntry(classId);
    return entry ? entry->name[sWorld->GetDefaultDbcLocale()] : "adventurer";
}

std::string SpecName(Player* bot)
{
    if (IsStockClass(bot->getClass()))
        return GetWcrSpecName(bot->getClass(), GetWcrSpec(bot));
    return std::to_string(GetAscensionActiveSpecialization(bot));
}

std::string JoinsAsText(Player* bot, CoaRole role)
{
    return bot->GetName() + " joins as " + RoleName(role) + " (specialization " + SpecName(bot) + ", level " +
           std::to_string(bot->GetLevel()) + ").";
}

// Moves the bot to a tree of the role and takes that tree's build at its level.
bool SwitchStockSpec(Player* bot, CoaRole role)
{
    return SwitchWcrRole(bot, role);
}
}  // namespace

// Where the master plays: inside an instance, its raid or difficulty; outside, the dungeon difficulty it set and whether
// its group is a raid.
bool CoaHardContent(Player* master)
{
    if (!master)
        return false;
    Map* map = master->GetMap();
    if (map && map->Instanceable() && !map->IsBattlegroundOrArena())
        return CoaTankDifficulty::HardContent(map->IsRaid(), uint8(map->GetDifficulty()));
    Group* group = master->GetGroup();
    return CoaTankDifficulty::HardContent(group && group->isRaidGroup(), uint8(master->GetDungeonDifficulty()));
}

bool CoaTankNormalDungeonOnly(Player* bot)
{
    return bot && IsAscensionCustomClassId(bot->getClass()) && GetCoaRole(bot) == CoaRole::Tank &&
           !CoaTankDifficulty::MayTank(sPlayerbotAIConfig.coaTankNormalDungeonOnly, GetAscensionActiveSpecialization(bot),
                                       true);
}

void CoaKeepCursedForm(PlayerbotAI* botAI, Player* bot)
{
    // The tank of the Eternal specialization fights in its Cursed Form: +25% Stamina, and the core adds +400% armor
    // from items and the tank stance while the form is on. The rotation line "buff missing::Eternal Curse" never put
    // it on: in six dungeon runs the tank wore it 0% of the fights, and took 1.5 to 2 times the damage of the other
    // tanks in heroic dungeons. The form is permanent and goes on death or a mount: put on again here.
    static uint32 constexpr eternalSpecialization = 99;
    static uint32 constexpr cursedForm = 800157;
    if (!botAI || !bot || !bot->IsAlive() || bot->IsMounted() || bot->IsInFlight() || bot->GetVehicle() ||
        !IsAscensionCustomClassId(bot->getClass()) || GetAscensionActiveSpecialization(bot) != eternalSpecialization ||
        GetCoaRole(bot) != CoaRole::Tank || bot->HasAura(cursedForm))
        return;
    if (!bot->HasSpell(cursedForm) || bot->IsNonMeleeSpellCast(false, true, true) ||
        !botAI->CanCastSpell(cursedForm, bot))
        return;
    botAI->CastSpell(cursedForm, bot);
}

// Self-found, or a live server from 0 (AiPlayerbot.CoaFreshStart.Enable): nothing changes a bot's level, so a recruit
// is never rebuilt at the master's; one within 2 levels is taken as it is.
static bool CoaRecruitKeepsLevels(Player* master)
{
    return PlayerbotFactory::SelfFoundAt(master->GetLevel()) || sPlayerbotAIConfig.coaFreshStartEnable;
}

static bool CoaRecruitKeepsLevel(Player* master, Player* bot)
{
    return CoaRecruitKeepsLevels(master) || PlayerbotFactory::IsSelfFoundBot(bot);
}

static char const* CoaKeptLevelMode() { return sPlayerbotAIConfig.coaFreshStartEnable ? "on this live server" : "in self-found mode"; }

// A recruit this far from the master's level is rebuilt at it by PrepareCoaRecruit.
static bool CoaRecruitNeedsRebuild(Player* master, Player* bot, uint32 levelTolerance)
{
    bool const blocksFinder = CoaFinderLevelRules::BlocksFinder(master->GetLevel(), bot->GetLevel(),
                                                                 sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL));
    // Self-found: a bot is never raised to the master's level, so one up to 2 levels away is taken as it is.
    if (CoaRecruitKeepsLevel(master, bot))
        levelTolerance = std::max<uint32>(levelTolerance, 2);
    return blocksFinder || std::abs(int32(bot->GetLevel()) - int32(master->GetLevel())) > int32(levelTolerance);
}

// AiPlayerbot.CoaRecruit.KeepRealGuildBots: whether recruiting must leave this bot's level, role and gear alone. The
// guild's leader is read live: PlayerbotGuildMgr's cache learns of a new guild or a new leader up to an hour late.
static bool CoaRecruitGuildProtected(Player* master, Player* bot, bool guildActivity,
                                     CoaGuildRecruitRules::RealGuilds& realGuilds)
{
    uint32 const guildId = bot->GetGuildId();
    if (!sPlayerbotAIConfig.coaRecruitKeepRealGuildBots || !guildId)
        return false;
    bool const ownGuild = guildId == master->GetGuildId();
    bool const realGuild = !ownGuild && realGuilds.Ask(guildId, [](uint32 id)
    {
        Guild const* guild = sGuildMgr->GetGuildById(id);
        uint32 const leader = guild ? sCharacterCache->GetCharacterAccountIdByGuid(guild->GetLeaderGUID()) : 0;
        return leader && !sPlayerbotAIConfig.IsInRandomAccountList(leader);
    });
    // Asked for each bot, never for its guild as a whole. By its account: the reserve bots (addclass, the Dungeon
    // Finder fill) are not "random bots" to RandomPlayerbotMgr::IsRandomBot.
    return CoaGuildRecruitRules::Protected(guildId, ownGuild, realGuild, guildActivity) && bot->GetSession() &&
           sPlayerbotAIConfig.IsInRandomAccountList(bot->GetSession()->GetAccountId());
}

Player* FindCoaRecruit(Player* master, CoaRole role, uint8 classId, std::set<ObjectGuid> const& skip, bool& chosenFits,
                       uint32 levelTolerance, uint32 onlyGuildId, bool noInstance)
{
    // A free random bot whose class can fill the role, preferably on the master's map (a
    // dungeon instance has none, so any map will do), then one that already holds a
    // specialization of the role, then the nearest.
    Player* chosen = nullptr;
    bool chosenSameMap = false;
    chosenFits = false;
    // A tank for a heroic or mythic dungeon or a raid: not of a specialization kept to normal dungeons.
    bool const hard = role == CoaRole::Tank && CoaHardContent(master);
    uint32 chosenLevelGap = 0;
    float chosenDistance = 0.0f;
    CoaGuildRecruitRules::RealGuilds realGuilds;  // each guild looked up once per search
    for (auto const& [guid, bot] : sRandomPlayerbotMgr.GetAllBotsRef())  // read only: picks one, acts after the loop
    {
        if (!bot || bot == master || !bot->IsInWorld() || bot->IsBeingTeleported() ||
            !(IsCoaBot(bot) || IsStockClass(bot->getClass())) || !bot->IsAlive() ||
            bot->IsInCombat() || bot->GetGroup() ||
            bot->GetGroupInvite() || bot->InBattleground() || bot->InBattlegroundQueue() || bot->IsInFlight() ||
            sLFGMgr->GetState(bot->GetGUID()) != lfg::LFG_STATE_NONE)
            continue;

        // The guild activities (CoA World): a bot of the player's guild, never one inside an instance.
        if ((onlyGuildId && bot->GetGuildId() != onlyGuildId) ||
            (noInstance && bot->GetMap() && bot->GetMap()->Instanceable()))
            continue;

        // Already offered to another player (lfg bots) or otherwise set aside by the caller.
        if (skip.count(bot->GetGUID()) || CoaLfgOfferedToOther(bot, master))
            continue;

        // Held by a test bench for a match: recruited from there, it would leave its fight in the middle.
        if (RandomBotLevelMgr::IsHeld(bot->GetGUID()))
            continue;

        // The bot is added to the group directly, past the invitation checks, so the faction rule
        // has to be applied here: an Alliance player was handed a Forsaken healer, whom the first
        // city guard outside the dungeon would have attacked. A realm that allows cross-faction
        // groups still gets bots of the player's faction (jealous-sound #5266: six Horde tanks in a
        // row for an Alliance player, attacked by the Gnomeregan Exiles, deaf to "co ?" said in
        // Common), unless AiPlayerbot.CoaRecruitSameFaction is off.
        if (bot->GetTeamId() != master->GetTeamId() &&
            (sPlayerbotAIConfig.coaRecruitSameFaction || !sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_GROUP)))
            continue;

        if (classId && bot->getClass() != classId)
            continue;

        // Self-found: no bot is rebuilt at the master's level, only one already near it is taken.
        if (CoaRecruitKeepsLevel(master, bot) && CoaRecruitNeedsRebuild(master, bot, levelTolerance))
            continue;

        PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
        if (!botAI || botAI->GetMaster())
            continue;

        bool const fits = FitsRole(bot, role, hard);
        if (!fits && !ClassCanPlay(bot->getClass(), role, hard))
            continue;

        // A bot of a player's guild is not changed to join: another one is picked instead.
        if (bot->GetGuildId() &&
            !CoaGuildRecruitRules::MayTake(true, fits, CoaRecruitNeedsRebuild(
                master, bot, CoaGuildRecruitRules::LevelRange(levelTolerance))) &&
            CoaRecruitGuildProtected(master, bot, noInstance, realGuilds))
            continue;

        bool const sameMap = bot->GetMap() == master->GetMap();
        float const distance = sameMap ? master->GetDistance(bot) : 0.0f;
        // A bot close to the master's level needs no rebuild below, and keeps its own gear.
        uint32 const levelGap = uint32(std::abs(int32(bot->GetLevel()) - int32(master->GetLevel())));
        bool better = !chosen;
        if (!better && sameMap != chosenSameMap)
            better = sameMap;
        else if (!better && fits != chosenFits)
            better = fits;
        else if (!better && levelGap != chosenLevelGap)
            better = levelGap < chosenLevelGap;
        else if (!better)
            better = sameMap && distance < chosenDistance;

        if (better)
        {
            chosen = bot;
            chosenSameMap = sameMap;
            chosenFits = fits;
            chosenLevelGap = levelGap;
            chosenDistance = distance;
        }
    }

    return chosen;
}

// Takes off the tank stances a bot wears (its own lasting auras raising its threat): one recruited
// to heal or deal damage kept the one it wore before, and pulled the monsters off the tank.
void DropThreatStances(Player* bot)
{
    std::vector<uint32> worn;
    for (auto const& [id, application] : bot->GetAppliedAuras())
    {
        Aura const* aura = application->GetBase();
        SpellInfo const* info = aura->GetSpellInfo();
        if (aura->GetCasterGUID() != bot->GetGUID() || info->IsPassive() || aura->GetMaxDuration() >= 0)
            continue;
        for (SpellEffectInfo const& effect : info->Effects)
            if (effect.IsAura() && effect.ApplyAuraName == SPELL_AURA_MOD_THREAT && effect.CalcValue() > 0)
            {
                worn.push_back(info->Id);
                break;
            }
    }
    for (uint32 spellId : worn)
        bot->RemoveAurasDueToSpell(spellId);
}

void CoaRestoreAncestralCombat(Player* bot)
{
    static constexpr uint32 AncestralCombat = 801782;
    if (!sPlayerbotAIConfig.coaAncestralCombatFix || !bot || bot->getClass() != CLASS_BARBARIAN || !bot->IsAlive())
        return;
    if (bot->HasSpell(AncestralCombat) && !bot->HasAura(AncestralCombat))
        bot->AddAura(AncestralCombat, bot);
}

bool PrepareCoaRecruit(Player* master, Player* chosen, CoaRole role, bool chosenFits, uint32 levelTolerance,
                       std::string& message, bool guildActivity)
{
    // Recruiting never changes a bot of a player's guild (FindCoaRecruit leaves out one that would be): checked before
    // anything below touches it.
    CoaGuildRecruitRules::RealGuilds realGuilds;
    bool const guildProtected = CoaRecruitGuildProtected(master, chosen, guildActivity, realGuilds);
    if (guildProtected)
    {
        levelTolerance = CoaGuildRecruitRules::LevelRange(levelTolerance);
        if (!CoaGuildRecruitRules::MayTake(true, chosenFits, CoaRecruitNeedsRebuild(master, chosen, levelTolerance)))
        {
            message = chosen->GetName() + " is of a player's guild and keeps its level and specialization.";
            return false;
        }
    }
    // At the master's level, down as well as up. CoA scales every creature to the highest level
    // player in its sight, so a level 42 tank beside a level 22 player turns every pull into a
    // skull. The bot is rebuilt the way a random bot is - gear, talents and spells of that level -
    // rather than merely relabelled, which would leave it in gear it could no longer wear.
    // The dungeon finder takes no one under level 15: a level 14 bot recruited for a level 15 player kept the group
    // out of the queue (Server Manager, 11/10). Under that line the bot is rebuilt at the master's level too, and so
    // is one under a master at the realm's level cap: a level 58 or 59 bot kept the group out of the end-game
    // dungeons the finder only opens to everyone at the cap.
    // A Warcraft Reborn bot changes tree first: a rebuild below then gears it for that tree, and one not rebuilt only
    // takes what suits its new role better.
    bool const hard = role == CoaRole::Tank && CoaHardContent(master);
    bool const switchedTree = !chosenFits && IsStockClass(chosen->getClass());
    if (switchedTree)
    {
        if (!SwitchStockSpec(chosen, role))
        {
            message = "Could not give " + chosen->GetName() + " talents to play " + RoleName(role) + ".";
            return false;
        }
        chosenFits = true;
    }
    // A Wildcard Hero of another role drafts a build of this one, its gear picked below or by the rebuild.
    bool const redrafted = !chosenFits && IsWildcardHeroBot(chosen);
    if (redrafted)
    {
        std::string error;
        if (!SetWildcardRole(chosen, role, false, error))
        {
            message = "Could not draft " + chosen->GetName() + " a build to play " + RoleName(role) + ": " + error + ".";
            return false;
        }
        chosenFits = true;
    }
    bool rebuilt = false;

    if (CoaRecruitNeedsRebuild(master, chosen, levelTolerance))
    {
        if (CoaRecruitKeepsLevel(master, chosen))
        {
            message = std::string("No bot of your level is available ") + CoaKeptLevelMode() + ".";
            return false;
        }
        uint32 const level = master->GetLevel();
        sRandomPlayerbotMgr.SetValue(chosen, "level", level);
        PlayerbotFactory factory(chosen, level);
        factory.Randomize(false);
        rebuilt = true;
        // The rebuild picks a specialization of its own: whether it still plays the role is
        // decided below, on what it holds now.
        chosenFits = FitsRole(chosen, role, hard);
    }
    // Rebuilt or not, no spell rank above the level it plays at.
    PlayerbotFactory::DropCoaRanksAbove(chosen, chosen->GetLevel());

    if (!chosenFits && IsWildcardHeroBot(chosen))
    {
        // Rebuilt at the master's level, the Hero rolled a build of another role.
        message = chosen->GetName() + " rolled a build for another role.";
        return false;
    }
    if (redrafted && !rebuilt)
        PlayerbotFactory(chosen, chosen->GetLevel()).InitEquipment(true);

    if (IsStockClass(chosen->getClass()))
    {
        if (!chosenFits)
        {
            message = "Could not give " + chosen->GetName() + " talents to play " + RoleName(role) + ".";
            return false;
        }
        if (switchedTree)
        {
            if (!rebuilt)
                PlayerbotFactory(chosen, chosen->GetLevel()).InitEquipment(true);
            if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(chosen))
                botAI->ResetStrategies();
        }
    }
    else if (!chosenFits)
    {
        // Keep the array alive: a reference into the temporary would dangle.
        std::array<std::vector<uint32>, 3> const byRole = SpecializationsByRole(chosen->getClass(), hard);
        std::vector<uint32> const& candidates = byRole[uint8(role)];
        uint32 const specialization = candidates.empty() ? 0 : candidates[urand(0, candidates.size() - 1)];
        if (!specialization || !SwitchAscensionSpecialization(chosen, specialization))
        {
            message = "Could not give " + chosen->GetName() + " a specialization.";
            return false;
        }

        // A recruit is chosen as explicitly as "talents spec": recorded the same way, or the
        // strategy reset below would hand the bot straight back its earlier specialization.
        if (sRandomPlayerbotMgr.IsRandomBot(chosen))
            sRandomPlayerbotMgr.SetValue(chosen, "coa_manual_spec", specialization);

        // Its gear was chosen for the specialization it had: a Venomancer made a healer kept the
        // strength and stamina of a tank, not a point of intellect (healer trial of 21/09).
        if (PlayerbotFactory::MayGearItself(chosen))
            PlayerbotFactory(chosen, chosen->GetLevel()).InitEquipment(false);
    }
    else if (!guildProtected && CoaSpecNeedsShootingWeapon(chosen) && PlayerbotFactory::MayGearItself(chosen))
    {
        // A bot geared before the rule still holds a wand or an idol and cannot fire its shots.
        Item const* ranged = chosen->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED);
        // Only that slot is looked at again: with no bow to be had, the rest of its gear stays as it is.
        if (CoaRangedSlotCannotShoot(chosen, ranged ? ranged->GetTemplate() : nullptr))
            PlayerbotFactory(chosen, chosen->GetLevel()).InitEquipment(true, false, EQUIPMENT_SLOT_RANGED);
    }

    // Points for every level it just skipped.
    ApplyCoaTalents(chosen);

    if (role != CoaRole::Tank)
        DropThreatStances(chosen);

    return true;
}

bool CoaCanSwitchRole(Player* bot, CoaRole role)
{
    return bot && !IsWildcardHeroBot(bot) && (FitsRole(bot, role) || ClassCanPlay(bot->getClass(), role));
}

bool CoaSwitchRole(Player* bot, CoaRole role)
{
    if (!bot || IsWildcardHeroBot(bot))
        return false;
    if (FitsRole(bot, role))
        return true;
    if (!ClassCanPlay(bot->getClass(), role))
        return false;

    if (IsStockClass(bot->getClass()))
    {
        if (!SwitchStockSpec(bot, role))
            return false;
    }
    else
    {
        // Keep the array alive: a reference into the temporary would dangle.
        std::array<std::vector<uint32>, 3> const byRole = SpecializationsByRole(bot->getClass());
        std::vector<uint32> const& specs = byRole[uint8(role)];
        uint32 const specialization = specs.empty() ? 0 : specs[urand(0, specs.size() - 1)];
        if (!specialization || !SwitchAscensionSpecialization(bot, specialization))
            return false;
        // Recorded like "talents spec", or the next strategy reset hands the earlier specialization back.
        if (sRandomPlayerbotMgr.IsRandomBot(bot))
            sRandomPlayerbotMgr.SetValue(bot, "coa_manual_spec", specialization);
        ApplyCoaTalents(bot);
    }

    if (role != CoaRole::Tank)
        DropThreatStances(bot);
    if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot))
        botAI->ResetStrategies();
    // A main tank turned damage dealer hands the flag over; the raid panel shows the new role.
    CoaQueueMainTankSync(bot);
    return FitsRole(bot, role);
}

void CoaLeaveBattlegroundQueues(Player* bot)
{
    if (!bot || bot->InBattleground())
        return;
    for (uint8 slot = 0; slot < PLAYER_MAX_BATTLEGROUND_QUEUES; ++slot)
    {
        BattlegroundQueueTypeId const queue = bot->GetBattlegroundQueueTypeId(slot);
        if (queue == BATTLEGROUND_QUEUE_NONE)
            continue;
        bot->RemoveBattlegroundQueueId(queue);
        sBattlegroundMgr->GetBattlegroundQueue(queue).RemovePlayer(bot->GetGUID(), true);
    }
    // And the Dungeon Finder queue it may have joined alone: the group tags as a whole.
    if (!bot->GetGroup() || !bot->GetGroup()->isLFGGroup())
        sLFGMgr->LeaveAllLfgQueues(bot->GetGUID(), false);
    if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot))
    {
        botAI->GetAiObjectContext()->GetValue<uint32>("bg type")->Set(0);
        botAI->GetAiObjectContext()->GetValue<uint32>("bg role")->Set(0);
        botAI->GetAiObjectContext()->GetValue<uint32>("arena type")->Set(0);
    }
}

void CoaDropForeignInstanceBinds(Player* bot, Player* master)
{
    if (!bot || !master || !sRandomPlayerbotMgr.IsRandomBot(bot))
        return;
    for (uint8 difficulty = 0; difficulty < MAX_DIFFICULTY; ++difficulty)
    {
        std::vector<InstanceSave*> foreign;
        for (auto const& [mapId, bind] : sInstanceSaveMgr->PlayerGetBoundInstances(bot->GetGUID(), Difficulty(difficulty)))
            if (bind.save && !(bind.save->GetMapId() == master->GetMapId() &&
                               bind.save->GetInstanceId() == master->GetInstanceId()))
                foreign.push_back(bind.save);
        for (InstanceSave* save : foreign)
            sInstanceSaveMgr->PlayerUnbindInstance(bot->GetGUID(), save->GetMapId(), save->GetDifficulty(), true, bot);
    }
}

bool CoaInOtherInstance(Player* bot, Player* master)
{
    return bot && master && bot->GetMapId() == master->GetMapId() && bot->GetInstanceId() != master->GetInstanceId();
}

bool RecruitCoaBot(Player* master, CoaRole role, std::string& message, uint8 classId, uint32 onlyGuildId, bool noInstance)
{
    Group* group = master->GetGroup();
    if (group && group->IsFull())
    {
        message = "Your group is full.";
        return false;
    }

    if (classId && !ClassCanPlay(classId, role))
    {
        message = "A " + ClassName(classId) + " cannot play " + RoleName(role) + ".";
        return false;
    }
    if (classId && role == CoaRole::Tank && CoaHardContent(master) && !ClassCanPlay(classId, role, true))
    {
        message = "A " + ClassName(classId) + " tanks in normal dungeons only.";
        return false;
    }

    bool chosenFits = false;
    Player* chosen = FindCoaRecruit(master, role, classId, {}, chosenFits, 0, onlyGuildId, noInstance);
    if (!chosen)
    {
        if (CoaRecruitKeepsLevels(master))
        {
            message = std::string("No free bot of your level is available ") + CoaKeptLevelMode() + ".";
            return false;
        }
        message = classId ? "No free " + ClassName(classId) + " bot of your faction to play " + RoleName(role) + "."
                          : std::string("No free bot able to play ") + RoleName(role) + ".";
        return false;
    }

    if (!PrepareCoaRecruit(master, chosen, role, chosenFits, 0, message, noInstance))
        return false;

    if (!group)
    {
        group = new Group();
        if (!group->Create(master))
        {
            delete group;
            message = "Could not create a group.";
            return false;
        }
        sGroupMgr->AddGroup(group);
    }

    if (!group->AddMember(chosen))
    {
        message = "Could not add " + chosen->GetName() + " to the group.";
        return false;
    }
    CoaLeaveBattlegroundQueues(chosen);
    CoaDropForeignInstanceBinds(chosen, master);

    // After joining the group, so the bot may enter the master's dungeon instance.
    // Into the master's instance, or to its dungeon's door when the instance does not take it (RC11e).
    CoaBringBotToLeader(chosen, master, "recruit");

    if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(chosen))
    {
        botAI->SetMaster(master);
        botAI->ResetStrategies();
    }

    LOG_INFO("playerbots", "coa: {} recruited {} (class {}, level {}, specialization {}) as {}",
             master->GetName(), chosen->GetName(), chosen->getClass(), chosen->GetLevel(),
             GetAscensionActiveSpecialization(chosen), RoleName(role));

    message = JoinsAsText(chosen, role);
    return true;
}

bool CoaPrepareInvitedBot(Player* master, Player* bot, std::string& message)
{
    message.clear();
    if (!sPlayerbotAIConfig.coaLiveInviteFinderLevel || !master || !bot || !IsRealPlayer(master))
        return true;
    uint32 const maxLevel = sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL);
    using CoaFinderLevelRules::Invited;
    Invited const what = CoaFinderLevelRules::ForInvite(
        CoaFinderLevelRules::BlocksFinder(master->GetLevel(), bot->GetLevel(), maxLevel), sRandomPlayerbotMgr.IsRandomBot(bot),
        CoaRecruitKeepsLevel(master, bot));
    uint32 const wasLevel = bot->GetLevel();
    CoaGuildRecruitRules::RealGuilds realGuilds;
    if (what == Invited::Rebuild && CoaRecruitGuildProtected(master, bot, false, realGuilds))
    {
        message = CoaGuildRecruitRules::Refusal(bot->GetName(), wasLevel, master->GetLevel() >= maxLevel,
                                                uint8(master->GetSession()->GetSessionDbLocaleIndex()));
        return false;
    }
    message = CoaFinderLevelRules::Text(what, bot->GetName(), wasLevel, master->GetLevel(), maxLevel, CoaKeptLevelMode());
    if (what != Invited::Rebuild)
        return what != Invited::Refuse;
    // As a bot of the SquidBots bar: its own role kept, rebuilt at the player's level (only the finder's line counts).
    std::string error;
    if (!PrepareCoaRecruit(master, bot, GetCoaRole(bot), true, 255, error) || bot->GetLevel() == wasLevel)
    {
        message = bot->GetName() + " is level " + std::to_string(wasLevel) + ": it declines, as " +
                  CoaFinderLevelRules::Why(master->GetLevel(), maxLevel) + (error.empty() ? "." : " (" + error + ").");
        return false;
    }
    return true;
}

void CoaAnnounceJoin(Player* bot, Player* master)
{
    if (!bot || !master || !master->GetSession() || !IsAscensionCustomClassId(bot->getClass()))
        return;
    ChatHandler(master->GetSession()).SendSysMessage(JoinsAsText(bot, GetCoaRole(bot)));
}

namespace
{
// Raids built by ".playerbots coa raid", and the member each one's main tank flag was given to by the module: only
// those are kept in step with the roles. A flag a player set by hand, a Dungeon Clear raid and an ordinary group are
// never touched (RC11 review, point 2).
std::mutex CoaRaidLock;
std::unordered_map<ObjectGuid, ObjectGuid> CoaRaidFlag;   // group -> member flagged by the module (empty: none yet)

bool IsCoaRaid(ObjectGuid group, ObjectGuid* flagged = nullptr)
{
    std::lock_guard<std::mutex> guard(CoaRaidLock);
    auto const itr = CoaRaidFlag.find(group);
    if (itr == CoaRaidFlag.end())
        return false;
    if (flagged)
        *flagged = itr->second;
    return true;
}
}  // namespace

namespace
{
// A far teleport stuck longer than this (its acknowledgement never handled) is finished before teleporting again.
constexpr time_t StuckTeleportSeconds = 10;
constexpr float RegroupDistance = 40.0f;

struct PendingRegroup
{
    ObjectGuid group;
    ObjectGuid leader;
    uint32 dueMs;
    uint8 left;
};
std::mutex RegroupLock;
std::vector<PendingRegroup> PendingRegroups;
// Logins asked for a raid bot found offline: three at most per bot, so a bot that cannot log in is not asked forever.
std::unordered_map<ObjectGuid, uint8> RegroupLogins;

// Only the bot's own binds to another copy of the leader's map (as summon does for that map); never a player's.
void DropOtherCopyBinds(Player* bot, Player* leader)
{
    if (!sRandomPlayerbotMgr.IsRandomBot(bot) || !leader->GetMap()->IsDungeon())
        return;
    for (uint8 difficulty = 0; difficulty < MAX_DIFFICULTY; ++difficulty)
    {
        std::vector<InstanceSave*> other;
        for (auto const& [mapId, bind] : sInstanceSaveMgr->PlayerGetBoundInstances(bot->GetGUID(), Difficulty(difficulty)))
            if (bind.save && bind.save->GetMapId() == leader->GetMapId() &&
                bind.save->GetInstanceId() != leader->GetInstanceId())
                other.push_back(bind.save);
        for (InstanceSave* save : other)
            sInstanceSaveMgr->PlayerUnbindInstance(bot->GetGUID(), save->GetMapId(), save->GetDifficulty(), true, bot);
    }
}
}  // namespace

// The outdoor door of the leader's dungeon (its "go back" area trigger), when the leader is in a dungeon.
static AreaTriggerTeleport const* LeaderDungeonDoor(Player* leader)
{
    return leader->GetMap()->IsDungeon() ? sObjectMgr->GetGoBackTrigger(leader->GetMapId()) : nullptr;
}

CoaBringResult CoaBringBotToLeader(Player* bot, Player* leader, char const* what, bool forceFar)
{
    AreaTriggerTeleport const* door = LeaderDungeonDoor(leader);
    // A raid larger than the cap of the leader's 5-player dungeon never goes in: it would fill the instance and lock the
    // leader out ("instance is full" at Blackrock Depths, test humain 07/11); its bots wait at the door (RC11f).
    Group* group = leader->GetGroup();
    InstanceMap* instance = leader->GetMap()->ToInstanceMap();
    // A bot already inside the leader's instance is brought to the leader there, never sent out (RC11g).
    bool const inLeaderInstance = bot->IsInWorld() && bot->GetMapId() == leader->GetMapId() &&
                                  bot->GetInstanceId() == leader->GetInstanceId();
    bool const tooSmall = !inLeaderInstance && instance && !instance->IsRaid() && group &&
                          group->GetMembersCount() > instance->GetMaxPlayers();
    bool const otherInstance = forceFar || CoaInOtherInstance(bot, leader);
    if (!tooSmall)
    {
        // Always into the leader's instance first: a bot standing at the door of the leader's raid (Blackrock Mountain
        // for Molten Core) is brought in, not left outside (RC11e skipped it silently).
        DropOtherCopyBinds(bot, leader);
        if (bot->IsInWorld())
            bot->GetMotionMaster()->Clear();
        if (bot->TeleportTo(leader->GetMapId(), leader->GetPositionX(), leader->GetPositionY(), leader->GetPositionZ(),
                            leader->GetOrientation(), 0, nullptr, otherInstance))
            return CoaBringResult::Sent;
    }
    char const* why = tooSmall ? "the raid is larger than the instance" : "the instance refused it";
    if (!door)
    {
        LOG_WARN("playerbots", "coa regroup: {} ({}) from map {} to map {}: TeleportTo refused", bot->GetName(), what,
                 bot->GetMapId(), leader->GetMapId());
        return CoaBringResult::Refused;
    }
    // Already at the door after a refusal: no second door teleport.
    if (!forceFar && bot->IsInWorld() && bot->GetMapId() == door->target_mapId &&
        bot->GetExactDist(door->target_X, door->target_Y, door->target_Z) <= RegroupDistance)
    {
        LOG_WARN("playerbots", "coa regroup: {} ({}) waits at the entrance of map {}: {}", bot->GetName(), what,
                 leader->GetMapId(), why);
        return CoaBringResult::AtDoor;
    }
    if (bot->IsInWorld())
        bot->GetMotionMaster()->Clear();
    if (bot->TeleportTo(door->target_mapId, door->target_X, door->target_Y, door->target_Z, door->target_Orientation, 0,
                        nullptr, forceFar))
    {
        LOG_WARN("playerbots", "coa regroup: {} ({}) to the entrance of map {} (map {}): {}", bot->GetName(), what,
                 leader->GetMapId(), door->target_mapId, why);
        return CoaBringResult::ToDoor;
    }
    LOG_WARN("playerbots", "coa regroup: {} ({}) from map {} to map {}: {}, and the entrance refused it too", bot->GetName(),
             what, bot->GetMapId(), leader->GetMapId(), why);
    return CoaBringResult::Refused;
}

uint32 CoaRegroupRaid(Player* leader)
{
    Group* group = leader ? leader->GetGroup() : nullptr;
    if (!group || !CoaIsBuiltRaid(group) || !group->IsLeader(leader->GetGUID()) || GET_PLAYERBOT_AI(leader) ||
        leader->InBattleground() || !leader->IsInWorld())
        return 0;
    uint32 sent = 0;
    // Members of the raid that are not in the world: a random bot logged out while in the raid (test humain 07/11:
    // 9 bots logged out at the same second, still members, never in a regroup line) is logged in again; it is brought
    // by the next check. Every member left out is said, with its reason.
    uint32 loggedIn = 0;
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
    {
        if (ObjectAccessor::FindConnectedPlayer(slot.guid))
            continue;
        if (sRandomPlayerbotMgr.IsRandomBot(slot.guid.GetCounter()))
        {
            uint8 tries = 0;
            {
                std::lock_guard<std::mutex> guard(RegroupLock);
                tries = ++RegroupLogins[slot.guid];
            }
            if (tries > 3)
            {
                LOG_WARN("playerbots", "coa regroup: {} is offline: left out after 3 logins", slot.name);
                continue;
            }
            LOG_WARN("playerbots", "coa regroup: {} is offline: logged in again ({}/3)", slot.name, tries);
            sRandomPlayerbotMgr.AddPlayerBot(slot.guid, 0);
            ++loggedIn;
        }
        else
            LOG_WARN("playerbots", "coa regroup: {} is offline (not a random bot): left out", slot.name);
    }
    if (loggedIn)
        CoaScheduleRegroup(group->GetGUID(), leader->GetGUID());
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* bot = ref->GetSource();
        if (!bot || bot == leader)
            continue;
        PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
        if (!botAI)
        {
            LOG_WARN("playerbots", "coa regroup: {} left out: a player, not a bot", bot->GetName());
            continue;
        }
        if (bot->InBattleground() || bot->InArena())
        {
            LOG_WARN("playerbots", "coa regroup: {} left out: in a battleground or an arena", bot->GetName());
            continue;
        }
        // A teleport whose acknowledgement never came (far: a map change; near: within the map), finished here (world
        // thread, a bot only) when the bot is out of every map or the teleport is over 10 seconds old.
        if (bot->IsBeingTeleported())
        {
            bool const farTeleport = bot->IsBeingTeleportedFar();
            time_t const since = time(nullptr) - (farTeleport ? bot->GetSemaphoreTeleportFar() : bot->GetSemaphoreTeleportNear());
            // A near teleport with the bot out of every map (test humain 07/11, RC11e: 4 bots, 31 then 39 s) is never
            // acknowledged: HandleTeleportAck's near branch needs the bot in the world. It is replaced by a far teleport
            // to the leader (Player::TeleportTo's far branch takes a bot out of the world, as after any map change; the
            // worldport acknowledgement then puts it in the leader's map), world thread, a bot only (RC11f).
            if (!farTeleport && !bot->IsInWorld() && since > StuckTeleportSeconds)
            {
                LOG_WARN("playerbots", "coa regroup: {} stuck in a near teleport out of the world for {} s: far teleport "
                         "instead", bot->GetName(), uint32(since));
                CoaBringResult const result = CoaBringBotToLeader(bot, leader, "stuck near teleport", true);
                if (result == CoaBringResult::Sent || result == CoaBringResult::ToDoor)
                    ++sent;
                continue;
            }
            if (!bot->IsInWorld() || since > StuckTeleportSeconds)
            {
                LOG_WARN("playerbots", "coa regroup: {} stuck in a {} teleport for {} s (in world {}): finished",
                         bot->GetName(), farTeleport ? "far" : "near", uint32(since), bot->IsInWorld() ? 1 : 0);
                botAI->HandleTeleportAck();
            }
            if (bot->IsBeingTeleported())
            {
                LOG_WARN("playerbots", "coa regroup: {} left out: still teleporting ({} s)", bot->GetName(), uint32(since));
                continue;
            }
        }
        if (!bot->IsInWorld())
        {
            LOG_WARN("playerbots", "coa regroup: {} left out: not in the world", bot->GetName());
            continue;
        }
        if (bot->GetMapId() == leader->GetMapId() && bot->GetInstanceId() == leader->GetInstanceId() &&
            bot->IsWithinDist(leader, RegroupDistance))
            continue;
        if (bot->isDead() && sPlayerbotAIConfig.reviveBotWhenSummoned == 2)
        {
            bot->ResurrectPlayer(1.0f, false);
            bot->SpawnCorpseBones();
        }
        CoaBringResult const result = CoaBringBotToLeader(bot, leader, "regroup");
        if (result == CoaBringResult::Sent || result == CoaBringResult::ToDoor)
            ++sent;
    }
    return sent;
}

void CoaScheduleRegroup(ObjectGuid group, ObjectGuid leader)
{
    std::lock_guard<std::mutex> guard(RegroupLock);
    // One check at a time per raid.
    for (PendingRegroup const& entry : PendingRegroups)
        if (entry.group == group)
            return;
    PendingRegroups.push_back({ group, leader, getMSTime() + 5000, 2 });
}

void CoaRegroupUpdate()
{
    std::vector<PendingRegroup> due;
    uint32 const now = getMSTime();
    {
        std::lock_guard<std::mutex> guard(RegroupLock);
        if (PendingRegroups.empty())
            return;
        for (auto itr = PendingRegroups.begin(); itr != PendingRegroups.end();)
            if (int32(now - itr->dueMs) >= 0)
            {
                due.push_back(*itr);
                itr = PendingRegroups.erase(itr);
            }
            else
                ++itr;
    }
    for (PendingRegroup& entry : due)
    {
        // GUIDs only, looked up again: a disbanded group or a leader gone drops the entry.
        Player* leader = ObjectAccessor::FindConnectedPlayer(entry.leader);
        Group* group = leader ? leader->GetGroup() : nullptr;
        if (!group || group->GetGUID() != entry.group)
            continue;
        uint32 const sent = CoaRegroupRaid(leader);
        if (sent)
            LOG_WARN("playerbots", "coa regroup: raid of {}: {} recruit(s) brought again", leader->GetName(), sent);
        if (--entry.left)
        {
            entry.dueMs = now + 10000;
            std::lock_guard<std::mutex> guard(RegroupLock);
            bool pending = false;
            for (PendingRegroup const& other : PendingRegroups)
                pending = pending || other.group == entry.group;
            if (!pending)
                PendingRegroups.push_back(entry);
        }
    }
}

bool CoaIsBuiltRaid(Group const* group)
{
    return group && IsCoaRaid(group->GetGUID());
}

void CoaSyncMainTankFlag(Group* group, bool assignIfNone)
{
    if (!group || group->isLFGGroup() || group->isBGGroup() || group->isBFGroup())
        return;
    if (assignIfNone)
    {
        // Built (or built again) by the raid command: a flag a bot already carries is the builder's (raids built before
        // RC11 flagged a bot that may no longer tank); a player's flag stays the player's.
        ObjectGuid botFlag;
        for (Group::MemberSlot const& slot : group->GetMemberSlots())
            if (slot.flags & MEMBER_FLAG_MAINTANK)
                if (Player* member = ObjectAccessor::FindConnectedPlayer(slot.guid); member && GET_PLAYERBOT_AI(member))
                    botFlag = slot.guid;
        std::lock_guard<std::mutex> guard(CoaRaidLock);
        ObjectGuid& ours = CoaRaidFlag[group->GetGUID()];
        if (!ours)
            ours = botFlag;
    }
    ObjectGuid ours;
    if (!IsCoaRaid(group->GetGUID(), &ours))
        return;
    std::vector<ObjectGuid> guids;
    std::vector<CoaMainTankSeat> seats;
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
    {
        Player* member = ObjectAccessor::FindConnectedPlayer(slot.guid);
        bool const bot = member && GET_PLAYERBOT_AI(member);
        bool const flagged = (slot.flags & MEMBER_FLAG_MAINTANK) != 0;
        // A flag the module did not give is a player's choice (set by hand): the whole sync stops there.
        if (flagged && slot.guid != ours)
            return;
        guids.push_back(slot.guid);
        // A tank by specialization or, for a bot, by its combat strategy (as the Main Tank bar sees it).
        bool const tank = member && (RoleOfMember(member) == CoaRole::Tank || (bot && PlayerbotAI::IsTank(member)));
        seats.push_back({ bot, tank, member && member->IsAlive(), flagged });
    }
    // The raid panel shows the role each bot of the built raid plays now.
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
        if (Player* member = ObjectAccessor::FindConnectedPlayer(slot.guid); member && GET_PLAYERBOT_AI(member))
        {
            CoaRole const role = RoleOfMember(member);
            uint8 const roles = role == CoaRole::Tank   ? lfg::PLAYER_ROLE_TANK
                                : role == CoaRole::Heal ? lfg::PLAYER_ROLE_HEALER
                                                        : lfg::PLAYER_ROLE_DAMAGE;
            if (slot.roles != roles)
                group->SetLfgRoles(slot.guid, roles);
        }
    int const holder = CoaMainTankFlagHolder(seats, assignIfNone);
    for (size_t i = 0; i < seats.size(); ++i)
    {
        bool const want = int(i) == holder;
        if (seats[i].flagged != want)
        {
            group->SetGroupMemberFlag(guids[i], want, MEMBER_FLAG_MAINTANK);
            LOG_INFO("playerbots", "coa: main tank flag {} {} (group {})", want ? "to" : "off",
                     guids[i].ToString(), group->GetGUID().ToString());
        }
    }
    std::lock_guard<std::mutex> guard(CoaRaidLock);
    CoaRaidFlag[group->GetGUID()] = holder >= 0 ? guids[holder] : ObjectGuid::Empty;
}

bool CoaQueueMainTankSync(Player* bot)
{
    if (!bot || !bot->GetGroup())
        return false;
    // Group flags and roles are sent to every member, some on other maps: world thread only (the map thread crash of
    // 06/11). The bot is looked up again there, still in a group.
    auto op = std::make_unique<WorldThreadCallOperation>(bot->GetGUID(), "CoaMainTankSync", [](Player* player)
    {
        CoaSyncMainTankFlag(player->GetGroup(), false);
        return true;
    });
    return PlayerbotWorldThreadProcessor::instance().QueueOperation(std::move(op));
}

bool RecruitCoaRaid(Player* master, uint32 size, uint32 tanks, uint32 heals, std::string& message, uint32 preferGuildId)
{
    size = std::clamp<uint32>(size ? size : 25, 6, MAXRAIDSIZE);
    CoaRaidRoles(size, tanks, heals);

    if (master->InBattleground() || master->InArena())
    {
        message = "Not in a battleground.";
        return false;
    }

    Group* group = master->GetGroup();
    if (group && (group->isLFGGroup() || group->isBGGroup() || group->isBFGroup()))
    {
        message = "Leave the Dungeon Finder or battleground group first.";
        return false;
    }
    if (group && !group->IsLeader(master->GetGUID()))
    {
        message = "Only the group leader can build a raid.";
        return false;
    }
    if (!group)
    {
        group = new Group();
        if (!group->Create(master))
        {
            delete group;
            message = "Could not create a group.";
            return false;
        }
        sGroupMgr->AddGroup(group);
    }
    if (!group->isRaidGroup())
        group->ConvertToRaid();

    // The members already there count: a tank or a healer already in the group is one less to find.
    std::array<uint32, 3> wanted = { 0, tanks, heals };
    std::map<uint8, uint32> classCount;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        if (Player* member = ref->GetSource())
        {
            ++classCount[member->getClass()];
            uint8 role = uint8(RoleOfMember(member));
            // A player counts as the role chosen in the group (Dungeon Finder roles) when there is one.
            if (!GET_PLAYERBOT_AI(member))
            {
                uint8 chosen = 0;
                for (Group::MemberSlot const& slot : group->GetMemberSlots())
                    if (slot.guid == member->GetGUID())
                        chosen = slot.roles;
                if (chosen & lfg::PLAYER_ROLE_TANK)
                    role = uint8(CoaRole::Tank);
                else if (chosen & lfg::PLAYER_ROLE_HEALER)
                    role = uint8(CoaRole::Heal);
                else if (chosen & lfg::PLAYER_ROLE_DAMAGE)
                    role = uint8(CoaRole::Dps);
            }
            if (role != uint8(CoaRole::Dps) && wanted[role])
                --wanted[role];
        }
    uint32 const members = group->GetMembersCount();
    if (members >= size)
    {
        message = "Your raid already has " + std::to_string(members) + " members.";
        return false;
    }
    uint32 const free = size - members;
    wanted[uint8(CoaRole::Tank)] = std::min(wanted[uint8(CoaRole::Tank)], free);
    wanted[uint8(CoaRole::Heal)] = std::min(wanted[uint8(CoaRole::Heal)], free - wanted[uint8(CoaRole::Tank)]);
    wanted[uint8(CoaRole::Dps)] = free - wanted[uint8(CoaRole::Tank)] - wanted[uint8(CoaRole::Heal)];

    // Classes taken in turn, the least represented first, so that 15 damage dealers are not 15 of a kind.
    std::mt19937 shuffler(urand(0, 0x7FFFFFFF));
    std::array<uint32, 3> got = {};
    std::string stopped;
    for (CoaRole role : { CoaRole::Tank, CoaRole::Heal, CoaRole::Dps })
    {
        for (uint32 i = 0; i < wanted[uint8(role)]; ++i)
        {
            std::vector<uint8> classes;
            for (uint8 classId = CLASS_WARRIOR; classId < COA_END_CLASS; ++classId)
                if (ClassCanPlay(classId, role))
                    classes.push_back(classId);
            std::shuffle(classes.begin(), classes.end(), shuffler);
            std::stable_sort(classes.begin(), classes.end(),
                             [&classCount](uint8 a, uint8 b) { return classCount[a] < classCount[b]; });

            bool recruited = false;
            std::string reason;
            bool const noInstance = preferGuildId != 0;
            // The guild activities: a bot of the player's guild first, of any class that can play the role.
            if (preferGuildId)
                for (uint8 classId : classes)
                    if (RecruitCoaBot(master, role, reason, classId, preferGuildId, true))
                    {
                        ++classCount[classId];
                        recruited = true;
                        break;
                    }
            if (!recruited)
                for (uint8 classId : classes)
                    if (RecruitCoaBot(master, role, reason, classId, 0, noInstance))
                    {
                        ++classCount[classId];
                        recruited = true;
                        break;
                    }
            if (!recruited)
            {
                stopped += " No free bot left to play " + std::string(RoleName(role)) + ".";
                break;
            }
            ++got[uint8(role)];
        }
    }

    // The raid panel counts tanks and healers from the group roles, and one tank carries the main tank flag: without
    // it, the first living tank in member order (newest first) was main tank, another one from one fight to the next
    // (the off-tank's ogre went to Maulgar, ladiabale, Gruul 2.4). A dead main tank hands over to the next living tank
    // (PlayerbotAI::GetMainTankGuid); a main tank that is no longer a tank hands the flag over (CoaSyncMainTankFlag).
    CoaSyncMainTankFlag(group, true);
    // Recruits that did not reach the player (a teleport refused or never finished) are brought again 5 and 15
    // seconds later, in the world thread (RC11c, test humain 07/11: a third of a raid left in the open world).
    CoaScheduleRegroup(group->GetGUID(), master->GetGUID());

    LOG_INFO("playerbots", "coa: {} built a raid of {}: {} tanks, {} healers, {} damage dealers recruited",
             master->GetName(), size, got[uint8(CoaRole::Tank)], got[uint8(CoaRole::Heal)], got[uint8(CoaRole::Dps)]);

    message = "Raid: " + std::to_string(got[uint8(CoaRole::Tank)]) + " tanks, " +
              std::to_string(got[uint8(CoaRole::Heal)]) + " healers and " + std::to_string(got[uint8(CoaRole::Dps)]) +
              " damage dealers joined (" + std::to_string(group->GetMembersCount()) + "/" + std::to_string(size) + ").";
    message += stopped;
    return got[0] + got[1] + got[2] > 0;
}

/*
 * Bots that answer "lfg bot heal" in a chat channel.
 *
 * A player who says "lfg bot heal", "lfg bot tank dps", "lfg bot" (every role), "lfg bot tinker heal" (a CoA
 * class by its full name, CoaLfgChatRules.h)... in one of the chat
 * channels the realm lists (AiPlayerbot.CoaLfgChannels) is whispered by free random bots able to play
 * those roles: two healers, two tanks, three damage dealers by default, each with its class,
 * specialization and level. The player invites the ones it wants; an invited bot joins at once,
 * teleports next to the player, and follows and fights as any bot of the group. Made for realms where
 * /who hides the bots, so that a player without GM commands can still find a healer or a tank.
 *
 * An offer holds for AiPlayerbot.CoaLfgOfferMinutes: meanwhile the bot is offered to nobody else and
 * accepts that player's invitation whatever its own invitation rules. Every
 * AiPlayerbot.CoaLfgAnnounceMinutes the realm is reminded how to ask.
 */
namespace
{
struct CoaLfgSettings
{
    bool enabled = true;
    std::vector<std::string> channels = { "zone", "newcomers", "world", "lookingforgroup", "general" };  // lower case
    bool requireBotWord = true;
    std::array<uint32, 3> offers = { 3, 2, 2 };  // by CoaRole: dps, tank, heal
    uint32 levelRange = 2;
    uint32 offerSeconds = 2 * MINUTE;
    uint32 cooldownSeconds = 30;
    uint32 classCooldownSeconds = 60;
    uint32 announceSeconds = 10 * MINUTE;
    std::string announce;
};

struct CoaLfgOffer
{
    ObjectGuid player;
    time_t until = 0;
};

std::mutex LfgLock;
CoaLfgSettings LfgSettings;
std::unordered_map<ObjectGuid, CoaLfgOffer> LfgOffers;  // by bot
std::map<std::pair<ObjectGuid, uint8>, time_t> LfgAsked;  // by player and role: when it last asked
std::map<std::pair<uint32, uint8>, time_t> LfgClassAsked;  // by account and class: when it last got an offer

std::string LowerCase(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return text;
}

std::string Trimmed(std::string const& text)
{
    std::size_t const first = text.find_first_not_of(" \t");
    if (first == std::string::npos)
        return "";
    return text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

void LoadLfgSettings()
{
    CoaLfgSettings settings;
    settings.enabled = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaLfgBots", true);
    settings.channels.clear();
    std::istringstream names(sConfigMgr->GetOption<std::string>("AiPlayerbot.CoaLfgChannels", "Zone,Newcomers,World,LookingForGroup,General"));
    for (std::string name; std::getline(names, name, ',');)
        if (!Trimmed(name).empty())
            settings.channels.push_back(LowerCase(Trimmed(name)));
    settings.requireBotWord = sConfigMgr->GetOption<bool>("AiPlayerbot.CoaLfgRequireBotWord", true);
    settings.offers[uint8(CoaRole::Dps)] = sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaLfgDpsOffers", 3);
    settings.offers[uint8(CoaRole::Tank)] = sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaLfgTankOffers", 2);
    settings.offers[uint8(CoaRole::Heal)] = sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaLfgHealOffers", 2);
    for (uint32& count : settings.offers)
        count = std::min<uint32>(count, 5);
    settings.levelRange = sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaLfgLevelRange", 2);
    settings.offerSeconds = sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaLfgOfferMinutes", 2) * MINUTE;
    settings.cooldownSeconds = sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaLfgCooldown", 15);
    settings.classCooldownSeconds = sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaLfgClassCooldown", 60);
    settings.announceSeconds = sConfigMgr->GetOption<uint32>("AiPlayerbot.CoaLfgAnnounceMinutes", 10) * MINUTE;
    settings.announce = sConfigMgr->GetOption<std::string>("AiPlayerbot.CoaLfgAnnounceText", "");

    std::lock_guard<std::mutex> guard(LfgLock);
    LfgSettings = settings;
}

CoaLfgSettings Settings()
{
    std::lock_guard<std::mutex> guard(LfgLock);
    return LfgSettings;
}

// "General - Elwynn Forest" is heard when "General" is listed.
bool Listened(CoaLfgSettings const& settings, Channel* channel)
{
    std::string const name = LowerCase(channel->GetName());
    for (std::string const& listened : settings.channels)
        if (name.rfind(listened, 0) == 0)
            return true;
    return false;
}

std::vector<CoaLfgAsk> Asked(CoaLfgSettings const& settings, std::string const& message)
{
    return CoaLfgAsks(CoaParseLfgRequest(message), settings.requireBotWord);
}

// The mark before the offer of a bot of the player's guild: the tabard icon of the gossip windows, then a space.
constexpr char const* CoaLfgGuildMark = "|TInterface\\GossipFrame\\TabardGossipIcon:14:14|t ";

std::string OfferText(Player* bot, CoaRole role)
{
    std::string const level = std::to_string(bot->GetLevel());
    std::string const className = ClassName(bot->getClass());
    CoaSpecStrategy const* spec = GetCoaSpecStrategyFor(bot);
    std::string const specName = spec && spec->specName ? spec->specName
                                 : IsStockClass(bot->getClass()) ? SpecName(bot)
                                                                 : className;

    std::vector<std::string> lines;
    switch (role)
    {
        case CoaRole::Heal:
            lines = {
                "Healer here! Level " + level + " " + className + " (" + specName + "), ready to go. Invite me if you need heals!",
                className + " healer, Level " + level + ". Mana full, bandages packed. Invite me!",
                "Level " + level + " " + specName + " " + className + " looking for a group. I heal, I'll keep your tank alive.",
                "Need heals? Level " + level + " " + className + " (" + specName + ") at your service. Just invite me.",
            };
            break;
        case CoaRole::Tank:
            lines = {
                "Tank " + className + " Level " + level + " (" + specName + ") available if you need one!",
                "Level " + level + " " + className + " tank here, I'll hold the aggro. Invite me.",
                specName + " " + className + ", Level " + level + ". Point me at the boss and invite me!",
                "Need a tank? Level " + level + " " + className + " ready to pull. Send me an invite.",
            };
            break;
        default:
            lines = {
                "DPS " + className + " Level " + level + " (" + specName + ") ready to go!",
                "Level " + level + " " + className + " here, I hit things hard. Invite me.",
                specName + " " + className + ", Level " + level + ", looking for a group. Invite me!",
                "Need damage? Level " + level + " " + className + " at your service, invite me.",
            };
            break;
    }
    return lines[urand(0, lines.size() - 1)];
}

std::string AnnounceText(CoaLfgSettings const& settings)
{
    if (!settings.announce.empty())
        return settings.announce;

    std::string where;
    for (std::size_t i = 0; i < settings.channels.size() && i < 2; ++i)
    {
        std::string name = settings.channels[i];
        if (name == "lookingforgroup")
            name = "LookingForGroup";
        else if (name == "zone")
            name = "Zone";
        else if (!name.empty())
            name[0] = char(std::toupper(static_cast<unsigned char>(name[0])));
        where += (where.empty() ? "" : " or ") + name;
    }
    return "|cff66ccff[SquidBots]|r Need a healer, a tank or damage? Say |cffffff00lfg bot heal|r, "
           "|cffffff00lfg bot tank|r, |cffffff00lfg bot dps|r or a class: |cffffff00lfg bot tinker heal|r in the " +
           where + " channel, then invite the bots that whisper you.";
}
}  // namespace

void CoaLfgHeard(Player* player, std::string const& message, Channel* channel)
{
    if (!player || !channel || GET_PLAYERBOT_AI(player))
        return;

    // With the module switched off (AiPlayerbot.Enabled = 0, another bot system in charge), no bot answers.
    CoaLfgSettings const settings = Settings();
    if (!sPlayerbotAIConfig.enabled || !settings.enabled || !Listened(settings, channel))
        return;

    std::vector<CoaLfgAsk> const asks = Asked(settings, message);
    if (asks.empty())
        return;

    ChatHandler chat(player->GetSession());
    time_t const now = time(nullptr);
    uint32 const account = player->GetSession()->GetAccountId();
    std::vector<CoaRole> roles;
    std::vector<CoaLfgAsk> classAsks;
    auto addRole = [](std::vector<CoaRole>& list, CoaRole role)
    {
        if (std::find(list.begin(), list.end(), role) == list.end())
            list.push_back(role);
    };
    for (CoaLfgAsk const& ask : asks)
    {
        if (ask.classId)
            classAsks.push_back(ask);
        else
            addRole(roles, CoaRole(ask.role));
    }

    std::set<ObjectGuid> skip;
    std::vector<CoaRole> wanted;
    {
        std::lock_guard<std::mutex> guard(LfgLock);
        // A class request waits AiPlayerbot.CoaLfgClassCooldown per account and class; meanwhile its role is asked.
        std::vector<CoaLfgAsk> allowed;
        for (CoaLfgAsk const& ask : classAsks)
        {
            auto const asked = LfgClassAsked.find({ account, ask.classId });
            time_t const last = asked == LfgClassAsked.end() ? 0 : asked->second;
            if (CoaLfgClassAskAllowed(last, now, settings.classCooldownSeconds))
            {
                allowed.push_back(ask);
                continue;
            }
            chat.SendSysMessage(CoaLfgClassWaitText(ClassName(ask.classId),
                                                    uint32(time_t(settings.classCooldownSeconds) - (now - last))));
            if (ask.role != CoaLfgAnyRole)
                addRole(roles, CoaRole(ask.role));
        }
        classAsks = allowed;

        // The wait is per role: asking for a tank and then for a healer works, asking twice for the
        // same role in a row does not.
        for (CoaRole const role : roles)
        {
            auto const asked = LfgAsked.find({ player->GetGUID(), uint8(role) });
            if (asked == LfgAsked.end() || now - asked->second >= time_t(settings.cooldownSeconds))
            {
                LfgAsked[{ player->GetGUID(), uint8(role) }] = now;
                wanted.push_back(role);
            }
        }
        if (wanted.empty() && classAsks.empty())
        {
            chat.SendSysMessage("The bots already heard you: invite the ones that whispered you, or ask again in a moment.");
            return;
        }

        for (auto itr = LfgOffers.begin(); itr != LfgOffers.end();)
        {
            if (itr->second.until < now)
                itr = LfgOffers.erase(itr);
            else
            {
                // A bot offered to someone else stays theirs; one offered to this player may be offered again.
                if (itr->second.player != player->GetGUID())
                    skip.insert(itr->first);
                ++itr;
            }
        }
    }

    if (player->GetGroup() && player->GetGroup()->IsFull())
    {
        chat.SendSysMessage("Your group is full.");
        return;
    }

    auto offer = [&](CoaRole role, uint8 classId) -> uint32
    {
        uint32 const count = classId ? CoaLfgClassOffers : settings.offers[uint8(role)];
        std::set<uint8> classes;
        uint32 offered = 0;
        for (uint32 attempt = 0; offered < count && attempt < count * 4; ++attempt)
        {
            bool fits = false;
            // "Play with your guild", on Squid World and in self-found mode (where a bot keeps its level,
            // CoaRecruitKeepsLevels): a bot of the player's guild able to play the role comes first, as in the guild
            // activities of the addon (RecruitCoaRaid's preferGuildId); the other bots only once the guild has none
            // left. Elsewhere, and for a player without a guild, the search is the one of 3.6.0: a guild bot far
            // from the player's level would be rebuilt at it.
            Player* bot = nullptr;
            if (uint32 const guildId = CoaRecruitKeepsLevels(player) ? player->GetGuildId() : 0)
                bot = FindCoaRecruit(player, role, classId, skip, fits, settings.levelRange, guildId);
            if (!bot)
                bot = FindCoaRecruit(player, role, classId, skip, fits, settings.levelRange);
            if (!bot)
                break;
            skip.insert(bot->GetGUID());

            // Different classes to choose from, as long as there are some.
            if (!classId && classes.count(bot->getClass()) && attempt < count * 2)
                continue;

            std::string reason;
            if (!PrepareCoaRecruit(player, bot, role, fits, settings.levelRange, reason))
                continue;

            {
                std::lock_guard<std::mutex> guard(LfgLock);
                LfgOffers[bot->GetGUID()] = { player->GetGUID(), now + time_t(settings.offerSeconds) };
            }
            classes.insert(bot->getClass());
            ++offered;
            // A bot of the player's guild says so with the guild's tabard icon before its offer, on every realm (it
            // only informs: the guild comes first in the search on Squid World and in self-found mode only). The addon
            // SquidBots Lite reads the same icon to draw its "G" on the offer.
            std::string offerText = OfferText(bot, role);
            if (player->GetGuildId() && bot->GetGuildId() == player->GetGuildId())
                offerText = CoaLfgGuildMark + offerText;
            bot->Whisper(offerText, LANG_UNIVERSAL, player);
            LOG_INFO("playerbots", "coa lfg: {} offered to {} as {} (class {}, level {}{})", bot->GetName(),
                     player->GetName(), RoleName(role), bot->getClass(), bot->GetLevel(),
                     classId ? ", class asked" : "");
        }
        return offered;
    };

    // A class with no free bot for the role falls back to the role, said to the player.
    for (CoaLfgAsk const& ask : classAsks)
    {
        std::string const className = ClassName(ask.classId);
        std::vector<CoaRole> const tryRoles = ask.role == CoaLfgAnyRole
                                                  ? std::vector<CoaRole>{ CoaRole::Tank, CoaRole::Heal, CoaRole::Dps }
                                                  : std::vector<CoaRole>{ CoaRole(ask.role) };
        bool playable = false;
        uint32 offered = 0;
        for (CoaRole const role : tryRoles)
        {
            if (!ClassCanPlay(ask.classId, role))
                continue;
            playable = true;
            if ((offered = offer(role, ask.classId)))
                break;
        }
        if (offered)
        {
            std::lock_guard<std::mutex> guard(LfgLock);
            LfgClassAsked[{ account, ask.classId }] = now;
            continue;
        }
        if (ask.role == CoaLfgAnyRole)
        {
            chat.PSendSysMessage(playable ? "No free {} bot right now." : "No {} bot can join on this realm.", className);
            continue;
        }
        CoaRole const role = CoaRole(ask.role);
        if (playable)
            chat.PSendSysMessage("No free {} bot can play {} right now: other {} bots are asked instead.", className,
                                 RoleName(role), RoleName(role));
        else
            chat.PSendSysMessage("A {} cannot play {}: other {} bots are asked instead.", className, RoleName(role),
                                 RoleName(role));
        addRole(wanted, role);
    }

    for (CoaRole const role : wanted)
    {
        if (offer(role, 0))
            continue;
        if (CoaRecruitKeepsLevels(player))
            chat.PSendSysMessage("No free bot of your level can play {} {}.", RoleName(role), CoaKeptLevelMode());
        else
            chat.PSendSysMessage("No free bot can play {} right now.", RoleName(role));
    }
}

bool CoaLfgOfferedToOther(Player* bot, Player* player)
{
    if (!bot)
        return false;
    std::lock_guard<std::mutex> guard(LfgLock);
    auto const offer = LfgOffers.find(bot->GetGUID());
    return offer != LfgOffers.end() && offer->second.until >= time(nullptr) &&
           (!player || offer->second.player != player->GetGUID());
}

bool CoaLfgTakeOffer(Player* bot, Player* inviter)
{
    if (!bot || !inviter)
        return false;

    std::lock_guard<std::mutex> guard(LfgLock);
    auto const offer = LfgOffers.find(bot->GetGUID());
    if (offer == LfgOffers.end() || offer->second.player != inviter->GetGUID() || offer->second.until < time(nullptr))
        return false;
    LfgOffers.erase(offer);
    return true;
}

namespace
{
class CoaLfgWorldScript : public WorldScript
{
public:
    CoaLfgWorldScript() : WorldScript("CoaLfgWorldScript", { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_UPDATE }) {}

    void OnAfterConfigLoad(bool /*reload*/) override { LoadLfgSettings(); }
    void OnStartup() override { LoadLfgSettings(); }

    void OnUpdate(uint32 diff) override
    {
        sinceAnnounce += diff;
        if (sinceAnnounce < 10 * IN_MILLISECONDS)
            return;

        CoaLfgSettings const settings = Settings();
        if (!sPlayerbotAIConfig.enabled || !settings.enabled || !settings.announceSeconds ||
            sinceAnnounce < settings.announceSeconds * IN_MILLISECONDS)
            return;

        sinceAnnounce = 0;
        // To each real player: ChatHandler(nullptr).SendWorldText sends to its own session only, and
        // with none the server crashed (22/09 09:57).
        std::string const text = AnnounceText(settings);
        for (auto const& [id, session] : sWorldSessionMgr->GetAllSessions())
        {
            Player* player = session ? session->GetPlayer() : nullptr;
            if (player && player->IsInWorld() && !GET_PLAYERBOT_AI(player))
                ChatHandler(session).SendSysMessage(text);
        }
    }

private:
    uint32 sinceAnnounce = 0;
};
}  // namespace

void AddSC_coa_lfg()
{
    new CoaLfgWorldScript();
}
