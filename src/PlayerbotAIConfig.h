/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_PLAYERBOTAICONFIG_H
#define PLAYERBOTS_PLAYERBOTAICONFIG_H

#include "DBCEnums.h"
#include "SharedDefines.h"
#include <algorithm>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <unordered_set>

enum class BotCheatMask : uint32
{
    none = 0,
    taxi = 1,
    gold = 2,
    health = 4,
    mana = 8,
    power = 16,
    raid = 32,
    food = 64,
    maxMask = 128
};

enum class HealingManaEfficiency : uint8
{
    VERY_LOW = 1,
    LOW = 2,
    MEDIUM = 4,
    HIGH = 8,
    VERY_HIGH = 16,
    SUPERIOR = 32
};

enum class ShowHideCosmetic : uint8
{
    ALWAYS_HIDE = 0,
    ALWAYS_SHOW = 1,
    RANDOMIZE = 2
};

enum class AutoPartyBuffMode : uint8
{
    DISABLED = 0,
    RAID_ONLY = 1,
    GROUP_OR_RAID = 2
};

enum NewRpgStatus : int
{
    //Initial Status
    RPG_IDLE = 0,
    RPG_GO_GRIND = 1,
    RPG_GO_CAMP = 2,
    // Exploring nearby
    RPG_WANDER_RANDOM = 3,
    RPG_WANDER_NPC = 4,
    // Do Quest (based on quest status)
    RPG_DO_QUEST = 5,
    // Travel

    RPG_TRAVEL_FLIGHT = 6,
    // Taking a break
    RPG_REST = 7,
    RPG_OUTDOOR_PVP = 8,
    // Spend a while in a capital of the bot's faction
    RPG_GO_CITY = 9,
    RPG_STATUS_END = 10
};

#define MAX_SPECNO 20

// One level range/bucket used by the random bot level brackets sub-feature (see RandomBotLevelMgr).
struct LevelBracketConfig
{
    uint8 lower = 1;
    uint8 upper = 80;
    uint8 pct = 0;
};

// AiPlayerbot.GuildBankDeposit.Items "boe": bind-on-equip gear the bot cannot wear (no item class is negative).
static constexpr int32 GUILD_DEPOSIT_BOE = -2;

class PlayerbotAIConfig
{
public:
    static PlayerbotAIConfig& instance()
    {
        static PlayerbotAIConfig instance;

        return instance;
    }

    bool Initialize();
    void LoadRandomBotLevelConfig();

    // Code sessions: each one loads its own settings, in a file of its own, called by Initialize().
    void LoadCoaLiveConfig();     // src/Ai/Coa/Social/CoaLiveConfig.cpp
    void LoadCoaWorldConfig();    // src/Ai/Coa/World/CoaWorldConfig.cpp
    void LoadCoaEconomyConfig();  // src/Ai/Coa/Economy/CoaEconomyConfig.cpp
    void LoadCoaCombatConfig();   // src/Ai/Coa/Combat/CoaCombatConfig.cpp

    bool IsInRandomAccountList(uint32 id);
    // "tradegoods,herb,7:9,5": item classes or class:subclass pairs, with a few names.
    void LoadGuildBankDepositItems(std::string const& value);
    bool IsInRandomQuestItemList(uint32 id);
    bool IsPvpProhibited(uint32 zoneId, uint32 areaId);
    bool IsInPvpProhibitedZone(uint32 id);
    bool IsInPvpProhibitedArea(uint32 id);

    bool enabled;
    bool disabledWithoutRealPlayer;
    bool EnableICCBuffs;
    bool allowAccountBots, allowGuildBots, allowTrustedAccountBots;
    bool randomBotGuildNearby, randomBotInvitePlayer, inviteChat;
    uint32 globalCoolDown, reactDelay, maxWaitForMove, disableMoveSplinePath, maxMovementSearchTime, expireActionTime,
        dispelAuraDuration, passiveDelay, repeatDelay, errorDelay, rpgDelay, sitDelay, returnDelay, lootDelay;
    bool dynamicReactDelay;
    float sightDistance, spellDistance, reactDistance, grindDistance, lootDistance, shootDistance, fleeDistance,
        tooCloseDistance, meleeDistance, followDistance, whisperDistance, contactDistance, aoeRadius, rpgDistance,
        targetPosRecalcDistance, farDistance, healDistance, aggroDistance;
    uint32 criticalHealth, lowHealth, mediumHealth, almostFullHealth;
    uint32 lowMana, mediumMana, highMana;
    bool autoSaveMana;
    uint32 saveManaThreshold;
    AutoPartyBuffMode autoGreaterBlessings;
    AutoPartyBuffMode autoPartyBuffs;
    bool tellWhenMissingBuffReagents;
    uint32 missingBuffReagentMessageCooldown;
    bool forceRebuffOnReadyCheck;
    uint32 forceRebuffMarginSecs;
    bool autoAvoidAoe;
    float maxAoeAvoidRadius;
    std::set<uint32> aoeAvoidSpellWhitelist;
    bool tellWhenAvoidAoe;
    bool regainLineOfSight;
    std::set<uint32> disallowedGameObjects;
    std::set<uint32> attunementQuests;
    std::set<uint32> unobtainableItems;

    uint32 openGoSpell;
    bool randomBotAutologin;
    bool botAutologin;
    std::string randomBotMapsAsString;
    float probTeleToBankers;
    bool enableWeightTeleToCityBankers;
    int weightTeleToStormwind;
    int weightTeleToIronforge;
    int weightTeleToDarnassus;
    int weightTeleToExodar;
    int weightTeleToOrgrimmar;
    int weightTeleToUndercity;
    int weightTeleToThunderBluff;
    int weightTeleToSilvermoonCity;
    int weightTeleToShattrathCity;
    int weightTeleToDalaran;
    std::vector<uint32> randomBotMaps;
    std::vector<uint32> randomBotQuestItems;
    std::vector<uint32> randomBotAccounts;
    std::unordered_set<uint32> randomBotAccountSet;  // the same ids, for IsInRandomAccountList
    std::vector<uint32> randomBotSpellIds;
    std::vector<uint32> randomBotQuestIds;
    uint32 randomBotTeleportDistance;
    float randomGearLoweringChance;
    int32 randomGearQualityLimit;
    int32 randomGearScoreLimit;
    bool preferClassArmorType;
    bool preferredSpecWeapons;
    float randomBotMinLevelChance, randomBotMaxLevelChance;
    float randomBotRpgChance;
    uint32 minRandomBots, maxRandomBots;
    uint32 randomBotUpdateInterval, randomBotCountChangeMinInterval, randomBotCountChangeMaxInterval;
    uint32 minRandomBotInWorldTime, maxRandomBotInWorldTime;
    uint32 minRandomBotRandomizeTime, maxRandomBotRandomizeTime;
    uint32 minRandomBotChangeStrategyTime, maxRandomBotChangeStrategyTime;
    uint32 minRandomBotReviveTime, maxRandomBotReviveTime;
    uint32 minRandomBotTeleportInterval, maxRandomBotTeleportInterval;
    // Whether the refresh at each random teleport empties the bags of the bots that are not self-found.
    bool refreshClearsInventory;
    uint32 permanentlyInWorldTime;
    uint32 minRandomBotPvpTime, maxRandomBotPvpTime;
    uint32 randomBotsPerInterval;
    uint32 randomBotPrintStatsInterval;
    uint32 minRandomBotsPriceChangeInterval, maxRandomBotsPriceChangeInterval;
    uint32 disabledWithoutRealPlayerLoginDelay, disabledWithoutRealPlayerLogoutDelay;
    uint32 randomBotSaveInterval;
    bool randomBotJoinLfg;

