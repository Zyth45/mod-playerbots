#include "CoaCtfBgRules.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace CoaCtfBgRules;

namespace
{
bool Near(float a, float b) { return std::fabs(a - b) < 0.01f; }
bool Same(Pt const& a, Pt const& b) { return Near(a.x, b.x) && Near(a.y, b.y) && Near(a.z, b.z); }
}  // namespace

int main()
{
    // Type ids: 2 Warsong Gulch, 3 Arathi Basin, 32 random, 34 and 35 their winter versions, 836 Akhen City Ruins.
    // The core's data: 35 and 836 are rows of coa_ctf_battleground, 34 and 35 rows of coa_battleground_season.
    int const ws = 2;
    auto const credit = [](int type) { return type == 34 ? 3 : type == 35 ? 2 : type; };
    auto const dataCtf = [](int type) { return type == 35 || type == 836; };
    auto const rules = [&](int type) { return RulesType(type, ws, credit, dataCtf); };
    auto const own = [&](int type) { return HasOwnField(type, ws, credit, dataCtf); };

    // Recognition: Akhen City Ruins plays by Warsong Gulch's flag rules, on a field of its own.
    assert(rules(836) == ws && own(836));
    // Unchanged: Warsong Gulch and its winter copy keep Warsong Gulch's rules and recorded places.
    assert(rules(2) == 2 && !own(2));
    assert(rules(35) == 2 && !own(35));
    // Unchanged: Arathi Basin, its winter version, Alterac Valley, random, and a type the data does not know.
    assert(rules(3) == 3 && rules(34) == 3 && rules(1) == 1 && rules(32) == 32 && rules(837) == 837);
    assert(!own(3) && !own(34) && !own(1) && !own(32) && !own(837));
    // A core without the CTF data (older cores): nothing changes.
    auto const noData = [](int) { return false; };
    assert(RulesType(836, ws, credit, noData) == 836 && !HasOwnField(836, ws, credit, noData));

    // The core's Akhen City Ruins row and objects (rev_20261206_01_coa_ctf_battlegrounds.sql).
    Field akhen;
    akhen.stand[0] = {4048.165f, 1783.2023f, 6.113423f};
    akhen.stand[1] = {4352.7866f, 1783.2495f, 6.44887f};
    akhen.rez[0] = {4060.53f, 1667.02f, 7.31506f};
    akhen.rez[1] = {4359.59f, 1899.27f, 7.84714f};
    akhen.start[0] = {3982.68f, 1783.84f, 11.4799f};
    akhen.start[1] = {4414.74f, 1783.81f, 11.3565f};
    akhen.gate[0] = {4023.04053f, 1784.27551f, 5.829556f};
    akhen.gate[1] = {4377.64893f, 1783.74182f, 6.521254f};
    akhen.hasGate[0] = akhen.hasGate[1] = true;
    akhen.buffs = {{4105.93799f, 1781.14514f, -1.417654f}, {4294.12549f, 1781.48047f, -1.419513f}};
    akhen.captureRadius = 5.0f;
    akhen.capturesToWin = 3;

    // Waiting for the gates: 6 yards behind the own gate, between the gate and the start location.
    Pt const waitA = WaitPlace(akhen, 0, 6.0f);
    assert(std::fabs(Dist2d(waitA, akhen.gate[0]) - 6.0f) < 0.5f);  // 6 yards along the slope to the start
    assert(waitA.x < akhen.gate[0].x && waitA.x > akhen.start[0].x);  // Alliance side: west of its gate
    Pt const waitH = WaitPlace(akhen, 1, 6.0f);
    assert(waitH.x > akhen.gate[1].x && waitH.x < akhen.start[1].x);  // Horde side: east of its gate
    // Closer than `back` to the start: the start itself; no gate in the data: the start location.
    assert(Same(WaitSpot({0, 0, 0}, {3, 4, 0}, 10.0f), Pt{3, 4, 0}));
    Field noGate = akhen;
    noGate.hasGate[1] = false;
    assert(Same(WaitPlace(noGate, 1, 6.0f), akhen.start[1]));

    // The capture: a yard inside the core's radius (5: 4 yards, the winter Warsong Gulch's own 4).
    assert(Near(CaptureReach(5.0f), 4.0f) && Near(CaptureReach(1.0f), 0.5f));

    // Defenders as Warsong Gulch: 3 in 10, 2 against a defensive enemy, the unused strategies 4-9 as there.
    uint8_t const defensive = 2;
    assert(DefenderThreshold(0, 0, defensive) == 3 && DefenderThreshold(1, 1, defensive) == 3);
    assert(DefenderThreshold(0, 2, defensive) == 2 && DefenderThreshold(2, 2, defensive) == 2);
    assert(DefenderThreshold(5, 0, defensive) == 1 && DefenderThreshold(9, 0, defensive) == 6);

    // Role and target by the state of the flags.
    State s;
    s.defenders = 3;
    // The carrier goes home, whatever its role and the enemy carrier; its target is its own stand.
    s.hasFlag = true;
    s.role = 0;
    assert(PickGoal(s, 0) == Goal::CarryHome && PickGoal(s, 99) == Goal::CarryHome);
    s.enemyCarrier = true;
    assert(PickGoal(s, 50) == Goal::CarryHome);
    assert(Same(GoalPlace(akhen, Goal::CarryHome, 0, 0, {}), akhen.stand[0]));
    assert(Same(GoalPlace(akhen, Goal::CarryHome, 1, 0, {}), akhen.stand[1]));
    // Even one capture from the win, the carrier does not go camping.
    s.ownScore = 2;
    assert(PickGoal(s, 0) == Goal::CarryHome);
    s = State{};
    s.defenders = 3;

    // No flag taken: attackers (role 3-9) take the enemy flag, 5 in 100 roam to a buff.
    s.role = 7;
    assert(PickGoal(s, 0) == Goal::TakeEnemyFlag && PickGoal(s, 94) == Goal::TakeEnemyFlag);
    assert(PickGoal(s, 95) == Goal::Roam);
    assert(Same(GoalPlace(akhen, Goal::TakeEnemyFlag, 0, 0, {}), akhen.stand[1]));
    assert(Same(GoalPlace(akhen, Goal::TakeEnemyFlag, 1, 0, {}), akhen.stand[0]));
    assert(Same(GoalPlace(akhen, Goal::Roam, 0, 1, {}), akhen.buffs[1]));
    Field noBuff = akhen;
    noBuff.buffs.clear();
    assert(Near(GoalPlace(noBuff, Goal::Roam, 0, 0, {}).x, (akhen.stand[0].x + akhen.stand[1].x) / 2.0f));
    // Defenders (role 0-2) guard their stand a third of the time, else roam.
    s.role = 1;
    assert(PickGoal(s, 0) == Goal::GuardOwnStand && PickGoal(s, 32) == Goal::GuardOwnStand);
    assert(PickGoal(s, 33) == Goal::Roam);
    assert(Same(GoalPlace(akhen, Goal::GuardOwnStand, 1, 0, {}), akhen.stand[1]));

    // A team mate carries: attackers escort it, defenders escort it when they do not guard.
    s.ownCarrier = true;
    s.role = 6;
    Pt const mate = {4200.0f, 1790.0f, 0.0f};
    assert(PickGoal(s, 50) == Goal::EscortOwnCarrier && Same(GoalPlace(akhen, Goal::EscortOwnCarrier, 0, 0, mate), mate));
    s.role = 0;
    assert(PickGoal(s, 10) == Goal::GuardOwnStand && PickGoal(s, 50) == Goal::EscortOwnCarrier);

    // The enemy carries the team's flag: defenders always chase it, attackers 70 in 100.
    s.ownCarrier = false;
    s.enemyCarrier = true;
    s.role = 2;
    assert(PickGoal(s, 0) == Goal::ChaseEnemyCarrier && PickGoal(s, 99) == Goal::ChaseEnemyCarrier);
    s.role = 5;
    assert(PickGoal(s, 69) == Goal::ChaseEnemyCarrier && PickGoal(s, 70) == Goal::TakeEnemyFlag);

    // Both flags out: 20 in 100 escort the own carrier, the rest chase the enemy one.
    s.ownCarrier = true;
    assert(PickGoal(s, 19) == Goal::EscortOwnCarrier && PickGoal(s, 20) == Goal::ChaseEnemyCarrier);

    // One capture from the win and the enemy has none: roles 0-7 camp at the enemy rez point, 8-9 keep playing.
    s = State{};
    s.defenders = 3;
    s.ownScore = 2;
    s.role = 7;
    assert(PickGoal(s, 50) == Goal::CampEnemyGraveyard);
    assert(Same(GoalPlace(akhen, Goal::CampEnemyGraveyard, 0, 0, {}), akhen.rez[1]));
    s.role = 8;
    assert(PickGoal(s, 50) == Goal::TakeEnemyFlag);
    s.role = 7;
    s.enemyScore = 1;
    assert(PickGoal(s, 50) == Goal::TakeEnemyFlag);
    // The camping follows the data's CapturesToWin, not Warsong Gulch's 3.
    s = State{};
    s.defenders = 3;
    s.role = 4;
    s.capturesToWin = 2;
    s.ownScore = 1;
    assert(PickGoal(s, 50) == Goal::CampEnemyGraveyard);
    s.capturesToWin = 1;
    s.ownScore = 0;
    assert(PickGoal(s, 50) == Goal::TakeEnemyFlag);

    std::puts("coa_ctf_bg_rules: PASS");
}
