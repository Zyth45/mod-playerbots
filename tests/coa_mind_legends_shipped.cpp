// CoA 3.4.1, IA Legends: no shipped legend holds a word the answer filter refuses (CoaMind::Banned). A topo the model
// repeats ("the bots ...") got its answer refused and the bank's "say again?" instead (laptop test of 01/12: 6 of 10
// legend questions). Reads the shipped SQL itself, from the module's root or the path given: the list stays there.
#include "CoaMindRules.h"

#include <cassert>
#include <fstream>
#include <iostream>
#include <string>

int main(int argc, char** argv)
{
    std::string const path = argc > 1 ? argv[1] : "data/sql/playerbots/custom/zz_coa_mind_3_4_1_legends.sql";
    std::ifstream in(path, std::ios::binary);
    assert(in && "the shipped legends SQL");
    std::string line;
    int rows = 0, bad = 0;
    while (std::getline(in, line))
    {
        // A row of the shipped list: ('slug', 'name', 'aliases', 'topo', 'shipped', ...). Its aliases' "|" and "="
        // are separators, never letters: Banned reads whole words.
        if (line.rfind("('", 0) != 0)
            continue;
        ++rows;
        if (CoaMind::Banned(line))
        {
            ++bad;
            std::cout << "refused by the filter: " << line.substr(0, line.find("', ")) << std::endl;  // before the assert
        }
    }
    assert(rows > 0);
    assert(bad == 0);
    // The check itself: a refused word in a row is seen.
    assert(CoaMind::Banned("('x', 'X', '', 'The bots fight smarter.', 'shipped')"));
    assert(!CoaMind::Banned("('x', 'X', '=X|Y', 'The SquidBots fight smarter.', 'shipped', UNIX_TIMESTAMP())"));
    return 0;
}
