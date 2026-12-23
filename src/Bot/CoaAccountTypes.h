#ifndef _PLAYERBOT_COAACCOUNTTYPES_H
#define _PLAYERBOT_COAACCOUNTTYPES_H

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <unordered_map>
#include <utility>

// CoA 3.5.2: the bot account types (playerbots_account_type), kept in memory. IsAddclassBot asks for one at every
// experience gain of a bot, from the map threads; each question was a blocking query to the database.
// AssignAccountTypes is the only writer of the table once the accounts exist, and it stores what it wrote here.
class CoaAccountTypes
{
public:
    // Replaces the whole content. The map is built before the lock is taken, the readers wait for the swap only.
    void Store(std::map<std::uint32_t, std::uint8_t> const& types)
    {
        std::unordered_map<std::uint32_t, std::uint8_t> next(types.begin(), types.end());
        std::unique_lock lock(_mutex);
        std::swap(_types, next);
        _loaded = true;
    }

    // One account made while the realm runs (CoaWorldPopulation).
    void Set(std::uint32_t accountId, std::uint8_t accountType)
    {
        std::unique_lock lock(_mutex);
        _types[accountId] = accountType;
    }

    // Nothing before the first Store: the caller asks the database. Afterwards an account without a row has no type,
    // not even 0 (unassigned), as the query answered.
    std::optional<bool> Is(std::uint32_t accountId, std::uint8_t accountType) const
    {
        std::shared_lock lock(_mutex);
        if (!_loaded)
            return std::nullopt;

        auto const it = _types.find(accountId);
        return it != _types.end() && it->second == accountType;
    }

private:
    mutable std::shared_mutex _mutex;
    std::unordered_map<std::uint32_t, std::uint8_t> _types;
    bool _loaded = false;
};

#endif
