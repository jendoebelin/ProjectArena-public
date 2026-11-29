// A PRACTICE MATCH, to listen to (2026-11-28; the owner, of a practice match against a bot: "the woosh takes up so much
// audio space in my immersion" and "the shield sound is also loudly pronounced compared to other sounds"): about 30 s
// against a bot as the headset's log had that match (the bot throwing at 15 m/s every three seconds or so, most of them
// at your strike zone, just behind you; you throwing back at 11 m/s), with two of your shield blocks in it, every sound
// at the level the game plays it at your ears (Audio::onEvent: sound_levels.h's eventLevel) and pan, the balls
// coming at you (BALL IN FLIGHT, flight_sound.h, set 72 times a second), the arena ambience at 0.18 and the volume at
// 80% (SETTINGS' 8). Prints how loud the ball sound gets on its own and how much of the match it's heard in.
// Usage: mix_demo OUT.wav AUDIO_DIR MUSIC_DIR [ball sound style (flight_sound.h; the game's)] [shield break level]
//        [level of a strike on you] [shield block level] [your throws' level]   (the levels: each sound by distance
//        (eventGain) times these, as the game had them before 0.3.27's levels; left out: as the game has them now)
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "../src/flight_sound.h"
#include "../src/sound_levels.h"

struct Clip { std::vector<float> s; int ch = 1; };

static bool loadWav(const std::string& path, Clip& c) {   // 16-bit PCM at 48 kHz (the game's own sounds)
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::vector<char> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (d.size() < 44 || std::memcmp(d.data(), "RIFF", 4) || std::memcmp(d.data() + 8, "WAVE", 4)) return false;
    size_t p = 12;
    int bits = 0, rate = 0;
    while (p + 8 <= d.size()) {
        uint32_t sz;
        std::memcpy(&sz, d.data() + p + 4, 4);
        if (!std::memcmp(d.data() + p, "fmt ", 4)) {
            uint16_t ch, bps;
            uint32_t sr;
            std::memcpy(&ch, d.data() + p + 10, 2); std::memcpy(&sr, d.data() + p + 12, 4); std::memcpy(&bps, d.data() + p + 22, 2);
            c.ch = ch; rate = (int)sr; bits = bps;
        } else if (!std::memcmp(d.data() + p, "data", 4)) {
            if (bits != 16 || rate != 48000 || c.ch < 1 || c.ch > 2) return false;
            const size_t n = std::min<size_t>(sz, d.size() - p - 8) / 2;
            c.s.resize(n);
            for (size_t i = 0; i < n; ++i) { int16_t v; std::memcpy(&v, d.data() + p + 8 + 2 * i, 2); c.s[i] = v / 32768.f; }
            return true;
        }
        p += 8 + sz + (sz & 1);
    }
    return false;
}

