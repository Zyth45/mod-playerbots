/*
 * Copyright (C) 2008-2010 Trinity <http://www.trinitycore.org/>
 * Copyright (C) 2005-2009 MaNGOS <http://getmangos.com/>
 * Copyright (C) 2023+ Nathan Handley <https://github.com/NathanHandley>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA
 */

#include "ObjectMgr.h"

#include "CoaEconomyConf.h"
#include "CoaEconomyData.h"
#include "CoaArtisans.h"
#include "CoaRealPrices.h"
#include "AuctionHouseMgr.h"
#include "CoaAuctionHouseBot.h"
#include "CoaMarketPrices.h"
#include "CoaLaunchCurve.h"
#include "CoaEconomyRules.h"
#include "CoaSellable.h"
#include "CoaProfessions.h"
#include "CoaItemTrail.h"
#include "AuctionHouseSearcher.h"
#include "AccountMgr.h"
#include "CharacterCache.h"
#include "PlayerbotAIConfig.h"
#include "Config.h"
#include "CryptoRandom.h"
#include "Player.h"
#include "WorldSession.h"
#include "DatabaseEnv.h"
#include "ItemTemplate.h"
#include "SharedDefines.h"
#include "SRP6.h"
#include "World.h"
#include "GameTime.h"
#include "SpellMgr.h"
#include "AscensionBloodforging.h"
#include "AscensionItemScalingPolicy.h"
#include <algorithm>
#include <cmath>

#include <set>
#include <unordered_map>

using namespace std;

// The two item source queries the auction house bot used to read from the core's
// WorldDatabase (WORLD_SEL_AUCTION_BOT_ITEM_SOURCES / _VANILLA_SOURCES), now kept here
// so the bot no longer needs a core patch. Same SQL text.
namespace
{
    constexpr char const* ItemSourcesQuery =
        "SELECT Item FROM creature_loot_template WHERE Reference = 0 AND QuestRequired = 0 "
        "UNION SELECT Item FROM gameobject_loot_template WHERE Reference = 0 AND QuestRequired = 0 "
        "UNION SELECT Item FROM reference_loot_template WHERE Reference = 0 AND QuestRequired = 0 "
        "UNION SELECT Item FROM fishing_loot_template WHERE Reference = 0 AND QuestRequired = 0 "
        "UNION SELECT Item FROM skinning_loot_template WHERE Reference = 0 AND QuestRequired = 0 "
        "UNION SELECT Item FROM item_loot_template WHERE Reference = 0 AND QuestRequired = 0 "
        "UNION SELECT Item FROM disenchant_loot_template WHERE Reference = 0 AND QuestRequired = 0 "
        "UNION SELECT Item FROM prospecting_loot_template WHERE Reference = 0 AND QuestRequired = 0 "
        "UNION SELECT Item FROM milling_loot_template WHERE Reference = 0 AND QuestRequired = 0 "
        "UNION SELECT Item FROM pickpocketing_loot_template WHERE Reference = 0 AND QuestRequired = 0 "
        "UNION SELECT item FROM npc_vendor";

    // Items with a source in the original game's world (maps, creatures up to level 63, vendors, nodes,
    // fishing, and what disenchanting, prospecting and milling of level 60 items give).
    constexpr char const* VanillaSourcesQuery =
        "SELECT l.Item FROM creature_loot_template l JOIN (SELECT ct.lootid, ct.skinloot, ct.pickpocketloot FROM "
        "creature_template ct WHERE (ct.maxlevel <= 63 AND EXISTS (SELECT 1 FROM creature c WHERE c.id = ct.entry"
        " AND c.map IN "
        "(0,1,33,34,36,43,47,48,70,90,109,129,189,209,229,230,289,309,329,349,369,389,409,429,469,509,531))) OR "
        "(ct.maxlevel <= 25 AND EXISTS (SELECT 1 FROM creature c WHERE c.id = ct.entry AND c.map = 530))) v ON "
        "l.Entry = v.lootid WHERE l.Reference = 0 UNION SELECT r.Item FROM creature_loot_template l JOIN (SELECT "
        "ct.lootid, ct.skinloot, ct.pickpocketloot FROM creature_template ct WHERE (ct.maxlevel <= 63 AND EXISTS "
        "(SELECT 1 FROM creature c WHERE c.id = ct.entry AND c.map IN "
        "(0,1,33,34,36,43,47,48,70,90,109,129,189,209,229,230,289,309,329,349,369,389,409,429,469,509,531))) OR "
        "(ct.maxlevel <= 25 AND EXISTS (SELECT 1 FROM creature c WHERE c.id = ct.entry AND c.map = 530))) v ON "
        "l.Entry = v.lootid JOIN reference_loot_template r ON r.Entry = l.Reference WHERE l.Reference > 0 AND "
        "r.Reference = 0 UNION SELECT r2.Item FROM creature_loot_template l JOIN (SELECT ct.lootid, ct.skinloot, "
        "ct.pickpocketloot FROM creature_template ct WHERE (ct.maxlevel <= 63 AND EXISTS (SELECT 1 FROM creature c"
        " WHERE c.id = ct.entry AND c.map IN "
        "(0,1,33,34,36,43,47,48,70,90,109,129,189,209,229,230,289,309,329,349,369,389,409,429,469,509,531))) OR "
        "(ct.maxlevel <= 25 AND EXISTS (SELECT 1 FROM creature c WHERE c.id = ct.entry AND c.map = 530))) v ON "
        "l.Entry = v.lootid JOIN reference_loot_template r ON r.Entry = l.Reference JOIN reference_loot_template "
        "r2 ON r2.Entry = r.Reference WHERE l.Reference > 0 AND r.Reference > 0 UNION SELECT l.Item FROM "
        "skinning_loot_template l JOIN (SELECT ct.lootid, ct.skinloot, ct.pickpocketloot FROM creature_template ct"
        " WHERE (ct.maxlevel <= 63 AND EXISTS (SELECT 1 FROM creature c WHERE c.id = ct.entry AND c.map IN "
        "(0,1,33,34,36,43,47,48,70,90,109,129,189,209,229,230,289,309,329,349,369,389,409,429,469,509,531))) OR "
        "(ct.maxlevel <= 25 AND EXISTS (SELECT 1 FROM creature c WHERE c.id = ct.entry AND c.map = 530))) v ON "
        "l.Entry = v.skinloot UNION SELECT l.Item FROM pickpocketing_loot_template l JOIN (SELECT ct.lootid, "
        "ct.skinloot, ct.pickpocketloot FROM creature_template ct WHERE (ct.maxlevel <= 63 AND EXISTS (SELECT 1 "
        "FROM creature c WHERE c.id = ct.entry AND c.map IN "
        "(0,1,33,34,36,43,47,48,70,90,109,129,189,209,229,230,289,309,329,349,369,389,409,429,469,509,531))) OR "
        "(ct.maxlevel <= 25 AND EXISTS (SELECT 1 FROM creature c WHERE c.id = ct.entry AND c.map = 530))) v ON "
        "l.Entry = v.pickpocketloot UNION SELECT nv.item FROM npc_vendor nv WHERE EXISTS (SELECT 1 FROM creature c"
        " WHERE c.id = nv.entry AND c.map IN "
        "(0,1,33,34,36,43,47,48,70,90,109,129,189,209,229,230,289,309,329,349,369,389,409,429,469,509,531)) UNION "
        "SELECT l.Item FROM gameobject_loot_template l WHERE l.Reference = 0 AND l.Entry IN (SELECT gt.data1 FROM "
        "gameobject_template gt WHERE gt.type IN (3, 25) AND EXISTS (SELECT 1 FROM gameobject g WHERE g.id = "
        "gt.entry AND g.map IN "
        "(0,1,33,34,36,43,47,48,70,90,109,129,189,209,229,230,289,309,329,349,369,389,409,429,469,509,531))) UNION"
        " SELECT r.Item FROM gameobject_loot_template l JOIN reference_loot_template r ON r.Entry = l.Reference "
        "WHERE l.Reference > 0 AND l.Entry IN (SELECT gt.data1 FROM gameobject_template gt WHERE gt.type IN (3, "
        "25) AND EXISTS (SELECT 1 FROM gameobject g WHERE g.id = gt.entry AND g.map IN "
        "(0,1,33,34,36,43,47,48,70,90,109,129,189,209,229,230,289,309,329,349,369,389,409,429,469,509,531))) UNION"
        " SELECT Item FROM fishing_loot_template WHERE Entry < 3430 AND Entry NOT IN (65, 66, 67, 210, 394, 495, "
        "2817) UNION SELECT l.Item FROM prospecting_loot_template l JOIN item_template i ON i.entry = l.Entry "
        "WHERE i.ItemLevel <= 60 AND i.RequiredLevel < 58 UNION SELECT l.Item FROM milling_loot_template l JOIN "
        "item_template i ON i.entry = l.Entry WHERE i.ItemLevel <= 60 AND i.RequiredLevel < 58 UNION SELECT l.Item"
        " FROM disenchant_loot_template l JOIN item_template i ON i.DisenchantID = l.Entry WHERE i.ItemLevel <= 65"
        " AND i.RequiredLevel <= 60";
}

namespace CoaEconomy
{

// The same original-world sources, for the bots' own trade (Market/CoaSellable.cpp).
char const* OriginalWorldSourcesQuery()
{
    return VanillaSourcesQuery;
}

// CoA Economy: only goods a CoA player could really sell. Off unless
// AiPlayerbot.CoaEconomy.Filter.Enable = 1; each rule then has its own key (on by default).
//   Deprecated   ITEM_FLAG_DEPRECATED items (cannot be equipped or used).
//   Bloodforged  Bloodforged variants (core Bloodforging::IsBloodforged): always out while
//                Bloodforged.Enable = 0; with it on, out unless Filter.AllowBloodforged = 1.
//   Worldforged  items whose description starts with the Worldforged marker.
//   ScaledEntries the generated scaled copies (ItemScaling::IsScaledEntry), not base items.
struct CoaSellableFilter
{
    bool enabled = false;
    bool deprecated = true;
    bool bloodforged = true;
    bool worldforged = true;
    bool scaled = true;
    uint32 deprecatedOut = 0;
    uint32 bloodforgedOut = 0;
    uint32 worldforgedOut = 0;
    uint32 scaledOut = 0;

