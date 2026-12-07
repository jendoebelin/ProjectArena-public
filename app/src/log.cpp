#include "log.h"
#include <cstdarg>
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <string>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define mkdir(d, m) _mkdir(d)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

static FILE* g_file = nullptr;
static std::mutex g_mu;
static std::string g_early;   // lines from before the file is open (start-up: OpenXR, passthrough, depth), written once it is

void logOpenFile(const char* dir) {
    if (!dir || g_file) return;
    mkdir(dir, 0770);
    std::string p = std::string(dir) + "/projectarena_log.txt", old = p + ".1";
    struct stat st{};
    // (on Windows rename() fails onto a file that exists, so the PC log never rotated and grew past 400 MB; it now
    // replaces the old .1 in one step, which keeps the .1 if the log can't be moved, held open by a second copy of
    // the game or a viewer: the code review, 2026-12-06. On Android rename() replaces it)
    if (stat(p.c_str(), &st) == 0 && st.st_size > 4 * 1024 * 1024) {
#ifdef _WIN32
        MoveFileExA(p.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING);
#else
        rename(p.c_str(), old.c_str());
#endif
    }
    std::lock_guard<std::mutex> lk(g_mu);
    g_file = fopen(p.c_str(), "a");
    if (g_file) {
        fprintf(g_file, "---- session start ----\n%s", g_early.c_str());
        fflush(g_file);
    }
    g_early.clear();
}

// a line written as the game crashes: never waits for the log's lock (the crash may be inside logWrite, holding it),
// so the line is lost then rather than the game hanging instead of closing
void logCrashLine(const char* text) {
    if (!g_mu.try_lock()) return;
    if (g_file) {
        fprintf(g_file, "--:--:-- E %s\n", text);
        fflush(g_file);
    }
    g_mu.unlock();
}

void logWrite(int prio, const char* fmt, ...) {
    char buf[2048];   // (THE LIVE HAND's LIVEHAND line, 26 joints, is ~1.7 KB: at 1024 it was cut after 16, 2026-12-02)
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    const char tag = prio >= ANDROID_LOG_ERROR ? 'E' : prio == ANDROID_LOG_WARN ? 'W' : 'I';
#ifdef __ANDROID__
    __android_log_write(prio, LOG_TAG, buf);
#else
    if (!std::getenv("PROJECTARENA_QUIET")) std::printf("%c %s\n", tag, buf);
#endif
    std::lock_guard<std::mutex> lk(g_mu);
    time_t now = time(nullptr);
    tm t{};
#ifdef _WIN32
    localtime_s(&t, &now);
#else
    localtime_r(&now, &t);
#endif
    char line[2048 + 16];
    snprintf(line, sizeof line, "%02d:%02d:%02d %c %s\n", t.tm_hour, t.tm_min, t.tm_sec, tag, buf);
    if (!g_file) {
        if (g_early.size() < 64 * 1024) g_early += line;
        return;
    }
    fputs(line, g_file);
    fflush(g_file);
}
