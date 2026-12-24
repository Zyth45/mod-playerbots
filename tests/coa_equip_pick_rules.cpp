// CoA 3.3.1: the copy of an item that scored as an upgrade is the one put on (CoaEquipPickRules.h).
#include "CoaEquipPickRules.h"

#include <cassert>

using namespace CoaEquipPickRules;

namespace
{
// The rings of a level 60 Valkyrie bot (bench of 24/12), scored as the calculator does: item level times the stats,
// with the weights of that spec (Strength 1.78, hit 2.3, Stamina 0.1).
struct Ring
{
    float itemLevel, strength, hit, stamina, resilience;
};
constexpr float Score(Ring const& ring, float resilienceWeight)
{
    return ring.itemLevel * (ring.strength * 1.78f + ring.hit * 2.3f + ring.stamina * 0.1f +
                             ring.resilience * resilienceWeight);
}
constexpr Ring PROTECTOR_63{63.0f, 12.0f, 0.0f, 10.0f, 12.0f};  // 19514
constexpr Ring PROTECTOR_53{53.0f, 10.0f, 0.0f, 8.0f, 4.0f};    // 19516
constexpr Ring EBONCRYPT{59.0f, 7.0f, 9.0f, 8.0f, 0.0f};        // 410173

constexpr int Beaten(Ring const& fresh, Ring const& first, Ring const& second, float resilienceWeight)
{
    return BeatenOfTwo(Score(fresh, resilienceWeight), Score(first, resilienceWeight), Score(second, resilienceWeight));
}
}  // namespace

int main()
{
    // Farza (bench C2): two Lesser Magic Wands in the bags, only the second (13037) beats the worn Greater one.
    auto c = Chosen({{11287, false}, {2559, false}, {11287, true}});
    assert(c.size() == 1 && c.at(11287) == 2);  // the copy that scored, not the first one of that id
    c = Chosen({{11287, true}, {11287, true}});
    assert(c.at(11287) == 0);
    c = Chosen({{11287, false}, {11288, false}});
    assert(c.empty());  // nothing better: nothing put on
    c = Chosen({{11287, true}, {11288, true}});
    assert(c.size() == 2 && c.at(11288) == 1);

    // Two rings worn: the worse of those the new one beats goes.
    static_assert(BeatenOfTwo(3, 1, 2) == 0 && BeatenOfTwo(3, 2, 1) == 1 && BeatenOfTwo(3, 2, 2) == 0);
    static_assert(BeatenOfTwo(2, 1, 3) == 0 && BeatenOfTwo(2, 3, 1) == 1);
    static_assert(BeatenOfTwo(1, 2, 3) == -1 && BeatenOfTwo(1, 1, 1) == -1);

    // The PvP bot wore 19514 and 410173, with 19516 in its bags. The slot was chosen with the PvE weight: the best of
    // the three went to the bags and could not come back.
    static_assert(Beaten(PROTECTOR_53, PROTECTOR_63, EBONCRYPT, PVE_RESILIENCE_WEIGHT) == 0);
    static_assert(Beaten(PROTECTOR_63, PROTECTOR_53, EBONCRYPT, PVE_RESILIENCE_WEIGHT) == -1);
    // With the PvP weight, as the usage: 410173 makes room, and a bot already caught puts 19514 back on.
    static_assert(Beaten(PROTECTOR_53, PROTECTOR_63, EBONCRYPT, PVP_RESILIENCE_WEIGHT) == 1);
    static_assert(Beaten(PROTECTOR_63, PROTECTOR_53, EBONCRYPT, PVP_RESILIENCE_WEIGHT) == 1);
    static_assert(Beaten(EBONCRYPT, PROTECTOR_63, PROTECTOR_53, PVP_RESILIENCE_WEIGHT) == -1);  // and it is stable
    return 0;
}