    void Load()
    {
        enabled = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.Filter.Enable", true, false);
        if (!enabled)
            return;
        deprecated = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.Filter.Deprecated", true);
        worldforged = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.Filter.Worldforged", true);
        scaled = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.Filter.ScaledEntries", true);
        bool const bloodforgedOn = CoaEconomy::Conf::Get<bool>("Bloodforged.Enable", false, false);
        bool const allowBloodforged = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.Filter.AllowBloodforged", false);
        bloodforged = CoaEconomyRules::LeavesOutBloodforged(
            CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.Filter.Bloodforged", true), bloodforgedOn, allowBloodforged);
    }

    bool Keeps(ItemTemplate const& proto)
    {
        if (scaled && ItemScaling::IsScaledEntry(proto.ItemId))
        {
            ++scaledOut;
            return false;
        }
        if (deprecated && (proto.Flags & ITEM_FLAG_DEPRECATED))
        {
            ++deprecatedOut;
            return false;
        }
        if (bloodforged && Bloodforging::IsBloodforged(proto))
        {
            ++bloodforgedOut;
            return false;
        }
        if (worldforged && ItemScaling::IsWorldforgedDescription(proto.Description))
        {
            ++worldforgedOut;
            return false;
        }
        return true;
    }
};

AuctionHouseBot::AuctionHouseBot() :
    debug_Out(false),
    debug_Out_Filters(false),
    SellingBotEnabled(false),
    BuyingBotEnabled(false),
    ReturnExpiredAuctionItemsToBot(false),
    CyclesBetweenBuyActionMin(1),
    CyclesBetweenBuyAction(1),
    CyclesBetweenBuyActionMax(1),
    CyclesBetweenSellActionMin(1),
    CyclesBetweenSellAction(1),
    CyclesBetweenSellActionMax(1),
    MaxBuyoutPriceInCopper(1000000000),
    CompleteItemValueOverrideEnabled(false),
    CompleteItemValueOverrideDoApplyBidVariations(false),
    CompleteItemValueOverrideDoApplyBuyoutVariations(false),
    BuyoutVariationReducePercent(0.15f),
    BuyoutVariationAddPercent(0.25f),
    BidVariationHighReducePercent(0),
    BidVariationLowReducePercent(0.25f),
    BuyoutBelowVendorVariationAddPercentEnabled(true),
    BuyoutBelowVendorVariationAddPercent(0.25f),
    BuyingBotBuyCandidatesPerBuyCycleMin(1),
    BuyingBotBuyCandidatesPerBuyCycleMax(1),
    ListingExpireTimeInSecondsMin(900),
    ListingExpireTimeInSecondsMax(86400),
    BuyingBotAcceptablePriceModifier(1),
    BuyingBotAlwaysBidMaxCalculatedPrice(false),
    BuyingBotWillBidAgainstPlayers(false),
    BuyingBotOnlyBuyListableItems(false),
    BuyingBotMaxPurchasesPerSellerPerDay(0),
    BuyingBotInstantBids(false),
    AHCharactersGUIDsForQuery(""),
    ItemsPerCycle(75),
    DisabledItemTextFilter(true),
    DisabledRecipeProducedItemFilterEnabled(false),
    ListedItemLevelRestrictedEnabled(false),
    ListedItemLevelRestrictedUseCraftedItemForCalculation(true),
    ListedItemLevelMin(0),
    ListedItemLevelMax(999),
    ListedItemUseOrEquipRestrictedEnabled(false),
    ListedItemUseOrEquipRestrictMinLevel(0),
    ListedItemUseOrEquipRestrictMaxLevel(999),
    RandomStackRatioConsumable(1),
    RandomStackRatioContainer(1),
    RandomStackRatioWeapon(1),
    RandomStackRatioGem(1),
    RandomStackRatioArmor(1),
    RandomStackRatioReagent(1),
    RandomStackRatioProjectile(1),
    RandomStackRatioTradeGood(1),
    RandomStackRatioGeneric(1),
    RandomStackRatioRecipe(1),
    RandomStackRatioQuiver(1),
    RandomStackRatioQuest(1),
    RandomStackRatioKey(1),
    RandomStackRatioMisc(1),
    RandomStackRatioGlyph(1),
    RandomStackIncrementConsumable(1),
    RandomStackIncrementContainer(1),
    RandomStackIncrementWeapon(1),
    RandomStackIncrementGem(1),
    RandomStackIncrementArmor(1),
    RandomStackIncrementReagent(1),
    RandomStackIncrementProjectile(1),
    RandomStackIncrementTradeGood(1),
    RandomStackIncrementGeneric(1),
    RandomStackIncrementRecipe(1),
    RandomStackIncrementQuiver(1),
    RandomStackIncrementQuest(1),
    RandomStackIncrementKey(1),
    RandomStackIncrementMisc(1),
    RandomStackIncrementGlyph(1),
    MaximumStackSizeConsumable(0),
    MaximumStackSizeContainer(0),
    MaximumStackSizeWeapon(0),
    MaximumStackSizeGem(0),
    MaximumStackSizeArmor(0),
    MaximumStackSizeReagent(0),
    MaximumStackSizeProjectile(0),
    MaximumStackSizeTradeGood(0),
    MaximumStackSizeGeneric(0),
    MaximumStackSizeRecipe(0),
    MaximumStackSizeQuiver(0),
    MaximumStackSizeQuest(0),
    MaximumStackSizeKey(0),
    MaximumStackSizeMisc(0),
    MaximumStackSizeGlyph(0),
    PriceMultiplierCategoryConsumable(1),
    PriceMultiplierCategoryContainer(1),
    PriceMultiplierCategoryWeapon(1),
    PriceMultiplierCategoryGem(1),
    PriceMultiplierCategoryArmor(1),
    PriceMultiplierCategoryReagent(1),
    PriceMultiplierCategoryProjectile(1),
    PriceMultiplierCategoryTradeGood(1),
    PriceMultiplierCategoryGeneric(1),
    PriceMultiplierCategoryRecipe(1),
    PriceMultiplierCategoryQuiver(1),
    PriceMultiplierCategoryQuest(1),
    PriceMultiplierCategoryKey(1),
    PriceMultiplierCategoryMisc(1),
    PriceMultiplierCategoryGlyph(1),
    PriceMultiplierItemLevelCategoryConsumable(0),
    PriceMultiplierItemLevelCategoryContainer(0),
    PriceMultiplierItemLevelCategoryWeapon(0),
    PriceMultiplierItemLevelCategoryGem(0),
    PriceMultiplierItemLevelCategoryArmor(0),
    PriceMultiplierItemLevelCategoryReagent(0),
    PriceMultiplierItemLevelCategoryProjectile(0),
    PriceMultiplierItemLevelCategoryTradeGood(0),
    PriceMultiplierItemLevelCategoryGeneric(0),
    PriceMultiplierItemLevelCategoryRecipe(0),
    PriceMultiplierItemLevelCategoryQuiver(0),
    PriceMultiplierItemLevelCategoryQuest(0),
    PriceMultiplierItemLevelCategoryKey(0),
    PriceMultiplierItemLevelCategoryMisc(0),
    PriceMultiplierItemLevelCategoryGlyph(0),
    PriceMultiplierQualityPoor(1),
    PriceMultiplierQualityNormal(1),
    PriceMultiplierQualityUncommon(1),
    PriceMultiplierQualityRare(1),
    PriceMultiplierQualityEpic(1),
    PriceMultiplierQualityLegendary(1),
    PriceMultiplierQualityArtifact(1),
    PriceMultiplierQualityHeirloom(1),
    UseItemSellPriceIfHigherThanPriceMinimumCenterBase(true),
    PriceMinimumCenterBaseConsumable(1),
    PriceMinimumCenterBaseContainer(1),
    PriceMinimumCenterBaseWeapon(1),
    PriceMinimumCenterBaseGem(1),
    PriceMinimumCenterBaseArmor(1),
    PriceMinimumCenterBaseReagent(1),
    PriceMinimumCenterBaseProjectile(1),
    PriceMinimumCenterBaseTradeGood(1),
    PriceMinimumCenterBaseGeneric(1),
    PriceMinimumCenterBaseRecipe(1),
    PriceMinimumCenterBaseQuiver(1),
    PriceMinimumCenterBaseQuest(1),
    PriceMinimumCenterBaseKey(1),
    PriceMinimumCenterBaseMisc(1),
    PriceMinimumCenterBaseGlyph(1),
    ListedItemIDRestrictedEnabled(false),
    ListedItemIDMin(0),
    ListedItemIDMax(200000),
    AdvancedListingRuleUseDropRatesEnabled(false),
    AdvancedListingRuleUseDropRatesWeaponEnabled(true),
    AdvancedListingRuleUseDropRatesArmorEnabled(true),
    AdvancedListingRuleUseDropRatesRecipeEnabled(true),
    AdvancedListingRuleUseDropRatesMinDropRate(0.005),
    LastBuyCycleCount(0),
    LastSellCycleCount(0),
    ActiveListMultipleItemID(0),
    RemainingListMultipleCount(0)
{
    AllianceConfig = FactionSpecificAuctionHouseConfig(2);
    HordeConfig = FactionSpecificAuctionHouseConfig(6);
    NeutralConfig = FactionSpecificAuctionHouseConfig(7);
}

AuctionHouseBot::~AuctionHouseBot()
{
}

uint32 AuctionHouseBot::ListingStackCap(ItemTemplate const* itemProto) const
{
    uint32 cap = 0;
    switch (itemProto->Class)
    {
        case ITEM_CLASS_CONSUMABLE:     cap = MaximumStackSizeConsumable; break;
        case ITEM_CLASS_CONTAINER:      cap = MaximumStackSizeContainer; break;
        case ITEM_CLASS_WEAPON:         cap = MaximumStackSizeWeapon; break;
        case ITEM_CLASS_GEM:            cap = MaximumStackSizeGem; break;
        case ITEM_CLASS_REAGENT:        cap = MaximumStackSizeReagent; break;
        case ITEM_CLASS_ARMOR:          cap = MaximumStackSizeArmor; break;
        case ITEM_CLASS_PROJECTILE:     cap = MaximumStackSizeProjectile; break;
        case ITEM_CLASS_TRADE_GOODS:    cap = MaximumStackSizeTradeGood; break;
        case ITEM_CLASS_GENERIC:        cap = MaximumStackSizeGeneric; break;
        case ITEM_CLASS_RECIPE:         cap = MaximumStackSizeRecipe; break;
        case ITEM_CLASS_QUIVER:         cap = MaximumStackSizeQuiver; break;
        case ITEM_CLASS_QUEST:          cap = MaximumStackSizeQuest; break;
        case ITEM_CLASS_KEY:            cap = MaximumStackSizeKey; break;
        case ITEM_CLASS_MISC:           cap = MaximumStackSizeMisc; break;
        case ITEM_CLASS_GLYPH:          cap = MaximumStackSizeGlyph; break;
        default:                        cap = 0; break;
    }
    uint32 const most = itemProto->GetMaxStackSize();
    return cap ? std::min(cap, most) : most;
}

uint32 AuctionHouseBot::RemoveOversizedStacks(AuctionHouseObject* auctionHouse, uint32 houseId)
{
    if (!auctionHouse)
        return 0;
    // 3.2.1: once a start, its listings priced at over 3 times what it would ask today (a price floor of an older
    // version: Elementium Bars at 94 g each) leave the house too.
    bool const priceSweep = PriceSweptHouses.insert(houseId).second;
    uint32 overpriced = 0;
    std::vector<AuctionEntry*> oversized;
    for (auto const& [id, auction] : auctionHouse->GetAuctions())
    {
        if (!auction || !IsHouseCharacter(auction->owner.GetCounter()))
            continue;
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(auction->item_template);
        if (!proto)
            continue;
        if (auction->itemCount > std::max<uint32>(1, ListingStackCap(proto)))
            oversized.push_back(auction);
        else if (priceSweep && CoaEconomyRules::OverpricedListing(auction->buyout, auction->itemCount,
                                                                  GetHouseLowestBuyoutPerItem(proto)))
        {
            oversized.push_back(auction);
            ++overpriced;
        }
    }
    if (oversized.empty())
        return 0;
    auto trans = CharacterDatabase.BeginTransaction();
    for (AuctionEntry* auction : oversized)
    {
        if (auction->bidder)
            sAuctionMgr->SendAuctionCancelledToBidderMail(auction, trans);  // the bid goes back to its bidder
        sAuctionMgr->RemoveAItem(auction->item_guid, true, &trans);       // the house bot's item, deleted
        auction->DeleteFromDB(trans);
        auctionHouse->RemoveAuction(auction);
    }
    CharacterDatabase.CommitTransaction(trans);
    LOG_INFO("playerbots.coa", "CoaEconomy: house bot took {} of its auctions off house {} ({} with a stack above "
             "MaxStackSize.*, {} priced over 3 times its price today)", uint32(oversized.size()), houseId,
             uint32(oversized.size()) - overpriced, overpriced);
    return uint32(oversized.size());
}

uint32 AuctionHouseBot::GetStackSizeForItem(ItemTemplate const* itemProto) const
{
    // Determine the stack ratio based on class type
    if (itemProto == NULL)
        return 1;

    uint32 stackRatio = 0;
    switch (itemProto->Class)
    {
        case ITEM_CLASS_CONSUMABLE:     stackRatio = RandomStackRatioConsumable; break;
        case ITEM_CLASS_CONTAINER:      stackRatio = RandomStackRatioContainer; break;
        case ITEM_CLASS_WEAPON:         stackRatio = RandomStackRatioWeapon; break;
        case ITEM_CLASS_GEM:            stackRatio = RandomStackRatioGem; break;
        case ITEM_CLASS_REAGENT:        stackRatio = RandomStackRatioReagent; break;
        case ITEM_CLASS_ARMOR:          stackRatio = RandomStackRatioArmor; break;
        case ITEM_CLASS_PROJECTILE:     stackRatio = RandomStackRatioProjectile; break;
        case ITEM_CLASS_TRADE_GOODS:    stackRatio = RandomStackRatioTradeGood; break;
        case ITEM_CLASS_GENERIC:        stackRatio = RandomStackRatioGeneric; break;
        case ITEM_CLASS_RECIPE:         stackRatio = RandomStackRatioRecipe; break;
        case ITEM_CLASS_QUIVER:         stackRatio = RandomStackRatioQuiver; break;
        case ITEM_CLASS_QUEST:          stackRatio = RandomStackRatioQuest; break;
        case ITEM_CLASS_KEY:            stackRatio = RandomStackRatioKey; break;
        case ITEM_CLASS_MISC:           stackRatio = RandomStackRatioMisc; break;
        case ITEM_CLASS_GLYPH:          stackRatio = RandomStackRatioGlyph; break;
        default:                        stackRatio = 0; break;
    }

    uint32 stackIncrement = 1;
    switch (itemProto->Class)
    {
        case ITEM_CLASS_CONSUMABLE:     stackIncrement = RandomStackIncrementConsumable; break;
        case ITEM_CLASS_CONTAINER:      stackIncrement = RandomStackIncrementContainer; break;
        case ITEM_CLASS_WEAPON:         stackIncrement = RandomStackIncrementWeapon; break;
        case ITEM_CLASS_GEM:            stackIncrement = RandomStackIncrementGem; break;
        case ITEM_CLASS_REAGENT:        stackIncrement = RandomStackIncrementReagent; break;
        case ITEM_CLASS_ARMOR:          stackIncrement = RandomStackIncrementArmor; break;
        case ITEM_CLASS_PROJECTILE:     stackIncrement = RandomStackIncrementProjectile; break;
        case ITEM_CLASS_TRADE_GOODS:    stackIncrement = RandomStackIncrementTradeGood; break;
        case ITEM_CLASS_GENERIC:        stackIncrement = RandomStackIncrementGeneric; break;
        case ITEM_CLASS_RECIPE:         stackIncrement = RandomStackIncrementRecipe; break;
        case ITEM_CLASS_QUIVER:         stackIncrement = RandomStackIncrementQuiver; break;
        case ITEM_CLASS_QUEST:          stackIncrement = RandomStackIncrementQuest; break;
        case ITEM_CLASS_KEY:            stackIncrement = RandomStackIncrementKey; break;
        case ITEM_CLASS_MISC:           stackIncrement = RandomStackIncrementMisc; break;
        case ITEM_CLASS_GLYPH:          stackIncrement = RandomStackIncrementGlyph; break;
        default:                        stackIncrement = 1; break;
    }
    stackIncrement = std::max(stackIncrement, (uint32)1);

    uint32 configStackSizeMax = 0;
    switch (itemProto->Class)
    {
        case ITEM_CLASS_CONSUMABLE:     configStackSizeMax = MaximumStackSizeConsumable; break;
        case ITEM_CLASS_CONTAINER:      configStackSizeMax = MaximumStackSizeContainer; break;
        case ITEM_CLASS_WEAPON:         configStackSizeMax = MaximumStackSizeWeapon; break;
        case ITEM_CLASS_GEM:            configStackSizeMax = MaximumStackSizeGem; break;
        case ITEM_CLASS_REAGENT:        configStackSizeMax = MaximumStackSizeReagent; break;
        case ITEM_CLASS_ARMOR:          configStackSizeMax = MaximumStackSizeArmor; break;
        case ITEM_CLASS_PROJECTILE:     configStackSizeMax = MaximumStackSizeProjectile; break;
        case ITEM_CLASS_TRADE_GOODS:    configStackSizeMax = MaximumStackSizeTradeGood; break;
        case ITEM_CLASS_GENERIC:        configStackSizeMax = MaximumStackSizeGeneric; break;
        case ITEM_CLASS_RECIPE:         configStackSizeMax = MaximumStackSizeRecipe; break;
        case ITEM_CLASS_QUIVER:         configStackSizeMax = MaximumStackSizeQuiver; break;
        case ITEM_CLASS_QUEST:          configStackSizeMax = MaximumStackSizeQuest; break;
        case ITEM_CLASS_KEY:            configStackSizeMax = MaximumStackSizeKey; break;
        case ITEM_CLASS_MISC:           configStackSizeMax = MaximumStackSizeMisc; break;
        case ITEM_CLASS_GLYPH:          configStackSizeMax = MaximumStackSizeGlyph; break;
        default:                        configStackSizeMax = 0; break;
    }

    if (stackRatio > urand(0, 99))
    {
        uint32 maxPossibleStackSize = itemProto->GetMaxStackSize();
        if (configStackSizeMax != 0)
            maxPossibleStackSize = std::min(configStackSizeMax, maxPossibleStackSize);
        uint32 numOfPossibleStackIncrements = (uint32)std::ceil((float)maxPossibleStackSize / (float)stackIncrement);
        uint32 numOfStacks = urand(1, numOfPossibleStackIncrements);
        uint32 randomStackSize = numOfStacks * stackIncrement;
        if (randomStackSize > maxPossibleStackSize)
            return maxPossibleStackSize;
        else
            return randomStackSize;
    }
    else
        return 1;
}

void AuctionHouseBot::CalculateItemValue(ItemTemplate const* itemProto, uint64& outBidPrice, uint64& outBuyoutPrice)
{
    if (CompleteItemValueOverrideEnabled == true)
    {
        auto it = CompleteItemValueOverrideItemListByItemID.find(itemProto->ItemId);
        if (it != CompleteItemValueOverrideItemListByItemID.end())
        {
            outBuyoutPrice = it->second;
            if (CompleteItemValueOverrideDoApplyBuyoutVariations == true)
                outBuyoutPrice = PriceRoll(outBuyoutPrice * (1.0f - BuyoutVariationReducePercent), outBuyoutPrice * (1.0f + BuyoutVariationAddPercent));

            if (CompleteItemValueOverrideDoApplyBidVariations == true)
            {
                float sellVarianceBidPriceTopPercent = 1.0f - BidVariationHighReducePercent;
                float sellVarianceBidPriceBottomPercent = 1.0f - BidVariationLowReducePercent;
                outBidPrice = PriceRoll(sellVarianceBidPriceBottomPercent * outBuyoutPrice, sellVarianceBidPriceTopPercent * outBuyoutPrice);
            }
            else
                outBidPrice = outBuyoutPrice;

            return;
        }
    }

    // CoA: the real CoA auction house's market value; an item it never showed gets a floor below.
    if (CoaRealHousePrices)
        if (uint64 const reference = CoaEconomy::Artisans::FairPrice(itemProto, CoaRealPriceMultipliers))
        {
            outBuyoutPrice = PriceRoll(uint64(reference * (1.0f - BuyoutVariationReducePercent)),
                                       uint64(reference * (1.0f + BuyoutVariationAddPercent)));
            outBidPrice = PriceRoll(uint64(outBuyoutPrice * (1.0f - BidVariationLowReducePercent)),
                                    uint64(outBuyoutPrice * (1.0f - BidVariationHighReducePercent)));
            return;
        }


    // Start with a buyout price related to the sell price, if configured
    if (UseItemSellPriceIfHigherThanPriceMinimumCenterBase == true)
        outBuyoutPrice = itemProto->SellPrice;
    else
        outBuyoutPrice = 1; // Avoid zeros

    // Get the price multipliers
    float classPriceMultiplier = 1;
    switch (itemProto->Class)
    {
    case ITEM_CLASS_CONSUMABLE:     classPriceMultiplier = PriceMultiplierCategoryConsumable; break;
    case ITEM_CLASS_CONTAINER:      classPriceMultiplier = PriceMultiplierCategoryContainer; break;
    case ITEM_CLASS_WEAPON:         classPriceMultiplier = PriceMultiplierCategoryWeapon; break;
    case ITEM_CLASS_GEM:            classPriceMultiplier = PriceMultiplierCategoryGem; break;
    case ITEM_CLASS_REAGENT:        classPriceMultiplier = PriceMultiplierCategoryReagent; break;
    case ITEM_CLASS_ARMOR:          classPriceMultiplier = PriceMultiplierCategoryArmor; break;
    case ITEM_CLASS_PROJECTILE:     classPriceMultiplier = PriceMultiplierCategoryProjectile; break;
    case ITEM_CLASS_TRADE_GOODS:    classPriceMultiplier = PriceMultiplierCategoryTradeGood; break;
    case ITEM_CLASS_GENERIC:        classPriceMultiplier = PriceMultiplierCategoryGeneric; break;
    case ITEM_CLASS_RECIPE:         classPriceMultiplier = PriceMultiplierCategoryRecipe; break;
    case ITEM_CLASS_QUIVER:         classPriceMultiplier = PriceMultiplierCategoryQuiver; break;
    case ITEM_CLASS_QUEST:          classPriceMultiplier = PriceMultiplierCategoryQuest; break;
    case ITEM_CLASS_KEY:            classPriceMultiplier = PriceMultiplierCategoryKey; break;
    case ITEM_CLASS_MISC:           classPriceMultiplier = PriceMultiplierCategoryMisc; break;
    case ITEM_CLASS_GLYPH:          classPriceMultiplier = PriceMultiplierCategoryGlyph; break;
    default:                        break;
    }

    float qualityPriceMultplier = 1;
    switch (itemProto->Quality)
    {
    case ITEM_QUALITY_POOR:         qualityPriceMultplier = PriceMultiplierQualityPoor; break;
    case ITEM_QUALITY_NORMAL:       qualityPriceMultplier = PriceMultiplierQualityNormal; break;
    case ITEM_QUALITY_UNCOMMON:     qualityPriceMultplier = PriceMultiplierQualityUncommon; break;
    case ITEM_QUALITY_RARE:         qualityPriceMultplier = PriceMultiplierQualityRare; break;
    case ITEM_QUALITY_EPIC:         qualityPriceMultplier = PriceMultiplierQualityEpic; break;
    case ITEM_QUALITY_LEGENDARY:    qualityPriceMultplier = PriceMultiplierQualityLegendary; break;
    case ITEM_QUALITY_ARTIFACT:     qualityPriceMultplier = PriceMultiplierQualityArtifact; break;
    case ITEM_QUALITY_HEIRLOOM:     qualityPriceMultplier = PriceMultiplierQualityHeirloom; break;
    default: break;
    }

    // Custom items missing from Item.dbc skip the core's class/quality validation, so bounds check before indexing
    float classQualityPriceMultiplier = 1;
    if (itemProto->Class < MAX_ITEM_CLASS && itemProto->Quality < MAX_ITEM_QUALITY)
        classQualityPriceMultiplier = PriceMultiplierCategoryQuality[itemProto->Class][itemProto->Quality];

    float advancedPricingMultiplier = GetAdvancedPricingMultiplier(itemProto);

    // Grab the minimum prices
    uint64 PriceMinimumCenterBase = 1000;
    auto it = PriceMinimumCenterBaseOverridesByItemID.find(itemProto->ItemId);
    if (it != PriceMinimumCenterBaseOverridesByItemID.end())
        PriceMinimumCenterBase = it->second;
    else
    {
        switch (itemProto->Class)
        {
        case ITEM_CLASS_CONSUMABLE:     PriceMinimumCenterBase = PriceMinimumCenterBaseConsumable; break;
        case ITEM_CLASS_CONTAINER:      PriceMinimumCenterBase = PriceMinimumCenterBaseContainer; break;
        case ITEM_CLASS_WEAPON:         PriceMinimumCenterBase = PriceMinimumCenterBaseWeapon; break;
        case ITEM_CLASS_GEM:            PriceMinimumCenterBase = PriceMinimumCenterBaseGem; break;
        case ITEM_CLASS_REAGENT:        PriceMinimumCenterBase = PriceMinimumCenterBaseReagent; break;
        case ITEM_CLASS_ARMOR:          PriceMinimumCenterBase = PriceMinimumCenterBaseArmor; break;
        case ITEM_CLASS_PROJECTILE:     PriceMinimumCenterBase = PriceMinimumCenterBaseProjectile; break;
        case ITEM_CLASS_TRADE_GOODS:    PriceMinimumCenterBase = PriceMinimumCenterBaseTradeGood; break;
        case ITEM_CLASS_GENERIC:        PriceMinimumCenterBase = PriceMinimumCenterBaseGeneric; break;
        case ITEM_CLASS_RECIPE:         PriceMinimumCenterBase = PriceMinimumCenterBaseRecipe; break;
        case ITEM_CLASS_QUIVER:         PriceMinimumCenterBase = PriceMinimumCenterBaseQuiver; break;
        case ITEM_CLASS_QUEST:          PriceMinimumCenterBase = PriceMinimumCenterBaseQuest; break;
        case ITEM_CLASS_KEY:            PriceMinimumCenterBase = PriceMinimumCenterBaseKey; break;
        case ITEM_CLASS_MISC:           PriceMinimumCenterBase = PriceMinimumCenterBaseMisc; break;
        case ITEM_CLASS_GLYPH:          PriceMinimumCenterBase = PriceMinimumCenterBaseGlyph; break;
        default:                        break;
        }
    }

    // Set the minimum price
    if (outBuyoutPrice < PriceMinimumCenterBase)
        outBuyoutPrice = PriceRoll(PriceMinimumCenterBase * (1.0f - BuyoutVariationReducePercent), PriceMinimumCenterBase * (1.0f + BuyoutVariationAddPercent));
    else
        outBuyoutPrice = PriceRoll(outBuyoutPrice * (1.0f - BuyoutVariationReducePercent), outBuyoutPrice * (1.0f + BuyoutVariationAddPercent));

    // Ensure no multipliers are zero or negative
    if (classPriceMultiplier <= 0.0f)
        classPriceMultiplier = 1.0f;
    if (qualityPriceMultplier <= 0.0f)
        qualityPriceMultplier = 1.0f;
    if (classQualityPriceMultiplier <= 0.0f)
        classQualityPriceMultiplier = 1.0f;
    if (advancedPricingMultiplier <= 0.0f)
        advancedPricingMultiplier = 1.0f;

    // Grab any item level price multipliers
    float itemLevelPriceMultplier = 0.0f;
    switch (itemProto->Class)
    {
        case ITEM_CLASS_CONSUMABLE:     itemLevelPriceMultplier = PriceMultiplierItemLevelCategoryConsumable; break;
        case ITEM_CLASS_CONTAINER:      itemLevelPriceMultplier = PriceMultiplierItemLevelCategoryContainer; break;
        case ITEM_CLASS_WEAPON:         itemLevelPriceMultplier = PriceMultiplierItemLevelCategoryWeapon; break;
        case ITEM_CLASS_GEM:            itemLevelPriceMultplier = PriceMultiplierItemLevelCategoryGem; break;
        case ITEM_CLASS_REAGENT:        itemLevelPriceMultplier = PriceMultiplierItemLevelCategoryReagent; break;
        case ITEM_CLASS_ARMOR:          itemLevelPriceMultplier = PriceMultiplierItemLevelCategoryArmor; break;
        case ITEM_CLASS_PROJECTILE:     itemLevelPriceMultplier = PriceMultiplierItemLevelCategoryProjectile; break;
        case ITEM_CLASS_TRADE_GOODS:    itemLevelPriceMultplier = PriceMultiplierItemLevelCategoryTradeGood; break;
        case ITEM_CLASS_GENERIC:        itemLevelPriceMultplier = PriceMultiplierItemLevelCategoryGeneric; break;
        case ITEM_CLASS_RECIPE:         itemLevelPriceMultplier = PriceMultiplierItemLevelCategoryRecipe; break;
        case ITEM_CLASS_QUIVER:         itemLevelPriceMultplier = PriceMultiplierItemLevelCategoryQuiver; break;
        case ITEM_CLASS_QUEST:          itemLevelPriceMultplier = PriceMultiplierItemLevelCategoryQuest; break;
        case ITEM_CLASS_KEY:            itemLevelPriceMultplier = PriceMultiplierItemLevelCategoryKey; break;
        case ITEM_CLASS_MISC:           itemLevelPriceMultplier = PriceMultiplierItemLevelCategoryMisc; break;
        case ITEM_CLASS_GLYPH:          itemLevelPriceMultplier = PriceMultiplierItemLevelCategoryGlyph; break;
        default:                        break;
    }

    // Multiply the price based on multipliers
    outBuyoutPrice *= qualityPriceMultplier;
    outBuyoutPrice *= classPriceMultiplier;
    outBuyoutPrice *= classQualityPriceMultiplier;
    outBuyoutPrice *= static_cast<float>(advancedPricingMultiplier);

    // Only apply item level multiplier if set, and no advanced pricing has been enabled
    if (itemLevelPriceMultplier > 0.0f && itemProto->ItemLevel > 0 && advancedPricingMultiplier == 1.0f)
        outBuyoutPrice *= itemProto->ItemLevel * itemLevelPriceMultplier;

    // CoA Economy: rarity premium from the drop rates, and the launch premium of a new realm. Both only
    // scale the formula, never the learned market price, and both grow with it (no-arbitrage cap holds).
    outBuyoutPrice = uint64(double(outBuyoutPrice) * GetRarityPriceFactor(itemProto->ItemId) * sCoaLaunchCurve->PriceFactor());

    // CoA Economy: the house-wide price scale (PriceScalePercent), before the real sales and the vendor floor below;
    // the buyer reads the same value, so what the house pays follows what it asks.
    outBuyoutPrice = CoaEconomyRules::ScalePrice(outBuyoutPrice, CoaEconomy::RealPrices::PriceScalePercent());

    // CoA Economy: move toward what real sales paid for this item (AiPlayerbot.CoaEconomy.Market.*)
    outBuyoutPrice = sCoaMarketPrices->Blend(itemProto->ItemId, outBuyoutPrice);

    // Avoid price overflows
    if (outBuyoutPrice > MaxBuyoutPriceInCopper)
        outBuyoutPrice = MaxBuyoutPriceInCopper;

    // If variance brought price below sell price, bring it back up to avoid making money off vendoring AH items
    if (BuyoutBelowVendorVariationAddPercentEnabled == true && outBuyoutPrice < itemProto->SellPrice)
    {
        float minLowPriceAddVariancePercent = 1.0f + BuyoutBelowVendorVariationAddPercent;
        outBuyoutPrice = PriceRoll(itemProto->SellPrice, minLowPriceAddVariancePercent * itemProto->SellPrice);
    }

    // CoA: never under the real house's floor for the item's quality and level (median of its scanned items).
    if (CoaRealHousePrices)
        if (uint64 const floor = CoaEconomyRules::ScalePrice(CoaEconomy::RealPrices::Scaled(
                CoaEconomy::RealPrices::Floor(itemProto), itemProto, CoaRealPriceMultipliers),
                CoaEconomy::RealPrices::PriceScalePercent()); outBuyoutPrice < floor)
            outBuyoutPrice = PriceRoll(floor, uint64(floor * (1.0f + BuyoutVariationAddPercent)));

    // Calculate a bid price based on a variance against buyout price
    float sellVarianceBidPriceTopPercent = 1.0f - BidVariationHighReducePercent;
    float sellVarianceBidPriceBottomPercent = 1.0f - BidVariationLowReducePercent;
    outBidPrice = PriceRoll(sellVarianceBidPriceBottomPercent * outBuyoutPrice, sellVarianceBidPriceTopPercent * outBuyoutPrice);

    // Catch any zeros
    if (outBuyoutPrice == 0)
        outBuyoutPrice = 1;
}

float AuctionHouseBot::GetAdvancedPricingMultiplier(ItemTemplate const* itemProto)
{
    /* "ADVANCED" SUBCLASS PRICE MULTIPLIER FORMULA NOTES

      1. multiplierHelper = log(1 + b * ItemLevel)
      2.
            clothMultiplierHelper ^ p
        ---------------------------------   +   c * (clothMultiplierHelper ^ r)  -  d
          1 + a * clothMultiplierHelper

      Variables:
        b  // Influences the growth rate at low item levels
        p  // Exponent for first term (controls curve steepness)
        a  // Coefficient in denominator (dampens growth, especially at high item levels)
        c  // Scaling coefficient for second term
        r  // Exponent for second term (adds nonlinear boost)
        d  // Constant shift (adjusts baseline multiplier). This becomes apparent if you graph the equation - it shifts the entire curve down.

      Notes:
      - This formula produces a multiplier that grows logarithmically with ItemLevel (uses natural log, not base10)
      - The first term (before '+') heavily influences low item levels, the second term adds some fine-tuning for higher levels.
      - The subtraction of 'r' can help ensure low-level items don't get inflated excessively. Sometimes it isn't necessary
    */

    // Try to approximate real world prices for Trade Goods based on subclass and item level
    double advancedPricingMultiplier = 1.0f;
    if (itemProto->Class == ITEM_CLASS_CONSUMABLE)
    {
        switch (itemProto->SubClass)
        {
            case ITEM_SUBCLASS_POTION:
            {
                if (!AdvancedPricingConsumablePotionEnabled)
                    break;
                double potionMultiplierHelper = std::log(1.0 + (0.08 * itemProto->ItemLevel));
                advancedPricingMultiplier = ((std::pow(potionMultiplierHelper,3.0)) / (1 + (4.0 * potionMultiplierHelper))) + (std::pow(potionMultiplierHelper,2.5));
                break;
            }
            case ITEM_SUBCLASS_ELIXIR:
            {
                if (!AdvancedPricingConsumableElixirEnabled)
                    break;
                double elixirMultiplierHelper = std::log(1.0 + (1.6 * itemProto->ItemLevel));
                advancedPricingMultiplier = ((std::pow(elixirMultiplierHelper,3.1)) / (1 + (5.0 * elixirMultiplierHelper))) + (0.05 * std::pow(elixirMultiplierHelper,3.2)) - 1.0;
                break;
            }
            case ITEM_SUBCLASS_FLASK:
            {
                if (!AdvancedPricingConsumableFlaskEnabled)
                    break;
                // Use logarithmic scaling to compress large differences in vendorSellPrice to a range of ~22g-25g
                // advPricingMultiplier = LowTargetRange + (UpperTargetRange - LowTargetRange) * ( ln(vendorSellPrice) - ln(minVendorPrice) ) / ( ln(maxVendorPrice) - ln(minVendorPrice) ) / vendorSellPrice
                advancedPricingMultiplier = (220000 + (250000-220000) * (std::log(itemProto->SellPrice) - std::log(1250)) / (std::log(10000) - std::log(1250))) / itemProto->SellPrice;
            }
            default:
                break;
        }
    }
    else if (itemProto->Class == ITEM_CLASS_GEM && AdvancedPricingGemEnabled)
    {
        // No switch for subclass needed since Gem subclass represents gem color
        double gemMultiplierHelper = std::log(1.0 + (0.05 * itemProto->ItemLevel));
        advancedPricingMultiplier = ((std::pow(gemMultiplierHelper,1.0)) / (1 + (10.0 * gemMultiplierHelper))) + (std::pow(gemMultiplierHelper,3.0));
    }
    else if (itemProto->Class == ITEM_CLASS_TRADE_GOODS)
    {
        switch (itemProto->SubClass)
        {
            case ITEM_SUBCLASS_CLOTH:
            {
                if (!AdvancedPricingTradeGoodClothEnabled)
                    break;
                double clothMultiplierHelper = std::log(1.0 + (itemProto->ItemLevel));
                advancedPricingMultiplier = ((std::pow(clothMultiplierHelper,2.0)) / (1 + (0.8 * clothMultiplierHelper))) + (0.001 * std::pow(clothMultiplierHelper,3.5)) - 0.3;
                break;
            }
            case ITEM_SUBCLASS_HERB:
            {
                if (!AdvancedPricingTradeGoodHerbEnabled)
                    break;
                double herbMultiplierHelper = std::log(1.0 + (5.0 * itemProto->ItemLevel));
                advancedPricingMultiplier = (std::pow(herbMultiplierHelper,3.0) / (1 + (1.8 * herbMultiplierHelper))) - 4.2;
                break;
            }
            case ITEM_SUBCLASS_METAL_STONE:
            {
                if (!AdvancedPricingTradeGoodMetalStoneEnabled)
                    break;
                double metalMultiplierHelper = std::log(1.0 + (75.0 * itemProto->ItemLevel));
                advancedPricingMultiplier =  ((std::pow(metalMultiplierHelper,3.0)) / (1 + (7.0 * metalMultiplierHelper))) + (0.001 * std::pow(metalMultiplierHelper,3.5)) - 5.2;
                break;
            }
            case ITEM_SUBCLASS_LEATHER:
            {
                if (!AdvancedPricingTradeGoodLeatherEnabled)
                    break;
                double leatherMultiplierHelper = std::log(1.0 + (0.25 * itemProto->ItemLevel));
                advancedPricingMultiplier = ((std::pow(leatherMultiplierHelper,0.15)) / (1 + (2.0 * leatherMultiplierHelper))) + (0.4 * std::pow(leatherMultiplierHelper,3.0)) - 0.2;
                break;
            }
            case ITEM_SUBCLASS_ENCHANTING:
            {
                if (!AdvancedPricingTradeGoodEnchantingEnabled)
                    break;
                double enchantingMultiplierHelper = std::log(1.0 + (0.25 * itemProto->ItemLevel));
                advancedPricingMultiplier = ((std::pow(enchantingMultiplierHelper,0.15)) / (1 + (2.0 * enchantingMultiplierHelper))) + (0.4 * std::pow(enchantingMultiplierHelper,3.0)) - 0.2;
                break;
            }
            case ITEM_SUBCLASS_ELEMENTAL:
            {
                if (!AdvancedPricingTradeGoodElementalEnabled)
                    break;
                advancedPricingMultiplier = 85 - (itemProto->ItemLevel / 0.97);
                break;
            }
            case ITEM_SUBCLASS_MEAT:
            {
                if (!AdvancedPricingTradeGoodMeatEnabled)
                    break;
                double meatMultiplierHelper = std::log(1.0 + (0.5 * itemProto->ItemLevel));
                advancedPricingMultiplier = ((std::pow(meatMultiplierHelper,3.2)) / (1 + (2.0 * meatMultiplierHelper))) + (0.05 * std::pow(meatMultiplierHelper,3.2)) - 0.1;
                break;
            }
            default:
                break;
        }
    }
    else if (itemProto->Class == ITEM_CLASS_MISC)
    {
        switch (itemProto->SubClass)
        {
            // Tuned for pricing lockboxes
            case ITEM_SUBCLASS_JUNK:
            {
                if (!AdvancedPricingMiscJunkEnabled)
                    break;
                double miscMultiplierHelper = std::log(1.0 + (0.12 * itemProto->ItemLevel));
                advancedPricingMultiplier = (std::pow(miscMultiplierHelper,3.2) / (1 + miscMultiplierHelper));
                break;
            }
            case ITEM_SUBCLASS_JUNK_MOUNT:
            {
                if (!AdvancedPricingMiscMountEnabled)
                    break;
                switch (itemProto->Quality)
                {
                    case ITEM_QUALITY_POOR:         advancedPricingMultiplier = PriceMultiplierCategoryMountQualityPoor;      break;
                    case ITEM_QUALITY_NORMAL:       advancedPricingMultiplier = PriceMultiplierCategoryMountQualityNormal;    break;
                    case ITEM_QUALITY_UNCOMMON:     advancedPricingMultiplier = PriceMultiplierCategoryMountQualityUncommon;  break;
                    case ITEM_QUALITY_RARE:         advancedPricingMultiplier = PriceMultiplierCategoryMountQualityRare;      break;
                    case ITEM_QUALITY_EPIC:         advancedPricingMultiplier = PriceMultiplierCategoryMountQualityEpic;      break;
                    case ITEM_QUALITY_LEGENDARY:    advancedPricingMultiplier = PriceMultiplierCategoryMountQualityLegendary; break;
                    case ITEM_QUALITY_ARTIFACT:     advancedPricingMultiplier = PriceMultiplierCategoryMountQualityArtifact;  break;
                    case ITEM_QUALITY_HEIRLOOM:     advancedPricingMultiplier = PriceMultiplierCategoryMountQualityHeirloom;  break;
                    default: break;
                }
                break;
            }
            case ITEM_SUBCLASS_JUNK_PET:
            {
                if (!AdvancedPricingMiscPetEnabled)
                    break;
                switch (itemProto->Quality)
                {
                    case ITEM_QUALITY_POOR:         advancedPricingMultiplier = PriceMultiplierCategoryPetQualityPoor;      break;
                    case ITEM_QUALITY_NORMAL:       advancedPricingMultiplier = PriceMultiplierCategoryPetQualityNormal;    break;
                    case ITEM_QUALITY_UNCOMMON:     advancedPricingMultiplier = PriceMultiplierCategoryPetQualityUncommon;  break;
                    case ITEM_QUALITY_RARE:         advancedPricingMultiplier = PriceMultiplierCategoryPetQualityRare;      break;
                    case ITEM_QUALITY_EPIC:         advancedPricingMultiplier = PriceMultiplierCategoryPetQualityEpic;      break;
                    case ITEM_QUALITY_LEGENDARY:    advancedPricingMultiplier = PriceMultiplierCategoryPetQualityLegendary; break;
                    case ITEM_QUALITY_ARTIFACT:     advancedPricingMultiplier = PriceMultiplierCategoryPetQualityArtifact;  break;
                    case ITEM_QUALITY_HEIRLOOM:     advancedPricingMultiplier = PriceMultiplierCategoryPetQualityHeirloom;  break;
                    default: break;
                }
                break;
            }
            default: break;
        }
    }

    return static_cast<float>(advancedPricingMultiplier);
}

ItemTemplate const* AuctionHouseBot::GetProducedItemFromRecipe(ItemTemplate const* recipeItemTemplate)
{
    if (!recipeItemTemplate)
        return nullptr;
    for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
    {
        if (recipeItemTemplate->Spells[i].SpellId)
        {
            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(recipeItemTemplate->Spells[i].SpellId);
            if (!spellInfo)
                continue;

            for (auto const& effect : spellInfo->Effects)
            {
                if (effect.Effect == SPELL_EFFECT_CREATE_ITEM)
                {
                    uint32 createdItemId = effect.ItemType;
                    if (createdItemId)
                    {
                        ItemTemplate const* producedItem = sObjectMgr->GetItemTemplate(createdItemId);
                        if (producedItem)
                            return producedItem;
                    }
                }
            }
        }
    }

    return nullptr;
}

static const std::unordered_set<uint32> professionSkills = {
    164,  // Blacksmithing
    165,  // Leatherworking
    171,  // Alchemy
    182,  // Herbalism
    185,  // Cooking
    186,  // Mining
    197,  // Tailoring
    202,  // Engineering
    333,  // Enchanting
    356,  // Fishing
    393,  // Skinning
    755,  // Jewelcrafting
    773,  // Inscription
    129   // First Aid
};

std::unordered_set<uint32> AuctionHouseBot::GetItemIDsProducedByRecipes()
{
    std::unordered_set<uint32> recipeItemIDs;
    for (uint32 spellId = 1; spellId < sSpellStore.GetNumRows(); ++spellId)
    {
        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
        if (!spellInfo)
            continue;

        // Check if the spell is tied to a profession skill
        bool isProfessionSpell = false;
        SkillLineAbilityMapBounds skillBounds = sSpellMgr->GetSkillLineAbilityMapBounds(spellId);
        for (SkillLineAbilityMap::const_iterator skillItr = skillBounds.first; skillItr != skillBounds.second; ++skillItr)
        {
            if (professionSkills.find(skillItr->second->SkillLine) != professionSkills.end())
            {
                isProfessionSpell = true;
                break;
            }
        }

        if (isProfessionSpell == false)
            continue;

        // SPELL_EFFECT_CREATE_ITEM (effect ID 24) identify created items
        for (uint8 effIndex = 0; effIndex < MAX_SPELL_EFFECTS; ++effIndex)
        {
            if (spellInfo->Effects[effIndex].Effect == SPELL_EFFECT_CREATE_ITEM && spellInfo->Effects[effIndex].ItemType > 0)
            {
                uint32 itemID = spellInfo->Effects[effIndex].ItemType;
                recipeItemIDs.insert(itemID);
            }
        }
    }
    return recipeItemIDs;
}

bool AuctionHouseBot::IsItemADisabledRecipeProducedClassSubclass(ItemTemplate const* itemTemplate)
{
    if (DisabledRecipeProducedItemClassSubClasses.find(itemTemplate->Class) == DisabledRecipeProducedItemClassSubClasses.end())
        return false;
    else if (DisabledRecipeProducedItemClassSubClasses[itemTemplate->Class].find(itemTemplate->SubClass) == DisabledRecipeProducedItemClassSubClasses[itemTemplate->Class].end())
        return false;
    else if (ItemIDsProducedByRecipes.find(itemTemplate->ItemId) == ItemIDsProducedByRecipes.end())
        return false;
    return true;
}

void AuctionHouseBot::PopulateItemCandidatesAndProportions()
{
    // Clear old list and rebuild it
    ItemCandidatesByItemClassAndQuality.clear();
    ActiveListMultipleItemID = 0;
    RemainingListMultipleCount = 0;

    // Item include exceptions
    set<uint32> includeItemIDExecptions;
    includeItemIDExecptions.insert(11732);
    includeItemIDExecptions.insert(11733);
    includeItemIDExecptions.insert(11734);
    includeItemIDExecptions.insert(11736);
    includeItemIDExecptions.insert(11737);
    includeItemIDExecptions.insert(18332);
    includeItemIDExecptions.insert(18333);
    includeItemIDExecptions.insert(18334);
    includeItemIDExecptions.insert(18335);

    ItemIDsProducedByRecipes.clear();
    ItemIDsProducedByRecipes = GetItemIDsProducedByRecipes();

    std::unordered_set<uint32> obtainableItems;
    bool coaSourcesOnly = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.CoA.ObtainableItemsOnly", true);
    if (coaSourcesOnly)
    {
        obtainableItems = ItemIDsProducedByRecipes;
        QueryResult sources = WorldDatabase.Query(ItemSourcesQuery);
        if (sources)
            do
            {
                obtainableItems.insert(sources->Fetch()[0].Get<uint32>());
            } while (sources->NextRow());
        else
            LOG_ERROR("module", "AuctionHouseBot: No CoA item sources loaded; only profession items are eligible");
        // Quest rewards are obtainable too.
        if (QueryResult rewards = WorldDatabase.Query(
                "SELECT RewardItem1, RewardItem2, RewardItem3, RewardItem4, RewardChoiceItemID1, RewardChoiceItemID2, "
                "RewardChoiceItemID3, RewardChoiceItemID4, RewardChoiceItemID5, RewardChoiceItemID6 FROM quest_template"))
            do
            {
                Field* fields = rewards->Fetch();
                for (uint8 i = 0; i < 10; ++i)
                    if (uint32 id = fields[i].Get<uint32>())
                        obtainableItems.insert(id);
            } while (rewards->NextRow());
    }

    // Blizzard items of the later expansions (ids 21000 to 56806) that ask for level 55 or more, or are item level 58
    // or more, are kept only with a source in the original game's world: their requirements alone let Netherweave
    // Cloth (level 58, item level 60) and Fel Iron Ore through the level 60 limits.
    std::unordered_set<uint32> vanillaItems;
    bool coaVanillaOnly = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.CoA.VanillaItemsOnly", true);
    if (coaVanillaOnly)
    {
        QueryResult sources = WorldDatabase.Query(VanillaSourcesQuery);
        if (sources)
            do
            {
                vanillaItems.insert(sources->Fetch()[0].Get<uint32>());
            } while (sources->NextRow());
        else
            LOG_ERROR("module", "AuctionHouseBot: No original-world item sources loaded; later expansions' goods are not filtered");
    }
    uint32 laterExpansionItems = 0;
    // CoA: an item made only from later expansion reagents is of a later expansion too (a "level 1" Fel Iron Bar
    // Upgrade Kit). The launch curve's price cap stays a second net.
    std::unordered_set<uint32> laterCrafted;
    if (coaVanillaOnly && !vanillaItems.empty())
        laterCrafted = CoaEconomy::Sellable::LaterCraftedItems([&vanillaItems](uint32 itemId)
        {
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
            return proto && CoaEconomyRules::IsLaterExpansion(proto->ItemId, proto->RequiredLevel, proto->ItemLevel,
                                                              vanillaItems.count(itemId) != 0);
        });
    // CoA: what players sold on the real CoA auction house (scans of the house, incomplete) counts as obtainable too,
    // with ObtainableItemsOnly (the scans are a guide, not a whitelist).
    bool const coaSeenAdds = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.CoA.SeenOnCoAHouse", false);
    uint32 addedBySeen = 0;
    uint32 obtainableUnseen = 0;
    CoaSellableFilter coaFilter;
    coaFilter.Load();

    // Fill candidate item templates
    ItemTemplateContainer const* its = sObjectMgr->GetItemTemplateStore();
    for (ItemTemplateContainer::const_iterator itr = its->begin(); itr != its->end(); ++itr)
    {
        bool const seen = coaSeenAdds && CoaEconomy::RealPrices::Seen(itr->second.ItemId);
        bool const fromSources = !coaSourcesOnly || obtainableItems.count(itr->second.ItemId);
        if (!fromSources && !seen)
            continue;

        if (coaVanillaOnly && !vanillaItems.empty() && itr->second.ItemId >= 21000 && itr->second.ItemId <= 56806 &&
            (((itr->second.RequiredLevel >= 55 || itr->second.ItemLevel >= 58) && !vanillaItems.count(itr->second.ItemId)) ||
             laterCrafted.count(itr->second.ItemId)))
        {
            ++laterExpansionItems;
            continue;
        }

        // Ammunition is of no use on CoA: never in the house, whatever the filter keys.
        if (CoaEconomyRules::IsAmmo(itr->second.Class))
            continue;


        if (coaFilter.enabled && !coaFilter.Keeps(itr->second))
            continue;

        // Never store curBlock zero
        if (itr->second.ItemId == 0)
            continue;

        // If there is an iLevel exception, honor it
        if (ListedItemLevelRestrictedEnabled == true)
        {
            // Only test if it's not an exception
            if (ListedItemLevelExceptionItems.find(itr->second.ItemId) == ListedItemLevelExceptionItems.end())
            {
                uint32 itemLevelToCompare = itr->second.ItemLevel;

                // Recipes might need to consider produced items
                if (ListedItemLevelRestrictedUseCraftedItemForCalculation == true && itr->second.Class == ITEM_CLASS_RECIPE)
                {
                    ItemTemplate const* producedItemTemplate = GetProducedItemFromRecipe(&itr->second);
                    if (producedItemTemplate != nullptr)
                    {
                        if (debug_Out_Filters)
                            LOG_ERROR("module", "AuctionHouseBot: Using item {} for recipe {} for item level comparison since ListedItemLevelRestrictedUseCraftedItemForCalculation is true", producedItemTemplate->ItemId, itr->second.ItemId);
                        itemLevelToCompare = producedItemTemplate->ItemLevel;
                    }
                }

                if (itemLevelToCompare < ListedItemLevelMin)
                {
                    if (debug_Out_Filters)
                        LOG_ERROR("module", "AuctionHouseBot: Item {} disabled since item level is lower than ListedItemLevelRestrict.MinItemLevel", itr->second.ItemId);
                    continue;
                }
                if (itemLevelToCompare > ListedItemLevelMax)
                {
                    if (debug_Out_Filters)
                        LOG_ERROR("module", "AuctionHouseBot: Item {} disabled since item level is higher than ListedItemLevelRestrict.MaxItemLevel", itr->second.ItemId);
                    continue;
                }
            }
        }

        // If there is an item ID exception, honor it
        if (ListedItemIDRestrictedEnabled == true)
        {
            // Only test if it's not an exception
            if (ListedItemIDExceptionItems.find(itr->second.ItemId) == ListedItemIDExceptionItems.end())
            {
                if (itr->second.ItemId < ListedItemIDMin)
                {
                    if (debug_Out_Filters)
                        LOG_ERROR("module", "AuctionHouseBot: Item {} disabled since item id is lower than ListedItemLevelRestrict.MinItemID", itr->second.ItemId);
                    continue;
                }
                if (itr->second.ItemId > ListedItemIDMax)
                {
                    if (debug_Out_Filters)
                        LOG_ERROR("module", "AuctionHouseBot: Item {} disabled since item id is higher than ListedItemLevelRestrict.MaxItemID", itr->second.ItemId);
                    continue;
                }
            }
        }

        // If there is a use/equip level exception, honor it
        if (ListedItemUseOrEquipRestrictedEnabled == true)
        {
            // Only test if it's not an exception
            if (ListedItemUseOrEquipExceptionItems.find(itr->second.ItemId) == ListedItemUseOrEquipExceptionItems.end())
            {
                uint32 useOrEquipLevelCompare = itr->second.RequiredLevel;

                if (useOrEquipLevelCompare > 0 && useOrEquipLevelCompare < ListedItemUseOrEquipRestrictMinLevel)
                {
                    if (debug_Out_Filters)
                        LOG_ERROR("module", "AuctionHouseBot: Item {} disabled since item use or equip level is lower than EquipItemUseOrEquipLevelRestrict.MinItemLevel", itr->second.ItemId);
                    continue;
                }
                if (useOrEquipLevelCompare > 0 && useOrEquipLevelCompare > ListedItemUseOrEquipRestrictMaxLevel)
                {
                    if (debug_Out_Filters)
                        LOG_ERROR("module", "AuctionHouseBot: Item {} disabled since item use or equip level is higher than EquipItemUseOrEquipLevelRestrict.MaxItemLevel", itr->second.ItemId);
                    continue;
                }
            }
        }

        // CoA 3.3.1: no item only Inscription or Jewelcrafting gives (the world's own stay).
        if (CoaEconomy::Professions::IsRetiredItem(&itr->second))
            continue;

        // Disabled items by Id
        if (DisabledItems.find(itr->second.ItemId) != DisabledItems.end())
        {
            if (debug_Out_Filters)
                LOG_ERROR("module", "AuctionHouseBot: Item {} disabled (Configured by DisabledItemIDs and DisabledCraftedItemIDs)", itr->second.ItemId);
            continue;
        }

        // Disabled recipe item check
        if (DisabledRecipeProducedItemFilterEnabled == true)
        {
            if (IsItemADisabledRecipeProducedClassSubclass(&itr->second) == true)
            {
                if (debug_Out_Filters)
                    LOG_ERROR("module", "AuctionHouseBot: Item {} disabled (Configured by DisabledRecipeProducedItemFilterEnabled and DisabledRecipeProducedItemClassSubClasses)", itr->second.ItemId);
                continue;
            }
        }

        // These items should be included and would otherwise be skipped due to conditions below
        if (includeItemIDExecptions.find(itr->second.ItemId) != includeItemIDExecptions.end())
        {
            ItemCandidatesByItemClassAndQuality[itr->second.Class][itr->second.Quality].push_back(itr->second.ItemId);
            continue;
        }

        // Skip any BOP items
        if (itr->second.Bonding == BIND_WHEN_PICKED_UP || itr->second.Bonding == BIND_QUEST_ITEM)
        {
            if (debug_Out_Filters)
                LOG_ERROR("module", "AuctionHouseBot: Item {} disabled (BOP or BQI)", itr->second.ItemId);
            continue;
        }

        // Restrict quality to anything under 7 (artifact and below) or above poor
        if (itr->second.Quality == 0 || itr->second.Quality > 6)
            continue;

        // Disable conjured items
        if (itr->second.IsConjuredConsumable())
        {
            if (debug_Out_Filters)
                LOG_ERROR("module", "AuctionHouseBot: Item {} disabled (Conjured Consumable)", itr->second.ItemId);
            continue;
        }

        // Disable money
        if (itr->second.Class == ITEM_CLASS_MONEY)
        {
            if (debug_Out_Filters)
                LOG_ERROR("module", "AuctionHouseBot: Item {} disabled (Money)", itr->second.ItemId);
            continue;
        }

        // Disable moneyloot
        if (itr->second.MinMoneyLoot > 0)
        {
            if (debug_Out_Filters)
                LOG_ERROR("module", "AuctionHouseBot: Item {} disabled (MoneyLoot)", itr->second.ItemId);
            continue;
        }

        // Disable items with duration
        if (itr->second.Duration > 0)
        {
            if (debug_Out_Filters)
                LOG_ERROR("module", "AuctionHouseBot: Item {} disabled (Has a Duration)", itr->second.ItemId);
            continue;
        }

        // Disable containers with zero slots
        if (itr->second.Class == ITEM_CLASS_CONTAINER && itr->second.ContainerSlots == 0)
        {
            if (debug_Out_Filters)
                LOG_ERROR("module", "AuctionHouseBot: Item {} disabled (Container with no slots)", itr->second.ItemId);
            continue;
        }

        // Disable normal class 'book' recipes, since they are junk
        if (itr->second.Class == ITEM_CLASS_RECIPE && itr->second.SubClass == ITEM_SUBCLASS_BOOK && itr->second.Quality <= ITEM_QUALITY_NORMAL)
        {
            if (debug_Out_Filters)
                LOG_ERROR("module", "AuctionHouseBot: Item {} disabled (Normal or lower recipe book)", itr->second.ItemId);
            continue;
        }

        // Disable anything with the string literal of a testing or deprecated item
        if (DisabledItemTextFilter == true &&
            (itr->second.Name1.find("Test ") != std::string::npos ||
            itr->second.Name1.find("TEST") != std::string::npos ||
            itr->second.Name1.find("Deprecated") != std::string::npos ||
            itr->second.Name1.find("Depricated") != std::string::npos ||
            itr->second.Name1.find(" Epic ") != std::string::npos ||
            itr->second.Name1.find("]") != std::string::npos ||
            itr->second.Name1.find("D'Sak") != std::string::npos ||
            itr->second.Name1.find("(") != std::string::npos ||
            itr->second.Name1.find("OLD") != std::string::npos ||
            itr->second.Name1.find("PVP") != std::string::npos))
        {
            if (debug_Out_Filters)
                LOG_ERROR("module", "AuctionHouseBot: Item {} disabled item with a temp or unused item name", itr->second.ItemId);
            continue;
        }

        // Disabled crafted gems that start with "Perfect"
        if (itr->second.Class == ITEM_CLASS_GEM && itr->second.Name1.find("Perfect ") != std::string::npos)
        {
            if (debug_Out_Filters)
                LOG_ERROR("module", "AuctionHouseBot: Item {} disabled as it's a perfect crafted gem", itr->second.ItemId);
            continue;
        }

        // Disable all items that have neither a sell or a buy price, with exception of item enhancements and trade goods
        bool isEnchantingTradeGood = (itr->second.Class == ITEM_CLASS_TRADE_GOODS && itr->second.SubClass == ITEM_SUBCLASS_ENCHANTING);
        bool isItemEnhancement = (itr->second.Class == ITEM_CLASS_CONSUMABLE && itr->second.SubClass == ITEM_SUBCLASS_ITEM_ENHANCEMENT);
        bool hasNoPrice = (itr->second.SellPrice == 0 && itr->second.BuyPrice == 0);
        if (hasNoPrice == true && isItemEnhancement == false && isEnchantingTradeGood == false)
        {
            if (debug_Out_Filters)
                LOG_ERROR("module", "AuctionHouseBot: Item {} disabled misc item", itr->second.ItemId);
            continue;
        }

        // Store the item ID
        ItemCandidatesByItemClassAndQuality[itr->second.Class][itr->second.Quality].push_back(itr->second.ItemId);
        if (!fromSources)
            ++addedBySeen;
        else if (coaSeenAdds && !seen)
            ++obtainableUnseen;
    }

    std::size_t candidateCount = 0;
    for (auto const& classCandidates : ItemCandidatesByItemClassAndQuality)
        for (auto const& qualityCandidates : classCandidates.second)
            candidateCount += qualityCandidates.second.size();
    LOG_INFO("module", "AuctionHouseBot: {} eligible item templates (CoA source filter: {}, {} later expansion items left out)",
        candidateCount, coaSourcesOnly, laterExpansionItems);
    if (coaSeenAdds)
        LOG_INFO("module", "AuctionHouseBot: CoA auction house scans: {} items kept only because they were seen there, {} "
            "obtainable items never seen there ({} ids in the scans)", addedBySeen, obtainableUnseen, 17121);
    if (coaFilter.enabled)
        LOG_INFO("module", "AuctionHouseBot: CoA sellable filter left out {} deprecated, {} Bloodforged, {} Worldforged and {} scaled items",
            coaFilter.deprecatedOut, coaFilter.bloodforgedOut, coaFilter.worldforgedOut, coaFilter.scaledOut);

    // Show any debugging information
    if (debug_Out)
    {
        LOG_INFO("module", "AHBot Candidate item counts by item category (class) and quality after appyling filters:");
        for (auto& itemCandidateQualityGroupInClass : ItemCandidatesByItemClassAndQuality)
            for (auto& itemCandidateInQualityGroup : itemCandidateQualityGroupInClass.second)
            {
                uint32 classID = itemCandidateQualityGroupInClass.first;
                uint32 qualityID = itemCandidateInQualityGroup.first;
                size_t elementCount = itemCandidateInQualityGroup.second.size();
                LOG_INFO("module", "Item count in class {} quality {} is {}", classID, qualityID, elementCount);
            }
    }

    // Fill list proportions
    ItemListProportionNodesLookup.clear();
    for (uint32 i = 0; i < ItemListProportionNodesSeed.size(); ++i)
    {
        ListProportionNode curNode = ItemListProportionNodesSeed[i];
        if (ItemCandidatesByItemClassAndQuality[curNode.ItemClassID][curNode.ItemQualityID].size() > 0)
        {
            for (uint32 j = 0; j < curNode.Proportion; j++)
                ItemListProportionNodesLookup.push_back(curNode);
        }
    }
}

uint32 AuctionHouseBot::GetRandomItemIDForListing()
{
    // Start with a listing proportion
    if (ItemListProportionNodesLookup.size() == 0)
    {
        LOG_ERROR("module", "No valid list proportion for new listing could be found (ItemListProportionNodesLookup was empty)");
        SellingBotEnabled = false;
        return 0;
    }
    ListProportionNode listProportionNode = ItemListProportionNodesLookup[urand(0, ItemListProportionNodesLookup.size() - 1)];

    // Grab an item
    size_t numOfValidItemsInGroup = ItemCandidatesByItemClassAndQuality[listProportionNode.ItemClassID][listProportionNode.ItemQualityID].size();
    if (numOfValidItemsInGroup == 0)
    {
        LOG_ERROR("module", "Unable to find a candidate item with Category (class) {} and Quality {}", listProportionNode.ItemClassID, listProportionNode.ItemQualityID);
        return 0;
    }
    return ItemCandidatesByItemClassAndQuality[listProportionNode.ItemClassID][listProportionNode.ItemQualityID][urand(0, numOfValidItemsInGroup-1)];
}

bool AuctionHouseBot::IsItemListableBySeller(ItemTemplate const* itemProto)
{
    bool hasListProportion = false;
    for (ListProportionNode const& node : ItemListProportionNodesSeed)
        if (node.ItemClassID == itemProto->Class && node.ItemQualityID == itemProto->Quality && node.Proportion > 0)
            hasListProportion = true;
    if (!hasListProportion)
        return false;

    auto classItr = ItemCandidatesByItemClassAndQuality.find(itemProto->Class);
    if (classItr == ItemCandidatesByItemClassAndQuality.end())
        return false;
    auto qualityItr = classItr->second.find(itemProto->Quality);
    if (qualityItr == classItr->second.end())
        return false;
    return std::find(qualityItr->second.begin(), qualityItr->second.end(), itemProto->ItemId) != qualityItr->second.end();
}

void AuctionHouseBot::AddNewAuctions(std::vector<Player*> AHBPlayers, FactionSpecificAuctionHouseConfig *config)
{
    if (!SellingBotEnabled)
    {
        if (debug_Out)
            LOG_INFO("module", "AHSeller: Disabled");
        return;
    }

    uint32 minItems = config->GetMinItems();
    uint32 maxItems = config->GetMaxItems();

    // CoA Economy: a new realm's house starts small and grows with the population (LaunchCurve)
    if (sCoaLaunchCurve->IsEnabled())
    {
        float const stock = sCoaLaunchCurve->StockFactor();
        minItems = uint32(minItems * stock);
        maxItems = std::max<uint32>(maxItems ? 1 : 0, uint32(maxItems * stock));
    }

    if (maxItems == 0)
        return;

    AuctionHouseEntry const* ahEntry = sAuctionMgr->GetAuctionHouseEntryFromFactionTemplate(config->GetAHFID());
    if (!ahEntry)
    {
        return;
    }
    AuctionHouseObject* auctionHouse =  sAuctionMgr->GetAuctionsMap(config->GetAHFID());
    if (!auctionHouse)
    {
        return;
    }

    // 3.2: its stacks listed before the MaxStackSize.* caps (980 Elementium Shards in one lot) leave the house.
    RemoveOversizedStacks(auctionHouse, config->GetAHID());

    // CoA Economy: its own auctions only (CoaEconomyRules::HouseSellerCount): the bots' auctions no longer fill its
    // quota, which kept it from ever listing on a realm with many bots (and with it, the house's epic gear).
    std::unordered_set<uint32> sellers;
    for (AuctionHouseBotCharacter const& seller : AHCharacters)
        sellers.insert(seller.CharacterGUID);
    std::vector<uint32> owners;
    owners.reserve(auctionHouse->Getcount());
    for (auto const& [id, auction] : auctionHouse->GetAuctions())
        if (auction)
            owners.push_back(auction->owner.GetCounter());
    uint32 currentAuctionItemListCount = CoaEconomyRules::HouseSellerCount(owners, sellers);

    // CoA Economy: the floor of common crafting materials first, inside the quota (AHBot.MaterialFloor.*).
    if (currentAuctionItemListCount < maxItems)
        currentAuctionItemListCount += ListMaterialFloor(AHBPlayers, config, auctionHouse, ahEntry, sellers,
                                                         maxItems - currentAuctionItemListCount);
    if (currentAuctionItemListCount >= minItems)
    {
        if (debug_Out)
            LOG_INFO("module", "AHSeller: Auctions above minimum, so no auctions will be listed this cycle");
        return;
    }

    if (currentAuctionItemListCount >= maxItems)
    {
        if (debug_Out)
            LOG_INFO("module", "AHSeller: Auctions at or above maximum, so no auctions will be listed this cycle");
        return;
    }

    uint32 newItemsToListCount = 0;
    if ((maxItems - currentAuctionItemListCount) >= ItemsPerCycle)
        newItemsToListCount = ItemsPerCycle;
    else
        newItemsToListCount = (maxItems - currentAuctionItemListCount);

    if (debug_Out)
        LOG_INFO("module", "AHSeller: Adding {} Auctions", newItemsToListCount);

    if (debug_Out)
        LOG_INFO("module", "AHSeller: Current house id is {}", config->GetAHID());

    // only insert a few at a time, so as not to peg the processor
    uint32 itemsGenerated = 0;
    for (uint32 cnt = 1; cnt <= newItemsToListCount; cnt++)
    {
        auto trans = CharacterDatabase.BeginTransaction();
        ItemTemplate const* prototype = nullptr;
        uint32 batchCount = 0;

        while (batchCount < 500 && itemsGenerated < newItemsToListCount)
        {
            // GetRandomItemIDForListing can disable the seller mid-cycle, and every failed attempt must count
            // against the batch limit or a misconfigured item list spins this loop forever on the world thread
            if (!SellingBotEnabled)
                break;

            // Either generate a new item ID to list, or grab from the remaining list
            uint32 itemID;
            if (ActiveListMultipleItemID != 0)
            {
                itemID = ActiveListMultipleItemID;

                prototype = sObjectMgr->GetItemTemplate(itemID);
                if (!prototype)
                {
                    if (debug_Out)
                        LOG_ERROR("module", "AHSeller: prototype == NULL");
                    ActiveListMultipleItemID = 0;
                    batchCount++;
                    continue;
                }

                RemainingListMultipleCount--;
                if (RemainingListMultipleCount <= 0)
                    ActiveListMultipleItemID = 0;
            }
            else
            {
                itemID = GetRandomItemIDForListing();
                if (itemID == 0)
                {
                    if (debug_Out)
                        LOG_ERROR("module", "AHSeller: Item::CreateItem() failed as the ItemID is 0");
                    batchCount++;
                    continue;
                }

                prototype = sObjectMgr->GetItemTemplate(itemID);
                if (!prototype)
                {
                    if (debug_Out)
                        LOG_ERROR("module", "AHSeller: prototype == NULL");
                    batchCount++;
                    continue;
                }

                if (IsItemEligibleForDBDropRates(prototype))
                {
                    bool foundDBDropRatesItem = HandleAdvancedListingRuleUseDropRates(prototype);
                    if (foundDBDropRatesItem)
                        itemID = prototype->ItemId;
                    else
                    {
                        batchCount++;
                        continue;
                    }
                }

                // CoA Economy: only what the realm's population could have reached and could pay (LaunchCurve)
                if (!sCoaLaunchCurve->AllowsListing(*prototype) ||
                    !sCoaLaunchCurve->AllowsUnitPrice(GetHouseLowestBuyoutPerItem(prototype)))
                {
                    batchCount++;
                    continue;
                }

                if (ItemListProportionMultipliedItemIDs.find(itemID) != ItemListProportionMultipliedItemIDs.end() &&
                    ItemListProportionMultipliedItemIDs[itemID] > 1)
                {
                    ActiveListMultipleItemID = itemID;
                    RemainingListMultipleCount = ItemListProportionMultipliedItemIDs[itemID] - 1;
                    if (debug_Out)
                        LOG_INFO("module", "AHSeller: Is listing item ID {} which is configured for {} multiples from ListMultipliedItemIDs", itemID, ItemListProportionMultipliedItemIDs[itemID]);
                }
            }

            Player* AHBplayer = AHBPlayers[urand(0, AHBPlayers.size() - 1)];

            Item* item = Item::CreateItem(itemID, 1, AHBplayer);
            if (item == NULL)
            {
                if (debug_Out)
                    LOG_ERROR("module", "AHSeller: Item::CreateItem() returned NULL");
                break;
            }
            item->AddToUpdateQueueOf(AHBplayer);

            uint32 randomPropertyId = Item::GenerateItemRandomPropertyId(itemID);
            if (randomPropertyId != 0)
                item->SetItemRandomProperties(randomPropertyId);

            // Determine price
            uint64 buyoutPrice = 0;
            uint64 bidPrice = 0;
            CalculateItemValue(prototype, bidPrice, buyoutPrice);
            CoaEconomyRules::AskedPrice const asked =
                CoaEconomyRules::HouseAskAboveVendor(bidPrice, buyoutPrice, prototype->SellPrice);
            bidPrice = asked.bid;
            buyoutPrice = asked.buyout;

            // Define a duration
            uint32 etime = urand(ListingExpireTimeInSecondsMin, ListingExpireTimeInSecondsMax);

            // Set stack size
            uint32 stackCount = GetStackSizeForItem(prototype);
            item->SetCount(stackCount);

            uint32 dep =  sAuctionMgr->GetAuctionDeposit(ahEntry, etime, item, stackCount);

            AuctionEntry* auctionEntry = new AuctionEntry();
            auctionEntry->Id = sObjectMgr->GenerateAuctionID();
            auctionEntry->houseId = AuctionHouseId(config->GetAHID());
            auctionEntry->item_guid = item->GetGUID();
            auctionEntry->item_template = item->GetEntry();
            auctionEntry->itemCount = item->GetCount();
            auctionEntry->owner = AHBplayer->GetGUID();
            auctionEntry->startbid = bidPrice * stackCount;
            auctionEntry->buyout = buyoutPrice * stackCount;
            auctionEntry->bid = 0;
            auctionEntry->deposit = dep;
            auctionEntry->expire_time = (time_t) etime + time(NULL);
            auctionEntry->auctionHouseEntry = ahEntry;
            item->SaveToDB(trans);
            item->RemoveFromUpdateQueueOf(AHBplayer);
            sAuctionMgr->AddAItem(item);
            auctionHouse->AddAuction(auctionEntry);
            auctionEntry->SaveToDB(trans);
            itemsGenerated++;
            batchCount++;
            CoaEconomy::Data::RecordAhBot(1, 0, 0, 0);
        }

        CharacterDatabase.CommitTransaction(trans);
    }
    if (debug_Out)
        LOG_INFO("module", "AHSeller: Added {} items", itemsGenerated);
}

void AuctionHouseBot::LoadMaterialFloorSettings()
{
    MaterialFloorEnabled = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.AHBot.MaterialFloor.Enable", true, false);
    MaterialFloorStacks = std::clamp<uint32>(
        CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.AHBot.MaterialFloor.Stacks", 2), 1, 5);
    MaterialFloorConsumables = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.AHBot.MaterialFloor.Consumables", true);
    MaterialBuyerEnabled = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.AHBot.MaterialBuyer.Enable", true, false);
    MaterialBuyerPricePercent = std::clamp<uint32>(
        CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.AHBot.MaterialBuyer.PricePercent", 90), 10, 100);
    MaterialBuyerPerAccountPerDay =
        CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.AHBot.MaterialBuyer.PerAccountPerDay", 10);
    MaterialBuyerGoldPerAccountPerDay =
        CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.AHBot.MaterialBuyer.GoldPerAccountPerDay", 50);
    MaterialBuyerPlayerMatchesHouse =
        CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.AHBot.MaterialBuyer.PlayerMatchesHouse", true);
    MaterialBuyerBuyFromBots = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.AHBot.MaterialBuyer.BuyFromBots", false);
    LoadVendorBuyPrices();
}

// 3.1.4 guard: what NPC vendors sell, at their lowest price (limited stock or not; no extended cost). The buyers
// (house and bot artisans) never pay VendorSafePercent of it or more, so nothing bought at a vendor sells at a profit.
void AuctionHouseBot::LoadVendorBuyPrices()
{
    vendorBuyPrices.clear();
    QueryResult result = WorldDatabase.Query(
        "SELECT t.entry, CAST(MIN(t.BuyPrice) AS UNSIGNED), CAST(MIN(v.maxcount) AS UNSIGNED), "
        "CAST(SUM(CASE WHEN v.maxcount > 0 THEN v.maxcount * 86400 DIV GREATEST(v.incrtime, 1) ELSE 0 END) AS UNSIGNED) "
        "FROM npc_vendor v JOIN item_template t ON t.entry = v.item "
        "WHERE v.ExtendedCost = 0 AND t.BuyPrice > 0 GROUP BY t.entry");
    if (result)
        do
        {
            Field* fields = result->Fetch();
            VendorStock& stock = vendorBuyPrices[fields[0].Get<uint32>()];
            stock.price = uint32(std::min<uint64>(fields[1].Get<uint64>(), UINT32_MAX));
            stock.unlimited = fields[2].Get<uint64>() == 0;
            stock.perDay = fields[3].Get<uint64>();
        } while (result->NextRow());
    uint32 floorSold = 0;
    uint32 floorUnlimited = 0;
    for (uint32 itemId : CoaEconomyRules::MaterialFloorItems())
        if (auto found = vendorBuyPrices.find(itemId); found != vendorBuyPrices.end())
        {
            ++floorSold;
            floorUnlimited += found->second.unlimited ? 1 : 0;
        }
    LOG_INFO("server.loading", "CoaEconomy: vendor guard loaded {} items sold by NPC vendors ({} of the {} floor materials, "
             "{} of them in unlimited stock)", vendorBuyPrices.size(), floorSold,
             CoaEconomyRules::MaterialFloorItems().size(), floorUnlimited);
}

void AuctionHouseBot::RecordHouseSale(uint32 buyerAccount, uint32 itemId)
{
    if (!buyerAccount || !itemId)
        return;
    uint32 const now = uint32(GameTime::GetGameTime().count());
    // Bounded (HouseSalesMax): the entries older than 24 hours go first, then the whole table if it is still full.
    if (BoughtFromHouse.size() >= CoaEconomyRules::HouseSalesMax)
    {
        for (auto it = BoughtFromHouse.begin(); it != BoughtFromHouse.end();)
            it = CoaEconomyRules::BoughtFromHouseRecently(it->second, now) ? std::next(it) : BoughtFromHouse.erase(it);
        if (BoughtFromHouse.size() >= CoaEconomyRules::HouseSalesMax)
            BoughtFromHouse.clear();
    }
    BoughtFromHouse[CoaEconomyRules::HouseSaleKey(buyerAccount, itemId)] = now;
}

bool AuctionHouseBot::BoughtFromBotsRecently(uint32 account, uint32 itemId) const
{
    auto const found = BoughtFromHouse.find(CoaEconomyRules::HouseSaleKey(account, itemId));
    return found != BoughtFromHouse.end() &&
           CoaEconomyRules::BoughtFromHouseRecently(found->second, uint32(GameTime::GetGameTime().count()));
}

bool AuctionHouseBot::IsHouseCharacter(uint32 guidLow) const
{
    for (AuctionHouseBotCharacter const& character : AHCharacters)
        if (character.CharacterGUID == guidLow)
            return true;
    return false;
}

bool AuctionHouseBot::SoldByBots(ObjectGuid owner) const
{
    return IsHouseCharacter(owner.GetCounter()) ||
           sPlayerbotAIConfig.IsInRandomAccountList(sCharacterCache->GetCharacterAccountIdByGuid(owner));
}

uint64 AuctionHouseBot::HouseCheapestNow(AuctionHouseObject* house, uint32 itemId) const
{
    uint64 cheapest = 0;
    if (!house)
        return 0;
    for (auto const& [id, entry] : house->GetAuctions())
        if (entry && entry->item_template == itemId && entry->buyout && entry->itemCount &&
            IsHouseCharacter(entry->owner.GetCounter()))
        {
            uint64 const perItem = entry->buyout / entry->itemCount;
            if (!cheapest || perItem < cheapest)
                cheapest = perItem;
        }
    return cheapest;
}

uint64 AuctionHouseBot::GetVendorBuyPrice(uint32 itemId) const
{
    auto found = vendorBuyPrices.find(itemId);
    return found == vendorBuyPrices.end() ? 0 : found->second.price;
}

uint64 AuctionHouseBot::VendorGuardCap(uint32 itemId, uint64 payPerItem) const
{
    auto found = vendorBuyPrices.find(itemId);
    if (found == vendorBuyPrices.end() ||
        !CoaEconomyRules::VendorGuardApplies(found->second.unlimited, found->second.perDay, payPerItem, found->second.price))
        return payPerItem;
    return CoaEconomyRules::VendorSafeCap(payPerItem, found->second.price);
}

// The common crafting materials (CoaEconomyRules::MaterialFloorItems) always on offer in the faction houses: a full
// stack listed for each one missing up to MaterialFloor.Stacks auctions, players' and bots' auctions counted. At the
// market price (CalculateItemValue: the house-wide scale, the learned prices), never under another seller's lowest
// price per item. Inside the house seller's quota; what the realm's population cannot reach yet stays out (LaunchCurve).
uint32 AuctionHouseBot::ListMaterialFloor(std::vector<Player*> const& AHBPlayers, FactionSpecificAuctionHouseConfig* config,
    AuctionHouseObject* auctionHouse, AuctionHouseEntry const* ahEntry, std::unordered_set<uint32> const& sellers, uint32 room)
{
    if (!MaterialFloorEnabled || !room || AHBPlayers.empty() || !auctionHouse || !ahEntry ||
        !CoaEconomyRules::FloorServesHouse(config->GetAHID()))
        return 0;

    std::vector<uint32> items = CoaEconomyRules::MaterialFloorItems();
    if (MaterialFloorConsumables)
        items.insert(items.end(), CoaEconomyRules::FloorConsumables().begin(), CoaEconomyRules::FloorConsumables().end());
    std::unordered_set<uint32> const floorItems(items.begin(), items.end());
    std::unordered_map<uint32, uint32> stacks;       // item -> its auctions, every seller
    std::unordered_map<uint32, uint64> lowestOther;  // item -> lowest buyout per item asked by another seller
    for (auto const& [id, auction] : auctionHouse->GetAuctions())
    {
        if (!auction || !floorItems.count(auction->item_template))
            continue;
        ++stacks[auction->item_template];
        if (sellers.count(auction->owner.GetCounter()) || !auction->buyout || !auction->itemCount)
            continue;
        uint64 const perItem = auction->buyout / auction->itemCount;
        auto low = lowestOther.find(auction->item_template);
        if (low == lowestOther.end() || perItem < low->second)
            lowestOther[auction->item_template] = perItem;
    }

    uint32 listed = 0;
    auto trans = CharacterDatabase.BeginTransaction();
    for (uint32 itemId : items)
    {
        if (listed >= room)
            break;
        auto const found = stacks.find(itemId);
        uint32 const want = CoaEconomyRules::FloorStacksToList(found == stacks.end() ? 0 : found->second,
                                                               MaterialFloorStacks, room - listed);
        if (!want)
            continue;
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
        if (!proto || !sCoaLaunchCurve->AllowsListing(*proto) ||
            !sCoaLaunchCurve->AllowsUnitPrice(GetHouseLowestBuyoutPerItem(proto)))
            continue;
        auto const low = lowestOther.find(itemId);
        uint64 const lowest = low == lowestOther.end() ? 0 : low->second;
        // 3.2: a stocked material is listed in a stack of the class cap (MaxStackSize.*), not a full CoA stack of 1000.
        uint32 const stackCount = std::max<uint32>(1, ListingStackCap(proto));

        for (uint32 n = 0; n < want; ++n)
        {
            uint64 bidPrice = 0;
            uint64 buyoutPrice = 0;
            CalculateItemValue(proto, bidPrice, buyoutPrice);
            CoaEconomyRules::AskedPrice const asked = CoaEconomyRules::HouseAskAboveVendor(
                bidPrice, CoaEconomyRules::FloorUnitPrice(buyoutPrice, lowest), proto->SellPrice);
            bidPrice = asked.bid;
            buyoutPrice = asked.buyout;

            Player* seller = AHBPlayers[urand(0, AHBPlayers.size() - 1)];
            Item* item = Item::CreateItem(itemId, 1, seller);
            if (!item)
                break;
            item->AddToUpdateQueueOf(seller);
            item->SetCount(stackCount);

            uint32 const etime = urand(ListingExpireTimeInSecondsMin, ListingExpireTimeInSecondsMax);
            AuctionEntry* auctionEntry = new AuctionEntry();
            auctionEntry->Id = sObjectMgr->GenerateAuctionID();
            auctionEntry->houseId = AuctionHouseId(config->GetAHID());
            auctionEntry->item_guid = item->GetGUID();
            auctionEntry->item_template = itemId;
            auctionEntry->itemCount = stackCount;
            auctionEntry->owner = seller->GetGUID();
            auctionEntry->startbid = uint32(std::min<uint64>(bidPrice * stackCount, MAX_MONEY_AMOUNT));
            auctionEntry->buyout = uint32(std::min<uint64>(buyoutPrice * stackCount, MAX_MONEY_AMOUNT));
            auctionEntry->bid = 0;
            auctionEntry->deposit = sAuctionMgr->GetAuctionDeposit(ahEntry, etime, item, stackCount);
            auctionEntry->expire_time = time_t(etime) + time(nullptr);
            auctionEntry->auctionHouseEntry = ahEntry;
            item->SaveToDB(trans);
            item->RemoveFromUpdateQueueOf(seller);
            sAuctionMgr->AddAItem(item);
            auctionHouse->AddAuction(auctionEntry);
            auctionEntry->SaveToDB(trans);
            ++listed;
            CoaEconomy::Data::RecordAhBot(1, 0, 0, 0);
        }
    }
    CharacterDatabase.CommitTransaction(trans);
    if (debug_Out && listed)
        LOG_INFO("playerbots.coa", "AHSeller: material floor, {} stacks listed in house {}", listed, config->GetAHID());
    return listed;
}

bool AuctionHouseBot::HandleAdvancedListingRuleUseDropRates(ItemTemplate const*& proto)
{
    // The AHBot has chosen a rare/epic armor/weapon/recipe, so select another item
    //   of that type based on drop rates. This way ListProportions are respected.

    // Custom items missing from Item.dbc skip the core's class/quality validation, so bounds check before indexing
    if (proto->Class >= ItemTiersByClassAndQuality.size() || proto->Quality >= ItemTiersByClassAndQuality[proto->Class].size())
        return false;

    // Roll for rarity tier
    double r = 100.0 * (urand(0, INT32_MAX) / static_cast<double>(INT32_MAX));
    int tier = GetItemDropChanceTier(r);

    // If chosen tier is empty, search more common tiers until not empty
    auto& tierBuckets = ItemTiersByClassAndQuality[proto->Class][proto->Quality];
    while (tierBuckets[tier].empty() && tier > 0) {
        tier--;
    }

    // Pull a random item from selected rarity tier
    uint32 itemID = proto->ItemId;
    auto& bucket = tierBuckets[tier];
    if (!bucket.empty())
    {
        itemID = bucket[rand() % bucket.size()];
        proto = sObjectMgr->GetItemTemplate(itemID);
        if (!proto)
        {
            if (debug_Out)
                LOG_ERROR("module", "AHSeller: prototype == NULL");
            return false;
        }
    }
    else return false;

    return true;
}

void AuctionHouseBot::PopulateItemDropChances()
{
    InitializeAdvancedListingRuleUseDropRatesTiers();

    if (!AdvancedListingRuleUseDropRatesWeaponEnabled &&
        !AdvancedListingRuleUseDropRatesArmorEnabled &&
        !AdvancedListingRuleUseDropRatesRecipeEnabled)
    {
        LOG_ERROR("module", "AuctionHouseBot: No categories are enabled for AuctionHouseBot.Seller.AdvancedListingRules.UseDropRates");
        return;
    }

    auto handleDropChancesForCategoryAndQuality = [this](ItemClass category, std::set<uint32> affectedQualities) {
        std::string qualities = "";
        int i = 0;
        for (uint32 q : affectedQualities)
        {
            if (i > 0)
                qualities += ",";
            qualities += to_string(q);
            i++;
        }
        PopulateItemDropChancesForCategoryAndQuality(category, qualities);
    };

    if (AdvancedListingRuleUseDropRatesWeaponEnabled)
        handleDropChancesForCategoryAndQuality(ITEM_CLASS_WEAPON, AdvancedListingRuleUseDropRatesWeaponAffectedQualities);
    if (AdvancedListingRuleUseDropRatesArmorEnabled)
        handleDropChancesForCategoryAndQuality(ITEM_CLASS_ARMOR, AdvancedListingRuleUseDropRatesArmorAffectedQualities);
    if (AdvancedListingRuleUseDropRatesRecipeEnabled)
        handleDropChancesForCategoryAndQuality(ITEM_CLASS_RECIPE, AdvancedListingRuleUseDropRatesRecipeAffectedQualities);

    // Erase item candidates that are not crafted, not quest rewards, and missing DB drop rate
    for (auto& [classID, qualityGroups] : ItemCandidatesByItemClassAndQuality)
    {
        for (auto& [qualityID, candidates] : qualityGroups)
        {
            candidates.erase(
                std::remove_if(
                    candidates.begin(),
                    candidates.end(),
                    [&](uint32 id)
                    {
                        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(id);
                        if (!IsItemCategoryQualityInDBDropRatesConfig(proto))
                            return false;

                        bool shouldErase = !IsItemCrafted(id)
                                        && !IsItemQuestReward(id)
                                        && !CachedItemDropRates.contains(id);

                        return shouldErase;
                    }),
                candidates.end()
            );
        }
    }

    if (debug_Out)
    {
        // Show number of items in each tier
        LOG_INFO("module", "AHBot AdvancedListingRule UseDropRates item counts by class and quality after appyling filters:");
        for (size_t i = 0; i < ItemTiersByClassAndQuality.size(); ++i)
        {
            const auto& qualities = ItemTiersByClassAndQuality[i];
            for (size_t j = 0; j < qualities.size(); ++j)
            {
                const auto& tiers = qualities[j];
                for (size_t k = 0; k < tiers.size(); ++k)
                {
                    const auto& items = tiers[k];
                    if (i == ITEM_CLASS_WEAPON)
                        LOG_INFO("module", "Weapon Count: {} Tier {} has {} items", GetQualityName((ItemQualities)j), k, items.size());
                    if (i == ITEM_CLASS_ARMOR)
                        LOG_INFO("module", "Armor Count: {} Tier {} has {} items", GetQualityName((ItemQualities)j), k, items.size());
                    if (i == ITEM_CLASS_RECIPE)
                        LOG_INFO("module", "Recipe Count: {} Tier {} has {} items", GetQualityName((ItemQualities)j), k, items.size());
                }
            }
        }
    }
}

void AuctionHouseBot::PopulateItemDropChancesForCategoryAndQuality(ItemClass category, std::string qualities)
{
    if (qualities.empty())
    {
        LOG_ERROR("module", "AuctionHouseBot: PopulateItemDropChancesForCategoryAndQuality() qualities are not set. "
                            "Verify that mod_ahbot.conf has values for AdvancedListingRules.UseDropRates.<Category>.AffectedQualities. "
                            "Defaulting to '2,3,4,5' to prevent crash.");
        qualities = "2,3,4,5";
    }

    // Search creature loot templates, referenced loot_loot_template, group_loot tables, and object_loot tables for items' drop rates
    std::string directDropString = R"SQL(
        with chances AS (
            SELECT it.entry     AS itemID,
                clt.Chance      AS direct_chance,
                0               AS reference_chance
            FROM creature_template ct
            JOIN creature_loot_template clt ON clt.Entry = ct.lootid
            JOIN item_template it ON it.entry = clt.Item
            WHERE clt.Reference = 0 AND clt.GroupId = 0 AND it.class IN ({}) AND it.quality IN ({})
        )
        SELECT itemID,
                MIN(direct_chance)  AS direct_chance,
                0                   AS reference_chance
                FROM chances
                GROUP BY itemID
    )SQL";

    std::string referenceDropString = R"SQL(
        WITH chances AS (
            SELECT
                rlt.Item AS itemID,
                CASE
                    WHEN COUNT(clt.Entry) > 0 THEN
                        (1.0 / CASE WHEN rgc.groupCount < 6 THEN 6 ELSE rgc.groupCount END)
                        * COALESCE(NULLIF(rlt.Chance,0),1)
                        * COALESCE(NULLIF(MIN(clt.Chance),0),1)
                    ELSE
                        (1.0 / rgc.groupCount) * COALESCE(NULLIF(rlt.Chance,0),1)
                END AS reference_chance
            FROM reference_loot_template rlt
            JOIN (
                SELECT entry, COUNT(*) AS groupCount
                FROM reference_loot_template
                GROUP BY entry
            ) rgc ON rlt.Entry = rgc.entry
            LEFT JOIN creature_loot_template clt
                ON clt.Reference = rlt.Entry
                AND clt.Comment NOT LIKE '%Placeholder%'
            JOIN item_template it ON it.entry = rlt.Item
            WHERE it.class IN ({})
              AND it.quality IN ({})
            GROUP BY rlt.Entry, rlt.Item, rlt.Chance, rgc.groupCount
        )
        SELECT itemID,
               0                     AS direct_chance,
               MIN(reference_chance) AS reference_chance
        FROM chances
        GROUP BY itemID
    )SQL";

    // This will lookup items in referenced_loot_template whose Reference entry is not associated with a creature_loot_template
    std::string danglingReferenceDropString = R"SQL(
        WITH reference_group_counts AS (
            SELECT entry AS referenceID, COUNT(*) AS groupCount
            FROM reference_loot_template
            GROUP BY entry
        ),
        creature_references AS (
            SELECT DISTINCT Reference AS referenceID FROM creature_loot_template WHERE REFERENCE != 0
        ),
        reference_data AS (
            SELECT
                rlt.Entry  AS referenceID,
                rlt.Item   AS itemID,
                rlt.Chance AS referenceChance,
                rgc.groupCount
            FROM reference_loot_template rlt
            JOIN reference_group_counts rgc ON rlt.Entry = rgc.referenceID
        ),
        chances AS (
        SELECT  rd.itemID AS itemID,
                0         AS direct_chance,
                (1.0 / rd.groupCount) * COALESCE(NULLIF(rd.referenceChance, 0), 1) AS reference_chance
            FROM reference_data rd
            JOIN item_template it ON it.entry = rd.itemID
            WHERE it.class IN ({})
            AND it.quality IN ({})
        )

        SELECT  itemID,
                0                     AS direct_chance,
                MIN(reference_chance) AS reference_chance
                FROM chances
                GROUP BY itemID
    )SQL";