    // Professions
    bool enableFishingWithMaster;
    uint32 classMatchingProfessionChance;
    float fishingDistanceFromMaster, fishingDistance, endFishingWithMaster;

    // chat
    bool randomBotTalk;
    bool randomBotEmote;
    bool randomBotSuggestDungeons;
    bool enableBroadcasts;
    bool enableGreet;
    bool randomBotSayWithoutMaster;
    bool botsWhisperPublic;
    uint32 publicReplyChance;

    uint32 broadcastChanceMaxValue;
    std::string broadcastWorldChannelName;
    uint32 zoneChannelId;

    uint32 broadcastToGuildGlobalChance;
    uint32 broadcastToWorldGlobalChance;
    uint32 broadcastToGeneralGlobalChance;
    uint32 broadcastToTradeGlobalChance;
    uint32 broadcastToLFGGlobalChance;
    uint32 broadcastToLocalDefenseGlobalChance;
    uint32 broadcastToWorldDefenseGlobalChance;
    uint32 broadcastToGuildRecruitmentGlobalChance;

    uint32 broadcastChanceLootingItemPoor;
    uint32 broadcastChanceLootingItemNormal;
    uint32 broadcastChanceLootingItemUncommon;
    uint32 broadcastChanceLootingItemRare;
    uint32 broadcastChanceLootingItemEpic;
    uint32 broadcastChanceLootingItemLegendary;
    uint32 broadcastChanceLootingItemArtifact;

    uint32 broadcastChanceQuestAccepted;
    uint32 broadcastChanceQuestUpdateObjectiveCompleted;
    uint32 broadcastChanceQuestUpdateObjectiveProgress;
    uint32 broadcastChanceQuestUpdateFailedTimer;
    uint32 broadcastChanceQuestUpdateComplete;
    uint32 broadcastChanceQuestTurnedIn;

    uint32 broadcastChanceKillNormal;
    uint32 broadcastChanceKillElite;
    uint32 broadcastChanceKillRareelite;
    uint32 broadcastChanceKillWorldboss;
    uint32 broadcastChanceKillRare;
    uint32 broadcastChanceKillUnknown;
    uint32 broadcastChanceKillPet;
    uint32 broadcastChanceKillPlayer;

    uint32 broadcastChanceLevelupGeneric;
    uint32 broadcastChanceLevelupTenX;
    uint32 broadcastChanceLevelupMaxLevel;

    uint32 broadcastChanceSuggestInstance;
    uint32 broadcastChanceSuggestQuest;
    uint32 broadcastChanceSuggestGrindMaterials;
    uint32 broadcastChanceSuggestGrindReputation;
    uint32 broadcastChanceSuggestSell;
    uint32 broadcastChanceSuggestSomething;

    uint32 broadcastChanceSuggestSomethingToxic;

    uint32 broadcastChanceSuggestToxicLinks;
    std::string toxicLinksPrefix;
    uint32 toxicLinksRepliesChance;

    uint32 broadcastChanceSuggestThunderfury;
    uint32 thunderfuryRepliesChance;

    uint32 broadcastChanceGuildManagement;

    uint32 guildRepliesRate;

    bool randomBotJoinBG;
    bool randomBotAutoJoinBG;

    std::string randomBotAutoJoinICBrackets;
    std::string randomBotAutoJoinEYBrackets;
    std::string randomBotAutoJoinAkhenBrackets;
    std::string randomBotAutoJoinAVBrackets;
    std::string randomBotAutoJoinABBrackets;
    std::string randomBotAutoJoinWSBrackets;

    uint32 randomBotAutoJoinBGICCount;
    uint32 randomBotAutoJoinBGEYCount;
    uint32 randomBotAutoJoinBGAkhenCount;
    uint32 randomBotAutoJoinBGMaxSharePct;
    uint32 randomBotAutoJoinBGAVCount;
    uint32 randomBotAutoJoinBGABCount;
    uint32 randomBotAutoJoinBGWSCount;

    uint32 randomBotAutoJoinArenaBracket;

    uint32 randomBotAutoJoinBGRatedArena2v2Count;
    uint32 randomBotAutoJoinBGRatedArena3v3Count;
    uint32 randomBotAutoJoinBGRatedArena5v5Count;

    uint32 randomBotTeleLowerLevel, randomBotTeleHigherLevel;
    std::map<uint32, std::pair<uint32, uint32>> zoneBrackets;
    bool logInGroupOnly, logValuesPerTick;
    bool fleeingEnabled;
    bool summonAtInnkeepersEnabled;
    std::string combatStrategies, nonCombatStrategies;
    std::string randomBotCombatStrategies, randomBotNonCombatStrategies;
    bool applyInstanceStrategies;
    uint32 randomBotMinLevel, randomBotMaxLevel;
    float randomChangeMultiplier;

    // std::string premadeLevelSpec[MAX_CLASSES][10][91]; //lvl 10 - 100
    // ClassSpecs classSpecs[MAX_CLASSES];

    std::string premadeSpecName[MAX_CLASSES][MAX_SPECNO];
    std::string premadeSpecGlyph[MAX_CLASSES][MAX_SPECNO];
    std::vector<uint32> parsedSpecGlyph[MAX_CLASSES][MAX_SPECNO];
    std::string premadeSpecLink[MAX_CLASSES][MAX_SPECNO][MAX_LEVEL];
    std::string premadeHunterPetLink[3][21];
    std::vector<std::vector<uint32>> parsedSpecLinkOrder[MAX_CLASSES][MAX_SPECNO][MAX_LEVEL];
    std::vector<std::vector<uint32>> parsedHunterPetLinkOrder[3][21];
    uint32 randomClassSpecProb[MAX_CLASSES][MAX_SPECNO];
    uint32 randomClassSpecIndex[MAX_CLASSES][MAX_SPECNO];

    std::string commandPrefix, commandSeparator;
    std::string randomBotAccountPrefix;
    uint32 randomBotAccountCount;
    bool randomBotRandomPassword;
    bool deleteRandomBotAccounts;
    uint32 randomBotGuildCount, randomBotGuildSizeMax;
    bool deleteRandomBotGuilds;
    std::vector<uint32> pvpProhibitedZoneIds;
    std::vector<uint32> pvpProhibitedAreaIds;
    bool fastReactInBG;

