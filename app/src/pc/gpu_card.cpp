// THE VIDEO CARD the game is on: gpu_card.h
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <GL/gl.h>
#include <d3d11.h>
#include <dxgi.h>
#include <cstring>
#include <thread>
#include <vector>
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_D3D11
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include "gpu_card.h"
#include "../log.h"

// read by the drivers in the exe's export table (tools/check_release_binary.py looks for them there)
extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

namespace gpucard {

const char kExt[] = XR_KHR_D3D11_ENABLE_EXTENSION_NAME;

namespace {

uint64_t number(const LUID& l) { return (uint64_t)(uint32_t)l.HighPart << 32 | l.LowPart; }

std::vector<Card> windowsCards() {
    std::vector<Card> out;
    HMODULE dll = LoadLibraryExW(L"dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    typedef HRESULT(WINAPI * Create)(REFIID, void**);
    Create create = dll ? (Create)GetProcAddress(dll, "CreateDXGIFactory1") : nullptr;
    IDXGIFactory1* f = nullptr;
    if (!create || FAILED(create(__uuidof(IDXGIFactory1), (void**)&f)) || !f) return out;
    IDXGIAdapter1* ad = nullptr;
    for (UINT i = 0; i < 16 && f->EnumAdapters1(i, &ad) == S_OK && ad; ++i) {
        DXGI_ADAPTER_DESC1 d{};
        if (SUCCEEDED(ad->GetDesc1(&d))) {
            char name[400] = "";
            WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, name, (int)sizeof name - 1, nullptr, nullptr);
            Card k;
            k.id = number(d.AdapterLuid);
            k.model = (uint64_t)d.VendorId << 32 | d.DeviceId;
            k.name = name;
            k.software = (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
            out.push_back(k);
        }
        ad->Release();
        ad = nullptr;
    }
    f->Release();
    return out;
}

// the card OpenGL got (GL_EXT_memory_object_win32's DEVICE_LUID); 0 where the driver doesn't say
uint64_t gameCard() {
    typedef const GLubyte*(APIENTRY * GetStringi)(GLenum, GLuint);
    typedef void(APIENTRY * GetUnsignedBytev)(GLenum, GLubyte*);
    auto stringi = (GetStringi)wglGetProcAddress("glGetStringi");
    auto bytes = (GetUnsignedBytev)wglGetProcAddress("glGetUnsignedBytevEXT");
    if (!stringi || !bytes) return 0;
    GLint n = 0;
    glGetIntegerv(0x821D /* NUM_EXTENSIONS */, &n);
    bool has = false;
    for (GLint i = 0; i < n && !has; ++i) {
        const char* e = (const char*)stringi(GL_EXTENSIONS, (GLuint)i);
        has = e && (!std::strcmp(e, "GL_EXT_memory_object_win32") || !std::strcmp(e, "GL_EXT_semaphore_win32"));
    }
    if (!has) return 0;
    for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; ++i) {}   // (older errors; bounded: without a context it never ends)
    LUID id{};
    static_assert(sizeof id == 8, "GL_LUID_SIZE_EXT");
    bytes(0x9599 /* DEVICE_LUID_EXT */, (GLubyte*)&id);
    return glGetError() == GL_NO_ERROR ? number(id) : 0;
}

uint64_t headsetCard(XrInstance instance, XrSystemId system) {
    PFN_xrGetD3D11GraphicsRequirementsKHR get = nullptr;
    if (XR_FAILED(xrGetInstanceProcAddr(instance, "xrGetD3D11GraphicsRequirementsKHR", (PFN_xrVoidFunction*)&get)) || !get) return 0;
    XrGraphicsRequirementsD3D11KHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR};
    const XrResult r = get(instance, system, &req);
    if (XR_FAILED(r)) { LOGI("video card: the headset's software doesn't say which it wants (%d)", (int)r); return 0; }
    return number(req.adapterLuid);
}

}   // namespace

Cards look(XrInstance_T* instance, uint64_t system, bool asked) {
    Cards c;
    c.game.id = gameCard();
    c.headset.id = asked ? headsetCard(instance, system) : 0;
    const std::vector<Card> all = windowsCards();
    for (const Card& k : all) {
        LOGI("video cards here: %s (%llx)%s", k.name.c_str(), (unsigned long long)k.id, k.software ? ", software" : "");
        if (k.id == c.game.id) c.game = k;
        if (k.id == c.headset.id) c.headset = k;
    }
    if (c.game.name.empty())
        if (const char* r = (const char*)glGetString(GL_RENDERER)) c.game.name = r;
    c.match = compare(c.game, c.headset);
    const char* said = c.match == Match::Same ? "the same" : c.match == Match::Differ ? "DIFFERENT CARDS" : c.headset.id ? "not sure" : "not compared";
    char line[1100];
    snprintf(line, sizeof line, "video card: the game on %s (%llx), the headset on %s (%llx): %s", c.game.name.c_str(),
             (unsigned long long)c.game.id, c.headset.name.empty() ? "one not known" : c.headset.name.c_str(), (unsigned long long)c.headset.id, said);
    if (c.match == Match::Differ) LOGW("%s", line);
    else LOGI("%s", line);
    return c;
}

void tell(const Cards& c) {
    wchar_t path[1024] = L"ProjectArena.exe";
    GetModuleFileNameW(nullptr, path, 1023);
    char exe[3072] = "";
    WideCharToMultiByte(CP_UTF8, 0, path, -1, exe, (int)sizeof exe - 1, nullptr, nullptr);
    const std::string t = words(c, exe);
    std::wstring w(t.size() + 1, L'\0');
    w.resize((size_t)MultiByteToWideChar(CP_UTF8, 0, t.c_str(), (int)t.size(), &w[0], (int)w.size()));
    std::thread([w] {
        if (MessageBoxW(nullptr, w.c_str(), L"Project Arena", MB_YESNO | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST) == IDYES)
            ShellExecuteW(nullptr, L"open", L"ms-settings:display-advancedgraphics", nullptr, nullptr, SW_SHOWNORMAL);
    }).detach();
}

}   // namespace gpucard
