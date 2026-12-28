#include "ctl_model_ext.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include "../log.h"

// (its own copy, for this thread: gltf_model.cpp's is the frame loop's)
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#include "../third_party/stb_image.h"

namespace {

// ---- the little of JSON a glb's header needs, read only
struct J {
    enum K { Null, Num, Str, Arr, Obj } k = Null;
    double num = 0;
    std::string str;
    std::vector<J> arr;
    std::vector<std::pair<std::string, J>> obj;
    const J& operator[](const char* key) const {
        static const J none;
        for (const auto& e : obj) if (e.first == key) return e.second;
        return none;
    }
    const J& at(int i) const {
        static const J none;
        return i >= 0 && i < (int)arr.size() ? arr[(size_t)i] : none;
    }
    int i(int def) const { return k == Num && num > -2e9 && num < 2e9 ? (int)num : def; }
};
struct Reader {
    const char* p;
    const char* e;
    void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p; }
    bool str(std::string& s) {
        if (p >= e || *p != '"') return false;
        for (++p; p < e && *p != '"'; ++p) {
            if (*p == '\\') {
                if (++p >= e) return false;
                if (*p == 'u') { if (e - p < 5) return false; p += 4; s += '?'; continue; }   // (no name we look for has one)
            }
            s += *p;
        }
        if (p >= e) return false;
        ++p;
        return true;
    }
    bool value(J& v, int depth = 0) {
        ws();
        if (p >= e || depth > 32) return false;
        if (*p == '"') { v.k = J::Str; return str(v.str); }
        if (*p == '{' || *p == '[') {
            const bool o = *p == '{';
            const char close = o ? '}' : ']';
            v.k = o ? J::Obj : J::Arr;
            ++p; ws();
            if (p < e && *p == close) { ++p; return true; }
            for (;;) {
                std::string key;
                ws();
                if (o) {
                    if (!str(key)) return false;
                    ws();
                    if (p >= e || *p++ != ':') return false;
                }
                J c;
                if (!value(c, depth + 1)) return false;
                if (o) v.obj.emplace_back(std::move(key), std::move(c)); else v.arr.push_back(std::move(c));
                ws();
                if (p >= e) return false;
                const char ch = *p++;
                if (ch == close) return true;
                if (ch != ',') return false;
            }
        }
        const char* from = p;
        while (p < e && std::strchr("+-.0123456789eE", *p)) ++p;
        if (p > from) { v.k = J::Num; v.num = std::strtod(std::string(from, p).c_str(), nullptr); return true; }
        while (p < e && *p >= 'a' && *p <= 'z') ++p;   // (true, false, null)
        return p > from;
    }
};

struct Glb {
    J j;
    const uint8_t* bin = nullptr;
    size_t size = 0;
    bool open(const std::vector<uint8_t>& b) {
        if (b.size() < 20 || std::memcmp(b.data(), "glTF", 4) != 0) return false;
        bool have = false;
        for (size_t at = 12; at + 8 <= b.size();) {
            uint32_t len, type;
            std::memcpy(&len, &b[at], 4);
            std::memcpy(&type, &b[at + 4], 4);
            if (len > b.size() - at - 8) return false;
            const uint8_t* d = b.data() + at + 8;
            if (type == 0x4E4F534A && !have) {
                Reader r{(const char*)d, (const char*)d + len};
                if (!r.value(j) || j.k != J::Obj) return false;
                have = true;
            } else if (type == 0x004E4942 && !bin) { bin = d; size = len; }
            at += 8 + (size_t(len) + 3) / 4 * 4;
        }
        return have && bin;
    }
    // a buffer view's bytes; null if they run past the file's
    const uint8_t* view(int v, size_t& len, size_t& stride) const {
        const J& bv = j["bufferViews"].at(v);
        const int off = bv["byteOffset"].i(0), n = bv["byteLength"].i(0), st = bv["byteStride"].i(0);
        if (bv.k != J::Obj || bv["buffer"].i(0) != 0 || off < 0 || n <= 0 || st < 0 || (size_t)off + (size_t)n > size) return nullptr;
        len = (size_t)n; stride = (size_t)st;
        return bin + off;
    }
    // an accessor's elements, `comps` numbers of `bytes` each, packed; empty if it isn't that
    std::vector<uint8_t> packed(int acc, int componentType, const char* type, size_t each) const {
        const J& a = j["accessors"].at(acc);
        size_t len = 0, st = 0;
        const uint8_t* v = a.k == J::Obj ? view(a["bufferView"].i(-1), len, st) : nullptr;
        const int n = a["count"].i(0), off = a["byteOffset"].i(0);
        if (!v || a["componentType"].i(0) != componentType || a["type"].str != type || n <= 0 || off < 0 || a["sparse"].k != J::Null) return {};
        if (!st) st = each;
        if ((size_t)off + st * (size_t)(n - 1) + each > len) return {};
        std::vector<uint8_t> out((size_t)n * each);
        for (int k = 0; k < n; ++k) std::memcpy(&out[(size_t)k * each], v + off + st * (size_t)k, each);
        return out;
    }
};

