// glTF binary (.glb) -> Model (gltf_model.h)
#include "gltf_model.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <vector>
#include "log.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#include "third_party/stb_image.h"

namespace {

// ---------------------------------------------------------------- a small JSON reader (all glTF needs)
struct Json {
    enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
    double num = 0;
    bool b = false;
    std::string str;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;
    const Json* get(const char* k) const {
        if (kind != Obj) return nullptr;
        for (const auto& kv : obj)
            if (kv.first == k) return &kv.second;
        return nullptr;
    }
    const Json* at(size_t i) const { return kind == Arr && i < arr.size() ? &arr[i] : nullptr; }
    size_t size() const { return kind == Arr ? arr.size() : 0; }
    double n(const char* k, double def) const { const Json* j = get(k); return j && j->kind == Num ? j->num : def; }
    // (a number past an int's range, or not a number, reads as def: casting it was undefined; review 2026-12-03)
    int i(const char* k, int def) const { const double v = n(k, def); return v >= -2147483648.0 && v <= 2147483647.0 ? (int)v : def; }
    std::string s(const char* k) const { const Json* j = get(k); return j && j->kind == Str ? j->str : std::string(); }
};

struct Parser {
    const char* p;
    const char* e;
    int depth = 0;
    bool ok = true;
    void ws() { while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p; }
    bool lit(const char* w) {
        const size_t n = std::strlen(w);
        if (size_t(e - p) >= n && !std::memcmp(p, w, n)) { p += n; return true; }
        return false;
    }
    void putUtf8(std::string& s, uint32_t c) {
        if (c < 0x80) s += char(c);
        else if (c < 0x800) { s += char(0xC0 | (c >> 6)); s += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { s += char(0xE0 | (c >> 12)); s += char(0x80 | ((c >> 6) & 63)); s += char(0x80 | (c & 63)); }
        else { s += char(0xF0 | (c >> 18)); s += char(0x80 | ((c >> 12) & 63)); s += char(0x80 | ((c >> 6) & 63)); s += char(0x80 | (c & 63)); }
    }
    bool hex4(uint32_t& v) {
        if (e - p < 4) return false;
        v = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = *p++;
            v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0';
            else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
            else return false;
        }
        return true;
    }
    bool string(std::string& s) {
        if (p >= e || *p != '"') return false;
        ++p;
        while (p < e && *p != '"') {
            if (*p == '\\') {
                if (++p >= e) return false;
                const char c = *p++;
                switch (c) {
                case 'n': s += '\n'; break;
                case 't': s += '\t'; break;
                case 'r': s += '\r'; break;
                case 'b': s += '\b'; break;
                case 'f': s += '\f'; break;
                case 'u': {
                    uint32_t v;
                    if (!hex4(v)) return false;
                    if (v >= 0xD800 && v < 0xDC00 && e - p >= 6 && p[0] == '\\' && p[1] == 'u') {
                        p += 2;
                        uint32_t lo;
                        if (!hex4(lo)) return false;
                        v = 0x10000 + ((v - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    putUtf8(s, v);
                    break;
                }
                default: s += c;
                }
            } else {
                s += *p++;
            }
        }
        if (p >= e) return false;
        ++p;
        return true;
    }
    bool value(Json& j) {
        if (++depth > 64) return false;   // (no file of ours nests this deep)
        ws();
        if (p >= e) return false;
        bool r = true;
        if (*p == '{') {
            j.kind = Json::Obj;
            ++p;
            ws();
            if (p < e && *p == '}') { ++p; }
            else {
                for (;;) {
                    ws();
                    std::string k;
                    if (!string(k)) { r = false; break; }
                    ws();
                    if (p >= e || *p != ':') { r = false; break; }
                    ++p;
                    j.obj.emplace_back(std::move(k), Json());
                    if (!value(j.obj.back().second)) { r = false; break; }
                    ws();
                    if (p < e && *p == ',') { ++p; continue; }
                    if (p < e && *p == '}') { ++p; break; }
                    r = false;
                    break;
                }
            }
        } else if (*p == '[') {
            j.kind = Json::Arr;
            ++p;
            ws();
            if (p < e && *p == ']') { ++p; }
            else {
                for (;;) {
                    j.arr.emplace_back();
                    if (!value(j.arr.back())) { r = false; break; }
                    ws();
                    if (p < e && *p == ',') { ++p; continue; }
                    if (p < e && *p == ']') { ++p; break; }
                    r = false;
                    break;
                }
            }
        } else if (*p == '"') {
            j.kind = Json::Str;
            r = string(j.str);
        } else if (lit("true")) { j.kind = Json::Bool; j.b = true; }
        else if (lit("false")) { j.kind = Json::Bool; j.b = false; }
        else if (lit("null")) { j.kind = Json::Null; }
        else {
            char* end = nullptr;
            const std::string tok(p, std::min<size_t>(e - p, 64));
            j.num = std::strtod(tok.c_str(), &end);
            if (end == tok.c_str()) r = false;
            else { j.kind = Json::Num; p += end - tok.c_str(); }
        }
        --depth;
        return r;
    }
};

// ---------------------------------------------------------------- column-major 4x4 (glTF's own order)
struct M4 { float m[16]; };
M4 ident() { M4 r{}; r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1; return r; }
M4 mul(const M4& a, const M4& b) {
    M4 r{};
    for (int c = 0; c < 4; ++c)
        for (int rr = 0; rr < 4; ++rr) {
            float s = 0;
            for (int k = 0; k < 4; ++k) s += a.m[k * 4 + rr] * b.m[c * 4 + k];
            r.m[c * 4 + rr] = s;
        }
    return r;
}
// an affine matrix inverted (its 3x3 by cofactors, then the translation)
M4 affineInv(const M4& M) {
    const float* a = M.m;
    const float c[9] = {a[5] * a[10] - a[6] * a[9], a[6] * a[8] - a[4] * a[10], a[4] * a[9] - a[5] * a[8],
                        a[2] * a[9] - a[1] * a[10], a[0] * a[10] - a[2] * a[8], a[1] * a[8] - a[0] * a[9],
                        a[1] * a[6] - a[2] * a[5], a[2] * a[4] - a[0] * a[6], a[0] * a[5] - a[1] * a[4]};
    const float det = a[0] * c[0] + a[1] * c[1] + a[2] * c[2];
    M4 r = ident();
    if (std::fabs(det) < 1e-20f) return r;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col) r.m[col * 4 + row] = c[row * 3 + col] / det;   // (the adjugate's transpose)
    for (int row = 0; row < 3; ++row)
        r.m[12 + row] = -(r.m[row] * a[12] + r.m[4 + row] * a[13] + r.m[8 + row] * a[14]);
    return r;
}
M4 trsMatrix(const float t[3], const float q[4], const float s[3]) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    const float R[9] = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w),
                        2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w),
                        2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};   // columns
    M4 r = ident();
    for (int c = 0; c < 3; ++c)
        for (int rr = 0; rr < 3; ++rr) r.m[c * 4 + rr] = R[c * 3 + rr] * s[c];
    r.m[12] = t[0]; r.m[13] = t[1]; r.m[14] = t[2];
    return r;
}
// a rotation read from the file, made a unit quaternion (none, or zero: none; nlerp of a zero one gave NaN bones)
void unitQuat(float q[4]) {
    const float l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(l > 1e-6f) || !std::isfinite(l)) { q[0] = q[1] = q[2] = 0; q[3] = 1; return; }
    for (int c = 0; c < 4; ++c) q[c] /= l;
}
M4 nodeLocal(const Json& n) {
    M4 r = ident();
    if (const Json* mj = n.get("matrix")) {
        if (mj->size() == 16)
            for (int k = 0; k < 16; ++k) r.m[k] = (float)mj->arr[k].num;
        return r;
    }
    float t[3] = {0, 0, 0}, q[4] = {0, 0, 0, 1}, s[3] = {1, 1, 1};
    if (const Json* j = n.get("translation")) for (int k = 0; k < 3 && k < (int)j->size(); ++k) t[k] = (float)j->arr[k].num;
    if (const Json* j = n.get("rotation")) for (int k = 0; k < 4 && k < (int)j->size(); ++k) q[k] = (float)j->arr[k].num;
    if (const Json* j = n.get("scale")) for (int k = 0; k < 3 && k < (int)j->size(); ++k) s[k] = (float)j->arr[k].num;
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    const float R[9] = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w),
                        2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w),
                        2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};   // columns
    for (int c = 0; c < 3; ++c)
        for (int rr = 0; rr < 3; ++rr) r.m[c * 4 + rr] = R[c * 3 + rr] * s[c];
    r.m[12] = t[0]; r.m[13] = t[1]; r.m[14] = t[2];
    return r;
}

