// CoA 3.7: the pieces a bot bought outlive the changes between its PvP and its PvE gear (CoaKeptGearRules.h).
#include "CoaKeptGearRules.h"
#include "CoaWorldBgSimRules.h"

#include <algorithm>
#include <cassert>
#include <map>
#include <random>
#include <vector>

using namespace CoaKeptGearRules;

namespace
{
struct Ware
{
    int id;
    std::uint32_t group;
    std::uint32_t honor;
    float pvp, pve;
    float Score(bool isPvp) const { return isPvp ? pvp : pve; }
};
constexpr std::uint32_t RING = 11, CHEST = 5, CLOAK = 16;
std::uint32_t SlotsOf(std::uint32_t group) { return group == RING ? 2 : 1; }

// Item 0 is an empty slot; the factory's pieces are above 1000.
struct Bot
{
    std::map<std::uint32_t, std::vector<Ware>> worn;
    std::vector<Ware> bags, kept;
    int sold = 0;

    bool Holds(int id) const
    {
        auto const same = [id](Ware const& ware) { return ware.id == id; };
        if (std::any_of(bags.begin(), bags.end(), same))
            return true;
        for (auto const& [group, slots] : worn)
            if (std::any_of(slots.begin(), slots.end(), same))
                return true;
        return false;
    }
    bool IsKept(int id) const
    {
        return std::any_of(kept.begin(), kept.end(), [id](Ware const& ware) { return ware.id == id; });
    }
    void Review()
    {
        std::vector<Piece> pieces;
        for (Ware const& ware : kept)
            pieces.push_back({ ware.group, ware.pvp, ware.pve });
        std::vector<bool> const needed = Needed(pieces, SlotsOf);
        std::vector<Ware> left;
        for (std::size_t i = 0; i < kept.size(); ++i)
            if (needed[i])
                left.push_back(kept[i]);
        kept = left;
    }
    // Whatever is not kept leaves the bags at once: sold, disenchanted or emptied by the upkeep.
    void EmptyBags()
    {
        sold += int(std::erase_if(bags, [this](Ware const& ware) { return ware.id && !IsKept(ware.id); }));
    }
    int Lowest(std::uint32_t group, bool pvp) const
    {
        std::vector<float> scores;
        for (Ware const& ware : worn.at(group))
            scores.push_back(ware.Score(pvp));
        return int(std::min_element(scores.begin(), scores.end()) - scores.begin());
    }
};
}  // namespace