    bool randombotsWalkingRPG;
    bool randombotsWalkingRPGInDoors;
    uint32 minEnchantingBotLevel;
    uint32 limitEnchantExpansion;
    uint32 limitGearExpansion;
    uint32 randombotStartingLevel;
    bool enablePeriodicOnlineOffline;
    float periodicOnlineOfflineRatio;
    bool onlineSelectionFollowPlayerLevels;
    uint32 onlineSelectionLevelWindow;
    bool gearscorecheck;
    bool randomBotPreQuests;
    bool botSendMailEnabled;

    bool guildTaskEnabled;
    uint32 minGuildTaskChangeTime, maxGuildTaskChangeTime;
    uint32 minGuildTaskAdvertisementTime, maxGuildTaskAdvertisementTime;
    uint32 minGuildTaskRewardTime, maxGuildTaskRewardTime;
    uint32 guildTaskAdvertCleanupTime;
    uint32 guildTaskKillTaskDistance;

    uint32 iterationsPerTick;

    std::mutex m_logMtx;
    bool enableAutoTradeOnItemMention;
    std::vector<std::string> tradeActionExcludedPrefixes;
    std::vector<std::string> allowedLogFiles;
    std::unordered_map<std::string, std::pair<FILE*, bool>> logFiles;

    std::vector<std::string> botCheats;
    uint32 botCheatMask = 0;

    struct worldBuff
    {
        uint32 spellId;
        uint32 factionId;
        uint32 classId;
        uint32 specId;
        uint32 minLevel;
        uint32 maxLevel;
    };

    std::vector<worldBuff> worldBuffs;

    uint16 commandServerPort;
    std::string commandServerBind;
    bool perfMonEnabled;
    bool summonWhenGroup;
    ShowHideCosmetic randomBotShowHelmet;
    ShowHideCosmetic randomBotShowCloak;
    bool randomBotFixedLevel;
    bool disableRandomLevels;
    float randomBotXPRate;
    uint32 randomBotAllianceRatio;
    uint32 randomBotHordeRatio;
    bool disableDeathKnightLogin;
    bool limitTalentsExpansion;
    uint32 botActiveAlone;
    uint32 BotActiveAloneDurationSeconds;
    uint32 BotActiveAloneForceWhenInRadius;
    bool BotActiveAloneForceWhenInZone;
    bool BotActiveAloneForceWhenInMap;
    bool BotActiveAloneForceWhenIsFriend;
    bool BotActiveAloneForceWhenInGuild;
    bool botActiveAloneSmartScale;
    uint32 botActiveAloneSmartScaleDiffLimitfloor;
    uint32 botActiveAloneSmartScaleDiffLimitCeiling;
    uint32 botActiveAloneSmartScaleWhenMinLevel;
    uint32 botActiveAloneSmartScaleWhenMaxLevel;

    bool freeMethodLoot;
    int32 lootNeedRollLevel;
    bool lootGreedRollLevel;
    uint32 lootNeedLevelLookahead;
    bool lootRollRecipe;
    bool lootRollDisenchant;
    std::string autoPickReward;
    bool autoEquipUpgradeLoot;
    float equipUpgradeThreshold;
    bool twoRoundsGearInit;
    bool syncQuestWithPlayer;
    bool syncQuestForPlayer;
    bool dropObsoleteQuests;
    bool allowLearnTrainerSpells;
    bool autoPickTalents;
    bool autoPickTalentsAltBots;
    bool autoUpgradeEquip;
    int32 hunterWolfPet;
    int32 defaultPetStance;
    int32 petChatCommandDebug;
    bool autoLearnTrainerSpells;
    bool autoLearnTradeskillSpells;
    bool coaClassesOnly;
    bool gatherOnlySkillUp;
    float altLootMasterDistance;
    std::vector<uint32> excludedBotRaces;
    bool customRacesForBots;
    bool coaSpecRotations;
    uint32 coaHealerManaReserve;
    uint32 coaCasterManaReserve;
    uint32 coaHealerHeavyAttackPct;
    bool coaGroupTelemetry;
    bool coaGroupTelemetryRaids;
    uint32 coaLogTargets;
    uint32 coaReleaseDelay;
    bool coaSmartHeal;
    bool coaSmartTank;
    bool coaLfgMissingRoles;
    bool lfgKeepRandomBots;
    bool coaHoldBehindTank;
    uint32 coaPlayersReplaceBots;
    uint32 coaPlayersReplaceBotsMin;
    bool coaChaseLeash;
    bool coaBodyPullGuard;
    bool coaReachPathGuard;
    bool coaAvoidLava = true;           // AiPlayerbot.CoaAvoidLava.Enable
    bool coaBusyBotsKeepPlace = true;   // AiPlayerbot.CoaBusyBotsKeepPlace.Enable
    bool coaUpkeepInTurn = true;        // AiPlayerbot.CoaUpkeepInTurn.Enable
    bool coaKeepTargetOutOfSight;
    bool coaFocusRunners;
    bool coaStickyTarget;
    bool coaExclusionsEverywhere;
    bool coaFastHealBelowLow;
    bool coaHealSelfFirst;
    bool coaNextTargetSameTick;
    bool coaKeepCombatEngine;
    bool coaNoFacingWhileMoving;
    bool coaSmartDispel;
    bool coaAvoidMarkedAlly;
    bool coaMeleeNoRangedHardcast;
    bool coaLootMakeRoom;
    bool openChestsWithoutOrder;
    // AiPlayerbot.Missions.*: gathering missions of the alts ("mission gather <minutes>" whispered to the bot).
    bool missionsEnable;
    uint32 missionsMaxMinutes;
    uint32 missionsDefaultMinutes;
    uint32 missionsMaxPerPlayer;
    uint32 missionsMaxDeaths;
    bool missionsTeleportFallback;
    bool missionsTeleportToSpot;
    bool missionsHighRisk;
    uint32 missionsRiskMailEvery;
    uint32 missionsRiskMailMinutes;
    // Alts and the SquidBots Lite addon (CoaAltAddon).
    bool altChatToAddon;
    bool catchUpQuestChains;
    // AiPlayerbot.AltDisenchant: the enchanter of the team (CoaEnchanter).
    bool altDisenchant;
    // AiPlayerbot.AltLootCompanion: the alts bring out a loot pet and leave it the corpses (CoaLootPetAction).
    bool altLootCompanion;
    // AiPlayerbot.CoaTotemRecall: bots of any class put their totems away after the fight (CoaTotemRecall).
    bool coaTotemRecall;
    bool coaSummonRecheck;
    // AiPlayerbot.GuildBankDeposit.*: bots of a real player's guild fill the guild bank near a guild vault.
    bool guildBankDepositEnable;
    std::vector<std::pair<int32, int32>> guildBankDepositItems;  // item class, subclass (-1 = all)
    uint32 guildBankDepositKeepGold;
    uint32 guildBankDepositMinStack;
    uint32 guildBankDepositTab;  // 1-6, 0 = first tab where the bot may deposit
    bool coaAoeNoIdlePull;
    bool coaPvpTrinket;
    bool coaArenaPurge;
    bool coaBossKnowledge;
    bool coaRecruitSameFaction;
    bool coaRecruitKeepRealGuildBots = true;  // AiPlayerbot.CoaRecruit.KeepRealGuildBots
    uint32 coaThreatHold;
    uint32 coaTankThreatBonus;
    bool coaAttackLoop;
    bool coaKeepChannels;
    bool coaExclusiveFamilies;
    bool coaSpellReplacement;
    bool coaAncestralCombatFix;
    bool coaKeepPassiveAuras;
    uint32 coaShortLivedDebuffs;
    bool coaAttackCheckBench;
    bool coaStealthIsNotStance;
    bool coaInterruptCoordination;
    bool coaDungeonPriorities;
    uint32 coaTankOpenerSeconds;
    uint32 coaOrphanGroupReleaseDelay;
    bool coaTellEquipUpgrades;
    bool coaRulesetForBots;
    uint32 coaRulesetHighRiskPct;
    uint32 coaRulesetWarModePct;
    bool coaGearByContent;
    bool coaGearMatchGroup;
    bool coaGearHighRiskPvp;
    uint32 coaCityStayMinMinutes;
    uint32 coaCityStayMaxMinutes;
    uint32 coaBgLevelBalanceChance;
    bool coaRatedSoloQueue;
    uint32 coaRatedSoloRoleFallback;
    std::string coaStatusFile;
    uint32 coaStatusIntervalSeconds;
    bool coaStatusEnabled;
    std::set<uint32> coaExcludedSpecializations;
    std::set<uint32> coaOffensiveHealerSpecs;
    std::set<uint32> coaMeleeHealerSpecs;
    // Percent of their damage bots of a class or specialization deal (AiPlayerbot.CoaBotDamageByClass / BySpec).
    std::unordered_map<uint32, uint32> coaBotDamagePctByClass;
    std::unordered_map<uint32, uint32> coaBotDamagePctBySpec;
    bool coaBotDamageVsPlayers = false;
    uint32 zoneCrowdLimit;
    std::set<std::string> coaHealsExcluded;
    uint32 lootLogMinQuality;
    bool autoDoQuests;
    bool enableNewRpgStrategy;
    std::unordered_map<NewRpgStatus, uint32> RpgStatusProbWeight;
    uint32 questMaxDropsPerPass;
    bool syncLevelWithPlayers;
    bool randomBotConcentrateInPlayerZone;
    bool autoLearnQuestSpells;
    bool autoTeleportForLevel;
    bool randomBotGroupNearby;
    bool flyOnlyOutOfSight;
    bool teleportOnlyOutOfSight;
    bool standOffObjects;
    int32 enableRandomBotTrading;
    uint32 tweakValue;  // Debugging config

