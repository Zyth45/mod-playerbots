// Unit test of CoaBotLoanRules.h: how long a world bot lent to another module stays lent.
#include "CoaBotLoanRules.h"

#include <cassert>
#include <cstdio>

using namespace CoaBotLoanRules;

int main()
{
    // The length: 0 is the default (2 h), too short is a minute, too long is 6 h, the rest as asked.
    assert(Duration(0) == DEFAULT_SECONDS && DEFAULT_SECONDS == 7200);
    assert(Duration(1) == MIN_SECONDS && Duration(59) == 60 && Duration(60) == 60);
    assert(Duration(3600) == 3600 && Duration(MAX_SECONDS) == MAX_SECONDS);
    assert(Duration(MAX_SECONDS + 1) == MAX_SECONDS && Duration(0xFFFFFFFFu) == MAX_SECONDS);

    // The end: still running the second before, over at its last second and after.
    int64_t const lentAt = 1797872614;
    assert(!Expired(lentAt, lentAt, 60) && !Expired(lentAt + 59, lentAt, 60));
    assert(Expired(lentAt + 60, lentAt, 60) && Expired(lentAt + 100000, lentAt, 60));
    // The default loan, never given back, ends two hours later.
    assert(!Expired(lentAt + 7199, lentAt, Duration(0)) && Expired(lentAt + 7200, lentAt, Duration(0)));
    // A clock set back keeps it running: never ended before its time.
    assert(!Expired(lentAt - 3600, lentAt, 60));

    std::puts("coa_bot_loan_rules: OK");
    return 0;
}
