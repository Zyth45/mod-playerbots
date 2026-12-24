#include "CoaWorldRaidSimRules.h"
#include "CoaWorldSimGuildRules.h"

#include <cassert>
#include <cstdint>
#include <vector>

using namespace CoaWorldSimGuildRules;

namespace
{
struct Bot
{
    uint32_t id, guild;
    bool operator==(Bot const& o) const { return id == o.id; }
};
uint32_t GuildOf(Bot const& b) { return b.guild; }
}  // namespace

int main()
{
    // No guild with 3 free bots: no guild run, the order stays.
    std::vector<Bot> const few = { { 1, 0 }, { 2, 7 }, { 3, 7 }, { 4, 9 }, { 5, 0 } };
    assert(PickGuild(few, GuildOf, GUILD_DUNGEON_MIN, 0) == 0);
    assert(GuildFirst(few, GuildOf, 0) == few);

    // Guild 7 (3 bots) and guild 9 (5 bots) both qualify; the draw is per guild, not per bot: two turns each in four.
    std::vector<Bot> const list = { { 1, 9 }, { 2, 7 }, { 3, 0 }, { 4, 9 }, { 5, 7 }, { 6, 9 },
                                    { 7, 7 }, { 8, 9 }, { 9, 9 }, { 10, 4 } };
    assert(PickGuild(list, GuildOf, 3, 0) == 9 && PickGuild(list, GuildOf, 3, 1) == 7);
    assert(PickGuild(list, GuildOf, 3, 2) == 9 && PickGuild(list, GuildOf, 3, 3) == 7);
    assert(PickGuild(list, GuildOf, 4, 1) == 9 && PickGuild(list, GuildOf, 6, 1) == 0);
    assert(PickGuild(std::vector<Bot>{}, GuildOf, 3, 5) == 0);

    // The guild first, each part in its order; the others still there to fill the group.
    std::vector<Bot> const g7 = GuildFirst(list, GuildOf, 7);
    assert(g7.size() == list.size() && g7[0].id == 2 && g7[1].id == 5 && g7[2].id == 7 && g7[3].id == 1 && g7[9].id == 10);
    assert(CountOf(g7, GuildOf, 7) == 3 && CountOf(g7, GuildOf, 0) == 0);

    // A raid: 10 seats, guild 3 has 6 at the item level (one more locked, one below), drawn first; others fill.
    using namespace CoaWorldRaidSimRules;
    std::vector<RaidCandidate> raid;
    for (uint32_t i = 1; i <= 6; ++i)
        raid.push_back({ i, 60, false, 3 });
    raid.push_back({ 7, 60, true, 3 });
    raid.push_back({ 8, 50, false, 3 });
    for (uint32_t i = 20; i < 30; ++i)
        raid.push_back({ i, 62, false, i % 2 ? 5u : 0u });
    uint32_t guild = 99;
    std::vector<uint32_t> const out = PickRaiders(raid, 58, false, 10, GUILD_RAID_MIN, 0, &guild);
    assert(guild == 3 && out.size() == 10);
    assert((std::vector<uint32_t>(out.begin(), out.begin() + 6) == std::vector<uint32_t>{ 1, 2, 3, 4, 5, 6 }));
    assert(out[6] == 20 && out[9] == 23);
    // Zul'Gurub (the best first): guilds 5 and 3 both qualify, in that order; drawn 3, it goes first, its locked and
    // low bots never.
    assert(PickRaiders(raid, 58, true, 10, GUILD_RAID_MIN, 0, &guild)[0] == 21 && guild == 5);
    std::vector<uint32_t> const best = PickRaiders(raid, 58, true, 10, GUILD_RAID_MIN, 1, &guild);
    assert(guild == 3 && best[0] == 1 && std::count(best.begin(), best.end(), 7u) == 0 &&
           std::count(best.begin(), best.end(), 8u) == 0);
    // Off (guildMin 0): as before.
    assert(PickRaiders(raid, 58, false, 3, 0, 0, &guild) == (std::vector<uint32_t>{ 1, 2, 3 }) && guild == 0);
    // Guild 5 alone has 5 (21, 23, 25, 27, 29), guild 3 is out at 70: guild 5 drawn.
    assert(PickRaiders(raid, 61, false, 10, GUILD_RAID_MIN, 0, &guild)[0] == 21 && guild == 5);
    return 0;
}
