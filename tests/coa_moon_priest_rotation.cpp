// CoA 3.5.3: the reference of the Starcaller Moon Priest's default rotation, as the shipped SQL leaves it. Rebuilt from
// the last full list (zz_coa_rotation_corrections_1_9.sql) and the 3.5.3 corrections, read from the module's root:
// Moon Arrow (40 energy, gives mana back) goes off on its energy above the heavy attacks and under every heal; Huntress
// Shot (20 % of the mana) waits for more than HighMana. Run from the module's root, or give the custom SQL folder.
#include <cassert>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
std::string Read(std::string const& path)
{
    std::ifstream in(path, std::ios::binary);
    assert(in && "a shipped rotation SQL");
    std::stringstream all;
    all << in.rdbuf();
    return all.str();
}

// The next single-quoted SQL string from pos ('' is a quote), pos moved past it.
std::string Quoted(std::string const& s, size_t& pos)
{
    pos = s.find('\'', pos);
    assert(pos != std::string::npos);
    std::string out;
    for (++pos; pos < s.size(); ++pos)
    {
        if (s[pos] == '\'')
        {
            if (pos + 1 < s.size() && s[pos + 1] == '\'')
            {
                out += '\'';
                ++pos;
                continue;
            }
            ++pos;
            return out;
        }
        out += s[pos];
    }
    assert(false && "unterminated string");
    return out;
}

float Priority(std::string const& line) { return std::stof(line.substr(line.rfind('!') + 1)); }

bool Has(std::vector<std::string> const& rows, std::string const& line)
{
    for (std::string const& row : rows)
        if (row == line)
            return true;
    return false;
}
}

int main(int argc, char** argv)
{
    std::string const dir = argc > 1 ? argv[1] : "data/sql/playerbots/custom/";
    std::string const name = "starcaller-moon-priest";

    // The last full list: (' name', idx, owner, 'action_line').
    std::vector<std::string> rows;
    std::string const full = Read(dir + "zz_coa_rotation_corrections_1_9.sql");
    for (size_t pos = full.find("('" + name + "'"); pos != std::string::npos; pos = full.find("('" + name + "'", pos))
    {
        Quoted(full, pos);              // the name
        rows.push_back(Quoted(full, pos));  // the action line, after idx and owner
    }
    assert(rows.size() > 30);

    // The 3.5.3 corrections, in the order they run: CALL coa353mp_set('name', 'old', 'new').
    for (char const* file : {"zz_coa_rotation_corrections_3_5_3_moon_priest.sql",
                             "zz_coa_rotation_corrections_3_5_3_moon_priest_2.sql"})
    {
        std::string const sql = Read(dir + file);
        int calls = 0;
        for (size_t pos = sql.find("CALL coa353mp_set("); pos != std::string::npos; pos = sql.find("CALL coa353mp_set(", pos))
        {
            assert(Quoted(sql, pos) == name);
            std::string const oldLine = Quoted(sql, pos);
            std::string const newLine = Quoted(sql, pos);
            if (!Has(rows, oldLine))
                std::cout << file << ": the row to change is not in the rotation: " << oldLine << std::endl;
            assert(Has(rows, oldLine));
            for (std::string& row : rows)
                if (row == oldLine)
                    row = newLine;
            ++calls;
        }
        assert(calls > 0);
    }

    // Moon Arrow: on its 40 energy ("medium energy available" is energy >= 40), no longer a last filler.
    std::string const arrow = "medium energy available>cast::Moon Arrow!81";
    assert(Has(rows, arrow));
    assert(!Has(rows, "can cast::Moon Arrow>cast::Moon Arrow!3"));
    // Huntress Shot keeps its mana gate.
    assert(Has(rows, "enough mana>cast::Huntress Shot!80"));

    // Above every heavy attack, under every heal.
    for (std::string const& row : rows)
    {
        bool const heal = row.find("cast heal") != std::string::npos;
        bool const heavy = row.find("::Huntress Shot") != std::string::npos ||
                           row.find("::Starsunder") != std::string::npos ||
                           row.find("cast::Lunar Lance") != std::string::npos ||
                           row.find("can cast::Lunar Eclipse") != std::string::npos;
        if (heal)
            assert(Priority(row) > Priority(arrow));
        if (heavy)
            assert(Priority(row) < Priority(arrow));
    }
    return 0;
}
