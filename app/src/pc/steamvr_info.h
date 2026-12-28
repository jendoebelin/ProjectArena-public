// WHAT STEAMVR SAYS IN ITS OWN SETTINGS FILE (steamvr.vrsettings, read only), which OpenXR doesn't pass on:
//   the headset's model: SteamVR hands PS VR2's and Steam Frame's controllers to a game as Quest's Touch, with nothing to
//     say so, and their buttons have other names (controls.h)
//   the colour key: over Steam Link a game shows your room by drawing SteamVR's key colour, once its KEY MODE for this
//     game is KEY CONTENT (Per-Application Video Settings; SteamVR 2.19). The game draws the colour chosen there. Only where
//     SteamVR has no blend mode for it: with Steam Link 2.1 it had one (ALPHA_BLEND, 2026-12-27)
// Only these are taken from it. No OpenXR here (app/tests/test_pchands.cpp)
#pragma once
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>

namespace steaminfo {

// the text of "name": { ... } at the file's top level, or of "name": value within one ("" if it isn't there)
inline std::string field(const std::string& s, const std::string& name) {
    int depth = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '{' || c == '[') { ++depth; continue; }
        if (c == '}' || c == ']') { --depth; continue; }
        if (c != '"') continue;
        size_t e = i + 1;
        while (e < s.size() && s[e] != '"') e += s[e] == '\\' ? 2 : 1;
        if (e >= s.size()) return "";
        const bool here = depth == 1 && s.compare(i + 1, e - i - 1, name) == 0;
        i = e;
        size_t v = e + 1;
        while (v < s.size() && std::isspace((unsigned char)s[v])) ++v;
        if (!here || v >= s.size() || s[v] != ':') continue;
        ++v;
        while (v < s.size() && std::isspace((unsigned char)s[v])) ++v;
        if (v >= s.size()) return "";
        size_t to = v;
        if (s[v] == '"') {
            for (to = v + 1; to < s.size() && s[to] != '"';) to += s[to] == '\\' ? 2 : 1;
            return to < s.size() ? s.substr(v + 1, to - v - 1) : "";
        }
        if (s[v] == '{' || s[v] == '[') {
            int d = 0;
            for (; to < s.size(); ++to) {
                if (s[to] == '"') { for (++to; to < s.size() && s[to] != '"';) to += s[to] == '\\' ? 2 : 1; continue; }
                if (s[to] == '{' || s[to] == '[') ++d;
                if ((s[to] == '}' || s[to] == ']') && --d == 0) return s.substr(v, to - v + 1);
            }
            return "";
        }
        while (to < s.size() && s[to] != ',' && s[to] != '}' && !std::isspace((unsigned char)s[to])) ++to;
        return s.substr(v, to - v);
    }
    return "";
}
inline std::string unescape(const std::string& s) {   // (a path's \\ and \/)
    std::string r;
    for (size_t i = 0; i < s.size(); ++i) r += s[i] == '\\' && i + 1 < s.size() ? s[++i] : s[i];
    return r;
}
// openvrpaths.vrpath's first "config" folder
inline std::string configDir(const std::string& vrpath) {
    const std::string l = field(vrpath, "config");
    const size_t a = l.find('"');
    if (a == std::string::npos) return "";
    size_t e = a + 1;
    while (e < l.size() && l[e] != '"') e += l[e] == '\\' ? 2 : 1;
    return e < l.size() ? unescape(l.substr(a + 1, e - a - 1)) : "";
}

enum Pad { PAD_TOUCH, PAD_PSVR2, PAD_FRAME };   // (which names its Touch-shaped buttons go by: controls::g_touchNames)
struct Info {
    std::string model, driver;
    int pad = PAD_TOUCH;
    bool link = false;   // over Steam Link
    int key = 0;         // the key colour drawn for this game (1..6, below), 0: KEY CONTENT isn't on
};
constexpr int kAuto = 0, kProtect = 1, kKeyContent = 2;   // (its chromaKeyMode)
inline Info read(const std::string& s, const std::string& appKey) {
    Info r;
    const std::string last = field(s, "LastKnown"), app = field(s, appKey);
    r.model = field(last, "HMDModel");
    r.driver = field(last, "ActualHMDDriver");
    std::string m = r.model + " " + r.driver + " " + field(last, "HMDManufacturer");
    std::transform(m.begin(), m.end(), m.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    r.pad = m.find("playstation") != std::string::npos || m.find("psvr2") != std::string::npos || m.find("ps vr2") != std::string::npos ? PAD_PSVR2
          : m.find("steam frame") != std::string::npos || m.find("frame_hmd") != std::string::npos ? PAD_FRAME : PAD_TOUCH;
    r.link = r.driver == "vrlink";
    // (SteamVR 2.19.7 saves a game's own as chromaKeyMode and chromaKeyColor, seen 2026-12-27; its page calls them
    // chroma_key_*: either is read)
    auto own = [&](const char* a, const char* b) { const std::string v = field(app, a); return v.empty() ? field(app, b) : v; };
    if (r.link && std::atoi(own("chromaKeyMode", "chroma_key_mode").c_str()) == kKeyContent) {
        const std::string c = own("chromaKeyColor", "chroma_key_color");
        const int k = c.empty() ? 2 : std::atoi(c.c_str());   // (2, green: SteamVR's own standard)
        r.key = k >= 1 && k <= 6 ? k : 2;
    }
    return r;
}
// a key colour as SteamVR numbers them (its settings page: 1 red, 2 green, 3 blue, 4 cyan, 5 magenta, 6 yellow)
inline void keyRgb(int key, unsigned char px[4]) {
    static const unsigned char c[7][3] = {{0, 0, 0}, {255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {0, 255, 255}, {255, 0, 255}, {255, 255, 0}};
    const int k = key < 0 || key > 6 ? 0 : key;
    px[0] = c[k][0]; px[1] = c[k][1]; px[2] = c[k][2]; px[3] = 255;
}
inline const char* keyName(int key) {
    static const char* const n[7] = {"NONE", "RED", "GREEN", "BLUE", "CYAN", "PINK", "YELLOW"};
    return n[key < 0 || key > 6 ? 0 : key];
}

}   // namespace steaminfo
