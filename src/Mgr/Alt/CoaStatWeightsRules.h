/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COASTATWEIGHTSRULES_H
#define PLAYERBOTS_COASTATWEIGHTSRULES_H

#include "StatsType.h"

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

// The chat command "weights" (CoaStatWeights): "weights" or "weights ?" shows, "weights int 1.4 hit 0.9" sets,
// "weights int reset" gives one stat back to the specialization's table, "weights reset" all of them. Pure rule, no
// core: tests/coa_stat_weights_rules.cpp.
namespace CoaStatWeightsRules
{
inline constexpr float MIN_WEIGHT = -10.0f;
inline constexpr float MAX_WEIGHT = 20.0f;

struct Name
{
    char const* word;
    StatsType stat;
};

// The first word of a stat is the one shown; the others are read too.
inline constexpr Name NAMES[] = {
    {"agi", STATS_TYPE_AGILITY},           {"agility", STATS_TYPE_AGILITY},
    {"str", STATS_TYPE_STRENGTH},          {"strength", STATS_TYPE_STRENGTH},
    {"int", STATS_TYPE_INTELLECT},         {"intellect", STATS_TYPE_INTELLECT},
    {"spi", STATS_TYPE_SPIRIT},            {"spirit", STATS_TYPE_SPIRIT},
    {"sta", STATS_TYPE_STAMINA},           {"stamina", STATS_TYPE_STAMINA},
    {"hit", STATS_TYPE_HIT},
    {"crit", STATS_TYPE_CRIT},
    {"haste", STATS_TYPE_HASTE},
    {"sp", STATS_TYPE_SPELL_POWER},        {"spellpower", STATS_TYPE_SPELL_POWER},
    {"heal", STATS_TYPE_HEAL_POWER},       {"healing", STATS_TYPE_HEAL_POWER},
    {"mp5", STATS_TYPE_MANA_REGENERATION},
    {"spellpen", STATS_TYPE_SPELL_PENETRATION},
    {"ap", STATS_TYPE_ATTACK_POWER},       {"attackpower", STATS_TYPE_ATTACK_POWER},
    {"arp", STATS_TYPE_ARMOR_PENETRATION},
    {"exp", STATS_TYPE_EXPERTISE},         {"expertise", STATS_TYPE_EXPERTISE},
    {"meleedps", STATS_TYPE_MELEE_DPS},
    {"rangeddps", STATS_TYPE_RANGED_DPS},
    {"armor", STATS_TYPE_ARMOR},
    {"def", STATS_TYPE_DEFENSE},           {"defense", STATS_TYPE_DEFENSE},
    {"dodge", STATS_TYPE_DODGE},
    {"parry", STATS_TYPE_PARRY},
    {"block", STATS_TYPE_BLOCK_RATING},
    {"blockvalue", STATS_TYPE_BLOCK_VALUE},
    {"resil", STATS_TYPE_RESILIENCE},      {"resilience", STATS_TYPE_RESILIENCE},
    {"hp5", STATS_TYPE_HEALTH_REGENERATION},
};

inline char const* WordOf(StatsType stat)
{
    for (Name const& name : NAMES)
        if (name.stat == stat)
            return name.word;
    return nullptr;
}

inline bool StatOf(std::string const& word, StatsType& stat)
{
    for (Name const& name : NAMES)
        if (word == name.word)
        {
            stat = name.stat;
            return true;
        }
    return false;
}

// Every word shown, for the answer to an unknown one.
inline std::string AllWords()
{
    std::string words;
    for (Name const& name : NAMES)
        if (WordOf(name.stat) == name.word)
            words += (words.empty() ? "" : ", ") + std::string(name.word);
    return words;
}

enum class Kind : uint8_t
{
    Show,
    ResetAll,
    Change,
    UnknownStat,  // `word`
    BadValue,     // `word`: the stat whose value is missing, not a number or out of range
};

struct Change
{
    StatsType stat;
    bool reset;
    float weight;
};

struct Request
{
    Kind kind = Kind::Show;
    std::vector<Change> changes;
    std::string word;
};

// A plain decimal number within the bounds: no exponent, "inf" or "nan".
inline bool ParseWeight(std::string const& text, float& weight)
{
    if (text.empty() || text.size() > 12 || text.find_first_not_of("+-.0123456789") != std::string::npos)
        return false;
    char* end = nullptr;
    float const value = std::strtof(text.c_str(), &end);
    if (end != text.c_str() + text.size() || !(value >= MIN_WEIGHT && value <= MAX_WEIGHT))
        return false;
    weight = value;
    return true;
}

// Lower case words. "int=1.4", "int:1.4" and "int 1.4, hit 0.9" read alike; a comma between two digits is a decimal
// comma ("int 1,4").
inline std::vector<std::string> Words(std::string const& arg)
{
    auto digit = [&](std::size_t i) { return i < arg.size() && std::isdigit(static_cast<unsigned char>(arg[i])); };
    std::vector<std::string> words;
    std::string word;
    auto flush = [&]()
    {
        if (!word.empty())
            words.push_back(word);
        word.clear();
    };
    for (std::size_t i = 0; i < arg.size(); ++i)
    {
        char const c = arg[i];
        if (c == ',' && i > 0 && digit(i - 1) && digit(i + 1))
            word += '.';
        else if (c == ',' || c == ';' || c == '=' || c == ':' || std::isspace(static_cast<unsigned char>(c)))
            flush();
        else
            word += char(std::tolower(static_cast<unsigned char>(c)));
    }
    flush();
    return words;
}

// All or nothing: one wrong word and no change is kept.
inline Request Parse(std::string const& arg)
{
    Request request;
    std::vector<std::string> const words = Words(arg);
    if (words.empty() || (words.size() == 1 && words[0] == "?"))
        return request;
    if (words.size() == 1 && words[0] == "reset")
    {
        request.kind = Kind::ResetAll;
        return request;
    }

    for (std::size_t i = 0; i < words.size(); i += 2)
    {
        Change change{STATS_TYPE_MAX, false, 0.0f};
        if (!StatOf(words[i], change.stat))
            return Request{Kind::UnknownStat, {}, words[i]};
        if (i + 1 >= words.size())
            return Request{Kind::BadValue, {}, words[i]};
        change.reset = words[i + 1] == "reset";
        if (!change.reset && !ParseWeight(words[i + 1], change.weight))
            return Request{Kind::BadValue, {}, words[i]};
        request.changes.push_back(change);
    }
    request.kind = Kind::Change;
    return request;
}

// The command itself, whole word: HandleCommands leaves it out of anything but a whisper, so a line said to the group
// does not set the weights of every alt at once.
inline bool IsCommand(std::string const& text)
{
    return text.compare(0, 7, "weights") == 0 && (text.size() == 7 || text[7] == ' ');
}

// "addon int 1.4": the same request from the SquidBots addon, answered by its lines alone, without the chat. True, and
// the word taken off, when it is there.
inline bool TakeAddonWord(std::string& arg)
{
    if (arg.compare(0, 5, "addon") != 0 || (arg.size() > 5 && arg[5] != ' '))
        return false;
    arg.erase(0, arg.size() > 5 ? 6 : 5);
    return true;
}

// At most two decimals, always a point: "1.4", "-0.5", "2".
inline std::string Number(float value)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%.2f", value);
    std::string number = text;
    number.erase(number.find_last_not_of('0') + 1);
    if (number.back() == '.')
        number.pop_back();
    return number == "-0" ? "0" : number;
}

