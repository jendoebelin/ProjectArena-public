// The menu music as Opus (0.3.33, arena_opus.h): the shipped track played through twice over its loop, its fades, the
// slowest block, and files cut short or damaged (refused, or played, never a crash). Usage: test_music FILE.opus
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>
#include "../src/arena_opus.h"

static int g_ok = 0, g_bad = 0;
static void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    ok ? ++g_ok : ++g_bad;
}
int main(int argc, char** argv) {
    std::vector<uint8_t> file(16 << 20);
    FILE* f = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    if (!f) { std::printf("no file\n"); return 1; }
    file.resize(std::fread(file.data(), 1, file.size(), f));
    std::fclose(f);
    static arena_music::OpusPlayer p;
    check(p.start(file.data(), file.size()), "the track is read");
    // (its length: the last page's own count, less the frames skipped at the start, both in the file)
    size_t last = 0, head = 0;
    for (size_t i = 0; i + 14 < file.size(); ++i) if (!std::memcmp(&file[i], "OggS", 4)) last = i;
    while (head + 12 < file.size() && std::memcmp(&file[head], "OpusHead", 8)) ++head;
    const size_t n = size_t(file[last + 6] | file[last + 7] << 8 | file[last + 8] << 16 | file[last + 9] << 24) -
                     size_t(file[head + 10] | file[head + 11] << 8);
    std::printf("       %.3f s\n", n / 48000.0);
    check(n > 359 * 48000 && n < 360 * 48000, "its length");
    std::vector<float> a(2 * n), b(2 * n);
    bool played = true, finite = true;
    double slowest = 0, total = 0;
    int blocks = 0, over = 0;
    for (std::vector<float>* v : {&a, &b})
        for (size_t i = 0; i < n;) {
            const auto t0 = std::chrono::steady_clock::now();   // (960 frames: 20 ms of sound)
            for (int k = 0; k < 960 && i < n; ++k, ++i) played = p.frame((*v)[2 * i], (*v)[2 * i + 1]) && played;
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            total += ms; slowest = ms > slowest ? ms : slowest; ++blocks; over += ms > 2.0;
        }
    float peak = 0, step = 0;
    for (size_t i = 0; i < 2 * n; ++i) { finite = finite && std::isfinite(a[i]); peak = std::fmax(peak, std::fabs(a[i])); }
    check(played, "it plays on past its end, twice through");
    check(finite && peak > 0.3f && peak < 1.3f, "every sample a number, as loud as made");
    float diff = 0;
    for (size_t i = 0; i < 2 * n; ++i) diff = std::fmax(diff, std::fabs(a[i] - b[i]));
    std::printf("       second time against the first: %.6f at most\n", diff);
    check(diff < 1e-3f, "the second time round the same as the first (the loop where it should be)");
    for (size_t i = 0; i < 480; ++i) step = std::fmax(step, std::fmax(std::fabs(b[i]), std::fabs(a[2 * n - 1 - i])));
    check(step < 0.01f, "silent where it loops: no click");
    std::printf("       20 ms of music: %.3f ms on average, %.3f ms the slowest, %d of %d over 2 ms\n", total / blocks, slowest, over, blocks);
    check(total / blocks < 1.0, "decoding takes under a twentieth of its time");
    int refused = 0, ran = 0;
    for (int k = 0; k < 60; ++k) {   // cut short, or a byte changed
        std::vector<uint8_t> d(file.begin(), file.begin() + (k < 30 ? file.size() * k / 30 : file.size()));
        if (k >= 30) d[(file.size() / 31) * (k - 29) - 7] ^= 0x5a;
        d.shrink_to_fit();
        arena_music::OpusPlayer q;
        if (!q.start(d.data(), d.size())) { ++refused; continue; }
        float l, r;
        for (int i = 0; i < 96000; ++i) q.frame(l, r);
        ++ran;
    }
    check(refused == 60, "60 files cut short or damaged: each refused");
    std::printf("music: %d passed, %d failed\n", g_ok, g_bad);
    return g_bad != 0;
}
