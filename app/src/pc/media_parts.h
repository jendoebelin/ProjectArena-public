// WINDOWS' MEDIA PARTS (Media Foundation: the clips' video files, the selfie camera). Windows N, sold mostly in Europe, comes
// without them, and the game did not start there at all: they were needed from the first moment. Since 2026-12-28 they are
// loaded when first used (tools/build_pc.bat's /DELAYLOAD), so ask here before the first MF call: without them it would crash
#pragma once
#include <windows.h>

inline bool mediaParts() {
    static const bool here = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32) &&
                             LoadLibraryExW(L"mf.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32) &&
                             LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return here;
}