    uint32 randomBotArenaTeamMaxRating;
    uint32 randomBotArenaTeamMinRating;
    uint32 randomBotArenaTeam2v2Count;
    uint32 randomBotArenaTeam3v3Count;
    uint32 randomBotArenaTeam5v5Count;
    bool randomBotArenaPairing;
    uint32 randomBotArenaPct;
    uint32 randomBotArenaMaxPctOfLevel60;
    bool deleteRandomBotArenaTeams;

    uint32 selfBotLevel;
    int32 botTextLocale;  // -1: follow connected players' client locale, 0-8: force this locale
    bool downgradeMaxLevelBot;
    bool equipAndSpecPersistence;
    int32 equipAndSpecPersistenceLevel;
    int32 groupInvitationPermission;
    bool keepAltsInGroup = false;
    bool KeepAltsInGroup() const { return keepAltsInGroup; }
    bool allowSummonInCombat;
    bool allowSummonWhenMasterIsDead;
    bool allowSummonWhenBotIsDead;
    int reviveBotWhenSummoned;
    bool botRepairWhenSummon;
    bool autoInitOnly;
    bool resetInstanceIdForAltBots;
    float autoInitEquipLevelLimitRatio;
    int32 maxAddedBots;
    int32 addClassCommand;
    int32 addClassAccountPoolSize;
    int32 maintenanceCommand;
    bool altMaintenanceAttunementQs,
            altMaintenanceBags,
            altMaintenanceAmmo,
            altMaintenanceFood,
            altMaintenanceReagents,
            altMaintenanceConsumables,
            altMaintenancePotions,
            altMaintenanceTalentTree,
            altMaintenancePet,
            altMaintenancePetTalents,
            altMaintenanceClassSpells,
            altMaintenanceAvailableSpells,
            altMaintenanceSkills,
            altMaintenanceReputation,
            altMaintenanceSpecialSpells,
            altMaintenanceMounts,
            altMaintenanceGlyphs,
            altMaintenanceKeyring,
            altMaintenanceGemsEnchants;
    int32 autoGearCommand, autoGearCommandAltBots, autoGearQualityLimit, autoGearScoreLimit;
    int32 autoGearBisCommand;
    // Self-found: no bot is ever given gear it did not loot, earn or receive, and no level it did not earn.
    bool coaSelfFound;
    // Self-found applies up to this level; above it bots are geared and levelled as usual.
    uint32 coaSelfFoundMaxLevel;
    // Share (0-100 %, the launcher's self-found preset sets 20) of the random bots that are self-found on their own while the realm is geared as usual: from
    // level 10 they keep the gear they loot, and Dungeon Clear sends groups of them through dungeons.
    uint32 coaSelfFoundBotsPercent;
    // Random bots show other gear models of their armor and weapon types: visual only, nothing saved.
    bool randomBotTransmog;
    uint32 randomBotTransmogPercent;
    uint32 randomBotTransmogMinLevel;
    uint32 randomBotTransmogCosmeticSets;
    // Below this health (percent) the player main tank's enemies are no longer left to the player (0: never).
    uint32 playerMainTankRescueHealth;
    // A bot tank says in /say each order of the Main Tank bar it carries out (a failure stays in the bar).
    bool coaTankOrdersSay;
    // Bot gear rolls its random property or suffix like a looted item instead of the best one for the spec:
    // 0 never, 1 random bots out in the world, 2 every bot.
    uint32 gearRollRandomSuffix;

    uint32 useGroundMountAtMinLevel;
    uint32 useFastGroundMountAtMinLevel;
    uint32 useFlyMountAtMinLevel;
    uint32 useFastFlyMountAtMinLevel;

    // stagger flightpath takeoff
    uint32 botTaxiDelayMin;
    uint32 botTaxiDelayMax;
    uint32 botTaxiGapMs;
    uint32 botTaxiGapJitterMs;

    std::string const GetTimestampStr();
    bool hasLog(std::string const fileName)
    {
        return std::find(allowedLogFiles.begin(), allowedLogFiles.end(), fileName) != allowedLogFiles.end();
    };
    bool openLog(std::string const fileName, char const* mode = "a");
    bool isLogOpen(std::string const fileName)
    {
        auto it = logFiles.find(fileName);
        return it != logFiles.end() && it->second.second;
    }
    void log(std::string const fileName, char const* str, ...);

    void loadWorldBuff();

    static std::vector<std::vector<uint32>> ParseTempTalentsOrder(uint32 cls, std::string temp_talents_order);
    static std::vector<std::vector<uint32>> ParseTempPetTalentsOrder(uint32 spec, std::string temp_talents_order);

