/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_PLAYERBOTFACTORY_H
#define PLAYERBOTS_PLAYERBOTFACTORY_H

#include "InventoryAction.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include <string>
#include <utility>

class Item;

namespace Trainer
{
    class Trainer;
    struct Spell;
}

struct ItemTemplate;

struct EnchantTemplate
{
    uint8 ClassId;
    uint8 SpecId;
    uint32 SpellId;
    uint8 SlotId;
};

typedef std::vector<EnchantTemplate> EnchantContainer;

// TODO: more spec/role
/* classid+talenttree
enum spec : uint8
{
    WARRIOR ARMS = 10,
    WARRIOR FURY = 11,
    WARRIOR PROT = 12,
    ROLE_HEALER = 1,
    ROLE_MDPS = 2,
    ROLE_CDPS = 3,
};
*/

/*enum roles : uint8
{
    ROLE_TANK   = 0,
    ROLE_HEALER = 1,
    ROLE_MDPS   = 2,
    ROLE_CDPS   = 3
};*/

class PlayerbotFactory
{
public:
    PlayerbotFactory(Player* bot, uint32 level, uint32 itemQuality = 0, uint32 gearScoreLimit = 0);

    static ObjectGuid GetRandomBot();
    // CoA 3.3.1: a random bot with a profession the bots no longer have changes it (CoaEconomy::Professions).
    static bool RetireProfessions(Player* bot);
    static void Init();
    void Refresh();
    void Randomize(bool incremental);
    static std::list<uint32> classQuestIds;
    void ClearEverything();
    void InitSkills();

