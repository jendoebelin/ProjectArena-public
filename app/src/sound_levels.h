// How loud an event's sound plays where you are (Audio::onEvent; app/tests/mix_demo.cpp renders a match with it)
#pragma once
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include "math3d.h"

// nearer, louder: all of it within a metre, a fifth at 9 m, never under 0.15
inline float eventGain(float metres) { return clampf(2.0f / (1.0f + metres), 0.15f, 1.f); }

// 0.3.27 (the owner, 2026-11-28, of a practice match against a bot: "the shield sound is also loudly pronounced compared
// to other sounds", and the opponent's "disproportionately loud"; of 6 dB down: "wasn't quiet enough"; of 10, 14 and
// 18 dB down: "16db down"): your own shield's block and break 16 dB down (the two play together, the break 2 s long:
// the loudest sound at your hands, 3 dB over a catch), and a strike on your zone (a metre behind your head: 16 dB over
// yours on the other player, 14 m away). Then, in the headset: "the bot's throwing ball sound was the right level, my
// ball throwing sound was too loud now": your throws 16 dB down too, as loud at your hand as the bot's from across the
// court (0.15 there). Then: "the unnevenness of the ball sounds in game are wrong with the bot's ball sounds being
// louder than your own. Make them both the same including the return ball sound": a ball's sounds in a match (its
// throw, a throw that fails, its bounces, a strike, a shield's block and break, its return from the back wall) play
// alike whoever's ball it is: the bot's ball had turned for home at the wall a few metres behind you (0.53) and bounced
// near you, yours 16 m off (0.15). Not one level everywhere, though: in a recording the owner made of a match in another
// game (2026-11-28), the sounds at your end were 5-7 dB over the same sounds at the far end; the owner, of 6 dB here:
// "yes". So 6 dB between a metre from you and the far end (kNearFar: eventGain's 16.5 dB, gentler), your end where
// you set it (throws, strikes and shields 0.158 at your hands), bounces and the return from 0.398 near you; then the
// sounds sit over the arena's hum as that recording's did, about 17 dB at your end and 11 dB at the far end. Then (the
// owner, of renders warmer by 6 and 10 dB: "warmer tone, the ball spawn sound is also louder than i want and needs to be
// warmer, the ball sounds need to be slightly louder maybe by a couple db"): the ball sounds 2 dB up (0.2 and 0.5 at your
// end, from 0.158 and 0.398); your new ball's sounds (SPAWN, SPAWN RISE) 10 dB down at your end, 6 dB under that far off
// (they were by distance, at your spot: 12-15 dB over the ball sounds there), and deeper and softer (warmClip below).
// Watching (the lobby's bots, spectating, viewing, waiting your turn): by distance, as before, the throws, shields and
// strikes 8 dB down for every player (the owner, of the lobby's bots, one of them taken for you and 16 dB under the
// other: "make them match"; then "16 is too low but the other one is too high lets make them both meet in the middle").
// Every other sound (your catches and grabs, a hit, the crowd) by distance, as always
constexpr float kBallLevel = 0.2f, kBallTravelLevel = 0.5f, kSpawnLevel = 0.316f, kWatchingLevel = 0.398f;
constexpr float kNearFar = 0.3654f;   // (eventGain to this power: 1 within a metre .. 0.5 at the far end, 0.15 ^ 0.3654)
inline bool isThrowSound(const std::string& key) {
    return key == "ThrowSlow" || key == "ThrowMed" || key == "ThrowFast" || key == "ThrowFull" || key == "ThrowFail";
}
inline bool isShieldSound(const std::string& key) { return key == "ShieldBlock" || key == "ShieldBreak"; }
inline bool isSpawnSound(const std::string& key) { return key == "Spawn" || key == "SpawnRise"; }
// how loud an event's sound plays `metres` from you (watching: you aren't playing in this match)
inline float eventLevel(const std::string& key, float metres, bool watching) {
    const bool hit = isThrowSound(key) || isShieldSound(key) || key == "Strike";
    const bool travel = key == "Bounce" || key == "Returned", spawn = isSpawnSound(key);
    if (!watching && (hit || travel || spawn))
        return (hit ? kBallLevel : travel ? kBallTravelLevel : kSpawnLevel) * std::pow(eventGain(metres), kNearFar);
    return eventGain(metres) * (watching && hit ? kWatchingLevel : 1.f);
}

