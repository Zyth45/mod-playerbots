#include "CoaBlackrockCavernsRules.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <utility>
#include <vector>

using namespace CoaBlackrockCavernsRules;

static void RomoggRules()
{
    // No chains: nothing to do, with or without a cast.
    assert(Romogg(false, false, false, false, 0) == RomoggOrder::NONE);
    assert(Romogg(false, false, false, true, 5000) == RomoggOrder::NONE);
    // The chains stand: break them, before the cast and during it, for as long as the bot is held.
    assert(Romogg(true, true, true, false, 0) == RomoggOrder::BREAK_CHAINS);
    assert(Romogg(true, true, true, true, 5000) == RomoggOrder::BREAK_CHAINS);
    assert(Romogg(true, true, true, true, 500) == RomoggOrder::BREAK_CHAINS);
    // A bot that is free helps the others, then leaves in time.
    assert(Romogg(true, true, false, true, 5000) == RomoggOrder::BREAK_CHAINS);
    assert(Romogg(true, true, false, true, 2000) == RomoggOrder::LEAVE_CHAINS);
    // Broken: back to Rom'ogg for most of his long cast, away from the spot at its end.
    assert(Romogg(false, true, false, true, 12500) == RomoggOrder::NONE);
    assert(Romogg(false, true, false, true, 4000) == RomoggOrder::LEAVE_CHAINS);
    assert(Romogg(false, true, false, false, 0) == RomoggOrder::NONE);
    static_assert(CHAINS_SAFE > 3.0f && CHAINS_STEP_OUT > CHAINS_SAFE);
}

static void KarshRules()
{
    // Cold: drag him across the fountain, and let him stand in it until the first stack.
    assert(KarshTank(0, 0, 12.0f) == KarshOrder::CROSS);
    assert(KarshTank(0, 0, 4.0f) == KarshOrder::WAIT);
    // Hot: out of it, then fight where he stands.
    assert(KarshTank(1, 17000, 4.0f) == KarshOrder::STEP_OUT);
    assert(KarshTank(1, 15000, 12.0f) == KarshOrder::NONE);
    // The stacks run out: once more through it, unless they already hurt too much.
    assert(KarshTank(2, 6000, 12.0f) == KarshOrder::CROSS);
    assert(KarshTank(KARSH_MAX_STACKS, 6000, 12.0f) == KarshOrder::NONE);
    assert(KarshTank(0, 0, 12.0f) == KarshOrder::CROSS);  // they ran out: from the start

    // The eruption: only when it is about to come, and not while Karsh is taken through the fountain.
    assert(GrateErupts(4, 2000, 12.0f));
    assert(!GrateErupts(4, 9000, 12.0f));
    assert(!GrateErupts(2, 2000, 4.0f));
    assert(!GrateErupts(0, 0, 12.0f));
    static_assert(GRATE_SAFE > 10.0f && GRATE_STEP_OUT > GRATE_SAFE && KARSH_CLEAR > FOUNTAIN_HEAT);
}

// Corla's room, a quarter of a second at a time: who is in which beam, what rises. A bot takes `walk` seconds to
// reach a beam and decides twice a second.
struct Room
{
    bool heroic;
    std::vector<Member> members;
    std::vector<float> fadesAt;
    std::vector<std::pair<int, float>> going;  // beam (-1: aside), arrival
    float stepOut = 0.5f;   // seconds from the order to leave to being out
    float diesAt = -1.0f;   // the second bot
    float passesEvery = 0.0f;  // the last member is a player who crosses a beam, one after the other, for a second
    std::vector<uint32_t> zealots;
    std::vector<float> zealotFadesAt;
    int risen = 0;
    float firstRisen = 0.0f;
    int turned = 0;
    uint32_t most = 0;

