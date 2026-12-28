// GAUNTLET FX (0.3.32; the owner, 2026-12-16, from her research on the reference game's catcher: "add those as classic
// options"; then the same day: part of the CLASSIC gauntlet only, not a setting): how the CLASSIC gauntlet (GAUNTLET 7)
// looks while it can catch and while it holds the ball, our own versions, drawing only (never a rule; nothing sent but
// the look, which every game already has). Any player wearing it, controllers or bare hands. While a hand is ARMED
// (armed() below: the trigger held past the game's catch threshold and that player's ball not in a hand, the state in
// which Game::step takes a catch) three thin rays in the glow colour shine forward out of the front of the gauntlet
// from its three nozzles, gently flickering, and faint rings drift forward round the gauntlet. While the ball is held
// a soft flare sits on it, small sparks drawn in toward its middle. On a catch the DRAWN ball glides from where it was
// caught into the hand over kGlideTime, eased (the game's ball is in the hand at once, as ever). Every other gauntlet:
// none of it. (Its first form, a setting: settings.cfg's gauntletfx= line, ignored now)
#pragma once
#include <cmath>
#include <cstring>

namespace gauntletfx {

constexpr float kArmTrigger = 0.5f;   // (Game::step's catch: hi.trigger > 0.5f)
constexpr float kGlideTime = 0.2f;    // a catch's glide into the hand (s)
constexpr int kRays = 3;
constexpr float kRayLength = 0.24f;   // from the front of the fist, just past the catcher's point (22 cm out)

constexpr int kClassicGauntlet = 7;   // (avatar.h: GAUNTLET 7, CLASSIC)
// whether a gauntlet style draws these: CLASSIC alone
inline bool shows(int gauntletStyle) { return gauntletStyle == kClassicGauntlet; }
// settings.cfg's retired line (gauntletfx=, the setting's for a few builds of 0.3.32 in the making): read past, never
// written
inline bool retiredCfgKey(const char* key) { return key && std::strcmp(key, "gauntletfx") == 0; }

// a hand ready to catch: tracked, its trigger held past the catch threshold, and its player's ball in no hand
inline bool armed(bool tracked, float trigger, bool ballHeld) { return tracked && trigger > kArmTrigger && !ballHeld; }

// how far along a catch's glide is, `since` seconds after the catch: 0 where it was caught, 1 in the hand; eased out
// (fast first, settling in), 1 from kGlideTime on and before the catch (negative: nothing to glide)
inline float glide(float since) {
    if (!(since >= 0.f) || since >= kGlideTime) return 1.f;
    const float u = 1.f - since / kGlideTime;
    return 1.f - u * u * u;
}
inline bool gliding(float since) { return since >= 0.f && since < kGlideTime; }

// a ray's gentle flicker, 0.6 to 1: two slow waves and a quick small one, each ray its own (k), t in seconds
inline float flicker(float t, int k) {
    const float a = std::sin(t * (7.3f + 1.9f * k) + 2.1f * k), b = std::sin(t * (11.7f + 2.3f * k) + 0.7f * k);
    const float c = std::sin(t * (31.f + 5.f * k) + 1.3f * k);
    return 0.8f + 0.11f * a + 0.06f * b + 0.03f * c;
}

// a held ball's spark i of n: how far out it is (in ball radii; from 1.9 falling to 0.5, then round again) and how bright
// (0 at its start and as it reaches the middle), t in seconds; each spark's cycle 0.7 s, staggered
constexpr float kSparkCycle = 0.7f;
inline float sparkPhase(float t, int i, int n) {
    float u = t / kSparkCycle + float(i) / float(n > 0 ? n : 1);
    u -= std::floor(u);
    return u;
}
inline float sparkRadius(float phase) { return 1.9f - 1.4f * phase * phase; }   // (speeding up toward the middle)
inline float sparkBright(float phase) { return std::sin(3.14159265f * phase); }

// YOUR OWN KNUCKLE GUARD WHILE YOU HOLD THE BALL (the owner, 2026-12-24 and 12-25: "fade it out while holding the ball";
// "Fix all of the classic guantlets to hide the knuckle guards"): its glass gone in 0.22 s, back in 0.16. Drawn only: it
// blocks as ever. Every platform's (until 2026-12-26 inside the Shieldcaster's part, so PC and PICO kept CLASSIC's guard
// before the ball: the 0.3.33 review)
struct GuardFade {
    float gone = 0.f, sampled = -1.f;
    // 0 there, 1 gone; now: the game's clock (another match's, or a gap over 0.25 s: from the start)
    float update(float now, bool holding) {
        if (sampled < 0.f || now < sampled || now - sampled > 0.25f) gone = 0.f;
        else {
            gone += (now - sampled) / (holding ? 0.22f : -0.16f);
            gone = gone < 0.f ? 0.f : gone > 1.f ? 1.f : gone;
        }
        sampled = now;
        return gone;
    }
};
inline float guardShown(float gone) { return 1.f - gone * gone * (3.f - 2.f * gone); }   // (its glass's share)

}   // namespace gauntletfx
