// CODE RAIN (the owner, 2026-12-14; made subtle 12-15, "i wanted to replace the subtle depletion at the bottom of the
// avatar with it", then micro-pixel dust after her reference): where an avatar's legs end they break into tiny glowing
// pixels in its GLOW colour, 5 mm on every part (render.cpp kFS's dustEdge: a ragged bright break, loose pixels under
// it, specks above; dustGlow: the legs' glowing fade as specks), and loose specks drift down under the end (kDustFall,
// Renderer::drawCodeRain). A detail for up close: full within kNear of the eye, nothing past kFar. settings.cfg coderain
// (1 ON, the default; 0 OFF); GRAPHICS AND VIEW
#pragma once
#include <cmath>

namespace coderain {

constexpr float kNear = 3.0f, kFar = 8.0f;   // (m from the eye: full detail inside kNear, gone by kFar)
constexpr float kDustFall = 0.12f;           // how far the specks fall below the end, thinning out (m)

// settings.cfg coderain=: 0 OFF, anything else (or none: an older file) ON
inline bool fromCfg(float v) { return !(v == 0.f); }
inline int toCfg(bool on) { return on ? 1 : 0; }

// how much of the effect at this distance from the eye (1 near, 0 far, smooth between)
inline float fade(float dist) {
    if (!(dist == dist)) return 0.f;   // (NaN: nothing)
    if (dist <= kNear) return 1.f;
    if (dist >= kFar) return 0.f;
    const float t = (dist - kNear) / (kFar - kNear), s = 1.f - t;
    return s * s * (3.f - 2.f * s);
}

// drawn at all: the setting on, and the frame-rate guard not stepping back (its first step, BLOOM off, takes this with it;
// AVATAR LIGHT's step on a PICO that can't hold its rate too)
inline bool active(bool setting, int gfxGuard, bool avLightStep) { return setting && gfxGuard == 0 && !avLightStep; }

}   // namespace coderain