struct Part {
    std::string name;
    std::vector<uint8_t> pos, nrm, uv;
    std::vector<uint32_t> idx;
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
};

// the Touch Plus as SteamVR 2.19.7 has it (measured 2026-12-26 with tools/ctl_model_probe.cpp): the boxes its parts fill,
// in millimetres in the model's own frame; the left's, the right's mirrored in x
struct Box { const char* part; float lo[3], hi[3]; };
constexpr Box kTouchPlus[] = {
    {"body", {-25.8f, -32.0f, 22.9f}, {41.3f, 18.5f, 146.9f}},
    {"trigger", {-3.1f, -40.9f, 30.9f}, {28.4f, -13.2f, 65.1f}},
    {"button_grip", {4.4f, -16.2f, 77.1f}, {16.2f, 8.9f, 98.6f}},
    {"thumbstick", {-13.2f, -11.8f, 32.5f}, {2.7f, 5.5f, 50.4f}},
};
constexpr float kNear = 3.f;   // (mm: SteamVR may make it again, finer or coarser; another controller is far more off)

// from the model's own frame into the grip pose's, where Meta's own model of it lies (fitted to its vertices: 0.9 mm at
// the middle, 3.5 mm at the worst twentieth), as that is the one the gauntlets are fitted round. SteamVR's own place for
// it is 4.8 degrees and 9 mm off this; the owner's two controllers held together were nearer this one (STEAM_LAUNCH.md)
constexpr float kPlace[2][16] = {
    {0.999591f, 0.028433f, -0.003160f, 0, -0.028194f, 0.960368f, -0.277309f, 0, -0.004850f, 0.277284f, 0.960776f, 0, -0.000844f, -0.032664f, -0.094651f, 1},
    {0.999412f, -0.033927f, 0.004971f, 0, 0.033976f, 0.960213f, -0.277195f, 0, 0.004631f, 0.277201f, 0.960801f, 0, 0.000816f, -0.032664f, -0.094661f, 1}};

// a turn about an axis through a point: the node's pose pressed all the way (SteamVR's own way of moving it)
struct Press { float q[4], t[3]; };
Press press(int axis, float degrees, const float pivot[3]) {
    Press r{{0, 0, 0, 1}, {0, 0, 0}};
    const float a = degrees * 0.0174532925f, c = std::cos(a), s = std::sin(a);
    r.q[axis] = std::sin(a / 2);
    r.q[3] = std::cos(a / 2);
    const int u = (axis + 1) % 3, v = (axis + 2) % 3;
    r.t[u] = pivot[u] - (c * pivot[u] - s * pivot[v]);
    r.t[v] = pivot[v] - (s * pivot[u] + c * pivot[v]);
    return r;
}

