/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoaPopulationRules.h"
#include "RandomPlayerbotFactory.h"
#include "CoaArenaRules.h"
#include "AccountMgr.h"
#include "ArenaTeamMgr.h"
#include "CharacterCache.h"
#include "CoaBotNames.h"
#include "CoaBotRaces.h"
#include "CoaReborn.h"
#include "CoaWildcard.h"
#include "CoaWorldBots.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "PlayerbotOperations.h"
#include "PlayerbotWorldThreadProcessor.h"
#include "RaceMgr.h"
#include "ScriptMgr.h"
#include "SharedDefines.h"
#include "SocialMgr.h"
#include "Timer.h"

#include <algorithm>
#include <unordered_set>

constexpr RandomPlayerbotFactory::NameRaceAndGender RandomPlayerbotFactory::CombineRaceAndGender(uint8 race,
                                                                                                uint8 gender)
{
    NameRaceAndGender baseIndex;
    switch (race)
    {
        case RACE_ORC:        baseIndex = NameRaceAndGender::OrcMale; break;
        case RACE_DWARF:      baseIndex = NameRaceAndGender::DwarfMale; break;
        case RACE_NIGHTELF:   baseIndex = NameRaceAndGender::NightelfMale; break;
        case RACE_TAUREN:     baseIndex = NameRaceAndGender::TaurenMale; break;
        case RACE_GNOME:      baseIndex = NameRaceAndGender::GnomeMale; break;
        case RACE_TROLL:      baseIndex = NameRaceAndGender::TrollMale; break;
        case RACE_BLOODELF:   baseIndex = NameRaceAndGender::BloodelfMale; break;
        case RACE_DRAENEI:    baseIndex = NameRaceAndGender::DraeneiMale; break;
        case RACE_HUMAN:
        case RACE_UNDEAD_PLAYER:
        default:
            baseIndex = NameRaceAndGender::GenericMale;
            break;
    }

    return static_cast<NameRaceAndGender>(static_cast<uint8>(baseIndex) +
                                          ((gender >= GENDER_NONE) ? static_cast<uint8>(GENDER_MALE) : gender));
}

bool RandomPlayerbotFactory::IsValidRaceClassCombination(uint8 race, uint8 cls, uint32 expansion)
{
    // skip expansion races if not playing with expansion
    if (expansion < EXPANSION_THE_BURNING_CRUSADE && (race == RACE_BLOODELF || race == RACE_DRAENEI))
        return false;

    // skip expansion classes if not playing with expansion
    if (expansion < EXPANSION_WRATH_OF_THE_LICH_KING && cls == CLASS_DEATH_KNIGHT)
        return false;

    PlayerInfo const* info = sObjectMgr->GetPlayerInfo(race, cls);
    return info != nullptr;
}

Player* RandomPlayerbotFactory::CreateRandomBot(WorldSession* session, uint8 cls, std::unordered_map<NameRaceAndGender, std::vector<std::string>>& nameCache)
{
    LOG_DEBUG("playerbots", "Creating a new random bot for class: {}", cls);

    const bool alliance = static_cast<bool>(urand(0, 1));

    std::vector<uint8> raceOptions;
    for (uint8 race = RACE_HUMAN; race < sRaceMgr->GetMaxRaces(); ++race)
    {
        // skip disabled with config races
        if (race <= 32 && ((1u << (race - 1)) & sWorld->getIntConfig(CONFIG_CHARACTER_CREATING_DISABLED_RACEMASK)))
            continue;

        // The races a custom races module makes playable (the CoA Server Manager's: Goblin 9, 12 to 32 and 47 to
        // 97) are left out unless that module lets bots have them, and any race can be excluded by id. The mask
        // above cannot reach most of them: shifting by 32 or more is undefined and on x86 wrapped onto a base
        // race's bit.
        if (!CoaBotRaces::Allowed(race))
            continue;

        // Try to get 50/50 faction distribution for random bot population balance.
        // Without this check, races from the faction with more class options would dominate.
        if (alliance == IsAlliance(race) && CoaBotRace::ClassAllowed(CoaBotRaces::Get(race), cls))
        {
            if (IsValidRaceClassCombination(race, cls, sWorld->getIntConfig(CONFIG_EXPANSION)))
                raceOptions.push_back(race);
        }
    }

    if (raceOptions.empty())
    {
        LOG_ERROR("playerbots", "No races are available for class: {}", cls);
        return nullptr;
    }

    const uint8 race = raceOptions[urand(0, raceOptions.size() - 1)];
    // Races with one usable model: the server's AiPlayerbot.BotRace.<id> line first, then the module's list
    // (CoaBotRace::DefaultGender: the core's male-only races of CoA Custom, Broken 22, Earthen 68/69 whose female
    // crashed a client on 15/10, Ogre 53, Alpha Goblin 57 female), then the core's own male-only races when it
    // declares them.
    CoaBotRace::Profile const& raceProfile = CoaBotRaces::Get(race);
    CoaBotRace::Gender const oneGender = CoaBotRace::ResolveGender(raceProfile, race, CoaBotRaces::CoreMaleOnly(race));
    const uint8 gender = oneGender == CoaBotRace::Gender::Female ? GENDER_FEMALE
                         : (oneGender == CoaBotRace::Gender::Male || urand(0, 1)) ? GENDER_MALE
                                                                                  : GENDER_FEMALE;
    const auto raceAndGender =
        CombineRaceAndGender(raceProfile.namesRace ? raceProfile.namesRace : race, gender);

    std::string name;
    if (!nameCache.empty())
    {
        if (nameCache[raceAndGender].empty())
        {
            LOG_ERROR("playerbots", "No names found for the specified race: {} and gender: {}",
                    race, gender);
            return nullptr;
        }

        uint32 i = urand(0, nameCache[raceAndGender].size() - 1);
        name = nameCache[raceAndGender][i];
        swap(nameCache[raceAndGender][i], nameCache[raceAndGender].back());
        nameCache[raceAndGender].pop_back();
    }
    else
    {
        name = CreateRandomBotName(raceAndGender);
    }

    if (name.empty())
    {
        LOG_ERROR("playerbots", "Failed to get a valid random bot name");
        return nullptr;
    }

    // "Kegarink Bot" with AiPlayerbot.CoaBotSurname: the first name alone was checked free, the
    // whole name may not be (a bot renamed at an earlier start holds it).
    if (std::string const surnamed = CoaBotName(name); surnamed != name)
    {
        CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_CHECK_NAME);
        stmt->SetData(0, surnamed);
        if (CharacterDatabase.Query(stmt))
            return nullptr;
        name = surnamed;
    }

    std::vector<uint8> skinColors, facialHairTypes;
    std::vector<std::pair<uint8, uint8>> faces, hairs;
    // CoA: the draw had no criterion and also picked the sections reserved to Death Knights
    // (SECTION_FLAG_DEATH_KNIGHT): 1271 of 2944 characters wore a DK face on a realm without a
    // single Death Knight (23/09). Only that bit is filtered: also requiring SECTION_FLAG_PLAYER
    // would drop 17 skin colours added by the Ascension client, 8 of the 11 of the male Human.
    // Reachable (face, colour) pairs go from 639 to 587: what goes is the pale tints that only
    // existed paired with a DK face.
    bool const wantsDeathKnightLook = (cls == CLASS_DEATH_KNIGHT);
    for (CharSectionsEntry const* charSection : sCharSectionsStore)
    {
        if (charSection->Race != race || charSection->Gender != gender)
            continue;

        if (!wantsDeathKnightLook && (charSection->Flags & SECTION_FLAG_DEATH_KNIGHT))
            continue;

        // look=simple in the race's line: the first variant only, for races whose other variants lack textures.
        if (!CoaBotRace::KeepSection(raceProfile.look, uint8(charSection->GenType), uint8(charSection->Type)))
            continue;

        switch (charSection->GenType)
        {
            case SECTION_TYPE_SKIN:
                skinColors.push_back(charSection->Color);
                break;
            case SECTION_TYPE_FACE:
                faces.push_back(std::pair<uint8, uint8>(charSection->Type, charSection->Color));
                break;
            case SECTION_TYPE_FACIAL_HAIR:
                facialHairTypes.push_back(charSection->Type);
                break;
            case SECTION_TYPE_HAIR:
                hairs.push_back(std::pair<uint8, uint8>(charSection->Type, charSection->Color));
                break;
        }
    }

    //uint8 skinColor = skinColors[urand(0, skinColors.size() - 1)]; //not used, line marked for removal.

    // urand(0, v.size() - 1) on an empty vector underflows and draws a huge index. No race empties
    // these lists today (the Gnome keeps 91 faces and 216 hair styles at least), but the filter
    // above is what could.
    if (faces.empty() || hairs.empty())
    {
        LOG_ERROR("playerbots",
                  "No usable character sections for race {} gender {} (faces: {}, hairs: {}) - using the default look",
                  uint32(race), uint32(gender), faces.size(), hairs.size());

        if (faces.empty())
            faces.emplace_back(0, 0);
        if (hairs.empty())
            hairs.emplace_back(0, 0);
    }

    std::pair<uint8, uint8> face = faces[urand(0, faces.size() - 1)];
    std::pair<uint8, uint8> hair = hairs[urand(0, hairs.size() - 1)];

    bool excludeCheck = (race == RACE_TAUREN) || (race == RACE_DRAENEI) ||
                        (gender == GENDER_FEMALE && race != RACE_NIGHTELF && race != RACE_UNDEAD_PLAYER);
    uint8 facialHair = (excludeCheck || facialHairTypes.empty())
                           ? 0
                           : facialHairTypes[urand(0, facialHairTypes.size() - 1)];

    std::unique_ptr<CharacterCreateInfo> characterInfo = std::make_unique<CharacterCreateInfo>(
        name, race, cls, gender, face.second, face.first, hair.first, hair.second, facialHair);

    Player* player = new Player(session);
    player->GetMotionMaster()->Initialize();
    if (!player->Create(sObjectMgr->GetGenerator<HighGuid::Player>().Generate(), characterInfo.get()))
    {
        player->CleanupsBeforeDelete();
        delete player;

        LOG_ERROR("playerbots", "Unable to create random bot - name: \"{}\", race: {}, class: {}",
                name.c_str(), race, cls);
        return nullptr;
    }

    player->setCinematic(2);
    player->SetAtLoginFlag(AT_LOGIN_NONE);

    if (cls == CLASS_DEATH_KNIGHT)
    {
        player->learnSpell(50977, false);
    }

    LOG_DEBUG("playerbots", "Random bot created - name: \"{}\", race: {}, class: {}",
            name.c_str(), race, cls);

    return player;
}

