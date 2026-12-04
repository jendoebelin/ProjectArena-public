// THE LIVE HAND (live_hand.h)
#include "live_hand.h"

#include <cmath>
#include <cstring>

namespace livehand {

static constexpr size_t kVsz = 44;

bool parse(const uint8_t* skw, size_t skwSize, const uint8_t* mdl, size_t mdlSize, Skin& s) {
    if (!skw || skwSize < 12 || std::memcmp(skw, "PASK", 4) != 0) return false;
    uint32_t ver = 0, nv = 0;
    std::memcpy(&ver, skw + 4, 4);
    std::memcpy(&nv, skw + 8, 4);
    if (ver != 1 || !nv || skwSize != 12 + size_t(nv) * 8 + kJoints * 64) return false;
    if (!mdl || mdlSize < 24 || std::memcmp(mdl, "SMDL", 4) != 0) return false;
    uint32_t hdr[5];
    std::memcpy(hdr, mdl + 4, sizeof hdr);
    if (hdr[0] != 2 || hdr[1] != nv || mdlSize < 24 + size_t(nv) * kVsz) return false;   // (a rigid model, the same vertices)
    s.nv = nv;
    s.jw.assign(skw + 12, skw + 12 + size_t(nv) * 8);
    for (uint32_t i = 0; i < nv; ++i)
        for (int k = 0; k < 4; ++k)
            if (s.jw[i * 8 + k] >= kJoints) return false;
    for (int j = 0; j < kJoints; ++j) std::memcpy(s.ibm[j].m, skw + 12 + size_t(nv) * 8 + j * 64, 64);
    s.rest.assign(mdl + 24, mdl + 24 + size_t(nv) * kVsz);
    return true;
}

void pose(const Skin& s, const Pose joints[kJoints], std::vector<uint8_t>& out) {
    Mat4 K[kJoints];
    for (int j = 0; j < kJoints; ++j) K[j] = Mat4::fromPose(joints[j]) * s.ibm[j];
    out = s.rest;
    for (uint32_t i = 0; i < s.nv; ++i) {
        const uint8_t* jw = &s.jw[i * 8];
        float M[12] = {0};   // (the blend's upper 3 x 4, column-major)
        for (int k = 0; k < 4; ++k) {
            if (!jw[4 + k]) continue;
            const float w = jw[4 + k] / 255.f;
            const float* m = K[jw[k]].m;
            for (int c = 0; c < 4; ++c)
                for (int r = 0; r < 3; ++r) M[c * 3 + r] += w * m[c * 4 + r];
        }
        uint8_t* v = &out[i * kVsz];
        float p[3], n[3];
        std::memcpy(p, v, 12);
        std::memcpy(n, v + 12, 12);
        float q[3], m[3];
        for (int r = 0; r < 3; ++r) {
            q[r] = M[r] * p[0] + M[3 + r] * p[1] + M[6 + r] * p[2] + M[9 + r];
            m[r] = M[r] * n[0] + M[3 + r] * n[1] + M[6 + r] * n[2];
        }
        const float l = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
        if (l > 1e-8f) for (float& x : m) x /= l;
        std::memcpy(v, q, 12);
        std::memcpy(v + 12, m, 12);
    }
}

bool plausible(const Pose joints[kJoints]) {
    for (int j = 0; j < kJoints; ++j) {
        const Pose& p = joints[j];
        const float f[7] = {p.p.x, p.p.y, p.p.z, p.q.x, p.q.y, p.q.z, p.q.w};
        for (float x : f)
            if (!std::isfinite(x)) return false;
        if (length(p.p - joints[1].p) > 0.30f) return false;
    }
    // (each bone: wrist -> metacarpals, then along each finger)
    for (int f = 0; f < 5; ++f) {
        const int first = f == 0 ? 2 : 6 + (f - 1) * 5, last = f == 0 ? 5 : first + 4;
        if (length(joints[first].p - joints[1].p) > 0.12f) return false;
        for (int j = first; j < last; ++j)
            if (length(joints[j + 1].p - joints[j].p) > 0.12f) return false;
    }
    return true;
}

}  // namespace livehand
