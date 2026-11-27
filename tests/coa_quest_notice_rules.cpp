// CoA 3.3.2: a bot of the group says why it does not follow the player's quest (CoaQuestNoticeRules.h). Quests of the
// CoA world DB: Vile Familiars 792 (min level 2), Burning Blade Medallion 794 (after 792).
#include "CoaQuestNoticeRules.h"

#include <cassert>

using namespace CoaQuestNoticeRules;

int main()
{
    // The causes, from CoaAltAddon::StateOf.
    assert(Cause("level", "2-0", "", 1) == "needs level 2");
    assert(Cause("level", "5-10", "", 12) == "too high level (max 10)");
    assert(Cause("level", "5-10", "", 3) == "needs level 5");
    assert(Cause("missing_prev", "792", "Vile Familiars", 2) == "needs [Vile Familiars] first");
    assert(Cause("missing_prev", "", "", 2) == "needs an earlier quest first");
    assert(Cause("done", "", "", 5) == "already done");
    assert(Cause("class_race", "", "", 5) == "wrong class or race");
    assert(Cause("skill", "182:50", "Herbalism 50", 5) == "needs Herbalism 50");
    assert(Cause("reputation", "76", "Orgrimmar", 5) == "needs reputation with Orgrimmar");
    assert(Cause("exclusive", "1499", "Vile Familiars", 5) == "took [Vile Familiars] instead");
    assert(Cause("log_full", "", "", 5) == "quest log full");
    assert(Cause("bags_full", "", "", 5) == "bags full");
    assert(Cause("can_take", "", "", 5) == "did not take it");
    assert(Cause("other", "", "", 5) == "can't take it");
    assert(FirstId("792,794") == 792 && FirstId("") == 0 && FirstId("x") == 0);

    // One line for the group.
    Bots const two = { { "Alisha", "needs level 2" }, { "Borin", "needs [Vile Familiars] first" } };
    assert(Line("Burning Blade Medallion", false, two) ==
           "Not taking [Burning Blade Medallion]: Alisha (needs level 2), Borin (needs [Vile Familiars] first)");
    assert(Line("Vile Familiars", true, { { "Alisha", "needs level 2" } }) ==
           "Not handing in [Vile Familiars]: Alisha (never had it: needs level 2)");
    // Too long for the middle of the screen: a short line there.
    Bots four = two;
    four.emplace_back("Corwin", "needs [Vile Familiars] first");
    four.emplace_back("Dalia", "quest log full");
    assert(Notice("Burning Blade Medallion", false, two).size() <= NOTICE_MAX_CHARS);
    assert(Notice("Burning Blade Medallion", false, four) == "Not taking [Burning Blade Medallion]: 4 bots, see the chat");

    // Gathered for a second, once per bot and quest.
    Batcher batcher;
    assert(batcher.Add(1, 794, false, "Burning Blade Medallion", 10, "Alisha", "needs level 2", 1000));
    assert(batcher.Add(1, 794, false, "Burning Blade Medallion", 11, "Borin", "needs [Vile Familiars] first", 1400));
    assert(!batcher.Add(1, 794, false, "Burning Blade Medallion", 10, "Alisha", "needs level 2", 1500));  // said already
    assert(batcher.Due(1999).empty());
    std::vector<Batch> due = batcher.Due(2000);
    assert(due.size() == 1 && due[0].bots.size() == 2 && due[0].player == 1 && due[0].quest == 794 && !due[0].turnIn);
    assert(batcher.Empty());
    // Never again for that quest, even later; the hand-in is another notice; another player's group its own.
    assert(!batcher.Add(1, 794, false, "Burning Blade Medallion", 10, "Alisha", "needs level 2", 9000));
    assert(batcher.Add(1, 794, true, "Burning Blade Medallion", 10, "Alisha", "needs level 2", 9000));
    assert(batcher.Add(2, 794, false, "Burning Blade Medallion", 20, "Eldra", "quest log full", 9000));
    assert(batcher.Due(10000).size() == 2);
    return 0;
}
