// THE BALL'S WEIGHT, HEARD (0.3.30; the owner, 2026-12-12: "About heavier and bigger, the sound doesn't match this,
// what would give the audible effect that there was something different, growing, deeper, echoeyier, i honestly am up
// for suggestions here"): a ball's own sounds (its bounces, throws, grabs, catches, hits, shield and knuckle blocks,
// strikes) played lower, softer at the top and with more of the arena's echo the bigger it has grown, and with WEIGHT:
// HEAVY; and a short deep swell when it grows. Not the crowd, the announcer, the music, voice chat or the menus. An
// option to try first (SETTINGS > VOICE AND MUTES > BALL SOUND BY SIZE, off): the game sounds as it did until the owner
// decides. The headset's own speakers play little under about 100 Hz, so nothing here leans on sub-bass: deeper is the
// sounds' weight moved down toward 100-300 Hz, where they can still be heard.
// Audio::mix plays every clip through mixVoice (a voice with no shape exactly as before) and the echo through
// ArenaEcho; makeSwell is the swell, made here (no sound file). app/tests/test_game.cpp checks them.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

struct SoundShape {
    float semitones = 0;   // under 0: played slower, so lower and longer (-12: an octave down, twice as long)
    float soften = 0;      // 0 as recorded .. 1: a gentle low-pass (one pole), from about 16 kHz down to 800 Hz
    float echo = 0;        // 0 none .. 1: how much of it goes to the arena echo
};

// how far a ball has grown: 0 at the size it starts at .. 1 at the largest the rules let it grow to (largest:
// Game::strikeScale(maxStrikes), BALL GROWTH's share of the growth under the cap; BALL GROWTH NONE: always 0)
inline float grownShare(float scale, float largest) {
    if (!(largest > 1.0001f)) return 0.f;
    return std::max(0.f, std::min(1.f, (scale - 1.f) / (largest - 1.f)));
}

// a ball's sounds by how far it has grown and WEIGHT: HEAVY (BALL_WEIGHT): 5 semitones lower at the largest and 1.5 more
// with HEAVY, softer at the top with both; a little of the echo from the start, more as it grows
constexpr float kGrowSemitones = -5.f, kGrowSoften = 0.6f, kEchoFrom = 0.15f, kGrowEcho = 0.45f;
constexpr float kHeavySemitones = -1.5f, kHeavySoften = 0.15f;
inline SoundShape ballSoundShape(float grown, bool heavy) {
    const float s = std::max(0.f, std::min(1.f, grown));
    SoundShape sh;
    sh.semitones = kGrowSemitones * s + (heavy ? kHeavySemitones : 0.f);
    sh.soften = kGrowSoften * s + (heavy ? kHeavySoften : 0.f);
    sh.echo = kEchoFrom + kGrowEcho * s;
    return sh;
}

// BALL SOUND: CLASSIC DEEP (0.3.33; the owner, 2026-12-22, CLASSIC on MOJO: "The sounds are still too dinky"; the
// original's are deep, her recording: sound-reference): every ball sound kClassicSemitones lower from the start, softer at
// the top and with more of the echo; growing takes it half as far again as BY SIZE does
constexpr float kClassicSemitones = -4.f, kClassicSoften = 0.25f, kClassicEcho = 0.1f;
inline SoundShape classicSoundShape(float grown, bool heavy) {
    SoundShape sh = ballSoundShape(0.5f * std::max(0.f, std::min(1.f, grown)), heavy);
    sh.semitones += kClassicSemitones;
    sh.soften = std::min(1.f, sh.soften + kClassicSoften);
    sh.echo = std::min(1.f, sh.echo + kClassicEcho);
    return sh;
}

// semitones as a playback rate (source frames a frame: 0.5 an octave down); 2 octaves down to 1 up at most
inline float semitoneRate(float semitones) { return std::exp2(std::max(-24.f, std::min(12.f, semitones)) / 12.f); }

// a voice's playing state from its shape. plain: no shape, mixed as the mixer always has
constexpr float kSoftenTopHz = 16000.f, kSoftenLowHz = 800.f;
struct VoiceShape {
    bool plain = true;
    float rate = 1.f;           // (source frames a frame)
    float lp = 1.f;             // (the low-pass's coefficient; 1: none)
    float send = 0.f;           // (to the arena echo)
    float frac = 0.f;           // (where it is between two source frames)
    float zl = 0.f, zr = 0.f;   // (the low-pass's state)
};
inline VoiceShape voiceShape(const SoundShape& s) {
    VoiceShape v;
    if (s.semitones == 0.f && !(s.soften > 0.f) && !(s.echo > 0.f)) return v;
    v.plain = false;
    v.rate = semitoneRate(s.semitones);
    if (s.soften > 0.f) {
        const float hz = kSoftenTopHz * std::pow(kSoftenLowHz / kSoftenTopHz, std::min(1.f, s.soften));
        v.lp = 1.f - std::exp(-6.2831853f * hz / 48000.f);
    }
    v.send = std::max(0.f, std::min(1.f, s.echo));
    return v;
}

