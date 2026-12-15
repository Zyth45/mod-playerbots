// CoA Economy 3.5 (bot mail): which letters go. Build: cl /std:c++17 /EHsc /I src\Ai\Coa\Economy\Rpg
#include "CoaBotMailRules.h"

#include <cassert>
#include <cstdio>

using namespace CoaBotMailRules;

int main()
{
    MailView empty;
    empty.messageType = MailAuction;
    empty.deliverTime = 100;
    assert(EmptyAuctionMail(empty, 100, true));

    // Never to a player, never before it is delivered.
    assert(!EmptyAuctionMail(empty, 100, false));
    assert(!EmptyAuctionMail(empty, 99, true));
    // Never a letter with gold, an item or a cash on delivery left.
    MailView gold = empty;
    gold.money = 1;
    assert(!EmptyAuctionMail(gold, 100, true));
    MailView item = empty;
    item.hasItems = true;
    assert(!EmptyAuctionMail(item, 100, true));
    MailView cod = empty;
    cod.cod = 5;
    assert(!EmptyAuctionMail(cod, 100, true));
    // Never a letter from a player (0), a creature (3), a game object (4) or an item (5): the auction house's only.
    for (std::uint8_t type : {0, 3, 4, 5})
    {
        MailView other = empty;
        other.messageType = type;
        assert(!EmptyAuctionMail(other, 100, true));
    }

    // Back unsold: answer 3 of the house's subject, nothing else.
    assert(ReturnedUnsold(MailAuction, "2589:0:3:4711:20") && ReturnedUnsold(MailAuction, "10132:-41:3:9:1"));
    assert(!ReturnedUnsold(MailAuction, "2589:0:2:4711:20") && !ReturnedUnsold(MailAuction, "2589:0:5:4711:20"));
    assert(!ReturnedUnsold(MailAuction, "3:0:1:3:3") && !ReturnedUnsold(0, "2589:0:3:4711:20"));
    assert(!ReturnedUnsold(MailAuction, "") && !ReturnedUnsold(MailAuction, "2589") && !ReturnedUnsold(MailAuction, "1:0"));

    // The start-up purge asks the same in SQL, bounded.
    std::string const sql = EmptyAuctionMailIds({7, 9}, 40, 2000, 500);
    assert(sql == "SELECT id FROM mail WHERE messageType = 2 AND money = 0 AND cod = 0 AND has_items = 0 AND "
                  "deliver_time <= 500 AND receiver IN (7,9) AND id > 40 ORDER BY id LIMIT 2000");
    assert(EmptyAuctionMailCount({7, 9}, 500) == "SELECT COUNT(*) FROM mail WHERE messageType = 2 AND money = 0 AND "
                                                  "cod = 0 AND has_items = 0 AND deliver_time <= 500 AND receiver IN (7,9)");
    // Its receivers: the random bots' accounts only (type 1), never a player's account nor an addclass bot's (type 2).
    assert(std::string(RandomBotAccounts) == "SELECT account_id FROM playerbots_account_type WHERE account_type = 1");
    // The SQL keeps every condition of EmptyAuctionMail: a letter with gold, an item or a COD, or from a player, never.
    for (char const* cond : {"messageType = 2", "money = 0", "cod = 0", "has_items = 0", "deliver_time <= ", "receiver IN ("})
        assert(sql.find(cond) != std::string::npos && EmptyAuctionMailCount({7}, 1).find(cond) != std::string::npos);
    assert(IdList({}) == "" && IdList({1}) == "1" && IdList({1, 2, 3}) == "1,2,3");

    std::puts("coa_bot_mail_rules: OK");
    return 0;
}