struct Doc {
    Json j;
    const uint8_t* bin = nullptr;
    size_t binSize = 0;
    // an accessor's elements as floats (comps each; normalized integers scaled to 0..1 / -1..1); false if unreadable
    bool floats(int acc, int comps, std::vector<float>& out) const {
        const Json* a = j.get("accessors") ? j.get("accessors")->at(acc) : nullptr;
        if (!a || a->get("sparse")) return false;
        const int count = a->i("count", 0), ct = a->i("componentType", 0);
        const Json* bvj = j.get("bufferViews") ? j.get("bufferViews")->at(a->i("bufferView", -1)) : nullptr;
        if (!bvj || bvj->i("buffer", 0) != 0 || count <= 0) return false;
        const std::string type = a->s("type");
        const int have = type == "SCALAR" ? 1 : type == "VEC2" ? 2 : type == "VEC3" ? 3 : type == "VEC4" ? 4 : 0;
        if (have < comps) return false;
        const int csz = ct == 5126 ? 4 : (ct == 5123 || ct == 5122) ? 2 : (ct == 5121 || ct == 5120) ? 1 : 0;
        if (!csz) return false;
        // (a negative offset, length or stride refused: as a size it wrapped round and passed the checks below)
        if (!bin || bvj->i("byteStride", 0) < 0 || bvj->i("byteOffset", 0) < 0 || bvj->i("byteLength", 0) < 0 || a->i("byteOffset", 0) < 0)
            return false;
        const size_t stride = bvj->i("byteStride", 0) ? (size_t)bvj->i("byteStride", 0) : size_t(have) * csz;
        const size_t start = (size_t)bvj->i("byteOffset", 0) + (size_t)a->i("byteOffset", 0);
        const size_t viewEnd = (size_t)bvj->i("byteOffset", 0) + (size_t)bvj->i("byteLength", 0);
        if (viewEnd > binSize || start + stride * (count - 1) + size_t(have) * csz > viewEnd) return false;
        const bool norm = a->get("normalized") && a->get("normalized")->b;
        out.resize(size_t(count) * comps);
        for (int e = 0; e < count; ++e) {
            const uint8_t* q = bin + start + stride * e;
            for (int c = 0; c < comps; ++c) {
                float v;
                switch (ct) {
                case 5126: std::memcpy(&v, q + c * 4, 4); break;
                case 5123: { uint16_t u; std::memcpy(&u, q + c * 2, 2); v = norm ? u / 65535.f : u; break; }
                case 5122: { int16_t u; std::memcpy(&u, q + c * 2, 2); v = norm ? std::max(u / 32767.f, -1.f) : u; break; }
                case 5121: v = norm ? q[c] / 255.f : q[c]; break;
                default: v = norm ? std::max(int8_t(q[c]) / 127.f, -1.f) : int8_t(q[c]); break;
                }
                out[size_t(e) * comps + c] = v;
            }
        }
        return true;
    }
    bool indices(int acc, std::vector<uint32_t>& out) const {
        const Json* a = j.get("accessors") ? j.get("accessors")->at(acc) : nullptr;
        if (!a || a->get("sparse")) return false;
        const int count = a->i("count", 0), ct = a->i("componentType", 0);
        const Json* bvj = j.get("bufferViews") ? j.get("bufferViews")->at(a->i("bufferView", -1)) : nullptr;
        if (!bvj || bvj->i("buffer", 0) != 0 || count <= 0 || !bin) return false;
        const int csz = ct == 5125 ? 4 : ct == 5123 ? 2 : ct == 5121 ? 1 : 0;
        if (!csz) return false;
        if (bvj->i("byteStride", 0) < 0 || bvj->i("byteOffset", 0) < 0 || bvj->i("byteLength", 0) < 0 || a->i("byteOffset", 0) < 0)
            return false;   // (as floats(): a negative one wrapped round)
        const size_t stride = bvj->i("byteStride", 0) ? (size_t)bvj->i("byteStride", 0) : (size_t)csz;
        const size_t start = (size_t)bvj->i("byteOffset", 0) + (size_t)a->i("byteOffset", 0);
        const size_t viewEnd = (size_t)bvj->i("byteOffset", 0) + (size_t)bvj->i("byteLength", 0);   // (within its own view)
        if (viewEnd > binSize || start + stride * (count - 1) + csz > viewEnd) return false;
        out.resize(count);
        for (int e = 0; e < count; ++e) {
            const uint8_t* q = bin + start + stride * e;
            uint32_t v = 0;
            if (csz == 4) std::memcpy(&v, q, 4);
            else if (csz == 2) { uint16_t u; std::memcpy(&u, q, 2); v = u; }
            else v = *q;
            out[e] = v;
        }
        return true;
    }
};

}   // namespace

