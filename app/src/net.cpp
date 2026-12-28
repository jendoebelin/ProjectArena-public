#include "ctl_kinds.h"
#include "net.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "avatar.h"
#include "log.h"

#ifdef _WIN32   // desktop builds (tests, the PC tools): Winsock
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <chrono>
typedef int socklen_t;
static void closeSock(int s) { closesocket((SOCKET)s); }
static void setNonBlocking(int s) { u_long one = 1; ioctlsocket((SOCKET)s, FIONBIO, &one); }
static double monoNow() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
static void closeSock(int s) { close(s); }
static void setNonBlocking(int s) { fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK); }
static double monoNow() { timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec * 1e-9; }
#endif

static const uint16_t kPort = 47777;
static const uint32_t kMagic = 0x43525053;   // 'SPRC'
// 3: event log in STATE; 4: named beacons, LEAVE; 5: SpawnRise; 6: spectators; 7: avatars; 8: rooms (waiting players,
// queue, rotation, spectator presence); 9 (0.3.12): FOUR CORNERS (four places), compact snapshots, the EXPERIMENTAL
// rooms' rules in beacons and snapshots
static const uint8_t kVersion = 10;   // 10: 0.3.13 (FIREBALL BLITZ: health, the ring and the fireballs in STATE)
// PING / PONG: the round trip between a host and each player (logged with the net stats). Builds without them ignore
// both, so the protocol version stays.
enum : uint8_t { MSG_BEACON = 1, MSG_JOIN = 2, MSG_INPUT = 3, MSG_STATE = 4, MSG_LEAVE = 5, MSG_SPECTATE = 6,
                 MSG_REJECT = 7, MSG_QUEUE = 8, MSG_ROOM = 9, MSG_VOICE = 10, MSG_CAMERAS = 11, MSG_PING = 12, MSG_PONG = 13,
                 MSG_KICKVOTE = 14, MSG_CROWD = 15, MSG_HEIRS = 16, MSG_HANDOFF = 17, MSG_CLOSING = 18, MSG_SETTINGS = 19 };
// (14: VOTE TO REMOVE, body: the target's id; older hosts ignore it)
// (15: The Crowd, host -> room and spectators: the relay's CROWD body, 12 bytes; older builds ignore it)
// (16-18, 0.3.13, HOST HANDOFF and IDLE ROOMS, host -> room. HEIRS: flags, the room's name, then who hosts next in
//  order (id, address, name); HANDOFF: the new host's id and whether the old one stays; CLOSING: seconds left, 0 closed)
// (19, 0.3.30, SEND MY SETTINGS: a guest -> its host, the host -> the one it is for; body: send_settings.h. Every
//  build before it (0.3.26.1's and 0.3.29's read the same way) passes over a type it doesn't know, and is never sent
//  one: only a game whose JOIN said it takes them is offered, and only by a host that lists them)
static const double kHostQuiet = 5.0;             // a host silent this long: the next one takes over
static const double kWakeKnock = 30.0;            // woken up: how long we keep asking a host that still announces its room
static const double kHeirWait = 8.0;              // ... and this long for each heir to answer before the one after
static const double kResumeWait = 9.0;            // a room taken over waits this long for its players to come back
// community relay (server/projectarena_relay.py)
static const uint32_t kRelayMagic = 0x4C52414F;   // 'OARL'
static const uint16_t kRelayPort = 47780;
enum : uint8_t { R_HELLO = 1, R_WELCOME = 2, R_SEND = 3, R_PING = 4, R_BYE = 5, R_DELIVER = 6, R_ERROR = 7,
                 R_KEY = 8, R_TANK = 9, R_MATCH = 10, R_STATSREQ = 11, R_STATS = 12, R_CONFIRM = 13, R_DELETE = 14,
                 R_MYSTATS = 15, R_LIVE = 16, R_CROWD = 17,     // (8-15: player statistics; 16-17: The Crowd)
                 R_TRAIN = 18, R_BOARDREQ = 19, R_BOARD = 20,    // (18-20: TRAINING's leaderboards, 0.3.12)
                 R_SOUNDVOTE = 21,                               // (21: SOUND STUDIO's votes, 0.3.16)
                 R_MUTECODE = 22,                                // (22: MUTED PLAYERS' codes, 0.3.23)
                 R_MOVECODE = 23, R_MOVEKEY = 24 };              // (23-24: MOVE MY STATS, 0.3.32)
static const double kRotateDelay = 6.0;          // match summary -> both players out, the queue in
static const double kMemberTimeout = 4.0;

static const char* ipStr(uint32_t ip) { in_addr ia{}; ia.s_addr = ip; return inet_ntoa(ia); }

// IDLE ROOMS: has this person moved (head 5 cm, a hand 10 cm) or changed a button since `ref`? (A headset left on a
// desk still tracks: it just doesn't move.) Only what is tracked counts (0.3.16, owner 2026-11-06: a host's headset
// left running unattended kept its room open all day; tracking that came and went made its head and hands jump between
// where they were and a made-up place by the floor, and every jump counted as moving). Tracking found again starts
// afresh from where it is, the jump not counted; without the head tracked only the buttons count (nobody is wearing
// it). Returns what moved (STIR_*), STIR_NONE if nothing; the moved parts' `ref` follow them.
enum : uint8_t { STIR_NONE, STIR_HEAD, STIR_HAND, STIR_BUTTON };
static uint8_t stirred(Vec3 ref[3], uint8_t& refButtons, uint8_t& refTracked, const PlayerInput& in) {
    uint8_t b = in.buttonA ? 1 : 0;
    for (int h = 0; h < 2; ++h) b |= (uint8_t)((in.hand[h].trigger > 0.5f ? 2 : 0) << h) | (uint8_t)((in.hand[h].squeeze > 0.5f ? 8 : 0) << h);
    const Vec3 now[3] = {in.head.p, in.hand[0].grip.p, in.hand[1].grip.p};
    const bool tracked[3] = {in.headTracked, in.headTracked && in.hand[0].tracked, in.headTracked && in.hand[1].tracked};
    uint8_t why = b != refButtons ? STIR_BUTTON : STIR_NONE;
    uint8_t t = 0;
    for (int k = 0; k < 3; ++k) {
        if (!tracked[k]) continue;
        t |= (uint8_t)(1u << k);
        if (!((refTracked >> k) & 1u)) { ref[k] = now[k]; continue; }   // (found again: from here)
        if (length(now[k] - ref[k]) > (k ? 0.10f : 0.05f)) {
            if (why == STIR_NONE) why = k ? STIR_HAND : STIR_HEAD;
            ref[k] = now[k];
        }
    }
    refTracked = t;
    refButtons = b;
    return why;
}

// ------------------------------------------------------------------ serialization
struct Writer {
    std::vector<uint8_t> b;
    template <class T> void put(const T& v) { const uint8_t* p = (const uint8_t*)&v; b.insert(b.end(), p, p + sizeof(T)); }
    void pose(const Pose& p) { put(p.q); put(p.p); }
};
struct Reader {
    const uint8_t* p; const uint8_t* e;
    bool ok = true;
    template <class T> T get() { T v{}; if (p + sizeof(T) > e) { ok = false; return v; } std::memcpy(&v, p, sizeof(T)); p += sizeof(T); return v; }
    Pose pose() { Pose x; x.q = get<Quat>(); x.p = get<Vec3>(); return x; }
};

// a hand's tracked byte: 1 tracked, 3 tracked and bare (BARE HANDS, 0.3.29: older builds read anything but 0 as tracked),
// 7 bare on RELEASE: SWING (0.3.29's third MOJO build: a game before it reads 7 as bare)
// bits 3 to 6: the kind of controller in it (0.3.33, EVERYONE'S OWN CONTROLLER: ctl_kinds.h; older builds pass over them)
static uint8_t trackedByte(const HandInput& hi) {
    return hi.tracked ? (hi.bare ? (hi.swing ? 7 : 3) : (uint8_t)(1 | ctlkind::valid(hi.ctl) << 3)) : 0;
}
static void readTracked(HandInput& hi, uint8_t b) {
    hi.tracked = b != 0;
    hi.bare = (b & 2) != 0 && hi.tracked;
    hi.swing = (b & 4) != 0 && hi.bare;
    hi.ctl = hi.tracked && !hi.bare ? ctlkind::valid((b >> 3) & 15) : 0;
}
static void writeInput(Writer& w, const PlayerInput& in) {
    w.pose(in.head); w.put<uint8_t>(in.headTracked); w.put<uint8_t>(in.buttonA);
    for (int h = 0; h < 2; ++h) { w.pose(in.hand[h].grip); w.put(in.hand[h].angVel); w.put<uint8_t>(trackedByte(in.hand[h])); w.put(in.hand[h].trigger); w.put(in.hand[h].squeeze); }
    w.put(in.avatar);
}
static void readInput(Reader& r, PlayerInput& in) {
    in.head = r.pose(); in.headTracked = r.get<uint8_t>(); in.buttonA = r.get<uint8_t>();
    for (int h = 0; h < 2; ++h) { in.hand[h].grip = r.pose(); in.hand[h].angVel = r.get<Vec3>(); readTracked(in.hand[h], r.get<uint8_t>()); in.hand[h].trigger = r.get<float>(); in.hand[h].squeeze = r.get<float>(); }
    in.avatar = r.get<AvatarDesc>();
    avatar::sanitize(in.avatar);   // never trust indices from the network
}
// the tank players in STATE (0.3.12): what the others draw and the host's game needs, quantised so four of them fit
// the relay's 1200 bytes: rotations as four 16-bit numbers, triggers as bytes, no angular velocity (the host's alone)
static void putQuat(Writer& w, const Quat& q) {
    const float c[4] = {q.x, q.y, q.z, q.w};
    for (float v : c) w.put<int16_t>((int16_t)std::lround(clampf(v, -1.f, 1.f) * 32767.f));
}
static Quat getQuat(Reader& r) {
    Quat q;
    q.x = r.get<int16_t>() / 32767.f; q.y = r.get<int16_t>() / 32767.f; q.z = r.get<int16_t>() / 32767.f; q.w = r.get<int16_t>() / 32767.f;
    const float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (l > 1e-3f && std::isfinite(l)) { q.x /= l; q.y /= l; q.z /= l; q.w /= l; } else q = Quat{};
    return q;
}
static uint8_t byteOf(float v) { return (uint8_t)std::lround(clampf(v, 0.f, 1.f) * 255.f); }
static void writeTankInput(Writer& w, const PlayerInput& in) {
    putQuat(w, in.head.q); w.put(in.head.p);
    w.put<uint8_t>((in.headTracked ? 1 : 0) | (in.buttonA ? 2 : 0) | (in.hand[0].tracked ? 4 : 0) | (in.hand[1].tracked ? 8 : 0) |
                   (in.hand[0].tracked && in.hand[0].bare ? 16 : 0) | (in.hand[1].tracked && in.hand[1].bare ? 32 : 0));   // (BARE HANDS, 0.3.29)
    for (int h = 0; h < 2; ++h) { putQuat(w, in.hand[h].grip.q); w.put(in.hand[h].grip.p); w.put(byteOf(in.hand[h].trigger)); w.put(byteOf(in.hand[h].squeeze)); }
    w.put(in.avatar);
}
static void readTankInput(Reader& r, PlayerInput& in) {
    in.head.q = getQuat(r); in.head.p = r.get<Vec3>();
    const uint8_t f = r.get<uint8_t>();
    in.headTracked = f & 1; in.buttonA = (f & 2) != 0; in.hand[0].tracked = (f & 4) != 0; in.hand[1].tracked = (f & 8) != 0;
    in.hand[0].bare = in.hand[0].tracked && (f & 16) != 0; in.hand[1].bare = in.hand[1].tracked && (f & 32) != 0;
    for (int h = 0; h < 2; ++h) {
        in.hand[h].grip.q = getQuat(r); in.hand[h].grip.p = r.get<Vec3>();
        in.hand[h].trigger = r.get<uint8_t>() / 255.f; in.hand[h].squeeze = r.get<uint8_t>() / 255.f;
        in.hand[h].angVel = {};
    }
    in.avatar = r.get<AvatarDesc>();
    avatar::sanitize(in.avatar);
}
// waiting players in ROOM packets: poses and look only
static void writePose(Writer& w, const PlayerInput& in) {
    w.pose(in.head); w.put<uint8_t>(in.headTracked);
    for (int h = 0; h < 2; ++h) { w.pose(in.hand[h].grip); w.put<uint8_t>(trackedByte(in.hand[h])); }
    w.put(in.avatar);
}
static void readPose(Reader& r, PlayerInput& in) {
    in.head = r.pose(); in.headTracked = r.get<uint8_t>();
    for (int h = 0; h < 2; ++h) { in.hand[h].grip = r.pose(); readTracked(in.hand[h], r.get<uint8_t>()); }
    in.avatar = r.get<AvatarDesc>();
    avatar::sanitize(in.avatar);
}

// THE FUSHIGI BALL (RoomInfo::Toy), 15 bytes: 0 none, else 1 + the hand (0, 1; 2 in the air); its place in millimetres
constexpr int kToyBytes = 15;
static void writeToy(Writer& w, const RoomInfo::Toy& t) {
    w.put<uint8_t>(!t.on ? 0 : t.held == 0 ? 1 : t.held == 1 ? 2 : 3);
    for (float v : {t.pos.x, t.pos.y, t.pos.z}) w.put<int16_t>((int16_t)std::lround(clampf(v, -32.f, 32.f) * 1000.f));
    putQuat(w, t.q);
}
static RoomInfo::Toy readToy(Reader& r, const Pose& head) {   // (never far from its player, whatever the packet says)
    RoomInfo::Toy t;
    const uint8_t k = r.get<uint8_t>();
    t.pos.x = r.get<int16_t>() / 1000.f; t.pos.y = r.get<int16_t>() / 1000.f; t.pos.z = r.get<int16_t>() / 1000.f;
    t.q = getQuat(r);
    t.on = r.ok && k >= 1 && k <= 3 && length(t.pos - head.p) < 2.f;
    t.held = k == 1 ? 0 : k == 2 ? 1 : -1;
    return t;
}

static void header(Writer& w, uint8_t type, uint32_t session, uint32_t seq) {
    w.put(kMagic); w.put(kVersion); w.put(type); w.put(session); w.put(seq);
}

static void writeRoom(Writer& w, const RoomInfo& ri, uint32_t seq) {
    w.put(seq);
    for (int p = 0; p < kMaxPlayers; ++p) w.put(ri.slot[p]);
    w.put<uint8_t>(ri.botMask);
    w.put<uint8_t>((uint8_t)std::min<size_t>(ri.members.size(), 8));
    for (size_t i = 0; i < ri.members.size() && i < 8; ++i) {
        const RoomInfo::Member& m = ri.members[i];
        w.put(m.id); w.put(m.role); w.put(m.queuePos); w.put(m.spot); writePose(w, m.in);
    }
    w.put<uint8_t>((uint8_t)std::min<size_t>(ri.watchers.size(), 24));
    for (size_t i = 0; i < ri.watchers.size() && i < 24; ++i) {
        const RoomInfo::Watcher& s = ri.watchers[i];
        w.put(s.id); w.put(s.where); w.put(s.pos);
    }
    w.put<uint8_t>((uint8_t)std::min<size_t>(ri.names.size(), 16));
    for (size_t i = 0; i < ri.names.size() && i < 16; ++i) {
        w.put(ri.names[i].id);
        for (int k = 0; k < 16; ++k) w.put<uint8_t>((uint8_t)ri.names[i].name[k]);
    }
}

// a name from the network: 16 bytes, upper-case letters, digits and the keyboard's symbols only
static void readName(Reader& r, char out[17]) {
    for (int i = 0; i < 16; ++i) out[i] = (char)r.get<uint8_t>();
    out[16] = 0;
    for (int i = 0; i < 16; ++i) if (out[i] && (out[i] < 32 || out[i] > 'Z')) out[i] = ' ';
}
static void writeName(Writer& w, const char* name) {
    for (int i = 0; i < 16; ++i) w.put<uint8_t>((uint8_t)name[i]);
}

static bool readRoom(Reader& r, RoomInfo& ri, uint32_t& lastSeq) {
    uint32_t seq = r.get<uint32_t>();
    RoomInfo n;
    for (int p = 0; p < kMaxPlayers; ++p) n.slot[p] = r.get<uint32_t>();
    n.botMask = r.get<uint8_t>() & 0x0F;
    n.bot = n.isBot(1);
    uint8_t nm = r.get<uint8_t>();
    for (uint8_t i = 0; i < nm && i < 8 && r.ok; ++i) {
        RoomInfo::Member m;
        m.id = r.get<uint32_t>(); m.role = r.get<uint8_t>(); m.queuePos = r.get<int8_t>(); m.spot = r.get<uint8_t>() & 7;
        readPose(r, m.in);
        if (m.queuePos > 3) m.queuePos = 3;   // (four queue for a room for four; 0.3.12 said 1 for all after the first)
        n.members.push_back(m);
    }
    uint8_t nw = r.get<uint8_t>();
    for (uint8_t i = 0; i < nw && i < 24 && r.ok; ++i) {
        RoomInfo::Watcher s;
        s.id = r.get<uint32_t>(); s.where = r.get<uint8_t>(); s.pos = r.get<Vec3>();
        if (std::isfinite(s.pos.x) && std::isfinite(s.pos.y) && std::isfinite(s.pos.z)) n.watchers.push_back(s);
    }
    if (!r.ok || (lastSeq && seq <= lastSeq)) return false;
    if (r.p < r.e) {   // the names (older builds stop before them)
        uint8_t nn = r.get<uint8_t>();
        for (uint8_t i = 0; i < nn && i < 16 && r.ok; ++i) {
            RoomInfo::Name x;
            x.id = r.get<uint32_t>();
            readName(r, x.name);
            if (r.ok) n.names.push_back(x);
        }
    }
    if (r.ok && r.p < r.e) {   // (hosts from 0.3.24, online: the people's virtual addresses, MUTED PLAYERS)
        uint8_t na = r.get<uint8_t>();
        for (uint8_t i = 0; i < na && i < 16 && r.ok; ++i) {
            RoomInfo::Addr x;
            x.id = r.get<uint32_t>(); x.vip = r.get<uint32_t>();
            if (r.ok && x.id && x.vip) n.addrs.push_back(x);
        }
    }
    if (r.ok && r.p < r.e) {   // (hosts from 0.3.33: THE FUSHIGI BALLS out among the waiting players)
        const uint8_t nt = r.get<uint8_t>();
        for (uint8_t i = 0; i < nt && i < 8 && r.ok && r.e - r.p >= 1 + kToyBytes; ++i) {
            const uint8_t k = r.get<uint8_t>();
            const RoomInfo::Toy t = readToy(r, k < n.members.size() ? n.members[k].in.head : Pose{});
            if (k < n.members.size()) n.members[k].toy = t;
        }
    }
    lastSeq = seq;
    ri = n;
    return true;
}

// ------------------------------------------------------------------ lifecycle
// Android filters broadcast/multicast on Wi-Fi unless a MulticastLock is held. The app has no Java
// code (NativeActivity), so main.cpp takes the lock through JNI. Failure is non-fatal (logged).
extern bool netAcquireMulticastLock();

// a TCP connection to the community server (bug reports, SOUND STUDIO's library); -1 and err on failure
static int tcpOpen(const char* hostPort, std::string& err, int seconds = 8) {
    std::string host = hostPort ? hostPort : "";
    int port = 47780;
    size_t c = host.rfind(':');
    if (c != std::string::npos) { port = std::atoi(host.c_str() + c + 1); host = host.substr(0, c); }
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (host.empty() || getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res) { err = "SERVER NOT FOUND"; return -1; }
    sockaddr_in to = *(sockaddr_in*)res->ai_addr;
    freeaddrinfo(res);
    to.sin_port = htons((uint16_t)port);
    int s = (int)socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s < 0) { err = "NO SOCKET"; return -1; }
#ifdef _WIN32
    DWORD tv = (DWORD)seconds * 1000;
#else
    timeval tv{seconds, 0};
#endif
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tv, sizeof tv);
    if (connect(s, (sockaddr*)&to, sizeof to) != 0) { closeSock(s); err = "SERVER NOT REACHABLE"; return -1; }
    return s;
}
static bool tcpSend(int s, const std::string& msg) {
    size_t sent = 0;
    while (sent < msg.size()) {
        int k = (int)send(s, msg.data() + sent, (int)(msg.size() - sent), 0);
        if (k <= 0) return false;
        sent += (size_t)k;
    }
    return true;
}
static void tcpReadAll(int s, std::vector<uint8_t>& got, size_t most) {   // until the server closes (or `most` bytes)
    uint8_t buf[16384];
    while (got.size() < most) {
        int k = (int)recv(s, (char*)buf, sizeof buf, 0);
        if (k <= 0) break;
        got.insert(got.end(), buf, buf + k);
    }
}

bool fetchSoundCatalog(const char* hostPort, const uint8_t key[16], std::vector<LibSound>& out, std::string& err) {
    out.clear();
    const int s = tcpOpen(hostPort, err);
    if (s < 0) return false;
    std::string msg = "PASND1\n";
    msg += (char)1;
    msg.append((const char*)key, 16);
    std::vector<uint8_t> got;
    if (tcpSend(s, msg)) tcpReadAll(s, got, 64 * 1024);
    closeSock(s);
    const std::string t(got.begin(), got.end());
    if (t.compare(0, 7, "PASND1\n") != 0 || t.size() < 11 || t.compare(t.size() - 4, 4, "END\n") != 0) { err = "NO SOUND LIBRARY"; return false; }
    size_t p = 7;
    while (p < t.size() - 4) {
        size_t e = t.find('\n', p);
        if (e == std::string::npos) break;
        const std::string line = t.substr(p, e - p);
        p = e + 1;
        LibSound ls;
        size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1), c = b == std::string::npos ? b : line.find('\t', b + 1);
        if (c == std::string::npos) continue;
        ls.file = line.substr(0, a);
        ls.size = (uint32_t)std::strtoul(line.c_str() + a + 1, nullptr, 10);
        ls.sha = line.substr(b + 1, c - b - 1);
        ls.vote = std::atoi(line.c_str() + c + 1);
        if (ls.file.size() < 8 || ls.file.find('/') != std::string::npos || ls.file.find('\\') != std::string::npos || ls.file.find("..") != std::string::npos ||
            ls.size == 0 || ls.size > 1400000 || ls.sha.size() != 64)
            continue;   // (never a path out of the library's folder)
        out.push_back(ls);
    }
    return true;
}

