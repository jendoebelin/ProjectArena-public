// RECORD MY MATCHES: see record.h for what is kept and the file's layout.
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS   // (fopen, strncpy: plain C, on every platform)
#endif
#include "ctl_kinds.h"
#include "record.h"
#include "avatar.h"
#include "net.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>
#ifdef _WIN32
#include <io.h>
#else
#include <dirent.h>
#endif

namespace rec {

namespace {
template <typename T> void put(std::FILE* f, T v) { std::fwrite(&v, sizeof v, 1, f); }
void putVec(std::FILE* f, const Vec3& v) { put(f, v.x); put(f, v.y); put(f, v.z); }
void putPose(std::FILE* f, const Pose& p) { putVec(f, p.p); put(f, p.q.x); put(f, p.q.y); put(f, p.q.z); put(f, p.q.w); }
}  // namespace

bool Recorder::begin(const std::string& path, const Game& g, const Meta& m) {
    close();
    fp_ = std::fopen(path.c_str(), "wb");
    if (!fp_) return false;
    path_ = path;
    local_ = m.local & 1;
    keepOpp_ = g.pl[1 - local_].isBot;   // (a person opponent's motion is never kept)
    seconds_ = 0;
    std::fwrite("PAREC1", 1, 6, fp_);
    put<uint8_t>(fp_, (uint8_t)local_);
    put<uint8_t>(fp_, keepOpp_ ? 1 : 0);
    const int lv = g.pl[1 - local_].botLevel >= 0 ? g.pl[1 - local_].botLevel : g.tun.botLevel;
    put<uint8_t>(fp_, (uint8_t)lv);
    put<uint8_t>(fp_, g.tun.botAdapt ? 1 : 0);
    put<float>(fp_, g.tun.botMatch);
    put<uint8_t>(fp_, g.tun.advanced ? 1 : 0);
    put<uint8_t>(fp_, g.tun.shields ? 1 : 0);
    put<int8_t>(fp_, (int8_t)g.tun.knuckleMode);
    put<uint8_t>(fp_, (uint8_t)std::max(0, std::min(255, m.lesson)));
    put<float>(fp_, g.tun.basicMatchTime);
    put<float>(fp_, g.tun.advancedRoundTime);
    char ver[16] = {};
    std::strncpy(ver, m.version ? m.version : "", sizeof ver - 1);
    std::fwrite(ver, 1, sizeof ver, fp_);
    return true;
}

void Recorder::frame(const Game& g, float dt) {
    if (!fp_) return;
    put<uint8_t>(fp_, 'F');
    put<float>(fp_, g.now);
    put<float>(fp_, dt);
    put<uint8_t>(fp_, (uint8_t)g.match);
    put<uint8_t>(fp_, (uint8_t)std::min(255, std::max(0, g.pl[0].score)));
    put<uint8_t>(fp_, (uint8_t)std::min(255, std::max(0, g.pl[1].score)));
    for (int p = 0; p < 2; ++p) {
        const bool keep = p == local_ || keepOpp_;
        put<uint8_t>(fp_, keep ? 1 : 0);
        if (!keep) continue;
        const PlayerInput& in = g.pl[p].in;
        putPose(fp_, in.head);
        for (const HandInput& h : in.hand) {
            putPose(fp_, h.grip);
            put<float>(fp_, h.trigger);
            put<float>(fp_, h.squeeze);
            put<uint8_t>(fp_, h.tracked ? (h.bare ? 3 : (uint8_t)(1 | ctlkind::valid(h.ctl) << 3)) : 0);   // (BARE HANDS, 0.3.29: 3; older builds read it as 1. Bits 3-6: the controller, 0.3.33)
        }
    }
    for (int p = 0; p < 2; ++p) {
        const Ball& b = g.pl[p].ball;
        put<uint8_t>(fp_, (uint8_t)b.state);
        put<int8_t>(fp_, (int8_t)b.instigator);
        putVec(fp_, b.pos);
        putVec(fp_, b.vel);
        putVec(fp_, b.spin);
        put<float>(fp_, b.scale);
        put<uint8_t>(fp_, b.charged ? 1 : 0);
        put<int8_t>(fp_, (int8_t)b.heldHand);
    }
    for (const GameEvent& e : g.events) {
        put<uint8_t>(fp_, 'E');
        put<uint8_t>(fp_, (uint8_t)e.type);
        put<int8_t>(fp_, (int8_t)e.player);
        put<int8_t>(fp_, (int8_t)e.hand);
        put<int8_t>(fp_, (int8_t)e.ball);
        putVec(fp_, e.pos);
        put<float>(fp_, e.value);
    }
    if ((seconds_ += dt) > kMaxSeconds) end(g);
}

void Recorder::end(const Game& g) {
    if (!fp_) return;
    put<uint8_t>(fp_, 'X');
    put<float>(fp_, g.now);
    close();
}

void Recorder::close() {
    if (fp_) std::fclose(fp_);
    fp_ = nullptr;
}

bool Replay::load(const uint8_t* d, size_t n) {
    frames.clear();
    size_t at = 0;
    bool ok = true;
    auto take = [&](void* out, size_t k) { if (at + k > n) { ok = false; std::memset(out, 0, k); return; } std::memcpy(out, d + at, k); at += k; };
    auto u8 = [&]() { uint8_t v; take(&v, 1); return v; };
    auto i8 = [&]() { int8_t v; take(&v, 1); return v; };
    auto f32 = [&]() { float v; take(&v, 4); return v; };
    auto vec = [&]() { Vec3 v; v.x = f32(); v.y = f32(); v.z = f32(); return v; };
    auto pose = [&]() { Pose p; p.p = vec(); p.q.x = f32(); p.q.y = f32(); p.q.z = f32(); p.q.w = f32(); return p; };
    if (n < 6 || std::memcmp(d, "PAREC1", 6) != 0) return false;
    at = 6;
    local = u8() & 1;
    u8(); u8(); u8(); f32(); u8(); u8(); i8();
    lesson = u8();
    f32(); f32();
    char ver[16];
    take(ver, 16);
    while (ok && at < n) {
        const uint8_t tag = u8();
        if (tag == 'F') {
            Frame f;
            f.t = f32(); f32();
            f.match = (MatchState)u8(); u8(); u8();
            for (int p = 0; p < 2; ++p) {
                f.kept[p] = u8() != 0;
                if (!f.kept[p]) continue;
                PlayerInput& in = f.in[p];
                in.headTracked = true;
                in.head = pose();
                for (HandInput& hi : in.hand) {
                    hi.grip = pose(); hi.trigger = f32(); hi.squeeze = f32();
                    const uint8_t tr = u8();
                    hi.tracked = tr != 0; hi.bare = hi.tracked && (tr & 2) != 0;
                    hi.ctl = hi.tracked && !hi.bare ? ctlkind::valid((tr >> 3) & 15) : 0;
                }
            }
            for (int p = 0; p < 2; ++p) {
                BallAt& b = f.ball[p];
                b.state = (BallState)u8(); b.instigator = i8();
                b.pos = vec(); b.vel = vec(); b.spin = vec();
                b.scale = f32(); b.charged = u8() != 0; b.heldHand = i8();
            }
            if (ok) frames.push_back(f);
        } else if (tag == 'E') {
            GameEvent e{};
            e.type = (EventType)u8(); e.player = i8(); e.hand = i8(); e.ball = i8(); e.pos = vec(); e.value = f32();
            if (ok && !frames.empty()) frames.back().events.push_back(e);
        } else {
            break;   // 'X' (the end), or something this build doesn't know
        }
    }
    return !frames.empty();
}

void prune(const std::string& dir, int keep) {
    std::vector<std::string> names;
#ifdef _WIN32
    _finddata_t fd;
    intptr_t h = _findfirst((dir + "/match_*.par").c_str(), &fd);
    if (h != -1) {
        do names.push_back(fd.name); while (_findnext(h, &fd) == 0);
        _findclose(h);
    }
#else
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d))
            if (std::strncmp(e->d_name, "match_", 6) == 0 && std::strstr(e->d_name, ".par")) names.push_back(e->d_name);
        closedir(d);
    }