// the file's two chunks found and its JSON read; null: fine, else why not
static const char* openDoc(const uint8_t* glb, size_t size, Doc& d) {
    auto fail = [](const char* why) { return why; };
    if (size < 20 || std::memcmp(glb, "glTF", 4) != 0) return fail("not a glb");
    uint32_t ver, total;
    std::memcpy(&ver, glb + 4, 4);
    std::memcpy(&total, glb + 8, 4);
    if (ver != 2 || total > size) return fail("not glTF 2.0, or cut short");
    const uint8_t* json = nullptr;
    size_t jsonSize = 0;
    for (size_t at = 12; at + 8 <= total;) {
        uint32_t len, type;
        std::memcpy(&len, glb + at, 4);
        std::memcpy(&type, glb + at + 4, 4);
        if (at + 8 + len > total) return fail("a chunk runs past the end");
        if (type == 0x4E4F534A && !json) { json = glb + at + 8; jsonSize = len; }
        else if (type == 0x004E4942 && !d.bin) { d.bin = glb + at + 8; d.binSize = len; }
        at += 8 + ((len + 3) & ~3u);
    }
    if (!json) return fail("no JSON chunk");
    Parser ps{(const char*)json, (const char*)json + jsonSize};
    if (!ps.value(d.j) || d.j.kind != Json::Obj) return fail("its JSON doesn't parse");
    return nullptr;
}

// every picture in the file decoded, by its place in it; one that can't be read is left out
static void readImages(const Doc& d, const char* name, std::map<int, GltfPrepared::Image>& out) {
    if (!d.bin) return;
    const Json* images = d.j.get("images"), * views = d.j.get("bufferViews");
    for (int k = 0; images && views && k < (int)images->size(); ++k) {
        const Json* bv = images->at(k)->get("bufferView") ? views->at(images->at(k)->i("bufferView", -1)) : nullptr;
        if (!bv || bv->i("byteOffset", 0) < 0 || bv->i("byteLength", 0) <= 0) continue;
        const size_t off = (size_t)bv->i("byteOffset", 0), len = (size_t)bv->i("byteLength", 0);
        if (off + len > d.binSize) continue;
        int w = 0, h = 0, ch = 0;
        stbi_uc* px = stbi_load_from_memory(d.bin + off, (int)len, &w, &h, &ch, 4);
        if (!px) { LOGW("gltf %s: image %d unreadable (%s)", name, k, stbi_failure_reason()); continue; }
        out[k] = GltfPrepared::Image{w, h, std::vector<uint8_t>(px, px + (size_t)w * h * 4)};
        stbi_image_free(px);
    }
}