bool fetchSound(const char* hostPort, const std::string& file, std::vector<uint8_t>& data, std::string& err) {
    data.clear();
    const int s = tcpOpen(hostPort, err, 15);
    if (s < 0) return false;
    std::string msg = "PASND1\n";
    msg += (char)2;
    msg += (char)(uint8_t)std::min<size_t>(file.size(), 255);
    msg.append(file, 0, 255);
    std::vector<uint8_t> got;
    if (tcpSend(s, msg)) tcpReadAll(s, got, 1400000 + 4);
    closeSock(s);
    if (got.size() < 4) { err = "NO ANSWER"; return false; }
    const uint32_t n = (uint32_t)got[0] | ((uint32_t)got[1] << 8) | ((uint32_t)got[2] << 16) | ((uint32_t)got[3] << 24);
    if (n == 0xFFFFFFFFu) { err = "NOT IN THE LIBRARY"; return false; }
    if (got.size() - 4 != n) { err = "CUT SHORT"; return false; }
    data.assign(got.begin() + 4, got.end());
    return true;
}

bool sendBugReport(const char* hostPort, const std::string& text, std::string& err) {
    std::string host = hostPort ? hostPort : "";
    int port = 47780;
    size_t c = host.rfind(':');
    if (c != std::string::npos) { port = std::atoi(host.c_str() + c + 1); host = host.substr(0, c); }
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (host.empty() || getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res) { err = "SERVER NOT FOUND"; return false; }
    sockaddr_in to = *(sockaddr_in*)res->ai_addr;
    freeaddrinfo(res);
    to.sin_port = htons((uint16_t)port);
    int s = (int)socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s < 0) { err = "NO SOCKET"; return false; }
#ifdef _WIN32
    DWORD tv = 8000;
#else
    timeval tv{8, 0};
#endif
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tv, sizeof tv);
    if (connect(s, (sockaddr*)&to, sizeof to) != 0) { closeSock(s); err = "SERVER NOT REACHABLE"; return false; }
    std::string msg = "PABUG1\n";
    const uint32_t n = (uint32_t)std::min<size_t>(text.size(), 200000);
    for (int i = 0; i < 4; ++i) msg += (char)((n >> (8 * i)) & 0xff);
    msg.append(text, 0, n);
    size_t sent = 0;
    while (sent < msg.size()) {
        int k = (int)send(s, msg.data() + sent, (int)(msg.size() - sent), 0);
        if (k <= 0) { closeSock(s); err = "SEND FAILED"; return false; }
        sent += (size_t)k;
    }
    char reply[64] = {};
    int k = (int)recv(s, reply, sizeof reply - 1, 0);
    closeSock(s);
    if (k >= 2 && reply[0] == 'O' && reply[1] == 'K') return true;
    err = k > 0 ? std::string(reply, reply + std::min(k, 40)) : "NO ANSWER";
    while (!err.empty() && (err.back() == '\n' || err.back() == '\r')) err.pop_back();
    return false;
}

void Net::init() {
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    sock_ = (int)socket(AF_INET, SOCK_DGRAM, 0);
    if (sock_ < 0) { LOGE("net: socket failed"); return; }
    int one = 1;
#ifndef _WIN32   // (on Windows SO_REUSEADDR would let several instances share the port)
    setsockopt(sock_, SOL_SOCKET, SO_REUSEADDR, (const char*)&one, sizeof one);
#endif
    setsockopt(sock_, SOL_SOCKET, SO_BROADCAST, (const char*)&one, sizeof one);
    sockaddr_in a{};
    a.sin_family = AF_INET; a.sin_port = htons(kPort); a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(sock_, (sockaddr*)&a, sizeof a) < 0) {   // another instance on this machine: online play still works
        a.sin_port = 0;
        bind(sock_, (sockaddr*)&a, sizeof a);
        LOGW("net: UDP %u busy, using a free port (online only)", kPort);
    }
    setNonBlocking(sock_);
#ifdef _WIN32
    {   // Windows reports ICMP "port unreachable" as WSAECONNRESET on the next recvfrom: switch that off
        BOOL off = FALSE; DWORD ret = 0;
        WSAIoctl((SOCKET)sock_, _WSAIOW(IOC_VENDOR, 12), &off, sizeof off, nullptr, 0, &ret, nullptr, nullptr);
    }
#endif
    session_ = (uint32_t)(monoNow() * 1000) ^ 0x5A5A1234u ^ (uint32_t)(uintptr_t)this;
    if (!session_) session_ = 1;
    LOGI("net: ready on UDP %u (multicast lock %s)", kPort, netAcquireMulticastLock() ? "held" : "unavailable");
}

void Net::shutdown() { if (sock_ >= 0) closeSock(sock_); sock_ = -1; }

void Net::sendTo(const void* d, int n, uint32_t ip, uint16_t port) {
    if (online_) {   // through the relay: [magic][SEND][token][dst virtual address][game packet]
        if (!vip_ || n > 1200) return;
        uint8_t b[1300];
        uint32_t dst = ip == INADDR_BROADCAST ? 0xFFFFFFFFu : ip;
        std::memcpy(b, &kRelayMagic, 4); b[4] = R_SEND; std::memcpy(b + 5, token_, 16); std::memcpy(b + 21, &dst, 4);
        std::memcpy(b + 25, d, n);
        rawSend(b, 25 + n, serverIp_, serverPort_);
        return;
    }
    rawSend(d, n, ip, port);
}

void Net::rawSend(const void* d, int n, uint32_t ip, uint16_t port) {
    if (sock_ < 0) return;
    sockaddr_in a{};
    a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = ip;
    sendto(sock_, (const char*)d, n, 0, (sockaddr*)&a, sizeof a);
}

void Net::relaySend(uint8_t type, const void* body, int n) {
    if (!online_ || !vip_ || n < 0 || n > 200) return;
    uint8_t b[221] = {};
    std::memcpy(b, &kRelayMagic, 4); b[4] = type; std::memcpy(b + 5, token_, 16);
    if (n) std::memcpy(b + 21, body, n);
    rawSend(b, 21 + n, serverIp_, serverPort_);
}


uint64_t Net::muteCode(uint32_t session) const {
    const auto a = addrOf_.find(session);
    if (a == addrOf_.end()) return 0;
    const auto c = muteCodes_.find(a->second);
    return c == muteCodes_.end() ? 0 : c->second;
}

// (guests and spectators: whose virtual address is whose, as the host's ROOM says; 0.3.24)
void Net::learnAddrs(const RoomInfo& ri) {
    if (!online_) return;
    for (const RoomInfo::Addr& x : ri.addrs) {
        if (x.id == session_) continue;
        if (addrOf_.size() > 512) addrOf_.clear();
        addrOf_[x.id] = x.vip;
    }
}

void Net::askMuteCodes(const std::vector<uint32_t>& sessions) {
    if (!online_ || !vip_) return;
    uint32_t ask[16];
    int n = 0;
    for (uint32_t s : sessions) {
        const auto a = addrOf_.find(s);
        if (a == addrOf_.end() || muteCodes_.count(a->second) || n >= 16) continue;
        double& at = muteAsked_[a->second];
        if (at > 0 && now_ - at < 5.0) continue;
        at = now_;
        ask[n++] = a->second;
    }
    if (n) relaySend(R_MUTECODE, ask, 4 * n);
}

uint32_t Net::roomHostVip() const {
    if (!online_ || !vip_) return 0;
    if (mode_ == Mode::Host) return vip_;
    if (mode_ == Mode::Client) return peerIp_;
    return 0;
}

void Net::reportMatch(int winner, const MatchStats st[2], const uint8_t score[4], int mode, int modeOld) {
    // (a match taken over from another host: our tally only has its end, so careers don't count it)
    if (mode_ != Mode::Host || resumed_ || !online_ || !vip_ || np_ != 2 || winner < 0 || winner > 1 || !slot_[0] || !slot_[1]) return;
    uint8_t b[39];
    b[33] = (uint8_t)std::max(0, std::min(2, modeOld));   // (relays before 0.3.8 read the first 33 bytes)
    std::memcpy(b + 34, &st[0].returnHits, 2);         // (0.3.9: the points from returns; older relays: 34 bytes)
    std::memcpy(b + 36, &st[1].returnHits, 2);
    // (THE EFFORT CARD, 0.3.30; the owner, 2026-12-12: the mode with LESSER and HARDER, read by relays from 0.3.30;
    // older relays read 38 bytes and file the match by byte 33, the mode as they know it)
    b[38] = (uint8_t)std::max(0, std::min(4, mode));
    std::memcpy(b + 29, score, 4);
    b[0] = (uint8_t)winner;
    for (int k = 0; k < 2; ++k) {
        const uint16_t v[7] = {st[k].throws, st[k].onTarget, st[k].hits, st[k].blocks, st[k].faced, st[k].catches,
                               (uint16_t)std::min(6000.f, std::max(0.f, st[k].topSpeed * 100.f))};
        std::memcpy(b + 1 + 14 * k, v, 14);
    }
    relaySend(R_MATCH, b, sizeof b);
    LOGI("stats: match reported (winner slot %d, mode %d, as before 0.3.30 %d)", winner, mode, modeOld);
}

void Net::confirmMatch(int winner, const uint8_t score[4]) {
    if (mode_ != Mode::Client || !online_ || !vip_ || !peerIp_ || winner < 0 || winner > 1) return;
    uint8_t b[9];
    std::memcpy(b, &peerIp_, 4);
    b[4] = (uint8_t)winner;
    std::memcpy(b + 5, score, 4);
    relaySend(R_CONFIRM, b, sizeof b);
    LOGI("stats: match confirmed (winner slot %d)", winner);
}

bool Net::readCrowd(const uint8_t* p, const uint8_t* e, CrowdInfo& c, double now) {
    if (e - p < 12) return false;
    uint16_t v[3], w[2];
    std::memcpy(v, p, 6); std::memcpy(w, p + 8, 4);
    c.fans = v[0]; c.cheers[0] = v[1]; c.cheers[1] = v[2];
    c.hype[0] = std::min<int>(100, p[6]); c.hype[1] = std::min<int>(100, p[7]);
    c.waves[0] = w[0]; c.waves[1] = w[1];
    c.at = now;
    return true;
}

const CrowdInfo* Net::crowd(uint32_t hostIp) const {
    const CrowdInfo* c = nullptr;
    if (mode_ == Mode::Spectate) { for (const SpecMatch& m : matches_) if (m.ip == hostIp) c = &m.crowd; }
    else if (inRoom()) c = &crowd_;
    return c && now_ - c->at < 3.0 ? c : nullptr;
}

void Net::submitTraining(int lessonId, float seconds, int successes, int attempts) {
    if (lessonId < 1 || lessonId > 255 || successes < 0 || attempts < 1) return;
    std::vector<uint8_t> b(8);
    b[0] = (uint8_t)lessonId; b[1] = 1;
    const uint32_t ms = (uint32_t)std::max(0.f, std::min(3600.f, seconds) * 1000.f);
    std::memcpy(&b[2], &ms, 4);
    b[6] = (uint8_t)std::min(255, successes); b[7] = (uint8_t)std::min(255, attempts);
    for (const auto& q : trainQ_) if (q == b) return;
    trainQ_.push_back(b);
}

void Net::requestBoard(int lessonId, int kind) {
    const uint8_t b[2] = {(uint8_t)lessonId, (uint8_t)(kind ? 1 : 0)};
    relaySend(R_BOARDREQ, b, 2);
}

// SOUND STUDIO (0.3.16): one vote per player key and sound. Kept until the community server can take it (with our
// key): the studio's moment is a TRAINING lesson, which doesn't talk to the server, so a vote sent at once went to a
// server that had let the connection go (owner's test, 2026-11-06). The latest vote for a sound replaces one waiting
bool Net::sendSoundVote(const std::string& file, int vote) {
    if (file.empty() || file.size() > 64) return false;
    soundQ_[file] = vote < 0 ? -1 : vote > 0 ? 1 : 0;
    return true;
}
bool Net::pendingSoundVote(const std::string& file, int& vote) const {
    auto it = soundQ_.find(file);
    if (it == soundQ_.end()) return false;
    vote = it->second;
    return true;
}

const Net::Board* Net::board(int lessonId, int kind) const {
    for (const Board& x : boards_) if (x.lesson == lessonId && x.kind == kind) return &x;
    return nullptr;
}

void Net::requestMyStats() { relaySend(R_MYSTATS, nullptr, 0); }
// MOVE MY STATS (0.3.32): a code for our key from the server, or a code from another install sent for its key
void Net::requestMoveCode() { moveCode_[0] = 0; moveState_ = 1; moveAsked_ = now_; relaySend(R_MOVECODE, nullptr, 0); }
void Net::sendMoveCode(const char* code) {
    uint8_t b[6] = {};
    for (int i = 0; i < 6 && code[i]; ++i) b[i] = (uint8_t)code[i];
    moveResult_ = -1; moveState_ = 2; moveAsked_ = now_;
    relaySend(R_MOVEKEY, b, 6);
}
int Net::moveState() const {   // (an old server never answers: after 6 s, 5 = the server can't)
    return (moveState_ == 1 || moveState_ == 2) && now_ - moveAsked_ > 6.0 ? 5 : moveState_;
}
void Net::deleteMyStats() { relaySend(R_DELETE, nullptr, 0); LOGI("stats: delete requested"); }

void Net::requestStats(uint32_t hostVip) {
    if (hostVip) relaySend(R_STATSREQ, &hostVip, 4);
}

bool Net::statsFor(uint32_t hostVip, CareerStats out[2]) const {
    if (!hostVip || hostVip != statsHost_) return false;
    out[0] = stats_[0]; out[1] = stats_[1];
    return true;
}

void Net::relayHello() {
    uint8_t b[38 + 16] = {};   // then this build's version (length + ASCII; relays before 0.3.11 ignore it)
    std::memcpy(b, &kRelayMagic, 4); b[4] = R_HELLO;   // token: zeros
    b[21] = kVersion;
    std::memcpy(b + 22, name_, 16);
    b[38] = (uint8_t)std::strlen(app_);
    std::memcpy(b + 39, app_, b[38]);
    rawSend(b, sizeof b, serverIp_, serverPort_);
    lastHello_ = now_ > 0 ? now_ : monoNow();
}

bool Net::goOnline(const char* hostPort) {
    char host[64] = {};
    std::snprintf(host, sizeof host, "%s", hostPort ? hostPort : "");
    uint16_t port = kRelayPort;
    if (char* c = std::strrchr(host, ':')) { *c = 0; port = (uint16_t)std::atoi(c + 1); }
    for (char* c = host; *c; ++c) if (*c >= 'A' && *c <= 'Z') *c += 32;   // typed upper-case in VR
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET; hints.ai_socktype = SOCK_DGRAM;
    if (!host[0] || getaddrinfo(host, nullptr, &hints, &res) != 0 || !res) { notice("SERVER NOT FOUND"); return false; }
    serverIp_ = ((sockaddr_in*)res->ai_addr)->sin_addr.s_addr;
    freeaddrinfo(res);
    leave();
    games_.clear();
    serverPort_ = port ? port : kRelayPort;
    std::snprintf(serverName_, sizeof serverName_, "%s", hostPort);
    online_ = true; vip_ = 0; lastRelayHeard_ = now_;
    lastExchange_ = monoNow();   // (a pause before this isn't sleep through a session: exchange()'s gap counts from the hello)
    relayHello();
    LOGI("net: going online via %s", serverName_);
    return true;
}

void Net::goOffline() {
    if (!online_) return;
    leave();
    uint8_t b[21] = {};
    std::memcpy(b, &kRelayMagic, 4); b[4] = R_BYE; std::memcpy(b + 5, token_, 16);
    rawSend(b, sizeof b, serverIp_, serverPort_);
    online_ = false; vip_ = 0; games_.clear();
    LOGI("net: back on the LAN");
}

void Net::setName(const char* n) {
    std::snprintf(name_, sizeof name_, "%s", n && *n ? n : "QUEST");
    for (char* c = name_; *c; ++c) if (*c >= 'a' && *c <= 'z') *c -= 32;   // HUD font is upper-case only
    if (!inherited_) std::memcpy(roomName_, name_, sizeof roomName_);        // (our room has our name)
    if (online_ && serverIp_) relayHello();   // the relay knows us by name (its log, player reports)
}

void Net::setAppVersion(const char* v) {
    std::snprintf(app_, sizeof app_, "%s", v ? v : "");
}

int Net::versionNumber(const char* v) {
    int part[3] = {0, 0, 0}, k = 0;
    for (const char* c = v ? v : ""; *c && k < 3; ++c) {
        if (*c >= '0' && *c <= '9') part[k] = std::min(999, part[k] * 10 + (*c - '0'));
        else if (*c == '.') ++k;
        else break;
    }
    return part[0] * 1000000 + part[1] * 1000 + part[2];
}

int Net::matchVersion() const {
    if (mode_ != Mode::Host) return Tunables::kVerAll;
    int v = Tunables::kVerAll;
    for (int p = 0; p < np_ && p < kMaxPlayers; ++p) {
        if (!slot_[p]) continue;   // (empty, or a bot: ours)
        for (const Member& m : members_)
            if (m.id == slot_[p] && !m.local) v = std::min(v, m.ver);
    }
    return v;
}

std::vector<LanGame> Net::games() const {
    std::vector<LanGame> out;
    for (const LanGame& g : games_) if (now_ - g.seen < 2.0) out.push_back(g);
    return out;
}

void Net::notice(const char* msg) { std::snprintf(notice_, sizeof notice_, "%s", msg); noticeUntil_ = now_ + 5.0; }
const char* Net::noticeText() const { return now_ < noticeUntil_ ? notice_ : nullptr; }

void Net::host() {
    leave();
    mode_ = Mode::Host; peerIp_ = 0; peerSeen_ = 0; lastBeacon_ = 0;
    members_.clear();
    Member me;
    me.id = session_; me.local = true; me.seen = now_; me.active = now_;
    members_.push_back(me);
    std::memcpy(roomName_, name_, sizeof roomName_);
    prevHost_ = 0; resumeWait_ = 0; resumed_ = false;
    for (uint32_t& s : slot_) s = 0;   // the host starts in the room's waiting area too: JOIN QUEUE to play (owner request)
    oneFixed_ = false;
    queue_.clear();
    rotateAt_ = 0;
    hostRoomInfo();
    notice("ROOM OPEN - JOIN THE QUEUE TO PLAY");
    LOGI("net: hosting as \"%s\"", name_);
}

void Net::join(uint32_t ip, bool play) {
    leave();
    mode_ = Mode::Client; peerIp_ = ip; peerSeen_ = now_; lastRecvSeq_ = 0; lastRoomSeq_ = 0;
    peerSession_ = 0;
    for (const LanGame& lg : games_) if (lg.ip == ip) peerSession_ = lg.session;
    lastEventId_ = 0; pendingEvents_.clear(); resetStats();
    room_ = RoomInfo();
    takers_.clear();
    joinPlay_ = play;
    joinRules_ = true;
    sendJoin(play);
    LOGI("net: joining host %s (%s)", ipStr(ip), play ? "play" : "room");
}

void Net::leave() {
    if (mode_ == Mode::Client && peerIp_) {   // tell the host right away
        Writer w; header(w, MSG_LEAVE, session_, 0);
        sendTo(w.b.data(), (int)w.b.size(), peerIp_, kPort);
    }
    if (mode_ == Mode::Host) {                // people still here: the room goes on with the next host (HOST HANDOFF)
        uint32_t next = 0;   // (someone who is here: not one still finding a room we took over)
        for (const Member& m : members_) if (!m.local && m.back && !next) next = m.id;
        if (next) handOver(next, false);
        else closeRoom();
    }
    if (mode_ == Mode::Host || mode_ == Mode::Client || mode_ == Mode::Spectate) LOGI("net: offline");
    stepDown();
    dropRoom(nullptr);
    matches_.clear();
}

void Net::closeRoom() {   // host: tell everyone in the room the arena is closing
    Writer w; header(w, MSG_LEAVE, session_, 0);
    for (const Member& m : members_) if (!m.local) sendTo(w.b.data(), (int)w.b.size(), m.ip, kPort);
}

void Net::spectate() {
    leave();
    mode_ = Mode::Spectate;
    matches_.clear();
    lastSpectatePing_ = 0;
    LOGI("net: spectating");
}

void Net::toggleLan() {
    if (mode_ == Mode::Offline) { mode_ = Mode::Searching; searchStart_ = monoNow(); peerSeen_ = 0; LOGI("net: searching for host"); }
    else leave();
}

// QUEUE with 2: leave the tank (older hosts read it as a queue request, which does nothing for a tank player)
void Net::forfeit() {
    if (mode_ == Mode::Client) {
        Writer w; header(w, MSG_QUEUE, session_, 0); w.put<uint8_t>(2);
        sendTo(w.b.data(), (int)w.b.size(), peerIp_, kPort);
    } else if (mode_ == Mode::Host) {
        forfeit_ = session_;
    }
    LOGI("net: forfeit");
}

void Net::queue(bool want) {
    if (mode_ == Mode::Client) {
        Writer w; header(w, MSG_QUEUE, session_, 0); w.put<uint8_t>(want ? 1 : 0);
        sendTo(w.b.data(), (int)w.b.size(), peerIp_, kPort);
    } else if (mode_ == Mode::Host) {
        auto it = std::find(queue_.begin(), queue_.end(), session_);
        if (want && it == queue_.end() && !inTank(session_) && (int)queue_.size() < np_) queue_.push_back(session_);
        if (!want && it != queue_.end()) queue_.erase(it);
        hostRoomInfo();   // the tank fills on the next exchange
    }
}

int Net::localSlot() const {
    if (mode_ == Mode::Host) { for (int p = 0; p < kMaxPlayers; ++p) if (slot_[p] == session_) return p; return -1; }
    if (mode_ == Mode::Client) { for (int p = 0; p < kMaxPlayers; ++p) if (room_.slot[p] == session_) return p; return -1; }
    return 0;
}

int Net::localQueuePos() const {
    for (const RoomInfo::Member& m : room_.members) if (m.id == session_) return m.queuePos;
    return -1;
}

int Net::localSpot() const {
    for (const RoomInfo::Member& m : room_.members) if (m.id == session_) return m.spot;
    return 0;
}

bool Net::slotFilled(int p) const {
    if (!inRoom()) return true;
    return room_.slot[p] != 0 || room_.isBot(p);
}

