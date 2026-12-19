// PASSTHROUGH's modes, PORTAL's size and PEEK's choice (SETTINGS > PASSTHROUGH; main.cpp), here where the tests reach them
#pragma once
#include <algorithm>
#include <cmath>

// the modes, as settings.cfg's passthrough= numbers them: a new one only ever goes on the end (PORTAL after OUTLINE)
enum { PT_OFF, PT_ARENA, PT_WINDOW, PT_OUTLINE, PT_PORTAL, PT_COUNT };

namespace ptlook {

// PORTAL (the owner, 2026-12-14, Racket Club's mixed reality her reference: "the arena and its contents become
// transparent as well"): the far side of the court whole and virtual, your room only on your own side. Its size is
// where the virtual side begins: FAR END (only the far end), HALF COURT (from the centre line), CLOSE (from just in
// front of you). settings.cfg: ptportal=0..2
enum { PORTAL_FAR, PORTAL_HALF, PORTAL_CLOSE, PORTAL_SIZES };
// (the buttons say where the portal stands, the owner, 2026-12-14 evening: its WIDTH and HEIGHT dials size it there)
static const char* const kPortalName[PORTAL_SIZES] = {"AT FAR END", "AT HALF COURT", "AT CLOSE"};
inline int portalSizeFromCfg(float v) {   // (anything else read: HALF COURT, the default)
    return v >= 0.f && v <= float(PORTAL_SIZES - 1) ? (int)v : PORTAL_HALF;
}

// along the line from the court's centre to your own spot (your spawner: your end, or in the four-player rooms your
// own corner), home your spot's distance and farD the farthest other spot's: where the virtual side begins (it is
// virtual below this) and the soft band's width there
inline void portalPlane(int size, float home, float farD, float& start, float& soft) {
    if (size == PORTAL_FAR) { start = -(farD + 1.5f); soft = 1.0f; }          // (the classic court: -8 m, its end wall -9.5)
    else if (size == PORTAL_CLOSE) { start = home - 2.0f; soft = 1.0f; }     // (2 m in front of your spawner)
    else { start = 0.f; soft = 1.5f; }                                       // (the centre line)
}
// how virtual a point is at distance d along that line (1 whole, 0 your room); the shader's own sum (render.cpp uPortal)
inline float portalVirtual(float d, float start, float soft) {
    return std::max(0.f, std::min(1.f, (start - d) / soft + 0.5f));
}

// PEEK (HOLD Y): OFF, ON (the whole game fades to your room, as before), KEEP BALL (the ball, the players and bots and the
// strike zones stay; the rest fades). settings.cfg: ptpeek=0, 1, 2 (an older build reads 2 as ON)
inline int peekToCfg(bool on, bool keep) { return on ? (keep ? 2 : 1) : 0; }
inline void peekFromCfg(int v, bool& on, bool& keep) { on = v != 0; keep = v == 2; }

// PORTAL's WIDTH and HEIGHT dials (the owner, 2026-12-14 evening, on MOJO: "vertical and horizontal dials that allow you
// to narrow your passthrough window"; Racket Club's adjustable portal): a window standing across the court where the
// portal stands, the game seen through it, your room all round it. 30% to 100% in 10% steps; 100% (the default) leaves
// that side of the window open (the whole far side, as PORTAL was first); under it, that share of the court's
// cross-section, the window centred across the court and standing on its floor (growing up from the floor read better
// from the player's spot than a frame shrinking round chest height: the far court's floor runs into it unbroken).
// settings.cfg: ptportalw, ptportalh
inline float portalDialFromCfg(float v) {   // (anything else read: 100%)
    if (!(v >= 0.299f && v <= 1.001f)) return 1.f;
    return std::round(v * 10.f) / 10.f;
}
inline float portalDialStep(float v, bool up) { return portalDialFromCfg(std::max(0.3f, std::min(1.f, std::round(v * 10.f + (up ? 1.f : -1.f)) / 10.f))); }
// the window for the dials over a court courtHalfW across from its middle and courtH high: its half-width and top (0 or
// less: that side open)
inline void portalWindow(float w, float h, float courtHalfW, float courtH, float& halfW, float& top) {
    halfW = w >= 0.999f ? 0.f : w * courtHalfW;
    top = h >= 0.999f ? 0.f : h * courtH;
}
// how much of the far side shows at a point the eye sees through the portal's plane at lat across the court and y up
// (1 inside the window, 0 your room; edge: the soft edge's width); render.cpp's uPortalWin, the same sum
inline float portalWindowShare(float lat, float y, float halfW, float top, float edge) {
    float k = 1.f;
    if (halfW > 0.f) k *= std::max(0.f, std::min(1.f, (halfW - std::fabs(lat)) / edge + 0.5f));
    if (top > 0.f) k *= std::max(0.f, std::min(1.f, (top - y) / edge + 0.5f));   // (no bottom: under the far floor stays dark)
    return k;
}

}  // namespace ptlook