    static uint32 tradeSkills[];
    static float CalculateEnchantScore(uint32 enchant_id, Player* bot);
    uint32 InitTalentsTree(bool incremental = false, bool use_template = true, bool reset = false);
    static void InitTalentsBySpecNo(Player* bot, int specNo, bool reset);
    static void InitTalentsByParsedSpecLink(Player* bot, std::vector<std::vector<uint32>> parsedSpecLink, bool reset);
    void InitAvailableSpells();
    // The trainer spells InitAvailableSpells would still teach this bot now, without teaching them (the check of
    // AiPlayerbot.CoaLive.TrainerDedup, ".bot trainercheck"). 0 when the class's trainers are not cached yet.
    static uint32 CountTeachableSpells(Player* bot);
    // What IsTrainerSpellAllowedForBot reads of the bot, once for a whole list of spells. Not kept past that list.
    struct BotTrades
    {
        explicit BotTrades(Player* bot);
        bool randomBot;
        uint16 firstSkill = 0;
        uint16 secondSkill = 0;
    };
    static bool IsTrainerSpellAllowedForBot(Player* bot, Trainer::Trainer const* trainer,
                                             Trainer::Spell const* trainerSpell);
    static bool IsTrainerSpellAllowedForBot(Player* bot, Trainer::Trainer const* trainer,
                                             Trainer::Spell const* trainerSpell, BotTrades const& trades);
    void InitClassSpells();
    void InitSpecialSpells();
    // onlySlot: with an EquipmentSlots value, that slot alone is looked at.
    void InitEquipment(bool incremental, bool second_chance = false, int32 onlySlot = -1);
    // Gear without its random parts (the quality lowered by RandomGearLoweringChance, the items skipped
    // at random): every bot of a class and specialization gets the same items, for the test benches.
    void SetDeterministic(bool on) { deterministic = on; }
    bool IsDeterministic() const { return deterministic; }
    // Gives an equipped item its random property or suffix (the item mods follow). A direct creation (starter kit,
    // quest item, BiS command) gets none from the core: RollRandomProperty rolls it as the core does at a vendor.
    static void SetRandomProperty(Player* bot, Item* item, int32 randomPropertyId);
    static void RollRandomProperty(Player* bot, Item* item);
    // The main hand weapon of the bot's starting outfit (CoA kit for a CoA class, CharStartOutfit otherwise), 0 if
    // none (CoaStarterWeapon).
    static uint32 StarterWeaponOf(Player* bot);
    // A random bot whose level went down after it got its gear loses the equipped items whose required level is
    // above its own (alts are players' characters: never touched). Returns how many.
    static uint32 UnequipAboveLevel(Player* bot);
    // A CoA bot under level 5 left naked by an older version gets its class starter kit back.
    static void DressNakedCoaStarter(Player* bot);
    // Takes off the CoA spell ranks above `level`: the core grants them on the way up only, so a bot
    // brought down in level kept the ranks of the level it had. Returns how many were removed.
    static uint32 DropCoaRanksAbove(Player* bot, uint32 level);
    // Player::removeSpell() never makes the rank below active again: it stays learnt but inactive, and
    // "spell id" skips inactive ranks, so the bot no longer finds the spell by name until its next login.
    // Makes the highest rank left of each chain active again, as a login would. Returns how many.
    static uint32 ReactivateHighestRanks(Player* bot);
    // The lowest level a player of the bot's CoA class is granted that spell at, by the core's tables or
    // the class trainers; NoCoaGrantLevel when none of them knows it.
    static constexpr uint32 NoCoaGrantLevel = 0xFFFF;
    static uint32 CoaGrantLevel(Player* bot, uint32 spellId);
    // A spell of another class's skill lines, for a CoA class bot: the core hands CoA classes the class
    // quests of the class they fall back on (a Knight of Xoroth takes warrior quests), and with them
    // that class's spells (Berserker Stance from "The Affray", jealous-sound #5714).
    static bool IsCoaForeignClassSpell(Player* bot, uint32 spellId);
    static bool IsCoaWorldforged(uint32 itemId);
    void InitPet();
    void InitAmmo();
    // AiPlayerbot.CoaRecruit.KeepRealGuildBots: a random bot in a guild with a player's character. No upkeep empties its
    // bags, changes its gear, its enchantments or its level: it grows by playing. False within an OrderScope.
    static bool IsGuildKeptBot(Player* bot);
    // A player asked for new gear (autogear, init=...): the bots of a player's guild obey as the others, on this thread
    // until the end of the scope.
    struct OrderScope
    {
        OrderScope();
        ~OrderScope();
        OrderScope(OrderScope const&) = delete;
        OrderScope& operator=(OrderScope const&) = delete;
    };
    static uint32 CalcMixedGearScore(uint32 gs, uint32 quality);
    static bool MayGearItself(Player* bot);
    // A self-found random bot (CoaSelfFoundBotsPercent) of level 10 or more wearing at most one piece was raised by
    // Randomize and left naked by the bug fixed on 22/12, it never lived self-found: true if it is one (and geared
    // once for its level here). The random bots of the showcase realms wear 9 pieces or more from level 10.
    static bool GearCoaNakedSelfFoundBot(Player* bot);
    // The test of GearCoaNakedSelfFoundBot alone; Randomize gears such a bot too.
    static bool IsCoaNakedSelfFoundBot(Player* bot);
    // AiPlayerbot.CoaSelfFound applies at this level (no gear made, no level given).
    static bool SelfFoundAt(uint32 level);
    // AiPlayerbot.CoaSelfFoundBotsPercent (0-100): a random bot of that share, from level 10, wears only what it finds.
    // The share is fixed by the guid, so a bot stays in it or out of it across restarts.
    static bool IsSelfFoundBot(Player* bot);
    static bool IsSelfFoundGuid(ObjectGuid::LowType guid);
    static constexpr uint32 SELF_FOUND_BOTS_MIN_LEVEL = 10;
    // An item of the honor quartermasters or with resilience.
    static bool IsCoaPvpItem(ItemTemplate const* proto);
    static void DestroyEquippedGear(Player* bot);
    static void AutoGear(Player* bot, uint32 itemQuality, uint32 ilvl, bool incremental, bool secondChance = false,
                        bool applyFinishers = true);
    void InitPetTalents();
    void CleanupConsumables();
    void InitReagents();
    void InitConsumables();
    void InitPotions();
    void InitGlyphs(bool increment = false);
    void InitFood();
    void InitMounts();
    void InitBags(bool destroyOld = true);
    void ApplyEnchantAndGemsNew(bool destroyOld = true);
    void InitInstanceQuests();
    void UnbindInstance();
    void InitKeyring();
    void InitReputation();
    void InitAttunementQuests();
    void InitGuild();

