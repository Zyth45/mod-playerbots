#include "CoaBotIdentifyRules.h"

#include <cassert>

int main()
{
    assert(CoaIdentifyIsWho("SQBA\tWHO?"));
    assert(CoaIdentifyIsWho("SQBA\tWHO? "));
    assert(!CoaIdentifyIsWho("SQBA\tWHO"));
    assert(!CoaIdentifyIsWho("SQBA\tWHO?x"));
    assert(!CoaIdentifyIsWho("DBM\tWHO?"));
    assert(!CoaIdentifyIsWho("WHO?"));
    assert(!CoaIdentifyIsWho(""));

    assert(CoaIdentifyAnswer(true, "") == "IAM\trandom\t-");
    assert(CoaIdentifyAnswer(true, "Arthas") == "IAM\trandom\t-");
    assert(CoaIdentifyAnswer(false, "Arthas") == "IAM\talt\tArthas");
    // 3.4.1: the role, a fourth field; the three first stay as they were.
    assert(CoaIdentifyAnswer(true, "", "tank") == "IAM\trandom\t-\ttank");
    assert(CoaIdentifyAnswer(false, "Arthas", "heal") == "IAM\talt\tArthas\theal");
    assert(CoaIdentifyAnswer(false, "", "dps") == "IAM\talt\t-\tdps");
    assert(CoaIdentifyAnswer(true, "", "").rfind("IAM\trandom\t-", 0) == 0);
    assert(CoaIdentifyAnswer(false, "Arthas", "dps").rfind("IAM\talt\tArthas\t", 0) == 0);
    assert(std::string(CoaIdentifyRole(true, false, false)) == "tank" && std::string(CoaIdentifyRole(false, true, true)) == "heal");
    assert(std::string(CoaIdentifyRole(false, false, true)) == "dps" && std::string(CoaIdentifyRole(true, true, true)) == "tank");
    assert(std::string(CoaIdentifyRole(false, false, false)) == "-");  // unsure: the addon keeps its "?"
    // An addon that reads three fields: the answer with a role starts with the three-field answer, then a tab.
    for (std::string const role : {"tank", "heal", "dps", "-"})
    {
        assert(CoaIdentifyAnswer(true, "", role) == CoaIdentifyAnswer(true, "") + "	" + role);
        assert(CoaIdentifyAnswer(false, "Arthas", role) == CoaIdentifyAnswer(false, "Arthas") + "	" + role);
    }
    assert(CoaIdentifyHeard(CoaIdentifyChannel::Battleground) && CoaIdentifyHeard(CoaIdentifyChannel::Party));
    assert(CoaIdentifyHeard(CoaIdentifyChannel::Raid) && !CoaIdentifyHeard(CoaIdentifyChannel::None));
    assert(CoaIdentifyAnswer(false, "") == "IAM\talt\t-");
    assert(CoaIdentifyAnswer(false, "A\tB") == "IAM\talt\tA B");

    assert(!CoaIdentifyEnabled(false, 1));
    assert(CoaIdentifyEnabled(true, 1));
    assert(CoaIdentifyEnabled(false, 0));
    assert(CoaIdentifyEnabled(false, 2));

    CoaIdentifyThrottle t(5000, 4);
    assert(t.Allow(1, 9, 1000));
    assert(!t.Allow(1, 9, 5999));
    assert(t.Allow(2, 9, 5999));  // another bot
    assert(t.Allow(1, 8, 5999));  // another asker
    assert(t.Allow(1, 9, 6000));
    // Pruning keeps the live entries only.
    assert(t.Allow(3, 9, 6000));
    assert(t.Allow(4, 9, 20000));
    assert(t.Size() == 1);
    assert(!t.Allow(4, 9, 20001));
    return 0;
}
