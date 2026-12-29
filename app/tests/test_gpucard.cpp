// THE VIDEO CARD (pc/gpu_card.h): when two cards count as different, and what the player is told
#include <cstdio>
#include "../src/pc/gpu_card.h"

static int bad = 0;
static void ok(bool v, const char* what) { if (!v) { ++bad; std::printf("FAILED: %s\n", what); } }

int main() {
    using namespace gpucard;
    auto card = [](uint64_t id, uint64_t model, const char* name, bool software = false) {
        Card c;
        c.id = id; c.model = model; c.name = name; c.software = software;
        return c;
    };
    const Card basic = card(0x11329, 0x100200001638ull, "BASIC CHIP"), strong = card(0x11fc6, 0x10de000017fdull, "STRONG CARD"),
               none, unlisted = card(0x22222, 0, ""), again = card(0x1d882, strong.model, "STRONG CARD"),
               drawn = card(0x123da, 0x14140000008cull, "WINDOWS' OWN DRAWING", true);
    ok(compare(strong, strong) == Match::Same, "one card");
    ok(compare(basic, strong) == Match::Differ, "the game on the basic one");
    ok(compare(strong, basic) == Match::Differ, "the headset on the basic one");
    ok(compare(strong, again) == Match::Unknown, "one card listed twice (a virtual screen): no message");
    ok(compare(none, strong) == Match::Unknown, "the game's not known");
    ok(compare(basic, none) == Match::Unknown, "the headset's not known");
    ok(compare(none, none) == Match::Unknown, "neither known is not the same");
    ok(compare(basic, unlisted) == Match::Unknown, "a number Windows doesn't list");
    ok(compare(basic, drawn) == Match::Unknown, "no real card");
    ok(compare(card(0x100011329ull, 1, ""), card(0x11329, 2, "")) == Match::Differ, "the number's high half counts");
    ok(Cards().match == Match::Unknown, "nothing asked yet: no message");
    Cards c;
    c.game = basic; c.headset = strong; c.match = Match::Differ;
    const std::string t = words(c, "D:\\Games\\ProjectArena.exe");
    ok(t.find("The game: BASIC CHIP\n") != std::string::npos, "the game's card is named");
    ok(t.find("Your headset: STRONG CARD\n") != std::string::npos, "the headset's card is named");
    ok(t.find("D:\\Games\\ProjectArena.exe") != std::string::npos, "the program to add is named");
    ok(c.worthTelling(), "two cards: told");
    ok(t.find("are on different video cards") != std::string::npos, "two cards: said so");
    ok(!Cards().worthTelling(), "nothing known, nothing refused: no message");
    Cards r;
    r.game = basic; r.refused = true;
    const std::string u = words(r, "x");
    ok(r.worthTelling(), "refused with the headset's card not known: told all the same");
    ok(u.find("refused the video card") != std::string::npos && u.find("different video cards") == std::string::npos, "refused: said so");
    ok(u.find("Your headset: not known\n") != std::string::npos, "a card not known is not left empty");
    std::printf("test_gpucard: %s\n", bad ? "FAILED" : "all ok");
    return bad ? 1 : 0;
}