    void Run(float walk, float seconds)
    {
        uint32_t const rate = heroic ? 2 : 1;
        for (int step = 0; step < int(seconds * 4); ++step)
        {
            float const now = step * 0.25f;
            if (now == diesAt)
            {
                members.erase(members.begin() + 2);
                fadesAt.erase(fadesAt.begin() + 2);
                going.erase(going.begin() + 2);
            }
            if (passesEvery > 0.0f)
                members.back().beam = now >= passesEvery && std::fmod(now, passesEvery) < 1.0f
                                          ? int(now / passesEvery) % int(zealots.size())
                                          : -1;
            for (size_t i = 0; i < members.size(); ++i)
                if (members[i].stacks && now > fadesAt[i])
                    members[i].stacks = 0;
            for (size_t beam = 0; beam < zealots.size(); ++beam)
            {
                if (zealots[beam] && now > zealotFadesAt[beam])
                    zealots[beam] = 0;
                size_t taker = members.size();
                for (size_t i = 0; i < members.size() && taker == members.size(); ++i)
                    if (members[i].beam == int(beam))
                        taker = i;
                if (taker < members.size())
                {
                    members[taker].stacks += rate;
                    fadesAt[taker] = now + 15.0f;
                    most = std::max(most, members[taker].stacks);
                    if (members[taker].stacks >= 100)
                    {
                        ++turned;
                        members[taker].stacks = 0;
                    }
                    continue;
                }
                zealots[beam] += rate;
                zealotFadesAt[beam] = now + 15.0f;
                if (zealots[beam] < 100)
                    continue;
                if (!risen++)
                    firstRisen = now;
                zealots.erase(zealots.begin() + beam);
                zealotFadesAt.erase(zealotFadesAt.begin() + beam);
                for (size_t i = 0; i < members.size(); ++i)
                {
                    if (members[i].beam > int(beam))
                        --members[i].beam;
                    else if (members[i].beam == int(beam))
                        members[i].beam = -1;
                    if (going[i].first > int(beam))
                        --going[i].first;
                    else if (going[i].first == int(beam))
                        going[i] = { -1, -1.0f };
                    if (members[i].going > int(beam))
                        --members[i].going;
                    else if (members[i].going == int(beam))
                        members[i].going = -1;
                }
                --beam;
            }
            if (step % 2 == 0)
            {
                std::vector<BeamOrder> orders;
                for (size_t i = 0; i < members.size(); ++i)
                    orders.push_back(Corla(i, members, zealots, heroic));
                for (size_t i = 0; i < members.size(); ++i)
                {
                    if (!members[i].bot)
                        continue;
                    if (orders[i].action == BeamAction::LEAVE && (going[i].second < 0.0f || going[i].first >= 0))
                        going[i] = { -1, now + stepOut };
                    else if (orders[i].action == BeamAction::ENTER &&
                             (going[i].second < 0.0f || going[i].first != orders[i].beam))
                        going[i] = { orders[i].beam, now + walk };
                    else if (orders[i].action == BeamAction::HOLD)
                        going[i] = { -1, -1.0f };
                    members[i].going = orders[i].action == BeamAction::ENTER ? orders[i].beam : -1;
                }
            }
            for (size_t i = 0; i < members.size(); ++i)
                if (going[i].second >= 0.0f && now >= going[i].second)
                {
                    members[i].beam = going[i].first;
                    going[i] = { -1, -1.0f };
                }
        }
    }
};

static Room MakeRoom(bool heroic, int bots)
{
    Room room;
    room.heroic = heroic;
    room.members.push_back({ 1, ROLE_TANK, true, 0, -1 });
    for (int i = 0; i < bots; ++i)
        room.members.push_back({ uint64_t(10 + i), i == 0 ? ROLE_HEALER : ROLE_RANGED, true, 0, -1 });
    room.fadesAt.assign(room.members.size(), 0.0f);
    room.going.assign(room.members.size(), { -1, -1.0f });
    room.zealots.assign(heroic ? 3 : 2, 0);
    room.zealotFadesAt.assign(room.zealots.size(), 0.0f);
    return room;
}