std::string const RandomPlayerbotFactory::CreateRandomBotName(NameRaceAndGender raceAndGender)
{
    std::string botName = "";
    int tries = 3;
    while (--tries)
    {
        QueryResult result = CharacterDatabase.Query(
            "SELECT n.name "
            "FROM playerbots_names n "
            "LEFT OUTER JOIN characters c ON c.name = n.name "
            "WHERE c.guid IS NULL and n.gender = '{}' "
            "ORDER BY RAND() LIMIT 1",
            static_cast<uint8>(raceAndGender));
        if (!result)
        {
            break;
        }

        Field* fields = result->Fetch();
        botName = fields[0].Get<std::string>();
        if (ObjectMgr::CheckPlayerName(botName) == CHAR_NAME_SUCCESS)  // Checks for reservation & profanity, too
        {
            CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_CHECK_NAME);
            stmt->SetData(0, botName);

            if (PreparedQueryResult result = CharacterDatabase.Query(stmt))
                continue;

            return botName;
        }
    }

    // CONLANG NAME GENERATION
    LOG_ERROR("playerbots", "No more names left for random bots. Attempting conlang name generation.");
    const std::string groupCategory = "SCVKRU";
    const std::string groupFormStart[2][4] = {{"SV", "SV", "VK", "RV"}, {"V", "SU", "VS", "RV"}};
    const std::string groupFormMid[2][6] = {{"CV", "CVC", "CVC", "CVK", "VC", "VK"},
                                            {"CV", "CVC", "CVK", "KVC", "VC", "KV"}};
    const std::string groupFormEnd[2][4] = {{"CV", "VC", "VK", "CV"}, {"RU", "UR", "VR", "V"}};
    const std::string groupLetter[2][6] = {
        // S           C                            V               K           R         U
        {"dtspkThfS", "bcCdfghjkmnNqqrrlsStTvwxyz", "aaeeiouA", "ppttkkbdg", "lmmnrr", "AEO"},
        {"dtskThfS", "bcCdfghjkmmnNqrrlssStTvwyz", "aaaeeiiuAAEIO", "ppttkbbdg", "lmmnrrr", "AEOy"}};
    const std::string replaceRule[2][17] = {
        {"ST", "ka", "ko", "ku", "kr", "S", "T", "C", "N", "jj", "AA", "AI", "A", "E", "O", "I", "aa"},
        {"sth", "ca", "co", "cu", "cr", "sh", "th", "ch", "ng", "dg", "A", "ayu", "ai", "ei", "ou", "iu", "ae"}};

    const auto gender = static_cast<uint8>(raceAndGender) % 2;

    tries = 10;
    while (--tries)
    {
        botName.clear();
        // Build name from groupForms
        // Pick random start group
        botName = groupFormStart[gender][rand() % 4];
        // Pick up to 2 and then up to 1 additional middle group
        for (int i = 0; i < rand() % 3 + rand() % 2; i++)
        {
            botName += groupFormMid[gender][rand() % 6];
        }
        // Pick up to 1 end group
        botName += rand() % 2 ? groupFormEnd[gender][rand() % 4] : "";
        // If name is single letter add random end group
        botName += (botName.size() < 2) ? groupFormEnd[gender][rand() % 4] : "";

        // Replace Catagory value with random Letter from that Catagory's Letter string for a given bot gender
        for (size_t i = 0; i < botName.size(); i++)
        {
            botName[i] = groupLetter[gender][groupCategory.find(botName[i])]
                                    [rand() % groupLetter[gender][groupCategory.find(botName[i])].size()];
        }

        // Itterate over replace rules
        for (int i = 0; i < 17; i++)
        {
            int j = botName.find(replaceRule[0][i]);
            while (j > -1)
            {
                botName.replace(j, replaceRule[0][i].size(), replaceRule[1][i]);
                j = botName.find(replaceRule[0][i]);
            }
        }

        // Capitalize first letter
        botName[0] -= 32;

        if (ObjectMgr::CheckPlayerName(botName) != CHAR_NAME_SUCCESS) // Checks for reservation & profanity, too
        {
            botName.clear();
            continue;
        }
        CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_CHECK_NAME);
        stmt->SetData(0, botName);

        if (PreparedQueryResult result = CharacterDatabase.Query(stmt))
        {
            botName.clear();
            continue;
        }
        return botName;
    }

    // TRUE RANDOM NAME GENERATION
    LOG_ERROR("playerbots", "Con​lang name generation failed. True random name fallback.");
    tries = 10;
    while (--tries)
    {
        for (uint8 i = 0; i < 10; i++)
        {
            botName += (i == 0 ? 'A' : 'a') + rand() % 26;
        }
        if (ObjectMgr::CheckPlayerName(botName) != CHAR_NAME_SUCCESS)  // Checks for reservation & profanity, too
        {
            botName.clear();
            continue;
        }
        CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_CHECK_NAME);
        stmt->SetData(0, botName);

        if (PreparedQueryResult result = CharacterDatabase.Query(stmt))
        {
            botName.clear();
            continue;
        }
        return botName;
    }
    LOG_ERROR("playerbots", "Random name generation failed.");
    botName.clear();
    return botName;
}