    bool restrictHealerDPS = false;
    std::vector<uint32> restrictedHealerDPSMaps;
    bool IsRestrictedHealerDPSMap(uint32 mapId) const;

    std::vector<uint32> excludedHunterPetFamilies;

    // Random bot level brackets (periodic redistribution across per-faction level ranges). See
    // RandomBotLevelMgr; percentages here are the as-configured values, not the runtime working copy.
    bool levelBracketsEnabled;
    uint32 levelBracketsCheckFrequency;
    uint32 levelBracketsFlaggedCheckFrequency;
    uint32 levelBracketsFlaggedProcessLimit;
    bool levelBracketsIgnoreGuildWithRealPlayers;
    bool levelBracketsIgnoreArenaTeamBots;
    bool levelBracketsIgnoreFriendListed;
    std::vector<std::string> levelBracketsExcludeNames;
    uint8 levelBracketsNumRanges;
    std::vector<LevelBracketConfig> levelBracketsAlliance;
    std::vector<LevelBracketConfig> levelBracketsHorde;
    bool levelBracketsDynamicDistribution;
    float levelBracketsRealPlayerWeight;
    bool levelBracketsSyncFactions;
    bool levelBracketsFreshStart;
    bool levelBracketsFreshStartSpread;

    // Random bot level reset (reset random bots reaching max level). See RandomBotLevelMgr.
    bool resetBotLevelEnabled;
    uint8 resetBotLevelMaxLevel;
    uint8 resetBotLevelResetTo;
    uint8 resetBotLevelSkipFrom;
    uint8 resetBotLevelSkipTo;
    uint8 resetBotLevelChance;
    bool resetBotLevelScaledChance;
    bool resetBotLevelRestrictTimePlayed;
    uint32 resetBotLevelMinTimePlayed;
    uint32 resetBotLevelPlayedTimeCheckFrequency;
    bool resetBotLevelIgnoreGuildWithRealPlayers;
    std::vector<std::string> resetBotLevelExcludeNames;

