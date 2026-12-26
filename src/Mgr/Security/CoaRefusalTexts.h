/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COAREFUSALTEXTS_H
#define PLAYERBOTS_COAREFUSALTEXTS_H

#include <cstddef>
#include <cstdint>
#include <string>

// What a bot whispers when it refuses a player (PlayerbotSecurity::CheckLevelFor), in the language of the other bot
// texts (PlayerbotTextMgr::GetLocalePriority, AiPlayerbot.BotTextLocale): English, French, German; any other language
// gets the English line. No game state, for the test.
namespace CoaRefusalTexts
{
    enum class Refusal : std::uint8_t
    {
        Busy,
        Later,
        LowLevel,
        GearScore,
        NotYours,
        IsBot,
        Opposing,
        Dead,
        Invite,
        Far,
        FullGroup,
        IsLeader,
        InGroupWith,
        InGroup,
        QueueBg,
        QueueLfg,
        Cannot
    };

    struct Lines
    {
        Refusal refusal;
        char const* en;
        char const* fr;
        char const* de;
    };

    // One row per refusal, in the order of the enum.
    inline constexpr Lines LINES[] = {
        {Refusal::Busy,
         "I'm kind of busy now",
         "Je n'ai pas le temps, l\xc3\xa0",
         "Ich habe gerade keine Zeit"},
        {Refusal::Later,
         "I'll do it later",
         "Je le ferai plus tard",
         "Das mache ich sp\xc3\xa4ter"},
        {Refusal::LowLevel,
         "You are too low level: ",
         "Ton niveau est trop bas : ",
         "Deine Stufe ist zu niedrig: "},
        {Refusal::GearScore,
         "Your gearscore is too low: ",
         "Ton score d'\xc3\xa9quipement est trop bas : ",
         "Deine Ausr\xc3\xbcstungswertung ist zu niedrig: "},
        {Refusal::NotYours,
         "I have a master already",
         "J'ai d\xc3\xa9j\xc3\xa0 un ma\xc3\xaetre",
         "Ich habe schon einen Meister"},
        {Refusal::IsBot,
         "You are a bot",
         "Tu es un bot",
         "Du bist ein Bot"},
        {Refusal::Opposing,
         "You are the enemy",
         "Nous ne sommes pas du m\xc3\xaame camp",
         "Wir stehen nicht auf derselben Seite"},
        {Refusal::Dead,
         "I'm dead. Will do it later",
         "Je ne peux rien faire tant que je suis \xc3\xa0 terre. Plus tard",
         "Ich bin tot. Das mache ich sp\xc3\xa4ter"},
        {Refusal::Invite,
         "Invite me to your group first",
         "Invite-moi d'abord dans ton groupe",
         "Lade mich zuerst in deine Gruppe ein"},
        {Refusal::Far,
         "You must be closer to invite me to your group. I am in ",
         "Rapproche-toi pour m'inviter dans ton groupe. Je suis ici : ",
         "Komm n\xc3\xa4her, um mich in deine Gruppe einzuladen. Ich bin hier: "},
        {Refusal::FullGroup,
         "I am in a full group. Will do it later",
         "Mon groupe est complet. Plus tard",
         "Meine Gruppe ist voll. Das mache ich sp\xc3\xa4ter"},
        {Refusal::IsLeader,
         "I am currently leading a group. I can invite you if you want.",
         "Je dirige d\xc3\xa9j\xc3\xa0 un groupe. Je peux t'inviter si tu veux.",
         "Ich leite gerade eine Gruppe. Wenn du willst, lade ich dich ein."},
        {Refusal::InGroupWith,
         "I am in a group with <leader>. You can ask him for invite.",
         "Je suis dans le groupe de <leader>. Tu peux y demander une invitation.",
         "Ich bin in der Gruppe von <leader>. Du kannst dort nach einer Einladung fragen."},
        {Refusal::InGroup,
         "I am in a group with someone else. You can ask him for invite.",
         "Je suis d\xc3\xa9j\xc3\xa0 dans un autre groupe. Tu peux y demander une invitation.",
         "Ich bin schon in einer anderen Gruppe. Du kannst dort nach einer Einladung fragen."},
        {Refusal::QueueBg,
         "I am in a queue for BG. Will do it later",
         "Je suis en file pour un champ de bataille. Plus tard",
         "Ich bin in der Warteschlange f\xc3\xbcr ein Schlachtfeld. Das mache ich sp\xc3\xa4ter"},
        {Refusal::QueueLfg,
         "I am in a queue for dungeon. Will do it later",
         "Je suis en file pour un donjon. Plus tard",
         "Ich bin in der Warteschlange f\xc3\xbcr einen Dungeon. Das mache ich sp\xc3\xa4ter"},
        {Refusal::Cannot,
         "I can't do that",
         "Je ne peux pas faire \xc3\xa7""a",
         "Das kann ich nicht"},
    };

    inline constexpr std::uint32_t FRENCH = 2;  // the core's LOCALE_frFR
    inline constexpr std::uint32_t GERMAN = 3;  // the core's LOCALE_deDE

    inline char const* Text(Refusal refusal, std::uint32_t locale)
    {
        Lines const& lines = LINES[static_cast<std::size_t>(refusal)];
        return locale == FRENCH ? lines.fr : locale == GERMAN ? lines.de : lines.en;
    }

    // InGroupWith, with the name of the group's leader.
    inline std::string InGroupWith(std::string const& leader, std::uint32_t locale)
    {
        std::string text = Text(Refusal::InGroupWith, locale);
        std::string const mark = "<leader>";
        return text.replace(text.find(mark), mark.size(), leader);
    }
}

#endif