bool readParts(const Glb& g, std::vector<Part>& parts) {
    for (const J& n : g.j["nodes"].arr) {
        const J& mesh = g.j["meshes"].at(n["mesh"].i(-1));
        if (mesh.k != J::Obj) continue;
        // (a part already moved in the file isn't one of the known ones)
        if (n["matrix"].k != J::Null || n["translation"].k != J::Null || n["rotation"].k != J::Null || n["scale"].k != J::Null || n["children"].k != J::Null)
            return false;
        for (const J& pr : mesh["primitives"].arr) {
            if (pr["mode"].i(4) != 4) return false;
            Part p;
            p.name = n["name"].str;
            p.pos = g.packed(pr["attributes"]["POSITION"].i(-1), 5126, "VEC3", 12);
            p.nrm = g.packed(pr["attributes"]["NORMAL"].i(-1), 5126, "VEC3", 12);
            p.uv = g.packed(pr["attributes"]["TEXCOORD_0"].i(-1), 5126, "VEC2", 8);
            const size_t nv = p.pos.size() / 12;
            if (!nv || p.nrm.size() != nv * 12 || p.uv.size() != nv * 8) return false;
            const int ia = pr["indices"].i(-1);
            if (std::vector<uint8_t> s = g.packed(ia, 5123, "SCALAR", 2); !s.empty()) {
                p.idx.resize(s.size() / 2);
                for (size_t k = 0; k < p.idx.size(); ++k) p.idx[k] = uint32_t(s[k * 2]) | uint32_t(s[k * 2 + 1]) << 8;
            } else if (std::vector<uint8_t> w = g.packed(ia, 5125, "SCALAR", 4); !w.empty()) {
                p.idx.resize(w.size() / 4);
                std::memcpy(p.idx.data(), w.data(), w.size());
            } else return false;
            for (uint32_t x : p.idx) if (x >= nv) return false;
            for (size_t k = 0; k < nv; ++k)
                for (int c = 0; c < 3; ++c) {
                    float f;
                    std::memcpy(&f, &p.pos[k * 12 + (size_t)c * 4], 4);
                    if (!std::isfinite(f)) return false;
                    p.lo[c] = std::min(p.lo[c], f * 1000.f);
                    p.hi[c] = std::max(p.hi[c], f * 1000.f);
                }
            parts.push_back(std::move(p));
        }
    }
    return !parts.empty() && parts.size() <= 8;   // (8: the joints the game's reader takes)
}

bool isTouchPlus(const std::vector<Part>& parts, int h) {
    for (const Box& b : kTouchPlus) {
        const Part* p = nullptr;
        for (const Part& q : parts) if (q.name == b.part) p = p ? p : &q;
        if (!p) return false;
        for (int c = 0; c < 3; ++c) {
            const bool flip = h == 1 && c == 0;
            const float lo = flip ? -b.hi[c] : b.lo[c], hi = flip ? -b.lo[c] : b.hi[c];
            if (std::fabs(p->lo[c] - lo) > kNear || std::fabs(p->hi[c] - hi) > kNear) return false;
        }
    }
    return true;
}

struct Writer {
    std::vector<uint8_t> bin;
    std::string views, accs;
    int nv = 0, na = 0;
    int view(const void* d, size_t n) {
        while (bin.size() % 4) bin.push_back(0);
        char b[96];
        snprintf(b, sizeof b, "%s{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu}", nv ? "," : "", bin.size(), n);
        views += b;
        bin.insert(bin.end(), (const uint8_t*)d, (const uint8_t*)d + n);
        return nv++;
    }
    int acc(const void* d, size_t bytes, size_t count, int type, const char* kind, bool norm = false) {
        char b[160];
        const int v = view(d, bytes);
        snprintf(b, sizeof b, "%s{\"bufferView\":%d,\"componentType\":%d,\"count\":%zu,\"type\":\"%s\"%s}", na ? "," : "", v, type, count, kind,
                 norm ? ",\"normalized\":true" : "");
        accs += b;
        return na++;
    }
};

