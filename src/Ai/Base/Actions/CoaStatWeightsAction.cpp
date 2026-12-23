/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaStatWeightsAction.h"

#include "CharacterCache.h"
#include "CoaAltAddon.h"
#include "CoaSpecLookup.h"
#include "CoaStatWeights.h"
#include "CoaStatWeightsRules.h"
#include "Event.h"
#include "PlayerbotTextMgr.h"
#include "Playerbots.h"
#include "RandomPlayerbotMgr.h"
#include "StatsWeightCalculator.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace Rules = CoaStatWeightsRules;

namespace
{
std::string Text(char const* name, char const* text, std::map<std::string, std::string> const& placeholders = {})
{
    return PlayerbotTextMgr::instance().GetBotTextOrDefault(name, text, placeholders);
}
}  // namespace

// The weights the alt judges gear with now, the highest first; a star marks those its player set.
void CoaStatWeightsAction::Show(bool chat)
{
    CoaStatWeights::Weights const own = CoaStatWeights::Of(bot);
    auto isOwn = [&own](StatsType stat)
    { return std::any_of(own.begin(), own.end(), [stat](auto const& entry) { return entry.first == stat; }); };

    // As ItemUsageValue judges a piece: with the PvP weights when the alt is specced for it.
    StatsWeightCalculator calculator(bot);
    if (sRandomPlayerbotMgr.IsSpecPvp(bot->GetGUID().GetCounter(), bot->getClass()))
        calculator.SetPvpSpec(true);
    std::vector<std::pair<StatsType, float>> shown;
    for (uint8 i = 0; i < STATS_TYPE_MAX; ++i)
    {
        StatsType const stat = StatsType(i);
        float const weight = calculator.WeightOf(stat);
        // The small base every bot has (armor 0.001, weapon damage 0.01) is not worth a line.
        if (Rules::WordOf(stat) && (isOwn(stat) || std::fabs(weight) >= 0.05f))
            shown.emplace_back(stat, weight);
    }
    std::stable_sort(shown.begin(), shown.end(), [](auto const& a, auto const& b) { return a.second > b.second; });

    if (CoaAltAddon::AddonSeen(botAI))
    {
        CoaSpecStrategy const* coa = GetCoaSpecStrategyFor(bot);
        std::string const spec = coa ? coa->specName : std::to_string(CoaStatWeights::SpecKey(bot));
        for (std::string const& line : Rules::KeyLines())
            CoaAltAddon::SendToMaster(botAI, line);
        for (std::string const& line : Rules::WeightLines(spec, !own.empty(), shown))
            CoaAltAddon::SendToMaster(botAI, line);
    }
    if (!chat)
        return;

    std::string list;
    for (auto const& [stat, weight] : shown)
        list += (list.empty() ? "" : ", ") + std::string(Rules::WordOf(stat)) + " " + Rules::Number(weight) +
                (isOwn(stat) ? "*" : "");
    botAI->TellMaster(Text("coa_weights_show", "My stat weights: %list (* set by you).", {{"%list", list}}));
}

// Whether this character is the player's own: on its account, or on one linked to it. Being its master is not enough,
// a guild mate's character can be logged in as a bot too (AiPlayerbot.AllowGuildBots).
bool CoaStatWeightsAction::IsOwnCharacter(Player* player)
{
    uint32 const account = sCharacterCache->GetCharacterAccountIdByGuid(bot->GetGUID());
    uint32 const playerAccount = player->GetSession()->GetAccountId();
    return account && (account == playerAccount || (sPlayerbotAIConfig.allowTrustedAccountBots &&
                                                    sRandomPlayerbotMgr.IsAccountLinked(account, playerAccount)));
}

bool CoaStatWeightsAction::Execute(Event event)
{
    // An alt, and its master only; any other bot stays silent.
    Player* const player = event.getOwner();
    if (!player || !botAI->IsAltBot() || player != botAI->GetMaster())
        return false;

    std::string param = event.getParam();
    bool const chat = !Rules::TakeAddonWord(param);
    auto refuse = [&](char const* code, std::string const& text)
    {
        if (CoaAltAddon::AddonSeen(botAI))
            CoaAltAddon::SendToMaster(botAI, std::string("WEIGHTSERR\t") + code);
        if (chat)
            botAI->TellError(text);
        return false;
    };

    if (!sPlayerbotAIConfig.coaStatWeights)
        return refuse("off", Text("coa_weights_off", "Setting stat weights is turned off on this server."));
    if (sRandomPlayerbotMgr.IsAddclassBot(bot) || !IsOwnCharacter(player))
        return refuse("notyours", Text("coa_weights_notyours", "Only my own player can set my stat weights."));

    Rules::Request const request = Rules::Parse(param);
    switch (request.kind)
    {
        case Rules::Kind::Show:
            Show(chat);
            return true;
        case Rules::Kind::UnknownStat:
            return refuse("stat", Text("coa_weights_unknown", "I do not know the stat \"%stat\". I know: %list.",
                                       {{"%stat", request.word.substr(0, 20)}, {"%list", Rules::AllWords()}}));
        case Rules::Kind::BadValue:
            return refuse("value",
                          Text("coa_weights_value",
                               "Give %stat a number from %min to %max, or \"reset\". Example: weights int 1.4 hit 0.9",
                               {{"%stat", request.word}, {"%min", Rules::Number(Rules::MIN_WEIGHT)},
                                {"%max", Rules::Number(Rules::MAX_WEIGHT)}}));
        case Rules::Kind::ResetAll:
            CoaStatWeights::ResetAll(bot);
            Show(false);
            if (chat)
                botAI->TellMaster(Text("coa_weights_reset", "Back to the usual weights of my specialization."));
            return true;
        case Rules::Kind::Change:
            break;
    }

    for (Rules::Change const& change : request.changes)
        if (change.reset)
            CoaStatWeights::Reset(bot, change.stat);
        else
            CoaStatWeights::Set(bot, change.stat, change.weight);
    Show(chat);
    if (chat)
        botAI->TellMaster(Text("coa_weights_set", "I will judge gear with these from now on, for this specialization."));
    return true;
}