bool gltfPrepare(const uint8_t* glb, size_t size, GltfPrepared& out, const char* name, std::string* err, GltfRig* rig) {
    auto fail = [&](const char* why) {
        LOGE("gltf %s: %s", name, why);
        if (err) *err = why;
        return false;
    };
    Doc d;
    if (const char* why = openDoc(glb, size, d)) return fail(why);
    const Json* nodes = d.j.get("nodes");
    const Json* meshes = d.j.get("meshes");
    if (!nodes || !meshes) return fail("no nodes or meshes");
    if (rig) {
        rig->count = 0;
        for (int s = 0; s < 9; ++s) { rig->part[s] = GltfRig::PART_NONE; rig->hasCentre[s] = false; }
    }

    // THE CONTROLLER IN YOUR HAND: the parts that move (rig): the first skin's joints (8 at most), the trigger's and the
    // grip's with their pressed poses from the animations (the key furthest from rest); slot = joint + 1
    std::vector<int> slotOfJoint;   // (skin joint index -> bone slot; empty: the model is still)
    int skinIndex = -1;
    if (rig && d.j.get("skins") && d.j.get("skins")->size() > 0) {
        const Json* jl = d.j.get("skins")->at(0)->get("joints");
        const int nj = jl ? (int)jl->size() : 0;
        std::vector<int> parent(nodes->size(), -1);
        for (size_t k = 0; k < nodes->size(); ++k)
            if (const Json* c = nodes->arr[k].get("children"))
                for (const Json& ch : c->arr) if (ch.num >= 0 && ch.num < parent.size()) parent[(size_t)ch.num] = (int)k;
        auto world = [&](int node) {
            M4 w = ident();
            for (int k = node, guard = 0; k >= 0 && guard < 64; k = parent[k], ++guard) w = mul(nodeLocal(nodes->arr[k]), w);
            return w;
        };
        for (int k = 0; k < nj && nj <= 8 && rig->count < 8; ++k) {
            const int node = (int)jl->arr[k].num;
            const Json* n = nodes->at(node);
            if (!n) continue;
            std::string nm = n->s("name");
            for (char& ch : nm) ch = (char)std::tolower((unsigned char)ch);
            rig->part[k + 1] = (uint8_t)gltfPartOfName(nm);   // (THE TALK BUTTON LIT: every joint's, moving or not)
            const int role =nm.find("grip") != std::string::npos || nm.find("squeeze") != std::string::npos ? 2
                             : nm.find("trigger") != std::string::npos ? 1 : 0;
            if (!role) continue;
            GltfRig::Joint jt;
            jt.slot = k + 1;
            jt.role = role;
            float t[3] = {0, 0, 0}, q[4] = {0, 0, 0, 1}, s[3] = {1, 1, 1};
            auto read = [&](const char* key, float* out, int comps) {
                if (const Json* v = n->get(key)) for (int c = 0; c < comps && c < (int)v->size(); ++c) out[c] = (float)v->arr[c].num;
            };
            read("translation", t, 3);
            read("rotation", q, 4);
            read("scale", s, 3);
            unitQuat(q);
            if (n->get("matrix")) continue;   // (a joint posed by a matrix: not one of these)
            float pt[3] = {t[0], t[1], t[2]}, pq[4] = {q[0], q[1], q[2], q[3]};
            float bestT = 0, bestQ = 0;
            if (const Json* anims = d.j.get("animations"))
                for (const Json& an : anims->arr) {
                    const Json* chs = an.get("channels");
                    const Json* sms = an.get("samplers");
                    if (!chs || !sms) continue;
                    for (const Json& ch : chs->arr) {
                        const Json* tg = ch.get("target");
                        const Json* sm = sms->at(ch.i("sampler", -1));
                        if (!tg || !sm || tg->i("node", -1) != node) continue;
                        const std::string path = tg->s("path");
                        const int comps = path == "rotation" ? 4 : path == "translation" ? 3 : 0;
                        std::vector<float> out;
                        if (!comps || !d.floats(sm->i("output", -1), comps, out)) continue;
                        const bool cubic = sm->s("interpolation") == "CUBICSPLINE";   // (in-tangent, value, out-tangent)
                        const size_t keys = out.size() / comps / (cubic ? 3 : 1);
                        for (size_t e = 0; e < keys; ++e) {
                            const float* v = &out[(cubic ? e * 3 + 1 : e) * comps];
                            if (comps == 4) {
                                const float dq = 1.f - std::fabs(v[0] * q[0] + v[1] * q[1] + v[2] * q[2] + v[3] * q[3]);
                                if (dq > bestQ) { bestQ = dq; for (int c = 0; c < 4; ++c) pq[c] = v[c]; }
                            } else {
                                float dt = 0;
                                for (int c = 0; c < 3; ++c) dt += (v[c] - t[c]) * (v[c] - t[c]);
                                if (dt > bestT) { bestT = dt; for (int c = 0; c < 3; ++c) pt[c] = v[c]; }
                            }
                        }
                    }
                }
            if (bestQ < 1e-6f && bestT < 1e-10f) continue;   // (it never moves)
            unitQuat(pq);
            if (pq[0] * q[0] + pq[1] * q[1] + pq[2] * q[2] + pq[3] * q[3] < 0) for (float& c : pq) c = -c;
            const M4 A = parent[node] >= 0 ? world(parent[node]) : ident();
            const M4 B = mul(affineInv(trsMatrix(t, q, s)), affineInv(A));
            jt.restT = {t[0], t[1], t[2]}; jt.pressT = {pt[0], pt[1], pt[2]}; jt.scale = {s[0], s[1], s[2]};
            jt.restQ = Quat{q[0], q[1], q[2], q[3]}; jt.pressQ = Quat{pq[0], pq[1], pq[2], pq[3]};
            std::memcpy(jt.A.m, A.m, sizeof A.m);
            std::memcpy(jt.B.m, B.m, sizeof B.m);
            rig->joint[rig->count++] = jt;
            LOGI("gltf %s: %s moves (%s, pressed %.1f degrees, %.1f mm)", name, n->s("name").c_str(),
                 role == 1 ? "trigger" : "grip", 2.f * std::acos(std::min(1.f, 1.f - bestQ)) * 57.2958f, std::sqrt(bestT) * 1000.f);
        }
        if (rig->count) { skinIndex = 0; slotOfJoint.resize(nj); for (int k = 0; k < nj; ++k) slotOfJoint[k] = k + 1; }
    }
    const bool skin = skinIndex >= 0;

    // the materials: base colour (factor, texture), two-sidedness
    const Json* mats = d.j.get("materials");
    const int nmat = mats ? (int)mats->size() : 0;
    std::vector<Material> outMats(nmat + 1);   // (the last: for primitives without a material)
    std::vector<int> imageOf(nmat + 1, -1);   // (each material's picture in out.images: its texture is made at the upload)
    readImages(d, name, out.images);
    for (int k = 0; k < nmat; ++k) {
        const Json& mj = mats->arr[k];
        Material& mt = outMats[k];
        mt.shader = SH_LIT;
        mt.emissive[3] = 0.18f;   // (plastic: a little of the arena in it)
        if (const Json* pbr = mj.get("pbrMetallicRoughness")) {
            if (const Json* f = pbr->get("baseColorFactor"))
                for (int c = 0; c < 4 && c < (int)f->size(); ++c) mt.tint[c] = (float)f->arr[c].num;
            const float rough = (float)pbr->n("roughnessFactor", 1.0);
            mt.emissive[3] = 0.06f + 0.30f * (1.f - std::min(1.f, std::max(0.f, rough)));
            if (const Json* bt = pbr->get("baseColorTexture")) {
                const Json* tex = d.j.get("textures") ? d.j.get("textures")->at(bt->i("index", -1)) : nullptr;
                const int img = tex ? tex->i("source", -1) : -1;
                if (out.images.count(img)) imageOf[k] = img;
            }
        }
        if (const Json* ds = mj.get("doubleSided"); ds && ds->b) mt.flags |= MAT_TWOSIDED;
    }
    outMats[nmat].shader = SH_LIT;

    // the scene's nodes, their transforms down the tree; each mesh's primitives into its material's triangles
    std::vector<std::vector<uint8_t>> verts(nmat + 1);
    std::vector<std::vector<uint32_t>> tris(nmat + 1);
    std::vector<uint32_t> vcount(nmat + 1, 0);
    const size_t VS = skin ? 52 : 44;   // (render.cpp: position, normal, uv0, uv1, colour; skinned: bone slots, weights)
    std::vector<int> roots;
    const Json* scenes = d.j.get("scenes");
    const Json* sc = scenes ? scenes->at(d.j.i("scene", 0)) : nullptr;
    if (sc && sc->get("nodes")) for (const Json& n : sc->get("nodes")->arr) roots.push_back((int)n.num);
    else {   // (no scene: every node that is no one's child)
        std::vector<bool> child(nodes->size(), false);
        for (const Json& n : nodes->arr)
            if (const Json* c = n.get("children")) for (const Json& k : c->arr) if (k.num >= 0 && k.num < child.size()) child[(size_t)k.num] = true;
        for (size_t k = 0; k < child.size(); ++k) if (!child[k]) roots.push_back((int)k);
    }
    struct Item { int node; M4 parent; int depth; };
    std::vector<Item> stack;
    for (int k : roots) stack.push_back({k, ident(), 0});
    int prims = 0;
    double partSum[9][3] = {};   // (THE TALK BUTTON LIT: each slot's vertices, summed where they are, and counted)
    uint32_t partN[9] = {};
    // (each node once: glTF's nodes are a tree; one listed as its own child, or under two parents, had been walked
    // again and again, up to 2^32 times; review 2026-12-03)
    std::vector<bool> walked(nodes->size(), false);
    while (!stack.empty()) {
        const Item it = stack.back();
        stack.pop_back();
        const Json* n = nodes->at(it.node);
        if (!n || it.depth > 32 || walked[(size_t)it.node]) continue;
        walked[(size_t)it.node] = true;
        if (n->s("name").find("touched_value") != std::string::npos) continue;   // (the touchpad's dot)
        if (n->s("name").find("batteryIndicator") != std::string::npos) continue;   // (the system shows the battery)
        const M4 W = mul(it.parent, nodeLocal(*n));
        if (const Json* c = n->get("children")) for (const Json& k : c->arr) stack.push_back({(int)k.num, W, it.depth + 1});
        const Json* mesh = meshes->at(n->i("mesh", -1));
        if (!mesh || !mesh->get("primitives")) continue;
        // normals: by the inverse transpose of W's 3x3, its cofactor matrix (the length is set again below). N[r * 3 + c]
        // is the adjugate's row r, column c (the cofactor matrix's column r): a normal is N's columns weighted by its
        // components. (Until 2026-12-02 it took N's rows, the inverse: a node turned anything but about a symmetric axis
        // lit wrong; and the determinant mixed a row with a column, so a node turned past 45 degrees came out inside out.
        // The controllers' models so far have no such node)
        const float* a = W.m;
        const float N[9] = {a[5] * a[10] - a[6] * a[9], a[6] * a[8] - a[4] * a[10], a[4] * a[9] - a[5] * a[8],
                            a[2] * a[9] - a[1] * a[10], a[0] * a[10] - a[2] * a[8], a[1] * a[8] - a[0] * a[9],
                            a[1] * a[6] - a[2] * a[5], a[2] * a[4] - a[0] * a[6], a[0] * a[5] - a[1] * a[4]};
        const float det = a[0] * N[0] + a[1] * N[1] + a[2] * N[2];
        for (const Json& pr : mesh->get("primitives")->arr) {
            if (pr.i("mode", 4) != 4) continue;
            const Json* at = pr.get("attributes");
            if (!at || !at->get("POSITION")) continue;
            std::vector<float> P, Nr, T;
            if (!d.floats(at->i("POSITION", -1), 3, P)) continue;
            const size_t nv = P.size() / 3;
            if (!at->get("NORMAL") || !d.floats(at->i("NORMAL", -1), 3, Nr) || Nr.size() != P.size()) Nr.clear();
            if (!at->get("TEXCOORD_0") || !d.floats(at->i("TEXCOORD_0", -1), 2, T) || T.size() / 2 != nv) T.assign(nv * 2, 0.f);
            std::vector<float> Jn, Wt;   // (skinned: each vertex's joints and weights, when it is on the rig's skin)
            if (skin && n->i("skin", -1) == skinIndex && at->get("JOINTS_0") && at->get("WEIGHTS_0") &&
                (!d.floats(at->i("JOINTS_0", -1), 4, Jn) || !d.floats(at->i("WEIGHTS_0", -1), 4, Wt) ||
                 Jn.size() != nv * 4 || Wt.size() != nv * 4)) {
                Jn.clear();
                Wt.clear();
            }
            std::vector<uint32_t> I;
            if (pr.get("indices")) { if (!d.indices(pr.i("indices", -1), I)) continue; }
            else { I.resize(nv); for (size_t k = 0; k < nv; ++k) I[k] = (uint32_t)k; }
            int mi = pr.i("material", -1);
            if (mi < 0 || mi >= nmat) mi = nmat;
            if (Nr.empty()) {   // (no normals: the faces' own, summed at each vertex)
                Nr.assign(P.size(), 0.f);
                for (size_t k = 0; k + 2 < I.size(); k += 3) {
                    // (a corner past the vertices: left out, as below; it had read and written past them)
                    if (I[k] >= nv || I[k + 1] >= nv || I[k + 2] >= nv) continue;
                    const float* p0 = &P[(size_t)I[k] * 3]; const float* p1 = &P[I[k + 1] * 3]; const float* p2 = &P[I[k + 2] * 3];
                    const float u[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]}, v[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
                    const float c[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
                    for (int q = 0; q < 3; ++q) for (int s = 0; s < 3; ++s) Nr[I[k + q] * 3 + s] += c[s];
                }
            }
            const uint32_t base = vcount[mi];
            std::vector<uint8_t>& vb = verts[mi];
            const size_t at0 = vb.size();
            vb.resize(at0 + nv * VS);
            for (size_t k = 0; k < nv; ++k) {
                const float* p = &P[k * 3];
                const float* q = &Nr[k * 3];
                float o[11];
                for (int s = 0; s < 3; ++s) o[s] = a[s] * p[0] + a[4 + s] * p[1] + a[8 + s] * p[2] + a[12 + s];
                float nn[3];
                for (int s = 0; s < 3; ++s) nn[s] = (N[s] * q[0] + N[3 + s] * q[1] + N[6 + s] * q[2]) * (det < 0 ? -1.f : 1.f);
                const float l = std::sqrt(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]);
                for (int s = 0; s < 3; ++s) o[3 + s] = l > 1e-12f ? nn[s] / l : (s == 1 ? 1.f : 0.f);
                o[6] = T[k * 2]; o[7] = T[k * 2 + 1]; o[8] = 0; o[9] = 0;
                std::memcpy(&vb[at0 + k * VS], o, 40);
                const uint8_t white[4] = {255, 255, 255, 255};
                std::memcpy(&vb[at0 + k * VS + 40], white, 4);
                if (skin) {   // (bone slots and weights; none: slot 0, the model's still part)
                    uint8_t bi[4] = {0, 0, 0, 0}, bw[4] = {255, 0, 0, 0};
                    if (!Jn.empty()) {
                        float sum = 0;
                        for (int c = 0; c < 4; ++c) sum += std::max(0.f, Wt[k * 4 + c]);
                        int total = 0;
                        for (int c = 0; c < 4 && sum > 1e-6f; ++c) {
                            const int jx = (int)Jn[k * 4 + c];
                            const float w = std::max(0.f, Wt[k * 4 + c]) / sum;
                            bi[c] = (uint8_t)(jx >= 0 && jx < (int)slotOfJoint.size() ? slotOfJoint[jx] : 0);
                            bw[c] = (uint8_t)std::lround(w * 255.f);
                            total += bw[c];
                        }
                        if (sum > 1e-6f) bw[0] = (uint8_t)std::max(0, std::min(255, bw[0] + 255 - total));
                    }
                    std::memcpy(&vb[at0 + k * VS + 44], bi, 4);
                    std::memcpy(&vb[at0 + k * VS + 48], bw, 4);
                    int most = 0;   // (THE TALK BUTTON LIT: the vertex counted on the slot that carries it most)
                    for (int c = 1; c < 4; ++c) if (bw[c] > bw[most]) most = c;
                    if (bi[most] < 9) {
                        for (int s = 0; s < 3; ++s) partSum[bi[most]][s] += o[s];
                        ++partN[bi[most]];
                    }
                }
            }
            for (size_t k = 0; k + 2 < I.size(); k += 3) {
                if (I[k] >= nv || I[k + 1] >= nv || I[k + 2] >= nv) continue;
                if (det < 0) { tris[mi].push_back(base + I[k]); tris[mi].push_back(base + I[k + 2]); tris[mi].push_back(base + I[k + 1]); }
                else { tris[mi].push_back(base + I[k]); tris[mi].push_back(base + I[k + 1]); tris[mi].push_back(base + I[k + 2]); }
            }
            vcount[mi] += (uint32_t)nv;
            ++prims;
        }
    }
    // one vertex buffer, one index buffer, a section per material that has triangles
    uint32_t vbase = 0;
    for (int k = 0; k <= nmat; ++k) {
        if (tris[k].empty()) continue;
        Section s{(uint32_t)out.indices.size(), (uint32_t)tris[k].size(), (uint32_t)out.materials.size()};
        for (uint32_t ix : tris[k]) out.indices.push_back(ix + vbase);
        out.vertices.insert(out.vertices.end(), verts[k].begin(), verts[k].end());
        vbase += vcount[k];
        out.materials.push_back(outMats[k]);
        out.imageOf.push_back(imageOf[k]);
        out.sections.push_back(s);
    }
    if (out.indices.empty()) {
        if (rig) rig->count = 0;
        return fail("no triangles");
    }
    out.vertexCount = vbase;
    out.skinned = skin;
    if (rig && skin) {   // (THE TALK BUTTON LIT: each slot's middle, and the parts known, for the log)
        std::string parts;
        static const char* kPart[] = {"", "trigger", "grip", "A", "B", "X", "Y", "stick", "menu", "system"};
        for (int s = 1; s < 9; ++s) {
            if (!partN[s]) continue;
            rig->hasCentre[s] = true;
            rig->centre[s] = {(float)(partSum[s][0] / partN[s]), (float)(partSum[s][1] / partN[s]), (float)(partSum[s][2] / partN[s])};
            if (rig->part[s] != GltfRig::PART_NONE && rig->part[s] <= GltfRig::PART_SYSTEM) {
                if (!parts.empty()) parts += ", ";
                parts += kPart[rig->part[s]];
            }
        }
        LOGI("gltf %s: parts that can be lit: %s", name, parts.empty() ? "none" : parts.c_str());
    }
    LOGI("gltf %s: %d primitives, %u vertices, %u triangles, %d materials%s", name, prims, vbase, (unsigned)out.indices.size() / 3,
         (int)out.materials.size(), skin ? ", skinned" : "");
    return true;
}