    std::string groupDropString = R"SQL(
        WITH group_tables AS (
            SELECT clt.Entry AS loot_entry, clt.GroupId AS group_id, clt.Chance AS chance, clt.Item AS item_id, it.`name` AS itemName, it.class AS itemClass, it.Quality AS itemQuality
            FROM creature_loot_template clt
            JOIN item_template it ON clt.Item = it.entry
            WHERE clt.groupid != 0 AND clt.REFERENCE = 0
        )
        SELECT item_id,
                0 AS direct_chance,
                CASE
                    WHEN chance = 0 THEN (1.0 / item_count) * (1 - POWER(1 - (1.0 / item_count), item_count)) * 100
                    WHEN chance != 0 THEN ((1.0 / item_count) * (1 - POWER(1 - (1.0 / item_count), item_count)) * 100) * chance/100
                END AS reference_chance
            FROM (
                SELECT group_tables.*, COUNT(*) OVER (PARTITION BY loot_entry, group_id) AS item_count
                FROM group_tables
            ) compute_item_count
            WHERE itemClass IN ({}) AND itemQuality IN ({})
    )SQL";

    std::string objectsDropString = R"SQL(
        SELECT it.entry    AS itemID,
               ilt.Chance  AS direct_chance,
               0		   AS reference_chance
            FROM item_loot_template ilt
            JOIN item_template it ON it.entry = ilt.Item
            WHERE it.class IN ({}) AND it.quality IN ({}) AND chance != 0
        UNION ALL
        SELECT it.entry    AS itemID,
               golt.Chance AS direct_chance,
               0		   AS reference_chance
            FROM gameobject_loot_template golt
            JOIN item_template it ON it.entry = golt.Item
            WHERE it.class IN ({}) AND it.quality IN ({}) AND chance != 0
    )SQL";

    QueryResult directResult = WorldDatabase.Query(directDropString, category, qualities);
    QueryResult referenceResult = WorldDatabase.Query(referenceDropString, category, qualities);
    QueryResult danglingReferenceResult = WorldDatabase.Query(danglingReferenceDropString, category, qualities);
    QueryResult groupResult = WorldDatabase.Query(groupDropString, category, qualities);
    QueryResult objectsDropResult = WorldDatabase.Query(objectsDropString,
                                                        category, qualities,
                                                        category, qualities);
    if (!directResult || !referenceResult || !danglingReferenceResult || !groupResult || !objectsDropResult)
    {
        LOG_ERROR("module", "AuctionHouseBot: PopulateItemDropChances() failed to query items' drop rates.");
        return;
    }

    // Add drop rate of all results to CachedItemDropRates
    auto parseResults = [this](QueryResult result, bool overwriteDropRate)
    {
        do {
            Field* fields = result->Fetch();
            double directDropChance = 0.0;
            double referenceDropChance = 0.0;
            uint32 itemID = fields[0].Get<uint32>();

            // Ignore quest rewards and crafted items, they have "100%" drop rate
            if (IsItemQuestReward(itemID) || IsItemCrafted(itemID))
                continue;

            if (CachedItemDropRates.contains(itemID) && !overwriteDropRate)
                continue;

            if (!fields[1].IsNull())
                directDropChance = fields[1].Get<double>();
            if (!fields[2].IsNull())
                referenceDropChance = fields[2].Get<double>();

            // Choose higher of two rates (one is normally 0), then raise to MinDropRate if less than
            double higherDropChance = (directDropChance > referenceDropChance) ? directDropChance : referenceDropChance;
            higherDropChance = (higherDropChance < AdvancedListingRuleUseDropRatesMinDropRate) ? AdvancedListingRuleUseDropRatesMinDropRate : higherDropChance;

            if (CachedItemDropRates[itemID] < higherDropChance)
                CachedItemDropRates[itemID] = higherDropChance;

        } while (result->NextRow());
    };

    parseResults(directResult, true);
    parseResults(referenceResult, true);
    parseResults(danglingReferenceResult, false);
    parseResults(groupResult, true);
    parseResults(objectsDropResult, true);

    // Populate drop rates Tiers
    for (auto& [classID, qualityGroups] : ItemCandidatesByItemClassAndQuality)
    {
        for (auto& [qualityID, candidates] : qualityGroups)
        {
            for (uint32 id : candidates)
            {
                ItemTemplate const* proto = sObjectMgr->GetItemTemplate(id);
                if (!proto || !IsItemCategoryQualityInDBDropRatesConfig(proto))
                    continue;

                // Custom items missing from Item.dbc skip the core's class/quality validation, so bounds check
                if (proto->Class >= ItemTiersByClassAndQuality.size() || proto->Quality >= ItemTiersByClassAndQuality[proto->Class].size())
                    continue;

                // Skip items that haven't been populated yet.
                if (!CachedItemDropRates.contains(id))
                    continue;

                double rate = CachedItemDropRates[id];
                int tier = GetItemDropChanceTier(rate);
                ItemTiersByClassAndQuality[proto->Class][proto->Quality][tier].push_back(id);
            }
        }
    }

    // Remove duplicates
    for (auto& byClass : ItemTiersByClassAndQuality)
        for (auto& byQuality : byClass)
            for (auto& byTier : byQuality) {
                std::sort(byTier.begin(), byTier.end());
                byTier.erase(std::unique(byTier.begin(), byTier.end()), byTier.end());
            }
}

