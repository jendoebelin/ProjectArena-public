// Exercise the game's Quest OpenXR session and swapchain code with a deterministic runtime.
// Uses the SDK headers; the test runs on the desktop without a headset, loader or GL context.
#include <openxr/openxr.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

static void check(bool condition, const char* message) {
    if (!condition) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

constexpr auto stereo = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
constexpr auto quad = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO_WITH_FOVEATED_INSET;
constexpr auto kSwapImageType = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR;
using GLuint = unsigned;
using GLenum = unsigned;
using GLint = int;
enum { GL_SRGB8_ALPHA8 = 0x8c43, GL_RENDERBUFFER = 0x8d41, GL_RENDERBUFFER_WIDTH = 0x8d42, GL_DEPTH_COMPONENT24 = 0x81a6 };

struct Swap {
    XrSwapchain handle{};
    int32_t w = 0, h = 0;
    std::vector<XrSwapchainImageBaseHeader> images;
    GLuint depth{}, fbo{}, capTex{}, capFbo{};
    struct { GLuint fbo{}, col{}, depth{}; GLenum fmt{}; } ms;
};
struct App {
    XrInstance instance{}; XrSystemId system{}; XrSession session{}; XrSpace appSpace{};
    XrViewConfigurationType viewType = stereo;
    bool quadViewsRequested = false, quadViewsAvailable = false, hasFoveation = true;
    int foveationSet = 3;
    std::vector<XrView> views;
    Swap swaps[4];
};

struct Runtime {
    std::vector<XrViewConfigurationType> offered{stereo, quad}, begins;
    XrViewConfigurationType configuring = stereo, located = stereo;
    uint32_t quadCount = 4, missingViews = 0;
    XrViewStateFlags valid = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT;
    int failQuadAllocation = -1, quadAllocations = 0;
    bool rejectQuadBegin = false;
    std::vector<bool> fixedFoveation;
    unsigned nextHandle = 1, liveSwapchains = 0, liveGl = 0;
    int depthWidth = 0;
} rt;

XrResult XRAPI_CALL xrEnumerateViewConfigurations(XrInstance, XrSystemId, uint32_t cap, uint32_t* count,
                                                  XrViewConfigurationType* configs) {
    *count = static_cast<uint32_t>(rt.offered.size());
    if (cap) { check(cap >= *count, "configuration capacity"); std::copy(rt.offered.begin(), rt.offered.end(), configs); }
    return XR_SUCCESS;
}
XrResult XRAPI_CALL xrEnumerateViewConfigurationViews(XrInstance, XrSystemId, XrViewConfigurationType type,
                                                      uint32_t cap, uint32_t* count, XrViewConfigurationView* cfg) {
    rt.configuring = type;
    *count = type == quad ? rt.quadCount : 2;
    if (cap) for (unsigned i = 0; i < *count; ++i) {
        cfg[i].recommendedImageRectWidth = 600 + 100 * i;
        cfg[i].recommendedImageRectHeight = 380 + 32 * i;
    }
    return XR_SUCCESS;
}
XrResult XRAPI_CALL xrEnumerateSwapchainFormats(XrSession, uint32_t cap, uint32_t* count, int64_t* formats) {
    *count = 1;
    if (cap) *formats = GL_SRGB8_ALPHA8;
    return XR_SUCCESS;
}
XrResult XRAPI_CALL xrCreateSwapchain(XrSession, const XrSwapchainCreateInfo* ci, XrSwapchain* handle) {
    if (rt.configuring == quad && rt.quadAllocations++ == rt.failQuadAllocation) return XR_ERROR_RUNTIME_FAILURE;
    rt.fixedFoveation.push_back(ci->next != nullptr);
    *handle = (XrSwapchain)(uintptr_t)rt.nextHandle++;
    ++rt.liveSwapchains;
    return XR_SUCCESS;
}
XrResult XRAPI_CALL xrDestroySwapchain(XrSwapchain) { --rt.liveSwapchains; return XR_SUCCESS; }
XrResult XRAPI_CALL xrEnumerateSwapchainImages(XrSwapchain, uint32_t, uint32_t* n, XrSwapchainImageBaseHeader*) {
    *n = 2; return XR_SUCCESS;
}
XrResult XRAPI_CALL xrBeginSession(XrSession, const XrSessionBeginInfo* bi) {
    rt.begins.push_back(bi->primaryViewConfigurationType);
    return rt.rejectQuadBegin && bi->primaryViewConfigurationType == quad ? XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED : XR_SUCCESS;
}
XrResult XRAPI_CALL xrLocateViews(XrSession, const XrViewLocateInfo* loc, XrViewState* state,
                                  uint32_t cap, uint32_t* count, XrView*) {
    rt.located = loc->viewConfigurationType;
    *count = cap - rt.missingViews;
    state->viewStateFlags = rt.valid;
    return XR_SUCCESS;
}

static void glGenRenderbuffers(int, GLuint* p) { *p = rt.nextHandle++; ++rt.liveGl; }
static void glGenFramebuffers(int n, GLuint* p) { glGenRenderbuffers(n, p); }
static void glDeleteRenderbuffers(int, const GLuint*) { --rt.liveGl; }
static void glDeleteFramebuffers(int n, const GLuint* p) { glDeleteRenderbuffers(n, p); }
static void glDeleteTextures(int n, const GLuint* p) { glDeleteRenderbuffers(n, p); }
static void glBindRenderbuffer(GLenum, GLuint) {}
static void glRenderbufferStorage(GLenum, GLenum, GLint w, GLint) { rt.depthWidth = w; }
static void glGetRenderbufferParameteriv(GLenum, GLenum, GLint* w) { *w = rt.depthWidth; }

#define LOGI(...) ((void)0)
#define LOGW(...) ((void)0)
#define LOGE(...) ((void)0)
#define XR_CHECK(expression) do { if (XR_FAILED(expression)) return false; } while (0)
// Only this include needs the same platform selection as the Quest build.
#define __ANDROID__ 1
#include "../src/headset_views.inc"
#undef __ANDROID__

static void finish(App& a) {
    destroyViewSwapchains(a);
    check(a.views.empty() && rt.liveSwapchains == 0 && rt.liveGl == 0, "all view resources released");
    rt = Runtime{};
}

int main() {
    App a;
    a.quadViewsAvailable = headsetOffersQuadViews(a.instance, a.system);
    check(a.quadViewsAvailable && beginViewSession(a), "stereo default on a quad capable runtime");
    check((rt.begins == std::vector<XrViewConfigurationType>{stereo}) && a.views.size() == 2, "two default views");
    check(rt.fixedFoveation == std::vector<bool>(2, true), "stereo keeps fixed foveation");
    a.quadViewsRequested = true;
    check(beginViewSession(a) && !quadViewsActive(a) && rt.liveSwapchains == 2, "pending change survives sleep without switching mode");
    finish(a);

    check(beginViewSession(a) && quadViewsActive(a) && a.views.size() == 4, "relaunch activates four views");
    check(rt.fixedFoveation == std::vector<bool>(4, false), "quad has no fixed foveation profile");
    for (int i = 0; i < 4; ++i)
        check(a.swaps[i].w == 600 + 100 * i && a.swaps[i].h == 380 + 32 * i, "each view uses its own recommended dimensions");
    check(locateProjectionViews(a, 42) && rt.located == quad, "locate uses active quad configuration");
    rt.missingViews = 1;
    check(!locateProjectionViews(a, 42), "incomplete view set rejected");
    rt.missingViews = 0;
    rt.valid = XR_VIEW_STATE_ORIENTATION_VALID_BIT;
    check(!locateProjectionViews(a, 42), "invalid position rejected");
    a.quadViewsRequested = false;
    check(beginViewSession(a) && quadViewsActive(a) && rt.quadAllocations == 4, "resuming quad reuses four swapchains");
    finish(a);

    a.quadViewsRequested = true;
    rt.offered = {stereo};
    a.quadViewsAvailable = headsetOffersQuadViews(a.instance, a.system);
    check(!a.quadViewsAvailable && beginViewSession(a) && !quadViewsActive(a), "unsupported headset stays in stereo");
    finish(a);

    enum Failure { WrongCount, ThirdSwapchain, BeginRefused };
    for (auto failure : {WrongCount, ThirdSwapchain, BeginRefused}) {
        a.quadViewsAvailable = true;
        if (failure == WrongCount) rt.quadCount = 3;
        if (failure == ThirdSwapchain) rt.failQuadAllocation = 2;
        if (failure == BeginRefused) rt.rejectQuadBegin = true;
        check(beginViewSession(a) && !quadViewsActive(a) && !a.quadViewsAvailable, "failed quad setup falls back to stereo");
        check(rt.begins.back() == stereo && a.views.size() == 2 && rt.liveSwapchains == 2 && rt.liveGl == 4,
              "only the two new stereo targets survive fallback");
        check(a.quadViewsRequested, "failed start leaves saved preference cancellable");
        finish(a);
    }
    std::puts("Headset view selection, allocation, tracking, resume and fallback passed.");
}