bool gltfReadFar(GltfPrepared& p, const uint8_t* d, size_t size) {
    uint32_t h[2], n = 0;
    if (size < 12 || std::memcmp(d, "SLOD", 4) != 0) return false;
    std::memcpy(h, d + 4, 8);
    const size_t at = 12 + size_t(h[1]) * 8, isz = h[0] == 2 ? 2 : 4;
    if ((h[0] != 1 && h[0] != 2) || h[1] != p.sections.size() || size < at + 4) return false;
    std::memcpy(&n, d + at, 4);
    if (size < at + 4 + size_t(n) * isz) return false;
    std::vector<uint32_t> idx(n);
    for (uint32_t k = 0; k < n; ++k) {
        std::memcpy(&idx[k], d + at + 4 + k * isz, isz);   // (little-endian, as everywhere here)
        if (idx[k] >= p.vertexCount) return false;   // (not this model's)
    }
    std::vector<Section> secs;
    for (uint32_t s = 0; s < h[1]; ++s) {
        uint32_t fc[2];
        std::memcpy(fc, d + 12 + size_t(s) * 8, 8);
        if (size_t(fc[0]) + fc[1] > n) return false;
        secs.push_back({fc[0], fc[1], p.sections[s].material});
    }
    p.farIndices = std::move(idx);
    p.farSections = std::move(secs);
    return true;
}