int main()
{
    // Two rings are worn: the two best of each profile stay, the one beaten in both goes.
    std::vector<Piece> const rings = { { RING, 6701, -859 }, { RING, 2470, 350 }, { RING, 2004, 2004 }, { RING, 100, 90 } };
    assert(Needed(rings, SlotsOf) == (std::vector<bool>{ true, true, true, false }));
    // One chest a profile: the PvE one is not beaten by a PvP one that is worse in PvE.
    assert(Needed({ { CHEST, 900, -50 }, { CHEST, 300, 280 } }, SlotsOf) == (std::vector<bool>{ true, true }));
    assert(Needed({ { CHEST, 300, 280 }, { CHEST, 900, 290 } }, SlotsOf) == (std::vector<bool>{ false, true }));
    // Another group never counts; a piece worth nothing in either profile goes; a tie keeps the first.
    assert(Needed({ { CHEST, 300, 280 }, { CLOAK, 900, 290 } }, SlotsOf) == (std::vector<bool>{ true, true }));
    assert(Needed({ { CHEST, 0, -5 } }, SlotsOf) == (std::vector<bool>{ false }));
    assert(Needed({ { CHEST, 300, 280 }, { CHEST, 300, 280 } }, SlotsOf) == (std::vector<bool>{ true, false }));
    assert(Needed({}, SlotsOf).empty());

    // It goes back in place of the lowest piece it beats, never of a better one.
    assert(SlotToTake(50, { 60, 40 }) == 1 && SlotToTake(50, { 30, 40 }) == 0);
    assert(SlotToTake(50, { 60, 70 }) == -1 && SlotToTake(50, { 50 }) == -1);
    assert(SlotToTake(50, { 0 }) == 0 && SlotToTake(-3, { 0 }) == -1 && SlotToTake(50, {}) == -1);

    // Grouped with a player of item level 60, a piece of 78 waits; alone it does not.
    assert(!FitsGroup(78, 60) && FitsGroup(60, 60) && FitsGroup(78, 0));

    // Bought only if it would be kept.
    assert(!WouldKeep({ { CHEST, 900, 290 } }, { CHEST, 300, 280 }, SlotsOf));
    assert(WouldKeep({ { CHEST, 900, 290 } }, { CHEST, 300, 295 }, SlotsOf) && WouldKeep({}, { CHEST, 300, 280 }, SlotsOf));

    // The honor trinkets of a level 60 bot (Talisman of Arathor 21119, 21118, 21117, 20071 and an insignia): at each change
    // to PvP the factory puts a trinket of no score in the first slot, where nothing is put back. The shop sees that weak
    // slot and offers what the two best, one of them in the bags, already beat. Without WouldKeep: bought, released and
    // destroyed at each change.
    for (bool const asked : { false, true })
    {
        std::vector<Piece> const shop = { { RING, 330, 330 }, { RING, 430, 430 }, { RING, 530, 530 }, { RING, 630, 630 },
                                          { RING, 600, 1 } };
        std::vector<int> kept;
        std::vector<int> times(shop.size(), 0);
        auto const pieces = [&]()
        {
            std::vector<Piece> of;
            for (int id : kept)
                of.push_back(shop[id]);
            return of;
        };
        for (int change = 0; change < 100; ++change)
        {
            float first = 1.0f;  // the factory's trinket
            for (int id = 0; id < int(shop.size()); ++id)
            {
                if (std::find(kept.begin(), kept.end(), id) != kept.end() || shop[id].pvp < 1.1f * first ||
                    (asked && !WouldKeep(pieces(), shop[id], SlotsOf)))
                    continue;
                ++times[id];
                first = shop[id].pvp;
                kept.push_back(id);
                std::vector<bool> const needed = Needed(pieces(), SlotsOf);
                std::vector<int> left;
                for (std::size_t i = 0; i < kept.size(); ++i)
                    if (needed[i])
                        left.push_back(kept[i]);
                kept = left;
            }
        }
        int const most = *std::max_element(times.begin(), times.end());
        assert(asked ? most == 1 : most > 50);
    }

    // Honor without end and 400 changes of gear, for 50 bots: no piece is bought twice, none the bot keeps is lost, the
    // purchases stop, and it never keeps more than two sets.
    std::mt19937 rng(24);
    auto const between = [&rng](int low, int high) { return float(std::uniform_int_distribution<int>(low, high)(rng)); };
    for (int run = 0; run < 50; ++run)
    {
        std::vector<Ware> shop;
        for (int id = 1; id <= 60; ++id)
        {
            std::uint32_t const group = id % 3 == 0 ? RING : id % 3 == 1 ? CHEST : CLOAK;
            float const stats = between(100, 1000), resilience = between(0, 100);
            shop.push_back({ id, group, std::uint32_t(between(300, 40000)), stats + 7 * resilience, stats - 3 * resilience });
        }
        Bot bot;
        bot.worn = { { RING, std::vector<Ware>(2) }, { CHEST, std::vector<Ware>(1) }, { CLOAK, std::vector<Ware>(1) } };
        std::vector<int> bought;
        int lastPurchase = 0, factoryId = 1000;
        for (int change = 0; change < 400; ++change)
        {
            bool const pvp = change % 2 == 0;
            // The factory: any piece 1.2 times better than the one worn, the old one to the bags (CoaUpdateGear).
            for (auto& [group, slots] : bot.worn)
                for (Ware& worn : slots)
                {
                    float const stats = between(100, 900), resilience = pvp ? between(0, 80) : 0.0f;
                    Ware const made{ ++factoryId, group, 0, stats + 7 * resilience, stats - 3 * resilience };
                    if (made.Score(pvp) >= 1.2f * worn.Score(pvp))
                    {
                        bot.bags.push_back(worn);
                        worn = made;
                    }
                }
            bot.Review();
            // PutBack, the best first.
            std::vector<Ware> waiting;
            for (Ware const& ware : bot.bags)
                if (ware.id && bot.IsKept(ware.id))
                    waiting.push_back(ware);
            std::stable_sort(waiting.begin(), waiting.end(),
                             [pvp](Ware const& a, Ware const& b) { return a.Score(pvp) > b.Score(pvp); });
            for (Ware const& ware : waiting)
            {
                std::vector<float> scores;
                for (Ware const& worn : bot.worn[ware.group])
                    scores.push_back(worn.Score(pvp));
                int const slot = SlotToTake(ware.Score(pvp), scores);
                if (slot < 0)
                    continue;
                std::erase_if(bot.bags, [&ware](Ware const& other) { return other.id == ware.id; });
                bot.bags.push_back(bot.worn[ware.group][slot]);
                bot.worn[ware.group][slot] = ware;
            }
            std::erase_if(bot.bags, [&](Ware const& ware) { return !bot.IsKept(ware.id); });
            for (Ware const& ware : bot.kept)
                assert(bot.Holds(ware.id));

            // Three pieces a visit at most.
            for (int purchase = 0; purchase < 3; ++purchase)
            {
                std::vector<CoaWorldBgSimRules::HonorPiece> offers;
                std::vector<Ware> wares;
                std::vector<Piece> kept;
                for (Ware const& ware : bot.kept)
                    kept.push_back({ ware.group, ware.pvp, ware.pve });
                for (Ware const& ware : shop)
                    if (!bot.Holds(ware.id) && WouldKeep(kept, { ware.group, ware.pvp, ware.pve }, SlotsOf))
                    {
                        Ware const& worn = bot.worn[ware.group][bot.Lowest(ware.group, pvp)];
                        offers.push_back({ ware.honor, ware.Score(pvp) - worn.Score(pvp) });
                        wares.push_back(ware);
                    }
                int const pick = CoaWorldBgSimRules::PickHonorPiece(offers, 75000, 9, [&](int i)
                {
                    float const worn = bot.worn[wares[i].group][bot.Lowest(wares[i].group, pvp)].Score(pvp);
                    return wares[i].Score(pvp) >= 1.1f * worn;
                });
                if (pick < 0)
                    break;
                Ware const& ware = wares[pick];
                assert(std::find(bought.begin(), bought.end(), ware.id) == bought.end());  // never twice
                bought.push_back(ware.id);
                lastPurchase = change;
                int const slot = bot.Lowest(ware.group, pvp);
                bot.bags.push_back(bot.worn[ware.group][slot]);
                bot.worn[ware.group][slot] = ware;
                bot.kept.push_back(ware);
                bot.Review();
            }
            bot.EmptyBags();
            for (Ware const& ware : bot.kept)
                assert(bot.Holds(ware.id));
            assert(bot.kept.size() <= 8);
        }
        assert(!bought.empty() && lastPurchase < 200);
    }
    return 0;
}