// one voice's next `frames` frames added into out (48 kHz stereo, interleaved) and its echo send into echo (if it has
// one): its clip `s` (n frames of ch channels, 1 or 2) from pos, at gl and gr, dk (CROWD UNDER VOICES) on both. A plain
// voice exactly as the mixer has always played one; a shaped one read between source frames (linear) at its rate, and
// through its low-pass. Returns whether it sent anything to the echo
inline bool mixVoice(const float* s, size_t n, int ch, bool loop, size_t& pos, VoiceShape& v, float gl, float gr, float dk,
                     float* out, float* echo, int frames) {
    if (v.plain) {
        for (int32_t f = 0; f < frames; ++f) {
            if (pos >= n) { if (loop) pos = 0; else break; }
            float l, r;
            if (ch == 2) { l = s[pos * 2]; r = s[pos * 2 + 1]; }
            else l = r = s[pos];
            out[f * 2] += l * gl * dk;
            out[f * 2 + 1] += r * gr * dk;
            ++pos;
        }
        return false;
    }
    const bool send = echo && v.send > 0.f;
    const float kl = gl * dk, kr = gr * dk;
    for (int32_t f = 0; f < frames; ++f) {
        if (pos >= n) { if (loop && n) pos %= n; else break; }
        const size_t nx = pos + 1 < n ? pos + 1 : loop ? 0 : n;   // (after the last frame: silence, or a loop's first)
        const float t = v.frac;
        float l, r;
        if (ch == 2) {
            const float l0 = s[pos * 2], r0 = s[pos * 2 + 1];
            const float l1 = nx < n ? s[nx * 2] : 0.f, r1 = nx < n ? s[nx * 2 + 1] : 0.f;
            l = l0 + (l1 - l0) * t;
            r = r0 + (r1 - r0) * t;
            if (v.lp < 1.f) { v.zl += v.lp * (l - v.zl); v.zr += v.lp * (r - v.zr); l = v.zl; r = v.zr; }
        } else {
            const float x0 = s[pos], x1 = nx < n ? s[nx] : 0.f;
            l = x0 + (x1 - x0) * t;
            if (v.lp < 1.f) { v.zl += v.lp * (l - v.zl); l = v.zl; }
            r = l;
        }
        l *= kl;
        r *= kr;
        out[f * 2] += l;
        out[f * 2 + 1] += r;
        if (send) { echo[f * 2] += l * v.send; echo[f * 2 + 1] += r * v.send; }
        v.frac += v.rate;
        const float whole = std::floor(v.frac);
        pos += (size_t)whole;
        v.frac -= whole;
    }
    return send;
}