    // Highest item level InitEquipment takes, whatever the quality (0 = no limit).
    uint32 maxItemLevel = 0;
    // PvP gear: an item with resilience is preferred over any without (CoaUpdateGear).
    bool preferResilience = false;

private:
    enum class ProfessionSpecializationSpell : uint32
    {
        Weapon = 9787,
        Armor = 9788,
        Hammer = 17040,
        Axe = 17041,
        Sword = 17039,

        LearnWeapon = 9789,
        LearnArmor = 9790,
        LearnHammer = 39099,
        LearnAxe = 39098,
        LearnSword = 39097,

        Dragon = 10656,
        Elemental = 10658,
        Tribal = 10660,

        LearnDragon = 10657,
        LearnElemental = 10659,
        LearnTribal = 10661,

        Spellfire = 26797,
        Mooncloth = 26798,
        Shadoweave = 26801,

        Goblin = 20222,
        Gnomish = 20219,

        LearnGoblin = 20221,
        LearnGnomish = 20220,

        LearnSpellfire = 26796,
        LearnMooncloth = 26799,
        LearnShadoweave = 26800,

        Transmute = 28672,
        Elixir = 28677,
        Potion = 28675,

        LearnTransmute = 28674,
        LearnElixir = 28678,
        LearnPotion = 28676
    };

    enum class ProfessionRollType : uint32
    {
        Random = 1,
        Class = 2
    };

    struct WeightedProfessionPair
    {
        uint16 firstSkill;
        uint16 secondSkill;
        uint32 weight;
    };

    void Prepare();
    // void InitSecondEquipmentSet();
    // void InitEquipmentNew(bool incremental);
    bool CanEquipItem(ItemTemplate const* proto);
    bool CanEquipUnseenItem(uint8 slot, uint16& dest, uint32 item);
    static bool IsPrimaryTradeSkill(uint16 skillId);
    static bool IsSecondaryTradeSkill(uint16 skillId);
    static uint16 GetTrainerSpellTradeSkill(Trainer::Spell const* trainerSpell);
    static bool IsGatheringTradeSkill(uint16 skillId);
    static bool IsCraftingTradeSkill(uint16 skillId);
    static uint32 GetProfessionStarterSpell(uint16 skillId);
    static std::vector<WeightedProfessionPair> GetClassProfessionPairs(Player* bot);
    static std::vector<WeightedProfessionPair> GetRandomProfessionPairs();
    static std::pair<uint16, uint16> ChooseProfessionPair(std::vector<WeightedProfessionPair> const& professionPairs);
    static uint16 ChooseComplementaryProfession(
        std::vector<WeightedProfessionPair> const& professionPairs, uint16 existingSkill);
    static uint16 ChooseSingleProfession(std::vector<WeightedProfessionPair> const& professionPairs);
    static uint32 GetStoredOrRandomValue(Player* bot, std::string const& key, uint32 minValue, uint32 maxValue);
    static bool HasAnySpell(Player* bot, std::vector<uint32> const& spells);
    static bool LearnProfessionSpecialization(Player* bot,
                                             ProfessionSpecializationSpell knownSpell,
                                             ProfessionSpecializationSpell learnSpell);
    void InitTradeSkills();
    void InitTradeSpecializations();
    bool InitAlchemySpecialization();
    bool InitEngineeringSpecialization();
    bool InitLeatherworkingSpecialization();
    bool InitTailoringSpecialization();
    bool InitBlacksmithingSpecialization();
    void UpdateTradeSkills();
    void SetRandomSkill(uint16 id);
    void ClearSpells();
    void ClearSkills();
    void InitTalents(uint32 specNo);
    void InitTalentsByTemplate(uint32 specNo);
    void InitQuests(std::list<uint32>& questMap, bool withRewardItem = true);
    void ClearInventory();
    void ClearEquippedItems();  // the worn gear only, the bags kept (KeepsBags)
    void ClearAllItems();
    void ResetQuests();

