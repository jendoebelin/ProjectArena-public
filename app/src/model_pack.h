// Slim models (0.3.28): the shipped copy of a .mdl may be "SMDQ", its vertices at the precision nobody can see
// (tools/compress_models.py makes them; the repository keeps full-precision "SMDL"). unpackModel turns one back into
// the usual SMDL bytes as it loads, so every reader of models stays as it was (render.cpp loadModel, the gauntlets'
// hand shapes). Its arithmetic is the converter's damage check's, float32, in the same order.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

// d: a model file's bytes; an SMDQ is replaced by its SMDL, anything else is left as it is. false: a broken SMDQ
inline bool unpackModel(std::vector<uint8_t>& d) {
    if (d.size() < 24 || std::memcmp(d.data(), "SMDQ", 4) != 0) return true;
    uint32_t hdr[5];
    std::memcpy(hdr, d.data() + 4, sizeof hdr);
    const uint32_t ver = hdr[0], nv = hdr[1], ni = hdr[2];
    const size_t st = ver >= 3 ? 52 : 44, tail = st - 40, qst = 24 + tail;   // (a slim vertex: 12 + 4 + 4 + 4 + tail)
    float r[8];   // uv0 min[2] max[2], uv1 min[2] max[2] (positions are kept exact: see compress_models.py)
    size_t p = 24;
    if (d.size() < p + sizeof r) return false;
    std::memcpy(r, d.data() + p, sizeof r); p += sizeof r;
    if (d.size() < p + size_t(nv) * qst + 4) return false;
    const uint8_t* q = d.data() + p; p += size_t(nv) * qst;
    uint32_t isz;
    std::memcpy(&isz, d.data() + p, 4); p += 4;
    if ((isz != 2 && isz != 4) || d.size() < p + size_t(ni) * isz) return false;
    const uint8_t* qi = d.data() + p; p += size_t(ni) * isz;
    const size_t rest = d.size() - p;
    std::vector<uint8_t> out(24 + size_t(nv) * st + size_t(ni) * 4 + rest);
    std::memcpy(out.data(), "SMDL", 4);
    std::memcpy(out.data() + 4, hdr, sizeof hdr);
    const float* lo[3] = {nullptr, r + 0, r + 4};   // (uv0, uv1: their minimums and maximums)
    const float* hi[3] = {nullptr, r + 2, r + 6};
    float scale[3][2] = {};
    for (int a = 1; a < 3; ++a)
        for (int k = 0; k < 2; ++k) scale[a][k] = (hi[a][k] - lo[a][k]) / 65535.f;
    uint8_t* v = out.data() + 24;
    for (uint32_t i = 0; i < nv; ++i, q += qst, v += st) {
        float f[10];
        std::memcpy(f, q, 12);   // (the position, exact)
        int16_t o[2];
        std::memcpy(o, q + 12, 4);
        float x = float(o[0]) / 32767.f, y = float(o[1]) / 32767.f;   // (octahedral)
        float z = 1.f - std::fabs(x) - std::fabs(y);
        const float t = std::fmax(-z, 0.f);
        x += x >= 0.f ? -t : t;
        y += y >= 0.f ? -t : t;
        const float ln = std::sqrt(x * x + y * y + z * z);
        const float inv = ln > 0.f ? ln : 1.f;
        f[3] = x / inv; f[4] = y / inv; f[5] = z / inv;
        uint16_t uv[4];
        std::memcpy(uv, q + 16, 8);
        f[6] = lo[1][0] + float(uv[0]) * scale[1][0];
        f[7] = lo[1][1] + float(uv[1]) * scale[1][1];
        f[8] = lo[2][0] + float(uv[2]) * scale[2][0];
        f[9] = lo[2][1] + float(uv[3]) * scale[2][1];
        std::memcpy(v, f, 40);
        std::memcpy(v + 40, q + 24, tail);   // (colour, and bones and weights: as they were)
    }
    uint8_t* oi = out.data() + 24 + size_t(nv) * st;
    if (isz == 4) std::memcpy(oi, qi, size_t(ni) * 4);
    else
        for (uint32_t k = 0; k < ni; ++k) {
            uint16_t s;
            std::memcpy(&s, qi + size_t(k) * 2, 2);
            const uint32_t w = s;
            std::memcpy(oi + size_t(k) * 4, &w, 4);
        }
    std::memcpy(oi + size_t(ni) * 4, d.data() + p, rest);
    d.swap(out);
    return true;
}