static std::map<std::string, std::string> readEvents(const std::string& dir) {   // events.txt: "<Event> <clip>"
    std::map<std::string, std::string> m;
    std::ifstream f(dir + "/events.txt");
    for (std::string line; std::getline(f, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t sp = line.find(' ');
        if (line.empty() || line[0] == '#' || sp == std::string::npos) continue;
        m[line.substr(0, sp)] = dir + "/" + line.substr(sp + 1) + ".wav";
    }
    return m;
}

struct Ev { float t; std::string key; Vec3 pos; float trim; };
struct Fly { float t0, t1; Vec3 from, to; };

int main(int argc0, char** argv0) {
    // --shelf DB (2026-11-28, the owner's recording of another game: its sounds deep, most of them under 250 Hz; ours
    // bright, around 2-2.5 kHz): the game's sounds turned DB down above about 2 kHz (a high shelf), to hear them warmer
    float shelfDb = 0.f;
    bool shelfGiven = false;
    std::vector<char*> av;
    for (int i = 0; i < argc0; ++i) {
        if (!std::strcmp(argv0[i], "--shelf") && i + 1 < argc0) { shelfDb = (float)std::atof(argv0[++i]); shelfGiven = true; continue; }
        av.push_back(argv0[i]);
    }
    const int argc = (int)av.size();
    char** argv = av.data();
    if (!shelfGiven && argc <= 5) shelfDb = kWarmDb;   // (no levels given: as the game has it, WARMER too)
    if (argc < 4) {
        std::fprintf(stderr, "usage: mix_demo OUT.wav AUDIO_DIR MUSIC_DIR [style] [shield break] [strike on you] [shield block] [your throws] [--shelf DB]\n");
        return 2;
    }
    const int style = argc > 4 ? std::atoi(argv[4]) : kFlightStyle;
    const bool asNow = argc <= 5;   // (no levels given: the game's, eventLevel)
    const float breakLevel = argc > 5 ? (float)std::atof(argv[5]) : 1.f, strikeLevel = argc > 6 ? (float)std::atof(argv[6]) : 1.f;
    const float blockLevel = argc > 7 ? (float)std::atof(argv[7]) : 1.f, throwLevel = argc > 8 ? (float)std::atof(argv[8]) : 1.f;
    std::map<std::string, std::string> ev = readEvents(argv[2]);
    for (const auto& kv : readEvents(argv[3])) ev[kv.first] = kv.second;   // (the licensed sounds over the open set's)

    // the match: you at your spot facing the bot (+X), the bot 13 m away
    const Vec3 head{-6.5f, 1.6f, 0.f}, right{0.f, 0.f, 1.f};
    const Vec3 myHand{-6.7f, 1.4f, 0.15f}, botHand{6.4f, 1.1f, 0.1f};
    enum Out { STRIKE, CATCH, SHIELD, HIT };
    const Out seq[] = {STRIKE, CATCH, STRIKE, SHIELD, STRIKE, HIT, CATCH, STRIKE, SHIELD, STRIKE};
    std::vector<Ev> evs;
    std::vector<Fly> flies;
    evs.push_back({0.f, "RoundStart", {0, 0, 0}, 1.f});
    if (asNow)   // (each player's new ball, rising from the floor at their spot; renders 1-9 as they were sent, without)
        for (float x : {-6.48f, 6.48f}) {
            evs.push_back({0.05f, "SpawnRise", {x, 0.15f, 0.f}, 1.f});
            evs.push_back({0.75f, "Spawn", {x, 1.15f, 0.f}, 1.f});
        }
    float T = 1.2f;
    int k = 0;
    for (Out o : seq) {
        evs.push_back({T - 0.5f, "Grab", {-6.5f, 1.15f, 0.f}, 1.f});
        evs.push_back({T, "ThrowFast", myHand, throwLevel});             // (11 m/s: ThrowFast)
        if (k % 2 == 0) {                                                 // your ball at the bot: a strike, far away
            evs.push_back({T + 1.25f, "Strike", {7.6f, 1.2f, 0.3f}, 1.f});
            evs.push_back({T + 2.4f, "Returned", {9.3f, 1.2f, 0.4f}, 1.f});
        } else
            evs.push_back({T + 1.2f, "Caught", {6.0f, 1.1f, 0.1f}, 1.f});
        const float tb = T + 0.6f;
        evs.push_back({tb, "ThrowFull", botHand, 1.f});                   // (the bot's: 15 m/s)
        const float side = (k % 3 == 0) ? -0.7f : 0.7f;
        const Vec3 to = o == STRIKE ? Vec3{-7.6f, 1.15f, side} : o == CATCH ? Vec3{-6.25f, 1.3f, -0.35f}
                      : o == SHIELD ? Vec3{-6.15f, 1.35f, 0.35f} : Vec3{-6.55f, 1.1f, 0.f};
        const float arr = tb + length(to - botHand) / 15.f;
        flies.push_back({tb, arr, botHand, to});
        if (o == STRIKE) {
            evs.push_back({arr, "Strike", to, strikeLevel});
            evs.push_back({arr + 1.3f, "Returned", {-9.3f, 1.2f, 0.8f}, 1.f});
        } else if (o == CATCH) evs.push_back({arr, "Caught", to, 1.f});
        else if (o == SHIELD) {
            evs.push_back({arr, "ShieldBlock", to, blockLevel});
            evs.push_back({arr, "ShieldBreak", to, breakLevel});
            evs.push_back({arr + 0.1f, "Recharge", {-6.5f, 1.15f, 0.f}, 1.f});
        } else evs.push_back({arr, "HitPlayerSelf", to, 1.f});
        T += 3.0f;
        ++k;
    }
    const float total = T + 1.5f;
    const int rate = 48000, frames = int(total * rate), perFrame = rate / 72;
    std::vector<float> mix(frames * 2, 0.f), ball(frames * 2, 0.f);

    std::map<std::string, Clip> clips;
    auto clip = [&](const std::string& key) -> const Clip* {
        auto it = ev.find(key);
        if (it == ev.end()) return nullptr;
        const bool warm = asNow && isSpawnSound(key);   // (your new ball's: deeper and softer, as the game plays it)
        Clip& c = clips[it->second + (warm ? "#warm" : "")];
        if (c.s.empty()) {
            if (!loadWav(it->second, c)) { std::fprintf(stderr, "can't read %s\n", it->second.c_str()); return nullptr; }
            if (warm) warmClip(c.s, c.ch);
        }
        return &c;
    };
    auto add = [&](const Clip& c, int at, float gl, float gr, bool loop) {
        const int n = int(c.s.size() / c.ch);
        for (int f = at, i = 0; f < frames; ++f, ++i) {
            if (i >= n) { if (!loop) break; i = 0; }
            const float l = c.s[i * c.ch], r = c.s[i * c.ch + (c.ch - 1)];
            mix[2 * f] += l * gl;
            mix[2 * f + 1] += r * gr;
        }
    };
    if (const Clip* a = clip("Ambience")) add(*a, 0, 0.18f * 0.7071f, 0.18f * 0.7071f, true);
    for (const Ev& e : evs) {
        const Clip* c = clip(e.key);
        if (!c) continue;
        const bool flat = e.pos.x == 0 && e.pos.y == 0 && e.pos.z == 0;
        const float m = length(e.pos - head);
        const float g = flat ? 1.f : asNow ? eventLevel(e.key, m, false) : eventGain(m) * e.trim;
        const float pan = flat ? 0.f : clampf(dot(e.pos - head, right) * 0.4f, -0.8f, 0.8f);
        add(*c, int(e.t * rate), g * std::sqrt(0.5f * (1 - pan)), g * std::sqrt(0.5f * (1 + pan)), false);
    }
    {   // BALL IN FLIGHT: the bot's balls, one voice (they don't overlap here)
        FlightSynth syn;
        syn.style = style;
        for (int f0 = 0; f0 < frames; f0 += perFrame) {
            const float t = f0 / float(rate);
            syn.want = FlightParams{};
            for (const Fly& fl : flies)
                if (t >= fl.t0 && t < fl.t1) {
                    const Vec3 vel = (fl.to - fl.from) * (1.f / (fl.t1 - fl.t0));
                    syn.want = flightParams(fl.from + vel * (t - fl.t0), vel, head, right);
                }
            const int n = std::min(perFrame, frames - f0);
            syn.render(ball.data() + 2 * f0, n, 1.f);
        }
    }
    // how loud the ball sound is (its loudest 50 ms, before the volume) and how much of the match it's heard in
    // (the share of 50 ms stretches it's above -45 dB, about where the arena ambience sits under it)
    float loud = 0;
    int heard = 0, blocks = 0;
    for (int f0 = 0; f0 + 2400 <= frames; f0 += 2400, ++blocks) {
        double acc = 0;
        for (int i = 2 * f0; i < 2 * (f0 + 2400); ++i) acc += ball[i] * ball[i];
        const float rms = (float)std::sqrt(acc / 4800);
        loud = std::max(loud, rms);
        heard += rms > 0.0056f;
    }
    float warn = 0;   // (how long before each ball reaches you it's heard, on average: what the sound is for)
    for (const Fly& fl : flies)
        for (int f0 = int(fl.t0 * rate); f0 + 2400 <= int(fl.t1 * rate); f0 += 240) {
            double acc = 0;
            for (int i = 2 * f0; i < 2 * (f0 + 2400); ++i) acc += ball[i] * ball[i];
            if (std::sqrt(acc / 4800) > 0.0056f) { warn += fl.t1 - (f0 + 1200) / float(rate); break; }
        }
    std::printf("ball sound %d: loudest 50 ms %.1f dB, heard in %.0f%% of the match, from %.2f s before a ball reaches you\n", style,
                20 * std::log10(std::max(loud, 1e-6f)), 100.f * heard / std::max(1, blocks), warn / flies.size());
    std::vector<int16_t> pcm(frames * 2);
    if (shelfDb != 0.f) {   // WARMER: the game's high shelf (sound_levels.h) on all of it, as the mixer has it
        for (int i = 0; i < frames * 2; ++i) { mix[i] += ball[i]; ball[i] = 0.f; }
        HighShelf sh;
        sh.set(kWarmHz, shelfDb, float(rate));
        sh.run(mix.data(), frames);
    }
    for (int i = 0; i < frames * 2; ++i) pcm[i] = (int16_t)std::lround(clampf((mix[i] + ball[i]) * 0.8f, -1.f, 1.f) * 32767.f);
    FILE* f = std::fopen(argv[1], "wb");
    if (!f) return 1;
    const uint32_t bytes = (uint32_t)pcm.size() * 2;
    auto u32 = [&](uint32_t x) { std::fwrite(&x, 4, 1, f); };
    auto u16 = [&](uint16_t x) { std::fwrite(&x, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(rate); u32(rate * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    std::fwrite(pcm.data(), 2, pcm.size(), f);
    std::fclose(f);
    std::printf("wrote %s (%.1f s)\n", argv[1], total);
    return 0;
}
