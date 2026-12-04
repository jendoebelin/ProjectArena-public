// CLIPS on the PC, without the game (a developer's tool): clip_win.cpp's encoder makes a 3 s clip of test pictures with
// a sound (a quiet tone, a click each half second), to read back with tools/mp4_frames.exe (CLIP.mp4 OUT.wav: its sound,
// the clicks' times; CLIP SOUND's timing against the pictures). Build and run: python -I tools/run_cliptest_win.py
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "../src/clip.h"

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: cliptest_win OUT.mp4\n"); return 2; }
    const int w = 640, h = 360, frames = 90;
    clip::Encoder e;
    if (!e.open(argv[1], w, h, clip::kFps, 4000000, true)) { std::printf("cliptest: open failed: %s\n", e.error().c_str()); return 1; }
    std::printf("cliptest: %s\n", e.info().c_str());
    std::vector<int16_t> pcm((size_t)frames * 48000 / clip::kFps * 2);
    for (size_t i = 0; i < pcm.size() / 2; ++i) {
        const float v = 0.1f * std::sin(6.2831853f * 440.f * i / 48000.f) + ((i % 24000) < 240 ? 0.6f : 0.f);
        pcm[i * 2] = pcm[i * 2 + 1] = (int16_t)(v * 32767);
    }
    if (!e.sound(pcm)) { std::printf("cliptest: sound failed: %s\n", e.soundError().c_str()); return 1; }
    std::vector<uint8_t> px((size_t)w * h * 4);
    for (int k = 0; k < frames; ++k) {
        for (size_t i = 0; i < px.size(); i += 4) { px[i] = (uint8_t)(k * 2); px[i + 1] = 80; px[i + 2] = 160; px[i + 3] = 255; }
        if (!e.frame(px.data(), (int64_t)k * 1000000 / clip::kFps)) { std::printf("cliptest: frame %d failed: %s\n", k, e.error().c_str()); return 1; }
    }
    const bool ok = e.close();
    std::printf("cliptest: %s %s\n", argv[1], ok ? "made" : e.error().c_str());
    // (a second clip by the same encoder, as the game makes them, with its sound; one clip's failure had failed every
    // clip after it, review 2026-12-03)
    const std::string again = std::string(argv[1]) + ".again.mp4";
    bool ok2 = e.open(again, w, h, clip::kFps, 4000000, true) && e.sound(pcm);
    for (int k = 0; ok2 && k < 30; ++k) ok2 = e.frame(px.data(), (int64_t)k * 1000000 / clip::kFps);
    ok2 = e.close() && ok2;
    std::remove(again.c_str());
    std::printf("cliptest: a second clip by the same encoder, with its sound: %s\n", ok2 ? "made" : e.error().c_str());
    return ok && ok2 ? 0 : 1;
}
