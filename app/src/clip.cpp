// CLIPS: the watched moments a clip is made of (clip.h). The encoders: clip_android.cpp, clip_win.cpp.
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "clip.h"
#include "sound_levels.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#ifdef _WIN32
#include <io.h>
#else
#include <dirent.h>
#endif

namespace clip {

namespace {
// a stretch between two pictures that was watched playing: the replay moved on, a little (paused: it didn't; a seek or a
// restart: it jumped, a cut, no time of its own)
bool playing(const Seen& a, const Seen& b) {
    const float d = b.replayT - a.replayT;
    return d > 1e-4f && d < 1.f && b.wall > a.wall;
}
}  // namespace

void Timeline::add(const Seen& s) {
    if (!seen_.empty() && s.wall <= seen_.back().wall) return;   // (once a picture)
    seen_.push_back(s);
    if (seen_.size() % 30 != 0) return;
    // (trimmed to a little over kMaxSeconds of watching: from the newest back, the first picture beyond it)
    float t = 0;
    for (size_t i = seen_.size() - 1; i > 0; --i) {
        if (playing(seen_[i - 1], seen_[i])) t += (float)(seen_[i].wall - seen_[i - 1].wall);
        if (t > kMaxSeconds + 2.f) { seen_.erase(seen_.begin(), seen_.begin() + (long)(i - 1)); break; }
    }
}

float Timeline::watched() const {
    float t = 0;
    for (size_t i = 1; i < seen_.size(); ++i)
        if (playing(seen_[i - 1], seen_[i])) t += (float)(seen_[i].wall - seen_[i - 1].wall);
    return t;
}

bool Timeline::frames(float seconds, std::vector<Seen>& out) const {
    out.clear();
    const float total = watched();
    if (total < 0.5f) return false;
    const float step = 1.f / kFps;
    float t = 0, next = std::max(0.f, total - std::min(seconds, kMaxSeconds));
    for (size_t i = 1; i < seen_.size(); ++i) {
        const Seen &a = seen_[i - 1], &b = seen_[i];
        if (!playing(a, b)) continue;
        const float d = (float)(b.wall - a.wall);
        while (next <= t + d + 1e-6f) {
            const float f = std::min(1.f, std::max(0.f, (next - t) / d));
            Seen x;
            x.wall = next;
            x.replayT = a.replayT + (b.replayT - a.replayT) * f;
            x.eye = {nlerp(a.eye.q, b.eye.q, f), lerp(a.eye.p, b.eye.p, f)};
            out.push_back(x);
            next += step;
        }
        t += d;
    }
    return out.size() > 1;
}

// ---- CLIP SOUND
bool playingOn(const Seen& a, const Seen& b) {
    const float d = b.replayT - a.replayT;
    return d > 1e-5f && d < 0.25f;   // (a frame apart: at most 1/30 s of the replay, slower in SLOW MOTION)
}

std::vector<Heard> heard(const std::vector<Seen>& frames, const std::vector<float>& times) {
    std::vector<Heard> out;
    for (size_t i = 1; i < frames.size(); ++i) {
        const Seen &a = frames[i - 1], &b = frames[i];
        if (!playingOn(a, b)) continue;
        const float d = b.replayT - a.replayT;
        // (the events in (a, b]: heard where they fall between the two frames)
        for (size_t e = (size_t)(std::upper_bound(times.begin(), times.end(), a.replayT) - times.begin()); e < times.size() && times[e] <= b.replayT; ++e)
            out.push_back({e, ((double)(i - 1) + (times[e] - a.replayT) / d) / kFps});
    }
    return out;
}

void mixSound(const SoundPlan& plan, std::vector<int16_t>& out, float* peakOut) {
    const size_t n = plan.seconds > 0 ? (size_t)std::llround(plan.seconds * 48000.0) : 0;
    std::vector<float> mix(n * 2, 0.f);
    for (const SoundHit& h : plan.hits) {   // (as the game's mixer plays a sound: Audio::play's gains)
        if (h.sound < 0 || h.sound >= (int)plan.sounds.size()) continue;
        const SoundData& s = plan.sounds[(size_t)h.sound];
        const int ch = s.channels == 2 ? 2 : 1;
        const size_t len = s.samples.size() / (size_t)ch;
        if (!len || h.gain <= 0.f) continue;
        const float pan = std::max(-1.f, std::min(1.f, h.pan));
        const float gl = h.gain * std::sqrt(0.5f * (1.f - pan)), gr = h.gain * std::sqrt(0.5f * (1.f + pan));
        size_t k = 0;
        for (size_t f = (size_t)std::llround(std::max(0.0, h.at) * 48000.0); f < n; ++f, ++k) {
            if (k >= len) { if (!h.loop) break; k = 0; }
            const float l = s.samples[k * ch], r = s.samples[k * ch + ch - 1];
            mix[f * 2] += l * gl;
            mix[f * 2 + 1] += r * gr;
        }
    }
    {   // BALL IN FLIGHT: each ball's synth set once a frame of the clip, as the game sets it once a frame
        FlightSynth fs[SoundPlan::kFlights];
        const size_t per = 48000 / kFps;
        for (size_t fr = 0; fr * per < n; ++fr) {
            for (int k = 0; k < SoundPlan::kFlights; ++k) {
                const size_t at = fr * SoundPlan::kFlights + (size_t)k;
                fs[k].want = at < plan.flight.size() ? plan.flight[at] : FlightParams{};
            }
            const int cnt = (int)std::min(per, n - fr * per);
            for (FlightSynth& f : fs) f.render(&mix[fr * per * 2], cnt, 1.f);
        }
    }
    HighShelf warm;   // WARMER, as the game's sounds
    warm.set(kWarmHz, kWarmDb);
    for (size_t f = 0; f < n; f += 4096) warm.run(&mix[f * 2], (int)std::min<size_t>(4096, n - f));
    float peak = 0;
    for (float& v : mix) { v *= plan.gain; peak = std::max(peak, std::fabs(v)); }
    if (peakOut) *peakOut = peak;
    const float k = peak > kSoundPeak ? kSoundPeak / peak : 1.f;
    out.resize(n * 2);
    for (size_t i = 0; i < n * 2; ++i) out[i] = (int16_t)std::lrint(std::max(-1.f, std::min(1.f, mix[i] * k)) * 32767.f);
}

namespace {
template <typename T> void put(std::FILE* f, T v) { std::fwrite(&v, sizeof v, 1, f); }
struct In {
    std::FILE* f;
    bool ok = true;
    template <typename T> T get() { T v{}; ok = ok && std::fread(&v, sizeof v, 1, f) == 1; return v; }
};
}  // namespace

bool savePath(const std::string& path, const ClipInfo& info, const std::vector<Seen>& frames) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fwrite("PACLIP", 1, 6, f);
    put<uint16_t>(f, 1);
    put<int64_t>(f, info.savedAt);
    put<float>(f, info.seconds);
    put<uint8_t>(f, info.tall ? 1 : 0);
    put<int64_t>(f, info.bytes);
    put<uint16_t>(f, (uint16_t)std::min<size_t>(info.media.size(), 4000));
    std::fwrite(info.media.data(), 1, std::min<size_t>(info.media.size(), 4000), f);
    put<uint32_t>(f, (uint32_t)frames.size());
    for (const Seen& s : frames) {
        put<float>(f, s.replayT);
        put<float>(f, s.eye.p.x); put<float>(f, s.eye.p.y); put<float>(f, s.eye.p.z);
        put<float>(f, s.eye.q.x); put<float>(f, s.eye.q.y); put<float>(f, s.eye.q.z); put<float>(f, s.eye.q.w);
    }
    bool ok = std::fflush(f) == 0 && std::ferror(f) == 0;   // (its last bytes reach the file at the close)
    if (std::fclose(f) != 0) ok = false;
    if (!ok) std::remove(path.c_str());   // (a cut-short recipe never kept)
    return ok;
}