#endif
    std::sort(names.begin(), names.end());
    for (int i = 0; i + keep < (int)names.size(); ++i) std::remove((dir + "/" + names[i]).c_str());
}

bool keepable(bool replaysOn, bool inRoom, bool playing, bool training, const Game& g, bool botsToo) {
    if (!replaysOn || !playing || training || (!inRoom && !botsToo)) return false;
    if (botsToo) return true;
    for (int p = 0; p < g.np && p < kMaxPlayers; ++p)
        if (g.pl[p].isBot) return false;
    return true;
}

PlayerInput KeptMatch::input(size_t frame, int p) const {
    PlayerInput in;
    if (frame >= frames.size() || p < 0 || p >= kMaxPlayers) return in;
    const KeptPlayer& k = frames[frame].pl[p];
    in.headTracked = true;
    in.head = k.head;
    for (int h = 0; h < 2; ++h) {
        in.hand[h].grip = k.grip[h];
        in.hand[h].trigger = k.trigger[h];
        in.hand[h].squeeze = k.squeeze[h];
        in.hand[h].tracked = k.tracked[h];
        in.hand[h].bare = k.tracked[h] && k.bare[h];
        in.hand[h].ctl = k.tracked[h] && !k.bare[h] ? k.ctl : 0;
    }
    in.avatar = look[p];
    return in;
}

