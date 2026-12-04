// The game's own readers of the packed assets (0.3.28), against what the packing tools make and what the tools' Python
// copies of those readers say comes out (tools/make_pack_fixtures.py writes the files; tools/run_tests.bat runs this).
// The tools measure each asset's damage with those copies, so a reader here and its copy there must agree, or a
// damage check passes something the headset draws or plays differently (review 2026-12-03).
//   test_packed DIR
#include "../src/ima_adpcm.h"
#include "../src/model_pack.h"
#include "../src/tex_pack.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
static int passed = 0, failed = 0;
static void check(bool ok, const std::string& what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    (ok ? passed : failed)++;
}
static std::vector<uint8_t> readAll(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// a slim model: unpackModel gives back the original SMDL's every byte but the normals and UVs, and those as the tool's
// copy decoded them
static void model(const fs::path& smdq) {
    const std::string name = smdq.stem().string();
    fs::path base = smdq;
    std::vector<uint8_t> orig = readAll(base.replace_extension(".smdl")), ref = readAll(base.replace_extension(".mref"));
    std::vector<uint8_t> d = readAll(smdq);
    const bool ok = unpackModel(d) && d.size() == orig.size() && d.size() >= 24 && std::memcmp(d.data(), "SMDL", 4) == 0;
    check(ok, name + ": unpacked to an SMDL of the original's size (" + std::to_string(d.size()) + " bytes)");
    if (!ok) return;
    uint32_t hdr[5];
    std::memcpy(hdr, d.data() + 4, sizeof hdr);
    const uint32_t ver = hdr[0], nv = hdr[1], ni = hdr[2];
    const size_t st = ver >= 3 ? 52 : 44;
    check(std::memcmp(d.data(), orig.data(), 24) == 0, name + ": the header as it was");
    check(ref.size() == size_t(nv) * 10 * 4, name + ": the tool's decoded vertices are all there");
    if (ref.size() != size_t(nv) * 10 * 4) return;
    size_t posOff = 0, tailOff = 0, nrmBad = 0, uvBad = 0;
    double nrmWorst = 0, uvWorst = 0;
    for (uint32_t i = 0; i < nv; ++i) {
        const uint8_t* v = d.data() + 24 + size_t(i) * st;
        const uint8_t* o = orig.data() + 24 + size_t(i) * st;
        float f[10], r[10];
        std::memcpy(f, v, 40);
        std::memcpy(r, ref.data() + size_t(i) * 40, 40);
        if (std::memcmp(v, o, 12) != 0) ++posOff;                    // (positions are kept exact)
        if (std::memcmp(v + 40, o + 40, st - 40) != 0) ++tailOff;    // (colour, bones, weights: as they were)
        for (int k = 3; k < 6; ++k) {
            const double e = std::fabs(double(f[k]) - r[k]);   // (the reference: position, normal, uv0, uv1 too)
            nrmWorst = std::fmax(nrmWorst, e);
            if (e > 2e-6) ++nrmBad;
        }
        for (int k = 6; k < 10; ++k) {
            const double e = std::fabs(double(f[k]) - r[k]) / std::fmax(1.0, std::fabs(double(r[k])));
            uvWorst = std::fmax(uvWorst, e);
            if (e > 2e-6) ++uvBad;
        }
    }
    check(posOff == 0, name + ": every position exact (" + std::to_string(nv) + " vertices)");
    check(tailOff == 0, name + ": every colour, bone and weight as it was");
    char b[160];
    std::snprintf(b, sizeof b, ": the normals as the tool's copy decoded them (worst %.2g)", nrmWorst);
    check(nrmBad == 0, name + b);
    std::snprintf(b, sizeof b, ": the UVs as the tool's copy decoded them (worst %.2g)", uvWorst);
    check(uvBad == 0, name + b);
    const size_t rest = 24 + size_t(nv) * st;
    check(std::memcmp(d.data() + rest, orig.data() + rest, d.size() - rest) == 0,
          name + ": the " + std::to_string(ni) + " indices, sections and materials byte for byte");
}

// an IMA ADPCM sound: every block decoded by decodeBlock gives exactly the samples the tool's copy gave
static void sound(const fs::path& wavPath) {
    const std::string name = wavPath.stem().string();
    fs::path base = wavPath;
    const std::vector<uint8_t> f = readAll(wavPath), refRaw = readAll(base.replace_extension(".pcm"));
    ima::Wav w;
    const bool ok = ima::parseWav(f.data(), f.size(), w);
    check(ok, name + ": read as IMA ADPCM");
    if (!ok) return;
    std::vector<int16_t> got, blk((size_t)w.spb * w.ch);
    for (size_t at = 0; at < w.bytes; at += (size_t)w.blockAlign) {
        const size_t n = std::min((size_t)w.blockAlign, w.bytes - at);
        const int s = ima::decodeBlock(w.data + at, n, w.ch, w.spb, blk.data());
        if (s <= 0) break;
        got.insert(got.end(), blk.begin(), blk.begin() + (size_t)s * w.ch);
    }
    std::vector<int16_t> ref(refRaw.size() / 2);
    std::memcpy(ref.data(), refRaw.data(), ref.size() * 2);
    check(got.size() >= ref.size() && got.size() < ref.size() + (size_t)w.spb * w.ch,
          name + ": " + std::to_string(got.size() / w.ch) + " frames decoded for the tool's " + std::to_string(ref.size() / w.ch));
    size_t diff = 0;
    for (size_t i = 0; i < ref.size() && i < got.size(); ++i) diff += got[i] != ref[i];
    check(diff == 0, name + ": every sample as the tool's copy decoded it (" + std::to_string(diff) + " differ)");
}

// an ASTC texture: every level the packer wrote is read, to the file's last byte
static void texture(const fs::path& p) {
    const std::string name = p.stem().string();
    const std::vector<uint8_t> d = readAll(p);
    uint32_t h6[6] = {};
    std::vector<stxa::Level> lv;
    const bool ok = stxa::parse(d.data(), d.size(), h6, lv);
    check(ok, name + ": read as STXA");
    if (!ok) return;
    check(lv.size() == h6[4] && h6[4] >= 1, name + ": all " + std::to_string(h6[4]) + " levels read");
    check(!lv.empty() && lv.back().at + lv.back().bytes == d.size(), name + ": the last level ends at the file's end");
    uint32_t mx = h6[0] > h6[1] ? h6[0] : h6[1], want = 1;
    while (mx > 1) { mx /= 2; ++want; }
    check(h6[4] == want, name + ": a full mipmap chain (" + std::to_string(want) + " levels for " + std::to_string(h6[0]) +
                             " x " + std::to_string(h6[1]) + ")");
}

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("test_packed DIR (from tools/make_pack_fixtures.py)\n"); return 2; }
    int models = 0, sounds = 0, textures = 0;
    for (const auto& e : fs::directory_iterator(argv[1])) {
        const std::string ext = e.path().extension().string();
        if (ext == ".smdq") { model(e.path()); ++models; }
        else if (ext == ".wav") { sound(e.path()); ++sounds; }
        else if (ext == ".stxa") { texture(e.path()); ++textures; }
    }
    check(models >= 2 && sounds >= 1, "the tools made models (" + std::to_string(models) + ") and sounds (" +
                                          std::to_string(sounds) + ") to check; textures: " + std::to_string(textures));
    std::printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