void AuctionHouseBot::InitializeAdvancedListingRuleUseDropRatesTiers()
{
    // Re-initialize to reset
    DropRatesToTierMap = std::map<double, int, std::greater<double>>();
    ItemTiersByClassAndQuality = std::vector<std::vector<std::vector<std::vector<uint32>>>>(17); // 17 Categories
    std::string tiersConfigString = CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.AdvancedListingRules.UseDropRates.TiersConfig", "50,10,5,2,1,0.5,0.2,0.1,0.05,0.02,0.01,0.005");

    // Parse tiers config, populate DropRate -> Tier map for later lookups
    int curTier = 0;
    std::string delimitedValue;
    std::stringstream tiersConfigStream;
    tiersConfigStream.str(tiersConfigString);
    while (std::getline(tiersConfigStream, delimitedValue, ',')) // Process each tier in the string, delimited by the comma ","
    {
        // Trim whitespace
        delimitedValue.erase(0, delimitedValue.find_first_not_of(" \t"));
        delimitedValue.erase(delimitedValue.find_last_not_of(" \t") + 1);

        if (delimitedValue.empty())
        {
            LOG_ERROR("module", "AuctionHouseBot: Empty entry found in AuctionHouseBot.AdvancedListingRules.UseDropRates.TiersConfig: '{}'", tiersConfigString);
            continue;
        }

        double rate = std::stod(delimitedValue);
        if (rate <= 0.0)
        {
            LOG_ERROR("module", "AuctionHouseBot: Invalid (non-positive) drop rate '{}' in AuctionHouseBot.AdvancedListingRules.UseDropRates.TiersConfig: '{}'", delimitedValue, tiersConfigString);
            continue;
        }

        // Check for duplicates
        if (DropRatesToTierMap.contains(rate))
        {
            LOG_ERROR("module", "AuctionHouseBot: Duplicate drop rate '{}' found in AuctionHouseBot.AdvancedListingRules.UseDropRates.TiersConfig: '{}'", rate, tiersConfigString);
            continue;
        }

        DropRatesToTierMap[rate] = curTier;
        curTier++;
    }

    if (DropRatesToTierMap.empty())
        LOG_ERROR("module", "AuctionHouseBot: Failed to parse any valid drop rates from AuctionHouseBot.AdvancedListingRules.UseDropRates.TiersConfig: '{}'", tiersConfigString);

    // Resize ItemTiersByClassAndQuality by tier count
    for (auto& qualities : ItemTiersByClassAndQuality)
    {
        qualities.resize(7);    // 7 Qualities
        for (auto& tiers : qualities)
            tiers.resize(DropRatesToTierMap.size() + 1); // Create an extra "catch-all" bucket
    }
}

