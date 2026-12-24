/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef COA_ECONOMY_ARTISANS_H
#define COA_ECONOMY_ARTISANS_H

#include "CoaRealPrices.h"
#include "Define.h"

#include <string>
#include <unordered_set>
#include <vector>

class Creature;
class Item;
class Player;
class SpellInfo;
struct ItemTemplate;

// CoA Economy: bots with a profession craft from the recipes they really know (AiPlayerbot.CoaEconomy.
// Artisans.*, off by default). A recipe is any spell the bot knows, of a primary or secondary profession skill
// line (from the client data, so CoA's own professions count), that creates a tradable item. Its cost is that of
// its reagents at market price; reagents the bot holds are used, the missing ones are paid in gold at that price
// (the bot "buys" them), so gold leaves the economy as if it had shopped. World thread only.
class PlayerbotAI;

namespace CoaEconomy::Artisans
{
    bool IsEnabled();
    void LoadSettings();

    struct Recipe
    {
        SpellInfo const* spell = nullptr;
        uint32 itemId = 0;
        uint32 count = 1;
        uint32 skillId = 0;      // the profession (SkillLine.dbc)
        uint64 materialCost = 0; // all reagents at market price, copper
        uint64 productValue = 0; // the product at market price, whole count, copper
    };

    // A product worth selling to someone else: exists, not bound on pickup, not a quest item, has a value.
    bool IsTradableProduct(ItemTemplate const* proto);

    // The bot's tradable recipes (empty when off or when it has no profession).
    std::vector<Recipe> KnownRecipes(Player* bot);

    // A recipe of the bot whose product sells for at least MinProfitPercent over its materials; the best of a few,
    // drawn so that artisans do not all make the same thing. False when there is none.
    bool PickProfitable(Player* bot, Recipe& out);

    // Crafts it: uses the reagents held, pays the missing ones, stores the product. Null when the bags are full or
    // the gold is short (nothing is taken then).
    Item* Craft(Player* bot, Recipe const& recipe);

    // CoA 3.2 (AiPlayerbot.CoaEconomy.CraftForSelf.Enable, the user's go of 20/11): at an auction house visit, the
    // bot makes the best upgrade for itself among its recipes (CoaGearScore::UpgradeGain), only with the reagents it
    // holds (nothing is bought), and wears it. Self-found and classic bots alike. The piece made, or null.
    // 3.2 SelfStudy: buyCap > 0 lets it buy the missing reagents (a vendor first, the auction house next) for up to
    // that much copper, when the gain is worth it (SelfStudy.MinGainPercent).
    Item* CraftUpgradeForSelf(Player* bot, PlayerbotAI* botAI, uint64 buyCap = 0);

    // CoA 3.2 (AiPlayerbot.CoaEconomy.EnchantForSelf.Enable, the user's go of 21/11): at an auction house visit, an
    // enchanter bot puts on one piece it wears the best permanent enchantment it knows, with the reagents it holds
    // (nothing bought), when the piece fits the enchantment, the bot's level allows it and it beats the enchantment
    // already there (never replaced by a weaker or equal one). Self-found and classic bots alike. True when done.
    // 3.2.2: never without the tools the enchantment asks for (a runed rod: the spell's totem category), as the game
    // checks them for a player; up to `pieces` pieces at one try (EnchantForSelf.PiecesPerStudy for a study).
    bool EnchantForSelf(Player* bot, uint64 buyCap = 0, uint32 pieces = 1);

