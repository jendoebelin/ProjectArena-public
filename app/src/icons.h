// ICONS (0.3.28): the menu's small pictures, beside the words on REPLAYS and MY REPLAYS (the owner, 2026-12-01: "The wording
// on the replay page may be a little hard to understand, is there pictures to go with workding that would make more
// sense?"). Drawn here in code, no image files: one atlas of 8 x 4 cells, 64 px each, white, the alpha the shape (16
// samples a pixel). Each shape lies in -1..1 (y up) and keeps clear of its cell's edge, so no cell bleeds into the next
#pragma once
#include <cmath>
#include <cstdint>
#include <vector>

namespace icons {

enum Icon : uint8_t {
    None, Rec, Bot, Replay, Save, Folder, Trophy, Stop, Back, Headset, Wide, Tall, Camera, Rewind, Play, Pause,
    Speed, Star, Trash, Film, Prev, Next, Ball,
    // (THE EFFORT CARD, 0.3.30: the owner, 2026-12-12, "images for Knuckle Guards or No Knuckle Guards, Shields or No
    // Shields, Timer or Rounds", and the three effort levels as one, two and three bars)
    Guard, NoGuard, Shield, NoShield, Timer, Rounds, Effort1, Effort2, Effort3,
    EffortClassic,   // (CLASSIC, 2026-12-21: the ball in its strike ring)
    Count
};
constexpr int kCell = 64, kCols = 8, kRows = 5, kW = kCell * kCols, kH = kCell * kRows;

// the icon's cell as the renderer's uv rectangle takes it: scale u, scale v, offset u, offset v (row 0 the top)
inline void uv(int icon, float out[4]) {
    out[0] = 1.f / kCols;
    out[1] = 1.f / kRows;
    out[2] = (float)(icon % kCols) / kCols;
    out[3] = (float)(icon / kCols) / kRows;
}

namespace detail {
inline bool circle(float x, float y, float cx, float cy, float r) { return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r; }
inline bool ring(float x, float y, float cx, float cy, float r, float t) {   // (r its outside, t its width)
    const float d = std::sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy));
    return d <= r && d >= r - t;
}
inline bool box(float x, float y, float cx, float cy, float hw, float hh) { return std::fabs(x - cx) <= hw && std::fabs(y - cy) <= hh; }
inline bool rbox(float x, float y, float cx, float cy, float hw, float hh, float r) {   // (corners rounded by r)
    const float qx = std::fabs(x - cx) - (hw - r), qy = std::fabs(y - cy) - (hh - r);
    if (qx <= 0 || qy <= 0) return qx <= r && qy <= r;
    return qx * qx + qy * qy <= r * r;
}
inline bool frame(float x, float y, float cx, float cy, float hw, float hh, float t) {
    return box(x, y, cx, cy, hw, hh) && !box(x, y, cx, cy, hw - t, hh - t);
}
inline float side(float ax, float ay, float bx, float by, float px, float py) { return (bx - ax) * (py - ay) - (by - ay) * (px - ax); }
inline bool tri(float x, float y, float ax, float ay, float bx, float by, float cx, float cy) {
    const float d1 = side(ax, ay, bx, by, x, y), d2 = side(bx, by, cx, cy, x, y), d3 = side(cx, cy, ax, ay, x, y);
    return (d1 >= 0 && d2 >= 0 && d3 >= 0) || (d1 <= 0 && d2 <= 0 && d3 <= 0);
}
inline bool seg(float x, float y, float ax, float ay, float bx, float by, float t) {   // (a line t thick each side)
    const float dx = bx - ax, dy = by - ay, L = dx * dx + dy * dy;
    float k = L > 0 ? ((x - ax) * dx + (y - ay) * dy) / L : 0;
    k = k < 0 ? 0 : k > 1 ? 1 : k;
    const float ex = x - (ax + k * dx), ey = y - (ay + k * dy);
    return ex * ex + ey * ey <= t * t;
}
inline bool star(float x, float y, float r, float ri) {   // (five points, one up)
    float px[10], py[10];
    for (int k = 0; k < 10; ++k) {
        const float a = 1.5707963f + (float)k * 0.62831853f, rr = k % 2 ? ri : r;
        px[k] = rr * std::cos(a);
        py[k] = rr * std::sin(a);
    }
    bool in = false;
    for (int i = 0, j = 9; i < 10; j = i++)
        if ((py[i] > y) != (py[j] > y) && x < (px[j] - px[i]) * (y - py[i]) / (py[j] - py[i]) + px[i]) in = !in;
    return in;
}
}  // namespace detail

