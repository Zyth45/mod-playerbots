/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

// IA MIND+, the raid's little lines (3.4.2; the user, 02/12: "phrase meme du raid et des bots dans le raid possible pour
// amuser un peu le raid genre sur les buffs, demande de buff de potions, machin t'as pas equipe d'arme ou quoi, les
// heals sont chaud, prochain boss, je loot lol"). Now and then ONE bot of the raid (one of the player's alts with
// AltChatterRaid, a random bot with RaidChatter) says a short line in /raid about a TRUE fact of the raid, read from
// the game just before: a member with no weapon, a healer low on mana, a member with no buff from anyone, the next
// boss in sight, a rare item looted. With no fact: a question about potions and flasks (it asserts nothing), or a
// free line. The fact goes to the model as data; the model never gets a fact the game did not give. Pure.

#ifndef _PLAYERBOT_COAMINDRAIDCHATTER_H
#define _PLAYERBOT_COAMINDRAIDCHATTER_H

#include <cstdint>
#include <string>
#include <vector>

namespace CoaMindRaidChatter
{
enum Topic : uint8_t
{
    NONE = 0,
    NO_WEAPON,    // a member with nothing in the main hand
    HEALER_MANA,  // a healer under LOW_MANA_PCT out of a fight
    NO_BUFF,      // a member with no buff cast by another player
    NEXT_BOSS,    // the nearest boss alive, in sight
    LOOT,         // a rare item looted in the raid lately
    PREP,         // a question: potions, flasks (no fact)
    FREE,         // the zone, the raid, the mood (as AltChatter)
};

constexpr uint32_t LOW_MANA_PCT = 35;
constexpr uint64_t LOOT_MS = 600000;  // a loot older than 10 min is no news

// The facts the game read for one raid; an empty name: no such fact.
struct Facts
{
    std::string noWeapon;
    std::string lowManaHealer;
    uint32_t manaPct = 100;
    std::string noBuff;
    std::string boss;
    std::string lootItem, lootWho;
};

// The topics this raid allows now: its facts, then PREP and FREE.
inline std::vector<Topic> Topics(Facts const& f)
{
    std::vector<Topic> out;
    if (!f.noWeapon.empty())
        out.push_back(NO_WEAPON);
    if (!f.lowManaHealer.empty() && f.manaPct < LOW_MANA_PCT)
        out.push_back(HEALER_MANA);
    if (!f.noBuff.empty())
        out.push_back(NO_BUFF);
    if (!f.boss.empty())
        out.push_back(NEXT_BOSS);
    if (!f.lootItem.empty() && !f.lootWho.empty())
        out.push_back(LOOT);
    out.push_back(PREP);
    out.push_back(FREE);
    return out;
}

// One topic, never the raid's last one when another is there, FREE aside (3.4.2-g, a test of 02/12: with no fact,
// PREP and FREE took turns, potions in 8 lines of 16). A fact counts twice in the draw (the user wants the raid's own
// news), PREP and FREE once.
inline Topic Pick(std::vector<Topic> const& topics, Topic last, uint32_t roll)
{
    std::vector<Topic> pool;
    for (Topic t : topics)
        if (t != last || t == FREE || topics.size() == 1)
        {
            pool.push_back(t);
            if (t != PREP && t != FREE)
                pool.push_back(t);
        }
    return pool.empty() ? NONE : pool[roll % pool.size()];
}

// PREP's subject, drawn by `prep` (3.4.2-g: potions and flasks alone made a mold in three languages).
constexpr uint32_t PREPS = 5;
inline std::string PrepSubject(uint32_t prep, bool fr)
{
    static char const* const en[PREPS] = {"potions and flasks", "food buffs", "gear repairs", "reagents",
                                          "bandages"};
    static char const* const frs[PREPS] = {"les potions et les flacons", "la nourriture et ses buffs",
                                           "les r\xc3\xa9parations de l'\xc3\xa9quipement", "les composants",
                                           "les bandages"};
    return fr ? frs[prep % PREPS] : en[prep % PREPS];
}

// The fact as the model gets it: one sentence, the game's names and numbers only. Empty for FREE. `prep`: PREP's
// subject (PrepSubject).
inline std::string FactText(Topic t, Facts const& f, bool fr, uint32_t prep = 0)
{
    switch (t)
    {
        case NO_WEAPON:
            return fr ? f.noWeapon + " n'a aucune arme \xc3\xa9quip\xc3\xa9" "e en main." : f.noWeapon + " has no weapon equipped.";
        case HEALER_MANA:
            return fr ? "Le soigneur " + f.lowManaHealer + " n'a plus que " + std::to_string(f.manaPct) + " % de mana."
                      : "The healer " + f.lowManaHealer + " is down to " + std::to_string(f.manaPct) + "% mana.";
        case NO_BUFF:
            return fr ? f.noBuff + " n'a aucun buff d'un autre joueur." : f.noBuff + " has no buff from anyone else.";
        case NEXT_BOSS:
            return fr ? "Le prochain boss, juste devant : " + f.boss + "." : "The next boss, right ahead: " + f.boss + ".";
        case LOOT:
            return fr ? f.lootWho + " vient de looter " + f.lootItem + "." : f.lootWho + " just looted " + f.lootItem + ".";
        case PREP:
            return fr ? "Personne n'a parl\xc3\xa9 de \xc2\xab " + PrepSubject(prep, true) + " \xc2\xbb."
                      : "Nobody talked about " + PrepSubject(prep, false) + ".";
        default:
            return "";
    }
}

// The line's form, drawn each time (3.4.2, the probe of 02/12: 2 lines of 2 began "hey tout le monde," and went "X ou
// on va Y ?"; at one line every 1 to 3 min the mold shows): a remark, a joke, a grumble; never a greeting of
// everyone. `roll`: any number.
constexpr uint32_t FORMS = 3;
inline std::string Form(uint32_t roll, bool fr)
{
    static char const* const en[FORMS] = {"a plain remark", "a dry joke", "a sigh or a grumble to yourself"};
    static char const* const frs[FORMS] = {"une simple remarque", "une blague pince-sans-rire",
                                           "un soupir ou un ronchonnement pour toi-m\xc3\xaame"};
    return fr ? std::string(" Forme : ") + frs[roll % FORMS] +
                    ". Ne commence pas par saluer ni par interpeller tout le monde (\xc2\xab hey tout le monde \xc2\xbb), "
                    "pas de \xc2\xab ou on va \xc2\xbb."
              : std::string(" Form: ") + en[roll % FORMS] +
                    ". Do not start by greeting or calling everyone (\"hey everyone\"), no \"or are we gonna\".";
}

// What the model is asked: one fun line to the raid on that fact alone (FREE: as AltChatter, but to the raid).
inline std::string Ask(Topic t, Facts const& f, bool fr, uint32_t prep = 0)
{
    std::string const fact = FactText(t, f, fr, prep);
    if (fact.empty())
        return fr ? "Personne ne t'a parl\xc3\xa9. Dis UNE courte phrase spontan\xc3\xa9" "e au raid, dans ton caract\xc3\xa8re : "
                    "l'ambiance, la zone ou ce que fait le raid. Pas de question \xc3\xa0 laquelle r\xc3\xa9pondre, pas de salut. "
                    "Moins de 100 caract\xc3\xa8res. \xc2\xab action \xc2\xbb reste vide."
                  : "Nobody spoke to you. Say ONE short spontaneous line to the raid, in your character: the mood, the "
                    "zone or what the raid is doing. No question to answer, no greeting. Under 100 characters. "
                    "\"action\" stays empty.";
    if (t == PREP)
        return fr ? "Personne ne t'a parl\xc3\xa9. " + fact + " En UNE courte phrase dans ton caract\xc3\xa8re, parle au raid "
                    "de ce sujet seul. N'affirme rien sur personne. Moins de "
                    "100 caract\xc3\xa8res. \xc2\xab action \xc2\xbb reste vide."
                  : "Nobody spoke to you. " + fact + " In ONE short line in your character, talk to the raid about "
                    "that alone. Claim nothing about anyone. Under 100 characters. "
                    "\"action\" stays empty.";
    return fr ? "Personne ne t'a parl\xc3\xa9. Un fait vrai du raid : " + fact + " Dis-le au raid en UNE courte phrase, "
                "taquine ou dr\xc3\xb4le, dans ton caract\xc3\xa8re. Rien d'autre que ce fait, aucun autre nom ni chiffre. "
                "Moins de 100 caract\xc3\xa8res. \xc2\xab action \xc2\xbb reste vide."
              : "Nobody spoke to you. A true fact of the raid: " + fact + " Tell the raid in ONE short line, teasing or "
                "fun, in your character. Nothing but this fact, no other name or number. Under 100 characters. "
                "\"action\" stays empty.";
}

// The speaker: an alt of the player (AltChatterRaid) or a random bot (RaidChatter), never the last one when there
// are several; a member named by the fact is not picked (it would talk about itself as "him").
inline uint32_t PickSpeaker(std::vector<uint32_t> const& ids, std::vector<std::string> const& names,
                            std::string const& named, uint32_t last, uint32_t roll)
{
    std::vector<uint32_t> pool;
    for (size_t i = 0; i < ids.size(); ++i)
        if ((ids[i] != last || ids.size() == 1) && (named.empty() || i >= names.size() || names[i] != named))
            pool.push_back(ids[i]);
    return pool.empty() ? 0 : pool[roll % pool.size()];
}

// The name a topic speaks of (PickSpeaker keeps that member quiet).
inline std::string Named(Topic t, Facts const& f)
{
    switch (t)
    {
        case NO_WEAPON:
            return f.noWeapon;
        case HEALER_MANA:
            return f.lowManaHealer;
        case NO_BUFF:
            return f.noBuff;
        case LOOT:
            return f.lootWho;
        default:
            return "";
    }
}
}  // namespace CoaMindRaidChatter

#endif