// a picture unpacked here and written again as a PNG that is only copied when read (its rows as they are, in stored
// blocks): unpacking SteamVR's 2048 x 2048 one took the frame loop far too long. Empty: not one that can be read
std::vector<uint8_t> plainPng(const uint8_t* d, size_t len) {
    std::vector<uint8_t> o;
    int w = 0, h = 0, ch = 0;
    if (len > (64u << 20) || !stbi_info_from_memory(d, (int)len, &w, &h, &ch) || w < 1 || h < 1 || w > 4096 || h > 4096) return o;
    stbi_uc* px = stbi_load_from_memory(d, (int)len, &w, &h, &ch, 4);
    if (!px) return o;
    const size_t row = (size_t)w * 4 + 1, raw = row * (size_t)h;
    std::vector<uint8_t> z;
    z.reserve(raw + raw / 65535 * 5 + 16);
    z.push_back(0x78); z.push_back(0x01);
    uint32_t s1 = 1, s2 = 0;
    std::vector<uint8_t> rows(raw);
    for (int y = 0; y < h; ++y) { rows[row * y] = 0; std::memcpy(&rows[row * y + 1], px + (size_t)w * 4 * y, row - 1); }
    stbi_image_free(px);
    for (size_t at = 0; at < raw;) {
        const size_t n = std::min<size_t>(65535, raw - at);
        const uint8_t head[5] = {uint8_t(at + n == raw), uint8_t(n), uint8_t(n >> 8), uint8_t(~n), uint8_t(~n >> 8)};
        z.insert(z.end(), head, head + 5);
        z.insert(z.end(), rows.begin() + at, rows.begin() + at + n);
        at += n;
    }
    for (size_t k = 0; k < raw; ++k) { s1 += rows[k]; if (s1 >= 65521) s1 -= 65521; s2 += s1; if (s2 >= 65521) s2 -= 65521; }
    auto be = [](std::vector<uint8_t>& v, uint32_t u) { for (int k = 24; k >= 0; k -= 8) v.push_back(uint8_t(u >> k)); };
    be(z, s2 << 16 | s1);
    uint32_t table[256];
    for (uint32_t k = 0; k < 256; ++k) { uint32_t c = k; for (int b = 0; b < 8; ++b) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; table[k] = c; }
    auto chunk = [&](const char* kind, const std::vector<uint8_t>& v) {
        be(o, (uint32_t)v.size());
        const size_t from = o.size();
        o.insert(o.end(), kind, kind + 4);
        o.insert(o.end(), v.begin(), v.end());
        uint32_t c = ~0u;
        for (size_t k = from; k < o.size(); ++k) c = table[(c ^ o[k]) & 255] ^ (c >> 8);
        be(o, ~c);
    };
    const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    o.reserve(z.size() + 64);
    o.insert(o.end(), sig, sig + 8);
    std::vector<uint8_t> hd;
    be(hd, (uint32_t)w); be(hd, (uint32_t)h);
    for (uint8_t v : {8, 6, 0, 0, 0}) hd.push_back(v);
    chunk("IHDR", hd);
    chunk("IDAT", z);
    chunk("IEND", {});
    return o;
}

}   // namespace

