#include "CoaWorldSimExcludeRules.h"

#include <cassert>
#include <string>
#include <vector>

using namespace CoaWorldSimExcludeRules;

int main()
{
    // Empty: nothing kept out.
    assert(ParseNames("").empty() && ParseNames(" , ,").empty());
    assert(!Listed(ParseNames(""), "Anyone") && !Listed(ParseNames("Guild"), ""));

    // Blanks only around the commas; inner spaces and apostrophes stay.
    std::vector<std::string> const g = ParseNames("  My Guild ,Kel'Thuzad's Own,\tKnights of the Old Oak\t, ");
    assert(g.size() == 3 && g[0] == "My Guild" && g[1] == "Kel'Thuzad's Own" && g[2] == "Knights of the Old Oak");

    // Any case; not a part of a name, not a name with other inner spaces.
    assert(Listed(g, "my guild") && Listed(g, "KEL'THUZAD'S OWN") && Listed(g, "knights OF the old oak"));
    assert(!Listed(g, "My") && !Listed(g, "My Guild 2") && !Listed(g, "MyGuild") && !Listed(g, "Kelthuzads Own"));

    // Repeats (any case) once; a single name; Windows line ends.
    std::vector<std::string> const b = ParseNames("Franora,franora,FRANORA, Testgnome\r\n");
    assert(b.size() == 2 && b[0] == "Franora" && b[1] == "Testgnome");
    assert(Listed(b, "testgnome") && !Listed(b, "Testgnom"));
    assert(ParseNames("Solo").size() == 1 && Listed(ParseNames("Solo"), "solo"));

    // Bytes past ASCII are compared as they are (the core's StringEqualI does the same).
    assert(Listed(ParseNames("Élan"), "Élan") && !Listed(ParseNames("Élan"), "élan"));
    return 0;
}
