// A look at the controller models SteamVR hands out (XR_EXT_render_model, XR_EXT_interaction_render_model): each hand's
// glb to a folder, where its origin is in the grip and aim poses, its moving nodes and how far they move, and how long
// each call takes. A program of its own: no picture in the headset (XR_MND_headless), nothing of the game's.
//   ctl_model_probe.exe FOLDER [seconds]      (built by tools\ctl_model_probe.bat)
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#define XR_USE_PLATFORM_WIN32
#include <unknwn.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include "log.h"

#include "pc/ctl_model_ext.h"

bool xrLoaderInit();
static std::vector<uint8_t> fileOf(const std::string& f) {
    std::vector<uint8_t> b;
    if (FILE* i = fopen(f.c_str(), "rb")) { uint8_t t[65536]; for (size_t n; (n = fread(t, 1, sizeof t, i)) > 0;) b.insert(b.end(), t, t + n); fclose(i); }
    return b;
}
// --check LEFT.glb RIGHT.glb [other.glb ...]: the game's own reading of them (pc/ctl_model_ext.cpp): each known in its own
// hand only, the others never, and a broken file refused, never read past its end
static int check(int n, char** f) {
    int wrong = 0;
    for (int k = 0; k < n; ++k)
        for (int h = 0; h < 2; ++h) {
            std::vector<uint8_t> g = fileOf(f[k]);
            const bool want = k == h, got = !g.empty() && ctlext::asTouchPlus(g, h);
            if (g.empty() || want != got) { ++wrong; printf("WRONG: %s as %s: %s\n", f[k], h ? "right" : "left", g.empty() ? "no file" : got ? "taken" : "refused"); }
            std::vector<uint8_t> again = g;
            if (got && ctlext::asTouchPlus(again, h)) { ++wrong; printf("WRONG: its own output taken again\n"); }
        }
    const std::vector<uint8_t> good = fileOf(f[0]);
    uint32_t seed = 12345, js = 0; int taken = 0, tries = 0;
    memcpy(&js, &good[12], 4);
    auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
    for (; tries < 1500; ++tries) {
        std::vector<uint8_t> g(good.begin(), good.begin() + 20 + js + (tries % 3 ? 200000 : rnd() % 400000));
        if (tries % 3 == 0) g.resize(rnd() % g.size());
        else for (int c = 0, m = 1 + rnd() % 6; c < m; ++c) g[12 + rnd() % (js + 16)] = tries % 3 == 1 ? (uint8_t)rnd() : (uint8_t)("0123456789-[]{},:"[rnd() % 17]);
        taken += ctlext::asTouchPlus(g, 0);
    }
    printf("%d broken files read, %d taken; %d wrong\n", tries, taken, wrong);
    return wrong ? 1 : 0;
}
static FILE* g_out = nullptr;
void logWrite(int, const char* fmt, ...) {
    char b[2048];
    va_list v; va_start(v, fmt); vsnprintf(b, sizeof b, fmt, v); va_end(v);
    printf("%s\n", b); fflush(stdout);
    if (g_out) { fprintf(g_out, "%s\n", b); fflush(g_out); }
}
static double ms() { LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f); return 1000.0 * c.QuadPart / f.QuadPart; }
static std::string g_dir;
static XrInstance I; static XrSession S;
static XrPath P(const char* s) { XrPath p = 0; xrStringToPath(I, s, &p); return p; }
static bool bad(XrResult r, const char* what) { if (XR_FAILED(r)) LOGE("%s: %d", what, (int)r); return XR_FAILED(r); }
#define FN(n) static PFN_##n n##_
FN(xrEnumerateInteractionRenderModelIdsEXT); FN(xrGetRenderModelPoseTopLevelUserPathEXT); FN(xrCreateRenderModelEXT);
FN(xrGetRenderModelPropertiesEXT); FN(xrCreateRenderModelSpaceEXT); FN(xrCreateRenderModelAssetEXT); FN(xrDestroyRenderModelAssetEXT);
FN(xrGetRenderModelAssetDataEXT); FN(xrGetRenderModelAssetPropertiesEXT); FN(xrGetRenderModelStateEXT);
FN(xrConvertWin32PerformanceCounterToTimeKHR);

struct Got { XrRenderModelIdEXT id = 0; XrRenderModelEXT model = XR_NULL_HANDLE; XrSpace space = XR_NULL_HANDLE; int hand = -1;
             std::vector<std::string> names; std::vector<XrRenderModelNodeStateEXT> first, last; std::vector<float> turn, move; int placed = 0; };