void AuctionHouseBot::PopulateQuestRewardItemIDs()
{
    string questRewardsString = R"SQL(
        SELECT DISTINCT item_id
            FROM (
                SELECT RewardItem1 AS item_id FROM quest_template UNION ALL
                SELECT RewardItem2 AS item_id FROM quest_template UNION ALL
                SELECT RewardItem3 AS item_id FROM quest_template UNION ALL
                SELECT RewardItem4 AS item_id FROM quest_template UNION ALL
                SELECT ItemDrop1 AS item_id FROM quest_template UNION ALL
                SELECT ItemDrop2 AS item_id FROM quest_template UNION ALL
                SELECT ItemDrop3 AS item_id FROM quest_template UNION ALL
                SELECT ItemDrop4 AS item_id FROM quest_template UNION ALL
                SELECT RewardChoiceItemID1 AS item_id FROM quest_template UNION ALL
                SELECT RewardChoiceItemID2 AS item_id FROM quest_template UNION ALL
                SELECT RewardChoiceItemID3 AS item_id FROM quest_template UNION ALL
                SELECT RewardChoiceItemID4 AS item_id FROM quest_template UNION ALL
                SELECT RewardChoiceItemID5 AS item_id FROM quest_template UNION ALL
                SELECT RewardChoiceItemID6 AS item_id FROM quest_template
            ) AS quest_rewards
            WHERE item_id != 0
    )SQL";

    QueryResult questRewardsResult = WorldDatabase.Query(questRewardsString);
    if (!questRewardsResult)
    {
        LOG_ERROR("module", "AuctionHouseBot: Quest Rewards lookup failed.");
        return;
    }

    do
    {
        uint32 id = questRewardsResult->Fetch()->Get<uint32>();
        QuestRewardItemIDs.insert(id);
    } while (questRewardsResult->NextRow());
}

int AuctionHouseBot::GetItemDropChanceTier(double dropRate)
{
    for(const auto& pair : DropRatesToTierMap)
    {
        double mapDropRate = pair.first;
        int mapTier = pair.second;
        if (dropRate >= mapDropRate)
            return mapTier;
    }

    // If dropRate is lower than smallest configured tier, return "catch-all" bucket index
    return DropRatesToTierMap.size();
}