PlayerInput KeptMatch::inputAt(size_t frame, float u, int p) const {
    PlayerInput in = input(frame, p);
    if (!(u > 0.f) || frame + 1 >= frames.size() || p < 0 || p >= kMaxPlayers) return in;
    u = std::min(u, 1.f);
    const KeptPlayer& b = frames[frame + 1].pl[p];
    auto mix = [u](const Pose& x, const Pose& y) { return Pose{nlerp(x.q, y.q, u), lerp(x.p, y.p, u)}; };
    in.head = mix(in.head, b.head);
    for (int h = 0; h < 2; ++h) {
        if (!in.hand[h].tracked || !b.tracked[h]) continue;
        in.hand[h].grip = mix(in.hand[h].grip, b.grip[h]);
        in.hand[h].trigger += (b.trigger[h] - in.hand[h].trigger) * u;
        in.hand[h].squeeze += (b.squeeze[h] - in.hand[h].squeeze) * u;
    }
    return in;
}

void Keeper::finish(bool over, float now) {
    cur_.over = over;
    if (!cur_.frames.empty()) { last_ = std::move(cur_); endedAt_ = now; }
    cur_ = KeptMatch{};
    active_ = false;
}

void Keeper::step(const Game& g, bool on, bool keep, int local, const PlayerInput* drawn, const char* const* names) {
    if (!on) {   // (turned off, or out of the room: nothing kept stays)
        if (active_ || !last_.frames.empty()) clear();
        return;
    }
    bool start = false, over = false;
    for (const GameEvent& e : g.events) {
        start |= e.type == EventType::RoundStart && e.value <= 1.f;   // (the match's first round: kept from its start)
        over |= e.type == EventType::MatchEnd;
    }
    if (active_ && (!keep || g.match == MatchState::WaitingForPlayers || g.match == MatchState::Meet)) finish(false, g.now);
    // (erased quickly; and if the game's clock went back, a game other than the one it was kept in: a new host's)
    if (!active_ && !last_.frames.empty() && (g.now - endedAt_ > kForgetSeconds || g.now < endedAt_ - 1.f)) last_ = KeptMatch{};
    if (start && !active_ && keep) {
        last_ = KeptMatch{};   // (this player's next match: the one before is overwritten, not kept alongside)
        cur_ = KeptMatch{};
        cur_.np = std::max(1, std::min(kMaxPlayers, g.np));
        cur_.local = local;
        for (int p = 0; p < cur_.np; ++p) {
            cur_.look[p] = drawn ? drawn[p].avatar : g.pl[p].in.avatar;
            if (names && names[p]) std::snprintf(cur_.name[p], sizeof cur_.name[p], "%s", names[p]);
            cur_.bot[p] = g.pl[p].isBot || (names && names[p] && !std::strcmp(names[p], "BOT"));
            cur_.arenaKind = g.arenaKind;
            cur_.rules = g.tun;
            cur_.withBots |= cur_.bot[p];
        }
        active_ = true;
        start_ = g.now;
        nextFrame_ = 0;
    }
    if (!active_) return;
    const float t = g.now - start_;
    // (a frame each 1/kKeepHz s, on a steady beat whatever the game's step; one with events or the end always)
    const bool due = t >= nextFrame_ - 1e-4f;
    if (due) nextFrame_ = t > nextFrame_ + 1.f / kKeepHz ? t + 1.f / kKeepHz : nextFrame_ + 1.f / kKeepHz;
    if (due || !g.events.empty() || over) {
        KeptFrame f;
        f.t = t;
        f.match = g.match;
        f.roundClock = g.roundClock;
        for (int p = 0; p < cur_.np; ++p) {
            f.score[p] = (uint8_t)std::min(255, std::max(0, g.pl[p].score));
            const PlayerInput& in = drawn ? drawn[p] : g.pl[p].in;
            KeptPlayer& k = f.pl[p];
            k.head = in.head;
            k.ctl = 0;
            for (int h = 0; h < 2; ++h) {
                k.grip[h] = in.hand[h].grip;
                k.trigger[h] = in.hand[h].trigger;
                k.squeeze[h] = in.hand[h].squeeze;
                k.tracked[h] = in.hand[h].tracked;
                k.bare[h] = in.hand[h].tracked && in.hand[h].bare;
                if (k.tracked[h] && !k.bare[h] && in.hand[h].ctl) k.ctl = in.hand[h].ctl;
            }
            k.prop = (uint8_t)std::lround(std::min(1.f, std::max(0.f, g.pl[p].botProp)) * 255.f);
            k.rope = (uint8_t)std::lround(std::min(1.f, std::max(0.f, g.pl[p].botRope)) * 255.f);
            const Ball& b = g.pl[p].ball;
            Replay::BallAt& rb = f.ball[p];
            rb.state = b.state; rb.instigator = b.instigator; rb.heldHand = b.heldHand;
            rb.pos = b.pos; rb.vel = b.vel; rb.spin = b.spin; rb.scale = b.scale; rb.charged = b.charged;
        }
        f.event0 = (uint32_t)cur_.events.size();
        for (const GameEvent& e : g.events) cur_.events.push_back(e);
        f.eventN = (uint32_t)cur_.events.size() - f.event0;
        cur_.frames.push_back(f);
    }
    if (over) finish(true, g.now);
    else if (t > kMaxSeconds) finish(false, g.now);   // (15 minutes at most, as the recordings)
}