int gltfUploadStep(Renderer& r, GltfPrepared& p, Model& out, const char* name) {
    for (size_t k = 0; k < p.materials.size(); ++k) {   // (a picture not made yet: that one, and no more this time)
        const auto im = p.images.find(p.imageOf[k]);
        if (im == p.images.end() || p.textures.count(im->first)) continue;
        p.textures[im->first] = r.createTexture(im->second.w, im->second.h, im->second.rgba.data(), true);
        return 0;
    }
    std::vector<GLuint> made;   // (the model's own, or freed if it fails)
    for (const auto& t : p.textures) made.push_back(t.second);
    for (size_t k = 0; k < p.materials.size(); ++k)
        if (const auto t = p.textures.find(p.imageOf[k]); t != p.textures.end()) p.materials[k].diffuse = t->second;
    if (!r.createModel(out, p.vertices.data(), p.vertexCount, p.skinned, p.indices.data(), (uint32_t)p.indices.size(), p.sections, p.materials, name)) {
        for (GLuint t : made) glDeleteTextures(1, &t);
        LOGE("gltf %s: upload", name);
        return -1;
    }
    out.ownTextures = made;
    if (!p.farIndices.empty()) r.addFar(out, p.farIndices, p.farSections);
    return 1;
}

bool gltfToModel(Renderer& r, const uint8_t* glb, size_t size, Model& out, const char* name, std::string* err, GltfRig* rig) {
    GltfPrepared p;
    if (!gltfPrepare(glb, size, p, name, err, rig)) return false;
    int up = 0;
    while (up == 0) up = gltfUploadStep(r, p, out, name);
    if (up > 0) return true;
    if (rig) rig->count = 0;
    if (err) *err = "upload";
    return false;
}

