// THE VIDEO CARD the game is on (PC only). On a PC with two, Windows may start a game on the basic one while the headset runs
// on the strong one: the game draws in its window, the headset stays on "Waiting", and no call reports an error (a tester's PC
// over Steam Link, 2026-12-28: the chip in the processor, 22 frames a second). So:
//   the strong card is asked for (gpu_card.cpp's two exported numbers, read by NVIDIA's and AMD's drivers). One card: nothing
//     changes. Two full-size ones: the driver's choice, which can still be the headset's other one
//   at the start the game's card is compared with the one the headset's software wants, and both are in the log. Known to be
//     different: a message names them and Windows' page that sets it, and the game starts all the same. Not known: as before.
//     One card can be in Windows' list twice under two numbers (a program's virtual screen; the owner's PC, 2026-12-28), so
//     only two different models count as different; two cards of one model can't be told from that, and no message is shown
//   the headset's software refuses the game's card when the session starts (astrobleem's patch, 2026-12-28): said too, whatever
//     is known of the cards; before, the window for watching opened as if there were no headset
#pragma once
#include <cstdint>
#include <string>

struct XrInstance_T;

namespace gpucard {

enum class Match { Unknown, Same, Differ };
struct Card {
    uint64_t id = 0;      // Windows' own number of it (its LUID; new after each restart); 0: not known
    uint64_t model = 0;   // (its maker and model; 0: not in Windows' list)
    std::string name;
    bool software = false;
};
struct Cards {
    Card game, headset;
    Match match = Match::Unknown;
    bool refused = false;   // (xrCreateSession: XR_ERROR_GRAPHICS_DEVICE_INVALID)
    bool worthTelling() const { return refused || match == Match::Differ; }
};

inline Match compare(const Card& game, const Card& headset) {
    if (!game.id || !headset.id) return Match::Unknown;
    if (game.id == headset.id) return Match::Same;
    const bool sure = game.model && headset.model && game.model != headset.model && !game.software && !headset.software;
    return sure ? Match::Differ : Match::Unknown;
}

// what the player reads (exe: the program to add on Windows' page)
inline std::string words(const Cards& c, const std::string& exe) {
    return std::string(c.refused ? "Your headset's software refused the video card Project Arena is on, so the game can't start in the headset."
                                 : "Project Arena and your headset are on different video cards, so the headset may stay on Waiting or run "
                                   "very slowly.") +
           "\n\nThe game: " + c.game.name + "\nYour headset: " + (c.headset.name.empty() ? std::string("not known") : c.headset.name) +
           "\n\nTo fix it:\n"
           "1. In Windows, open Settings > System > Display > Graphics.\n"
           "2. Add this app: " + exe +
           "\n3. In its options, choose your headset's card, or High performance.\n"
           "4. Close the game and your headset's software (SteamVR or Link), then start them again.\n\n"
           "Open that Windows page now?";
}

extern const char kExt[];   // the OpenXR extension the headset's card is asked through (nothing is drawn with it)

// both cards, into the log too. The game's OpenGL context must be current; asked: kExt is enabled on the instance
Cards look(XrInstance_T* instance, uint64_t system, bool asked);
// the message, on its own thread: the game goes on behind it
void tell(const Cards& c);

}   // namespace gpucard