RoomKeep roomKeep(bool replaysOn, bool inRoom, int localSlot, bool spectating, bool training, const RoomInfo& rm,
                  const char* localName, const Game& g, bool botsToo) {
    RoomKeep r;
    r.on = replaysOn && (inRoom || botsToo);
    const int local = inRoom || botsToo ? localSlot : -1;
    bool people = true;
    for (int p = 0; p < g.np && p < kMaxPlayers; ++p) people &= !(inRoom && rm.isBot(p));
    r.keep = r.on && (people || botsToo) && !spectating && keepable(replaysOn, inRoom, local >= 0, training, g, botsToo);
    for (int p = 0; p < g.np && p < kMaxPlayers; ++p)
        r.names[p] = p == local                          ? localName
                     : inRoom && rm.slot[p]              ? rm.nameOf(rm.slot[p])
                     : g.pl[p].isBot || (inRoom && rm.isBot(p)) ? "BOT"
                                                         : nullptr;
    return r;
}

// ---- MY REPLAYS: a saved match
namespace {
struct In {
    std::FILE* f;
    bool ok = true;
    template <typename T> T get() { T v{}; ok = ok && std::fread(&v, sizeof v, 1, f) == 1; return v; }
    Vec3 vec() { Vec3 v; v.x = get<float>(); v.y = get<float>(); v.z = get<float>(); return v; }
    Pose pose() { Pose p; p.p = vec(); p.q.x = get<float>(); p.q.y = get<float>(); p.q.z = get<float>(); p.q.w = get<float>(); return p; }
};
constexpr uint16_t kSavedVersion = 1;
bool readHead(In& r, SavedInfo& info, KeptMatch* m) {
    char magic[6] = {};
    r.ok = r.ok && std::fread(magic, 1, 6, r.f) == 6 && !std::memcmp(magic, "PAREPL", 6);
    const uint16_t ver = r.get<uint16_t>();
    if (!r.ok || ver < 1) return false;   // (a later version's: read as far as this one knows; each part has its count)
    info.savedAt = r.get<int64_t>();
    info.seconds = r.get<float>();
    info.np = r.get<uint8_t>();
    info.local = r.get<int8_t>();
    info.arenaKind = r.get<int8_t>();
    const uint8_t flags = r.get<uint8_t>();
    info.withBots = flags & 1;
    info.over = (flags & 2) != 0;
    if (!r.ok || info.np < 1 || info.np > kMaxPlayers) return false;
    for (int p = 0; p < info.np; ++p) {
        r.ok = r.ok && std::fread(info.name[p], 1, 17, r.f) == 17;
        info.name[p][16] = 0;
        info.score[p] = r.get<uint8_t>();
        const bool bot = r.get<uint8_t>() != 0;
        if (m) m->bot[p] = bot;
    }
    return r.ok;
}
}  // namespace

