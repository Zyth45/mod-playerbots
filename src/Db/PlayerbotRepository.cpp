/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "PlayerbotRepository.h"
#include "AiFactory.h"
#include "AiObjectContext.h"
#include "CoaSavedStrategiesRules.h"
#include "Engine.h"
#include "Player.h"

#include <memory>
#include <optional>

namespace
{
// The rows of the base, beside "co" and "nc". An older module does not know these keys and leaves them alone.
constexpr char const* COMBAT_BASE = "co base";
constexpr char const* NON_COMBAT_BASE = "nc base";

// The default strategies of the bot as it stands now, read off an engine of its own: its list is not touched.
std::vector<std::string> DefaultStrategies(PlayerbotAI* botAI, CoaSavedStrategies::Fight fight)
{
    Player* const bot = botAI->GetBot();
    AiObjectContext* const context = botAI->GetAiObjectContext();
    std::unique_ptr<Engine> const engine(fight == CoaSavedStrategies::Fight::Combat
                                             ? AiFactory::createCombatEngine(bot, botAI, context)
                                             : AiFactory::createNonCombatEngine(bot, botAI, context));
    return engine->GetStrategies();
}
}  // namespace

void PlayerbotRepository::Load(PlayerbotAI* botAI)
{
    ObjectGuid::LowType guid = botAI->GetBot()->GetGUID().GetCounter();

    PlayerbotsDatabasePreparedStatement* stmt = PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_SEL_DB_STORE);
    stmt->SetData(0, guid);
    if (PreparedQueryResult result = PlayerbotsDatabase.Query(stmt))
    {
        std::vector<std::string> values;
        std::optional<std::string> combat;
        std::optional<std::string> nonCombat;
        std::optional<CoaSavedStrategies::Names> combatBase;
        std::optional<CoaSavedStrategies::Names> nonCombatBase;
        do
        {
            Field* fields = result->Fetch();
            std::string const key = fields[0].Get<std::string>();
            std::string const value = fields[1].Get<std::string>();

            if (key == "value")
                values.push_back(value);
            else if (key == "co")
                combat = CoaSavedStrategies::WithoutRetired(value);
            else if (key == "nc")
                nonCombat = value;
            else if (key == COMBAT_BASE)
                combatBase = CoaSavedStrategies::Parse(value);
            else if (key == NON_COMBAT_BASE)
                nonCombatBase = CoaSavedStrategies::Parse(value);
            else if (key == "dead")
                botAI->ChangeStrategy(value, BOT_STATE_DEAD);
        } while (result->NextRow());

        // The saved list takes the place of the defaults the bot was just given, then the defaults that are new since
        // it was saved are added (CoaSavedStrategiesRules.h).
        auto const restore = [botAI](BotState state, CoaSavedStrategies::Fight fight, std::string const& saved,
                                     std::optional<CoaSavedStrategies::Names> const& base)
        {
            std::vector<std::string> const defaults = botAI->GetStrategies(state);
            botAI->ClearStrategies(state);
            botAI->ChangeStrategy("+chat", state);
            botAI->ChangeStrategy(saved, state);
            bool const avoidsAoe =
                botAI->HasStrategy(std::string(CoaSavedStrategies::AVOID_AOE), BOT_STATE_COMBAT);
            for (std::string const& name : CoaSavedStrategies::NewDefaults(
                     fight, defaults, CoaSavedStrategies::Parse(saved), base, avoidsAoe))
                botAI->ChangeStrategy("+" + name, state);
        };
        // Combat first: the non-combat list reads it.
        if (combat)
            restore(BOT_STATE_COMBAT, CoaSavedStrategies::Fight::Combat, *combat, combatBase);
        if (nonCombat)
            restore(BOT_STATE_NON_COMBAT, CoaSavedStrategies::Fight::NonCombat, *nonCombat, nonCombatBase);

        botAI->GetAiObjectContext()->GetUntypedValue("outfit list");

        botAI->GetAiObjectContext()->Load(values);
        botAI->ForgetOwedAvoidAoe();
    }
}

void PlayerbotRepository::Save(PlayerbotAI* botAI)
{
    ObjectGuid::LowType guid = botAI->GetBot()->GetGUID().GetCounter();

    Reset(botAI);

    PlayerbotsDatabasePreparedStatement* deleteStatement =
        PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_DEL_DB_STORE);
    deleteStatement->SetData(0, guid);
    PlayerbotsDatabase.Execute(deleteStatement);

    std::vector<std::string> data = botAI->GetAiObjectContext()->Save();
    for (std::vector<std::string>::iterator i = data.begin(); i != data.end(); ++i)
    {
        SaveValue(guid, "value", *i);
    }

    SaveValue(guid, "co", FormatStrategies("co", botAI->GetStrategies(BOT_STATE_COMBAT)));
    SaveValue(guid, "nc", FormatStrategies("nc", botAI->GetStrategies(BOT_STATE_NON_COMBAT)));
    SaveValue(guid, "dead", FormatStrategies("dead", botAI->GetStrategies(BOT_STATE_DEAD)));

    bool const inBattleground = botAI->GetBot()->InBattleground();
    auto const saveBase = [&](char const* key, CoaSavedStrategies::Fight fight)
    {
        SaveValue(guid, key, FormatStrategies(key, CoaSavedStrategies::BaseOf(
                                                       fight, DefaultStrategies(botAI, fight), inBattleground)));
    };
    saveBase(COMBAT_BASE, CoaSavedStrategies::Fight::Combat);
    saveBase(NON_COMBAT_BASE, CoaSavedStrategies::Fight::NonCombat);
}

std::string const PlayerbotRepository::FormatStrategies(std::string const /*type*/, std::vector<std::string> strategies)
{
    std::ostringstream out;
    for (std::vector<std::string>::iterator i = strategies.begin(); i != strategies.end(); ++i)
        out << "+" << (*i).c_str() << ",";

    std::string const res = out.str();
    return res.substr(0, res.size() - 1);
}

void PlayerbotRepository::Reset(PlayerbotAI* botAI)
{
    ObjectGuid::LowType guid = botAI->GetBot()->GetGUID().GetCounter();

    PlayerbotsDatabasePreparedStatement* stmt = PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_DEL_DB_STORE);
    stmt->SetData(0, guid);
    PlayerbotsDatabase.Execute(stmt);
}

void PlayerbotRepository::SaveValue(uint32 guid, std::string const key, std::string const value)
{
    PlayerbotsDatabasePreparedStatement* stmt = PlayerbotsDatabase.GetPreparedStatement(PLAYERBOTS_INS_DB_STORE);
    stmt->SetData(0, guid);
    stmt->SetData(1, key);
    stmt->SetData(2, value);
    PlayerbotsDatabase.Execute(stmt);
}
