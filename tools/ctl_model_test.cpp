// app/src/pc/ctl_model_ext.cpp against a made-up SteamVR (no headset, no runtime): a controller that is listed long
// before it is ready, one swapped for another kind and back, and a call that never returns. Never shipped.
//   ctl_model_test LEFT.glb RIGHT.glb   (two saved by ctl_model_probe)
#include <atomic>
#include <cstdarg>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>
#include "pc/ctl_model_ext.h"
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "third_party/stb_image.h"

void logWrite(int, const char* f, ...) { va_list a; va_start(a, f); printf("      "); vprintf(f, a); printf("\n"); va_end(a); }
static std::vector<uint8_t> g_glb[3];          // left, right, and one that is no controller we know
static std::atomic<int> g_asks{0}, g_readyAt{0}, g_left{0};   // (left: which glb the left hand holds)
static std::atomic<bool> g_hang{false}, g_hung{false};

static XRAPI_ATTR XrResult XRAPI_CALL ids(XrSession, const XrInteractionRenderModelIdsEnumerateInfoEXT*, uint32_t cap, uint32_t* n, XrRenderModelIdEXT* o) {
    *n = 2;
    if (cap) { o[0] = 10 + g_left; o[1] = 11; if (g_left) o[0] = 12; ++g_asks; }
    return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL create(XrSession, const XrRenderModelCreateInfoEXT* c, XrRenderModelEXT* m) {
    if (g_hang) { g_hung = true; std::this_thread::sleep_for(std::chrono::hours(1)); }
    *m = (XrRenderModelEXT)(uintptr_t)c->renderModelId;
    return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL hand(XrRenderModelEXT m, const XrInteractionRenderModelTopLevelUserPathGetInfoEXT* i, XrPath* p) {
    *p = g_asks < g_readyAt ? XR_NULL_PATH : i->topLevelUserPaths[(uintptr_t)m == 11];
    return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL destroy(XrRenderModelEXT) { return XR_SUCCESS; }
static XRAPI_ATTR XrResult XRAPI_CALL props(XrRenderModelEXT m, const XrRenderModelPropertiesGetInfoEXT*, XrRenderModelPropertiesEXT* p) {
    p->cacheId.data[0] = (uint8_t)((uintptr_t)m - 10);
    return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL asset(XrSession, const XrRenderModelAssetCreateInfoEXT* c, XrRenderModelAssetEXT* a) {
    *a = (XrRenderModelAssetEXT)(uintptr_t)(c->cacheId.data[0] + 1);
    return XR_SUCCESS;
}
static XRAPI_ATTR XrResult XRAPI_CALL unasset(XrRenderModelAssetEXT) { return XR_SUCCESS; }
static XRAPI_ATTR XrResult XRAPI_CALL data(XrRenderModelAssetEXT a, const XrRenderModelAssetDataGetInfoEXT*, XrRenderModelAssetDataEXT* d) {
    const auto& g = g_glb[(uintptr_t)a - 1];
    d->bufferCountOutput = (uint32_t)g.size();
    if (d->bufferCapacityInput >= g.size()) std::memcpy(d->buffer, g.data(), g.size());
    return XR_SUCCESS;
}
extern "C" XRAPI_ATTR XrResult XRAPI_CALL xrStringToPath(XrInstance, const char* s, XrPath* p) { *p = std::strstr(s, "left") ? 1 : 2; return XR_SUCCESS; }
extern "C" XRAPI_ATTR XrResult XRAPI_CALL xrGetInstanceProcAddr(XrInstance, const char* n, PFN_xrVoidFunction* f) {
#define F(name, fn) if (!std::strcmp(n, name)) { *f = (PFN_xrVoidFunction)fn; return XR_SUCCESS; }
    F("xrEnumerateInteractionRenderModelIdsEXT", ids) F("xrGetRenderModelPoseTopLevelUserPathEXT", hand) F("xrCreateRenderModelEXT", create)
    F("xrDestroyRenderModelEXT", destroy) F("xrGetRenderModelPropertiesEXT", props) F("xrCreateRenderModelAssetEXT", asset)
    F("xrDestroyRenderModelAssetEXT", unasset) F("xrGetRenderModelAssetDataEXT", data)
    *f = nullptr;
    return XR_ERROR_FUNCTION_UNSUPPORTED;
}

static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static bool wait(int h, double s, double* took = nullptr) {
    std::vector<uint8_t> g;
    for (const double t = now(); now() - t < s; std::this_thread::sleep_for(std::chrono::milliseconds(11)))
        if (ctlext::take(h, g)) { if (took) *took = now() - t; return g.size() > 1000; }
    return false;
}
static int bad = 0;
static void say(const char* what, bool ok, double s = 0) { printf("%s  %s (%.1f s)\n", ok ? "ok  " : "FAIL", what, s); fflush(stdout); bad += !ok; }

// the picture in a glb as the game's frame loop unpacks it, and how long that takes
static std::vector<uint8_t> picture(const std::vector<uint8_t>& g, double& ms) {
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    for (size_t k = 0; k + 8 < g.size(); ++k)
        if (!std::memcmp(&g[k], sig, 8)) {
            int w = 0, h = 0, ch = 0;
            const double t = now();
            stbi_uc* p = stbi_load_from_memory(&g[k], (int)(g.size() - k), &w, &h, &ch, 4);
            ms = 1000 * (now() - t);
            std::vector<uint8_t> o(p, p + (p ? (size_t)w * h * 4 : 0));
            stbi_image_free(p);
            return o;
        }
    return {};
}

int main(int c, char** v) {
    if (c < 3) return 2;
    for (int k = 0; k < 2; ++k) {
        FILE* f = fopen(v[1 + k], "rb");
        if (!f) return 2;
        uint8_t b[65536];
        for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) g_glb[k].insert(g_glb[k].end(), b, b + n);
        fclose(f);
    }
    g_glb[2] = g_glb[1];   // (the right one's in the left hand: refused by its shape)
    double s = 0;
    for (int k = 0; k < 2; ++k) {
        std::vector<uint8_t> g = g_glb[k];
        double was = 0, is = 0;
        const auto a = picture(g, was);
        const double t = now();
        const bool known = ctlext::asTouchPlus(g, k);
        const double off = 1000 * (now() - t);
        const auto b = picture(g, is);
        printf("      its picture on the frame loop: %.0f ms, was %.0f (%.0f ms off it)\n", is, was, off);
        say("the same picture, to the byte", known && !a.empty() && a == b);
    }
    g_readyAt = 8;
    ctlext::begin((XrInstance)1, (XrSession)1);
    bool ok = wait(0, 30, &s);
    say("a controller listed 7 times before it is ready still comes, left", ok && s > 10, s);
    say("...and right", wait(1, 5, &s), s);
    g_left = 2; ctlext::again(0);
    say("another kind in the left hand: nothing handed on", !wait(0, 5));
    g_left = 0; ctlext::again(0);
    say("the Touch Plus back in it comes again", wait(0, 6, &s), s);
    say("...and the right hand's is not sent twice", !wait(1, 1));
    double t = now();
    ctlext::end();
    say("ends at once while idle", now() - t < 0.5, now() - t);
    g_hang = true;
    ctlext::begin((XrInstance)1, (XrSession)2);
    for (int k = 0; k < 300 && !g_hung; ++k) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    t = now();
    ctlext::end();
    say("SteamVR hung inside a call: the game goes on closing after 3 s", g_hung && now() - t > 2.5 && now() - t < 4, now() - t);
    printf("%d failed\n", bad);
    return bad != 0;   // (the hung thread is still there as the program ends)
}