// Calculates the total number of required accounts, either using the specified randomBotAccountCount
// or determining it dynamically based on MaxRandomBots, EnablePeriodicOnlineOffline and its ratio,
// and AddClassAccountPoolSize. The system also factors in the types of existing account, as assigned by
// AssignAccountTypes()
uint32 RandomPlayerbotFactory::CalculateTotalAccountCount()
{
    // Reset account types if features are disabled
    // Reset is done here to precede needed accounts calculations
    if (sPlayerbotAIConfig.maxRandomBots == 0 || sPlayerbotAIConfig.addClassAccountPoolSize == 0)
    {
        if (sPlayerbotAIConfig.maxRandomBots == 0)
        {
            PlayerbotsDatabase.Execute("UPDATE playerbots_account_type SET account_type = 0 WHERE account_type = 1");
            LOG_INFO("playerbots", "MaxRandomBots set to 0, any RNDbot accounts (type 1) will be unassigned (type 0)");
        }
        if (sPlayerbotAIConfig.addClassAccountPoolSize == 0)
        {
            PlayerbotsDatabase.Execute("UPDATE playerbots_account_type SET account_type = 0 WHERE account_type = 2");
            LOG_INFO("playerbots", "AddClassAccountPoolSize set to 0, any AddClass accounts (type 2) will be unassigned (type 0)");
        }

        // Wait for DB to reflect the change, up to 1 second max. This is needed to make sure other logs don't show wrong info
        for (int waited = 0; waited < 1000; waited += 50)
        {
            QueryResult res = PlayerbotsDatabase.Query("SELECT COUNT(*) FROM playerbots_account_type WHERE account_type IN ({}, {})",
                sPlayerbotAIConfig.maxRandomBots == 0 ? 1 : -1,
                sPlayerbotAIConfig.addClassAccountPoolSize == 0 ? 2 : -1);

            if (!res || res->Fetch()[0].Get<uint64>() == 0)
                break;

            std::this_thread::sleep_for(std::chrono::milliseconds(50));     // Extra 50ms fixed delay for safety.
        }
    }

    // Check existing account types
    uint32 existingRndBotAccounts = 0;
    uint32 existingAddClassAccounts = 0;
    uint32 existingUnassignedAccounts = 0;

    // CoA 3.2: only the accounts of the current prefix count. The creation loop only sees those
    // (AccountMgr::GetId(prefix + n)); rows of another prefix (a start with another prefix, a test realm) were
    // counted all the same, so every start created that many accounts more: 650 rows of an old prefix gave 16,900
    // accounts and 233,720 characters in 21 starts of a bench world. The other rows are left as they are.
    std::unordered_set<uint32> prefixAccounts;
    if (QueryResult accounts = LoginDatabase.Query("SELECT id FROM account WHERE username LIKE '{}%%'",
                                                   sPlayerbotAIConfig.randomBotAccountPrefix.c_str()))
    {
        do
            prefixAccounts.insert(accounts->Fetch()[0].Get<uint32>());
        while (accounts->NextRow());
    }
    uint32 otherPrefixRows = 0;
    QueryResult typeCheck = PlayerbotsDatabase.Query("SELECT account_id, account_type FROM playerbots_account_type");
    if (typeCheck)
    {
        do
        {
            Field* fields = typeCheck->Fetch();
            uint32 const accountId = fields[0].Get<uint32>();
            uint8 const accountType = fields[1].Get<uint8>();
            if (!prefixAccounts.count(accountId))
            {
                ++otherPrefixRows;
                continue;
            }

            if (accountType == 0) ++existingUnassignedAccounts;
            else if (accountType == 1) ++existingRndBotAccounts;
            else if (accountType == 2) ++existingAddClassAccounts;
        } while (typeCheck->NextRow());
    }
    if (otherPrefixRows)
        LOG_INFO("server.loading", "Bot accounts: {} account type row(s) of another prefix than '{}' left out of the count",
                 otherPrefixRows, sPlayerbotAIConfig.randomBotAccountPrefix);

    // Determine divisor based on Death Knight availability and requested A&H faction ratio
    int divisor = CalculateAvailableCharsPerAccount();

    // Calculate max bots
    // Take periodic online/offline into account (CoaPeriodicBotTotal: rounded up)
    int maxBots = int(CoaPeriodicBotTotal(sPlayerbotAIConfig.maxRandomBots,
                                          sPlayerbotAIConfig.enablePeriodicOnlineOffline,
                                          sPlayerbotAIConfig.periodicOnlineOfflineRatio));

    // Calculate number of accounts needed for RNDbots
    // Result is rounded up for maxBots not cleanly divisible by the divisor
    uint32 neededRndBotAccounts = (maxBots + divisor - 1) / divisor;
    uint32 neededAddClassAccounts = sPlayerbotAIConfig.addClassAccountPoolSize;

    // Start with existing total
    uint32 existingTotal = existingRndBotAccounts + existingAddClassAccounts + existingUnassignedAccounts;

    // Calculate shortfalls after using unassigned accounts
    uint32 availableUnassigned = existingUnassignedAccounts;
    uint32 additionalAccountsNeeded = 0;

    // Check RNDbot needs
    if (neededRndBotAccounts > existingRndBotAccounts)
    {
        uint32 rndBotShortfall = neededRndBotAccounts - existingRndBotAccounts;
        if (rndBotShortfall <= availableUnassigned)
            availableUnassigned -= rndBotShortfall;
        else
        {
            additionalAccountsNeeded += (rndBotShortfall - availableUnassigned);
            availableUnassigned = 0;
        }
    }

    // Check AddClass needs
    if (neededAddClassAccounts > existingAddClassAccounts)
    {
        uint32 addClassShortfall = neededAddClassAccounts - existingAddClassAccounts;
        if (addClassShortfall <= availableUnassigned)
            availableUnassigned -= addClassShortfall;
        else
        {
            additionalAccountsNeeded += (addClassShortfall - availableUnassigned);
            availableUnassigned = 0;
        }
    }

    // Return existing total plus any additional accounts needed
    uint32 calculatedTotal = existingTotal + additionalAccountsNeeded;

    // Every term, once per start: a restart on 21/09 asked for 800 accounts where every earlier one,
    // with the same settings, had asked for 200, and created 12,600 characters nobody needed.
    LOG_INFO("playerbots", "Bot accounts: max bots {} (periodic {} x{}), {} characters per account -> {} RNDbot "
             "accounts needed; existing RNDbot {}, AddClass {} (needed {}), unassigned {} -> total {}",
             sPlayerbotAIConfig.maxRandomBots, sPlayerbotAIConfig.enablePeriodicOnlineOffline,
             sPlayerbotAIConfig.periodicOnlineOfflineRatio, divisor, neededRndBotAccounts, existingRndBotAccounts,
             existingAddClassAccounts, neededAddClassAccounts, existingUnassignedAccounts, calculatedTotal);

    // Manually set randomBotAccountCount meets the requirements
    if (sPlayerbotAIConfig.randomBotAccountCount >= calculatedTotal)
        return sPlayerbotAIConfig.randomBotAccountCount;
    // Manually set randomBotAccountCount doesn't meet the requirements. Using calculated value
    if (sPlayerbotAIConfig.randomBotAccountCount > 0)
        LOG_WARN("playerbots", "RandomBotAccountCount ({}) is lower than the required calculated value ({}). Using the calculated value instead.",
            sPlayerbotAIConfig.randomBotAccountCount, calculatedTotal);

    return calculatedTotal;
}

uint32 RandomPlayerbotFactory::CalculateAvailableCharsPerAccount()
{
    // Death Knight availability according to their login eligibility, and if WotLK is enabled at all.
    bool noDK = sPlayerbotAIConfig.disableDeathKnightLogin || sWorld->getIntConfig(CONFIG_EXPANSION) != EXPANSION_WRATH_OF_THE_LICH_KING;

    uint32 availableChars = noDK ? 9 : 10;

    uint32 hordeRatio = sPlayerbotAIConfig.randomBotHordeRatio;
    uint32 allianceRatio = sPlayerbotAIConfig.randomBotAllianceRatio;

    // horde : alliance = 50 : 50 -> 0%
    // horde : alliance = 0 : 50 -> 50%
    // horde : alliance = 10 : 50 -> 40%
    float unavailableRatio = static_cast<float>((std::max(hordeRatio, allianceRatio) - std::min(hordeRatio, allianceRatio))) /
        (std::max(hordeRatio, allianceRatio) * 2);

    // Conservative floor to ensure enough characters (may result in more accounts than needed).
    if (unavailableRatio != 0)
        availableChars = availableChars - availableChars * unavailableRatio;

    return availableChars;
}