bool saveMatch(const std::string& path, const KeptMatch& m, int64_t savedAt, const SavedRoom& room) {
    if (m.frames.empty() || m.np < 1 || m.np > kMaxPlayers) return false;
    const std::string tmp = path + ".tmp";
    std::FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    const int np = m.np;
    std::fwrite("PAREPL", 1, 6, f);
    put<uint16_t>(f, kSavedVersion);
    put<int64_t>(f, savedAt);
    put<float>(f, m.seconds());
    put<uint8_t>(f, (uint8_t)np);
    put<int8_t>(f, (int8_t)m.local);
    put<int8_t>(f, (int8_t)m.arenaKind);
    put<uint8_t>(f, (uint8_t)((m.withBots ? 1 : 0) | (m.over ? 2 : 0)));
    for (int p = 0; p < np; ++p) {
        char nm[17] = {};
        std::memcpy(nm, m.name[p], 16);
        std::fwrite(nm, 1, 17, f);
        put<uint8_t>(f, m.frames.back().score[p]);
        put<uint8_t>(f, m.bot[p] ? 1 : 0);
    }
    put<uint8_t>(f, room.experimental ? 1 : 0);
    put<uint8_t>(f, (uint8_t)room.expRoom);
    put<uint8_t>(f, (uint8_t)room.players);
    put<uint16_t>(f, (uint16_t)room.rules.size());
    for (int v : room.rules) put<int32_t>(f, v);
    for (int p = 0; p < np; ++p) {   // (each look field by field: a later version's new fields read as their first)
        put<uint8_t>(f, (uint8_t)avatar::F_COUNT);
        for (int k = 0; k < avatar::F_COUNT; ++k) put<uint8_t>(f, avatar::get(m.look[p], (avatar::Field)k));
    }
    put<uint32_t>(f, (uint32_t)m.frames.size());
    for (const KeptFrame& x : m.frames) {
        put<float>(f, x.t);
        put<uint8_t>(f, (uint8_t)x.match);
        put<float>(f, x.roundClock);
        for (int p = 0; p < np; ++p) {
            const KeptPlayer& k = x.pl[p];
            put<uint8_t>(f, x.score[p]);
            putPose(f, k.head);
            for (int h = 0; h < 2; ++h) { putPose(f, k.grip[h]); put<float>(f, k.trigger[h]); put<float>(f, k.squeeze[h]); }
            put<uint8_t>(f, (uint8_t)((k.tracked[0] ? 1 : 0) | (k.tracked[1] ? 2 : 0) | (k.bare[0] ? 4 : 0) | (k.bare[1] ? 8 : 0) |
                                    ctlkind::valid(k.ctl) << 4));
            put<uint8_t>(f, k.prop);
            put<uint8_t>(f, k.rope);
            const Replay::BallAt& b = x.ball[p];
            put<uint8_t>(f, (uint8_t)b.state);
            put<int8_t>(f, (int8_t)b.instigator);
            put<int8_t>(f, (int8_t)b.heldHand);
            putVec(f, b.pos); putVec(f, b.vel); putVec(f, b.spin);
            put<float>(f, b.scale);
            put<uint8_t>(f, b.charged ? 1 : 0);
        }
        put<uint32_t>(f, x.event0);
        put<uint32_t>(f, x.eventN);
    }
    put<uint32_t>(f, (uint32_t)m.events.size());
    for (const GameEvent& e : m.events) {
        put<uint8_t>(f, (uint8_t)e.type);
        put<int8_t>(f, (int8_t)e.player);
        put<int8_t>(f, (int8_t)e.hand);
        putVec(f, e.pos);
        put<float>(f, e.value);
        put<int8_t>(f, (int8_t)e.ball);
    }
    std::fwrite("END!", 1, 4, f);
    // (its last bytes reach the file at the close: a full headset fails there, never a cut-short file kept as saved)
    bool ok = std::fflush(f) == 0 && std::ferror(f) == 0;
    if (std::fclose(f) != 0) ok = false;
    if (!ok) { std::remove(tmp.c_str()); return false; }
    std::remove(path.c_str());
    if (std::rename(tmp.c_str(), path.c_str()) != 0) { std::remove(tmp.c_str()); return false; }
    return true;
}

