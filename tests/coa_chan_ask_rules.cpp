#include "CoaChanAskRules.h"

#include <cassert>

int main()
{
    using namespace CoaChanAsk;

    // The class question, in English and French.
    assert(Classify("what class is the best?") == Topic::Class);
    assert(Classify("Which class should I play") == Topic::Class);
    assert(Classify("quelle est la meilleure classe ?") == Topic::Class);
    assert(Classify("je debute, quelle classe a jouer ?") == Topic::Class);

    // Other open questions.
    assert(Classify("anyone know where the flight master is?") == Topic::Question);
    assert(Classify("how do you get to Ironforge") == Topic::Question);
    assert(Classify("quelqu'un sait ou est le maitre de vol ?") == Topic::Question);

    // Left to CoA World: every guild word.
    assert(Classify("is there a guild i can join?") == Topic::None);
    assert(Classify("any guilds recruiting?") == Topic::None);
    assert(Classify("une guilde a rejoindre ?") == Topic::None);

    // Groups, trade, bots, advances, commands, links: no answer.
    assert(Classify("LFM deadmines need tank?") == Topic::None);
    assert(Classify("how much for linen cloth?") == Topic::None);
    assert(Classify("wts |Hitem:2589:0|h[Linen Cloth]|h 5g") == Topic::None);
    assert(Classify("lfg brd") == Topic::None);
    assert(Classify("how much for |Hitem:2589:0|h[Linen Cloth]|h?") == Topic::None);
    assert(Classify("wtb mount, how much?") == Topic::None);

    // A question about a price is a question (3.4.1: "how much is a mount here ?" got no answer in Zone).
    assert(Classify("how much is a mount here ?") == Topic::Question);
    assert(Classify("combien coûte une monture ?") == Topic::Question);
    assert(Classify("what's the price of the riding skill?") == Topic::Question);
    assert(Classify("how much gold do i need for my first mount") == Topic::Question);
    assert(Classify("are you all bots?") == Topic::None);
    assert(Classify("any cute girl wants to be my gf?") == Topic::None);
    assert(Classify(".playerbots coa tank?") == Topic::None);
    assert(Classify("anyone need |Hitem:2589:0|h[Linen Cloth]|h?") == Topic::None);

    // Not a question, too short, too long.
    assert(Classify("going to deadmines now") == Topic::None);
    assert(Classify("?") == Topic::None);
    assert(Classify("lol") == Topic::None);
    assert(Classify("") == Topic::None);
    assert(Classify("what a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a?") == Topic::None);

    // A word that only contains a blocked one is fine.
    assert(Classify("which bottle heals the most?") == Topic::Question);

    assert(PlayerMayAsk(0, 100));
    assert(!PlayerMayAsk(100, 100 + PLAYER_CD_S - 1));
    assert(PlayerMayAsk(100, 100 + PLAYER_CD_S));
    assert(PLAYER_CD_S <= 60);
    assert(ChannelMayAnswer(0, 5));
    assert(!ChannelMayAnswer(100, 100 + CHANNEL_GAP_S - 1));
    assert(ChannelMayAnswer(100, 100 + CHANNEL_GAP_S));

    // Never more than two answers, two only for the class question, one when one bot is free.
    assert(AnswersWanted(Topic::Class, 2, 10) == 2);
    assert(AnswersWanted(Topic::Class, 3, 10) == 2);
    assert(AnswersWanted(Topic::Class, 99, 10) == 2);
    assert(AnswersWanted(Topic::Class, 1, 10) == 1);
    assert(AnswersWanted(Topic::Class, 0, 10) == 1);
    assert(AnswersWanted(Topic::Class, 2, 1) == 1);
    assert(AnswersWanted(Topic::Class, 2, 0) == 0);
    assert(AnswersWanted(Topic::Question, 2, 10) == 2);
    assert(AnswersWanted(Topic::Question, 2, 1) == 1);
    assert(AnswersWanted(Topic::None, 2, 10) == 0);
    for (uint32_t roll : {0u, 1u, 7999u, 8000u, 4294967295u})
    {
        uint64_t const due = SecondDueMs(1000000, roll);
        assert(due >= 1000000 + 3000 && due <= 1000000 + 10000);
    }
    assert(Lead("bloodmage, paying with your own health is a lifestyle") == "bloodmage");
    assert(Lead("Knight of Xoroth, the name alone wins arguments") == "knight of xoroth");
    assert(Lead("tinker. you get robots") == "tinker");
    assert(Lead("reaper. edgy? yes") != Lead("bloodmage, x"));
    return 0;
}