const char* Net::status() const {
    const char* where = online_ ? "ONLINE" : "LAN";
    switch (mode_) {
    case Mode::Offline: return "PRACTICE VS BOT";
    case Mode::Searching: return "SEARCHING LAN...";
    case Mode::Spectate: return "SPECTATING";
    case Mode::Host:
    case Mode::Client: {
        if (mode_ == Mode::Client && migrating_) { snprintf(status_, sizeof status_, "%s - CHANGING HOST", where); return status_; }
        if (mode_ == Mode::Client && !peerConnected()) { snprintf(status_, sizeof status_, "%s - HOST NOT RESPONDING", where); return status_; }
        int s = localSlot(), q = localQueuePos();
        int waiting = 0;
        for (const RoomInfo::Member& m : room_.members) waiting += m.role == RoomInfo::WAITING;
        int others = 0;
        for (int p = 0; p < kMaxPlayers; ++p) others += p != s && room_.slot[p];
        if (s >= 0 && np_ == 4) snprintf(status_, sizeof status_, "%s %s - %s%s", where, mode_ == Mode::Host ? "HOST" : "ARENA",
                                         expRoom_ == ROOM_BLITZ ? "FIREBALL BLITZ" : "FOUR CORNERS",
                                         waiting ? " - PLAYERS WAITING" : "");
        else if (s >= 0) snprintf(status_, sizeof status_, "%s %s - %s%s", where, mode_ == Mode::Host ? "HOST" : "ARENA",
                             others ? "VS PLAYER" : room_.bot ? "VS BOT" : "WAITING FOR AN OPPONENT",
                             waiting ? " - PLAYERS WAITING" : "");
        else if (q >= 0) snprintf(status_, sizeof status_, "%s - QUEUED %s", where, q == 0 ? "NEXT" : q == 1 ? "SECOND" : q == 2 ? "THIRD" : "FOURTH");
        else snprintf(status_, sizeof status_, "%s - WAITING OUTSIDE THE TANK", where);
        return status_;
    }
    }
    return "";
}

// ------------------------------------------------------------------ snapshot
static void writeState(Writer& w, const Game& g) {
    w.put<uint8_t>((uint8_t)g.match); w.put(g.stateTimer); w.put(g.roundClock); w.put<int16_t>((int16_t)g.round);
    w.put<int8_t>((int8_t)g.lastRoundWinner); w.put<int8_t>((int8_t)g.matchWinner); w.put<uint8_t>(g.overtime); w.put<uint8_t>(g.tun.advanced);
    // the rules: MATCH OPTIONS, and (0.3.12) the EXPERIMENTAL room, its players and teams
    w.put<uint8_t>(g.tun.shields); w.put<int8_t>((int8_t)g.tun.knuckleMode); w.put<float>(g.tun.basicMatchTime);
    w.put<float>(g.tun.advancedRoundTime);
    w.put<uint8_t>(g.tun.experimental); w.put<uint8_t>((uint8_t)g.tun.expRoom); w.put<uint8_t>((uint8_t)g.np);
    w.put<uint8_t>((uint8_t)g.tun.teamMode); w.put<uint8_t>((uint8_t)g.tun.theOne);
    for (int p = 0; p < g.np; ++p) {
        const PlayerState& s = g.pl[p];
        writeTankInput(w, s.in);
        w.put<uint8_t>((s.hands[0].shieldUp ? 1 : 0) | (s.hands[1].shieldUp ? 2 : 0) | (s.hands[0].knuckleUp ? 4 : 0) |
                       (s.hands[1].knuckleUp ? 8 : 0) | (s.ball.charged ? 16 : 0) | (s.ball.scored ? 32 : 0) | (s.isBot ? 64 : 0) |
                       (s.ready ? 128 : 0));   // (READY UP, 0.3.14)
        w.put<int16_t>((int16_t)s.score); w.put<uint8_t>((uint8_t)s.roundWins); w.put<uint8_t>((uint8_t)s.strikesAgainst);
        w.put<uint8_t>((uint8_t)s.strikesFor);
        w.put<uint8_t>((uint8_t)s.ball.state); w.put(s.ball.pos); w.put(s.ball.vel); w.put<int8_t>((int8_t)s.ball.heldHand);
        w.put<int8_t>((int8_t)s.ball.instigator); w.put(s.ball.scale);
    }
    if (g.tun.experimental && g.tun.expRoom == ROOM_BLITZ) {
        // FIREBALL BLITZ: everyone's health, who started and who stands in the ring, when it closes, its options, and the
        // fireballs in the room (centimetres and centimetres a second: a full room of them fits the relay's 1200 bytes)
        for (int p = 0; p < g.np; ++p) w.put<uint8_t>((uint8_t)std::max(0, std::min(255, g.pl[p].health)));
        w.put<uint8_t>(g.startMask); w.put<uint8_t>(g.ringMask);
        w.put<int16_t>((int16_t)(g.ringCloseAt < 0 ? -1 : std::lround(std::max(0.f, g.ringCloseAt - g.now) * 100.f)));
        w.put<uint8_t>((uint8_t)g.tun.health); w.put<uint8_t>((uint8_t)g.tun.fireBalls);
        auto cm = [](float v) { return (int16_t)std::max(-32000L, std::min(32000L, std::lround(v * 100.f))); };
        for (int p = 0; p < g.np; ++p) {
            uint8_t m = 0;
            for (int k = 0; k < Game::kMaxFire; ++k) m |= g.fire[p][k].state == BallState::Flying ? (uint8_t)(1u << k) : 0;
            w.put<uint8_t>(m);
            for (int k = 0; k < Game::kMaxFire; ++k) {
                const Ball& f = g.fire[p][k];
                if (f.state != BallState::Flying) continue;
                w.put<int16_t>(cm(f.pos.x)); w.put<int16_t>(cm(f.pos.y)); w.put<int16_t>(cm(f.pos.z));
                w.put<int16_t>(cm(f.vel.x)); w.put<int16_t>(cm(f.vel.y)); w.put<int16_t>(cm(f.vel.z));
                w.put<int8_t>((int8_t)f.instigator);
            }
        }
    }
    // (0.3.14) the two players' shot clocks, tenths of a second, for the ring round each launchpad; builds before it
    // stop reading before them
    if (g.np == 2)
        for (int p = 0; p < 2; ++p) w.put<uint8_t>((uint8_t)std::max(0L, std::min(255L, std::lround(g.pl[p].shotClock * 10.f))));
    // (0.3.15, BALL LOOK-AHEAD) what a player who isn't hosting needs to fly the balls on as the host will: each ball's
    // spin (hundredths of a rad/s; curves), its bounces and whether it is fouled / going home. Older builds stop before it
    if (g.np == 2)
        for (int p = 0; p < 2; ++p) {
            const Ball& b = g.pl[p].ball;
            for (float v : {b.spin.x, b.spin.y, b.spin.z}) w.put<int16_t>((int16_t)std::max(-32000L, std::min(32000L, std::lround(v * 100.f))));
            w.put<uint8_t>((uint8_t)((b.fouled ? 1 : 0) | (b.homing ? 2 : 0) | (std::min(b.bounces, 63) << 2)));
        }
    if (g.np == 2) w.put<float>(g.now);   // (... and the host's game clock: how far to look ahead, steady)
    // (the rules this match plays: an option an older player's game lacks goes out at regulation, FAIR MATCHES)
    // (0.3.19: STRIKE SPEED; RETURNS ONLY, 0.3.32, goes out as REGULATION here and in THE CLASSIC BALL's byte, below)
    if (g.np == 2) w.put<uint8_t>((uint8_t)(g.tun.strikeSpeedNow() >= 3 ? 0 : g.tun.strikeSpeedNow()));
    if (g.np == 2) w.put<int8_t>((int8_t)g.tun.foulShiftNow());       // (0.3.20: FOUL LINE)
    if (g.np == 2)   // (0.3.21, ROOMS AND THEIR OPTIONS: MAIDEN, AIM ASSIST's step, STRIKE ZONE, BALL GROWTH, as they play)
        w.put<uint8_t>((uint8_t)((g.tun.maidenNow() ? 1 : 0) | (g.tun.aimAssistNow() << 1) | (g.tun.strikeZoneNow() << 3) |
                                 (std::min(3, g.tun.ballGrowthNow()) << 5)));   // (CLASSIC, 0.3.32: REGULATION here, its own below)
    if (g.np == 2) w.put<uint8_t>((uint8_t)g.tun.roundsToWinNow());   // (0.3.21: ROUNDS, rounds to win: BEST OF 1 to 9)
    if (g.np == 2) w.put<uint8_t>((uint8_t)g.tun.shieldSizeNow());    // (0.3.21: SHIELD SIZE, 0 regulation .. 4 double)
    if (g.np == 2) w.put<uint8_t>((uint8_t)(g.tun.ballFeel & BALL_FEEL_ALL));   // (0.3.21: BALL FEEL, BALL_* bits)
    // (0.3.22, BOUNCES: WALLS, WALL GRIP and BANK ASSIST as they play; with BANK ASSIST, each ball's turn still to come,
    // so a player looking ahead turns it as the host will)
    if (g.np == 2) {   // (0.3.27: bit 4 CLASSIC, bit 5 CURVE ASSIST, bit 6 AIM OFF WALLS; older builds read bits 0 to 3)
        const int bank = g.tun.bankAssistNow();
        w.put<uint8_t>((uint8_t)((g.tun.wallsLivelyNow() ? 1 : 0) | (g.tun.wallGripNow() ? 2 : 0) | (bank << 2) |
                                 (g.tun.wallsClassicNow() ? 16 : 0) | (g.tun.curveAssistNow() ? 32 : 0) |
                                 (g.tun.aimOffWallsNow() ? 64 : 0) | (g.tun.aimSharpNow() ? 128 : 0)));   // (bit 7 SHARP, 0.3.33)
        if (bank > 0)
            for (int p = 0; p < 2; ++p) {
                const Ball& b = g.pl[p].ball;
                w.put<uint8_t>(b.bankAimPending ? 1 : 0);
                for (float v : {b.bankTurn.x, b.bankTurn.y, b.bankTurn.z})   // (ten-thousandths of a radian)
                    w.put<int16_t>((int16_t)std::max(-32000L, std::min(32000L, std::lround(v * 10000.f))));
            }
    }
    w.put<uint8_t>(g.tun.palmHoldNow() ? 1 : 0);   // (0.3.22, any room: THE BALL IN THE LEFT PALM, as this match plays it)
    // (0.3.24, BALL LOOK-AHEAD with four players: FOUR CORNERS) what two-player rooms have sent since 0.3.15, for all
    // four balls: each one's spin, bounces and whether it is fouled / going home, and the host's game clock. After the
    // last byte older builds read, so they stop before it (FIREBALL BLITZ: not yet; its fireballs fill the packet)
    if (g.np == 4 && !(g.tun.experimental && g.tun.expRoom == ROOM_BLITZ)) {
        for (int p = 0; p < 4; ++p) {
            const Ball& b = g.pl[p].ball;
            for (float v : {b.spin.x, b.spin.y, b.spin.z}) w.put<int16_t>((int16_t)std::max(-32000L, std::min(32000L, std::lround(v * 100.f))));
            w.put<uint8_t>((uint8_t)((b.fouled ? 1 : 0) | (b.homing ? 2 : 0) | (std::min(b.bounces, 63) << 2)));
        }
        w.put<float>(g.now);
    }
    // (0.3.24, BALL LOOK-AHEAD in FIREBALL BLITZ) each flying fireball's spin round the up axis (quarter rad/s: what
    // curves it along the floor) and its bounces (it goes out at fireBounces), in the order of the fireballs above,
    // then the host's game clock: 28 bytes with twelve (1176 of the relay's 1200 with a full event log)
    if (g.tun.experimental && g.tun.expRoom == ROOM_BLITZ) {
        for (int p = 0; p < g.np; ++p)
            for (int k = 0; k < Game::kMaxFire; ++k) {
                const Ball& f = g.fire[p][k];
                if (f.state != BallState::Flying) continue;
                w.put<int8_t>((int8_t)std::max(-127L, std::min(127L, std::lround(f.spin.y * 4.f))));
                w.put<uint8_t>((uint8_t)std::max(0, std::min(255, f.bounces)));
            }
        w.put<float>(g.now);
        // (0.3.24, FIREBALL BLITZ in teams) the teams the room plays: 0 everyone for themselves, 1 2 v 2, 2 3 v 1 (with
        // an older player in it, everyone for themselves). The byte before it, the room's own TEAMS, an older host sends
        // for every room, FIREBALL BLITZ too, where it never played: so only this one says FIREBALL BLITZ plays in teams
        w.put<uint8_t>((uint8_t)g.teamsNow());
    }
    // (0.3.25, THROW POWER and KNUCKLE RETURNS) as this match plays them, so a player looking ahead throws and punches
    // as the host will. After the last byte 0.3.24 reads in these rooms (the SQUARE, DIAMOND: THE BALL IN THE LEFT PALM;
    // FOUR CORNERS: the host's clock), so older builds stop before it; never in FIREBALL BLITZ
    // (0.3.26, FULL EFFORT: bits 2 and 3 of the same byte; 0.3.25 reads bits 0 and 1 only, NATURAL and PUNCH: what a
    // FULL EFFORT host would play with them in it)
    // (0.3.29, THE PICKUP: bit 6, the ball off the spawner only near the palm, as this match plays it (with every
    // player on 0.3.29); older builds read bits 0 to 5, and with one in the match it plays the old way anyway)
    if (g.tun.feelRoom())
        w.put<uint8_t>((uint8_t)((g.tun.naturalThrowNow() ? 1 : 0) | (g.tun.punchReturnsNow() ? 2 : 0) | (g.tun.fullThrowNow() ? 4 : 0) |
                                 (g.tun.fullPunchNow() ? 8 : 0) | (g.tun.firmThrowNow() ? 16 : 0) | (g.tun.maxPunchNow() ? 32 : 0) |
                                 (g.tun.pickupCloseNow() ? 64 : 0)));
    // (0.3.26, BOUNCES IN FOUR CORNERS with four players: WALLS, WALL GRIP and BANK ASSIST as they play, and with BANK
    // ASSIST each ball's turn still to come, as two-player rooms have sent since 0.3.22. After the byte above, the last
    // 0.3.25 reads in FOUR CORNERS, so older builds stop before it; two players: the two-player rooms' own, above)
    if (g.np == 4 && g.tun.cornersBounceRoom()) {
        const int bank = g.tun.bankAssistNow();
        w.put<uint8_t>((uint8_t)((g.tun.wallsLivelyNow() ? 1 : 0) | (g.tun.wallGripNow() ? 2 : 0) | (bank << 2) |
                                 (g.tun.wallsClassicNow() ? 16 : 0) | (g.tun.curveAssistNow() ? 32 : 0) |
                                 (g.tun.aimOffWallsNow() ? 64 : 0) | (g.tun.aimSharpNow() ? 128 : 0)));   // (bit 7 SHARP, 0.3.33)
        if (bank > 0)
            for (int p = 0; p < 4; ++p) {
                const Ball& b = g.pl[p].ball;
                w.put<uint8_t>(b.bankAimPending ? 1 : 0);
                for (float v : {b.bankTurn.x, b.bankTurn.y, b.bankTurn.z})   // (ten-thousandths of a radian)
                    w.put<int16_t>((int16_t)std::max(-32000L, std::min(32000L, std::lround(v * 10000.f))));
            }
    }
    // (0.3.26, AIR GUITAR's guitar for everyone at the arena, the owner 2026-11-24: "send the celebration to guests so
    // they see the guitar"): which bots hold it (bits 0-3) and how far it has come to their hands (bits 4-7, fifteenths;
    // the winners' come together). The last byte of every room's snapshot: older builds stop before it, and from an
    // older host there is none: its bot plays with empty hands, as it did
    {
        uint8_t held = 0;
        float most = 0;
        for (int p = 0; p < g.np; ++p)
            if (g.pl[p].isBot && g.pl[p].botProp > 0) { held |= (uint8_t)(1u << p); most = std::max(most, g.pl[p].botProp); }
        const int step = held ? std::max(1, std::min(15, (int)std::ceil(most * 15.f))) : 0;
        w.put<uint8_t>((uint8_t)(held | (step << 4)));
    }
    // (0.3.27, THE GUTTER as this match plays it: 0 none, 1 to 3 its size; after the guitar's byte, so 0.3.26 stops
    // before it, and with a 0.3.26 player in the match it is 0 anyway)
    w.put<uint8_t>((uint8_t)g.tun.gutterNow());
    // (0.3.27, THE ROPE's rope, as the guitar's byte: which bots turn one (bits 0-3) and how far it has come to their
    // hands (bits 4-7, fifteenths). After THE GUTTER's: older builds stop before it; an older host: none)
    {
        uint8_t held = 0;
        float most = 0;
        for (int p = 0; p < g.np; ++p)
            if (g.pl[p].isBot && g.pl[p].botRope > 0) { held |= (uint8_t)(1u << p); most = std::max(most, g.pl[p].botRope); }
        const int step = held ? std::max(1, std::min(15, (int)std::ceil(most * 15.f))) : 0;
        w.put<uint8_t>((uint8_t)(held | (step << 4)));
    }
    // (0.3.29, BARE HANDS: the players the hands rules play for (bits 0-3), as the host plays them, so a guest looks
    // ahead as it will. After THE ROPE's byte: older builds stop before it; an older host: none)
    {
        uint8_t on = 0;
        for (int p = 0; p < g.np && p < 4; ++p)
            if (g.pl[p].onHands) on |= (uint8_t)(1u << p);
        w.put<uint8_t>(on);
    }
    // (0.3.30, APPLY NOW & START NEW MATCH: the host's count of matches ended for new rules. After BARE HANDS' byte:
    // older builds stop before it, and see only the match starting again)
    w.put<uint8_t>(g.rulesRestarts);
    // (0.3.32, THE CLASSIC BALL as this match plays it: bit 0 BALL GROWTH: CLASSIC, bit 1 STRIKES: RETURNS ONLY, bit 2
    // RETURNS: HOMING. After the restarts' byte: older builds stop before it, and with an older player in the match
    // every bit is 0 anyway (FAIR MATCHES)). (0.3.33: bit 3 KNUCKLE RETURNS: CLASSIC, REGULATION in the byte above;
    // bits 4 to 7 each player's ball JUGGLING. 0.3.32 reads bits 0 to 2)
    uint8_t jug = 0;
    for (int p = 0; p < g.np && p < 4; ++p)
        if (g.pl[p].ball.juggling) jug |= (uint8_t)(16u << p);
    w.put<uint8_t>((uint8_t)((g.tun.ballGrowthNow() == 4 ? 1 : 0) | (g.tun.strikeSpeedNow() == 3 ? 2 : 0) |
                             (g.tun.returnsHomingNow() ? 4 : 0) | (g.tun.classicDeflectNow() ? 8 : 0) | jug));
    // (0.3.33, THE CLASSIC THROW: bit 0 THROW POWER: CLASSIC, bit 1 STRIKES: THROWS AND RETURNS. After the classic
    // ball's byte: older builds stop before it)
    w.put<uint8_t>((uint8_t)((g.tun.classicThrowNow() ? 1 : 0) | (g.tun.strikeSpeedNow() == 4 ? 2 : 0)));
    // (0.3.33, EVERYONE'S OWN CONTROLLER: each player's kind of controller, half a byte each, as both hands hold the same.
    // After the classic throw's byte: older builds stop before it)
    {
        uint8_t two[2] = {0, 0};
        for (int p = 0; p < g.np && p < 4; ++p) {
            const HandInput* h = g.pl[p].in.hand;
            const int k = h[1].tracked && !h[1].bare && h[1].ctl ? h[1].ctl : h[0].tracked && !h[0].bare ? h[0].ctl : 0;
            two[p >> 1] |= (uint8_t)(ctlkind::valid(k) << (4 * (p & 1)));
        }
        for (int i = 0; i < (g.np + 1) / 2; ++i) w.put<uint8_t>(two[i]);
    }
}

// Events ride at the front of every STATE packet: the last ~0.3 s of events with consecutive ids, so a lost or
// overtaken snapshot does not drop a throw / hit; the client keeps only ids it has not seen.
static void writeEvents(Writer& w, const std::deque<Net::SentEvent>& log) {
    uint8_t n = (uint8_t)std::min<size_t>(log.size(), 24);
    size_t first = log.size() - n;
    w.put<uint32_t>(n ? log[first].id : 0); w.put(n);
    for (size_t i = first; i < log.size(); ++i) {
        const GameEvent& e = log[i].e;
        w.put<uint8_t>((uint8_t)e.type); w.put<int8_t>((int8_t)e.player); w.put<int8_t>((int8_t)e.hand); w.put(e.pos); w.put(e.value);
    }
}

