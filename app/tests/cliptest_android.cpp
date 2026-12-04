// CLIPS on the headset, without the game (a developer's tool: no headset worn, run over the cable): the encoder of
// clip_android.cpp makes a 3 s clip of moving test pictures, 1920 x 1080 and 1080 x 1920, then MediaExtractor reads
// each back (its track, size and frames). CLIP SOUND: the wide one with a sound (a tone, a click each half second) through
// the headset's AAC encoder, read back as a second track (its length). Build and run: python -I tools/run_cliptest_android.py
#include <fcntl.h>
#include <unistd.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaFormat.h>
#include "../src/clip.h"

// (one encoder for every clip, as the game's: its clip job keeps one and makes each clip with it in turn)
static bool make(clip::Encoder& e, const char* path, int w, int h, int frames, bool sound) {
    const int fd = open(path, O_CREAT | O_TRUNC | O_RDWR, 0644);
    if (fd < 0) { std::printf("cliptest: can't open %s\n", path); return false; }
    if (!e.open(fd, w, h, clip::kFps, 12000000, sound)) { std::printf("cliptest: open failed: %s\n", e.error().c_str()); close(fd); return false; }
    std::printf("cliptest: %dx%d: %s\n", w, h, e.info().c_str());
    if (sound) {   // (a 440 Hz tone, quiet, and a click each half second: the clip's length)
        std::vector<int16_t> pcm((size_t)frames * 48000 / clip::kFps * 2);
        for (size_t i = 0; i < pcm.size() / 2; ++i) {
            const float v = 0.1f * std::sin(6.2831853f * 440.f * i / 48000.f) + ((i % 24000) < 240 ? 0.6f : 0.f);
            pcm[i * 2] = pcm[i * 2 + 1] = (int16_t)(v * 32767);
        }
        if (!e.sound(pcm)) { std::printf("cliptest: sound failed: %s\n", e.soundError().c_str()); close(fd); return false; }
    }
    std::vector<uint8_t> px((size_t)w * h * 4);
    for (int k = 0; k < frames; ++k) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                uint8_t* p = &px[((size_t)y * w + x) * 4];
                const bool box = std::abs(x - (w / 4 + k * 8) % w) < 80 && std::abs(y - h / 2) < 80;   // (a white square moving)
                p[0] = box ? 255 : (uint8_t)(x * 255 / w);
                p[1] = box ? 255 : (uint8_t)(y * 255 / h);
                p[2] = box ? 255 : (uint8_t)(k * 4);
                p[3] = 255;
            }
        if (!e.frame(px.data(), (int64_t)k * 1000000 / clip::kFps)) { std::printf("cliptest: frame %d failed: %s\n", k, e.error().c_str()); break; }
    }
    const bool ok = e.close();
    close(fd);
    std::printf("cliptest: %s %dx%d, %d frames: %s%s\n", path, w, h, frames, ok ? "made" : "FAILED ", ok ? "" : e.error().c_str());
    return ok;
}

static bool check(const char* path, int w, int h, int frames, bool sound) {
    const int fd = open(path, O_RDONLY);
    if (fd < 0) return false;
    const off_t size = lseek(fd, 0, SEEK_END);
    AMediaExtractor* x = AMediaExtractor_new();
    bool ok = AMediaExtractor_setDataSourceFd(x, fd, 0, size) == AMEDIA_OK && AMediaExtractor_getTrackCount(x) == (sound ? 2u : 1u);
    int32_t tw = 0, th = 0;
    const char* mime = "";
    size_t vt = 0;   // (the pictures' track; the sound's the other)
    for (size_t t = 0; ok && t < AMediaExtractor_getTrackCount(x); ++t) {
        AMediaFormat* f = AMediaExtractor_getTrackFormat(x, t);
        const char* m = "";
        AMediaFormat_getString(f, AMEDIAFORMAT_KEY_MIME, &m);
        if (!std::strncmp(m, "video/", 6)) vt = t;
        else {   // CLIP SOUND: AAC, 48 kHz stereo, as long as the pictures
            int32_t rate = 0, ch = 0;
            int64_t dur = 0;
            AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_SAMPLE_RATE, &rate);
            AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &ch);
            AMediaFormat_getInt64(f, AMEDIAFORMAT_KEY_DURATION, &dur);
            std::printf("cliptest: %s: sound %s, %d Hz, %d channels, %.2f s\n", path, m, rate, ch, dur / 1e6);
            ok = !std::strcmp(m, "audio/mp4a-latm") && rate == 48000 && ch == 2 && std::fabs(dur / 1e6 - frames / (double)clip::kFps) < 0.1;
        }
        AMediaFormat_delete(f);
    }
    if (ok) {
        AMediaFormat* f = AMediaExtractor_getTrackFormat(x, vt);
        AMediaFormat_getString(f, AMEDIAFORMAT_KEY_MIME, &mime);
        AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_WIDTH, &tw);
        AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_HEIGHT, &th);
        std::printf("cliptest: %s: %s %dx%d, %.2f MB\n", path, mime, tw, th, size / 1e6);
        AMediaExtractor_selectTrack(x, vt);
        int n = 0;
        do { if (AMediaExtractor_getSampleTime(x) >= 0) ++n; } while (AMediaExtractor_advance(x));
        std::printf("cliptest: %d frames read back\n", n);
        ok = tw == w && th == h && n == frames;
        AMediaFormat_delete(f);
    }
    AMediaExtractor_delete(x);
    close(fd);
    return ok;
}

int main() {
    bool ok = true;
    clip::Encoder e;
    ok &= make(e, "/data/local/tmp/cliptest_wide.mp4", 1920, 1080, 90, true) && check("/data/local/tmp/cliptest_wide.mp4", 1920, 1080, 90, true);
    ok &= make(e, "/data/local/tmp/cliptest_tall.mp4", 1080, 1920, 90, false) && check("/data/local/tmp/cliptest_tall.mp4", 1080, 1920, 90, false);
    // (a third, with its sound again, by the same encoder: the second clip of a session had been made without one,
    // review 2026-12-03)
    ok &= make(e, "/data/local/tmp/cliptest_again.mp4", 1920, 1080, 90, true) && check("/data/local/tmp/cliptest_again.mp4", 1920, 1080, 90, true);
    std::printf("cliptest: %s\n", ok ? "PASSED" : "FAILED");
    return ok ? 0 : 1;
}