void AuctionHouseBot::AddNewAuctionBuyerBotBid(std::vector<Player*> AHBPlayers, FactionSpecificAuctionHouseConfig *config)
{
    if (!BuyingBotEnabled)
    {
        if (debug_Out)
            LOG_INFO("module", "AHBuyer: Disabled");
        return;
    }

    // Pull currentAuctionItemListCount, only from this auction house so no candidate is wasted on another one
    string queryString = "SELECT id FROM auctionhouse WHERE houseid = {} AND itemowner NOT IN ({}) AND buyguid NOT IN ({})";
    if (BuyingBotWillBidAgainstPlayers == false)
        queryString = "SELECT id FROM auctionhouse WHERE houseid = {} AND itemowner NOT IN ({}) AND buyguid NOT IN ({}) AND lastbid = 0";
    QueryResult result = CharacterDatabase.Query(queryString, config->GetAHID(), AHCharactersGUIDsForQuery, AHCharactersGUIDsForQuery);

    if (!result)
        return;

    if (result->GetRowCount() == 0)
        return;

    // Fetches content of selected AH
    AuctionHouseObject* auctionHouse =  sAuctionMgr->GetAuctionsMap(config->GetAHFID());
    vector<uint32> possibleBids;

    do
    {
        uint32 tmpdata = result->Fetch()->Get<uint32>();
        possibleBids.push_back(tmpdata);
    } while (result->NextRow());

    if (HumanBuyer.Enabled)
        FilterHumanBuyerCandidates(config->GetAHID(), possibleBids, auctionHouse);

    // 3.1.4: the common crafting materials other sellers list (a farmer's stacks) are looked at first.
    std::vector<uint32> const& floorList = CoaEconomyRules::MaterialFloorItems();
    std::unordered_set<uint32> const floorItems(floorList.begin(), floorList.end());
    auto isMaterial = [&](uint32 auctionId)
    {
        AuctionEntry const* entry = auctionHouse->GetAuction(auctionId);
        return entry && floorItems.count(entry->item_template);
    };
    // 3.1.4: the house's cheapest ask per item of the floor materials right now (PlayerMatchPay).
    std::unordered_map<uint32, uint64> houseCheapest;
    if (MaterialBuyerEnabled && MaterialBuyerPlayerMatchesHouse)
    {
        std::unordered_set<uint32> houseSellers;
        for (AuctionHouseBotCharacter const& seller : AHCharacters)
            houseSellers.insert(seller.CharacterGUID);
        for (auto const& [id, entry] : auctionHouse->GetAuctions())
        {
            if (!entry || !entry->buyout || !entry->itemCount || !floorItems.count(entry->item_template) ||
                !houseSellers.count(entry->owner.GetCounter()))
                continue;
            uint64 const perItem = entry->buyout / entry->itemCount;
            auto found = houseCheapest.find(entry->item_template);
            if (found == houseCheapest.end() || perItem < found->second)
                houseCheapest[entry->item_template] = perItem;
        }
    }
    // 3.1.4: the random bots' material auctions are left out (MaterialBuyerSkips): the buyer rewards players who farm.
    if (MaterialBuyerEnabled && !MaterialBuyerBuyFromBots)
        possibleBids.erase(std::remove_if(possibleBids.begin(), possibleBids.end(), [&](uint32 auctionId)
        {
            AuctionEntry const* entry = auctionHouse->GetAuction(auctionId);
            return entry && floorItems.count(entry->item_template) &&
                   CoaEconomyRules::MaterialBuyerSkips(false, sPlayerbotAIConfig.IsInRandomAccountList(
                       sCharacterCache->GetCharacterAccountIdByGuid(entry->owner)));
        }), possibleBids.end());
    std::size_t materialCandidates = 0;
    if (MaterialBuyerEnabled)
        materialCandidates = std::size_t(std::stable_partition(possibleBids.begin(), possibleBids.end(), isMaterial) -
                                         possibleBids.begin());

    int randBuyingBotBuyCandidatesPerBuyCycle = urand(BuyingBotBuyCandidatesPerBuyCycleMin, BuyingBotBuyCandidatesPerBuyCycleMax);
    uint32 materialLooks = 0;  // 3.1.4: looks at farmers' materials this cycle (BuyerLookUsesSlot)
    for (int count = 1; count <= randBuyingBotBuyCandidatesPerBuyCycle; ++count)
    {
        // Do we have anything to bid? If not, stop here.
        if (possibleBids.empty())
        {
            //if (debug_Out) sLog->outError( "AHBuyer: I have no items to bid on.");
            count = randBuyingBotBuyCandidatesPerBuyCycle;
            continue;
        }

        // Choose random auction from possible currentAuctionItemListCount, a crafting material first while any is left
        std::size_t const vectorPos = CoaEconomyRules::BuyerCandidate(materialCandidates, possibleBids.size(), urand(0, 0x7FFFFFFF));
        if (vectorPos < materialCandidates)
        {
            --materialCandidates;
            // 3.1.4: a look at a material is free (a purchase takes the candidate back below), so every seller's
            // materials are looked at each cycle, up to MaterialLooksPerCycle.
            if (!CoaEconomyRules::BuyerLookUsesSlot(true, ++materialLooks))
                --count;
        }
        vector<uint32>::iterator iter = possibleBids.begin();
        advance(iter, vectorPos);

        // from auctionhousehandler.cpp, creates auction pointer & player pointer
        AuctionEntry* auction = auctionHouse->GetAuction(*iter);

        // Erase the auction from the vector to prevent bidding on item in next iteration.
        possibleBids.erase(iter);

        if (!auction)
            continue;

        // get exact item information
        Item *pItem = sAuctionMgr->GetAItem(auction->item_guid);
        if (!pItem || pItem->GetCount() == 0)
        {
            if (debug_Out)
                LOG_ERROR("module", "AHBuyer: Item {} doesn't exist, perhaps bought already?", auction->item_guid.ToString());
            continue;
        }

        // get item prototype
        ItemTemplate const* prototype = sObjectMgr->GetItemTemplate(auction->item_template);
        if (!prototype)
        {
            if (debug_Out)
                LOG_ERROR("module", "AHBuyer: Item template {} for auction {} does not exist, skipping", auction->item_template, auction->Id);
            continue;
        }

        // Ammunition is of no use on CoA: the house never buys it either.
        if (CoaEconomyRules::IsAmmo(prototype->Class))
            continue;

        bool const material = MaterialBuyerEnabled && floorItems.count(prototype->ItemId);
        // 3.1.4: never a material the realm's population cannot reach yet (LaunchCurve, the level front).
        if (material && !sCoaLaunchCurve->AllowsListing(*prototype))
            continue;
        // 3.1.4: one account's daily share of the material purchases (all its characters together).
        uint32 const sellerAccount = material ? sCharacterCache->GetCharacterAccountIdByGuid(auction->owner) : 0;
        uint32 const buyDay = uint32(GameTime::GetGameTime().count() / DAY);
        // Only buy what the seller bot itself could list, if configured (the crafting materials always)
        if (BuyingBotOnlyBuyListableItems && !material && !IsItemListableBySeller(prototype))
        {
            if (debug_Out)
                LOG_INFO("module", "AHBuyer: Item {} is not one the seller bot lists, skipping", prototype->ItemId);
            continue;
        }

        // Cap the purchases made from a single seller each day, if configured
        uint32 sellerGUIDLow = auction->owner.GetCounter();
        uint32 today = uint32(GameTime::GetGameTime().count() / DAY);
        if (BuyingBotMaxPurchasesPerSellerPerDay > 0)
        {
            auto sellerItr = BuyingBotPurchasesBySellerToday.find(sellerGUIDLow);
            if (sellerItr != BuyingBotPurchasesBySellerToday.end() && sellerItr->second.first == today &&
                sellerItr->second.second >= BuyingBotMaxPurchasesPerSellerPerDay)
            {
                if (debug_Out)
                    LOG_INFO("module", "AHBuyer: Seller {} reached the daily purchase cap, skipping", sellerGUIDLow);
                continue;
            }
        }

        // Calculate a potential price for the item
        uint64 willingToSpendPerItemPrice = 0;
        uint64 discardBidPrice = 0;
        CalculateItemValue(prototype, discardBidPrice, willingToSpendPerItemPrice);
        // A crafting material: up to MaterialBuyer.PricePercent of the house's value, so a farmer listing near the house's
        // price sells (AcceptablePriceModifier, 65 %, made them go far under it); under the house's own lowest price
        // (ArbitrageMarginPercent) and under an NPC vendor's price.
        // 3.1.4: a player's stack (not a bot's) at or under the house's cheapest ask sells at its own price
        // (PlayerMatchPay), unless that account bought this item from the house in the last 24 hours.
        bool const playerSeller = material && !sPlayerbotAIConfig.IsInRandomAccountList(sellerAccount);
        auto const cheapest = houseCheapest.find(prototype->ItemId);
        uint64 const houseCheapestNow = cheapest == houseCheapest.end() ? 0 : cheapest->second;
        bool const matchesHouse = MaterialBuyerPlayerMatchesHouse && playerSeller && houseCheapestNow;
        if (matchesHouse)
        {
            if (BoughtFromBotsRecently(sellerAccount, prototype->ItemId))
            {
                static std::unordered_map<uint32, uint32> rebuyLogged;  // auction -> day logged
                if (rebuyLogged[auction->Id] != buyDay)
                {
                    rebuyLogged[auction->Id] = buyDay;
                    LOG_INFO("playerbots.coa", "CoaEconomy: house refused material {} x{} from account {} for {} copper: "
                             "bought from the house or a bot in the last 24 hours", prototype->ItemId, auction->itemCount,
                             sellerAccount, auction->buyout);
                }
                continue;
            }
        }
        if (material)
            willingToSpendPerItemPrice = CoaEconomyRules::PlayerMatchPay(matchesHouse, true, houseCheapestNow,
                CoaEconomyRules::MaterialBuyerPay(willingToSpendPerItemPrice, MaterialBuyerPricePercent,
                    GetHouseLowestBuyoutPerItem(prototype), HumanBuyer.ArbitrageMarginPercent, 0));
        else
            willingToSpendPerItemPrice = (uint64)((float)willingToSpendPerItemPrice * BuyingBotAcceptablePriceModifier);
        // 3.1.4 guard, every item: nothing an NPC vendor sells in unlimited stock (or in a limited stock worth over
        // 10 gold a day) is bought at a price that pays (VendorGuardCap).
        uint64 const beforeGuard = willingToSpendPerItemPrice;
        willingToSpendPerItemPrice = VendorGuardCap(prototype->ItemId, willingToSpendPerItemPrice);
        // One line per farmer's auction a day that only the vendor guard stops (it would buy it otherwise).
        if (material && willingToSpendPerItemPrice < beforeGuard &&
            CoaEconomyRules::MaterialBuyerTakes(auction->buyout, pItem->GetCount(), beforeGuard) &&
            !CoaEconomyRules::MaterialBuyerTakes(auction->buyout, pItem->GetCount(), willingToSpendPerItemPrice))
        {
            static std::unordered_map<uint32, uint32> guardLogged;  // auction -> day logged
            if (guardLogged[auction->Id] != buyDay)
            {
                guardLogged[auction->Id] = buyDay;
                LOG_INFO("playerbots.coa", "CoaEconomy: house refused material {} x{} from account {} for {} copper: "
                         "vendor guard (pays {} copper an item at most, vendor price {})", prototype->ItemId,
                         auction->itemCount, sellerAccount, auction->buyout, willingToSpendPerItemPrice,
                         GetVendorBuyPrice(prototype->ItemId));
            }
        }

        // No arbitrage: the house never pays more than a share of the lowest price it asks itself,
        // so buying from the house to sell back to it can never pay
        // (a player's stack matched to the house's ask is held by the 24-hour rule instead)
        if (HumanBuyer.Enabled && !matchesHouse)
        {
            willingToSpendPerItemPrice = CoaEconomyRules::ArbitrageCap(willingToSpendPerItemPrice,
                GetHouseLowestBuyoutPerItem(prototype), HumanBuyer.ArbitrageMarginPercent);
        }
        uint64 willingToPayForStackPrice = willingToSpendPerItemPrice * pItem->GetCount();

        // Determine if it's a bid, buyout, or skip
        bool doBuyout = false;
        bool doBid = false;
        uint64 calcBidAmount = 0;

        if (material)
        {
            // A farmer's stack: its own buyout, never a bid, never more than asked (MaterialBuyerTakes).
            doBuyout = CoaEconomyRules::MaterialBuyerTakes(auction->buyout, pItem->GetCount(), willingToSpendPerItemPrice);
            // One account's daily share (all its characters together), looked at for a stack it would buy.
            auto& sold = MaterialBuyerSoldToday[sellerAccount];
            if (std::get<0>(sold) != buyDay)
                sold = {buyDay, 0, 0};
            if (doBuyout && !CoaEconomyRules::AccountMaySell(std::get<1>(sold), std::get<2>(sold), auction->buyout,
                                                             MaterialBuyerPerAccountPerDay,
                                                             uint64(MaterialBuyerGoldPerAccountPerDay) * GOLD))
            {
                // One line per refused auction a day (the buyer looks at it again each cycle).
                static std::unordered_map<uint32, uint32> refusedLogged;  // auction -> day logged
                if (refusedLogged[auction->Id] != buyDay)
                {
                    refusedLogged[auction->Id] = buyDay;
                    LOG_INFO("playerbots.coa", "CoaEconomy: house refused material {} x{} from account {} for {} copper: "
                             "daily cap ({} auctions, {} copper bought today)", prototype->ItemId, auction->itemCount,
                             sellerAccount, auction->buyout, std::get<1>(sold), std::get<2>(sold));
                }
                continue;
            }
        }
        else if (auction->buyout != 0 && auction->buyout < willingToPayForStackPrice)
            doBuyout = true;
        else
        {
            if (auction->bid == 0 && auction->startbid <= willingToPayForStackPrice)
            {
                doBid = true;
                if (BuyingBotAlwaysBidMaxCalculatedPrice == true)
                    calcBidAmount = willingToPayForStackPrice;
                else
                    calcBidAmount = auction->startbid;
            }
            else if (auction->bid != 0 && (auction->bid + auction->GetAuctionOutBid()) < willingToPayForStackPrice)
            {
                doBid = true;
                if (BuyingBotAlwaysBidMaxCalculatedPrice == true)
                    calcBidAmount = willingToPayForStackPrice;
                else
                    calcBidAmount = auction->bid + auction->GetAuctionOutBid();
            }
        }

        bool rivalBid = false;
        if (HumanBuyer.Enabled && (doBuyout || doBid))
        {
            // A rival bidder: when a player already bids, sometimes outbid them instead of buying out
            if (doBuyout && auction->bid != 0 && urand(1, 100) <= HumanBuyer.RivalPercent &&
                auction->bid + auction->GetAuctionOutBid() < willingToPayForStackPrice)
            {
                doBuyout = false;
                doBid = true;
                rivalBid = true;
                calcBidAmount = auction->bid + auction->GetAuctionOutBid();
            }

            // People jump on bargains and hesitate near their limit: chance = base x (wanted / asked)^2
            uint64 const asked = doBuyout ? uint64(auction->buyout) : calcBidAmount;
            double const chance = CoaEconomyRules::PurchaseChance(HumanBuyer.BaseChancePercent, willingToPayForStackPrice, asked);
            if (rand_norm() >= chance)
            {
                doBuyout = false;
                doBid = false;
            }
        }

        // Check that the item isn't listed above Vendor sell price. Out-of-range entries (items added after the
        // price table was built) get UINT32_MAX, which behaves the same as "not sold by a vendor"
        bool preventedOverpayingForVendorItem = false;
        uint32 vendorSellPrice = prototype->ItemId < vendorItemsPrices.size() ? vendorItemsPrices[prototype->ItemId] : UINT32_MAX;
        if (PreventOverpayingForVendorItems && vendorSellPrice > 0)
        {
            if (doBuyout && auction->buyout > vendorSellPrice)
            {
                doBuyout = false;
                preventedOverpayingForVendorItem = true;
            }
            if (doBid && calcBidAmount > vendorSellPrice)
            {
                doBid = false;
                preventedOverpayingForVendorItem = true;
            }
        }

        if (debug_Out)
        {
            LOG_INFO("module", "-------------------------------------------------");
            LOG_INFO("module", "AHBuyer: Info for Auction #{}:", auction->Id);
            LOG_INFO("module", "AHBuyer: AuctionHouse: {}", auction->GetHouseId());
            LOG_INFO("module", "AHBuyer: Owner: {}", auction->owner.ToString());
            LOG_INFO("module", "AHBuyer: Bidder: {}", auction->bidder.ToString());
            LOG_INFO("module", "AHBuyer: Expire Time: {}", uint32(auction->expire_time));
            LOG_INFO("module", "AHBuyer: Item GUID: {}", auction->item_guid.ToString());
            LOG_INFO("module", "AHBuyer: Item Template: {}", auction->item_template);
            LOG_INFO("module", "AHBuyer: Item Info:");
            LOG_INFO("module", "AHBuyer: Item ID: {}", prototype->ItemId);
            LOG_INFO("module", "AHBuyer: Vendor Buy Price: {}", prototype->BuyPrice);
            LOG_INFO("module", "AHBuyer: Vendor Sell Price (Base): {}", prototype->SellPrice);
            if (PreventOverpayingForVendorItems == true)
                LOG_INFO("module", "AHBuyer: Vender Sell Price (Vendor): {}", vendorSellPrice);
            LOG_INFO("module", "AHBuyer: Deposit: {}", auction->deposit);
            LOG_INFO("module", "AHBuyer: Bonding: {}", prototype->Bonding);
            LOG_INFO("module", "AHBuyer: Quality: {}", prototype->Quality);
            LOG_INFO("module", "AHBuyer: Item Level: {}", prototype->ItemLevel);
            LOG_INFO("module", "AHBuyer: Ammo Type: {}", prototype->AmmoType);
            LOG_INFO("module", "AHBuyer: Stack Size: {}", pItem->GetCount());
            LOG_INFO("module", "AHBuyer: Starting Bid: {}", auction->startbid);
            LOG_INFO("module", "AHBuyer: Current Bid: {}", auction->bid);
            LOG_INFO("module", "AHBuyer: Buyout Price: {}", auction->buyout);
            LOG_INFO("module", "AHBuyer: Willing To Pay Per Item Price (Buyout): {}", willingToSpendPerItemPrice);
            LOG_INFO("module", "AHBuyer: Willing To Pay For Stack Price (Buyout): {}", willingToPayForStackPrice);
            LOG_INFO("module", "AHBuyer: Calculated Bid Amount (0 means too expensive to bid): {}", calcBidAmount);
            LOG_INFO("module", "AHBuyer: Decided to Buyout?: {}", doBuyout);
            LOG_INFO("module", "AHBuyer: Decided to Bid?: {}", doBid);
            LOG_INFO("module", "AHBuyer: Bid settled at once (InstantBids)?: {}", doBid && !doBuyout && BuyingBotInstantBids);
            LOG_INFO("module", "AHBuyer: Stopped from buying due to 'PreventOverpayingForVendorItems'?: {}", preventedOverpayingForVendorItem);
            LOG_INFO("module", "-------------------------------------------------");
        }

        if ((doBid || doBuyout) && BuyingBotMaxPurchasesPerSellerPerDay > 0)
        {
            auto& sellerPurchases = BuyingBotPurchasesBySellerToday[sellerGUIDLow];
            if (sellerPurchases.first != today)
                sellerPurchases = { today, 0 };
            ++sellerPurchases.second;
        }

        Player* AHBplayer = AHBPlayers[urand(0, AHBPlayers.size() - 1)];

        // With InstantBids, an acceptable bid wins the auction at once: the seller is paid the bid now, not at expiry
        bool const settleNow = doBuyout || (doBid && BuyingBotInstantBids && !rivalBid);

        if (doBid && !settleNow)
        {
            auto trans = CharacterDatabase.BeginTransaction();

            if (auction->bidder)
                sAuctionMgr->SendAuctionOutbiddedMail(auction, calcBidAmount, AHBplayer, trans);

            auction->bidder = AHBplayer->GetGUID();
            auction->bid = calcBidAmount;

            sAuctionMgr->GetAuctionHouseSearcher()->UpdateBid(auction);

            CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_UPD_AUCTION_BID);
            stmt->SetData(0, auction->bidder.GetCounter());
            stmt->SetData(1, auction->bid);
            stmt->SetData(2, auction->Id);
            trans->Append(stmt);

            CharacterDatabase.CommitTransaction(trans);
        }
        else if (settleNow)
        {
            uint64 const price = doBuyout ? uint64(auction->buyout) : calcBidAmount;
            CoaEconomy::Data::RecordAhBot(0, 1, 0, price);
            if (material)
            {
                if (!CoaEconomyRules::BuyerLookUsesSlot(true, materialLooks))
                    ++count;  // a purchase takes one of the cycle's candidates (the look itself was free)
                auto& sold = MaterialBuyerSoldToday[sellerAccount];
                ++std::get<1>(sold);
                std::get<2>(sold) += price;
                LOG_INFO("playerbots.coa", "CoaEconomy: house bought material {} x{} from seller {} (account {}) for {} copper (house {})",
                         prototype->ItemId, auction->itemCount, auction->owner.GetCounter(), sellerAccount, price,
                         config->GetAHID());
            }
            auto trans = CharacterDatabase.BeginTransaction();

            if ((auction->bidder) && (AHBplayer->GetGUID() != auction->bidder))
                sAuctionMgr->SendAuctionOutbiddedMail(auction, price, AHBplayer, trans);
            auction->bidder = AHBplayer->GetGUID();
            auction->bid = price;

            // Send mails to buyer & seller
            // 3.4: the house buys without the core's hook: its purchase of a bot's followed piece is noted here.
            CoaEconomy::ItemTrail::NoteAuction(auction, CoaItemTrailRules::Step::Sold, price, "ahbot");
            sAuctionMgr->SendAuctionSuccessfulMail(auction, trans);
            sAuctionMgr->SendAuctionWonMail(auction, trans);
            auction->DeleteFromDB(trans);

            sAuctionMgr->RemoveAItem(auction->item_guid);
            auctionHouse->RemoveAuction(auction);
            CharacterDatabase.CommitTransaction(trans);
        }
    }
}

void AuctionHouseBot::LoadRaritySettings()
{
    RarityEnabled = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.Rarity.Enable", true, false);
    RarityPremium = std::max(0.0, double(CoaEconomy::Conf::Get<float>("AiPlayerbot.CoaEconomy.Rarity.PremiumPercent", 100.0f)) / 100.0);
    RarityCommonRate = std::max(0.000001, double(CoaEconomy::Conf::Get<float>("AiPlayerbot.CoaEconomy.Rarity.CommonDropPercent", 5.0f)));
    RarityRareRate = std::clamp(double(CoaEconomy::Conf::Get<float>("AiPlayerbot.CoaEconomy.Rarity.RareDropPercent", 0.01f)), 0.0000001, RarityCommonRate * 0.999);
}

// 1 for an item dropping at CommonDropPercent or more, up to 1 + PremiumPercent for RareDropPercent or less,
// on a log scale in between. Only items with a known drop rate (UseDropRates lists) get a premium.
double AuctionHouseBot::GetRarityPriceFactor(uint32 itemId) const
{
    if (!RarityEnabled)
        return 1.0;
    auto found = CachedItemDropRates.find(itemId);
    if (found == CachedItemDropRates.end() || found->second <= 0.0)
        return 1.0;
    return CoaEconomyRules::RarityFactor(found->second, RarityPremium, RarityCommonRate, RarityRareRate);
}

uint64 AuctionHouseBot::GetReferencePricePerItem(ItemTemplate const* itemProto)
{
    if (!itemProto || (!SellingBotEnabled && !BuyingBotEnabled))
        return 0;
    return GetHouseLowestBuyoutPerItem(itemProto);
}

thread_local bool AuctionHouseBot::PriceRollLowest = false;

uint64 AuctionHouseBot::GetHouseLowestBuyoutPerItem(ItemTemplate const* itemProto)
{
    uint64 bid = 0;
    uint64 buyout = 0;
    PriceRollLowest = true;
    CalculateItemValue(itemProto, bid, buyout);
    PriceRollLowest = false;
    return buyout;
}