static bool readState(Reader& r, Game& g, int localIndex) {
    g.match = (MatchState)r.get<uint8_t>(); g.stateTimer = r.get<float>(); g.roundClock = r.get<float>(); g.round = r.get<int16_t>();
    g.lastRoundWinner = r.get<int8_t>(); g.matchWinner = r.get<int8_t>(); g.overtime = r.get<uint8_t>(); g.tun.advanced = r.get<uint8_t>();
    g.tun.shields = r.get<uint8_t>() != 0;
    g.tun.knuckleMode = std::max(-1, std::min(1, (int)r.get<int8_t>()));
    const float mt = r.get<float>(), rt = r.get<float>();
    if (std::isfinite(mt) && mt >= 0 && mt <= 3600) g.tun.basicMatchTime = mt;
    if (std::isfinite(rt) && rt >= 0 && rt <= 3600) g.tun.advancedRoundTime = rt;
    g.tun.experimental = r.get<uint8_t>() != 0;
    g.tun.expRoom = std::min<int>(r.get<uint8_t>(), kRooms - 1);
    const int np = r.get<uint8_t>() == 4 ? 4 : 2;
    g.tun.teamMode = std::min(2, (int)r.get<uint8_t>());
    g.tun.theOne = r.get<uint8_t>() & 3;
    if (!r.ok) return false;
    g.np = np;
    g.tun.players = np;
    for (int p = 0; p < np; ++p) {
        PlayerState& s = g.pl[p];
        PlayerInput in; readTankInput(r, in);
        if (p != localIndex) s.in = in;   // keep our own latest local poses for latency-free hands
        const uint8_t f = r.get<uint8_t>();
        s.hands[0].shieldUp = f & 1; s.hands[1].shieldUp = (f & 2) != 0; s.hands[0].knuckleUp = (f & 4) != 0; s.hands[1].knuckleUp = (f & 8) != 0;
        s.ball.charged = (f & 16) != 0; s.ball.scored = (f & 32) != 0; s.isBot = (f & 64) != 0; s.ready = (f & 128) != 0;
        s.score = r.get<int16_t>(); s.roundWins = r.get<uint8_t>(); s.strikesAgainst = r.get<uint8_t>(); s.strikesFor = r.get<uint8_t>();
        s.ball.state = (BallState)std::min<uint8_t>(r.get<uint8_t>(), (uint8_t)BallState::Returning);
        s.ball.pos = r.get<Vec3>(); s.ball.vel = r.get<Vec3>(); s.ball.heldHand = r.get<int8_t>();
        if (s.ball.heldHand < -1 || s.ball.heldHand > 1) s.ball.heldHand = -1;
        s.ball.instigator = r.get<int8_t>(); s.ball.scale = r.get<float>();
        if (!std::isfinite(s.ball.scale) || s.ball.scale < 0.1f || s.ball.scale > 10.f) s.ball.scale = 1.f;
    }
    if (g.tun.experimental && g.tun.expRoom == ROOM_BLITZ) {
        for (int p = 0; p < np; ++p) g.pl[p].health = r.get<uint8_t>();
        g.startMask = r.get<uint8_t>() & 15;
        const uint8_t ring = r.get<uint8_t>() & 15;
        const int16_t closeIn = r.get<int16_t>();
        g.ringCloseAt = closeIn < 0 ? -1.f : g.now + closeIn / 100.f;
        g.tun.health = std::max(1, std::min(10, (int)r.get<uint8_t>()));
        g.tun.fireBalls = std::max(1, std::min(4, (int)r.get<uint8_t>()));
        if (r.ok && ring != g.ringMask) { g.ringMask = ring; g.layoutRing(ring); }   // (the room's layout as the host has it)
        for (int p = 0; p < np && r.ok; ++p) {
            const uint8_t m = r.get<uint8_t>();
            for (int k = 0; k < Game::kMaxFire; ++k) {
                Ball& f = g.fire[p][k];
                if (!((m >> k) & 1)) { f.state = BallState::Dead; continue; }
                Vec3 pos, vel;
                pos.x = r.get<int16_t>() / 100.f; pos.y = r.get<int16_t>() / 100.f; pos.z = r.get<int16_t>() / 100.f;
                vel.x = r.get<int16_t>() / 100.f; vel.y = r.get<int16_t>() / 100.f; vel.z = r.get<int16_t>() / 100.f;
                f.instigator = r.get<int8_t>();
                f.state = BallState::Flying; f.pos = pos; f.vel = vel; f.scale = 1.f;
                f.spin = {}; f.bounces = 0; f.timer = 0;   // (hosts from 0.3.24 send the spin and bounces below)
                f.speedLimit = std::max(5.f, std::sqrt(vel.x * vel.x + vel.z * vel.z));   // (read ahead for its warning)
            }
        }
    } else if (g.ringMask) {   // out of FIREBALL BLITZ: everyone back to the room's own places (a spectator's copy of the
        // match kept the ring's, and its DIAMOND drew the platforms there, away from the players; owner, 2026-11-16)
        const Tunables def;
        for (int p = 0; p < kMaxPlayers; ++p) { g.tun.start[p] = def.start[p]; g.tun.spawner[p] = def.spawner[p]; }
        g.ringMask = 0;
    }
    if (np == 2 && r.ok && r.e - r.p >= 2)   // the shot clocks (hosts from 0.3.14)
        for (int p = 0; p < 2; ++p) g.pl[p].shotClock = r.get<uint8_t>() / 10.f;
    for (int p = 0; p < np; ++p) {   // (a ball's own speed: what flying it on keeps; snapshots carry its velocity)
        Ball& b = g.pl[p].ball;
        b.speedLimit = length(b.vel);
        b.spin = {};
        b.fouled = b.homing = false;
        b.bounces = 0;
    }
    if (np == 2 && r.ok && r.e - r.p >= 14)   // spin, bounces, fouled (hosts from 0.3.15: BALL LOOK-AHEAD)
        for (int p = 0; p < 2; ++p) {
            Ball& b = g.pl[p].ball;
            b.spin.x = r.get<int16_t>() / 100.f; b.spin.y = r.get<int16_t>() / 100.f; b.spin.z = r.get<int16_t>() / 100.f;
            const uint8_t f = r.get<uint8_t>();
            b.fouled = (f & 1) != 0; b.homing = (f & 2) != 0; b.bounces = f >> 2;
        }
    g.ahead.snapNow = -1.f;
    if (np == 2 && r.ok && r.e - r.p >= 4) {
        const float hn = r.get<float>();
        if (r.ok && std::isfinite(hn) && hn >= 0.f) g.ahead.snapNow = hn;
    }
    g.tun.strikeSpeed = 0;   // (STRIKE SPEED, hosts from 0.3.19; older hosts: regulation)
    if (np == 2 && r.ok && r.e - r.p >= 1) g.tun.strikeSpeed = std::min<int>(2, r.get<uint8_t>());
    g.tun.foulShift = 0;     // (FOUL LINE, hosts from 0.3.20; older hosts: where the arena has it)
    if (np == 2 && r.ok && r.e - r.p >= 1) g.tun.foulShift = std::max(-2, std::min<int>(2, r.get<int8_t>()));
    g.tun.maiden = false; g.tun.aimAssist = -1; g.tun.strikeZone = 1; g.tun.ballGrowth = 3;   // (ROOMS AND THEIR OPTIONS,
    if (np == 2 && r.ok && r.e - r.p >= 1) {                                                 // hosts from 0.3.21; older: the rules')
        const uint8_t o = r.get<uint8_t>();
        g.tun.maiden = (o & 1) != 0;
        g.tun.aimAssist = (o >> 1) & 3;
        g.tun.strikeZone = (o >> 3) & 3;   // (3 CLASSIC: hosts from 0.3.33, only with every game 0.3.33)
        g.tun.ballGrowth = (o >> 5) & 3;
    }
    g.tun.advancedRoundsToWin = 2;   // (ROUNDS, hosts from 0.3.21; older: BEST OF 3)
    if (np == 2 && r.ok && r.e - r.p >= 1) g.tun.advancedRoundsToWin = std::max(1, std::min<int>(5, r.get<uint8_t>()));
    g.tun.shieldSize = 0;   // (SHIELD SIZE, hosts from 0.3.21; older: regulation)
    if (np == 2 && r.ok && r.e - r.p >= 1) g.tun.shieldSize = std::min<int>(4, r.get<uint8_t>());
    // (BALL FEEL, hosts from 0.3.21: the host's ball for everyone at its arena; an older host sends none, and a guest
    // keeps its own: only how the ball looks and feels)
    if (np == 2 && r.ok && r.e - r.p >= 1) g.tun.ballFeel = r.get<uint8_t>() & BALL_FEEL_ALL;
    g.tun.wallsLively = g.tun.wallGrip = false; g.tun.bankAssist = 0;   // (BOUNCES, hosts from 0.3.22; older: STANDARD)
    g.tun.wallsClassic = g.tun.curveAssist = g.tun.aimOffWalls = g.tun.aimSharp = false;   // (CLASSIC, CURVE ASSIST, AIM OFF WALLS: hosts from 0.3.27)
    if (np == 2 && r.ok && r.e - r.p >= 1) {
        const uint8_t o = r.get<uint8_t>();
        g.tun.wallsLively = (o & 1) != 0;
        g.tun.wallGrip = (o & 2) != 0;
        g.tun.bankAssist = (o >> 2) & 3;
        g.tun.wallsClassic = (o & 16) != 0;
        g.tun.curveAssist = (o & 32) != 0;
        g.tun.aimOffWalls = (o & 64) != 0;
        g.tun.aimSharp = (o & 128) != 0;   // (0.3.33)
    }
    for (int p = 0; p < np && p < 2; ++p) {   // (BANK ASSIST: each ball's turn still to come, the host's)
        Ball& b = g.pl[p].ball;
        b.bankAimPending = false;
        b.bankTurn = {};
        if (np != 2 || g.tun.bankAssist == 0 || !r.ok) continue;
        b.bankAimPending = r.get<uint8_t>() != 0;
        b.bankTurn.x = r.get<int16_t>() * 0.0001f;
        b.bankTurn.y = r.get<int16_t>() * 0.0001f;
        b.bankTurn.z = r.get<int16_t>() * 0.0001f;
        const float most = 2.4f * 0.017453293f, turn = length(b.bankTurn);   // (never more than HIGH's 2.4 degrees)
        if (turn > most) b.bankTurn *= most / turn;
    }
    g.tun.palmHold = false;   // (THE BALL IN THE LEFT PALM, hosts from 0.3.22; older: the left hand's old point)
    if (r.ok && r.e - r.p >= 1) g.tun.palmHold = (r.get<uint8_t>() & 1) != 0;
    // (four players, hosts from 0.3.24: the balls' spin, bounces, fouls and the host's clock, so BALL LOOK-AHEAD can fly
    // them on; an older host sends none, and the look-ahead stands down there: Game::lookAhead)
    if (np == 4 && !(g.tun.experimental && g.tun.expRoom == ROOM_BLITZ) && r.ok && r.e - r.p >= 4 * 7 + 4) {
        for (int p = 0; p < 4; ++p) {
            Ball& b = g.pl[p].ball;
            b.spin.x = r.get<int16_t>() / 100.f; b.spin.y = r.get<int16_t>() / 100.f; b.spin.z = r.get<int16_t>() / 100.f;
            const uint8_t f = r.get<uint8_t>();
            b.fouled = (f & 1) != 0; b.homing = (f & 2) != 0; b.bounces = f >> 2;
        }
        const float hn = r.get<float>();
        if (r.ok && std::isfinite(hn) && hn >= 0.f) g.ahead.snapNow = hn;
    }
    // (FIREBALL BLITZ, hosts from 0.3.24: each flying fireball's spin and bounces, then the host's clock; without them,
    // and from an older host, the look-ahead stands down there)
    g.ahead.fireKnown = false;
    if (g.tun.experimental && g.tun.expRoom == ROOM_BLITZ) g.tun.blitzTeams = false;   // (teams: only as the host says, below)
    if (g.tun.experimental && g.tun.expRoom == ROOM_BLITZ && r.ok) {
        int flying = 0;
        for (int p = 0; p < np; ++p)
            for (int k = 0; k < Game::kMaxFire; ++k) flying += g.fire[p][k].state == BallState::Flying;
        if (r.e - r.p >= 2 * flying + 4) {
            for (int p = 0; p < np; ++p)
                for (int k = 0; k < Game::kMaxFire; ++k) {
                    Ball& f = g.fire[p][k];
                    if (f.state != BallState::Flying) continue;
                    f.spin = {0, r.get<int8_t>() * 0.25f, 0};
                    f.bounces = r.get<uint8_t>();
                }
            const float hn = r.get<float>();
            if (r.ok && std::isfinite(hn) && hn >= 0.f) { g.ahead.snapNow = hn; g.ahead.fireKnown = true; }
            if (r.ok && r.e - r.p >= 1) {   // (hosts from 0.3.24: the teams it plays)
                g.tun.teamMode = std::min(2, (int)r.get<uint8_t>());
                g.tun.blitzTeams = true;
            }
        }
    }
    // (THROW POWER and KNUCKLE RETURNS, hosts from 0.3.25, as the match plays them; an older host: regulation. THE
    // PICKUP, hosts from 0.3.29: the new way only with bit 6, so an older host, or an older player in the match, the old
    // way; FIREBALL BLITZ sends no byte: the new way, see Tunables::pickupOldWay)
    g.tun.throwPower = g.tun.knuckleReturns = 0;
    g.tun.pickupOldWay = g.tun.feelRoom();
    if (g.tun.feelRoom() && r.ok && r.e - r.p >= 1) {
        const uint8_t o = r.get<uint8_t>();
        g.tun.throwPower = (o & 1) ? ((o & 16) ? 3 : (o & 4) ? 2 : 1) : 0;   // (FULL EFFORT: hosts from 0.3.26; FIRM, 0.3.27)
        g.tun.knuckleReturns = (o & 2) ? ((o & 32) ? 3 : (o & 8) ? 2 : 1) : 0;   // (MAX EFFORT, 0.3.27)
        g.tun.pickupOldWay = !(o & 64);   // (THE PICKUP, hosts from 0.3.29)
    }
    // (BOUNCES IN FOUR CORNERS, four players, hosts from 0.3.26, as the match plays them; an older host: STANDARD)
    if (np == 4 && g.tun.cornersBounceRoom()) {
        for (int p = 0; p < 4; ++p) { g.pl[p].ball.bankAimPending = false; g.pl[p].ball.bankTurn = {}; }
        if (r.ok && r.e - r.p >= 1) {
            const uint8_t o = r.get<uint8_t>();
            g.tun.wallsLively = (o & 1) != 0;
            g.tun.wallGrip = (o & 2) != 0;
            g.tun.bankAssist = (o >> 2) & 3;
            g.tun.wallsClassic = (o & 16) != 0;   // (0.3.27)
            g.tun.curveAssist = (o & 32) != 0;
            g.tun.aimOffWalls = (o & 64) != 0;
            g.tun.aimSharp = (o & 128) != 0;
            const float most = 2.4f * 0.017453293f;   // (never more than HIGH's 2.4 degrees)
            for (int p = 0; p < 4 && g.tun.bankAssist > 0 && r.ok && r.e - r.p >= 7; ++p) {
                Ball& b = g.pl[p].ball;
                b.bankAimPending = r.get<uint8_t>() != 0;
                b.bankTurn.x = r.get<int16_t>() * 0.0001f;
                b.bankTurn.y = r.get<int16_t>() * 0.0001f;
                b.bankTurn.z = r.get<int16_t>() * 0.0001f;
                const float turn = length(b.bankTurn);
                if (turn > most) b.bankTurn *= most / turn;
            }
        }
    }
    // (AIR GUITAR's guitar, hosts from 0.3.26: which bots hold it and how far it has come; an older host: none)
    {
        uint8_t o = 0;
        if (r.ok && r.e - r.p >= 1) o = r.get<uint8_t>();
        for (int p = 0; p < kMaxPlayers; ++p) g.pl[p].botProp = p < np && ((o >> p) & 1) ? (float)(o >> 4) / 15.f : 0.f;
    }
    // (THE GUTTER, hosts from 0.3.27, as the match plays it; an older host: none)
    g.tun.gutter = 0;
    if (r.ok && r.e - r.p >= 1) g.tun.gutter = std::min<int>(3, r.get<uint8_t>());
    {   // (THE ROPE's rope, hosts from 0.3.27; an older host: none)
        uint8_t o = 0;
        if (r.ok && r.e - r.p >= 1) o = r.get<uint8_t>();
        for (int p = 0; p < kMaxPlayers; ++p) g.pl[p].botRope = p < np && ((o >> p) & 1) ? (float)(o >> 4) / 15.f : 0.f;
    }
    {   // (BARE HANDS, hosts from 0.3.29: who plays with the hands rules; an older host: nobody)
        uint8_t o = 0;
        if (r.ok && r.e - r.p >= 1) o = r.get<uint8_t>();
        for (int p = 0; p < kMaxPlayers; ++p) g.pl[p].onHands = p < np && ((o >> p) & 1);
    }
    // (APPLY NOW & START NEW MATCH, hosts from 0.3.30; an older host: none)
    g.rulesRestarts = 0;
    if (r.ok && r.e - r.p >= 1) g.rulesRestarts = r.get<uint8_t>();
    // (THE CLASSIC BALL, hosts from 0.3.32; an older host: none, so BALL GROWTH and STRIKES as the bytes above say and
    // RETURNS: STRAIGHT)
    g.tun.returnsHoming = false;
    for (int p = 0; p < kMaxPlayers; ++p) g.pl[p].ball.juggling = false;
    if (r.ok && r.e - r.p >= 1) {
        const uint8_t o = r.get<uint8_t>();
        if (o & 1) g.tun.ballGrowth = 4;
        if (o & 2) g.tun.strikeSpeed = 3;
        g.tun.returnsHoming = (o & 4) != 0;
        if (o & 8) g.tun.knuckleReturns = 4;   // (KNUCKLE RETURNS: CLASSIC, hosts from 0.3.33)
        for (int p = 0; p < np && p < 4; ++p) g.pl[p].ball.juggling = ((o >> (4 + p)) & 1) && g.pl[p].ball.state == BallState::Flying;
    }
    // (THE CLASSIC THROW, hosts from 0.3.33; an older host: none, so THROW POWER and STRIKES as the bytes above say)
    if (r.ok && r.e - r.p >= 1) {
        const uint8_t o = r.get<uint8_t>();
        if (o & 1) g.tun.throwPower = 4;
        if (o & 2) g.tun.strikeSpeed = 4;
    }
    // (EVERYONE'S OWN CONTROLLER, hosts from 0.3.33; an older host: not known)
    for (int i = 0; i < (np + 1) / 2; ++i) {
        const uint8_t o = r.ok && r.e - r.p >= 1 ? r.get<uint8_t>() : 0;
        for (int p = 2 * i; p < std::min(np, 2 * i + 2); ++p) {
            if (p == localIndex) continue;
            for (HandInput& hi : g.pl[p].in.hand) hi.ctl = hi.tracked && !hi.bare ? ctlkind::valid((o >> (4 * (p & 1))) & 15) : 0;
        }
    }
    return r.ok;
}

static void readEvents(Reader& r, uint32_t& lastId, std::vector<GameEvent>& out) {
    uint32_t id = r.get<uint32_t>(); uint8_t n = r.get<uint8_t>();
    for (uint8_t i = 0; i < n && r.ok; ++i, ++id) {
        GameEvent e;
        e.type = (EventType)r.get<uint8_t>(); e.player = r.get<int8_t>(); e.hand = r.get<int8_t>(); e.pos = r.get<Vec3>(); e.value = r.get<float>();
        // (a hand is 0 or 1: anything else from a host is no hand's. A knockout carries the player who made it there
        // (game.cpp), 0-3; the code review, 2026-12-12: clamped to a hand, a guest lost players 2 and 3's)
        if (e.type == EventType::Knockout ? (e.hand < -1 || e.hand >= kMaxPlayers) : (e.hand < -1 || e.hand > 1)) e.hand = -1;
        if (r.ok && id > lastId) { out.push_back(e); lastId = id; }
    }
}

// ------------------------------------------------------------------ host: the room
Net::Member* Net::member(uint32_t id) {
    for (Member& m : members_) if (m.id == id) return &m;
    return nullptr;
}

int Net::humans() const { int n = 0; for (int p = 0; p < kMaxPlayers; ++p) n += p < np_ && slot_[p] ? 1 : 0; return n; }
uint8_t Net::wantBots() const {   // the empty places a bot plays (two players: slot 1 only, as it always was)
    if (np_ == 2) return slot_[1] == 0 && botFill_ ? 2 : 0;
    uint8_t m = 0;   // (four players: any empty corner, once someone plays; the host can move people between corners)
    if (botFill_ && humans()) for (int p = 0; p < np_; ++p) if (!slot_[p]) m |= (uint8_t)(1u << p);
    return m;
}

// a holding-area spot for someone now waiting: the one they had if it is free, else the lowest free one. Those already
// standing keep theirs (until 0.3.33 a newcomer was given the first one and whoever stood there was moved along: the
// owner, 2026-12-26, "players look wrong locations in room"). Eight spots: a room for four has four on each side (owner,
// 2026-11-02), a room for two four more between its four (both players and four waiting, after a match)
void Net::freeSpot(Member& m) {
    bool used[8] = {};
    for (const Member& o : members_)
        if (&o != &m && o.stands && !inTank(o.id)) used[o.spot & 7] = true;
    m.spot &= 7;
    for (int s = 0; used[m.spot] && s < 8; ++s) if (!used[s]) m.spot = (uint8_t)s;
    m.stands = !used[m.spot];
}

// humans fill slot 0 first; one human plays the bot; any change of who is in the tank restarts the match.
// Four players keep their corners (empty ones are bots): the host moves people between them (MOVE PLAYERS)
void Net::compactTank(Game& g, bool reset, bool nextOne) {
    np_ = g.tun.players == 4 ? 4 : 2;
    expRoom_ = g.tun.expRoom;
    for (int p = np_; p < kMaxPlayers; ++p)   // (fewer places: those beyond them go back to waiting)
        slot_[p] = 0;
    int k = 0;   // the people in the first places, in order
    if (np_ == 2)
        for (int p = 0; p < np_; ++p) if (slot_[p]) { const uint32_t id = slot_[p]; slot_[p] = 0; slot_[k++] = id; }
    for (Member& m : members_) if (inTank(m.id)) m.stands = false;
    for (Member& m : members_) if (!inTank(m.id) && !m.stands) freeSpot(m);
    if (reset) {
        if (np_ == 4 && g.tun.teamMode == TEAMS_3V1 && nextOne) {   // (online: the host is THE ONE, or the corner the host
            const int me = localSlot();                                //  picked, or it goes round; a host not playing:
            if (g.tun.oneTurns) oneFixed_ = false;                     //  it goes round)
            if (!oneFixed_) g.tun.theOne = g.tun.oneTurns || me < 0 ? (g.tun.theOne + 1) % 4 : me;
        }
        g.resetWithBots(wantBots());
        rotateAt_ = 0;
        eventLog_.clear();
        resumed_ = false; resumeWait_ = 0;
    }
    hostRoomInfo();
}

// the queue goes into the tank whenever it has a free place (or only the bot): never into a match of two humans
void Net::fillTank(Game& g) {
    bool changed = false;
    np_ = g.tun.players == 4 ? 4 : 2;
    expRoom_ = g.tun.expRoom;
    while (!queue_.empty() && humans() < np_) {
        uint32_t id = queue_.front();
        queue_.erase(queue_.begin());
        if (!member(id)) continue;
        for (int p = 0; p < np_; ++p) if (!slot_[p]) { slot_[p] = id; break; }
        changed = true;
        LOGI("net: queue -> tank");
    }
    if (changed) { compactTank(g, true); notice("NEXT PLAYERS IN THE TANK"); }
}

// match over: both players leave the tank (to the holding area), the queue goes in
void Net::rotate(Game& g) {
    LOGI("net: rotation (%d queued)", (int)queue_.size());
    for (uint32_t& s : slot_) s = 0;
    compactTank(g, false);
    fillTank(g);
    if (!humans()) compactTank(g, true);
}

