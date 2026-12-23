// The chat command "weights" of an alt (CoaStatWeightsRules.h).
#include "CoaStatWeightsRules.h"

#include <cassert>
#include <cmath>

using namespace CoaStatWeightsRules;

static bool Near(float a, float b) { return std::fabs(a - b) < 0.0001f; }

int main()
{
    assert(Parse("").kind == Kind::Show && Parse(" ? ").kind == Kind::Show);
    assert(Parse("reset").kind == Kind::ResetAll && Parse(" RESET ").kind == Kind::ResetAll);

    Request r = Parse("int 1.4 hit 0.9");
    assert(r.kind == Kind::Change && r.changes.size() == 2);
    assert(r.changes[0].stat == STATS_TYPE_INTELLECT && Near(r.changes[0].weight, 1.4f) && !r.changes[0].reset);
    assert(r.changes[1].stat == STATS_TYPE_HIT && Near(r.changes[1].weight, 0.9f));

    // Other ways to write it, the decimal comma included.
    for (char const* text : {"INT=1.4, Hit:0.9", "intellect 1,4, hit 0,9", "int 1.4;hit 0.9"})
    {
        r = Parse(text);
        assert(r.kind == Kind::Change && r.changes.size() == 2);
        assert(Near(r.changes[0].weight, 1.4f) && Near(r.changes[1].weight, 0.9f));
    }

    r = Parse("ap -1 sp reset");
    assert(r.kind == Kind::Change && Near(r.changes[0].weight, -1.0f) && r.changes[1].reset);

    // One wrong word: nothing is changed.
    r = Parse("int 1.4 luck 3");
    assert(r.kind == Kind::UnknownStat && r.word == "luck" && r.changes.empty());
    for (char const* text : {"int", "int abc", "int 21", "int -11", "int 1.4.2", "int nan", "int 1e3", "hit 1 int"})
    {
        r = Parse(text);
        assert(r.kind == Kind::BadValue && r.changes.empty());
    }
    assert(Parse("int 20").kind == Kind::Change && Parse("int -10").kind == Kind::Change);

    // Every stat but the one for unknown effects has a word, and each word leads back to its stat.
    for (uint8_t i = 0; i < STATS_TYPE_MAX; ++i)
    {
        char const* word = WordOf(StatsType(i));
        assert((word == nullptr) == (i == STATS_TYPE_BONUS));
        StatsType stat = STATS_TYPE_MAX;
        assert(!word || (StatOf(word, stat) && stat == StatsType(i)));
    }
    assert(AllWords().find("int, spi") != std::string::npos && AllWords().find("intellect") == std::string::npos);
    return 0;
}