void AuctionHouseBot::LoadHumanBuyerSettings()
{
    HumanBuyer.Enabled = CoaEconomy::Conf::Get<bool>("AiPlayerbot.CoaEconomy.Buyer.Enable", true, false);
    HumanBuyer.DelayMinSeconds = CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.Buyer.DelayMinSeconds", 60);
    HumanBuyer.DelayMaxSeconds = std::max(HumanBuyer.DelayMinSeconds,
        CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.Buyer.DelayMaxSeconds", 900));
    HumanBuyer.BaseChancePercent = std::min<uint32>(100, CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.Buyer.BaseChancePercent", 35));
    HumanBuyer.RivalPercent = std::min<uint32>(100, CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.Buyer.RivalPercent", 25));
    HumanBuyer.ArbitrageMarginPercent = std::min<uint32>(100, CoaEconomy::Conf::Get<uint32>("AiPlayerbot.CoaEconomy.Buyer.ArbitrageMarginPercent", 90));
    if (!HumanBuyer.Enabled)
        HumanBuyerEligibleAt.clear();
}

// Keeps only the auctions the buyer has "noticed": each new auction gets a random delay, longer for
// dearer goods (x1 under 1 gold, x2 under 10, x4 under 100, x8 above). Auctions gone are forgotten.
void AuctionHouseBot::FilterHumanBuyerCandidates(uint32 houseId, std::vector<uint32>& possibleBids, AuctionHouseObject* auctionHouse)
{
    uint32 const now = uint32(GameTime::GetGameTime().count());
    std::unordered_map<uint32, uint32>& known = HumanBuyerEligibleAt[houseId];
    std::unordered_map<uint32, uint32> stillListed;
    std::vector<uint32> eligible;
    for (uint32 auctionId : possibleBids)
    {
        uint32 eligibleAt;
        auto found = known.find(auctionId);
        if (found != known.end())
            eligibleAt = found->second;
        else
        {
            uint64 price = 0;
            if (AuctionEntry* auction = auctionHouse ? auctionHouse->GetAuction(auctionId) : nullptr)
                price = auction->buyout ? auction->buyout : auction->startbid;
            uint32 const factor = CoaEconomyRules::NoticeDelayFactor(price);
            eligibleAt = now + urand(HumanBuyer.DelayMinSeconds, HumanBuyer.DelayMaxSeconds) * factor;
        }
        stillListed[auctionId] = eligibleAt;
        if (now >= eligibleAt)
            eligible.push_back(auctionId);
    }
    known.swap(stillListed);
    possibleBids.swap(eligible);
}

void AuctionHouseBot::Update()
{
    if (AHCharacters.empty() == true)
        return;

    if ((SellingBotEnabled == false) && (BuyingBotEnabled == false))
        return;

    LastBuyCycleCount++;
    LastSellCycleCount++;

    bool buyReady = false;
    bool sellReady = false;

    // Check if an update cycle has been hit. Set # of cycles until next update
    if (LastBuyCycleCount >= CyclesBetweenBuyAction) // Should never be >, but we check anyway
    {
        LastBuyCycleCount = 0;
        CyclesBetweenBuyAction = urand(CyclesBetweenBuyActionMin, CyclesBetweenBuyActionMax);
        buyReady = true;
    }
    if (LastSellCycleCount >= CyclesBetweenSellAction) // Should never be >, but we check anyway
    {
        LastSellCycleCount = 0;
        CyclesBetweenSellAction = urand(CyclesBetweenSellActionMin, CyclesBetweenSellActionMax);
        sellReady = true;
    }

    // Only update if a Buy or Sell update cycle has been hit
    if (!buyReady && !sellReady)
        return;

    // Load all AH Bot Players
    std::vector<std::pair<std::unique_ptr<Player>, std::unique_ptr<WorldSession>>> AHBPlayers;
    AHBPlayers.reserve(AHCharacters.size());
    for (uint32 botIndex = 0; botIndex < AHCharacters.size(); ++botIndex)
    {
        if (ObjectAccessor::FindConnectedPlayer(
            ObjectGuid::Create<HighGuid::Player>(AHCharacters[botIndex].CharacterGUID)))
            continue;

        CurrentBotCharGUID = AHCharacters[botIndex].CharacterGUID;
        std::string accountName = "AuctionHouseBot" + std::to_string(AHCharacters[botIndex].AccountID);

        // Wrap session and player in unique pointer to manage lifetime
        auto session = std::make_unique<WorldSession>(
            AHCharacters[botIndex].AccountID, std::move(accountName), 0, nullptr,
            SEC_PLAYER, sWorld->getIntConfig(CONFIG_EXPANSION), 0, LOCALE_enUS, 0, false, false, 0
        );
        auto player = std::make_unique<Player>(session.get());
        player->Initialize(AHCharacters[botIndex].CharacterGUID);
        ObjectAccessor::AddObject(player.get());
        AHBPlayers.emplace_back(std::move(player), std::move(session));
    }

    if (AHBPlayers.empty())
        return;

    // Create a vector of Player* for passing to methods
    std::vector<Player*> playersPointerVector;
    playersPointerVector.reserve(AHBPlayers.size());
    for (const auto& pair : AHBPlayers)
        playersPointerVector.emplace_back(pair.first.get());

     // List New Auctions
     if (sellReady)
     {
         if (sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_AUCTION) == false)
         {
             AddNewAuctions(playersPointerVector, &AllianceConfig);
             AddNewAuctions(playersPointerVector, &HordeConfig);
         }
         AddNewAuctions(playersPointerVector, &NeutralConfig);
     }

     // Place New Bids
     if (buyReady && BuyingBotBuyCandidatesPerBuyCycleMin > 0)
     {
         if (sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_AUCTION) == false)
         {
             AddNewAuctionBuyerBotBid(playersPointerVector, &AllianceConfig);
             AddNewAuctionBuyerBotBid(playersPointerVector, &HordeConfig);
         }
         AddNewAuctionBuyerBotBid(playersPointerVector, &NeutralConfig);
     }

    // Remove AH Bot Players from world
    for (auto& [player, session] : AHBPlayers)
        ObjectAccessor::RemoveObject(player.get());
}

bool AuctionHouseBot::IsModuleEnabled()
{
    if (!CoaEconomy::Conf::Get<bool>("AuctionHouseBot.Enable", false))
        return false;
    bool sellerEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.EnableSeller", false);
    bool buyerEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.Buyer.Enabled", false);
    if (sellerEnabled == false && buyerEnabled == false)
        return false;
    string charString = CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.GUIDs", "0");
    if ((charString == "0" || charString.empty()) && !UsesAutoCharacter())
    {
        LOG_INFO("module", "AuctionHouseBot: AuctionHouseBot.GUIDs is not configured and AuctionHouseBot.AutoCharacter is off so this module will be disabled");
        return false;
    }
    return true;
}

namespace
{
    constexpr char const* AutoAccountName = "AHBOT";
    constexpr char const* AutoCharacterNames[] = { "Gavelgrin", "Auctioneer", "Auctionbot", "Marketkeeper", "Tradewarden" };
}

bool AuctionHouseBot::UsesAutoCharacter()
{
    string charString = CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.GUIDs", "0");
    if (charString != "0" && !charString.empty())
        return false;
    return CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AutoCharacter", true);
}

uint32 AuctionHouseBot::FindAutoCharacter()
{
    uint32 accountId = AccountMgr::GetId(AutoAccountName);
    if (!accountId)
        return 0;

    QueryResult result = CharacterDatabase.Query("SELECT `guid` FROM `characters` WHERE `account` = {} ORDER BY `guid` LIMIT 1", accountId);
    return result ? (*result)[0].Get<uint32>() : 0;
}

bool AuctionHouseBot::EnsureAutoCharacter()
{
    if (!UsesAutoCharacter() || FindAutoCharacter())
        return false;

    uint32 accountId = AccountMgr::GetId(AutoAccountName);
    if (!accountId)
    {
        std::array<uint8, 16> randomBytes = Acore::Crypto::GetRandomBytes<16>();
        std::string password;
        for (uint8 value : randomBytes)
            password += "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"[value % 32];

        auto [salt, verifier] = Acore::Crypto::SRP6::MakeRegistrationData(AutoAccountName, password);
        LoginDatabase.DirectExecute("INSERT INTO `account` (`username`, `salt`, `verifier`, `expansion`, `reg_mail`, `email`, `joindate`, `locked`) "
            "VALUES ('{}', 0x{}, 0x{}, {}, '', '', NOW(), 1)", AutoAccountName, ByteArrayToHexStr(salt), ByteArrayToHexStr(verifier),
            uint32(sWorld->getIntConfig(CONFIG_EXPANSION)));
        LoginDatabase.DirectExecute("INSERT INTO `realmcharacters` (`realmid`, `acctid`, `numchars`) SELECT `realmlist`.`id`, `account`.`id`, 0 "
            "FROM `realmlist`, `account` LEFT JOIN `realmcharacters` ON `acctid` = `account`.`id` WHERE `acctid` IS NULL");

        accountId = AccountMgr::GetId(AutoAccountName);
        if (!accountId)
        {
            LOG_ERROR("module", "AuctionHouseBot: Could not create the auction account '{}'", AutoAccountName);
            return false;
        }
    }

    std::string name;
    for (char const* candidate : AutoCharacterNames)
    {
        if (!CharacterDatabase.Query("SELECT 1 FROM `characters` WHERE `name` = '{}'", candidate))
        {
            name = candidate;
            break;
        }
    }
    if (name.empty())
    {
        LOG_ERROR("module", "AuctionHouseBot: All default auction character names are taken, set AuctionHouseBot.GUIDs manually");
        return false;
    }

    // Level 1: selling needs no level, and a level 80 character on a new realm would count as its first 80 wherever
    // characters are read by level. An existing auction character is left as it is.
    ObjectGuid::LowType guid = sObjectMgr->GetGenerator<HighGuid::Player>().Generate();
    CharacterDatabase.DirectExecute("INSERT INTO `characters` (`guid`, `account`, `name`, `race`, `class`, `gender`, `level`, `taximask`, "
        "`innTriggerId`, `map`, `zone`, `position_x`, `position_y`, `position_z`, `health`) "
        "VALUES ({}, {}, '{}', 1, 1, 0, 1, '', 0, 0, 12, -8949.95, -132.493, 83.5312, 100)", guid, accountId, name);
    LOG_INFO("module", "AuctionHouseBot: Created auction character '{}' (guid {}) on account '{}'", name, guid, AutoAccountName);
    return true;
}

void AuctionHouseBot::InitializeConfiguration()
{
    debug_Out = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.DEBUG", false);
    debug_Out_Filters = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.DEBUG_FILTERS", false);

    bool enabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.Enable", false);
    SellingBotEnabled = enabled && CoaEconomy::Conf::Get<bool>("AuctionHouseBot.EnableSeller", false);
    BuyingBotEnabled = enabled && CoaEconomy::Conf::Get<bool>("AuctionHouseBot.Buyer.Enabled", false);

    if (!IsModuleEnabled())
    {
        SellingBotEnabled = false;
        BuyingBotEnabled = false;
        return;
    }

    string charString = CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.GUIDs", "0");
    if (UsesAutoCharacter())
    {
        uint32 autoGuid = FindAutoCharacter();
        if (!autoGuid)
        {
            AHCharacters.clear();
            AHCharactersGUIDsForQuery.clear();
            LOG_INFO("module", "AuctionHouseBot: The auction character will be created when the server has started");
            charString.clear();
        }
        else
            charString = std::to_string(autoGuid);
    }
    if (!charString.empty() && charString != "0")
        AddCharacters(charString);

    // Top level overrides
    CompleteItemValueOverrideEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.CompleteItemValueOverride.Enabled", false);
    AddItemValuePairsToItemIDMap(CompleteItemValueOverrideItemListByItemID, CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.CompleteItemValueOverride.Items", ""));
    CompleteItemValueOverrideDoApplyBidVariations = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.CompleteItemValueOverride.DoApplyBidVariations", false);
    CompleteItemValueOverrideDoApplyBuyoutVariations = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.CompleteItemValueOverride.DoApplyBuyoutVariations", false);

    // Buyer & Seller core properties
    SetCyclesBetweenBuyOrSell();
    ReturnExpiredAuctionItemsToBot = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.ReturnExpiredAuctionItemsToBot", false);
    ItemsPerCycle = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ItemsPerCycle", 75);
    AdvancedListingRuleUseDropRatesEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedListingRules.UseDropRates.Enabled", false);
    AdvancedListingRuleUseDropRatesWeaponEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedListingRules.UseDropRates.Weapon", true);
    AdvancedListingRuleUseDropRatesArmorEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedListingRules.UseDropRates.Armor", true);
    AdvancedListingRuleUseDropRatesRecipeEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedListingRules.UseDropRates.Recipe", true);
    AdvancedListingRuleUseDropRatesMinDropRate = CoaEconomy::Conf::Get<float>("AuctionHouseBot.AdvancedListingRules.UseDropRates.MinDropRate", 0.005);
    if (AdvancedListingRuleUseDropRatesMinDropRate < 0 || AdvancedListingRuleUseDropRatesMinDropRate > 100) AdvancedListingRuleUseDropRatesMinDropRate = 0.005;
    AdvancedListingRuleUseDropRatesWeaponAffectedQualities.clear();
    AdvancedListingRuleUseDropRatesArmorAffectedQualities.clear();
    AdvancedListingRuleUseDropRatesRecipeAffectedQualities.clear();
    ParseNumberListToSet(AdvancedListingRuleUseDropRatesWeaponAffectedQualities, CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.AdvancedListingRules.UseDropRates.Weapon.AffectedQualities", "2,3,4,5"), "AdvancedListingRules.UseDropRates.Weapon.AffectedQualities");
    ParseNumberListToSet(AdvancedListingRuleUseDropRatesArmorAffectedQualities, CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.AdvancedListingRules.UseDropRates.Armor.AffectedQualities", "2,3,4,5"), "AdvancedListingRules.UseDropRates.Armor.AffectedQualities");
    ParseNumberListToSet(AdvancedListingRuleUseDropRatesRecipeAffectedQualities, CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.AdvancedListingRules.UseDropRates.Recipe.AffectedQualities", "2,3,4,5"), "AdvancedListingRules.UseDropRates.Recipe.AffectedQualities");
    AdvancedListingRuleUseDropRatesExceptionItems.clear();
    ParseNumberListToSet(AdvancedListingRuleUseDropRatesExceptionItems, CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.AdvancedListingRules.UseDropRates.DisabledItemIDs", ""), "AdvancedListingRules.UseDropRates.DisabledItemIDs");
    MaxBuyoutPriceInCopper = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.MaxBuyoutPriceInCopper", 1000000000);
    BuyoutVariationReducePercent = CoaEconomy::Conf::Get<float>("AuctionHouseBot.BuyoutVariationReducePercent", 0.15f);
    CoaRealHousePrices = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.CoA.RealHousePrices", false);
    CoaRealPriceMultipliers = CoaEconomy::RealPrices::LoadMultipliers("AuctionHouseBot.CoA.RealPriceMultiplier");
    BuyoutVariationAddPercent = CoaEconomy::Conf::Get<float>("AuctionHouseBot.BuyoutVariationAddPercent", 0.25f);
    BidVariationHighReducePercent = CoaEconomy::Conf::Get<float>("AuctionHouseBot.BidVariationHighReducePercent", 0);
    BidVariationLowReducePercent = CoaEconomy::Conf::Get<float>("AuctionHouseBot.BidVariationLowReducePercent", 0.25f);
    BuyoutBelowVendorVariationAddPercentEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.BuyoutBelowVendorVariationAddPercentEnabled", true);
    BuyoutBelowVendorVariationAddPercent = CoaEconomy::Conf::Get<float>("AuctionHouseBot.BuyoutBelowVendorVariationAddPercent", 0.25f);
    ListingExpireTimeInSecondsMin = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingExpireTimeInSecondsMin", 900);
    if (ListingExpireTimeInSecondsMin < 900)
    {
        LOG_ERROR("module", "AuctionHouseBot: ListingExpireTimeInSecondsMin was set below 900 (15 min), so setting to 900");
        ListingExpireTimeInSecondsMin = 900;
    }
    ListingExpireTimeInSecondsMax = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingExpireTimeInSecondsMax", 86400);
    if (ListingExpireTimeInSecondsMax > 172800)
    {
        LOG_ERROR("module", "AuctionHouseBot: ListingExpireTimeInSecondsMax was set above 172800 (48 hours), so setting to 172800");
        ListingExpireTimeInSecondsMax = 172800;
    }
    if (ListingExpireTimeInSecondsMax < ListingExpireTimeInSecondsMin)
    {
        LOG_ERROR("module", "AuctionHouseBot: ListingExpireTimeInSecondsMax was smaller than ListingExpireTimeInSecondsMin, setting to 172800 (48 hours) and 900 (15 min)");
        ListingExpireTimeInSecondsMin = 900;
        ListingExpireTimeInSecondsMax = 172800;
    }

    // Buyer Bot
    SetBuyingBotBuyCandidatesPerBuyCycle();
    BuyingBotAcceptablePriceModifier = CoaEconomy::Conf::Get<float>("AuctionHouseBot.Buyer.AcceptablePriceModifier", 0.65f);
    BuyingBotAlwaysBidMaxCalculatedPrice = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.Buyer.AlwaysBidMaxCalculatedPrice", false);
    PreventOverpayingForVendorItems = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.Buyer.PreventOverpayingForVendorItems", true);
    if (PreventOverpayingForVendorItems)
        PopulateVendorItemsPrices();
    BuyingBotWillBidAgainstPlayers = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.Buyer.BidAgainstPlayers", false);
    BuyingBotOnlyBuyListableItems = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.Buyer.OnlyBuyListableItems", false);
    BuyingBotMaxPurchasesPerSellerPerDay = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.Buyer.MaxPurchasesPerSellerPerDay", 20);
    BuyingBotInstantBids = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.Buyer.InstantBids", false);

    // Stack Ratios
    RandomStackRatioConsumable = GetRandomStackValue("AuctionHouseBot.ListingStack.RandomRatio.Consumable", 50);
    RandomStackRatioContainer = GetRandomStackValue("AuctionHouseBot.ListingStack.RandomRatio.Container", 0);
    RandomStackRatioWeapon = GetRandomStackValue("AuctionHouseBot.ListingStack.RandomRatio.Weapon", 0);
    RandomStackRatioGem = GetRandomStackValue("AuctionHouseBot.ListingStack.RandomRatio.Gem", 5);
    RandomStackRatioArmor = GetRandomStackValue("AuctionHouseBot.ListingStack.RandomRatio.Armor", 0);
    RandomStackRatioReagent = GetRandomStackValue("AuctionHouseBot.ListingStack.RandomRatio.Reagent", 50);
    RandomStackRatioProjectile = GetRandomStackValue("AuctionHouseBot.ListingStack.RandomRatio.Projectile", 100);
    RandomStackRatioTradeGood = GetRandomStackValue("AuctionHouseBot.ListingStack.RandomRatio.TradeGood", 50);
    RandomStackRatioGeneric = GetRandomStackValue("AuctionHouseBot.ListingStack.RandomRatio.Generic", 100);
    RandomStackRatioRecipe = GetRandomStackValue("AuctionHouseBot.ListingStack.RandomRatio.Recipe", 0);
    RandomStackRatioQuiver = GetRandomStackValue("AuctionHouseBot.ListingStack.RandomRatio.Quiver", 0);
    RandomStackRatioQuest = GetRandomStackValue("AuctionHouseBot.ListingStack.RandomRatio.Quest", 10);
    RandomStackRatioKey = GetRandomStackValue("AuctionHouseBot.ListingStack.RandomRatio.Key", 10);
    RandomStackRatioMisc = GetRandomStackValue("AuctionHouseBot.ListingStack.RandomRatio.Misc", 100);
    RandomStackRatioGlyph = GetRandomStackValue("AuctionHouseBot.ListingStack.RandomRatio.Glyph", 0);

    // Stack Increments
    RandomStackIncrementConsumable = GetRandomStackIncrementValue("AuctionHouseBot.ListingStack.RandomStackIncrement.Consumable", 5);
    RandomStackIncrementContainer = GetRandomStackIncrementValue("AuctionHouseBot.ListingStack.RandomStackIncrement.Container", 1);
    RandomStackIncrementWeapon = GetRandomStackIncrementValue("AuctionHouseBot.ListingStack.RandomStackIncrement.Weapon", 1);
    RandomStackIncrementGem = GetRandomStackIncrementValue("AuctionHouseBot.ListingStack.RandomStackIncrement.Gem", 1);
    RandomStackIncrementArmor = GetRandomStackIncrementValue("AuctionHouseBot.ListingStack.RandomStackIncrement.Armor", 1);
    RandomStackIncrementReagent = GetRandomStackIncrementValue("AuctionHouseBot.ListingStack.RandomStackIncrement.Reagent", 1);
    RandomStackIncrementProjectile = GetRandomStackIncrementValue("AuctionHouseBot.ListingStack.RandomStackIncrement.Projectile", 1000);
    RandomStackIncrementTradeGood = GetRandomStackIncrementValue("AuctionHouseBot.ListingStack.RandomStackIncrement.TradeGood", 5);
    RandomStackIncrementGeneric = GetRandomStackIncrementValue("AuctionHouseBot.ListingStack.RandomStackIncrement.Generic", 1);
    RandomStackIncrementRecipe = GetRandomStackIncrementValue("AuctionHouseBot.ListingStack.RandomStackIncrement.Recipe", 1);
    RandomStackIncrementQuiver = GetRandomStackIncrementValue("AuctionHouseBot.ListingStack.RandomStackIncrement.Quiver", 1);
    RandomStackIncrementQuest = GetRandomStackIncrementValue("AuctionHouseBot.ListingStack.RandomStackIncrement.Quest", 1);
    RandomStackIncrementKey = GetRandomStackIncrementValue("AuctionHouseBot.ListingStack.RandomStackIncrement.Key", 1);
    RandomStackIncrementMisc = GetRandomStackIncrementValue("AuctionHouseBot.ListingStack.RandomStackIncrement.Misc", 1);
    RandomStackIncrementGlyph = GetRandomStackIncrementValue("AuctionHouseBot.ListingStack.RandomStackIncrement.Glyph", 1);

    // Max stack size
    MaximumStackSizeConsumable = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingStack.MaxStackSize.Consumable", 20);
    MaximumStackSizeContainer = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingStack.MaxStackSize.Container", 0);
    MaximumStackSizeWeapon = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingStack.MaxStackSize.Weapon", 0);
    MaximumStackSizeGem = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingStack.MaxStackSize.Gem", 20);
    MaximumStackSizeArmor = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingStack.MaxStackSize.Armor", 0);
    MaximumStackSizeReagent = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingStack.MaxStackSize.Reagent", 20);
    MaximumStackSizeProjectile = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingStack.MaxStackSize.Projectile", 200);
    MaximumStackSizeTradeGood = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingStack.MaxStackSize.TradeGood", 20);
    MaximumStackSizeGeneric = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingStack.MaxStackSize.Generic", 20);
    MaximumStackSizeRecipe = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingStack.MaxStackSize.Recipe", 0);
    MaximumStackSizeQuiver = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingStack.MaxStackSize.Quiver", 0);
    MaximumStackSizeQuest = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingStack.MaxStackSize.Quest", 20);
    MaximumStackSizeKey = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingStack.MaxStackSize.Key", 20);
    MaximumStackSizeMisc = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingStack.MaxStackSize.Misc", 20);
    MaximumStackSizeGlyph = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.ListingStack.MaxStackSize.Glyph", 20);

    // List proportions
    ItemListProportionNodesSeed.clear();
    for (int category = 0; category < MAX_ITEM_CLASS; category++)
    {
        for (int quality = 0; quality < MAX_ITEM_QUALITY; quality++)
        {
            if (category != ITEM_CLASS_MONEY && category != ITEM_CLASS_PERMANENT)
            {
                std::string key = std::string("AuctionHouseBot.ListProportion.Category") + GetCategoryName((ItemClass)category) + ".Quality" + GetQualityName((ItemQualities)quality);
                ListProportionNode node;
                node.ItemClassID = category;
                node.ItemQualityID = quality;
                node.Proportion = CoaEconomy::Conf::Get<uint32>(key.c_str(), 0);
                ItemListProportionNodesSeed.push_back(node);
            }
        }
    }
    ItemListProportionMultipliedItemIDs.clear();
    AddItemValuePairsToItemIDMap(ItemListProportionMultipliedItemIDs, CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.ListProportion.ListMultipliedItemIDs", ""));

    // Price Multipliers
    PriceMultiplierCategoryConsumable = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Category.Consumable", 1);
    PriceMultiplierCategoryContainer = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Category.Container", 1);
    PriceMultiplierCategoryWeapon = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Category.Weapon", 1);
    PriceMultiplierCategoryGem = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Category.Gem", 1);
    PriceMultiplierCategoryArmor = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Category.Armor", 1);
    PriceMultiplierCategoryReagent = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Category.Reagent", 1);
    PriceMultiplierCategoryProjectile = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Category.Projectile", 1);
    PriceMultiplierCategoryTradeGood = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Category.TradeGood", 1);
    PriceMultiplierCategoryGeneric = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Category.Generic", 1);
    PriceMultiplierCategoryRecipe = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Category.Recipe", 1);
    PriceMultiplierCategoryQuiver = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Category.Quiver", 1);
    PriceMultiplierCategoryQuest = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Category.Quest", 1);
    PriceMultiplierCategoryKey = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Category.Key", 1);
    PriceMultiplierCategoryMisc = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Category.Misc", 1);
    PriceMultiplierCategoryGlyph = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Category.Glyph", 1);
    PriceMultiplierItemLevelCategoryConsumable = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.ItemLevel.Category.Consumable", 0);
    PriceMultiplierItemLevelCategoryContainer = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.ItemLevel.Category.Container", 0);
    PriceMultiplierItemLevelCategoryWeapon = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.ItemLevel.Category.Weapon", 0);
    PriceMultiplierItemLevelCategoryGem = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.ItemLevel.Category.Gem", 0);
    PriceMultiplierItemLevelCategoryArmor = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.ItemLevel.Category.Armor", 0);
    PriceMultiplierItemLevelCategoryReagent = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.ItemLevel.Category.Reagent", 0);
    PriceMultiplierItemLevelCategoryProjectile = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.ItemLevel.Category.Projectile", 0);
    PriceMultiplierItemLevelCategoryTradeGood = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.ItemLevel.Category.TradeGood", 0);
    PriceMultiplierItemLevelCategoryGeneric = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.ItemLevel.Category.Generic", 0);
    PriceMultiplierItemLevelCategoryRecipe = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.ItemLevel.Category.Recipe", 0);
    PriceMultiplierItemLevelCategoryQuiver = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.ItemLevel.Category.Quiver", 0);
    PriceMultiplierItemLevelCategoryQuest = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.ItemLevel.Category.Quest", 0);
    PriceMultiplierItemLevelCategoryKey = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.ItemLevel.Category.Key", 0);
    PriceMultiplierItemLevelCategoryMisc = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.ItemLevel.Category.Misc", 0);
    PriceMultiplierItemLevelCategoryGlyph = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.ItemLevel.Category.Glyph", 0);
    PriceMultiplierQualityPoor = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Quality.Poor", 1);
    PriceMultiplierQualityNormal = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Quality.Normal", 1);
    PriceMultiplierQualityUncommon = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Quality.Uncommon", 1.8);
    PriceMultiplierQualityRare = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Quality.Rare", 1.9);
    PriceMultiplierQualityEpic = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Quality.Epic", 2.1);
    PriceMultiplierQualityLegendary = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Quality.Legendary", 3);
    PriceMultiplierQualityArtifact = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Quality.Artifact", 3);
    PriceMultiplierQualityHeirloom = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.Quality.Heirloom", 3);
    for (int category = 0; category < MAX_ITEM_CLASS; category++)
    {
        for (int quality = 0; quality < MAX_ITEM_QUALITY; quality++)
        {
            std::string key = std::string("AuctionHouseBot.PriceMultiplier.Category") + GetCategoryName((ItemClass)category) +
                            ".Quality" + GetQualityName((ItemQualities)quality);

            float multiplier = CoaEconomy::Conf::Get<float>(key.c_str(), 1.0f);
            PriceMultiplierCategoryQuality[category][quality] = multiplier;
        }
    }
    PriceMultiplierCategoryMountQualityPoor = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryMount.QualityPoor", 1.0);
    PriceMultiplierCategoryMountQualityNormal = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryMount.QualityNormal", 1.0);
    PriceMultiplierCategoryMountQualityUncommon = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryMount.QualityUncommon", 1.0);
    PriceMultiplierCategoryMountQualityRare = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryMount.QualityRare", 3000.0);
    PriceMultiplierCategoryMountQualityEpic = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryMount.QualityEpic", 5750.0);
    PriceMultiplierCategoryMountQualityLegendary = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryMount.QualityLegendary", 1.0);
    PriceMultiplierCategoryMountQualityArtifact = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryMount.QualityArtifact", 1.0);
    PriceMultiplierCategoryMountQualityHeirloom = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryMount.QualityHeirloom", 1.0);

    PriceMultiplierCategoryPetQualityPoor = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryPet.QualityPoor", 1.0);
    PriceMultiplierCategoryPetQualityNormal = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryPet.QualityNormal", 1.0);
    PriceMultiplierCategoryPetQualityUncommon = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryPet.QualityUncommon", 1.0);
    PriceMultiplierCategoryPetQualityRare = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryPet.QualityRare", 1.0);
    PriceMultiplierCategoryPetQualityEpic = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryPet.QualityEpic", 1.0);
    PriceMultiplierCategoryPetQualityLegendary = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryPet.QualityLegendary", 1.0);
    PriceMultiplierCategoryPetQualityArtifact = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryPet.QualityArtifact", 1.0);
    PriceMultiplierCategoryPetQualityHeirloom = CoaEconomy::Conf::Get<float>("AuctionHouseBot.PriceMultiplier.CategoryPet.QualityHeirloom", 1.0);

    // Advanced Pricing
    AdvancedPricingConsumablePotionEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedPricing.Consumable.Potion.Enabled", true);
    AdvancedPricingConsumableElixirEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedPricing.Consumable.Elixir.Enabled", true);
    AdvancedPricingConsumableFlaskEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedPricing.Consumable.Flask.Enabled", true);
    AdvancedPricingGemEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedPricing.Gem.Enabled", true);
    AdvancedPricingTradeGoodClothEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedPricing.TradeGood.Cloth.Enabled", true);
    AdvancedPricingTradeGoodHerbEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedPricing.TradeGood.Herb.Enabled", true);
    AdvancedPricingTradeGoodMetalStoneEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedPricing.TradeGood.MetalStone.Enabled", true);
    AdvancedPricingTradeGoodLeatherEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedPricing.TradeGood.Leather.Enabled", true);
    AdvancedPricingTradeGoodEnchantingEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedPricing.TradeGood.Enchanting.Enabled", true);
    AdvancedPricingTradeGoodElementalEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedPricing.TradeGood.Elemental.Enabled", true);
    AdvancedPricingTradeGoodMeatEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedPricing.TradeGood.Meat.Enabled", true);
    AdvancedPricingMiscJunkEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedPricing.Misc.Junk.Enabled", true);
    AdvancedPricingMiscMountEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedPricing.Misc.Mount.Enabled", true);
    AdvancedPricingMiscPetEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.AdvancedPricing.Misc.Pet.Enabled", true);

    // Price minimums
    UseItemSellPriceIfHigherThanPriceMinimumCenterBase = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.PriceMinimumCenterBase.UseItemSellPriceIfHigher", true);
    PriceMinimumCenterBaseConsumable = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.PriceMinimumCenterBase.Consumable",1000);
    PriceMinimumCenterBaseContainer = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.PriceMinimumCenterBase.Container", 1000);
    PriceMinimumCenterBaseWeapon = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.PriceMinimumCenterBase.Weapon", 1000);
    PriceMinimumCenterBaseGem = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.PriceMinimumCenterBase.Gem", 1000);
    PriceMinimumCenterBaseArmor = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.PriceMinimumCenterBase.Armor", 1000);
    PriceMinimumCenterBaseReagent = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.PriceMinimumCenterBase.Reagent", 1000);
    PriceMinimumCenterBaseProjectile = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.PriceMinimumCenterBase.Projectile", 5);
    PriceMinimumCenterBaseTradeGood = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.PriceMinimumCenterBase.TradeGood", 850);
    PriceMinimumCenterBaseGeneric = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.PriceMinimumCenterBase.Generic", 1000);
    PriceMinimumCenterBaseRecipe = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.PriceMinimumCenterBase.Recipe", 1000);
    PriceMinimumCenterBaseQuiver = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.PriceMinimumCenterBase.Quiver", 1000);
    PriceMinimumCenterBaseQuest = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.PriceMinimumCenterBase.Quest", 1000);
    PriceMinimumCenterBaseKey = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.PriceMinimumCenterBase.Key", 1000);
    PriceMinimumCenterBaseMisc = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.PriceMinimumCenterBase.Misc", 1000);
    PriceMinimumCenterBaseGlyph = CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.PriceMinimumCenterBase.Glyph", 1000);
    AddItemValuePairsToItemIDMap(PriceMinimumCenterBaseOverridesByItemID, CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.PriceMinimumCenterBase.OverrideItems", ""));

    // Item level Restrictions
    ListedItemLevelRestrictedEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.ListedItemLevelRestrict.Enabled", false);
    ListedItemLevelRestrictedUseCraftedItemForCalculation = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.ListedItemLevelRestrict.UseCraftedItemForCalculation", true);
    ListedItemLevelMin = sConfigMgr->GetOption("AuctionHouseBot.ListedItemLevelRestrict.MinItemLevel", 0);
    ListedItemLevelMax = sConfigMgr->GetOption("AuctionHouseBot.ListedItemLevelRestrict.MaxItemLevel", 999);
    ListedItemLevelExceptionItems.clear();
    ParseNumberListToSet(ListedItemLevelExceptionItems, CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.ListedItemLevelRestrict.ExceptionItemIDs", ""), "ListedItemLevelRestrict.ExceptionItemIDs");

    // Item ID Restrictions
    ListedItemIDRestrictedEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.ListedItemIDRestrict.Enabled", false);
    ListedItemIDMin = sConfigMgr->GetOption("AuctionHouseBot.ListedItemIDRestrict.MinItemID", 0);
    ListedItemIDMax = sConfigMgr->GetOption("AuctionHouseBot.ListedItemIDRestrict.MaxItemID", 200000);
    ListedItemIDExceptionItems.clear();
    ParseNumberListToSet(ListedItemIDExceptionItems, CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.ListedItemIDRestrict.ExceptionItemIDs", ""), "ListedItemIDRestrict.ExceptionItemIDs");

    // Equip or use restrictions
    ListedItemUseOrEquipRestrictedEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.EquipItemUseOrEquipLevelRestrict.Enabled", false);
    ListedItemUseOrEquipRestrictMinLevel = sConfigMgr->GetOption("AuctionHouseBot.EquipItemUseOrEquipLevelRestrict.MinLevel", 0);
    ListedItemUseOrEquipRestrictMaxLevel = sConfigMgr->GetOption("AuctionHouseBot.EquipItemUseOrEquipLevelRestrict.MaxLevel", 999);
    ListedItemUseOrEquipExceptionItems.clear();
    ParseNumberListToSet(ListedItemUseOrEquipExceptionItems, CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.EquipItemUseOrEquipLevelRestrict.ExceptionItemIDs", ""), "EquipItemUseOrEquipLevelRestrict.ExceptionItemIDs");

    // Disabled Items
    DisabledItemTextFilter = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.DisabledItemTextFilter", true);
    DisabledRecipeProducedItemFilterEnabled = CoaEconomy::Conf::Get<bool>("AuctionHouseBot.DisabledRecipeProducedItemFilterEnabled", false);
    DisabledItems.clear();
    ParseNumberListToSet(DisabledItems, CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.DisabledInvalidItemIDs", ""), "AuctionHouseBot.DisabledInvalidItemIDs");
    ParseNumberListToSet(DisabledItems, CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.DisabledCustomItemIDs", ""), "AuctionHouseBot.DisabledCustomItemIDs");
    AddValuesToSetByKeyMap(DisabledRecipeProducedItemClassSubClasses, CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.DisabledRecipeProducedItemClassSubClasses", ""), 0, 20);

    if (!sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_AUCTION))
    {
        AllianceConfig.SetMinItems(CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.Alliance.MinItems", 15000));
        AllianceConfig.SetMaxItems(CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.Alliance.MaxItems", 15000));

        HordeConfig.SetMinItems(CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.Horde.MinItems", 15000));
        HordeConfig.SetMaxItems(CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.Horde.MaxItems", 15000));
    }
    NeutralConfig.SetMinItems(CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.Neutral.MinItems", 15000));
    NeutralConfig.SetMaxItems(CoaEconomy::Conf::Get<uint32>("AuctionHouseBot.Neutral.MaxItems", 15000));

    LoadHumanBuyerSettings();
    LoadRaritySettings();
    LoadMaterialFloorSettings();
}

void AuctionHouseBot::EmptyAuctionHouses()
{
    if (AHCharactersGUIDsForQuery.empty())
    {
        LOG_ERROR("module", "AuctionHouseBot: No character GUIDs found when emptying Auction Houses via '.ahbot empty' .");
        return;
    }

    struct AuctionInfo {
        uint32 itemID {0};
        uint32 characterGUID {0};
        uint32 houseID {0};
    };
    vector<AuctionInfo> ahBotActiveAuctions;
    auto trans = CharacterDatabase.BeginTransaction();

    // Get all auctions owned by AHBots
    std::string queryString = "SELECT id, buyguid, houseid FROM auctionhouse WHERE itemowner IN ({})";
    QueryResult result = CharacterDatabase.Query(queryString, AHCharactersGUIDsForQuery);
    if (!result)
        return;

    if (result->GetRowCount() > 0)
    {
        // Load results into vector<AuctionInfo> for lookups later
        do
        {
            Field* fields = result->Fetch();
            AuctionInfo ai = {
                fields[0].Get<uint32>(),
                fields[1].Get<uint32>(),
                fields[2].Get<uint32>()
            };
            ahBotActiveAuctions.push_back(ai);
        } while (result->NextRow());

        // For each auction, refund bidder where possible, delete entry from AH
        AuctionHouseObject* auctionHouse;
        for (auto iter = ahBotActiveAuctions.begin(); iter != ahBotActiveAuctions.end(); ++iter)
        {
            AuctionInfo& ai = *iter;

            // Get Auction House and Auction references
            auctionHouse = nullptr;
            switch (ai.houseID) {
                case 2: auctionHouse = sAuctionMgr->GetAuctionsMap(AllianceConfig.GetAHFID()); break;
                case 6: auctionHouse = sAuctionMgr->GetAuctionsMap(HordeConfig.GetAHFID()); break;
                case 7: auctionHouse = sAuctionMgr->GetAuctionsMap(NeutralConfig.GetAHFID()); break;
            }
            if (auctionHouse == nullptr)
                continue;

            AuctionEntry* auction = auctionHouse->GetAuction(ai.itemID);
            if (!auction)
                continue;

            // If auction has a bidder, refund that character
            if (ai.characterGUID != 0)
                sAuctionMgr->SendAuctionCancelledToBidderMail(auction,  trans);

            // Return item to AHBot if configured, else delete it
            if (ReturnExpiredAuctionItemsToBot)
                sAuctionMgr->SendAuctionExpiredMail(auction, trans, true, true);
            else
                Item::DeleteFromDB(trans, auction->item_guid.GetCounter());

            // Remove auction from AH
            auction->DeleteFromDB(trans);
            sAuctionMgr->RemoveAItem(auction->item_guid);
            auctionHouse->RemoveAuction(auction);
        }
    }

    CharacterDatabase.CommitTransaction(trans);
}

uint32 AuctionHouseBot::GetRandomStackValue(std::string configKeyString, uint32 defaultValue)
{
    uint32 stackValue = CoaEconomy::Conf::Get<uint32>(configKeyString, defaultValue);
    if (stackValue > 100 || stackValue < 0)
    {
        LOG_ERROR("module", "{} value is invalid.  Setting to default ({}).", configKeyString, defaultValue);
        stackValue = defaultValue;
    }
    return stackValue;
}

uint32 AuctionHouseBot::GetRandomStackIncrementValue(std::string configKeyString, uint32 defaultValue)
{
    uint32 stackIncrementValue = CoaEconomy::Conf::Get<uint32>(configKeyString, defaultValue);
    if (stackIncrementValue <= 0)
    {
        LOG_ERROR("module", "{} value is invalid.  Setting to default ({}).", configKeyString, defaultValue);
        stackIncrementValue = defaultValue;
    }
    return stackIncrementValue;
}

void AuctionHouseBot::SetCyclesBetweenBuyOrSell()
{
    std::string buyCyclesConfigString = CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.MinutesBetweenBuyCycle", "1");
    GetConfigMinAndMax(buyCyclesConfigString, CyclesBetweenBuyActionMin, CyclesBetweenBuyActionMax);
    CyclesBetweenBuyAction = urand(CyclesBetweenBuyActionMin, CyclesBetweenBuyActionMax);

    std::string sellCyclesConfigString = CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.MinutesBetweenSellCycle", "1");
    GetConfigMinAndMax(sellCyclesConfigString, CyclesBetweenSellActionMin, CyclesBetweenSellActionMax);
    CyclesBetweenSellAction = urand(CyclesBetweenSellActionMin, CyclesBetweenSellActionMax);
}

void AuctionHouseBot::SetBuyingBotBuyCandidatesPerBuyCycle()
{
    std::string candidatesPerCycleString = CoaEconomy::Conf::Get<std::string>("AuctionHouseBot.Buyer.BuyCandidatesPerBuyCycle", "1");
    GetConfigMinAndMax(candidatesPerCycleString, BuyingBotBuyCandidatesPerBuyCycleMin, BuyingBotBuyCandidatesPerBuyCycleMax);
}

void AuctionHouseBot::GetConfigMinAndMax(std::string config, uint32& min, uint32& max)
{
    size_t pos = config.find(':');
    if (pos != std::string::npos)
    {
        min = std::stoul(config.substr(0, pos));
        max = std::stoul(config.substr(pos + 1));

        if (min < 1)
            min = 1;
        if (max < min)
            max = min;
    }
    else
        min = max = std::stoul(config);
}

void AuctionHouseBot::AddCharacters(std::string characterGUIDString)
{
    AHCharacters.clear();
    std::string delimitedValue;
    std::stringstream characterGUIDStream;
    std::set<uint32> characterGUIDs;

    // Grab from the string
    characterGUIDStream.str(characterGUIDString);
    while (std::getline(characterGUIDStream, delimitedValue, ',')) // Process each charecter GUID in the string, delimited by the comma ","
    {
        std::string valueOne;
        std::stringstream characterGUIDStream(delimitedValue);
        characterGUIDStream >> valueOne;
        auto characterGUID = atoi(valueOne.c_str());
        if (characterGUID == 0)
            continue;
        if (characterGUIDs.find(characterGUID) != characterGUIDs.end())
        {
            if (debug_Out)
                LOG_ERROR("module", "AuctionHouseBot: Duplicate character with GUID of {} found, skipping", characterGUID);
        }
        else
            characterGUIDs.insert(characterGUID);
    }

    // Lookup accounts and add them
    if (characterGUIDs.empty() == true)
    {
        LOG_ERROR("module", "AuctionHouseBot: No character GUIDs were supplied. Be sure to set AuctionHouseBot.GUIDs");
        return;
    }
    AHCharactersGUIDsForQuery = "";
    bool first = true;
    for (uint32 curGUID : characterGUIDs)
    {
        if (first == false)
        {
            AHCharactersGUIDsForQuery += ", ";
        }
        AHCharactersGUIDsForQuery += std::to_string(curGUID);
        first = false;
    }
    QueryResult queryResult = CharacterDatabase.Query("SELECT `guid`, `account` FROM `characters` WHERE guid IN ({})", AHCharactersGUIDsForQuery);
    if (!queryResult || queryResult->GetRowCount() == 0)
    {
        LOG_ERROR("module", "AuctionHouseBot: No character GUIDs found when looking up values from AuctionHouseBot.GUIDs from the character database 'characters.guid'.");
        return;
    }
    do
    {
        // Pull the data out
        Field* fields = queryResult->Fetch();
        uint32 guid = fields[0].Get<uint32>();
        uint32 account = fields[1].Get<uint32>();
        AuctionHouseBotCharacter curChar = AuctionHouseBotCharacter(account, guid);
        AHCharacters.push_back(curChar);
    } while (queryResult->NextRow());
}

template <typename ValueType>
void AuctionHouseBot::AddItemValuePairsToItemIDMap(std::unordered_map<uint32, ValueType>& workingValueToItemIDMap, std::string valueToItemIDMapString)
{
    std::string delimitedValue;
    std::stringstream valueToItemIDStream;
    valueToItemIDStream.str(valueToItemIDMapString);
    while (std::getline(valueToItemIDStream, delimitedValue, ',')) // Process each item ID in the string, delimited by the comma ","
    {
        std::string curBlock;
        std::stringstream itemPairStream(delimitedValue);
        itemPairStream >> curBlock;

        // Only process if it has a colon (:)
        if (curBlock.find(":") != std::string::npos)
        {
            std::string itemIDString = curBlock.substr(0, curBlock.find(":"));
            auto itemId = atoi(itemIDString.c_str());
            std::string valueString = curBlock.substr(curBlock.find(":") + 1);
            auto convertedValue = atoi(valueString.c_str());
            if (itemId > 0 && convertedValue > 0)
                workingValueToItemIDMap.insert({ itemId, convertedValue });
        }
    }
}

void AuctionHouseBot::AddValuesToSetByKeyMap(std::map<uint32, std::unordered_set<uint32>>& workingSetByKeyMap, std::string valuesToKeyMapString,
    uint32 wildcardLowValue, uint32 wildcardHighValue)
{
    std::string delimitedValue;
    std::stringstream valueToKeyStream;
    valueToKeyStream.str(valuesToKeyMapString);
    while (std::getline(valueToKeyStream, delimitedValue, ',')) // Process each block delimited by the comma ","
    {
        std::string curBlock;
        std::stringstream itemPairStream(delimitedValue);
        itemPairStream >> curBlock;

        // Only process if it has a colon (:)
        if (curBlock.find(":") != std::string::npos)
        {
            std::string itemIDString = curBlock.substr(0, curBlock.find(":"));
            auto keyValue = atoi(itemIDString.c_str());
            std::string valueString = curBlock.substr(curBlock.find(":") + 1);
            if (valueString == "*")
            {
                for (uint32 i = wildcardLowValue; i <= wildcardHighValue; i++)
                    workingSetByKeyMap[keyValue].insert(i);
            }
            else
            {
                auto convertedValue = atoi(valueString.c_str());
                workingSetByKeyMap[keyValue].insert(convertedValue);
            }
        }
    }
}

void AuctionHouseBot::ParseNumberListToSet(std::set<uint32>& workingItemIDSet, std::string itemString, const char* parentOperationName)
{
    std::string delimitedValue;
    std::stringstream itemIdStream;

    itemIdStream.str(itemString);
    while (std::getline(itemIdStream, delimitedValue, ',')) // Process each item ID in the string, delimited by the comma ","
    {
        // Trim whitespace
        delimitedValue.erase(0, delimitedValue.find_first_not_of(" \t"));
        delimitedValue.erase(delimitedValue.find_last_not_of(" \t") + 1);

        std::string valueOne;
        std::stringstream itemPairStream(delimitedValue);
        itemPairStream >> valueOne;

        // If it has a hypen, then it's a range of numbers
        if (valueOne.find("-") != std::string::npos)
        {
            std::string leftIDString = valueOne.substr(0, valueOne.find("-"));
            std::string rightIDString = valueOne.substr(valueOne.find("-") + 1);

            auto leftId = atoi(leftIDString.c_str());
            auto rightId = atoi(rightIDString.c_str());

            if (leftId > rightId)
            {
                LOG_ERROR("module", "AuctionHouseBot: Duplicate item ID range of {} to {} needs to be smallest to largest for {}, skipping", leftId, rightId, parentOperationName);
            }
            else
            {
                for (int32 i = leftId; i <= rightId; ++i)
                    AddToNumberListSet(workingItemIDSet, i, parentOperationName);
            }
        }
        else
        {
            auto itemId = atoi(valueOne.c_str());
            AddToNumberListSet(workingItemIDSet, itemId, parentOperationName);
        }
    }
}

void AuctionHouseBot::AddToNumberListSet(std::set<uint32>& workingItemIDSet, uint32 itemID, const char* parentOperationName)
{
    if (workingItemIDSet.find(itemID) != workingItemIDSet.end())
    {
        if (debug_Out)
            LOG_ERROR("module", "AuctionHouseBot: Duplicate item id {} attempted to be put into a working item set from operation {}, skipping", itemID, parentOperationName);
    }
    else
    {
        workingItemIDSet.insert(itemID);
    }
}

const char* AuctionHouseBot::GetQualityName(ItemQualities quality)
{
    switch (quality)
    {
        case ITEM_QUALITY_POOR:       return "Poor";
        case ITEM_QUALITY_NORMAL:     return "Normal";
        case ITEM_QUALITY_UNCOMMON:   return "Uncommon";
        case ITEM_QUALITY_RARE:       return "Rare";
        case ITEM_QUALITY_EPIC:       return "Epic";
        case ITEM_QUALITY_LEGENDARY:  return "Legendary";
        case ITEM_QUALITY_ARTIFACT:   return "Artifact";
        case ITEM_QUALITY_HEIRLOOM:   return "Heirloom";
        default:                      return "Unknown";
    }
}

const char* AuctionHouseBot::GetCategoryName(ItemClass category)
{
    switch (category)
    {
        case ITEM_CLASS_CONSUMABLE:   return "Consumable";
        case ITEM_CLASS_CONTAINER:    return "Container";
        case ITEM_CLASS_WEAPON:       return "Weapon";
        case ITEM_CLASS_GEM:          return "Gem";
        case ITEM_CLASS_ARMOR:        return "Armor";
        case ITEM_CLASS_REAGENT:      return "Reagent";
        case ITEM_CLASS_PROJECTILE:   return "Projectile";
        case ITEM_CLASS_TRADE_GOODS:  return "TradeGood";
        case ITEM_CLASS_GENERIC:      return "Generic";
        case ITEM_CLASS_RECIPE:       return "Recipe";
        case ITEM_CLASS_MONEY:        return "Money";
        case ITEM_CLASS_QUIVER:       return "Quiver";
        case ITEM_CLASS_QUEST:        return "Quest";
        case ITEM_CLASS_KEY:          return "Key";
        case ITEM_CLASS_PERMANENT:    return "Permanent";
        case ITEM_CLASS_MISC:         return "Misc";
        case ITEM_CLASS_GLYPH:        return "Glyph";
        default:                      return "Unknown";
    }
}

void AuctionHouseBot::PopulateVendorItemsPrices()
{
    // Load vendor items' prices into a vector for fast lookup
    QueryResult r = WorldDatabase.Query("SELECT MAX(entry) FROM item_template");
    if (!r)
    {
        vendorItemsPrices.clear();
        return;
    }
    Field* f = r->Fetch();
    uint32_t maxItemID = f[0].Get<uint32>();
    // Size by max entry + 1 so the highest entry itself is a valid index
    vendorItemsPrices = std::vector<uint32>(maxItemID + 1, UINT32_MAX);

    QueryResult result = WorldDatabase.Query("SELECT v.entry, MIN(v.SellPrice) AS SellPrice FROM item_template v JOIN npc_vendor p ON v.entry = p.item WHERE v.class != {} GROUP BY v.entry", ITEM_CLASS_TRADE_GOODS);
    if (result)
    {
        do
        {
            Field* pFields = result->Fetch();
            uint32_t itemID = pFields[0].Get<uint32>();
            uint32_t itemPrice = pFields[1].Get<uint32>();
            if (itemID < vendorItemsPrices.size())
                vendorItemsPrices[itemID] = itemPrice;
        } while (result->NextRow());
    }
}

void AuctionHouseBot::CleanupExpiredAuctionItems()
{
    if (AHCharactersGUIDsForQuery.empty() ||
        ReturnExpiredAuctionItemsToBot)
        return;

    // Delete item_instances that are not in the Auction Houses
    std::string queryItemInstancesString = R"SQL(
        SELECT guid
            FROM item_instance
            LEFT JOIN auctionhouse ON auctionhouse.itemguid = item_instance.guid
            WHERE item_instance.owner_guid IN ({})
            AND auctionhouse.id IS NULL
    )SQL";

    QueryResult queryItemInstancesResult = CharacterDatabase.Query(queryItemInstancesString, AHCharactersGUIDsForQuery);
    if (!queryItemInstancesResult)
        return;

    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();

    do
    {
        uint32 guid = queryItemInstancesResult->Fetch()[0].Get<uint32>();
        Item::DeleteFromDB(trans, guid);
    } while (queryItemInstancesResult->NextRow());

    CharacterDatabase.CommitTransaction(trans);
}

bool AuctionHouseBot::IsItemQuestReward(uint32 itemID)
{
    return (QuestRewardItemIDs.find(itemID) != QuestRewardItemIDs.end());
}

bool AuctionHouseBot::IsItemCrafted(uint32 itemID)
{
    return (ItemIDsProducedByRecipes.find(itemID) != ItemIDsProducedByRecipes.end());
}

bool AuctionHouseBot::IsItemCategoryQualityInDBDropRatesConfig(ItemTemplate const* proto)
{
    if (!proto)
        return false;

    switch (proto->Class)
    {
        case ITEM_CLASS_WEAPON:
            return (AdvancedListingRuleUseDropRatesWeaponEnabled &&
                    AdvancedListingRuleUseDropRatesWeaponAffectedQualities.contains(proto->Quality));
        case ITEM_CLASS_ARMOR:
            return (AdvancedListingRuleUseDropRatesArmorEnabled &&
                    AdvancedListingRuleUseDropRatesArmorAffectedQualities.contains(proto->Quality));
        case ITEM_CLASS_RECIPE:
            return (AdvancedListingRuleUseDropRatesRecipeEnabled &&
                    AdvancedListingRuleUseDropRatesRecipeAffectedQualities.contains(proto->Quality));
        default:
            return false;
    }
}

bool AuctionHouseBot::IsItemEligibleForDBDropRates(ItemTemplate const* proto)
{
    if (!proto || !AdvancedListingRuleUseDropRatesEnabled)
        return false;

    // Only continue if the itemID isn't an exception
    if (AdvancedListingRuleUseDropRatesExceptionItems.find(proto->ItemId) != AdvancedListingRuleUseDropRatesExceptionItems.end())
        return false;

    // If feature enabled, && item category/quality enabled
    //   && is not crafted, && is not a quest reward
    return (AdvancedListingRuleUseDropRatesEnabled &&
            IsItemCategoryQualityInDBDropRatesConfig(proto) &&
            !IsItemCrafted(proto->ItemId) &&
            !IsItemQuestReward(proto->ItemId)
    );
}

} // namespace CoaEconomy
