// The bots' manners at a loot roll (src/Ai/Coa/Combat/Gear/CoaRollRule.h).
#include "Ai/Coa/Combat/Gear/CoaRollRule.h"

#include <cassert>

using CoaRollRule::HoldVote;
using CoaRollRule::KeepNeed;
using CoaRollRule::Polite;
using CoaRollRule::Vote;

int main()
{
    // Gear: mail for a plate wearer is no Need however it scores, on a taken slot or an empty one; a ring is one on an
    // empty finger when it scores.
    using CoaRollRule::GearNeed;
    assert(GearNeed(true, false, true, true) && !GearNeed(true, false, false, true));
    assert(!GearNeed(false, true, false, true));
    assert(GearNeed(false, true, true, true) && !GearNeed(false, true, true, false));
    assert(!GearNeed(false, false, true, true));

    // A passive for cloth only (mask 2) makes cloth its kind; one for cloth and leather, leather; one for shields, none.
    using CoaRollRule::AsksForLighter;
    assert(AsksForLighter(2, 1, false) && !AsksForLighter(2, 2, false) && AsksForLighter(6, 2, false));
    assert(!AsksForLighter(6, 1, false) && !AsksForLighter(96, 4, false) && !AsksForLighter(30, 1, false));
    assert(!AsksForLighter(0, 1, false));
    // The proficiencies Cloth 9078, Leather 9077 and Mail 8737, which a plate bot knows too: no choice of its spec.
    assert(!AsksForLighter(2, 1, true) && !AsksForLighter(4, 2, true) && !AsksForLighter(8, 3, true));
    // An off-hand item: a caster with one hand free, never a spec of two hands, two weapons or a shield.
    using CoaRollRule::HoldsInOffHand;
    assert(HoldsInOffHand("caster", true) && HoldsInOffHand("", true) && !HoldsInOffHand("caster", false));
    assert(!HoldsInOffHand("dualWield", true) && !HoldsInOffHand("twoHand", true) && !HoldsInOffHand("shield", true));

    // The three cases the user's rule names, for a token or a piece the gear score wants (Need):
    // 1. LootNeedRollLevel 1 (the default): Greed.
    assert(Polite(Vote::Need, 1, false, false, true) == Vote::Greed);
    // 2. LootNeedRollLevel 2 ("Bots need items"): Need.
    assert(Polite(Vote::Need, 2, false, false, true) == Vote::Need);
    // 3. Level 2, but a real player rolled Need on it: Greed, never against the player.
    assert(Polite(Vote::Need, 2, false, true, true) == Vote::Greed);

    // Level 0 and a unique item already owned: Pass.
    assert(Polite(Vote::Need, 0, false, false, true) == Vote::Pass);
    assert(Polite(Vote::Need, 2, true, false, true) == Vote::Pass);
    // A Greed with greed rolls off is a Pass, the same as one demoted from Need.
    assert(Polite(Vote::Greed, 2, false, false, false) == Vote::Pass);
    assert(Polite(Vote::Need, 1, false, false, false) == Vote::Pass);
    // Pass stays Pass.
    assert(Polite(Vote::Pass, 2, false, false, true) == Vote::Pass);
    // The held vote: only at level 2, only for a Need, only while a real player may still vote, at most the wait.
    assert(HoldVote(Vote::Need, 2, true, 0, 20000));
    assert(HoldVote(Vote::Need, 2, true, 19999, 20000));
    assert(!HoldVote(Vote::Need, 2, true, 20000, 20000));   // the wait is over: vote
    assert(!HoldVote(Vote::Need, 2, false, 0, 20000));      // every player voted (or none rolls): vote at once
    assert(!HoldVote(Vote::Need, 1, true, 0, 20000));       // level 1: Greed at once, as before
    assert(!HoldVote(Vote::Need, 0, true, 0, 20000));
    assert(!HoldVote(Vote::Greed, 2, true, 0, 20000));      // a Greed never waits
    assert(!HoldVote(Vote::Need, 2, true, 0, 0));           // 0: no wait
    // Capped under the roll's 60 s: a 90 s setting still votes at 50 s.
    assert(HoldVote(Vote::Need, 2, true, 49999, 90000));
    assert(!HoldVote(Vote::Need, 2, true, 50000, 90000));
    // Loot Need refined: both settings off keep every Need.
    assert(KeepNeed(false, true, 1.0f, false, false, 0.0f));
    // Epic only: a blue loses its Need, a purple keeps it.
    assert(!KeepNeed(false, true, 50.0f, false, true, 0.0f));
    assert(KeepNeed(true, true, 50.0f, false, true, 0.0f));
    // Threshold 10 %: a 4 % upgrade is a Greed, a 12 % one a Need, an empty slot always a Need.
    assert(!KeepNeed(true, true, 4.0f, false, false, 10.0f));
    assert(KeepNeed(true, true, 12.0f, false, false, 10.0f));
    assert(KeepNeed(true, true, 0.0f, true, false, 10.0f));
    // The threshold only judges gear: a token or a recipe keeps its Need.
    assert(KeepNeed(true, false, 0.0f, false, false, 10.0f));

    // 3.1.8, AiPlayerbot.CoaSelfFound.Rolls: with the defaults (need level 1, greed off) a bot passed on everything;
    // a self-found bot now needs its upgrade and greeds the rest, after the real players' votes.
    using CoaRollRule::GreedFor;
    using CoaRollRule::NeedLevelFor;
    int const sfNeed = NeedLevelFor(1, true, true);
    bool const sfGreed = GreedFor(false, true, true);
    assert(sfNeed == 2 && sfGreed);
    assert(Polite(Vote::Need, sfNeed, false, false, sfGreed) == Vote::Need);
    assert(Polite(Vote::Greed, sfNeed, false, false, sfGreed) == Vote::Greed);
    assert(Polite(Vote::Need, sfNeed, false, true, sfGreed) == Vote::Greed);   // never against a real player's Need
    assert(HoldVote(Vote::Need, sfNeed, true, 1000, 15000));                   // waits for the real players first
    // Not self-found, or the key off: the realm's keys, so the defaults still pass.
    assert(NeedLevelFor(1, false, true) == 1 && !GreedFor(false, false, true));
    assert(NeedLevelFor(1, true, false) == 1 && !GreedFor(false, true, false));
    assert(Polite(Vote::Need, NeedLevelFor(1, false, true), false, false, GreedFor(false, false, true)) == Vote::Pass);
    assert(GreedFor(true, false, false));  // a realm with greed on keeps it

    return 0;
}