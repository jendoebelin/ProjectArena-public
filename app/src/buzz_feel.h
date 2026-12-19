// THE BUZZ AND THE TEE NUDGE (0.3.32; the owner, 2026-12-17, on her Quest 3, BUZZ: STANDARD: "haptic feedback while
// holding and throwing the ball needs to be much stronger. And so does the haptic feedback from hitting the ball on the
// stand without pulling the trigger and the ball needs to move a little but not enough to leave the stand for a throw").
// Every BUZZ choice (STANDARD, BY BALL SIZE, CLASSIC):
//  - holding your ball: a buzz while you move it (kHoldFloor, more as you swing it; none held still: 12-17 later);
//    CLASSIC's swing hum and BALL FEEL HEAVY's hum on top, whichever is stronger
//  - the throw: a near full strength pulse (was 0.6 for 80 ms in STANDARD; none in CLASSIC)
//  - your hand touching or hitting your ball on its stand, the trigger not pulled: a knock by the hand's speed
// The nudge: that touch rocks the DRAWN ball (and its glow, arcs and shell) a few cm on a damped spring, back and still
// in under half a second. Drawing only, your own ball in your own view: the game's ball, the network, who can take it
// and when, and the strike rule are untouched. buzz_feel.h is maths only (tested in app/tests/test_game.cpp)
#pragma once
#include "math3d.h"
#include <algorithm>
#include <cmath>

namespace buzzfeel {

enum Choice { kStandard = 0, kBySize = 1, kClassic = 2 };
struct Pulse { float amp, sec; };

constexpr float kHoldFloor = 0.30f;   // holding and moving it: at least this (0..1, Quest's XR amplitude)
// (the owner, 2026-12-17, after trying it: "it should only happen while moving the ball and on grab not holding still
// with the ball in hand": nothing while the hand is still, the buzz fading in from kStillSpeed to kMovingSpeed, over the
// tracking's own jitter; the grab keeps its pulse, Grab in main.cpp)
constexpr float kStillSpeed = 0.25f, kMovingSpeed = 0.45f;   // m/s

// the held ball's buzz this frame: hand speed (m/s), heft 0..1 (ballHeft: grown, BUZZ BY BALL SIZE), heavy = BALL FEEL
// WEIGHT HEAVY in the room. 0 with the hand still
inline float holdAmp(int choice, float speed, float heft, bool heavy) {
    const float moving = clampf((speed - kStillSpeed) / (kMovingSpeed - kStillSpeed), 0.f, 1.f);
    if (choice == kClassic) return moving * std::max(kHoldFloor, clampf(speed / 4.5f, 0.f, 1.f));   // (CLASSIC's swing hum)
    float a = kHoldFloor + 0.15f * clampf(speed / 4.f, 0.f, 1.f);
    if (choice == kBySize) a += 0.15f * clampf(heft, 0.f, 1.f);
    a *= moving;
    if (heavy) a = std::max(a, clampf((speed - 1.f) / 6.f, 0.f, 0.6f));   // (HEAVY's hum, as ever)
    return std::min(a, 1.f);
}
// the throw's pulse (BY BALL SIZE: a heavier ball's longer)
inline Pulse throwPulse(int choice, float heft) {
    if (choice == kBySize) return {1.f, 0.12f * (1.f + 0.9f * clampf(heft, 0.f, 1.f))};
    return {1.f, 0.12f};
}
// the knock of a hand on your ball on its stand, by the hand's speed (m/s): a touch 0.5, a hit from 2 m/s full
inline Pulse knockPulse(float speed) {
    const float s = clampf(speed / 2.f, 0.f, 1.f);
    return {0.5f + 0.5f * s, 0.05f + 0.04f * s};
}

// ---- the tee nudge: the drawn ball's offset from where the game has it, on a damped spring ----
constexpr float kNudgeMax = 0.04f;     // never more than 4 cm off (the ball's radius is 10 cm: it never leaves the stand)
constexpr float kNudgeOmega = 24.f;    // rad/s (3.8 Hz: a quick rock)
constexpr float kNudgeZeta = 0.35f;    // a couple of wobbles, still in under 0.5 s
constexpr float kHandRadius = 0.045f;  // a hand's touch round its palm and knuckle points
constexpr float kTouchExit = 0.015f;   // (it must come 1.5 cm further out before another touch counts)
struct Nudge { Vec3 off{0, 0, 0}, vel{0, 0, 0}; };

// a touch: the hand's velocity (m/s) and, when it is barely moving, from the hand toward the ball
inline void kick(Nudge& n, const Vec3& handVel, const Vec3& handToBall) {
    const float sp = length(handVel);
    const Vec3 dir = sp > 0.05f ? handVel / sp : normalize(handToBall);
    const float dv = std::min(kNudgeMax * kNudgeOmega, 0.25f + 0.4f * sp);   // (peak about dv / omega: 1 to 4 cm)
    n.vel += dir * dv;
}
inline void step(Nudge& n, float dt) {
    if (!(dt > 0.f)) return;
    dt = std::min(dt, 0.1f);
    const int k = std::max(1, (int)std::ceil(dt * 480.f));
    const float h = dt / k;
    for (int i = 0; i < k; ++i) {
        const Vec3 acc = n.off * (-kNudgeOmega * kNudgeOmega) - n.vel * (2.f * kNudgeZeta * kNudgeOmega);
        n.vel += acc * h;
        n.off += n.vel * h;
        const float l = length(n.off);
        if (l > kNudgeMax) {   // (held at the limit: the outward part of its speed gone)
            const Vec3 u = n.off / l;
            n.off = u * kNudgeMax;
            const float out = dot(n.vel, u);
            if (out > 0.f) n.vel -= u * out;
        }
    }
    if (length(n.off) < 1e-4f && length(n.vel) < 1e-3f) n = Nudge{};
}
// a touch starting: the hand's distance from the ball's middle against the ball's radius (hysteresis: `in` remembers)
inline bool touchStarts(bool& in, float dist, float ballR) {
    const float r = ballR + kHandRadius;
    if (!in && dist < r) { in = true; return true; }
    if (in && dist > r + kTouchExit) in = false;
    return false;
}

}  // namespace buzzfeel
