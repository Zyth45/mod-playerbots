/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaStatWeightsAction.h"

#include "CoaStatWeights.h"
#include "CoaStatWeightsRules.h"
#include "Event.h"
#include "PlayerbotTextMgr.h"
#include "Playerbots.h"
#include "StatsWeightCalculator.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace Rules = CoaStatWeightsRules;

namespace
{
std::string Number(float value)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%.2f", value);
    std::string number = text;
    number.erase(number.find_last_not_of('0') + 1);
    if (number.back() == '.')
        number.pop_back();
    return number;
}

std::string Text(char const* name, char const* text, std::map<std::string, std::string> const& placeholders = {})
{
    return PlayerbotTextMgr::instance().GetBotTextOrDefault(name, text, placeholders);
}
}  // namespace

// The weights the alt judges gear with now, the highest first; a star marks those its player set.
void CoaStatWeightsAction::Show()
{
    CoaStatWeights::Weights const own = CoaStatWeights::Of(bot);
    auto isOwn = [&own](StatsType stat)
    { return std::any_of(own.begin(), own.end(), [stat](auto const& entry) { return entry.first == stat; }); };

    StatsWeightCalculator calculator(bot);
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

    std::string list;
    for (auto const& [stat, weight] : shown)
        list += (list.empty() ? "" : ", ") + std::string(Rules::WordOf(stat)) + " " + Number(weight) + (isOwn(stat) ? "*" : "");
    botAI->TellMaster(Text("coa_weights_show", "My stat weights: %list (* set by you).", {{"%list", list}}));
}

bool CoaStatWeightsAction::Execute(Event event)
{
    // An alt, and its own player only. Silent otherwise: said to the group, every recruited bot would answer.
    Player* const player = event.getOwner();
    if (!player || !botAI->IsAltBot() || player != botAI->GetMaster())
        return false;

    if (!sPlayerbotAIConfig.coaStatWeights)
    {
        botAI->TellError(Text("coa_weights_off", "Setting stat weights is turned off on this server."));
        return false;
    }

    Rules::Request const request = Rules::Parse(event.getParam());
    switch (request.kind)
    {
        case Rules::Kind::Show:
            Show();
            return true;
        case Rules::Kind::UnknownStat:
            botAI->TellError(Text("coa_weights_unknown", "I do not know the stat \"%stat\". I know: %list.",
                                  {{"%stat", request.word.substr(0, 20)}, {"%list", Rules::AllWords()}}));
            return false;
        case Rules::Kind::BadValue:
            botAI->TellError(Text("coa_weights_value",
                                  "Give %stat a number from %min to %max, or \"reset\". Example: weights int 1.4 hit 0.9",
                                  {{"%stat", request.word}, {"%min", Number(Rules::MIN_WEIGHT)},
                                   {"%max", Number(Rules::MAX_WEIGHT)}}));
            return false;
        case Rules::Kind::ResetAll:
            CoaStatWeights::ResetAll(bot);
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
    Show();
    botAI->TellMaster(Text("coa_weights_set", "I will judge gear with these from now on, for this specialization."));
    return true;
}
