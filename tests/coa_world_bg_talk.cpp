// g++ -std=c++20 -Isrc/Ai/Coa/World tests/coa_world_bg_talk.cpp
#include "CoaWorldBgTalk.h"

#include <cstdlib>
#include <iostream>

using namespace CoaWorldBgTalk;

int main()
{
    auto check = [](bool ok, char const* what) {
        if (!ok)
        {
            std::cout << "FAIL " << what << "\n";
            std::exit(1);
        }
    };
    auto wsg = SlotsOf(489, Lang::En);
    check(wsg.size() == 2 && wsg["bg"] == "WSG" && wsg["flagbg"] == "WSG", "warsong");
    auto ab = SlotsOf(1681, Lang::Fr);
    check(ab.size() == 3 && ab["bg"] == "Arathi" && ab["basebg"] == "Arathi" && ab["winterbg"] == "Arathi", "winter arathi");
    check(SlotsOf(1911, Lang::De).count("flagbg") == 1 && SlotsOf(1911, Lang::De)["bg"] == "Akhen", "akhen");
    check(SlotsOf(30, Lang::En).count("armybg") == 1 && !SlotsOf(30, Lang::En).count("winterbg"), "alterac");
    check(SlotsOf(566, Lang::En).size() == 1 && SlotsOf(566, Lang::De)["bg"] == "AdS", "eye of the storm");
    check(SlotsOf(607, Lang::En).empty(), "a map not known");
    std::cout << "OK\n";
}