void Net::removeMember(uint32_t id, Game& g) {
    auto it = std::find_if(members_.begin(), members_.end(), [&](const Member& m) { return m.id == id && !m.local; });
    if (it == members_.end()) return;
    kickVotes_.erase(std::remove_if(kickVotes_.begin(), kickVotes_.end(),
                                    [&](const std::pair<uint32_t, uint32_t>& v) { return v.first == id || v.second == id; }), kickVotes_.end());
    LOGI("net: %s left the room", ipStr(it->ip));
    members_.erase(it);
    queue_.erase(std::remove(queue_.begin(), queue_.end(), id), queue_.end());
    bool wasPlaying = inTank(id);
    for (uint32_t& s : slot_) if (s == id) s = 0;
    if (wasPlaying) { compactTank(g, true); fillTank(g); notice("PLAYER LEFT"); }
    else hostRoomInfo();
}

void Net::hostRoomInfo() {
    for (int p = 0; p < kMaxPlayers; ++p) room_.slot[p] = slot_[p];
    room_.botMask = (np_ == 4 ? humans() > 0 : slot_[0] != 0) ? wantBots() : 0;
    room_.bot = room_.isBot(1);
    room_.members.clear();
    for (const Member& m : members_) {
        if (inTank(m.id)) continue;
        RoomInfo::Member rm;
        rm.id = m.id; rm.role = RoomInfo::WAITING; rm.spot = m.spot; rm.in = m.in;
        rm.toy = m.local ? localToy_ : m.toy;
        auto q = std::find(queue_.begin(), queue_.end(), m.id);
        rm.queuePos = q == queue_.end() ? -1 : (int8_t)(q - queue_.begin());
        room_.members.push_back(rm);
    }
    room_.watchers.clear();
    for (const Spectator& sp : spectators_)
        if (sp.where <= 1) room_.watchers.push_back({sp.id, sp.where, sp.pos});
    room_.names.clear();
    for (const Member& m : members_) {
        RoomInfo::Name x; x.id = m.id;
        std::memcpy(x.name, m.local ? name_ : m.name, 16);
        if (x.name[0]) room_.names.push_back(x);
    }
    for (const Spectator& sp : spectators_)
        if (sp.where == 1 && sp.name[0]) { RoomInfo::Name x; x.id = sp.id; std::memcpy(x.name, sp.name, 16); room_.names.push_back(x); }
}

std::string Net::hereName() const {
    if (mode_ == Mode::Host) return roomName_;
    const uint32_t ip = mode_ == Mode::Client ? peerIp_ : (mode_ == Mode::Spectate && presWhere_ == 1) ? presWatch_ : 0;
    for (const LanGame& lg : games_) if (ip && lg.ip == ip) return lg.name;
    return "";
}

std::vector<Net::Person> Net::peopleHere() const {
    std::vector<Person> v;
    const RoomInfo* ri = inRoom() ? &room_ : nullptr;
    if (mode_ == Mode::Spectate && presWhere_ == 1)
        for (const SpecMatch& m : matches_) if (m.ip == presWatch_) ri = &m.room;
    if (!ri) return v;
    auto add = [&](uint32_t id, uint8_t role) {
        if (!id || id == session_) return;
        for (const Person& p : v) if (p.id == id) return;
        Person p; p.id = id; p.role = role;
        if (const char* n = ri->nameOf(id)) std::memcpy(p.name, n, 16);
        else std::snprintf(p.name, sizeof p.name, "PLAYER %04X", id & 0xffff);   // a build without names
        v.push_back(p);
    };
    for (int s = 0; s < kMaxPlayers; ++s) add(ri->slot[s], VOICE_PLAYER);   // (all four corners: 0.3.12 listed two)
    for (const RoomInfo::Member& m : ri->members) add(m.id, VOICE_WAITING);
    for (const RoomInfo::Watcher& w : ri->watchers) if (w.where == 1) add(w.id, VOICE_SPECTATOR);
    return v;
}

// ------------------------------------------------------------------ SEND MY SETTINGS (0.3.30)
// the others in our room (the tank and the waiting area, the host among them; not spectators) whose game takes them:
// the host's members whose JOIN said so; a guest, those its host's HEIRS lists (an older host lists nobody: it
// couldn't pass one on)
std::vector<Net::Person> Net::settingsTakers() const {
    std::vector<Person> v;
    if (!inRoom()) return v;
    for (const Person& p : peopleHere()) {
        if (p.role == VOICE_SPECTATOR) continue;
        bool takes = false;
        if (mode_ == Mode::Host) {
            for (const Member& m : members_) takes |= m.id == p.id && !m.local && m.takes;
        } else {
            takes = std::find(takers_.begin(), takers_.end(), p.id) != takers_.end();
        }
        if (takes) v.push_back(p);
    }
    return v;
}

bool Net::sendSettings(uint32_t to, int room, const std::vector<int>& fields) {
    if (!inRoom() || migrating_ || now_ - lastOfferSent_ < 2.0 || room < 0 || room > 3 || (int)fields.size() < sendset::kMinFields)
        return false;
    bool ok = false;
    for (const Person& p : settingsTakers()) ok |= p.id == to;
    if (!ok) return false;
    sendset::Offer o;
    o.to = to; o.from = mode_ == Mode::Host ? session_ : 0; o.room = room; o.fields = fields;
    const std::vector<uint8_t> body = sendset::write(o);
    Writer w; header(w, MSG_SETTINGS, session_, 0);
    w.b.insert(w.b.end(), body.begin(), body.end());
    uint32_t ip = peerIp_;   // (a guest: through our host, whoever it is for)
    if (mode_ == Mode::Host) { const Member* m = member(to); ip = m ? m->ip : 0; }
    if (!ip) return false;
    sendTo(w.b.data(), (int)w.b.size(), ip, kPort);
    lastOfferSent_ = now_;
    LOGI("net: settings (room %d, %d numbers) sent to %08x", room, (int)fields.size(), to);
    return true;
}

bool Net::takeSettings(SettingsOffer& out) {
    if (!offerFresh_) return false;
    offerFresh_ = false;
    out = offerIn_;
    return true;
}

// an offer for us, from someone in our room (the host has checked who: a member's own, or its own): taken in if the
// limits allow and none is waiting to be taken, with their name as the room shows it (a name the server masks, masked)
void Net::offerCame(const sendset::Offer& o) {
    bool here = false;
    if (mode_ == Mode::Host) {
        const Member* m = member(o.from);
        here = m && !m->local;
    } else if (mode_ == Mode::Client) {
        here = o.from == peerSession_;
        for (int s = 0; s < kMaxPlayers; ++s) here |= room_.slot[s] == o.from;
        for (const RoomInfo::Member& m : room_.members) here |= m.id == o.from;
    }
    if (!here || !o.from || o.from == session_ || offerFresh_) return;
    if (!offerGate_.pass(o.from, now_)) { LOGI("net: settings from %08x not taken (too soon after the last)", o.from); return; }
    offerIn_ = SettingsOffer();
    offerIn_.from = o.from;
    offerIn_.room = o.room;
    offerIn_.fields.assign(o.fields.begin(), o.fields.begin() + std::min<size_t>(o.fields.size(), sendset::kMinFields + 8));
    if (const char* n = room_.nameOf(o.from)) std::memcpy(offerIn_.name, n, 16);
    else std::snprintf(offerIn_.name, sizeof offerIn_.name, "PLAYER %04X", o.from & 0xffff);   // (as peopleHere names them)
    offerIn_.name[16] = 0;
    for (char& c : offerIn_.name) if (c && (c < 32 || c > 126)) c = ' ';
    offerFresh_ = true;
    LOGI("net: settings (room %d, %d numbers) came from %s", o.room, (int)o.fields.size(), offerIn_.name);
}

void Net::sendRoom() {
    static uint32_t roomSeq = 0;
    Writer w; header(w, MSG_ROOM, session_, 0);
    writeRoom(w, room_, ++roomSeq);
    if (online_) {   // (0.3.24, MUTED PLAYERS: each person's virtual address, so a guest can ask the server for their code;
        // as many as fit the relay's 1200 bytes. Never at home: there they would be the network's own addresses)
        std::vector<RoomInfo::Addr> v;
        for (const Member& m : members_) if (!m.local && m.id && m.ip) v.push_back({m.id, m.ip});
        for (const Spectator& sp : spectators_) if (sp.where == 1 && sp.id && sp.ip) v.push_back({sp.id, sp.ip});
        const size_t room = w.b.size() + 1 < 1200 ? (1200 - w.b.size() - 1) / 8 : 0;
        const size_t n = std::min<size_t>(std::min<size_t>(v.size(), 16), room);
        if (room) {
            w.put<uint8_t>((uint8_t)n);
            for (size_t i = 0; i < n; ++i) { w.put(v[i].id); w.put(v[i].vip); }
        }
    }
    // (0.3.33: THE FUSHIGI BALLS out among the waiting players, as many as fit; none out, nothing sent. At home no
    // addresses, so their count goes first as 0)
    std::vector<uint8_t> toys;
    for (size_t i = 0; i < room_.members.size() && i < 8; ++i)
        if (room_.members[i].toy.on && room_.members[i].in.headTracked) toys.push_back((uint8_t)i);
    const size_t used = w.b.size() + (online_ ? 0 : 1) + 1;
    if (!toys.empty() && used + 1 + kToyBytes <= 1200) {
        if (!online_) w.put<uint8_t>(0);
        const size_t n = std::min(toys.size(), (1200 - used) / (1 + kToyBytes));
        w.put<uint8_t>((uint8_t)n);
        for (size_t i = 0; i < n; ++i) { w.put<uint8_t>(toys[i]); writeToy(w, room_.members[toys[i]].toy); }
    }
    for (const Member& m : members_) if (!m.local) sendTo(w.b.data(), (int)w.b.size(), m.ip, kPort);
    for (const Spectator& sp : spectators_) sendTo(w.b.data(), (int)w.b.size(), sp.ip, kPort);
}

int Net::kickVotesNeeded() const {
    const int people = (int)members_.size();   // everyone in the room, the host included
    const int others = people - 1;              // all but the one being voted on
    const int need = std::max(2, others / 2 + 1);
    return need <= others ? need : 0;
}

void Net::countKickVote(uint32_t target, uint32_t voter) {
    if (mode_ != Mode::Host || target == session_ || target == voter) return;   // (the host can't be removed)
    if (!member(target) || !member(voter)) return;
    for (const auto& v : kickVotes_) if (v.first == target && v.second == voter) return;
    kickVotes_.push_back({target, voter});
    int n = 0;
    for (const auto& v : kickVotes_) if (v.first == target && member(v.second)) ++n;
    const int need = kickVotesNeeded();
    const Member* t = member(target);
    LOGI("net: a vote to remove %s (%d of %d needed)", t->name[0] ? t->name : ipStr(t->ip), n, need);
    char msg[48];
    if (need && n >= need) {
        kickNow_ = target;
    } else {
        std::snprintf(msg, sizeof msg, "VOTE TO REMOVE %s  %d OF %d", t->name[0] ? t->name : "A PLAYER", n, need ? need : 2);
        notice(msg);
    }
}

bool Net::hostSwap(int a, int b, Game& g) {
    if (mode_ != Mode::Host || np_ != 4 || a < 0 || b < 0 || a >= np_ || b >= np_ || a == b) return false;
    std::swap(slot_[a], slot_[b]);
    if (g.tun.theOne == a) g.tun.theOne = b;   // (THE ONE goes with the player)
    else if (g.tun.theOne == b) g.tun.theOne = a;
    compactTank(g, true, false);
    notice("PLAYERS MOVED");
    LOGI("net: the host swapped corners %d and %d", a, b);
    return true;
}

bool Net::hostMakeOne(int corner, Game& g) {
    if (mode_ != Mode::Host || np_ != 4 || g.tun.teamMode != TEAMS_3V1 || corner < 0 || corner >= np_) return false;
    g.tun.theOne = corner;
    oneFixed_ = true;
    compactTank(g, true, false);
    notice("A NEW ONE");
    LOGI("net: the host made corner %d THE ONE", corner);
    return true;
}

// ------------------------------------------------------------------ host handoff
// host: who hosts next, to everyone in the room (`first` first, then the longest there), with the room's settings and
// the people it has removed (they stay out under the next host)
void Net::sendHeirs(uint32_t first) {
    lastHeirs_ = now_;
    Writer w; header(w, MSG_HEIRS, session_, 0);
    w.put<uint8_t>((botFill_ ? 1 : 0) | (privateTalk_ ? 2 : 0) | (oneTurns_ ? 4 : 0) | (oneFixed_ ? 8 : 0));
    writeName(w, roomName_);
    std::vector<const Member*> order;
    if (const Member* f = member(first)) if (!f->local) order.push_back(f);
    for (const Member& m : members_) if (!m.local && m.id != first) order.push_back(&m);
    const uint8_t n = (uint8_t)std::min<size_t>(order.size(), 12);
    w.put(n);
    for (uint8_t i = 0; i < n; ++i) { w.put(order[i]->id); w.put(order[i]->ip); writeName(w, order[i]->name); }
    const uint8_t k = (uint8_t)std::min<size_t>(removed_.size(), 16);   // (the latest 16)
    w.put(k);
    for (size_t i = removed_.size() - k; i < removed_.size(); ++i) { w.put(removed_[i].id); w.put(removed_[i].ip); writeName(w, removed_[i].name); }
    // (0.3.30, SEND MY SETTINGS: then who in the room takes them, ourselves first; older games stop at the removed)
    std::vector<uint32_t> takes{session_};
    for (const Member& m : members_) if (!m.local && m.takes) takes.push_back(m.id);
    sendset::writeTakers(w.b, takes);
    for (const Member& m : members_) if (!m.local) sendTo(w.b.data(), (int)w.b.size(), m.ip, kPort);
}

// host: the room goes to `target` (someone in it). HEIRS with them first, then HANDOFF, three times over (should
// every copy be lost, the room still finds them once we go quiet: they head the list)
void Net::handOver(uint32_t target, bool stay) {
    sendHeirs(target);
    Writer w; header(w, MSG_HANDOFF, session_, 0); w.put(target); w.put<uint8_t>(stay ? 1 : 0);
    for (int k = 0; k < 3; ++k)
        for (const Member& m : members_) if (!m.local) sendTo(w.b.data(), (int)w.b.size(), m.ip, kPort);
    const Member* t = member(target);
    LOGI("net: the room goes to %s%s", t && t->name[0] ? t->name : "the next player", stay ? " (we stay in it)" : "");
}

// host: no longer hosting (handed over, left, or woken to find the room moved on): the room's state goes, and our own
// ROOM TALK and BOT FILLS IN come back if the room was one we took over
void Net::stepDown() {
    if (inherited_) { privateTalk_ = ownTalk_; botFill_ = ownBotFill_; inherited_ = false; }
    members_.clear(); queue_.clear(); spectators_.clear(); eventLog_.clear(); kickVotes_.clear();
    for (uint32_t& s : slot_) s = 0;
    resumeWait_ = 0; prevHost_ = 0; promotedAt_ = 0;
}

void Net::sendJoin(bool play) {
    lastJoin_ = now_;
    pingAvg_ = -1;   // (a new host: its round trip and its clock measured afresh)
    hostOffSet_ = false;
    Writer j; header(j, MSG_JOIN, session_, ++seq_); j.put<uint8_t>(play ? 1 : 0); writeName(j, name_);
    // (0.3.20: our version after the name, FAIR MATCHES; older hosts stop reading at the name)
    const uint8_t n = (uint8_t)std::strlen(app_);
    j.put<uint8_t>(n);
    for (uint8_t i = 0; i < n; ++i) j.put<uint8_t>((uint8_t)app_[i]);
    j.put<uint8_t>(sendset::kJoinTakes);   // (0.3.30: we take SEND MY SETTINGS; older hosts stop reading at the version)
    sendTo(j.b.data(), (int)j.b.size(), peerIp_, kPort);
}

// client: out of the room (the host closed it, turned us away, or nobody took it over)
void Net::dropRoom(const char* why) {
    if (why) notice(why);
    mode_ = Mode::Offline; peerIp_ = 0; peerSeen_ = 0; peerSession_ = 0; room_ = RoomInfo();
    migrating_ = false; scoutUntil_ = 0; heirs_.clear(); heirRemoved_.clear(); takers_.clear();
}

bool Net::heirBeacon(uint32_t id, uint32_t ip, double since) const {   // (a room handed over: not one of their own)
    for (const LanGame& lg : games_) if (lg.session == id && lg.ip == ip && lg.seen > since && lg.continues) return true;
    return false;
}

bool Net::hostHandOff(uint32_t target, const Game& g) {
    const Member* t = member(target);
    if (mode_ != Mode::Host || !t || t->local) return false;
    {   // the latest snapshot to everyone first (the people waiting get 30 a second): the new host goes on from here
        Writer w; header(w, MSG_STATE, session_, ++seq_); writeEvents(w, eventLog_); writeState(w, g);
        for (const Member& m : members_) if (!m.local) sendTo(w.b.data(), (int)w.b.size(), m.ip, kPort);
    }
    oneTurns_ = g.tun.oneTurns;
    handOver(target, true);
    std::vector<Heir> next;   // our own list, should the new host not answer
    for (const Member& m : members_) {
        if (m.local) continue;
        Heir h; h.id = m.id; h.ip = m.ip; std::memcpy(h.name, m.name, sizeof h.name);
        if (m.id == target) next.insert(next.begin(), h); else next.push_back(h);
    }
    heirFlags_ = (uint8_t)((botFill_ ? 1 : 0) | (privateTalk_ ? 2 : 0) | (oneTurns_ ? 4 : 0) | (oneFixed_ ? 8 : 0));
    std::memcpy(heirRoom_, roomName_, sizeof heirRoom_);
    heirRemoved_.clear();
    for (const Removed& x : removed_) { Heir h; h.id = x.id; h.ip = x.ip; std::memcpy(h.name, x.name, sizeof h.name); heirRemoved_.push_back(h); }
    stepDown();
    mode_ = Mode::Client;   // (room_ stays as we had it until the new host's comes)
    prevHostId_ = session_;
    heirs_ = next; heirAt_ = 1;
    follow(next.front());
    char msg[48];
    std::snprintf(msg, sizeof msg, "%s IS NOW THE HOST", next.front().name[0] ? next.front().name : "A PLAYER");
    notice(msg);
    return true;
}

// client: the room's host is now h: everything goes to them (JOIN until they list us; the room as we had it till then)
void Net::follow(const Heir& h) {
    peerIp_ = h.ip; peerSession_ = h.id; peerSeen_ = now_;
    takers_.clear();   // (SEND MY SETTINGS: as the new host's HEIRS will say)
    lastRecvSeq_ = 0; lastRoomSeq_ = 0; lastEventId_ = 0; pendingEvents_.clear();
    if (!migrating_) migrateFrom_ = now_;
    migrating_ = true; migrateUntil_ = now_ + kHeirWait; scoutUntil_ = 0;
    sendJoin(false);
    LOGI("net: following the room to %s", h.name[0] ? h.name : ipStr(h.ip));
}

void Net::arrived() {   // client: the new host answers: the room is theirs
    migrating_ = false;
    const char* who = nullptr;
    for (const Heir& h : heirs_) if (h.id == peerSession_ && h.name[0]) who = h.name;
    char msg[48];
    std::snprintf(msg, sizeof msg, "%s IS NOW THE HOST", who ? who : "A PLAYER");
    notice(msg);
    LOGI("net: %s hosts the room now", who ? who : ipStr(peerIp_));
}

// client: the next in line takes the room (ourselves: we host it); nobody left: the room is gone
void Net::nextHeir(Game& g) {
    while (heirAt_ < heirs_.size()) {
        const Heir h = heirs_[heirAt_++];
        if (h.id == prevHostId_) continue;
        if (h.id == session_) { promote(g, false, prevHost_, prevHostId_); return; }
        follow(h);
        return;
    }
    LOGW("net: host lost, and nobody took the room over");
    dropRoom("CONNECTION TO HOST LOST");
}

// client -> host of the room we are in: its people (the old host too if it stays), their places in the tank, the
// queue and the holding area as the last ROOM had them, its settings from HEIRS, and the game from the last snapshot
void Net::promote(Game& g, bool oldStays, uint32_t oldIp, uint32_t oldId) {
    const RoomInfo was = room_;
    const std::vector<Heir> heirs = heirs_;
    mode_ = Mode::Host;
    if (!inherited_) { ownTalk_ = privateTalk_; ownBotFill_ = botFill_; }
    inherited_ = true;
    botFill_ = (heirFlags_ & 1) != 0; privateTalk_ = (heirFlags_ & 2) != 0; oneFixed_ = (heirFlags_ & 8) != 0;
    g.tun.oneTurns = oneTurns_ = (heirFlags_ & 4) != 0;
    std::memcpy(roomName_, heirRoom_[0] ? heirRoom_ : name_, sizeof roomName_);
    prevHost_ = oldIp; prevHostId_ = oldId; promotedAt_ = now_;
    members_.clear(); queue_.clear(); spectators_.clear(); kickVotes_.clear(); eventLog_.clear();
    for (const Heir& h : heirRemoved_) {   // (whom the room's hosts removed stay out)
        bool known = false;
        for (const Removed& x : removed_) known |= x.id == h.id;
        if (known) continue;
        Removed x; x.id = h.id; x.ip = h.ip; std::memcpy(x.name, h.name, sizeof x.name);
        removed_.push_back(x);
    }
    const RoomInfo::Member* none = nullptr;
    auto was_ = [&](uint32_t id) { for (const RoomInfo::Member& rm : was.members) if (rm.id == id) return &rm; return none; };
    Member me; me.id = session_; me.local = true; me.seen = now_; me.active = now_;
    if (const RoomInfo::Member* rm = was_(session_)) { me.spot = rm->spot; me.stands = true; }
    members_.push_back(me);
    auto add = [&](uint32_t id, uint32_t ip, const char* nm) {
        if (!id || !ip || id == session_ || member(id)) return;
        Member m; m.id = id; m.ip = ip; m.active = now_; m.back = false;
        if (const RoomInfo::Member* rm = was_(id)) { m.spot = rm->spot; m.stands = true; m.in = rm->in; }   // (where they stood, till they're back)
        for (int p = 0; p < kMaxPlayers; ++p) if (was.slot[p] == id && p < g.np) m.in = g.pl[p].in;
        m.seen = now_ + kResumeWait - kMemberTimeout;   // (time to find us: they go when that runs out)
        if (nm) std::memcpy(m.name, nm, 16);
        members_.push_back(m);
    };
    for (const Heir& h : heirs) if (h.id != oldId) add(h.id, h.ip, h.name);
    if (oldStays) add(oldId, oldIp, was.nameOf(oldId));
    bool lost = false;
    for (int p = 0; p < kMaxPlayers; ++p) {
        slot_[p] = was.slot[p] && member(was.slot[p]) ? was.slot[p] : 0;
        lost |= was.slot[p] && !slot_[p];
    }
    std::vector<RoomInfo::Member> q;
    for (const RoomInfo::Member& rm : was.members) if (rm.queuePos >= 0 && member(rm.id) && !inTank(rm.id)) q.push_back(rm);
    std::stable_sort(q.begin(), q.end(), [](const RoomInfo::Member& a, const RoomInfo::Member& b) { return a.queuePos < b.queuePos; });
    for (const RoomInfo::Member& rm : q) queue_.push_back(rm.id);
    np_ = g.np == 4 ? 4 : 2; expRoom_ = g.tun.expRoom;
    heirs_.clear(); heirRemoved_.clear(); takers_.clear(); migrating_ = false; scoutUntil_ = 0;
    peerIp_ = 0; peerSession_ = 0; peerSeen_ = now_;
    lastBeacon_ = 0; lastRoomSent_ = 0; lastHeirs_ = 0; rotateAt_ = 0; lastClosingWarn_ = 0;
    if (lost) {   // a player in the match is gone: it starts again, as when anyone leaves
        compactTank(g, true);
        resumeWait_ = 0;
        notice("YOU ARE NOW THE HOST - A NEW MATCH");
    } else {
        g.resumeAfterHandoff();
        resumed_ = true;
        resumeWait_ = humans() ? now_ + kResumeWait : 0;
        hostRoomInfo();
        notice("YOU ARE NOW THE HOST");
    }
    LOGI("net: we host the room now (%d people, %s)", (int)members_.size(), lost ? "a new match" : "the match goes on");
}

