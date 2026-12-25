/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef _PLAYERBOT_COA_SAVED_STRATEGIES_RULES_H
#define _PLAYERBOT_COA_SAVED_STRATEGIES_RULES_H

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/*
 * A bot whose player changed a strategy ("co", "nc") keeps its whole list, and gets it back at each login: a default
 * strategy we added since never reached it. The defaults of the day are now saved beside the list (the base). At login,
 * what is a default today and was not one then is new, and is added. What the player removed was in the base: it stays
 * removed. Rotations and roles are never touched, only the names Tracked() knows.
 */
namespace CoaSavedStrategies
{
using Names = std::vector<std::string>;

enum class Fight
{
    Combat,
    NonCombat
};

inline constexpr std::string_view AVOID_AOE = "avoid aoe";

// The defaults added from 2.9.5 to 3.7, for a list saved without its base.
inline constexpr std::array<std::string_view, 12> COMBAT_SINCE_295 =
{
    "coa gardes combat", "coa gardes menace", "coa gardes soins", "coa ground hazards", "coa target exclusion",
    "coa combat call of the grave", "coa combat escape leap", "coa combat pursuit stop", "coa combat telegraph",
    "coa combat boss lust", "coa combat fight cues", "coa combat greench"
};
inline constexpr std::array<std::string_view, 8> NON_COMBAT_SINCE_295 =
{
    "coa gardes menace nc", "coa gardes noncombat", "coa gardes soins", "coa ground hazards",
    "coa combat escape leap nc", "coa combat stuck combat nc", "coa combat greench", "coa combat shrines"
};

template <class List>
inline bool Has(List const& list, std::string_view name)
{
    return std::find(list.begin(), list.end(), name) != list.end();
}

// The roles, one of which the bot plays. "coa" itself, the melee one, has no space after it.
inline constexpr std::array<std::string_view, 3> ROLES = { "coa ranged", "coa tank", "coa heal" };

inline bool Tracked(std::string_view name)
{
    return (name.starts_with("coa ") && !Has(ROLES, name)) || name == AVOID_AOE;
}

inline bool SinceTwoNineFive(Fight fight, std::string_view name)
{
    return fight == Fight::Combat ? Has(COMBAT_SINCE_295, name) : Has(NON_COMBAT_SINCE_295, name);
}

// "+a,+b" as saved.
inline Names Parse(std::string_view text)
{
    Names names;
    while (!text.empty())
    {
        std::size_t const comma = text.find(',');
        std::string_view const part = text.substr(0, comma);
        if (part.size() > 1 && part.front() == '+')
            names.emplace_back(part.substr(1));
        if (comma == std::string_view::npos)
            break;
        text.remove_prefix(comma + 1);
    }
    return names;
}

// A saved combat list without the combat half of the stuck combat breaker: 3.7 test builds saved it, it is no default.
inline std::string WithoutRetired(std::string const& saved)
{
    std::string_view constexpr RETIRED = "coa combat stuck combat";
    Names const names = Parse(saved);
    if (!Has(names, RETIRED))
        return saved;
    std::string kept;
    for (std::string const& name : names)
        if (name != RETIRED)
            kept += (kept.empty() ? "+" : ",+") + name;
    return kept;
}

// What to save as the base. A battleground takes the guards out of the defaults: they are no news once back outside.
inline Names BaseOf(Fight fight, Names const& defaults, bool inBattleground)
{
    Names base;
    for (std::string const& name : defaults)
        if (Tracked(name))
            base.push_back(name);
    if (!inBattleground)
        return base;

    auto const add = [&base](auto const& list)
    {
        for (std::string_view const name : list)
            if (!Has(base, name))
                base.emplace_back(name);
    };
    if (fight == Fight::Combat)
        add(COMBAT_SINCE_295);
    else
        add(NON_COMBAT_SINCE_295);
    return base;
}

// The defaults to add to a saved list. Without a base, those of 2.9.5 and later; "avoid aoe" is older, so its absence
// in combat is the player's choice, and out of combat it follows the combat list (avoidsAoeInCombat).
inline Names NewDefaults(Fight fight, Names const& defaults, Names const& saved, std::optional<Names> const& base,
                         bool avoidsAoeInCombat)
{
    Names added;
    for (std::string const& name : defaults)
    {
        if (!Tracked(name) || Has(saved, name))
            continue;
        bool const isNew = base ? !Has(*base, name)
                                : SinceTwoNineFive(fight, name) ||
                                      (name == AVOID_AOE && fight == Fight::NonCombat && avoidsAoeInCombat);
        if (isNew)
            added.push_back(name);
    }
    return added;
}
}  // namespace CoaSavedStrategies

#endif
