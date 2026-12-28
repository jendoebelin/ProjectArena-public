// SEND MY SETTINGS (0.3.30; the owner, 2026-12-12: "a button that sends settings to a friend, so they can have one of
// their saved settings slots the same as their friend without setting each individual"; asked how, she chose sending
// to a player in the same room over a share code). MY SAVES' numbers for a room, from one player to another in the
// room, through its host (net.cpp's MSG_SETTINGS). Here: the message's body, its reading, the list in the host's HEIRS
// of who takes them, and the limits on what a game takes in. The game that gets them clamps every number as it does a
// slot read from settings.cfg (main.cpp rulesOfSave) and keeps nothing until its player picks a slot.
#pragma once
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace sendset {

// The body, after the packet's header:
//   what (u8)   1: an offer (anything else: from a later game, not read)
//   to (u32)    the session it is for
//   from (u32)  the session it is from, as the room's host vouches (a guest sends 0: the host fills it in)
//   room (u8)   0 SQUARE, 1 DIAMOND, 2 FOUR CORNERS, 3 FIREBALL BLITZ
//   n (u8)      how many numbers, then n of them (i16 each) in MY SAVES' order (main.cpp saveOfRules)
// 11 + 2n bytes: 89 for this game's 39 (0.3.33: 27 rules, the bot's three as none, CLASSIC's nine). A later game may put
// more after them; a body over kMaxBody is not read.
constexpr uint8_t kOffer = 1;
constexpr int kMinFields = 23;        // MY SAVES' oldest slots (0.3.26: main.cpp kSaveFields)
constexpr int kMaxFields = 48;        // the most read (settings.cfg keeps 23 + 16 of a slot: this game's 39, saved_rules.h; one more needs that raised)
constexpr size_t kMaxBody = 128;
// JOIN's byte after the version (0.3.30: older hosts stop reading at the version): 1, this game takes them
constexpr uint8_t kJoinTakes = 1;

struct Offer {
    uint32_t to = 0, from = 0;
    int room = 0;
    std::vector<int> fields;
};

inline std::vector<uint8_t> write(const Offer& o) {
    std::vector<uint8_t> b;
    auto u32 = [&](uint32_t v) { for (int k = 0; k < 4; ++k) b.push_back((uint8_t)(v >> (8 * k))); };
    b.push_back(kOffer);
    u32(o.to);
    u32(o.from);
    b.push_back((uint8_t)(o.room < 0 ? 0 : o.room > 3 ? 3 : o.room));
    const size_t n = o.fields.size() < (size_t)kMaxFields ? o.fields.size() : (size_t)kMaxFields;
    b.push_back((uint8_t)n);
    for (size_t i = 0; i < n; ++i) {
        const int v = o.fields[i] < -32768 ? -32768 : o.fields[i] > 32767 ? 32767 : o.fields[i];
        const uint16_t u = (uint16_t)(int16_t)v;
        b.push_back((uint8_t)(u & 0xFF));
        b.push_back((uint8_t)(u >> 8));
    }
    return b;
}

// false: not an offer this game reads (another `what`, a room or count out of range, cut short, or too long)
inline bool read(const uint8_t* p, size_t len, Offer& o) {
    if (!p || len < 11 || len > kMaxBody || p[0] != kOffer) return false;
    auto u32 = [&](size_t at) { return (uint32_t)p[at] | (uint32_t)p[at + 1] << 8 | (uint32_t)p[at + 2] << 16 | (uint32_t)p[at + 3] << 24; };
    Offer x;
    x.to = u32(1);
    x.from = u32(5);
    x.room = p[9];
    const int n = p[10];
    if (x.room > 3 || n < kMinFields || n > kMaxFields || len < 11 + 2 * (size_t)n) return false;
    for (int i = 0; i < n; ++i) x.fields.push_back((int)(int16_t)(uint16_t)(p[11 + 2 * i] | p[12 + 2 * i] << 8));
    o = x;
    return true;
}

// HEIRS' last part (hosts from 0.3.30; older clients stop reading at the people removed): who in the room takes them,
// a count (u8) and their sessions (u32 each), the host first. At most kMaxTakers
constexpr size_t kMaxTakers = 16;
inline void writeTakers(std::vector<uint8_t>& b, const std::vector<uint32_t>& ids) {
    const size_t n = ids.size() < kMaxTakers ? ids.size() : kMaxTakers;
    b.push_back((uint8_t)n);
    for (size_t i = 0; i < n; ++i)
        for (int k = 0; k < 4; ++k) b.push_back((uint8_t)(ids[i] >> (8 * k)));
}
// from p (moved past it); false: cut short (ids as they were). Nothing there (an older host): true, and nobody
inline bool readTakers(const uint8_t*& p, const uint8_t* e, std::vector<uint32_t>& ids) {
    std::vector<uint32_t> v;
    if (p < e) {
        const size_t n = *p;
        if ((size_t)(e - p) < 1 + 4 * n) return false;
        for (size_t i = 0; i < n; ++i) {
            const uint8_t* q = p + 1 + 4 * i;
            const uint32_t id = (uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24;
            if (id && i < kMaxTakers) v.push_back(id);
        }
        p += 1 + 4 * n;
    }
    ids = v;
    return true;
}

// What a game takes in: one offer every kGapAny seconds from anyone, and from the same person one every kGapSame
// (the receiving game also keeps only one waiting for its player's answer, and none from a muted player: main.cpp)
struct Gate {
    static constexpr double kGapAny = 3.0, kGapSame = 10.0;
    double lastAny = -1e9;
    std::vector<std::pair<uint32_t, double>> last;   // (sender, when): the latest 16
    bool pass(uint32_t from, double now) {
        if (now - lastAny < kGapAny) return false;
        for (const auto& x : last)
            if (x.first == from && now - x.second < kGapSame) return false;
        lastAny = now;
        for (auto& x : last)
            if (x.first == from) { x.second = now; return true; }
        if (last.size() >= 16) last.erase(last.begin());
        last.push_back({from, now});
        return true;
    }
};

}   // namespace sendset