void RandomPlayerbotFactory::CreateRandomBots()
{
    /* multi-thread here is meaningless? since the async db operations */

    if (sPlayerbotAIConfig.deleteRandomBotAccounts)
    {
        std::vector<uint32> botAccounts;
        std::vector<uint32> botFriends;

        // Calculates the total number of required accounts.
        uint32 totalAccountCount = CalculateTotalAccountCount();

        for (uint32 accountNumber = 0; accountNumber < totalAccountCount; ++accountNumber)
        {
            std::ostringstream out;
            out << sPlayerbotAIConfig.randomBotAccountPrefix << accountNumber;
            std::string const accountName = out.str();

            if (uint32 accountId = AccountMgr::GetId(accountName))
                botAccounts.push_back(accountId);
        }

        LOG_INFO("playerbots", "Deleting all random bot characters and accounts...");

        // First execute all the cleanup SQL commands
        // Clear playerbots_random_bots and playerbots_account_type
        PlayerbotsDatabase.Execute("DELETE FROM playerbots_random_bots");
        PlayerbotsDatabase.Execute("DELETE FROM playerbots_account_type");

        // Get the database names dynamically
        std::string loginDBName = LoginDatabase.GetConnectionInfo()->database;
        std::string characterDBName = CharacterDatabase.GetConnectionInfo()->database;

        // The arena teams led by a bot with a player in them go to that player: without their captain, the core disbands
        // them at the next start.
        std::string const botAccountIds = "(SELECT id FROM " + loginDBName + ".account WHERE username LIKE '{}%%')";
        CharacterDatabase.DirectExecute(
            "UPDATE arena_team t JOIN characters k ON k.guid = t.captainGuid JOIN (SELECT m.arenaTeamId, MIN(m.guid) AS guid "
            "FROM arena_team_member m JOIN characters c ON c.guid = m.guid WHERE c.account NOT IN " + botAccountIds +
            " GROUP BY m.arenaTeamId) p ON p.arenaTeamId = t.arenaTeamId SET t.captainGuid = p.guid WHERE k.account IN " +
            botAccountIds,
            sPlayerbotAIConfig.randomBotAccountPrefix, sPlayerbotAIConfig.randomBotAccountPrefix);

        // Delete all characters from bot accounts
        CharacterDatabase.Execute("DELETE FROM characters WHERE account IN (SELECT id FROM " + loginDBName + ".account WHERE username LIKE '{}%%')",
            sPlayerbotAIConfig.randomBotAccountPrefix.c_str());

        // Wait for the characters to be deleted before proceeding to dependent deletes
        while (CharacterDatabase.QueueSize())
        {
            std::this_thread::sleep_for(1s);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));    // Extra 100ms fixed delay for safety.

        // Clean up orphaned entries in playerbots_guild_tasks
        PlayerbotsDatabase.Execute("DELETE FROM playerbots_guild_tasks WHERE owner NOT IN (SELECT guid FROM " + characterDBName + ".characters)");

        // Clean up orphaned entries in playerbots_db_store
        PlayerbotsDatabase.Execute("DELETE FROM playerbots_db_store WHERE guid NOT IN (SELECT guid FROM " + characterDBName + ".characters WHERE account IN (SELECT id FROM " + loginDBName + ".account WHERE username NOT LIKE '{}%%'))",
            sPlayerbotAIConfig.randomBotAccountPrefix.c_str());

        // Clean up orphaned records in character-related tables
        CharacterDatabase.Execute("DELETE FROM arena_team_member WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM arena_team WHERE arenaTeamId NOT IN (SELECT arenaTeamId FROM arena_team_member)");
        CharacterDatabase.Execute("DELETE FROM character_account_data WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_achievement WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_achievement_progress WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_action WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_arena_stats WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_aura WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_entry_point WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_glyphs WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_homebind WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_inventory WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM item_instance WHERE owner_guid NOT IN (SELECT guid FROM characters) AND owner_guid > 0");

        // Clean up pet data
        CharacterDatabase.Execute("DELETE FROM character_pet WHERE owner NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM pet_aura WHERE guid NOT IN (SELECT id FROM character_pet)");
        CharacterDatabase.Execute("DELETE FROM pet_spell WHERE guid NOT IN (SELECT id FROM character_pet)");
        CharacterDatabase.Execute("DELETE FROM pet_spell_cooldown WHERE guid NOT IN (SELECT id FROM character_pet)");

        // Clean up character data
        CharacterDatabase.Execute("DELETE FROM character_queststatus WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_queststatus_rewarded WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_reputation WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_skills WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_social WHERE friend NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_spell WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_spell_cooldown WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM character_talent WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM corpse WHERE guid NOT IN (SELECT guid FROM characters)");

        // Clean up group data
        CharacterDatabase.Execute("DELETE FROM `groups` WHERE leaderGuid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM group_member WHERE memberGuid NOT IN (SELECT guid FROM characters)");

        // Clean up mail
        CharacterDatabase.Execute("DELETE FROM mail WHERE receiver NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM mail_items WHERE receiver NOT IN (SELECT guid FROM characters)");

        // Clean up guild data. The bots leave their guilds first, then only a guild left without a member goes: one a
        // player joined stays, and when a bot led it the core gives it a new leader at the next start (Guild::Validate).
        CharacterDatabase.Execute("DELETE FROM guild_member WHERE guid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM guild WHERE guildid NOT IN (SELECT guildid FROM guild_member)");
        CharacterDatabase.Execute("DELETE FROM guild_member WHERE guildid NOT IN (SELECT guildid FROM guild)");
        for (char const* table : {"guild_rank", "guild_eventlog", "guild_bank_eventlog", "guild_bank_tab",
                                  "guild_bank_item", "guild_bank_right"})
            CharacterDatabase.Execute("DELETE FROM " + std::string(table) +
                                      " WHERE guildid NOT IN (SELECT guildid FROM guild)");

        // Clean up petition data
        CharacterDatabase.Execute("DELETE FROM petition WHERE ownerguid NOT IN (SELECT guid FROM characters)");
        CharacterDatabase.Execute("DELETE FROM petition_sign WHERE ownerguid NOT IN (SELECT guid FROM characters) OR playerguid NOT IN (SELECT guid FROM characters)");

        // New characters take the next guid after the highest remaining one, so fresh bots reuse the
        // deleted bots' guids and would inherit any row still keyed by them. Clean every other table
        // keyed by a character guid; CoA tables depend on the core build and installed modules, so a
        // table missing from this characters DB is skipped instead of failing the purge.
        std::unordered_set<std::string> characterTables;
        if (QueryResult tables = CharacterDatabase.Query(
                "SELECT table_name FROM information_schema.tables WHERE table_schema = DATABASE()"))
        {
            do
            {
                std::string name = tables->Fetch()[0].Get<std::string>();
                std::transform(name.begin(), name.end(), name.begin(), ::tolower);
                characterTables.insert(name);
            } while (tables->NextRow());
        }

        auto deleteOrphans = [&characterTables](char const* table, char const* condition)
        {
            if (!characterTables.count(table))
                return;
            CharacterDatabase.Execute("DELETE FROM `" + std::string(table) + "` WHERE " + condition);
        };

        static std::pair<char const*, char const*> const characterKeyedTables[] = {
            // Core tables the list above misses
            {"character_achievement_offline_updates", "guid"},
            {"character_banned", "guid"},
            {"character_battleground_random", "guid"},
            {"character_brew_of_the_month", "guid"},
            {"character_declinedname", "guid"},
            {"character_equipmentsets", "guid"},
            {"character_gifts", "guid"},
            {"character_instance", "guid"},
            {"character_pet_declinedname", "owner"},
            {"character_queststatus_daily", "guid"},
            {"character_queststatus_weekly", "guid"},
            {"character_queststatus_monthly", "guid"},
            {"character_queststatus_seasonal", "guid"},
            {"character_settings", "guid"},
            {"character_social", "guid"},
            {"character_stats", "guid"},
            {"guild_member_withdraw", "guid"},
            {"item_refund_instance", "player_guid"},
            {"recovery_item", "Guid"},
            // CoA core
            {"ascension_manastorm_bonus", "guid"},
            {"ascension_manastorm_cache", "guid"},
            {"ascension_manastorm_clear", "guid"},
            {"ascension_manastorm_loadout", "guid"},
            {"ascension_manastorm_xp", "guid"},
            {"coa_mystic_enchant", "guid"},
            {"coa_mystic_enchant_known", "guid"},
            {"coa_mystic_enchant_slot", "guid"},
            {"coa_lottery_entry", "guid"},
            // mod-ascension
            {"character_appearance", "guid"},
            {"character_appearance_outfit", "guid"},
            {"character_appearance_settings", "guid"},
            {"character_ascension_state", "guid"},
            // mod-coa-challenges
            {"coa_character_challenge", "guid"},
            {"coa_challenge_failure", "guid"},
            {"coa_challenge_failure_new", "guid"},
            {"coa_character_condition", "guid"},
            {"coa_character_objective", "guid"},
            {"coa_challenge_completion", "guid"},
            {"coa_custom_trial", "guid"},
            {"coa_custom_trial_entry", "guid"},
            {"coa_custom_trial_vote", "guid"},
            {"coa_custom_trial_active", "guid"},
            {"coa_custom_trial_completion", "guid"},
            {"coa_character_gamemode", "guid"},
            {"coa_character_gamemode_lives", "guid"},
            {"coa_character_survival", "guid"},
            {"coa_character_fatigue", "guid"},
            {"coa_character_looted_item", "guid"},
            // mod-coa-mythic-plus, mod-craftsmans-codex, mod-worldforged-pickups
            {"coa_mythic_weekly", "guid"},
            {"coa_mythic_best", "guid"},
            {"mod_craftsmans_codex", "guid"},
            {"character_worldforged_loot", "guid"},
        };
        for (auto const& [table, column] : characterKeyedTables)
            deleteOrphans(table, (std::string("`") + column + "` NOT IN (SELECT guid FROM characters)").c_str());

        // Personal bank: owner_kind 0 is a character, 1 is the account-wide bank (kept)
        for (char const* table : {"mod_ascension_bank_item", "mod_ascension_bank_tab", "mod_ascension_bank_money",
                                  "mod_ascension_bank_log"})
            deleteOrphans(table, "owner_kind = 0 AND owner_id NOT IN (SELECT guid FROM characters)");

        // Item-keyed rows must wait for the item_instance purge above, item guids are reused the same way
        while (CharacterDatabase.QueueSize())
        {
            std::this_thread::sleep_for(1s);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        deleteOrphans("character_item_scaling", "item_guid NOT IN (SELECT guid FROM item_instance)");
        deleteOrphans("coa_mc_fire_lord_cache_tier", "ItemGuid NOT IN (SELECT guid FROM item_instance)");

        // Finally, delete the bot accounts themselves
        LOG_INFO("playerbots", "Deleting random bot accounts...");
        QueryResult results = LoginDatabase.Query("SELECT id FROM account WHERE username LIKE '{}%%'",
                                             sPlayerbotAIConfig.randomBotAccountPrefix.c_str());
        int32 deletion_count = 0;
        if (results)
        {
            do
            {
                Field* fields = results->Fetch();
                uint32 accId = fields[0].Get<uint32>();
                LOG_DEBUG("playerbots", "Deleting account accID: {}({})...", accId, ++deletion_count);
                AccountMgr::DeleteAccount(accId);
            } while (results->NextRow());
        }

        uint32 timer = getMSTime();

        // After ALL deletions, make sure data is commited to DB
        LoginDatabase.Execute("COMMIT");
        CharacterDatabase.Execute("COMMIT");
        PlayerbotsDatabase.Execute("COMMIT");

        // Wait for all pending database operations to complete
        while (LoginDatabase.QueueSize() || CharacterDatabase.QueueSize() || PlayerbotsDatabase.QueueSize())
        {
            std::this_thread::sleep_for(1s);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));    // Extra 100ms fixed delay for safety.

        // Flush tables to ensure all data in memory are written to disk
        LoginDatabase.Execute("FLUSH TABLES");
        CharacterDatabase.Execute("FLUSH TABLES");
        PlayerbotsDatabase.Execute("FLUSH TABLES");

        LOG_INFO("playerbots", ">> Random bot accounts and data deleted in {} ms", GetMSTimeDiffToNow(timer));
        LOG_INFO("playerbots", "Please reset the AiPlayerbot.DeleteRandomBotAccounts to 0 and restart the server...");
        World::StopNow(SHUTDOWN_EXIT_CODE);
        return;
    }

    LOG_INFO("playerbots", "Creating random bot accounts...");
    std::unordered_map<NameRaceAndGender, std::vector<std::string>> nameCache;
    std::vector<std::future<void>> account_creations;
    int account_creation = 0;

    // Calculates the total number of required accounts.
    uint32 totalAccountCount = CalculateTotalAccountCount();
    uint32 timer = getMSTime();

    for (uint32 accountNumber = 0; accountNumber < totalAccountCount; ++accountNumber)
    {
        std::ostringstream out;
        out << sPlayerbotAIConfig.randomBotAccountPrefix << accountNumber;
        std::string const accountName = out.str();

        LoginDatabasePreparedStatement* stmt = LoginDatabase.GetPreparedStatement(LOGIN_GET_ACCOUNT_ID_BY_USERNAME);
        stmt->SetData(0, accountName);
        PreparedQueryResult result = LoginDatabase.Query(stmt);
        if (result)
        {
            continue;
        }
        account_creation++;
        std::string password = "";
        if (sPlayerbotAIConfig.randomBotRandomPassword)
        {
            for (int i = 0; i < 10; i++)
            {
                password += (char)urand('!', 'z');
            }
        }
        else
            password = accountName;

        sAccountMgr->CreateAccount(accountName, password);

        LOG_DEBUG("playerbots", "Account {} created for random bots", accountName.c_str());
    }
    if (account_creation)
    {
        LOG_INFO("playerbots", "Waiting for {} accounts loading into database ({} queries)...", account_creation, LoginDatabase.QueueSize());
        /* wait for async accounts create to make character create correctly */

        while (LoginDatabase.QueueSize())
        {
            std::this_thread::sleep_for(1s);
        }
        LOG_INFO("playerbots", ">> {} Accounts loaded into database in {} ms", account_creation, GetMSTimeDiffToNow(timer));
    }

    LOG_INFO("playerbots", "Creating random bot characters...");
    uint32 totalRandomBotChars = 0;
    std::vector<std::pair<Player*, uint32>> playerBots;
    std::vector<WorldSession*> sessionBots;
    int bot_creation = 0;
    timer = getMSTime();
    bool nameCached = false;
    for (uint32 accountNumber = 0; accountNumber < totalAccountCount; ++accountNumber)
    {
        std::ostringstream out;
        out << sPlayerbotAIConfig.randomBotAccountPrefix << accountNumber;
        std::string const accountName = out.str();

        LoginDatabasePreparedStatement* stmt = LoginDatabase.GetPreparedStatement(LOGIN_GET_ACCOUNT_ID_BY_USERNAME);
        stmt->SetData(0, accountName);
        PreparedQueryResult result = LoginDatabase.Query(stmt);
        if (!result)
            continue;

        Field* fields = result->Fetch();
        uint32 accountId = fields[0].Get<uint32>();

        // Run again by a reload, with the map threads reading the set: the ids it already holds are not written again.
        if (!sPlayerbotAIConfig.randomBotAccountSet.contains(accountId))
        {
            sPlayerbotAIConfig.randomBotAccounts.push_back(accountId);
            sPlayerbotAIConfig.randomBotAccountSet.insert(accountId);
        }

        uint32 count = AccountMgr::GetCharactersCount(accountId);
        if (count >= 10)
        {
            continue;
        }

        if (!nameCached)
        {
            nameCached = true;
            LOG_INFO("playerbots", "Creating cache for names per gender and race...");
            std::unordered_set<std::string> const gone = CoaWorld::GoneNames();
            QueryResult result = CharacterDatabase.Query("SELECT name, gender FROM playerbots_names");
            if (!result)
            {
                LOG_ERROR("playerbots", "No more unused names left");
                return;
            }
            do
            {
                Field* fields = result->Fetch();
                std::string name = fields[0].Get<std::string>();
                NameRaceAndGender raceAndGender = static_cast<NameRaceAndGender>(fields[1].Get<uint8>());
                if (!gone.contains(name) && sObjectMgr->CheckPlayerName(name) == CHAR_NAME_SUCCESS)
                {
                    CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_CHECK_NAME);
                    stmt->SetData(0, name);

                    if (PreparedQueryResult result = CharacterDatabase.Query(stmt))
                        continue;

                    nameCache[raceAndGender].push_back(name);
                }

            } while (result->NextRow());
        }

        LOG_DEBUG("playerbots", "Creating random bot characters for account: [{}/{}]", accountNumber + 1, totalAccountCount);
        RandomPlayerbotFactory factory;

        WorldSession* session = new WorldSession(accountId, "", 0x0, nullptr, SEC_PLAYER, EXPANSION_WRATH_OF_THE_LICH_KING,
                                                time_t(0), LOCALE_enUS, 0, false, false, 0, true);
        sessionBots.push_back(session);

        // A Wildcard realm plays Heroes only, as Darkmoon - Season 10 did: every character slot of the
        // account gets one, where elsewhere each class gets a slot.
        bool const wildcard = IsWildcardRealm();
        // A Warcraft Reborn realm plays the original classes, the Hero excepted, and none of the CoA ones.
        bool const reborn = !wildcard && IsRebornRealm();
        std::vector<uint8> classes;
        if (wildcard)
            classes.assign(count < 10 ? 10 - count : 0, CLASS_HERO);
        else if (reborn)
        {
            for (uint8 cls = CLASS_WARRIOR; cls <= CLASS_DRUID; ++cls)
                if (IsRebornClass(cls))
                    classes.push_back(cls);
            classes.resize(std::min<std::size_t>(classes.size(), count < 10 ? 10 - count : 0));
        }
        else
            for (uint8 cls = CLASS_WARRIOR; cls < MAX_CLASSES - count; ++cls)
                classes.push_back(cls);

        for (uint8 cls : classes)
        {
            // skip nonexistent classes
            if (!((1 << (cls - 1)) & CLASSMASK_ALL_PLAYABLE) || !sChrClassesStore.LookupEntry(cls))
                continue;

            // skip disabled with config classes
            if (cls <= 32 && ((1u << (cls - 1)) & sWorld->getIntConfig(CONFIG_CHARACTER_CREATING_DISABLED_CLASSMASK)))
                continue;

            // Conquest of Azeroth gives its players twenty-one classes of its own and hides the nine
            // WotLK ones from character creation. The core only enforces that when the realm sets
            // CharacterCreating.Disabled.ClassMask, which ships at 0, so without this a realm built
            // from source fills its starting valleys with Warriors and Mages no player can roll.
            if (!wildcard && !reborn && sPlayerbotAIConfig.coaClassesOnly && !IsAscensionClass(cls))
                continue;

            Player* playerBot = factory.CreateRandomBot(session, cls, nameCache);
            if (!playerBot)
            {
                LOG_ERROR("playerbots", "Fail to create character for account {}", accountId);
                continue;
            }

            playerBot->SaveToDB(true, false);
            sCharacterCache->AddCharacterCacheEntry(playerBot->GetGUID(), accountId, playerBot->GetName(),
                                                    playerBot->getGender(), playerBot->getRace(),
                                                    playerBot->getClass(), playerBot->GetLevel());
            playerBot->CleanupsBeforeDelete();
            delete playerBot;
            bot_creation++;
        }
    }

    if (bot_creation)
    {
        LOG_INFO("playerbots", "Waiting for {} characters loading into database ({} queries)...", bot_creation, CharacterDatabase.QueueSize());
        /* wait for characters load into database, or characters will fail to loggin */
        while (CharacterDatabase.QueueSize())
        {
            std::this_thread::sleep_for(1s);
        }
        LOG_INFO("playerbots", ">> {} Characters loaded into database in {} ms", bot_creation, GetMSTimeDiffToNow(timer));
    }

    for (WorldSession* session : sessionBots)
        delete session;

    for (uint32 accountId : sPlayerbotAIConfig.randomBotAccounts)
    {
        totalRandomBotChars += AccountMgr::GetCharactersCount(accountId);
    }

    LOG_INFO("server.loading", ">> {} random bot accounts with {} characters available",
            sPlayerbotAIConfig.randomBotAccounts.size(), totalRandomBotChars);
}

