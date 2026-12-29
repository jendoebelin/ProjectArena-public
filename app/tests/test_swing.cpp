// What hangs from a head (the bandana, the hair, the helmet's tail, the earrings) on a head that is still, nods, looks up,
// turns while bent and leans: it must hang still on a still head and never jump (the owner, 2026-12-28, in the headset:
// "yes even when i was holding still it was jumping around"). Measured on what is drawn: each piece's turn from one frame
// to the next past the head's own, at 72, 90 and 120 frames a second and at uneven ones. The swing's own code, cut out of
// main.cpp by tools/cut_swing.py.   test_swing.exe ASSETS_FOLDER [TIMING 0..3]   (without it, all four, side by side)
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <thread>
#include <vector>
#include "../src/avatar.h"
#define LOGW(...) (void)0
static std::string g_dir;
static bool assetRead(const std::string& n, std::vector<uint8_t>& o) {
    FILE* f = std::fopen((g_dir + "/" + n).c_str(), "rb");
    if (!f) return false;
    uint8_t buf[4096];
    for (size_t k; (k = std::fread(buf, 1, sizeof buf, f)) > 0;) o.insert(o.end(), buf, buf + k);
    std::fclose(f);
    return true;
}
#include "swing.inc"

struct Move { const char* name; float p0, amp, hz, yawAmp, yawHz, roll; bool still; };
static float qAngle(const Quat& a, const Quat& b) {
    return rad2deg(2.f * std::acos(std::min(1.f, std::fabs(a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z))));
}
static int passed = 0, failed = 0;
static void check(bool ok, const std::string& what) {
    if (ok) ++passed;
    else { ++failed; std::printf("FAIL %s\n", what.c_str()); }
}

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("test_swing ASSETS_FOLDER\n"); return 2; }
    if (argc < 3) {
        int rc[4] = {};
        std::thread run[4];
        for (int i = 0; i < 4; ++i)
            run[i] = std::thread([&, i] { rc[i] = std::system(("\"\"" + std::string(argv[0]) + "\" \"" + argv[1] + "\" " + std::to_string(i) + "\"").c_str()); });
        for (auto& t : run) t.join();
        const int bad = (rc[0] != 0) + (rc[1] != 0) + (rc[2] != 0) + (rc[3] != 0);
        std::printf("test_swing: %d of 4 timings failed\n", bad);
        return bad ? 1 : 0;
    }
    g_dir = argv[1];
    App a;
    const char* models[] = {"av_mask_4_m", "av_mask_4_m1", "av_mask_4_m2", "av_mask_4_m3", "av_mask_4_f", "av_mask_4_f1", "av_mask_4_f2", "av_mask_4_f3",
        "av_mask_4t_f", "av_mask_4t_m", "av_gear_11a_f", "av_gear_11a_m", "av_gear_12a_f", "av_gear_12a_m", "av_gear_12ac_f", "av_gear_12ac_m",
        "av_hair_10_f", "av_hair_10_m", "av_hair_2_f", "av_hair_2_m", "av_hair_3t_f", "av_hair_3t_m", "av_hair_4_f", "av_hair_4_m", "av_hair_5_f", "av_hair_5_m",
        "av_hair_6_f", "av_hair_6_m", "av_hair_7_f", "av_hair_7_m", "av_hair_7t_f", "av_hair_7t_m", "av_hair_8_f", "av_hair_8_m", "av_hair_9t_f", "av_hair_9t_m",
        "av_top_18e_f", "av_top_18e_m"};
    const Move moves[] = {   // (pitch: negative looks down)
        {"still", 0, 0, 0.5f, 0, 0, 0, true}, {"still, down 25", -25, 0, 0.5f, 0, 0, 0, true}, {"still, down 45", -45, 0, 0.5f, 0, 0, 0, true},
        {"still, up 35", 35, 0, 0.5f, 0, 0, 0, true}, {"still, tilted 25", 0, 0, 0.5f, 0, 0, 25, true},
        {"look down slowly", -35, 35, 0.25f, 0, 0, 0, false}, {"nod", -20, 25, 1.0f, 0, 0, 0, false}, {"nod deep", -40, 30, 1.0f, 0, 0, 0, false},
        {"nod fast", -20, 20, 2.0f, 0, 0, 0, false}, {"look up slowly", 35, 35, 0.25f, 0, 0, 0, false}, {"up and down", 0, 60, 0.5f, 0, 0, 0, false},
        {"held down 40, turn", -40, 2, 0.5f, 45, 0.5f, 0, false}, {"held down 60, turn", -60, 2, 0.5f, 45, 0.5f, 0, false},
        {"held down 50, tilt", -50, 3, 0.7f, 15, 0.4f, 20, false}, {"held up 50, turn", 50, 2, 0.5f, 45, 0.5f, 0, false},
        {"level, turn fast", 0, 4, 0.7f, 60, 1.0f, 0, false}};
    struct Timing { const char* name; int fps; bool uneven; } timings[] = {{"90", 90, false}, {"72", 72, false}, {"120", 120, false}, {"90 uneven", 90, true}};
    {
        const Timing& T = timings[std::atoi(argv[2]) & 3];
        int allShakes = 0;
        float allWorst = 0;
        for (const char* m : models) {
            loadSwing(a, m);
            auto it = a.swingRigs.find(m);
            const bool have = it != a.swingRigs.end() && !it->second.chains.empty();
            check(have, std::string(m) + ": no swing");
            if (!have) continue;
            const App::SwingRig& rig = it->second;
            const int fem = std::strrchr(m, '_')[1] == 'f';
            for (const Move& M : moves) {
                a.swings.clear();
                std::mt19937 rng(7), rt(11);
                std::normal_distribution<float> N(0, 1);
                std::uniform_real_distribution<double> U(0, 1);
                Quat before[7], head;
                Vec3 dir[7], step[7];
                double clock = 0;
                float worst = 0;
                int shakes = 0;
                bool same = true;
                for (int f = 0; f < T.fps * 6; ++f) {
                    clock += (T.uneven ? (U(rt) < 0.06 ? 3.0 : 0.7 + 0.6 * U(rt)) : 1.0) / T.fps;
                    const float t = (float)clock, k = std::min(1.f, t);
                    PlayerInput in;
                    in.headTracked = true;
                    const Quat tremor = Quat::axisAngle({1, 0, 0}, deg2rad(0.04f * N(rng))) * Quat::axisAngle({0, 1, 0}, deg2rad(0.04f * N(rng)));
                    in.head.q = Quat::axisAngle({0, 1, 0}, deg2rad(k * M.yawAmp * std::sin(2 * kPi * M.yawHz * t))) *
                                Quat::axisAngle({1, 0, 0}, deg2rad(k * (M.p0 + M.amp * std::sin(2 * kPi * M.hz * t)))) *
                                Quat::axisAngle({0, 0, 1}, deg2rad(M.roll * k)) * tremor;
                    // the eyes go round the neck's pivot: 12 cm below them, 9 behind
                    in.head.p = Vec3{0, 1.5f, 0.09f} + in.head.q.rotate(Vec3{0, 0.12f, -0.09f}) + Vec3{N(rng), N(rng), N(rng)} * 0.0002f;
                    for (int h = 0; h < 2; ++h) { in.hand[h].tracked = true; in.hand[h].grip.p = {h ? 0.25f : -0.25f, 1.1f, -0.3f}; }
                    in.avatar.body = uint8_t(fem);
                    const avatar::Rig r = avatar::solveRig(in, in.avatar);
                    SwingBody b;
                    b.m = r.skin[avatar::BONE_TORSO]; b.inv = avatar::affineInverse(b.m); b.body = fem;
                    Mat4 out[7], again[7];
                    const int bones = rig.chains.back().bone0 + rig.chains.back().n - 1;
                    swingBones(a, rig, 0, in.head, out, 10.0 + clock, &b);
                    for (int pass = 0; pass < 3; ++pass) swingBones(a, rig, 0, in.head, again, 10.0 + clock, &b);   // (the other eye, the mirror: the same frame)
                    for (int i = 0; i < std::min(7, bones); ++i) for (int e = 0; e < 16; ++e) same &= std::fabs(out[i].m[e] - again[i].m[e]) < 1e-5f;
                    const App::SwingState& st = a.swings.begin()->second;
                    const float headStep = f ? qAngle(in.head.q, head) : 0.f;
                    head = in.head.q;
                    for (int c = 0; c < (int)rig.chains.size(); ++c) for (int j = 0; j + 1 < rig.chains[c].n; ++j) {
                        const App::SwingChain& ch = rig.chains[c];
                        const int i = ch.bone0 + j;
                        const Vec3 to = normalize(in.head.q.conj().rotate(st.X[c][j + 1] - st.X[c][j]));
                        const Quat q = fromTo(normalize(ch.R[j + 1] - ch.R[j]), to);
                        const Vec3 s = to - dir[i];
                        if (f > T.fps * 2) {
                            worst = std::max(worst, qAngle(q, before[i]) - headStep);
                            if (length(s) > 0.1f && length(step[i]) > 0.1f && dot(s, step[i]) < 0) ++shakes;   // (a big step straight back on the last)
                        }
                        before[i] = q; step[i] = s; dir[i] = to;
                    }
                }
                const std::string what = std::string(m) + ", " + M.name + ", " + T.name + " fps: ";
                check(same, what + "a second drawing pass of the same frame moves it");
                check(shakes <= (M.still ? 0 : 20), what + std::to_string(shakes) + " shakes");
                const float most = (M.still ? 4.f : 32.f)   // (still: 1.5 mm at the end of the helmet tail's 22 mm pieces, under a rough tracker's tremor)
                                   * (T.uneven ? 3.f : 90.f / T.fps);
                check(worst <= most, what + "a jump of " + std::to_string(worst) + " degrees in a frame");
                allShakes += shakes;
                allWorst = std::max(allWorst, worst);
            }
        }
        std::printf("%s fps: %d shakes, the biggest step %.1f degrees\n", T.name, allShakes, allWorst);
    }
    std::printf("test_swing %s: %d passed, %d failed\n", timings[std::atoi(argv[2]) & 3].name, passed, failed);
    return failed ? 1 : 0;
}