bool ctlext::asTouchPlus(std::vector<uint8_t>& glb, int h) {
    h &= 1;
    Glb g;
    std::vector<Part> parts;
    if (!g.open(glb) || !readParts(g, parts) || !isTouchPlus(parts, h)) return false;
    Writer w;
    std::string nodes, meshes, joints, kids, samplers, channels;
    char b[640];
    const float* m = kPlace[h];
    int ns = 0;
    for (size_t k = 0; k < parts.size(); ++k) {
        const Part& p = parts[k];
        const size_t nv = p.pos.size() / 12;
        std::vector<uint8_t> jt(nv * 4, 0), wt(nv * 4, 0);
        for (size_t v = 0; v < nv; ++v) { jt[v * 4] = (uint8_t)k; wt[v * 4] = 255; }
        const int aP = w.acc(p.pos.data(), p.pos.size(), nv, 5126, "VEC3"), aN = w.acc(p.nrm.data(), p.nrm.size(), nv, 5126, "VEC3"),
                  aT = w.acc(p.uv.data(), p.uv.size(), nv, 5126, "VEC2"), aJ = w.acc(jt.data(), jt.size(), nv, 5121, "VEC4"),
                  aW = w.acc(wt.data(), wt.size(), nv, 5121, "VEC4", true),
                  aI = w.acc(p.idx.data(), p.idx.size() * 4, p.idx.size(), 5125, "SCALAR");
        snprintf(b, sizeof b, "%s{\"primitives\":[{\"attributes\":{\"POSITION\":%d,\"NORMAL\":%d,\"TEXCOORD_0\":%d,\"JOINTS_0\":%d,\"WEIGHTS_0\":%d},"
                 "\"indices\":%d,\"material\":0}]}", k ? "," : "", aP, aN, aT, aJ, aW, aI);
        meshes += b;
        // (the names the game's reader knows the parts by; the buttons stand half a millimetre out, as SteamVR has them)
        const std::string& n = p.name;
        const bool face = n == "button_a" || n == "button_b" || n == "button_x" || n == "button_y";
        const char* as = n == "body" ? "body" : n == "trigger" ? "trigger" : n == "button_grip" ? "grip" : n == "thumbstick" ? "thumbstick"
                       : face ? n.c_str() : n == "button_enter" ? (h ? "button_oculus" : "button_menu") : "other";
        snprintf(b, sizeof b, ",{\"name\":\"%s\",\"mesh\":%zu,\"skin\":0%s}", as, k, face ? ",\"translation\":[0,0.000464,-0.000188]" : "");
        nodes += b;
        snprintf(b, sizeof b, "%s%zu", k ? "," : "", k + 1);
        joints += b;
        const bool trigger = n == "trigger", grip = n == "button_grip";
        if (!trigger && !grip) continue;
        const float sx = h ? 1.f : -1.f;
        const float tp[3] = {0.0031f * sx, -0.0287f, 0.040629f}, gp[3] = {0.000325f * sx, -0.058975f, 0.077072f};
        const Press r = trigger ? press(0, -15.f, tp) : press(2, h ? -4.5f : 4.5f, gp);
        const float time[2] = {0, 1}, q[8] = {0, 0, 0, 1, r.q[0], r.q[1], r.q[2], r.q[3]}, t[6] = {0, 0, 0, r.t[0], r.t[1], r.t[2]};
        const int ai = w.acc(time, sizeof time, 2, 5126, "SCALAR"), aq = w.acc(q, sizeof q, 2, 5126, "VEC4"), at = w.acc(t, sizeof t, 2, 5126, "VEC3");
        snprintf(b, sizeof b, "%s{\"input\":%d,\"output\":%d},{\"input\":%d,\"output\":%d}", ns ? "," : "", ai, aq, ai, at);
        samplers += b;
        snprintf(b, sizeof b, "%s{\"sampler\":%d,\"target\":{\"node\":%zu,\"path\":\"rotation\"}},{\"sampler\":%d,\"target\":{\"node\":%zu,\"path\":\"translation\"}}",
                 ns ? "," : "", ns, k + 1, ns + 1, k + 1);
        channels += b;
        ns += 2;
    }
    // its picture, if it is one the reader can read (the first material's)
    std::string tex, mat = "\"baseColorFactor\":[0.85,0.85,0.85,1]";
    const J& im = g.j["images"].at(g.j["textures"].at(g.j["materials"].at(0)["pbrMetallicRoughness"]["baseColorTexture"]["index"].i(-1))["source"].i(-1));
    size_t len = 0, st = 0;
    if (const uint8_t* d = im.k == J::Obj ? g.view(im["bufferView"].i(-1), len, st) : nullptr) {
        const std::vector<uint8_t> png = plainPng(d, len);
        if (!png.empty()) {
            snprintf(b, sizeof b, ",\"textures\":[{\"source\":0}],\"images\":[{\"bufferView\":%d,\"mimeType\":\"image/png\"}]", w.view(png.data(), png.size()));
            tex = b;
            mat = "\"baseColorTexture\":{\"index\":0}";
        }
    }
    while (w.bin.size() % 4) w.bin.push_back(0);
    snprintf(b, sizeof b, "{\"name\":\"controller\",\"matrix\":[%.6f,%.6f,%.6f,0,%.6f,%.6f,%.6f,0,%.6f,%.6f,%.6f,0,%.6f,%.6f,%.6f,1],\"children\":[", m[0], m[1],
             m[2], m[4], m[5], m[6], m[8], m[9], m[10], m[12], m[13], m[14]);
    std::string s = "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[" + std::string(b) + joints + "]}" + nodes +
                    "],\"meshes\":[" + meshes + "],\"skins\":[{\"joints\":[" + joints + "]}],\"animations\":[{\"samplers\":[" + samplers +
                    "],\"channels\":[" + channels + "]}],\"materials\":[{\"pbrMetallicRoughness\":{" + mat + ",\"metallicFactor\":0,\"roughnessFactor\":0.5}}]" +
                    tex + ",\"buffers\":[{\"byteLength\":" + std::to_string(w.bin.size()) + "}],\"bufferViews\":[" + w.views + "],\"accessors\":[" + w.accs + "]}";
    while (s.size() % 4) s += ' ';
    std::vector<uint8_t> out;
    auto u32 = [&](uint32_t v) { out.insert(out.end(), (uint8_t*)&v, (uint8_t*)&v + 4); };
    out.reserve(28 + s.size() + w.bin.size());
    u32(0x46546C67); u32(2); u32(uint32_t(28 + s.size() + w.bin.size()));
    u32((uint32_t)s.size()); u32(0x4E4F534A);
    out.insert(out.end(), s.begin(), s.end());
    u32((uint32_t)w.bin.size()); u32(0x004E4942);
    out.insert(out.end(), w.bin.begin(), w.bin.end());
    glb.swap(out);
    return true;
}

