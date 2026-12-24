/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_RANDOMPLAYERBOTFACTORY_H
#define PLAYERBOTS_RANDOMPLAYERBOTFACTORY_H

#include "ArenaTeam.h"
#include "Battleground.h"
#include "CoaArenaRules.h"
#include "Common.h"
#include "DBCEnums.h"
#include "SharedDefines.h"
#include <array>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Player;
class WorldSession;

class RandomPlayerbotFactory
{
public:
    enum class NameRaceAndGender : uint8
    {
        // Generic is the category used for human & undead
        GenericMale = 0,
        GenericFemale,
        GnomeMale,
        GnomeFemale,
        DwarfMale,
        DwarfFemale,
        NightelfMale,
        NightelfFemale,
        DraeneiMale,
        DraeneiFemale,
        OrcMale,
        OrcFemale,
        TrollMale,
        TrollFemale,
        TaurenMale,
        TaurenFemale,
        BloodelfMale,
        BloodelfFemale
    };

    static constexpr NameRaceAndGender CombineRaceAndGender(uint8 race, uint8 gender);

    RandomPlayerbotFactory() {};
    virtual ~RandomPlayerbotFactory() {}

    Player* CreateRandomBot(WorldSession* session, uint8 cls, std::unordered_map<NameRaceAndGender, std::vector<std::string>>& names);
    static void CreateRandomBots();
    // CoaWorldPopulation (rerolls): the classes a new bot may have here (CreateRandomBots' own choice, Death Knights left out:
    // they start at 55), and one character made and saved while the realm runs; 0: not made. World thread.
    static std::vector<uint8> CoaBirthClasses();
    static uint32 CoaCreateCharacter(uint32 accountId, uint8 cls,
                                     std::unordered_map<NameRaceAndGender, std::vector<std::string>>& names);
    static std::string const CreateRandomGuildName();
    static uint32 CalculateTotalAccountCount();
    static uint32 CalculateAvailableCharsPerAccount();

    // Arena team management
    // drawn: by the pass that fills the teams; without it, nothing while that pass runs (AiPlayerbot.RandomBotJoinBG).
    static void AssignBotToArenaTeam(Player* bot, bool drawn = false);
    // The teams this server has bots for (CoaArenaRules::There), and those of them that play the matches of bots
    // (Playing).
    // ours: the format is at our default count, its teams are shared out by side (CoaArenaRules::Place); a count of the
    // server owner's own is made whole. bots: those online of the arena level, Alliance then Horde.
    static void SetArenaTeamTargets(CoaArenaRules::Teams const& there, CoaArenaRules::Teams const& playing, bool ours2v2,
                                    bool ours3v3, std::array<uint32, 2> const& bots);
    // The teams that are to play the matches of bots.
    static uint32 ArenaTeamShare(ArenaType type);
    static uint32 ArenaTeamTarget(ArenaType type);
    static uint32 ArenaTeamMinLevel();
    static void DeleteBotArenaTeams();
    // The places left for bots of that side in the teams of bots, those still to make included (AiPlayerbot.RandomBotArenaTeam*Count).
    static uint32 MissingArenaSeats(TeamId side);
    // Whether the bot is in an arena team. The 2v2, 3v3 and 5v5 slots only: the core's MAX_ARENA_SLOT is 4, and the
    // fourth reads the field that follows them, the honor points, so a bot with honor passed for a team member.
    // Its own team of the rated solo queue is none.
    static bool InArenaTeam(Player* bot);
    // Whether its arena team plays or fills up. One in another team is free for the rest. Any thread.
    static bool KeptForArena(Player* bot);
    static bool IsPersonalArenaTeam(ArenaTeam* team, std::string const& captain);
    static uint32 GetBotArenaTeamCount(ArenaType type);
    // The full teams of bots that play the matches between bots, and the others, which only play against a player: those
    // with the most members online first.
    static std::vector<ArenaTeam*> ArenaTeamsToPlay(ArenaType type);
    static std::vector<ArenaTeam*> ArenaTeamsForPlayers(ArenaType type);
    static void LoadArenaTeamData();
    static bool IsBotArenaTeam(ArenaTeam const* team);
    static bool HasPlayerMember(ArenaTeam* team);
    // Whether a player is in the bot's group, offline or not. World thread.
    static bool GroupedWithPlayer(Player* bot);
    // A character deleted for good: a team it led with a player in it goes to that player.
    static void PassArenaTeams(ObjectGuid deleted);

private:
    friend class ArenaTeamAssignOperation;

    static bool IsValidRaceClassCombination(uint8 race, uint8 class_, uint32 expansion);
    std::string const CreateRandomBotName(NameRaceAndGender raceAndGender);

    static void AssignBotToArenaTeamInternal(Player* bot);
    static void CollectJoinableBotArenaTeams(ArenaType type, TeamId faction, std::vector<ArenaTeam*>& out);
    static bool DisbandBotArenaTeam(ArenaTeam* team);
    static void CreateBotArenaTeam(Player* bot, ArenaType type);
    static std::string CreateRandomArenaTeamName();

    static inline std::vector<std::string> _availableArenaTeamNames;
    static inline std::map<ArenaType, std::vector<uint32>> _botArenaTeamRegistry;
    static std::vector<CoaArenaRules::Format> ArenaFormats(std::array<std::vector<ArenaTeam*>, 3>& teams);
    static uint32 NewArenaTeams(ArenaType type, TeamId side);
    static inline std::map<ArenaType, uint32> _configTargets;
    static inline std::map<ArenaType, uint32> _teamTargets;
    static inline std::map<ArenaType, std::array<uint32, 2>> _sideTargets;  // the formats at our default count
    static inline std::array<uint32, 2> _sideSeats{};                       // half of the bots of each side
    static inline std::mutex _idleTeamsLock;
    static inline std::unordered_set<uint32> _idleTeams;  // incomplete and no longer filled, or only for the players
    static std::vector<ArenaTeam*> WholeArenaTeams(ArenaType type);
    static inline std::map<ArenaType, uint32> _teamShares;
    static inline std::map<ArenaType, std::unordered_set<uint32>> _playingTeams;
    static inline std::unordered_map<uint32, uint32> _awayPasses;  // of those, the ones with a member offline
};

#endif