bool loadPath(const std::string& path, ClipInfo& info, std::vector<Seen>* frames) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    In r{f};
    char magic[6] = {};
    r.ok = std::fread(magic, 1, 6, f) == 6 && !std::memcmp(magic, "PACLIP", 6);
    const uint16_t ver = r.get<uint16_t>();
    info = ClipInfo{};
    info.savedAt = r.get<int64_t>();
    info.seconds = r.get<float>();
    info.tall = r.get<uint8_t>() != 0;
    info.bytes = r.get<int64_t>();
    const uint16_t n = r.get<uint16_t>();
    if (r.ok && n) {
        info.media.resize(n);
        r.ok = std::fread(&info.media[0], 1, n, f) == n;
    }
    bool ok = r.ok && ver >= 1;
    if (ok && frames) {
        const uint32_t count = r.get<uint32_t>();
        ok = r.ok && count < 100000u;
        frames->clear();
        for (uint32_t i = 0; ok && i < count; ++i) {
            Seen s;
            s.wall = i / (double)kFps;
            s.replayT = r.get<float>();
            s.eye.p.x = r.get<float>(); s.eye.p.y = r.get<float>(); s.eye.p.z = r.get<float>();
            s.eye.q.x = r.get<float>(); s.eye.q.y = r.get<float>(); s.eye.q.z = r.get<float>(); s.eye.q.w = r.get<float>();
            frames->push_back(s);
            ok = r.ok;
        }
    }
    std::fclose(f);
    return ok;
}

std::vector<std::string> listClips(const std::string& dir) {
    std::vector<std::string> names;
#ifdef _WIN32
    _finddata_t fd;
    intptr_t h = _findfirst((dir + "/*.path").c_str(), &fd);
    if (h != -1) {
        do names.push_back(fd.name); while (_findnext(h, &fd) == 0);
        _findclose(h);
    }
#else
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d)) {
            const size_t n = std::strlen(e->d_name);
            if (n > 5 && !std::strcmp(e->d_name + n - 5, ".path")) names.push_back(e->d_name);
        }
        closedir(d);
    }
#endif
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return a > b; });
    return names;
}

}  // namespace clip