// ---- asking SteamVR
namespace {

// (one session's asking. The thread keeps its own hold of it and is never joined: the game closing without end(), or
// SteamVR hanging inside a call, leaves it nothing destroyed to wait on and never keeps the game open)
struct Asker {
    std::mutex m;
    std::condition_variable wake;
    bool stop = false, done = false;
    bool got[2] = {false, false};   // (that hand's is in: not asked for again until its controller changes)
    bool afresh = false;            // (a controller changed: every id looked at again)
    XrSession session = XR_NULL_HANDLE;
    std::vector<uint8_t> ready[2];
};
std::shared_ptr<Asker> g_ask;   // (the frame loop's)

template <class F> bool get(XrInstance i, const char* name, F& f) {
    f = nullptr;
    return XR_SUCCEEDED(xrGetInstanceProcAddr(i, name, (PFN_xrVoidFunction*)&f)) && f;
}

void askLoop(Asker& A, XrInstance inst, XrSession ses) {
    PFN_xrEnumerateInteractionRenderModelIdsEXT ids = nullptr;
    PFN_xrGetRenderModelPoseTopLevelUserPathEXT hand = nullptr;
    PFN_xrCreateRenderModelEXT create = nullptr;
    PFN_xrDestroyRenderModelEXT destroy = nullptr;
    PFN_xrGetRenderModelPropertiesEXT props = nullptr;
    PFN_xrCreateRenderModelAssetEXT asset = nullptr;
    PFN_xrDestroyRenderModelAssetEXT unasset = nullptr;
    PFN_xrGetRenderModelAssetDataEXT data = nullptr;
    if (!get(inst, "xrEnumerateInteractionRenderModelIdsEXT", ids) || !get(inst, "xrGetRenderModelPoseTopLevelUserPathEXT", hand) ||
        !get(inst, "xrCreateRenderModelEXT", create) || !get(inst, "xrDestroyRenderModelEXT", destroy) ||
        !get(inst, "xrGetRenderModelPropertiesEXT", props) || !get(inst, "xrCreateRenderModelAssetEXT", asset) ||
        !get(inst, "xrDestroyRenderModelAssetEXT", unasset) || !get(inst, "xrGetRenderModelAssetDataEXT", data)) {
        LOGW("controller models: XR_EXT_render_model's functions missing");
        return;
    }
    XrPath hands[2] = {XR_NULL_PATH, XR_NULL_PATH};
    xrStringToPath(inst, "/user/hand/left", &hands[0]);
    xrStringToPath(inst, "/user/hand/right", &hands[1]);
    // (each id: how often its model failed to be read, and never again once read. One listed before it is ready, no hand
    // or no data to it yet, is not a failure: a controller may wake late)
    std::map<XrRenderModelIdEXT, int> seen;
    for (int ask = 0;; ++ask) {   // (every 2 s, 5 minutes; then, or with both in, only once a controller changes)
        {
            std::unique_lock<std::mutex> l(A.m);
            if (ask >= 150 || (A.got[0] && A.got[1])) A.wake.wait(l, [&A] { return A.stop || A.afresh; });
            else A.wake.wait_for(l, std::chrono::milliseconds(ask ? 2000 : 500), [&A] { return A.stop || A.afresh; });
            if (A.stop) return;
            if (A.afresh) {
                A.afresh = false;
                seen.clear();
                ask = 0;
                // (a moment for SteamVR to list the new one's)
                if (A.wake.wait_for(l, std::chrono::milliseconds(1000), [&A] { return A.stop; })) return;
            }
        }
        XrInteractionRenderModelIdsEnumerateInfoEXT ei{XR_TYPE_INTERACTION_RENDER_MODEL_IDS_ENUMERATE_INFO_EXT};
        uint32_t n = 0;
        XrResult r = ids(ses, &ei, 0, &n, nullptr);
        std::vector<XrRenderModelIdEXT> list(n);
        if (XR_SUCCEEDED(r) && n) r = ids(ses, &ei, n, &n, list.data());
        if (r != XR_SUCCESS) { if (!ask) LOGI("controller models: not yet (%d)", (int)r); continue; }
        list.resize(n);
        for (XrRenderModelIdEXT id : list) {
            if (seen[id] >= 5) continue;
            { std::lock_guard<std::mutex> l(A.m); if (A.stop) return; }
            XrRenderModelCreateInfoEXT ci{XR_TYPE_RENDER_MODEL_CREATE_INFO_EXT};
            ci.renderModelId = id;
            XrRenderModelEXT model = XR_NULL_HANDLE;
            if (XR_FAILED(create(ses, &ci, &model))) continue;
            XrInteractionRenderModelTopLevelUserPathGetInfoEXT ti{XR_TYPE_INTERACTION_RENDER_MODEL_TOP_LEVEL_USER_PATH_GET_INFO_EXT};
            ti.topLevelUserPathCount = 2;
            ti.topLevelUserPaths = hands;
            XrPath top = XR_NULL_PATH;
            std::vector<uint8_t> glb;
            bool failed = false;
            XrRenderModelPropertiesGetInfoEXT pi{XR_TYPE_RENDER_MODEL_PROPERTIES_GET_INFO_EXT};
            XrRenderModelPropertiesEXT pr{XR_TYPE_RENDER_MODEL_PROPERTIES_EXT};
            XrRenderModelAssetEXT as = XR_NULL_HANDLE;
            if (hand(model, &ti, &top) == XR_SUCCESS && XR_SUCCEEDED(props(model, &pi, &pr))) {
                XrRenderModelAssetCreateInfoEXT ai{XR_TYPE_RENDER_MODEL_ASSET_CREATE_INFO_EXT};
                ai.cacheId = pr.cacheId;
                const XrResult made = asset(ses, &ai, &as);
                failed = XR_FAILED(made) && made != XR_ERROR_RENDER_MODEL_ASSET_UNAVAILABLE_EXT;
                if (XR_SUCCEEDED(made)) {
                    XrRenderModelAssetDataGetInfoEXT di{XR_TYPE_RENDER_MODEL_ASSET_DATA_GET_INFO_EXT};
                    XrRenderModelAssetDataEXT d{XR_TYPE_RENDER_MODEL_ASSET_DATA_EXT};
                    if (XR_SUCCEEDED(data(as, &di, &d)) && d.bufferCountOutput && d.bufferCountOutput < 64u << 20) {
                        glb.resize(d.bufferCountOutput);
                        d.bufferCapacityInput = (uint32_t)glb.size();
                        d.buffer = glb.data();
                        if (data(as, &di, &d) != XR_SUCCESS) { glb.clear(); failed = true; }
                    }
                    unasset(as);
                }
            }
            destroy(model);
            const int h = top == hands[0] ? 0 : top == hands[1] ? 1 : -1;
            if (glb.empty() || h < 0) { seen[id] += failed ? 1 : 0; continue; }
            seen[id] = 5;
            { std::lock_guard<std::mutex> l(A.m); if (A.got[h]) continue; }
            const size_t was = glb.size();
            if (!ctlext::asTouchPlus(glb, h)) {
                LOGI("controller model %s: %zu bytes, not one the gauntlets are fitted round (the hands as they were)", h ? "right" : "left", was);
                continue;
            }
            LOGI("controller model %s: the Touch Plus, by its shape (%zu bytes)", h ? "right" : "left", was);
            std::lock_guard<std::mutex> l(A.m);
            if (A.afresh) break;   // (changed while this one was read)
            A.got[h] = true;
            A.ready[h] = std::move(glb);
        }
    }
}

}   // namespace