    std::vector<uint32> GetCurrentGemsCount();
    bool CanEquipArmor(ItemTemplate const* proto);
    bool CanEquipWeapon(ItemTemplate const* proto);
    static void BuildCcBreakTrinketCache();
    uint8 GetPreferredArmorType(uint8 cls);
    void EnchantItem(Item* item);
    void AddItemStats(uint32 mod, uint8& sp, uint8& ap, uint8& tank);
    bool CheckItemStats(uint8 sp, uint8 ap, uint8 tank);
    void CancelAuras();
    bool IsDesiredReplacement(Item* item);
    void InitInventory();
    void InitInventoryTrade();
    void InitInventoryEquip();
    void InitInventorySkill();
    Item* StoreItem(uint32 itemId, uint32 count);
    void InitImmersive();
    static void AddPrevQuests(uint32 questId, std::list<uint32>& questIds);
    void LoadEnchantContainer();
    void ApplyEnchantTemplate();
    void ApplyEnchantTemplate(uint8 spec);
    std::vector<InventoryType> GetPossibleInventoryTypeListBySlot(EquipmentSlots slot);
    void IterateItems(IterateItemsVisitor* visitor, IterateItemsMask mask = ITERATE_ITEMS_IN_BAGS);
    void IterateItemsInBags(IterateItemsVisitor* visitor);
    void IterateItemsInEquip(IterateItemsVisitor* visitor);
    void IterateItemsInBank(IterateItemsVisitor* visitor);
    EnchantContainer::const_iterator GetEnchantContainerBegin() { return m_EnchantContainer.begin(); }
    EnchantContainer::const_iterator GetEnchantContainerEnd() { return m_EnchantContainer.end(); }
    // Self-found by the realm's level range or as one of the self-found random bots.
    // Within Randomize the answer taken before the bot changes level holds to the end: a random bot raised from level 1
    // to 31 was not self-found when its gear was cleared, so it is geared as usual, not left naked (22/12).
    bool SelfFound() const
    {
        return selfFoundAtStart >= 0 ? selfFoundAtStart > 0 : SelfFoundAt(level) || IsSelfFoundBot(bot);
    }
    // The bags are never emptied on a self-found realm (AiPlayerbot.CoaSelfFound = 1, any level) nor for a
    // self-found bot: it sells what it has too much of at vendors and makes do (user, 19/11).
    bool KeepsBags() const;
    // SelfFound() frozen by Randomize (-1: not frozen), for the rest of this factory's life: a caller that regears the
    // bot for its role on the same factory after Randomize (Dungeon Clear provisioning) gears it too.
    int8 selfFoundAtStart = -1;

    uint32 level;
    uint32 itemQuality;
    uint32 gearScoreLimit;
    bool deterministic = false;
    static std::list<uint32> specialQuestIds;
    static std::unordered_map<uint32, std::vector<uint32>> trainerIdCache;
    static std::vector<uint32> enchantSpellIdCache;
    static std::vector<uint32> enchantGemIdCache;
    static std::vector<uint32> ccBreakTrinketCache;

protected:
    EnchantContainer m_EnchantContainer;
    Player* bot;
    PlayerbotAI* botAI;
};

#endif
