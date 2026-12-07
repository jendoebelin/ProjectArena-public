// EFFORT's body map (0.3.29): the figure on MY STATS > EFFORT, front and back, its parts coloured by how hard each worked.
// The owner, 2026-12-05: "I like the representation for the body model but the model itself is lacking in the
// geometry, native ovals, can you smooth it out a little". It was ovals and bars, each over a dark rim; now one smooth
// body: tapered limbs and ellipses joined by a smooth union (so the shoulders run into the arms, the waist into the hips),
// one outline round the whole figure, thin grooves where the parts meet, a few lines for the muscles (the abs, the chest,
// the shoulder blades, the spine) and a little shading toward the edge for its roundness.
// Drawn here in code, no image file: build() works out each pixel once (about 25 ms on a PC: main.cpp runs it on a thread
// while the game loads); paint() colours it for the effort's numbers whenever they change (a few ms). One texture, front
// on the left half, back on the right; row 0 the top. The figure's units: height 1, feet at 0. From the front the
// player's right is on the viewer's left; from behind, on the right.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "effort.h"

namespace bodymap {

constexpr int kCellW = 256, kCellH = 512, kW = kCellW * 2, kH = kCellH;
constexpr float kX0 = -0.26f, kX1 = 0.26f, kY0 = -0.02f, kY1 = 1.02f;   // a cell, in the figure's units
constexpr uint8_t kPlain = effort::kRegions;                               // the parts that aren't coloured
constexpr int kColours = effort::kRegions + 1;

// a pixel: which part, how light (the shading, the grooves and lines), how much is the visor, how much is the body
// (the rest of the figure is its outline), and how much is there at all
struct Texel { uint8_t region, light, visor, body, alpha; };

namespace detail {
struct Part { float ax, ay, ra, bx, by, rb; bool oval; uint8_t region; float x0, y0, x1, y1; };

inline Part cone(float ax, float ay, float ra, float bx, float by, float rb, int region) {   // (a limb: round, tapering)
    return {ax, ay, ra, bx, by, rb, false, (uint8_t)region, std::min(ax - ra, bx - rb), std::min(ay - ra, by - rb),
            std::max(ax + ra, bx + rb), std::max(ay + ra, by + rb)};
}
inline Part oval(float cx, float cy, float rx, float ry, int region) {
    return {cx, cy, rx, 0, 0, ry, true, (uint8_t)region, cx - rx, cy - ry, cx + rx, cy + ry};
}
// a round cone's signed distance, exact (Inigo Quilez's uneven capsule)
inline float sdCone(float px, float py, const Part& p) {
    px -= p.ax;
    py -= p.ay;
    const float bx = p.bx - p.ax, by = p.by - p.ay, h = bx * bx + by * by;
    const float qx = std::fabs(px * by - py * bx) / h, qy = (px * bx + py * by) / h;
    const float b = p.ra - p.rb, cx = std::sqrt(h - b * b), cy = b;
    const float k = cx * qy - cy * qx, m = cx * qx + cy * qy, n = qx * qx + qy * qy;
    if (k < 0) return std::sqrt(h * n) - p.ra;
    if (k > cx) return std::sqrt(h * (n + 1 - 2 * qy)) - p.rb;
    return m - p.ra;
}
// an ellipse's (close to exact near its edge, which is all that's needed)
inline float sdOval(float px, float py, float cx, float cy, float rx, float ry) {
    const float x = (px - cx) / rx, y = (py - cy) / ry;
    const float k0 = std::sqrt(x * x + y * y), k1 = std::sqrt(x * x / (rx * rx) + y * y / (ry * ry));
    return k1 > 1e-6f ? k0 * (k0 - 1) / k1 : -std::min(rx, ry);
}
inline float sd(float px, float py, const Part& p) { return p.oval ? sdOval(px, py, p.ax, p.ay, p.ra, p.rb) : sdCone(px, py, p); }
inline float smin(float a, float b, float k) {   // (a smooth union: no crease where two parts meet)
    const float h = std::max(k - std::fabs(a - b), 0.f) / k;
    return std::min(a, b) - h * h * k * 0.25f;
}
inline float seg(float px, float py, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay, L = dx * dx + dy * dy;
    float t = L > 0 ? ((px - ax) * dx + (py - ay) * dy) / L : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const float ex = px - (ax + t * dx), ey = py - (ay + t * dy);
    return std::sqrt(ex * ex + ey * ey);
}
inline float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

// the figure's parts, each side mirrored (the player's right: across by `right`)
inline int parts(bool front, Part* out) {
    using namespace effort;
    const float right = front ? -1.f : 1.f;
    int n = 0;
    auto both = [&](float ax, float ay, float ra, float bx, float by, float rb, int regionL, int regionR) {
        for (int side = 0; side < 2; ++side) {   // (side 1: the player's right)
            const float s = side ? right : -right;
            out[n++] = cone(s * ax, ay, ra, s * bx, by, rb, side ? regionR : regionL);
        }
    };
    out[n++] = cone(0, 0.905f, 0.046f, 0, 0.94f, 0.054f, kPlain);   // the head, the neck
    out[n++] = cone(0, 0.83f, 0.029f, 0, 0.88f, 0.023f, kPlain);
    both(0.02f, 0.838f, 0.024f, 0.104f, 0.806f, 0.022f, SHOULDERS, SHOULDERS);   // the slope from the neck
    out[n++] = oval(0, 0.728f, 0.11f, 0.085f, front ? CHEST : BACK);              // the rib cage: the chest; the upper back
    out[n++] = oval(0, 0.615f, 0.083f, 0.088f, front ? CORE : BACK);              // the waist: the core; the lower back
    out[n++] = oval(0, 0.508f, 0.096f, 0.056f, front ? kPlain : LEGS);            // the hips; from behind, the glutes
    both(0.12f, 0.79f, 0.04f, 0.143f, 0.738f, 0.028f, SHOULDERS, SHOULDERS);      // the shoulders' caps
    both(0.14f, 0.758f, 0.031f, 0.16f, 0.636f, 0.024f, ARM_L, ARM_R);             // the upper arms, the forearms, the hands
    both(0.162f, 0.618f, 0.027f, 0.178f, 0.497f, 0.016f, ARM_L, ARM_R);
    both(0.179f, 0.478f, 0.016f, 0.184f, 0.436f, 0.019f, kPlain, kPlain);
    both(0.053f, 0.48f, 0.05f, 0.063f, 0.3f, 0.031f, LEGS, LEGS);                 // the thighs, the knees, the calves, the feet
    both(0.063f, 0.29f, 0.03f, 0.066f, 0.205f, 0.032f, LEGS, LEGS);
    both(0.066f, 0.205f, 0.032f, 0.069f, 0.06f, 0.016f, LEGS, LEGS);
    both(0.07f, 0.032f, 0.019f, 0.087f, 0.022f, 0.015f, kPlain, kPlain);
    if (!front)
        for (int side = 0; side < 2; ++side) out[n++] = oval((side ? 1.f : -1.f) * 0.049f, 0.505f, 0.054f, 0.056f, LEGS);
    return n;
}

// the muscles' lines: the distance to the nearest
inline float lines(bool front, float x, float y) {
    float d = 9.f;
    if (front) {
        d = std::min(d, seg(x, y, 0, 0.555f, 0, 0.775f));   // down the middle of the abs and the chest
        for (float yy : {0.578f, 0.61f, 0.642f}) d = std::min(d, seg(x, y, -0.034f, yy, 0.034f, yy));
        for (int side = 0; side < 2; ++side) {   // the chest's lower edges, out toward the arms
            const float s = side ? 1.f : -1.f;
            if (y < 0.735f && s * x > 0.012f) d = std::min(d, std::fabs(sdOval(x, y, s * 0.052f, 0.735f, 0.052f, 0.047f)));
        }
    } else {
        d = std::min(d, seg(x, y, 0, 0.56f, 0, 0.82f));   // the spine
        for (int side = 0; side < 2; ++side) {
            const float s = side ? 1.f : -1.f;
            if (s * x < 0.062f || y < 0.71f)   // the shoulder blades: their inner edges and points
                d = std::min(d, std::fabs(sdOval(x, y, s * 0.058f, 0.742f, 0.034f, 0.05f)));
            if (y < 0.505f) d = std::min(d, std::fabs(sdOval(x, y, s * 0.049f, 0.505f, 0.054f, 0.056f)));   // under the glutes
        }
        d = std::min(d, seg(x, y, 0, 0.465f, 0, 0.505f));   // between them
    }
    return d;
}
}  // namespace detail

// every pixel of both views (kW x kH, row 0 the top)
inline std::vector<Texel> build() {
    using namespace detail;
    std::vector<Texel> out((size_t)kW * kH, Texel{kPlain, 255, 0, 0, 0});
    const float pix = (kX1 - kX0) / kCellW, k = 0.02f, margin = 0.05f, outline = 0.01f;
    std::vector<float> sil((size_t)kCellW * kCellH), gap(sil.size());   // the body's distance; the two nearest parts' difference
    std::vector<uint8_t> reg(sil.size());
    for (int view = 0; view < 2; ++view) {
        const bool front = view == 0;
        Part p[40];
        const int n = parts(front, p);
        for (int j = 0; j < kCellH; ++j) {
            const float y = kY1 - ((float)j + 0.5f) * pix;
            for (int i = 0; i < kCellW; ++i) {
                const float x = kX0 + ((float)i + 0.5f) * pix;
                // (a part further than the margin can't change anything here: it's left out, and every part's distance
                // is taken no further than the margin, so leaving one out changes nothing at the edge of where it's left
                // out - no false groove there)
                float s = 9.f, dr[kColours];
                for (float& v : dr) v = margin;
                for (int q = 0; q < n; ++q) {
                    if (x < p[q].x0 - margin || x > p[q].x1 + margin || y < p[q].y0 - margin || y > p[q].y1 + margin) continue;
                    const float d = sd(x, y, p[q]);
                    s = s > 8.f ? d : smin(s, d, k);
                    dr[p[q].region] = std::min(dr[p[q].region], d);
                }
                int r1 = 0;
                for (int r = 1; r < kColours; ++r)
                    if (dr[r] < dr[r1]) r1 = r;
                float d2 = margin;
                for (int r = 0; r < kColours; ++r)
                    if (r != r1) d2 = std::min(d2, dr[r]);
                const size_t c = (size_t)j * kCellW + i;
                sil[c] = s;
                gap[c] = d2 - dr[r1];
                reg[c] = (uint8_t)r1;
            }
        }
        for (int j = 0; j < kCellH; ++j) {
            const float y = kY1 - ((float)j + 0.5f) * pix;
            for (int i = 0; i < kCellW; ++i) {
                const float x = kX0 + ((float)i + 0.5f) * pix;
                const size_t c = (size_t)j * kCellW + i;
                Texel& t = out[(size_t)j * kW + (size_t)view * kCellW + i];
                const float s = sil[c];
                t.alpha = (uint8_t)std::lround(255.f * clamp01(0.5f - (s - outline) / pix));
                t.body = (uint8_t)std::lround(255.f * clamp01(0.5f - s / pix));
                t.region = reg[c];
                if (!t.alpha) continue;
                const float inside = -s;
                float light = 0.74f + 0.26f * std::pow(clamp01(inside / 0.035f), 0.7f);   // rounder: darker toward the edge
                // the grooves where two parts meet: the distance to the meeting line, from how fast the gap opens (the
                // larger of the two one-sided steps, which is right across the V the gap makes there)
                auto slope = [&](int di, int dj) {
                    float m = 0;
                    for (int sg = -1; sg <= 1; sg += 2) {
                        const int ii = i + sg * di, jj = j + sg * dj;
                        if (ii >= 0 && ii < kCellW && jj >= 0 && jj < kCellH)
                            m = std::max(m, std::fabs(gap[(size_t)jj * kCellW + ii] - gap[c]) / pix);
                    }
                    return m;
                };
                const float gx = slope(1, 0), gy = slope(0, 1), gl = std::max(std::sqrt(gx * gx + gy * gy), 0.25f);
                const float groove = (1.f - clamp01((std::fabs(gap[c]) / gl - 0.0015f) / 0.003f)) * clamp01(inside / 0.006f);
                light *= 1.f - 0.55f * groove;
                light *= 1.f - 0.45f * (1.f - clamp01((lines(front, x, y) - 0.0025f) / 0.003f));
                t.light = (uint8_t)std::lround(255.f * clamp01(light));
                if (front) t.visor = (uint8_t)std::lround(255.f * clamp01(0.5f - sdOval(x, y, 0, 0.932f, 0.042f, 0.017f) / pix));
            }
        }
    }
    return out;
}

// the colours: each effort region's (effort.h's order), the rest plain; out is RGBA, kW x kH
inline void paint(const std::vector<Texel>& t, const float col[effort::kRegions][3], std::vector<uint8_t>& out) {
    static const float plain[3] = {0.17f, 0.21f, 0.27f}, edge[3] = {0.015f, 0.022f, 0.04f}, visor[3] = {0.25f, 0.75f, 0.95f};
    out.resize(t.size() * 4);
    int c255[kColours][3];
    uint8_t e255[3];
    for (int ch = 0; ch < 3; ++ch) {
        for (int r = 0; r < kColours; ++r) c255[r][ch] = (int)std::lround(255.f * detail::clamp01(r < effort::kRegions ? col[r][ch] : plain[ch]));
        e255[ch] = (uint8_t)std::lround(255.f * edge[ch]);
    }
    for (size_t p = 0; p < t.size(); ++p) {
        const Texel& x = t[p];
        uint8_t* o = &out[p * 4];
        o[3] = x.alpha;
        if (!x.alpha) {   // (clear: the outline's colour, for the filtering at the edge)
            o[0] = e255[0], o[1] = e255[1], o[2] = e255[2];
        } else if (x.body == 255 && !x.visor) {   // (most of the figure: its part's colour, shaded)
            for (int ch = 0; ch < 3; ++ch) o[ch] = (uint8_t)((c255[x.region][ch] * x.light + 127) / 255);
        } else {   // (the outline's edge, the visor)
            const float* c = x.region < effort::kRegions ? col[x.region] : plain;
            const float l = x.light / 255.f, v = x.visor / 255.f, b = x.body / 255.f;
            for (int ch = 0; ch < 3; ++ch) {
                const float body = c[ch] * l * (1.f - v) + visor[ch] * v;
                o[ch] = (uint8_t)std::lround(255.f * detail::clamp01(body * b + edge[ch] * (1.f - b)));
            }
        }
    }
}
}  // namespace bodymap