    // ---- CoA Live, owned by the CoA SquidBot session (loaded by LoadCoaLiveConfig, CoaLiveConfig.cpp) ----
    uint32 coaBotSurname;  // 0 none, 1 "Bot" (default), 2 a family name (CoaSurnameRules.h)
    bool coaBotIdentify;  // AiPlayerbot.CoaBotIdentify: bots answer the addon's "WHO?" (CoaBotIdentify)
    std::vector<std::string> coaBotSurnameList;  // AiPlayerbot.CoaBotSurnameList, never empty (default list)
    // AiPlayerbot.CoaLive.*: bots react like people, from the bank of CoA IA MIND (CoaLive)
    bool coaLiveEnable;
    uint32 coaLiveTypoChance;
    uint32 coaLiveAbbrevChance;
    uint32 coaLiveRareChance;
    uint32 coaLiveNoRepeatBot;
    uint32 coaLiveNoRepeatChannel;
    uint32 coaLiveTypingMsPerCharMin;
    uint32 coaLiveTypingMsPerCharMax;
    uint32 coaLiveGreetRange;
    // AiPlayerbot.CoaLive.Sessions.*: the random bots come and go like players (CoaSessionRules.h)
    bool coaLiveSessionsEnable;
    bool coaLiveDataFileEnable;      // AiPlayerbot.CoaLive.DataFile.Enable: world.json for the dashboard
    std::string coaLiveDataDir;      // AiPlayerbot.CoaDataDir (shared with the other sessions)
    bool coaLiveDataFiles;           // AiPlayerbot.CoaDataFiles (shared: 0 stops every data file)
    bool coaAltBags;  // AiPlayerbot.CoaAltBags.Enable: alt cmp|bags|sell|destroy for the addon (default 1)
    bool coaPetsAutoBooks;        // AiPlayerbot.CoaPets.AutoBooks: alts use their class and craft books by themselves
    bool coaSoulEnable;           // AiPlayerbot.CoaSoul.Enable (souls of the bots)
    bool coaSoulAddon;            // AiPlayerbot.CoaSoul.Addon: SquidBots Lite asks a bot's soul (SQBW SOUL?)
    std::string coaSoulWeights;   // AiPlayerbot.CoaSoul.Weights: lazy, quester, wanderer, trader, pvp
    bool coaFreshStartEnable;  // AiPlayerbot.CoaFreshStart.Enable (launch of a new living realm)
    bool coaCatchUpEnable;          // AiPlayerbot.CoaFreshStart.CatchUp.Enable (only with FreshStart)
    uint32 coaCatchUpMarginLevels;  // AiPlayerbot.CoaFreshStart.CatchUp.MarginLevels
    uint32 coaCatchUpStepPercent;   // AiPlayerbot.CoaFreshStart.CatchUp.StepPercent
    float coaCatchUpMaxRate;        // AiPlayerbot.CoaFreshStart.CatchUp.MaxRate
    uint32 coaCatchUpMinHumans;     // AiPlayerbot.CoaFreshStart.CatchUp.MinHumans
    float coaCatchUpMaxTotalRate;   // AiPlayerbot.CoaFreshStart.CatchUp.MaxTotalRate (0: no cap)
    uint32 coaCatchUpActiveDays;    // AiPlayerbot.CoaFreshStart.CatchUp.ActiveDays
    std::vector<std::string> coaCatchUpServiceAccounts;  // AiPlayerbot.CoaFreshStart.CatchUp.ServiceAccounts (upper case)
    bool coaCatchUpCountGameMasters;  // AiPlayerbot.CoaFreshStart.CatchUp.CountGameMasters (default 1)
    bool coaLiveImmersionEnable;
    uint32 coaLiveImmersionFishingPerThousand;  // AiPlayerbot.CoaLive.Immersion.FishingPerThousand  // AiPlayerbot.CoaLive.Immersion.Enable (L2 fishing)
    bool coaLiveCleanWorldEnable;  // AiPlayerbot.CoaLive.CleanWorld.Enable
    bool coaLiveSheathEnable;  // AiPlayerbot.CoaLive.Sheath.Enable (#11610)
    uint32 coaLiveTradeMessagesPerMinute;  // AiPlayerbot.CoaLive.TradeMessagesPerMinute (0: the bank's own pace)
    bool coaLiveNoAwayFlag;  // AiPlayerbot.CoaLive.NoAwayFlag: resting bots not shown <Away>
    bool coaLiveChatEnable;  // AiPlayerbot.CoaLive.Chat.Enable: off, the bots write no CoA Live line (default 1)
    bool coaLiveLegacyChat;  // AiPlayerbot.CoaLive.LegacyChat: the older lines speak with the living chat (default 0)
    uint32 coaLiveHeavyRefreshPerTick;  // AiPlayerbot.CoaLive.HeavyRefreshPerTick (0: no budget)
    bool coaLiveMaintenanceSpread;  // AiPlayerbot.CoaLive.MaintenanceSpread: level-up maintenance a step a second
    bool coaLiveTrainerDedup;  // AiPlayerbot.CoaLive.TrainerDedup: each trainer's spell list walked once a round
    uint32 coaLiveTalentsPerUpdate;  // AiPlayerbot.CoaLive.TalentsPerUpdate (0: all CoA talents at once)
    bool coaLiveFarMapsAllow;  // AiPlayerbot.CoaLive.FarMaps.Allow: random bots on maps 530 and 571 (CoaFarMapRules.h)
    bool coaLiveNightBankEnable;  // AiPlayerbot.CoaLive.NightBank.Enable (playerbots_coa_night_lines)
    bool coaLiveDebugIgnoreRealPlayer;  // AiPlayerbot.CoaLive.Debug.IgnoreRealPlayer (hidden test key, bench only)
    bool coaLiveCityEnable;  // AiPlayerbot.CoaLive.City.Enable (L2 City Life)
    bool coaLiveSocialEnable;
    uint32 coaLiveSocialInviteCooldownMinutes;  // AiPlayerbot.CoaLive.Social.InviteCooldownMinutes  // AiPlayerbot.CoaLive.Social.Enable (L2 social bots)
    // Text emotes of the bots of a group with a real player, in 10 minutes (AiPlayerbot.CoaLive.GroupEmotes.*, 0: no cap).
    uint32 coaLiveGroupEmotesPerBot;
    uint32 coaLiveGroupEmotesPerGroup;
    // Tank specializations bots play in normal dungeons only (AiPlayerbot.CoaTankNormalDungeonOnly).
    std::set<uint32> coaTankNormalDungeonOnly;
    bool coaLiveChannelQuestions;  // AiPlayerbot.CoaLive.ChannelQuestions.Enable: a bot answers open questions in channels
    bool coaLivePlayerReplies;            // AiPlayerbot.CoaLive.PlayerReplies.Enable: bots answer what a player does
    bool coaLiveDungeonChat;              // AiPlayerbot.CoaLive.DungeonChat.Enable: the group's bots talk in a dungeon
    bool coaLiveGreetReplies;             // AiPlayerbot.CoaLive.GreetReplies.Enable: a hello back in /say and Zone
    bool coaLiveLootNeedAsk;              // AiPlayerbot.CoaLive.LootNeedAsk.Enable: a bot asks before it Needs
    uint32 coaLiveLootNeedAskPerDungeon;  // AiPlayerbot.CoaLive.LootNeedAsk.PerDungeon
    float coaLiveLootNeedAskMinPct;       // AiPlayerbot.CoaLive.LootNeedAsk.MinUpgradePct
    std::string coaLiveLootNeedAskTestPlayer;  // .TestPlayer: bench only, this character counts as a real player
    std::string coaLiveLootNeedAskTestAnswer;  // .TestAnswer: bench only, its answer (yes, no, none)
    uint32 coaLiveChannelClassAnswers;  // AiPlayerbot.CoaLive.ChannelQuestions.ClassAnswers: bots answering the class question
    bool coaLiveHealRequest;       // AiPlayerbot.CoaLive.HealRequest.Enable: "heal please", the healers bring it to full
    bool coaLiveCcRequest;         // AiPlayerbot.CoaLive.CcRequest.Enable: "cc please", one bot CCs the player's target
    bool coaLiveTauntRequest;      // AiPlayerbot.CoaLive.TauntRequest.Enable: "taunt please", the tank taunts it
    bool coaLiveWhisperEscape;     // AiPlayerbot.CoaLive.WhisperEscape.Enable: a long whisper talk ends on an excuse
    bool coaKeySpells;             // AiPlayerbot.CoaKeySpells.Enable: the addon's key spells bar (keyspells, keepcd)
    bool coaQuestLog;              // AiPlayerbot.CoaQuestLog.Enable: the addon's group Quests tab (qlog, turnin)
    bool coaCursedFormUpkeep;      // AiPlayerbot.CoaCursedFormUpkeep: a Bloodmage Eternal tank keeps its Cursed Form
    bool coaStartupCheckOnly = false;  // AiPlayerbot.StartupCheckOnly (or CoA.ValidationMode): load, no bot at all
    bool coaCapsAddon = true;      // AiPlayerbot.CoaCaps.Addon: the addon's "CAPS?" (is Dungeon Clear built in)
    // CoA Live 3.1.6
    bool coaPetPassiveOnStay = true;  // AiPlayerbot.CoaPetPassiveOnStay: "stay" sets the bot's pets passive
    bool coaHearthWithMaster = true;  // AiPlayerbot.CoaHearthWithMaster: the master's bots hearth with him
    uint32 coaLiveCityPostChancePct = 25;   // AiPlayerbot.CoaLive.City.PostChancePct: a long post at a station
    uint32 coaLiveCityPostMinMinutes = 20;  // AiPlayerbot.CoaLive.City.PostMinMinutes
    uint32 coaLiveCityPostMaxMinutes = 60;  // AiPlayerbot.CoaLive.City.PostMaxMinutes
    uint32 coaLiveCityFishingPct = 10;      // AiPlayerbot.CoaLive.City.FishingPct: a stop at the city's water
    bool coaSelfFoundStarterWeapon = true;
    bool coaSelfFoundRolls = true;     // AiPlayerbot.CoaSelfFound.Rolls: a self-found bot needs its upgrades, greeds the rest
    bool coaSelfFoundRollLog = false;  // AiPlayerbot.CoaSelfFound.RollLog: each bot vote and simulated-dungeon gift logged  // AiPlayerbot.CoaSelfFound.StarterWeapon: once, for a bot with none
    bool coaMute = true;       // AiPlayerbot.CoaMute.Enable: the addon's Mute button (CoaBotMute)
    bool coaGiveToAlt = true;  // AiPlayerbot.CoaGiveToAlt.Enable: "give" an item from an alt to another (CoaAltGive)
    bool coaLongAbsentFirst = true;  // AiPlayerbot.CoaLongAbsentFirst.Enable: a start's draw, bots away for 10 days
    bool coaStatWeights = true;  // AiPlayerbot.CoaStatWeights.Enable: "weights", a player's stat weights for an alt
    bool coaTrust = true;      // AiPlayerbot.CoaTrust.Enable: the trust of a player in his bots (CoaTrust)
    uint32 coaTrustKill = 1;        // AiPlayerbot.CoaTrust.Kill: points for a monster killed together
    uint32 coaTrustBoss = 25;       // AiPlayerbot.CoaTrust.Boss: for a boss outside a raid
    uint32 coaTrustRaidBoss = 100;  // AiPlayerbot.CoaTrust.RaidBoss: for a raid boss
    std::string coaTrustRanks = "0,100,500,1500,4000,10000";  // AiPlayerbot.CoaTrust.Ranks: where each rank starts
    bool coaLiveCitySquares = true;        // AiPlayerbot.CoaLive.City.Squares: bots on the capitals' squares (3.2.2)
    uint32 coaLiveCitySquareMaxBots = 3;   // AiPlayerbot.CoaLive.City.SquareMaxBots: at most this many on one (1 to 3)
    uint32 coaLivePvpStatsKeepDays = 30;  // AiPlayerbot.CoaLive.PvpStatsKeepDays: battleground stats kept (0: never purged)
    // AiPlayerbot.CoaLfgRoleMinGear (CoA Live): pieces a random bot from level 10 must wear (nine armor slots and the main
    // hand) to queue on its own as tank or healer; else it queues as a damage dealer. 0: no check.
    uint32 coaLfgRoleMinGear = 3;
    bool coaLfgRolePriority = true;  // AiPlayerbot.CoaLfgRolePriority: a bot of the missing role queues first (3.2.1)
    uint32 coaLiveStrandedMinutes = 10;  // AiPlayerbot.CoaLive.StrandedMinutes: a stranded random bot freed (3.3.1)
    bool coaLiveLootNeedRecipe = true;  // AiPlayerbot.CoaLive.LootNeedRecipe: Need on a recipe it can learn (3.3.1)
    bool coaLiveInviteFinderLevel = true;  // AiPlayerbot.CoaLive.InviteFinderLevel: an invited bot fits the Dungeon Finder (3.3.2)
    // CoA Mind, the game side (IA MIND+ L2, 3.4, CoA SquidBot): under AiPlayerbot.CoaMind.Enable (0 by default)
    bool coaMindGuild = true;           // AiPlayerbot.CoaMind.Guild: guild lines too (3.5)
    bool coaMindGroup = true;           // AiPlayerbot.CoaMind.Group: party lines and a targeted /say, not only whispers
    bool coaMindIncludeAlts = true;     // AiPlayerbot.CoaMind.IncludeAlts: the player's own alts talk too (3.5)
    bool coaMindHold = true;            // AiPlayerbot.CoaMind.Hold: the bot stands and faces its player while they talk
    bool coaMindActions = true;         // AiPlayerbot.CoaMind.Actions: invite, follow, wait, checked by the code
    bool coaMindEvents = true;          // AiPlayerbot.CoaMind.Events: moments lived together, noted by the code
    uint32 coaMindFloorSeconds = 60;    // AiPlayerbot.CoaMind.FloorSeconds: the bot that answered keeps the floor
    uint32 coaMindHoldSeconds = 60;     // AiPlayerbot.CoaMind.HoldSeconds: after the last line
    uint32 coaMindRaidRepliesMin = 2;    // AiPlayerbot.CoaMind.RaidRepliesMin: bots surely answering it (3.4.2)
    uint32 coaMindRaidRepliesMax = 3;    // AiPlayerbot.CoaMind.RaidRepliesMax: bots answering one raid/bg line
    uint32 coaMindPartyPaceSeconds = 3;   // AiPlayerbot.CoaMind.PartyPaceSeconds: one model answer per player
    bool coaMindChannels = true;            // AiPlayerbot.CoaMind.Channels: one bot answers in Zone, General, LFG
    uint32 coaMindChannelPerMinute = 6;     // AiPlayerbot.CoaMind.ChannelPerMinute: channel answers to Ollama
    uint32 coaMindChannelPlayerSeconds = 20;  // AiPlayerbot.CoaMind.ChannelPlayerSeconds: per player
    uint32 coaMindChannelBotSeconds = 60;   // AiPlayerbot.CoaMind.ChannelBotSeconds: per bot
    bool coaLiveQuestFollowNotice = true;  // AiPlayerbot.CoaLive.QuestFollowNotice: a group bot says why it skips a quest (3.3.2)
    bool coaLiveQuestAreaTriggers = true;  // AiPlayerbot.CoaLive.QuestAreaTriggers: a random bot fires its quest's area trigger
    bool coaLiveHealerDrinksWithGroup = true;  // AiPlayerbot.CoaLive.HealerDrinksWithGroup: a healer drinks with its group in a dungeon
    bool coaLivePetRevive = true;          // AiPlayerbot.CoaLive.PetRevive: a bot raises its dead pet (Call From The Shadows)
    uint32 coaLiveGuildLevelUpStep = 10;  // AiPlayerbot.CoaLive.GuildLevelUpStep
    bool coaLiveNecromancerMinionsNeedPlayer = true;  // AiPlayerbot.CoaLive.NecromancerMinionsNeedPlayer
    uint32 coaLiveNecromancerMinions = 1;  // AiPlayerbot.CoaLive.NecromancerMinions: Skeletal Warriors raised between fights
    bool coaLiveDungeonSellGrey = true;    // AiPlayerbot.CoaLive.DungeonSellGrey: a random bot sells its greys entering a dungeon (3.5.1)
    bool coaLiveRetreatPullGuard = true;   // AiPlayerbot.CoaLive.RetreatPullGuard: a grouped non-tank backs away without crossing an idle pack (3.5.3)
    // ---- end of CoA Live ----

