// CoA 3.7: each way out of the bags leaves the pieces a bot bought alone (CoaKeptGear). Read in the sources: a way that
// loses its guard fails here. The choice of the pieces is in coa_kept_gear_rules.cpp.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
std::string root;
int errors = 0;

std::string Read(std::string const& file)
{
    std::ifstream in(root + "/src/" + file, std::ios::binary);
    std::stringstream content;
    content << in.rdbuf();
    std::string clean;
    for (char c : content.str())
        if (c != '\r')
            clean += c;
    return clean;
}

// From that text to the given end, the closing brace of a function by default.
std::string Part(std::string const& text, std::string const& begin, std::string const& end = "\n}")
{
    std::size_t const from = text.find(begin);
    std::size_t const to = from == std::string::npos ? from : text.find(end, from);
    return to == std::string::npos ? "" : text.substr(from, to - from);
}

// Both are there, in that order.
void Before(char const* what, std::string const& text, std::string const& first, std::string const& then)
{
    std::size_t const a = text.find(first), b = text.find(then);
    if (a == std::string::npos || b == std::string::npos || a > b)
    {
        std::printf("%s: %s\n", what, b == std::string::npos ? "not found, the test must follow the code" : "not guarded");
        ++errors;
    }
}

// It goes by the item usage, and "keep" is not among those it takes.
void ByUsage(char const* what, std::string const& text, std::string const& usage)
{
    if (text.find(usage) == std::string::npos || text.find("ITEM_USAGE_KEEP") != std::string::npos)
    {
        std::printf("%s: takes the pieces kept, or no longer goes by the item usage\n", what);
        ++errors;
    }
}
}  // namespace

int main()
{
    root = __FILE__;
    root = root.substr(0, root.find_last_of("/\\"));
    root = root.substr(0, root.find_last_of("/\\"));

    // The item usage says "keep" before anything else than "worn, better": the vendor, the auction house, the enchanter.
    std::string const usage = Part(Read("Ai/Base/Value/ItemUsageValue.cpp"), "ItemUsage ItemUsageValue::Calculate()");
    std::string const guard = "CoaKeptGear::IsKept(bot, proto->ItemId))\n        return ITEM_USAGE_KEEP;";
    Before("usage: disenchant", usage, guard, "return ITEM_USAGE_DISENCHANT;");
    Before("usage: auction house", usage, guard, "return ITEM_USAGE_AH;");
    Before("usage: vendor", usage, guard, "return ITEM_USAGE_VENDOR;");
    Before("usage: no longer an upgrade", usage, guard, "if (equip != ITEM_USAGE_NONE)\n        return equip;");

    // Full bags, the sale, the disenchanting: by that usage.
    ByUsage("full bags", Part(Read("Ai/Base/Actions/DestroyItemAction.cpp"), "bool SmartDestroyItemAction::Execute("),
            "\"inventory items\", \"usage \"");
    ByUsage("sale", Part(Read("Ai/Base/Actions/SellAction.cpp"), "class SellVendorItemsVisitor", "\n};"),
            "usage != ITEM_USAGE_VENDOR && usage != ITEM_USAGE_AH");
    ByUsage("disenchanting by the bot", Read("Ai/Coa/Economy/Craft/CoaMaterials.cpp"), "usage == ITEM_USAGE_DISENCHANT");
    ByUsage("disenchanting for the team", Read("Mgr/Alt/CoaEnchanter.cpp"), "usage == ITEM_USAGE_BAD_EQUIP");

    // The upkeep that empties the bags (RefreshClearsInventory 1).
    std::string const factory = Read("Bot/Factory/PlayerbotFactory.cpp");
    Before("bags emptied", Part(factory, "class DestroyItemsVisitor", "\n};"), "CoaKeptGear::IsKept(item)",
           "bot->DestroyItem(");

    // The change of gear: put back first, then the rest is destroyed but the pieces kept. Full bags: the piece stays on.
    std::string const regear = Part(Read("Bot/RandomPlayerbotMgr.cpp"), "void RandomPlayerbotMgr::CoaUpdateGear(");
    Before("change of gear: put back", regear, "CoaKeptGear::PutBack(", "bot->DestroyItem(");
    Before("change of gear: destroyed", regear, "!CoaKeptGear::IsKept(item)", "bot->DestroyItem(");
    Before("change of gear: full bags", Part(factory, "void PlayerbotFactory::InitEquipment("),
           "// fail to store in bag\n        if (oldItem)\n            continue;", "bot->EquipNewItem(dest, bestItemForSlot");

    // The shop never buys what would be released at once.
    Before("purchase of a piece kept", Read("Ai/Coa/World/CoaWorldBgSim.cpp"), "!buyer.WouldKeep(proto)", "pieces.push_back(");

    // A table missing (its file not applied) never stops the server: looked for before the first query.
    std::string const gear = Read("Mgr/Item/CoaKeptGear.cpp");
    Before("table of the kept pieces", Part(gear, "void CoaKeptGear::Load()"), "table_name = 'playerbots_coa_kept_gear'",
           "FROM `playerbots_coa_kept_gear`");
    Before("table of the kept pieces: purchase", Part(gear, "void CoaKeptGear::Keep("), "!stored.load(", "PlayerbotsDatabase.Execute(");
    Before("table of the weights", Part(Read("Mgr/Alt/CoaStatWeights.cpp"), "void CoaStatWeights::Load()"),
           "table_name = 'playerbots_coa_stat_weights'", "FROM `playerbots_coa_stat_weights`");
    Before("marks dropped: of their owner", Part(gear, "void Review(Player* bot)"), "WHERE `owner` = {} AND `item` IN", "gone);");

    // What it buys is marked; no mark outlives its character.
    Before("purchase", Part(Read("Ai/Coa/World/CoaWorldBgSim.cpp"), "GetItemTemplate(best->item);"), "CoaKeptGear::Keep(bot, item);",
           "LogEvent(");
    Before("deleted character", Read("Script/Playerbots.cpp"), "void OnPlayerDeleteFromDB(", "CoaKeptGear::Forget(");

    if (!errors)
        std::puts("coa_kept_gear_paths: OK");
    return errors;
}