std::vector<uint8> RandomPlayerbotFactory::CoaBirthClasses()
{
    if (IsWildcardRealm())
        return { CLASS_HERO };
    bool const reborn = IsRebornRealm();
    std::vector<uint8> classes;
    for (uint8 cls = CLASS_WARRIOR; cls < MAX_CLASSES; ++cls)
    {
        if (cls == CLASS_DEATH_KNIGHT || !((1 << (cls - 1)) & CLASSMASK_ALL_PLAYABLE) || !sChrClassesStore.LookupEntry(cls))
            continue;
        if (cls <= 32 && ((1u << (cls - 1)) & sWorld->getIntConfig(CONFIG_CHARACTER_CREATING_DISABLED_CLASSMASK)))
            continue;
        if (reborn ? !IsRebornClass(cls) : (sPlayerbotAIConfig.coaClassesOnly && !IsAscensionClass(cls)))
            continue;
        classes.push_back(cls);
    }
    return classes;
}

uint32 RandomPlayerbotFactory::CoaCreateCharacter(
    uint32 accountId, uint8 cls, std::unordered_map<NameRaceAndGender, std::vector<std::string>>& names)
{
    std::unique_ptr<WorldSession> session = std::make_unique<WorldSession>(
        accountId, "", 0x0, nullptr, SEC_PLAYER, EXPANSION_WRATH_OF_THE_LICH_KING, time_t(0), LOCALE_enUS, 0, false,
        false, 0, true);
    RandomPlayerbotFactory factory;
    Player* bot = factory.CreateRandomBot(session.get(), cls, names);
    if (!bot)
        return 0;
    uint32 const guid = bot->GetGUID().GetCounter();
    bot->SaveToDB(true, false);
    sCharacterCache->AddCharacterCacheEntry(bot->GetGUID(), accountId, bot->GetName(), bot->getGender(), bot->getRace(),
                                            bot->getClass(), bot->GetLevel());
    bot->CleanupsBeforeDelete();
    delete bot;
    return guid;
}