    // ---- CoA World (LoadCoaWorldConfig, CoaWorldConfig.cpp) ----
    // Most AiPlayerbot.CoaWorld.* are read by their own bricks (src/Ai/Coa/World).
    // AiPlayerbot.CoaWorld.DpsTargetCache: the "dps target" value is kept for one AI pass (100 ms).
    bool coaDpsTargetCache = false;
    // AiPlayerbot.CoaWorld.SlowIdleTriggers: out of combat, an unforced bot checks its low-relevance triggers once a second.
    bool coaSlowIdleTriggers = false;
    // AiPlayerbot.CoaWorld.RpgTargetSearchDistance: the reach of the new RPG's scan for NPCs and objects (yards).
    float coaRpgTargetSearchDistance = 75.0f;
    // AiPlayerbot.CoaWorld.SmartScalePercentile: SmartScale reads this percentile of the last ticks (100: the slowest).
    uint8 coaSmartScalePercentile = 100;
    // AiPlayerbot.CoaWorld.LfgBotLevelWindow: levels around the queued players a bot joins at (0: 2, then 5 after
    // 2 minutes; -1: any level the dungeon takes). CoaWorldLfgLevelRules::Window.
    int32 coaLfgBotLevelWindow = 0;
    // ---- end of CoA World ----

    // ---- CoA Economy (LoadCoaEconomyConfig, CoaEconomyConfig.cpp) ----
    // The auction house bot reads its own AiPlayerbot.CoaEconomy.* keys (Economy/AuctionHouse, Market, Launch).
    // New rpg bots sell at vendors (Economy/Rpg/CoaRpgTrade): on/off, and the bag fill (%) that sends them there.
    bool coaEconomyRpgSellEnable = false;
    uint32 coaEconomyRpgSellBagPercent = 70;
    // 3.4.6 (Economy/Upkeep): random bots pay for the module's repairs (with a safety net), and the share
    // of consumables the factory gives them (100 = all).
    bool coaEconomyBotRepairsPaid = true;
    uint32 coaEconomyBotRepairsFreeBelowLevel = 20;
    uint32 coaEconomyBotRepairsReservePerLevel = 1000;
    uint32 coaEconomyFactoryConsumablePercent = 50;
    // 3.4.6 (Economy/Upkeep): what a vendor pays a random bot for its equipment (100 = all), and the
    // luxury mounts rich random bots buy.
    uint32 coaEconomyVendorEquipmentPercent = 100;
    bool coaEconomyLuxuryMountsEnable = false;
    uint32 coaEconomyLuxuryMountsMinLevel = 40;
    uint32 coaEconomyLuxuryMountsReserveCopper = 500000;
    uint32 coaEconomyLuxuryMountsReservePerLevel = 10000;
    uint32 coaEconomyLuxuryMountsSurplusPercent = 50;
    // ---- end of CoA Economy ----

