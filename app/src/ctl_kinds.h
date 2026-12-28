// EVERYONE'S OWN CONTROLLER (0.3.33; the owner, 2026-12-27: "i want whatever controller they are using to appear in their
// gauntlet"): the kinds of controller the game has a model of (app/assets_open/controllers/<name>_<left|right>.glb, from
// astrobleem's package of the WebXR Input Profiles' models), which one a player holds, and how the hand opens for it.
// The hand is the owner's own on the Touch Plus for every kind (kRefHand), with its gauntlet, guard and shield caster;
// each controller was moved into that hand's grip (its .glb is in the grip frame already) and fingers that would still
// enter it are opened a few degrees. The kind goes with the player's hands (HandInput::ctl; Net, Replay): 4 bits
#pragma once
#include <cstdint>
#include <cstring>
#include <string>

namespace ctlkind {
enum : uint8_t { UNKNOWN, QUEST3, QUEST2, QUESTPRO, PICO4, PICO4U, RIFTS, RIFT, INDEX, VIVE, COSMOS, FOCUS3, WMR, REVERB,
                 kCount,        // (the kinds with a model: 1 to kCount - 1)
                 OTHER = 15 };  // known to be none of these (PS VR2's, Steam Frame's): the gauntlet with an empty hand
// UNKNOWN: a player on a version before 0.3.33, or a bot: drawn holding the viewer's own kind, as always
struct Kind { const char* name; int8_t open[4]; };   // open: degrees each of the index's, middle's, ring's and little's joints turn
static constexpr Kind kKinds[kCount] = {
    {"", {0, 0, 0, 0}},
    {"quest3", {0, 0, 0, 0}},            // Quest 3 and 3S
    {"quest2", {-3, -3, -3, -3}},        // Quest 2
    {"questpro", {0, -3, -3, -3}},       // Quest Pro
    {"pico4", {0, -3, -3, -3}},          // PICO 4 and 4 Pro
    {"pico4u", {-3, -3, -6, 0}},         // PICO 4 Ultra
    {"rifts", {-3, -3, -6, -3}},         // Rift S and the first Quest
    {"rift", {0, 0, -3, 0}},             // Rift
    {"index", {-6, 0, -3, -3}},          // Valve Index
    {"vive", {0, -3, -6, -3}},           // Vive's wand
    {"cosmos", {0, -3, -3, -3}},         // Vive Cosmos
    {"focus3", {-3, -6, -3, -3}},        // Vive Focus 3, Focus Vision and XR Elite
    {"wmr", {0, 0, -3, -3}},             // Windows Mixed Reality
    {"reverb", {0, -3, -3, 0}},          // HP Reverb G2
};
inline uint8_t valid(int k) { return (k > UNKNOWN && k < kCount) || k == OTHER ? (uint8_t)k : (uint8_t)UNKNOWN; }
inline uint8_t byName(const std::string& s) {
    for (int k = 1; k < kCount; ++k) if (s == kKinds[k].name) return (uint8_t)k;
    return UNKNOWN;
}

// which kind is in a player's hands: headset, its names (Quest and PICO: ro.product.model; a PC: the OpenXR system's name
// and, through SteamVR, the headset's model in its settings), and profile, the interaction profile the runtime says is
// bound. An Index controller or a Vive wand is told by its profile, whichever headset it is used with; the rest by the
// headset, as SteamVR passes most of them on as a Touch. Never a guess: OTHER when no name is known
inline uint8_t detect(const std::string& headset, const std::string& profile) {
    std::string n;
    for (char c : headset) n += (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
    auto has = [&](const char* s) { return n.find(s) != std::string::npos; };
    auto held = [&](const char* s) { return profile.find(s) != std::string::npos; };
    if (held("valve/index_controller")) return INDEX;
    if (held("htc/vive_controller")) return VIVE;
    if (held("bytedance/pico4s_controller") || held("bytedance/pico_ultra_controller")) return PICO4U;
    if (held("bytedance/pico4_controller")) return PICO4;
    if (has("quest 3") || has("quest3")) return QUEST3;
    if (has("quest pro") || has("questpro")) return QUESTPRO;
    if (has("quest 2") || has("quest2") || has("miramar")) return QUEST2;   // (Miramar: Quest 2 over Link, to SteamVR)
    if (has("rift s")) return RIFTS;
    if (has("rift")) return RIFT;
    if (has("quest")) return RIFTS;   // (the first Quest's are the Rift S's)
    if (has("pico") && has("ultra")) return PICO4U;
    if (has("a9210")) return PICO4U;
    if (has("pico 4") || has("pico4") || has("a8110") || has("a81e0")) return PICO4;
    if (has("cosmos")) return COSMOS;
    if (has("focus 3") || has("focus3") || has("focus vision") || has("xr elite")) return FOCUS3;
    if (has("reverb") && (has("g2") || has("g20"))) return REVERB;
    if (held("microsoft/motion_controller")) return WMR;
    return OTHER;
}
}  // namespace ctlkind