// "SQBA\t" and the payload stay within 250 characters (CoaAltAddon::Send cuts at 254).
inline constexpr std::size_t MAX_PAYLOAD = 245;

// `head` + "\t" + the items joined with commas. Too long for one line: several, each with "\t<part>/<parts>" at its end.
inline std::vector<std::string> Lines(std::string const& head, std::vector<std::string> const& items)
{
    constexpr std::size_t PART = 6;  // "\t10/12"
    std::vector<std::string> bodies(1);
    for (std::string const& item : items)
    {
        std::string& body = bodies.back();
        if (!body.empty() && head.size() + 1 + body.size() + 1 + item.size() + PART > MAX_PAYLOAD)
            bodies.push_back(item);
        else
            body += (body.empty() ? "" : ",") + item;
    }
    std::vector<std::string> lines;
    for (std::size_t i = 0; i < bodies.size(); ++i)
        lines.push_back(head + "\t" + bodies[i] +
                        (bodies.size() > 1 ? "\t" + std::to_string(i + 1) + "/" + std::to_string(bodies.size()) : ""));
    return lines;
}

// WEIGHTS <spec> <default|custom> <key=value,...>: the fixed English keys, those not named weigh nothing.
// `own`: what the player set, a star after each ("int=1.4*,hit=0.9"), custom as soon as there is one.
inline std::vector<std::string> WeightLines(std::string const& spec, std::vector<std::pair<StatsType, float>> const& weights,
                                            std::vector<std::pair<StatsType, float>> const& own)
{
    auto isOwn = [&own](StatsType stat)
    {
        for (auto const& entry : own)
            if (entry.first == stat)
                return true;
        return false;
    };
    std::vector<std::string> items;
    for (auto const& [stat, weight] : weights)
        if (char const* word = WordOf(stat))
            items.push_back(std::string(word) + "=" + Number(weight) + (isOwn(stat) ? "*" : ""));
    return Lines("WEIGHTS\t" + spec + "\t" + (own.empty() ? "default" : "custom"), items);
}

// WEIGHTKEYS <min> <max> <key,...>: every key the command takes.
inline std::vector<std::string> KeyLines()
{
    std::vector<std::string> items;
    for (Name const& name : NAMES)
        if (WordOf(name.stat) == name.word)
            items.push_back(name.word);
    return Lines("WEIGHTKEYS\t" + Number(MIN_WEIGHT) + "\t" + Number(MAX_WEIGHT), items);
}
}  // namespace CoaStatWeightsRules

#endif