static void CorlaRules()
{
    // The line, as the core reads it: between the source and the zealot, within 1.5 yards.
    assert(InBeam(Project(0, 0, 0, 70, 1.0f, 66)));
    assert(!InBeam(Project(0, 0, 0, 70, 2.0f, 66)));
    assert(!InBeam(Project(0, 0, 0, 70, 0.0f, 75)));   // behind the zealot
    assert(!InBeam(Project(0, 0, 0, 70, 0.0f, -5)));   // behind the source
    assert(Project(0, 0, 0, 70, -3.0f, 10).aside > 0); // left of the line

    // Two beams call: the two ranged go, the healer and the tank stay; the player is never sent.
    std::vector<Member> const group = {
        { 1, ROLE_TANK, true, 0, -1 }, { 2, ROLE_HEALER, true, 0, -1 }, { 9, ROLE_RANGED, true, 0, -1 },
        { 4, ROLE_RANGED, true, 0, -1 }, { 3, ROLE_RANGED, false, 0, -1 } };
    std::vector<uint32_t> const both = { 40, 40 };
    assert(Corla(3, group, both, false).action == BeamAction::ENTER && Corla(3, group, both, false).beam == 0);
    assert(Corla(2, group, both, false).action == BeamAction::ENTER && Corla(2, group, both, false).beam == 1);
    for (size_t i : { 0, 1, 4 })
        assert(Corla(i, group, both, false).action == BeamAction::NONE);
    // Not yet, and not a bot that still has stacks to lose.
    assert(Corla(3, group, { 39, 39 }, false).action == BeamAction::NONE);
    std::vector<Member> marked = group;
    marked[3].stacks = 10;
    assert(Corla(3, marked, both, false).action == BeamAction::NONE);

    // In the beam: until the zealot is clean, never past BEAM_LEAVE; a tank steps out early.
    std::vector<Member> inside = group;
    inside[3].beam = 0;
    inside[3].stacks = 30;
    assert(Corla(3, inside, both, false).action == BeamAction::HOLD);
    assert(Corla(3, inside, { 0, 40 }, false).action == BeamAction::LEAVE);
    inside[3].stacks = BEAM_LEAVE;
    assert(Corla(3, inside, both, false).action == BeamAction::LEAVE);
    inside[0].beam = 1;
    inside[0].stacks = BEAM_TANK_LEAVE;
    assert(Corla(0, inside, both, false).action == BeamAction::LEAVE);

    // Heroic: the one that called for relief goes as soon as the next one is there, or it would miss the turn after.
    std::vector<Member> relay = group;
    relay[3].beam = 0;
    relay[3].stacks = BEAM_CALL_RELIEF + 8;
    assert(Corla(3, relay, both, true).action == BeamAction::HOLD);
    relay[2].beam = 0;
    assert(Corla(3, relay, both, true).action == BeamAction::LEAVE);
    assert(Corla(2, relay, both, true).action == BeamAction::HOLD);

    // Sent to the second beam, it crosses the first: it goes on, and nobody else is called for either of them.
    std::vector<Member> crossing = group;
    crossing[3].beam = 0;
    crossing[3].stacks = 2;
    crossing[3].going = 1;
    BeamOrder const on = Corla(3, crossing, { 10, 60 }, false);
    assert(on.action == BeamAction::ENTER && on.beam == 1);
    assert(Corla(2, crossing, { 10, 60 }, false).action == BeamAction::NONE);
    assert(Corla(2, crossing, { 60, 60 }, false).beam == 0);  // the one it only crosses still needs somebody
    // Arrived: it stays. Held up in the wrong beam: it gets out.
    crossing[3].beam = 1;
    assert(Corla(3, crossing, { 10, 60 }, false).action == BeamAction::HOLD);
    crossing[3].beam = 0;
    crossing[3].stacks = BEAM_LEAVE;
    assert(Corla(3, crossing, { 10, 60 }, false).action == BeamAction::LEAVE);

    // The bot that never got there is left out for a while: the next one goes, and it does not.
    std::vector<Member> held = group;
    std::vector<uint32_t> const first = { 60, 0 };
    size_t sent = held.size();
    for (size_t i = 0; i < held.size(); ++i)
        if (Corla(i, held, first, false).action == BeamAction::ENTER)
            sent = i;
    assert(sent < held.size());
    held[sent].excused = true;
    size_t others = 0;
    for (size_t i = 0; i < held.size(); ++i)
        others += Corla(i, held, first, false).action == BeamAction::ENTER;
    assert(others == 1 && Corla(sent, held, first, false).action == BeamAction::NONE);
    // With nobody else to send, it goes again rather than leave the beam alone.
    std::vector<Member> const alone = { held[sent] };
    assert(Corla(0, alone, first, false).action == BeamAction::ENTER);

    // Heroic, one bot clean and two beams that call: the zealot closest to rising first.
    std::vector<Member> const last = { { 1, ROLE_TANK, true, 0, -1 }, { 2, ROLE_RANGED, true, 0, -1 },
                                       { 3, ROLE_RANGED, true, 9, -1 }, { 4, ROLE_RANGED, true, 9, -1 } };
    assert(Corla(1, last, { 45, 90 }, true).beam == 1);
    assert(Corla(1, last, { 90, 45 }, true).beam == 0);

    // The healer: the last one called, only to a beam it still heals from, and out of it when they have moved away.
    std::vector<Member> healing = group;
    healing[2].stacks = 10;
    assert(Corla(1, healing, { 45, 90 }, false).beam == 0 && Corla(3, healing, { 45, 90 }, false).beam == 1);
    healing[1].reaches = 2;  // the second beam only: it goes to none, the ranged bot takes the most urgent
    assert(Corla(1, healing, { 45, 90 }, false).action == BeamAction::NONE);
    assert(Corla(3, healing, { 45, 90 }, false).beam == 1);
    healing[3].stacks = 10;
    assert(Corla(1, healing, { 90, 45 }, false).beam == 1);
    healing[1].beam = 1;
    healing[1].stacks = 20;
    assert(Corla(1, healing, { 10, 45 }, false).action == BeamAction::HOLD);
    healing[1].reaches = 1;
    assert(Corla(1, healing, { 10, 45 }, false).action == BeamAction::LEAVE);
    // Out of sight for a moment, behind a pillar: it goes on.
    assert(KeepsReach(0) && KeepsReach(BEAM_REACH_MS - 1) && !KeepsReach(BEAM_REACH_MS));
    // On its way when they move away: it gives up, and the next one is called.
    std::vector<Member> onWay = group;
    onWay[1].going = 0;
    assert(Corla(1, onWay, { 60, 0 }, false).action == BeamAction::ENTER);
    assert(Corla(3, onWay, { 60, 0 }, false).action == BeamAction::NONE);
    onWay[1].reaches = 0;
    assert(Corla(1, onWay, { 60, 0 }, false).action == BeamAction::NONE);
    assert(Corla(3, onWay, { 60, 0 }, false).beam == 0);

    // Three minutes. Normal: two bots besides the tank hold both beams, nobody turns.
    for (float walk : { 0.5f, 1.0f, 1.5f, 2.0f, 2.5f, 3.0f })
        for (float stepOut : { 0.5f, 1.0f, 1.5f })
        {
            for (int bots : { 2, 3, 4 })
            {
                Room room = MakeRoom(false, bots);
                room.stepOut = stepOut;
                room.Run(walk, 180.0f);
                assert(room.risen == 0 && room.turned == 0 && room.most < 90);
                // Nor with a player who runs through the beams now and then: nobody leaves for him.
                Room crossed = MakeRoom(false, bots);
                crossed.members.push_back({ 99, ROLE_RANGED, false, 0, -1 });
                crossed.fadesAt.push_back(0.0f);
                crossed.going.push_back({ -1, -1.0f });
                crossed.stepOut = stepOut;
                crossed.passesEvery = 20.0f;
                crossed.Run(walk, 180.0f);
                assert(crossed.risen == 0 && crossed.turned == 0 && crossed.most < 90);
            }
            // Heroic and Mythic: one zealot rises with four bots, two with three; nobody turns.
            for (int bots : { 3, 4 })
            {
                Room room = MakeRoom(true, bots);
                room.stepOut = stepOut;
                room.Run(walk, 180.0f);
                assert(room.risen == 5 - bots && room.turned == 0 && room.most < 95);
            }
            // The healer stays out of the beams: as with three bots, one zealot more rises, and nobody turns.
            Room away = MakeRoom(true, 4);
            away.members[1].reaches = 0;
            away.stepOut = stepOut;
            away.Run(walk, 180.0f);
            assert(away.risen == 2 && away.turned == 0 && away.most < 95);
            // One of the four dies: the beams it leaves are taken up again as far as the others can, and nobody turns.
            Room fallen = MakeRoom(true, 4);
            fallen.stepOut = stepOut;
            fallen.diesAt = 30.0f;
            fallen.Run(walk, 180.0f);
            assert(fallen.risen <= 3 && fallen.turned == 0 && fallen.most < 95);
        }
}

int main()
{
    // Time to go: a cast that ends early enough goes through, a longer one is dropped.
    assert(!DropsCast(600, CHAINS_LEAVE_CAST_MS) && DropsCast(800, CHAINS_LEAVE_CAST_MS));
    assert(!DropsCast(2000, BROKEN_LEAVE_CAST_MS) && DropsCast(2500, BROKEN_LEAVE_CAST_MS));
    RomoggRules();
    KarshRules();
    CorlaRules();
    return 0;
}