// is (x, y) (-1..1, y up) in the icon's shape?
inline bool inside(int icon, float x, float y) {
    using namespace detail;
    switch (icon) {
    case Rec:   // (REPLAYS: ON - the recording dot)
        return ring(x, y, 0, 0, 0.82f, 0.15f) || circle(x, y, 0, 0, 0.46f);
    case Bot: {   // (RECORD MY BOT PLAY - a robot's head)
        const bool head = rbox(x, y, 0, -0.12f, 0.64f, 0.52f, 0.2f) &&
                          !(circle(x, y, -0.27f, -0.04f, 0.15f) || circle(x, y, 0.27f, -0.04f, 0.15f) || box(x, y, 0, -0.4f, 0.24f, 0.06f));
        return head || seg(x, y, 0, 0.4f, 0, 0.68f, 0.07f) || circle(x, y, 0, 0.78f, 0.13f) || box(x, y, -0.8f, -0.12f, 0.08f, 0.2f) ||
               box(x, y, 0.8f, -0.12f, 0.08f, 0.2f);
    }
    case Replay: {   // (REPLAY MY LAST MATCH - an arrow round, play in it)
        const float deg = std::atan2(y, x) * 57.29578f;
        const bool arc = ring(x, y, 0, 0, 0.76f, 0.14f) && !(deg > 40 && deg < 108);
        const float c = 0.76604f, s = 0.64279f, r = 0.69f, px = r * c, py = r * s, tx = -s, ty = c, nx = c, ny = s;
        const bool head = tri(x, y, px + tx * 0.34f, py + ty * 0.34f, px - tx * 0.04f + nx * 0.25f, py - ty * 0.04f + ny * 0.25f,
                              px - tx * 0.04f - nx * 0.25f, py - ty * 0.04f - ny * 0.25f);
        return arc || head || tri(x, y, -0.2f, 0.32f, -0.2f, -0.32f, 0.34f, 0);
    }
    case Save:   // (SAVE THIS MATCH - an arrow down into a tray)
        return box(x, y, 0, 0.44f, 0.11f, 0.4f) || tri(x, y, -0.42f, 0.06f, 0.42f, 0.06f, 0, -0.42f) || box(x, y, 0, -0.8f, 0.8f, 0.09f) ||
               box(x, y, -0.71f, -0.6f, 0.09f, 0.25f) || box(x, y, 0.71f, -0.6f, 0.09f, 0.25f);
    case Folder:   // (MY REPLAYS, MATCHES - a folder, play cut in it)
        return (rbox(x, y, 0, -0.1f, 0.86f, 0.62f, 0.1f) || rbox(x, y, -0.46f, 0.52f, 0.4f, 0.16f, 0.08f)) &&
               !tri(x, y, -0.16f, 0.16f, -0.16f, -0.38f, 0.3f, -0.11f);
    case Trophy: {   // (SAVE SCORE CARD - a cup)
        const bool cup = box(x, y, 0, 0.55f, 0.52f, 0.25f) || (circle(x, y, 0, 0.3f, 0.52f) && y <= 0.3f);
        const bool handles = (ring(x, y, -0.55f, 0.48f, 0.3f, 0.1f) && x < -0.4f) || (ring(x, y, 0.55f, 0.48f, 0.3f, 0.1f) && x > 0.4f);
        return cup || handles || box(x, y, 0, -0.38f, 0.09f, 0.18f) || box(x, y, 0, -0.68f, 0.42f, 0.1f);
    }
    case Stop: return rbox(x, y, 0, 0, 0.6f, 0.6f, 0.1f);
    case Back: return seg(x, y, -0.45f, 0, 0.8f, 0, 0.13f) || tri(x, y, -0.85f, 0, -0.3f, 0.52f, -0.3f, -0.52f);
    case Headset:   // (SAVE CLIP TO HEADSET, a clip's step - the headset: its lenses, the notch for the nose, the strap)
        return (rbox(x, y, 0, -0.04f, 0.84f, 0.46f, 0.22f) &&
                !(circle(x, y, -0.38f, -0.07f, 0.21f) || circle(x, y, 0.38f, -0.07f, 0.21f) || tri(x, y, -0.16f, -0.51f, 0.16f, -0.51f, 0, -0.22f))) ||
               box(x, y, -0.9f, 0, 0.07f, 0.13f) || box(x, y, 0.9f, 0, 0.07f, 0.13f);
    case Wide: return frame(x, y, 0, 0, 0.86f, 0.5f, 0.12f);
    case Tall: return frame(x, y, 0, 0, 0.5f, 0.86f, 0.12f);
    case Camera:   // (CAMERA - a video camera)
        return rbox(x, y, -0.18f, 0, 0.58f, 0.42f, 0.1f) || tri(x, y, 0.42f, 0, 0.88f, 0.38f, 0.88f, -0.38f);
    case Rewind: return tri(x, y, -0.9f, 0, -0.05f, 0.52f, -0.05f, -0.52f) || tri(x, y, -0.05f, 0, 0.8f, 0.52f, 0.8f, -0.52f);
    case Play: return tri(x, y, -0.45f, 0.7f, -0.45f, -0.7f, 0.72f, 0);
    case Pause: return box(x, y, -0.33f, 0, 0.16f, 0.64f) || box(x, y, 0.33f, 0, 0.16f, 0.64f);
    case Speed: {   // (SPEED - a gauge)
        const bool arc = ring(x, y, 0, -0.3f, 0.86f, 0.15f) && y >= -0.3f;
        return arc || seg(x, y, 0, -0.3f, 0.42f, 0.3f, 0.09f) || circle(x, y, 0, -0.3f, 0.15f);
    }
    case Star: return star(x, y + 0.06f, 0.9f, 0.37f);
    case Trash: {   // (DELETE - a bin)
        const bool body = y <= 0.36f && y >= -0.86f && std::fabs(x) <= 0.5f - 0.1f * (0.36f - y) / 1.22f;
        const bool slots = box(x, y, -0.17f, -0.25f, 0.06f, 0.42f) || box(x, y, 0.17f, -0.25f, 0.06f, 0.42f);
        return (body && !slots) || box(x, y, 0, 0.5f, 0.68f, 0.07f) || box(x, y, 0, 0.66f, 0.2f, 0.1f);
    }
    case Film: {   // (CLIPS - a strip of film)
        if (!box(x, y, 0, 0, 0.66f, 0.9f)) return false;
        for (int k = -2; k <= 2; ++k)
            if (box(x, y, -0.5f, 0.36f * (float)k, 0.07f, 0.08f) || box(x, y, 0.5f, 0.36f * (float)k, 0.07f, 0.08f)) return false;
        return !(box(x, y, 0, 0.42f, 0.3f, 0.34f) || box(x, y, 0, -0.42f, 0.3f, 0.34f));
    }
    case Prev: return seg(x, y, 0.3f, 0.62f, -0.3f, 0, 0.14f) || seg(x, y, -0.3f, 0, 0.3f, -0.62f, 0.14f);
    case Next: return seg(x, y, -0.3f, 0.62f, 0.3f, 0, 0.14f) || seg(x, y, 0.3f, 0, -0.3f, -0.62f, 0.14f);
    case Ball:   // (a match's step - a ball, its seams)
        return circle(x, y, 0, 0, 0.78f) && !ring(x, y, -1.12f, 0, 0.78f, 0.12f) && !ring(x, y, 1.12f, 0, 0.78f, 0.12f);
    case Guard: case NoGuard: {   // (KNUCKLE GUARDS - a fist from the front, a plate over its knuckles; NO KNUCKLE GUARDS - the bare fist)
        // (the fist: four fingers curled, their knuckles a row of bumps on top, the thumb across them, the wrist below)
        const bool fingers = rbox(x, y, 0, 0.2f, 0.62f, 0.34f, 0.12f) || circle(x, y, -0.465f, 0.52f, 0.155f) ||
                             circle(x, y, -0.155f, 0.56f, 0.155f) || circle(x, y, 0.155f, 0.56f, 0.155f) || circle(x, y, 0.465f, 0.52f, 0.155f);
        const bool gaps = (box(x, y, -0.31f, 0.36f, 0.025f, 0.34f) || box(x, y, 0, 0.38f, 0.025f, 0.34f) || box(x, y, 0.31f, 0.36f, 0.025f, 0.34f));
        const bool thumb = rbox(x, y, -0.12f, -0.2f, 0.5f, 0.13f, 0.11f);
        const bool palm = rbox(x, y, 0, -0.22f, 0.62f, 0.3f, 0.16f);
        const bool wrist = box(x, y, 0.04f, -0.7f, 0.38f, 0.2f);
        const bool thumbLine = seg(x, y, -0.62f, -0.06f, 0.38f, -0.06f, 0.03f) || seg(x, y, 0.38f, -0.06f, 0.38f, -0.34f, 0.03f);
        bool hand = ((fingers && !gaps) || palm || wrist) && !(thumbLine && !thumb) && !box(x, y, 0.04f, -0.5f, 0.38f, 0.025f);
        if (icon == NoGuard) return hand;
        // (the plate: across the knuckles, proud of the fist, a gap round it so it reads as a part of its own)
        const bool plate = rbox(x, y, 0, 0.6f, 0.84f, 0.17f, 0.1f);
        const bool around = rbox(x, y, 0, 0.6f, 0.92f, 0.25f, 0.13f);
        const bool ridge = box(x, y, 0, 0.6f, 0.66f, 0.025f);
        return (plate && !ridge) || (hand && !around);
    }
    case Shield: case NoShield: {   // (SHIELDS - a shield; NO SHIELDS - its outline, struck through)
        auto inShield = [&](float px, float py, float k) {   // (a heater shield, k its size: flat top, the sides curving to a point)
            px /= k; py /= k;
            if (py > 0.78f || py < -0.9f) return false;
            if (py >= 0.05f) return std::fabs(px) <= 0.72f;
            const float t = (0.05f - py) / 0.95f;
            return std::fabs(px) <= 0.72f * std::sqrt(std::max(0.f, 1.f - t * t));
        };
        if (icon == Shield) return inShield(x, y, 1.f) && !(inShield(x, y, 0.8f) && !inShield(x, y, 0.62f));
        const bool outline = inShield(x, y, 1.f) && !inShield(x, y, 0.84f);
        const bool slash = seg(x, y, -0.86f, -0.86f, 0.86f, 0.86f, 0.1f);
        return (outline && !seg(x, y, -0.86f, -0.86f, 0.86f, 0.86f, 0.2f)) || slash;
    }
    case Timer: {   // (TIMER - a stopwatch: its face, the hand at two minutes to go, the button on top)
        const bool face = ring(x, y, 0, -0.1f, 0.74f, 0.14f);
        const bool hand = seg(x, y, 0, -0.1f, 0, 0.38f, 0.08f) || seg(x, y, 0, -0.1f, 0.3f, -0.26f, 0.08f);
        return face || hand || box(x, y, 0, 0.76f, 0.2f, 0.07f) || box(x, y, 0, 0.66f, 0.07f, 0.06f) || circle(x, y, 0, -0.1f, 0.1f);
    }
    case Rounds:   // (ROUNDS - three rounds' marks: two won, one to play)
        return circle(x, y, -0.58f, 0, 0.26f) || circle(x, y, 0, 0, 0.26f) || ring(x, y, 0.58f, 0, 0.26f, 0.08f);
    case Effort1: case Effort2: case Effort3: {   // (LESSER, STANDARD, HARDER - one, two, three bars lit, rising)
        const int lit = icon - Effort1 + 1;
        for (int k = 0; k < 3; ++k) {
            const float cx = -0.56f + 0.56f * (float)k, top = -0.25f + 0.5f * (float)k, cy = (top - 0.8f) * 0.5f, hh = (top + 0.8f) * 0.5f;
            if (k < lit ? box(x, y, cx, cy, 0.18f, hh) : frame(x, y, cx, cy, 0.18f, hh, 0.07f)) return true;
        }
        return false;
    }
    case EffortClassic:   // (CLASSIC - the ball inside a ring, the strike zone it aims at)
        return ring(x, y, 0, 0, 0.8f, 0.12f) || circle(x, y, 0, 0, 0.36f);
    default: return false;
    }
}

// the atlas: kW x kH RGBA, white, row 0 the top
inline std::vector<uint8_t> atlas() {
    std::vector<uint8_t> px((size_t)kW * kH * 4, 255);
    for (int cell = 0; cell < kCols * kRows; ++cell) {
        const int ox = (cell % kCols) * kCell, oy = (cell / kCols) * kCell;
        for (int py = 0; py < kCell; ++py)
            for (int pxl = 0; pxl < kCell; ++pxl) {
                int n = 0;
                for (int s = 0; s < 16; ++s) {
                    const float x = ((float)pxl + ((float)(s % 4) + 0.5f) / 4.f) / kCell * 2.f - 1.f;
                    const float y = 1.f - ((float)py + ((float)(s / 4) + 0.5f) / 4.f) / kCell * 2.f;
                    n += inside(cell, x, y) ? 1 : 0;
                }
                px[((size_t)(oy + py) * kW + (size_t)(ox + pxl)) * 4 + 3] = (uint8_t)(n * 255 / 16);
            }
    }
    return px;
}

}  // namespace icons