    // 3.2.2 (EnchantForSelf.Reagents): the reagents of the permanent enchantments an enchanter bot knows and may put
    // on (empty when off, or for a bot without Enchanting). It keeps one stack of each in its bags (KeepsForEnchanting:
    // true while that item is not beyond it), and is short of them while one is under a full stack.
    std::unordered_set<uint32> EnchantReagents(Player* bot);
    bool KeepsForEnchanting(Player* bot, Item* item, std::unordered_set<uint32> const& reagents,
                            uint32 inThisSale = 0);
    bool ShortOfEnchantReagents(Player* bot, std::unordered_set<uint32> const& reagents);
    // 3.2.2 (EnchantForSelf.HourlyCount): items an enchanter bot disenchanted, for the hourly line in playerbots.coa.
    void NoteDisenchants(uint32 count);
    // CoA 3.2 (AiPlayerbot.CoaEconomy.SelfStudy.*, the user's go of 21/11): at most once per IntervalMinutes, a random
    // bot in a capital (3.2.2, SelfStudy.RestAreas: or a city or an inn it rests in) studies what it could craft
    // (CraftUpgradeForSelf) or enchant (EnchantForSelf, up to EnchantForSelf.PiecesPerStudy pieces) for itself,
    // buying the missing reagents under the study's gold cap. Called by the scan and at an auction house visit; does
    // nothing before the bot's next study is due. World thread only. True when it studied.
    bool StudyIfDue(Player* bot, PlayerbotAI* botAI);
    // CoA 3.3.1 (AiPlayerbot.CoaEconomy.EnchantOrders.*): a random bot without Enchanting, resting in a city or an inn,
    // has an enchanter bot online put the best enchantment it can pay for on its best worn piece without one (epic,
    // then rare), once per IntervalHours (half that at HighLevel). Paid in gold: the reagents at their price, the fee
    // to the enchanter. Noted "enchant" (source "artisan") for the armory. World thread only. True when it ordered.
    bool OrderEnchantIfDue(Player* bot);
    // CoA 3.3.1 (AiPlayerbot.CoaEconomy.Formulas.LearnHeld): the bot learns every recipe in its bags it may learn
    // (CoaEconomy::Formulas::Learnable: a formula, a pattern, plans...) and the recipe item is used up, as for a player.
    // Called at each study. World thread only. The number learned.
    // how and price name the formula just bought (boughtEntry, "auction" or "vendor") for the dashboard's feed
    // (CoaEconomy::Events); the others are noted "bags".
    uint32 LearnHeldFormulas(Player* bot, char const* how = "bags", uint32 boughtEntry = 0, uint64 price = 0);
    // CoA 3.3.1 (AiPlayerbot.CoaEconomy.Formulas.RareDraw.*): once a day, an enchanter bot of MinSkill or more has
    // Percent chances to learn one enchanting formula the world gives (a recipe item dropped or sold by a vendor) that it
    // could learn from the item (rank, level, reputation) and does not know. Called at each study. World thread only.
    // The spell learned, 0 when none.
    uint32 DrawRareFormula(Player* bot);
    // CoA 3.3.1 (AiPlayerbot.CoaEconomy.Formulas.Buy.*): an enchanter bot buys an enchanting formula it may learn and
    // does not know, at a vendor (its reputation rank, the vendor's price) or at the auction house (CoaBotAuctions; a
    // player's listing only after PlayerDelayHours), for at most MaxGoldPercent of its gold and MaxCopperPerLevel times
    // its level, then learns it at once.
    bool WantsFormula(Player* bot, ItemTemplate const* proto);
    uint64 FormulaBuyCap(Player* bot);  // 0: no purchase (off, or no Enchanting)
    uint32 FormulaPlayerDelaySeconds();
    void NoteFormulaBought(Player* bot, uint32 entry, uint64 price, bool auction);
    // One formula at most per stop at this vendor. World thread only. True when it bought one.
    bool BuyFormulaAtVendor(Player* bot, Creature* vendor);
    // The world script's tick: every 30 s, up to 20 random bots in a study place whose study is due.
    void ScanCapitalsTick(uint32 diff);

    // What the reagents missing for `times` crafts cost at market price (the held ones are free), copper.
    uint64 MissingCost(Player* bot, Recipe const& recipe, uint32 times);
    // Uses the reagents of `times` crafts (held ones first, the rest paid in gold); the products are the caller's to
    // make. False, with nothing taken, when the gold is short. payLater: the missing ones are not paid now (the order's
    // cash on delivery pays them).
    bool Consume(Player* bot, Recipe const& recipe, uint32 times, bool payLater = false);

    // The profession's name in the bot's language (English when it has none).
    std::string ProfessionName(Player* bot, uint32 skillId);

    // Clickable links for the chat: the profession (the bot's highest rank of it, a spell link; its name as text if it
    // has none) and a recipe (the trade skill link the client makes when one shift-clicks a recipe).
    // withLevel (3.3.1, Trade adverts): the bot's level after the link, "[Enchanting] 275/300".
    std::string ProfessionLink(Player* bot, uint32 skillId, bool withLevel = false);
    std::string RecipeLink(Player* bot, Recipe const& recipe);

    // One item's market price (learned price, else the house bot's, else a vendor-based guess), copper. With
    // BotAuctions.RealHousePrices: its FairPrice at the bots' factors.
    uint64 MarketPrice(uint32 itemId);

    // A price that looks human: the real CoA house's (scaled), a crafted good kept between 1.1 and 2 times its
    // reagents at the same prices, never under a vendor's buying price plus a quarter, never over what a vendor sells
    // it for at will. 0 when nothing is known.
    uint64 FairPrice(ItemTemplate const* proto, RealPrices::Multipliers const& multipliers);

    // What a reagent costs an artisan: its market price, or less when making it from its own reagents is cheaper
    // (Artisans.RecursiveCost; the market price alone when it is off).
    uint64 ReagentCost(uint32 itemId);
}

void AddSC_coa_economy_artisans();

#endif
