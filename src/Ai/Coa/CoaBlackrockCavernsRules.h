/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// Blackrock Caverns (CoA dungeon, map 645, core: coa/CoABlackrockCaverns.cpp): what a bot does about the mechanics
// that kill the group or never end when nobody answers them. Plain functions, unit tested
// (tests/coa_blackrock_caverns_rules.cpp).

#ifndef PLAYERBOTS_COABLACKROCKCAVERNSRULES_H
#define PLAYERBOTS_COABLACKROCKCAVERNSRULES_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace CoaBlackrockCavernsRules
{
// ---- Rom'ogg Bonecrusher ----
// Chains of Woe pulls everyone to a chain creature and roots them for as long as it lives. The Skullcracker (12.5 s
// cast) starts within 4 s: ten times the health of anyone still rooted, 75% of it within 3 yards of the chains.
constexpr float CHAINS_SAFE = 6.0f;           // from the chains, outside the 3 yards with a margin
constexpr float CHAINS_STEP_OUT = 8.0f;       // where the bot goes
constexpr int32_t CHAINS_LEAVE_CAST_MS = 2500;  // a bot that is free leaves living chains this late in the cast
constexpr int32_t BROKEN_LEAVE_CAST_MS = 4000;  // and broken ones: until then it fights Rom'ogg, who strikes there

enum class RomoggOrder : uint8_t
{
    NONE,
    BREAK_CHAINS,
    LEAVE_CHAINS,  // get CHAINS_SAFE away, then stay there until the hit
};

inline RomoggOrder Romogg(bool chainsAlive, bool chainsSeen, bool rooted, bool skullcracker, int32_t castLeftMs)
{
    int32_t const leaveMs = chainsAlive ? CHAINS_LEAVE_CAST_MS : BROKEN_LEAVE_CAST_MS;
    if (skullcracker && !rooted && chainsSeen && castLeftMs <= leaveMs)
        return RomoggOrder::LEAVE_CHAINS;
    return chainsAlive ? RomoggOrder::BREAK_CHAINS : RomoggOrder::NONE;
}

constexpr int32_t CHAINS_WALK_MS = 1800;  // CHAINS_STEP_OUT at a run, and the time to react

// For a bot that has to leave and is in the middle of a cast: whether it drops it. One that ends in time is let through,
// and no cast is ever held back.
inline bool DropsCast(int32_t castLeftMs, int32_t hitLeftMs) { return castLeftMs + CHAINS_WALK_MS > hitLeftMs; }

// ---- Karsh Steelbender ----
// Quicksilver Armor takes 80% off every hit. It melts while he stands within 5 yards of the lava fountain in the middle
// of his room: Superheated for 17 s, +20% damage taken a stack, one stack a second, each one burning the group more.
// When it runs out the fountain erupts on everyone within 10 yards of it and the armor is back.
constexpr float FOUNTAIN_HEAT = 5.0f;         // the core's own distance
constexpr float KARSH_CLEAR = 8.0f;           // Karsh this far from the fountain takes no more stacks
constexpr float KARSH_TANK_SPOT = 16.0f;      // where his tank stops, across the fountain: he ends up some 12 yards out
constexpr int32_t KARSH_RENEW_MS = 6000;      // time to cross again before the stacks run out
constexpr uint32_t KARSH_MAX_STACKS = 4;      // from here on the stacks are left to run out
constexpr float GRATE_SAFE = 11.0f;           // out of the eruption
constexpr float GRATE_STEP_OUT = 13.0f;
constexpr int32_t GRATE_LEAVE_MS = 2500;

enum class KarshOrder : uint8_t
{
    NONE,
    CROSS,  // through the fountain to the other side, Karsh behind
    WAIT,   // he stands in it: let him heat up
    STEP_OUT,  // he is hot: away from the fountain
};

// For his tank. stacks: of Superheated, 0 while the quicksilver is cold.
inline KarshOrder KarshTank(uint32_t stacks, int32_t leftMs, float karshToFountain)
{
    bool const heat = !stacks || (leftMs <= KARSH_RENEW_MS && stacks < KARSH_MAX_STACKS);
    if (heat)
        return karshToFountain < FOUNTAIN_HEAT ? KarshOrder::WAIT : KarshOrder::CROSS;
    return karshToFountain < KARSH_CLEAR ? KarshOrder::STEP_OUT : KarshOrder::NONE;
}

// For everyone else: the stacks are about to run out with Karsh away from the fountain, nobody is renewing them.
// True until the eruption: a bot already off the grate does not walk back over it.
inline bool GrateErupts(uint32_t stacks, int32_t leftMs, float karshToFountain)
{
    return stacks && leftMs <= GRATE_LEAVE_MS && karshToFountain >= KARSH_CLEAR;
}

// ---- Corla, Herald of Twilight ----
// A nether beam feeds each kneeling zealot: 4 stacks of Evolution a second (8 in Heroic and Mythic), and at 100 it
// rises as a Twilight Draconid. A player on the line, closer to the source, takes the stacks in its place, and turns on
// the group at 100. The stacks of either fade 15 s after the last one: a zealot covered for 15 s starts again.
// Normal (2 zealots): one player stays those 15 s, at some 60 stacks, and has time to lose them before the next turn.
// Heroic and Mythic (3 zealots): nobody can stay 15 s, so two take turns at each beam, which a group of five cannot do
// for the three of them: the last one summoned is left to rise, and the group fights it. Two beams take four bots, and
// a group of five has three besides its tank and its healer: the healer is the fourth, the last one called, and only
// to a beam from where its heals still reach the tanks and the players (Member::reaches).
constexpr float BEAM_HALF_WIDTH = 1.5f;      // the core's own
constexpr float BEAM_BEFORE_ZEALOT = 4.0f;   // where the bot stands on the line
constexpr float BEAM_STEP_ASIDE = 5.0f;      // the beams are some 11 yards apart at the zealots
constexpr uint32_t ZEALOT_ENTER = 40;        // stacks of an uncovered zealot that call a bot
constexpr uint32_t BEAM_CALL_RELIEF = 40;    // Heroic and Mythic: stacks of the one in the beam that call the next, and let it go
constexpr uint32_t BEAM_LEAVE = 80;          // it leaves, relieved or not
constexpr uint32_t BEAM_PASSING = 24;        // stacks of a bot on its way that make it leave, blocked in a beam
constexpr uint32_t BEAM_TANK_LEAVE = 40;     // a tank only stands in a beam by accident
constexpr uint32_t BEAM_PLAYER_HOLDS = 16;   // stacks of a player who stands in a beam, and does not just cross it
constexpr uint32_t BEAM_REACH_MS = 2000;     // a healer whose heals reached the group this long ago keeps to its beam

inline bool KeepsReach(uint32_t sinceMs) { return sinceMs < BEAM_REACH_MS; }

enum Role : uint8_t
{
    ROLE_RANGED = 0,  // first: they lose nothing by standing there
    ROLE_MELEE = 1,
    ROLE_HEALER = 2,
    ROLE_TANK = 3,    // never sent
};

struct Member  // a living player of the room
{
    uint64_t guid;
    Role role;
    bool bot;         // one of the group's bots: it can be sent
    uint32_t stacks;
    int beam;         // the beam it stands in, or -1
    int going = -1;   // the beam it was sent to and has not reached
    bool excused = false;  // it was sent and never got there: another one goes, if there is any
    uint32_t reaches = ~0u;  // a healer: the beams, a bit each, from where it reaches those it has to keep alive
};

enum class BeamAction : uint8_t
{
    NONE,
    ENTER,
    HOLD,
    LEAVE,
};

struct BeamOrder
{
    BeamAction action = BeamAction::NONE;
    int beam = -1;
};

// Where (x, y) lies on the line from a beam's source to its zealot: yards along it, and yards to its left (negative: to
// its right).
struct OnLine
{
    float along;
    float aside;
    float length;
};

inline OnLine Project(float sourceX, float sourceY, float zealotX, float zealotY, float x, float y)
{
    float const dx = zealotX - sourceX;
    float const dy = zealotY - sourceY;
    float const length = std::max(0.1f, std::hypot(dx, dy));
    float const px = x - sourceX;
    float const py = y - sourceY;
    return { (px * dx + py * dy) / length, (py * dx - px * dy) / length, length };
}

inline bool InBeam(OnLine const& line)
{
    return line.along > 0.0f && std::hypot(line.along, line.aside) < line.length &&
           std::fabs(line.aside) <= BEAM_HALF_WIDTH;
}

// What the member `self` does. zealots: the stacks of each zealot still kneeling, in the order they were summoned.
// Every bot reads the same room and finds the same answer, so two bots never go to the same beam.
inline BeamOrder Corla(size_t self, std::vector<Member> const& members, std::vector<uint32_t> const& zealots,
                       bool heroic)
{
    Member const& me = members[self];
    // On its way through another beam, whose few stacks do not matter: it keeps to the one it was sent to.
    auto const reaches = [](Member const& member, size_t beam)
    { return member.role != ROLE_HEALER || (beam < 32 && (member.reaches >> beam & 1)); };
    auto const passes = [&](Member const& member)
    { return member.going >= 0 && member.going != member.beam && reaches(member, size_t(member.going)); };
    if (passes(me) && size_t(me.going) < zealots.size() && me.stacks < BEAM_PASSING)
        return { BeamAction::ENTER, me.going };
    auto const works = [](Member const& member) { return member.bot && member.role != ROLE_TANK; };
    if (me.beam >= 0 && size_t(me.beam) < zealots.size())
    {
        // By one of the bots, in turn: a player who walks through the beam does not stay in it.
        bool relieved = false;
        for (size_t i = 0; i < members.size(); ++i)
            relieved |= heroic && i != self && works(members[i]) && members[i].beam == me.beam &&
                        !passes(members[i]) && members[i].stacks < me.stacks;
        // Those it heals have moved out of its reach: the beam comes after them.
        if (works(me) && !reaches(me, size_t(me.beam)))
            return { BeamAction::LEAVE, me.beam };
        if (me.stacks >= BEAM_LEAVE || (me.stacks >= BEAM_CALL_RELIEF && relieved) || (me.stacks && !zealots[me.beam]) ||
            (me.role == ROLE_TANK && me.stacks >= BEAM_TANK_LEAVE))
            return { BeamAction::LEAVE, me.beam };
        return { me.role == ROLE_TANK ? BeamAction::NONE : BeamAction::HOLD, me.beam };
    }
    if (!works(me) || me.stacks)
        return {};

    size_t workers = 0;
    std::vector<size_t> free;
    for (size_t i = 0; i < members.size(); ++i)
    {
        bool canGo = false;
        for (size_t beam = 0; beam < zealots.size(); ++beam)
            canGo |= reaches(members[i], beam);
        if (!works(members[i]) || !canGo)
            continue;
        ++workers;
        if (members[i].beam < 0 && !members[i].stacks && !passes(members[i]))
            free.push_back(i);
    }
    std::sort(free.begin(), free.end(), [&](size_t a, size_t b)
    {
        if (members[a].excused != members[b].excused)
            return members[b].excused;
        if (members[a].role != members[b].role)
            return members[a].role < members[b].role;
        return members[a].guid < members[b].guid;
    });

    size_t const beams = heroic ? std::min(zealots.size(), (workers + 1) / 2) : zealots.size();
    struct Call
    {
        size_t beam;
        uint32_t stacks;  // of the one that is closest to 100: the zealot, or the bot in its place
    };
    std::vector<Call> calls;
    for (size_t beam = 0; beam < beams; ++beam)
    {
        size_t bots = 0;
        uint32_t botStacks = 0;
        uint32_t playerStacks = 0;
        bool awaited = false;
        for (Member const& member : members)
            if (passes(member))
                awaited |= member.going == int(beam);
            else if (member.beam == int(beam) && works(member))
            {
                ++bots;
                botStacks = member.stacks;
            }
            else if (member.beam == int(beam))
                playerStacks = std::max(playerStacks, member.stacks);
        bool const covered = bots || playerStacks >= BEAM_PLAYER_HOLDS;
        uint32_t const stacks = bots ? botStacks : covered ? playerStacks : zealots[beam];
        bool const relief = heroic && bots < 2 && stacks >= BEAM_CALL_RELIEF;
        if (!awaited && (covered ? relief : stacks >= ZEALOT_ENTER))
            calls.push_back({ beam, stacks });
    }
    // The most urgent first: often one bot alone is clean, and the other beam can wait for the next one.
    std::stable_sort(calls.begin(), calls.end(), [](Call const& a, Call const& b) { return a.stacks > b.stacks; });
    for (Call const& call : calls)
    {
        auto const next =
            std::find_if(free.begin(), free.end(), [&](size_t i) { return reaches(members[i], call.beam); });
        if (next == free.end())
            continue;
        if (*next == self)
            return { BeamAction::ENTER, int(call.beam) };
        free.erase(next);
    }
    return {};
}
}  // namespace CoaBlackrockCavernsRules

#endif