static void take(XrRenderModelIdEXT id, std::vector<Got>& got) {
    Got g; g.id = id;
    XrRenderModelCreateInfoEXT ci{XR_TYPE_RENDER_MODEL_CREATE_INFO_EXT}; ci.renderModelId = id;
    double t = ms();
    if (bad(xrCreateRenderModelEXT_(S, &ci, &g.model), "create model")) return;
    XrPath hands[2] = {P("/user/hand/left"), P("/user/hand/right")}, top = 0;
    XrInteractionRenderModelTopLevelUserPathGetInfoEXT ti{XR_TYPE_INTERACTION_RENDER_MODEL_TOP_LEVEL_USER_PATH_GET_INFO_EXT};
    ti.topLevelUserPathCount = 2; ti.topLevelUserPaths = hands;
    bad(xrGetRenderModelPoseTopLevelUserPathEXT_(g.model, &ti, &top), "hand");
    g.hand = top == hands[0] ? 0 : top == hands[1] ? 1 : -1;
    XrRenderModelPropertiesGetInfoEXT pi{XR_TYPE_RENDER_MODEL_PROPERTIES_GET_INFO_EXT};
    XrRenderModelPropertiesEXT pr{XR_TYPE_RENDER_MODEL_PROPERTIES_EXT};
    if (bad(xrGetRenderModelPropertiesEXT_(g.model, &pi, &pr), "properties")) return;
    XrRenderModelSpaceCreateInfoEXT si{XR_TYPE_RENDER_MODEL_SPACE_CREATE_INFO_EXT}; si.renderModel = g.model;
    bad(xrCreateRenderModelSpaceEXT_(S, &si, &g.space), "model space");
    LOGI("model %llu: hand %d, %u moving nodes, made in %.1f ms", (unsigned long long)id, g.hand, pr.animatableNodeCount, ms() - t);
    XrRenderModelAssetCreateInfoEXT ai{XR_TYPE_RENDER_MODEL_ASSET_CREATE_INFO_EXT}; ai.cacheId = pr.cacheId;
    XrRenderModelAssetEXT asset = XR_NULL_HANDLE;
    t = ms();
    if (!bad(xrCreateRenderModelAssetEXT_(S, &ai, &asset), "asset")) {
        LOGI("  asset made in %.1f ms", ms() - t);
        XrRenderModelAssetDataGetInfoEXT di{XR_TYPE_RENDER_MODEL_ASSET_DATA_GET_INFO_EXT};
        XrRenderModelAssetDataEXT d{XR_TYPE_RENDER_MODEL_ASSET_DATA_EXT};
        t = ms();
        if (!bad(xrGetRenderModelAssetDataEXT_(asset, &di, &d), "data size")) {
            std::vector<uint8_t> b(d.bufferCountOutput);
            d.bufferCapacityInput = (uint32_t)b.size(); d.buffer = b.data();
            if (!b.empty() && !bad(xrGetRenderModelAssetDataEXT_(asset, &di, &d), "data")) {
                const std::string f = g_dir + "\\ext_" + (g.hand == 0 ? "left" : g.hand == 1 ? "right" : "none") + "_" + std::to_string(id) + ".glb";
                if (FILE* o = fopen(f.c_str(), "wb")) { fwrite(b.data(), 1, b.size(), o); fclose(o); }
                LOGI("  %zu bytes in %.1f ms: %s", b.size(), ms() - t, f.c_str());
            }
        }
        XrRenderModelAssetPropertiesGetInfoEXT qi{XR_TYPE_RENDER_MODEL_ASSET_PROPERTIES_GET_INFO_EXT};
        XrRenderModelAssetPropertiesEXT q{XR_TYPE_RENDER_MODEL_ASSET_PROPERTIES_EXT};
        std::vector<XrRenderModelAssetNodePropertiesEXT> np(pr.animatableNodeCount);
        q.nodePropertyCount = (uint32_t)np.size(); q.nodeProperties = np.data();
        if (!bad(xrGetRenderModelAssetPropertiesEXT_(asset, &qi, &q), "node names"))
            for (auto& n : np) { g.names.push_back(n.uniqueName); LOGI("  node %s", n.uniqueName); }
        xrDestroyRenderModelAssetEXT_(asset);
    }
    g.names.resize(pr.animatableNodeCount); g.turn.assign(pr.animatableNodeCount, 0.f); g.move = g.turn;
    got.push_back(g);
}