bool readInfo(const std::string& path, SavedInfo& info) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    In r{f};
    info = SavedInfo{};
    const bool ok = readHead(r, info, nullptr);
    std::fclose(f);
    return ok;
}

bool loadMatch(const std::string& path, KeptMatch& m, SavedRoom& room, SavedInfo& info) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    In r{f};
    m = KeptMatch{};
    info = SavedInfo{};
    bool ok = readHead(r, info, &m);
    if (ok) {
        m.np = info.np; m.local = info.local; m.arenaKind = info.arenaKind; m.withBots = info.withBots; m.over = info.over;
        for (int p = 0; p < m.np; ++p) std::memcpy(m.name[p], info.name[p], 17);
        room.experimental = r.get<uint8_t>() != 0;
        room.expRoom = r.get<uint8_t>();
        room.players = r.get<uint8_t>();
        const int nr = r.get<uint16_t>();
        room.rules.clear();
        for (int i = 0; i < nr && r.ok; ++i) room.rules.push_back(r.get<int32_t>());
        for (int p = 0; p < m.np && r.ok; ++p) {
            const int nf = r.get<uint8_t>();
            AvatarDesc d;
            for (int k = 0; k < nf && r.ok; ++k) {
                const uint8_t v = r.get<uint8_t>();
                if (k < avatar::F_COUNT) avatar::set(d, (avatar::Field)k, v);
            }
            m.look[p] = d;
        }
        const uint32_t nfr = r.get<uint32_t>();
        // (no more frames than the rest of the file can hold: a damaged count had asked for over a gigabyte at once)
        const long here = std::ftell(f);
        long size = here;
        if (here >= 0 && std::fseek(f, 0, SEEK_END) == 0) { size = std::ftell(f); std::fseek(f, here, SEEK_SET); }
        const uint64_t perFrame = 17u + 148u * (uint64_t)m.np;   // (each frame's bytes, as saveMatch writes them)
        ok = r.ok && here >= 0 && nfr > 0 && nfr < 2000000u && (uint64_t)nfr * perFrame <= (uint64_t)std::max(0L, size - here);
        if (ok) m.frames.resize(nfr);
        for (uint32_t i = 0; ok && i < nfr; ++i) {
            KeptFrame& x = m.frames[i];
            x.t = r.get<float>();
            x.match = (MatchState)std::min<uint8_t>(r.get<uint8_t>(), (uint8_t)MatchState::Meet);
            x.roundClock = r.get<float>();
            for (int p = 0; p < m.np; ++p) {
                KeptPlayer& k = x.pl[p];
                x.score[p] = r.get<uint8_t>();
                k.head = r.pose();
                for (int h = 0; h < 2; ++h) { k.grip[h] = r.pose(); k.trigger[h] = r.get<float>(); k.squeeze[h] = r.get<float>(); }
                const uint8_t tr = r.get<uint8_t>();
                k.tracked[0] = tr & 1; k.tracked[1] = (tr & 2) != 0;
                k.bare[0] = k.tracked[0] && (tr & 4) != 0; k.bare[1] = k.tracked[1] && (tr & 8) != 0;   // (BARE HANDS)
                k.ctl = ctlkind::valid(tr >> 4);
                k.prop = r.get<uint8_t>();
                k.rope = r.get<uint8_t>();
                Replay::BallAt& b = x.ball[p];
                b.state = (BallState)r.get<uint8_t>();
                b.instigator = r.get<int8_t>();
                b.heldHand = r.get<int8_t>();
                b.pos = r.vec(); b.vel = r.vec(); b.spin = r.vec();
                b.scale = r.get<float>();
                b.charged = r.get<uint8_t>() != 0;
            }
            x.event0 = r.get<uint32_t>();
            x.eventN = r.get<uint32_t>();
            ok = r.ok;
        }
        const uint32_t ne = ok ? r.get<uint32_t>() : 0;
        ok = ok && r.ok && ne < 4000000u;
        if (ok) {   // (likewise the events: 20 bytes each)
            const long at = std::ftell(f);
            long end = at;
            if (at >= 0 && std::fseek(f, 0, SEEK_END) == 0) { end = std::ftell(f); std::fseek(f, at, SEEK_SET); }
            ok = at >= 0 && (uint64_t)ne * 20u <= (uint64_t)std::max(0L, end - at);
            if (ok) m.events.reserve(ne);
        }
        for (uint32_t i = 0; ok && i < ne; ++i) {
            GameEvent e{};
            e.type = (EventType)r.get<uint8_t>();
            e.player = r.get<int8_t>();
            e.hand = r.get<int8_t>();
            e.pos = r.vec();
            e.value = r.get<float>();
            e.ball = r.get<int8_t>();
            m.events.push_back(e);
            ok = r.ok;
        }
        char end[4] = {};
        ok = ok && std::fread(end, 1, 4, f) == 4 && !std::memcmp(end, "END!", 4);
        for (KeptFrame& x : m.frames)   // (each frame's events within the list read)
            if (x.event0 > m.events.size() || x.event0 + x.eventN > m.events.size()) { x.event0 = 0; x.eventN = 0; }
    }
    std::fclose(f);
    if (!ok) m = KeptMatch{};
    return ok;
}