std::string const RandomPlayerbotFactory::CreateRandomGuildName()
{
    std::string guildName = "";

    QueryResult result = CharacterDatabase.Query("SELECT MAX(name_id) FROM playerbots_guild_names");
    if (!result)
    {
        LOG_ERROR("playerbots", "No more names left for random guilds");
        return guildName;
    }

    Field* fields = result->Fetch();
    uint32 maxId = fields[0].Get<uint32>();

    uint32 id = urand(0, maxId);
    result = CharacterDatabase.Query(
        "SELECT n.name FROM playerbots_guild_names n "
        "LEFT OUTER JOIN guild e ON e.name = n.name WHERE e.guildid IS NULL AND n.name_id >= {} LIMIT 1",
        id);
    if (!result)
    {
        LOG_ERROR("playerbots", "No more names left for random guilds");
        return guildName;
    }

    fields = result->Fetch();
    guildName = fields[0].Get<std::string>();

    return guildName;
}

bool RandomPlayerbotFactory::IsBotArenaTeam(ArenaTeam const* team)
{
    if (!team)
        return false;

    ObjectGuid captainGuid = team->GetCaptain();
    if (!captainGuid || !captainGuid.IsPlayer())
        return false;

    uint32 accountId = sCharacterCache->GetCharacterAccountIdByGuid(captainGuid);
    return accountId && sPlayerbotAIConfig.IsInRandomAccountList(accountId);
}

void RandomPlayerbotFactory::LoadArenaTeamData()
{
    _configTargets = {
        {ARENA_TYPE_2v2, sPlayerbotAIConfig.randomBotArenaTeam2v2Count},
        {ARENA_TYPE_3v3, sPlayerbotAIConfig.randomBotArenaTeam3v3Count},
        {ARENA_TYPE_5v5, sPlayerbotAIConfig.randomBotArenaTeam5v5Count},
    };

    _botArenaTeamRegistry.clear();

    for (auto const& [id, team] : sArenaTeamMgr->GetArenaTeams())
    {
        if (!IsBotArenaTeam(team))
            continue;

        CharacterCacheEntry const* entry = sCharacterCache->GetCharacterCacheByGuid(team->GetCaptain());
        if (!entry)
            continue;

        ArenaType type = static_cast<ArenaType>(team->GetType());
        // The personal team of the rated solo queue ("<name> 2v2", the core's) is no team to fill, nor one of the count.
        if (_configTargets[type] && IsPersonalArenaTeam(team, entry->Name))
            continue;
        _botArenaTeamRegistry[type].push_back(id);
    }

    // A bracket set to 0 has no bot teams: those left from an earlier setting are disbanded (CoA has no 5v5,
    // and the 1v1 solo queue takes the 5v5 team slot).
    for (auto const& [type, target] : _configTargets)
    {
        if (target > 0 || _botArenaTeamRegistry[type].empty())
            continue;
        uint32 disbanded = 0;
        for (uint32 teamId : _botArenaTeamRegistry[type])
            disbanded += DisbandBotArenaTeam(sArenaTeamMgr->GetArenaTeamById(teamId));
        LOG_INFO("server.loading", "Disbanded {} random bot {}v{} arena teams (count set to 0), {} kept with a player in them",
                 disbanded, uint32(type), uint32(type), _botArenaTeamRegistry[type].size() - disbanded);
        _botArenaTeamRegistry[type].clear();
    }

    _availableArenaTeamNames.clear();

    QueryResult result = CharacterDatabase.Query(
        "SELECT n.name FROM playerbots_arena_team_names n "
        "LEFT OUTER JOIN arena_team e ON e.name = n.name "
        "WHERE e.arenateamid IS NULL");

    if (!result)
    {
        LOG_WARN("playerbots", "No arena team names left in playerbots_arena_team_names");
        return;
    }

    do
    {
        Field* fields = result->Fetch();
        _availableArenaTeamNames.push_back(fields[0].Get<std::string>());
    } while (result->NextRow());

    for (size_t i = _availableArenaTeamNames.size() - 1; i > 0; --i)
    {
        size_t j = urand(0, i);
        std::swap(_availableArenaTeamNames[i], _availableArenaTeamNames[j]);
    }

    LOG_INFO("playerbots", "Loaded {} available arena team names", _availableArenaTeamNames.size());
}

// CoA: random bots stop at level 60 there, so arena teams were never made (bots of level 70 and up only):
// the level asked is 70, or the random bots' highest level when it is lower.
uint32 RandomPlayerbotFactory::ArenaTeamMinLevel()
{
    return std::min<uint32>(70, sPlayerbotAIConfig.randomBotMaxLevel);
}

// The team of one the core makes for its rated solo queue ("<name> 1v1", 2v2 or 3v3): nobody else plays in it.
bool RandomPlayerbotFactory::IsPersonalArenaTeam(ArenaTeam* team, std::string const& captain)
{
    return team->GetMembersSize() == 1 && CoaArenaRules::IsSoloName(team->GetName(), captain);
}

// The team of a bot in that slot, 0 for none or for its own of the rated solo queue.
static uint32 ArenaTeamIn(Player* bot, uint8 slot)
{
    uint32 teamId = bot->GetArenaTeamId(slot);
    if (!teamId)
        teamId = sCharacterCache->GetCharacterArenaTeamIdByGuid(bot->GetGUID(), slot);
    ArenaTeam* team = teamId ? sArenaTeamMgr->GetArenaTeamById(teamId) : nullptr;
    return team && !RandomPlayerbotFactory::IsPersonalArenaTeam(team, bot->GetName()) ? teamId : 0;
}