// THE ARENA ECHO: the walls' slap-back, about a tenth of a second (105 ms on the left, 124 on the right: the side walls
// not the same distance away), each return crossing to the other side, darker (the walls take the top off, and a
// low-pass in the loop takes more each time round), more spread out (an all-pass in the loop) and 8 dB quieter: a tail
// that has gone in under a second. Fed by the voices' sends (stereo); while nothing has been sent for 2 s it is idle:
// nothing run, nothing added. prepare() before the mixer starts (its buffers: 50 KB); unprepared, it does nothing
struct ArenaEcho {
    static constexpr int kLeft = 5040, kRight = 5952, kDiffLeft = 631, kDiffRight = 797;   // (48 kHz: 105, 124, 13, 17 ms)
    static constexpr float kFeedback = 0.4f, kDiffuse = 0.5f, kReturn = 0.6f, kWallHz = 3500.f, kDampHz = 2200.f;
    static constexpr int kRing = 48000 * 2;   // (2 s after the last send: 17 times round, 135 dB down)
    std::vector<float> dl, dr, al, ar;
    int il = 0, ir = 0, jl = 0, jr = 0, ring = 0;
    float wl = 0, wr = 0, ml = 0, mr = 0, aWall = 0, aDamp = 0;
    void prepare() {
        dl.assign(kLeft, 0.f); dr.assign(kRight, 0.f); al.assign(kDiffLeft, 0.f); ar.assign(kDiffRight, 0.f);
        aWall = 1.f - std::exp(-6.2831853f * kWallHz / 48000.f);
        aDamp = 1.f - std::exp(-6.2831853f * kDampHz / 48000.f);
        clear();
    }
    void clear() {
        std::fill(dl.begin(), dl.end(), 0.f); std::fill(dr.begin(), dr.end(), 0.f);
        std::fill(al.begin(), al.end(), 0.f); std::fill(ar.begin(), ar.end(), 0.f);
        il = ir = jl = jr = ring = 0;
        wl = wr = ml = mr = 0;
    }
    bool idle() const { return ring <= 0; }
    static float allpass(std::vector<float>& b, int& j, float x, float g) {
        const float d = b[j], w = x + g * d;
        b[j] = w;
        if (++j == (int)b.size()) j = 0;
        return d - g * w;
    }
    // in: this block's sends (stereo, interleaved); its returns added into out; fed: anything was sent
    void run(const float* in, float* out, int frames, bool fed) {
        if (dl.empty()) return;
        if (fed) ring = kRing;
        else if (ring <= 0) return;
        for (int f = 0; f < frames; ++f) {
            const float yl = dl[il], yr = dr[ir];
            out[f * 2] += yl * kReturn;
            out[f * 2 + 1] += yr * kReturn;
            wl += aWall * (in[f * 2] - wl);
            wr += aWall * (in[f * 2 + 1] - wr);
            ml += aDamp * (yr - ml);   // (crossed: what came back on the right goes round again on the left)
            mr += aDamp * (yl - mr);
            dl[il] = wl + kFeedback * allpass(al, jl, ml, kDiffuse);
            dr[ir] = wr + kFeedback * allpass(ar, jr, mr, kDiffuse);
            if (++il == kLeft) il = 0;
            if (++ir == kRight) ir = 0;
        }
        ring -= frames;
        if (ring <= 0) clear();
    }
};

// the swell's level: kSwellLevel times the strike's (sound_levels.h eventLevel "Strike"), where the ball is. At 1 its
// energy is about the strike sound's loudest tenth of a second, but low: 9-11 dB under it A-weighted (0.6 was 11-13
// under, and the headset's speakers take more off the low end)
constexpr float kSwellLevel = 1.0f;

// THE SWELL: a ball growing (depth: how far it has grown at its new size, grownShare). A low tone gliding down, about
// 140 Hz to 80 (its second and third harmonics, 160-420 Hz, carry it on the headset's speakers), with a breath of low
// noise (110-380 Hz) under it, coming up softly and dying away; deeper and longer the bigger the ball: 140 -> 80 Hz in
// 0.36 s at the start size, 128 -> 72 Hz in 0.5 s at the largest. Mono, 48 kHz, its peak 0.35 .. 0.45
inline void makeSwell(float depth, std::vector<float>& out) {
    const float d = std::max(0.f, std::min(1.f, depth)), kTau = 6.2831853f;
    const float secs = 0.36f + 0.14f * d, rise = 0.09f + 0.05f * d, fade = 0.025f;
    const float f0 = 140.f - 12.f * d, f1 = 80.f - 8.f * d;
    const int n = int(secs * 48000.f);
    out.assign(n, 0.f);
    const float aLo = 1.f - std::exp(-kTau * 380.f / 48000.f), aHi = 1.f - std::exp(-kTau * 110.f / 48000.f);
    const float decay = 4.5f / (secs - rise);   // (39 dB down by its end)
    float ph = 0, lo1 = 0, lo2 = 0, hp = 0, peak = 0;
    uint32_t rng = 0x2545f491u;
    for (int i = 0; i < n; ++i) {
        const float t = i / 48000.f;
        ph += kTau * f0 * std::pow(f1 / f0, t / secs) / 48000.f;
        if (ph > kTau) ph -= kTau;
        const float tone = 0.50f * std::sin(ph) + 0.40f * std::sin(2.f * ph) + 0.18f * std::sin(3.f * ph);
        rng = rng * 1664525u + 1013904223u;
        const float w = (float)(int32_t)rng * (1.f / 2147483648.f);
        lo1 += aLo * (w - lo1);
        lo2 += aLo * (lo1 - lo2);
        hp += aHi * (lo2 - hp);
        const float noise = (lo2 - hp) * 1.05f;
        float env = t < rise ? std::sin(0.5f * 3.14159265f * t / rise) : std::exp(-(t - rise) * decay);
        if (t < rise) env *= env;
        const float left = secs - t;
        if (left < fade) env *= 0.5f * (1.f - std::cos(3.14159265f * left / fade));
        out[i] = (tone + noise) * env;
        peak = std::max(peak, std::fabs(out[i]));
    }
    const float k = peak > 0.f ? (0.35f + 0.1f * d) / peak : 0.f;
    for (float& x : out) x *= k;
}