void ctlext::begin(XrInstance instance, XrSession session) {
    if (session == XR_NULL_HANDLE || (g_ask && g_ask->session == session)) return;
    end();
    g_ask = std::make_shared<Asker>();
    g_ask->session = session;
    try {
        std::thread([A = g_ask, instance, session] {
            try { askLoop(*A, instance, session); } catch (...) { LOGW("controller models: out of memory"); }
            { std::lock_guard<std::mutex> l(A->m); A->done = true; }
            A->wake.notify_all();
        }).detach();
    } catch (...) {   // (no thread to be had: the hands as they were)
        LOGW("controller models: no thread to ask on");
        g_ask->done = true;
    }
}

void ctlext::again(int h) {
    if (!g_ask) return;
    {
        std::lock_guard<std::mutex> l(g_ask->m);
        g_ask->got[h & 1] = false;
        g_ask->ready[h & 1].clear();
        g_ask->afresh = true;
    }
    g_ask->wake.notify_all();
}

void ctlext::end() {
    if (!g_ask) return;
    {
        std::unique_lock<std::mutex> l(g_ask->m);
        g_ask->stop = true;
        g_ask->wake.notify_all();
        if (!g_ask->wake.wait_for(l, std::chrono::seconds(3), [] { return g_ask->done; }))
            LOGW("controller models: SteamVR does not answer: not waited for");
    }
    g_ask.reset();
}

bool ctlext::take(int h, std::vector<uint8_t>& glb) {
    if (!g_ask) return false;
    std::unique_lock<std::mutex> l(g_ask->m, std::try_to_lock);
    if (!l.owns_lock() || g_ask->ready[h & 1].empty()) return false;
    glb = std::move(g_ask->ready[h & 1]);
    g_ask->ready[h & 1].clear();
    return true;
}