bool RandomPlayerbotFactory::InArenaTeam(Player* bot)
{
    return CoaArenaRules::InTeam([bot](uint8 slot) { return ArenaTeamIn(bot, slot) != 0; });
}

// A player's friend in a team a bot leads: who joins it is theirs to say.
bool RandomPlayerbotFactory::HasPlayerMember(ArenaTeam* team)
{
    for (ArenaTeamMember const& member : team->GetMembers())
        if (!sPlayerbotAIConfig.IsInRandomAccountList(sCharacterCache->GetCharacterAccountIdByGuid(member.Guid)))
            return true;
    return false;
}

bool RandomPlayerbotFactory::GroupedWithPlayer(Player* bot)
{
    Group* group = bot ? bot->GetGroup() : nullptr;
    if (group)
        for (Group::MemberSlot const& slot : group->GetMemberSlots())
            if (!sPlayerbotAIConfig.IsInRandomAccountList(sCharacterCache->GetCharacterAccountIdByGuid(slot.guid)))
                return true;
    return false;
}

// The only way a team of bots is disbanded: never one with a player in it, whatever the counts and
// DeleteRandomBotArenaTeams say. A player lost the team, and its rating, at a restart.
bool RandomPlayerbotFactory::DisbandBotArenaTeam(ArenaTeam* team)
{
    if (!team || HasPlayerMember(team))
        return false;
    team->Disband(nullptr);
    return true;
}

// The core gives the team of a deleted captain to nobody and disbands it at the next start.
void RandomPlayerbotFactory::PassArenaTeams(ObjectGuid deleted)
{
    for (auto const& [id, team] : sArenaTeamMgr->GetArenaTeams())
    {
        if (team->GetCaptain() != deleted)
            continue;
        for (ArenaTeamMember const& member : team->GetMembers())
            if (member.Guid != deleted &&
                !sPlayerbotAIConfig.IsInRandomAccountList(sCharacterCache->GetCharacterAccountIdByGuid(member.Guid)))
            {
                team->SetCaptain(member.Guid);
                break;
            }
    }
}

// The side of a team: its captain's.
static TeamId SideOf(ArenaTeam* team)
{
    CharacterCacheEntry const* entry = sCharacterCache->GetCharacterCacheByGuid(team->GetCaptain());
    return entry ? Player::TeamIdForRace(entry->Race) : TEAM_NEUTRAL;
}

// The bots' teams as CoaArenaRules::PlanOf takes them, in the order of ARENA_FORMATS. teams: the same, for the caller.
static constexpr std::array<ArenaType, 3> ARENA_FORMATS{ARENA_TYPE_2v2, ARENA_TYPE_3v3, ARENA_TYPE_5v5};

std::vector<CoaArenaRules::Format> RandomPlayerbotFactory::ArenaFormats(std::array<std::vector<ArenaTeam*>, 3>& teams)
{
    std::vector<CoaArenaRules::Format> formats;
    for (std::size_t i = 0; i < ARENA_FORMATS.size(); ++i)
    {
        ArenaType const type = ARENA_FORMATS[i];
        CoaArenaRules::Format format;
        format.size = uint32(type);
        for (uint32 teamId : _botArenaTeamRegistry[type])
            if (ArenaTeam* team = sArenaTeamMgr->GetArenaTeamById(teamId))
            {
                teams[i].push_back(team);
                format.teams.push_back({uint32(team->GetMembersSize()), uint32(SideOf(team)), HasPlayerMember(team)});
            }
        auto const target = _sideTargets.find(type);
        format.bySide = target != _sideTargets.end();
        if (format.bySide)
            format.perSide = target->second;
        else
            format.both = ArenaTeamTarget(type);
        formats.push_back(std::move(format));
    }
    return formats;
}

uint32 RandomPlayerbotFactory::MissingArenaSeats(TeamId side)
{
    std::array<std::vector<ArenaTeam*>, 3> teams;
    std::vector<CoaArenaRules::Format> const formats = ArenaFormats(teams);
    uint32 missing = 0;
    for (std::size_t i = 0; i < formats.size(); ++i)
    {
        CoaArenaRules::Plan const plan = CoaArenaRules::PlanOf(formats, i, uint32(side), _sideSeats);
        for (std::size_t team : plan.fill)
            missing += formats[i].size - formats[i].teams[team].members;
        missing += plan.make * formats[i].size;
    }
    return missing;
}

uint32 RandomPlayerbotFactory::ArenaTeamTarget(ArenaType type)
{
    auto const set = _teamTargets.find(type);
    if (set != _teamTargets.end())
        return set->second;
    return _configTargets[type] == CoaArenaRules::TEAMS_BY_SHARE ? CoaArenaRules::TEAMS_BEFORE : _configTargets[type];
}

uint32 RandomPlayerbotFactory::ArenaTeamShare(ArenaType type)
{
    auto const share = _teamShares.find(type);
    return share != _teamShares.end() ? share->second : ArenaTeamTarget(type);
}

// The teams of that type still to make for bots of that side.
uint32 RandomPlayerbotFactory::NewArenaTeams(ArenaType type, TeamId side)
{
    std::array<std::vector<ArenaTeam*>, 3> teams;
    std::vector<CoaArenaRules::Format> const formats = ArenaFormats(teams);
    std::size_t const which = std::find(ARENA_FORMATS.begin(), ARENA_FORMATS.end(), type) - ARENA_FORMATS.begin();
    return which < formats.size() ? CoaArenaRules::PlanOf(formats, which, uint32(side), _sideSeats).make : 0;
}

bool RandomPlayerbotFactory::KeptForArena(Player* bot)
{
    std::array<uint32, CoaArenaRules::TEAM_SLOTS> teams{};
    for (uint8 slot = 0; slot < CoaArenaRules::TEAM_SLOTS; ++slot)
        teams[slot] = ArenaTeamIn(bot, slot);
    std::lock_guard<std::mutex> guard(_idleTeamsLock);
    return CoaArenaRules::Kept(teams, [](uint32 teamId) { return _idleTeams.contains(teamId); });
}

void RandomPlayerbotFactory::SetArenaTeamTargets(CoaArenaRules::Teams const& there, CoaArenaRules::Teams const& playing,
                                                 bool ours2v2, bool ours3v3, std::array<uint32, 2> const& bots)
{
    // Those disbanded since.
    for (auto& [type, ids] : _botArenaTeamRegistry)
        std::erase_if(ids, [](uint32 teamId) { return !sArenaTeamMgr->GetArenaTeamById(teamId); });

    std::array<std::vector<ArenaTeam*>, 3> teams;
    std::vector<CoaArenaRules::Format> formats = ArenaFormats(teams);
    CoaArenaRules::SetTargets(formats[0], formats[1], there.two, there.three, ours2v2, ours3v3, bots);
    _sideSeats = {bots[0] / 2, bots[1] / 2};
    _sideTargets.clear();
    for (std::size_t i : {0u, 1u})
    {
        CoaArenaRules::Format const& format = formats[i];
        if (format.bySide)
            _sideTargets[ARENA_FORMATS[i]] = format.perSide;
        uint32 const target = format.bySide ? format.perSide[0] + format.perSide[1] : format.both;
        _teamTargets[ARENA_FORMATS[i]] = target;
        _teamShares[ARENA_FORMATS[i]] = std::min(target, i ? playing.three : playing.two);
    }
    std::unordered_map<uint32, uint32> away;
    for (ArenaType type : ARENA_FORMATS)
        for (ArenaTeam* team : ArenaTeamsToPlay(type))
        {
            uint32 online = 0;
            for (ArenaTeamMember const& member : team->GetMembers())
                online += ObjectAccessor::FindConnectedPlayer(member.Guid) != nullptr;
            if (online < uint32(type))
                away[team->GetId()] = _awayPasses[team->GetId()] + 1;
        }
    _awayPasses = std::move(away);
    for (ArenaType type : ARENA_FORMATS)
    {
        std::vector<ArenaTeam*> const whole = WholeArenaTeams(type);
        std::unordered_set<uint32>& plays = _playingTeams[type];
        plays.clear();
        for (std::size_t i = 0; i < whole.size() && i < ArenaTeamShare(type); ++i)
            plays.insert(whole[i]->GetId());
    }

    // The teams that no longer fill up, and once those that play are all there, every other one: their members are free
    // for the rest (KeptForArena).
    std::unordered_set<uint32> idle;
    for (std::size_t i = 0; i < formats.size(); ++i)
        for (std::size_t team : CoaArenaRules::Idle(formats, i, _sideSeats))
            idle.insert(teams[i][team]->GetId());
    for (std::size_t i = 0; i < formats.size(); ++i)
        if (std::unordered_set<uint32> const& plays = _playingTeams[ARENA_FORMATS[i]];
            plays.size() >= ArenaTeamShare(ARENA_FORMATS[i]))
            for (std::size_t team = 0; team < teams[i].size(); ++team)
                if (!formats[i].teams[team].withPlayer && !plays.contains(teams[i][team]->GetId()))
                    idle.insert(teams[i][team]->GetId());
    std::lock_guard<std::mutex> guard(_idleTeamsLock);
    _idleTeams = std::move(idle);
}

