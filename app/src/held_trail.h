// THE CLASSIC HOLD'S FLOAT (0.3.33; astrobleem and the owner, 2026-12-26: "the way the ball floated was just like it
// does in" the original, "appropriate for classic"). In CLASSIC a held ball trails a moving hand: each frame it heads for
// where the hand held it kDelay ago, closing in at kRate a second, in the hand's own space. A steady move leaves it about
// 2.2 cm behind for every 1 m/s, a still hand has it exactly in its place. Drawn only: the game holds and throws the ball
// from where it did (so does the original: her 26 throws there left within a centimetre of the hand's place, not behind it)
#pragma once
#include <algorithm>
#include "math3d.h"

struct HeldTrail {
    static constexpr float kDelay = 0.0217f, kRate = 16.f;
    static constexpr int kN = 32;   // (at 90 frames a second a third of a second)
    Vec3 off{0, 0, 0};              // how far from its place the ball is drawn, in the grip's space
    void reset() { n = 0; clock = 0; off = {0, 0, 0}; }
    // a frame of a hand at `grip` holding a ball at `hold` in its space; hand: which (another one starts afresh)
    void step(const Pose& grip, const Vec3& hold, int hand, float dt) {
        const Vec3 now = grip.transform(hold);
        if (n && (hand != who || length(now - at[(head + kN - 1) % kN]) > 0.5f)) reset();   // (another hand, or moved to another place)
        who = hand;
        if (dt <= 0.f && n) return;
        clock += dt;
        at[head] = now;
        when[head] = clock;
        head = (head + 1) % kN;
        n = std::min(n + 1, kN);
        Vec3 past = now;
        const float want = clock - kDelay;
        for (int i = 1; i <= n; ++i) {   // (from the newest back to the first at or before that moment; between the two)
            const int k = (head + kN - i) % kN;
            if (when[k] <= want) {
                if (i > 1) {
                    const int k1 = (k + 1) % kN;
                    past = lerp(at[k], at[k1], (want - when[k]) / std::max(1e-5f, when[k1] - when[k]));
                } else past = at[k];
                break;
            }
            past = at[k];
        }
        off += (grip.q.conj().rotate(past - now) - off) * std::min(1.f, kRate * dt);
        if (clock > 1000.f) { for (float& w : when) w -= clock; clock = 0; }   // (a float's milliseconds, however long it's held)
    }
private:
    Vec3 at[kN];
    float when[kN] = {};
    float clock = 0;
    int n = 0, head = 0, who = -1;
};