    // ---- CoA Combat (LoadCoaCombatConfig, CoaCombatConfig.cpp) ----
    // B2 breath guard outside a Dungeon Clear run (always on inside one).
    bool coaCombatBreathGuardEnable = true;
    // B3 stuck combat breaker outside a Dungeon Clear run (always on inside one), and its timeout in seconds (0 = off;
    // DungeonClear.StuckCombatTimeout first when the player has it).
    bool coaCombatStuckCombatEnable = false;
    float coaCombatStuckCombatTimeoutSeconds = 15.0f;
    // B4 combat purge outside a Dungeon Clear run (always on inside one), and its window in ms (no key of its own:
    // DungeonClear.UnreachableCombatPurgeSecs when the player has it, else 60 s; 0 = off).
    bool coaCombatCombatPurgeEnable = false;
    uint32 coaCombatCombatPurgeWindowMs = 60000;
    // B5 Sunken Temple, Avatar of Hakkar (vanilla-st) outside a Dungeon Clear run (always on inside one).
    bool coaCombatSunkenTempleEnable = false;
    // Telegraphs (Targorr): leave a listed ground marker that announces a hit. New everywhere, Dungeon Clear runs too.
    bool coaCombatTelegraphEnable = false;
    // Fight cues: walk off with a bomb, gather on a shared hit, leave a boss that hits all around it.
    bool coaCombatFightCuesEnable = false;
    // One switch for each boss rule, off until the bench has seen it work (conf/playerbots.conf.dist).
    bool coaCombatKillFirstEnable = false;
    bool coaCombatBossPoolsEnable = false;
    bool coaCombatKillOrderEnable = false;
    bool coaCombatGreenchEnable = false;
    bool coaCombatBlackrockCavernsEnable = true;  // on by default, unlike the other boss rules
    bool coaCombatBuruEggsEnable = false;
    bool coaCombatBasalthaneEnable = false;
    bool coaCombatWakingTearsEnable = false;
    bool coaCombatWorldBossShrinesEnable = false;
    bool coaCombatWorldBossesEnable = false;
    bool coaCombatAtalzulEnable = true;
    // A bot looks at a player's cast for a moment before it interrupts it (CoaPvpReactionRule.h).
    bool coaCombatPvpReactionEnable = false;
    // Melee specials held on a creature that answers each of them (Mr. Smite, heroic and mythic).
    bool coaCombatCounterHoldEnable = false;
    // Pursuit stop: no chase of a fleeing mob beyond 20 yd from the tank. New everywhere, Dungeon Clear runs too.
    bool coaCombatQuietWayEnable = false;
    bool coaCombatPursuitStopEnable = false;
    // Off-tank: a second tank takes the loose adds and never taunts what another tank holds.
    bool coaCombatOffTankEnable = false;
    // Manastorm affixes: the bots leave the marked ground and mind the reflecting creatures.
    bool coaCombatManastormEnable = false;
    // Gear score: item set bonuses and raid tokens count in the choice of gear (CoaGearScore).
    bool coaCombatGearScoreEnable = false;
    // At LootNeedRollLevel 2, how long a bot that wants an item waits for the real players to vote first (ms).
    uint32 coaCombatLootNeedWaitMs = 20000;
    // Lot 7: the session's Molten Core fixes (kill orders, burn phases, dodges; docs/MC-ETAT-3.0.md).
    bool coaCombatMoltenCoreEnable = false;
    // Lot 7: the session's Blackwing Lair fixes (drake tank swaps, Chromaggus, Dominion; docs/BWL-ETAT-3.0.md).
    bool coaCombatBlackwingLairEnable = false;
    // Lot 7: the session's Zul'Gurub fixes (Mandokir's gaze, Hakkar's heart and siphon, kill orders; docs/ZG-ETAT-3.0.md).
    bool coaCombatZulGurubEnable = false;
    bool coaCombatZulGurubHakkarSonsEnable = false;
    // Lot 7: the session's Ahn'Qiraj fixes, AQ20 and AQ40 (Buru, Ossirian, Sartura; docs/AQ-ETAT-3.0.md).
    bool coaCombatAhnQirajEnable = false;
    // Loot Need refined: Need kept only for an upgrade of at least this many percent over the piece worn (0: off),
    // and only on epic or better items (off).
    float coaCombatLootNeedMinUpgradePct = 0.0f;
    bool coaCombatLootNeedEpicOnly = false;
    // Call of the Grave (Dire Maul West): the curse removed first, the melee out of its casters' 5 yd.
    bool coaCombatCallOfTheGraveEnable = false;
    // "The player leads" (docs/JOUEUR-MENE-3.0.md): the player's Main Tank bar comes first for the raid strategies'
    // main tank, and the boss stand-down falls back to the boss flags outside a Dungeon Clear run.
    bool coaCombatPlayerLedEnable = false;
    // Bench only: the breath guard, stuck combat breaker, combat purge and Sunken Temple read their own key alone, also
    // inside a Dungeon Clear run, so that a Dungeon Clear series compares key 0 with key 1.
    bool coaCombatBenchKeyOnly = false;
    // Body pull guard in a fight: an idle pack counts only if it would see the destination and the move brings the
    // bot closer to it (CoaPullGuardSightRule), so ranged bots come out from behind walls. On by default: dungeon series
    // SFK, BRD, Scholomance, 6 runs per arm, deaths 1 -> 0, ranged time out of sight 16.4 % -> 11.5 % of combat.
    bool coaCombatPullGuardSightEnable = true;
    // Its strict form: a step that stays as far from a pack but comes into its sight counts too.
    bool coaCombatPullGuardSightStrict = false;
    // Bot gear holds no PvP piece nobody can get (Grand Marshal's, High Warlord's; CoaGearPvp, CoaGearPvpRule).
    bool coaCombatGearPvpSoldOnly = true;
    // In a group, a bot keeps its group burst (Bloodlust, Heroism, a CoA class burst) for a boss: at the pull or under
    // coaCombatLustBossHealthPct (CoaBossLust, CoaBossLustRule). 0 for the threshold: at the pull only.
    bool coaCombatLustBossOnly = true;
    uint32 coaCombatLustBossHealthPct = 30;
    // ---- end of CoA Combat ----

private:
    PlayerbotAIConfig() = default;
    ~PlayerbotAIConfig() = default;

    PlayerbotAIConfig(PlayerbotAIConfig const&) = delete;
    PlayerbotAIConfig& operator=(PlayerbotAIConfig const&) = delete;

    PlayerbotAIConfig(PlayerbotAIConfig&&) = delete;
    PlayerbotAIConfig& operator=(PlayerbotAIConfig&&) = delete;
};

#define sPlayerbotAIConfig PlayerbotAIConfig::instance()

#endif