void RandomPlayerbotFactory::AssignBotToArenaTeam(Player* bot, bool drawn)
{
    // RandomPlayerbotMgr::KeepArenaTeamsOnline draws them each minute, in its order; a login no longer comes first.
    if (!drawn && sPlayerbotAIConfig.randomBotJoinBG)
        return;

    if (!sPlayerbotAIConfig.IsInRandomAccountList(bot->GetSession()->GetAccountId()))
        return;

    if (sPlayerbotAIConfig.deleteRandomBotArenaTeams)
        return;

    if (bot->GetLevel() < ArenaTeamMinLevel())
        return;

    if (InArenaTeam(bot))
        return;

    PlayerbotWorldThreadProcessor::instance().QueueOperation(
        std::make_unique<ArenaTeamAssignOperation>(bot->GetGUID()));
}

void RandomPlayerbotFactory::AssignBotToArenaTeamInternal(Player* bot)
{
    // Check if bot has team, only one per bot to avoid queue conflicts
    if (InArenaTeam(bot))
        return;

    TeamId const botTeam = bot->GetTeamId();

    // Randomize type order so no single type starves the others
    std::array<ArenaType, 3> order{ARENA_TYPE_2v2, ARENA_TYPE_3v3, ARENA_TYPE_5v5};
    for (size_t i = order.size() - 1; i > 0; --i)
        std::swap(order[i], order[urand(0, i)]);

    std::vector<ArenaTeam*> candidates;
    for (ArenaType type : order)
        CollectJoinableBotArenaTeams(type, botTeam, candidates);

    for (size_t i = candidates.size(); i > 0; --i)
    {
        size_t const index = urand(0, i - 1);
        ArenaTeam* team = candidates[index];
        candidates[index] = candidates[i - 1];

        if (!team->AddMember(bot->GetGUID()))
        {
            LOG_DEBUG("playerbots", "Failed to add bot {} to arena team '{}', trying next candidate",
                      bot->GetName(), team->GetName());
            continue;
        }

        if (team->GetMembersSize() >= static_cast<uint32>(team->GetType()))
        {
            uint32 teamRating = team->GetRating();
            team->SetRatingForAll(teamRating);

            // Keep MMR synchronized with team rating so matchmaking reflects artificial bot strength
            // (1000-2000 range) instead of the global CONFIG_ARENA_START_MATCHMAKER_RATING default.
            for (auto& member : team->GetMembers())
            {
                member.MatchMakerRating = member.PersonalRating;
                member.MaxMMR = std::max(member.MaxMMR, member.PersonalRating);
            }
            team->SaveToDB(true);
        }
        return;
    }

    // No joinable team available, create one if under target count
    for (ArenaType type : order)
    {
        // Its solo team may hold that slot.
        if (NewArenaTeams(type, botTeam) &&
            !sCharacterCache->GetCharacterArenaTeamIdByGuid(bot->GetGUID(), ArenaTeam::GetSlotByType(type)))
        {
            CreateBotArenaTeam(bot, type);
            return;
        }
    }
}

void RandomPlayerbotFactory::CreateBotArenaTeam(Player* bot, ArenaType type)
{
    std::string teamName = CreateRandomArenaTeamName();
    if (teamName.empty())
        return;

    ArenaTeam* arenateam = new ArenaTeam();
    if (!arenateam->Create(bot->GetGUID(), type, teamName, 0, 0, 0, 0, 0))
    {
        LOG_ERROR("playerbots", "Error creating arena team {}", teamName);
        delete arenateam;
        _availableArenaTeamNames.push_back(std::move(teamName));
        return;
    }

    arenateam->SetRatingForAll(
        urand(sPlayerbotAIConfig.randomBotArenaTeamMinRating, sPlayerbotAIConfig.randomBotArenaTeamMaxRating));

    uint32 backgroundColor = urand(0xFF000000, 0xFFFFFFFF);
    uint32 emblemStyle = urand(0, 101);
    uint32 emblemColor = urand(0xFF000000, 0xFFFFFFFF);
    uint32 borderStyle = urand(0, 5);
    uint32 borderColor = urand(0xFF000000, 0xFFFFFFFF);
    arenateam->SetEmblem(backgroundColor, emblemStyle, emblemColor, borderStyle, borderColor);

    arenateam->SaveToDB();
    sArenaTeamMgr->AddArenaTeam(arenateam);
    _botArenaTeamRegistry[type].push_back(arenateam->GetId());

    LOG_DEBUG("playerbots", "Created {}v{} arena team '{}' with captain {}",
              type, type, teamName, bot->GetName());
}

uint32 RandomPlayerbotFactory::GetBotArenaTeamCount(ArenaType type)
{
    auto it = _botArenaTeamRegistry.find(type);
    return it != _botArenaTeamRegistry.end() ? static_cast<uint32>(it->second.size()) : 0;
}

// The full teams of bots, those to play first (CoaArenaRules::Order).
std::vector<ArenaTeam*> RandomPlayerbotFactory::WholeArenaTeams(ArenaType type)
{
    std::vector<ArenaTeam*> teams;
    std::vector<CoaArenaRules::Whole> whole;
    std::unordered_set<uint32> const& plays = _playingTeams[type];
    for (uint32 teamId : _botArenaTeamRegistry[type])
    {
        ArenaTeam* team = sArenaTeamMgr->GetArenaTeamById(teamId);
        if (!team || team->GetMembersSize() < uint32(type) || HasPlayerMember(team))
            continue;
        uint32 online = 0;
        for (ArenaTeamMember const& member : team->GetMembers())
            online += ObjectAccessor::FindConnectedPlayer(member.Guid) != nullptr;
        auto const away = _awayPasses.find(teamId);
        whole.push_back({online, plays.contains(teamId), away != _awayPasses.end() ? away->second : 0});
        teams.push_back(team);
    }
    std::vector<ArenaTeam*> ordered;
    for (std::size_t team : CoaArenaRules::Order(whole, uint32(type)))
        ordered.push_back(teams[team]);
    return ordered;
}

std::vector<ArenaTeam*> RandomPlayerbotFactory::ArenaTeamsToPlay(ArenaType type)
{
    std::vector<ArenaTeam*> teams = WholeArenaTeams(type);
    std::erase_if(teams, [&](ArenaTeam* team) { return !_playingTeams[type].contains(team->GetId()); });
    return teams;
}

std::vector<ArenaTeam*> RandomPlayerbotFactory::ArenaTeamsForPlayers(ArenaType type)
{
    std::vector<ArenaTeam*> teams = WholeArenaTeams(type);
    std::erase_if(teams, [&](ArenaTeam* team) { return _playingTeams[type].contains(team->GetId()); });
    return teams;
}

void RandomPlayerbotFactory::CollectJoinableBotArenaTeams(ArenaType type, TeamId faction, std::vector<ArenaTeam*>& out)
{
    std::array<std::vector<ArenaTeam*>, 3> teams;
    std::vector<CoaArenaRules::Format> const formats = ArenaFormats(teams);
    std::size_t const which = std::find(ARENA_FORMATS.begin(), ARENA_FORMATS.end(), type) - ARENA_FORMATS.begin();
    if (which < formats.size())
        for (std::size_t team : CoaArenaRules::PlanOf(formats, which, uint32(faction), _sideSeats).fill)
            out.push_back(teams[which][team]);
}

void RandomPlayerbotFactory::DeleteBotArenaTeams()
{
    LOG_INFO("playerbots", "Deleting random bot arena teams...");

    std::vector<uint32> teamsToDisband;
    for (auto const& [id, arenateam] : sArenaTeamMgr->GetArenaTeams())
    {
        if (IsBotArenaTeam(arenateam))
            teamsToDisband.push_back(id);
    }

    uint32 disbanded = 0;
    for (uint32 teamId : teamsToDisband)
        disbanded += DisbandBotArenaTeam(sArenaTeamMgr->GetArenaTeamById(teamId));

    _botArenaTeamRegistry.clear();
    _playingTeams.clear();
    LOG_INFO("server.loading", "Deleted {} random bot arena teams, {} kept with a player in them", disbanded,
             teamsToDisband.size() - disbanded);
}

std::string RandomPlayerbotFactory::CreateRandomArenaTeamName()
{
    if (_availableArenaTeamNames.empty())
    {
        LOG_ERROR("playerbots", "No more names left for random arena teams");
        return "";
    }

    std::string name = std::move(_availableArenaTeamNames.back());
    _availableArenaTeamNames.pop_back();
    return name;
}