bool Net::hostKick(uint32_t target) {
    if (mode_ != Mode::Host || !target || target == session_ || !member(target)) return false;
    kickNow_ = target;
    kickByHost_ = true;
    return true;
}

bool Net::voteKick(uint32_t target) {
    if (!inRoom() || !target || target == session_ || target == hostSession()) return false;
    if (std::find(myKickVotes_.begin(), myKickVotes_.end(), target) != myKickVotes_.end()) return false;
    myKickVotes_.push_back(target);
    if (mode_ == Mode::Host) { countKickVote(target, session_); return true; }
    Writer w; header(w, MSG_KICKVOTE, session_, 0); w.put(target);
    sendTo(w.b.data(), (int)w.b.size(), peerIp_, kPort);
    LOGI("net: voted to remove %08x", target);
    return true;
}

void Net::reject(uint32_t ip, const char* why) {
    Writer w; header(w, MSG_REJECT, session_, 0);
    char t[32] = {};
    std::snprintf(t, sizeof t, "%s", why);
    for (char c : t) w.put<uint8_t>((uint8_t)c);
    sendTo(w.b.data(), (int)w.b.size(), ip, kPort);
}

// ------------------------------------------------------------------ voice
// body: speaker id (u32, set by the host), role (u8), kVoiceSamples mu-law bytes
void Net::sendVoice(const uint8_t* ulaw) {
    if (mode_ == Mode::Host) {   // we talk: straight to everyone in our room
        const uint8_t role = inTank(session_) ? VOICE_PLAYER : VOICE_WAITING;
        forwardVoice(session_, role, ulaw, 0, session_);
        return;
    }
    uint32_t to = mode_ == Mode::Client ? peerIp_ : (mode_ == Mode::Spectate && presWhere_ == 1) ? presWatch_ : 0;
    if (!to) return;
    Writer w; header(w, MSG_VOICE, session_, 0);
    w.put<uint32_t>(0); w.put<uint8_t>(0);
    w.b.insert(w.b.end(), ulaw, ulaw + kVoiceSamples);
    sendTo(w.b.data(), (int)w.b.size(), to, kPort);
}

void Net::forwardVoice(uint32_t speaker, uint8_t role, const uint8_t* ulaw, uint32_t exceptIp, uint32_t exceptId) {
    Writer w; header(w, MSG_VOICE, session_, 0);
    w.put(speaker); w.put(role);
    w.b.insert(w.b.end(), ulaw, ulaw + kVoiceSamples);
    for (const Member& m : members_)
        if (!m.local && !(m.ip == exceptIp && m.id == exceptId)) sendTo(w.b.data(), (int)w.b.size(), m.ip, kPort);
    for (const Spectator& sp : spectators_)   // only spectators standing at this arena hear it (and not when the room's talk is private)
        if (!privateTalk_ && sp.where == 1 && !(sp.ip == exceptIp && sp.id == exceptId)) sendTo(w.b.data(), (int)w.b.size(), sp.ip, kPort);
    if (speaker != session_ && voiceIn_.size() < 64) {   // the host hears it too
        VoiceFrame f; f.speaker = speaker; f.role = role; std::memcpy(f.data, ulaw, kVoiceSamples);
        voiceIn_.push_back(f);
    }
}

// ------------------------------------------------------------------ team cameras
// body: original sender (u32), team (16), blob length (u16), blob
void Net::shareCameras(const char* team, const std::vector<uint8_t>& blob) {
    if (blob.size() > 400) return;
    Writer w; header(w, MSG_CAMERAS, session_, 0);
    w.put(session_);
    char t[16] = {};
    std::snprintf(t, sizeof t, "%s", team);
    for (char c : t) w.put<uint8_t>((uint8_t)c);
    w.put<uint16_t>((uint16_t)blob.size());
    w.b.insert(w.b.end(), blob.begin(), blob.end());
    for (const LanGame& lg : games_) if (now_ - lg.seen < 2.5) sendTo(w.b.data(), (int)w.b.size(), lg.ip, kPort);
}

bool Net::takeCameras(char team[17], std::vector<uint8_t>& blob) {
    if (!camFresh_) return false;
    camFresh_ = false;
    std::memcpy(team, camTeam_, 17);
    blob = camBlob_;
    return camFrom_ != session_;
}

// ------------------------------------------------------------------ per-frame
void Net::service(Game& g, float dt) {
    const PlayerInput none;
    PlayerInput scratch[kMaxPlayers];
    exchange(none, scratch, g, dt, true);
}