int main(int argc, char** argv) {
    if (argc > 3 && !strcmp(argv[1], "--check")) return check(argc - 2, argv + 2);
    if (argc < 2) { printf("ctl_model_probe FOLDER [seconds]\n"); return 2; }
    g_dir = argv[1];
    const double secs = argc > 2 ? atof(argv[2]) : 60;
    g_out = fopen((g_dir + "\\probe.txt").c_str(), "w");
    if (!xrLoaderInit()) return 1;
    const char* ext[] = {"XR_MND_headless", "XR_EXT_uuid", "XR_EXT_render_model", "XR_EXT_interaction_render_model", "XR_KHR_win32_convert_performance_counter_time"};
    XrInstanceCreateInfo ic{XR_TYPE_INSTANCE_CREATE_INFO};
    strcpy(ic.applicationInfo.applicationName, "Controller model check"); ic.applicationInfo.applicationVersion = 1;
    ic.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 34);
    ic.enabledExtensionCount = 5; ic.enabledExtensionNames = ext;
    if (bad(xrCreateInstance(&ic, &I), "instance")) return 1;
#define GET(n) if (XR_FAILED(xrGetInstanceProcAddr(I, #n, (PFN_xrVoidFunction*)&n##_)) || !n##_) { LOGE("no " #n); return 1; }
    GET(xrEnumerateInteractionRenderModelIdsEXT) GET(xrGetRenderModelPoseTopLevelUserPathEXT) GET(xrCreateRenderModelEXT)
    GET(xrGetRenderModelPropertiesEXT) GET(xrCreateRenderModelSpaceEXT) GET(xrCreateRenderModelAssetEXT) GET(xrDestroyRenderModelAssetEXT)
    GET(xrGetRenderModelAssetDataEXT) GET(xrGetRenderModelAssetPropertiesEXT) GET(xrGetRenderModelStateEXT)
    GET(xrConvertWin32PerformanceCounterToTimeKHR)
    XrSystemGetInfo sg{XR_TYPE_SYSTEM_GET_INFO}; sg.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    XrSystemId sys = 0;
    if (bad(xrGetSystem(I, &sg, &sys), "headset (is it connected?)")) { xrDestroyInstance(I); return 3; }
    XrSystemProperties sp{XR_TYPE_SYSTEM_PROPERTIES}; xrGetSystemProperties(I, sys, &sp); LOGI("headset: %s", sp.systemName);
    XrActionSetCreateInfo as{XR_TYPE_ACTION_SET_CREATE_INFO}; strcpy(as.actionSetName, "look"); strcpy(as.localizedActionSetName, "Look");
    XrActionSet set; if (bad(xrCreateActionSet(I, &as, &set), "action set")) return 1;
    const XrPath hands[2] = {P("/user/hand/left"), P("/user/hand/right")};
    auto action = [&](const char* n, XrActionType t) { XrActionCreateInfo c{XR_TYPE_ACTION_CREATE_INFO}; strcpy(c.actionName, n); strcpy(c.localizedActionName, n);
        c.actionType = t; c.countSubactionPaths = 2; c.subactionPaths = hands; XrAction a = XR_NULL_HANDLE; bad(xrCreateAction(set, &c, &a), n); return a; };
    XrAction grip = action("grip", XR_ACTION_TYPE_POSE_INPUT), aim = action("aim", XR_ACTION_TYPE_POSE_INPUT),
             trig = action("trigger", XR_ACTION_TYPE_FLOAT_INPUT), sq = action("squeeze", XR_ACTION_TYPE_FLOAT_INPUT);
    std::vector<XrActionSuggestedBinding> b;
    for (const char* h : {"/user/hand/left", "/user/hand/right"}) { std::string s = h;
        b.push_back({grip, P((s + "/input/grip/pose").c_str())}); b.push_back({aim, P((s + "/input/aim/pose").c_str())});
        b.push_back({trig, P((s + "/input/trigger/value").c_str())}); b.push_back({sq, P((s + "/input/squeeze/value").c_str())}); }
    XrInteractionProfileSuggestedBinding sb{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    sb.interactionProfile = P("/interaction_profiles/oculus/touch_controller"); sb.suggestedBindings = b.data(); sb.countSuggestedBindings = (uint32_t)b.size();
    bad(xrSuggestInteractionProfileBindings(I, &sb), "bindings");
    XrSessionCreateInfo sc{XR_TYPE_SESSION_CREATE_INFO}; sc.systemId = sys;
    if (bad(xrCreateSession(I, &sc, &S), "session")) { xrDestroyInstance(I); return 1; }
    XrSessionActionSetsAttachInfo at{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO}; at.countActionSets = 1; at.actionSets = &set; bad(xrAttachSessionActionSets(S, &at), "attach");
    XrSpace gs[2], ms_[2];
    for (int h = 0; h < 2; ++h) { XrActionSpaceCreateInfo c{XR_TYPE_ACTION_SPACE_CREATE_INFO}; c.subactionPath = hands[h]; c.poseInActionSpace.orientation.w = 1;
        c.action = grip; bad(xrCreateActionSpace(S, &c, &gs[h]), "grip space"); c.action = aim; bad(xrCreateActionSpace(S, &c, &ms_[h]), "aim space"); }
    bool run = false; std::vector<Got> got; float most[2][2] = {}; const double from = ms(); double nextAsk = 0, nextPair = 0; uint32_t lastN = 99; int state = 0;
    while (ms() - from < secs * 1000) {
        XrEventDataBuffer ev{XR_TYPE_EVENT_DATA_BUFFER};
        while (xrPollEvent(I, &ev) == XR_SUCCESS) {
            if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) { state = ((XrEventDataSessionStateChanged*)&ev)->state; LOGI("session state %d", state);
                if (state == XR_SESSION_STATE_READY) { XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO}; bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO; run = !bad(xrBeginSession(S, &bi), "begin"); }
                if (state == XR_SESSION_STATE_STOPPING) { xrEndSession(S); run = false; }
                if (state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING) goto done; }
            else if (ev.type == XR_TYPE_EVENT_DATA_INTERACTION_RENDER_MODELS_CHANGED_EXT) { LOGI("the models changed"); nextAsk = 0; }
            ev = {XR_TYPE_EVENT_DATA_BUFFER};
        }
        if (!run) { Sleep(20); continue; }
        if (argc > 3 && !strcmp(argv[3], "game")) {   // (as the game asks for them: the thread, then the end)
            static double begun = ms(), slowest = 0; static int have = 0;
            XrActiveActionSet ga{set, XR_NULL_PATH}; XrActionsSyncInfo gy{XR_TYPE_ACTIONS_SYNC_INFO}; gy.countActiveActionSets = 1; gy.activeActionSets = &ga; xrSyncActions(S, &gy);   // (as the game does each frame)
            const double t0 = ms();
            ctlext::begin(I, S);
            std::vector<uint8_t> glb;
            for (int h = 0; h < 2; ++h) if (ctlext::take(h, glb)) { ++have; LOGI("taken: %s, %zu bytes, %.1f s in", h ? "right" : "left", glb.size(), (ms() - begun) / 1000); }
            slowest = std::max(slowest, ms() - t0);
            if (have >= 2 || ms() - begun > 1000 * secs - 1500) { const double e = ms(); ctlext::end(); LOGI("the slowest look %.2f ms, the end %.1f ms", slowest, ms() - e); xrDestroySession(S); xrDestroyInstance(I); return have == 2 ? 0 : 4; }
            Sleep(11);
            continue;
        }
        XrActiveActionSet aa{set, XR_NULL_PATH}; XrActionsSyncInfo sy{XR_TYPE_ACTIONS_SYNC_INFO}; sy.countActiveActionSets = 1; sy.activeActionSets = &aa;
        const XrResult synced = xrSyncActions(S, &sy);
        if (ms() >= nextAsk) { nextAsk = ms() + 1000;
            XrInteractionRenderModelIdsEnumerateInfoEXT ei{XR_TYPE_INTERACTION_RENDER_MODEL_IDS_ENUMERATE_INFO_EXT}; uint32_t n = 0;
            XrResult r = xrEnumerateInteractionRenderModelIdsEXT_(S, &ei, 0, &n, nullptr);
            std::vector<XrRenderModelIdEXT> ids(n); if (XR_SUCCEEDED(r) && n) r = xrEnumerateInteractionRenderModelIdsEXT_(S, &ei, n, &n, ids.data());
            if (n != lastN || XR_FAILED(r)) LOGI("%u models (%d), actions %d", n, (int)r, (int)synced); lastN = n;
            for (auto id : ids) { bool have = false; for (auto& g : got) have |= g.id == id; if (!have) take(id, got); } }
        LARGE_INTEGER pc; QueryPerformanceCounter(&pc); XrTime now = 0; xrConvertWin32PerformanceCounterToTimeKHR_(I, &pc, &now);
        for (int h = 0; h < 2; ++h) for (int k = 0; k < 2; ++k) { XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO}; gi.action = k ? sq : trig; gi.subactionPath = hands[h];
            XrActionStateFloat f{XR_TYPE_ACTION_STATE_FLOAT}; if (XR_SUCCEEDED(xrGetActionStateFloat(S, &gi, &f)) && f.isActive && f.currentState > most[h][k]) most[h][k] = f.currentState; }
        if (ms() >= nextPair) {   // (the two controllers held together: is the drawn pair touching too?)
            nextPair = ms() + 200;
            XrSpaceLocation l{XR_TYPE_SPACE_LOCATION};
            if (XR_SUCCEEDED(xrLocateSpace(gs[1], gs[0], now, &l)) && (l.locationFlags & 15) == 15)
                LOGI("pair %.1f: q %.5f %.5f %.5f %.5f  p %.5f %.5f %.5f", (ms() - from) / 1000, l.pose.orientation.x, l.pose.orientation.y,
                     l.pose.orientation.z, l.pose.orientation.w, l.pose.position.x, l.pose.position.y, l.pose.position.z);
        }
        for (auto& g : got) {
            if (g.hand >= 0 && g.space && g.placed < 3) for (int k = 0; k < 2; ++k) { XrSpaceLocation l{XR_TYPE_SPACE_LOCATION};
                const XrResult r = xrLocateSpace(g.space, k ? ms_[g.hand] : gs[g.hand], now, &l); const XrPosef& p = l.pose;
                if (XR_SUCCEEDED(r) && (l.locationFlags & 3) == 3) { LOGI("hand %d: model in %s: q %.5f %.5f %.5f %.5f  p %.5f %.5f %.5f", g.hand, k ? "aim" : "grip",
                    p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w, p.position.x, p.position.y, p.position.z); if (k) ++g.placed; } }
            std::vector<XrRenderModelNodeStateEXT> ns(g.names.size()); if (ns.empty()) continue;
            XrRenderModelStateGetInfoEXT gi{XR_TYPE_RENDER_MODEL_STATE_GET_INFO_EXT}; gi.displayTime = now;
            XrRenderModelStateEXT st{XR_TYPE_RENDER_MODEL_STATE_EXT}; st.nodeStateCount = (uint32_t)ns.size(); st.nodeStates = ns.data();
            if (XR_FAILED(xrGetRenderModelStateEXT_(g.model, &gi, &st))) continue;
            if (g.first.empty()) g.first = ns;
            for (size_t i = 0; i < ns.size(); ++i) { const auto &x = ns[i].nodePose, &y = g.first[i].nodePose;
                const float d = std::fabs(x.orientation.x * y.orientation.x + x.orientation.y * y.orientation.y + x.orientation.z * y.orientation.z + x.orientation.w * y.orientation.w);
                const float dx = x.position.x - y.position.x, dy = x.position.y - y.position.y, dz = x.position.z - y.position.z;
                g.turn[i] = std::max(g.turn[i], 2.f * std::acos(std::min(1.f, d)) * 57.2958f); g.move[i] = std::max(g.move[i], std::sqrt(dx * dx + dy * dy + dz * dz) * 1000.f); } }
        Sleep(11);
    }
done:
    for (auto& g : got) { LOGI("hand %d at the end:", g.hand);
        for (size_t i = 0; i < g.first.size(); ++i) { const auto& p = g.first[i].nodePose; LOGI("  %-28s %s  moved %.1f degrees %.1f mm  at %.4f %.4f %.4f  q %.4f %.4f %.4f %.4f", g.names[i].c_str(),
            g.first[i].isVisible ? "seen" : "hidden", g.turn[i], g.move[i], p.position.x, p.position.y, p.position.z, p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w); } }
    LOGI("pressed most: left trigger %.2f grip %.2f, right trigger %.2f grip %.2f", most[0][0], most[0][1], most[1][0], most[1][1]);
    int n = 0; for (auto& g : got) n += g.hand >= 0;
    xrDestroyInstance(I);
    LOGI("done: %d of 2 hands", n);
    return n == 2 ? 0 : 4;
}
