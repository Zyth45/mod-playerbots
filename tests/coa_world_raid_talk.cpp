// g++ -std=c++20 -Isrc/Ai/Coa/World tests/coa_world_raid_talk.cpp
#include "CoaWorldRaidTalkRules.h"

#include <cstdlib>
#include <iostream>
#include <random>

using namespace CoaWorldRaidTalkRules;

int main()
{
    auto check = [](bool ok, char const* what) {
        if (!ok)
        {
            std::cout << "FAIL " << what << "\n";
            std::exit(1);
        }
    };
    check(!RaidOf(533), "a raid not simulated");
    std::mt19937 gen(1);
    size_t three = 0;
    for (int i = 0; i < 1000; ++i)
    {
        auto const lines = Evening(*RaidOf(249), false, [&](uint32_t n) { return n ? gen() % n : 0; });
        check(OneBoss(*RaidOf(249)) && lines.size() == 3 && lines[1].boss == "Onyxia", "Onyxia: the start, the boss, the end");
        check(lines[1].after >= 900 && lines[2].after < 1900, "a short evening");
    }
    for (uint32_t map : { 409u, 309u, 469u })
        for (int i = 0; i < 5000; ++i)
        {
            Raid const& raid = *RaidOf(map);
            bool const loot = i % 2;
            auto const lines = Evening(raid, loot, [&](uint32_t n) { return n ? gen() % n : 0; });
            check(lines.size() == 3 || lines.size() == 4, "3 or 4 lines");
            three += lines.size() == 3;
            check(lines.front().situation == "raidsim_start" && lines.front().after < 90, "the start");
            check(lines.back().situation == (loot ? "raidsim_loot" : "raidsim_end"), "the end");
            check(lines.back().after < 4600, "within 77 minutes");
            check(lines[lines.size() - 2].boss == raid.bosses.back(), "the last boss");
            for (size_t k = 1; k < lines.size(); ++k)
                check(lines[k].after >= lines[k - 1].after + 120, "in order, two minutes apart");
            if (lines.size() == 4)
                check(lines[1].boss != raid.bosses.front() && lines[1].boss != raid.bosses.back(), "a boss on the way");
        }
    check(three > 4400 && three < 5600, "one evening in three without a boss on the way");
    std::cout << "OK\n";
}