std::vector<std::string> listSaved(const std::string& dir) {
    std::vector<std::string> names;
#ifdef _WIN32
    _finddata_t fd;
    intptr_t h = _findfirst((dir + "/replay_*.parp").c_str(), &fd);
    if (h != -1) {
        do names.push_back(fd.name); while (_findnext(h, &fd) == 0);
        _findclose(h);
    }
#else
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d)) {
            const size_t n = std::strlen(e->d_name);
            if (std::strncmp(e->d_name, "replay_", 7) == 0 && n > 5 && !std::strcmp(e->d_name + n - 5, ".parp")) names.push_back(e->d_name);
        }
        closedir(d);
    }
#endif
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return a > b; });   // (the time in the name)
    return names;
}

void pruneSaved(const std::string& dir, int keep) {
    const std::vector<std::string> names = listSaved(dir);   // (newest first)
    int left = (int)names.size();
    for (int i = (int)names.size() - 1; i >= 0 && left > keep; --i) {   // (the oldest first; a starred one stays)
        if (names[i].find("_star") != std::string::npos) continue;
        if (std::remove((dir + "/" + names[i]).c_str()) == 0) --left;
    }
}

bool roomToSave(const std::string& dir, int keep) {
    const std::vector<std::string> names = listSaved(dir);
    if ((int)names.size() < keep) return true;
    for (const std::string& n : names)
        if (n.find("_star") == std::string::npos) return true;
    return false;
}

}  // namespace rec