// WARMER (0.3.27; the owner, 2026-11-28, after their recording of another game, whose sounds are deep where ours are
// bright, and renders of ours warmer by 6 and 10 dB: "warmer tone"): the game's sounds (every sound clip, the ambience
// and the balls in flight; not voice chat, not the music) through a high shelf, kWarmDb above about kWarmHz
constexpr float kWarmHz = 2000.f, kWarmDb = -6.f;
struct HighShelf {   // Robert Bristow-Johnson's cookbook high shelf, slope 1; interleaved stereo, its state kept between blocks
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z[2][4] = {};   // (each side: x1, x2, y1, y2)
    void set(float hz, float db, float rate = 48000.f) {
        const double A = std::pow(10.0, db / 40.0), w0 = 2 * 3.14159265358979 * hz / rate, c = std::cos(w0);
        const double sA = 2 * std::sqrt(A) * std::sin(w0) / 2 * std::sqrt(2.0);
        const double a0 = (A + 1) - (A - 1) * c + sA;
        b0 = float(A * ((A + 1) + (A - 1) * c + sA) / a0);
        b1 = float(-2 * A * ((A - 1) + (A + 1) * c) / a0);
        b2 = float(A * ((A + 1) + (A - 1) * c - sA) / a0);
        a1 = float(2 * ((A - 1) - (A + 1) * c) / a0);
        a2 = float(((A + 1) - (A - 1) * c - sA) / a0);
    }
    void run(float* lr, int frames, int channels = 2) {
        for (int ch = 0; ch < channels; ++ch) {
            float* s = z[ch];
            for (int f = 0; f < frames; ++f) {
                const float x = lr[f * channels + ch];
                const float y = b0 * x + b1 * s[0] + b2 * s[1] - a1 * s[2] - a2 * s[3];
                s[1] = s[0]; s[0] = x; s[3] = s[2]; s[2] = y;
                lr[f * channels + ch] = y;
            }
        }
    }
};

// your new ball, deeper and softer: SPAWN (a tone about 500 Hz) and SPAWN RISE (most of it 250 Hz .. 1 kHz) are past a
// 2 kHz shelf's reach, so their clips are played lower (at kSpawnPitch: about four semitones down, a quarter longer) and
// softened above 1 kHz (kSpawnShelfDb) once, when first played
constexpr float kSpawnPitch = 0.8f, kSpawnShelfHz = 1000.f, kSpawnShelfDb = -8.f;
inline void warmClip(std::vector<float>& s, int channels, float pitch = kSpawnPitch) {   // (48 kHz, interleaved)
    const size_t frames = s.size() / channels;
    if (frames < 2 || pitch <= 0.f) return;
    const size_t out = size_t(double(frames - 1) / pitch) + 1;
    std::vector<float> o(out * channels);
    for (size_t i = 0; i < out; ++i) {   // (linear: the source read `pitch` frames a frame)
        const double src = double(i) * pitch;
        const size_t i0 = std::min(frames - 1, size_t(src)), i1 = std::min(frames - 1, i0 + 1);
        const float t = float(src - double(i0));
        for (int c = 0; c < channels; ++c) o[i * channels + c] = s[i0 * channels + c] * (1 - t) + s[i1 * channels + c] * t;
    }
    HighShelf sh;
    sh.set(kSpawnShelfHz, kSpawnShelfDb);
    sh.run(o.data(), int(out), channels);
    s.swap(o);
}