bool Net::exchange(const PlayerInput& local, PlayerInput* in, Game& g, float dt, bool serviceOnly) {
    if (kickNow_ && mode_ == Mode::Host) {   // VOTE TO REMOVE passed: out of the room, and not back this session
        if (Member* m = member(kickNow_)) {
            Removed x; x.id = m->id; x.ip = m->ip; std::memcpy(x.name, m->name, 16);
            removed_.push_back(x);
            char msg[48];
            std::snprintf(msg, sizeof msg, "%s WAS REMOVED%s", m->name[0] ? m->name : "A PLAYER", kickByHost_ ? "" : " BY VOTE");
            LOGI("net: %s removed by %s", m->name[0] ? m->name : ipStr(m->ip), kickByHost_ ? "the host" : "vote");
            reject(m->ip, kickByHost_ ? "REMOVED BY THE HOST" : "REMOVED BY VOTE");
            removeMember(kickNow_, g);
            notice(msg);
        }
        kickNow_ = 0;
        kickByHost_ = false;
    }
    now_ = monoNow();
    const double gap = lastExchange_ > 0 ? now_ - lastExchange_ : 0;   // (a headset asleep: no frames)
    lastExchange_ = now_;
    if (online_ && gap > 8.0) {   // asleep that long: the relay has let our session go (10 s). A new one
        // (welcomed or not yet: and what came in while we slept thrown away. The 2026-11-28 headset said hello, went idle
        // for 31 s before it was shown, then took the welcome that had waited as "online" to a session the relay had let
        // go: SERVER NOT RESPONDING 12 s later, in practice, and a new session after it)
        int dropped = 0;
        for (uint8_t junk[2048]; sock_ >= 0 && dropped < 4096;) {
            sockaddr_in f{}; socklen_t fl = sizeof f;
            const int n = (int)recvfrom(sock_, (char*)junk, sizeof junk, 0, (sockaddr*)&f, &fl);
#ifdef _WIN32
            if (n < 0 && WSAGetLastError() == WSAECONNRESET) { ++dropped; continue; }   // (a stray ICMP error; any other: stop)
#endif
            if (n <= 0) break;
            ++dropped;
        }
        LOGW("net: no frames for %.0f s: a new session on the relay (%d old packets dropped)", gap, dropped);
        vip_ = 0;
        lastRelayHeard_ = now_;
        relayHello();
    }
    if (gap > kHostQuiet && mode_ == Mode::Host) {   // we slept: our room has another host by now. Rejoin it as a player
        std::vector<Heir> next;
        for (const Member& m : members_) {
            if (m.local) continue;
            Heir h; h.id = m.id; h.ip = m.ip; std::memcpy(h.name, m.name, sizeof h.name);
            next.push_back(h);
        }
        if (!next.empty()) {
            // (which of them hosts it now, the beacons say: listen a few seconds rather than knock on every door; nobody
            // hosting one: it has closed)
            LOGW("net: no frames for %.0f s while hosting: the room went on without us; looking for it", gap);
            stepDown();
            mode_ = Mode::Client; peerIp_ = 0; peerSession_ = 0; prevHostId_ = session_;
            room_ = RoomInfo();   // (we come back to the waiting area)
            heirs_ = next; heirAt_ = 0;
            migrating_ = true; migrateFrom_ = now_; scoutUntil_ = now_ + 4.0;
            notice("YOU WERE AWAY - REJOINING THE ROOM");
        }
    } else if (gap > 3.0 && mode_ == Mode::Client && !migrating_) {   // we slept: the host may have let us go. Ask again
        LOGW("net: no frames for %.0f s: asking the host to let us back in", gap);
        peerSeen_ = now_; lastJoin_ = 0;
        room_ = RoomInfo();
        wokeAt_ = now_;
    }
    bool gotState = false;
    uint8_t buf[2048];
    int strays = 0;
    (void)strays;
    for (;;) {
        sockaddr_in from{}; socklen_t fl = sizeof from;
        int n = sock_ >= 0 ? (int)recvfrom(sock_, (char*)buf, sizeof buf, 0, (sockaddr*)&from, &fl) : -1;
#ifdef _WIN32
        // a stray ICMP error: keep reading. Not for ever (until 0.3.33 it was): with no socket, or the PC's network gone,
        // every read fails and the game froze here
        if (n < 0 && sock_ >= 0 && WSAGetLastError() != WSAEWOULDBLOCK && ++strays < 64) continue;
#endif
        if (n <= 0) break;
        if (now_ < deafUntil_) continue;   // (deafen: tests)
        const uint8_t* pkt = buf;
        if (online_) {   // only the relay talks to us; unwrap DELIVER and treat the sender's virtual address as its IP
            if (from.sin_addr.s_addr != serverIp_ || ntohs(from.sin_port) != serverPort_) continue;
            Reader rr{buf, buf + n};
            uint32_t m = rr.get<uint32_t>(); uint8_t t = rr.get<uint8_t>();
            if (!rr.ok || m != kRelayMagic) continue;
            lastRelayHeard_ = now_;
            if (t == R_WELCOME) {
                if (rr.e - rr.p < 20) continue;
                std::memcpy(token_, rr.p, 16); std::memcpy(&vip_, rr.p + 16, 4);
                keySent_ = false;   // (a new session on the relay: name our stats key again)
                addrOf_.clear(); muteCodes_.clear(); muteAsked_.clear();   // (MUTED PLAYERS: new addresses)
                LOGI("net: online (relay %s)", serverName_);
                if (rr.e - rr.p >= 21) {   // the current release (relays from 2026-10-19 on)
                    const size_t n = std::min<size_t>(15, std::min<size_t>(rr.p[20], (size_t)(rr.e - rr.p - 21)));
                    std::memset(latest_, 0, sizeof latest_);
                    for (size_t i = 0; i < n; ++i) {
                        const char c = (char)rr.p[21 + i];
                        latest_[i] = (c >= '0' && c <= '9') || c == '.' ? c : 0;
                    }
                }
                continue;
            }
            if (t == R_MOVECODE && rr.e - rr.p >= 8) {   // MOVE MY STATS: our code (zeros: refused), its seconds
                std::memcpy(moveCode_, rr.p, 6); moveCode_[6] = 0;
                uint16_t secs;
                std::memcpy(&secs, rr.p + 6, 2);
                moveUntil_ = now_ + secs;
                moveState_ = moveCode_[0] ? 3 : 4;
                continue;
            }
            if (t == R_MOVEKEY && rr.e - rr.p >= 1) {   // ... the other install's key for the code we sent (0), or why not
                moveResult_ = rr.p[0];
                if (moveResult_ == 0 && rr.e - rr.p >= 17) std::memcpy(moveKey_, rr.p + 1, 16);
                else if (moveResult_ == 0) moveResult_ = 1;
                moveState_ = 6;
                continue;
            }
            if (t == R_MUTECODE) {   // MUTED PLAYERS: (virtual address, its code for us) pairs; zeros: none
                for (const uint8_t* q = rr.p; q + 12 <= rr.e; q += 12) {
                    uint32_t v;
                    uint64_t code;
                    std::memcpy(&v, q, 4);
                    std::memcpy(&code, q + 4, 8);
                    if (code) muteCodes_[v] = code;
                }
                continue;
            }
            if (t == R_STATS) {   // a host's two players' careers
                if (rr.e - rr.p < 4 + 2 * 51) continue;
                std::memcpy(&statsHost_, rr.p, 4);
                for (int k = 0; k < 2; ++k) {
                    const uint8_t* q = rr.p + 4 + 51 * k;
                    CareerStats& c = stats_[k];
                    c = CareerStats{};
                    c.known = q[0] != 0;
                    for (int i = 0; i < 16; ++i) c.name[i] = (q[1 + i] >= 32 && q[1 + i] < 127) ? (char)q[1 + i] : 0;
                    uint32_t v[8];
                    std::memcpy(v, q + 17, 32);
                    c.matches = v[0]; c.wins = v[1]; c.throws = v[2]; c.onTarget = v[3];
                    c.hits = v[4]; c.blocks = v[5]; c.faced = v[6]; c.catches = v[7];
                    uint16_t top;
                    std::memcpy(&top, q + 49, 2);
                    c.topSpeed = top / 100.f;
                    if (rr.e - rr.p >= 4 + 2 * 51 + 8) std::memcpy(&c.returnHits, rr.p + 4 + 2 * 51 + 4 * k, 4);   // 0.3.9 relays
                }
                continue;
            }
            if (t == R_BOARD) {   // a TRAINING leaderboard
                if (rr.e - rr.p < 3) continue;
                Board bd;
                bd.lesson = rr.p[0]; bd.kind = rr.p[1];
                const int n = std::min<int>(rr.p[2], 20);
                if (rr.e - rr.p < 3 + 20 * n + 8) continue;
                for (int i = 0; i < n; ++i) {
                    const uint8_t* q = rr.p + 3 + 20 * i;
                    BoardRow row{};
                    for (int k = 0; k < 16; ++k) row.name[k] = (q[k] >= 32 && q[k] < 127) ? (char)q[k] : 0;
                    std::memcpy(&row.value, q + 16, 4);
                    bd.rows.push_back(row);
                }
                const uint8_t* q = rr.p + 3 + 20 * n;
                uint16_t place, count;
                std::memcpy(&place, q, 2); std::memcpy(&bd.myValue, q + 2, 4); std::memcpy(&count, q + 6, 2);
                bd.myPlace = place; bd.players = count;
                bd.at = now_;
                boards_.erase(std::remove_if(boards_.begin(), boards_.end(),
                                             [&](const Board& x) { return x.lesson == bd.lesson && x.kind == bd.kind; }),
                              boards_.end());
                boards_.push_back(bd);
                continue;
            }
            if (t == R_CROWD) {   // our fans (we host an online match): keep them, and pass them on to the room
                if (mode_ != Mode::Host || !readCrowd(rr.p, rr.e, crowd_, now_)) continue;
                Writer w; header(w, MSG_CROWD, session_, 0);
                w.b.insert(w.b.end(), rr.p, rr.p + 12);
                for (const Member& m : members_) if (!m.local) sendTo(w.b.data(), (int)w.b.size(), m.ip, kPort);
                for (const Spectator& sp : spectators_) sendTo(w.b.data(), (int)w.b.size(), sp.ip, kPort);
                continue;
            }
            if (t == R_ERROR) {
                char msg[49] = {};
                std::memcpy(msg, rr.p, std::min<size_t>(48, rr.e - rr.p));
                for (char& c : msg) if (c && (c < 32 || c > 'Z')) c = ' ';
                notice(msg);
                LOGW("net: relay says %s", msg);
                continue;
            }
            if (t != R_DELIVER) continue;
            uint32_t src = rr.get<uint32_t>();
            if (!rr.ok) continue;
            from.sin_addr.s_addr = src;
            pkt = rr.p; n = (int)(rr.e - rr.p);
        }
        Reader r{pkt, pkt + n};
        uint32_t magic = r.get<uint32_t>(); uint8_t ver = r.get<uint8_t>(), type = r.get<uint8_t>();
        uint32_t session = r.get<uint32_t>(), seq = r.get<uint32_t>();
        if (r.ok && magic == kMagic && ver != kVersion && type == MSG_BEACON && session != session_) {
            if (otherVer_ != ver) LOGW("net: a game on protocol v%d is on the network (this build is v%d)", ver, kVersion);
            otherVer_ = ver; otherVerSeen_ = now_;
            continue;
        }
        if (!r.ok || magic != kMagic || ver != kVersion || session == session_) continue;   // ignore our own broadcasts
        const uint32_t fromIp = from.sin_addr.s_addr;
        if (online_ && session) {   // (MUTED PLAYERS: whose virtual address is whose)
            if (addrOf_.size() > 512) addrOf_.clear();
            addrOf_[session] = fromIp;
        }
        if (mode_ == Mode::Client && (type == MSG_ROOM || type == MSG_STATE) && session != peerSession_ && now_ - peerSeen_ > 3.0) {
            // our host has gone quiet and the next in line already hosts the room: follow them now
            for (size_t i = 0; i < heirs_.size(); ++i) {
                if (heirs_[i].id != session || heirs_[i].ip != fromIp) continue;
                if (!migrating_) { prevHost_ = peerIp_; prevHostId_ = peerSession_; }
                heirAt_ = i + 1;
                follow(heirs_[i]);
                break;
            }
        }
        // a client only listens to its host's session; a host only to its members (by address + session)
        const bool fromHost = mode_ == Mode::Client && fromIp == peerIp_ && (peerSession_ == 0 || session == peerSession_);
        Member* fromMember = nullptr;
        if (mode_ == Mode::Host) { Member* m = member(session); if (m && !m->local && m->ip == fromIp) fromMember = m; }

        if (type == MSG_BEACON) {
            LanGame lg{}; lg.ip = fromIp; lg.session = session; lg.seen = now_;
            for (int i = 0; i < 16; ++i) lg.name[i] = (char)r.get<uint8_t>();
            lg.name[16] = 0; lg.advanced = r.get<uint8_t>() != 0; lg.full = r.get<uint8_t>() != 0;
            lg.score0 = r.get<int16_t>(); lg.score1 = r.get<int16_t>(); lg.clock = r.get<float>(); lg.spectators = r.get<uint8_t>();
            lg.waiting = r.get<uint8_t>(); lg.queued = r.get<uint8_t>(); lg.inTank = r.get<uint8_t>();
            if (r.ok && r.e - r.p >= 10) {   // MATCH OPTIONS (0.3.8 hosts)
                lg.shields = r.get<uint8_t>() != 0;
                lg.knuckleMode = std::max(-1, std::min(1, (int)r.get<int8_t>()));
                lg.matchTime = r.get<float>(); lg.roundTime = r.get<float>();
                if (!std::isfinite(lg.matchTime) || lg.matchTime < 0) lg.matchTime = 180.f;
                if (!std::isfinite(lg.roundTime) || lg.roundTime < 0) lg.roundTime = 0.f;
            }
            if (r.ok && r.e - r.p >= 12) {   // 0.3.12: the EXPERIMENTAL room, its players and teams, the teams' scores
                lg.experimental = r.get<uint8_t>() != 0;
                lg.expRoom = std::min<int>(r.get<uint8_t>(), kRooms - 1);
                lg.players = r.get<uint8_t>() == 4 ? 4 : 2;
                lg.teamMode = std::min(2, (int)r.get<uint8_t>());
                for (int& t : lg.teamScores) t = r.get<int16_t>();
            }
            if (r.ok && r.e - r.p >= 4) lg.continues = r.get<uint32_t>();   // 0.3.13: handed over from that host
            for (char& c : lg.name) if (c && (c < 32 || c > 'Z')) c = ' ';
            if (r.ok) {
                bool found = false;
                for (LanGame& x : games_) if (x.ip == lg.ip) { x = lg; found = true; }
                if (!found && games_.size() < 16) games_.push_back(lg);
            }
            if (mode_ == Mode::Searching && r.ok && !lg.full) join(lg.ip);
        } else if (type == MSG_SPECTATE && mode_ == Mode::Host) {
            uint8_t where = r.get<uint8_t>(); Vec3 pos = r.get<Vec3>();
            if (!r.ok || !std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) { where = 2; pos = {}; }
            char who[17] = {};
            if (r.ok && r.e - r.p >= 16) readName(r, who);   // 0.3.1+
            Spectator* sp = nullptr;
            for (Spectator& x : spectators_) if (x.ip == fromIp && x.id == session) sp = &x;
            if (!sp && spectators_.size() < 24) {
                spectators_.push_back({fromIp, session, now_, where, pos});
                sp = &spectators_.back();
                LOGI("net: spectator %s watching", ipStr(fromIp));
                if (where == 1) notice("A SPECTATOR IS WATCHING");
            }
            if (sp) { sp->seen = now_; sp->where = where; sp->pos = pos; if (who[0]) std::memcpy(sp->name, who, sizeof who); }
        } else if ((type == MSG_STATE || type == MSG_ROOM) && mode_ == Mode::Spectate) {
            SpecMatch* m = nullptr;
            for (SpecMatch& x : matches_) if (x.ip == fromIp) m = &x;
            if (!m && matches_.size() < 8) {
                matches_.emplace_back();
                m = &matches_.back();
                m->ip = fromIp;
                for (const LanGame& lg : games_) if (lg.ip == m->ip) std::memcpy(m->name, lg.name, sizeof m->name);
                LOGI("net: watching %s", ipStr(fromIp));
            }
            if (m) {
                m->lastSeen = now_;
                if (type == MSG_ROOM) { if (readRoom(r, m->room, m->lastRoomSeq)) { learnAddrs(m->room); m->people.arrived(m->room, now_); } }
                else {
                    readEvents(r, m->lastEventId, m->events);
                    if (m->events.size() > 64) m->events.erase(m->events.begin(), m->events.end() - 64);
                    if (seq > m->lastSeq) { m->lastSeq = seq; m->state.assign(r.p, r.e); m->fresh = true; m->stateSeen = now_; }
                }
            }
        } else if (type == MSG_LEAVE) {
            if (mode_ == Mode::Host && fromMember) removeMember(session, g);
            else if (fromHost) {
                LOGI("net: host closed the arena");
                dropRoom("HOST CLOSED THE ARENA");
            }
        } else if (type == MSG_REJECT && fromHost) {
            char why[33] = {};
            for (int i = 0; i < 32; ++i) why[i] = (char)r.get<uint8_t>();
            for (char& c : why) if (c && (c < 32 || c > 'Z')) c = ' ';
            LOGI("net: host refused: %s", why);
            dropRoom(why[0] ? why : "ARENA FULL");
        } else if (type == MSG_JOIN && mode_ == Mode::Host) {
            r.get<uint8_t>();   // "play now" from older builds: everyone now starts in the room's waiting area
            char jname[17] = {};
            if (r.e - r.p >= 16) readName(r, jname);   // 0.3.1+
            int jver = 0;   // (0.3.20+: their version, FAIR MATCHES; older: 0)
            if (r.ok && r.e - r.p >= 1) {
                char v[16] = {};
                const uint8_t n = r.get<uint8_t>();
                for (uint8_t i = 0; i < n && r.ok && r.e - r.p >= 1; ++i) { const char c = (char)r.get<uint8_t>(); if (i < 15) v[i] = c; }
                if (r.ok) jver = versionNumber(v);
            }
            // (0.3.30: then whether they take SEND MY SETTINGS; older games end at the version)
            const bool jtakes = r.ok && r.e - r.p >= 1 && (r.get<uint8_t>() & sendset::kJoinTakes) != 0;
            if (Member* m = member(session)) {   // (again: woken up, or following a new host; their version as they say now)
                if (m->ip == fromIp) { m->seen = now_; m->back = true; m->ver = jver; m->takes = jtakes; }
                continue;
            }
            if ((int)members_.size() >= np_ + kMaxWaiting) { reject(fromIp, "ARENA FULL"); continue; }
            Member m;
            m.ip = fromIp; m.id = session; m.seen = now_; m.active = now_;
            std::memcpy(m.name, jname, sizeof m.name);
            m.ver = jver;
            m.takes = jtakes;
            bool out = false;   // voted out of this arena for this session: by session, address or name
            for (const Removed& x : removed_) out |= x.id == session || x.ip == fromIp || (x.name[0] && !std::strcmp(x.name, m.name));
            if (out) { reject(fromIp, "REMOVED FROM THIS ARENA"); continue; }
            members_.push_back(m);
            compactTank(g, false);   // ... and gets into the tank through the queue (owner request)
            notice("A PLAYER IS WAITING");
            peerSeen_ = now_;
            LOGI("net: %s entered the room (%d people)", ipStr(fromIp), (int)members_.size());
        } else if (type == MSG_PING && (fromHost || fromMember)) {   // answer at once with the sender's own clock
            const double t = r.get<double>();
            if (r.ok) {
                Writer w; header(w, MSG_PONG, session_, 0); w.put(t);
                sendTo(w.b.data(), (int)w.b.size(), fromIp, kPort);
            }
        } else if (type == MSG_PONG && (fromHost || fromMember)) {
            const double t = r.get<double>();
            const float ms = float((now_ - t) * 1000.0);
            if (r.ok && ms >= 0.f && ms < 5000.f) {
                if (!pingN_ || ms < pingMin_) pingMin_ = ms;
                if (!pingN_ || ms > pingMax_) pingMax_ = ms;
                pingSum_ += ms;
                ++pingN_;
                lastPingMs_ = ms;
                // (BALL LOOK-AHEAD's lead: the round trip, smoothed; a passing stall moves it only a little)
                pingAvg_ = pingAvg_ <= 0 ? ms : pingAvg_ + (std::min(ms, pingAvg_ * 1.5f + 20.f) - pingAvg_) * 0.25f;
                if (fromMember)   // (host: each player's own, for CATCHES ONLINE)
                    fromMember->rttMs = fromMember->rttMs <= 0 ? ms
                                      : fromMember->rttMs + (std::min(ms, fromMember->rttMs * 1.5f + 20.f) - fromMember->rttMs) * 0.25f;
            }
        } else if (type == MSG_INPUT && fromMember) {
            fromMember->seen = now_;
            fromMember->back = true;
            peerSeen_ = now_;
            if (seq > fromMember->lastSeq) {
                const uint32_t prevSeq = fromMember->lastSeq;
                fromMember->lastSeq = seq;
                readInput(r, fromMember->in);
                // (each player's own numbers: with two guests playing while the host waits, one shared count read every
                // packet of the other's as millions lost; the owner's 2026-12-13 games logged "lost 3430473 of 3432094")
                if (inTank(fromMember->id)) countSeqOf(seq, prevSeq);
                // HAND TIMES (0.3.19): the player's clock when they took it, after the input (older builds: none)
                if (r.ok && r.e - r.p >= (long)sizeof(double)) {
                    const double ct = r.get<double>();
                    Member& m = *fromMember;
                    m.toy = {};   // (THE FUSHIGI BALL, 0.3.33: after the clock, only while it is out)
                    if (r.ok && r.e - r.p >= kToyBytes) m.toy = readToy(r, m.in.head);
                    if (std::isfinite(ct)) {
                        if (m.clockSet) m.clockOff -= (now_ - m.clockAt) * 0.005;   // (clocks drift a little)
                        const double off = ct - now_;
                        if (!m.clockSet || off > m.clockOff || off < m.clockOff - 1.0) { m.clockOff = off; m.clockSet = true; }
                        m.clockAt = now_;
                        m.sampleAt = ct - m.clockOff;   // (on our clock; a fixed delay behind, the same for every sample)
                    }
                }
            }
        } else if (type == MSG_KICKVOTE && fromMember) {
            const uint32_t target = r.get<uint32_t>();
            if (r.ok) countKickVote(target, session);
        } else if (type == MSG_QUEUE && fromMember) {
            const uint8_t v = r.get<uint8_t>();
            if (v == 2) { forfeit_ = session; continue; }
            bool want = v != 0;
            auto it = std::find(queue_.begin(), queue_.end(), session);
            if (want && it == queue_.end() && !inTank(session) && (int)queue_.size() < np_) queue_.push_back(session);   // full: stays waiting
            if (!want && it != queue_.end()) queue_.erase(it);
            hostRoomInfo();
        } else if (type == MSG_VOICE) {
            r.get<uint32_t>(); r.get<uint8_t>();
            if (!r.ok || r.e - r.p < kVoiceSamples) continue;
            const uint8_t* pcm = r.p;
            if (mode_ == Mode::Host) {   // a member or a spectator at this arena talks: pass it on to the room
                Spectator* sp = nullptr;
                for (Spectator& x : spectators_) if (x.ip == fromIp && x.id == session && x.where == 1) sp = &x;
                if (fromMember)
                    forwardVoice(session, inTank(session) ? VOICE_PLAYER : VOICE_WAITING, pcm, fromIp, session);
                else if (sp)
                    forwardVoice(session, VOICE_SPECTATOR, pcm, fromIp, session);
            } else if (fromHost || (mode_ == Mode::Spectate && presWhere_ == 1 && fromIp == presWatch_)) {
                Reader h{pkt + 14, pkt + n};   // re-read the speaker / role the host filled in
                VoiceFrame f; f.speaker = h.get<uint32_t>(); f.role = h.get<uint8_t>();
                if (f.speaker != session_ && f.role <= VOICE_SPECTATOR && voiceIn_.size() < 64) {
                    std::memcpy(f.data, pcm, kVoiceSamples);
                    voiceIn_.push_back(f);
                }
            }
        } else if (type == MSG_CAMERAS) {
            const uint8_t* body = r.p;
            uint32_t origin = r.get<uint32_t>();
            char team[17] = {};
            for (int i = 0; i < 16; ++i) team[i] = (char)r.get<uint8_t>();
            uint16_t len = r.get<uint16_t>();
            if (!r.ok || len > 400 || r.e - r.p < len) continue;
            if (mode_ == Mode::Host) {   // pass a teammate's cameras on to our spectators (not back to the sender)
                Writer w; header(w, MSG_CAMERAS, session_, 0);
                w.b.insert(w.b.end(), body, r.p + len);
                for (const Spectator& sp : spectators_) if (sp.id != origin) sendTo(w.b.data(), (int)w.b.size(), sp.ip, kPort);
            } else if (mode_ == Mode::Spectate && origin != session_) {
                std::memcpy(camTeam_, team, 17);
                camBlob_.assign(r.p, r.p + len);
                camFrom_ = origin;
                camFresh_ = true;
            }
        } else if (type == MSG_CROWD) {
            if (fromHost) readCrowd(r.p, r.e, crowd_, now_);
            else if (mode_ == Mode::Spectate)
                for (SpecMatch& m : matches_) if (m.ip == fromIp) readCrowd(r.p, r.e, m.crowd, now_);
        } else if (type == MSG_HEIRS && fromHost && !migrating_) {   // who hosts next, should our host go
            const uint8_t f = r.get<uint8_t>();
            char room[17] = {};
            readName(r, room);
            const uint8_t n = r.get<uint8_t>();
            std::vector<Heir> v;
            for (uint8_t i = 0; i < n && i < 12 && r.ok; ++i) {
                Heir h; h.id = r.get<uint32_t>(); h.ip = r.get<uint32_t>(); readName(r, h.name);
                if (r.ok && h.id && h.ip) v.push_back(h);
            }
            std::vector<Heir> out;   // (the people the host removed: in HEIRS since 0.3.13's review)
            const uint8_t k = r.p < r.e ? r.get<uint8_t>() : 0;
            for (uint8_t i = 0; i < k && i < 16 && r.ok; ++i) {
                Heir h; h.id = r.get<uint32_t>(); h.ip = r.get<uint32_t>(); readName(r, h.name);
                if (r.ok) out.push_back(h);
            }
            if (r.ok) { heirs_ = v; heirRemoved_ = out; heirFlags_ = f; std::memcpy(heirRoom_, room, sizeof heirRoom_); }
            // (SEND MY SETTINGS, hosts from 0.3.30: who takes them; an older host lists nobody, and can't pass one on)
            const uint8_t* tp = r.p;
            if (r.ok && !sendset::readTakers(tp, r.e, takers_)) takers_.clear();
        } else if (type == MSG_HANDOFF && fromHost) {   // the host hands the room to someone (maybe us)
            const uint32_t target = r.get<uint32_t>();
            const bool stays = r.get<uint8_t>() != 0;
            if (!r.ok || target == peerSession_) continue;
            prevHost_ = peerIp_; prevHostId_ = peerSession_;
            if (target == session_) { promote(g, stays, peerIp_, peerSession_); continue; }
            for (size_t i = 0; i < heirs_.size(); ++i)
                if (heirs_[i].id == target) { heirAt_ = i + 1; follow(heirs_[i]); break; }
        } else if (type == MSG_CLOSING && fromHost) {   // IDLE ROOMS: the room is about to close (0: it has)
            const uint16_t secs = r.get<uint16_t>();
            if (!r.ok) continue;
            if (secs == 0) {
                LOGI("net: the room closed (nobody moved)");
                dropRoom("ROOM CLOSED - NOBODY WAS PLAYING");
            } else {
                char msg[48];
                std::snprintf(msg, sizeof msg, "ROOM CLOSING IN %d SECONDS - MOVE TO STAY", (int)secs);
                notice(msg);
            }
        } else if (type == MSG_SETTINGS && (fromMember || fromHost)) {   // SEND MY SETTINGS (0.3.30)
            sendset::Offer o;
            if (!sendset::read(r.p, (size_t)(r.e - r.p), o)) continue;
            if (fromMember) {   // host: from someone in our room: for us, or passed on (theirs, as we say; one every 2 s)
                if (now_ - fromMember->settingsAt < 2.0) continue;
                fromMember->settingsAt = now_;
                o.from = session;
                if (o.to == session_) { offerCame(o); continue; }
                const Member* to = member(o.to);
                if (!to || to->local || !to->takes) continue;
                const std::vector<uint8_t> body = sendset::write(o);
                Writer w; header(w, MSG_SETTINGS, session_, 0);
                w.b.insert(w.b.end(), body.begin(), body.end());
                sendTo(w.b.data(), (int)w.b.size(), to->ip, kPort);
                LOGI("net: settings from %s passed on to %s", fromMember->name, to->name);
            } else if (o.to == session_) {   // client: from our host, for us (from the host, or someone it vouches for)
                if (!o.from) o.from = session;
                offerCame(o);
            }
        } else if (type == MSG_ROOM && fromHost) {
            peerSession_ = session;
            peerSeen_ = now_;
            if (migrating_) arrived();
            if (readRoom(r, room_, lastRoomSeq_)) { learnAddrs(room_); people_.arrived(room_, now_); }
        } else if (type == MSG_STATE && fromHost) {
            peerSession_ = session;   // the host's session, learned from its beacon or first snapshot
            peerSeen_ = now_;
            if (migrating_) arrived();
            readEvents(r, lastEventId_, pendingEvents_);   // every packet, even one overtaken by a newer snapshot
            if (seq > lastRecvSeq_) { countSeq(seq); lastState_.assign(r.p, r.e); gotState = true; } else ++statLate_;
        }
    }
    if (online_) {   // keep the relay session alive; say hello again until welcomed
        if (!vip_ && now_ - lastHello_ > 1.0) relayHello();
        else if (vip_ && now_ - lastRelayPing_ > 2.0) {
            lastRelayPing_ = now_;
            uint8_t b[21] = {};
            std::memcpy(b, &kRelayMagic, 4); b[4] = R_PING; std::memcpy(b + 5, token_, 16);
            rawSend(b, sizeof b, serverIp_, serverPort_);
        }
        if (now_ - lastRelayHeard_ > 12.0 && vip_) { vip_ = 0; notice("SERVER NOT RESPONDING"); LOGW("net: relay silent"); }
        bool anyKey = false;
        for (uint8_t k : statsKey_) anyKey |= k != 0;
        if (vip_ && anyKey && !keySent_) { relaySend(R_KEY, statsKey_, 16); keySent_ = true; }
        for (int k = 0; k < 8 && vip_ && keySent_ && !soundQ_.empty(); ++k) {   // (SOUND STUDIO's votes, a few at a time)
            const std::string f = soundQ_.begin()->first;
            uint8_t b[66];
            b[0] = (uint8_t)f.size();
            std::memcpy(b + 1, f.data(), f.size());
            b[1 + f.size()] = (uint8_t)(int8_t)soundQ_.begin()->second;
            relaySend(R_SOUNDVOTE, b, (int)f.size() + 2);
            LOGI("sound studio: vote %+d for %s sent", soundQ_.begin()->second, f.c_str());
            soundQ_.erase(soundQ_.begin());
        }
        for (int k = 0; k < 4 && vip_ && keySent_ && !trainQ_.empty(); ++k) {   // (TRAINING results, a few at a time)
            relaySend(R_TRAIN, trainQ_.front().data(), (int)trainQ_.front().size());
            LOGI("stats: training result sent (lesson %d)", trainQ_.front()[0]);
            trainQ_.erase(trainQ_.begin());
        }
        if (vip_ && mode_ == Mode::Host && now_ - lastTank_ > 3.0) {   // who is in the tank (stats go to them)
            lastTank_ = now_;
            uint32_t v[2] = {0, 0};
            for (int k = 0; k < 2 && np_ == 2; ++k) {   // (four players: no careers, they compare one-on-one matches)
                if (!slot_[k]) continue;
                for (const Member& m : members_) if (m.id == slot_[k]) v[k] = m.local ? vip_ : m.ip;
            }
            relaySend(R_TANK, v, 8);
        }
        if (vip_ && mode_ == Mode::Host && liveSet_ && now_ - lastLive_ > 1.0) {   // The Crowd: our match, for the fans
            lastLive_ = now_;
            // (four players, 0.3.23: 104 bytes more after the 82 every relay reads, which older relays leave: a 4, the
            // room, its team mode and THE ONE; for each of the four its colour (3), team, points (i16), health and out;
            // the four countries; players 2 and 3's names (16) and match counts (8 x u16). Players 0 and 1's names and
            // counts are the 82's)
            // (THE RULES, 0.3.32: two players, 6 bytes after the 82: a 2, the room, the rounds to win, THE EFFORT CARD's
            // level + 1, the match's or round's time (u16 s); four players, one byte after the 186: that level + 1.
            // Older relays read neither: they look at the 82, and at 186 bytes only after a 4)
            uint8_t b[82 + 104 + 1] = {};
            const int n = live_.np == 4 ? 82 + 104 + 1 : 82 + 6;
            b[0] = live_.state;
            std::memcpy(b + 1, live_.score, 4);
            b[5] = live_.nation[0]; b[6] = live_.nation[1];
            std::memcpy(b + 7, live_.rgb, 6);
            b[13] = live_.flags;
            const uint16_t cl = (uint16_t)std::min(65535.f, std::max(0.f, live_.clock * 10.f));
            std::memcpy(b + 14, &cl, 2);
            std::memcpy(b + 16, live_.name[0], 16); std::memcpy(b + 32, live_.name[1], 16);
            for (int k = 0; k < 2; ++k) {   // this match so far
                const MatchStats& s = live_.st[k];
                const uint16_t v[8] = {s.throws, s.onTarget, s.hits, s.blocks, s.faced, s.catches, s.strikes,
                                       (uint16_t)std::min(6000.f, std::max(0.f, s.topSpeed * 100.f))};
                std::memcpy(b + 48 + 16 * k, v, 16);
            }
            b[80] = live_.round; b[81] = live_.overtime;
            if (live_.np == 4) {
                uint8_t* q = b + 82;
                *q++ = 4; *q++ = live_.room; *q++ = live_.teamMode; *q++ = live_.theOne;
                for (int p = 0; p < 4; ++p) {
                    std::memcpy(q, live_.rgb4[p], 3); q += 3;
                    *q++ = live_.team4[p];
                    std::memcpy(q, &live_.points4[p], 2); q += 2;
                    *q++ = live_.health4[p];
                    *q++ = live_.out4[p];
                }
                for (int p = 0; p < 4; ++p) *q++ = live_.nation4[p];
                for (int p = 2; p < 4; ++p) {
                    std::memcpy(q, live_.name4[p], 16); q += 16;
                    const MatchStats& s = live_.st[p];
                    const uint16_t v[8] = {s.throws, s.onTarget, s.hits, s.blocks, s.faced, s.catches, s.strikes,
                                           (uint16_t)std::min(6000.f, std::max(0.f, s.topSpeed * 100.f))};
                    std::memcpy(q, v, 16); q += 16;
                }
                *q++ = live_.effort;
            } else {
                b[82] = 2; b[83] = live_.room; b[84] = live_.roundsToWin; b[85] = live_.effort;
                std::memcpy(b + 86, &live_.timeSecs, 2);
            }
            relaySend(R_LIVE, b, n);
        }
    }
    if (inRoom() && now_ - lastPingSent_ > 2.0) {   // the round trip: the client to its host, the host to each player
        lastPingSent_ = now_;
        Writer w; header(w, MSG_PING, session_, 0); w.put(now_);
        if (mode_ == Mode::Client && peerIp_) sendTo(w.b.data(), (int)w.b.size(), peerIp_, kPort);
        if (mode_ == Mode::Host)
            for (const Member& m : members_)
                if (!m.local && m.ip) sendTo(w.b.data(), (int)w.b.size(), m.ip, kPort);
    }
    if (inRoom() && peerSeen_ > 0 && now_ - statStart_ > 10.0) {
        double secs = now_ - statStart_;
        char ping[64] = "";
        if (pingN_) std::snprintf(ping, sizeof ping, ", ping %.0f ms (%.0f - %.0f)", pingSum_ / pingN_, pingMin_, pingMax_);
        if (statRecv_ && mode_ == Mode::Client && !inTank(session_))
            // (waiting or watching: the host sends us 30 of its snapshots a second, not every one it makes, so the gaps in
            // its numbering aren't losses: the line says how many came and how many it made. 2026-11-23: a viewer's 72.6%
            // "lost" was mostly snapshots never sent to her)
            LOGI("net stats: viewer recv %.0f pkt/s (viewers are sent 30), the host's snapshots %.0f a second, late/dup %u%s",
                 statRecv_ / secs, (statRecv_ + statLost_) / secs, statLate_, ping);
        else if (statRecv_)
            LOGI("net stats: %s recv %.0f pkt/s, lost %u of %u (%.1f%%), late/dup %u%s", mode_ == Mode::Host ? "host" : "client",
                 statRecv_ / secs, statLost_, statRecv_ + statLost_, 100.0 * statLost_ / std::max(1u, statRecv_ + statLost_), statLate_, ping);
        resetStats();
    }
    spectators_.erase(std::remove_if(spectators_.begin(), spectators_.end(), [&](const Spectator& sp) { return now_ - sp.seen > 4.0; }),
                      spectators_.end());
    if (serviceOnly) return false;   // (TRAINING: the upkeep only; the lesson steps the game)
    switch (mode_) {
    case Mode::Spectate: {
        if (now_ - lastSpectatePing_ > 0.2) {   // subscribe to every live host we can hear, saying where we are
            lastSpectatePing_ = now_;
            for (const LanGame& lg : games_) {
                if (now_ - lg.seen > 2.5) continue;
                uint8_t where = presWhere_ == 0 ? 0 : (presWatch_ == lg.ip ? 1 : 2);
                Writer w; header(w, MSG_SPECTATE, session_, 0); w.put(where); w.put(presPos_); writeName(w, name_);
                sendTo(w.b.data(), (int)w.b.size(), lg.ip, kPort);
            }
        }
        for (SpecMatch& m : matches_) {
            if (m.fresh) {
                Reader rs{m.state.data(), m.state.data() + m.state.size()};
                readState(rs, m.game, -1);
                m.fresh = false;
                m.smooth.arrived(m.game, now_);   // (SMOOTH VIEWS WHILE WAITING: spectators too)
                for (const LanGame& lg : games_) if (lg.ip == m.ip) std::memcpy(m.name, lg.name, sizeof m.name);
            }
            m.game.guestFrame(-1, dt);   // (its clock runs between snapshots: shield casters extend for who watches)
            m.smooth.apply(m.game, now_);
            m.people.apply(m.room, now_);
        }
        matches_.erase(std::remove_if(matches_.begin(), matches_.end(), [&](const SpecMatch& m) { return now_ - m.lastSeen > 4.0; }),
                       matches_.end());
        return false;   // the local game is not simulated while spectating
    }
    case Mode::Offline:   // practice: the bot in slot 1 (FOUR CORNERS: bots in the other three corners)
        g.tun.readyUp = false;   // (practice starts when you are there)
        if (g.tun.players == 4 ? g.np != 4 || !(g.pl[1].isBot && g.pl[2].isBot && g.pl[3].isBot) : g.np != 2 || !g.pl[1].isBot)
            g.resetWithBots(g.tun.players == 4 ? 0xEu : 2u);
        in[0] = local;
        return true;
    case Mode::Searching:
        if (now_ - searchStart_ > 1.5) { host(); LOGI("net: no host found, hosting"); }
        in[0] = local;
        return true;   // keep playing the bot while searching
    case Mode::Host: {
        // members who went quiet leave; our own input updates our member (we may be in the tank or waiting)
        std::vector<uint32_t> gone;
        for (const Member& m : members_) if (!m.local && now_ - m.seen > kMemberTimeout) gone.push_back(m.id);
        for (uint32_t id : gone) removeMember(id, g);
        if (Member* me = member(session_)) { me->in = local; me->seen = now_; }
        oneTurns_ = g.tun.oneTurns;
        if (promotedAt_ > 0) {   // a room we took over: did the room come with us?
            bool anyBack = false;
            for (const Member& m : members_) anyBack |= !m.local && m.back;
            if (anyBack) promotedAt_ = 0;   // (yes: it's ours now)
            else
                for (const LanGame& lg : games_) {
                    // nobody followed, and the old host still announces its room: it never went quiet, only our own
                    // connection did. Back to it (a copy of the room under the same name helps nobody)
                    if (lg.ip != prevHost_ || lg.session != prevHostId_ || lg.seen < promotedAt_ + 0.5) continue;
                    LOGW("net: the old host is still there: we go back to its room");
                    Heir h; h.id = prevHostId_; h.ip = prevHost_; std::memcpy(h.name, lg.name, sizeof h.name);
                    stepDown();
                    mode_ = Mode::Client; room_ = RoomInfo(); heirs_.clear();
                    follow(h);
                    notice("BACK TO THE ROOM - ITS HOST WAS STILL THERE");
                    return false;
                }
        }
        // IDLE ROOMS: who has moved lately; a player gone still leaves the tank; a room gone still closes
        for (Member& m : members_) {
            const PlayerInput& mi = m.local ? local : m.in;
            const bool hadHead = (m.refTracked & 1u) != 0;
            const uint8_t why = stirred(m.ref, m.refButtons, m.refTracked, mi);
            if (why != STIR_NONE) { m.active = now_; if (m.moves[why] < 65535) ++m.moves[why]; }
            if (hadHead && !mi.headTracked && m.lost < 65535) ++m.lost;
            if (!hadHead && mi.headTracked && m.found < 65535) ++m.found;
        }
        // (diagnostics, every minute: how long each person in the room has been still and what last counted as moving,
        // so a host's log says why a room stayed open; no positions, only counts)
        if (now_ - lastIdleLog_ >= 60.0) {
            lastIdleLog_ = now_;
            for (Member& m : members_) {
                LOGI("net: idle check: %s still %.0f s (moves: head %u, hands %u, buttons %u; head tracking %s, lost %u, found %u)",
                     m.local ? "the host" : (m.name[0] ? m.name : "a player"), now_ - m.active, m.moves[STIR_HEAD], m.moves[STIR_HAND],
                     m.moves[STIR_BUTTON], (m.refTracked & 1u) ? "on" : "off", m.lost, m.found);
                for (uint16_t& c : m.moves) c = 0;
                m.lost = m.found = 0;
            }
        }
        for (int p = 0; p < np_; ++p) {
            Member* m = member(slot_[p]);
            if (!m || now_ - m->active < awayAfter_) continue;
            char msg[48];
            if (m->local) std::snprintf(msg, sizeof msg, "YOU WERE AWAY - MOVED TO THE WAITING AREA");
            else std::snprintf(msg, sizeof msg, "%s WAS AWAY - MOVED OUT", m->name[0] ? m->name : "A PLAYER");
            LOGI("net: %s stood still for %.0f s: out of the tank", m->local ? "the host" : m->name, now_ - m->active);
            for (uint32_t& s : slot_) if (s == m->id) s = 0;
            compactTank(g, true);
            notice(msg);
            break;
        }
        queue_.erase(std::remove_if(queue_.begin(), queue_.end(), [&](uint32_t id) { const Member* m = member(id); return !m || now_ - m->active >= awayAfter_; }),
                     queue_.end());
        {
            double last = 0;
            for (const Member& m : members_) last = std::max(last, m.active);
            const double idle = now_ - last;
            if (idle >= idleClose_) {
                Writer w; header(w, MSG_CLOSING, session_, 0); w.put<uint16_t>(0);
                for (const Member& m : members_) if (!m.local) sendTo(w.b.data(), (int)w.b.size(), m.ip, kPort);
                LOGI("net: nobody moved for %.0f s: the room closes", idle);
                closeRoom();
                members_.clear();   // (so leave() closes it rather than handing it over)
                leave();
                notice("ROOM CLOSED - NOBODY WAS PLAYING");
                return false;
            }
            if (idle >= idleClose_ - 60.0 && now_ - lastClosingWarn_ >= 10.0) {
                lastClosingWarn_ = now_;
                const int secs = std::max(1, (int)std::ceil(idleClose_ - idle));
                Writer w; header(w, MSG_CLOSING, session_, 0); w.put<uint16_t>((uint16_t)secs);
                for (const Member& m : members_) if (!m.local) sendTo(w.b.data(), (int)w.b.size(), m.ip, kPort);
                char msg[48];
                std::snprintf(msg, sizeof msg, "ROOM CLOSING IN %d SECONDS - MOVE TO STAY", secs);
                notice(msg);
            } else if (idle < idleClose_ - 60.0) {
                lastClosingWarn_ = 0;
            }
        }
        if (now_ - lastHeirs_ > 1.0) sendHeirs();
        if (forfeit_) {   // a player gave up: out to the waiting area, the bot or the queue takes the place
            const uint32_t id = forfeit_;
            forfeit_ = 0;
            if (inTank(id)) {
                for (uint32_t& s : slot_) if (s == id) s = 0;
                compactTank(g, true);
                notice("PLAYER FORFEITED");
                LOGI("net: forfeit -> waiting area");
            }
        }
        if ((g.tun.players == 4 ? 4 : 2) != g.np || np_ != g.np) compactTank(g, true);   // the rules changed the places
        fillTank(g);
        // rotation: a finished match of two humans or with someone queued empties the tank after a short pause; a room
        // for four, after every match (owner, 2026-11-03: everyone back to the waiting area, JOIN QUEUE to play again)
        const bool rotateRule = humans() == np_ || (humans() >= 1 && (!queue_.empty() || np_ == 4));
        g.tun.readyUp = np_ == 4;   // READY UP: a room for four starts when every person in the tank pressed A
        if (rotateRule && g.match == MatchState::MatchSummary) {
            if (rotateAt_ == 0) { rotateAt_ = now_ + kRotateDelay; notice("NEXT PLAYERS UP SOON"); }
            else if (now_ > rotateAt_) rotate(g);
        } else if (g.match != MatchState::MatchSummary) {
            rotateAt_ = 0;
        }
        hostRoomInfo();
        if (now_ - lastBeacon_ > 0.5) {
            lastBeacon_ = now_;
            int waiting = (int)room_.members.size();
            Writer w; header(w, MSG_BEACON, session_, 0);   // beacons stay out of the sequence (loss stats)
            for (int i = 0; i < 16; ++i) w.put<uint8_t>((uint8_t)roomName_[i]);
            w.put<uint8_t>(g.tun.advanced); w.put<uint8_t>((int)members_.size() >= np_ + kMaxWaiting);
            w.put<int16_t>((int16_t)g.teamScore(0)); w.put<int16_t>((int16_t)g.teamScore(1)); w.put<float>(g.roundClock);
            w.put<uint8_t>((uint8_t)std::min<size_t>(255, spectators_.size()));
            w.put<uint8_t>((uint8_t)waiting); w.put<uint8_t>((uint8_t)queue_.size()); w.put<uint8_t>((uint8_t)humans());
            w.put<uint8_t>(g.tun.shields); w.put<int8_t>((int8_t)g.tun.knuckleMode);   // MATCH OPTIONS (0.3.8)
            w.put<float>(g.tun.basicMatchTime); w.put<float>(g.tun.advancedRoundTime);
            w.put<uint8_t>(g.tun.experimental); w.put<uint8_t>((uint8_t)g.tun.expRoom);   // 0.3.12
            w.put<uint8_t>((uint8_t)g.np); w.put<uint8_t>((uint8_t)g.tun.teamMode);
            for (int t = 0; t < 4; ++t) w.put<int16_t>((int16_t)(t < g.teamCount() ? g.teamScore(t) : 0));
            w.put<uint32_t>(prevHost_);   // 0.3.13: a room handed over says from whom (its spectators follow it)
            sendTo(w.b.data(), (int)w.b.size(), INADDR_BROADCAST, kPort);
        }
        if (now_ - lastRoomSent_ > 1.0 / 15.0) { lastRoomSent_ = now_; sendRoom(); }
        // the game is stepped with the tank players' inputs; an empty place = a bot (Game fills its input)
        for (int p = 0; p < kMaxPlayers; ++p) {
            in[p] = PlayerInput();
            g.seenLate[p] = 0.f;
            if (!slot_[p] || p >= np_) continue;
            if (Member* m = member(slot_[p])) {
                in[p] = m->local ? local : m->in;
                // CATCHES ONLINE: how late this player sees the balls (their round trip; Game::sawBallNear)
                if (!m->local && m->rttMs > 0) g.seenLate[p] = m->rttMs / 1000.f;
                // HAND TIMES: when they took this input, on the game's clock
                if (!m->local && m->sampleAt >= 0) in[p].sampleT = (float)(g.now - (now_ - m->sampleAt));
                else in[p].sampleT = -1.f;
            }
        }
        if (rotateRule && g.match == MatchState::MatchSummary)   // no skipping the rotation with A (A is READY before a match)
            for (int p = 0; p < kMaxPlayers; ++p) in[p].buttonA = false;
        if (!humans()) { sendIdleState(g); return false; }   // empty tank: the arena idles until someone queues
        if (resumeWait_ > 0) {   // a match taken over: paused until its players have found us (or the wait is up)
            bool all = true;
            for (int p = 0; p < np_; ++p) if (const Member* m = member(slot_[p])) all &= m->back;
            if (!all && now_ < resumeWait_) return false;
            resumeWait_ = 0;
            notice("THE MATCH GOES ON");
            LOGI("net: the match goes on (%s)", all ? "everyone is back" : "waited long enough");
        }
        const uint8_t bots = wantBots();
        uint8_t now = 0;
        for (int p = 0; p < g.np; ++p) now |= g.pl[p].isBot ? (uint8_t)(1u << p) : 0;
        if (now != bots) g.resetWithBots(bots);
        return true;   // caller steps; snapshot is sent via sendState
    }
    case Mode::Client: {
        // the snapshots do not say who is a bot: take it from the room (only slot 1 can be the host's bot). A flag
        // left over from practice or the lobby made the host flicker between its own look and the bot's, unsmoothed.
        if (joinRules_) listedRules(g);
        for (int p = 0; p < kMaxPlayers; ++p) g.pl[p].isBot = room_.isBot(p);
        if (localSlot() < 0)
            for (const LanGame& lg : games_) if (lg.ip == peerIp_ && now_ - lg.seen < 3.0) g.tun.advanced = lg.advanced;
        if (peerIp_) {   // (none while we look for where our room went)
            Writer w; header(w, MSG_INPUT, session_, ++seq_); writeInput(w, local);
            w.put(now_);   // HAND TIMES: when this was taken, on our clock (older hosts stop reading before it)
            if (localToy_.on && localSlot() < 0) writeToy(w, localToy_);   // (THE FUSHIGI BALL, waiting: older hosts stop before it)
            sendTo(w.b.data(), (int)w.b.size(), peerIp_, kPort);
        }
        const bool known = localSlot() >= 0 ||
                           std::any_of(room_.members.begin(), room_.members.end(), [&](const RoomInfo::Member& m) { return m.id == session_; });
        if (!known && !migrating_ && peerIp_ && now_ - lastJoin_ > 1.0) sendJoin(joinPlay_);   // the JOIN may have been lost: ask again until the room lists us
        const int s = localSlot();
        if (gotState) stateAt_ = now_;
        // BALL LOOK-AHEAD (Game::lookAhead): the balls one round trip ahead of the host's latest snapshot. Each frame
        // starts again from that snapshot (a frame without a new one too: the last frame's balls were already ahead)
        const bool ahead = s >= 0 && lookAhead_ && pingAvg_ > 0 && !migrating_ && !lastState_.empty() && now_ - stateAt_ < 0.5;
        if (gotState || ahead) {
            Reader rs{lastState_.data(), lastState_.data() + lastState_.size()};
            readState(rs, g, s);
        }
        if (s < 0 && !migrating_) {   // SMOOTH VIEWS WHILE WAITING: in the waiting area, the room drawn between snapshots
            if (gotState) smooth_.arrived(g, now_);
            smooth_.apply(g, now_);
        } else {
            smooth_.reset();
        }
        people_.apply(room_, now_);   // (SMOOTH PEOPLE WAITING: the tank's players see them too)
        g.events.swap(pendingEvents_);
        pendingEvents_.clear();
        if (s >= 0) g.pl[s].in = local;
        bool looked = false;
        if (ahead) {
            // how far: to where the host's clock will be when what I do now reaches it. Its snapshots say its clock;
            // the quickest of them tells how its clock runs against ours (a late packet only looks further behind),
            // so the lead runs smoothly however unevenly they arrive (owner's test, 2026-11-05: the ball shook when the
            // lead came from each snapshot's own arrival). Hosts before 0.3.15: the round trip and the snapshot's age
            float lead = pingAvg_ / 1000.f + (float)(now_ - stateAt_);
            if (g.ahead.snapNow >= 0) {
                if (gotState) {
                    const double off = g.ahead.snapNow - now_;
                    if (!hostOffSet_ || off > hostOff_ || off < hostOff_ - 1.0) { hostOff_ = off; hostOffSet_ = true; }
                }
                hostOff_ -= dt * 0.005;   // (clocks drift a little: the quickest packets keep it honest)
                lead = (float)(now_ + hostOff_ - g.ahead.snapNow) + pingAvg_ / 1000.f;
            }
            looked = g.lookAhead(s, lead, dt);
        }
        if (!looked) g.guestFrame(s, dt);   // (the clock, my hands and the ball in my hand, without it too)
        (void)in;
        if (migrating_) {   // HOST HANDOFF: knocking on the new host's door until it answers (or the next one's)
            // one of the people in line already hosts the room (its beacon says so): straight there
            for (size_t i = 0; i < heirs_.size(); ++i)
                if (heirs_[i].id != peerSession_ && heirBeacon(heirs_[i].id, heirs_[i].ip, migrateFrom_)) { heirAt_ = i + 1; follow(heirs_[i]); break; }
            if (scoutUntil_ > 0) {   // (woken up: nobody hosts it any more)
                if (now_ > scoutUntil_) { LOGI("net: our room is gone"); dropRoom("THE ROOM HAS CLOSED"); }
            } else {
                if (now_ - lastJoin_ > 0.5) sendJoin(false);
                if (now_ > migrateUntil_) nextHeir(g);
            }
        } else if (!peerConnected() && now_ - peerSeen_ > kHostQuiet && wokeAndHostThere()) {
            // WOKEN UP (the owner's session, 2026-11-14: four times a headset back from sleep took over a room whose host
            // was still there, for a second, and went back): the host still announces its room, so it is there and only
            // we were away. Keep asking it to let us back in (at most kWakeKnock), rather than take the room over
            if (now_ - lastJoin_ > 1.0) sendJoin(joinPlay_);
            if (now_ - peerSeen_ > kHostQuiet + 1.0 && !noticeText()) notice("REJOINING THE ROOM");
        } else if (!peerConnected() && now_ - peerSeen_ > kHostQuiet) {
            if (wokeAt_ > 0) LOGW("net: back from sleep, the host stopped announcing its room");
            wokeAt_ = 0;
            if (!heirs_.empty()) {   // the host is gone: the room goes on with the next in line
                LOGW("net: host lost: handing the room over");
                notice("THE HOST LEFT - HANDING THE ROOM OVER");
                prevHost_ = peerIp_; prevHostId_ = peerSession_; heirAt_ = 0;
                nextHeir(g);
            } else {
                LOGW("net: host lost");
                dropRoom("CONNECTION TO HOST LOST");
            }
        } else if (now_ - peerSeen_ > 1.5 && !heirs_.empty() && !noticeText()) {
            notice("HOST NOT RESPONDING - HOLD ON");
        }
        return false;
    }
    }
    return true;
}