int gltfPartOfName(const std::string& name) {
    // (by its words: "b_button_y" is Y, the headset's joints all begin "b_"; "b_button_pressed_value" is B, a single
    // letter counting where it isn't that first "b" or where "button" is a word of the name; never a root, e.g.
    // "b_controller". The Touch Plus's: left_oculus_controller_world, b_button_x, b_button_y, b_button_oculus,
    // b_trigger_front, b_trigger_grip, b_thumbstick)
    std::vector<std::string> w;
    std::string cur;
    for (char ch : name) {
        const char c = (char)std::tolower((unsigned char)ch);
        if (std::isalnum((unsigned char)c)) cur += c;
        else if (!cur.empty()) { w.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) w.push_back(cur);
    auto has = [&](const char* s) { return std::find(w.begin(), w.end(), std::string(s)) != w.end(); };
    std::string lower = name;
    for (char& ch : lower) ch = (char)std::tolower((unsigned char)ch);
    auto within = [&](const char* s) { return lower.find(s) != std::string::npos; };
    if (within("grip") || within("squeeze")) return GltfRig::PART_GRIP;   // (as the rig's roles: "b_trigger_grip" a grip)
    if (within("trigger")) return GltfRig::PART_TRIGGER;
    if (within("stick")) return GltfRig::PART_STICK;
    const bool button = has("button");   // ("left_oculus_controller_world": the root, not the system button)
    if (button && has("menu")) return GltfRig::PART_MENU;
    if (button && (has("oculus") || has("system") || has("home"))) return GltfRig::PART_SYSTEM;
    for (int k = (int)w.size() - 1; k >= 0; --k) {   // (the last single letter: "b_button_y" is Y)
        if (w[k].size() != 1) continue;
        if (k == 0 && !button) break;   // ("b_controller": the headset's "b_", not a button)
        switch (w[k][0]) {
        case 'a': return GltfRig::PART_A;
        case 'b': return GltfRig::PART_B;
        case 'x': return GltfRig::PART_X;
        case 'y': return GltfRig::PART_Y;
        default: break;
        }
    }
    return GltfRig::PART_NONE;
}

bool gltfPartBones(const GltfRig& rig, float trigger, float squeeze, int part, float grow, Mat4 bones[9], Vec3* centre) {
    if (part == GltfRig::PART_NONE || rig.count == 0) return false;
    int first = -1;
    for (int s = 1; s < 9 && first < 0; ++s)
        if (rig.part[s] == part && rig.hasCentre[s]) first = s;
    if (first < 0) return false;
    gltfRigBones(rig, trigger, squeeze, bones);
    // (about a point c: scaled k there, the rest of the model shrunk to a ten-thousandth, its triangles under a pixel and
    // its normals still a direction)
    auto about = [](const Vec3& c, float k) {
        Mat4 m = Mat4::identity();
        m.m[0] = m.m[5] = m.m[10] = k;
        m.m[12] = c.x * (1.f - k); m.m[13] = c.y * (1.f - k); m.m[14] = c.z * (1.f - k);
        return m;
    };
    const Mat4 placed = bones[first];
    const Mat4 gone = placed * about(rig.centre[first], 1e-4f);
    for (int s = 0; s < 9; ++s) {
        const bool mine = s >= 1 && rig.part[s] == part && rig.hasCentre[s];
        bones[s] = mine ? bones[s] * about(rig.centre[s], grow) : gone;
    }
    if (centre) {
        const Vec3& c = rig.centre[first];
        const float* m = placed.m;
        *centre = {m[0] * c.x + m[4] * c.y + m[8] * c.z + m[12], m[1] * c.x + m[5] * c.y + m[9] * c.z + m[13],
                   m[2] * c.x + m[6] * c.y + m[10] * c.z + m[14]};
    }
    return true;
}

void gltfRigBones(const GltfRig& rig, float trigger, float squeeze, Mat4 bones[9]) {
    for (int k = 0; k < 9; ++k) bones[k] = Mat4::identity();
    for (int k = 0; k < rig.count; ++k) {
        const GltfRig::Joint& j = rig.joint[k];
        if (j.slot < 1 || j.slot > 8) continue;
        const float v = std::min(1.f, std::max(0.f, j.role == 1 ? trigger : squeeze));
        const Vec3 t = j.restT + (j.pressT - j.restT) * v;
        const Quat q = nlerp(j.restQ, j.pressQ, v);
        const float tt[3] = {t.x, t.y, t.z}, qq[4] = {q.x, q.y, q.z, q.w}, ss[3] = {j.scale.x, j.scale.y, j.scale.z};
        const M4 L = trsMatrix(tt, qq, ss);
        M4 A, B;
        std::memcpy(A.m, j.A.m, sizeof A.m);
        std::memcpy(B.m, j.B.m, sizeof B.m);
        const M4 D = mul(mul(A, L), B);
        std::memcpy(bones[j.slot].m, D.m, sizeof D.m);
    }
}