// woken up: the host still announces its room (a beacon in the last 3 s), or our new session on the relay has not had
// time to hear one yet; within kWakeKnock of waking. Back in touch with the host: no longer woken
bool Net::wokeAndHostThere() {
    if (wokeAt_ <= 0) return false;
    if (peerConnected() || now_ - wokeAt_ > kWakeKnock) {
        if (!peerConnected()) LOGW("net: back from sleep, the host did not let us back in for %.0f s", now_ - wokeAt_);
        wokeAt_ = 0;
        return false;
    }
    if (now_ - wokeAt_ < kHostQuiet + 4.0) return true;   // (a new relay session: its first beacons take a moment)
    for (const LanGame& lg : games_)
        if (lg.ip == peerIp_ && lg.session == peerSession_ && now_ - lg.seen < 3.0) return true;
    return false;
}

size_t Net::snapshotBytes(const Game& g) {
    std::deque<SentEvent> log;
    for (int i = 0; i < 24; ++i) log.push_back({(uint32_t)i + 1, 0.0, GameEvent{EventType::Bounce, 0, -1, {}, 0.f}});
    Writer w; header(w, MSG_STATE, 1, 1); writeEvents(w, log); writeState(w, g);
    return w.b.size();
}
bool Net::snapshotInto(const Game& g, Game& into, size_t cut) {
    Writer w; writeState(w, g);
    Reader r{w.b.data(), w.b.data() + w.b.size() - std::min(cut, w.b.size())};
    return readState(r, into, -1);
}

bool Net::inputInto(const PlayerInput& in, PlayerInput& into, bool waiting) {
    Writer w;
    if (waiting) writePose(w, in); else writeInput(w, in);
    Reader r{w.b.data(), w.b.data() + w.b.size()};
    if (waiting) readPose(r, into); else readInput(r, into);
    return r.ok;
}

bool Net::slowStateDue(double now, double& last) {
    const double gap = 1.0 / 30.0;
    if (now - last < gap) return false;
    last += gap;
    if (now - last >= gap) last = now;   // (the first, or after a stall: from now, not a burst to catch up)
    return true;
}

// AN EMPTY TANK'S ARENA (0.3.33; the owner and ASTROBLEEM, 2026-12-26: straight from FIREBALL BLITZ practice into a SQUARE
// room with nobody in its tank, one stood beside FIREBALL BLITZ's arena and the other saw them out of place). Snapshots
// say which arena a room has, and none went out while its tank was empty: whoever came in kept the arena they last
// played. Now one goes out twice a second (older games read it too), and a game that joins starts from the room's row
// in the list (older hosts send that as well)
void Net::sendIdleState(const Game& g) {
    if (now_ - lastIdleState_ < 0.5) return;
    lastIdleState_ = now_;
    while (!eventLog_.empty() && now_ - eventLog_.front().t > 0.3) eventLog_.pop_front();
    Writer w; header(w, MSG_STATE, session_, ++seq_); writeEvents(w, eventLog_); writeState(w, g);
    for (const Member& m : members_) if (!m.local) sendTo(w.b.data(), (int)w.b.size(), m.ip, kPort);
    for (const Spectator& sp : spectators_) sendTo(w.b.data(), (int)w.b.size(), sp.ip, kPort);
}

void Net::listedRules(Game& g) {
    joinRules_ = false;
    for (const LanGame& lg : games_) {
        if (lg.ip != peerIp_) continue;
        Tunables& t = g.tun;
        t.experimental = lg.experimental; t.expRoom = lg.expRoom; t.players = lg.players == 4 ? 4 : 2; t.teamMode = lg.teamMode;
        t.advanced = lg.advanced; t.shields = lg.shields; t.knuckleMode = lg.knuckleMode;
        t.basicMatchTime = std::min(3600.f, lg.matchTime); t.advancedRoundTime = std::min(3600.f, lg.roundTime);
        g.resetWithBots((1u << t.players) - 1u);   // (nothing of the match just left: an empty tank until the host's comes)
        // FIREBALL BLITZ moved the places round its ring, and this reset does while its collision is still in use: the
        // room's own again (a FIREBALL BLITZ room's ring comes with the host's first snapshot, which asks for ringMask 0)
        const Tunables def;
        for (int p = 0; p < kMaxPlayers; ++p) { t.start[p] = def.start[p]; t.spawner[p] = def.spawner[p]; }
        g.ringMask = 0;
        return;
    }
}

void Net::sendState(const Game& g) {
    if (mode_ != Mode::Host) return;
    for (const GameEvent& e : g.events) eventLog_.push_back({nextEventId_++, now_, e});
    while (!eventLog_.empty() && (now_ - eventLog_.front().t > 0.3 || eventLog_.size() > 24)) eventLog_.pop_front();
    bool anyone = !spectators_.empty();
    for (const Member& m : members_) anyone |= !m.local;
    if (!anyone) return;
    // full rate (every frame) to the two players in the tank; 30 Hz to the people outside and spectators (bandwidth,
    // and the relay's per-player rate limit). STEADY UPDATES WHILE WAITING (0.3.26): the time steps on by a 30th of a
    // second, not to the frame that sent, so it is 30 a second at 72, 90 or 120 fps (it was rounded up to whole frames:
    // 22 to 24 a second); more than one behind (a stall) starts again from now rather than sending a burst
    const bool slow = slowStateDue(now_, lastSlowState_);
    Writer w; header(w, MSG_STATE, session_, ++seq_); writeEvents(w, eventLog_); writeState(w, g);
    for (const Member& m : members_) {
        if (m.local) continue;
        const bool player = inTank(m.id);
        if (player || slow) sendTo(w.b.data(), (int)w.b.size(), m.ip, kPort);
    }
    if (slow) for (const Spectator& sp : spectators_) sendTo(w.b.data(), (int)w.b.size(), sp.ip, kPort);
}
