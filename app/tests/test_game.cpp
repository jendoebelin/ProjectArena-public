// Desktop tests for the Project Arena gameplay simulation, run against the real baked arena collision.
// Build/run: tools/run_tests.bat
#define _CRT_SECURE_NO_WARNINGS
#include "../src/ctl_kinds.h"
#include "../src/game.h"
#include "../src/avatar.h"
#include "../src/record.h"
#include "../src/net.h"   // (RoomInfo: REPLAYS, roomKeep)
#include "../src/clip.h"
#include "../src/icons.h"
#include "../src/training.h"
#include "../src/controls.h"
#include "../src/flight_sound.h"
#include "../src/sound_levels.h"
#include "../src/sound_shape.h"
#include "../src/motion_log.h"
#include "../src/effort.h"
#include "../src/body_map.h"
#include "../src/units.h"
#include "../src/passthrough_look.h"
#include "../src/code_rain.h"
#include "../src/gauntlet_fx.h"
#include "../src/buzz_feel.h"
#include "../src/saved_rules.h"
#include "../src/held_trail.h"
#include <chrono>
#include <functional>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <algorithm>
#include <chrono>

static int g_fail = 0, g_pass = 0;
#define CHECK(c, msg) do { if (c) { ++g_pass; std::printf("  ok   %s\n", msg); } else { ++g_fail; std::printf("  FAIL %s  (%s:%d)\n", msg, __FILE__, __LINE__); } } while (0)

static std::vector<CollisionTri> loadCol(const char* path) {
    std::vector<CollisionTri> out;
    FILE* f = std::fopen(path, "rb");
    if (!f) { std::printf("cannot open %s\n", path); std::exit(2); }
    std::vector<uint8_t> bytes;
    uint8_t buf[4096];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) bytes.insert(bytes.end(), buf, buf + n);
    std::fclose(f);
    out = parseCollision(bytes.data(), bytes.size());
    if (out.empty()) { std::printf("%s is not an arena.col\n", path); std::exit(2); }
    return out;
}

static const Quat kFaceP0 = Quat::axisAngle({0, 1, 0}, deg2rad(-90));   // -Z -> +X
static const Quat kFaceP1 = Quat::axisAngle({0, 1, 0}, deg2rad(90));    // -Z -> -X

static PlayerInput standing(const Game& g, int p) {
    PlayerInput in;
    in.headTracked = true;
    Quat face = p == 0 ? kFaceP0 : kFaceP1;
    in.head = {face, g.tun.start[p] + Vec3{0, 1.65f, 0}};
    for (int h = 0; h < 2; ++h) {
        in.hand[h].tracked = true;
        in.hand[h].grip = {face, g.tun.start[p] + Vec3{p == 0 ? 0.2f : -0.2f, 1.0f, (h == 0 ? -0.3f : 0.3f) * (p == 0 ? 1.f : -1.f)}};
    }
    return in;
}

static bool hasEvent(const std::vector<GameEvent>& ev, EventType t, int player = -2) {
    for (auto& e : ev) if (e.type == t && (player == -2 || e.player == player)) return true;
    return false;
}

// one step with a copy of the inputs: g.np of them (`in` holds that many: two, or four in a game for four; the game
// reads and writes back one per player, so a two-entry copy for a four-player game ran past its end)
static void stepCopy(Game& g, const PlayerInput* in) {
    PlayerInput tmp[kMaxPlayers];
    for (int p = 0; p < g.np; ++p) tmp[p] = in[p];
    g.step(1.f / 72, tmp);
}

static void run(Game& g, PlayerInput* in, float seconds, std::vector<GameEvent>* log = nullptr) {
    for (float t = 0; t < seconds; t += 1.f / 72) {
        stepCopy(g, in);
        if (log) log->insert(log->end(), g.events.begin(), g.events.end());
    }
}

static void grabBall(Game& g, PlayerInput* in, int h = 1) {
    Vec3 off = in[0].hand[h].grip.q.rotate(g.holdLocal(h));   // (the palm on it: THE PICKUP, 0.3.29; the launcher before)
    in[0].hand[h].grip.p = g.pl[0].ball.pos - off;
    in[0].hand[h].trigger = 1;
    stepCopy(g, in);
}

static void swingAndRelease(Game& g, PlayerInput* in, Vec3 dir, float speed, std::vector<GameEvent>& log, int h = 1) {
    for (int i = 0; i < 15; ++i) {
        in[0].hand[h].grip.p += dir * (speed / 72);
        stepCopy(g, in);
        log.insert(log.end(), g.events.begin(), g.events.end());
    }
    in[0].hand[h].trigger = 0;
    stepCopy(g, in);
    log.insert(log.end(), g.events.begin(), g.events.end());
}

// a passive human opponent standing at the far end
// (the rules the mechanics tests were written against: 0.3.30's STANDARD, LIVELY WALLS and every other option at
// regulation, so each option is measured on its own. The STANDARD from 0.3.31, the owner's save of 2026-12-13, has its
// own tests: THE EFFORT CARD, the defaults, UNBEATABLE)
static void rules0330(Tunables& t) { t.setEffort(Tunables::EFFORT_LESSER); t.wallsLively = true; }

static Game makeGame(const std::vector<CollisionTri>& tris, PlayerInput in[2], bool advanced = false) {
    Game g; g.setArena(tris); g.tun.advanced = advanced; g.tun.meetTime = 0; rules0330(g.tun); g.reset(false);   // no centre meeting
    in[0] = standing(g, 0); in[1] = standing(g, 1);
    run(g, in, 3.6f);
    return g;
}

// fire player 1's ball straight at a point from 0.6 m in front of player 1
static void fireOpponentBall(Game& g, Vec3 target, float speed = 10.f) {
    Ball& b = g.pl[1].ball;
    b.pos = g.tun.start[1] + Vec3{-0.6f, 1.6f, 0};
    b.state = BallState::Flying;
    b.vel = normalize(target - b.pos) * speed;
    b.speedLimit = speed;
    b.instigator = 1;
    b.scored = false;
    b.spin = {};
}

static Vec3 xform(const Mat4& M, const Vec3& p) {
    return {M.m[0] * p.x + M.m[4] * p.y + M.m[8] * p.z + M.m[12], M.m[1] * p.x + M.m[5] * p.y + M.m[9] * p.z + M.m[13],
            M.m[2] * p.x + M.m[6] * p.y + M.m[10] * p.z + M.m[14]};
}

// KNUCKLE RETURNS: CLASSIC (0.3.33): knuckles and shields as the reference's (re/knuckle, 2026-12-21)
// THE CLASSIC THROW (0.3.33): the hand's speed at the controller (a wrist snap doesn't add the launcher point's swing),
// and strikes on throws and returns; with a 0.3.32 game in the match, REGULATION
static void testClassicThrow(const std::vector<CollisionTri>& tris) {
    auto swing = [&](int throwPower, int strikes, int version) {
        PlayerInput in[2];
        Game g = makeGame(tris, in);
        g.tun.setEffort(Tunables::EFFORT_CLASSIC);
        g.tun.throwPower = throwPower;
        g.tun.matchVersion = version;
        g.pl[1].strikesAgainst = strikes;   // (player 0's strikes: hits on player 1's zone)
        // the right hand moves forward at 3.25 m/s for 0.3 s, its wrist turning 8 rad/s (a snap) about the up axis
        const Vec3 start = in[0].hand[1].grip.p;
        Vec3 v{};
        for (int i = 0; i < 22; ++i) {
            const float t = i / 72.f;
            in[0].hand[1].grip.p = start + Vec3{3.25f * t, 0, 0};
            in[0].hand[1].grip.q = Quat::axisAngle({0, 1, 0}, -8.f * t);
            in[0].hand[1].tracked = true;
            stepCopy(g, in);
        }
        v = g.handVelocity(0, 1, g.now);
        return std::make_pair(length(v), g.throwSpeedFromHandSpeed(length(v), 0));
    };
    const auto cls = swing(4, 0, Tunables::kVerAll), reg = swing(0, 0, Tunables::kVerAll), old = swing(4, 0, 3032);
    const auto cls4 = swing(4, 4, Tunables::kVerAll);
    std::printf("[the CLASSIC throw: hand 3.25 m/s with a wrist snap: CLASSIC reads %.2f m/s, ball %.2f (with 4 strikes %.2f); "
                "REGULATION reads %.2f, ball %.2f; with a 0.3.32 game %.2f]\n", cls.first, cls.second, cls4.second, reg.first,
                reg.second, old.first);
    CHECK(std::fabs(cls.first - 3.25f) < 0.1f && std::fabs(cls.second - 7.f) < 0.25f && reg.first > cls.first + 0.2f &&
              std::fabs(old.first - reg.first) < 1e-3f && std::fabs(cls4.second - 3.25f / 6.5f * 16.f) < 0.25f,
          "THROW POWER: CLASSIC: the controller's own speed (a wrist snap adds nothing), 2.15 times it, 0.5 a strike; "
          "with a 0.3.32 game: REGULATION's");
    Tunables t; t.setEffort(Tunables::EFFORT_CLASSIC);
    Tunables o = t; o.matchVersion = 3032;
    CHECK(t.throwPower == 4 && t.strikeSpeed == 4 && t.classicThrowNow() && !t.naturalThrowNow() && !t.fullThrowNow() &&
              t.perStrike() == 0.5f && t.returnPerStrike() == 0.5f && t.effortNow() == Tunables::EFFORT_CLASSIC &&
              !o.classicThrowNow() && o.strikeSpeedNow() == 0 && o.perStrike() == 0.5f && o.returnPerStrike() == 0.f,
          "CLASSIC sets THROW POWER: CLASSIC and STRIKES: THROWS AND RETURNS (0.5 a strike on each); a 0.3.32 game: REGULATION");
    // a slow throw (2.15 m/s, under 2.8): the original's toss, juggling home to the spawner; REGULATION's flies on
    auto toss = [&](int throwPower) {
        PlayerInput in[2];
        Game g = makeGame(tris, in);
        g.tun.setEffort(Tunables::EFFORT_CLASSIC);
        g.tun.throwPower = throwPower;
        Ball& b = g.pl[0].ball;
        g.serve(0, g.idlePoint(0) + Vec3{1.0f, 0.3f, 0.f}, {1, 0, 0}, 2.15f, {}, false);
        const bool jug = b.juggling;
        float home = -1;
        for (float t = 0; t < 4.f && home < 0; t += 1.f / 72) {
            stepCopy(g, in);
            if (g.pl[0].ball.state == BallState::Idle) home = t;
        }
        return std::make_pair(jug, home);
    };
    const auto tc = toss(4), tr = toss(0);
    CHECK(tc.first && tc.second > 0.1f && tc.second < 3.f && !tr.first,
          "THROW POWER: CLASSIC: a throw at 2.8 m/s or slower is the original's toss, juggling home to the spawner; "
          "REGULATION's flies on");
    // the original's lancer: held while the trigger is fully pulled, let go as it leaves that (0.8); held at the launcher
    auto heldAt = [&](int throwPower, float trig) {
        PlayerInput in[2];
        Game g = makeGame(tris, in);
        g.tun.setEffort(Tunables::EFFORT_CLASSIC);
        g.tun.throwPower = throwPower;
        Ball& b = g.pl[0].ball;
        b.state = BallState::Held; b.heldHand = 1;
        in[0].hand[1].trigger = 1.f; in[0].hand[1].tracked = true;
        stepCopy(g, in);
        const bool full = b.state == BallState::Held;
        const Pose hp = g.handPose(0, 1);
        const Vec3 local = hp.q.conj().rotate(b.pos - hp.p);
        in[0].hand[1].trigger = trig;
        for (int i = 0; i < 6; ++i) stepCopy(g, in);   // (CLASSIC: launched classicSpinHalf after the release)
        return std::make_tuple(full, b.state == BallState::Held, local);
    };
    const auto c7 = heldAt(4, 0.85f), c9 = heldAt(4, 0.95f), r7 = heldAt(0, 0.7f);
    const Tunables T;
    std::printf("[the lancer: CLASSIC 0.7 held %d->%d at (%.3f %.3f %.3f); 0.9 held %d; REGULATION 0.7 held %d at (%.3f %.3f %.3f)]\n",
                std::get<0>(c7), std::get<1>(c7), std::get<2>(c7).x, std::get<2>(c7).y, std::get<2>(c7).z, std::get<1>(c9),
                std::get<1>(r7), std::get<2>(r7).x, std::get<2>(r7).y, std::get<2>(r7).z);
    CHECK(std::get<0>(c7) && !std::get<1>(c7) && std::get<1>(c9) && std::get<1>(r7) &&
              length(std::get<2>(c7) - T.classicHoldOffset) < 0.01f && length(T.classicHoldOffset) < 0.2f && length(std::get<2>(r7) - T.holdOffset) < 0.01f &&
              T.classicTrigger(0.89f) < 0.35f && T.classicTrigger(0.91f) > 0.35f && T.classicTrigger(0.94f) > 0.55f &&
              std::fabs(T.classicTrigger(1.f) - 1.f) < 1e-5f,
          "THROW POWER: CLASSIC: the ball held while the trigger is fully pulled, let go under 0.9 (REGULATION's holds at "
          "0.7), and held where the original holds it, beside the fist before its shield (THE CLASSIC HOLD; "
          "REGULATION's in the fist)");
    {   // a controller away for a moment (trigger 0, not tracked) lets nothing go: held when it is back with its trigger still
        // pulled; let go when it is back with it open (the 0.3.33 review)
        auto dropout = [&](int throwPower, int frames, float back) {
            PlayerInput in[2];
            Game g = makeGame(tris, in);
            g.tun.setEffort(Tunables::EFFORT_CLASSIC);
            g.tun.throwPower = throwPower;
            Ball& b = g.pl[0].ball;
            b.state = BallState::Held; b.heldHand = 1;
            in[0].hand[1].trigger = 1.f; in[0].hand[1].tracked = true;
            for (int i = 0; i < 4; ++i) stepCopy(g, in);
            // (every step looked at: a ball let go by a still hand is caught again by its pulled trigger within a few frames)
            bool kept = b.state == BallState::Held;
            auto step = [&] {
                stepCopy(g, in);
                for (const GameEvent& e : g.events) if (e.player == 0 && (e.type == EventType::Throw || e.type == EventType::ThrowFail)) kept = false;
                kept = kept && b.state == BallState::Held;
            };
            in[0].hand[1].trigger = 0.f; in[0].hand[1].tracked = false;
            for (int i = 0; i < frames; ++i) step();
            const bool during = kept;
            in[0].hand[1].trigger = back; in[0].hand[1].tracked = true;
            for (int i = 0; i < 8; ++i) step();
            return during && kept;
        };
        CHECK(dropout(4, 1, 1.f) && dropout(4, 30, 1.f) && dropout(0, 1, 1.f) && dropout(0, 30, 1.f) && !dropout(4, 1, 0.f) && !dropout(4, 30, 0.f),
              "THROW POWER: CLASSIC: a controller away for a moment throws nothing: still held when it is back with the trigger "
              "pulled (as REGULATION's), let go when it is back with it open");
    }
    {   // the pickup off the spawner with THE CLASSIC THROW: the original's catcher reach, the hand on the ball takes it (the
        // held ball's place 25 cm out had put the pickup past the hand: the owner on MOJO, 2026-12-22)
        auto takes = [&](int throwPower, float ahead) {
            PlayerInput in[2];
            Game g = makeGame(tris, in);
            g.tun.setEffort(Tunables::EFFORT_CLASSIC);
            g.tun.throwPower = throwPower;
            const Vec3 ball = g.idlePoint(0);
            HandInput& hi = g.pl[0].in.hand[1];
            hi.tracked = true; hi.bare = false; hi.trigger = 1.f;
            hi.grip = Pose{Quat{}, {}};
            hi.grip.p = ball - hi.grip.q.rotate(Vec3{0, 0, -ahead});   // (the ball `ahead` m in front of the controller)
            return g.pickupInReach(0, 1, ball, true, 1.f);
        };
        const bool onC = takes(4, 0.f), nearC = takes(4, 0.1f), farC = takes(4, 0.7f), onR = takes(0, 0.f);
        std::printf("[CLASSIC pickup: hand on the ball %d, 10 cm ahead %d, 70 cm ahead %d; REGULATION hand on it %d]\n", onC, nearC, farC, onR);
        CHECK(onC && nearC && !farC && onR, "THE CLASSIC THROW: the hand on the ball takes it off the spawner (the original's catcher reach)");
    }
    {   // a SLAP SHOT (the owner, 2026-12-25): my ball caught as the hand reaches back at 1.5 m/s and sent out again in one
        // swing at 5 m/s, held `hold` samples: CLASSIC counts the hand since the catch, the rest as ever. Through the
        // host's own step, and as a guest draws it (lookAhead)
        auto slap = [&](int throwPower, int hold, bool guest, bool bare = false) {
            PlayerInput in[2];
            Game g = makeGame(tris, in);
            g.tun.setEffort(Tunables::EFFORT_CLASSIC);
            g.tun.throwPower = throwPower;
            HandInput& hi = in[0].hand[1];
            hi.tracked = true; hi.trigger = 0.f; hi.bare = bare;
            auto step = [&]() { if (guest) { g.pl[0].in = in[0]; g.lookAhead(0, 0.1f, 1.f / 72); } else stepCopy(g, in); };
            for (int i = 0; i < 20; ++i) { hi.grip.p.x -= 1.5f / 72; step(); }
            Ball& b = g.pl[0].ball;
            b.state = BallState::Flying; b.instigator = 0; b.spin = {}; b.vel = {-0.1f, 0, 0}; b.speedLimit = 5.f;
            hi.grip.p.x -= 1.5f / 72; hi.trigger = 1.f;
            g.pl[0].in = in[0];
            b.pos = g.catcherPoint(0, 1);
            step();
            const bool caught = guest ? g.ahead.held : b.state == BallState::Held;
            for (int i = 0; i < hold; ++i) { hi.grip.p.x += 5.f / 72; step(); }
            hi.trigger = 0.f;
            float speed = -1;
            for (int i = 0; i < 5 && speed < 0; ++i) {
                hi.grip.p.x += 5.f / 72;
                step();
                if (guest ? g.ahead.mine : b.state == BallState::Flying) speed = length(guest ? g.ahead.mineBall.vel : b.vel);
            }
            return caught ? speed : -1.f;
        };
        const float full = 5.f / 6.5f * 14.f;
        bool since = true, same = true;
        std::printf("[a slap shot at 5 m/s of hand (ball %.1f): held 1 to 5 samples, CLASSIC", full);
        for (int n = 1; n <= 5; ++n) {
            const float host = slap(4, n, false), seen = slap(4, n, true);
            since = since && std::fabs(host - full) < 0.35f;
            same = same && std::fabs(host - seen) < 0.35f;
            std::printf(" %.1f/%.1f", host, seen);
        }
        const float reg = slap(0, 5, false), held = slap(4, 30, false), hand = slap(4, 5, false, true);
        std::printf("; held 0.4 s %.1f; 5 samples in REGULATION %.1f, with a bare hand %.1f]\n", held, reg, hand);
        CHECK(since && same && std::fabs(held - full) < 0.35f,
              "THROW POWER: CLASSIC: a slap shot goes as fast as a held throw of the same hand, on the host and as a guest draws it");
        CHECK(reg > 0 && reg < full - 1.5f && hand > 0 && hand < full - 1.5f, "a slap shot counts as ever in REGULATION, and with a bare hand");
    }
    {   // the original's spin: the hand's turn over the 43 ms round the release (a 30 degree turn: 12.1 rad/s round its axis)
        PlayerInput in[2];
        Game g = makeGame(tris, in);
        g.tun.setEffort(Tunables::EFFORT_CLASSIC);
        HandState& hs = g.pl[0].hands[1];
        hs.histN = 0; hs.histHead = 0;
        for (int i = 0; i < 12; ++i) {
            const float t = i / 120.f;
            hs.histT[i] = t;
            hs.gripHist[i] = Pose{Quat::axisAngle({0, 1, 0}, std::max(0.f, t - 0.0333f) / 0.0433f * 0.5236f), {}};
            hs.histN++; hs.histHead = i + 1;
        }
        // (release at sample 4, 1/30 s: from 0.0117 to the newest, 0.0917 is too long a window; take the window's end)
        hs.histN = 10; hs.histHead = 10;   // newest at 0.075 = release 0.0533 + 0.0217
        const Vec3 w = g.classicSpin(0, 1, 0.0533f);
        std::printf("[classic spin: (%.2f %.2f %.2f)]\n", w.x, w.y, w.z);
        CHECK(std::fabs(w.y - 12.1f) < 1.5f && std::fabs(w.x) < 0.01f && std::fabs(w.z) < 0.01f,
              "THROW POWER: CLASSIC: the spin is the hand's turn round the release over 43 ms (the original's)");
    }
    Tunables pc; pc.setEffort(Tunables::EFFORT_CLASSIC);
    Tunables po = pc; po.matchVersion = 3032;
    Tunables ps; ps.setEffort(Tunables::EFFORT_STANDARD);
    CHECK(pc.classicPlayNow() && !po.classicPlayNow() && !ps.classicPlayNow(),
          "CLASSIC: the port's helpers (short throws and stuck balls sent home, the reach round the fist) off; a 0.3.32 game "
          "or another level: on");
}

static void testClassicKnuckles(const std::vector<CollisionTri>& tris) {
    PlayerInput in[2];
    Game g = makeGame(tris, in);
    g.tun.setEffort(Tunables::EFFORT_CLASSIC);
    const Vec3 at{-6.5f, 1.3f, 0.f};
    auto hit = [&](bool knuckle, int owner, Vec3 vin, Vec3 vs, int strikes = 0) {
        Ball b = g.pl[owner].ball;
        b.state = BallState::Flying; b.pos = at; b.vel = vin; b.spin = {}; b.juggling = false;
        g.pl[1].strikesAgainst = strikes;
        g.classicDeflect(b, owner, 0, knuckle, knuckle ? g.facing(0) : Vec3{1, 0, 0}, vs, at);
        g.pl[1].strikesAgainst = 0;
        return b;
    };
    const Ball still = hit(true, 1, {-10, 0, 0}, {});          // (a still fist: a plain bounce, its speed kept)
    const Ball punch = hit(true, 1, {-10, 0, 0}, {8, 0, 0});    // (a full punch: 5 m/s more, where the fist goes)
    const Ball half = hit(true, 1, {-10, 0, 0}, {4, 0, 0});     // (half: 2.5 more)
    const Ball capped = hit(true, 1, {-16, 0, 0}, {9, 0, 0});   // (19 m/s at the most at 0 strikes...)
    const Ball capped4 = hit(true, 1, {-16, 0, 0}, {9, 0, 0}, 4);   // (... 21 with 4)
    const Ball away = hit(false, 1, {-10, 0, 0}, {-6, 0, 0});   // (a shield moving away with it: a plain bounce)
    const Ball glance = hit(false, 1, {-8, 0, 6}, {});          // (a shield's glance: spun)
    CHECK(std::fabs(length(still.vel) - 10.f) < 0.01f && still.vel.x > 9.9f && std::fabs(length(punch.vel) - 15.f) < 0.01f &&
              punch.vel.x > 14.9f && std::fabs(length(half.vel) - 12.5f) < 0.01f && std::fabs(length(capped.vel) - 19.f) < 0.01f &&
              std::fabs(length(capped4.vel) - 21.f) < 0.01f && std::fabs(length(away.vel) - 10.f) < 0.01f && away.vel.x > 0.f &&
              length(glance.spin) > 1.f && length(glance.spin) <= 30.f + 1e-3f && !punch.juggling &&
              std::fabs(punch.quietUntil - (g.now + 0.2f)) < 1e-4f,
          "CLASSIC knuckles and shields: the hand's speed adds up to 5 m/s, to 19 m/s and 0.5 a strike; a shield moving away "
          "a plain bounce; a glance spins it");
    {   // your own ball off your own guard: JUGGLING, home to your spawner on the spring, and waiting there
        Ball& b = g.pl[0].ball;
        b.state = BallState::Flying; b.pos = g.idlePoint(0) + Vec3{3.f, 0.5f, 0.f}; b.vel = {4, 0, 0}; b.instigator = 0;
        g.classicDeflect(b, 0, 0, true, g.facing(0), {6, 0, 0}, b.pos);
        const bool jug = b.juggling && std::fabs(g.ballRadius(0) - 0.056f) < 1e-4f;
        float home = -1;
        for (float t = 0; t < 4.f && home < 0; t += 1.f / 72) {
            stepCopy(g, in);
            if (g.pl[0].ball.state == BallState::Idle) home = t;
        }
        CHECK(jug && home > 0.2f && home < 3.f && !g.pl[0].ball.juggling,
              "CLASSIC: your own ball knuckled juggles home to your spawner, small, and waits there");
    }
    {   // with a 0.3.32 game in the match: REGULATION, and the level still CLASSIC (FAIR MATCHES)
        Tunables t; t.setEffort(Tunables::EFFORT_CLASSIC);
        Tunables o = t; o.matchVersion = 3032;
        CHECK(t.knuckleReturns == 4 && t.classicDeflectNow() && !t.punchReturnsNow() && !t.fullPunchNow() &&
                  !o.classicDeflectNow() && !o.punchReturnsNow() && t.effortLevel() == Tunables::EFFORT_CLASSIC,
              "KNUCKLE RETURNS: CLASSIC at the CLASSIC level; REGULATION with an older game in the match");
    }
    {   // STRIKE ZONE: CLASSIC (touching, no 10 cm to spare) and BALL GROWTH: CLASSIC to the 42nd strike, uncapped by ours
        Tunables t; t.setEffort(Tunables::EFFORT_CLASSIC);
        Tunables o = t; o.matchVersion = 3032;
        Game c; c.tun = t;
        const float s42 = c.strikeScale(42), s60 = c.strikeScale(60);
        CHECK(t.strikeZone == 3 && t.strikeZoneNow() == 3 && t.strikeGraceNow() == 0.f && std::fabs(t.strikeRadius() - 0.70f) < 1e-5f &&
                  o.strikeZoneNow() == 1 && o.strikeGraceNow() == 0.10f && std::fabs(s42 * 0.10f - 0.2257f) < 0.001f && s60 == s42 &&
                  o.effortLevel() == Tunables::EFFORT_CLASSIC,
              "CLASSIC: its strike zone counts a touch, no more; its ball grows to the 42nd strike (22.6 cm); REGULATION's "
              "zone with an older game in the match");
    }
}

static void avatarTests(const std::vector<CollisionTri>& tris) {
    {
        std::printf("[avatar: two-bone IK]\n");
        bool lengths = true, onPole = true;
        uint32_t s = 7;
        auto rnd = [&]() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (s & 0xFFFF) / 65535.f; };
        for (int i = 0; i < 200; ++i) {
            Vec3 sh{0, 1.4f, 0};
            Vec3 dir = normalize(Vec3{rnd() - 0.5f, rnd() - 0.5f, rnd() - 0.5f} + Vec3{1e-3f, 0, 0});
            float reach = 0.05f + rnd() * 0.45f;   // within l1 + l2 = 0.55
            Vec3 w = sh + dir * reach;
            Vec3 pole = sh + Vec3{0.3f, -1, 0.2f};
            Vec3 e = avatar::elbowIK(sh, w, avatar::kUpperArm, avatar::kForeArm, pole);
            if (std::fabs(length(e - sh) - avatar::kUpperArm) > 2e-3f || std::fabs(length(w - e) - avatar::kForeArm) > 2e-3f) lengths = false;
            Vec3 u = normalize(w - sh), c = sh + u * dot(e - sh, u);
            Vec3 pp = pole - sh;
            pp = pp - u * dot(pp, u);
            if (length(pp) > 1e-3f && dot(e - c, pp) < -1e-4f) onPole = false;
        }
        CHECK(lengths, "elbow keeps both bone lengths whenever the wrist is in reach");
        CHECK(onPole, "elbow bends toward the pole");
        Vec3 e = avatar::elbowIK({0, 0, 0}, {1, 0, 0}, 0.3f, 0.2f, {0, -1, 0});
        CHECK(std::fabs(e.y) < 1e-5f && std::fabs(e.x - 0.6f) < 1e-4f, "out of reach: straight arm, bones stretched evenly");
    }
    {
        std::printf("[avatar: rig from a standing player]\n");
        Game g; g.setArena(tris); g.reset(true);
        PlayerInput in = standing(g, 0);
        in.hand[0].grip.p = in.head.p + Vec3{0.35f, -0.45f, -0.25f};
        in.hand[1].grip.p = in.head.p + Vec3{0.35f, -0.45f, 0.25f};
        AvatarDesc d;
        avatar::Rig r = avatar::solveRig(in, d);
        Vec3 f = r.torso.q.rotate({0, 0, -1});
        CHECK(f.x > 0.95f, "player 0's torso faces +X (the court)");
        CHECK(std::fabs(r.torso.p.y - (in.head.p.y - avatar::bodyBind(0).eye.y)) < 0.01f, "neck base below the eyes as in the body's bind pose");
        CHECK(r.arm[0] && r.arm[1], "both arms solved for tracked hands");
        bool ends = true;
        for (int k = 0; k < 2; ++k) {
            const Vec3 fe = avatar::rigTuning().forearmEnd;   // plate gauntlet wrist, inside the (tuned) cuff
            Vec3 w = in.hand[k].grip.transform(avatar::cuffPose(k == 0).transform({k == 1 ? fe.x : -fe.x, fe.y, fe.z}));
            if (length(r.fore[k].b - w) > 1e-4f || length(r.upper[k].b - r.fore[k].a) > 1e-6f) ends = false;
        }
        CHECK(ends, "forearm ends inside the gauntlet; the elbow joins both bones");
        Vec3 right = r.torso.q.rotate({1, 0, 0});
        CHECK(dot(r.upper[1].a - r.torso.p, right) > 0.12f && dot(r.upper[0].a - r.torso.p, right) < -0.12f, "right shoulder on the right");
        Mat4 m = avatar::boneMatrix(r.upper[1], false);
        CHECK(length(xform(m, {0, 0, 0}) - r.upper[1].a) < 1e-5f && length(xform(m, {0, -r.upper[1].natural, 0}) - r.upper[1].b) < 1e-4f,
              "bone matrix maps the mesh's joints onto the rig");
        {
            const avatar::BodyBind& K = avatar::bodyBind(0);
            bool skinOk = true;
            for (int k = 0; k < 2; ++k) {
                if (length(xform(r.skin[avatar::BONE_UPPER_L + k], K.shoulder[k]) - r.upper[k].a) > 2e-3f) skinOk = false;
                if (length(xform(r.skin[avatar::BONE_FORE_L + k], K.wrist[k]) - r.fore[k].b) > 2e-3f) skinOk = false;
                if (length(xform(r.skin[avatar::BONE_TORSO], K.shoulder[k]) - r.upper[k].a) > 2e-3f) skinOk = false;
            }
            if (length(xform(r.skin[avatar::BONE_HEAD], K.eye) - in.head.p) > 1e-4f) skinOk = false;
            if (length(xform(r.skin[avatar::BONE_NECK], K.neckTop) - r.neck.a) > 1e-3f) skinOk = false;
            CHECK(skinOk, "skin matrices carry the bind joints onto the solved rig (shoulders, wrists, head, neck)");
        }
        CHECK(dot(xform(m, {0, 0, -1}) - r.upper[1].a, r.upper[1].front) > 0, "bone mesh front (-Z) turns toward the front reference");
        in.head.q = in.head.q * Quat::axisAngle({1, 0, 0}, deg2rad(-40));   // look down
        avatar::Rig r2 = avatar::solveRig(in, d);
        CHECK(std::fabs(dot(r2.torso.q.rotate({0, 1, 0}), {0, 1, 0}) - 1) < 1e-4f, "torso stays upright when the head nods");
        {   // developer tuning (SETTINGS > TUNING): the rig's values change it, the defaults are the shipped rig
            avatar::RigTuning& T = avatar::rigTuning();
            const avatar::RigTuning keep = T;
            auto mx = [](Vec3 v) { v.x = -v.x; return v; };
            T.cuffRot = {10, -15, 20};
            T.cuffPos = {0.004f, 0.01f, -0.006f};
            const Pose cr = avatar::cuffPose(false), cl = avatar::cuffPose(true);
            CHECK(length(cr.transform(avatar::kCuffPivot) - (avatar::kCuffPivot + T.cuffPos)) < 1e-6f, "the cuff turns about the wrist pivot");
            const Vec3 v{0.03f, -0.02f, 0.09f};
            CHECK(length(cl.transform(mx(v)) - mx(cr.transform(v))) < 1e-6f, "the left cuff is the right one mirrored");
            avatar::Rig r3 = avatar::solveRig(in, d);
            const Vec3 w3 = in.hand[1].grip.transform(cr.transform(T.forearmEnd));
            CHECK(length(r3.fore[1].b - w3) < 1e-4f, "a moved cuff carries the forearm's end with it");
            T = keep;
            T.upperLen = 1.15f;
            in.hand[1].grip.p = in.head.p + Vec3{0.25f, -0.55f, 0.25f};   // well within reach
            avatar::Rig r4 = avatar::solveRig(in, d);
            const avatar::BodyBind& K = avatar::bodyBind(0);
            CHECK(std::fabs(length(r4.upper[1].b - r4.upper[1].a) - 1.15f * length(K.elbow[1] - K.shoulder[1])) < 2e-3f,
                  "UPPER ARM LENGTH scales the upper arm");
            T = keep;
        }
    }
    {
        // AT REST (0.3.30; the owner, 2026-12-08: MOJO's untracked hand, up close: "graphic glitching"): drawing only
        std::printf("[avatar: AT REST, an untracked hand hanging at its side]\n");
        Game g; g.setArena(tris); g.reset(true);
        PlayerInput in = standing(g, 0);
        in.hand[1].grip.p = in.head.p + Vec3{0.35f, -0.45f, 0.25f};
        in.hand[0].tracked = false;
        in.hand[0].grip.p = in.head.p + Vec3{0.9f, 0.4f, -0.9f};   // (wherever it was left: never drawn there)
        AvatarDesc d;
        const PlayerInput rin = avatar::restingHands(in);
        CHECK(rin.hand[0].tracked && rin.hand[0].resting && rin.hand[1].tracked && !rin.hand[1].resting &&
                  length(rin.hand[1].grip.p - in.hand[1].grip.p) < 1e-6f,
              "only the untracked hand is posed, and marked resting");
        const avatar::Rig r0 = avatar::solveRig(in, d), r = avatar::solveRig(rin, d);
        CHECK(r.arm[0] && !r0.arm[0], "its arm is drawn reaching its glove, not in the bind pose");
        const Vec3 fe = avatar::rigTuning().forearmEnd;
        const Vec3 w = rin.hand[0].grip.transform(avatar::cuffPose(true).transform({-fe.x, fe.y, fe.z}));
        CHECK(length(r.fore[0].b - w) < 1e-4f && length(r.upper[0].b - r.fore[0].a) < 1e-6f,
              "no gap: the forearm ends inside the resting glove's cuff");
        const Vec3 right = r.torso.q.rotate({1, 0, 0}), fwd = r.torso.q.rotate({0, 0, -1});
        CHECK(r.fore[0].b.y < r.upper[0].a.y - 0.40f && dot(r.fore[0].b - r.torso.p, right) < -0.10f &&
                  std::fabs(dot(r.fore[0].b - r.upper[0].a, fwd)) < 0.15f,
              "it hangs: the wrist well below the shoulder, at the left side, near the body's plane");
        CHECK(length(r.torso.p - r0.torso.p) < 1e-5f &&
                  std::fabs(std::fabs(dot(r.torso.q.rotate({0, 0, -1}), r0.torso.q.rotate({0, 0, -1}))) - 1.f) < 1e-6f,
              "the resting hand never turns or moves the torso");
        const float reach = length(r.fore[0].b - r.upper[0].a);
        CHECK(reach < length(r.upper[0].b - r.upper[0].a) + length(r.fore[0].b - r.fore[0].a) - 1e-3f,
              "the elbow a little bent: within the arm's reach");
        const PlayerInput held = avatar::restingHands(in, nullptr, 0.0, 0);
        CHECK(held.hand[0].tracked && held.hand[0].resting && length(held.hand[0].grip.p - in.hand[0].grip.p) < 1e-6f,
              "a hand holding the ball stays where the game holds the ball");
        // lost a moment ago: held where it was last seen (moving with the player), then eased down to its side
        avatar::RigState st;
        PlayerInput both = in;
        both.hand[0].tracked = true;
        both.hand[0].grip.p = in.head.p + Vec3{0.30f, -0.40f, -0.30f};
        avatar::stepRig(st, both, d, 10.0);
        CHECK(st.seenAt[0] == 10.0 && st.seenAt[1] == 10.0, "the rig keeps each hand as last seen");
        avatar::stepRig(st, avatar::restingHands(in, &st, 10.02), d, 10.02);
        CHECK(st.seenAt[0] == 10.0, "a resting hand is never kept as seen");
        PlayerInput moved = in;
        moved.head.p.z += 0.2f;
        moved.hand[1].grip.p.z += 0.2f;
        const PlayerInput a1 = avatar::restingHands(moved, &st, 10.1);
        CHECK(length(a1.hand[0].grip.p - (both.hand[0].grip.p + Vec3{0, 0, 0.2f})) < 1e-4f,
              "lost a moment ago: held where it was seen, carried with the player");
        const PlayerInput a3 = avatar::restingHands(moved, &st, 30.0), a2 = avatar::restingHands(moved, &st, 10.0 + 0.25 + 0.225);
        const Vec3 mid = (a1.hand[0].grip.p + a3.hand[0].grip.p) * 0.5f;
        CHECK(length(a2.hand[0].grip.p - mid) < 0.02f && length(avatar::restingHands(moved, &st, 10.71).hand[0].grip.p -
                                                                 a3.hand[0].grip.p) < 1e-4f,
              "then eased down: halfway at the ease's middle, at rest at its end");
        {   // a hand lost at full stretch: held no further than the arm reaches (a resting hand never leans the body)
            avatar::RigState st2;
            PlayerInput far = in;
            far.hand[0].tracked = true;
            // (out of any arm's reach, however far the body leans after it and the arms are sized)
            far.hand[0].grip.p = in.head.p + Vec3{1.2f, -0.25f, -0.35f};
            avatar::stepRig(st2, far, d, 20.0);
            const PlayerInput lost = avatar::restingHands(in, &st2, 20.05);
            const avatar::Rig rl = avatar::solveRig(lost, d, &st2);
            const Vec3 wl = lost.hand[0].grip.transform(avatar::cuffPose(true).transform({-fe.x, fe.y, fe.z}));
            CHECK(lost.hand[0].resting && length(lost.hand[0].grip.p - far.hand[0].grip.p) > 0.05f &&
                      length(rl.fore[0].b - wl) < 1e-3f,
                  "a hand lost at full stretch: held within the arm's reach, no gap at the glove");
        }
        PlayerInput none = in;
        none.hand[1].tracked = false;
        const PlayerInput rr = avatar::restingHands(none);
        const avatar::Rig rb = avatar::solveRig(rr, d);
        CHECK(rb.arm[0] && rb.arm[1] && rb.fore[0].b.y < rb.upper[0].a.y - 0.40f && rb.fore[1].b.y < rb.upper[1].a.y - 0.40f,
              "both hands untracked: both arms hang");
    }
    {
        // THE WRIST BENDS (0.3.30; the owner, 2026-12-08, of the 12-07 night's close-ups: "is there something you can do
        // to fix the hands on these?"): the cuff turned with the forearm, drawing only
        std::printf("[avatar: THE WRIST BENDS, the cuff turned with the forearm]\n");
        const Vec3 s = normalize(avatar::kStraightWrist);
        CHECK(std::fabs(avatar::cuffTurn(avatar::kStraightWrist, avatar::kStraightWrist).w - 1.f) < 1e-6f,
              "a straight wrist: the cuff as it always was");
        const Vec3 f30 = Quat::axisAngle({1, 0, 0}, deg2rad(30.f)).rotate(s);
        CHECK(length(avatar::cuffTurn(avatar::kStraightWrist, f30).rotate(s) - f30) < 1e-5f,
              "bent 30 degrees: the cuff's line onto the forearm's");
        const Vec3 f120 = Quat::axisAngle({0, 1, 0}, deg2rad(120.f)).rotate(s);
        const Vec3 t120 = avatar::cuffTurn(avatar::kStraightWrist, f120).rotate(s);
        CHECK(std::fabs(rad2deg(std::acos(clampf(dot(t120, s), -1.f, 1.f))) - avatar::kWristMostDeg) < 0.05f &&
                  dot(t120, f120) > dot(s, f120),
              "past any real wrist's bend: toward the forearm, no further than kWristMostDeg");
        CHECK(std::fabs(avatar::cuffTurn(avatar::kStraightWrist, s * -1.f).w - 1.f) < 1e-6f,
              "turned straight back on itself: no one way to turn, none");
        // a player's hands bent at the wrist (each turned 50 degrees about its grip's x, about the wrist), the body drawn:
        // each cuff's line, as drawn, along that forearm, turned about where the forearm is meant to end
        Game g; g.setArena(tris); g.reset(true);
        PlayerInput in = standing(g, 0);
        in.hand[1].grip.p = in.head.p + Vec3{0.30f, -0.40f, 0.30f};
        in.hand[0].grip.p = in.head.p + Vec3{0.30f, -0.40f, -0.30f};
        for (int h = 0; h < 2; ++h) {
            Pose& gp = in.hand[h].grip;
            const Vec3 w = gp.transform({(h ? 1.f : -1.f) * avatar::kCuffPivot.x, avatar::kCuffPivot.y, avatar::kCuffPivot.z});
            const Quat t = gp.q * Quat::axisAngle({1, 0, 0}, deg2rad(50.f)) * gp.q.conj();
            gp = {t * gp.q, w + t.rotate(gp.p - w)};
        }
        AvatarDesc d;
        avatar::RigState st;
        avatar::stepRig(st, in, d, 10.0);
        const avatar::Rig r = avatar::solveRig(in, d, &st);
        avatar::noteArms(st, r, in);
        for (int h = 0; h < 2; ++h) {
            const float mx = h ? 1.f : -1.f;   // (the left drawn mirrored across its grip's x)
            const Quat gq = in.hand[h].grip.q;
            const auto drawn = [&](const Vec3& v) { return gq.rotate({mx * v.x, v.y, v.z}); };
            const Pose b = avatar::cuffBend(st, h);
            const Vec3 fore = normalize(r.fore[h].a - r.fore[h].b);
            const float bent = rad2deg(std::acos(clampf(dot(drawn(s), fore), -1.f, 1.f)));
            std::printf("  %s wrist bent %.1f degrees from straight\n", h ? "right" : "left", bent);
            CHECK(st.foreKnown[h] && bent > 10.f && bent < avatar::kWristMostDeg, h ? "the right wrist is bent" : "the left wrist is bent");
            CHECK(length(drawn(b.q.rotate(s)) - fore) < 1e-3f,
                  h ? "the right cuff lies along its forearm" : "the left cuff lies along its forearm (drawn mirrored)");
            const Vec3 end{mx * st.foreEnd[h].x, st.foreEnd[h].y, st.foreEnd[h].z};
            CHECK(length(b.transform(end) - end) < 1e-5f && length(in.hand[h].grip.p + drawn(end) - r.wrist[h]) < 1e-4f,
                  h ? "the right cuff turns about where its forearm is meant to end"
                    : "the left cuff turns about where its forearm is meant to end");
        }
        PlayerInput lost = in;
        lost.hand[0].tracked = false;
        avatar::noteArms(st, avatar::solveRig(lost, d, &st), lost);
        CHECK(!st.foreKnown[0] && std::fabs(avatar::cuffBend(st, 0).q.w - 1.f) < 1e-6f && st.foreKnown[1],
              "no arm reaching that hand: its cuff as before");
    }
    {
        // THE WRIST JOINT (the owner's MOTION LOG ml_1215, take 1, 2026-12-15: forearms crossed at the chest in the builder's
        // mirror, "big gaps in the wrists"): her frames as recorded, the look she wore (HOPLITE, masculine, STRONG, STRIKER)
        std::printf("[avatar: THE WRIST JOINT, the owner's crossed forearms]\n");
        avatar::RigTuning& T = avatar::rigTuning();
        AvatarDesc d;
        CHECK(avatar::fromText("suit=24,build=4,pattern=0,primary=10,secondary=8,glow=2,hair=0,haircolor=0,headgear=12,visor=0,"
                               "visortint=0,mask=0,skin=4,lower=7,body=0,gauntlet=0,face=0,nation=0,facialhair=0,sidecolor=0,eyecolor=0", d),
              "(test setup: her look at 77 s)");
        struct Frame { float h[7], l[7], r[7]; };
        const Frame f77 = {{-0.2379f, 3.9563f, 4.8660f, -0.20054f, -0.00578f, -0.09606f, -0.97495f},
                           {-0.3134f, 3.5950f, 4.7171f, -0.09280f, -0.11625f, 0.49648f, 0.85521f},
                           {-0.2707f, 3.5932f, 4.7255f, -0.17877f, 0.65934f, -0.28189f, -0.67368f}};
        auto inputOf = [&](const Frame& f) {
            PlayerInput in;
            in.headTracked = true;
            in.head = {Quat(f.h[3], f.h[4], f.h[5], f.h[6]), {f.h[0], f.h[1], f.h[2]}};
            const float* hs[2] = {f.l, f.r};
            for (int k = 0; k < 2; ++k) {
                in.hand[k].tracked = true;
                in.hand[k].grip = {Quat(hs[k][3], hs[k][4], hs[k][5], hs[k][6]), {hs[k][0], hs[k][1], hs[k][2]}};
            }
            in.avatar = d;
            return in;
        };
        struct Drawn { avatar::Rig r; avatar::RigState st; };
        auto drawn = [&](const PlayerInput& in, bool joint) {
            const avatar::RigTuning keep = T;
            T.wristPivot = joint;
            Drawn o;
            for (int i = 0; i < 180; ++i) {   // (two seconds held: the torso, the shoulders and the arms' sizing settled)
                avatar::stepRig(o.st, in, d, 50.0 + i / 90.0);
                o.r = avatar::solveRig(in, d, &o.st);
                avatar::noteArms(o.st, o.r, in);
            }
            T = keep;
            return o;
        };
        auto ang = [](Vec3 a, Vec3 b) { return rad2deg(std::acos(clampf(dot(normalize(a), normalize(b)), -1.f, 1.f))); };
        // how far the right cuff, as drawn on your reflection's hand (unmoved), lies off its forearm, and how far the forearm's
        // end it carries (the cuff's fit, frameOf's) is from the forearm's drawn end
        auto cuffOff = [&](const Drawn& o, const PlayerInput& in, int h, float& gap) {
            const Pose& g = in.hand[h].grip;
            const float mx = h ? 1.f : -1.f;
            auto toWorld = [&](const Vec3& v) { return g.q.rotate({mx * v.x, v.y, v.z}); };
            const Pose b = avatar::cuffBend(o.st, h);
            const Vec3 fit = avatar::cuffPose(h == 0).transform({mx * avatar::rigTuning().forearmEnd.x, avatar::rigTuning().forearmEnd.y,
                                                                avatar::rigTuning().forearmEnd.z});
            const Vec3 fitDrawn{mx * fit.x, fit.y, fit.z};
            gap = length(g.p + toWorld(b.transform(fitDrawn)) - o.r.fore[h].b) - o.r.reachGap[h];
            const Vec3 line = toWorld(b.q.rotate(Vec3{mx * o.st.foreLine[h].x, o.st.foreLine[h].y, o.st.foreLine[h].z}));
            return ang(line, o.r.fore[h].a - o.r.pivot[h]);
        };
        const PlayerInput in = inputOf(f77);
        const Drawn was = drawn(in, false), now = drawn(in, true);
        float gapWas, gapNow;
        const float offWas = cuffOff(was, in, 1, gapWas), offNow = cuffOff(now, in, 1, gapNow);
        std::printf("       (77 s, the right arm: the wrist bent %.0f deg, its cuff %.0f deg off the forearm, %.0f mm in the body; "
                    "now %.0f deg about the joint, the cuff %.1f deg off, its end %.1f mm from the forearm's, %.0f mm in)\n",
                    was.r.wristBend[1], offWas, avatar::armInBody(was.r, d, 1) * 1000, now.r.wristBend[1], offNow, gapNow * 1000,
                    avatar::armInBody(now.r, d, 1) * 1000);
        CHECK(was.r.wristBend[1] > 120.f && offWas > 45.f,
              "her 77 s as it was: the right wrist bent past any wrist, its cuff an empty cup off the forearm (the test sees it)");
        CHECK(offNow < 1.f && gapNow < 0.003f, "now: the right cuff on its forearm, turned with it about the wrist's joint, no gap");
        CHECK(avatar::armInBody(now.r, d, 1) < 0.035f && avatar::armInBody(now.r, d, 1) < avatar::armInBody(was.r, d, 1),
              "...the arm no deeper in the body than it was (ELBOWS OUT OF THE BODY)");
        CHECK(now.r.pivotWeight[0] == 0.f && length(now.r.upper[0].b - was.r.upper[0].b) < 1e-4f &&
                  length(now.r.fore[0].b - was.r.fore[0].b) < 1e-4f,
              "...the left arm, its wrist bent 43 deg, drawn exactly as before");
        // her 82.7 s (forearms crossed, the left hand across in front of the right side of the chest): a wrist the
        // controller lets bend believably, the straight wrist's elbow had bent it near 100 degrees (held still here; 64 in
        // her take's own replay)
        const Frame f827 = {{-0.2504f, 3.9090f, 4.8564f, 0.01844f, 0.05879f, -0.01015f, -0.99805f},
                            {-0.0724f, 3.5709f, 4.6744f, 0.10103f, -0.11630f, 0.14018f, 0.97807f},
                            {-0.0353f, 3.5408f, 4.6783f, -0.12976f, 0.69524f, 0.07541f, -0.70293f}};
        const PlayerInput in2 = inputOf(f827);
        const Drawn was2 = drawn(in2, false), now2 = drawn(in2, true);
        float g2;
        const float off2 = cuffOff(now2, in2, 0, g2);
        std::printf("       (82.7 s, the left arm: the wrist bent %.0f deg, now %.0f; the cuff %.1f deg off, %.1f mm; %.0f mm in the body)\n",
                    was2.r.wristBend[0], now2.r.wristBend[0], off2, g2 * 1000, avatar::armInBody(now2.r, d, 0) * 1000);
        CHECK(was2.r.wristBend[0] > 90.f && now2.r.wristBend[0] < 80.f && off2 < 1.f && g2 < 0.003f &&
                  avatar::armInBody(now2.r, d, 0) < 0.015f,
              "crossed forearms the controller allows: the wrist bent under 80 deg, the cuff on the forearm, the arm out of the body");
        // her 98.05 s (hands together at the waist, the right wrist bent): the forearm turned by the joint keeps its
        // elbow closed: no FOREARM TWIST from the controller's top once the joint has taken over (the owner, 2026-12-16:
        // a cut rim had opened between the bracer and the upper arm)
        const Frame f98 = {{-0.0081f, 3.8986f, 5.1326f, 0.04074f, -0.10188f, 0.00500f, -0.99395f},
                           {-0.4328f, 3.5104f, 5.0009f, 0.15063f, 0.60427f, -0.21421f, 0.75252f},
                           {-0.2351f, 3.5405f, 4.9099f, -0.26986f, -0.25444f, -0.02559f, -0.92832f}};
        const PlayerInput in3 = inputOf(f98);
        const Drawn now3 = drawn(in3, true);
        const float tw3 = now3.r.twist[(2 + 1) * 4 + 3];
        std::printf("       (98.05 s, the right arm: the joint %.2f of the way, the wrist %.0f deg, the forearm's twist %.1f deg of %.1f)\n",
                    now3.r.pivotWeight[1], now3.r.wristBend[1], rad2deg(tw3), rad2deg(now3.r.roll[1]));
        CHECK(now3.r.pivotWeight[1] > 0.f && std::fabs(tw3) <= std::fabs(now3.r.roll[1]) * (1.f - now3.r.pivotWeight[1]) + 1e-4f,
              "...the forearm's twist given up as the joint takes over (the elbow end closed)");
        // a straight arm reaching out, the wrist bent (the hand turned up 70 degrees): FULL REACH's straight elbow, untouched
        PlayerInput reach;
        reach.headTracked = true;
        reach.head = {Quat{}, {0, 1.65f, 0}};
        for (int k = 0; k < 2; ++k) {
            reach.hand[k].tracked = true;
            reach.hand[k].grip = {Quat::axisAngle({1, 0, 0}, deg2rad(70.f)), {k ? 0.20f : -0.20f, 1.40f, -0.62f}};
        }
        reach.avatar = d;
        const Drawn rw = drawn(reach, false), rn = drawn(reach, true);
        bool same = true;
        for (int k = 0; k < 2; ++k)
            same = same && rn.r.pivotWeight[k] == 0.f && length(rn.r.upper[k].b - rw.r.upper[k].b) < 1e-4f &&
                   length(rn.r.fore[k].b - rw.r.fore[k].b) < 1e-4f;
        const Vec3 S = rn.r.upper[1].a, E = rn.r.upper[1].b, W = rn.r.fore[1].b;
        std::printf("       (a straight reach, the hand turned up: the elbow %.0f deg, the wrist %.0f)\n", ang(S - E, W - E), rn.r.wristBend[1]);
        CHECK(same && ang(S - E, W - E) > 165.f, "a straight arm reaching out, its wrist bent: drawn exactly as before, the elbow straight");
    }
    {
        std::printf("[tuning: the shield's back-of-hand pose]\n");
        Game g;
        g.tun.shieldPlacement = 1;
        const Pose s1 = g.shieldLocal(1), s0 = g.shieldLocal(0);
        // the owner's export (2026-10-19): pitch -20, yaw 19.1, roll -90.6 = yaw * pitch * roll about the grip axes
        const Quat qr = Quat::axisAngle({0, 1, 0}, deg2rad(19.1f)) * Quat::axisAngle({1, 0, 0}, deg2rad(-20)) * Quat::axisAngle({0, 0, 1}, deg2rad(-90.6f));
        auto same = [](const Quat& a, const Quat& b) { return std::fabs(std::fabs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w) - 1) < 1e-5f; };
        CHECK(same(s1.q, qr) && length(s1.p - Vec3{0.076f, -0.024f, -0.122f}) < 1e-6f, "default right shield: the owner's tuned pose");
        auto mx0 = [](Vec3 v) { v.x = -v.x; return v; };
        const Vec3 u{0.1f, 0.2f, -0.3f};
        CHECK(length(s0.q.rotate(mx0(u)) - mx0(s1.q.rotate(u))) < 1e-5f && length(s0.p - mx0(s1.p)) < 1e-6f, "default left shield: its mirror image");
        g.tun.shieldBackRot = {12, -30, -75};
        const Pose t1 = g.shieldLocal(1), t0 = g.shieldLocal(0);
        auto mx = [](Vec3 v) { v.x = -v.x; return v; };
        const Vec3 v{0.1f, 0.2f, -0.3f};
        CHECK(length(t0.q.rotate(mx(v)) - mx(t1.q.rotate(v))) < 1e-5f, "a tuned shield stays mirrored between the hands");
        // THE CLASSIC HOLD: the held ball on the hand's side of the shield, as the original's settings have them (its shield
        // pivot to the ball: 5 cm along, 2 cm across, 8 cm toward the hand; the blocking shape 1.5 cm further out)
        Game c;
        c.tun.setEffort(Tunables::EFFORT_CLASSIC);
        bool ok = c.tun.classicThrowNow();
        for (int h = 0; h < 2; ++h) {
            const Pose s = c.shieldLocal(h);
            const Vec3 b = s.q.conj().rotate(c.holdLocal(h) - s.p), hand = s.q.conj().rotate(Vec3{} - s.p);
            std::printf("[THE CLASSIC HOLD: hand %d, the ball in its shield's frame (%.3f %.3f %.3f), the hand (%.3f %.3f %.3f)]\n",
                        h, b.x, b.y, b.z, hand.x, hand.y, hand.z);
            ok = ok && std::fabs(std::fabs(b.y) - 0.095f) < 0.004f && b.y * hand.y > 0.f && std::fabs(std::fabs(b.x) - 0.02f) < 0.004f &&
                 std::fabs(b.z + 0.05f) < 0.004f;
        }
        const Pose c1 = c.shieldLocal(1), c0 = c.shieldLocal(0);
        ok = ok && length(c0.q.rotate(mx(v)) - mx(c1.q.rotate(v))) < 1e-5f && length(c0.p - mx(c1.p)) < 1e-6f;
        CHECK(ok, "THE CLASSIC HOLD: the ball sits before the shield as the original's do, on both hands");
    }
    {
        std::printf("[avatar: FACE shares the body byte]\n");
        AvatarDesc d;
        avatar::set(d, avatar::F_BODY, 1);
        avatar::set(d, avatar::F_FACE, 2);
        CHECK(avatar::get(d, avatar::F_BODY) == 1 && avatar::get(d, avatar::F_FACE) == 2, "body type and face read back separately");
        CHECK(d.body % 2 == 1, "an older build (body % 2) still sees the right body type");
        avatar::set(d, avatar::F_BODY, 0);
        CHECK(avatar::get(d, avatar::F_FACE) == 2, "changing the body type keeps the face");
        AvatarDesc c;
        CHECK(avatar::fromText(avatar::toText(d), c) && c.body == d.body, "avatar.cfg keeps the face");
        AvatarDesc bad = d;
        bad.body = 0xFF;   // from the network: a face out of range
        avatar::sanitize(bad);
        CHECK(avatar::get(bad, avatar::F_FACE) < avatar::kFaces && avatar::get(bad, avatar::F_BODY) == 1, "a bad face from the network is repaired");
        // FACE 5 and 6 (0.3.27): the face's third bit in VISOR TINT's top bit
        AvatarDesc f6;
        f6.lower = 1;   // (a look as sent: LOWER BODY NONE gone, 2026-12-15)
        avatar::set(f6, avatar::F_BODY, 1);
        avatar::set(f6, avatar::F_VISORTINT, 3);
        avatar::set(f6, avatar::F_FACE, 5);
        CHECK(avatar::get(f6, avatar::F_FACE) == 5 && avatar::get(f6, avatar::F_VISORTINT) == 3 && avatar::get(f6, avatar::F_BODY) == 1,
              "FACE 6: face, face shield tint and body type read back separately");
        avatar::set(f6, avatar::F_VISORTINT, 1);
        CHECK(avatar::get(f6, avatar::F_FACE) == 5, "FACE 6: changing the tint keeps the face");
        AvatarDesc f6s = f6;
        avatar::sanitize(f6s);
        AvatarDesc f6t;
        CHECK(std::memcmp(&f6s, &f6, sizeof f6) == 0 && avatar::fromText(avatar::toText(f6), f6t) && std::memcmp(&f6t, &f6, sizeof f6) == 0,
              "FACE 6: sanitize (network) and avatar.cfg keep it");
        {   // what 0.3.26 makes of it (its sanitize: the face's 2 bits, a tint out of range to 0)
            AvatarDesc o = f6;
            if (o.visorTint >= avatar::fieldCount(avatar::F_VISORTINT)) o.visorTint = 0;
            const int oldFace = (o.body >> 1) & 3;
            CHECK(oldFace == 1 && o.visorTint == 0 && (o.body & 1) == 1, "an older build sees FACE 6 as FACE 2, a SMOKE tint, the body type kept");
        }
        int faces[avatar::kFaces] = {};
        bool tintsOk = true;
        for (uint32_t seed = 1; seed <= 600; ++seed) {
            const AvatarDesc r = avatar::randomLook(seed);
            faces[avatar::faceOf(r)]++;
            tintsOk &= avatar::get(r, avatar::F_VISORTINT) < avatar::fieldCount(avatar::F_VISORTINT);
        }
        CHECK(faces[4] > 30 && faces[5] > 30 && tintsOk, "random looks (the bots') wear FACE 5 and 6 too, tints in range");
        PlayerInput pin;
        std::vector<avatar::PartDraw> parts;
        avatar::Rig rig{};
        AvatarDesc ch;
        avatar::set(ch, avatar::F_BODY, 0);
        avatar::set(ch, avatar::F_FACE, 4);
        ch.suit = 6; ch.lower = 1; ch.headgear = 0; ch.hair = 12;
        avatar::drawList(rig, pin, ch, parts, false);
        bool top = false, head = false, shorts = false, hair = false;
        for (const avatar::PartDraw& p : parts) {
            top |= !std::strcmp(p.model, "av_top_6_m"); head |= !std::strcmp(p.model, "av_bhead_m4");
            shorts |= !std::strcmp(p.model, "av_bottom_1_m"); hair |= !std::strcmp(p.model, "av_hair_12_m");
        }
        CHECK(top && head && shorts && hair, "FACE 5: its own head, the standard tank top and shorts (its body is a BUILD, for any face)");
        {   // FACIAL HAIR (0.3.27): in VISOR TINT's bits 3-5, beside the tint (0-2) and FACE's third bit (7)
            AvatarDesc fh;
            fh.lower = 1;   // (LOWER BODY NONE gone, 2026-12-15)
            avatar::set(fh, avatar::F_BODY, 0);
            avatar::set(fh, avatar::F_FACE, 5);
            avatar::set(fh, avatar::F_VISORTINT, 4);
            avatar::set(fh, avatar::F_FACIALHAIR, 4);
            CHECK(avatar::fieldCount(avatar::F_FACIALHAIR) == 5 && !std::strcmp(avatar::optionName(avatar::F_FACIALHAIR, 4), "LONG BEARD") &&
                      avatar::get(fh, avatar::F_FACIALHAIR) == 4 && avatar::get(fh, avatar::F_FACE) == 5 && avatar::get(fh, avatar::F_VISORTINT) == 4,
                  "FACIAL HAIR: LONG BEARD, FACE 6 and the face shield's tint read back separately");
            avatar::set(fh, avatar::F_VISORTINT, 2);
            avatar::set(fh, avatar::F_FACE, 1);
            CHECK(avatar::get(fh, avatar::F_FACIALHAIR) == 4, "FACIAL HAIR: changing the tint or the face keeps it");
            AvatarDesc fs = fh, ft;
            avatar::sanitize(fs);
            CHECK(std::memcmp(&fs, &fh, sizeof fh) == 0 && avatar::fromText(avatar::toText(fh), ft) && std::memcmp(&ft, &fh, sizeof fh) == 0,
                  "FACIAL HAIR: sanitize (network) and avatar.cfg keep it");
            {   // (VISOR TINT's bit 6: MY NAME IN CLIPS: HIDDEN from a test build of 0.3.28, taken out before it shipped.
                // Dropped from a look sent on, so an older game never reads it as a tint)
                AvatarDesc hid = fh;
                hid.visorTint = (uint8_t)(hid.visorTint | 0x40);
                avatar::sanitize(hid);
                CHECK(std::memcmp(&hid, &fh, sizeof fh) == 0 && (hid.visorTint & 0x40) == 0,
                      "a 0.3.28 test build's MY NAME IN CLIPS bit dropped by sanitize (network); the tint, face and beard as they were");
            }
            AvatarDesc bad;
            avatar::set(bad, avatar::F_VISORTINT, 1);
            bad.visorTint = (uint8_t)(bad.visorTint | (7 << avatar::kFacialHairShift));   // (style 7: none such)
            avatar::sanitize(bad);
            CHECK(avatar::get(bad, avatar::F_FACIALHAIR) == 0 && avatar::get(bad, avatar::F_VISORTINT) == 1, "FACIAL HAIR: one out of range from the network is NONE, the tint kept");
            AvatarDesc o = fh;   // what 0.3.26 makes of it: the tint out of range, SMOKE; the mask untouched
            o.mask = 2;
            if (o.visorTint >= avatar::fieldCount(avatar::F_VISORTINT)) o.visorTint = 0;
            CHECK(o.visorTint == 0 && o.mask == 2, "an older build sees a beard's wearer with a SMOKE tint (no beard), the mask kept");
            std::vector<avatar::PartDraw> fp;
            avatar::set(fh, avatar::F_FACE, 4);
            fh.mask = 0;
            avatar::drawList(rig, pin, fh, fp, false);
            bool beard = false;
            for (const avatar::PartDraw& p : fp) beard |= !std::strcmp(p.model, "av_fhair_4_m4") && (p.flags & avatar::PART_SKINNED);
            fh.mask = 3;
            fp.clear();
            avatar::drawList(rig, pin, fh, fp, false);
            bool under = false;
            for (const avatar::PartDraw& p : fp) under |= !std::strncmp(p.model, "av_fhair_", 9);
            CHECK(beard && !under, "FACIAL HAIR: the face's own, skinned as the head; none shows under a mask");
            {   // FACE 6's masculine head: its painted beard always left off (av_bhead_m5s): FACIAL HAIR decides (the owner,
                // 2026-11-27: "male face 6 none still has the stubble")
                auto head = [&](int facial, int mask) {
                    AvatarDesc h = fh;
                    avatar::set(h, avatar::F_FACE, 5);
                    avatar::set(h, avatar::F_FACIALHAIR, facial);
                    h.mask = (uint8_t)mask;
                    std::vector<avatar::PartDraw> hp;
                    avatar::drawList(rig, pin, h, hp, false);
                    for (const avatar::PartDraw& p : hp) if (!std::strncmp(p.model, "av_bhead_", 9)) return std::string(p.model);
                    return std::string();
                };
                CHECK(head(3, 0) == "av_bhead_m5s" && head(0, 0) == "av_bhead_m5s" && head(3, 2) == "av_bhead_m5s",
                      "FACE 6 (masculine): its plain-skinned head always, no painted stubble (with facial hair, NONE, or under a mask)");
            }
            int bearded = 0, femBeard = 0;
            for (uint32_t seed = 1; seed <= 600; ++seed) {
                const AvatarDesc r = avatar::randomLook(seed);
                if (avatar::facialHairOf(r)) (avatar::bodyType(r) ? femBeard : bearded)++;
            }
            CHECK(bearded > 60 && bearded < 160 && femBeard == 0, "random looks (the bots'): about a third of masculine faces with facial hair");
        }
        // BUILD 4 and 5 (0.3.27): the characters' bodies, for any face and outfit
        AvatarDesc bd;
        avatar::set(bd, avatar::F_BODY, 0);
        avatar::set(bd, avatar::F_BUILD, 5);
        const bool lean = !std::strcmp(avatar::shownName(bd, avatar::F_BUILD), "LEAN");
        avatar::set(bd, avatar::F_BODY, 1);
        const bool soft = !std::strcmp(avatar::shownName(bd, avatar::F_BUILD), "SOFT");
        avatar::set(bd, avatar::F_BUILD, 4);
        const bool strong = !std::strcmp(avatar::shownName(bd, avatar::F_BUILD), "STRONG");
        const avatar::Build b4 = avatar::buildOf(4), b1 = avatar::buildOf(1);
        CHECK(avatar::fieldCount(avatar::F_BUILD) == 6 && lean && soft && strong && b4.width == b1.width && b4.depth == b1.depth && b4.arm == b1.arm,
              "BUILD 5 and 6: STRONG and LEAN (feminine: SOFT), at the standard scale (their shape from av_build_*.grd)");
        AvatarDesc bs = bd;
        avatar::sanitize(bs);
        CHECK(bs.build == 4 && (bd.build >= 4 ? 0 : bd.build) == 0, "BUILD 5 kept on the network; an older build sees SLIM");
        int builds[6] = {};
        for (uint32_t seed = 1; seed <= 900; ++seed) builds[avatar::randomLook(seed).build]++;
        CHECK(builds[4] > 40 && builds[5] > 40, "random looks (the bots') have the new builds too");
    }
    {
        std::printf("[avatar: NATION in spare bits, the team kit, the ends' colours]\n");
        CHECK(avatar::nationCount() >= 31 && avatar::nationCount() <= 255 && !avatar::nation(0) && avatar::nation(avatar::nationCount()) &&
              !avatar::nation(avatar::nationCount() + 1), "the country table: 1..count, 0 = none");
        AvatarDesc d;
        avatar::set(d, avatar::F_BODY, 1);
        avatar::set(d, avatar::F_FACE, 3);
        avatar::set(d, avatar::F_GAUNTLET, 2);
        avatar::set(d, avatar::F_NATION, 7);
        CHECK(avatar::get(d, avatar::F_NATION) == 7 && avatar::get(d, avatar::F_BODY) == 1 && avatar::get(d, avatar::F_FACE) == 3 &&
              avatar::get(d, avatar::F_GAUNTLET) == 2, "country, body type, face and gauntlet read back separately");
        avatar::set(d, avatar::F_FACE, 1);
        avatar::set(d, avatar::F_GAUNTLET, 0);
        CHECK(avatar::nationOf(d) == 7, "changing the face or the gauntlet keeps the country");
        const int big = std::min(45, avatar::nationCount());
        avatar::set(d, avatar::F_NATION, big);
        CHECK(avatar::nationOf(d) == big && avatar::gauntletOf(d) == 0 && avatar::faceOf(d) == 1, "a country above 31 uses the gauntlet's spare bits");
        AvatarDesc c;
        CHECK(avatar::fromText(avatar::toText(d), c) && avatar::nationOf(c) == big, "avatar.cfg keeps the country");
        {   // the builder's COUNTRY order (0.3.23): your most chosen first, then A-Z ("THE " left out); the countries only
            const int N = std::min(avatar::nationCount(), avatar::kFirstTeam - 1);   // (TEAM LOGO's teams: their own list)
            auto name = [](int n) { const char* s = avatar::nation(n)->name; return std::strncmp(s, "THE ", 4) == 0 ? s + 4 : s; };
            std::vector<int> o = avatar::nationOrder(nullptr);
            std::vector<bool> seen(N + 1, false);
            bool once = (int)o.size() == N, az = true;
            for (int i = 0; i < (int)o.size(); ++i) {
                if (o[i] < 1 || o[i] > N || seen[o[i]]) once = false; else seen[o[i]] = true;
                if (i && std::strcmp(name(o[i - 1]), name(o[i])) > 0) az = false;
            }
            CHECK(once && az, "COUNTRY, nothing chosen yet: every country once, A-Z");
            std::vector<int> picks(N + 1, 0);
            picks[1] = 2;                    // UNITED STATES twice
            picks[std::min(45, N)] = 5;      // another five times
            picks[2] = 2;                    // CANADA twice (a tie with the United States: A-Z between them)
            o = avatar::nationOrder(picks.data());
            CHECK((int)o.size() == N && o[0] == std::min(45, N) && o[1] == 2 && o[2] == 1, "COUNTRY: the most chosen first, equal counts A-Z");
            bool restAz = true;
            for (int i = 4; i < N; ++i) if (std::strcmp(name(o[i - 1]), name(o[i])) > 0) restAz = false;
            CHECK(restAz, "COUNTRY: the ones never chosen after them, A-Z");
            int glx = 0;
            for (int n = 1; n <= N; ++n) if (std::strcmp(avatar::nation(n)->name, "THE GALAXY") == 0) glx = n;
            if (glx) {
                o = avatar::nationOrder(nullptr);
                const int at = (int)(std::find(o.begin(), o.end(), glx) - o.begin());
                CHECK(at > 0 && at + 1 < N && std::strcmp(name(o[at - 1]), "GALAXY") < 0 && std::strcmp(name(o[at + 1]), "GALAXY") > 0,
                      "COUNTRY: THE GALAXY sorted under G");
            }
            {   // TEAM LOGO (0.3.28): the teams apart, every one once, A-Z without "THE "; a country never in it
                const std::vector<int> t = avatar::nationOrder(nullptr, true);
                bool teams = (int)t.size() == avatar::nationCount() - (avatar::kFirstTeam - 1), tAz = true;
                for (int i = 0; i < (int)t.size(); ++i) {
                    if (!avatar::isTeam(t[i])) teams = false;
                    if (i && std::strcmp(name(t[i - 1]), name(t[i])) > 0) tAz = false;
                }
                CHECK(teams && tAz && t.size() >= 28, "TEAM LOGO: the teams, apart from the countries, A-Z");
                AvatarDesc tl = avatar::preset(2), tb;
                avatar::setNation(tl, t[0]);
                CHECK(avatar::fromText(avatar::toText(tl), tb) && avatar::nationOf(tb) == t[0] && avatar::nation(t[0]),
                      "a team keeps as a country does (avatar.cfg)");
            }
            AvatarDesc look = avatar::preset(3), back;   // MY LOOKS: a slot is avatar.cfg's lines (looks.cfg)
            avatar::setNation(look, std::min(45, N));
            avatar::setOwnKit(look, true);
            CHECK(avatar::fromText(avatar::toText(look), back) && std::memcmp(&back, &look, sizeof look) == 0, "MY LOOKS: a saved look reads back the same");
        }
        AvatarDesc s = d;
        avatar::sanitize(s);
        CHECK(avatar::nationOf(s) == big && avatar::gauntletOf(s) == 0, "sanitize (network) keeps a valid country");
        // what 0.3.5 and older make of it (their sanitize): the body type stays; FACE 1; the first gauntlet over 31
        auto oldSanitize = [](AvatarDesc o) {
            if (o.gauntlet >= 4) o.gauntlet = 0;
            o.body = (uint8_t)((o.body & 1) | ((o.body >> 1) < 4 ? (o.body & ~1) : 0));
            return o;
        };
        AvatarDesc small = d;
        avatar::set(small, avatar::F_GAUNTLET, 2);
        avatar::set(small, avatar::F_NATION, 7);
        const AvatarDesc o1 = oldSanitize(small), o2 = oldSanitize(d);
        CHECK((o1.body & 1) == 1 && o1.gauntlet == 2, "an older build: the body type and (countries 1-31) the gauntlet stay");
        CHECK((o2.body & 1) == 1 && o2.gauntlet < 4, "an older build: a country above 31 still gives a valid gauntlet");
        const AvatarDesc u = avatar::uniform(small);
        CHECK(u.suit == 1 && u.pattern == 0 && u.lower == 1 && avatar::nationOf(u) == 7, "a country wears the team kit (jersey, shorts)");
        AvatarDesc plain = avatar::preset(3);
        const AvatarDesc up = avatar::uniform(plain);
        CHECK(up.suit == plain.suit && up.pattern == plain.pattern && up.primary == plain.primary, "no country: the look is unchanged");
        // COUNTRY KIT (0.3.22): TEAM JERSEY as before; MY OUTFIT keeps your suit, pattern and lower body in the colours
        CHECK(!avatar::ownKit(small) && avatar::sentLook(small).suit == 1 && avatar::sentLook(small).pattern == 0,
              "a country's kit is the TEAM JERSEY unless chosen");
        AvatarDesc none = plain;
        avatar::setOwnKit(none, true);
        CHECK(!avatar::ownKit(none) && none.pattern == plain.pattern, "MY OUTFIT needs a country");
        AvatarDesc mine = avatar::preset(2);   // VANGUARD (its own pattern), waist up
        avatar::set(mine, avatar::F_NATION, 7);
        avatar::setOwnKit(mine, true);
        CHECK(avatar::ownKit(mine) && avatar::get(mine, avatar::F_PATTERN) == avatar::preset(2).pattern, "MY OUTFIT: the pattern row reads as before");
        avatar::set(mine, avatar::F_PATTERN, 1);
        CHECK(avatar::ownKit(mine) && avatar::get(mine, avatar::F_PATTERN) == 1, "changing the pattern keeps MY OUTFIT");
        avatar::set(mine, avatar::F_PATTERN, avatar::preset(2).pattern);
        const AvatarDesc mu = avatar::uniform(mine);
        CHECK(mu.suit == 2 && mu.pattern == avatar::preset(2).pattern && mu.lower == 1 && avatar::nationOf(mu) == 7,
              "MY OUTFIT is drawn in your own suit, pattern and lower body");
        CHECK(mu.primary == u.primary && mu.secondary == u.secondary && mu.glow == u.glow, "... in the country's colours");
        {   // LOWER BODY NONE gone (the owner, 2026-12-15): an old NONE is ATHLETIC SHORTS, the builder never steps onto it
            AvatarDesc o = avatar::preset(0);
            o.lower = 0;
            avatar::sanitize(o);
            bool never = true;
            for (int v = 1; v < avatar::fieldCount(avatar::F_LOWER); ++v)
                never = never && avatar::stepOption(avatar::F_LOWER, v, 1) != 0 && avatar::stepOption(avatar::F_LOWER, v, -1) != 0;
            bool presets = true;
            for (int i = 0; i < avatar::presetCount(); ++i) presets = presets && avatar::preset(i).lower != 0;
            bool randoms = true;
            for (uint32_t k = 1; k < 400; ++k) randoms = randoms && avatar::randomLook(k).lower != 0;
            CHECK(o.lower == 1 && never && presets && randoms, "LOWER BODY: no NONE (old looks in shorts, never stepped onto, presets and random looks with legs)");
        }
        AvatarDesc mt;
        CHECK(avatar::fromText(avatar::toText(mine), mt) && avatar::ownKit(mt) && mt.suit == 2, "avatar.cfg keeps MY OUTFIT");
        std::string jersey = avatar::toText(mine);
        jersey.erase(jersey.find("kit=1\n"), 6);
        CHECK(avatar::fromText(jersey, mt) && !avatar::ownKit(mt), "an avatar.cfg without it: the TEAM JERSEY");
        AvatarDesc ms = mine;
        avatar::sanitize(ms);
        CHECK(avatar::ownKit(ms) && ms.pattern == mine.pattern, "sanitize (network) keeps MY OUTFIT");
        avatar::setNation(ms, 0);
        avatar::sanitize(ms);
        CHECK(!avatar::ownKit(ms) && ms.pattern == avatar::preset(2).pattern, "... and clears it without a country");
        const AvatarDesc sent = avatar::sentLook(mine);
        AvatarDesc back = sent;
        avatar::sanitize(back);
        CHECK(avatar::ownKit(back) && avatar::uniform(back).suit == 2, "sent: 0.3.22 shows MY OUTFIT");
        AvatarDesc older = sent;   // what 0.3.21 and older make of it: an unknown pattern (cleared), then the team jersey
        if (older.pattern >= avatar::fieldCount(avatar::F_PATTERN)) older.pattern = 0;
        const AvatarDesc ou = avatar::uniform(older);
        CHECK(sent.pattern >= avatar::fieldCount(avatar::F_PATTERN) && ou.suit == 1 && ou.pattern == 0 && avatar::nationOf(ou) == 7,
              "sent: older builds show the team jersey");
        float chm[avatar::CH_COUNT][4], chj[avatar::CH_COUNT][4];
        const float tw[3] = {1, 1, 1};
        avatar::channelColors(mine, tw, chm);
        avatar::channelColors(small, tw, chj);
        CHECK(std::fabs(chm[avatar::CH_PRIMARY][0] - chj[avatar::CH_PRIMARY][0]) < 1e-6f &&
              std::fabs(chm[avatar::CH_GLOW][1] - chj[avatar::CH_GLOW][1]) < 1e-6f, "MY OUTFIT takes the kit's exact colours");
        float ch[avatar::CH_COUNT][4];
        const float team[3] = {1, 1, 1};
        avatar::channelColors(small, team, ch);
        const avatar::Nation* N = avatar::nation(7);
        CHECK(std::fabs(ch[avatar::CH_PRIMARY][2] - std::pow(N->kit[0][2] / 255.f, 2.2f)) < 1e-4f, "the kit is in the flag's own colours");
        float sc[2][3];
        avatar::sideColors(0, 0, sc);
        CHECK(sc[0][0] == 0.1f && sc[0][2] == 1.0f && sc[1][0] == 1.0f && sc[1][2] == 0.1f, "no countries: the blue and orange ends");
        int fra = 0, usa = 0;
        for (int n = 1; n <= avatar::nationCount(); ++n) {
            if (!std::strcmp(avatar::nation(n)->code, "FRA")) fra = n;
            if (!std::strcmp(avatar::nation(n)->code, "USA")) usa = n;
        }
        avatar::sideColors(0, fra, sc);
        CHECK(sc[1][0] > sc[1][2], "FRANCE against the blue end takes its red");
        avatar::sideColors(usa, usa, sc);
        auto apart = [&]() { float s2 = 0; for (int k = 0; k < 3; ++k) s2 += (sc[0][k] - sc[1][k]) * (sc[0][k] - sc[1][k]); return std::sqrt(s2); };
        CHECK(apart() > 0.5f, "the same country at both ends: two different colours");
        // SIDE COLOR (0.3.27): home keeps its own; away, too alike, its country's alternative or home's natural opposite
        {
            const avatar::Nation* U = avatar::nation(usa);
            CHECK(sc[0][0] == U->team[0][0] && sc[0][2] == U->team[0][2], "the same country: home keeps the country's first colour");
            int can = 0;
            for (int n = 1; n <= avatar::nationCount(); ++n) if (!std::strcmp(avatar::nation(n)->code, "CAN")) can = n;
            avatar::sideColors(can, can, sc);
            CHECK(apart() > 0.5f && sc[1][1] > 0.9f, "CANADA at both ends (its two glows both red): away its own alternative, white");
            AvatarDesc red, red2, none;
            avatar::set(red, avatar::F_SIDECOLOR, 1);   // RED
            avatar::set(red2, avatar::F_SIDECOLOR, 1);
            avatar::sideColors(avatar::rawNationOf(red), avatar::rawNationOf(red2), sc);
            CHECK(sc[0][0] > 0.9f && sc[0][1] < 0.1f && sc[1][0] < 0.1f && sc[1][1] > 0.9f && sc[1][2] > 0.9f,
                  "SIDE COLOR: two REDs, home red, away its natural opposite (cyan), no second choice");
            avatar::sideColors(avatar::rawNationOf(none), avatar::rawNationOf(red), sc);
            CHECK(sc[0][2] == 1.0f && sc[1][0] > 0.9f && sc[1][1] < 0.1f, "SIDE COLOR: RED against a standard home: red, home blue");
            // the encoding: no country with it; avatar.cfg keeps it; a country isn't cleared by sidecolor=0; older: none
            AvatarDesc rt;
            CHECK(avatar::sideColorOf(red) == 1 && avatar::nationOf(red) == 0 && avatar::fromText(avatar::toText(red), rt) &&
                  avatar::sideColorOf(rt) == 1, "SIDE COLOR: no country with it, and avatar.cfg keeps it");
            AvatarDesc ctry;
            avatar::set(ctry, avatar::F_NATION, usa);
            AvatarDesc ct2;
            CHECK(avatar::fromText(avatar::toText(ctry), ct2) && avatar::nationOf(ct2) == usa && avatar::sideColorOf(ct2) == 0,
                  "a country through avatar.cfg: kept (its sidecolor=0 doesn't clear it)");
            const int old = (avatar::rawNationOf(red) > 220) ? 0 : 1;   // (an older version: a country past its list is none)
            CHECK(old == 0, "SIDE COLOR: an older version reads no country (its blue and orange)");
            // leaving a country: the look as it was, its colours its own, no country, no flags
            AvatarDesc mine = ctry;
            avatar::setOwnKit(mine, true);
            const AvatarDesc u = avatar::uniform(mine), left = avatar::leaveCountry(mine);
            CHECK(avatar::nationOf(left) == 0 && !avatar::ownKit(left) && left.primary == u.primary && left.secondary == u.secondary &&
                  left.suit == mine.suit, "leaving a country for custom: the look as it was, no country");
        }
    }
    {
        std::printf("[motion log]\n");   // MOTION LOG (motion_log.h): what the headset writes, the PC's replay reads back
        PlayerInput in;
        in.headTracked = true;
        in.head = {Quat::axisAngle({0, 1, 0}, 0.7f), {0.31f, 1.62f, -2.05f}};
        in.hand[1].tracked = true;
        in.hand[1].grip = {Quat::axisAngle({1, 0, 0}, -0.8f), {0.52f, 0.98f, -2.21f}};
        in.hand[1].trigger = 0.5f;
        AvatarDesc look;
        avatar::set(look, avatar::F_BUILD, 4);
        AvatarDesc look2 = look;
        avatar::set(look2, avatar::F_BODY, 1);
        const char* fn = "motion_log_test.csv";
        if (FILE* f = std::fopen(fn, "w")) {
            std::fprintf(f, "%s\n# take, 0.3.27, %s\n%s\n%s\n", motionlog::kHeader, motionlog::lookText(look).c_str(),
                         motionlog::line(0.0, in).c_str(), motionlog::line(0.0139, in).c_str());
            std::fprintf(f, "# look, %s\n%s\n# take, 0.3.27, %s\n%s\n", motionlog::lookText(look2).c_str(),
                         motionlog::line(0.0278, in).c_str(), motionlog::lookText(look).c_str(), motionlog::line(0.0, in).c_str());
            std::fclose(f);
        }
        const std::vector<motionlog::Take> tk = motionlog::load(fn);
        std::remove(fn);
        CHECK(tk.size() == 2 && tk[0].frames.size() == 3 && tk[1].frames.size() == 1 && tk[0].version == "0.3.27",
              "motion log: two takes, their frames");
        if (tk.size() == 2 && tk[0].frames.size() == 3) {
            const PlayerInput& b = tk[0].frames[1].in;
            CHECK(std::fabs(tk[0].frames[1].t - 0.0139) < 1e-6 && length(b.head.p - in.head.p) < 1e-3f &&
                      std::fabs(b.head.q.y - in.head.q.y) < 1e-4f && !b.hand[0].tracked && b.hand[1].tracked &&
                      length(b.hand[1].grip.p - in.hand[1].grip.p) < 1e-3f && std::fabs(b.hand[1].grip.q.x - in.hand[1].grip.q.x) < 1e-4f &&
                      std::fabs(b.hand[1].trigger - 0.5f) < 0.01f,
                  "motion log: a frame read back as written");
            CHECK(tk[0].frames[0].in.avatar.build == 4 && avatar::bodyType(tk[0].frames[1].in.avatar) == 0 &&
                      avatar::bodyType(tk[0].frames[2].in.avatar) == 1 && avatar::bodyType(tk[1].frames[0].in.avatar) == 0,
                  "motion log: each frame's look (a take's, then a look line's)");
        }
    }
    {
        std::printf("[avatar: hair under headgear, swinging parts]\n");
        PlayerInput in;
        in.headTracked = true;
        in.head = {Quat{}, {0, 1.6f, 0}};
        auto hairParts = [&](int hair, int headgear) {
            AvatarDesc d;
            d.hair = (uint8_t)hair;
            d.headgear = (uint8_t)headgear;
            std::vector<avatar::PartDraw> list;
            avatar::drawList(avatar::solveRig(in, d), in, d, list);
            std::string names;
            for (const avatar::PartDraw& p : list)
                if (p.flags & avatar::PART_HAIR) names += std::string(p.model) + " ";
            return names;
        };
        bool under = true;
        for (int g = 0; g < avatar::fieldCount(avatar::F_HEADGEAR); ++g)
            if (hairParts(6, g) != (g == avatar::kGearScarab ? "av_gear_11a_m " : g == avatar::kGearHoplite ? "av_gear_12a_m av_hair_6_m " : "av_hair_6_m ")) under = false;   // (the HOPLITE HELM's horsehair swings as hair)   // (SCARAB: a whole head, no hair; its antennae swing as hair)
        CHECK(under, "the chosen hair is drawn under every headgear (the game tucks it in), the cap too; none under SCARAB's head");
        CHECK(hairParts(3, 2) == "av_hair_3_m av_hair_3t_m ", "a ponytail under a helmet keeps its tail");
        CHECK(hairParts(3, avatar::kGearHoplite) == "av_gear_12a_m av_hair_3_m ", "PONYTAIL: no tail under the HOPLITE HELM (its tassel hangs there)");
        {   // HIGH PIGTAILS: their tails hidden under the helmets closed round the sides, kept under open headgear
            bool ok = true;
            for (int g = 0; g < avatar::fieldCount(avatar::F_HEADGEAR); ++g) {
                if (g == avatar::kGearScarab) continue;
                const bool closed = g == 1 || g == 2 || g == 3 || g == 4 || g == 7 || g == 8 || g == 12;
                const std::string plume = g == avatar::kGearHoplite ? "av_gear_12a_m " : "";
                ok &= hairParts(9, g) == plume + (closed ? "av_hair_9_m " : "av_hair_9_m av_hair_9t_m ");
            }
            CHECK(ok, "HIGH PIGTAILS: no tails under GRID, RACER, HOOD, CREST, HORNED, VECTOR or HOPLITE; tails under the rest");
        }
        {   // DREADLOCKS: none of them under those helmets (the owner's screenshot, 2026-11-30: kept inside, their free ends
            // swung out over the back in broken pieces), all of them under open headgear
            bool ok = true;
            for (int g = 0; g < avatar::fieldCount(avatar::F_HEADGEAR); ++g) {
                if (g == avatar::kGearScarab) continue;
                const bool closed = g == 1 || g == 2 || g == 3 || g == 4 || g == 7 || g == 8 || g == 12;
                const std::string plume = g == avatar::kGearHoplite ? "av_gear_12a_m " : "";
                ok &= hairParts(10, g) == plume + (closed ? "" : "av_hair_10_m ");
            }
            CHECK(ok, "DREADLOCKS: none under GRID, RACER, HOOD, CREST, HORNED, VECTOR or HOPLITE; all of them under the rest");
        }
        CHECK(hairParts(7, 0) == "av_hair_7_m av_hair_7t_m ", "the top knot's loose ends are a part of their own");
        CHECK(hairParts(9, 6) == "av_hair_9_m av_hair_9t_m ", "the high pigtails' tails are a part of their own, under the cap too");
        CHECK(hairParts(10, 0) == "av_hair_10_m ", "the dreadlocks are one part (their locs swing by region)");
        CHECK(hairParts(0, 1).empty(), "no hair: nothing drawn under the helmet");
        bool tails = true;
        for (int face = 0; face < avatar::kFaces; ++face) {   // the BANDANA's tails: one part per body, for every face
            AvatarDesc d;
            d.mask = 4;
            avatar::set(d, avatar::F_FACE, face);   // (masculine; FACE 5, 6: a bit in the tint)
            std::vector<avatar::PartDraw> list;
            avatar::drawList(avatar::solveRig(in, d), in, d, list);
            int n = 0;
            for (const avatar::PartDraw& p : list)
                if (!std::strcmp(p.model, "av_mask_4t_m")) n += (p.flags & avatar::PART_HAIR) ? 1 : 100;
                else if (!std::strncmp(p.model, "av_mask_4_m", 11)) n += (p.flags & avatar::PART_HAIR) ? 10 : 100;   // (its point swings)
            tails &= n == 11;
        }
        CHECK(tails, "the bandana's tails are a swinging part of their own, and its point swings too, on every face");
        bool grapples = avatar::fieldCount(avatar::F_GAUNTLET) == avatar::kGauntletChoices;
        for (int k = 4; k < avatar::kGauntletChoices; ++k) {   // GRAPPLER, ARC CLAW, REGALIA: kept, drawn as plate gauntlets
            AvatarDesc d;
            d.gauntlet = (uint8_t)k;
            avatar::sanitize(d);
            grapples &= avatar::gauntletOf(d) == k && avatar::plateGauntlet(k) && avatar::grappleGauntlet(k);
        }
        grapples &= !avatar::plateGauntlet(3) && !avatar::grappleGauntlet(2);   // (the CONTROLLER is no plate gauntlet)
        CHECK(grapples, "the grapple gauntlets a player picks are GAUNTLET 4-6, plate gauntlets that open");
        {   // CONTROLLER (3) taken out for now (the owner, 2026-12-24): a 3 is STRIKER, its country kept; the arrows pass it
            AvatarDesc d;
            const int n = std::min(40, avatar::nationCount());
            avatar::setNation(d, n);
            d.gauntlet = (uint8_t)((d.gauntlet & ~31) | 3);
            avatar::sanitize(d);
            bool passed = avatar::gauntletOf(d) == 0 && avatar::nationOf(d) == n && !avatar::gauntletOffered(3);
            passed &= avatar::stepOption(avatar::F_GAUNTLET, 2, 1) == 4 && avatar::stepOption(avatar::F_GAUNTLET, 4, -1) == 2;
            passed &= avatar::stepOption(avatar::F_GAUNTLET, 6, 1) == 0 && avatar::stepOption(avatar::F_GAUNTLET, 0, -1) == 6;
            CHECK(passed, "CONTROLLER (GAUNTLET 3) taken out: a 3 is STRIKER, the country kept, the choices pass it over");
        }
        {   // CLASSIC (0.3.32): GAUNTLET 7, a grapple gauntlet; a game that doesn't know a number (0.3.31 and older, as
            // with 4-6 before them) draws it as STRIKER, its country kept (the country's high bits share the byte)
            AvatarDesc d;
            d.gauntlet = 7;
            avatar::sanitize(d);
            CHECK(avatar::kGauntletStyles == 8 && avatar::kGauntletChoices == 7 && d.gauntlet == 0 &&
                      avatar::grappleGauntlet(7) && avatar::plateGauntlet(7),
                  "CLASSIC (GAUNTLET 7) taken out (the owner, 2026-12-18): a 7 is STRIKER, its drawing kept");
            AvatarDesc u;
            const int n = std::min(40, avatar::nationCount());
            avatar::setNation(u, n);
            u.gauntlet = (uint8_t)((u.gauntlet & ~31) | avatar::kGauntletStyles);   // (a gauntlet from a later version)
            avatar::sanitize(u);
            CHECK(avatar::gauntletOf(u) == 0 && avatar::nationOf(u) == n,
                  "a gauntlet number a game doesn't know is STRIKER there, the country kept (how 0.3.31 sees CLASSIC)");
        }
        {   // RONIN WRAP (PR #27, 0.3.22): suit 16, its own top over the usual shorts (none of its own, unlike 14 and 15)
            AvatarDesc d;
            d.suit = 16;
            d.lower = 1;
            avatar::sanitize(d);
            std::vector<avatar::PartDraw> list;
            avatar::drawList(avatar::solveRig(in, d), in, d, list);
            bool top = false, shorts = false, own = false;
            for (const avatar::PartDraw& p : list) {
                top |= !std::strcmp(p.model, "av_top_16_m");
                shorts |= !std::strcmp(p.model, "av_bottom_1_m");
                own |= !std::strncmp(p.model, "av_sbottom_", 11);
            }
            CHECK(avatar::fieldCount(avatar::F_SUIT) > 16 && !std::strcmp(avatar::optionName(avatar::F_SUIT, 16), "RONIN WRAP") &&
                      d.suit == 16, "RONIN WRAP is suit 16 (games before 0.3.22 read it as GRID RUNNER)");
            CHECK(top && shorts && !own, "RONIN WRAP: its own top over the usual shorts");
        }
        {   // PELURU TUXEDO (0.3.27; the owner, 2026-11-28: "this tuxedo overlaps some lower body outfits and clips into the
            // jacket"): each LOWER BODY its own, kept inside the coat (av_sbottom_17_*), on both bodies
            bool own = true;
            for (int body = 0; body < 2; ++body)
                for (int low = 0; low <= 6; ++low) {
                    AvatarDesc d;
                    d.suit = avatar::kSuitTuxedo;
                    d.lower = (uint8_t)low;
                    d.body = (uint8_t)body;
                    avatar::sanitize(d);
                    std::vector<avatar::PartDraw> list;
                    avatar::drawList(avatar::solveRig(in, d), in, d, list);
                    char want[32];
                    std::snprintf(want, sizeof want, "av_sbottom_17_%d_%c", low ? low : 1, body ? 'f' : 'm');   // (an old NONE: shorts, 2026-12-15)
                    int n = 0, plain = 0;
                    for (const avatar::PartDraw& p : list) { n += !std::strcmp(p.model, want); plain += !std::strncmp(p.model, "av_bottom_", 10); }
                    own &= n == 1 && plain == 0;
                }
            CHECK(own, "PELURU TUXEDO: every LOWER BODY its own, kept inside the coat (both bodies; an old NONE its shorts)");
            bool open = true;   // (the HOPLITE PTERUGES: the coat without its skirt, the strips as ever; in a country's too)
            for (int body = 0; body < 2; ++body)
                for (int nat = 0; nat < 2; ++nat) {
                    AvatarDesc d;
                    d.suit = avatar::kSuitTuxedo;
                    d.lower = avatar::kLowerHoplite;
                    d.body = (uint8_t)body;
                    if (nat) { avatar::setNation(d, 1); avatar::setOwnKit(d, true); }
                    avatar::sanitize(d);
                    std::vector<avatar::PartDraw> list;
                    avatar::drawList(avatar::solveRig(in, d), in, d, list);
                    char top[24], skirt[24];
                    std::snprintf(top, sizeof top, "av_top_17s_%c", body ? 'f' : 'm');
                    std::snprintf(skirt, sizeof skirt, nat ? "av_bottom_7c_%c" : "av_bottom_7_%c", body ? 'f' : 'm');
                    int t = 0, k = 0, coat = 0;
                    for (const avatar::PartDraw& p : list) {
                        t += !std::strcmp(p.model, top);
                        k += !std::strcmp(p.model, skirt);
                        coat += !std::strncmp(p.model, "av_top_17_", 10);
                    }
                    open &= t == 1 && k == 1 && coat == 0;
                }
            CHECK(open, "PELURU TUXEDO with the HOPLITE PTERUGES: the coat without its skirt, the strips as ever (both bodies, a country's too)");
        }
        {   // RONIN KABUTO (PR #27, 0.3.22): headgear 9, a helmet drawn on the head like the others, on both bodies
            bool drawn = true;
            for (int body = 0; body < 2; ++body) {
                AvatarDesc d;
                d.headgear = 9;
                d.body = (uint8_t)body;
                avatar::sanitize(d);
                std::vector<avatar::PartDraw> list;
                avatar::drawList(avatar::solveRig(in, d), in, d, list);
                int n = 0;
                for (const avatar::PartDraw& p : list) n += !std::strcmp(p.model, body ? "av_gear_9_f" : "av_gear_9_m");
                drawn &= d.headgear == 9 && n == 1;
            }
            CHECK(avatar::fieldCount(avatar::F_HEADGEAR) > 9 && !std::strcmp(avatar::optionName(avatar::F_HEADGEAR, 9), "RONIN KABUTO") &&
                      drawn, "RONIN KABUTO is headgear 9, drawn on both bodies (games before 0.3.22 read it as NONE)");
        }
        {   // PELURU (PR #30, 0.3.22): SUIT 17 TUXEDO and 18 LAYERED DRESS, HEADGEAR 10 SOMBRERO, MASK 6 SUGAR SKULL
            CHECK(avatar::fieldCount(avatar::F_SUIT) >= 19 && !std::strcmp(avatar::optionName(avatar::F_SUIT, 17), "PELURU TUXEDO") &&
                      !std::strcmp(avatar::optionName(avatar::F_SUIT, 18), "PELURU LAYERED DRESS") &&
                      avatar::fieldCount(avatar::F_HEADGEAR) >= 11 && !std::strcmp(avatar::optionName(avatar::F_HEADGEAR, 10), "SOMBRERO") &&
                      avatar::fieldCount(avatar::F_MASK) == 7 && !std::strcmp(avatar::optionName(avatar::F_MASK, 6), "SUGAR SKULL"),
                  "PELURU: suits 17 and 18, headgear 10 SOMBRERO, mask 6 SUGAR SKULL (games before 0.3.22: GRID RUNNER, NONE, NONE)");
            auto has = [](const std::vector<avatar::PartDraw>& list, const char* prefix, uint8_t flags = 0) {
                int n = 0;
                for (const avatar::PartDraw& p : list)
                    if (!std::strncmp(p.model, prefix, std::strlen(prefix)) && (p.flags & flags) == flags) ++n;
                return n;
            };
            bool dress = true, tux = true, worn = true;
            for (int body = 0; body < 2; ++body) {
                const char bk = body ? 'f' : 'm';
                char top[24], ears[24], shorts[24];
                std::snprintf(top, sizeof top, "av_top_18_%c", bk);
                std::snprintf(ears, sizeof ears, "av_top_18e_%c", bk);
                std::snprintf(shorts, sizeof shorts, "av_sbottom_17_1_%c", bk);   // (the TUXEDO's own, 0.3.27: inside its coat)
                AvatarDesc d;
                d.suit = 18; d.lower = 1; d.body = (uint8_t)body;
                avatar::sanitize(d);
                std::vector<avatar::PartDraw> list;
                avatar::drawList(avatar::solveRig(in, d), in, d, list);
                // the dress: its own skirt in the LOWER BODY's place (no shorts, no waist fade), it sways, its earrings swing
                dress &= d.suit == 18 && has(list, top) == 1 && !has(list, "av_bottom_") && !has(list, "av_wfade_") &&
                         has(list, ears, avatar::PART_HAIR) == 1 && avatar::swishKind(d) == 0;
                d.suit = 17;
                list.clear();
                avatar::drawList(avatar::solveRig(in, d), in, d, list);
                std::snprintf(top, sizeof top, "av_top_17_%c", bk);
                tux &= has(list, top) == 1 && has(list, shorts) == 1 && !has(list, ears) && avatar::swishKind(d) == -1;
                for (int face = 0; face < avatar::kFaces; ++face) {   // the hat on the body, the mask fitted to each face
                    d.headgear = 10; d.mask = 6;
                    avatar::set(d, avatar::F_BODY, body); avatar::set(d, avatar::F_FACE, face);   // (FACE 5, 6: a bit in the tint)
                    list.clear();
                    avatar::drawList(avatar::solveRig(in, d), in, d, list);
                    char gear[24], mask[24];
                    std::snprintf(gear, sizeof gear, "av_gear_10_%c", bk);
                    if (face) std::snprintf(mask, sizeof mask, "av_mask_6_%c%d", bk, face);
                    else std::snprintf(mask, sizeof mask, "av_mask_6_%c", bk);
                    int m = 0;
                    for (const avatar::PartDraw& p : list) m += !std::strcmp(p.model, mask) && (p.flags & avatar::PART_SKINNED);
                    worn &= has(list, gear) == 1 && m == 1;
                    // (a mask of its own for every face: FACE 5 and 6 borrowed FACE 1's until 2026-12-28, their cheeks through it)
                    bool found = false;
                    for (const char* dir : {"app/assets_open/", "../app/assets_open/", "../../app/assets_open/"})
                        if (FILE* f = std::fopen((std::string(dir) + mask + ".mdl").c_str(), "rb")) { found = true; std::fclose(f); }
                    worn &= found;
                }
            }
            CHECK(dress, "PELURU LAYERED DRESS: its skirt takes the LOWER BODY's place and sways; its earrings swing as hair");
            CHECK(tux, "PELURU TUXEDO: over the LOWER BODY, no earrings");
            CHECK(worn, "the SOMBRERO on both bodies, the SUGAR SKULL fitted to every face");
        }
        {   // 0.3.27: SUIT 19 DRAGON SILK QIPAO, 20 CHERRY POODLE SKIRT (the owner's outfit kits): dresses, their skirts in the
            // LOWER BODY's place; the poodle skirt sways (its .swish), the fitted qipao doesn't; older versions: GRID RUNNER
            bool ok = avatar::fieldCount(avatar::F_SUIT) >= 21 && !std::strcmp(avatar::optionName(avatar::F_SUIT, 19), "DRAGON SILK QIPAO") &&
                      !std::strcmp(avatar::optionName(avatar::F_SUIT, 20), "CHERRY POODLE SKIRT");
            for (int body = 0; body < 2; ++body)
                for (int suit : {19, 20}) {
                    AvatarDesc d;
                    d.suit = (uint8_t)suit; d.lower = 3; d.body = (uint8_t)body;
                    avatar::sanitize(d);
                    std::vector<avatar::PartDraw> list;
                    avatar::drawList(avatar::solveRig(in, d), in, d, list);
                    char top[24];
                    std::snprintf(top, sizeof top, "av_top_%d_%c", suit, body ? 'f' : 'm');
                    int tops = 0, under = 0, ears = 0;
                    for (const avatar::PartDraw& p : list) {
                        tops += !std::strcmp(p.model, top) && (p.flags & avatar::PART_SKINNED);
                        under += !std::strncmp(p.model, "av_bottom_", 10) || !std::strncmp(p.model, "av_wfade_", 9);
                        ears += !std::strncmp(p.model, "av_top_18e_", 11);
                    }
                    ok &= d.suit == suit && avatar::fullDress(suit) && tops == 1 && under == 0 && ears == 0 &&
                          avatar::swishKind(d) == (suit == 20 ? 2 : -1);
                    AvatarDesc o = d;   // (a 0.3.26 game: a suit out of its range is GRID RUNNER)
                    if (o.suit >= 19) o.suit = 0;
                    ok &= o.suit == 0;
                }
            CHECK(ok, "SUIT 19 DRAGON SILK QIPAO and 20 CHERRY POODLE SKIRT: dresses, no lower body under them, the poodle skirt sways");
            // under a COUNTRY KIT of MY OUTFIT, their country versions (the flag's colours, tools/build_country_kits.py);
            // with the TEAM JERSEY the jersey; with no country, as made
            bool kits = true;
            for (int suit : {19, 20}) {
                auto top = [&](bool country, bool mine) {
                    AvatarDesc d;
                    d.suit = (uint8_t)suit; d.body = 1;
                    if (country) avatar::set(d, avatar::F_NATION, 7);
                    if (mine) d.pattern = (uint8_t)(d.pattern | avatar::kOwnKitBit);
                    avatar::sanitize(d);
                    std::vector<avatar::PartDraw> list;
                    avatar::drawList(avatar::solveRig(in, d), in, d, list);
                    for (const avatar::PartDraw& p : list)
                        if (!std::strncmp(p.model, "av_top_", 7)) return std::string(p.model);
                    return std::string();
                };
                char own[24], kit[24];
                std::snprintf(own, sizeof own, "av_top_%d_f", suit);
                std::snprintf(kit, sizeof kit, "av_top_%dc_f", suit);
                kits &= top(false, false) == own && top(true, true) == kit && top(true, false) != own && top(true, false) != kit;
            }
            CHECK(kits, "QIPAO and POODLE SKIRT: in the flag's colours under a COUNTRY KIT of MY OUTFIT, as made without a country");
        }
        {   // the full sets as presets (the owner, 2026-11-19), after the fourteen there were (bots and pictures use those)
            struct Set { const char* name; int suit, headgear, mask; };
            const Set sets[] = {{"RONIN", 16, 9, 4}, {"PELURU TUXEDO", 17, 10, 6}, {"PELURU DRESS", 18, 10, 6},
                                {"VECTOR", 14, 8, 0}, {"NIGHTFORGE", 15, 7, 0}, {"HOPLITE", 24, 12, 0}};
            bool ok = avatar::presetCount() == 20 && !std::strcmp(avatar::presetName(13), "TRAINING KIT");
            for (int i = 0; i < 6; ++i) {
                AvatarDesc d = avatar::preset(14 + i), c = d;
                avatar::sanitize(c);
                ok &= !std::strcmp(avatar::presetName(14 + i), sets[i].name) && d.suit == sets[i].suit &&
                      d.headgear == sets[i].headgear && d.mask == sets[i].mask && std::memcmp(&c, &d, sizeof d) == 0;
            }
            CHECK(ok, "the full sets are presets: RONIN, PELURU TUXEDO, PELURU DRESS, VECTOR, NIGHTFORGE, HOPLITE (each its own pieces)");
        }
        {   // PR #32: the HOPLITE set, under the numbers after 0.3.28's machines; its strips a LOWER BODY of their own (7), which
            // sways (3) under any suit; the cloak sways apart (capeKind 4); the helm's horsehair swings as hair does
            bool ok = avatar::fieldCount(avatar::F_SUIT) >= 25 && !std::strcmp(avatar::optionName(avatar::F_SUIT, 23), "HOPLITE CUIRASS") &&
                      !std::strcmp(avatar::optionName(avatar::F_SUIT, 24), "HOPLITE CLOAK") &&
                      avatar::fieldCount(avatar::F_HEADGEAR) >= 13 && !std::strcmp(avatar::optionName(avatar::F_HEADGEAR, 12), "HOPLITE HELM") &&
                      avatar::fieldCount(avatar::F_LOWER) >= 8 && !std::strcmp(avatar::optionName(avatar::F_LOWER, 7), "HOPLITE PTERUGES");
            for (int body = 0; body < 2; ++body)
                for (int suit : {0, avatar::kSuitHoplite, avatar::kSuitHopliteCloak}) {
                    AvatarDesc d = avatar::preset(0);
                    d.body = (uint8_t)body; d.suit = (uint8_t)suit; d.headgear = (uint8_t)avatar::kGearHoplite;
                    d.lower = (uint8_t)avatar::kLowerHoplite;
                    ok &= avatar::swishKind(d) == 3 && avatar::capeKind(d) == (suit == avatar::kSuitHopliteCloak ? 4 : -1) &&
                          !avatar::machineHead(d);
                    d.lower = 1;
                    ok &= avatar::swishKind(d) == -1;
                    std::vector<avatar::PartDraw> list;
                    avatar::drawList(avatar::solveRig(in, d), in, d, list);
                    char bottom[24], plume[24];
                    std::snprintf(bottom, sizeof bottom, "av_bottom_1_%c", body ? 'f' : 'm');
                    std::snprintf(plume, sizeof plume, "av_gear_12a_%c", body ? 'f' : 'm');
                    int nb = 0, nh = 0;
                    for (const avatar::PartDraw& p : list) { nb += !std::strcmp(p.model, bottom); nh += !std::strcmp(p.model, plume) && (p.flags & avatar::PART_HAIR); }
                    ok &= nb == 1 && nh == 1;
                }
            CHECK(ok, "the HOPLITE set: SUIT 23, 24, HEADGEAR 12, LOWER BODY 7 HOPLITE PTERUGES (it sways under any suit), the cloak's own swing, the horsehair as hair");
            // with a country: its flag versions (tools/import_hoplite.py), the suits under MY OUTFIT, the skirt and the
            // helm under either kit; with none, as made
            auto parts = [&](bool country, bool mine) {
                AvatarDesc d;
                d.suit = (uint8_t)avatar::kSuitHopliteCloak; d.body = 1;
                d.lower = (uint8_t)avatar::kLowerHoplite; d.headgear = (uint8_t)avatar::kGearHoplite;
                if (country) avatar::set(d, avatar::F_NATION, 7);
                if (mine) d.pattern = (uint8_t)(d.pattern | avatar::kOwnKitBit);
                avatar::sanitize(d);
                std::vector<avatar::PartDraw> list;
                avatar::drawList(avatar::solveRig(in, d), in, d, list);
                std::string names;
                for (const avatar::PartDraw& p : list)
                    if (!std::strncmp(p.model, "av_top_", 7) || !std::strncmp(p.model, "av_bottom_", 10) || !std::strncmp(p.model, "av_gear_", 8))
                        names += std::string(p.model) + " ";
                return names;
            };
            CHECK(parts(false, false) == "av_top_24_f av_bottom_7_f av_gear_12_f av_gear_12a_f " &&
                  parts(true, true) == "av_top_24c_f av_bottom_7c_f av_gear_12c_f av_gear_12ac_f " &&
                  parts(true, false) == "av_top_1_f av_bottom_7c_f av_gear_12c_f av_gear_12ac_f ",
                  "the HOPLITE set in a country's colours: the suits under MY OUTFIT, the skirt and the helm under either kit");
        }
    }
    {
        std::printf("[avatar: looks and avatar.cfg]\n");
        bool valid = true, roundTrip = true;
        for (uint32_t seed = 1; seed < 400; ++seed) {
            AvatarDesc d = avatar::randomLook(seed), c = d;
            avatar::sanitize(c);
            if (std::memcmp(&c, &d, sizeof d) != 0) valid = false;
            AvatarDesc back;
            if (!avatar::fromText(avatar::toText(d), back) || std::memcmp(&back, &d, sizeof d) != 0) roundTrip = false;
        }
        CHECK(valid, "random looks are always in range");
        CHECK(roundTrip, "avatar.cfg text round-trips every field");
        {   // EVERYONE'S OWN CONTROLLER (0.3.33): which is in the hands, by the headset's names and the profile bound
            using namespace ctlkind;
            static const struct { const char* headset, * profile; uint8_t want; } kSeen[] = {
                {"Quest 3 Meta Quest 3", "/interaction_profiles/oculus/touch_controller", QUEST3},
                {"Quest 3S", "", QUEST3}, {"Quest 2", "/interaction_profiles/oculus/touch_controller", QUEST2},
                {"Quest Pro", "/interaction_profiles/oculus/touch_controller", QUESTPRO}, {"Quest", "", RIFTS},
                {"Oculus Quest2", "/interaction_profiles/oculus/touch_controller", QUEST2},
                {"SteamVR/OpenXR : oculus Miramar", "/interaction_profiles/oculus/touch_controller", QUEST2},
                {"SteamVR/OpenXR : vrlink Meta Quest 3", "/interaction_profiles/oculus/touch_controller", QUEST3},
                {"Oculus Rift S", "/interaction_profiles/oculus/touch_controller", RIFTS},
                {"Oculus Rift CV1", "/interaction_profiles/oculus/touch_controller", RIFT},
                {"SteamVR/OpenXR : lighthouse Index", "/interaction_profiles/valve/index_controller", INDEX},
                {"SteamVR/OpenXR : lighthouse Vive Pro", "/interaction_profiles/valve/index_controller", INDEX},
                {"SteamVR/OpenXR : lighthouse Vive Cosmos Elite", "/interaction_profiles/htc/vive_controller", VIVE},
                {"SteamVR/OpenXR : vive_cosmos Vive Cosmos", "/interaction_profiles/oculus/touch_controller", COSMOS},
                {"SteamVR/OpenXR : holographic HP Reverb Virtual Reality Headset G20", "/interaction_profiles/microsoft/motion_controller", REVERB},
                {"SteamVR/OpenXR : holographic Lenovo VR-2511N", "/interaction_profiles/microsoft/motion_controller", WMR},
                {"VIVE Focus 3", "", FOCUS3}, {"A9210", "", PICO4U}, {"A8110", "/interaction_profiles/bytedance/pico4_controller", PICO4},
                {"SteamVR/OpenXR : pico PICO 4 Ultra", "/interaction_profiles/oculus/touch_controller", PICO4U},
                {"SteamVR/OpenXR : playstation_vr2 PlayStation VR2", "/interaction_profiles/oculus/touch_controller", OTHER},
                {"", "", OTHER}};
            bool right = true;
            for (const auto& c : kSeen)
                if (detect(c.headset, c.profile) != c.want) { right = false; std::printf("       %s %s: %d\n", c.headset, c.profile, detect(c.headset, c.profile)); }
            CHECK(right, "EVERYONE'S OWN CONTROLLER: told by the headset's names and the controllers' profile, never guessed");
            bool names = byName("") == UNKNOWN && ctlkind::valid(kCount) == UNKNOWN && ctlkind::valid(OTHER) == OTHER && kCount <= OTHER;
            for (int k = 1; k < kCount; ++k) names &= byName(kKinds[k].name) == k;
            CHECK(names, "... each kind by its name, all in four bits");
        }
        AvatarDesc bad;
        std::memset(&bad, 0xEE, sizeof bad);
        avatar::sanitize(bad);
        bool ok = true;
        for (int f = 0; f < avatar::F_COUNT; ++f)
            if (avatar::get(bad, (avatar::Field)f) >= avatar::fieldCount((avatar::Field)f)) ok = false;
        CHECK(ok, "out-of-range looks (e.g. from the network) are sanitised");
        bool names = true;
        for (int f = 0; f < avatar::F_COUNT; ++f)
            for (int i = 0; i < avatar::fieldCount((avatar::Field)f); ++i)
                for (const char* c = avatar::optionName((avatar::Field)f, i); *c; ++c)
                    if (!((*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == ' ' || *c == '-')) names = false;
        CHECK(names, "option names use only the HUD font's characters");
        int valid2 = 0;
        for (int i = 0; i < avatar::presetCount(); ++i) {
            AvatarDesc p = avatar::preset(i), c = p;
            avatar::sanitize(c);
            valid2 += std::memcmp(&p, &c, sizeof p) == 0;
        }
        CHECK(valid2 == avatar::presetCount(), "presets are valid looks");
    }
}


// ---- the practice bot: a person's limits at every level, and UNBEATABLE
static PlayerInput standingAt(const Game& g, int p, float z) {   // standing() moved sideways along the end
    PlayerInput in = standing(g, p);
    in.head.p.z += z;
    for (HandInput& h : in.hand) h.grip.p.z += z;
    return in;
}
// a strong player against the bot (player 1): takes the ball as soon as it can and throws it at 14 m/s (the fastest
// throw) at the bot's head, chest, hips and sides, curved and off the side walls, and at its strike zone, from where
// its ball comes up (then moves somewhere else in their end, `seed` saying where, for the bot's throws). Steps of 1/hz s.
// points: the bot hit by the attacker's throws; rebounds: by a ball it had just blocked itself, bouncing back into it
// (the game counts that as the attacker's point; since 2026-10-27 only after the self-hit grace, as after a throw)
// (botThrows, ownReturns, ownHits, grabs: the bot's own ball, its throws, how many came home off the far back wall, how
// many of all its own balls hit it, and its grabs, catches and pickups)
struct Attack { int throws = 0, points = 0, rebounds = 0, botPoints = 0, strikes = 0, blocks = 0, knuckles = 0;
                int botThrows = 0, ownReturns = 0, ownHits = 0, grabs = 0; double slowest = 0;
                // (PA_STANDARD_MEASURE: the attacker's throws by kind (0 chest, 1 head, 2 hips, 3 a side, 4 aimed off the
                // side wall, 5 curved, 6 its strike zone): thrown, touched a wall before reaching it, hits; the bot's own
                // throws: touched a wall, and those that hit it)
                int kindThrown[7] = {}, kindWall[7] = {}, kindHits[7] = {}, kindWallHits[7] = {}, kindReached[7] = {};
                int kindHow[7][4] = {};   // (what met it first: 0 a strike, 1 a shield block, 2 a knuckle block, 3 a catch)
                int botWall = 0, ownHitsWall = 0; std::vector<int> kinds; };
static Attack attackBot(Game& g, int wanted, float hz, uint32_t seed, rec::Recorder* recorder = nullptr,
                        const std::function<void()>& after = nullptr) {
    Attack a;
    auto rnd = [&]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (seed & 0xFFFF) / 65535.f; };
    PlayerInput in[2] = {standing(g, 0), {}};
    std::vector<GameEvent> log;
    float t = 0, next = 0;
    int lastK = -1;
    // the side walls by the bot (for the throws off them: aimed at the bot's mirror image across the wall)
    float wallZ[2] = {0, 0};
    for (int sd = 0; sd < 2; ++sd) {
        Vec3 q = g.chestPoint(1), hp, hn;
        uint32_t tags;
        for (int i = 0; i < 1000; ++i) {
            const Vec3 nq = q + Vec3{0, 0, sd ? -0.01f : 0.01f};
            if (g.sweepArena(q, nq, 0.01f, hp, hn, tags)) break;
            q = nq;
        }
        wallZ[sd] = q.z;
    }
    auto step = [&]() {
        PlayerInput tmp[2] = {in[0], in[1]};
        const auto t0 = std::chrono::steady_clock::now();
        g.step(1.f / hz, tmp);
        a.slowest = std::max(a.slowest, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        if (recorder) recorder->frame(g, 1.f / hz);
        if (after) after();
        log.insert(log.end(), g.events.begin(), g.events.end());
        for (const GameEvent& e : g.events)   // (whose ball last touched it: the bot's own block coming back)
            if (e.type == EventType::HitPlayer && e.player == 1 && e.ball == 0 && g.pl[0].ball.instigator == 1) ++a.rebounds;
        for (const GameEvent& e : g.events) {   // (a point against UNBEATABLE: what it was doing, to find out why)
            if (e.type != EventType::HitPlayer || e.player != 1 || g.tun.botAdapt || g.tun.botLevel != kBotLevels - 1) continue;
            const PlayerState& s = g.pl[1];
            // (which ball: its own coming home hit it too, 0.3.31's STANDARD)
            std::printf("       hit by %s; throw type %d (ball %.1f m/s, x%.2f); its reads: %d/%d, plans %d/%d; body (%.2f %.2f %.2f)\n",
                        e.ball == 1 ? "its own ball" : "the attacker's ball", lastK, g.pl[0].ball.speedLimit, g.pl[0].ball.scale,
                        s.botRead[0].mode, s.botRead[1].mode, s.botRead[0].plan, s.botRead[1].plan, s.botBody.x, s.botBody.y, s.botBody.z);
            const PlayerState::BotRead& r = s.botRead[0];
            std::printf("         read: noticed %.2f s, read %.2f s ago; hitT %+.2f; tried %d, again %d, act %d; stance %d\n", g.now - r.noticeT,
                        g.now - r.readT, r.hitT < 0 ? -1.f : r.hitT - g.now, (int)r.tried.size(), (int)r.again, (int)r.act, s.botStance);
        }
    };
    for (; t < 1500.f && a.throws < wanted; t += 1.f / hz) {
        in[0].buttonA = g.match == MatchState::MatchSummary;   // (a match won: the next one)
        if (g.match == MatchState::InProgress && t > next && g.pl[0].ball.state == BallState::Idle) {
            in[0] = standing(g, 0);
            grabBall(g, in);
            const int k = a.throws++;
            // a third each: straight (at the chest, head, hips, a side and its strike zone in turn), off a side wall, and
            // curved, those two at the chest, head and hips in turn, to either side. (Until 2026-12-13 evening one in seven
            // of each, five in seven straight: the owner, "the ratio of straight to curve, banks is very skewed")
            const int n = k / 3;
            static const int kStraight[5] = {0, 1, 2, 3, 6};
            const int kind = lastK = k % 3 == 0 ? kStraight[n % 5] : k % 3 == 1 ? 4 : 5;
            a.kinds.push_back(kind);
            Vec3 target = g.chestPoint(1);
            const float sgn = n % 2 ? -1.f : 1.f;
            if (kind == 4 || kind == 5) target.y += (n / 2) % 3 == 1 ? 0.30f : (n / 2) % 3 == 2 ? -0.40f : 0.f;
            switch (kind) {
            case 0: break;
            case 1: target.y += 0.30f; break;                  // the head
            case 2: target.y -= 0.40f; break;                  // the hips
            case 3: target.z += 0.25f * sgn; break;            // a side
            // off the side wall: at the bot's mirror image across it, 1.2 times as far (the throw's own lean: measured
            // 2026-12-13, a player standing still is hit from 1.15 to 1.25 on 0.3.30's STANDARD, to 1.45 with BANK ASSIST.
            // Until then it aimed 3 m to the side, met the wall too soon and never reached the bot: 0 hits in about 170
            // a run, at every level)
            case 4: {
                const float plane = sgn > 0 ? wallZ[0] - g.ballRadius(0) : wallZ[1] + g.ballRadius(0);
                target.z += 2.f * (plane - target.z) * 1.2f;
                break;
            }
            // curved: 1.2 m to one side, the wrist turning it back in (measured 2026-12-13: hit on both STANDARDs; until
            // then the spin turned it the other way and five times as hard, into the side wall, and it never scored)
            case 5: target.z -= 1.2f * sgn; in[0].hand[1].angVel = Vec3{0, -8.f * sgn, 0}; break;
            default: target = g.strikeZoneCenter(1) + Vec3{0, 0.3f * sgn, 0.45f * sgn}; break;     // its strike zone
            }
            const Vec3 dir = normalize(target - g.launcherPoint(0, 1));
            for (int f = 0; f < 16; ++f) {   // the swing (as swingAndRelease), then let go
                if (f < 15) in[0].hand[1].grip.p += dir * (6.5f / 72); else in[0].hand[1].trigger = 0;
                step();
            }
            in[0] = standingAt(g, 0, (rnd() - 0.5f) * 1.6f);   // and somewhere else in their end
            next = t + 0.6f;
        }
        step();
    }
    for (const GameEvent& e : log) {
        if (e.type == EventType::HitPlayer) ++(e.player == 1 ? a.points : a.botPoints);
        if (e.type == EventType::Strike && e.player == 1) ++a.strikes;
        if (e.type == EventType::ShieldBlock && e.player == 1) ++a.blocks;
        if (e.type == EventType::KnuckleBlock && e.player == 1) ++a.knuckles;
        if (e.type == EventType::Throw && e.player == 1) ++a.botThrows;
        if (e.type == EventType::Returned && e.player == 1 && e.value == 0.f) ++a.ownReturns;
        if (e.type == EventType::HitPlayer && e.player == 1 && e.ball == 1) ++a.ownHits;
        if (e.type == EventType::Grab && e.player == 1) ++a.grabs;
    }
    a.points -= a.rebounds;
    {   // (the throws by kind, as the log has them: each of the attacker's throws, then what it met first)
        size_t next = 0;
        int kind = -1, botWallNow = 0;
        bool wall = false, open = false;
        for (const GameEvent& e : log) {
            if (e.type == EventType::Throw && e.player == 0 && next < a.kinds.size()) {
                kind = a.kinds[next++]; wall = false; open = true; ++a.kindThrown[kind];
            } else if (e.type == EventType::Throw && e.player == 1) {
                botWallNow = 0;
            } else if (e.type == EventType::Bounce && e.pos.y > 0.05f) {   // (a wall or the ceiling, not the floor)
                if (e.player == 0 && open && !wall) { wall = true; ++a.kindWall[kind]; }
                if (e.player == 1 && !botWallNow) { botWallNow = 1; ++a.botWall; }
            } else if (e.type == EventType::HitPlayer && e.player == 1 && e.ball == 0 && open) {
                ++a.kindHits[kind]; a.kindWallHits[kind] += wall; ++a.kindReached[kind]; open = false;
            } else if (e.type == EventType::HitPlayer && e.player == 1 && e.ball == 1) {
                a.ownHitsWall += botWallNow;
            } else if ((e.type == EventType::ShieldBlock || e.type == EventType::KnuckleBlock || e.type == EventType::Strike ||
                        e.type == EventType::Caught) && e.player == 1 && e.ball == 0 && open) {
                ++a.kindReached[kind]; open = false;
                ++a.kindHow[kind][e.type == EventType::Strike ? 0 : e.type == EventType::ShieldBlock ? 1 : e.type == EventType::KnuckleBlock ? 2 : 3];
            }
        }
    }
    return a;
}

static void botTests(const std::vector<CollisionTri>& tris) {
    {
        std::printf("[practice bot: a person's limits at every level]\n");
        bool reach = true, rig = true, hands = true, body = true, finite = true;
        int used[2] = {0, 0}, catches = 0, dodges = 0;
        float worstHand = 0, worstBody = 0;
        const AvatarDesc look = avatar::preset(3);
        for (int level = 0; level < kBotLevels; ++level)
            for (int adv = 0; adv < 2; ++adv) {
                Game g; g.setArena(tris); g.tun.advanced = adv; g.tun.botLevel = level; g.reset(true);
                g.pl[0].isBot = true;
                const BotSkill& sk = botSkill(level);
                PlayerInput in[2] = {{}, {}};
                Vec3 lastGrip[2][2], lastBody[2];
                for (int i = 0; i < 72 * 60; ++i) {
                    PlayerInput tmp[2] = {in[0], in[1]};
                    g.step(1.f / 72, tmp);
                    for (const GameEvent& e : g.events) {
                        if ((e.type == EventType::Grab || e.type == EventType::Throw || e.type == EventType::ShieldBlock ||
                             e.type == EventType::KnuckleBlock || e.type == EventType::Caught) && e.hand >= 0 && e.hand < 2)
                            ++used[e.hand];
                        catches += e.type == EventType::Caught;
                    }
                    for (int p = 0; p < 2; ++p) {
                        const PlayerState& s = g.pl[p];
                        for (int k = 0; k < 2; ++k) dodges += s.botRead[k].plan == BOT_DODGE;
                        for (int h = 0; h < 2; ++h) {
                            const Vec3 gp = s.in.hand[h].grip.p;
                            finite = finite && std::isfinite(gp.x) && std::isfinite(gp.y) && std::isfinite(gp.z);
                            if (length(g.botWrist(h, g.handPose(p, h)) - g.botShoulder(p, h)) > g.tun.botArm + 1e-3f) reach = false;   // (the rules' hand: drawn arms below)
                            if (i > 0) {   // its own move, plus the body carrying the arm along
                                const float lim = std::max(sk.handSpeed, sk.throwHand) + sk.bodySpeed;
                                const float v = length(gp - lastGrip[p][h]) * 72;
                                worstHand = std::max(worstHand, v / lim);
                                if (v > lim + 0.05f) hands = false;
                            }
                            lastGrip[p][h] = gp;
                        }
                        if (i > 0) {
                            const float v = length(s.botBody - lastBody[p]) * 72;
                            worstBody = std::max(worstBody, v / sk.bodySpeed);
                            if (v > sk.bodySpeed + 0.01f) body = false;
                        }
                        lastBody[p] = s.botBody;
                        if (i % 9 == 0) {   // the drawn arms: both bones keep their length (never longer than the arm)
                            const avatar::Rig r = avatar::solveRig(s.in, look);
                            const avatar::BodyBind& K = avatar::bodyBind(look.body);
                            for (int k = 0; k < 2; ++k) {
                                const float l1 = length(K.elbow[k] - K.shoulder[k]) * avatar::rigTuning().upperLen;
                                const float l2 = length(K.wrist[k] - K.elbow[k]) * avatar::rigTuning().foreLen;
                                if (length(r.upper[k].b - r.upper[k].a) > l1 * 1.002f || length(r.fore[k].b - r.fore[k].a) > l2 * 1.002f) {
                                    if (rig) {
                                        const Vec3 gs = g.botShoulder(p, k), gp = s.in.hand[k].grip.p;
                                        const Quat iq = s.in.head.q.conj();
                                        const Vec3 rs = iq.rotate(r.upper[k].a - s.in.head.p), ms = iq.rotate(gs - s.in.head.p);
                                        const Vec3 tf = r.torso.q.rotate({0, 0, -1}), hf = s.in.head.q.rotate({0, 0, -1});
                                        const Vec3 wl = s.in.hand[k].grip.q.conj().rotate(r.fore[k].b - gp);
                                        std::printf("       stretched: level %d, %s arm, %.3f m shoulder to wrist (arm %.3f); grip %.3f from the game's shoulder; rig shoulder (%.3f %.3f %.3f) game (%.3f %.3f %.3f); wrist (%.3f %.3f %.3f) in the grip; torso turned %.0f deg; plans %d/%d\n",
                                                    level, k ? "right" : "left", length(r.fore[k].b - r.upper[k].a), l1 + l2, length(gp - gs),
                                                    rs.x, rs.y, rs.z, ms.x, ms.y, ms.z, wl.x, wl.y, wl.z,
                                                    rad2deg(std::acos(clampf(dot(tf, hf), -1.f, 1.f))), s.botRead[0].plan, s.botRead[1].plan);
                                    }
                                    rig = false;
                                }
                            }
                        }
                    }
                }
            }
        std::printf("       (hands used: left %d, right %d; catches %d; dodging %d frames; fastest hand %.0f%%, body %.0f%% of its limit)\n",
                    used[0], used[1], catches, dodges, worstHand * 100, worstBody * 100);
        CHECK(finite, "the bot's hands always have a position");
        CHECK(reach, "a hand never goes beyond its arm's reach");
        CHECK(rig, "the drawn arms never stretch");
        CHECK(hands, "its hands never move faster than a person's (at its level)");
        CHECK(body, "its body never steps, leans or ducks faster than a person (at its level)");
        CHECK(used[0] > 20 && used[1] > 20, "it grabs, throws, blocks and catches with both hands");
        CHECK(catches > 5, "it catches its own ball coming back");
        CHECK(dodges > 0, "it dodges");
    }
    {
        std::printf("[practice bot: levels]\n");
        int wins = 0;
        for (int adv = 0; adv < 2; ++adv) {
            Game g; g.setArena(tris); g.tun.advanced = adv; g.reset(true);
            g.pl[0].isBot = true;
            g.pl[0].botLevel = 0; g.pl[1].botLevel = kBotLevels - 1;
            PlayerInput in[2] = {{}, {}};
            std::vector<GameEvent> log;
            run(g, in, 180.f, &log);
            int pts[2] = {0, 0};
            for (const GameEvent& e : log) if (e.type == EventType::HitPlayer) ++pts[(int)e.value & 1];
            std::printf("       %s: ROOKIE %d - %d UNBEATABLE\n", adv ? "Advanced" : "Basic", pts[0], pts[1]);
            wins += pts[1] > pts[0];
        }
        CHECK(wins == 2, "UNBEATABLE beats ROOKIE");
    }
    {   // BOT IDLE MOTION (0.3.26; the owner, 2026-11-22: idle animations, taunts when someone stalls, victory poses)
        std::printf("[bot idle motion: at ease, a taunt, a fist pump, victory poses (0.3.26)]\n");
        Game g; g.setArena(tris); g.tun.basicMatchTime = 0; g.tun.meetTime = 0; g.tun.botLevel = 0; g.reset(true);
        PlayerInput in[2] = {standing(g, 0), {}};
        for (int i = 0; i < 72 * 20 && g.match != MatchState::InProgress; ++i) stepCopy(g, in);
        g.pl[1].botStance = STANCE_RELAXED;
        auto hold = [&](float secs, auto&& each) {   // (the bot kept from throwing: only its idle motion)
            for (int i = 0; i < (int)(secs * 72); ++i) { g.pl[1].botTimer = 99.f; stepCopy(g, in); each(); }
        };
        const Vec3 face = g.botFacing(1).rotate({0, 0, -1});
        float turned = 0, faceMoved = 0;
        hold(12.f, [&]() {
            const Vec3 f = g.pl[1].in.head.q.rotate({0, 0, -1}), r = g.botFacing(1).rotate({0, 0, -1});
            turned = std::max(turned, std::acos(clampf(dot(f, r), -1.f, 1.f)));
            faceMoved = std::max(faceMoved, length(r - face));
        });
        std::printf("       at ease: its head turned up to %.0f degrees from the way it faces (that moved %.4f)\n", rad2deg(turned), faceMoved);
        CHECK(turned > deg2rad(8.f) && turned < deg2rad(60.f) && faceMoved < 1e-4f,
              "at ease, its head glances about; the way it faces, as its rules have it, stays put");
        grabBall(g, in);   // (you hold your ball and don't throw)
        float taunt = 0, out = 0, early = 0;
        int frames = 0;
        hold(9.f, [&]() {
            ++frames;
            if (frames < 72 * 3) early = std::max(early, g.pl[1].botTaunt);
            taunt = std::max(taunt, g.pl[1].botTaunt);
            for (int h = 0; h < 2; ++h) out = std::max(out, std::fabs(g.pl[1].in.hand[h].grip.p.z - g.pl[1].in.head.p.z));
        });
        std::vector<GameEvent> log;
        swingAndRelease(g, in, normalize(g.chestPoint(1) - g.launcherPoint(0, 1)), 6.5f, log);
        float after = 1;
        hold(0.4f, [&]() { after = g.pl[1].botTaunt; });
        std::printf("       you hold your ball 9 s: its taunt %.2f (none in the first 3 s: %.2f), hands out %.2f m; thrown: %.2f\n", taunt, early, out, after);
        CHECK(early < 0.01f && taunt > 0.8f && out > 0.3f, "you hold your ball without throwing: after 4 s it taunts, its hands out of its guard");
        CHECK(after < 0.1f, "... and when the ball comes it stops (back to its guard at its own speed)");
        {   // (0.3.26, the owner's test: "I also held the ball but never saw a taunt, just kept throwing balls at me"):
            // a bot left to throw as it likes taunts between its throws while you hold yours
            Game h; h.setArena(tris); h.tun.basicMatchTime = 0; h.tun.meetTime = 0; h.tun.botLevel = 0; h.reset(true);
            PlayerInput hin[2] = {standing(h, 0), {}};
            for (int i = 0; i < 72 * 20 && h.match != MatchState::InProgress; ++i) stepCopy(h, hin);
            grabBall(h, hin);
            float most = 0;
            int throws = 0;
            for (int i = 0; i < 72 * 14; ++i) {
                stepCopy(h, hin);
                most = std::max(most, h.pl[1].botTaunt);
                throws += hasEvent(h.events, EventType::Throw, 1);
            }
            std::printf("       you hold your ball 14 s, the bot free to throw: its taunt %.2f, %d throws\n", most, throws);
            CHECK(most > 0.8f && throws >= 1, "you hold your ball, it keeps attacking: it taunts between its throws");
        }
        for (int four = 0; four < 2; ++four) {   // UNBEATABLE without knuckle guards keeps its ball (its shield) while you hold
            // yours; with no shot clock its taunts put its timer back each time, and it never threw (2026-12-23)
            Game h; h.setArena(tris); h.tun.advanced = true; h.tun.meetTime = 0; h.tun.botLevel = kBotLevels - 1;
            if (four) h.tun.players = 4; else h.tun.useShotClock = false;
            if (four) h.resetWithBots(0xEu); else h.reset(true);
            PlayerInput hin[kMaxPlayers] = {standing(h, 0)};
            for (int i = 0; i < 72 * 20 && h.match != MatchState::InProgress; ++i) stepCopy(h, hin);
            grabBall(h, hin);
            int throws = 0;
            float stall = 0;
            for (int i = 0; i < 72 * 25; ++i) {
                stepCopy(h, hin);
                for (int p = 1; p < h.np; ++p) { throws += hasEvent(h.events, EventType::Throw, p); stall = std::max(stall, h.pl[p].botStall); }
            }
            std::printf("       %s, you hold your ball 25 s, no shot clock: UNBEATABLE throws %d (held up to %.0f s)\n", four ? "FOUR CORNERS" : "two players", throws, stall);
            CHECK(throws >= 2, four ? "... FOUR CORNERS: UNBEATABLE throws all the same" : "... no shot clock: UNBEATABLE waits 7 s, then throws");
        }
        hold(2.f, []() {});
        Vec3 rel0[2];
        for (int h = 0; h < 2; ++h) rel0[h] = g.pl[1].in.hand[h].grip.p - g.pl[1].in.head.p;
        g.pl[1].score += 1;   // (a point to it)
        float moved = 0, cheer = 0;
        hold(1.f, [&]() {
            cheer = std::max(cheer, g.pl[1].botCheer);
            for (int h = 0; h < 2; ++h) moved = std::max(moved, length(g.pl[1].in.hand[h].grip.p - g.pl[1].in.head.p - rel0[h]));
        });
        std::printf("       a point won (celebration %d): a hand moved %.2f m\n", g.pl[1].botCheerKind, moved);
        CHECK(cheer > 0.f && moved > 0.15f, "a point won: it celebrates");
        int cheerKinds = 0;   // (0.3.26, the owner's test: "a little variety"; chosen by the moment it comes)
        for (int k = 0; k < 12; ++k) {
            hold(0.37f + 0.05f * k, []() {});
            g.pl[1].score += 1;
            hold(1.f / 72, []() {});
            cheerKinds |= 1 << std::max(0, std::min(3, g.pl[1].botCheerKind));
        }
        CHECK(((cheerKinds & 1) + ((cheerKinds >> 1) & 1) + ((cheerKinds >> 2) & 1) + ((cheerKinds >> 3) & 1)) >= 3,
              "points won: its celebrations vary (a fist pump, a double pump, a point, a clap)");
        {   // (0.3.26, the owner in the asset viewer: "the point at you" pointed its fist up and back, its eyes on the
            // stands; and the double pump looked like the fist pump)
            hold(2.f, []() {});
            g.pl[1].score += 1;
            hold(1.f / 72, []() {});
            g.pl[1].botCheerKind = 2;
            float aim = -1, eyes = -1;
            hold(0.7f, [&]() {
                const PlayerState& s = g.pl[1];
                for (int h = 0; h < 2; ++h)
                    aim = std::max(aim, dot(s.in.hand[h].grip.q.rotate({0, 0, -1}), normalize(g.pl[0].in.head.p - s.in.hand[h].grip.p)));
                eyes = std::max(eyes, dot(s.in.head.q.rotate({0, 0, -1}), normalize(g.pl[0].in.head.p - s.in.head.p)));
            });
            std::printf("       a point at you: its fist %.0f degrees off you at best, its eyes %.0f\n",
                        rad2deg(std::acos(clampf(aim, -1.f, 1.f))), rad2deg(std::acos(clampf(eyes, -1.f, 1.f))));
            CHECK(aim > std::cos(deg2rad(20.f)) && eyes > std::cos(deg2rad(15.f)), "a point won, a point at you: its fist and its eyes at you");
            hold(1.f, []() {});
            g.pl[1].score += 1;
            hold(1.f / 72, []() {});
            g.pl[1].botCheerKind = 1;
            float top[2] = {-9.f, -9.f};
            hold(0.9f, [&]() {
                for (int h = 0; h < 2; ++h) top[h] = std::max(top[h], g.pl[1].in.hand[h].grip.p.y - g.pl[1].in.head.p.y);
            });
            const Ball& own = g.pl[1].ball;
            int up = 0, loose = 0;
            for (int h = 0; h < 2; ++h) {
                const bool holds = own.state == BallState::Held && own.heldHand == h;
                loose += !holds;
                up += !holds && top[h] > 0.1f;
            }
            std::printf("       a double pump: its fists up to %.2f and %.2f m over its head (%d free)\n", top[0], top[1], loose);
            CHECK(loose > 0 && up == loose, "a point won, a double pump: both free fists thrust up over its head");
        }
        g.match = MatchState::MatchSummary; g.matchWinner = 1;   // (the match won)
        g.pl[1].botWonSeen = true; g.pl[1].botWinKind = 0;   // (its stance's own pose)
        float raised = -9.f;
        int fists = 0;
        hold(1.5f, [&]() {
            raised = std::min(g.pl[1].in.hand[0].grip.p.y, g.pl[1].in.hand[1].grip.p.y) - g.pl[1].in.head.p.y;
            fists = (g.pl[1].in.hand[0].trigger > 0.5f) + (g.pl[1].in.hand[1].trigger > 0.5f);
        });
        std::printf("       the match won (RELAXED): both hands %.2f m over its head\n", raised);
        CHECK(raised > 0.15f && fists == 2, "the match won: RELAXED raises both arms, fists closed");
        g.pl[1].botStance = STANCE_KARATE;
        float bowed = 0;
        hold(1.f, [&]() { bowed = -g.pl[1].in.head.q.rotate({0, 0, -1}).y; });
        CHECK(bowed > 0.3f, "the match won: KARATE bows");
        g.pl[1].botStance = STANCE_RELAXED; g.pl[1].botWinKind = 1;   // AIR GUITAR
        float strumLo = 9.f, strumHi = -9.f, neckOut = 0;
        hold(2.f, [&]() {
            const PlayerState& s = g.pl[1];
            const float y = s.in.hand[1].grip.p.y - s.in.head.p.y;
            strumLo = std::min(strumLo, y); strumHi = std::max(strumHi, y);
            neckOut = std::fabs(s.in.hand[0].grip.p.z - s.in.head.p.z);
        });
        std::printf("       AIR GUITAR's stroke: %.2f m from top to bottom\n", strumHi - strumLo);
        CHECK(strumHi - strumLo > 0.45f && neckOut > 0.2f,
              "the match won: AIR GUITAR (the neck out to one side; a slow stroke from its shoulder past its hip)");
        {   // (0.3.26, the owner in the asset viewer: the pose alone read as something else: "manifest an actual
            // guitar"): its hologram guitar, held by the hand on its neck, the other hand at its strings; slow strokes
            Mat4 gm;
            float show = 0, offNeck = 0, nearStrings = 9.f, overHead = -9.f, lowest = 9.f;
            bool held = true;
            hold(5.6f, [&]() {   // (a whole bar: two strokes and the one from over its head)
                const PlayerState& s = g.pl[1];
                held &= g.botGuitar(1, s.in, gm, show);
                const Vec3 o{gm.m[12], gm.m[13], gm.m[14]}, neck = normalize(Vec3{gm.m[0], gm.m[1], gm.m[2]});
                const Vec3 d = s.in.hand[0].grip.p - o;
                offNeck = std::max(offNeck, length(d - neck * dot(d, neck)));
                nearStrings = std::min(nearStrings, length(s.in.hand[1].grip.p - o));
                const float y = s.in.hand[1].grip.p.y - s.in.head.p.y;
                overHead = std::max(overHead, y); lowest = std::min(lowest, y);
            });
            std::printf("       AIR GUITAR's guitar: shown %.2f, the hand on its neck %.3f m off it, the other %.2f m from its body; "
                        "the strumming hand from %.2f to %.2f m against its head\n", show, offNeck, nearStrings, lowest, overHead);
            CHECK(held && show > 0.95f && offNeck < 0.01f && nearStrings < 0.15f,
                  "AIR GUITAR: a guitar in its hands (the neck through one, the other at its strings)");
            CHECK(overHead > 0.05f && lowest < -0.55f, "AIR GUITAR: the third stroke from over its head, down past its hip");
            CHECK(!g.botGuitar(0, g.pl[0].in, gm, show), "... and none for a player");
        }
        g.pl[1].botWinKind = 2;   // RAISE THE ROOF
        float roofLo = 9.f, roofHi = -9.f;
        int open = 0;
        hold(1.2f, []() {});   // (its hands up to it first)
        {
            Mat4 gm;
            float show = 0;
            CHECK(!g.botGuitar(1, g.pl[1].in, gm, show), "another celebration: the guitar is gone");
        }
        hold(1.6f, [&]() {
            const PlayerState& s = g.pl[1];
            const float y = std::min(s.in.hand[0].grip.p.y, s.in.hand[1].grip.p.y) - s.in.head.p.y;
            roofLo = std::min(roofLo, y); roofHi = std::max(roofHi, y);
            open = 0;   // (open, but for a hand still holding its ball)
            for (int k = 0; k < 2; ++k) open += s.in.hand[k].trigger < 0.5f || (s.ball.state == BallState::Held && s.ball.heldHand == k);
        });
        std::printf("       RAISE THE ROOF: its hands from %.2f to %.2f m over its head\n", roofLo, roofHi);
        // (0.3.26, the owner in the asset viewer: held up, 10 cm at the top of its reach, it looked like the arms-up poses)
        CHECK(roofLo > -0.15f && roofHi > 0.2f && roofHi - roofLo > 0.15f && open == 2,
              "the match won: RAISE THE ROOF (open hands pushed up from its head, over and over)");
        g.pl[1].botWinKind = 3;   // THE ROPE (0.3.27; the owner's and astrobleem's own turn of the rope, a jump a turn)
        {
            hold(1.5f, []() {});   // (its hands to it, the rope out)
            Vec3 pts[Game::kRopePts], touch, slide;
            float floor = 0, show = 0, handLo = 9.f, handHi = -9.f, fwdLo = 9.f, fwdHi = -9.f, endGap = 0, jumpLo = 9.f, jumpHi = -9.f;
            float under = 9.f;   // (the rope's lowest)
            int touches = 0, wings = 0;
            bool was = false, ropeAll = true, finite = true;
            const Vec3 fwd = g.botFacing(1).rotate({0, 0, -1});
            avatar::RigState ropeRig;   // (its arms as they're drawn: NO WINGS, the owner's video from the far end)
            float upMost = 0.f, upStep = 0.f, upPrev[2] = {0, 0};   // (UPPER ARM TWIST: the upper arms' roll as drawn)
            bool upFirst = true, upDrawn = true;
            hold(2.11f, [&]() {   // (two turns)
                const PlayerState& s = g.pl[1];
                avatar::stepRig(ropeRig, s.in, s.in.avatar, 1000.0 + g.now, 1000.0 + g.now);
                const avatar::Rig rr = avatar::solveRig(s.in, s.in.avatar, &ropeRig);
                for (int k = 0; k < 2; ++k) {
                    upMost = std::max(upMost, std::fabs(rr.upperRoll[k]));
                    if (!upFirst) upStep = std::max(upStep, std::fabs(rr.upperRoll[k] - upPrev[k]));
                    upPrev[k] = rr.upperRoll[k];
                    upDrawn &= std::fabs(rr.twist[32 + (2 + k) * 4 + 3] - rr.upperRoll[k]) < 1e-5f;   // (all of it undone at the shoulder)
                }
                upFirst = false;
                const Quat riq = rr.torso.q.conj();
                for (int k = 0; k < 2; ++k) {
                    const Vec3 S = riq.rotate(rr.upper[k].a - rr.torso.p), E = riq.rotate(rr.upper[k].b - rr.torso.p),
                               Wl = riq.rotate(rr.fore[k].b - rr.torso.p);
                    if (S.y - Wl.y > 0.20f && S.y - E.y < 0.05f) ++wings;
                }
                const bool has = g.botRopeShape(1, s.in, pts, floor, touch, slide, show);
                ropeAll &= has;
                if (!has) return;
                const Vec3 m = (s.in.hand[0].grip.p + s.in.hand[1].grip.p) * 0.5f - s.in.head.p;
                handLo = std::min(handLo, m.y); handHi = std::max(handHi, m.y);
                fwdLo = std::min(fwdLo, dot(m, fwd)); fwdHi = std::max(fwdHi, dot(m, fwd));
                endGap = std::max({endGap, length(pts[0] - s.in.hand[0].grip.p), length(pts[Game::kRopePts - 1] - s.in.hand[1].grip.p)});
                jumpLo = std::min(jumpLo, s.in.head.p.y); jumpHi = std::max(jumpHi, s.in.head.p.y);
                for (const Vec3& q : pts) { under = std::min(under, q.y); finite &= std::isfinite(q.x + q.y + q.z); }
                if (floor > 0.f && !was) ++touches;
                was = floor > 0.f;
            });
            std::printf("       THE ROPE: its hands circle %.2f m up and down and %.2f m front to back; it jumps %.2f m; the rope "
                        "on the floor %d times in two turns (never through it: lowest %.3f m), its ends %.3f m from the fists\n",
                        handHi - handLo, fwdHi - fwdLo, jumpHi - jumpLo, touches, under, endGap);
            CHECK(ropeAll && show > 0.95f && handHi - handLo > 0.3f && fwdHi - fwdLo > 0.35f && jumpHi - jumpLo > 0.08f,
                  "the match won: THE ROPE (a rope in its hands, big circles from the shoulders, a jump a turn)");
            CHECK(touches == 2 && under >= 0.f && endGap < 0.12f, "THE ROPE: the rope comes down on the floor once a turn, never through it");
            // (its last point was NaN every frame, the float sin of kPi a hair below 0 under a pow; the asset viewer, 2026-11-28)
            CHECK(finite, "THE ROPE: every point of the rope is a number (none NaN), both ends too");
            // UPPER ARM TWIST (the owner, 2026-11-28, the feminine body in the QIPAO: "you can see hers pinch"): its upper
            // arms turn far round against the collarbones once a turn; the shader takes that back at the shoulder, so the
            // roll must go on smoothly from frame to frame (no flip from one side to the other past half a turn)
            std::printf("       THE ROPE: its upper arms turned up to %.0f degrees against the collarbones, %.1f at most in a frame\n",
                        rad2deg(upMost), rad2deg(upStep));
            CHECK(upMost > 2.4f && upStep < deg2rad(25.f) && upMost <= 1.5f * kPi + 1e-3f && upDrawn,
                  "THE ROPE: UPPER ARM TWIST: the upper arms' roll (past 140 degrees here) taken back at the shoulder, never a jump");
            std::printf("       THE ROPE: its elbows up by its shoulders with its hands low: %d frames in two turns\n", wings);
            CHECK(wings == 0, "THE ROPE: no wings (its elbows never lift up by its shoulders while its hands are low)");
            CHECK(!g.botRopeShape(0, g.pl[0].in, pts, floor, touch, slide, show), "... and none for a player");
        }
        int winKinds = 0;   // (each win chooses: by the moment it comes)
        for (int k = 0; k < 12; ++k) {
            g.match = MatchState::InProgress;
            hold(0.29f + 0.07f * k, []() {});
            g.match = MatchState::MatchSummary; g.matchWinner = 1;
            hold(1.f / 72, []() {});
            winKinds |= 1 << std::max(0, std::min(3, g.pl[1].botWinKind));
        }
        CHECK(((winKinds & 1) + ((winKinds >> 1) & 1) + ((winKinds >> 2) & 1) + ((winKinds >> 3) & 1)) >= 2, "matches won: its victory poses vary");
        g.tun.botWinForce = 3;   // BOT WINS (developer mode, the owner 2026-11-27: "add the setting to always pick it")
        bool allRope = true;
        for (int k = 0; k < 6; ++k) {
            g.match = MatchState::InProgress;
            hold(0.29f + 0.07f * k, []() {});
            g.match = MatchState::MatchSummary; g.matchWinner = 1;
            hold(1.f / 72, []() {});
            allRope &= g.pl[1].botWinKind == 3;
        }
        g.tun.botWinForce = -1;
        CHECK(allRope, "BOT WINS: THE ROPE (developer): every match won, THE ROPE");
        g.match = MatchState::MatchSummary; g.matchWinner = 0;   // (lost: nothing to celebrate)
        g.pl[1].botStance = STANCE_RELAXED;
        hold(1.5f, [&]() { raised = std::max(g.pl[1].in.hand[0].grip.p.y, g.pl[1].in.hand[1].grip.p.y) - g.pl[1].in.head.p.y; });
        CHECK(raised < 0.f, "the match lost: no victory pose");
    }
    {
        std::printf("[practice bot: UNBEATABLE against a strong player]\n");
        struct M { const char* name; bool adv, shields; int knuckles; } modes[] = {
            {"Basic", false, true, -1}, {"Advanced", true, true, -1}, {"Basic HOTDOG", false, false, -1},
            {"Advanced HOTDOG", true, false, -1}};
        for (const M& m : modes) {
            Game g; g.setArena(tris); g.tun.advanced = m.adv; g.tun.shields = m.shields; g.tun.knuckleMode = m.knuckles;
            g.tun.basicMatchTime = 0; g.tun.meetTime = 0; g.tun.botLevel = kBotLevels - 1; g.reset(true);
            g.tun.botIdle = false;   // (BOT IDLE MOTION off: these counts come from fixed seeds; with it each level measures the same: PA_BOT_MEASURE)
            // 200 throws each from three spots and at the headset's two frame rates
            int throws = 0, points = 0, rebounds = 0, scored = 0, strikes = 0, blocks = 0, punches = 0;
            double slowest = 0;
            for (uint32_t seed : {99u, 1234u, 777u})
                for (float hz : {72.f, 90.f}) {
                    Game g2 = g;
                    const Attack a = attackBot(g2, 200, hz, seed);
                    throws += a.throws; points += a.points; rebounds += a.rebounds; scored += a.botPoints; strikes += a.strikes;
                    blocks += a.blocks; punches += a.knuckles; slowest = std::max(slowest, a.slowest);
                }
            std::printf("       %s: %d throws, %d hits (and %d of its own blocks back into it), it scored %d; %d strikes, %d shield blocks, %d punches; slowest step %.2f ms\n",
                        m.name, throws, points, rebounds, scored, strikes, blocks, punches, slowest * 1000);
            char msg[112];
            // (never hit, until it attacked with every shape, 2026-10-30: its curves and banks come back slower, so in
            // Basic it is without its ball, its shield, for longer; three strikes on it make a big fast ball. STRIKE BY
            // TOUCH, 2026-11-26: Basic's strikes on it 59 -> 137, a bigger, faster ball sooner, its hits 4 -> 9)
            std::snprintf(msg, sizeof msg, "UNBEATABLE, %s: 1200 hard throws, hit 10 times at most", m.name);
            CHECK(throws == 1200 && points <= 10, msg);
            std::snprintf(msg, sizeof msg, "UNBEATABLE, %s: none of its own blocks comes back into it", m.name);
            CHECK(rebounds == 0, msg);
        }
    }
    {   // the levels below it on the STANDARD from 0.3.31 (WALL GRIP's balls home off the far back wall come up off the
        // floor at nearly full speed): their own ball seldom gets them, and the levels stay in order (the code review,
        // 2026-12-13: ALL-STAR was hit by its own ball 157 and 133 times in 1200, CHAMPION 60 and 33; 0.3.30's STANDARD
        // 17 and 24, 1 and 0. Measured with the throws off the side wall and the curved ones that never reached it; from
        // 2026-12-13 evening they do, the counts below theirs)
        std::printf("[practice bots: PRO, ALL-STAR and CHAMPION against a strong player, the STANDARD]\n");
        for (int adv = 0; adv < 2; ++adv) {
            int hits[3] = {0, 0, 0}, own[3] = {0, 0, 0};
            for (int i = 0; i < 3; ++i) {
                Game g; g.setArena(tris); g.tun.advanced = adv; g.tun.basicMatchTime = 0; g.tun.meetTime = 0;
                g.tun.botLevel = 2 + i; g.tun.botIdle = false; g.reset(true);
                for (uint32_t seed : {99u, 1234u, 777u})
                    for (float hz : {72.f, 90.f}) {
                        Game g2 = g;
                        const Attack a = attackBot(g2, 200, hz, seed);
                        hits[i] += a.points; own[i] += a.ownHits;
                    }
            }
            const char* mode = adv ? "Advanced" : "Basic";
            std::printf("       %s: PRO hit %d times in 1200 (%d by its own ball), ALL-STAR %d (%d), CHAMPION %d (%d)\n", mode,
                        hits[0], own[0], hits[1], own[1], hits[2], own[2]);
            char msg[128];
            // (measured, the player's throws a third each straight, off a wall and curved: ALL-STAR 12 and 5 by its own
            // ball, CHAMPION 1 and 1; 0.3.30's STANDARD 16 and 11, 3 and 0. Before its dodge cleared its own ball too, ALL-STAR
            // 24 and 32)
            std::snprintf(msg, sizeof msg, "%s, the STANDARD: ALL-STAR's own ball gets it 25 times in 1200 at most, CHAMPION's 10", mode);
            CHECK(own[1] <= 25 && own[2] <= 10, msg);
            std::snprintf(msg, sizeof msg, "%s, the STANDARD: PRO is hit more often than ALL-STAR, ALL-STAR than CHAMPION", mode);
            CHECK(hits[0] > hits[1] && hits[1] > hits[2], msg);
        }
    }
    {   // RETURNS: HOMING, the rule in every 0.3.32 match from 2026-12-17: every level catches or deals with its own homing
        // return about as well as a straight one (no step clears a ball that follows it: it catches it). The first try at
        // homing always on, before the bots read it: own-ball hits in 1200 throws CHAMPION 1 -> 346, ALL-STAR 12 -> 212.
        // Measured with these fixes (PA_HOMING_MEASURE, 3 seeds x 72 and 90 Hz, STRAIGHT -> HOMING): Basic ROOKIE 138 ->
        // 120, AMATEUR 129 -> 98, PRO 29 -> 32, ALL-STAR 12 -> 2, CHAMPION 1 -> 0, UNBEATABLE 1 -> 0; Advanced 57 -> 42,
        // 52 -> 20, 23 -> 26, 5 -> 2, 1 -> 0, 0 -> 0
        std::printf("[practice bots: their own homing returns, every level (RETURNS: HOMING, 0.3.32)]\n");
        bool within = true, champ = true;
        for (int level = 0; level < kBotLevels; ++level) {
            int own[2] = {0, 0}, hits[2] = {0, 0};
            for (int hm = 0; hm < 2; ++hm) {
                Game g; g.setArena(tris); g.tun.basicMatchTime = 0; g.tun.meetTime = 0;
                g.tun.botLevel = level; g.tun.botIdle = false; g.tun.returnsHoming = hm == 1; g.reset(true);
                for (uint32_t seed : {99u, 1234u}) {
                    Game g2 = g;
                    const Attack a = attackBot(g2, 200, 72.f, seed);
                    own[hm] += a.ownHits; hits[hm] += a.points;
                }
            }
            std::printf("       %s: its own ball got it %d times in 400 STRAIGHT, %d HOMING (hit %d and %d in all)\n", botSkill(level).name,
                        own[0], own[1], hits[0], hits[1]);
            within = within && own[1] <= 15;
            if (level >= kBotLevels - 2) champ = champ && own[1] <= 2;
        }
        // (2026-12-19, the owner: "I would like rookie and amateur to have lower numbers": every level goes for its own
        // ball's catch every time and reads its own return's real flight with half its misread. Over six seeds, 1200
        // throws, HOMING: ROOKIE 22 (55 in 400 before), AMATEUR 31 (38), PRO 20, ALL-STAR 2, CHAMPION 0, UNBEATABLE 0)
        CHECK(within, "own ball: every level catches its own return as a person would (it gets it 15 times in 400 throws at most)");
        CHECK(champ, "HOMING: CHAMPION and UNBEATABLE catch their own homing returns (2 in 400 at most)");
    }
    {   // (a player's report, 2026-11-17: "on unbeatable ... it can really only be hit by its own ball, so I just
        // switched to only hitting its ball back and it was an ez win") Each time the bot's ball comes, the player's right
        // fist meets it half a metre in front, punching it back at the bot; and (or not) they throw their own ball at its
        // chest with the left hand whenever they have it
        std::printf("[practice bot: UNBEATABLE, its own ball punched back at it]\n");
        // (twice: 0.3.30's rules, as the report was, then the STANDARD from 0.3.31, where its own ball must seldom get it
        // too; the code review, 2026-12-13)
        for (int stdRules = 0; stdRules < 2; ++stdRules) {
        int allOwn = 0, allPunched = 0, allCaught = 0, allSlapped = 0, allCaughtBack = 0;
        for (int adv = 0; adv < 2; ++adv)
        for (int throws = 0; throws < 2; ++throws)
        for (int style = 0; style < 3; style += 2)   // straight back, or the fist turned 35 degrees (off a wall)
        for (float hs : {4.f, 8.f}) {
            Game g; g.setArena(tris); g.tun.advanced = adv; g.tun.knuckleMode = 1; g.tun.basicMatchTime = 0; g.tun.meetTime = 0;
            g.tun.botLevel = kBotLevels - 1;
            // (0.3.30's rules, as the report was: with WALL GRIP, the STANDARD from 0.3.31, a punch spins the ball and most
            // go wide, about 27 of 526 at its body, not 102 of 467; of those it caught 17, about its rate here)
            if (!stdRules) rules0330(g.tun);
            g.reset(true);
            PlayerInput in[2] = {standing(g, 0), {}};
            const Quat q = style == 2 ? kFaceP0 * Quat::axisAngle({0, 1, 0}, deg2rad(35.f)) : kFaceP0;
            const Vec3 kOff = q.rotate(g.tun.knuckleOffset);
            const float planeX = g.tun.start[0].x + 0.5f;
            int comes = 0, punched = 0, hitBot = 0, hitMe = 0, ownHits = 0, thrown = 0;
            bool coming = false;
            int f = -1;
            Vec3 dir{1, 0, 0}, took{}, from{};
            HandInput h0 = standing(g, 0).hand[0];
            for (float t = 0; t < 300.f; t += 1.f / 72) {
                const Ball& b = g.pl[1].ball;
                const bool now = b.state == BallState::Flying && b.instigator == 1 && b.vel.x < -1.f;
                if (now && !coming) ++comes;
                coming = now;
                in[0] = standing(g, 0);
                in[0].buttonA = g.match == MatchState::MatchSummary;
                if (now) {
                    const float tt = (planeX - b.pos.x) / b.vel.x;   // s until it reaches the plane in front
                    const Vec3 meet = b.pos + b.vel * tt;
                    // the fist waits where it will come, then punches into it over the last 0.1 s
                    const Vec3 at = Vec3{planeX - hs * std::max(0.f, tt < 0.1f ? 0.1f - tt : 0.f), meet.y, meet.z};
                    if (tt < 0.6f && std::fabs(meet.z) < 2.f && meet.y > 0.3f && meet.y < 2.4f) in[0].hand[1].grip = {q, at - kOff};
                }
                if (throws) {   // the left hand: takes its ball, swings at 6.5 m/s toward the bot's chest, lets go
                    // (THE PICKUP, 0.3.29: taken with the palm on it, then the hand draws back over 10 frames to where it
                    // took the ball before, 25 cm out, so the throws leave from where they did)
                    const Ball& mine = g.pl[0].ball;
                    constexpr int kBack = 10;
                    if (f < 0 && g.match == MatchState::InProgress && mine.state == BallState::Idle) {
                        f = 0;
                        h0 = standing(g, 0).hand[0];
                        took = mine.pos - h0.grip.q.rotate(g.holdLocal(0));
                        from = mine.pos - h0.grip.q.rotate(g.tun.launcherOffset);
                        h0.grip.p = took;
                        h0.trigger = 1;
                    } else if (f >= 0) {
                        if (f >= 1 && f <= kBack) h0.grip.p = lerp(took, from, (float)f / kBack);
                        if (f == kBack + 1) { dir = normalize(g.chestPoint(1) - g.launcherPoint(0, 0)); ++thrown; }
                        if (f >= kBack + 1 && f < kBack + 16) h0.grip.p += dir * (6.5f / 72);
                        if (f == kBack + 16) h0.trigger = 0;
                        if (++f > kBack + 60) { f = -1; h0 = standing(g, 0).hand[0]; }
                    }
                    in[0].hand[0] = h0;
                }
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                for (const GameEvent& e : g.events) {
                    if (e.type == EventType::KnuckleBlock && e.player == 0) ++punched;
                    if (e.type == EventType::Caught && e.player == 1) {   // (the ball you punched back: you touched it last)
                        ++allCaught; allSlapped += g.pl[1].botSlap; allCaughtBack += g.pl[1].ball.instigator == 0;
                    }
                    if (e.type == EventType::HitPlayer && e.player == 1) { ++hitBot; ownHits += e.ball == 1; }
                    if (e.type == EventType::HitPlayer && e.player == 0) ++hitMe;
                }
            }
            const char* styles[] = {"straight", "", "off a wall"};
            allOwn += ownHits;
            allPunched += punched;
            std::printf("       %s, %s, %s %.0f m/s punches: its ball came %d times, punched back %d; the bot hit %d (%d by its own ball), the player hit %d\n",
                        adv ? "Advanced (knuckle guards on)" : "Basic", throws ? "throwing too" : "never throwing", styles[style], hs, comes,
                        punched, hitBot, ownHits, hitMe);
        }
        // (not reproduced, 2026-11-17: 3 in about 400 got it, all with the player throwing too; asked for a recording of
        // the match it happened in)
        std::printf("       (%s: its own ball got it %d times in %d punched back; it caught %d of the punched-back balls; %d catches in all, %d slapped straight back)\n",
                    stdRules ? "the STANDARD" : "0.3.30's rules", allOwn, allPunched, allCaughtBack, allCaught, allSlapped);
        // (before 11-17 it caught none of them: it only blocked or dodged; many punches send it off a wall or wide of it)
        if (!stdRules)
            CHECK(allCaughtBack * 8 >= allPunched && allSlapped * 2 >= allCaught,
                  "UNBEATABLE catches its own ball sent back at it (not only a dodge: the owner, 11-17), and slaps most straight back");
        CHECK(allPunched > 300 && allOwn * 33 <= allPunched,
              stdRules ? "UNBEATABLE, the STANDARD: its own ball punched back at it seldom gets it"
                       : "UNBEATABLE: its own ball punched back at it (straight, off a wall, hard or soft, throwing too or not) seldom gets it");
        }
    }
    {   // its own ball at its back (the owner's practice, 2026-11-17: punched back past it, low or high, its ball came back
        // off the floor or the ceiling behind it into its back 2-3 s later, the player's curving throw in the air too)
        std::printf("[practice bot: UNBEATABLE, its own ball from behind]\n");
        int tries = 0, hits = 0, caught = 0, otherHits = 0;
        for (int busy = 0; busy < 2; ++busy) {
            int bh = 0, bc = 0, bt = 0;
            for (float y : {0.9f, 1.5f})                   // (where the punch sends it from, 4 m in front of it)
            for (float ty : {-0.8f, 2.9f})                 // (past it low, through its platform to the floor below; or high)
            for (float z : {-0.45f, -0.3f, 0.3f, 0.45f})   // (beside its body)
            for (float sp : {11.f, 15.f}) {
                Game g; g.setArena(tris); g.tun.knuckleMode = 1; g.tun.basicMatchTime = 0; g.tun.meetTime = 0;
                g.tun.botLevel = kBotLevels - 1; g.reset(true);
                PlayerInput in[2] = {standing(g, 0), {}};
                bool set = false;
                for (int i = 0; i < 72 * 40; ++i) {
                    Ball& mine = g.pl[1].ball;
                    if (!set && g.match == MatchState::InProgress && mine.state == BallState::Flying && mine.instigator == 1 &&
                        mine.pos.x < 3.f) {   // (it threw: its ball, as if punched back past it, comes back at its back)
                        const Vec3 head = g.pl[1].in.head.p;
                        mine.pos = Vec3{head.x - 4.f, y, z};
                        mine.vel = normalize(Vec3{head.x + 2.f, ty, z} - mine.pos) * sp;
                        mine.speedLimit = sp; mine.spin = {0, 3.f, 0}; mine.instigator = 0; mine.scored = false;
                        mine.bounces = 0; mine.timer = 1.f;
                        if (busy) {   // and the player's curving throw coming at it from the front at the same time
                            Ball& th = g.pl[0].ball;
                            th.state = BallState::Flying; th.heldHand = -1; th.instigator = 0; th.scored = false;
                            th.pos = g.launcherPoint(0, 1);
                            th.vel = normalize(g.chestPoint(1) - th.pos) * 14.5f; th.speedLimit = 14.5f;
                            th.spin = {0, 22.f, 0}; th.bounces = 0; th.timer = 0.2f;
                        }
                        set = true;
                        ++tries; ++bt;
                        for (int k = 0; k < 72 * 5; ++k) {
                            PlayerInput tmp[2] = {in[0], in[1]};
                            g.step(1.f / 72, tmp);
                            for (const GameEvent& e : g.events) {
                                if (e.type == EventType::HitPlayer && e.player == 1 && e.ball == 1) { ++hits; ++bh; std::printf("         (hit after %.2f s: from y %.1f to %.1f, z %+.2f, %.0f m/s; at %.2f %.2f %.2f, plan %d, mode %d, catch %d)\n", k / 72.f, y, ty, z, sp, e.pos.x, e.pos.y, e.pos.z, g.pl[1].botRead[1].plan, g.pl[1].botRead[1].mode, (int)g.pl[1].botRead[1].catchIt); }
                                if (e.type == EventType::HitPlayer && e.player == 1 && e.ball == 0) ++otherHits;
                                if (e.type == EventType::Caught && e.player == 1) { ++caught; ++bc; }
                            }
                        }
                        break;
                    }
                    PlayerInput tmp[2] = {in[0], in[1]};
                    g.step(1.f / 72, tmp);
                }
            }
            std::printf("       %s: its ball punched back past it %d times (low through its platform, or high): it got hit %d, caught it %d\n",
                        busy ? "the player's curving throw coming too" : "alone", bt, bh, bc);
        }
        std::printf("       (its own ball got it %d of %d; the player's throw got it %d)\n", hits, tries, otherHits);
        // (not reproduced, 2026-11-17: the game log now writes each hit's trail of bounces and the bot's read of it)
        CHECK(tries == 64 && hits * 16 <= tries, "UNBEATABLE: its own ball punched back past it, low or high, seldom comes back into it");
    }
    {   // two UNBEATABLE bots (the owner, 2026-11-17: "pit two unbeatable bots in the same arena and watch them throw their
        // own ball while punching opponent's ball back at them and similarly dodge opponent's ball while receiving their own
        // ball back from a shield deflection and slapshot it back from either hand"); shields and knuckle guards on
        std::printf("[two UNBEATABLE bots]\n");
        for (int adv = 0; adv < 2; ++adv) {
            Game g; g.setArena(tris); g.tun.advanced = adv; g.tun.knuckleMode = 1; g.tun.basicMatchTime = 0; g.tun.meetTime = 0;
            g.tun.advancedRoundTime = 0; g.tun.botLevel = kBotLevels - 1; g.resetWithBots(0x3);
            PlayerInput in[2] = {};
            int throws[2] = {}, punches[2] = {}, blocks[2] = {}, back[2] = {}, slaps[2][2] = {}, both[2] = {}, hits[2] = {}, own[2] = {};
            bool wasBoth[2] = {false, false};
            for (int i = 0; i < 72 * 600; ++i) {
                in[0].buttonA = in[1].buttonA = g.match == MatchState::MatchSummary || g.match == MatchState::RoundSummary;
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                for (int p = 0; p < 2; ++p) {   // dodging the other's ball while its own comes back to its hand
                    const bool now = g.pl[p].botRead[0].plan == BOT_DODGE && g.pl[p].botRead[1].plan == BOT_CATCH;
                    both[p] += now && !wasBoth[p];
                    wasBoth[p] = now;
                }
                for (const GameEvent& e : g.events) {
                    if (e.player < 0 || e.player > 1) continue;
                    if (e.type == EventType::Throw) ++throws[e.player];
                    if (e.type == EventType::KnuckleBlock) ++punches[e.player];
                    if (e.type == EventType::ShieldBlock) ++blocks[e.player];
                    if (e.type == EventType::Caught && g.pl[e.player].ball.instigator != e.player) {   // (its own, sent back)
                        ++back[e.player];
                        if (g.pl[e.player].botSlap && e.hand >= 0 && e.hand < 2) ++slaps[e.player][e.hand];
                    }
                    if (e.type == EventType::HitPlayer) { ++hits[e.player]; own[e.player] += e.ball == e.player; }
                }
            }
            for (int p = 0; p < 2; ++p)
                std::printf("       %s, bot %d: %d throws, %d punches and %d shield blocks of the other's ball; its own ball sent back and caught %d"
                            " (slapped straight back: %d left hand, %d right); %d times dodging while its own ball came to its hand; hit %d (%d by its own)\n",
                            adv ? "rounds" : "timed", p, throws[p], punches[p], blocks[p], back[p], slaps[p][0], slaps[p][1], both[p], hits[p], own[p]);
            char msg[160];
            std::snprintf(msg, sizeof msg, "two UNBEATABLE bots (%s): each throws, punches and blocks the other's ball back, catches its own sent back and slaps it from either hand",
                          adv ? "rounds" : "timed");
            bool ok = true;
            for (int p = 0; p < 2; ++p)
                ok &= throws[p] > 50 && punches[p] + blocks[p] > 20 && back[p] > 2 && slaps[p][0] + slaps[p][1] > 2;
            ok &= back[0] + back[1] > 10;   // (LIVELY WALLS, 0.3.30: 3 + 10 caught back, timed; 6 + 8 with the walls before)
            ok &= slaps[0][0] + slaps[1][0] > 0 && slaps[0][1] + slaps[1][1] > 0;
            CHECK(ok, msg);
            std::snprintf(msg, sizeof msg, "two UNBEATABLE bots (%s): they dodge the other's ball while their own comes back to their hand", adv ? "rounds" : "timed");
            CHECK(both[0] + both[1] > 0, msg);
        }
    }
    {   // BUTTONS (controls.h; a player's report, 2026-11-17: let us change the push-to-talk button and the controls)
        std::printf("[buttons]\n");
        using namespace controls;
        const Map st = standard(), lh = leftHanded();
        CHECK(save(st) == "104542350",
              "STANDARD is the controls as they were: the left grip talks, A and X ready, B and the right stick recenter, Y peeks, "
              "the left stick shows the names");
        CHECK(save(lh) == "014245531" && sameMap(mirrored(lh), st),
              "LEFT-HANDED is STANDARD mirrored: the right grip talks, Y and the left stick recenter, B peeks, the left stick turns");
        // a grip takes only jobs that do no harm squeezed by accident, and may do nothing
        Map g = st;
        std::string gripJobs;
        for (int i = 0; i < 4; ++i) { g.job[S_RGRIP] = (uint8_t)nextJob(g, S_RGRIP, K_TOUCH); gripJobs += jobName(g.job[S_RGRIP]); gripJobs += ' '; }
        CHECK(gripJobs == "TALK PEEK NAMES NOTHING ", "a grip goes TALK, PEEK, NAMES, NOTHING (never READY or RECENTER)");
        CHECK(!canLeave(st, S_LGRIP, K_TOUCH) && nextJob(st, S_LGRIP, K_TOUCH) == J_TALK,
              "TALK's last button keeps it (give it another one first)");
        // the owner's case: TALK on Y, the left grip left empty
        Map y = st;
        for (int i = 0; i < J_COUNT && y.job[S_Y] != J_TALK; ++i) y.job[S_Y] = (uint8_t)nextJob(y, S_Y, K_TOUCH);
        for (int i = 0; i < J_COUNT && y.job[S_LGRIP] != J_NONE; ++i) y.job[S_LGRIP] = (uint8_t)nextJob(y, S_LGRIP, K_TOUCH);
        bool down[S_COUNT] = {};
        down[S_Y] = true;
        const bool yTalks = held(y, J_TALK, K_TOUCH, down);
        down[S_Y] = false; down[S_LGRIP] = true;
        CHECK(y.job[S_Y] == J_TALK && y.job[S_LGRIP] == J_NONE && yTalks && !held(y, J_TALK, K_TOUCH, down) &&
              !held(y, J_PEEK, K_TOUCH, down),
              "TALK can move to Y and the left grip do nothing (its squeeze does no job)");
        // what each job's buttons do, and the controllers that lack a button (Vive: no Y, no sticks; WMR: no Y)
        bool none[S_COUNT] = {}, x[S_COUNT] = {}, rs[S_COUNT] = {};
        x[S_X] = true; rs[S_RSTICK] = true;
        CHECK(held(st, J_READY, K_TOUCH, x) && held(st, J_RECENTER, K_TOUCH, rs) && !held(st, J_READY, K_TOUCH, none),
              "X readies up and the right stick's click recenters, as before");
        Map talkY = st;
        talkY.job[S_LGRIP] = J_NONE; talkY.job[S_Y] = J_TALK;
        Map odd{};   // TALK on the left stick, READY on Y, RECENTER on A and B
        odd.job[S_A] = J_RECENTER; odd.job[S_B] = J_RECENTER; odd.job[S_Y] = J_READY; odd.job[S_LSTICK] = J_TALK;
        const Map v1 = effective(talkY, K_VIVE), v2 = effective(odd, K_VIVE), w = effective(talkY, K_WMR);
        CHECK(v1.job[S_LGRIP] == J_TALK && w.job[S_LGRIP] == J_TALK && effective(talkY, K_TOUCH).job[S_LGRIP] == J_NONE,
              "TALK on Y with a Vive or Windows Mixed Reality controller: the left grip talks (with Touch: Y)");
        CHECK(v2.job[S_LGRIP] == J_TALK && v2.job[S_A] == J_READY && v2.job[S_B] == J_RECENTER,
              "on a Vive: READY and TALK without a button there take their usual ones, RECENTER keeps one");
        // PC VR with Touch controllers: SteamVR keeps the menu button, so Y held opens the menu there and X peeks
        {
            CHECK(!menuJob(K_TOUCH) && sameMap(effective(st, K_TOUCH), st) && count(effective(st, K_TOUCH), J_MENU, K_TOUCH) == 0,
                  "in a headset by itself the standard is as it was, and no button is MENU's");
            g_menuIsJob = true;
            const Map ps = effective(st, K_TOUCH), pl = effective(lh, K_TOUCH);
            CHECK(ps.job[S_Y] == J_MENU && ps.job[S_X] == J_PEEK && ps.job[S_A] == J_READY && ps.job[S_B] == J_RECENTER &&
                  ps.job[S_LGRIP] == J_TALK && ps.job[S_LSTICK] == J_NAMES, "on a PC, Touch: Y is MENU, X PEEK, the rest as standard");
            CHECK(pl.job[S_B] == J_MENU && pl.job[S_A] == J_PEEK && pl.job[S_X] == J_READY && sameMap(mirrored(pl), ps),
                  "LEFT-HANDED there is its mirror: B is MENU, A PEEK, X READY");
            CHECK(sameMap(effective(st, K_INDEX), st) && sameMap(effective(st, K_VIVE), st) && sameMap(effective(st, K_WMR), st) &&
                  sameMap(effective(ps, K_TOUCH), ps), "Index, Vive and Windows Mixed Reality as they were; settled once made");
            Map gp = st;   // an older game's own choice: PEEK on a grip and TALK on Y
            gp.job[S_Y] = J_TALK; gp.job[S_LGRIP] = J_PEEK;
            const Map ge = effective(gp, K_TOUCH);
            CHECK(ge.job[S_Y] == J_TALK && ge.job[S_LGRIP] == J_PEEK && ge.job[S_LSTICK] == J_MENU,
                  "your own map keeps its jobs, MENU on the next free button");
            CHECK(!canLeave(ps, S_Y, K_TOUCH) && !allowedOn(S_LGRIP, J_MENU, K_TOUCH) && !allowedOn(S_Y, J_MENU, K_INDEX),
                  "the last MENU button keeps it, never a grip");
            Map rb = st;
            CHECK(load(rb, save(ps)) && sameMap(rb, ps), "it saves and reads back");
            int lost = 0;
            Map q = ps;
            uint32_t sd = 777u;
            for (int i = 0; i < 4000; ++i) {   // pressed at random: never without TALK, MENU, READY or RECENTER
                sd = sd * 1664525u + 1013904223u;
                const int s = (int)((sd >> 8) % S_COUNT);
                q.job[s] = (uint8_t)nextJob(q, s, K_TOUCH);
                q = effective(q, K_TOUCH);
                for (int j = 0; j < J_COUNT; ++j) lost += required(j, K_TOUCH) && count(q, j, K_TOUCH) == 0;
            }
            CHECK(lost == 0, "however the buttons are set, the menu, TALK, READY and RECENTER each keep one");
            g_menuIsJob = false;
            CHECK(effective(ps, K_TOUCH).job[S_Y] == J_NONE, "a map with MENU read where it isn't a job: that button does nothing");
        }
        // settings.cfg: read back as saved; a map this game can't read is refused (STANDARD kept)
        Map r = st, bad = st;
        const bool round = load(r, save(lh)) && sameMap(r, lh);
        const bool refused = !load(bad, "554542350") && !load(bad, "000000000") && !load(bad, "10454235") &&
                             !load(bad, "10454235x") && !load(bad, "1045423a0") && sameMap(bad, st);
        CHECK(round && refused, "buttons= reads back as saved; READY on a grip, no TALK / READY / RECENTER, or garbage: refused");
        // pressed at random on every kind of controller: TALK, READY and RECENTER always keep a button there, a grip
        // never readies or recenters, and every map saves and reads back
        int bad1 = 0, bad2 = 0, bad3 = 0, presses = 0;
        uint32_t seed = 12345u;
        auto rnd = [&](int n) { seed = seed * 1664525u + 1013904223u; return (int)((seed >> 8) % (uint32_t)n); };
        for (int kind = K_UNKNOWN; kind <= K_WMR; ++kind) {
            Map m = st;
            for (int i = 0; i < 3000; ++i) {
                m = effective(m, kind);
                const int what = rnd(40);
                if (what == 0) m = standard();
                else if (what == 1) m = leftHanded();
                else if (what == 2) m.leftSticks = !m.leftSticks;
                else {
                    const int s = rnd(S_COUNT);
                    if (!onController(kind, s)) continue;
                    m.job[s] = (uint8_t)nextJob(m, s, kind);
                    ++presses;
                }
                const Map e = effective(m, kind);
                for (int j = 0; j < J_COUNT; ++j) bad1 += required(j) && count(e, j, kind) == 0;
                bad2 += e.job[S_LGRIP] == J_READY || e.job[S_LGRIP] == J_RECENTER || e.job[S_RGRIP] == J_READY ||
                        e.job[S_RGRIP] == J_RECENTER;
                Map back = standard();
                bad3 += !(load(back, save(m)) && sameMap(back, m));
            }
        }
        std::printf("       (%d presses on the page, five kinds of controller)\n", presses);
        CHECK(bad1 == 0 && bad2 == 0 && bad3 == 0,
              "any presses: TALK, READY and RECENTER keep a button on these controllers, no grip readies or recenters, it saves");
    }

    {   // BOT STYLES PER ROOM (a player's report, 2026-11-17: "probably need different logic for basic and advanced bots")
        std::printf("[bot styles per room]\n");
        // BASIC's brawler punches through: balls served at UNBEATABLE at 8 m/s (no shields, knuckle guards on), how fast
        // its knuckle guard sends them back; in Advanced with knuckle guards on (the duellist, no brawler) for comparison
        float meanOut[2] = {0, 0};
        int punches[2] = {0, 0};
        for (int adv = 0; adv < 2; ++adv) {
            Game g; g.setArena(tris); g.tun.advanced = true; g.tun.botPlay = adv; g.tun.shields = false; g.tun.knuckleMode = 1;   // (rounds, each style)
            g.tun.basicMatchTime = 0; g.tun.meetTime = 0; g.tun.botLevel = kBotLevels - 1; g.reset(true);
            PlayerInput in[2] = {standing(g, 0), {}};
            for (int i = 0; i < 72 * 4 && g.match != MatchState::InProgress; ++i) stepCopy(g, in);
            float sum = 0;
            for (int k = 0; k < 24; ++k) {
                for (int i = 0; i < 72 * 3 && g.pl[0].ball.state != BallState::Idle; ++i) { in[0] = standing(g, 0); stepCopy(g, in); }
                Vec3 target = g.chestPoint(1);
                const float sgn = (k / 4) % 2 ? -1.f : 1.f;
                switch (k % 4) {
                case 0: break;
                case 1: target.y += 0.30f; break;
                case 2: target.y -= 0.30f; break;
                default: target.z += 0.25f * sgn; break;
                }
                const Vec3 from = g.tun.start[0] + Vec3{0.6f, 1.3f, 0};
                g.serve(0, from, normalize(target - from), 8.f, {0, 0, 0}, false);
                for (int i = 0; i < 72 * 3; ++i) {
                    in[0] = standing(g, 0);
                    stepCopy(g, in);
                    bool done = false;
                    for (const GameEvent& e : g.events)
                        if (e.type == EventType::KnuckleBlock && e.player == 1) { sum += e.value; ++punches[adv]; done = true; }
                    if (done || g.pl[0].ball.state != BallState::Flying) break;
                }
            }
            meanOut[adv] = punches[adv] ? sum / punches[adv] : 0.f;
        }
        std::printf("       (UNBEATABLE's knuckle guard, balls at 8 m/s: Basic %d punched back at %.1f m/s on average, Advanced %d at %.1f)\n",
                    punches[0], meanOut[0], punches[1], meanOut[1]);
        CHECK(punches[0] >= 12 && punches[1] >= 12 && meanOut[0] > meanOut[1] + 1.5f,
              "BOT STYLE: the BRAWLER punches through a ball it blocks with a knuckle guard, in rounds too: it goes back faster than the DUELLIST's");
        // ADVANCED's duellist: holding its charged ball while you hold yours, it keeps its shield (as before); your ball
        // uncharged (no shield for you), it throws at once
        float firstThrow[2] = {-1, -1};
        for (int exposed = 0; exposed < 2; ++exposed) {
            Game g; g.setArena(tris); g.tun.advanced = true; g.tun.botPlay = 1; g.tun.meetTime = 0; g.tun.botLevel = kBotLevels - 1; g.reset(true);
            PlayerInput in[2] = {standing(g, 0), {}};
            for (int i = 0; i < 72 * 4 && g.match != MatchState::InProgress; ++i) stepCopy(g, in);
            grabBall(g, in, 1);
            for (int i = 0; i < 72 * 4 && g.pl[1].ball.state != BallState::Held; ++i) stepCopy(g, in);
            if (exposed) g.pl[0].ball.charged = false;
            const float t0 = g.now;
            for (int i = 0; i < 72 * 6 && firstThrow[exposed] < 0; ++i) {
                stepCopy(g, in);
                if (exposed) g.pl[0].ball.charged = false;
                for (const GameEvent& e : g.events)
                    if (e.type == EventType::Throw && e.player == 1) firstThrow[exposed] = g.now - t0;
            }
        }
        std::printf("       (ADVANCED's UNBEATABLE holding its charged ball: you with a shield, it threw after %.1f s; without one, after %.1f s)\n",
                    firstThrow[0], firstThrow[1]);
        CHECK(firstThrow[1] >= 0 && firstThrow[1] < 1.2f && (firstThrow[0] < 0 || firstThrow[0] > firstThrow[1] + 1.0f),
              "ADVANCED's duellist throws at once when you have no shield, and keeps its own while you keep yours");
    }
}


// ---- MATCH MY LEVEL, and RECORD MY MATCHES
static void matchLevelTests(const std::vector<CollisionTri>& tris) {
    {
        std::printf("[MATCH MY LEVEL: the levels between levels]\n");
        bool same = true, smooth = true;
        for (int l = 0; l < kBotLevels; ++l) {
            const BotSkill a = botSkillAt((float)l), &b = botSkill(l);
            same &= a.reaction == b.reaction && a.handSpeed == b.handSpeed && a.readsFlight == b.readsFlight && !std::strcmp(a.name, b.name);
        }
        for (float l = 0; l < kBotLevels - 1.01f; l += 0.05f)
            smooth &= botSkillAt(l + 0.05f).reaction <= botSkillAt(l).reaction && botSkillAt(l + 0.05f).handSpeed >= botSkillAt(l).handSpeed;
        CHECK(same, "at a whole level, MATCH MY LEVEL plays exactly that level");
        CHECK(smooth, "between levels it gets steadily quicker (reaction, hands)");
    }
    std::printf("[MATCH MY LEVEL: it follows the player]\n");
    {   // someone who never throws back: every point is the bot's, so it eases down to ROOKIE and stays there
        Game g; g.setArena(tris); g.tun.botAdapt = true; g.tun.botMatch = 2.f; g.tun.basicMatchTime = 0; g.reset(true);
        g.tun.selfHitScores = false;   // (its own ball coming back at it would give the other side points: not theirs to earn)
        PlayerInput in[2] = {standing(g, 0), {}};
        for (HandInput& h : in[0].hand) h.tracked = false;   // (no hands up: still fists would knock its throws back at it)
        std::vector<GameEvent> log;
        run(g, in, 600.f, &log);   // (ten minutes: its low levels' curves and banks mostly pass a player standing still)
        int pts = 0, own = 0;
        for (const GameEvent& e : log) { pts += e.type == EventType::HitPlayer && e.player == 0; own += e.type == EventType::HitPlayer && e.player == 1; }
        std::printf("       a player who doesn't play: the bot scored %d (hit by its own ball %d), its level %.2f\n", pts, own, g.tun.botMatch);
        CHECK(pts > 5 && g.tun.botMatch == 0.f, "against someone who doesn't play back it eases down to ROOKIE");
    }
    {   // a strong player: from ROOKIE it climbs until the points even out
        Game g; g.setArena(tris); g.tun.botAdapt = true; g.tun.botMatch = 0.f; g.tun.basicMatchTime = 0; g.tun.meetTime = 0; g.reset(true);
        const Attack a = attackBot(g, 200, 72.f, 99u);
        std::printf("       a strong player: %d points to the bot's %d, its level %.2f (%s)\n", a.points, a.botPoints, g.tun.botMatch,
                    botSkillAt(g.tun.botMatch).name);
        CHECK(a.points > 0 && g.tun.botMatch >= 0.f && g.tun.botMatch <= kBotLevels - 1.f, "a strong player scores, and its level stays in range");
        CHECK(std::abs(a.points - a.botPoints) * 5 <= a.points + a.botPoints, "the points even out (within a fifth of each other)");
        Game f; f.setArena(tris); f.tun.botLevel = 2; f.tun.basicMatchTime = 0; f.tun.meetTime = 0; f.reset(true);
        const Attack b = attackBot(f, 200, 72.f, 99u);
        std::printf("       (against PRO, set: %d points to the bot's %d)\n", b.points, b.botPoints);
    }
}

static constexpr float kKeepHzLow = 40.f;
static void recordTests(const std::vector<CollisionTri>& tris) {
    std::printf("[RECORD MY MATCHES]\n");
    Game g; g.setArena(tris); g.tun.botLevel = 3; g.tun.basicMatchTime = 60; g.tun.meetTime = 0; g.reset(true);
    rec::Recorder r;
    // (in the temp folder: tools/run_tests.bat has tools/analyze_play.py check it)
    const char* tmp = std::getenv("TEMP") ? std::getenv("TEMP") : std::getenv("TMPDIR") ? std::getenv("TMPDIR") : "/data/local/tmp";
    const std::string path = std::string(tmp) + "/projectarena_sample_match.par";
    rec::Meta m;
    m.local = 0;
    m.version = "test";
    CHECK(r.begin(path, g, m), "a recording opens");
    attackBot(g, 60, 72.f, 7u, &r);
    r.end(g);
    std::FILE* f = std::fopen(path.c_str(), "rb");
    std::vector<uint8_t> bytes;
    if (f) {
        uint8_t buf[4096];
        for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) bytes.insert(bytes.end(), buf, buf + n);
        std::fclose(f);
    }
    std::printf("       %s: %.1f MB\n", path.c_str(), bytes.size() / 1e6);
    CHECK(bytes.size() > 1000 && !std::memcmp(bytes.data(), "PAREC1", 6) && bytes[bytes.size() - 5] == 'X',
          "it starts with its name and ends with its end mark (tools/analyze_play.py reads it)");

    std::printf("[ICONS: REPLAYS' pictures]\n");
    {   // (the owner, 2026-12-01: "is there pictures to go with workding that would make more sense?"): each drawn, none
        // bleeding into the next cell (its edge clear), none a blob
        const std::vector<uint8_t> at = icons::atlas();
        CHECK(at.size() == (size_t)icons::kW * icons::kH * 4 && icons::kW == 512 && icons::kH == 320,
              "the atlas is 512 x 320, RGBA (a fifth row from THE EFFORT CARD's pictures, 0.3.30)");
        bool drawn = true, clear = true;
        for (int ic = 1; ic < icons::Count; ++ic) {
            const int ox = (ic % icons::kCols) * icons::kCell, oy = (ic / icons::kCols) * icons::kCell;
            long sum = 0, edge = 0;
            for (int y = 0; y < icons::kCell; ++y)
                for (int x = 0; x < icons::kCell; ++x) {
                    const int al = at[((size_t)(oy + y) * icons::kW + (size_t)(ox + x)) * 4 + 3];
                    sum += al;
                    if (x == 0 || y == 0 || x == icons::kCell - 1 || y == icons::kCell - 1) edge += al;
                }
            const float cover = (float)sum / (255.f * icons::kCell * icons::kCell);
            if (cover < 0.08f || cover > 0.7f) { drawn = false; std::printf("       icon %d covers %.2f of its cell\n", ic, cover); }
            if (edge) { clear = false; std::printf("       icon %d touches its cell's edge\n", ic); }
        }
        CHECK(drawn, "every icon drawn, none a blob (8 to 70% of its cell)");
        CHECK(clear, "no icon touches its cell's edge (nothing bleeds into the next)");
        float u[4];
        icons::uv(icons::Headset, u);
        CHECK(std::fabs(u[2] - 1.f / 8) < 1e-6f && std::fabs(u[3] - 1.f / 5) < 1e-6f, "an icon's cell where the menu looks for it");   // (Headset, the 10th: MY NAME IN CLIPS' NameTag taken out before it)
    }

    std::printf("[CLIPS: as you watched it]\n");
    {   // (the owner, 2026-12-01: a clip is what was on the replay screen: its cameras, its speed; paused stretches out)
        clip::Timeline tl;
        double wall = 0;
        float rt = 0;
        auto see = [&](float speed, float seconds, float camX) {
            for (int k = 0; k < (int)(seconds * 30); ++k) {
                wall += 1.0 / 30; rt += speed / 30.f;
                clip::Seen s; s.wall = wall; s.replayT = rt; s.eye.p = {camX, 1.f, 0};
                tl.add(s);
            }
        };
        see(1.f, 10.f, 0.f);    // 10 s played
        see(0.f, 5.f, 0.f);     // 5 s paused (left out)
        see(0.5f, 4.f, 2.f);    // 4 s in slow motion, another camera
        std::vector<clip::Seen> fr;
        const bool got = tl.frames(clip::kMaxSeconds, fr);
        const float watched = tl.watched();
        bool rising = got;
        for (size_t i = 1; i < fr.size(); ++i) rising &= fr[i].replayT >= fr[i - 1].replayT - 1e-4f;
        const bool slow = got && std::fabs(fr.back().replayT - fr[fr.size() - 31].replayT - 0.5f) < 0.05f && fr.back().eye.p.x == 2.f;
        std::printf("       watched %.1f s (paused 5 s left out): %d frames, the replay from %.2f to %.2f s\n", watched, (int)fr.size(),
                    got ? fr.front().replayT : 0.f, got ? fr.back().replayT : 0.f);
        CHECK(got && std::fabs(watched - 14.f) < 0.1f && std::abs((int)fr.size() - 14 * 30) <= 2 && rising && slow,
              "a clip is what was watched: 14 s played (the pause left out), 30 frames a second, the slow motion as slow, its camera");
        see(1.f, 40.f, 1.f);    // then 40 s more: the clip is the last 30
        tl.frames(clip::kMaxSeconds, fr);
        CHECK(std::abs((int)fr.size() - 30 * 30) <= 2 && std::fabs(fr.back().replayT - rt) < 0.05f && std::fabs(fr.front().replayT - (rt - 30.f)) < 0.1f,
              "a clip is the last 30 s watched at most");
        clip::Timeline little;
        clip::Seen s0;
        little.add(s0);
        CHECK(!little.frames(clip::kMaxSeconds, fr), "nothing watched yet: no clip");
    }
    {   // CLIP SOUND (the owner, 2026-12-02: "go ahead with the game's sounds in clips"): each event heard when the replay
        // passed it, playing on: at its moment between two frames, again when watched again, never across a jump back
        std::vector<clip::Seen> fr;
        for (int k = 0; k < 60; ++k) { clip::Seen s; s.replayT = k / 30.f; fr.push_back(s); }          // 2 s played
        for (int k = 0; k < 30; ++k) { clip::Seen s; s.replayT = 0.5f + k / 30.f; fr.push_back(s); }   // BACK: from 0.5 s
        for (int k = 0; k < 60; ++k) { clip::Seen s; s.replayT = 1.5f + k / 60.f; fr.push_back(s); }   // SLOW MOTION (half)
        const std::vector<float> times = {0.25f, 1.f, 2.f, 3.f};
        const std::vector<clip::Heard> hd = clip::heard(fr, times);
        auto heardAt = [&](size_t e, double t) {
            for (const clip::Heard& h : hd) if (h.event == e && std::fabs(h.at - t) < 0.002) return true;
            return false;
        };
        CHECK(hd.size() == 4 && heardAt(0, 0.25) && heardAt(1, 1.0) && heardAt(1, 2.5) && heardAt(2, 4.0),
              "CLIP SOUND: an event heard when the replay passed it, again when watched again, slow motion's at its slow moment; none across a jump back");
        // the sound mixed: each sound at its moment and on its side, a loop under it all, never louder than -1 dB
        clip::SoundPlan sp;
        sp.seconds = 2.0;
        clip::SoundData click, hum;
        click.samples.assign(480, 0.5f);   // (10 ms)
        hum.channels = 2;
        for (int i = 0; i < 4800; ++i) { hum.samples.push_back(0.02f); hum.samples.push_back(-0.02f); }   // (0.1 s, looped)
        sp.sounds = {click, hum};
        sp.hits.push_back({0, 1.0, 1.f, -0.8f, false});   // (at 1 s, on the left)
        sp.hits.push_back({1, 0.0, 1.f, 0.f, true});
        std::vector<int16_t> pcm;
        float peak = 0;
        clip::mixSound(sp, pcm, &peak);
        const bool sized = pcm.size() == 2u * 96000u;
        const int l1 = sized ? pcm[48240 * 2] : 0, r1 = sized ? pcm[48240 * 2 + 1] : 0, l0 = sized ? pcm[24000 * 2] : 0,
                  r0 = sized ? pcm[24000 * 2 + 1] : 0, lEnd = sized ? pcm[95000 * 2] : 0;
        std::printf("       at 1.005 s: %d / %d (the sound on the left); at 0.5 s %d / %d and at 1.98 s %d (the loop); peak %.2f\n", l1, r1, l0, r0,
                    lEnd, peak);
        CHECK(sized && l1 > 0.4f * 32767 && r1 > 0.1f * 32767 && r1 < 0.2f * 32767 && std::abs(l0 - 463) < 60 && std::abs(r0 + 463) < 60 &&
                  std::abs(lEnd - 463) < 60,
              "CLIP SOUND: a sound at its moment, louder on its side; the looped hum under it from start to end");
        sp.hits[0].gain = 4.f;   // (too loud: brought down to -1 dB, never clipped)
        clip::mixSound(sp, pcm, &peak);
        int most = 0;
        for (const int16_t v : pcm) most = std::max(most, std::abs((int)v));
        CHECK(peak > 1.f && most <= (int)(clip::kSoundPeak * 32767) + 1 && most > (int)(clip::kSoundPeak * 32767) - 200,
              "CLIP SOUND: a loud moment brought down to -1 dB (the whole sound with it), never clipped");
        sp.hits[0].gain = 0.f;   // (the hum alone, at a video's loudness: 17 dB up)
        sp.gain = clip::kSoundGain;
        clip::mixSound(sp, pcm, &peak);
        CHECK(pcm.size() == 2u * 96000u && std::abs(pcm[24000 * 2] - 463 * 7) < 300, "CLIP SOUND: the game's sounds made as loud as a video's (17 dB up)");
        clip::SoundPlan fp;   // a ball flying at the camera for the first second: heard, then gone
        fp.seconds = 2.0;
        fp.flight.assign(60 * clip::SoundPlan::kFlights, FlightParams{});
        for (int f = 0; f < 30; ++f) fp.flight[f * clip::SoundPlan::kFlights] = {0.8f, 0.f, 0.8f, 1.2f};
        clip::mixSound(fp, pcm, &peak);
        double early = 0, late = 0;
        for (size_t i = 0; i < pcm.size(); i += 2) {   // (its first second; and from 0.4 s after it: the game's glide out, gone)
            if (i < 2 * 48000) early += std::abs((double)pcm[i]);
            else if (i >= 2 * 67200) late += std::abs((double)pcm[i]);
        }
        std::printf("       a ball flying: %.0f in its second, %.0f from 0.4 s after (the left's samples summed; peak %.3f)\n", early, late, peak);
        CHECK(early > 50 * late && early > 48000.0 * 100, "CLIP SOUND: a ball's flight heard while it flies at the camera, not after");
    }
    std::printf("[REPLAYS: kept in memory]\n");
    {   // which matches are kept: REPLAYS on, a hosted room, playing in it, not TRAINING, every player a person
        Game h; h.setArena(tris); h.reset(true);
        h.pl[0].isBot = h.pl[1].isBot = false;
        const bool people = rec::keepable(true, true, true, false, h);
        const bool off = rec::keepable(false, true, true, false, h), practice = rec::keepable(true, false, true, false, h);
        const bool waiting = rec::keepable(true, true, false, false, h), training = rec::keepable(true, true, true, true, h);
        h.pl[1].isBot = true;
        const bool bot = rec::keepable(true, true, true, false, h);
        CHECK(people && !off && !practice && !waiting && !training && !bot,
              "kept only with REPLAYS on, playing in a hosted room (not waiting), out of TRAINING, every player a person");
        // RECORD MY BOT PLAY (SPEKKIOCT, 2026-12-01): a bot in the match, in a room or in practice; never TRAINING, never
        // with REPLAYS off, never waiting
        const bool botRoom = rec::keepable(true, true, true, false, h, true), botPractice = rec::keepable(true, false, true, false, h, true);
        const bool botTraining = rec::keepable(true, false, true, true, h, true), botOff = rec::keepable(false, false, true, false, h, true);
        const bool botWaiting = rec::keepable(true, true, false, false, h, true);
        CHECK(botRoom && botPractice && !botTraining && !botOff && !botWaiting,
              "RECORD MY BOT PLAY: a match with a bot kept too, in a room or practice; never TRAINING, REPLAYS off or waiting");
        RoomInfo none;
        const rec::RoomKeep pk = rec::roomKeep(true, false, 0, false, false, none, "ME", h, true);
        const rec::RoomKeep pn = rec::roomKeep(true, false, 0, false, false, none, "ME", h, false);
        CHECK(pk.on && pk.keep && pk.names[0] && !std::strcmp(pk.names[0], "ME") && pk.names[1] && !std::strcmp(pk.names[1], "BOT") &&
                  !pn.on && !pn.keep,
              "practice: kept with RECORD MY BOT PLAY (you and BOT by name), nothing without it");
        {   // a practice match kept with a bot in it says so (turning RECORD MY BOT PLAY off erases it)
            Game q; q.setArena(tris); q.tun.basicMatchTime = 20; q.tun.meetTime = 0; q.reset(true);
            rec::Keeper kk;
            PlayerInput qin[2] = {standing(q, 0), {}};
            for (int i = 0; i < 72 * 40 && !kk.keeping(); ++i) {
                PlayerInput tmp[2] = {qin[0], qin[1]};
                q.step(1.f / 72, tmp);
                const rec::RoomKeep r = rec::roomKeep(true, false, 0, false, false, none, "ME", q, true);
                kk.step(q, r.on, r.keep, 0, nullptr, r.names);
            }
            CHECK(kk.current() && kk.current()->withBots && !std::strcmp(kk.current()->name[1], "BOT"),
                  "a practice match being kept: a bot played in it, named BOT");
            // (the owner, 2026-12-01: "the replay shows the bot with a guitar but it didn't play with the guitar": its
            // guitar and rope kept with each frame, and which players were bots, never taken from the room later)
            q.pl[1].botProp = 0.5f;
            q.pl[1].botRope = 0.f;
            for (int i = 0; i < 72; ++i) {
                PlayerInput tmp[2] = {qin[0], qin[1]};
                q.step(1.f / 72, tmp);
                q.pl[1].botProp = 0.5f;   // (as if it held the guitar half in, that moment)
                const rec::RoomKeep r = rec::roomKeep(true, false, 0, false, false, none, "ME", q, true);
                kk.step(q, r.on, r.keep, 0, nullptr, r.names);
            }
            const rec::KeptMatch* km = kk.current();
            const bool propKept = km && !km->frames.empty() && std::abs((int)km->frames.back().pl[1].prop - 128) <= 1 &&
                                  km->frames.back().pl[1].rope == 0 && km->frames.front().pl[1].prop == 0;
            CHECK(propKept && km->bot[1] && !km->bot[0], "a bot's guitar kept with each frame (none before it had one); who was a bot kept");
        }
    }
    {   // a match kept from its start to its end; the next one's start erases it
        Game h; h.setArena(tris); h.tun.botLevel = 1; h.tun.basicMatchTime = 60; h.tun.meetTime = 0; h.reset(true);
        rec::Keeper k;
        const char* names[kMaxPlayers] = {"ALPHA", "BRAVO", nullptr, nullptr};
        int ends = 0;
        bool sawCurrent = false, overlap = false;
        rec::KeptMatch first;
        attackBot(h, 40, 72.f, 11u, nullptr, [&]() {
            for (const GameEvent& e : h.events) ends += e.type == EventType::MatchEnd;
            k.step(h, true, true, 0, nullptr, names);   // (the test's bot stands in for a person: keepable is checked above)
            sawCurrent |= k.current() != nullptr;
            overlap |= k.current() && k.last();   // (a match being kept while the one before still is)
            if (ends == 1 && first.frames.empty() && k.last()) first = *k.last();
        });
        const rec::KeptMatch* m = first.frames.empty() ? nullptr : &first;   // (the first match, as it was kept at its end)
        bool ordered = m != nullptr;
        for (size_t i = 1; m && i < m->frames.size(); ++i) ordered &= m->frames[i].t >= m->frames[i - 1].t;
        const float hz = m && m->seconds() > 0 ? m->frames.size() / m->seconds() : 0;
        std::printf("       %d match end(s); the kept one %s: %.1f s, %d frames (%.0f a second), %d events, %.1f MB\n", ends,
                    m && m->over ? "whole" : "cut", m ? m->seconds() : 0.f, m ? (int)m->frames.size() : 0, hz,
                    m ? (int)m->events.size() : 0, m ? m->frames.size() * sizeof(rec::KeptFrame) / 1e6 : 0.0);
        CHECK(sawCurrent && m && m->over && ordered && !std::strcmp(m->name[1], "BRAVO") && m->np == 2,
              "a match kept from its start to its end (both players, their names), its frames in order");
        CHECK(hz > kKeepHzLow && hz < rec::kKeepHz + 8.f, "about 45 frames a second kept (one with events always)");
        CHECK(ends >= 2 && !overlap && !first.frames.empty(),
              "the next match's start erases the one before (never two kept)");
        const PlayerInput in = m ? m->input(m->frames.size() / 2, 1) : PlayerInput{};
        CHECK(m && in.headTracked && length(in.head.p) > 1.f, "a player read back as drawn, at any frame");
        if (m) {   // MY REPLAYS: saved and read back, every part as it was
            const char* tmp = std::getenv("TEMP") ? std::getenv("TEMP") : std::getenv("TMPDIR") ? std::getenv("TMPDIR") : "/data/local/tmp";
            const std::string dir = std::string(tmp), file = dir + "/replay_20261201_120000.parp";
            rec::KeptMatch keep = *m;
            keep.look[1].suit = 7;
            {   // (BARE HANDS, 0.3.29: a bare left hand, the right on its controller)
                rec::KeptPlayer& kp = keep.frames[keep.frames.size() / 2].pl[1];
                kp.tracked[0] = kp.tracked[1] = kp.bare[0] = true;
                kp.bare[1] = false;
                kp.ctl = ctlkind::INDEX;
            }
            rec::SavedRoom room;
            room.experimental = false; room.players = 2; room.rules = {1, 0, -1, 60, 0, 3};
            const bool saved = rec::saveMatch(file, keep, 1764590400, room);
            rec::KeptMatch back;
            rec::SavedRoom rb;
            rec::SavedInfo info, head;
            const bool loaded = rec::loadMatch(file, back, rb, info) && rec::readInfo(file, head);
            const size_t mid = keep.frames.size() / 2;
            bool same = loaded && back.np == keep.np && back.frames.size() == keep.frames.size() && back.events.size() == keep.events.size() &&
                        !std::strcmp(back.name[1], keep.name[1]) && back.look[1].suit == 7 && rb.rules == room.rules &&
                        info.savedAt == 1764590400 && head.np == keep.np && std::fabs(head.seconds - keep.seconds()) < 1e-3f &&
                        back.arenaKind == keep.arenaKind && back.over == keep.over;
            if (same) {
                const rec::KeptFrame &a0 = keep.frames[mid], &b0 = back.frames[mid];
                same = a0.t == b0.t && length(a0.pl[1].head.p - b0.pl[1].head.p) == 0.f && a0.ball[0].state == b0.ball[0].state &&
                       length(a0.ball[0].pos - b0.ball[0].pos) == 0.f && a0.eventN == b0.eventN && a0.score[0] == b0.score[0];
            }
            std::FILE* tf = std::fopen((dir + "/replay_20261201_120000.parp").c_str(), "rb");
            long size = 0;
            if (tf) { std::fseek(tf, 0, SEEK_END); size = std::ftell(tf); std::fclose(tf); }
            std::printf("       saved: %.2f MB for %.1f s (%d players)\n", size / 1e6, keep.seconds(), keep.np);
            CHECK(saved && same, "MY REPLAYS: a match saved and read back as it was (its names, looks, rules, frames and events)");
            {
                const PlayerInput bi = loaded && mid < back.frames.size() ? back.input(mid, 1) : PlayerInput{};
                CHECK(bi.hand[0].tracked && bi.hand[0].bare && bi.hand[1].tracked && !bi.hand[1].bare,
                      "BARE HANDS: a bare hand saved and read back bare, the other on its controller (none drawn in the bare one)");
                CHECK(bi.hand[1].ctl == ctlkind::INDEX && bi.hand[0].ctl == 0, "EVERYONE'S OWN CONTROLLER: a replay keeps which controller it was");
            }
            {   // (a file from a test build of 0.3.28 with MY NAME IN CLIPS, taken out before it shipped: a CLPN section after
                // "END!", a byte a player. Read as any other, the names in it)
                const std::string cf = dir + "/replay_20261201_120003.parp";
                std::vector<char> bytes;
                if (std::FILE* rf = std::fopen(file.c_str(), "rb")) {
                    char buf[65536];
                    for (size_t got; (got = std::fread(buf, 1, sizeof buf, rf)) > 0;) bytes.insert(bytes.end(), buf, buf + got);
                    std::fclose(rf);
                }
                bool wrote = false;
                if (std::FILE* wf = bytes.size() > 4 ? std::fopen(cf.c_str(), "wb") : nullptr) {
                    std::fwrite(bytes.data(), 1, bytes.size(), wf);
                    std::fwrite("CLPN", 1, 4, wf);
                    for (int p = 0; p < keep.np; ++p) std::fputc(p == 1 ? 1 : 0, wf);
                    wrote = std::fclose(wf) == 0;
                }
                rec::KeptMatch cb;
                rec::SavedRoom cr;
                rec::SavedInfo ci;
                const bool read = wrote && rec::loadMatch(cf, cb, cr, ci) && cb.frames.size() == keep.frames.size() &&
                                  cb.events.size() == keep.events.size() && !std::strcmp(cb.name[1], keep.name[1]);
                CHECK(read, "MY REPLAYS: a file from a 0.3.28 test build (MY NAME IN CLIPS' CLPN after its end) read as any other");
                std::remove(cf.c_str());
            }
            // (up to 5 in all, the starred ones among them: the owner, 2026-12-01, "2")
            for (int i = 0; i < 7; ++i) {
                char nm[64];
                std::snprintf(nm, sizeof nm, "/replay_20261202_%06d%s.parp", i, i == 0 ? "_star" : "");
                rec::saveMatch(dir + nm, keep, 1764590400 + i, room);
            }
            rec::pruneSaved(dir, 5);
            int mine = 0, star = 0;
            bool newest = false;
            for (const std::string& n : rec::listSaved(dir))
                if (n.rfind("replay_20261202_", 0) == 0 || n.rfind("replay_20261201_120000", 0) == 0) {
                    ++mine; star += n.find("_star") != std::string::npos; newest |= n == "replay_20261202_000006.parp";
                }
            const bool room1 = rec::roomToSave(dir, 5);
            CHECK(mine == 5 && star == 1 && newest && room1, "MY REPLAYS: five in all, the starred one however old, the oldest others gone");
            for (const std::string& n : rec::listSaved(dir))   // (all five starred: no room for another)
                if (n.rfind("replay_20261202_", 0) == 0 && n.find("_star") == std::string::npos)
                    std::rename((dir + "/" + n).c_str(), (dir + "/" + n.substr(0, n.size() - 5) + "_star.parp").c_str());
            CHECK(!rec::roomToSave(dir, 5), "MY REPLAYS: five starred, none saved until one is unstarred or deleted");
            for (const std::string& n : rec::listSaved(dir))
                if (n.rfind("replay_20261202_", 0) == 0 || n.rfind("replay_20261201_120000", 0) == 0) std::remove((dir + "/" + n).c_str());
        }
        if (m && m->frames.size() > 2) {   // between two frames: blended (the replay's smooth motion), and at its ends each
            const size_t f = m->frames.size() / 2;
            const PlayerInput a0 = m->input(f, 1), a1 = m->input(f + 1, 1), h = m->inputAt(f, 0.5f, 1);
            const Vec3 mid = (a0.head.p + a1.head.p) * 0.5f;
            CHECK(length(h.head.p - mid) < 1e-4f && length(m->inputAt(f, 0.f, 1).head.p - a0.head.p) < 1e-6f &&
                      length(m->inputAt(f, 1.f, 1).head.p - a1.head.p) < 1e-4f &&
                      length(m->inputAt(m->frames.size() - 1, 0.5f, 1).head.p - m->input(m->frames.size() - 1, 1).head.p) < 1e-6f,
                  "a player between two frames: halfway at half (the last frame: as it is)");
        }
        {   // erased kForgetSeconds after its end, if nothing sooner
            rec::Keeper f;
            Game q; q.setArena(tris); q.tun.botLevel = 1; q.tun.basicMatchTime = 30; q.tun.meetTime = 0; q.reset(true);
            int over = 0;
            float endedAt = 0;
            attackBot(q, 400, 72.f, 3u, nullptr, [&]() {
                if (over) return;
                f.step(q, true, true, 0, nullptr, nullptr);
                for (const GameEvent& e : q.events) over += e.type == EventType::MatchEnd;
                endedAt = q.now;
            });
            const bool had = f.last() != nullptr;
            q.events.clear();
            q.now = endedAt + 20.f;   // (the attack ran on long after: 20 s after the end, as the queue's turn comes)
            f.step(q, true, false, -1, nullptr, nullptr);   // (out of the tank, waiting: the queue's turn)
            const bool waited = f.last() != nullptr;
            q.now = endedAt + rec::kForgetSeconds + 1.f;
            f.step(q, true, false, -1, nullptr, nullptr);
            CHECK(had && waited, "out of the tank after it (waiting for the queue's turn): the match just played stays, to watch");
            CHECK(!f.last(), "erased 5 minutes after the match ended");
        }
        k.step(h, false, false, 0, nullptr, names);
        CHECK(!k.last() && !k.current(), "REPLAYS turned off, or out of the room: what was kept goes at once");
    }
    {   // turned on mid-match: kept from the next match's start, never half a match
        Game h; h.setArena(tris); h.tun.botLevel = 1; h.tun.basicMatchTime = 60; h.tun.meetTime = 0; h.reset(true);
        rec::Keeper k;
        int steps = 0;
        bool halfKept = false;
        attackBot(h, 12, 72.f, 5u, nullptr, [&]() {
            const bool on = ++steps > 72 * 10;   // (on 10 s in)
            k.step(h, on, on, 0, nullptr, nullptr);
            if (on && k.current() && k.current()->frames.front().t > 1.f) halfKept = true;
        });
        CHECK(!halfKept, "turned on mid-match: nothing of that match kept (from the next one's start)");
    }
}


// ---- the bot's stances and its fist bump
static void stanceTests(const std::vector<CollisionTri>& tris) {
    {
        std::printf("[practice bot: stances]\n");
        bool reach = true, rig = true, held = true;
        const AvatarDesc look = avatar::preset(3);
        for (int st = 0; st < kBotStances; ++st) {
            Game g; g.setArena(tris); g.tun.botLevel = 3; g.reset(true);
            g.pl[1].botStance = st;
            PlayerInput in[2] = {standing(g, 0), {}};
            in[0].head.p.z += 3.f;   // (out of the way: nothing happens, the bot just stands)
            run(g, in, 2.f);
            const PlayerState& s = g.pl[1];
            for (int h = 0; h < 2; ++h) {
                if (length(g.botWrist(h, g.handPose(1, h)) - g.botShoulder(1, h)) > g.tun.botArm + 1e-3f) reach = false;
                if (length(s.botHandVel[h]) > 0.5f) held = false;
            }
            const avatar::Rig r = avatar::solveRig(s.in, look);
            const avatar::BodyBind& K = avatar::bodyBind(look.body);
            for (int k = 0; k < 2; ++k) {
                const float l1 = length(K.elbow[k] - K.shoulder[k]) * avatar::rigTuning().upperLen;
                const float l2 = length(K.wrist[k] - K.elbow[k]) * avatar::rigTuning().foreLen;
                if (length(r.upper[k].b - r.upper[k].a) > l1 * 1.002f || length(r.fore[k].b - r.fore[k].a) > l2 * 1.002f) rig = false;
            }
            std::printf("       %-8s hands at (%.2f %.2f %.2f) and (%.2f %.2f %.2f) from its head\n", botStanceName(st),
                        s.in.hand[0].grip.p.x - s.in.head.p.x, s.in.hand[0].grip.p.y - s.in.head.p.y, s.in.hand[0].grip.p.z - s.in.head.p.z,
                        s.in.hand[1].grip.p.x - s.in.head.p.x, s.in.hand[1].grip.p.y - s.in.head.p.y, s.in.hand[1].grip.p.z - s.in.head.p.z);
        }
        CHECK(reach && rig, "every stance is within the arm's reach, and the drawn arms never stretch");
        CHECK(held, "and it holds it (the hands settled)");
        int open = 0, picks = 0;
        for (int i = 0; i < 40; ++i) {   // beginners hold no guard
            Game g; g.setArena(tris); g.tun.botLevel = 0; g.rngSeed((i + 1) * 2654435761u); g.reset(true);
            PlayerInput in[2] = {standing(g, 0), {}};
            run(g, in, 0.1f);
            const int st = g.pl[1].botStance;
            open += st == STANCE_KITTEN || st == STANCE_RELAXED || st == STANCE_MONKEY;
            ++picks;
        }
        CHECK(open == picks, "ROOKIE only takes an open stance (no guard)");
        bool all[kBotStances] = {};
        for (int i = 0; i < 80; ++i) {
            Game g; g.setArena(tris); g.tun.botLevel = 4; g.rngSeed((i + 7) * 2246822519u); g.reset(true);
            PlayerInput in[2] = {standing(g, 0), {}};
            run(g, in, 0.1f);
            all[g.pl[1].botStance] = true;
        }
        bool every = true;
        for (bool b : all) every &= b;
        CHECK(every, "from PRO up, every stance comes up (picked at random each match)");
    }
    {
        std::printf("[practice bot: FIST BUMP FIRST]\n");
        Game g; g.setArena(tris); g.tun.botMeet = true; g.reset(true);
        g.pl[1].botStance = STANCE_KARATE;
        PlayerInput in[2] = {standing(g, 0), {}};
        run(g, in, 0.1f);
        CHECK(g.match == MatchState::Meet, "with FIST BUMP FIRST on, the bot meets you in the centre");
        // the person at their side of the centre line, the right fist held out to the middle, closed
        in[0].head.p = {-g.tun.meetSpot, 1.65f, 0};
        in[0].hand[1].grip = {kFaceP0, {-0.12f, 1.30f, 0.02f}};
        in[0].hand[1].trigger = 1;
        in[0].hand[0].grip.p = {-0.55f, 1.0f, -0.25f};
        std::vector<GameEvent> log;
        float bowed = 0;
        for (int i = 0; i < 72 * 4 && !hasEvent(log, EventType::FistBump); ++i) {
            PlayerInput tmp[2] = {in[0], in[1]};
            g.step(1.f / 72, tmp);
            log.insert(log.end(), g.events.begin(), g.events.end());
        }
        CHECK(hasEvent(log, EventType::FistBump), "it brings its fist to yours: a fist bump");
        CHECK(std::fabs(g.pl[1].in.head.p.x - g.tun.meetSpot) < 0.3f, "(it came to its side of the centre for it)");
        for (int i = 0; i < 36; ++i) {
            PlayerInput tmp[2] = {in[0], in[1]};
            g.step(1.f / 72, tmp);
            bowed = std::max(bowed, -g.pl[1].in.head.q.rotate({0, 0, -1}).y);
        }
        CHECK(bowed > 0.3f, "KARATE bows at the fist bump");
        run(g, in, 1.f);
        CHECK(g.match == MatchState::Countdown || g.match == MatchState::InProgress, "then the match starts");
        Game h; h.setArena(tris); h.reset(true);
        PlayerInput in2[2] = {standing(h, 0), {}};
        run(h, in2, 0.1f);
        CHECK(h.match == MatchState::Countdown, "with it off (as before), straight to the countdown");
    }
}

// TRAINING: every lesson can be passed. The throwing lessons by a perfect thrower (the coach's planner, from where a
// person stands), STRIKE ZONE and CATCH by a scripted player, the defense lessons by the coach-bot in your place; and
// the coach's demonstrations take their targets.
static void trainingTests(const std::vector<CollisionTri>& tris) {
    using namespace training;
    std::printf("[TRAINING: lessons]\n");
    const float dt = 1.f / 72;
    auto person = [&](const Game& g) { return standing(g, 0); };   // at your end, facing the far wall, hands down
    // play lesson i: `act` drives the player each step (it may serve the ball); until done or `limit` seconds
    auto play = [&](int i, float limit, const std::function<void(Game&, Trainer&, PlayerInput&)>& act, bool botPlayer = false) {
        Game g; g.setArena(tris); g.tun.botLevel = 2;
        Trainer tr;
        tr.begin(g, i, tris);
        PlayerInput in[kMaxPlayers];
        for (int k = 0; k < 72; ++k) { in[0] = person(g); tr.step(g, dt, in); }   // the card a moment
        tr.start(g);
        if (botPlayer) {   // the coach's own skills in your place: it holds its ball and meets the throws
            g.pl[0].isBot = true; g.pl[0].botLevel = kBotLevels - 1;
            g.pl[0].coach = PlayerState::Coach{}; g.pl[0].coach.on = true;
            g.pl[0].coach.stance = STANCE_KITTEN;
        }
        int cueN[32] = {0};
        for (float t = 0; t < limit && tr.phase != Phase::Done; t += dt) {
            in[0] = person(g);
            if (tr.phase == Phase::Play) act(g, tr, in[0]);
            tr.step(g, dt, in);
            for (const CueEvent& c : tr.cues) ++cueN[(int)c.cue];
        }
        if (botPlayer)
            std::printf("       (blocked %d, punched %d, dodged %d, hit %d, let through %d, body %d)\n", cueN[(int)Cue::Blocked],
                        cueN[(int)Cue::Punched], cueN[(int)Cue::Dodged], cueN[(int)Cue::Hit], cueN[(int)Cue::Dropped], cueN[(int)Cue::BodyHit]);
        return tr;
    };
    {   // CUSTOM TRAINING (0.3.22): a lesson with MY OPTIONS plays your room options; STANDARD the rules' own; out of
        // training, your rules as they were
        auto lessonRules = [&](bool mine, Tunables& during, Tunables& after) {
            Game g; g.setArena(tris);
            g.tun.aimAssist = 3; g.tun.shieldSize = 2; g.tun.maiden = true; g.tun.strikeZone = 2; g.tun.strikeSpeed = 1;
            g.tun.ballGrowth = 1; g.tun.wallsLively = true; g.tun.wallGrip = true; g.tun.bankAssist = 2;
            g.tun.foulShift = 2; g.tun.basicMatchTime = 300.f;   // (not the lessons': the foul line and the clock stay theirs)
            Trainer tr;
            tr.custom = mine;
            tr.begin(g, lessonById(21), tris);   // (BLOCKING 1: SHIELD)
            during = g.tun;
            tr.stop(g);
            after = g.tun;
        };
        Tunables d0, a0, d1, a1;
        lessonRules(false, d0, a0);
        lessonRules(true, d1, a1);
        // (the lessons' rules: LESSER's, as they were timed on, though LIVELY is the standard from 0.3.30, and NATURAL
        // THROWS, PUNCH returns and CURVE ASSIST part of it from 0.3.31: the Game starts on them here)
        const bool standard = d0.aimAssistNow() == 2 && d0.shieldSizeNow() == 0 && !d0.maidenNow() && d0.strikeZoneNow() == 1 &&
                              d0.strikeSpeedNow() == 0 && d0.ballGrowthNow() == 3 &&
                              !d0.wallsLivelyNow() && !d0.wallGripNow() && d0.bankAssistNow() == 0 && !d0.wallsClassicNow() &&
                              !d0.naturalThrowNow() && !d0.punchReturnsNow() && !d0.curveAssistNow() && !d0.aimOffWallsNow();
        const bool mine = d1.aimAssistNow() == 3 && d1.shieldSizeNow() == 2 && d1.maidenNow() && d1.strikeZoneNow() == 2 &&
                          d1.strikeSpeedNow() == 1 && d1.ballGrowthNow() == 1 && d1.wallsLivelyNow() && d1.wallGripNow() &&
                          d1.bankAssistNow() == 2;
        const bool lessonsOwn = d1.foulShiftNow() == 0 && d1.basicMatchTime == 0.f && d1.shields && d1.knuckleMode == 0;
        const bool back = a0.aimAssist == 3 && a1.aimAssist == 3 && a1.wallGrip && a1.foulShift == 2 && a1.basicMatchTime == 300.f;
        CHECK(standard && mine && lessonsOwn && back,
              "CUSTOM TRAINING: STANDARD plays the rules' options; MY OPTIONS your own (aim assist, shield size, MAIDEN, strike zone and "
              "speed, ball growth, BOUNCES); the lesson's shields, foul line and clock stay its own; afterwards your rules as they were");
    }
    const Vec3 hand{-6.6f, 1.35f, 0.1f};   // where a person's throw leaves
    int planned = 0, plannedOk = 0;
    for (int i = 0; i < (int)lessons().size(); ++i) {
        const Lesson& L = lessons()[i];
        if (L.kind != THROW) continue;
        {   // every target, by itself, can be had from where you stand (aim assist on, as you throw)
            Game g; g.setArena(tris);
            Trainer tr; tr.begin(g, i, tris);
            std::vector<Target> T = tr.targets;
            for (int k = 0; k < (int)T.size(); ++k) {
                for (int j = 0; j < (int)T.size(); ++j) T[j].live = j == k;
                const Shot s = planShot(g, 0, hand, L, T, k, 1.f + 0.7f * k, true);
                ++planned; plannedOk += s.ok;
                if (!s.ok) std::printf("       %s: target %d not reached\n", L.name, k);
            }
        }
        // a perfect thrower: the planned throw at the first target up, each time the ball is ready
        Trainer r = play(i, 120.f, [&](Game& gg, Trainer& t, PlayerInput&) {
            if (gg.pl[0].ball.state != BallState::Idle) return;
            int k = -1;
            for (int j = 0; j < (int)t.targets.size() && k < 0; ++j) if (t.targets[j].live && !t.targets[j].down) k = j;
            if (k < 0) return;
            const Shot s = planShot(gg, 0, hand, L, t.targets, k, t.clock, true);
            gg.serve(0, hand, s.dir, s.speed, s.spin, true);
        });
        std::printf("       %-16s %d / %d in %.1f s (%d throws)\n", L.name, r.successes, (int)r.targets.size(), r.clock, r.attempts);
        CHECK(r.phase == Phase::Done && r.result.passed && r.result.attempts == (int)L.targets.size(),
              (std::string(L.name) + ": a perfect thrower clears it, a throw a target").c_str());
    }
    CHECK(planned > 0 && plannedOk == planned, "every throwing lesson's targets can be reached (planned throws)");
    for (int i = 0; i < (int)lessons().size(); ++i) {   // a person's throws, by the hands (grab, swing back, sweep, let go) count
        const Lesson& L = lessons()[i];
        if (L.kind == DEFEND) continue;
        Thrower th;
        Trainer r = play(i, 150.f, [&](Game& g, Trainer& t, PlayerInput& in) { in = th.step(g, 0, L, t.targets, t.clock, dt); });
        std::printf("       by hand: %-16s %d / %d in %d tries, %.1f s\n", L.name, r.successes, L.goal(), r.attempts, r.clock);
        CHECK(r.phase == Phase::Done && r.result.passed, (std::string(L.name) + ": thrown by hand (the trigger let go mid-swing), it is passed").c_str());
    }
    {   // STRIKE ZONE: past the coach's body, through its ring
        const int i = lessonById(7);
        int n = 0;
        Trainer r = play(i, 120.f, [&](Game& g, Trainer&, PlayerInput&) {
            if (g.pl[0].ball.state != BallState::Idle) return;
            const Vec3 at = g.strikeZoneCenter(1) + Vec3{0, 0.02f, (n++ & 1) ? 0.45f : -0.45f};
            g.serve(0, hand, at - hand, 11.5f, {}, true);
        });
        std::printf("       %-16s %d strikes in %d throws, %.1f s\n", lessons()[i].name, r.successes, r.attempts, r.clock);
        CHECK(r.result.passed && r.result.attempts <= 6, "STRIKE ZONE: throws past the coach earn strikes; passed");
    }
    {   // CATCH: at the far wall, then a hand (trigger held) where the ball comes back
        const int i = lessonById(8);
        Trainer r = play(i, 120.f, [&](Game& g, Trainer&, PlayerInput& in) {
            Ball& b = g.pl[0].ball;
            if (b.state == BallState::Idle) g.serve(0, hand, Vec3{9.5f, 1.7f, 0.3f} - hand, 10.f, {}, true);
            if (b.state == BallState::Returning && length(b.pos - in.head.p) < 1.2f) {
                in.hand[1].trigger = 1;
                in.hand[1].grip.p = b.pos - in.hand[1].grip.q.rotate(g.tun.catcherOffset);
            }
        });
        std::printf("       %-16s %d / %d caught\n", lessons()[i].name, r.successes, r.attempts);
        CHECK(r.result.passed && r.successes == r.attempts, "CATCH: each ball back from the far wall is caught; passed");
    }
    for (int i = 0; i < (int)lessons().size(); ++i) {   // the defense lessons: the far end's bot skills in your place
        const Lesson& L = lessons()[i];
        if (L.kind != DEFEND) continue;
        Trainer r = play(i, 150.f, [&](Game&, Trainer&, PlayerInput&) {}, true);
        std::printf("       %-16s %d / %d (pass %d), %.1f s\n", L.name, r.successes, r.attempts, L.goal(), r.clock);
        if (L.guard == G_SENDBACK) CHECK(r.phase == Phase::Done && r.successes > 0, "SEND IT BACK: blocks take targets");
        else if (L.guard == G_SHIELD || L.guard == G_EITHER)   // (the bot keeps its ball in its right hand: the throws to its left it lets by)
            CHECK(r.phase == Phase::Done && r.attempts == L.budget && r.successes >= L.budget / 3,
                  (std::string(L.name) + ": the throws all come; a shield held where they come blocks them").c_str());
        else CHECK(r.phase == Phase::Done && r.result.passed && r.attempts == L.budget,
                   (std::string(L.name) + ": the coach throws them all; met well, it is passed").c_str());
    }
    {   // bests: a better run replaces them; the next lesson opens once one is passed; saved and read back
        Bests b;
        const int b0 = lessonById(21), d0 = lessonById(41);
        CHECK(b.unlocked(0) && !b.unlocked(1) && b.unlocked(b0) && !b.unlocked(b0 + 1) && b.unlocked(d0), "only each track's first lesson is open at first");
        Result r; r.lesson = 0; r.passed = false; r.successes = 3; r.attempts = 15; r.time = 30;
        CHECK(!b.add(r) && !b.unlocked(1), "a run not passed counts for nothing");
        r.passed = true; r.successes = 5; r.attempts = 9; r.time = 40;
        CHECK(b.add(r) && b.unlocked(1) && !b.unlocked(2), "passed: the next lesson opens");
        Result faster = r; faster.time = 25; faster.attempts = 12;
        CHECK(b.add(faster) && b.b[1].time == 25 && b.b[1].attempts == 9, "a faster run keeps the time; the accuracy stays the better one's");
        Bests c; c.load(b.save());
        CHECK(c.b[1].passed && c.b[1].time == 25 && c.b[1].successes == 5 && c.total() == 555, "bests saved and read back");
        c.load("1 1 -5 9 3\n300 1 1 1 1\n");
        CHECK(c.b[1].time == 25, "nonsense lines are ignored");
    }
}

// ---- FIREBALL BLITZ (owner, 2026-10-30): an octagon for up to four, fireballs hopping along the floor, health, the ring
// closing in, the last one standing
static Game octGame(const std::vector<CollisionTri>& tris, uint32_t bots, int health = 5, int balls = 1) {
    Game g; g.setArena(tris);
    g.tun.experimental = true; g.tun.expRoom = ROOM_BLITZ; g.tun.players = 4; g.tun.meetTime = 0;
    g.tun.health = health; g.tun.fireBalls = balls; g.tun.basicMatchTime = 0;
    g.useArena(ARENA_OCTAGON, tris);
    g.resetWithBots(bots);
    return g;
}
static void octagonTests(const std::vector<CollisionTri>& tris) {
    std::printf("[FIREBALL BLITZ]\n");
    {
        Game g = octGame(tris, 0);
        bool ring = true;
        for (int p = 0; p < 4; ++p) {
            ring &= std::fabs(length(g.tun.start[p]) - 6.f) < 1e-3f && dot(g.facing(p), normalize(Vec3{0, 0, 0} - g.tun.start[p])) > 0.999f;
            ring &= length(g.tun.start[p] - Vec3{-7.f, 0, 0}) > 0.5f || p != 0;
        }
        CHECK(ring && std::fabs(g.tun.start[0].x + 6.f) < 1e-3f && std::fabs(g.tun.start[2].z + 6.f) < 1e-3f && std::fabs(g.ringApothem - 7.5f) < 1e-3f,
              "four places evenly round a 6 m ring, each facing the centre, the walls 1.5 m behind");
        g.layoutRing(0x3);
        CHECK(std::fabs(g.tun.start[0].x + 3.5f) < 1e-3f && std::fabs(g.tun.start[1].x - 3.5f) < 1e-3f && std::fabs(g.ringApothem - 5.f) < 1e-3f,
              "two left: face to face 3.5 m from the centre, the walls closed in");
        g.layoutRing(0xB);
        bool three = true;
        for (int p : {0, 1, 3}) three &= std::fabs(length(g.tun.start[p]) - 4.8f) < 1e-3f;
        CHECK(three && std::fabs(dot(normalize(g.tun.start[0]), normalize(g.tun.start[1])) + 0.5f) < 1e-3f, "three: 4.8 m, a third of the way round each");
        Game c = octGame(tris, 0);
        c.useArena(ARENA_CLASSIC, tris);
        CHECK(length(c.tun.start[0] - Vec3{-7.f, 0, 0}) < 1e-4f && length(c.tun.spawner[1] - Vec3{6.48f, 0.02f, 0}) < 1e-4f,
              "leaving the octagon puts every place back where it always was");
    }
    {   // a fireball: down to the floor, back up to knee height each hop, its speed along the floor kept, gone at its 4th bounce
        Game g = octGame(tris, 0);
        PlayerInput in[4] = {standing(g, 0), {}, {}, {}};
        g.serve(0, g.tun.start[0] + Vec3{0.6f, 1.3f, 0.3f}, normalize(Vec3{1, 0, 0.35f}), 9.f, {}, false);
        CHECK(g.pl[0].ball.state != BallState::Flying && g.fireCount(0) == 1, "a throw becomes a fireball (the tee keeps no flying ball)");
        float apex = 0, lastY = 9, minFlat = 99, maxFlat = 0;
        int bounces = 0, fizzles = 0;
        bool rising = false;
        for (int i = 0; i < 72 * 4 && g.fireCount(0); ++i) {
            const Ball& f = g.fire[0][0];
            g.step(1.f / 72, in);
            for (const GameEvent& e : g.events) { bounces += e.type == EventType::Bounce; fizzles += e.type == EventType::Fizzle; }
            if (f.state != BallState::Flying) break;
            const float flat = length(Vec3{f.vel.x, 0, f.vel.z});
            minFlat = std::min(minFlat, flat); maxFlat = std::max(maxFlat, flat);
            if (bounces >= 1) { if (f.pos.y > lastY) rising = true; else if (rising) { apex = std::max(apex, lastY); rising = false; } }
            lastY = f.pos.y;
        }
        char msg[128];
        std::snprintf(msg, sizeof msg, "it hops to the waist (%.2f m) at the same speed along the floor (%.2f to %.2f m/s)", apex, minFlat, maxFlat);
        CHECK(apex > 0.9f && apex < 1.06f && maxFlat - minFlat < 0.05f, msg);
        CHECK(bounces == 3 && fizzles == 1 && g.fireCount(0) == 0, "three hops, and it fizzles out at the fourth bounce");
    }
    {   // a body: the legs count; your own fireball never hurts you
        Game g = octGame(tris, 0);
        const Vec3 head = g.pl[1].in.head.p;
        Ball b; b.scale = 1.f;
        b.pos = head + Vec3{-3.f, -1.25f, 0}; b.vel = {8.f, 0, 0}; b.speedLimit = 8.f;
        CHECK(g.fireHitTime(b, head, 0.3f) < 0.f, "a fireball at knee height doesn't count (waist up only)");
        b.pos = head + Vec3{-3.f, -0.6f, 0}; b.vel = {8.f, 2.f, 0};
        CHECK(g.fireHitTime(b, head, 1.f) >= 0.f, "one at the body does");
        Ball seat; seat.scale = 1.f;   // (across behind, at seat height: the butt counts)
        seat.pos = head + Vec3{0.2f, -1.03f, -2.f}; seat.vel = {0, 1.5f, 8.f}; seat.speedLimit = 8.f;   // (level as it passes behind)
        CHECK(g.fireHitTime(seat, head, 0.4f) >= 0.f, "one across your seat counts (the hips and butt are in)");
        PlayerInput in[4] = {standing(g, 0), standing(g, 1), standing(g, 2), standing(g, 3)};
        for (int i = 0; i < 72 * 5 && g.match != MatchState::InProgress; ++i) g.step(1.f / 72, in);
        in[0] = standing(g, 0);
        g.serve(0, g.pl[0].in.head.p + Vec3{0, 3.f, 0}, Vec3{0, -1, 0}, 6.f, {}, false);   // (straight down onto its own head)
        std::vector<GameEvent> log;
        run(g, in, 1.f, &log);
        CHECK(g.match == MatchState::InProgress && g.pl[0].health == 5 && !hasEvent(log, EventType::HitPlayer), "your own fireball never hurts you");
    }
    {   // the ways out (owner, 2026-11-02: "couldn't get away from fireballs"): a fist held low punches it away; a jump
        // lets it pass under; standing still, it hits
        auto shot = [&](int how) {   // 0 stand, 1 a fist low in its way, 2 a step to the side as it comes
            Game g = octGame(tris, 0);
            PlayerInput in[4] = {standing(g, 0), standing(g, 1), {}, {}};
            for (int i = 0; i < 72 * 5 && g.match != MatchState::InProgress; ++i) { in[0] = standing(g, 0); in[1] = standing(g, 1); g.step(1.f / 72, in); }
            in[1] = standing(g, 1);
            for (int i = 0; i < 72 * 3; ++i) { PlayerInput tmp[4] = {in[0], in[1], {}, {}}; g.step(1.f / 72, tmp); }   // (its usual height)
            const Vec3 head = g.pl[1].in.head.p;
            if (how == 1) {   // the right fist at the waist, a little in front, toward the thrower
                in[1].hand[1].grip.p = head + Vec3{-0.45f, -0.75f, 0};
                in[1].hand[1].grip.q = Quat::axisAngle({0, 1, 0}, deg2rad(90)) * Quat::axisAngle({1, 0, 0}, deg2rad(-60));
            }
            const Vec3 from = head + Vec3{-5.f, -0.5f, 0};
            Vec3 dir{1, 0, 0};
            for (float deg = -30; deg <= 20; deg += 2) {   // (the throw that meets the body)
                Ball b; b.scale = 1.f; b.pos = from;
                const Vec3 d{std::cos(deg2rad(deg)), std::sin(deg2rad(deg)), 0};
                b.vel = d * 8.f; b.speedLimit = 8.f * std::cos(deg2rad(deg));
                if (g.fireHitTime(b, head, 2.f) >= 0) { dir = d; break; }
            }
            g.serve(0, from, dir, 8.f, {}, false);
            std::vector<GameEvent> log;
            for (int i = 0; i < 72 * 2; ++i) {
                PlayerInput tmp[4] = {in[0], in[1], {}, {}};
                if (how == 2 && i / 72.f > 0.3f) {   // a step half a metre to the side as it comes
                    tmp[1].head.p.z += 0.5f;
                    for (HandInput& h : tmp[1].hand) h.grip.p.z += 0.5f;
                }
                g.step(1.f / 72, tmp);
                log.insert(log.end(), g.events.begin(), g.events.end());
            }
            return std::make_pair(hasEvent(log, EventType::HitPlayer, 1), hasEvent(log, EventType::KnuckleBlock, 1));
        };
        const auto stand = shot(0), punch = shot(1), step = shot(2);
        CHECK(stand.first, "standing still in its way: hit");
        CHECK(!punch.first && punch.second, "a knuckle guard held in its way punches it away");
        CHECK(!step.first, "a step to the side as it comes: it goes past");
    }
    {   // how many in the room: one ball, the tee waits; RAPID FIRE, up to three, the tee refilling at once
        for (int balls : {1, 4}) {
            Game g = octGame(tris, 0, 5, balls);
            PlayerInput in[4] = {standing(g, 0), {}, {}, {}};
            int most = 0, served = 0;
            float firstAt = -1, refill = -1;   // (the first throw, and how long until the tee had another)
            for (int i = 0; i < 72 * 6; ++i) {
                const Ball& t = g.pl[0].ball;
                if (t.state == BallState::Idle) {
                    if (served == 1 && refill < 0) refill = g.now - firstAt;
                    if (served == 0) firstAt = g.now;
                    g.serve(0, g.idlePoint(0), normalize(Vec3{1, 0.4f, (served % 3 - 1) * 0.3f}), 7.f, {}, false);
                    ++served;
                }
                g.step(1.f / 72, in);
                most = std::max(most, g.fireCount(0));
            }
            char msg[128];
            if (balls == 1) {
                std::snprintf(msg, sizeof msg, "ONE BALL: one in the room at a time; the tee waits until it fizzles (%.1f s)", refill);
                CHECK(most == 1 && refill > 1.f, msg);
            } else {
                std::snprintf(msg, sizeof msg, "RAPID FIRE: up to three in the room, the tee refilled in %.2f s (%d thrown in 6 s)", refill, served);
                CHECK(most == 3 && refill >= 0 && refill < 0.4f && served >= 5, msg);
            }
        }
    }
    {   // a match: you (standing still) and three bots; knockouts, the ring closing in, the last one standing
        Game g = octGame(tris, 0xE, 3);
        g.tun.botLevel = 3;
        PlayerInput in[4];
        int knockouts = 0, closes = 0, hits = 0;
        bool shrank = false, ended = false;
        for (int i = 0; i < 72 * 400 && !ended; ++i) {
            in[0] = standing(g, 0);
            g.step(1.f / 72, in);
            for (const GameEvent& e : g.events) {
                knockouts += e.type == EventType::Knockout; closes += e.type == EventType::RingClose; hits += e.type == EventType::HitPlayer;
                ended |= e.type == EventType::MatchEnd;
            }
            int alive = 0;
            for (int p = 0; p < 4; ++p) alive += g.alive(p);
            if (alive == 2 && g.ringCloseAt < 0 && g.match == MatchState::InProgress) {
                bool two = true;
                for (int p = 0; p < 4; ++p) if (g.alive(p)) two &= std::fabs(length(g.tun.start[p]) - 3.5f) < 1e-3f;
                shrank |= two && std::fabs(g.ringApothem - 5.f) < 1e-3f;
            }
        }
        char msg[128];
        std::snprintf(msg, sizeof msg, "a match plays out: %d hits, %d knocked out, the ring closed %d times, the last one standing wins (%s)",
                      hits, knockouts, closes, g.matchWinner >= 0 ? "player" : "none");
        CHECK(ended && knockouts == 3 && closes == 2 && g.matchWinner >= 0 && g.alive(g.matchWinner) && hits >= 9, msg);
        CHECK(shrank, "with two left, they stand 3.5 m out, the walls closed in");
        CHECK(g.pl[0].health == 0 && g.pl[0].ball.state == BallState::Dead, "you, standing still, are knocked out (and your tee stays empty)");
    }
    {   // the best bots' fireballs: straight, curved and off the walls (owner, 2026-11-02: "only straight balls")
        Game g = octGame(tris, 0xE, 100);
        g.tun.botLevel = kBotLevels - 1;
        g.tun.botIdle = false;   // (BOT IDLE MOTION off: these counts come from fixed seeds; with it each level measures the same: PA_BOT_MEASURE)
        PlayerInput in[4];
        int thrown = 0, curved = 0, banked = 0;
        for (int i = 0; i < 72 * 60; ++i) {
            in[0] = standing(g, 0);
            g.step(1.f / 72, in);
            for (const GameEvent& e : g.events) {
                if (e.type != EventType::Throw || e.player == 0) continue;
                for (const Ball& f : g.fire[e.player]) {
                    if (f.state != BallState::Flying || f.timer > 0.03f) continue;   // (the one just thrown)
                    ++thrown;
                    if (length(f.spin) > 3.f) ++curved;
                    else {   // aimed well off the line to everyone: off a wall
                        float bestDot = -2.f;
                        for (int q = 0; q < 4; ++q) {
                            if (q == e.player || !g.alive(q)) continue;
                            const Vec3 to = g.pl[q].in.head.p - f.pos;
                            bestDot = std::max(bestDot, dot(normalize(Vec3{to.x, 0, to.z}), normalize(Vec3{f.vel.x, 0, f.vel.z})));
                        }
                        banked += bestDot < 0.93f;
                    }
                }
            }
        }
        char msg[128];
        std::snprintf(msg, sizeof msg, "UNBEATABLE's fireballs: %d thrown, %d curved, %d off a wall, the rest straight", thrown, curved, banked);
        CHECK(thrown > 20 && curved * 10 >= thrown && banked * 8 >= thrown && (thrown - curved - banked) * 3 >= thrown, msg);
    }
    {   // a knockout: a ceasefire until the room has closed in (owner, 2026-11-02: no cheap shots while everyone moves)
        Game g = octGame(tris, 0, 1);
        PlayerInput in[4] = {standing(g, 0), standing(g, 1), standing(g, 2), standing(g, 3)};
        for (int i = 0; i < 72 * 5 && g.match != MatchState::InProgress; ++i) g.step(1.f / 72, in);
        auto at = [&](int from, int to) {   // a fireball from one at another, the throw that meets them
            const Vec3 head = g.pl[to].in.head.p, src = g.pl[from].in.head.p + Vec3{0, -0.5f, 0};
            Vec3 flat = normalize(Vec3{head.x - src.x, 0, head.z - src.z}), dir = flat;
            for (float deg = -30; deg <= 20; deg += 2) {
                Ball b; b.scale = 1.f; b.pos = src;
                const Vec3 d = flat * std::cos(deg2rad(deg)) + Vec3{0, std::sin(deg2rad(deg)), 0};
                b.vel = d * 9.f; b.speedLimit = 9.f * std::cos(deg2rad(deg));
                if (g.fireHitTime(b, head, 2.f) >= 0) { dir = d; break; }
            }
            g.parkBall(from);
            g.serve(from, src, dir, 9.f, {}, false);
        };
        at(1, 0);   // (player 0 knocked out)
        std::vector<GameEvent> log;
        for (int i = 0; i < 72 * 2 && g.alive(0); ++i) { g.step(1.f / 72, in); log.insert(log.end(), g.events.begin(), g.events.end()); }
        const bool closing = !g.alive(0) && g.ringCloseAt >= 0;
        at(2, 3);   // a shot during the warning
        log.clear();
        for (int i = 0; i < 72 * 1; ++i) { g.step(1.f / 72, in); log.insert(log.end(), g.events.begin(), g.events.end()); }
        CHECK(closing && g.alive(3) && !hasEvent(log, EventType::HitPlayer), "a knockout: nobody can be hit until the room has closed in");
    }
    {   // at time: the most health wins; a tie at the top goes to sudden death, one hit each
        Game g = octGame(tris, 0, 5);
        g.tun.basicMatchTime = 5.f;
        PlayerInput in[4] = {standing(g, 0), standing(g, 1), standing(g, 2), standing(g, 3)};
        for (int i = 0; i < 72 * 5 && g.match != MatchState::InProgress; ++i) g.step(1.f / 72, in);
        g.pl[2].health = 2; g.pl[3].health = 4;
        std::vector<GameEvent> log;
        run(g, in, 6.f, &log);
        CHECK(g.overtime && g.alive(0) && g.alive(1) && !g.alive(2) && !g.alive(3) && g.pl[0].health == 1 && g.pl[1].health == 1 &&
              hasEvent(log, EventType::Overtime), "at time the most health stays in; tied at the top: sudden death, one hit each");
    }
    {   // FIREBALL BLITZ in teams (0.3.24; the owner, 2026-11-20: "I wanted to select 3 against 1 where I was the 1"): no
        // friendly fire, THE ONE three times the HEALTH, a team wins when the other is all out; with an older player in
        // the room, everyone for themselves
        auto teamGame = [&](int mode, int version) {
            Game g = octGame(tris, 0, 5);
            g.tun.teamMode = mode; g.tun.theOne = 2; g.tun.matchVersion = version;
            PlayerInput in[4] = {standing(g, 0), standing(g, 1), standing(g, 2), standing(g, 3)};
            for (int i = 0; i < 72 * 5 && g.match != MatchState::InProgress; ++i) g.step(1.f / 72, in);
            return g;
        };
        auto shoot = [&](Game& g, int from, int to) {   // a fireball from one at another, the throw that meets them; hit?
            const Vec3 head = g.pl[to].in.head.p, src = g.pl[from].in.head.p + Vec3{0, -0.5f, 0};
            Vec3 flat = normalize(Vec3{head.x - src.x, 0, head.z - src.z}), dir = flat;
            for (float deg = -30; deg <= 20; deg += 2) {
                Ball b; b.scale = 1.f; b.pos = src;
                const Vec3 d = flat * std::cos(deg2rad(deg)) + Vec3{0, std::sin(deg2rad(deg)), 0};
                b.vel = d * 9.f; b.speedLimit = 9.f * std::cos(deg2rad(deg));
                if (g.fireHitTime(b, head, 2.f) >= 0) { dir = d; break; }
            }
            g.parkBall(from);
            g.serve(from, src, dir, 9.f, {}, false);
            PlayerInput in[4] = {standing(g, 0), standing(g, 1), standing(g, 2), standing(g, 3)};
            std::vector<GameEvent> log;
            run(g, in, 2.f, &log);
            return hasEvent(log, EventType::HitPlayer, to);
        };
        {
            Game g = teamGame(TEAMS_2V2, Tunables::kVerAll);
            const bool mates = g.teamsNow() == TEAMS_2V2 && g.team(0) == g.team(1) && g.team(2) == g.team(3) && g.team(0) != g.team(2);
            const bool through = !shoot(g, 0, 1) && g.pl[1].health == 5;
            const bool rival = shoot(g, 0, 2) && g.pl[2].health == 4;
            CHECK(mates && through && rival, "FIREBALL BLITZ 2 v 2: partners across the ring; a teammate's fireball passes, a rival's hits");
        }
        {
            Game g = teamGame(TEAMS_3V1, Tunables::kVerAll);
            CHECK(g.pl[2].health == 15 && g.maxHealth(2) == 15 && g.pl[0].health == 5 && g.pl[1].health == 5 && g.pl[3].health == 5,
                  "FIREBALL BLITZ 3 v 1: THE ONE starts with three times the HEALTH (15), the three with 5");
        }
        {
            Game g = teamGame(TEAMS_2V2, Tunables::kVerAll);
            PlayerInput in[4] = {standing(g, 0), standing(g, 1), standing(g, 2), standing(g, 3)};
            g.pl[1].health = 0; g.pl[3].health = 0;   // (one out on each team)
            run(g, in, 0.5f);
            const bool goesOn = g.match == MatchState::InProgress;
            g.pl[2].health = 0;   // (and the other of that team: it is all out)
            std::vector<GameEvent> log;
            run(g, in, 0.5f, &log);
            CHECK(goesOn && g.match == MatchState::MatchSummary && g.matchWinner == g.team(0) && hasEvent(log, EventType::MatchEnd),
                  "FIREBALL BLITZ in teams: one out on each team, it goes on; a team all out, the other team wins");
        }
        {
            Game g = teamGame(TEAMS_2V2, Tunables::kVerAll);
            g.tun.basicMatchTime = 5.f; g.roundClock = 0.5f;
            g.pl[0].health = 5; g.pl[1].health = 1; g.pl[2].health = 3; g.pl[3].health = 4;   // (6 against 7)
            PlayerInput in[4] = {standing(g, 0), standing(g, 1), standing(g, 2), standing(g, 3)};
            run(g, in, 1.5f);
            CHECK(!g.alive(0) && !g.alive(1) && g.alive(2) && g.alive(3) && g.match == MatchState::MatchSummary && g.matchWinner == g.team(2),
                  "FIREBALL BLITZ in teams, at time: the team with the most health left between them wins");
        }
        {
            Game g = teamGame(TEAMS_3V1, Tunables::kVerBlitzTeams - 1);
            const bool ffa = g.teamsNow() == TEAMS_FFA && g.team(1) == 1 && g.pl[2].health == 5;
            CHECK(ffa && shoot(g, 0, 1), "FIREBALL BLITZ with a player before 0.3.24: everyone for themselves (THE ONE as everyone)");
        }
        {
            Game g = octGame(tris, 0, 5);   // (FOUR CORNERS' teams as before: the same setting, its own room)
            Game c; c.tun.experimental = true; c.tun.expRoom = ROOM_CORNERS; c.tun.players = 4; c.tun.teamMode = TEAMS_3V1;
            c.tun.matchVersion = Tunables::kVerBlitzTeams - 1;
            c.resetWithBots(0);
            CHECK(g.teamsNow() == TEAMS_FFA && c.teamsNow() == TEAMS_3V1 && c.team(c.tun.theOne) == 1,
                  "FIREBALL BLITZ is everyone for themselves unless TEAMS says otherwise; FOUR CORNERS' 3 v 1 as before");
        }
        {   // (review 2026-11-21) a team nobody plays in: everyone for themselves, and the match goes on (it had ended the
            // moment it began, all who played being on one team)
            auto start = [&](int mode, int one, int here) {   // here: the corners with a player (bits)
                Game g = octGame(tris, 0, 5);
                g.tun.teamMode = mode; g.tun.theOne = one; g.tun.matchVersion = Tunables::kVerAll;
                PlayerInput in[4];
                for (int p = 0; p < 4; ++p) if ((here >> p) & 1) in[p] = standing(g, p);
                for (int i = 0; i < 72 * 8 && g.match != MatchState::InProgress; ++i) g.step(1.f / 72, in);
                run(g, in, 1.f);
                return g;
            };
            const Game two = start(TEAMS_2V2, 0, 0x3);    // (corners 0 and 1: both on one team)
            const Game empty = start(TEAMS_3V1, 3, 0x7);  // (THE ONE's corner empty)
            const Game three = start(TEAMS_3V1, 0, 0x7);  // (THE ONE and two of the three)
            const bool waiting = octGame(tris, 0, 5).teamsNow() == TEAMS_FFA;   // (TEAMS off: as before)
            Game w = octGame(tris, 0, 5); w.tun.teamMode = TEAMS_2V2;           // (before the countdown: everyone counts)
            CHECK(two.match == MatchState::InProgress && two.teamsNow() == TEAMS_FFA && !two.friendly(0, 1) &&
                  empty.match == MatchState::InProgress && empty.teamsNow() == TEAMS_FFA && empty.pl[0].health == 5 &&
                  three.match == MatchState::InProgress && three.teamsNow() == TEAMS_3V1 && three.pl[0].health == 15 &&
                  waiting && w.teamsNow() == TEAMS_2V2,
                  "FIREBALL BLITZ in teams with a team nobody plays in: everyone for themselves, and the match goes on");
        }
    }
    {   // the bots dodge, by their level: fireballs at a bot that is standing its ground
        int hit[2] = {0, 0};
        for (int k = 0; k < 2; ++k) {
            Game g = octGame(tris, 0x2, 100);
            g.tun.botLevel = k ? kBotLevels - 1 : 0;
            g.layoutRing(0x3);
            PlayerInput in[4] = {standing(g, 0), {}, {}, {}};
            for (int i = 0; i < 72 * 5 && g.match != MatchState::InProgress; ++i) { in[0] = standing(g, 0); g.step(1.f / 72, in); }
            for (int shot = 0; shot < 20; ++shot) {
                in[0] = standing(g, 0);
                // aimed at the bot as it stands: the pitch that reaches it
                const Vec3 from = g.tun.start[0] + Vec3{0.5f, 1.3f, 0};
                Vec3 flat = normalize(Vec3{g.pl[1].in.head.p.x - from.x, 0, g.pl[1].in.head.p.z - from.z});
                Vec3 best = flat;
                for (float deg = -30; deg <= 10; deg += 2) {
                    Ball b; b.scale = 1.f; b.pos = from;
                    const Vec3 d = flat * std::cos(deg2rad(deg)) + Vec3{0, std::sin(deg2rad(deg)), 0};
                    b.vel = d * 11.f; b.speedLimit = std::max(5.f, 11.f * std::cos(deg2rad(deg)));
                    if (g.fireHitTime(b, g.pl[1].in.head.p, 2.f) >= 0) { best = d; break; }
                }
                if (g.pl[0].ball.state != BallState::Dead) g.parkBall(0);
                g.serve(0, from, best, 11.f, {}, false);
                for (int i = 0; i < 72 * 2; ++i) {
                    in[0] = standing(g, 0);
                    g.step(1.f / 72, in);
                    for (const GameEvent& e : g.events) hit[k] += e.type == EventType::HitPlayer && e.player == 1;
                }
            }
        }
        char msg[96];
        std::snprintf(msg, sizeof msg, "the bots dodge by their level: 20 fireballs, ROOKIE hit %d times, UNBEATABLE %d", hit[0], hit[1]);
        CHECK(hit[1] <= 4 && hit[0] >= hit[1] + 6, msg);
    }
}

// UNITS (0.3.29): what the game shows, in metric or US standard units
static void testUnits() {
    std::printf("[units]\n");
    using namespace units;
    CHECK(speed(24.72, false) == "89 KM/H" && speed(24.72, true) == "55 MPH", "a speed: 89 KM/H is 55 MPH");
    CHECK(speed(11.0, true) == "25 MPH" && speedValue(26.82, true) == 60, "11 m/s is 25 MPH, 26.82 m/s 60");
    CHECK(distance(64, false) == "64 M" && distance(64, true) == "210 FT", "a distance: 64 M is 210 FT");
    CHECK(distance(2.5, false) == "2.5 M" && distance(2.5, true) == "8.2 FT", "a short one with a decimal: 2.5 M, 8.2 FT");
    CHECK(distance(1500, false) == "1.5 KM" && distance(1500, true) == "4921 FT", "a long one: 1.5 KM, 4921 FT");
    CHECK(distance(1600, true) == "5249 FT" && distance(1610, true) == "1.0 MI", "feet up to a mile, then miles");
    CHECK(distance(25000, false) == "25 KM" && distance(25000, true) == "16 MI", "past ten: whole kilometres and miles");
    {
        const Scale s = distanceScale(3000, true);
        CHECK(std::string(s.name) == "MI" && number(1200 * s.perMetre) == "0.7", "a total's parts in its unit (1200 M of 3 KM: 0.7 MI)");
    }
    CHECK(height(1.73, false) == "1.73 M" && height(1.73, true) == "5 FT 8 IN", "a height: 1.73 M is 5 FT 8 IN");
    CHECK(height(1.83, true) == "6 FT" && height(1.80, true) == "5 FT 11 IN", "6 FT on the foot; 1.80 M is 5 FT 11 IN");
    CHECK(shortLength(0.46, false) == "46 CM" && shortLength(0.46, true) == "18 IN", "a short length: 46 CM is 18 IN");
    CHECK(shortLength(0.12, true) == "5 IN" && shortLength(0.25, true) == "10 IN" && shortLength(0.40, true) == "16 IN",
          "THE GUTTER: 12, 25, 40 CM are 5, 10, 16 IN");
    CHECK(signedCm(0, false) == "0 CM" && signedCm(2, false) == "+2 CM" && signedCm(-3, false) == "-3 CM", "HAND POSITION in CM");
    CHECK(signedCm(0, true) == "0 IN" && signedCm(2, true) == "+0.8 IN" && signedCm(-3, true) == "-1.2 IN", "... and in inches");
    const std::string power = "THESE BREAK ONLY FOR A FAST BALL: 11 METRES A SECOND.";
    CHECK(text(power, false) == power, "a coach's line in metres a second, metric: as it is");
    CHECK(text(power, true) == "THESE BREAK ONLY FOR A FAST BALL: 25 MILES AN HOUR.", "... standard: 25 MILES AN HOUR");
    CHECK(text("SWING FROM THE SHOULDER AND FOLLOW THROUGH.", true) == "SWING FROM THE SHOULDER AND FOLLOW THROUGH.",
          "a line with no speed: as it is");
}

// SEND MY SETTINGS (0.3.30): the offer's body (send_settings.h) written and read back, what isn't read, the list of who
// takes them in the host's HEIRS, and the limits on offers coming in
static void testSendSettings() {
    std::printf("[send my settings]\n");
    using namespace sendset;
    std::vector<int> f;
    for (int i = 0; i < 27; ++i) f.push_back(i * 3 - 5);   // (27: this game's MY SAVES slot; some below zero)
    f[3] = 3600;                                           // (the longest match settings.cfg keeps)
    Offer o; o.to = 0xA1B2C3D4u; o.from = 0x01020304u; o.room = 2; o.fields = f;
    const std::vector<uint8_t> b = write(o);
    CHECK(b.size() == 11 + 2 * 27, "a slot of 27 numbers is 65 bytes");
    Offer r;
    CHECK(read(b.data(), b.size(), r) && r.to == o.to && r.from == o.from && r.room == 2 && r.fields == f,
          "read back: whom, from whom, the room and every number (negative ones too)");
    {   // an older slot (0.3.26's 23) reads; fewer is not a slot
        Offer s = o; s.fields.resize(23);
        const std::vector<uint8_t> w = write(s);
        Offer x;
        CHECK(read(w.data(), w.size(), x) && x.fields.size() == 23, "an older slot of 23 numbers reads");
        s.fields.resize(22);
        const std::vector<uint8_t> w2 = write(s);
        CHECK(!read(w2.data(), w2.size(), x), "22 numbers: not a slot, not read");
    }
    {
        Offer x;
        CHECK(!read(b.data(), b.size() - 1, x), "cut short by a byte: not read");
        CHECK(!read(b.data(), 10, x) && !read(nullptr, 0, x), "shorter than its head: not read");
        std::vector<uint8_t> w = b;
        w[0] = 2;
        CHECK(!read(w.data(), w.size(), x), "another kind of message (a later game's): not read");
        w = b; w[9] = 4;
        CHECK(!read(w.data(), w.size(), x), "a room past FIREBALL BLITZ: not read");
        w = b; w[10] = (uint8_t)(kMaxFields + 1);
        w.resize(11 + 2 * (kMaxFields + 1), 0);
        CHECK(!read(w.data(), w.size(), x), "more numbers than any slot has: not read");
        w = b; w.resize(b.size() + 20, 7);
        CHECK(read(w.data(), w.size(), x) && x.fields == f, "a later game's extra bytes after the numbers: the numbers read");
        w = b; w.resize(kMaxBody + 1, 7);
        CHECK(!read(w.data(), w.size(), x), "longer than 128 bytes: not read");
        x.room = 3; x.fields = {9};
        CHECK(!read(b.data(), b.size() - 1, x) && x.room == 3 && x.fields.size() == 1, "an offer not read leaves the last one as it was");
    }
    {   // the numbers go as 16 bits: a number past them arrives as the most there is (the receiver clamps it further)
        Offer s = o; s.fields[3] = 100000; s.fields[4] = -100000;
        const std::vector<uint8_t> w = write(s);
        Offer x;
        CHECK(read(w.data(), w.size(), x) && x.fields[3] == 32767 && x.fields[4] == -32768, "a number past 16 bits: the most, either way");
    }
    {   // HEIRS' last part: who takes them; an older host's HEIRS ends before it
        std::vector<uint8_t> w;
        writeTakers(w, {0x11u, 0x22u, 0x33u});
        CHECK(w.size() == 13, "three who take them: 13 bytes");
        std::vector<uint32_t> ids = {7};
        const uint8_t* p = w.data();
        CHECK(readTakers(p, w.data() + w.size(), ids) && ids == std::vector<uint32_t>({0x11u, 0x22u, 0x33u}) && p == w.data() + w.size(),
              "read back, in order");
        p = w.data();
        CHECK(readTakers(p, p, ids) && ids.empty(), "nothing there (an older host): nobody");
        ids = {7};
        p = w.data();
        CHECK(!readTakers(p, w.data() + w.size() - 1, ids) && ids.size() == 1 && ids[0] == 7, "cut short: not read, the list as it was");
        std::vector<uint32_t> many;
        for (uint32_t i = 1; i <= 40; ++i) many.push_back(i);
        w.clear();
        writeTakers(w, many);
        p = w.data();
        CHECK(readTakers(p, w.data() + w.size(), ids) && ids.size() == kMaxTakers, "at most 16 listed");
    }
    {   // the limits: one every 3 s from anyone, one every 10 s from the same person
        Gate g;
        CHECK(g.pass(1, 100.0), "the first offer is taken");
        CHECK(!g.pass(2, 101.0), "another person's a second later: not taken");
        CHECK(g.pass(2, 103.5), "... 3.5 s after the first: taken");
        CHECK(!g.pass(1, 107.0), "the first person again 7 s on: not taken");
        CHECK(g.pass(1, 110.5), "... 10.5 s on: taken");
        CHECK(!g.pass(1, 113.0) && g.pass(3, 113.6), "a refused one doesn't start the wait over");
        for (uint32_t i = 10; i < 40; ++i) g.pass(i, 200.0 + 4.0 * i);
        CHECK(g.last.size() <= 16, "it remembers the latest 16 people at most");
    }
    CHECK(kJoinTakes == 1, "JOIN's byte: 1, takes them");
}

// EFFORT's body map (0.3.29): one smooth figure, front and back, the right parts on the right sides
static void testBodyMap() {
    std::printf("[body map]\n");
    using namespace bodymap;
    const auto t0 = std::chrono::steady_clock::now();
    const std::vector<Texel> t = build();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    CHECK(t.size() == (size_t)kW * kH, "front and back, one texture's pixels");
    CHECK(!t[0].alpha && !t[kW - 1].alpha && !t[t.size() - 1].alpha, "the corners clear");
    int asym = 0, count[2][kColours] = {}, visor[2] = {}, top = kH, bottom = -1;
    double sumX[2][2] = {}, nArm[2][2] = {};
    for (int j = 0; j < kH; ++j)
        for (int i = 0; i < kW; ++i) {
            const Texel& x = t[(size_t)j * kW + i];
            const int view = i / kCellW, ci = i % kCellW;
            const Texel& m = t[(size_t)j * kW + view * kCellW + (kCellW - 1 - ci)];
            if (std::abs((int)x.alpha - (int)m.alpha) > 2) ++asym;
            if (x.body < 128) continue;
            ++count[view][x.region];
            if (x.visor > 128) ++visor[view];
            for (int arm = 0; arm < 2; ++arm)
                if (x.region == (arm ? effort::ARM_R : effort::ARM_L)) { sumX[view][arm] += ci; nArm[view][arm] += 1; }
            if (view == 0) { top = std::min(top, j); bottom = std::max(bottom, j); }
        }
    CHECK(asym == 0, "each view's outline the same either side");
    bool all = true;
    for (int r = 0; r < effort::kRegions; ++r) all = all && (count[0][r] + count[1][r]) > 0;
    CHECK(all, "every part the effort counts is on the figure");
    CHECK(count[0][effort::CHEST] && count[0][effort::CORE] && !count[0][effort::BACK], "from the front: the chest and the core, no back");
    CHECK(count[1][effort::BACK] && !count[1][effort::CHEST] && !count[1][effort::CORE], "from behind: the back, no chest or core");
    CHECK(visor[0] > 0 && visor[1] == 0, "the visor from the front only");
    const double mid = (kCellW - 1) * 0.5;
    CHECK(sumX[0][1] / nArm[0][1] < mid && sumX[0][0] / nArm[0][0] > mid, "from the front, the right arm on the viewer's left");
    CHECK(sumX[1][1] / nArm[1][1] > mid && sumX[1][0] / nArm[1][0] < mid, "from behind, on the right");
    const float pix = (kY1 - kY0) / kH, yTop = kY1 - top * pix, yBottom = kY1 - (bottom + 1) * pix;
    char msg[96];
    std::snprintf(msg, sizeof msg, "the figure stands 1 tall from its feet (%.3f to %.3f)", yBottom, yTop);
    CHECK(yTop > 0.98f && yTop < 1.01f && yBottom > -0.01f && yBottom < 0.02f, msg);
    {   // coloured: a part's own colour where it's all body, unshaded; clear outside
        float col[effort::kRegions][3];
        for (int r = 0; r < effort::kRegions; ++r) { col[r][0] = 0.1f * r; col[r][1] = 0.5f; col[r][2] = 1.f - 0.1f * r; }
        const std::vector<Texel> one = {Texel{effort::LEGS, 255, 0, 255, 255}, Texel{effort::CORE, 255, 0, 0, 0}};
        std::vector<uint8_t> px;
        paint(one, col, px);
        CHECK(px.size() == 8 && px[0] == 153 && px[1] == 128 && px[2] == 102 && px[3] == 255 && px[7] == 0,
              "painted: each part its colour, the outside clear");
    }
    std::printf("  (the body map: %.0f ms)\n", ms);
}

// EFFORT (0.3.29): the effort estimate from a made-up player's tracking, at 90 Hz
static void testEffort() {
    std::printf("[effort]\n");
    using effort::Tracker;
    const float dt = 1.f / 90.f;
    uint32_t seed = 12345;
    auto rnd = [&]() {   // -1..1
        seed = seed * 1664525u + 1013904223u;
        return (float)((seed >> 8) & 0xFFFF) / 65535.f * 2.f - 1.f;
    };
    struct Body { Vec3 neck; Quat q; Vec3 hand[2]; };   // (the eyes: 8 cm above the neck and 8 cm ahead)
    auto standing = [](float eye) {
        Body b;
        b.neck = {0, eye - 0.08f, 0};
        b.hand[0] = {-0.25f, eye - 0.77f, 0};
        b.hand[1] = {0.25f, eye - 0.77f, 0};
        return b;
    };
    auto frame = [&](const Body& b, float jitHead, float jitHand, bool ctrl, bool threat) {
        effort::Frame f;
        f.head.q = b.q;
        f.head.p = b.neck + b.q.rotate(Vec3{0, 0.08f, -0.08f}) + Vec3{rnd(), rnd(), rnd()} * jitHead;
        f.headOk = true;
        for (int h = 0; h < 2; ++h) {
            f.hand[h].p = b.hand[h] + Vec3{rnd(), rnd(), rnd()} * jitHand;
            f.handOk[h] = true;
        }
        f.controller[0] = f.controller[1] = ctrl;
        f.threat = threat;
        return f;
    };
    auto run = [&](Tracker& t, float secs, const std::function<Body(float)>& at, float jitHead = 0, float jitHand = 0,
                   bool ctrl = true, const std::function<bool(float)>& threat = nullptr) {
        const int n = (int)std::lround(secs / dt);
        for (int i = 0; i < n; ++i) {
            const float s = (float)i * dt;
            t.step(frame(at(s), jitHead, jitHand, ctrl, threat && threat(s)), dt);
        }
    };
    auto still = [&](float) { return standing(1.62f); };
    char msg[200];

    // standing still: the height, the body, 1.3 METs and nothing else
    Tracker st;
    st.setDay(20261205);
    st.beginMatch();
    run(st, 60.f, still);
    const float M = st.massKg();
    const double rest60 = 1.3 * M / 60.0;
    std::snprintf(msg, sizeof msg, "effort: standing, the eyes read at %.3f m: a body of %.1f kg; a minute %.3f kcal (1.3 METs: %.3f)",
                  st.eyeHeight, M, st.last.kcal, rest60);
    CHECK(std::fabs(st.eyeHeight - 1.62f) < 0.011f && M > 66 && M < 72 && std::fabs(st.last.kcal - rest60) < 0.03 * rest60, msg);
    CHECK(st.last.ducks == 0 && st.last.dodges == 0 && st.last.throws == 0 && st.last.moved < 0.01 &&
              st.last.armPath[0] + st.last.armPath[1] < 0.01, "effort: standing still: no ducks, dodges, steps or swings");
    float heat[effort::kRegions];
    st.last.heat(heat);
    bool cold = true;
    for (float x : heat) cold = cold && x == 0.f;
    CHECK(cold, "effort: standing still: nothing on the body map");

    // jitter never counts: the headset's and controllers' (1.5 mm), hands' (4 mm)
    Tracker jc, jh;
    jc.beginMatch();
    jh.beginMatch();
    run(jc, 60.f, still, 0.0015f, 0.0015f, true);
    run(jh, 60.f, still, 0.0015f, 0.004f, false);
    std::snprintf(msg, sizeof msg, "effort: jitter: controllers %+.1f%%, hands %+.1f%% over standing; swings %.2f m, steps %.2f m",
                  100.0 * (jc.last.kcal / st.last.kcal - 1), 100.0 * (jh.last.kcal / st.last.kcal - 1),
                  jh.last.armPath[0] + jh.last.armPath[1], jh.last.moved);
    CHECK(jc.last.kcal < st.last.kcal * 1.03 && jh.last.kcal < st.last.kcal * 1.06 &&
              jh.last.armPath[0] + jh.last.armPath[1] < 1.0 && jh.last.moved < 0.05 && jh.last.ducks == 0, msg);

    // nodding and looking around move the eyes, not the body
    Tracker nd;
    nd.beginMatch();
    run(nd, 30.f, [&](float s) {
        Body b = standing(1.62f);
        b.q = Quat::axisAngle({0, 1, 0}, 0.8f * std::sin(1.3f * s)) * Quat::axisAngle({1, 0, 0}, 0.5f * std::sin(6.2832f * s));
        return b;
    });
    std::snprintf(msg, sizeof msg, "effort: nodding and turning the head for 30 s: %.3f kcal (standing: %.3f), steps %.2f m",
                  nd.last.kcal, rest60 / 2, nd.last.moved);
    CHECK(nd.last.kcal < rest60 / 2 * 1.02 && nd.last.moved < 0.01 && nd.last.ducks == 0, msg);

    // ducks: ten of 40 cm, down and up in a second; the legs worked hardest
    Tracker dk;
    dk.beginMatch();
    run(dk, 10.f, still);
    run(dk, 25.f, [&](float s) {
        Body b = standing(1.62f);
        const float c = std::fmod(s, 2.5f), d = c < 1.f ? 0.40f * 0.5f * (1.f - std::cos(6.2832f * c)) : 0.f;
        b.neck.y -= d;
        b.hand[0].y -= d;
        b.hand[1].y -= d;
        return b;
    });
    const double duckKcal = dk.last.kcal - 1.3 * M * 35.0 / 3600.0;
    dk.last.heat(heat);
    std::snprintf(msg, sizeof msg, "effort: ten 40 cm ducks: %d counted, deepest %.2f m, %.2f kcal for them (about 1.9), legs %.2f core %.2f back %.2f",
                  dk.last.ducks, dk.last.deepestDuck, duckKcal, heat[effort::LEGS], heat[effort::CORE], heat[effort::BACK]);
    CHECK(dk.last.ducks == 10 && std::fabs(dk.last.deepestDuck - 0.40f) < 0.03f && duckKcal > 1.4 && duckKcal < 2.4 &&
              heat[effort::LEGS] == 1.f && heat[effort::ARM_R] < 0.05f, msg);

    // a throw: the right hand back behind the shoulder, then forward at 10 m/s at its fastest
    Tracker th;
    th.beginMatch();
    run(th, 5.f, still);
    {
        const Vec3 rest{0.25f, 0.85f, 0}, back{0.30f, 1.45f, 0.50f};
        bool thrown = false;
        for (int i = 0; i < (int)(2.5f / dt); ++i) {
            const float s = (float)i * dt;
            Body b = standing(1.62f);
            if (s < 0.3f) {
                b.hand[1] = lerp(rest, back, 0.5f * (1.f - std::cos(kPi * s / 0.3f)));
            } else if (s < 0.55f) {
                const float u = (s - 0.3f) / 0.25f;
                b.hand[1] = back;
                b.hand[1].z -= 1.25f * (u - std::sin(6.2832f * u) / 6.2832f);   // (forward: 5 m/s on average, 10 at u = 0.5)
            } else {
                Vec3 end = back;
                end.z -= 1.25f;
                b.hand[1] = s < 1.5f ? end : lerp(end, rest, 0.5f * (1.f - std::cos(kPi * std::min(1.f, s - 1.5f))));
            }
            th.step(frame(b, 0, 0, true, false), dt);
            if (!thrown && s >= 0.45f) {
                th.onThrow(1);
                thrown = true;
            }
        }
    }
    th.last.heat(heat);
    std::snprintf(msg, sizeof msg, "effort: a 10 m/s throw: %d, hand %.1f m/s, %.0f J in %.0f W; right arm %.2f, chest %.2f, core %.2f, left arm %.2f",
                  th.last.throws, th.last.fastestHand, th.last.bestThrowJ, th.last.bestThrowW, heat[effort::ARM_R],
                  heat[effort::CHEST], heat[effort::CORE], heat[effort::ARM_L]);
    CHECK(th.last.throws == 1 && th.last.fastestHand > 8.f && th.last.fastestHand < 11.f && th.last.bestThrowJ > 35.f &&
              th.last.bestThrowJ < 70.f && th.last.bestThrowW > 150.f && th.last.bestThrowW < 900.f &&
              heat[effort::ARM_R] == 1.f && heat[effort::ARM_L] < 0.2f && heat[effort::CHEST] > 0.3f, msg);

    // a dodge: a quick 40 cm step aside while a ball comes; the same step with no ball isn't one
    for (int withBall = 1; withBall >= 0; --withBall) {
        Tracker dg;
        dg.beginMatch();
        run(dg, 5.f, still);
        run(dg, 3.f, [&](float s) {
            Body b = standing(1.62f);
            const float x = s < 0.35f ? 0.40f * 0.5f * (1.f - std::cos(kPi * s / 0.35f)) : 0.40f;
            b.neck.x += x;
            b.hand[0].x += x;
            b.hand[1].x += x;
            return b;
        }, 0, 0, true, [&](float s) { return withBall && s < 0.8f; });
        std::snprintf(msg, sizeof msg, "effort: a quick step aside %s: %d dodges, %.2f m moved (0.28 past a lean)",
                      withBall ? "with a ball coming" : "with no ball", dg.last.dodges, dg.last.moved);
        CHECK(dg.last.dodges == withBall && std::fabs(dg.last.moved - 0.28) < 0.05, msg);
    }

    // a vigorous minute (punches at 1.5 a second, 6 m/s out, the body bobbing 3 cm): the estimate's sense
    Tracker bx;
    bx.beginMatch();
    run(bx, 60.f, [&](float s) {
        Body b = standing(1.62f);
        const float bob = 0.015f * std::sin(12.566f * s);
        b.neck.y += bob;
        for (int h = 0; h < 2; ++h) {
            b.hand[h] = {h ? 0.15f : -0.15f, 1.47f + bob, -0.25f};
            const float c = std::fmod(s + (h ? 0.f : 0.6667f), 1.3333f);   // (each hand every 1.33 s, in turn)
            float out = 0;   // (40 cm out in 0.105 s, 6 m/s at the fastest; back in 0.3)
            if (c < 0.105f) out = 0.4f * 0.5f * (1.f - std::cos(kPi * c / 0.105f));
            else if (c < 0.4f) out = 0.4f * 0.5f * (1.f + std::cos(kPi * (c - 0.105f) / 0.295f));
            b.hand[h].z -= out;
        }
        return b;
    });
    std::snprintf(msg, sizeof msg, "effort: a vigorous minute: %.1f kcal (%.1f METs; live %.1f), fastest hand %.1f m/s",
                  bx.last.kcal, bx.last.mets(), bx.liveMets(), bx.last.fastestHand);
    CHECK(bx.last.mets() > 3.5f && bx.last.mets() < 8.f && bx.liveMets() > 0.7f * bx.last.mets(), msg);

    // a taller player: the height read again each match
    Tracker tl;
    tl.beginMatch();
    run(tl, 30.f, [&](float) { return standing(1.80f); });
    std::snprintf(msg, sizeof msg, "effort: eyes at 1.80 m: read %.3f m, a body of %.1f kg (stature %.2f m)", tl.eyeHeight,
                  tl.massKg(), tl.stature());
    CHECK(std::fabs(tl.eyeHeight - 1.80f) < 0.011f && tl.massKg() > 83.f && tl.massKg() < 87.f, msg);

    // spans: a new day starts TODAY afresh; a long gap counts nothing; LAST MATCH starts with each match
    {
        Tracker t = dk;
        t.day = 20261205;
        const double all = t.all.seconds;
        t.setDay(20261206);
        CHECK(t.today.seconds == 0 && t.all.seconds == all && t.day == 20261206, "effort: a new day starts TODAY afresh, ALL TIME kept");
        t.step(frame(standing(1.62f), 0, 0, true, false), 1.0f);
        CHECK(t.all.seconds == all, "effort: a frame after a second's gap counts nothing");
        t.endMatch(true);
        CHECK(t.all.matches == 1 && t.last.matches == 1, "effort: the match counted");
        t.beginMatch();
        CHECK(t.last.seconds == 0 && t.last.ducks == 0 && t.all.ducks == 10, "effort: LAST MATCH starts afresh with each match");
    }

    // effort.cfg: written and read back
    {
        Tracker a = th, b;
        a.setDay(20261205);
        const std::string path = "test_effort.cfg";
        const bool saved = a.save(path), loaded = b.load(path);
        std::remove(path.c_str());
        CHECK(saved && loaded && b.day == 20261205 && std::fabs(b.eyeHeight - a.eyeHeight) < 0.001f &&
                  std::fabs(b.all.kcal - a.all.kcal) < 1e-6 && b.all.throws == 1 &&
                  std::fabs(b.last.bestThrowW - a.last.bestThrowW) < 0.01f &&
                  std::fabs(b.today.region[effort::ARM_R] - a.today.region[effort::ARM_R]) < 1e-3,
              "effort: effort.cfg written and read back");
        Tracker c;
        CHECK(!c.parse("all.kcal=nan\nall.ducks=-4\nall.dodges=1e30\nbogus\n") && c.all.kcal == 0 && c.all.ducks == 0 &&
                  c.all.dodges == 0, "effort: damaged values are left out");
    }

    // FASTEST HAND and the throws, as held (0.3.30): a tracking jump of a frame or two never sets a record (to 0.3.29
    // any speed under 20 m/s counted: the owner's headset read 19.95-19.97 m/s for every span, 12-12); a real swing
    // does. At 72 and 90 Hz
    for (float hz : {72.f, 90.f}) {
        const float fdt = 1.f / hz;
        auto runHz = [&](Tracker& t, float secs, const std::function<Body(float)>& at) {
            const int n = (int)std::lround(secs / fdt);
            for (int i = 0; i < n; ++i) t.step(frame(at((float)i * fdt), 0, 0, true, false), fdt);
        };
        // jumps at 19.9 m/s: one frame's or two, out and staying there, or out and back; a throw just after
        for (int frames = 1; frames <= 2; ++frames)
            for (int back = 0; back < 2; ++back) {
                if (frames == 1 && back) continue;
                Tracker t;
                t.beginMatch();
                runHz(t, 2.f, still);
                Body b = standing(1.62f);
                const Vec3 rest = b.hand[1], jump{0, 0, -19.9f * fdt};
                for (int k = 1; k <= frames; ++k) {
                    b.hand[1] = rest + jump * (float)(back && k == 2 ? 0 : k);
                    t.step(frame(b, 0, 0, true, false), fdt);
                }
                runHz(t, 0.3f, [&](float) { return b; });
                t.onThrow(1);
                std::snprintf(msg, sizeof msg, "effort, %.0f Hz: a %d-frame jump at 19.9 m/s%s: fastest hand %.2f m/s, the throw %.1f J in %.0f W",
                              hz, frames, frames == 1 ? "" : back ? ", out and back" : ", out and staying", t.last.fastestHand,
                              t.last.bestThrowJ, t.last.bestThrowW);
                CHECK(t.last.fastestHand < 0.5f && t.all.fastestHand < 0.5f && t.last.bestThrowJ < 1.f && t.last.bestThrowW < 10.f, msg);
            }
        // a hand flickered between two places 10 cm apart (tracking unsure of it) for half a second: each frame's move
        // 7-9 m/s, the hand going nowhere: no swing
        {
            Tracker t;
            t.beginMatch();
            runHz(t, 1.f, still);
            int k = 0;
            runHz(t, 0.5f, [&](float) {
                Body b = standing(1.62f);
                b.hand[0].x -= (k++ % 2) ? 0.1f : 0.f;
                return b;
            });
            std::snprintf(msg, sizeof msg, "effort, %.0f Hz: a hand flickering 10 cm for 0.5 s: fastest hand %.2f m/s", hz, t.last.fastestHand);
            CHECK(t.last.fastestHand < 0.5f, msg);
        }
        // a smooth glide at 22 m/s, past the ceiling: no hand's
        {
            Tracker t;
            t.beginMatch();
            runHz(t, 1.f, still);
            runHz(t, 0.1f, [&](float s) {
                Body b = standing(1.62f);
                b.hand[1].z -= 22.f * s;
                return b;
            });
            std::snprintf(msg, sizeof msg, "effort, %.0f Hz: a smooth 22 m/s glide (past 20): fastest hand %.2f m/s", hz, t.last.fastestHand);
            CHECK(t.last.fastestHand == 0.f, msg);
        }
        // a hand moving steadily at 10 m/s, tracking jumping it 8 cm ahead on one frame (and on from there): read as 10
        {
            Tracker t;
            t.beginMatch();
            runHz(t, 1.f, still);
            int k = 0;
            runHz(t, 0.15f, [&](float s) {
                Body b = standing(1.62f);
                b.hand[1].z -= 10.f * s + (k++ >= 6 ? 0.08f : 0.f);
                return b;
            });
            std::snprintf(msg, sizeof msg, "effort, %.0f Hz: a steady 10 m/s with an 8 cm jump on one frame: fastest hand %.2f m/s", hz, t.last.fastestHand);
            CHECK(t.last.fastestHand > 9.9f && t.last.fastestHand < 10.1f, msg);
        }
        // a real overhand throw at 15 m/s: after a wind-up back, the hand round the shoulder (0.7 m) from behind it to
        // in front, over the top, 1.75 m in 0.23 s; the throw event just after the release
        {
            Tracker t;
            t.beginMatch();
            runHz(t, 2.f, still);
            const Vec3 sh{0.2f, 1.40f, 0.f}, rest = standing(1.62f).hand[1];
            const float T = 3.5f / 15.f;
            auto arc = [&](float phi) { return sh + Vec3{0, 0.7f * std::sin(phi), 0.7f * std::cos(phi)}; };
            runHz(t, 0.4f + T + 0.05f, [&](float s) {
                Body b = standing(1.62f);
                if (s < 0.4f) {
                    b.hand[1] = lerp(rest, arc(0.3f), 0.5f * (1.f - std::cos(kPi * s / 0.4f)));
                } else {
                    const float u = std::min(1.f, (s - 0.4f) / T);
                    b.hand[1] = arc(0.3f + 2.5f * (u - std::sin(6.2832f * u) / 6.2832f));
                }
                return b;
            });
            t.onThrow(1);
            std::snprintf(msg, sizeof msg, "effort, %.0f Hz: a real 15 m/s overhand throw: fastest hand %.2f m/s, the throw %.0f J in %.0f W",
                          hz, t.last.fastestHand, t.last.bestThrowJ, t.last.bestThrowW);
            CHECK(t.last.fastestHand > 13.9f && t.last.fastestHand <= 15.05f && t.last.bestThrowJ > 100.f && t.last.bestThrowJ < 140.f &&
                      t.last.bestThrowW > 300.f && t.last.bestThrowW < 2000.f, msg);
        }
    }

    // an effort.cfg from before 0.3.30: its FASTEST HAND and STRONGEST THROW left out (every span's), every total kept,
    // once; the levels none
    {
        Tracker o;
        const bool read = o.parse("effver=1\nday=20261212\neye=1.650\nlast.seconds=600\nlast.fastestHand=19.96\n"
                                  "last.bestThrowW=8123\nlast.bestThrowJ=301\nlast.throws=120\ntoday.seconds=3000\n"
                                  "today.fastestHand=19.97\ntoday.bestThrowW=8123\ntoday.activeKcal=92.5\n"
                                  "all.seconds=40000\nall.fastestHand=19.97\nall.bestThrowW=8123\nall.bestThrowJ=301\n"
                                  "all.armWork=95000\nall.throws=7000\nall.matches=60\nall.deepestDuck=0.61\n");
        bool none = true;
        for (const effort::Totals& s : o.level) none = none && s.seconds == 0 && s.matches == 0;
        CHECK(read && o.recordsReset && o.last.fastestHand == 0 && o.today.fastestHand == 0 && o.all.fastestHand == 0 &&
                  o.last.bestThrowW == 0 && o.last.bestThrowJ == 0 && o.today.bestThrowW == 0 && o.all.bestThrowW == 0 &&
                  o.all.bestThrowJ == 0,
              "effort: an old effort.cfg: FASTEST HAND and STRONGEST THROW left out, in every span");
        CHECK(o.last.seconds == 600 && o.last.throws == 120 && o.today.seconds == 3000 && std::fabs(o.today.activeKcal - 92.5) < 1e-9 &&
                  o.all.seconds == 40000 && o.all.armWork == 95000 && o.all.throws == 7000 && o.all.matches == 60 &&
                  std::fabs(o.all.deepestDuck - 0.61f) < 1e-6f && o.day == 20261212 && std::fabs(o.eyeHeight - 1.65f) < 1e-6f &&
                  o.lastLevel == -1 && none,
              "effort: an old effort.cfg: every total kept, its matches in no level");
        o.all.fastestHand = 12.5f;   // (a real one since)
        Tracker again;
        const std::string text = o.serialize();
        CHECK(text.find("effver=3\n") != std::string::npos && again.parse(text) && !again.recordsReset &&
                  again.all.fastestHand == 12.5f && again.all.seconds == 40000,
              "effort: written again as version 3: read back, the records kept from then on (once)");
    }
    // an effort.cfg from 0.3.30 (version 2): its STANDARD (LIVELY WALLS alone) is custom from 0.3.31: its minutes and
    // matches to CUSTOM, once; its records kept
    {
        Tracker v2;
        const bool read = v2.parse("effver=2\nday=20261213\nlastLevel=1\nall.seconds=5000\nall.fastestHand=11.5\n"
                                   "lesser.seconds=300\nlesser.matches=2\nstandard.seconds=1200\nstandard.matches=5\nstandard.throws=90\n"
                                   "custom.seconds=100\ncustom.matches=1\n");
        CHECK(read && !v2.recordsReset && v2.all.fastestHand == 11.5f && v2.level[1].seconds == 0 && v2.level[1].matches == 0 &&
                  std::fabs(v2.level[3].seconds - 1300.0) < 1e-6 && v2.level[3].matches == 6 && v2.level[3].throws == 90 &&
                  std::fabs(v2.level[0].seconds - 300.0) < 1e-6 && v2.lastLevel == 3,
              "effort: a 0.3.30 file: its STANDARD's minutes and matches to CUSTOM, LESSER's kept, the last level CUSTOM; records kept");
        Tracker v3;
        CHECK(v3.parse(v2.serialize()) && v3.level[1].seconds == 0 && std::fabs(v3.level[3].seconds - 1300.0) < 1e-6,
              "effort: ... once: written as version 3, read back as it is");
    }

    // by level (THE EFFORT CARD, 0.3.30): each match with the level it was played at; lessons in none
    {
        Tracker t;
        t.setDay(20261212);
        auto play = [&](int lv, float secs, int throws) {
            t.beginMatch(lv);
            run(t, secs, still);
            for (int k = 0; k < throws; ++k) t.onThrow(1);
            t.endMatch(lv >= 0);
        };
        play(2, 90.f, 20);   // HARDER
        play(0, 60.f, 9);    // LESSER
        play(-1, 30.f, 4);   // a lesson
        play(2, 30.f, 6);    // HARDER again
        const effort::Totals &L = t.level[0], &S = t.level[1], &H = t.level[2], &C = t.level[3];
        std::snprintf(msg, sizeof msg, "effort by level: HARDER %.0f s %d matches %d throws, LESSER %.0f s %d %d, STANDARD %.0f s, CUSTOM %.0f s; ALL TIME %.0f s %d throws",
                      H.seconds, H.matches, H.throws, L.seconds, L.matches, L.throws, S.seconds, C.seconds, t.all.seconds, t.all.throws);
        CHECK(std::fabs(H.seconds - 120.0) < 0.1 && H.matches == 2 && H.throws == 26 && std::fabs(L.seconds - 60.0) < 0.1 &&
                  L.matches == 1 && L.throws == 9 && S.seconds == 0 && C.seconds == 0 && std::fabs(t.all.seconds - 210.0) < 0.1 &&
                  t.all.throws == 39 && t.all.matches == 3 && t.lastLevel == 2 &&
                  std::fabs(H.activeKcal + L.activeKcal - (t.all.activeKcal - (t.all.activeKcal / 210.0) * 30.0)) < 0.01, msg);
        const std::string path = "test_effort_levels.cfg";
        Tracker b;
        const bool saved = t.save(path), loaded = b.load(path);
        std::remove(path.c_str());
        CHECK(saved && loaded && b.lastLevel == 2 && std::fabs(b.level[2].seconds - H.seconds) < 1e-6 && b.level[2].throws == 26 &&
                  b.level[2].matches == 2 && std::fabs(b.level[0].activeKcal - L.activeKcal) < 1e-6 && b.level[1].seconds == 0 &&
                  b.level[3].seconds == 0 && !b.recordsReset,
              "effort by level: written and read back");
        b.clearAll();
        CHECK(b.level[0].seconds == 0 && b.level[2].seconds == 0 && b.level[2].throws == 0, "effort by level: ERASE clears them too");
        CHECK(std::string(effort::levelName(Tunables::EFFORT_LESSER)) == "LESSER" &&
                  std::string(effort::levelName(Tunables::EFFORT_STANDARD)) == "STANDARD" &&
                  std::string(effort::levelName(Tunables::EFFORT_HARDER)) == "HARDER" &&
                  std::string(effort::levelName(Tunables::EFFORT_CUSTOM)) == "CUSTOM" &&
                  std::string(effort::levelName(Tunables::EFFORT_CLASSIC)) == "CLASSIC" && effort::kLevels == Tunables::EFFORT_CLASSIC + 1,
              "effort by level: the levels numbered as THE EFFORT CARD's");
        // CLASSIC (the owner, 2026-12-21): the reference's rules as one level, STRAIGHT returns with it
        Tunables c;
        c.setEffort(Tunables::EFFORT_CLASSIC);
        CHECK(c.throwPower == 4 && c.strikeSpeedNow() == 4 && c.perStrike() == 0.5f && c.returnPerStrike() == 0.5f &&   // (THE CLASSIC THROW, 2026-12-22)
                  c.ballGrowthNow() == 4 && c.wallsClassicNow() && c.curveAssistNow() && c.aimOffWallsNow() && c.gutterNow() == 1 &&
                  c.aimAssistNow() == 3 && std::fabs(c.aimAssistDeg() - 4.5f) < 1e-4f && !c.returnsHomingNow() && c.effortLevel() == Tunables::EFFORT_CLASSIC &&
                  c.effortNow() == Tunables::EFFORT_CLASSIC && c.statsMode() == Tunables::MODE_CLASSIC && c.statsModeOld() == 2,
              "CLASSIC: the reference's throws, strikes, ball, walls, aim assist, 12 cm gutter, straight returns; its own level and mode");
        Tunables c2 = c;
        c2.aimAssist = 2;
        Tunables c3 = c;
        c3.matchVersion = 3032;   // (0.3.32 has its ball, not its throws, knuckles, shields and zone: the 0.3.33 review)
        Tunables s;
        s.setEffort(Tunables::EFFORT_STANDARD);
        CHECK(c2.effortLevel() == Tunables::EFFORT_CUSTOM && c3.effortNow() != Tunables::EFFORT_CLASSIC &&
                  c3.statsMode() != Tunables::MODE_CLASSIC && s.returnsHoming && s.effortLevel() == Tunables::EFFORT_STANDARD,
              "CLASSIC: changed, custom; with a 0.3.32 game in the match not counted as CLASSIC; the other levels home");
        {   // MY SAVES and a sent slot: CLASSIC kept whole, and its choices REGULATION where an older game looks (the 0.3.33
            // review: 0.3.32 read its strike zone as LARGE and its knuckle returns as MAX EFFORT)
            auto same = [](const Tunables& a, const Tunables& b) {
                return a.effortLevel() == b.effortLevel() && a.strikeZone == b.strikeZone && a.knuckleReturns == b.knuckleReturns &&
                       a.throwPower == b.throwPower && a.strikeSpeed == b.strikeSpeed && a.ballGrowth == b.ballGrowth &&
                       a.returnsHoming == b.returnsHoming && a.aimSharp == b.aimSharp && a.aimOffWalls == b.aimOffWalls;
            };
            bool back = true, old = true, test = true;
            size_t n = 0;
            for (int lv : {Tunables::EFFORT_LESSER, Tunables::EFFORT_STANDARD, Tunables::EFFORT_HARDER, Tunables::EFFORT_CLASSIC})
                for (int zone = 0; zone < 4; ++zone)
                    for (int kr = 0; kr < 5; ++kr) {
                        Tunables t;
                        t.setEffort(lv);
                        t.strikeZone = zone; t.knuckleReturns = kr; t.aimSharp = kr == 2;
                        std::vector<int> v = saveOfRules(t);
                        n = v.size();
                        back = back && same(rulesOfSave(Tunables(), v), t);
                        // (0.3.32 holds the zone to 2 and the returns to 3: what it reads there is what it plays)
                        old = old && std::max(0, std::min(2, v[13])) == (zone == 3 ? 1 : zone) && std::max(0, std::min(3, v[22])) == (kr == 4 ? 0 : kr);
                        // (a slot from 0.3.33's own test builds: 37 numbers, CLASSIC's 3 and 4 in the old places)
                        std::vector<int> w(v.begin(), v.begin() + 37);
                        w[13] = zone; w[22] = kr;
                        test = test && same(rulesOfSave(Tunables(), w), t);
                    }
            CHECK(back && old && test, "MY SAVES: CLASSIC's strike zone and knuckle returns kept; REGULATION in the places an older game reads");
            CHECK(n <= kSaveFields + 16 && n <= (size_t)sendset::kMaxFields && 11 + 2 * n <= sendset::kMaxBody,
                  "... and a slot's numbers fit settings.cfg's line and a sent slot");
        }
        {   // CLASSIC's returns: the reference's spot (the research, 2026-12-21), not the body
            Game g;
            g.tun.setEffort(Tunables::EFFORT_CLASSIC);
            g.reset(false);
            g.pl[0].in.head.p = {-6.5f, 1.7f, 0.8f};
            const Vec3 mid = g.returnAim(0, {7.f, 2.f, 0.f}), ceil = g.returnAim(0, {7.f, 4.f, 0.f}), side = g.returnAim(0, {7.f, 2.f, 2.5f}),
                       corner = g.returnAim(0, {7.f, 4.f, 2.5f});
            g.tun.matchVersion = 3031;   // (an older game in the match: STRAIGHT at the chest, as theirs)
            const Vec3 old = g.returnAim(0, {7.f, 4.f, 2.5f});
            CHECK(std::fabs(mid.x + 6.5f) < 1e-4f && std::fabs(mid.y - 1.35f) < 1e-4f && std::fabs(mid.z) < 1e-4f &&
                      std::fabs(ceil.y - 0.70f) < 1e-4f && std::fabs(side.z + 0.65f) < 1e-4f && std::fabs(side.y - 1.35f) < 1e-4f &&
                      std::fabs(corner.z + 0.46f) < 0.01f && std::fabs(corner.y - 0.89f) < 0.01f &&
                      std::fabs(old.y - 1.35f) < 1e-4f && std::fabs(old.z - 0.8f) < 1e-4f,
                  "CLASSIC's returns: mirrored onto the 65 cm disc 1.35 m up at the owner's depth; an older game's at the chest");
        }
        {   // DIAMOND: the same mirror in the rolled court's axes (the research, 2026-12-21: its court's own space)
            Game g;
            g.tun.setEffort(Tunables::EFFORT_CLASSIC);
            g.reset(false);
            g.arenaKind = ARENA_DIAMOND;
            g.pl[0].in.head.p = {-6.5f, 1.7f, 0.f};
            const float c = 0.70710678f, cy = exparena::kRollCY;
            const Vec3 mid = g.returnAim(0, {7.f, cy, 0.f});
            const Vec3 wall = g.returnAim(0, {7.f, cy + 2.5f * c, 2.5f * c});   // (on the rolled court's local side, +z)
            CHECK(std::fabs(mid.y - 1.35f) < 1e-4f && std::fabs(mid.z) < 1e-4f &&
                      std::fabs(wall.y - (1.35f - 0.65f * c)) < 1e-3f && std::fabs(wall.z + 0.65f * c) < 1e-3f,
                  "CLASSIC's returns in DIAMOND: mirrored in the rolled axes, the disc 1.35 m up in front of the player");
        }
    }
}

// CODE RAIN (the owner, 2026-12-14): settings.cfg coderain on by default and read back as saved, an older file (no
// line) ON; full detail up close, nothing across the court; the frame-rate guard's first step takes it
static void testCodeRain() {
    std::printf("[code rain]\n");
    using namespace coderain;
    CHECK(toCfg(true) == 1 && toCfg(false) == 0 && fromCfg(1.f) && !fromCfg(0.f),
          "coderain=1 / 0 reads back as ON / OFF");
    CHECK(fromCfg(2.f) && fromCfg(-1.f), "any other coderain value reads as ON, the default");
    CHECK(fade(0.f) == 1.f && fade(kNear) == 1.f && fade(kFar) == 0.f && fade(13.7f) == 0.f,
          "full within 3 m (the mirror, a player near you), nothing from 8 m (play distance 13.7 m: nothing drawn)");
    bool down = true;
    for (float d = kNear; d < kFar; d += 0.25f) down = down && fade(d + 0.25f) <= fade(d);
    CHECK(down && fade(5.5f) > 0.2f && fade(5.5f) < 0.8f, "between 3 and 8 m it fades smoothly, never back up");
    CHECK(active(true, 0, false) && !active(false, 0, false) && !active(true, 1, false) && !active(true, 0, true),
          "drawn when on; off with the setting, at the frame-rate guard's first step, or AVATAR LIGHT's step");
}

// GAUNTLET FX (0.3.32, gauntlet_fx.h): the CLASSIC gauntlet's alone, settings.cfg's old line ignored, the armed hand
// as the game's catch has it, the catch's glide (0.2 s, eased), the rays' flicker and the held ball's sparks within
// their bounds
static void testGauntletFx(const std::vector<CollisionTri>& tris) {
    std::printf("[gauntlet fx: the CLASSIC gauntlet's]\n");
    using namespace gauntletfx;
    bool others = true;
    for (int k = -1; k <= avatar::kGauntletStyles; ++k) others = others && (shows(k) == (k == 7));
    CHECK(shows(7) && kClassicGauntlet == 7 && others, "the rays, rings, flare and glide are the CLASSIC gauntlet's (7) alone: every other style none");
    CHECK(retiredCfgKey("gauntletfx") && !retiredCfgKey("buzzclassic") && !retiredCfgKey("") && !retiredCfgKey(nullptr),
          "an older settings.cfg's gauntletfx= line is read past (no setting now), and only that line");
    CHECK(armed(true, 0.9f, false) && !armed(true, 0.9f, true) && !armed(false, 0.9f, false) && !armed(true, kArmTrigger, false),
          "armed: tracked, the trigger past the catch threshold and the ball in no hand");
    {   // (the game's own catch agrees: a ball at the catcher, the trigger just past the threshold or just short of it)
        bool agree = true;
        for (float trig : {kArmTrigger + 0.05f, kArmTrigger - 0.05f}) {
            PlayerInput in[2]; Game g = makeGame(tris, in);
            in[0].hand[1].trigger = trig;
            run(g, in, 0.05f);
            Ball& b = g.pl[0].ball;
            b.state = BallState::Flying; b.vel = {0.f, 0.f, 0.f}; b.scored = false; b.instigator = 1;
            b.pos = g.catcherPoint(0, 1);
            const bool arm = armed(in[0].hand[1].tracked, trig, false);
            PlayerInput tmp[2] = {in[0], in[1]};
            g.step(1.f / 72, tmp);
            const bool caught = b.state == BallState::Held && b.heldHand == 1;
            std::printf("       (trigger %.2f: armed %d, caught %d)\n", trig, arm, caught);
            agree = agree && arm == caught;
        }
        CHECK(agree, "armed exactly when the game takes a catch in that hand");
    }
    CHECK(glide(0.f) == 0.f && glide(kGlideTime) == 1.f && glide(1.f) == 1.f && glide(-1.f) == 1.f,
          "the glide: where it was caught at the catch, in the hand from 0.2 s (and with no catch to glide)");
    bool up = true;
    for (float t = 0.f; t < kGlideTime; t += 0.01f) up = up && glide(t + 0.01f) >= glide(t);
    CHECK(up && glide(0.1f) > 0.75f && glide(0.1f) < 0.95f, "eased out: never back, most of the way by half time (fast first, settling in)");
    CHECK(gliding(0.f) && gliding(0.19f) && !gliding(kGlideTime) && !gliding(-0.01f), "gliding only in the 0.2 s after a catch");
    float lo = 9.f, hi = -9.f;
    for (int k = 0; k < 24; ++k)
        for (float t = 0.f; t < 20.f; t += 0.013f) { lo = std::min(lo, flicker(t, k)); hi = std::max(hi, flicker(t, k)); }
    CHECK(lo >= 0.6f && hi <= 1.f && hi - lo > 0.2f, "the rays flicker gently, between 0.6 and 1");
    bool in = true;
    for (float ph = 0.f; ph < 1.f; ph += 0.01f) in = in && sparkRadius(ph + 0.01f) < sparkRadius(ph) && sparkBright(ph) >= 0.f;
    CHECK(in && sparkRadius(0.f) < 2.f && sparkRadius(1.f) >= 0.5f && sparkBright(0.f) < 0.01f && sparkBright(0.999f) < 0.01f,
          "the sparks come in toward the ball's middle, from under 2 radii, fading in and out");
    {   // your own knuckle guard while you hold the ball: gone within a quarter of a second, back as fast, and whole again
        // after a gap or in another match
        GuardFade f;
        float t = 10.f, start = f.update(t, true), gone = 0, held = 0, back = 0;
        for (int i = 0; i < 18; ++i) gone = f.update(t += 1.f / 72, true);
        for (int i = 0; i < 200; ++i) held = f.update(t += 1.f / 72, true);
        for (int i = 0; i < 13; ++i) back = f.update(t += 1.f / 72, false);
        for (int i = 0; i < 18; ++i) f.update(t += 1.f / 72, true);
        const float gap = f.update(t + 1.f, true), other = f.update(2.f, true);
        CHECK(start == 0.f && gone == 1.f && held == 1.f && back == 0.f && gap == 0.f && other == 0.f && guardShown(0.f) == 1.f &&
                  guardShown(1.f) == 0.f && guardShown(0.5f) > 0.4f && guardShown(0.5f) < 0.6f,
              "your knuckle guard fades out while you hold the ball and back as it goes, on every platform");
    }
}

// THE BUZZ AND THE TEE NUDGE (buzz_feel.h; the owner, 2026-12-17): holding buzzes in every BUZZ choice, the throw near
// full, the knock by hand speed; the drawn ball rocks a few cm, never off its stand, still in under 0.5 s; the touch
static void testBuzzFeel(const std::vector<CollisionTri>& tris) {
    std::printf("[buzz feel: the hold, the throw, the tee knock and nudge]\n");
    using namespace buzzfeel;
    bool hold = true;
    for (int c : {kStandard, kBySize, kClassic})
        for (float sp : {0.f, 0.5f, 2.f, 8.f}) {
            const float h = holdAmp(c, sp, 0.f, false), hh = holdAmp(c, sp, 1.f, true);
            hold = hold && (sp < kMovingSpeed || h >= kHoldFloor) && h <= 1.f && hh >= h && hh <= 1.f;
        }
    CHECK(hold && kHoldFloor >= 0.25f, "holding: every BUZZ choice buzzes at least the floor (0.3) while the hand moves");
    CHECK(holdAmp(kStandard, 0.1f, 0.f, false) == 0.f && holdAmp(kBySize, 0.1f, 1.f, false) == 0.f && holdAmp(kClassic, 0.1f, 0.f, false) == 0.f &&
              holdAmp(kStandard, 0.1f, 0.f, true) == 0.f && holdAmp(kStandard, 0.5f, 0.f, false) >= kHoldFloor,
          "holding still: no buzz in any BUZZ choice (the owner, 2026-12-17: \"only ... while moving the ball and on grab\")");
    CHECK(holdAmp(kStandard, 4.f, 0.f, false) > holdAmp(kStandard, 0.f, 0.f, false) && holdAmp(kBySize, 1.f, 1.f, false) > holdAmp(kStandard, 1.f, 0.f, false) &&
              holdAmp(kClassic, 4.5f, 0.f, false) == 1.f && std::fabs(holdAmp(kStandard, 7.f, 0.f, true) - 0.6f) < 1e-5f,
          "stronger swinging, with a grown ball (BY BALL SIZE); CLASSIC's swing hum and HEAVY's as before above the floor");
    bool thr = true;
    for (int c : {kStandard, kBySize, kClassic}) { const Pulse t = throwPulse(c, 0.f); thr = thr && t.amp >= 0.95f && t.sec >= 0.1f; }
    CHECK(thr && throwPulse(kBySize, 1.f).sec > throwPulse(kBySize, 0.f).sec, "the throw: near full strength for 120 ms in every choice (a grown ball longer)");
    CHECK(knockPulse(0.f).amp >= 0.5f && knockPulse(3.f).amp == 1.f && knockPulse(1.f).amp > knockPulse(0.2f).amp && knockPulse(0.f).amp > kHoldFloor,
          "the tee knock: 0.5 for a touch, by the hand's speed, full from 2 m/s");
    bool small = true, settled = true, visible = true;
    for (float sp : {0.f, 0.3f, 1.f, 3.f, 12.f})
        for (float hz : {72.f, 90.f, 120.f}) {
            Nudge n;
            kick(n, Vec3{sp, 0.f, 0.f}, Vec3{1.f, 0.f, 0.f});
            float peak = 0.f, late = 0.f;
            for (float t = 0.f; t < 1.f; t += 1.f / hz) {
                step(n, 1.f / hz);
                peak = std::max(peak, length(n.off));
                if (t >= 0.5f) late = std::max(late, length(n.off));
            }
            small = small && peak <= kNudgeMax + 1e-6f;
            settled = settled && late < 0.002f && length(n.off) == 0.f;
            visible = visible && peak > 0.006f;
        }
    std::printf("       (a 2 m/s hit: peak %.1f cm)\n", [] { Nudge n; kick(n, Vec3{2.f, 0.f, 0.f}, Vec3{1.f, 0.f, 0.f}); float pk = 0.f; for (int i = 0; i < 72; ++i) { step(n, 1.f / 72); pk = std::max(pk, length(n.off)); } return pk * 100.f; }());
    CHECK(small && kNudgeMax < 0.05f, "the nudge: never more than 4 cm off (the ball, 10 cm round, never leaves its stand)");
    CHECK(visible, "... a touch moves it visibly (over 6 mm), a hit more");
    CHECK(settled, "... and it is still again (under 2 mm) by 0.5 s, at rest by 1 s, at 72, 90 and 120 Hz");
    {   // the touch: in at the ball's radius plus the hand's, out only 1.5 cm further, once per touch
        bool in = false;
        const bool a1 = touchStarts(in, 0.2f, 0.1f), a2 = touchStarts(in, 0.14f, 0.1f), a3 = touchStarts(in, 0.13f, 0.1f);
        const bool a4 = touchStarts(in, 0.155f, 0.1f), a5 = touchStarts(in, 0.14f, 0.1f), a6 = touchStarts(in, 0.17f, 0.1f), a7 = touchStarts(in, 0.14f, 0.1f);
        CHECK(!a1 && a2 && !a3 && !a4 && !a5 && !a6 && a7, "the touch starts once on contact, again only after the hand has drawn 1.5 cm back");
    }
    {   // against the game: a palm swept onto the waiting ball, the trigger not pulled, touches it and leaves it waiting
        PlayerInput in[2]; Game g = makeGame(tris, in);
        Ball& b = g.pl[0].ball;
        const bool waiting = g.grabbable(b);
        const Vec3 rest = b.pos;
        bool on = false, touched = false;
        const Vec3 off = in[0].hand[1].grip.q.rotate(g.holdLocal(1));
        for (int i = 0; i <= 20; ++i) {
            in[0].hand[1].trigger = 0.f;
            in[0].hand[1].grip.p = rest - off + Vec3{0.f, 0.f, 0.4f - 0.02f * i};   // (40 cm out, in to the ball's middle)
            stepCopy(g, in);
            touched = touchStarts(on, length(g.palmPoint(0, 1) - g.pl[0].ball.pos), g.ballRadius(0)) || touched;
        }
        CHECK(waiting && touched && g.grabbable(b) && b.state != BallState::Held, "a palm on the waiting ball, no trigger: a touch, and the ball still waits on its stand");
    }
}

// PASSTHROUGH: PORTAL and PEEK: KEEP BALL (the owner, 2026-12-14): settings.cfg's numbers keep their meaning, an old file
// still loads, PORTAL's plane puts the far side virtual and your own spot in your room at every size
static volatile float g_ptNaN = 0.f;   // (0 / 0 at run time: a NaN read from the file)
static void testPassthroughLook() {
    std::printf("[passthrough: PORTAL, PEEK]\n");
    CHECK(PT_OFF == 0 && PT_ARENA == 1 && PT_WINDOW == 2 && PT_OUTLINE == 3 && PT_PORTAL == 4 && PT_COUNT == 5,
          "the modes keep their saved numbers; PORTAL is 4, after OUTLINE");
    using namespace ptlook;
    CHECK(portalSizeFromCfg(0) == PORTAL_FAR && portalSizeFromCfg(1) == PORTAL_HALF && portalSizeFromCfg(2) == PORTAL_CLOSE,
          "ptportal=0..2 reads back as FAR END, HALF COURT, CLOSE");
    CHECK(portalSizeFromCfg(-1) == PORTAL_HALF && portalSizeFromCfg(7) == PORTAL_HALF && portalSizeFromCfg(g_ptNaN / g_ptNaN) == PORTAL_HALF,
          "a bad ptportal reads as HALF COURT, the default");
    bool rt = true;
    for (int on = 0; on < 2; ++on)
        for (int keep = 0; keep < 2; ++keep) {
            if (!on && keep) continue;
            bool o = !on, k = !keep;
            peekFromCfg(peekToCfg(on != 0, keep != 0), o, k);
            rt = rt && o == (on != 0) && k == (keep != 0);
        }
    CHECK(rt, "PEEK's OFF, ON and KEEP BALL go through settings.cfg and back");
    bool o = false, k = true;
    peekFromCfg(1, o, k);
    CHECK(o && !k, "an older settings.cfg's ptpeek=1 is ON as before, not KEEP BALL");
    bool order = true, mine = true, theirs = true;
    float prevStart = -100.f;
    for (int sz = 0; sz < PORTAL_SIZES; ++sz) {
        float start = 0, soft = 0;
        portalPlane(sz, 6.48f, 6.48f, start, soft);   // (the classic court: the spawners 6.48 m out)
        order = order && start > prevStart && soft > 0.f;
        prevStart = start;
        mine = mine && portalVirtual(6.48f, start, soft) == 0.f && portalVirtual(9.5f, start, soft) == 0.f;   // (your spot, your end wall)
        theirs = theirs && portalVirtual(-9.5f, start, soft) == 1.f;   // (their end wall)
    }
    CHECK(order, "FAR END, HALF COURT, CLOSE: the virtual side begins nearer you each step");
    CHECK(mine, "at every size your own spot and your end wall are in your room");
    CHECK(theirs, "at every size their end wall is wholly virtual");
    float s0 = 0, w0 = 0;
    portalPlane(PORTAL_HALF, 6.48f, 6.48f, s0, w0);
    const float mid = portalVirtual(s0, s0, w0);
    CHECK(mid > 0.4f && mid < 0.6f && portalVirtual(s0 - w0 * 0.25f, s0, w0) > mid, "a soft edge where the portal begins, not a cut");
    // PORTAL's WIDTH and HEIGHT (the owner, 2026-12-14 evening): ptportalw / ptportalh, 30% to 100% in 10% steps
    CHECK(portalDialFromCfg(0.6f) == 0.6f && portalDialFromCfg(1.f) == 1.f && portalDialFromCfg(0.3f) == 0.3f,
          "ptportalw / ptportalh read back as saved (one decimal)");
    CHECK(portalDialFromCfg(0.1f) == 1.f && portalDialFromCfg(2.f) == 1.f && portalDialFromCfg(g_ptNaN / g_ptNaN) == 1.f,
          "a bad dial (or none: an older settings.cfg) reads as 100%, the default");
    float d = 1.f;
    int downs = 0;
    while (d > 0.301f && downs < 20) { d = portalDialStep(d, false); ++downs; }
    CHECK(downs == 7 && portalDialStep(d, false) == 0.3f && portalDialStep(0.9f, true) == 1.f && portalDialStep(1.f, true) == 1.f,
          "the dials step 10% at a time between 30% and 100%");
    float hw = 1, top = 1;
    portalWindow(1.f, 1.f, 2.5f, 4.2f, hw, top);
    const bool open = hw <= 0.f && top <= 0.f;
    portalWindow(0.5f, 0.6f, 2.5f, 4.2f, hw, top);
    CHECK(open && std::fabs(hw - 1.25f) < 1e-4f && std::fabs(top - 2.52f) < 1e-4f,
          "100% leaves the window open (PORTAL as before); 50% x 60%: 1.25 m each side of the middle, 2.52 m up from the floor");
    CHECK(portalWindowShare(0.f, 1.f, hw, top, 0.12f) == 1.f && portalWindowShare(2.f, 1.f, hw, top, 0.12f) == 0.f &&
          portalWindowShare(0.f, 3.f, hw, top, 0.12f) == 0.f && portalWindowShare(0.f, 1.f, 0.f, 0.f, 0.12f) == 1.f,
          "inside the window the game, outside it your room; an open window hides nothing");
    const float e = portalWindowShare(hw, 1.f, hw, top, 0.12f);
    CHECK(e > 0.4f && e < 0.6f, "the window's edge is soft");
}

// THE WRIST MEETS THE ARM (astrobleem's issue #36): his seeded bot rally (rngSeed 0x12345, players 0 and 1 bots, 90 Hz),
// player 0 as the HOPLITE, build 4, the STRIKER's rigid cuff, both bodies, from before the throw at tick 757 through its
// full extension (762) and the recovery: the drawn gauntlet on the forearm's end, its cuff along the forearm, the wrist
// bent no further than kWristBendMost once the ball has left it, nothing moved while the ball is held, never a jump
static float dot4(const Quat& a, const Quat& b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
static void wristMeetsArmTests(const std::vector<CollisionTri>& tris) {
    std::printf("[avatar: THE WRIST MEETS THE ARM (issue #36), the bot's throw]\n");
    int hop = 0;
    for (int i = 0; i < avatar::presetCount(); ++i) if (!std::strcmp(avatar::presetName(i), "HOPLITE")) hop = i;
    auto ang = [](Vec3 a, Vec3 b) { return rad2deg(std::acos(clampf(dot(normalize(a), normalize(b)), -1.f, 1.f))); };
    auto mir = [](Vec3 v, int h) { return h == 0 ? Vec3{-v.x, v.y, v.z} : v; };
    for (int body = 0; body < 2; ++body) {
        Game g;
        g.setArena(tris);
        g.rngSeed(0x12345);
        g.tun.returnsHoming = false;   // (the throw at tick 757 as these bots played it: STRAIGHT returns, before 0.3.32)
        g.resetWithBots(3u);
        AvatarDesc d = avatar::preset(hop);
        d.build = 4; d.body = (uint8_t)body; d.gauntlet = 0;
        avatar::RigState st;
        PlayerInput in[4] = {};
        float stockGap = 0, drawnGap = 0, stockCuff = 0, cuffMost = 0, bendFree = 0, heldMoved = 0, fastest = 0, unmovedOff = 0;
        Vec3 last[2];
        int thrown = -1, by = 0;
        for (int t = 0; t <= 800; ++t) {
            const int held = g.pl[0].ball.state == BallState::Held ? g.pl[0].ball.heldHand : -1;
            g.step(1.f / 90.f, in);
            for (const GameEvent& e : g.events)
                if (e.type == EventType::Throw && e.player == 0 && t > 740) { thrown = t; by = held == 1; }
            if (t < 540) continue;
            PlayerInput p = in[0];
            p.avatar = d;
            // (the bots' calmer hands, 2026-12-26, no longer throw themselves this far out: the same throw, its hand 10 cm
            // further from its shoulder at full extension, out in 5 ticks and back in 12, as far as the issue's was)
            if (thrown >= 0 && t - thrown < 17) {
                const int n = t - thrown;
                const float out = n < 5 ? 0.5f - 0.5f * std::cos(n * kPi / 5.f) : 0.5f + 0.5f * std::cos((n - 5) * kPi / 12.f);
                p.hand[by].grip.p += normalize(p.hand[by].grip.p - (p.head.p - Vec3{0, 0.27f, 0})) * (0.10f * out);
            }
            for (int k = 0; k < 2; ++k) p.hand[k].holding = g.pl[0].ball.state == BallState::Held && g.pl[0].ball.heldHand == k;
            avatar::stepRig(st, p, d, t / 90.0);
            const avatar::Rig r = avatar::solveRig(p, d, &st);
            avatar::noteArms(st, r, p);
            if (t < 740) continue;
            for (int h = 0; h < 2; ++h) {
                if (!r.arm[h]) continue;
                const Quat gq = p.hand[h].grip.q;
                const Vec3 fore = r.fore[h].a - r.fore[h].b;
                const Pose hp = avatar::handPose(st, h, 0), cb = avatar::cuffBendFor(st, h, 0, true);
                const Vec3 at = mir(st.foreEnd[h], h);
                const Vec3 line = avatar::cuffPose(false).q.rotate(avatar::cuffRingAxis(0));
                const Vec3 moved = p.hand[h].grip.transform(mir(hp.transform(at), h));
                stockGap = std::max(stockGap, r.reachGap[h]);
                drawnGap = std::max(drawnGap, length(moved - r.fore[h].b));
                // (the cuff's fit, kStraightWrist, the line it was built along: ARM GAP turned it back onto the forearm,
                // its rims' line left where the fit puts it, as THE WRIST BENDS had it)
                const Vec3 fit = normalize(avatar::kStraightWrist);
                stockCuff = std::max(stockCuff, ang(gq.rotate(mir(avatar::cuffBend(st, h).q.rotate(fit), h)), fore));
                cuffMost = std::max(cuffMost, ang(gq.rotate(mir(hp.q.rotate(cb.q.rotate(fit)), h)), fore));
                const Pose c0 = avatar::cuffBendFor(st, h, 0, false), c1 = avatar::cuffBend(st, h);
                unmovedOff = std::max(unmovedOff, length(c0.p - c1.p) + std::fabs(1.f - std::fabs(dot4(c0.q, c1.q))));
                if (st.freeWeight[h] >= 1.f) bendFree = std::max(bendFree, ang(gq.rotate(mir(hp.q.rotate(line), h)), fore));
                if (p.hand[h].holding) heldMoved = std::max(heldMoved, length(hp.p) + std::fabs(1.f - std::fabs(hp.q.w)));
                // (how fast the fix alone moves the fist: the hand drawn against the hand held)
                const Vec3 fist = gq.rotate(mir(hp.transform(Vec3{0, 0, -0.05f}) - Vec3{0, 0, -0.05f}, h));
                if (t > 740) fastest = std::max(fastest, length(fist - last[h]) * 90.f);
                last[h] = fist;
            }
        }
        std::printf("       (body %d: the forearm %.0f mm short at most, drawn %.1f; the cuff %.1f deg off the forearm, now %.1f; "
                    "the wrist bent %.1f deg at most once free; the fix moves the fist %.2f m/s at most)\n",
                    body, stockGap * 1000, drawnGap * 1000, stockCuff, cuffMost, bendFree, fastest);
        CHECK(thrown >= 0, "the bot throws in that rally");
        CHECK(stockGap > 0.10f, body ? "the bot's throw (feminine): its forearm falls short of the grip (the issue's gap)"
                                     : "the bot's throw (masculine): its forearm falls short of the grip (the issue's gap)");
        CHECK(drawnGap < 0.002f, body ? "...the gauntlet drawn on the forearm's end, no gap (feminine)" : "...the gauntlet drawn on the forearm's end, no gap (masculine)");
        CHECK(cuffMost < 1.f, body ? "...the cuff's fit along the forearm, the hand moved (feminine)"
                                   : "...the cuff's fit along the forearm, the hand moved (masculine)");
        CHECK(unmovedOff < 1e-5f, body ? "...unmoved (your reflection), the cuff turned exactly as THE WRIST BENDS turned it (feminine)"
                                       : "...unmoved (your reflection), the cuff turned exactly as THE WRIST BENDS turned it (masculine)");
        CHECK(bendFree <= avatar::kWristBendMost + 0.5f, body ? "...the wrist bent no further than kWristBendMost once the ball is gone (feminine)"
                                                              : "...the wrist bent no further than kWristBendMost once the ball is gone (masculine)");
        CHECK(heldMoved < 1e-5f, body ? "...nothing moved while the hand holds the ball (feminine)" : "...nothing moved while the hand holds the ball (masculine)");
        CHECK(fastest < 6.f, body ? "...never a jump: the fix moves the fist under 6 m/s (feminine)" : "...never a jump: the fix moves the fist under 6 m/s (masculine)");
    }
    {   // a hand within reach and a wrist not bent far: drawn exactly as before
        avatar::RigState st;
        PlayerInput in;
        in.headTracked = true;
        in.head = {Quat{}, {0, 1.65f, 0}};
        for (int h = 0; h < 2; ++h) { in.hand[h].tracked = true; in.hand[h].grip = {Quat{}, {h ? 0.25f : -0.25f, 1.15f, -0.35f}}; }
        for (int i = 0; i < 180; ++i) {
            avatar::stepRig(st, in, in.avatar, i / 90.0);
            avatar::noteArms(st, avatar::solveRig(in, in.avatar, &st), in);
        }
        const Pose hp = avatar::handPose(st, 1, 0);
        CHECK(length(hp.p) < 1e-4f && std::fabs(hp.q.w) > 1.f - 1e-6f, "a hand at ready within reach: the gauntlet drawn where it was");
    }
}

// OFF ITS OWN SHIELD, THE ARM COVERS THE GAP, HANDS OUT OF THE BODY (0.3.33; the owner's recorded matches measured, 2026-12-27)
static void testArmsAndShield() {
    std::printf("[avatar: the arm off its own shield, the gap at the glove covered, hands out of the body]\n");
    avatar::RigTuning& T = avatar::rigTuning();
    const avatar::RigTuning keep = T;
    Game g;
    g.setArena({});
    AvatarDesc d;
    PlayerInput base;
    base.headTracked = true;
    base.head = {Quat{}, {0, 1.65f, 0}};
    base.avatar = d;
    for (int k = 0; k < 2; ++k) {
        base.hand[k].tracked = true;
        base.hand[k].grip = {Quat{}, {k ? 0.25f : -0.25f, 1.25f, -0.35f}};
    }
    auto through = [&](const avatar::RigState& st, const avatar::Rig& r, const PlayerInput& in, int h) {
        const Pose pane = in.hand[h].grip * st.pane[h].at;
        const Quat iq = pane.q.conj();
        const Vec3 a = iq.rotate(r.fore[h].a - pane.p), b = iq.rotate(r.fore[h].b - pane.p);
        if (a.y * b.y >= 0.f) return false;
        const Vec3 c = lerp(a, b, a.y / (a.y - b.y));
        return std::fabs(c.x) <= st.pane[h].hx && std::fabs(c.z) <= st.pane[h].hz;
    };
    auto settle = [&](const PlayerInput& in, bool up, avatar::RigState& st) {
        avatar::Rig r;
        for (int i = 0; i < 90; ++i) {
            for (int h = 0; h < 2; ++h) st.pane[h] = {up, up, g.shieldLocal(h), g.tun.shieldHalfNow().x, g.tun.shieldHalfNow().z};
            avatar::stepRig(st, in, d, 20.0 + i / 90.0);
            r = avatar::solveRig(in, d, &st);
            avatar::noteArms(st, r, in);
        }
        return r;
    };
    int was = 0, now = 0, deeper = 0, moved = 0, tried = 0;
    for (int yaw = -80; yaw <= 80; yaw += 20)
        for (int pitch = -80; pitch <= 80; pitch += 20)
            for (int h = 0; h < 2; ++h) {
                PlayerInput in = base;
                in.hand[h].grip.q = Quat::axisAngle({0, 1, 0}, deg2rad((float)yaw)) * Quat::axisAngle({1, 0, 0}, deg2rad((float)pitch));
                T.shieldClear = false;
                avatar::RigState s0, s1, s2;
                const avatar::Rig r0 = settle(in, true, s0);
                T.shieldClear = true;
                const avatar::Rig r1 = settle(in, true, s1), r2 = settle(in, false, s2);
                ++tried;
                const bool t0 = through(s0, r0, in, h), t1 = through(s1, r1, in, h);
                was += t0;
                now += t1;
                if (avatar::armInBody(r1, d, h) > std::max(0.02f, avatar::armInBody(r0, d, h) + 0.01f)) ++deeper;
                if (length(r2.upper[h].b - r0.upper[h].b) > 1e-5f || (!t0 && length(r1.upper[h].b - r0.upper[h].b) > 0.03f)) ++moved;
            }
    std::printf("  %d wrists tried with the shield up: the forearm through it in %d, now %d\n", tried, was, now);
    CHECK(was >= 10 && now < was, "a raised shield: the forearm goes through it less often (the rest: AROUND THE ARM, drawn)");
    CHECK(deeper == 0, "...the arm no deeper in the body for it");
    CHECK(moved == 0, "...and an arm that was clear of it, or with no shield up, drawn as before");

    // a hand holding the ball far out of reach: the forearm drawn right to the glove, wherever the glove is drawn
    PlayerInput far = base;
    far.hand[1].grip.p = {0.30f, 1.40f, -0.72f};
    far.hand[1].holding = true;
    avatar::RigState st;
    float worst = 0.f, bare = 0.f;
    PlayerInput in = base;
    in.hand[1].holding = true;
    for (int i = 0; i < 60; ++i) {
        in.hand[1].grip.p = lerp(base.hand[1].grip.p, far.hand[1].grip.p, std::min(1.f, i / 9.f));
        avatar::stepRig(st, in, d, 40.0 + i / 90.0);
        const avatar::Rig r = avatar::solveRig(in, d, &st);
        avatar::noteArms(st, r, in);
        const Vec3 glove = r.wrist[1] + in.hand[1].grip.q.rotate(st.handShift[1]);
        worst = std::max(worst, length(glove - r.fore[1].b));
        bare = std::max(bare, length(glove - r.foreShort[1]));
    }
    std::printf("  a fast reach with the ball: a gap of up to %.1f cm at the glove, now %.2f\n", bare * 100, worst * 100);
    CHECK(bare > 0.03f && worst < 0.002f, "the gap at a hand that holds the ball: covered by the arm, every frame");

    // a hand resting in the waist: drawn outside it, slowly; never the one with the ball or the shield; not one that is clear
    PlayerInput rest = base;
    rest.hand[0].grip.p = {-0.05f, 1.05f, -0.02f};
    avatar::RigState so;
    PlayerInput out = rest;
    float step = 0.f;
    for (int i = 0; i < 60; ++i) {
        avatar::stepRig(so, rest, d, 60.0 + i / 90.0);
        const PlayerInput n = avatar::handsOutOfBody(rest, so, 60.0 + i / 90.0);
        if (i > 0) step = std::max(step, length(n.hand[0].grip.p - out.hand[0].grip.p));
        out = n;
    }
    const float by = length(out.hand[0].grip.p - rest.hand[0].grip.p);
    std::printf("  a hand resting in the waist: drawn %.1f cm out\n", by * 100);
    CHECK(by > 0.02f && by <= avatar::kOutMost + 1e-4f && step <= avatar::kOutSpeed / 90.f + 1e-4f,
          "a hand inside the body: drawn moved out of it, no further than kOutMost, no faster than kOutSpeed");
    CHECK(length(out.hand[1].grip.p - rest.hand[1].grip.p) < 1e-6f, "...the other, clear of the body, where it is");
    rest.hand[0].holding = true;
    CHECK(length(avatar::handsOutOfBody(rest, so, 60.8).hand[0].grip.p - rest.hand[0].grip.p) < 1e-6f,
          "...and at once where the game has it when it holds the ball");
    T = keep;
}

// THE CLASSIC HOLD'S FLOAT (held_trail.h): the held ball drawn trailing the hand as the original's does
static void testHeldTrail() {
    std::printf("the classic hold's float:\n");
    const Vec3 hold{0.017f, -0.113f, -0.130f};
    const Quat q = Quat::axisAngle(normalize(Vec3{0.3f, 1, 0.2f}), 1.1f);
    for (float hz : {72.f, 90.f, 120.f}) {
        HeldTrail t;
        const float dt = 1.f / hz;
        const Vec3 v{2.f, 0, 0};
        Vec3 p{0, 1, 0};
        t.step({q, p}, hold, 1, dt);
        const bool starts = length(t.off) < 1e-6f;
        for (int i = 0; i < int(hz * 0.6f); ++i) { p += v * dt; t.step({q, p}, hold, 1, dt); }
        const Vec3 w = q.rotate(t.off);   // (in the world: straight behind the move)
        std::printf("       (%.0f a second, 2 m/s: %.2f cm behind)\n", hz, -w.x * 100);
        CHECK(starts && std::fabs(w.x + 2.f * HeldTrail::kDelay) < 0.001f && std::fabs(w.y) < 0.001f && std::fabs(w.z) < 0.001f,
              "a hand moving at 2 m/s has its ball 4.3 cm behind, whatever the headset's rate, starting from none");
        for (int i = 0; i < int(hz * 0.6f); ++i) t.step({q, p}, hold, 1, dt);
        CHECK(length(t.off) < 0.0001f, "the hand still again, the ball is back in its place");
    }
    HeldTrail t;
    Vec3 p{0, 1, 0};
    for (int i = 0; i < 40; ++i) { p += Vec3{0, 0, 0.03f}; t.step({q, p}, hold, 1, 1 / 90.f); }
    t.step({q, p + Vec3{3, 0, 0}}, hold, 1, 1 / 90.f);
    CHECK(length(t.off) < 1e-6f, "moved to another place, the ball goes along at once");
    for (int i = 0; i < 40; ++i) { p += Vec3{0, 0, 0.03f}; t.step({q, p}, hold, 1, 1 / 90.f); }
    t.step({q, p}, hold, 0, 1 / 90.f);
    CHECK(length(t.off) < 1e-6f, "the other hand's ball starts in its place");
    float worst = 0;
    for (int i = 0; i < 200000; ++i) { t.step({q, p}, hold, 0, 1 / 72.f); worst = std::max(worst, length(t.off)); }   // (46 minutes)
    p += Vec3{0.02f, 0, 0};
    t.step({q, p}, hold, 0, 1 / 72.f);
    CHECK(worst < 1e-4f && length(t.off) > 0.001f && length(t.off) < 0.02f, "held a long time, it still trails as it did");
    t.step({q, p + Vec3{0.1f, 0, 0}}, hold, 0, 0.5f);
    CHECK(length(t.off) < 0.13f, "a long frame doesn't throw it past its place");
}

// LOOKING STRAIGHT UP OR DOWN (the owner's bug report, 2026-12-28: "BANDANA FLIPS AT HIGHSPEED WHEN NECK IS BENT"): the
// level facing the body and the hanging hair go by never turns round there, and up to 60 degrees of nod it is the nose's own
static void testLevelFacing() {
    std::printf("== looking straight up or down: the body and the hair keep their facing\n");
    float worst = 0, off = 0, body = 0;
    for (float yaw : {0.f, 70.f, 180.f, -130.f}) for (float roll : {0.f, 25.f, -25.f}) {
        Vec3 prev{}, prevB{};
        for (int k = -1200; k <= 1200; ++k) {   // a tenth of a degree at a time, from 120 down to 120 up
            const float pitch = k * 0.1f;
            const Quat q = Quat::axisAngle({0, 1, 0}, deg2rad(yaw)) * Quat::axisAngle({1, 0, 0}, deg2rad(pitch)) * Quat::axisAngle({0, 0, 1}, deg2rad(roll));
            const Vec3 f = avatar::levelFacing(q);
            if (k > -1200) worst = std::max(worst, length(f - prev));
            prev = f;
            Vec3 nose = q.rotate({0, 0, -1});
            nose.y = 0;
            if (std::fabs(pitch) < 59.f) off = std::max(off, length(normalize(nose) - f));
            if (k % 5) continue;   // (the drawn body, half a degree at a time)
            PlayerInput in;
            in.headTracked = true;
            in.head = {q, {0, 1.6f, 0}};
            const avatar::Rig r = avatar::solveRig(in, in.avatar);
            const Vec3 b = r.torso.q.rotate({0, 0, -1});
            if (k > -1200) body = std::max(body, length(b - prevB));
            prevB = b;
        }
    }
    std::printf("       (the biggest step in 0.1 degrees of nod: %.2f degrees; the body's in 0.5: %.2f)\n", worst * 57.2958f, body * 57.2958f);
    CHECK(worst < deg2rad(1.f), "nodding through straight up and straight down, the facing never turns round");
    CHECK(off < 1e-4f, "up to 60 degrees of nod it is the nose's own, as ever");
    CHECK(body < deg2rad(5.f), "nor does the drawn body");
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);   // (unbuffered: a crash shows where it stopped)
    const char* col = argc > 1 ? argv[1] : "app/assets/arena.col";
    auto tris = loadCol(col);
    std::printf("loaded %zu collision tris\n", tris.size());
    CHECK(tris.size() > 100, "arena collision loaded");
    {   // THE BOTS' HANDS CALM (the owner, 2026-12-26): their to-and-fro of 4 to 10 mm, a hand a minute, bot against bot
        // (109 before, 31 after at UNBEATABLE; 42 to 112 and 14 to 31 over the levels, Basic and Advanced)
        Game g; g.setArena(tris); g.tun.advanced = true; g.tun.basicMatchTime = 0; g.tun.meetTime = 0;
        g.tun.botLevel = kBotLevels - 1; g.reset(true);
        g.pl[0].isBot = true; g.pl[0].botLevel = g.pl[1].botLevel = kBotLevels - 1; g.rngSeed(982u);
        struct Turn { float at = 0, last = 99.f; int dir = 0; } turn[2][2][3];
        int small = 0;
        PlayerInput in[2] = {{}, {}};
        for (int i = 0; i < 72 * 120; ++i) {
            for (int p = 0; p < 2; ++p) in[p] = g.pl[p].in;
            stepCopy(g, in);
            for (int p = 0; p < 2; ++p)
                for (int h = 0; h < 2; ++h) {
                    const Vec3 r = g.pl[p].in.hand[h].grip.p - g.pl[p].in.head.p;
                    const float at[3] = {r.x, r.y, r.z};
                    for (int k = 0; k < 3; ++k) {
                        Turn& t = turn[p][h][k];
                        const float d = at[k] - t.at;
                        if (t.dir != 0 && d * t.dir > 0) { t.last += std::fabs(d); t.at = at[k]; }
                        else if (std::fabs(d) > 0.004f) {
                            small += t.dir != 0 && t.last < 0.010f;
                            t.last = std::fabs(d); t.dir = d > 0 ? 1 : -1; t.at = at[k];
                        }
                    }
                }
        }
        std::printf("       UNBEATABLE against itself: a hand trembles %.0f times a minute\n", small / 8.0);
        CHECK(small / 8.0 < 60.0, "a bot's hands reach their place without trembling about it");
    }
    if (const char* m = std::getenv("PA_BOT_MEASURE")) {   // BOT IDLE MOTION (0.3.26): each level hit by a strong
        // player's throws, with its idle motion and without, over many seeds (PA_BOT_MEASURE=seeds; nothing else runs)
        const int seeds = std::max(1, std::atoi(m));
        std::printf("[measure: each level against a strong player, %d seeds x 72 and 90 Hz x 200 throws]\n", seeds);
        for (int adv = 0; adv < 2; ++adv)
            for (int level = 0; level < kBotLevels; ++level) {
                int hits[2] = {0, 0}, throws[2] = {0, 0};
                for (int idle = 0; idle < 2; ++idle) {
                    Game g; g.setArena(tris); g.tun.advanced = adv; g.tun.basicMatchTime = 0; g.tun.meetTime = 0;
                    g.tun.botLevel = level; g.tun.botIdle = idle == 1; g.reset(true);
                    for (int k = 0; k < seeds; ++k)
                        for (float hz : {72.f, 90.f}) {
                            Game g2 = g;
                            g2.rngSeed(0x9E3779B9u * (uint32_t)(k + 1) + 17u * (uint32_t)level);
                            const Attack a = attackBot(g2, 200, hz, 1000u + 7919u * (uint32_t)k);
                            hits[idle] += a.points; throws[idle] += a.throws;
                        }
                }
                std::printf("       %s level %d: without %d hits in %d throws (%.2f%%), with %d in %d (%.2f%%)\n",
                            adv ? "Advanced" : "Basic", level, hits[0], throws[0], 100.0 * hits[0] / std::max(1, throws[0]),
                            hits[1], throws[1], 100.0 * hits[1] / std::max(1, throws[1]));
            }
        return 0;
    }
    if (const char* m = std::getenv("PA_HOMING_MEASURE")) {   // RETURNS: HOMING (every 0.3.32 match from 2026-12-17): each
        // level against a strong player, STRAIGHT and HOMING, its own ball's hits, and ROOKIE against UNBEATABLE
        // (PA_HOMING_MEASURE=levels, e.g. 012345; a "b" or "a" in it: Basic or Advanced alone; nothing else runs)
        const bool onlyB = std::strchr(m, 'b') != nullptr, onlyA = std::strchr(m, 'a') != nullptr;
        for (int adv = 0; adv < 2; ++adv) {
            if ((adv && onlyB) || (!adv && onlyA)) continue;
            for (int level = 0; level < kBotLevels; ++level) {
                if (!std::strchr(m, '0' + level)) continue;
                int hits[2] = {0, 0}, own[2] = {0, 0}, strikes[2] = {0, 0}, blocks[2] = {0, 0}, bt[2] = {0, 0}, bp[2] = {0, 0};
                for (int hm = 0; hm < 2; ++hm) {
                    Game g; g.setArena(tris); g.tun.advanced = adv; g.tun.basicMatchTime = 0; g.tun.meetTime = 0;
                    g.tun.botLevel = level; g.tun.botIdle = false; g.tun.returnsHoming = hm == 1; g.reset(true);
                    for (uint32_t seed : {99u, 1234u, 777u})
                        for (float hz : {72.f, 90.f}) {
                            Game g2 = g;
                            const Attack a = attackBot(g2, 200, hz, seed);
                            hits[hm] += a.points; own[hm] += a.ownHits;
                            strikes[hm] += a.strikes; blocks[hm] += a.blocks + a.knuckles; bt[hm] += a.botThrows; bp[hm] += a.botPoints;
                        }
                }
                std::printf("       %s level %d: STRAIGHT hit %d in 1200 (%d by its own ball), HOMING %d (%d)\n",
                            adv ? "Advanced" : "Basic", level, hits[0], own[0], hits[1], own[1]);
                std::printf("         strikes on it %d / %d, its blocks %d / %d, its throws %d / %d, it scored %d / %d\n", strikes[0], strikes[1],
                            blocks[0], blocks[1], bt[0], bt[1], bp[0], bp[1]);
            }
            for (int hm = 0; hm < 2; ++hm) {
                Game g; g.setArena(tris); g.tun.advanced = adv; g.tun.returnsHoming = hm == 1; g.reset(true);
                g.pl[0].isBot = true;
                g.pl[0].botLevel = 0; g.pl[1].botLevel = kBotLevels - 1;
                PlayerInput in[2] = {{}, {}};
                std::vector<GameEvent> log;
                run(g, in, 180.f, &log);
                int pts[2] = {0, 0}, ownH[2] = {0, 0};
                for (const GameEvent& e : log)
                    if (e.type == EventType::HitPlayer) { ++pts[(int)e.value & 1]; if (e.ball == e.player) ++ownH[e.player]; }
                std::printf("       %s %s: ROOKIE %d - %d UNBEATABLE (own-ball hits: ROOKIE %d, UNBEATABLE %d)\n", adv ? "Advanced" : "Basic",
                            hm ? "HOMING" : "STRAIGHT", pts[0], pts[1], ownH[0], ownH[1]);
            }
        }
        return 0;
    }
    if (const char* m = std::getenv("PA_STANDARD_MEASURE")) {   // STANDARD from 0.3.31 (the owner's save of 2026-12-13):
        // a strong player's throws at a level, 0.3.30's STANDARD, the new one, and 0.3.30's with each of its options
        // alone (PA_STANDARD_MEASURE=level, or level,which for one of them; nothing else runs)
        const int level = std::max(0, std::min(kBotLevels - 1, std::atoi(m)));
        const char* comma = std::strchr(m, ',');
        const int only = comma ? std::atoi(comma + 1) : -1;
        std::printf("[measure: level %d against a strong player, 3 seeds x 72 and 90 Hz x 200 throws]\n", level);
        const char* names[] = {"0.3.30's STANDARD", "the new STANDARD", "+ WALL GRIP", "+ BANK ASSIST MEDIUM", "+ CURVE ASSIST",
                               "+ AIM ASSIST LOW", "+ BALL GROWTH QUARTER", "+ NATURAL THROWS", "+ PUNCH RETURNS"};
        for (int adv = 0; adv < 2; ++adv)
            for (int v = 0; v < 9; ++v) {
                if (only >= 0 && v != only) continue;
                Game g; g.setArena(tris); g.tun.advanced = adv; g.tun.basicMatchTime = 0; g.tun.meetTime = 0;
                g.tun.botLevel = level; g.tun.botIdle = false;
                g.tun.setEffort(v == 1 ? Tunables::EFFORT_STANDARD : Tunables::EFFORT_LESSER);
                if (v != 1) g.tun.wallsLively = true;
                if (v == 2) g.tun.wallGrip = true;
                if (v == 3) g.tun.bankAssist = 2;
                if (v == 4) g.tun.curveAssist = true;
                if (v == 5) g.tun.aimAssist = 1;
                if (v == 6) g.tun.ballGrowth = 1;
                if (v == 7) g.tun.throwPower = 1;
                if (v == 8) g.tun.knuckleReturns = 1;
                g.reset(true);
                int hits = 0, throws = 0, punches = 0, bt = 0, ret = 0, ownHits = 0, grabs = 0, botPts = 0;
                int kt[7] = {}, kw[7] = {}, kh[7] = {}, kwh[7] = {}, kr[7] = {}, bw = 0, ohw = 0, how[7][4] = {};
                for (uint32_t seed : {99u, 1234u, 777u})
                    for (float hz : {72.f, 90.f}) {
                        Game g2 = g;
                        const Attack a = attackBot(g2, 200, hz, seed);
                        hits += a.points; throws += a.throws; punches += a.knuckles;
                        bt += a.botThrows; ret += a.ownReturns; ownHits += a.ownHits; grabs += a.grabs; botPts += a.botPoints;
                        for (int i = 0; i < 7; ++i) { kt[i] += a.kindThrown[i]; kw[i] += a.kindWall[i]; kh[i] += a.kindHits[i]; kwh[i] += a.kindWallHits[i]; kr[i] += a.kindReached[i]; for (int j = 0; j < 4; ++j) how[i][j] += a.kindHow[i][j]; }
                        bw += a.botWall; ohw += a.ownHitsWall;
                    }
                std::printf("       %s %s: %d hits in %d throws (%.1f%%), %d punches; its own: %d throws, %d points, %d came back, %d hit it, %d grabs\n",
                            adv ? "Advanced" : "Basic", names[v], hits, throws, 100.0 * hits / std::max(1, throws), punches, bt, botPts, ret, ownHits, grabs);
                int wT = 0, wH = 0, sT = 0, sH = 0;
                for (int i = 0; i < 7; ++i) { wT += kw[i]; wH += kwh[i]; sT += kt[i] - kw[i]; sH += kh[i] - kwh[i]; }
                std::printf("         the player's throws: %d touched a wall first (%d hits), %d straight (%d hits); by kind thrown/wall/reached/hits:", wT, wH, sT, sH);
                static const char* kn[7] = {"chest", "head", "hips", "side", "off-wall", "curved", "zone"};
                for (int i = 0; i < 7; ++i) std::printf(" %s %d/%d/%d/%d", kn[i], kt[i], kw[i], kr[i], kh[i]);
                std::printf("\n         met first, strike/shield/punch/catch:");
                for (int i = 0; i < 7; ++i) std::printf(" %s %d/%d/%d/%d", kn[i], how[i][0], how[i][1], how[i][2], how[i][3]);
                std::printf("\n         its own throws: %d touched a wall, its own ball hit it %d times (%d of them after a wall)\n", bw, ownHits, ohw);
            }
        return 0;
    }
    if (const char* m = std::getenv("PA_BLOCK_MEASURE")) {   // how the bots block (0.3.27; the owner, 2026-11-27: "they need to
        // pivot and reach"): UNBEATABLE attacking PRO, ALL-STAR and UNBEATABLE defenders, PA_BLOCK_MEASURE=seeds x 2 minutes,
        // Basic and Advanced. At each block: how far the arm reaches (wrist to shoulder, of the most it reaches), how far
        // the body has moved from where it stands, how far it has turned; and over the matches blocks, hits, strikes
        const int seeds = std::max(1, std::atoi(m));
        std::printf("[measure: the bots' blocks, %d seeds x 2 minutes]\n", seeds);
        for (int adv = 0; adv < 2; ++adv)
            for (int def : {2, 3, kBotLevels - 1}) {
                int blocks = 0, hits = 0, strikes = 0, full = 0, still = 0, planned = 0;
                double ext = 0, moved = 0, turn = 0;
                for (int k = 0; k < seeds; ++k) {
                    Game g; g.setArena(tris); g.tun.advanced = adv; g.tun.basicMatchTime = 0; g.tun.meetTime = 0;
                    g.tun.botLevel = kBotLevels - 1; g.tun.botIdle = false; g.reset(true);
                    g.pl[0].isBot = true; g.pl[0].botLevel = def;
                    g.rngSeed(0x85EBCA6Bu * (uint32_t)(k + 1) + 17u * (uint32_t)def + 1000u * (uint32_t)adv);
                    PlayerInput in[2] = {{}, {}};
                    for (int i = 0; i < 72 * 120; ++i) {
                        PlayerInput tmp[2] = {in[0], in[1]};
                        g.step(1.f / 72, tmp);
                        for (const GameEvent& e : g.events) {
                            hits += e.type == EventType::HitPlayer && e.player == 0;
                            strikes += e.type == EventType::Strike && e.player == 0 && e.ball == 1;
                            if ((e.type == EventType::ShieldBlock || e.type == EventType::KnuckleBlock) && e.player == 0 && e.hand >= 0) {
                                const PlayerState& s = g.pl[0];
                                const Pose grip{s.botHandQ[e.hand], s.botHand[e.hand]};
                                const float x = length(g.botWrist(e.hand, grip) - g.botShoulder(0, e.hand)) / g.tun.botArm;
                                ++blocks; ext += x; full += x > 0.9f;
                                const Vec3 b{s.botBody.x, 0, s.botBody.z};
                                moved += length(b); still += length(b) < 0.05f;
                                for (const PlayerState::BotRead& rd : s.botRead)
                                    if (rd.hand == e.hand && (rd.plan == BOT_SHIELD || rd.plan == BOT_KNUCKLE)) { ++planned; break; }
                                turn += std::fabs(s.botTurn) * 57.2958f;   // (its shoulders' turn as drawn)
                            }
                        }
                    }
                }
                std::printf("       %s, UNBEATABLE attacking %s: %d blocks (arm %.0f%% of its reach on average, %.0f%% of them past "
                            "90%%; the body %.0f cm moved, %.0f%% of them standing still; turned %.0f deg), %d hits, %d strikes\n",
                            adv ? "Advanced" : "Basic", botSkill(def).name, blocks, 100.0 * ext / std::max(1, blocks),
                            100.0 * full / std::max(1, blocks), 100.0 * moved / std::max(1, blocks), 100.0 * still / std::max(1, blocks),
                            turn / std::max(1, blocks), hits, strikes);
                std::printf("         (%d of the blocks planned, the rest a hand in its guard where the ball came)\n", planned);
            }
        return 0;
    }
    if (const char* m = std::getenv("PA_SHAPE_MEASURE")) {   // the shapes of the bots' throws (SPEKKIOCT, 2026-12-01: they
        // "do not hit the walls and do curve shots as often or frequently as humans do"): each level throwing at a bot of
        // its own level (and at a player standing still), PA_SHAPE_MEASURE=seeds x 2 minutes; nothing else runs. Each
        // throw: straight, curved (spun as it left the hand), off a wall or the floor (bounced on its way), or both; and
        // what it did: a point, a strike, blocked
        const int seeds = std::max(1, std::atoi(m));
        std::printf("[measure: the shapes of the bots' throws, %d seeds x 2 minutes]\n", seeds);
        for (int vsStill = 0; vsStill < 2; ++vsStill)
            for (int lv = 0; lv < kBotLevels; ++lv) {
                int n[5] = {}, pts[5] = {}, str[5] = {}, blk[5] = {};   // straight, curved, off a wall, the floor, the ceiling
                for (int k = 0; k < seeds; ++k) {
                    Game g; g.setArena(tris); g.tun.basicMatchTime = 0; g.tun.meetTime = 0;
                    g.tun.botLevel = lv; g.tun.botIdle = false; g.reset(true);
                    if (!vsStill) { g.pl[0].isBot = true; g.pl[0].botLevel = lv; }
                    g.rngSeed(0x27D4EB2Fu * (uint32_t)(k + 1) + 131u * (uint32_t)lv + 7u * (uint32_t)vsStill);
                    PlayerInput in[2] = {vsStill ? standing(g, 0) : PlayerInput{}, {}};
                    bool flying = false, curved = false, wall = false, flo = false, ceil = false, hit = false, strike = false, block = false;
                    Vec3 lastVel;
                    auto finish = [&]() {   // (a throw counts under each way it went: curved and off a wall, both)
                        const bool f[5] = {!curved && !wall && !flo && !ceil, curved, wall, flo, ceil};
                        for (int c = 0; c < 5; ++c)
                            if (f[c]) { ++n[c]; pts[c] += hit; str[c] += strike; blk[c] += block; }
                        flying = curved = wall = flo = ceil = hit = strike = block = false;
                    };
                    for (int i = 0; i < 72 * 120; ++i) {
                        in[0].buttonA = vsStill && (g.match == MatchState::MatchSummary || g.match == MatchState::RoundSummary);
                        PlayerInput tmp[2] = {in[0], in[1]};
                        g.step(1.f / 72, tmp);
                        const Ball& b = g.pl[1].ball;
                        for (const GameEvent& e : g.events) {
                            if (e.type == EventType::Throw && e.player == 1) {
                                if (flying) finish();
                                flying = true;
                                curved = length(b.spin) > 3.f;
                                lastVel = b.vel;
                            }
                            if (!flying) continue;
                            hit |= e.type == EventType::HitPlayer && e.player == 0 && e.ball == 1;
                            strike |= e.type == EventType::Strike && e.player == 0 && e.ball == 1;
                            block |= (e.type == EventType::ShieldBlock || e.type == EventType::KnuckleBlock) && e.player == 0 && e.ball == 1;
                        }
                        if (flying && b.state == BallState::Flying && !block) {   // (where it turned: a wall, the floor, the ceiling)
                            if (lastVel.y > 0.5f && b.vel.y < -0.5f && b.pos.y > 3.f) ceil = true;
                            if (lastVel.y < -0.5f && b.vel.y > 0.5f && b.pos.y < 0.6f) flo = true;
                            if (lastVel.z * b.vel.z < -0.25f && std::fabs(b.pos.z) > 2.f) wall = true;
                            lastVel = b.vel;
                        }
                        if (flying && b.state != BallState::Flying) finish();
                    }
                }
                // (a throw counts under each way it went, so curved and off a wall is in both)
                std::printf("       %-10s %s:", botSkill(lv).name, vsStill ? "at a player standing still" : "against its own level");
                static const char* kWay[5] = {"straight", "curved", "off a wall", "off the floor", "off the ceiling"};
                for (int c = 0; c < 5; ++c)
                    std::printf(" %s %d (%d points, %d strikes, %d blocked)%s", kWay[c], n[c], pts[c], str[c], blk[c], c < 4 ? "," : "\n");
            }
        return 0;
    }
    if (const char* m = std::getenv("PA_STRIKE_MEASURE")) {   // the hunting bots' strikes (0.3.27, STRIKE BY TOUCH): CHAMPION
        // and UNBEATABLE attacking a defending bot (ALL-STAR, which doesn't hunt, and UNBEATABLE), PA_STRIKE_MEASURE=seeds x
        // 2 minutes each; nothing else runs. Strikes on the defender per strike throw (under 3 strikes held), and hits
        const int seeds = std::max(1, std::atoi(m));
        std::printf("[measure: strikes by the hunting bots against a defending bot, %d seeds x 2 minutes]\n", seeds);
        for (int adv = 0; adv < 2; ++adv)
            for (int att : {kBotLevels - 2, kBotLevels - 1})
                for (int def : {3, kBotLevels - 1}) {
                    int tries = 0, strikes = 0, hits = 0, back = 0;
                    for (int k = 0; k < seeds; ++k) {
                        Game g; g.setArena(tris); g.tun.advanced = adv; g.tun.basicMatchTime = 0; g.tun.meetTime = 0;
                        g.tun.botLevel = att; g.tun.botIdle = false; g.reset(true);
                        g.pl[0].isBot = true; g.pl[0].botLevel = def;
                        g.rngSeed(0x9E3779B9u * (uint32_t)(k + 1) + 31u * (uint32_t)(att * 8 + def));
                        PlayerInput in[2] = {{}, {}};
                        for (int i = 0; i < 72 * 120; ++i) {
                            const int held = g.strikesHeld(1);
                            PlayerInput tmp[2] = {in[0], in[1]};
                            g.step(1.f / 72, tmp);
                            for (const GameEvent& e : g.events) {
                                if (e.type == EventType::Throw && e.player == 1 && held < 3 && g.pl[1].botIntent == 0) ++tries;
                                if (e.type == EventType::Strike && e.player == 0 && e.ball == 1) ++strikes;
                                if (e.type == EventType::Strike && e.player == 1 && e.ball == 0) ++back;
                                hits += e.type == EventType::HitPlayer && e.player == 0;
                            }
                        }
                    }
                    std::printf("       %s, %s attacking %s: %d strikes from %d strike throws (%.1f%%), %d hits; the defender's strikes %d\n",
                                adv ? "Advanced" : "Basic", botSkill(att).name, botSkill(def).name, strikes, tries,
                                100.0 * strikes / std::max(1, tries), hits, back);
                }
        return 0;
    }

    {   // PIVOT AND REACH (0.3.27): a bot turns into the balls it blocks (drawn: its head and chest), its rules' facing
        // never (turned by the rules, four AMATEUR bots in FOUR CORNERS scored nothing)
        std::printf("[pivot and reach]\n");
        Game g; g.setArena(tris); g.tun.basicMatchTime = 0; g.tun.meetTime = 0;
        g.tun.botLevel = kBotLevels - 1; g.tun.botIdle = false; g.reset(true);
        g.pl[0].isBot = true;
        g.rngSeed(0x2545F491u);
        PlayerInput in[2] = {{}, {}};
        int blocks = 0, turned = 0;
        float most = 0, ruleTurn = 0;
        for (int i = 0; i < 72 * 60; ++i) {
            PlayerInput tmp[2] = {in[0], in[1]};
            g.step(1.f / 72, tmp);
            for (int p = 0; p < 2; ++p) {   // (its rules' facing: as it faces the court, never the drawn turn)
                const Vec3 f = g.botFacing(p).rotate({0, 0, -1}), u = g.botFacingAt(p, 0.f).rotate({0, 0, -1});
                ruleTurn = std::max(ruleTurn, std::fabs(std::atan2(f.x * u.z - f.z * u.x, f.x * u.x + f.z * u.z)));
                most = std::max(most, std::fabs(g.pl[p].botTurn));
            }
            for (const GameEvent& e : g.events)
                if ((e.type == EventType::ShieldBlock || e.type == EventType::KnuckleBlock) && e.player >= 0 && e.player < 2) {
                    ++blocks;
                    turned += std::fabs(g.pl[e.player].botTurn) > 0.12f;
                }
        }
        std::printf("       two UNBEATABLE bots, 1 min: %d blocks, %d of them turned 7 degrees or more into it; the most %.0f degrees\n",
                    blocks, turned, most * 57.3f);
        CHECK(blocks > 10 && turned * 2 > blocks && most <= 0.53f, "PIVOT AND REACH: the bots turn into most balls they block, 30 degrees at most");
        CHECK(ruleTurn < 1e-3f, "PIVOT AND REACH: the turn is drawn only: the rules' facing never turns");
    }
    {
        std::printf("[match start]\n");
        Game g; g.setArena(tris); g.reset(true);
        PlayerInput in[2] = {standing(g, 0), {}};
        run(g, in, 0.1f);
        CHECK(g.match == MatchState::Countdown, "countdown begins");
        run(g, in, 3.5f);
        CHECK(g.match == MatchState::InProgress, "match in progress after countdown");
        CHECK(std::fabs(g.roundClock - (180.f - 3.5f + 3.0f + 0.1f)) < 1.0f || g.roundClock > 170.f, "Basic: 3 minute match clock");
        CHECK(length(g.pl[0].ball.pos - g.idlePoint(0)) < 0.05f, "idle ball held by damped spring");
    }
    {
        std::printf("[fist bump start (two people)]\n");
        Game g; g.setArena(tris); g.reset(false);
        PlayerInput in[2] = {standing(g, 0), standing(g, 1)};
        run(g, in, 0.1f);
        CHECK(g.match == MatchState::Meet, "two people meet in the centre before the match");
        // the fronts of the two visible fists 2 cm apart, as players bump in the headset (the grips are ~15 cm apart;
        // the first version measured the grips, the second a point 13.7 cm out, past the real knuckles)
        auto placeFist = [&](PlayerInput& pi, const Vec3& at) {
            pi.hand[1].grip.p = at - pi.hand[1].grip.q.rotate(g.tun.fistFront);
        };
        in[0].hand[1].trigger = 0.3f; placeFist(in[0], {-0.01f, 1.2f, 0.f});
        in[1].hand[1].trigger = 0.3f; placeFist(in[1], {0.01f, 1.2f, 0.f});
        CHECK(length(in[0].hand[1].grip.p - in[1].hand[1].grip.p) > 0.12f, "(test setup: fists front to front, grips 15 cm apart)");
        run(g, in, 0.2f);
        CHECK(g.match == MatchState::Meet, "fists together, neither trigger pulled: no bump");
        // the meeting point (owner, 2026-10-28): one offers, the other meets it there
        placeFist(in[0], {-0.30f, 1.2f, 0.f});
        in[1].hand[1].trigger = 1;   // orange offers: a closed fist held in its ring
        run(g, in, 0.3f);
        CHECK(g.meetLit(1, 1) && !g.meetLit(0, 1) && g.match == MatchState::Meet, "a closed fist in its ring lights it; nothing yet");
        std::vector<GameEvent> log;
        placeFist(in[0], {-0.01f, 1.2f, 0.f});   // blue meets it (trigger half pulled: one trigger held is enough)
        run(g, in, 0.05f, &log);
        CHECK(hasEvent(log, EventType::FistBump) && g.match == MatchState::Meet, "fist bump (one trigger held): confirmed first (buzz, sound)");
        log.clear();
        run(g, in, g.tun.bumpPause + 0.05f, &log);
        int bumps = 0;
        for (const GameEvent& e : log) bumps += e.type == EventType::FistBump;
        CHECK(g.match == MatchState::Countdown && bumps == 0, "... then the countdown, once (holding the fists together does not repeat it)");
        bool named = true;
        for (int t = 0; t <= (int)EventType::LeadChange; ++t) named &= std::strcmp(eventName((EventType)t), "?") != 0;
        CHECK(named, "every event has a name (logs and sounds read it: a missing one crashed both headsets)");
        Game g2; g2.setArena(tris); g2.reset(false);
        PlayerInput in2[2] = {standing(g2, 0), standing(g2, 1)};
        run(g2, in2, 0.1f);
        run(g2, in2, g2.tun.meetTime + 0.1f);
        CHECK(g2.match == MatchState::Countdown, "no bump: the countdown starts by itself");
        Game g3; g3.setArena(tris); g3.reset(true);
        PlayerInput in3[2] = {standing(g3, 0), {}};
        run(g3, in3, 0.1f);
        CHECK(g3.match == MatchState::Countdown, "against the bot: no meeting");
        {   // nobody can force the start: away from the meeting point, or a fist slammed in before either was offered
            Game g4; g4.setArena(tris); g4.reset(false);
            PlayerInput in4[2] = {standing(g4, 0), standing(g4, 1)};
            run(g4, in4, 0.1f);
            auto place = [&](PlayerInput& pi, const Vec3& at) { pi.hand[1].grip.p = at - pi.hand[1].grip.q.rotate(g4.tun.fistFront); };
            in4[0].hand[1].trigger = in4[1].hand[1].trigger = 1;
            place(in4[0], {-0.01f, 1.2f, 1.2f}); place(in4[1], {0.01f, 1.2f, 1.2f});   // fists together, off to the side
            std::vector<GameEvent> log4;
            run(g4, in4, 1.0f, &log4);
            CHECK(!hasEvent(log4, EventType::FistBump), "fists together away from the meeting point: no bump");
            in4[0].hand[1].trigger = in4[1].hand[1].trigger = 0;
            place(in4[0], {-0.30f, 1.2f, 0.f}); place(in4[1], {0.01f, 1.2f, 0.f});   // orange's fist in its ring, not closed
            run(g4, in4, 0.3f, &log4);
            in4[0].hand[1].trigger = 1;
            place(in4[0], {-0.01f, 1.2f, 0.f});   // blue slams a closed fist into it at once
            log4.clear();
            run(g4, in4, 0.1f, &log4);
            CHECK(!hasEvent(log4, EventType::FistBump), "a fist slammed into one that was not offered: no bump");
        }
        {   // the bot: meets a fist you offer; offers its own when you don't; never reaches for a fist elsewhere
            auto meetBot = [&](int mode, float& took) {
                Game g; g.setArena(tris); g.tun.botMeet = true; g.tun.botLevel = 2; g.reset(true);
                PlayerInput pin[2] = {standing(g, 0), {}};
                Quat fq = kFaceP0;
                auto place = [&](const Vec3& at) { pin[0].hand[1].grip = {fq, at - fq.rotate(g.tun.fistFront)}; };
                took = -1;
                bool bumped = false;
                for (int i = 0; i < 72 * 8 && !bumped; ++i) {
                    const float t = i / 72.f;
                    pin[0].head.p = {-g.tun.meetSpot, 1.65f, 0};   // standing at its spot in the centre
                    if (mode == 0) { pin[0].hand[1].trigger = 1; place(g.meetRing(0) + Vec3{0.03f, 0, 0}); }   // offer
                    else if (mode == 1) {   // wait, then bring the fist to the bot's offered one
                        const Vec3 bf = g.pl[1].in.hand[0].grip.transform(g.tun.fistFront), bf1 = g.pl[1].in.hand[1].grip.transform(g.tun.fistFront);
                        const bool lit0 = g.meetLit(1, 0), lit1 = g.meetLit(1, 1);
                        pin[0].hand[1].trigger = 1;
                        if (lit0 || lit1) place((lit1 ? bf1 : bf) + Vec3{-0.02f, 0, 0}); else place({-0.6f, 1.0f, 0.3f});
                    } else { pin[0].hand[1].trigger = 1; place({-0.05f, 1.2f, 1.0f}); }   // a fist held out, off to the side
                    PlayerInput tmp[2] = {pin[0], pin[1]};
                    g.step(1.f / 72, tmp);
                    if (g.match == MatchState::Meet || hasEvent(g.events, EventType::FistBump)) took = t;
                    bumped = hasEvent(g.events, EventType::FistBump);
                }
                return bumped;
            };
            float took;
            CHECK(meetBot(0, took) && took < 2.5f, "the bot meets a fist you offer in your ring");
            CHECK(meetBot(1, took), "it offers its own fist when you don't, and you can meet it");
            CHECK(!meetBot(2, took), "it never reaches for a fist away from the meeting point");
            {   // its fist held out, waiting: its body holds still (a sway folded the arm into the torso, 2026-10-29)
                Game g; g.setArena(tris); g.tun.botMeet = true; g.tun.botLevel = 2; g.tun.meetTime = 30.f; g.reset(true);
                PlayerInput pin[2] = {standing(g, 0), {}};
                pin[0].head.p = {-g.tun.meetSpot, 1.65f, 0};
                float lo = 9.f, hi = -9.f;
                for (int i = 0; i < 72 * 8; ++i) {
                    PlayerInput tmp[2] = {pin[0], pin[1]};
                    g.step(1.f / 72, tmp);
                    if (i > 72 * 4) { lo = std::min(lo, g.pl[1].in.head.p.z); hi = std::max(hi, g.pl[1].in.head.p.z); }
                }
                CHECK(g.meetLit(1, 0) || g.meetLit(1, 1), "(it is offering its fist)");
                CHECK(hi - lo < 0.01f, "while it offers, its body does not sway");
            }
        }
    }
    {
        std::printf("[EXPERIMENTAL arena CORNERS: the diagonal room, floating platforms]\n");
        auto expGame = [&](PlayerInput in[2]) {
            Game g; g.setArena(tris); g.tun.meetTime = 0; g.useArena(ARENA_CORNERS, tris); g.reset(false);
            in[0] = standing(g, 0); in[1] = standing(g, 1);
            run(g, in, 3.6f);
            return g;
        };
        auto fire = [&](Game& g, PlayerInput in[2], Vec3 from, Vec3 vel, float seconds, std::vector<GameEvent>& log, float* lowest = nullptr) {
            Ball& b = g.pl[0].ball;
            b.state = BallState::Flying; b.instigator = 0; b.rechargePending = true; b.scored = false; b.spin = {};
            b.pos = from; b.vel = vel; b.speedLimit = length(vel); b.timer = 0; b.progX = from.x; b.progT = 0; b.bounces = 0;
            b.fouled = b.homing = false; b.heldHand = -1;
            for (int i = 0; i < int(72 * seconds); ++i) {
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                log.insert(log.end(), g.events.begin(), g.events.end());
                if (lowest) *lowest = std::min(*lowest, b.pos.y);
                if (b.state != BallState::Flying && b.state != BallState::Returning) break;
            }
        };
        {
            PlayerInput in[2]; Game g = expGame(in);
            CHECK(g.arenaKind == 1 && g.tun.foulLineX > 5.f && g.tun.outLow < exparena::kFloor, "the EXPERIMENTAL arena: its collision, foul line and bounds");
            std::vector<GameEvent> log;
            const Vec3 from = g.pl[0].ball.pos;
            fire(g, in, from, normalize(g.chestPoint(1) - from) * 14.f, 3.f, log);
            CHECK(hasEvent(log, EventType::HitPlayer, 1), "a throw straight at the other player hits them, corner to corner");
        }
        {
            PlayerInput in[2]; Game g = expGame(in);
            std::vector<GameEvent> log;
            float lowest = 9.f;
            fire(g, in, {-4.0f, 0.8f, 0.f}, normalize(Vec3{1.f, -0.9f, 0.1f}) * 12.f, 2.5f, log, &lowest);
            bool up = false;
            for (const GameEvent& e : log) up |= e.type == EventType::Bounce && e.pos.y < exparena::kFloor + 0.3f;
            CHECK(up && lowest < exparena::kFloor + 0.5f && !hasEvent(log, EventType::SpawnRise),
                  "past the platforms the ball drops to the floor below and bounces back up (no respawn)");
        }
        {
            PlayerInput in[2]; Game g = expGame(in);
            std::vector<GameEvent> log;
            fire(g, in, g.pl[0].ball.pos, normalize(Vec3{0.3f, -1.f, 0.4f}) * 6.f, 3.f, log);
            CHECK(hasEvent(log, EventType::Foul, 0) && g.pl[0].ball.state == BallState::Idle, "your throw onto your own platform: a foul, back to your start");
        }
        {
            PlayerInput in[2]; Game g = expGame(in);
            std::vector<GameEvent> log;
            fire(g, in, {-5.5f, 1.4f, 0.f}, normalize(Vec3{1.f, 0.05f, 0.06f}) * 14.f, 3.f, log);   // over their shoulder into their corner
            bool fromTheirCorner = false;
            for (const GameEvent& e : log) fromTheirCorner |= e.type == EventType::Returned && e.player == 0 && e.pos.x > exparena::kBackX;
            CHECK(fromTheirCorner || hasEvent(log, EventType::HitPlayer, 1), "the corner behind the other player is their back wall (the ball returns)");
        }
        {   // many random throws: every one ends (hit, return, foul, home), nothing escapes or goes on for ever
            PlayerInput in[2]; Game g = expGame(in);
            uint32_t seed = 777;
            auto rnd = [&]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (seed & 0xFFFFFF) / float(0xFFFFFF); };
            int ended = 0, escaped = 0, n = 600;
            for (int k = 0; k < n; ++k) {
                g.match = MatchState::InProgress; g.roundClock = 1e6f;
                g.pl[0].score = g.pl[1].score = 0; g.pl[0].strikesAgainst = g.pl[1].strikesAgainst = 0;
                const float yaw = (rnd() - 0.5f) * 3.f, pitch = (rnd() - 0.5f) * 1.8f;
                const Vec3 d{std::cos(pitch) * std::cos(yaw), std::sin(pitch), std::cos(pitch) * std::sin(yaw)};
                std::vector<GameEvent> log;
                Ball& b = g.pl[0].ball;
                fire(g, in, g.idlePoint(0), d * (2.f + rnd() * 17.f), 25.f, log);   // (a block restarts its 10 s)
                const bool fine = std::isfinite(b.pos.x) && std::fabs(b.pos.x) < g.tun.outX && std::fabs(b.pos.z) < g.tun.outZ;
                ended += b.state != BallState::Flying && b.state != BallState::Returning;
                escaped += !fine;
            }
            std::printf("       %d random throws: %d ended within 25 s, %d left the room\n", n, ended, escaped);
            CHECK(ended == n && escaped == 0, "every throw ends, and none leaves the room");
        }
        {   // the bot plays there: two bots, a minute and a half
            Game g; g.setArena(tris); g.useArena(ARENA_CORNERS, tris); g.reset(true);
            g.pl[0].isBot = true;
            PlayerInput in[2] = {standing(g, 0), {}};
            std::vector<GameEvent> log;
            run(g, in, 90.f, &log);
            int throws[2] = {0, 0}, nan = 0, pts = 0;
            for (const GameEvent& e : log) { if (e.type == EventType::Throw && e.player >= 0) ++throws[e.player]; pts += e.type == EventType::HitPlayer; }
            for (int p = 0; p < 2; ++p) nan += !std::isfinite(g.pl[p].ball.pos.x) || !std::isfinite(g.pl[p].in.head.p.x);
            std::printf("       bots in the EXPERIMENTAL arena: %d and %d throws, %d points\n", throws[0], throws[1], pts);
            CHECK(throws[0] > 3 && throws[1] > 3 && nan == 0 && pts > 0, "the bot plays in the EXPERIMENTAL arena (throws, scores)");
        }
        {
            PlayerInput in[2]; Game g = expGame(in);
            g.useArena(ARENA_CLASSIC, tris);
            CHECK(g.arenaKind == 0 && std::fabs(g.tun.foulLineX - 4.73f) < 1e-4f && g.tun.outZ < 5.f, "and back to the classic court");
        }
    }
    {
        std::printf("[EXPERIMENTAL arena DIAMOND: the classic court rolled 45 degrees, floating platforms]\n");
        auto rolled = [&](PlayerInput in[2]) {
            Game g; g.setArena(tris); g.tun.meetTime = 0; g.useArena(ARENA_DIAMOND, tris); g.reset(false);
            in[0] = standing(g, 0); in[1] = standing(g, 1);
            run(g, in, 3.6f);
            return g;
        };
        auto fire = [&](Game& g, PlayerInput in[2], Vec3 from, Vec3 vel, float seconds, std::vector<GameEvent>& log) {
            Ball& b = g.pl[0].ball;
            b.state = BallState::Flying; b.instigator = 0; b.rechargePending = true; b.scored = false; b.spin = {};
            b.pos = from; b.vel = vel; b.speedLimit = length(vel); b.timer = 0; b.progX = from.x; b.progT = 0; b.bounces = 0;
            b.fouled = b.homing = false; b.heldHand = -1;
            for (int i = 0; i < int(72 * seconds); ++i) {
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                log.insert(log.end(), g.events.begin(), g.events.end());
                if (b.state != BallState::Flying && b.state != BallState::Returning) break;
            }
        };
        {
            PlayerInput in[2]; Game g = rolled(in);
            CHECK(g.arenaKind == ARENA_DIAMOND && std::fabs(g.tun.foulLineX - 4.73f) < 1e-4f && g.tun.outLow < -1.5f,
                  "the DIAMOND arena: its collision, the classic foul line, its bounds");
            std::vector<GameEvent> log;
            const Vec3 from = g.pl[0].ball.pos;
            fire(g, in, from, normalize(g.chestPoint(1) - from) * 14.f, 3.f, log);
            CHECK(hasEvent(log, EventType::HitPlayer, 1), "a throw straight at the other player hits them");
        }
        {
            PlayerInput in[2]; Game g = rolled(in);
            std::vector<GameEvent> log;
            fire(g, in, {-3.0f, 0.6f, 0.f}, normalize(Vec3{1.f, -1.2f, 0.3f}) * 11.f, 2.5f, log);   // down past the platforms
            bool low = false;
            for (const GameEvent& e : log) low |= e.type == EventType::Bounce && e.pos.y < -0.6f;
            CHECK(low && !hasEvent(log, EventType::SpawnRise) && !hasEvent(log, EventType::Foul), "the V below the platforms: the ball bounces back up");
        }
        {
            PlayerInput in[2]; Game g = rolled(in);
            std::vector<GameEvent> log;
            fire(g, in, g.pl[0].ball.pos, normalize(Vec3{0.3f, -1.f, 0.4f}) * 6.f, 3.f, log);
            bool offPlatform = false;
            for (const GameEvent& e : log)
                offPlatform |= e.type == EventType::Bounce && std::fabs(e.pos.y) < 0.25f && length(Vec3{e.pos.x + 7.f, 0, e.pos.z}) < exparena::kPlatformR;
            CHECK(!offPlatform, "the ball goes through the platforms (it can come up at you from below)");
            Game gs; gs.setArena(tris); gs.tun.meetTime = 0; gs.tun.solidPlatforms = true; gs.useArena(ARENA_DIAMOND, tris); gs.reset(false);
            PlayerInput ins[2] = {standing(gs, 0), standing(gs, 1)};
            run(gs, ins, 3.6f);
            std::vector<GameEvent> logs;
            fire(gs, ins, gs.pl[0].ball.pos, normalize(Vec3{0.3f, -1.f, 0.4f}) * 6.f, 3.f, logs);
            bool bounced = false;
            for (const GameEvent& e : logs) bounced |= e.type == EventType::Bounce && std::fabs(e.pos.y) < 0.25f;
            CHECK(bounced && !hasEvent(logs, EventType::Foul), "solid platforms (an option): the ball bounces off them, no foul");
            PlayerInput in2[2]; Game g2 = rolled(in2);
            std::vector<GameEvent> log2;
            fire(g2, in2, g2.pl[0].ball.pos, normalize(Vec3{0.2f, 0.9f, 1.f}) * 8.f, 3.f, log2);   // up into a slanted wall of your end
            CHECK(!hasEvent(log2, EventType::Foul), "no foul zone in DIAMOND: a throw into your own end's walls just bounces");
        }
        {
            PlayerInput in[2]; Game g = rolled(in);
            std::vector<GameEvent> log;
            fire(g, in, {-4.0f, 2.2f, 0.f}, normalize(Vec3{1.f, 0.02f, 0.03f}) * 15.f, 3.f, log);   // over their head into their end
            bool back = false;
            for (const GameEvent& e : log) back |= e.type == EventType::Returned && e.player == 0 && e.pos.x > 9.f;
            CHECK(back || hasEvent(log, EventType::HitPlayer, 1), "the far end is their back wall (the ball returns)");
        }
        {
            PlayerInput in[2]; Game g = rolled(in);
            uint32_t seed = 4242;
            auto rnd = [&]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (seed & 0xFFFFFF) / float(0xFFFFFF); };
            int ended = 0, escaped = 0, n = 600;
            for (int k = 0; k < n; ++k) {
                g.match = MatchState::InProgress; g.roundClock = 1e6f;
                g.pl[0].score = g.pl[1].score = 0; g.pl[0].strikesAgainst = g.pl[1].strikesAgainst = 0;
                const float yaw = (rnd() - 0.5f) * 3.f, pitch = (rnd() - 0.5f) * 1.8f;
                const Vec3 d{std::cos(pitch) * std::cos(yaw), std::sin(pitch), std::cos(pitch) * std::sin(yaw)};
                std::vector<GameEvent> log;
                Ball& b = g.pl[0].ball;
                fire(g, in, g.idlePoint(0), d * (2.f + rnd() * 17.f), 25.f, log);
                ended += b.state != BallState::Flying && b.state != BallState::Returning;
                escaped += !std::isfinite(b.pos.x) || std::fabs(b.pos.x) > g.tun.outX || std::fabs(b.pos.z) > g.tun.outZ;
            }
            std::printf("       %d random throws: %d ended within 25 s, %d left the room\n", n, ended, escaped);
            CHECK(ended == n && escaped == 0, "every throw ends, and none leaves the room");
        }
        {
            Game g; g.setArena(tris); g.useArena(ARENA_DIAMOND, tris); g.reset(true);
            g.pl[0].isBot = true;
            PlayerInput in[2] = {standing(g, 0), {}};
            std::vector<GameEvent> log;
            run(g, in, 90.f, &log);
            int throws[2] = {0, 0}, nan = 0, pts = 0;
            for (const GameEvent& e : log) { if (e.type == EventType::Throw && e.player >= 0) ++throws[e.player]; pts += e.type == EventType::HitPlayer; }
            for (int p = 0; p < 2; ++p) nan += !std::isfinite(g.pl[p].ball.pos.x) || !std::isfinite(g.pl[p].in.head.p.x);
            std::printf("       bots in the DIAMOND arena: %d and %d throws, %d points\n", throws[0], throws[1], pts);
            CHECK(throws[0] > 3 && throws[1] > 3 && nan == 0 && pts > 0, "the bot plays in the DIAMOND arena (throws, scores)");
        }
    }
    {
        std::printf("[FOUR CORNERS: four players, teams]\n");
        // a person standing at corner p, facing the centre
        auto stand4 = [&](const Game& g, int p) {
            PlayerInput in;
            in.headTracked = true;
            const Vec3 f = g.facing(p);
            const Quat face = Quat::axisAngle({0, 1, 0}, std::atan2(-f.x, -f.z));
            in.head = {face, g.tun.start[p] + Vec3{0, 1.65f, 0}};
            for (int h = 0; h < 2; ++h) {
                in.hand[h].tracked = true;
                in.hand[h].grip = {face, g.tun.start[p] + Vec3{0, 1.0f, 0} + f * 0.2f + face.rotate({h == 0 ? -0.3f : 0.3f, 0, 0})};
            }
            return in;
        };
        auto make4 = [&](int mode, uint32_t bots, PlayerInput in[4]) {
            Game g; g.setArena(tris); g.tun.players = 4; g.tun.teamMode = mode; g.tun.meetTime = 0; rules0330(g.tun);
            g.useArena(ARENA_FOURCORNERS, tris); g.resetWithBots(bots);
            for (int p = 0; p < 4; ++p) in[p] = stand4(g, p);
            for (int i = 0; i < int(72 * 3.6f); ++i) { PlayerInput tmp[4] = {in[0], in[1], in[2], in[3]}; g.step(1.f / 72, tmp); }
            return g;
        };
        auto fire = [&](Game& g, PlayerInput in[4], int owner, Vec3 from, Vec3 vel, float seconds, std::vector<GameEvent>& log) {
            Ball& b = g.pl[owner].ball;
            b.state = BallState::Flying; b.instigator = owner; b.rechargePending = true; b.scored = false; b.spin = {};
            b.pos = from; b.vel = vel; b.speedLimit = length(vel); b.timer = 0; b.progX = from.x; b.progZ = from.z; b.progT = 0;
            b.bounces = 0; b.fouled = b.homing = false; b.heldHand = -1;
            for (int i = 0; i < int(72 * seconds); ++i) {
                PlayerInput tmp[4] = {in[0], in[1], in[2], in[3]};
                g.step(1.f / 72, tmp);
                log.insert(log.end(), g.events.begin(), g.events.end());
                if (b.state != BallState::Flying && b.state != BallState::Returning) break;
            }
        };
        {
            PlayerInput in[4]; Game g = make4(TEAMS_FFA, 0, in);
            CHECK(g.np == 4 && g.match == MatchState::InProgress && g.arenaKind == ARENA_FOURCORNERS, "four players in FOUR CORNERS: the match starts (no fist bump)");
            bool facesIn = true;
            for (int p = 0; p < 4; ++p) facesIn &= dot(g.facing(p), Vec3{0, 0, 0} - g.tun.start[p]) > 6.9f;
            CHECK(facesIn && g.teamCount() == 4, "each faces the centre; free-for-all: four teams");
        }
        {   // CLASSIC's returns come back to whoever threw them, in every corner (the 0.3.33 review: corners 2 and 3 stand at
            // z = -7 and +7, and theirs were aimed at the middle of the room)
            bool aimed = true, comes = true;
            float nearest[4];
            for (int p = 0; p < 4; ++p) {
                PlayerInput in[4]; Game g = make4(TEAMS_FFA, 0, in);
                g.tun.setEffort(Tunables::EFFORT_CLASSIC);
                const Vec3 f = g.facing(p), side{-f.z, 0, f.x}, head = g.pl[p].in.head.p;
                for (float off : {-2.f, 0.f, 1.5f}) {
                    const Vec3 a = g.returnAim(p, f * 6.5f + side * off + Vec3{0, 2.f, 0});
                    aimed = aimed && std::fabs(dot(a, f) - dot(head, f)) < 1e-3f && std::fabs(dot(a, side) + 0.65f * off / 2.5f) < 1e-3f &&
                            std::fabs(a.y - 1.35f) < 1e-3f;
                }
                // (thrown past the one opposite, off the wall behind them, and home: how near the thrower's head it passes)
                Ball& b = g.pl[p].ball;
                b.state = BallState::Flying; b.instigator = p; b.rechargePending = true; b.scored = false; b.spin = {};
                b.pos = head + f * 1.0f + side * 1.6f; b.vel = f * 11.f; b.speedLimit = 11.f; b.timer = 0;
                b.progX = b.pos.x; b.progZ = b.pos.z; b.progT = 0; b.bounces = 0; b.fouled = b.homing = false; b.heldHand = -1;
                nearest[p] = 99.f;
                for (int i = 0; i < 72 * 6; ++i) {
                    PlayerInput tmp[4] = {in[0], in[1], in[2], in[3]};
                    for (int h = 0; h < 2; ++h) tmp[p].hand[h].tracked = false;   // (nobody catches it)
                    g.step(1.f / 72, tmp);
                    if (b.state == BallState::Returning) nearest[p] = std::min(nearest[p], length(b.pos - head));
                    else if (nearest[p] < 90.f) break;
                }
                comes = comes && nearest[p] < 1.0f;
            }
            std::printf("       (FOUR CORNERS, CLASSIC: a return passes %.2f, %.2f, %.2f, %.2f m from its thrower's head)\n", nearest[0], nearest[1],
                        nearest[2], nearest[3]);
            CHECK(aimed && comes, "FOUR CORNERS, CLASSIC: a return is aimed about its owner's own line and comes back to them, in every corner");
        }
        {   // 2 v 2: partners in opposite corners
            PlayerInput in[4]; Game g = make4(TEAMS_2V2, 0, in);
            CHECK(g.team(0) == g.team(1) && g.team(2) == g.team(3) && g.team(0) != g.team(2), "2 v 2: partners in opposite corners");
            std::vector<GameEvent> log;
            const Vec3 from = g.tun.start[0] + Vec3{1.6f, 1.3f, 0};
            fire(g, in, 0, from, normalize(g.chestPoint(1) - from) * 12.f, 2.f, log);
            CHECK(!hasEvent(log, EventType::HitPlayer), "a ball thrown at your partner goes through them");
            PlayerInput in2[4]; Game g2 = make4(TEAMS_2V2, 0, in2);
            std::vector<GameEvent> log2;
            const Vec3 from2 = g2.tun.start[0] + Vec3{1.6f, 1.3f, 0};
            fire(g2, in2, 0, from2, normalize(g2.chestPoint(2) - from2) * 12.f, 2.f, log2);
            CHECK(hasEvent(log2, EventType::HitPlayer, 2) && g2.teamScore(0) == 1 && g2.teamScore(1) == 0, "a hit on a rival scores for your team");
        }
        {   // 3 v 1: THE ONE's hits count double
            PlayerInput in[4]; Game g = make4(TEAMS_3V1, 0, in);
            CHECK(g.team(0) != g.team(1) && g.team(1) == g.team(2) && g.team(2) == g.team(3), "3 v 1: THE ONE (slot 0) against the other three");
            std::vector<GameEvent> log;
            const Vec3 from = g.tun.start[0] + Vec3{1.6f, 1.3f, 0};
            fire(g, in, 0, from, normalize(g.chestPoint(3) - from) * 12.f, 2.f, log);
            CHECK(hasEvent(log, EventType::HitPlayer, 3) && g.pl[0].score == 2, "THE ONE's hit counts two");
        }
        {   // the clock: the most points wins; a tie, sudden death
            PlayerInput in[4]; Game g = make4(TEAMS_FFA, 0, in);
            g.pl[2].score = 3; g.pl[0].score = 1; g.roundClock = 0.01f;
            for (int i = 0; i < 3; ++i) { PlayerInput tmp[4] = {in[0], in[1], in[2], in[3]}; g.step(1.f / 72, tmp); }
            CHECK(g.match == MatchState::MatchSummary && g.matchWinner == 2, "at time, the player with the most points wins");
            PlayerInput in2[4]; Game g2 = make4(TEAMS_FFA, 0, in2);
            g2.pl[1].score = 2; g2.pl[3].score = 2; g2.roundClock = 0.01f;
            for (int i = 0; i < 3; ++i) { PlayerInput tmp[4] = {in2[0], in2[1], in2[2], in2[3]}; g2.step(1.f / 72, tmp); }
            CHECK(g2.match == MatchState::InProgress && g2.overtime, "a tie at the top: sudden death");
        }
        {   // a new leader on its own: the lead-change cue (not on a tie, not on the deciding point)
            auto leads = [](const std::vector<GameEvent>& log, float& to) {
                int n = 0;
                for (const GameEvent& e : log) if (e.type == EventType::LeadChange) { ++n; to = e.value; }
                return n;
            };
            PlayerInput in[4]; Game g = make4(TEAMS_FFA, 0, in);
            std::vector<GameEvent> log;
            const Vec3 from = g.tun.start[0] + Vec3{1.6f, 1.3f, 0};
            fire(g, in, 0, from, normalize(g.chestPoint(2) - from) * 12.f, 2.f, log);
            float to = -1;
            CHECK(hasEvent(log, EventType::HitPlayer, 2) && leads(log, to) == 1 && to == 0.f && g.leader() == 0, "the first point: a new leader, the cue");
            PlayerInput in2[4]; Game g2 = make4(TEAMS_FFA, 0, in2);
            g2.pl[3].score = 1;
            std::vector<GameEvent> log2;
            fire(g2, in2, 0, from, normalize(g2.chestPoint(2) - from) * 12.f, 2.f, log2);
            CHECK(hasEvent(log2, EventType::HitPlayer, 2) && leads(log2, to) == 0 && g2.leader() == -1, "level at the top: no cue");
            PlayerInput in3[4]; Game g3 = make4(TEAMS_3V1, 0, in3);
            g3.pl[2].score = 1;
            std::vector<GameEvent> log3;
            fire(g3, in3, 0, from, normalize(g3.chestPoint(3) - from) * 12.f, 2.f, log3);
            CHECK(leads(log3, to) == 1 && to == float(g3.team(0)) && g3.leader() == g3.team(0), "THE ONE's double overtakes the three: the cue");
            PlayerInput in4[4]; Game g4 = make4(TEAMS_2V2, 0, in4);
            g4.overtime = true;
            std::vector<GameEvent> log4;
            const Vec3 from4 = g4.tun.start[1] + Vec3{-1.6f, 1.3f, 0};
            fire(g4, in4, 1, from4, normalize(g4.chestPoint(2) - from4) * 12.f, 2.f, log4);
            CHECK(g4.match == MatchState::MatchSummary && g4.matchWinner == 0 && hasEvent(log4, EventType::MatchEnd, 0) && leads(log4, to) == 0,
                  "sudden death: the match ends (the event names the winning team), no lead cue");
        }
        {   // every corner is its player's back wall; past your platform's edge a throw recharges
            PlayerInput in[4]; Game g = make4(TEAMS_FFA, 0, in);
            std::vector<GameEvent> log;
            const Vec3 from{-2.f, 3.0f, -3.f};
            fire(g, in, 0, from, normalize(Vec3{1.6f, 3.2f, -9.2f} - from) * 13.f, 2.f, log);
            bool back = false;
            for (const GameEvent& e : log) back |= e.type == EventType::Returned && e.player == 0 && e.pos.z < -7.f;
            CHECK(back, "a ball into another player's corner comes back to its thrower");
        }
        {   // BOUNCES IN FOUR CORNERS (0.3.26): the walls between the corners (z = x + 9.5 between corners 0 and 3's)
            auto wallHit = [&](bool lively, bool grip, int version, float& speed, float& spin) {
                PlayerInput in[4]; Game g = make4(TEAMS_FFA, 0, in);
                g.tun.experimental = true; g.tun.expRoom = ROOM_CORNERS;
                g.tun.wallsLively = lively; g.tun.wallGrip = grip; g.tun.matchVersion = version;
                const Vec3 n{-0.70710678f, 0, 0.70710678f}, along{0.70710678f, 0, 0.70710678f};   // (out of the room; along the wall)
                const Vec3 from = Vec3{-4.75f, 1.5f, 4.75f} - n * 1.f - along * 1.7f;
                const float a = deg2rad(30.f);
                Ball& b = g.pl[0].ball;
                b.state = BallState::Flying; b.instigator = 0; b.rechargePending = false; b.scored = false; b.spin = {};
                b.pos = from; b.vel = (along * std::cos(a) + n * std::sin(a)) * 10.f; b.speedLimit = 10.f; b.timer = 0;
                b.progX = from.x; b.progZ = from.z; b.progT = 0; b.bounces = 0; b.fouled = b.homing = false; b.heldHand = -1;
                speed = spin = -1.f;
                for (int i = 0; i < 72; ++i) {
                    PlayerInput tmp[4] = {in[0], in[1], in[2], in[3]};
                    g.step(1.f / 72, tmp);
                    if (hasEvent(g.events, EventType::Bounce, 0)) { speed = g.pl[0].ball.speedLimit; spin = length(g.pl[0].ball.spin); break; }
                }
            };
            float s0, w0, s1, w1, s2, w2, s3, w3;
            wallHit(false, false, Tunables::kVerAll, s0, w0);
            wallHit(true, false, Tunables::kVerAll, s1, w1);
            wallHit(false, true, Tunables::kVerAll, s2, w2);
            wallHit(true, true, 3025, s3, w3);
            std::printf("       (FOUR CORNERS, a 30 degree bank at 10 m/s: STANDARD %.2f m/s; LIVELY %.2f; GRIP %.2f spinning %.1f rad/s; "
                        "a 0.3.25 player in it %.2f)\n", s0, s1, s2, w2, s3);
            CHECK(std::fabs(s0 - 9.f) < 0.02f && std::fabs(s1 - 9.926f) < 0.03f && std::fabs(s2 - 8.93f) < 0.05f && w2 > 20.f,
                  "BOUNCES IN FOUR CORNERS: its walls between the corners: LIVELY keeps 9.93 m/s of 10, WALL GRIP grips and spins it");
            CHECK(std::fabs(s3 - 9.f) < 0.02f && w3 < 0.01f, "... a player on 0.3.25 in the match: STANDARD");
            // BANK ASSIST: player 0's bank off that wall toward player 3, half a metre wide of their chest
            auto banked4 = [&](int level, int version, int mode, int theOne, float& closest, float& turnDeg) {
                PlayerInput in[4]; Game g = make4(mode, 0, in);
                g.tun.experimental = true; g.tun.expRoom = ROOM_CORNERS; g.tun.aimAssist = 0; g.tun.theOne = theOne;
                g.tun.bankAssist = level; g.tun.matchVersion = version;
                const Vec3 chest = g.chestPoint(3), wide = chest + Vec3{0.5f, 0, 0};
                const float c = 9.5f - g.ballRadius(0) * 1.41421356f;   // (the wall, for the ball's centre)
                const Vec3 mirror{wide.z - c, wide.y, wide.x + c};      // (seen in the wall z = x + c)
                const Vec3 from = g.tun.start[0] + Vec3{0.6f, 1.3f, 0};
                g.serve(0, from, normalize(mirror - from), 10.f, {}, true);
                closest = 1e9f; turnDeg = 0.f;
                bool bounced = false;
                for (int i = 0; i < 72 * 3; ++i) {
                    PlayerInput tmp[4] = {in[0], in[1], in[2], in[3]};
                    g.step(1.f / 72, tmp);
                    const Ball& b = g.pl[0].ball;
                    if (!bounced && hasEvent(g.events, EventType::Bounce, 0)) { bounced = true; turnDeg = rad2deg(length(b.bankTurn)); }
                    if (b.state != BallState::Flying) break;
                    if (bounced) closest = std::min(closest, length(b.pos - chest));
                }
            };
            float c0, t0, c3, t3, cOld, tOld, cMate, tMate;
            banked4(0, Tunables::kVerAll, TEAMS_FFA, 0, c0, t0);
            banked4(3, Tunables::kVerAll, TEAMS_FFA, 0, c3, t3);
            banked4(3, 3025, TEAMS_FFA, 0, cOld, tOld);
            banked4(3, Tunables::kVerAll, TEAMS_3V1, 1, cMate, tMate);   // (THE ONE player 1: 0 and 3 on the same team)
            std::printf("       (FOUR CORNERS, a bank 0.5 m wide of a rival's chest: OFF passes %.2f m from it; HIGH turns it %.2f deg and "
                        "passes %.2f m; a teammate's: %.2f deg)\n", c0, t3, c3, tMate);
            // (a shorter leg than the SQUARE's, about 5 m: the 2.4 degrees at most move it less)
            CHECK(t0 == 0.f && t3 > 0.5f && t3 <= 2.4f + 1e-3f && c3 < c0 - 0.05f,
                  "BANK ASSIST IN FOUR CORNERS: a bank's last leg turned toward the rival it passes nearest, and passes nearer");
            CHECK(tOld == 0.f && tMate == 0.f, "... none with a player on 0.3.25 in the match, and never toward a teammate");
            PlayerInput in2[4]; Game g2 = make4(TEAMS_FFA, 0, in2);
            std::vector<GameEvent> log2;
            g2.pl[2].ball.charged = false;
            fire(g2, in2, 2, g2.idlePoint(2), Vec3{0.3f, 0.1f, 1.f} * 10.f, 0.4f, log2);
            CHECK(!g2.pl[2].ball.rechargePending && g2.pl[2].ball.charged, "a corner player's throw past the platform's edge recharges");
            PlayerInput in3[4]; Game g3 = make4(TEAMS_FFA, 0, in3);
            in3[2].head.p.x += 1.6f;   // standing aside: the ring behind them is open
            for (int i = 0; i < 4; ++i) { PlayerInput tmp[4] = {in3[0], in3[1], in3[2], in3[3]}; g3.step(1.f / 72, tmp); }
            std::vector<GameEvent> log3;
            fire(g3, in3, 0, {0, 1.28f, -3.f}, Vec3{0, 0, -12.f}, 0.6f, log3);
            CHECK(hasEvent(log3, EventType::Strike, 2) && g3.pl[0].strikesFor == 1, "through a corner player's strike ring: a strike, held by the thrower");
        }
        // four bots, a match each way: on 0.3.30's rules, the counts' own, then on the STANDARD from 0.3.31 (WALL GRIP,
        // BANK and CURVE ASSIST, NATURAL THROWS together, four players at once: the code review, 2026-12-13)
        for (int stdRules = 0; stdRules < 2; ++stdRules)
        for (int mode = 0; mode < 3; ++mode) {
            Game g; g.setArena(tris); g.tun.players = 4; g.tun.teamMode = mode; g.tun.basicMatchTime = 0; g.tun.botLevel = 1;
            if (!stdRules) rules0330(g.tun);
            g.tun.botIdle = false;   // (BOT IDLE MOTION off: these counts come from fixed seeds; with it each level measures the same: PA_BOT_MEASURE)
            g.useArena(ARENA_FOURCORNERS, tris); g.resetWithBots(0xF);
            PlayerInput in[4];
            std::vector<GameEvent> log;
            for (int i = 0; i < 72 * 120; ++i) {
                PlayerInput tmp[4] = {in[0], in[1], in[2], in[3]};
                g.step(1.f / 72, tmp);
                log.insert(log.end(), g.events.begin(), g.events.end());
            }
            int throws[4] = {0, 0, 0, 0}, hits[4] = {0, 0, 0, 0}, nan = 0;
            for (const GameEvent& e : log) {
                if (e.type == EventType::Throw && e.player >= 0) ++throws[e.player];
                if (e.type == EventType::HitPlayer && e.value >= 0) ++hits[(int)e.value];
            }
            for (int p = 0; p < 4; ++p) nan += !std::isfinite(g.pl[p].ball.pos.x) || !std::isfinite(g.pl[p].in.head.p.x);
            int scorers = 0, sum = 0;
            for (int p = 0; p < 4; ++p) { scorers += hits[p] > 0; sum += g.pl[p].score; }
            static const char* names[3] = {"FREE-FOR-ALL", "2 V 2", "3 V 1"};
            std::printf("       %s%s, four AMATEUR bots, 2 min: throws %d %d %d %d, hits %d %d %d %d, team scores %d / %d\n", names[mode],
                        stdRules ? " (the STANDARD)" : "", throws[0], throws[1], throws[2], throws[3], hits[0], hits[1], hits[2], hits[3],
                        g.teamScore(0), g.teamScore(1));
            char msg[112];
            std::snprintf(msg, sizeof msg, "%s%s: four bots all throw and score, nothing breaks", names[mode], stdRules ? ", the STANDARD" : "");
            // (scorers: two hits in 2 minutes in 2 V 2 either way, 1 + 1 with the standard walls to 0.3.29, 0 + 2 with LIVELY
            // WALLS, the standard from 0.3.30. On the STANDARD from 0.3.31 2 V 2's two minutes had none, with so few a
            // matter of chance: there, only that nothing breaks)
            const bool scores = stdRules && mode == 1 ? true : scorers >= (mode == 1 ? 1 : 2) && sum > 0;
            CHECK(throws[0] > 4 && throws[1] > 4 && throws[2] > 4 && throws[3] > 4 && scores && nan == 0, msg);
        }
    }
    {
        std::printf("[lobby: two bots play each other]\n");
        Game g; g.setArena(tris); g.reset(true);
        g.pl[0].isBot = true;
        PlayerInput in[2] = {standing(g, 0), {}};
        std::vector<GameEvent> log;
        run(g, in, 90.f, &log);
        int throws[2] = {0, 0}, nan = 0;
        for (const GameEvent& e : log) if (e.type == EventType::Throw && e.player >= 0) ++throws[e.player];
        for (int p = 0; p < 2; ++p) nan += !std::isfinite(g.pl[p].ball.pos.x) || !std::isfinite(g.pl[p].in.head.p.x);
        CHECK(throws[0] > 3 && throws[1] > 3 && nan == 0, "both bots throw (the lobby's match runs by itself)");
        CHECK(g.match != MatchState::Meet, "bots never wait for a fist bump");
    }
    for (int lv : {Tunables::EFFORT_STANDARD, Tunables::EFFORT_CLASSIC}) {   // (CLASSIC, 0.3.33: the bots play it as well as STANDARD)
        int throws[2] = {}, ret[2] = {}, caught[2] = {}, blocks[2] = {}, hits[2] = {}, strikes[2] = {}, jug = 0, nan = 0;
        for (int seed = 0; seed < 3; ++seed) {
            Game g; g.setArena(tris); g.tun.setEffort(lv); g.tun.basicMatchTime = 0; g.reset(true);
            g.pl[0].isBot = true;
            PlayerInput in[2] = {standing(g, 0), {}};
            bool wasJug[2] = {};
            bool pending[2] = {};
            for (float t = 0; t < 120.f + 20.f * seed; t += 1.f / 72) {
                stepCopy(g, in);
                for (const GameEvent& e : g.events) {
                    if (e.player < 0 || e.player > 1) continue;
                    if (e.type == EventType::Throw) ++throws[e.player];
                    if (e.type == EventType::Returned) { ++ret[e.player]; pending[e.player] = true; }
                    if (e.type == EventType::Caught && pending[e.player]) { ++caught[e.player]; pending[e.player] = false; }
                    if (e.type == EventType::Throw) pending[e.player] = false;
                    if (e.type == EventType::ShieldBlock || e.type == EventType::KnuckleBlock) ++blocks[e.player];
                    if (e.type == EventType::HitPlayer) ++hits[e.player];
                    if (e.type == EventType::Strike) ++strikes[e.player];
                }
                for (int p = 0; p < 2; ++p) {
                    if (g.pl[p].ball.juggling && !wasJug[p]) ++jug;
                    wasJug[p] = g.pl[p].ball.juggling;
                    nan += !std::isfinite(g.pl[p].ball.pos.x);
                }
            }
        }
        std::printf("[bots at %s, three matches: throws %d %d, returns caught %d/%d %d/%d, blocks %d %d, hits %d %d, strikes %d %d, "
                    "juggles %d]\n", lv == Tunables::EFFORT_CLASSIC ? "CLASSIC" : "STANDARD", throws[0], throws[1], caught[0], ret[0],
                    caught[1], ret[1], blocks[0], blocks[1], hits[0], hits[1], strikes[0], strikes[1], jug);
        CHECK(throws[0] > 20 && throws[1] > 20 && nan == 0 && caught[0] + caught[1] > (ret[0] + ret[1]) / 2,
              lv == Tunables::EFFORT_CLASSIC ? "bots play CLASSIC: they throw, catch most returns, nothing breaks"
                                             : "bots play STANDARD: they throw, catch most returns, nothing breaks");
    }
    {
        std::printf("[shield needs a held, charged ball]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        in[0].hand[0].trigger = 1;   // pull the trigger on the empty hand
        run(g, in, 0.1f);
        CHECK(!g.pl[0].hands[0].shieldUp, "empty hand + trigger does NOT raise a shield");
        in[0].hand[0].trigger = 0;
        grabBall(g, in, 1);
        run(g, in, 0.05f);
        CHECK(g.pl[0].ball.state == BallState::Held, "trigger near ball grabs it");
        CHECK(g.pl[0].hands[1].shieldUp, "shield forms on the arm holding the charged ball");
        CHECK(!g.pl[0].hands[0].shieldUp, "no shield on the free hand");
        CHECK(g.pl[0].hands[0].knuckleUp, "Basic: free hand has a knuckle guard");
        CHECK(g.pl[0].hands[1].knuckleUp, "Basic: knuckle guard stays on the hand holding the ball (permanent)");
    }
    {
        std::printf("[slow release drops the ball]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        grabBall(g, in);
        std::vector<GameEvent> log;
        swingAndRelease(g, in, {1, 0, 0}, 0.2f, log);
        CHECK(hasEvent(log, EventType::ThrowFail), "release below MinSpeedThreshold is a drop");
        CHECK(g.pl[0].ball.state == BallState::Idle, "dropped ball floats back to the spawner");
        CHECK(!g.pl[0].hands[1].shieldUp, "dropping the ball dissipates the shield");
    }
    {
        std::printf("[swing through the idle ball with the trigger held]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        const int h = 1;
        Vec3 off = in[0].hand[h].grip.q.rotate(g.holdLocal(h));   // (the palm through it: THE PICKUP, 0.3.29)
        in[0].hand[h].trigger = 1;                                   // trigger pulled early, hand still away
        in[0].hand[h].grip.p = g.pl[0].ball.pos - off + Vec3{0, 0, 0.6f};
        run(g, in, 0.1f);
        CHECK(g.pl[0].ball.state == BallState::Idle, "trigger held away from the ball: nothing grabbed");
        std::vector<GameEvent> log;
        for (int i = 0; i < 40 && g.pl[0].ball.state != BallState::Held; ++i) {   // sweep through the ball
            in[0].hand[h].grip.p += Vec3{0, 0, -0.02f};
            PlayerInput tmp[2] = {in[0], in[1]};
            g.step(1.f / 72, tmp);
            log.insert(log.end(), g.events.begin(), g.events.end());
        }
        CHECK(g.pl[0].ball.state == BallState::Held && hasEvent(log, EventType::Grab), "sweeping through it grabs it");
    }
    {
        std::printf("[the rising ball can be taken off the spawner]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        const int h = 1;
        g.respawnBall(0);
        const Vec3 off = in[0].hand[h].grip.q.rotate(g.holdLocal(h));   // (the palm on it: THE PICKUP, 0.3.29)
        // still under the floor (the rings): a hand where it will come up takes nothing
        in[0].hand[h].trigger = 1;
        run(g, in, 0.3f);
        in[0].hand[h].grip.p = g.pl[0].ball.pos - off;
        run(g, in, 1.f / 72);
        CHECK(g.pl[0].ball.state == BallState::Spawning, "under the floor: not grabbable yet");
        // up and rising: the hand on it with the trigger held takes it, before it reaches the top
        std::vector<GameEvent> log;
        while (g.pl[0].ball.state == BallState::Spawning && g.pl[0].ball.timer > g.tun.spawnRiseTime * 0.5f) {
            in[0].hand[h].grip.p = g.pl[0].ball.pos - off;
            PlayerInput tmp[2] = {in[0], in[1]};
            g.step(1.f / 72, tmp);
            log.insert(log.end(), g.events.begin(), g.events.end());
        }
        CHECK(g.pl[0].ball.state == BallState::Held && hasEvent(log, EventType::Grab), "grabbed while it rises");
        CHECK(!hasEvent(log, EventType::Spawn), "... before it reached the top");
        CHECK(g.pl[0].hands[h].shieldUp, "and it's charged: the shield is up");
    }
    {
        std::printf("[CATCHES ONLINE: a catch is judged as the player saw the ball]\n");
        bool held[3] = {};
        for (int pass = 0; pass < 3; ++pass) {   // 0: seen on time, 1: seen 0.12 s late, 2: late but the rule off
            PlayerInput in[2]; Game g = makeGame(tris, in);
            g.lateCatch = pass != 2;
            Ball& b = g.pl[0].ball;
            const Vec3 head = in[0].head.p;
            b.state = BallState::Returning; b.instigator = 0;
            b.pos = head + Vec3{3.f, -0.3f, 0.f}; b.vel = {-10.f, 0.f, 0.f}; b.speedLimit = 10.f;
            in[0].hand[0].trigger = in[0].hand[1].trigger = 0;
            Vec3 then{};
            for (int i = 0; i < 11; ++i) {   // 11 steps of 1/72 s: about 0.15 s
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                if (i == 2) then = b.pos;      // where it was about 0.12 s before the last step
            }
            const int h = 1;
            const Vec3 off = in[0].hand[h].grip.q.rotate(g.tun.catcherOffset);
            in[0].hand[h].grip.p = then - off;   // the hand where the ball was then, the trigger pulled
            in[0].hand[h].trigger = 1;
            g.seenLate[0] = pass == 0 ? 0.f : 0.12f;
            PlayerInput tmp[2] = {in[0], in[1]};
            g.step(1.f / 72, tmp);
            held[pass] = b.state == BallState::Held;
        }
        CHECK(!held[0], "seen on time: a hand where the ball was 0.12 s ago doesn't catch it");
        CHECK(held[1], "seen 0.12 s late (the round trip): the same hand catches it");
        CHECK(!held[2], "... and not with the rule off");
    }
    {
        std::printf("[CATCHES ONLINE: your own ball's hit waits for your catch]\n");
        // 0: seen on time (the hit at once); 1: 0.1 s late, no catch (the hit after the wait); 2: 0.1 s late, caught
        bool hitAtOnce[3] = {}, waited[3] = {}, hitLater[3] = {}, held[3] = {};
        for (int pass = 0; pass < 3; ++pass) {
            PlayerInput in[2]; Game g = makeGame(tris, in);
            Ball& b = g.pl[0].ball;
            const Vec3 head = in[0].head.p;
            b.state = BallState::Returning; b.instigator = 0; b.timer = 1.f;
            b.pos = head + Vec3{1.5f, 0.f, 0.f}; b.vel = {-10.f, 0.f, 0.f}; b.speedLimit = 10.f;
            in[0].hand[0].trigger = in[0].hand[1].trigger = 0;
            g.seenLate[0] = pass == 0 ? 0.f : 0.1f;
            std::vector<GameEvent> log;
            int arrived = -1;
            for (int i = 0; i < 72 && b.state != BallState::Spawning && b.state != BallState::Held; ++i) {
                if (pass == 2 && b.hitWaitAt >= 0.f) {   // the catch, as the player made it, arriving during the wait
                    const Vec3 off = in[0].hand[1].grip.q.rotate(g.tun.catcherOffset);
                    in[0].hand[1].grip.p = b.pos - off;
                    in[0].hand[1].trigger = 1;
                }
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                log.insert(log.end(), g.events.begin(), g.events.end());
                if (arrived < 0 && (b.hitWaitAt >= 0.f || hasEvent(log, EventType::HitPlayer))) arrived = i;
                if (b.hitWaitAt >= 0.f) waited[pass] = true;
                if (arrived >= 0 && i == arrived && hasEvent(log, EventType::HitPlayer)) hitAtOnce[pass] = true;
            }
            hitLater[pass] = !hitAtOnce[pass] && hasEvent(log, EventType::HitPlayer);
            held[pass] = b.state == BallState::Held;
        }
        CHECK(hitAtOnce[0] && !waited[0], "seen on time: your own ball hits you at once, as before");
        CHECK(waited[1] && hitLater[1] && !held[1], "seen late, no catch: it waits at you, then it's the point");
        CHECK(waited[2] && held[2] && !hitLater[2], "seen late, caught during the wait: the catch wins, no point");
    }
    {
        std::printf("[your own ball is yours to catch, whoever touched it last]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        Ball& b = g.pl[0].ball;
        b.state = BallState::Flying; b.instigator = 1;   // (the other player blocked it last)
        b.pos = in[0].head.p + Vec3{0.6f, -0.4f, 0.2f}; b.vel = {-1.0f, 0.f, 0.f}; b.speedLimit = 1.0f;
        const int h = 1;
        const Vec3 off = in[0].hand[h].grip.q.rotate(g.tun.catcherOffset);
        in[0].hand[h].grip.p = b.pos - off;
        in[0].hand[h].trigger = 1;
        std::vector<GameEvent> log;
        run(g, in, 1.f / 72, &log);
        CHECK(b.state == BallState::Held && hasEvent(log, EventType::Caught), "caught, though the other player touched it last");
    }
    {
        std::printf("[THE EFFORT CARD: LESSER, STANDARD and HARDER (0.3.30)]\n");
        Tunables t;
        CHECK(t.wallsLively && t.wallsLivelyNow() && t.effortLevel() == Tunables::EFFORT_STANDARD && t.effortNow() == Tunables::EFFORT_STANDARD &&
                  t.statsMode() == Tunables::MODE_STANDARD,
              "the rules as they come: LIVELY WALLS, STANDARD, counted as standard");
        CHECK(t.statsModeOld() == 2, "... which a server knowing no other counts as custom (LIVELY WALLS wasn't the standard to 0.3.29)");
        Tunables l; l.setEffort(Tunables::EFFORT_LESSER);
        CHECK(!l.wallsLively && l.effortLevel() == Tunables::EFFORT_LESSER && l.statsMode() == Tunables::MODE_LESSER && l.statsModeOld() == 0,
              "LESSER: the standard walls, counted as LESSER (and as the standard by a server knowing no other)");
        Tunables h; h.setEffort(Tunables::EFFORT_HARDER);
        CHECK(h.wallsClassicNow() && h.curveAssistNow() && h.firmThrowNow() && h.maxPunchNow() && h.perStrike() == 1.0f &&
                  h.ballGrowthNow() == 1 && h.aimAssistNow() == 1 && h.effortLevel() == Tunables::EFFORT_HARDER &&
                  h.statsMode() == Tunables::MODE_HARDER && h.statsModeOld() == 2,
              "HARDER: CLASSIC with CURVE ASSIST, FIRM, MAX EFFORT, FAST STRIKES, BALL GROWTH QUARTER, AIM ASSIST LOW; counted as HARDER");
        Tunables ha = h; ha.advanced = true;
        Tunables hn = h; hn.knuckleMode = 0; hn.knuckleReturns = 0;
        CHECK(ha.effortLevel() == Tunables::EFFORT_HARDER && ha.statsMode() == Tunables::MODE_HARDER && hn.effortLevel() == Tunables::EFFORT_HARDER &&
                  hn.effortNow() == Tunables::EFFORT_HARDER && hn.statsMode() == Tunables::MODE_CUSTOM,
              "the level never sets the format: HARDER in ADVANCED too; knuckle guards off, its returns don't count (Basic without "
              "the guards is custom, as before)");
        Tunables h26 = h; h26.matchVersion = 3026;
        Tunables s21; s21.matchVersion = 3021;
        Tunables bz; bz.experimental = true; bz.expRoom = ROOM_BLITZ; bz.shields = true;
        Tunables l21 = l; l21.matchVersion = 3021;
        Tunables s26; s26.matchVersion = 3026;
        Tunables s27; s27.matchVersion = 3027;
        Tunables s20; s20.matchVersion = 3020;
        CHECK(h26.effortNow() == Tunables::EFFORT_HARDER && !h26.firmThrowNow() && h26.fullThrowNow() &&
                  s21.effortNow() == Tunables::EFFORT_CUSTOM && !s21.wallsLivelyNow() && !s21.wallGripNow() && !s21.naturalThrowNow() &&
                  s26.effortNow() == Tunables::EFFORT_CUSTOM && !s26.curveAssistNow() && s27.effortNow() == Tunables::EFFORT_STANDARD &&
                  s20.effortNow() == Tunables::EFFORT_LESSER && s20.statsMode() == Tunables::MODE_LESSER &&
                  l21.effortNow() == Tunables::EFFORT_LESSER && bz.effortNow() == Tunables::EFFORT_STANDARD,
              "FAIR MATCHES: HARDER with a 0.3.26 player stays HARDER (FULL EFFORT, no CLASSIC); STANDARD only with every game "
              "0.3.27 or later (with a 0.3.21 or 0.3.26 player it plays partly: custom; with a 0.3.20 one, LESSER's rules: "
              "LESSER); LESSER with a 0.3.21 player stays LESSER; FIREBALL BLITZ: STANDARD");
        Tunables c = t; c.wallGrip = false;
        Tunables m = l; m.aimAssist = 2;   // (MEDIUM chosen in Basic: LESSER's own, as the rules say)
        Tunables m2 = t; m2.aimAssist = 2;
        CHECK(c.effortLevel() == Tunables::EFFORT_CUSTOM && c.statsMode() == Tunables::MODE_CUSTOM && m.effortLevel() == Tunables::EFFORT_LESSER &&
                  m2.effortLevel() == Tunables::EFFORT_CUSTOM,
              "anything else changed: no level, custom; aim assist by what it gives (MEDIUM in Basic is LESSER's, not STANDARD's)");
        Tunables back = h; back.setEffort(Tunables::EFFORT_STANDARD);
        const Tunables std0;
        CHECK(back.effortLevel() == Tunables::EFFORT_STANDARD && back.wallsLively == std0.wallsLively && back.throwPower == std0.throwPower &&
                  back.knuckleReturns == std0.knuckleReturns && back.strikeSpeed == std0.strikeSpeed && back.ballGrowth == std0.ballGrowth &&
                  back.aimAssist == std0.aimAssist && back.wallsClassic == std0.wallsClassic && back.curveAssist == std0.curveAssist,
              "STANDARD after HARDER: every feel option back to the rules' own");
        // settings.cfg 12's move (main.cpp, after loadSettings): a 0.3.29 player's rules at the old standard, LESSER,
        // move to STANDARD by their walls alone; what a level doesn't weigh stays theirs (the code review, 2026-12-12:
        // setEffort had put back a KNUCKLE RETURNS chosen in ROUNDS, guards off, and a LOW chosen there, its own rule)
        // (from 0.3.31 a settings file is read over 0.3.30's defaults, so what it doesn't name keeps that game's meaning)
        Tunables old; old.setEffort(Tunables::EFFORT_LESSER); old.advanced = true; old.knuckleReturns = 2; old.aimAssist = 1;
        CHECK(!old.knuckleGuards() && old.effortLevel() == Tunables::EFFORT_LESSER, "a 0.3.29 ROUNDS player's own returns and LOW: still LESSER");
        Tunables moved = old; moved.wallsLively = true;
        Tunables wholly = old; wholly.setEffort(Tunables::EFFORT_STANDARD);
        CHECK(moved.standard0330() && moved.effortLevel() == Tunables::EFFORT_CUSTOM && moved.knuckleReturns == 2 && moved.aimAssist == 1 &&
                  wholly.knuckleReturns == 1,
              "the walls alone make it 0.3.30's STANDARD (custom from 0.3.31: settings.cfg 13 moves it on), KNUCKLE RETURNS and "
              "AIM ASSIST kept (setEffort would have set the returns)");
        // settings.cfg 13's move (Tunables::moveTo0331, main.cpp after loadSettings): 0.3.30's STANDARD to this one; a
        // ROUNDS player's own KNUCKLE RETURNS kept; anything else chosen stays as it is (the code review, 2026-12-13)
        {
            Tunables guards; guards.setEffort(Tunables::EFFORT_LESSER); guards.wallsLively = true;   // (Basic: guards on)
            Tunables rounds = moved;                                                                  // (ROUNDS: guards off, returns 2)
            Tunables roundsReg = old; roundsReg.wallsLively = true; roundsReg.knuckleReturns = 0;     // (guards off, regulation)
            Tunables own = guards; own.aimAssist = 3;                                                 // (AIM ASSIST HIGH: their own)
            Tunables lesser; lesser.setEffort(Tunables::EFFORT_LESSER);
            const bool g1 = guards.moveTo0331(), r1 = rounds.moveTo0331(), r0 = roundsReg.moveTo0331(), o1 = own.moveTo0331(),
                       l1 = lesser.moveTo0331();
            CHECK(g1 && guards.effortLevel() == Tunables::EFFORT_STANDARD && guards.wallGrip && guards.throwPower == 1 && guards.knuckleReturns == 1 &&
                      r1 && rounds.effortLevel() == Tunables::EFFORT_STANDARD && rounds.knuckleReturns == 2 &&
                      r0 && roundsReg.knuckleReturns == 1 && !o1 && own.aimAssist == 3 && !own.wallGrip && !l1 &&
                      lesser.effortLevel() == Tunables::EFFORT_LESSER,
                  "settings.cfg 13: 0.3.30's STANDARD moves to the new one (a ROUNDS player's own KNUCKLE RETURNS kept); "
                  "rules chosen otherwise, and LESSER, stay");
        }
        // STANDARD from 0.3.31: the owner's save of 2026-12-13 ("make STANDARD my new save 2"), SQUARE's slot 2:
        // 0,1,-1,180,0,5,1,0,0, 0,0,0,1,1,1,2,0,10, 1,1,2,1,1,1,0,1,0
        Tunables sv; sv.setEffort(Tunables::EFFORT_LESSER); sv.setEffort(Tunables::EFFORT_STANDARD);
        CHECK(sv.wallsLively && sv.wallGrip && sv.bankAssist == 2 && sv.throwPower == 1 && sv.knuckleReturns == 1 && !sv.wallsClassic &&
                  sv.curveAssist && !sv.aimOffWalls && sv.strikeSpeed == 0 && sv.aimAssist == 1 && sv.strikeZone == 1 && sv.ballGrowth == 1 &&
                  sv.gutter == 1 && sv.effortLevel() == Tunables::EFFORT_STANDARD,
              "STANDARD is the owner's save of 2026-12-13: LIVELY WALLS with WALL GRIP, BANK ASSIST MEDIUM, CURVE ASSIST, NATURAL "
              "THROWS, PUNCH RETURNS, AIM ASSIST LOW, BALL GROWTH QUARTER; strikes, the ring and the gutter at regulation");
        const Tunables dflt;
        CHECK(dflt.wallGrip == sv.wallGrip && dflt.bankAssist == sv.bankAssist && dflt.throwPower == sv.throwPower &&
                  dflt.knuckleReturns == sv.knuckleReturns && dflt.curveAssist == sv.curveAssist && dflt.aimAssist == sv.aimAssist &&
                  dflt.ballGrowth == sv.ballGrowth && dflt.wallsLively == sv.wallsLively && dflt.strikeSpeed == sv.strikeSpeed,
              "... and the rules as they come are that STANDARD");
        Tunables lw = sv; lw.setEffort(Tunables::EFFORT_LESSER);
        CHECK(!lw.wallsLively && !lw.wallGrip && lw.bankAssist == 0 && lw.throwPower == 0 && lw.knuckleReturns == 0 && !lw.curveAssist &&
                  lw.aimAssist == -1 && lw.ballGrowth == 3 && lw.effortLevel() == Tunables::EFFORT_LESSER,
              "LESSER: every feel option at regulation, standard walls");
    }
    {
        std::printf("[STRIKE SPEED: a host's option for faster strikes]\n");
        Tunables t;
        CHECK(t.strikeSpeed == 0 && t.perStrike() == 0.5f, "regulation by default: 0.5 m/s a strike, the original's");
        CHECK(t.statsMode() == 0, "... and a regulation match counts as standard");
        t.strikeSpeed = 1; const float fast = t.perStrike();
        t.strikeSpeed = 2; const float faster = t.perStrike();
        CHECK(fast == 1.0f && faster == 1.5f, "FAST 1.0 m/s, FASTER 1.5 m/s a strike");
        CHECK(t.statsMode() == 2, "a match on FASTER counts as custom, not standard");
        t.experimental = true; t.expRoom = ROOM_BLITZ;
        CHECK(t.perStrike() == 0.5f, "four-player rooms stay at regulation");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        g.pl[1].strikesAgainst = 3;   // (three strikes held by player 0: strikesHeld)
        const float reg = g.throwSpeedFromHandSpeed(99.f, 0);
        g.tun.strikeSpeed = 2;
        const float fs = g.throwSpeedFromHandSpeed(99.f, 0);
        std::printf("    a full-power throw with %d strikes: %.2f m/s regulation, %.2f m/s FASTER\n", g.strikesHeld(0), reg, fs);
        CHECK(g.strikesHeld(0) == 0 || fs > reg, "a full-power throw with strikes is faster on FASTER");
    }
    {   // THE CLASSIC BALL (0.3.32; the owner, 2026-12-15, from her research on the reference game): BALL GROWTH: CLASSIC,
        // STRIKES: RETURNS ONLY, each an option, the defaults and the standard unchanged; RETURNS: HOMING, the rule in every
        // 0.3.32 match from 2026-12-17 (the owner: "i think it needs to be always on")
        std::printf("[the classic ball: BALL GROWTH CLASSIC, STRIKES ON RETURNS ONLY, HOMING RETURNS]\n");
        {
            const Tunables t;
            Game g;
            g.pl[1].strikesAgainst = 5;
            CHECK(t.ballGrowth == 1 && t.strikeSpeed == 0 && t.returnsHoming && t.ballGrowthNow() == 1 && t.strikeSpeedNow() == 0 &&
                      t.returnsHomingNow() && t.perStrike() == 0.5f && t.returnPerStrike() == 0.f && t.statsMode() == 0 &&
                      t.effortLevel() == Tunables::EFFORT_STANDARD && g.returnSpeedOf(0) == g.tun.returnSpeed &&
                      std::fabs(g.strikeScale(4) - 1.25f) < 1e-4f,
                  "by default: BALL GROWTH QUARTER, REGULATION strikes, a homing return at 10 m/s whatever the strikes; standard");
            Tunables lv = t;
            lv.returnsHoming = false; lv.ballGrowth = 4; lv.strikeSpeed = 3;
            lv.setEffort(Tunables::EFFORT_STANDARD);
            CHECK(lv.returnsHoming && lv.ballGrowth == 1 && lv.strikeSpeed == 0, "a level of THE EFFORT CARD puts all three back (HOMING)");
            // HOMING in every 0.3.32 match: every level, every room, Basic and Advanced, with or without room options; an
            // older game in the match: STRAIGHT (FAIR MATCHES)
            bool every = true, older = true;
            for (int e : {Tunables::EFFORT_LESSER, Tunables::EFFORT_STANDARD, Tunables::EFFORT_HARDER})
                for (int room = -1; room <= ROOM_BLITZ; ++room)
                    for (bool adv : {false, true}) {
                        Tunables r;
                        r.advanced = adv;
                        r.setEffort(e);
                        r.experimental = room >= 0;
                        if (room >= 0) r.expRoom = room;
                        r.matchVersion = Tunables::kVerAll;
                        every = every && r.returnsHomingNow();
                        r.matchVersion = Tunables::kVerClassicBall;
                        every = every && r.returnsHomingNow();
                        for (int old : {3031, Tunables::kVerRoomOptions, 3010}) {
                            r.matchVersion = old;
                            older = older && !r.returnsHomingNow();
                        }
                    }
            CHECK(every, "HOMING returns at every level, in every room, Basic and Advanced, in a 0.3.32 match");
            CHECK(older, "... STRAIGHT with an older game in the match (0.3.31, 0.3.21, 0.3.10)");
            Tunables lesson;
            training::lessonOptions(lesson, Tunables{}, false);
            CHECK(lesson.returnsHomingNow(), "... and in the lessons");
        }
        {   // BALL GROWTH: CLASSIC, cbrt(1 + 0.25 n)
            Game g;
            g.tun.ballGrowth = 4;
            const float s0 = g.strikeScale(0), s1 = g.strikeScale(1), s4 = g.strikeScale(4), s42 = g.strikeScale(42);
            std::printf("    CLASSIC at 0/1/4/42 strikes: %.4f %.4f %.4f %.4f\n", s0, s1, s4, s42);
            CHECK(std::fabs(s0 - 1.f) < 1e-5f && std::fabs(s1 - std::cbrt(1.25f)) < 1e-4f && std::fabs(s4 - std::cbrt(2.f)) < 1e-4f &&
                      std::fabs(s42 - std::cbrt(11.5f)) < 1e-4f && s42 < g.tun.maxBallScaleNew,
                  "BALL GROWTH CLASSIC: 1x, 1.077x, 1.260x, 2.257x at 0, 1, 4 and 42 strikes (under the 2.75x cap)");
            CHECK(g.tun.ballGrowthNow() == 4 && g.tun.statsMode() == 2 && g.tun.effortLevel() == Tunables::EFFORT_CUSTOM,
                  "... a custom match");
            g.tun.matchVersion = 3031;
            CHECK(g.tun.ballGrowthNow() == 3 && std::fabs(g.strikeScale(4) - 2.f) < 1e-4f,
                  "... with a 0.3.31 player in the match: REGULATION, as their game reads it (FAIR MATCHES)");
            g.tun.matchVersion = Tunables::kVerAll;
            g.tun.experimental = true; g.tun.expRoom = ROOM_CORNERS;
            CHECK(g.tun.ballGrowthNow() == 3, "... and the four-player rooms grow as the rules say, as for every BALL GROWTH");
        }
        // a miss off the opponent's back wall (they dodged), with strikes held: the return as it starts
        bool seekNext = false;   // (the seeking all the way, kept off for later: homingSeeks)
        auto missReturn = [&](int strikeSpeed, bool homing, int version, Game& g, PlayerInput* in, std::vector<GameEvent>& log) {
            g = makeGame(tris, in);
            g.tun.strikeSpeed = strikeSpeed;
            g.tun.returnsHoming = homing;
            g.tun.homingSeeks = seekNext;
            g.tun.matchVersion = version;
            g.pl[1].strikesAgainst = 3;   // (three strikes held by player 0)
            in[1].head.p.z = 2.0f;
            grabBall(g, in);
            swingAndRelease(g, in, normalize(Vec3{1, 0.02f, -0.03f}), 6.0f, log);
            for (int i = 0; i < 160 && !hasEvent(log, EventType::Returned, 0); ++i) {
                stepCopy(g, in);
                log.insert(log.end(), g.events.begin(), g.events.end());
            }
            return hasEvent(log, EventType::Returned, 0) && g.pl[0].ball.state == BallState::Returning;
        };
        {   // STRIKES: RETURNS ONLY
            Tunables t;
            t.strikeSpeed = 3;
            CHECK(t.strikeSpeedNow() == 3 && t.perStrike() == 0.f && t.returnPerStrike() == 0.5f && t.statsMode() == 2,
                  "RETURNS ONLY: nothing a strike on a throw, 0.5 m/s a strike on a return; custom");
            t.matchVersion = 3031;
            CHECK(t.strikeSpeedNow() == 0 && t.perStrike() == 0.5f && t.returnPerStrike() == 0.f,
                  "... with a 0.3.31 player in the match: REGULATION (FAIR MATCHES)");
            PlayerInput in[2]; Game g = makeGame(tris, in);
            g.pl[1].strikesAgainst = 3;
            const float reg = g.throwSpeedFromHandSpeed(99.f, 0), regRet = g.returnSpeedOf(0);
            g.tun.strikeSpeed = 3;
            const float ro = g.throwSpeedFromHandSpeed(99.f, 0), roRet = g.returnSpeedOf(0);
            g.pl[1].strikesAgainst = 0;
            const float ro0 = g.throwSpeedFromHandSpeed(99.f, 0);
            std::printf("    3 strikes: a full throw %.2f m/s regulation, %.2f RETURNS ONLY (%.2f with none); a return %.2f, %.2f\n", reg, ro,
                        ro0, regRet, roRet);
            CHECK(std::fabs(ro - ro0) < 1e-5f && std::fabs(ro - g.tun.projectileMaxSpeed) < 1e-4f && reg > ro &&
                      std::fabs(regRet - 10.f) < 1e-5f && std::fabs(roRet - 11.5f) < 1e-5f,
                  "RETURNS ONLY with 3 strikes: a full throw 14 m/s, as with none (regulation 15.5); a return 11.5 m/s (regulation 10)");
            std::vector<GameEvent> log;
            const bool back = missReturn(3, false, Tunables::kVerAll, g, in, log);
            const Ball& b = g.pl[0].ball;
            const float want = 10.f + 0.5f * (float)g.strikesHeld(0);
            std::printf("    off the back wall with %d strikes: %.2f m/s (speed limit %.2f)\n", g.strikesHeld(0), length(b.vel), b.speedLimit);
            CHECK(back && std::fabs(length(b.vel) - want) < 0.05f && std::fabs(b.speedLimit - want) < 1e-4f && want > 10.f,
                  "RETURNS ONLY: the ball comes back off the opponent's back wall at 10 m/s + 0.5 a strike");
            std::vector<GameEvent> log2;
            missReturn(3, false, 3031, g, in, log2);
            CHECK(std::fabs(g.pl[0].ball.speedLimit - 10.f) < 1e-4f, "... with a 0.3.31 player in the match: 10 m/s, as ever");
        }
        {   // RETURNS: HOMING
            Tunables t;
            CHECK(t.returnsHomingNow() && t.statsMode() == 0 && t.effortLevel() == Tunables::EFFORT_STANDARD,
                  "HOMING: a standard match, as every 0.3.32 match homes");
            Tunables lesser;   // (LESSER, as games to 0.3.29 count it, statsModeOld: the rules as they were, homing or not)
            lesser.setEffort(Tunables::EFFORT_LESSER);
            const int lesserOld = lesser.statsModeOld();
            lesser.matchVersion = 3031;
            CHECK(lesserOld == 0 && lesser.statsModeOld() == 0, "... LESSER counts as the rules as they were to an older server, homing (0.3.32) or not (0.3.31)");
            t.returnsHoming = false;
            CHECK(!t.returnsHomingNow() && t.statsMode() == 2 && t.effortLevel() == Tunables::EFFORT_CUSTOM,
                  "STRAIGHT chosen in a 0.3.32 match: a custom match");
            t.returnsHoming = true;
            t.matchVersion = 3031;
            CHECK(!t.returnsHomingNow(), "... with a 0.3.31 player in the match: STRAIGHT (FAIR MATCHES)");
            // HOMING (the owner, 2026-12-19): aimed at the owner's head as the return starts, then straight; STRAIGHT:
            // at the chest. Either way it doesn't follow them
            auto aimOf = [&](bool homing) {
                PlayerInput in[2]; Game g;
                std::vector<GameEvent> log;
                if (!missReturn(0, homing, Tunables::kVerAll, g, in, log)) return 9.f;
                const Ball& b = g.pl[0].ball;
                const Vec3 at = homing ? g.homingPoint(0) : g.chestPoint(0);
                return std::acos(std::max(-1.f, std::min(1.f, dot(normalize(b.vel), normalize(at - b.pos))))) * 57.2957795f;
            };
            const float aimH = aimOf(true), aimS = aimOf(false);
            std::printf("    a return's aim as it starts: HOMING %.2f deg off the head, STRAIGHT %.2f deg off the chest\n", aimH, aimS);
            CHECK(aimH < 1.f && aimS < 1.f, "HOMING: a return takes its aim at the owner's head as it starts (STRAIGHT: the chest)");
            {   // ... and keeps to that line: no spin left to curve it (the owner, 2026-12-19, a curved throw's return missed her)
                PlayerInput in[2]; Game g;
                std::vector<GameEvent> log;
                g = makeGame(tris, in);
                g.pl[1].strikesAgainst = 3;
                in[1].head.p.z = 2.0f;
                grabBall(g, in);
                swingAndRelease(g, in, normalize(Vec3{1, 0.02f, -0.03f}), 6.0f, log);
                g.pl[0].ball.spin = {0, 25.f, 0};   // (a hard curve on the throw)
                for (int i = 0; i < 200 && !hasEvent(log, EventType::Returned, 0); ++i) { stepCopy(g, in); log.insert(log.end(), g.events.begin(), g.events.end()); }
                const Vec3 head = g.homingPoint(0), start = g.pl[0].ball.pos;
                float off = 0.f;
                for (int i = 0; i < 36 && g.pl[0].ball.state == BallState::Returning; ++i) {
                    stepCopy(g, in);
                    const Vec3 d = normalize(head - start), q = g.pl[0].ball.pos - start;
                    off = std::max(off, length(q - d * dot(q, d)));
                }
                std::printf("    a curved throw's return: %.3f m off the line to the head at most, half a second in\n", off);
                CHECK(hasEvent(log, EventType::Returned, 0) && off < 0.02f, "HOMING: a curved throw's return flies straight at the head, no curve left");
            }
            // the owner steps 1.2 m aside as the return starts: neither finds them (the seeking, kept off: it does)
            auto sideStep = [&](bool homing, int version) {
                PlayerInput in[2]; Game g;
                std::vector<GameEvent> log;
                if (!missReturn(0, homing, version, g, in, log)) return -1;
                in[0].head.p.z = 1.2f;
                log.clear();
                run(g, in, 4.0f, &log);
                return hasEvent(log, EventType::HitPlayer, 0) ? 1 : 0;
            };
            const int straight = sideStep(false, Tunables::kVerAll), homing = sideStep(true, Tunables::kVerAll), old = sideStep(true, 3031);
            seekNext = true;
            const int seeks = sideStep(true, Tunables::kVerAll), seeksOld = sideStep(true, 3031);
            CHECK(straight == 0 && homing == 0 && old == 0 && seeks == 1 && seeksOld == 0,
                  "HOMING: a return flies straight once aimed, so a step aside 1.2 m clears it (the seeking, kept off, follows them)");
            // the seeking (kept off): the owner moves 2 m aside late, the return 5 m off: it turns at 90 degrees a second
            // at most, its speed kept
            PlayerInput in[2]; Game g;
            std::vector<GameEvent> log;
            const bool back = missReturn(0, true, Tunables::kVerAll, g, in, log);
            Ball& b = g.pl[0].ball;
            for (int i = 0; i < 400 && b.state == BallState::Returning && b.pos.x > g.pl[0].in.head.p.x + 5.f; ++i) stepCopy(g, in);
            in[0].head.p.z = 2.0f;
            float most = 0.f, speedOff = 0.f;
            int steps = 0;
            for (int i = 0; i < 72 && b.state == BallState::Returning; ++i) {
                const Vec3 v0 = b.vel;
                stepCopy(g, in);
                if (b.state != BallState::Returning || hasEvent(g.events, EventType::Bounce)) break;
                const float ang = std::acos(std::max(-1.f, std::min(1.f, dot(normalize(v0), normalize(b.vel))))) * 57.2957795f * 72.f;
                most = std::max(most, ang);
                speedOff = std::max(speedOff, std::fabs(length(b.vel) - 10.f));
                ++steps;
            }
            std::printf("    a late 2 m move: turned at up to %.1f deg/s over %d steps, the speed within %.4f m/s of 10\n", most, steps, speedOff);
            CHECK(back && steps > 5 && most <= 90.5f && most > 80.f && speedOff < 0.01f,
                  "the seeking (kept off): it turns at 90 degrees a second at most, its speed kept");
            seekNext = false;
        }
        {   // the bots' read of a homing return (predictBall): it homes on the reader's head where it is, as the game turns
            // it; not on where the read's copy moves the reader out of the way (50 m under the floor: the first try
            // at HOMING always on, 2026-12-17, read every bot's own return diving into the floor)
            PlayerInput in[2]; Game g;
            std::vector<GameEvent> log;
            seekNext = true;   // (the seeking, kept off for later: its read still right)
            const bool back = missReturn(0, true, Tunables::kVerAll, g, in, log);
            seekNext = false;
            in[0].head.p.z = 1.0f;   // (a metre aside: the return turns toward them)
            stepCopy(g, in);
            std::vector<BallPathPt> path;
            const Vec3 chest = g.homingPoint(0);
            g.predictBall(0, 0, 2.5f, 1.f / 72, path, &chest);
            float worst = 0.f, nearest = 9.f;
            size_t k = 1;
            for (; k < path.size() && g.pl[0].ball.state == BallState::Returning; ++k) {
                stepCopy(g, in);
                if (g.pl[0].ball.state != BallState::Returning) break;
                worst = std::max(worst, length(path[k].pos - g.pl[0].ball.pos));
            }
            for (const BallPathPt& x : path) nearest = std::min(nearest, length(x.pos - chest));
            std::printf("    the read of a homing return: %zu steps, %.4f m off the flight at most; it comes within %.2f m of the head\n", k, worst, nearest);
            CHECK(back && k > 20 && worst < 0.01f && nearest < 0.35f, "the seeking (kept off): a bot reads its own return turning toward its head, as it flies");
        }
    }
    {   // ROOMS AND THEIR OPTIONS (0.3.21; the owner's design, 2026-11-17): MAIDEN, AIM ASSIST, STRIKE ZONE, BALL GROWTH
        std::printf("[rooms and their options]\n");
        Tunables t;
        CHECK(!t.maidenNow() && t.aimAssistNow() == 1 && t.strikeZoneNow() == 1 && t.ballGrowthNow() == 1 && t.statsMode() == 0 &&
                  std::fabs(t.aimAssistDeg() - 1.5f) < 1e-4f && std::fabs(t.strikeRadius() - 0.7f) < 1e-4f && t.growthShare() == 0.25f,
              "by default (STANDARD from 0.3.31): AIM ASSIST LOW (1.5 deg), a 70 cm ring, BALL GROWTH QUARTER; standard");
        Tunables rs = t; rs.aimAssist = -1; rs.ballGrowth = 3;
        CHECK(rs.aimAssistNow() == 2 && std::fabs(rs.aimAssistDeg() - 3.f) < 1e-4f && rs.growthShare() == 1.f && rs.statsMode() == 2,
              "as the rules say (0.3.30's defaults): Basic's MEDIUM (3 deg), the ball's full growth; custom beside the rest of STANDARD");
        t.advanced = true;
        CHECK(t.aimAssistNow() == 1 && std::fabs(t.aimAssistDeg() - 1.5f) < 1e-4f && t.statsMode() == 0, "Advanced: LOW (1.5 deg)");
        // a throw 8 degrees off the opponent's chest, aim assist on: how far it turns toward them
        float turned[4] = {};
        for (int s = 0; s < 4; ++s) {
            PlayerInput in[2]; Game g = makeGame(tris, in);
            g.tun.aimAssist = s;
            const Vec3 from = g.tun.start[0] + Vec3{0.6f, 1.3f, 0};
            const Vec3 d0 = normalize(g.chestPoint(1) - from);
            const Vec3 dir = Quat::axisAngle({0, 1, 0}, 8.f * 3.14159265f / 180.f).rotate(d0);
            g.serve(0, from, dir, 10.f, {0, 0, 0}, true);
            turned[s] = std::acos(std::max(-1.f, std::min(1.f, dot(normalize(g.pl[0].ball.vel), dir)))) * 57.2957795f;
        }
        std::printf("       (a throw 8 deg off, turned: OFF %.2f, LOW %.2f, MEDIUM %.2f, HIGH %.2f deg)\n", turned[0], turned[1], turned[2], turned[3]);
        CHECK(turned[0] < 0.01f && std::fabs(turned[1] - 1.5f) < 0.1f && std::fabs(turned[2] - 3.f) < 0.1f && std::fabs(turned[3] - 4.5f) < 0.1f,
              "AIM ASSIST: a throw is turned OFF 0, LOW 1.5, MEDIUM 3, HIGH 4.5 deg toward its target");
        // a ball through the ring off its centre: a strike or not, by the ring's size; any part of the ball inside counts
        // (STRIKE BY TOUCH, 0.3.27: its middle up to its 10 cm radius past the edge), a 0.3.26 player in it: its middle
        auto strikeAt = [&](int zone, float off, int version = Tunables::kVerAll, float scale = 1.f) {
            PlayerInput in[2]; Game g = makeGame(tris, in);
            g.tun.strikeZone = zone;
            g.tun.matchVersion = version;
            in[0].head.p.z = -1.5f; g.pl[0].in.head.p.z = -1.5f;   // (out of the way)
            Ball& b = g.pl[1].ball;
            const Vec3 at = g.strikeZoneCenter(0) + Vec3{0, 0, off};
            fireOpponentBall(g, at + normalize(at - (g.tun.start[1] + Vec3{-0.6f, 1.6f, 0})) * 0.5f);
            b.scale = scale;
            if (scale > 1.f) g.pl[0].strikesAgainst = 13;   // (and kept that size: 13 strikes earned, 2.45x)
            std::vector<GameEvent> log;
            run(g, in, 2.0f, &log);
            return hasEvent(log, EventType::Strike, 0);
        };
        // (touch: the ball's radius, 10 cm, and 10 cm more beyond it: SMALL 70, REGULATION 90, LARGE 110)
        const bool s065 = strikeAt(0, 0.65f), s075 = strikeAt(0, 0.75f), r085 = strikeAt(1, 0.85f), r095 = strikeAt(1, 0.95f),
                   l105 = strikeAt(2, 1.05f), old075 = strikeAt(1, 0.75f, 3026), old065 = strikeAt(1, 0.65f, 3026);
        CHECK(s065 && !s075 && r085 && !r095 && l105,
              "STRIKE ZONE, BY TOUCH, 10 cm to spare: the ball's middle 65 cm out a strike in SMALL (50 cm), 75 not; 85 in REGULATION (70), 95 not; 105 in LARGE (90)");
        CHECK(old065 && !old075, "STRIKE ZONE: with a 0.3.26 player in the match, the ball's middle inside it, as their game counts");
        CHECK(strikeAt(1, 1.00f, Tunables::kVerAll, 2.45f) && !strikeAt(1, 1.10f, Tunables::kVerAll, 2.45f),
              "STRIKE ZONE, BY TOUCH: a grown ball (2.45x, 24.5 cm) by its own size and 10 cm: its middle 100 cm out a strike, 110 not");
        // BALL GROWTH: the ball at 4 strikes (regulation: twice its size)
        float grown[4] = {};
        for (int k = 0; k < 4; ++k) { Game g; g.tun.ballGrowth = k; grown[k] = g.strikeScale(4); }
        CHECK(grown[0] == 1.f && std::fabs(grown[1] - 1.25f) < 1e-4f && std::fabs(grown[2] - 1.5f) < 1e-4f && std::fabs(grown[3] - 2.f) < 1e-4f,
              "BALL GROWTH at 4 strikes: NONE 1x, QUARTER 1.25x, HALF 1.5x, REGULATION 2x");
        // MAIDEN: an uncharged ball still raises the shield, and a block never breaks it
        {
            PlayerInput in[2]; Game g = makeGame(tris, in);
            g.tun.maiden = true;
            grabBall(g, in, 1);
            g.pl[0].ball.charged = false;
            const Quat q = fromTo({0, 1, 0}, {1, 0, 0});
            const Vec3 face = g.pl[0].in.head.p;
            const Pose sl = g.shieldLocal(1);
            const Quat gq = q * sl.q.conj();
            in[0].hand[1].grip = {gq, face + Vec3{0.45f, 0, 0} - gq.rotate(sl.p)};
            run(g, in, 0.05f);
            const bool upUncharged = g.pl[0].hands[1].shieldUp;
            g.pl[0].ball.charged = true;
            fireOpponentBall(g, face);
            std::vector<GameEvent> log;
            run(g, in, 2.0f, &log);
            CHECK(upUncharged && hasEvent(log, EventType::ShieldBlock, 0) && !hasEvent(log, EventType::ShieldBreak, 0) &&
                      g.pl[0].ball.charged && g.pl[0].hands[1].shieldUp && g.pl[1].score == 0,
                  "MAIDEN: the shield is up with an uncharged ball, blocks, and stays up (no break, the charge kept)");
        }
        // FAIR MATCHES and the rooms: an older player in the match, or a four-player room, plays them as the rules say
        Tunables f;
        f.maiden = true; f.aimAssist = 3; f.strikeZone = 2; f.ballGrowth = 1;
        CHECK(f.maidenNow() && f.aimAssistNow() == 3 && f.strikeZoneNow() == 2 && f.ballGrowthNow() == 1 && f.statsMode() == 2,
              "every option plays when every player's game has them (0.3.21), and the match counts as custom");
        f.matchVersion = 3020;   // (the competition build)
        // (LESSER's: what plays is the rules as they were; STANDARD from 0.3.31 counts only with every game 0.3.27 or later)
        CHECK(!f.maidenNow() && f.aimAssistNow() == 2 && f.strikeZoneNow() == 1 && f.ballGrowthNow() == 3 &&
                  f.statsMode() == Tunables::MODE_LESSER && f.maiden && f.aimAssist == 3,
              "... a player on 0.3.20 (the competition build): all as the rules say, the match LESSER's, the host's choices kept");
        {   // the Meta competition build (0.3.20, frozen 11-15): the FOUL LINE plays; the reach, knuckles and room options as before
            Tunables c; c.matchVersion = 3020; c.foulShift = 2; c.maiden = true; c.advanced = true; c.advancedRoundsToWin = 3;
            const Vec3 k = c.knuckleOffsetNow(), ko = c.knuckleOffsetOld;
            CHECK(c.foulMove() == 1.0f && !c.fistReachNow() && k.x == ko.x && k.y == ko.y && k.z == ko.z && !c.maidenNow() &&
                      c.roundsToWinNow() == 2,
                  "a player on 0.3.20 (the competition build): FOUL LINE plays; the old reach and knuckles, no room options, BEST OF 3");
        }
        f.matchVersion = Tunables::kVerAll; f.experimental = true; f.expRoom = ROOM_DIAMOND;
        const bool diamond = f.maidenNow() && f.strikeZoneNow() == 2;
        f.expRoom = ROOM_CORNERS;
        const bool corners = !f.maidenNow() && f.aimAssistNow() == 2 && f.strikeZoneNow() == 1 && f.ballGrowthNow() == 3;
        f.expRoom = ROOM_BLITZ;
        const bool blitz = !f.maidenNow() && f.strikeZoneNow() == 1;
        CHECK(diamond && corners && blitz, "DIAMOND has them; FOUR CORNERS and FIREBALL BLITZ keep their own for now");
        f = Tunables(); f.maiden = true; f.shields = false;
        CHECK(!f.maidenNow() && f.statsMode() == 1, "MAIDEN needs shields: with SHIELDS OFF it's HOTDOG");
        {   // THE BALL IN THE LEFT PALM (a player's report, 11-19): the left hand's ball on its palm side, as the right's is
            PlayerInput in[2]; Game g = makeGame(tris, in);
            const Vec3 r = g.holdLocal(1), l = g.holdLocal(0);
            const bool mirrored = r.x < 0 && l.x == -r.x && l.y == r.y && l.z == r.z;
            g.tun.matchVersion = 3021;
            const bool older = g.holdLocal(0).x == r.x && g.holdLocal(1).x == r.x;
            g.tun.matchVersion = Tunables::kVerAll; g.tun.palmHold = false;
            const bool guest = g.holdLocal(0).x == r.x;
            CHECK(mirrored && older && guest, "the left hand's ball in its palm (grip +X) as the right's (-X); with a player on "
                                              "0.3.21, or a host that doesn't say so: where it was");
        }
        {   // SHIELD SIZE (the owner, 11-17): a ball 35 cm out from the plate's middle: past a regulation shield, blocked by +50%
            auto blocks = [&](int size) {
                PlayerInput in[2]; Game g = makeGame(tris, in);
                g.tun.shieldSize = size;
                grabBall(g, in, 1);
                const Quat q = fromTo({0, 1, 0}, {1, 0, 0});
                const Vec3 face = g.pl[0].in.head.p;
                const Pose sl = g.shieldLocal(1);
                const Quat gq = q * sl.q.conj();
                in[0].hand[1].grip = {gq, face + Vec3{0.45f, 0, 0} - gq.rotate(sl.p)};
                run(g, in, 0.05f);
                const Pose sp = g.shieldPose(0, 1);
                const Vec3 side = normalize(sp.q.rotate({1, 0, 0}));
                fireOpponentBall(g, sp.p + side * 0.35f);
                std::vector<GameEvent> log;
                run(g, in, 2.0f, &log);
                return hasEvent(log, EventType::ShieldBlock, 0);
            };
            {   // (CLASSIC, 0.3.33: the original's blocking shape, 53 x 73.9 cm; with a 0.3.32 player, every other mode's)
                Tunables k; k.setEffort(Tunables::EFFORT_CLASSIC); k.matchVersion = Tunables::kVerAll;
                const Vec3 e = k.shieldHalfNow(), s = Tunables().shieldHalfNow();
                k.matchVersion = 3032;
                const Vec3 o = k.shieldHalfNow();
                CHECK(std::fabs(e.x - 0.265f) < 1e-5f && std::fabs(e.z - 0.3695f) < 1e-5f && std::fabs(e.y - 0.03f) < 1e-5f &&
                          std::fabs(s.x - 0.20f) < 1e-5f && std::fabs(s.z - 0.32f) < 1e-5f && std::fabs(o.x - s.x) < 1e-5f && std::fabs(o.z - s.z) < 1e-5f,
                      "CLASSIC's shield blocks at the original's size; the other modes' as before; a 0.3.32 player in the match: as before");
                // CLASSIC's body: eight hits the original gave (a match in it; where each touched, forward, right and up
                // from the neck, and the way it faced there): each lies on ours
                const float hit[8][6] = {{0.014f, 0.020f, -0.605f, 0.71f, 0.07f, -0.70f}, {0.141f, -0.001f, 0.117f, 0.94f, -0.30f, -0.17f},
                                         {0.097f, 0.119f, -0.216f, 0.96f, 0.29f, 0.04f}, {0.101f, 0.031f, -0.124f, 0.96f, 0.11f, 0.24f},
                                         {0.097f, -0.050f, -0.079f, 0.96f, 0.02f, 0.27f}, {0.084f, 0.142f, -0.442f, 0.90f, 0.41f, -0.13f},
                                         {0.065f, 0.173f, -0.072f, 0.96f, 0.25f, 0.14f}, {0.165f, 0.121f, -0.200f, 0.98f, -0.17f, 0.01f}};
                int on = 0;
                float worst = 0;
                for (const auto& c : hit) {   // (looking along -z: forward -z, right +x)
                    const Pose head{Quat{}, {0, 1.7f, 0}};
                    const Vec3 at = head.p + Vec3{c[1], c[2] - 0.183f, 0.049f - c[0]}, n{c[4], c[5], -c[3]};
                    float off = 0;
                    if (Game::classicBodyTouches(head, at, 0.001f)) while (off > -0.2f && Game::classicBodyTouches(head, at + n * -off, 0.001f)) off -= 0.005f;
                    else while (off < 0.2f && !Game::classicBodyTouches(head, at, off + 0.001f)) off += 0.005f;
                    worst = std::max(worst, std::fabs(off));
                    on += std::fabs(off) <= 0.07f;
                }
                std::printf("       (CLASSIC's body: %d of 8 of the original's hits on it, the furthest %.1f cm off)\n", on, worst * 100);
                Game body;
                body.tun = k; body.tun.matchVersion = Tunables::kVerAll;
                body.pl[0].in.head = {Quat{}, {0, 1.7f, 0}};
                const float br = 0.05f;
                const bool hips = body.hitsBody(0, {0, 0.75f, 0}, br), chest = body.hitsBody(0, {0.22f, 1.3f, 0.05f}, br);
                body.tun = Tunables();
                CHECK(on == 8 && !hips && chest && body.hitsBody(0, {0, 0.75f, 0}, br) && !body.hitsBody(0, {0.22f, 1.3f, 0.05f}, br),
                      "CLASSIC's body as the original's: its hits lie on it, wider at the chest, nothing under it; the other modes' body as before");
            }
            Tunables c; c.shieldSize = 4; c.matchVersion = 3020;
            CHECK(!blocks(0) && blocks(2) && c.shieldSizeNow() == 0 && std::fabs(c.shieldScale() - 1.f) < 1e-6f,
                  "SHIELD SIZE: a ball 35 cm out from the middle passes a regulation shield, a +50% one blocks it; a 0.3.20 player: regulation");
            // BALL FEEL (the owner, 11-17): the owner's pick the standard ball; only how it looks: never custom in the stats
            Tunables f;
            const int std0 = f.statsMode();
            bool same = f.ballFeel == (BALL_TRUE | BALL_SPIN | BALL_WEIGHT);
            for (int bits = 0; bits <= BALL_FEEL_ALL; ++bits) { f.ballFeel = bits; same &= f.statsMode() == std0; }
            CHECK(same, "BALL FEEL: the standard ball is glow core, true size, visible spin, heavy; any ball feel leaves the stats as they are");
        }
        {   // THROW AND PUNCH FEEL (0.3.25; a player's report, the owner's options): THROW POWER and KNUCKLE RETURNS
            PlayerInput in[2]; Game g = makeGame(tris, in);
            g.pl[1].isBot = true;
            const float reg2 = g.throwSpeedFromHandSpeed(2.f, 0), reg5 = g.throwSpeedFromHandSpeed(5.f, 0);
            g.tun.throwPower = 1;
            const float nat2 = g.throwSpeedFromHandSpeed(2.f, 0), nat5 = g.throwSpeedFromHandSpeed(5.f, 0);
            const float natFull = g.throwSpeedFromHandSpeed(g.tun.maxInputSpeed, 0), bot2 = g.throwSpeedFromHandSpeed(2.f, 1);
            g.tun.matchVersion = 3024;
            const float old2 = g.throwSpeedFromHandSpeed(2.f, 0);
            std::printf("       (a hand at 2 m/s throws %.1f m/s REGULATION, %.1f NATURAL; at 5 m/s %.1f and %.1f; a full throw NATURAL %.1f)\n",
                        reg2, nat2, reg5, nat5, natFull);
            CHECK(std::fabs(reg2 - 4.31f) < 0.02f && std::fabs(nat2 - 2.12f) < 0.03f && std::fabs(nat5 - 9.2f) < 0.05f &&
                  std::fabs(natFull - g.tun.projectileMaxSpeed) < 1e-3f,
                  "THROW POWER: NATURAL: a light throw slow (2 m/s hand: 2.1 m/s, not 4.3), a full throw as fast as ever");
            CHECK(std::fabs(bot2 - reg2) < 1e-4f && std::fabs(old2 - reg2) < 1e-4f,
                  "THROW POWER: a bot throws as ever; with a 0.3.24 player in the match, REGULATION");
            // a knuckle guard facing +x, a ball coming in at 10 m/s: still, and punched out at 3 m/s
            auto ret = [&](int mode, float fist, float speedIn) {
                Game k = g;
                k.tun.matchVersion = Tunables::kVerAll;
                k.tun.knuckleReturns = mode;
                Ball b; b.vel = {-speedIn, 0, 0};
                return k.deflectVelocity(b, {1, 0, 0}, {fist, 0, 0}, true, 0.f).x;
            };
            const float regStill = ret(0, 0, 10), punStill = ret(1, 0, 10), regHit = ret(0, 3, 10), punHit = ret(1, 3, 10);
            const float punSlow = ret(1, 3, 5), regSlow = ret(0, 3, 5);
            std::printf("       (a ball at 10 m/s on a knuckle guard: still REGULATION %.2f, PUNCH %.2f; punched at 3 m/s %.2f and %.2f; "
                        "a 5 m/s ball punched %.2f and %.2f)\n", regStill, punStill, regHit, punHit, regSlow, punSlow);
            CHECK(std::fabs(regStill - 9.f) < 1e-3f && std::fabs(regHit - 14.7f) < 1e-3f,
                  "KNUCKLE RETURNS: REGULATION as before: 90% of the incoming speed back, the fist's added");
            CHECK(std::fabs(punStill - 4.5f) < 1e-3f && std::fabs(punHit - 11.85f) < 1e-3f && std::fabs(punSlow - 9.6f) < 1e-3f &&
                      punHit - punStill > regHit - regStill,
                  "KNUCKLE RETURNS: PUNCH: a still fist drops it back softly (4.5 m/s of 10), a punch counts for more");
            Ball sb; sb.vel = {-10, 0, 0};
            Game k = g; k.tun.matchVersion = Tunables::kVerAll; k.tun.knuckleReturns = 1;
            const float shield = k.deflectVelocity(sb, {1, 0, 0}, {0, 0, 0}, false, 0.f).x;
            CHECK(std::fabs(shield - 9.f) < 1e-3f, "KNUCKLE RETURNS: PUNCH leaves a shield's block as it is");
            {   // FULL EFFORT (0.3.26: "at least 50% more effort"): top speed only at half as hard a throw or punch again
                Game h = g;
                h.tun.matchVersion = Tunables::kVerAll; h.tun.throwPower = 2;
                const float full2 = h.throwSpeedFromHandSpeed(2.f, 0), full5 = h.throwSpeedFromHandSpeed(5.f, 0);
                const float fullOld = h.throwSpeedFromHandSpeed(h.tun.maxInputSpeed, 0);
                const float fullTop = h.throwSpeedFromHandSpeed(h.tun.maxInputSpeed * 1.5f, 0);
                h.tun.matchVersion = 3025;
                const float with25 = h.throwSpeedFromHandSpeed(5.f, 0);
                std::printf("       (FULL EFFORT: a hand at 2 m/s throws %.1f m/s, at 5 m/s %.1f; NATURAL's full throw (6.5 m/s) %.1f; "
                            "top speed at 9.75 m/s: %.1f)\n", full2, full5, fullOld, fullTop);
                CHECK(full2 < nat2 && full5 < nat5 && fullOld < 0.6f * h.tun.projectileMaxSpeed &&
                          std::fabs(fullTop - h.tun.projectileMaxSpeed) < 1e-3f && std::fabs(with25 - nat5) < 1e-4f,
                      "THROW POWER: FULL EFFORT: top speed only from a 50% faster throw; with a 0.3.25 player in the match, NATURAL");
                const float fullStill = ret(2, 0, 10), fullHit = ret(2, 3, 10), fullHard = ret(2, 4.5f, 10);
                std::printf("       (FULL EFFORT on a knuckle guard, a ball at 10 m/s: still %.2f, punched at 3 m/s %.2f, at 4.5 m/s %.2f)\n",
                            fullStill, fullHit, fullHard);
                CHECK(std::fabs(fullStill - 3.f) < 1e-3f && fullHit < punHit - 2.f && std::fabs(fullHard - punHit) < 0.01f,
                      "KNUCKLE RETURNS: FULL EFFORT: a still fist 3 m/s of 10 back, and a punch half as hard again for PUNCH's return");
                Tunables x; x.throwPower = 2; x.knuckleReturns = 2; x.matchVersion = 3025;
                Tunables y = x; y.matchVersion = 3024;
                Tunables z = x; z.matchVersion = Tunables::kVerAll;
                CHECK(x.naturalThrowNow() && !x.fullThrowNow() && x.punchReturnsNow() && !x.fullPunchNow() && y.feelStandard() &&
                          z.fullThrowNow() && z.fullPunchNow() && z.statsMode() == 2,
                      "FULL EFFORT FAIR MATCHES: a 0.3.25 player: NATURAL and PUNCH; older: REGULATION; a custom match in the stats");
            }
            {   // FULL EFFORT'S STEPS (0.3.27, the player: the throw "a little too far", the punch "a touch more"): FIRM, MAX EFFORT
                Game h = g;
                h.tun.matchVersion = Tunables::kVerAll; h.tun.throwPower = 2;
                const float full5 = h.throwSpeedFromHandSpeed(5.f, 0);
                h.tun.throwPower = 3;
                const float firm5 = h.throwSpeedFromHandSpeed(5.f, 0);
                const float firmTop = h.throwSpeedFromHandSpeed(
                    h.tun.minInputSpeed + (h.tun.maxInputSpeed - h.tun.minInputSpeed) * h.tun.firmThrowEffort, 0);
                h.tun.matchVersion = 3026;
                const float firm26 = h.throwSpeedFromHandSpeed(5.f, 0);
                std::printf("       (FIRM: a hand at 5 m/s throws %.1f m/s (FULL EFFORT %.1f, NATURAL %.1f); top speed at %.2f times the hand)\n",
                            firm5, full5, nat5, h.tun.firmThrowEffort);
                CHECK(firm5 > full5 + 0.3f && firm5 < nat5 - 0.3f && std::fabs(firmTop - h.tun.projectileMaxSpeed) < 1e-3f &&
                          std::fabs(firm26 - full5) < 1e-4f,
                      "THROW POWER: FIRM: between NATURAL and FULL EFFORT, top speed at 1.3 times; with a 0.3.26 player, FULL EFFORT");
                const float fullStill = ret(2, 0, 10), fullHit = ret(2, 3, 10);
                const float maxStill = ret(3, 0, 10), maxHit = ret(3, 3, 10);
                Game k26 = g; k26.tun.knuckleReturns = 3; k26.tun.matchVersion = 3026;
                Ball b26; b26.vel = {-10, 0, 0};
                const float max26 = k26.deflectVelocity(b26, {1, 0, 0}, {3, 0, 0}, true, 0.f).x;
                std::printf("       (MAX EFFORT on a knuckle guard, a ball at 10 m/s: still %.2f (FULL EFFORT %.2f), punched at 3 m/s %.2f (%.2f))\n",
                            maxStill, fullStill, maxHit, fullHit);
                CHECK(std::fabs(maxStill - 4.5f / 1.7f) < 1e-3f && maxHit < fullHit - 0.2f && std::fabs(max26 - fullHit) < 1e-4f,
                      "KNUCKLE RETURNS: MAX EFFORT: a still fist 2.6 m/s of 10 back, a punch does less than FULL EFFORT's; with a 0.3.26 player, FULL EFFORT");
                Tunables x; x.throwPower = 3; x.knuckleReturns = 3; x.matchVersion = 3026;
                Tunables z = x; z.matchVersion = Tunables::kVerAll;
                Tunables d; d.throwPower = 2; d.knuckleReturns = 2;
                CHECK(x.fullThrowNow() && !x.firmThrowNow() && x.fullPunchNow() && !x.maxPunchNow() && z.firmThrowNow() && z.maxPunchNow() &&
                          !d.firmThrowNow() && !d.maxPunchNow() && Tunables().throwPower == 1 && Tunables().knuckleReturns == 1,
                      "FULL EFFORT'S STEPS FAIR MATCHES: a 0.3.26 player: FULL EFFORT; the defaults NATURAL and PUNCH (STANDARD from 0.3.31)");
            }
            // FAIR MATCHES, the rooms, the stats
            Tunables f; rules0330(f); f.throwPower = 1;
            const int natMode = f.statsMode();
            f.throwPower = 0; f.knuckleReturns = 1;
            const int punMode = f.statsMode();
            Tunables c4; c4.experimental = true; c4.expRoom = ROOM_CORNERS; c4.throwPower = 1; c4.knuckleReturns = 1;
            Tunables bz = c4; bz.expRoom = ROOM_BLITZ;
            Tunables dm = c4; dm.expRoom = ROOM_DIAMOND;
            Tunables old = f; old.matchVersion = 3024;
            CHECK(natMode == 2 && punMode == 2 && Tunables().statsMode() == 0 && !Tunables().feelStandard() && Tunables().statsModeOld() == 2,
                  "THROW POWER and KNUCKLE RETURNS: either alone makes 0.3.30's rules custom in the stats; NATURAL and PUNCH by default "
                  "(STANDARD from 0.3.31; custom to a server knowing only 0.3.29's modes)");
            CHECK(c4.naturalThrowNow() && c4.punchReturnsNow() && dm.naturalThrowNow() && !bz.naturalThrowNow() &&
                      !bz.punchReturnsNow() && !old.punchReturnsNow(),
                  "THROW POWER and KNUCKLE RETURNS: the SQUARE, DIAMOND and FOUR CORNERS, not FIREBALL BLITZ; a 0.3.24 player in the match: REGULATION");
        }
        {   // BOUNCES (0.3.22; pull request #26's ideas, as the host's options): a ball served at 10 m/s, 30 degrees into the
            // +z side wall, no spin; its speed and spin after that bounce
            auto bank = [&](bool lively, bool grip, int version, float& speed, float& spin, float& outDeg) {
                PlayerInput in[2]; Game g = makeGame(tris, in);
                g.tun.wallsLively = lively; g.tun.wallGrip = grip; g.tun.matchVersion = version;
                const float a = deg2rad(30.f);
                g.serve(0, g.tun.start[0] + Vec3{3.f, 1.3f, 0}, Vec3{std::cos(a), 0, std::sin(a)}, 10.f, {}, false);
                speed = spin = outDeg = -1.f;
                for (int i = 0; i < 72 * 2; ++i) {
                    stepCopy(g, in);
                    const Ball& b = g.pl[0].ball;
                    if (hasEvent(g.events, EventType::Bounce, 0)) {
                        speed = b.speedLimit; spin = length(b.spin);
                        outDeg = rad2deg(std::atan2(-b.vel.z, b.vel.x));
                        break;
                    }
                }
            };
            float s0, w0, d0, s1, w1, d1, s2, w2, d2, s3, w3, d3;
            bank(false, false, Tunables::kVerAll, s0, w0, d0);
            bank(true, false, Tunables::kVerAll, s1, w1, d1);
            bank(false, true, Tunables::kVerAll, s2, w2, d2);
            bank(true, true, 3021, s3, w3, d3);
            std::printf("       (a 30 degree bank at 10 m/s: STANDARD %.2f m/s out at %.1f deg; LIVELY %.2f at %.1f; GRIP %.2f at %.1f, "
                        "spinning %.1f rad/s)\n", s0, d0, s1, d1, s2, d2, w2);
            CHECK(std::fabs(s0 - 9.f) < 0.02f && std::fabs(d0 - 30.f) < 0.5f && w0 < 0.01f,
                  "BOUNCES STANDARD: a side wall mirrors the ball and keeps 90% of its speed, as before");
            // (LIVELY: the 5 m/s into the wall cut to 97%, the 8.66 along it kept: sqrt(8.66^2 + 4.85^2) = 9.93)
            CHECK(std::fabs(s1 - 9.926f) < 0.02f && d1 > 29.f && d1 < 30.f,
                  "WALLS: LIVELY: only the speed into the side wall is cut (97%): 9.93 m/s of 10 kept");
            // (GRIP: the normal impulse 1.9 x 5 = 9.5; the grip needed (2/7 of 8.66, 2.47) is more than the friction allows
            // (0.10 x 9.5 = 0.95): 8.66 - 0.95 along, 4.5 out: 8.93 m/s; spin 0.95 x 5 / (2 x 0.1) = 23.8 rad/s)
            CHECK(std::fabs(s2 - 8.93f) < 0.03f && std::fabs(w2 - 23.75f) < 0.6f && d2 > 30.f,
                  "WALL GRIP: the wall grips the ball as a solid sphere: 8.93 m/s kept, spinning 23.8 rad/s, a little steeper out");
            {   // CLASSIC BOUNCES (0.3.27): the reference game's bounce and curve
                // (a 30 degree bank at 10 m/s, no gutter: the speed into the wall 5 -> 4.5, along it 8.66 kept: 9.76 m/s, out at 27.5)
                auto classic = [&](bool on, int version, const Vec3& spin, float& speed, float& outDeg, float& spinAfter, float& spinBefore,
                                   bool level = false) {
                    PlayerInput in[2]; Game g = makeGame(tris, in);
                    g.tun.wallsClassic = on; g.tun.matchVersion = version; g.tun.gutter = 0;
                    if (level) g.tun.returnsHoming = false;   // (the CLASSIC level's: classicPlayNow)
                    g.tun.wallsLively = false;   // (against LESSER's walls, the standard to 0.3.29: HARDER's CLASSIC sets LIVELY off)
                    const float a = deg2rad(30.f);
                    g.serve(0, g.tun.start[0] + Vec3{3.f, 1.3f, 0}, Vec3{std::cos(a), 0, std::sin(a)}, 10.f, spin, false);
                    speed = outDeg = spinAfter = spinBefore = -1.f;
                    for (int i = 0; i < 72 * 2; ++i) {
                        spinBefore = length(g.pl[0].ball.spin);
                        stepCopy(g, in);
                        const Ball& b = g.pl[0].ball;
                        if (hasEvent(g.events, EventType::Bounce, 0)) {
                            speed = length(b.vel); outDeg = rad2deg(std::atan2(-b.vel.z, b.vel.x)); spinAfter = length(b.spin);
                            break;
                        }
                    }
                };
                float c0, d0, w0, wb0, c1, d1, w1, wb1, c2, d2, w2, wb2, c3, d3, w3, wb3;
                classic(true, Tunables::kVerAll, {}, c0, d0, w0, wb0);
                classic(true, Tunables::kVerAll, {0, 10.f, 0}, c1, d1, w1, wb1);
                classic(false, Tunables::kVerAll, {0, 10.f, 0}, c2, d2, w2, wb2);
                classic(true, 3026, {}, c3, d3, w3, wb3);
                std::printf("       (CLASSIC, a 30 degree bank at 10 m/s: %.2f m/s out at %.1f deg; with 10 rad/s of spin %.2f at %.1f, "
                            "spin %.1f -> %.1f (STANDARD %.1f -> %.1f); with a 0.3.26 player %.2f)\n", c0, d0, c1, d1, wb1, w1, wb2, w2, c3);
                CHECK(std::fabs(c0 - 9.760f) < 0.02f && std::fabs(d0 - 27.46f) < 0.5f,
                      "CLASSIC: only the speed into the wall is cut (90%), the speed along it kept: 9.76 m/s of 10, out at 27.5 degrees");
                CHECK(c1 > 9.f && c1 < 10.f && std::fabs(d1 - d0) > 1.f && std::fabs(w1 - 10.f) < 0.01f && std::fabs(wb1 - 10.f) < 0.01f &&
                          wb2 < 9.9f && w2 < wb2,
                      "CLASSIC: spin turns the bounce; the spin never fades, in flight or at the wall (STANDARD: it does)");
                CHECK(std::fabs(c3 - 9.f) < 0.02f, "CLASSIC FAIR MATCHES: a 0.3.26 player in the match: STANDARD");
                {   // the CLASSIC level (0.3.33): the spin's push changes the speed too (the owner's recording, 2026-12-22:
                    // 5.96 m/s into the floor, 8.01 out); the along-wall 8.66 pushed 1 m/s (0.1 x 10 rad/s) one way or the other
                    float e0, f0, x0, y0, e1, f1, x1, y1, e2, f2, x2, y2;
                    classic(true, Tunables::kVerAll, {0, 10.f, 0}, e0, f0, x0, y0, true);
                    classic(true, Tunables::kVerAll, {0, -10.f, 0}, e1, f1, x1, y1, true);
                    classic(true, 3032, {0, 10.f, 0}, e2, f2, x2, y2, true);
                    std::printf("       (the CLASSIC level, 10 rad/s either way: %.2f and %.2f m/s out; with a 0.3.32 game %.2f)\n", e0, e1, e2);
                    const float lo = std::sqrt(7.66f * 7.66f + 4.5f * 4.5f), hi = std::sqrt(9.66f * 9.66f + 4.5f * 4.5f);
                    CHECK(std::fabs(std::min(e0, e1) - lo) < 0.15f && std::fabs(std::max(e0, e1) - hi) < 0.15f && std::fabs(e2 - c1) < 0.05f,   // (the curve in flight first)
                          "CLASSIC level: a bounce's spin push changes its speed (about 8.9 or 10.6 m/s, not 9.8); with a 0.3.32 game: as before");
                }
                // CURVE ASSIST: a curving throw at the other player, sideways spin enough to miss them; with it, nearer
                auto curve = [&](bool on, bool advanced, float& nearest) {
                    PlayerInput in[2]; Game g = makeGame(tris, in, advanced);
                    g.tun.curveAssist = on; g.tun.matchVersion = Tunables::kVerAll; g.tun.gutter = 0;
                    const Vec3 from = g.tun.start[0] + Vec3{0.6f, 1.4f, 0}, target = g.chestPoint(1);
                    g.serve(0, from, normalize(target - from), 12.f, {0, 20.f, 0});
                    nearest = 1e9f;
                    for (int i = 0; i < 72 * 2 && g.pl[0].ball.state == BallState::Flying; ++i) {
                        nearest = std::min(nearest, length(g.pl[0].ball.pos - g.chestPoint(1)));
                        stepCopy(g, in);
                    }
                };
                float off, onB, onA;
                curve(false, false, off); curve(true, false, onB); curve(true, true, onA);
                std::printf("       (a curving throw, 20 rad/s sideways at 12 m/s: nearest the chest %.2f m; CURVE ASSIST Basic %.2f, Advanced %.2f)\n",
                            off, onB, onA);
                Tunables ct; rules0330(ct); ct.curveAssist = true;
                Tunables ct26 = ct; ct26.matchVersion = 3026;
                Tunables cl; cl.wallsClassic = true; cl.wallGrip = true; cl.wallsLively = true;
                CHECK(onB < off - 0.2f && onA <= off + 1e-3f && onB <= onA + 1e-3f,
                      "CURVE ASSIST: a curve at the other player bends more their way (Basic's 30 degrees and 35% more than Advanced's 5 and 10%)");
                CHECK(ct.curveAssistNow() && !ct26.curveAssistNow() && ct.statsMode() == 2 && cl.wallsClassicNow() && !cl.wallGripNow() &&
                          !cl.wallsLivelyNow() && cl.statsMode() == 2 && !Tunables().wallsClassicNow() && Tunables().curveAssistNow(),
                      "CLASSIC and CURVE ASSIST: CLASSIC off by default, CURVE ASSIST on (STANDARD from 0.3.31); CURVE ASSIST alone on 0.3.30's "
                      "rules custom in the stats; CLASSIC plays without LIVELY or WALL GRIP; a 0.3.26 player: neither");
                // THE CLASSIC THROW's curve help (0.3.33): the owner's own throws in the reference (from, velocity, spin as
                // her hand gave it, at most 30), and what it made of each: its axis turned about the throw, its new rate
                {
                    static const float T[][11] = {
                        {-6.74f,1.64f,0.22f, 5.69f,-1.35f,-1.15f, -6.6f,-6.6f,-28.5f, 0,30.0f},
                        {-6.70f,1.76f,0.20f, 5.74f,-2.67f,-0.95f, -9.6f,-5.5f,-27.9f, 45,30.0f},
                        {-6.68f,1.75f,0.35f, 4.77f,2.85f,-2.07f, -14.9f,5.8f,-25.4f, 0,19.5f},
                        {-6.49f,1.58f,0.13f, 4.43f,1.32f,-6.89f, -21.3f,15.9f,-13.9f, 45,30.0f},
                        {-6.43f,1.50f,0.27f, 6.07f,1.50f,-2.98f, -11.5f,22.3f,-16.4f, 45,30.0f},
                        {-6.61f,1.85f,0.23f, 8.50f,-2.59f,-2.16f, -7.1f,-7.7f,-28.1f, 45,30.0f},
                        {-6.71f,1.85f,-0.10f, 7.39f,-2.18f,1.27f, 5.4f,9.3f,-23.2f, 0,28.9f},
                        {-6.56f,1.60f,0.36f, 5.60f,2.23f,-1.17f, -11.0f,19.4f,-20.1f, 0,19.5f},
                        {-6.45f,1.60f,0.30f, 7.57f,1.23f,-4.00f, -12.6f,17.4f,-21.0f, 0,30.0f},
                        {-6.54f,1.83f,0.21f, 9.03f,-2.71f,-1.76f, -6.7f,-9.8f,-27.5f, 45,30.0f},
                        {-6.47f,1.56f,0.29f, 7.68f,-1.80f,-4.10f, -8.8f,14.2f,-24.9f, 45,30.0f},
                        {-6.51f,1.28f,-0.12f, 5.45f,4.67f,2.54f, 0.8f,-10.4f,11.1f, 0,6.4f},
                        {-6.47f,1.73f,0.26f, 8.10f,-1.27f,-5.61f, -12.3f,13.2f,-24.0f, 0,12.7f},
                        {-6.42f,1.49f,0.27f, 13.65f,-0.24f,-8.65f, -4.4f,25.0f,-16.0f, 30,30.0f},
                        {-6.47f,1.23f,-0.00f, 3.63f,3.07f,1.88f, 0.4f,-4.2f,5.2f, 0,12.2f},
                        {-6.50f,1.83f,0.17f, 7.74f,-3.17f,-1.43f, -9.2f,-9.1f,-27.1f, 0,30.0f},
                        {-6.61f,1.72f,0.17f, 7.08f,-1.08f,-3.64f, -13.6f,2.0f,-26.7f, 15,19.5f},
                        {-6.48f,1.30f,-0.15f, 5.04f,6.23f,-5.31f, 25.7f,-9.1f,-12.6f, 15,19.5f},
                        {-6.47f,1.26f,-0.08f, 5.15f,3.55f,-4.20f, 26.0f,-12.9f,-7.7f, 0,12.7f},
                        {-6.61f,1.79f,0.11f, 7.00f,-4.49f,-1.18f, -6.8f,-4.8f,-19.4f, 30,28.6f},
                        {-6.56f,1.70f,0.13f, 6.23f,-0.75f,-4.01f, -16.3f,-4.7f,-24.7f, 0,30.0f},
                        {-6.60f,1.77f,0.17f, 6.53f,0.05f,-2.76f, -11.3f,-8.0f,-26.6f, 0,19.5f},
                        {-6.67f,1.80f,0.28f, 7.74f,-1.24f,0.25f, 1.2f,-12.3f,-27.3f, 45,30.0f},
                        {-6.67f,1.89f,-0.18f, 6.95f,-1.61f,6.83f, 15.3f,6.1f,-14.3f, 0,21.8f},
                        {-6.58f,1.63f,0.28f, 5.93f,-0.26f,-5.10f, -16.3f,12.3f,-22.0f, 15,19.5f},
                        {-6.57f,1.81f,0.16f, 5.94f,2.93f,-5.14f, -20.3f,5.9f,-21.3f, 0,30.0f},
                        {-6.61f,1.88f,0.11f, 7.85f,-3.18f,-3.00f, -10.6f,-8.4f,-26.8f, 0,30.0f},
                        {-6.41f,1.60f,0.05f, 6.68f,-2.79f,-7.76f, -20.2f,8.3f,-20.6f, 45,30.0f},
                        {-6.43f,1.69f,0.04f, 7.35f,-1.93f,-6.03f, -15.2f,7.4f,-24.8f, 0,12.7f},
                        {-6.47f,1.51f,0.24f, 9.92f,-0.56f,-9.62f, -13.1f,20.8f,-17.1f, 0,30.0f},
                        {-6.61f,1.94f,0.10f, 9.40f,-0.47f,-2.45f, -6.4f,-14.0f,-25.7f, 30,30.0f},
                        {-6.53f,1.85f,0.14f, 8.05f,-1.49f,-1.36f, -4.9f,-7.1f,-28.8f, 30,19.5f},
                        {-6.56f,1.73f,0.30f, 6.45f,1.75f,-2.86f, -12.0f,8.9f,-26.0f, 30,30.0f},
                        {-6.69f,1.40f,0.25f, 6.39f,-3.79f,-1.47f, -4.1f,-1.6f,-9.5f, 0,10.5f},
                        {-6.73f,1.43f,0.28f, 6.77f,-0.35f,-0.81f, -2.4f,-3.2f,-22.3f, 15,26.3f},
                        {-6.76f,1.43f,0.23f, 6.83f,-1.59f,-0.68f, -2.9f,-4.6f,-19.7f, 0,13.3f},
                        {-6.81f,1.29f,0.10f, 5.83f,-3.11f,-0.82f, -5.9f,-5.5f,-21.5f, 45,22.9f},
                        {-6.82f,1.30f,0.20f, 6.35f,-1.94f,-1.00f, -4.3f,-4.5f,-28.5f, 30,29.6f},
                        {-6.79f,1.29f,0.19f, 7.02f,-4.19f,-1.68f, -6.3f,-1.0f,-19.4f, 45,20.4f},
                        {-6.85f,1.33f,0.17f, 7.99f,-3.06f,-1.23f, -5.6f,-5.0f,-29.1f, 15,30.0f},
                        {-6.88f,1.29f,0.26f, 7.76f,-3.78f,-0.92f, -9.4f,-6.3f,-25.1f, 45,27.5f},
                        {-6.89f,1.17f,0.38f, 8.70f,-2.94f,-1.53f, -3.6f,8.7f,-26.1f, 0,29.4f},
                        {-6.75f,1.31f,0.17f, 7.18f,-4.23f,-2.96f, -9.7f,-2.5f,-17.3f, 45,20.0f},
                        {-6.77f,1.34f,0.17f, 9.15f,-3.64f,-0.66f, -5.3f,-7.6f,-26.7f, 0,29.6f},
                        {-6.82f,1.38f,0.20f, 9.96f,-3.16f,-0.83f, -3.9f,0.7f,-27.7f, 30,29.0f},
                        {-6.71f,1.10f,0.12f, 7.48f,-0.83f,-6.56f, -15.4f,16.4f,-18.2f, 15,28.9f},
                        {-6.79f,1.32f,0.16f, 9.48f,-4.48f,-0.98f, -7.8f,-10.1f,-25.9f, 30,28.9f},
                        {-6.76f,1.26f,0.18f, 9.24f,-3.53f,-1.55f, -7.4f,-3.5f,-24.6f, 15,28.0f},
                        {-6.73f,1.41f,0.22f, 9.80f,-4.30f,-0.53f, -5.3f,-4.2f,-20.4f, 0,29.5f},
                    };
                    PlayerInput in[2]; Game g = makeGame(tris, in, false);
                    g.tun.setEffort(Tunables::EFFORT_CLASSIC); g.tun.matchVersion = Tunables::kVerAll;
                    in[1].head.p = {6.5f, 1.70f, 0}; g.pl[1].in.head.p = in[1].head.p;
                    int n = 0, both = 0, one = 0; float slowest = 0;
                    bool capped = true;
                    for (const float* r : T) {
                        const Vec3 v{r[3], r[4], r[5]}, w{r[6], r[7], r[8]}, d = normalize(v);
                        const auto t0 = std::chrono::steady_clock::now();
                        const Vec3 got = g.classicCurveSpin(0, {r[0], r[1], r[2]}, d, length(v), w);
                        slowest = std::max(slowest, std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count());
                        const Vec3 want = Quat::axisAngle(d, -deg2rad(r[9])).rotate(normalize(w));
                        const bool turn = dot(normalize(got), want) > std::cos(deg2rad(4.f)), rate = std::fabs(length(got) - r[10]) < 0.5f;
                        ++n; both += turn && rate; one += turn || rate;
                        capped = capped && length(got) <= g.tun.maxSpin + 1e-3f;
                    }
                    std::printf("       (CLASSIC's curve help on her %d throws: %d as there in turn and rate, %d in one of them; %.2f ms at most)\n",
                                n, both, one, slowest);
                    CHECK(n == 49 && both >= 24 && one >= 38 && capped, "CLASSIC's curve help: most of the owner's throws in the reference get the spin they got there");
                    {   // (AIM OFF WALLS: SHARP, 0.3.33: the same throws, for the owner's choice between the two)
                        g.tun.aimSharp = true;
                        int b2 = 0, o2 = 0, m2 = 0;
                        for (const float* r : T) {
                            const Vec3 v{r[3], r[4], r[5]}, w{r[6], r[7], r[8]}, d = normalize(v);
                            const Vec3 got = g.classicCurveSpin(0, {r[0], r[1], r[2]}, d, length(v), w);
                            const Vec3 want = Quat::axisAngle(d, -deg2rad(r[9])).rotate(normalize(w));
                            const bool turn = dot(normalize(got), want) > std::cos(deg2rad(4.f)), rate = std::fabs(length(got) - r[10]) < 0.5f;
                            b2 += turn && rate; o2 += turn || rate; ++m2;
                        }
                        std::printf("       (SHARP on the same %d: %d as there in turn and rate, %d in one of them)\n", m2, b2, o2);
                        Tunables lv; lv.setEffort(Tunables::EFFORT_CLASSIC); lv.aimSharp = true;
                        Tunables old = lv; old.matchVersion = 3032;
                        CHECK(b2 >= 24 && lv.effortLevel() == Tunables::EFFORT_CLASSIC && lv.aimSharpNow() && !old.aimSharpNow() && !Tunables().aimSharp,
                              "AIM OFF WALLS: SHARP: no further from the owner's throws; still the CLASSIC level; off by default and with a 0.3.32 player");
                        g.tun.aimSharp = false;
                    }
                    // a ball that struck comes back to its pad still
                    g.pl[0].ball.state = BallState::Dead; g.pl[0].ball.spin = {0, 30.f, 0}; g.pl[0].ball.timer = 0.05f;
                    for (int i = 0; i < 20; ++i) stepCopy(g, in);
                    CHECK(g.pl[0].ball.state == BallState::Idle && length(g.pl[0].ball.spin) == 0.f, "a ball back on its pad after a strike doesn't spin");
                }
                // AIM OFF WALLS (0.3.27): a bank off the side wall aimed a little wide of the other player, and a throw a little
                // wide of them straight; AIM ASSIST (Basic, MEDIUM: 3 degrees) as today, and with AIM OFF WALLS
                auto aimed = [&](bool on, int version, bool bank, float errDeg, float& nearest, Vec3& vel0, double* ms) {
                    PlayerInput in[2]; Game g = makeGame(tris, in);
                    g.tun.aimOffWalls = on; g.tun.matchVersion = version; g.tun.gutter = 0;
                    g.tun.wallsLively = false;   // (LESSER's walls, the standard to 0.3.29, as it was measured)
                    const Vec3 from = g.tun.start[0] + Vec3{0.6f, 1.4f, 0};
                    Vec3 target = g.chestPoint(1);
                    if (bank) target.z = 2.f * (2.5f - g.ballRadius(0)) - target.z;   // (its image across the wall at z = +2.5)
                    const Vec3 d = Quat::axisAngle(Vec3{0, 1, 0}, deg2rad(errDeg)).rotate(normalize(target - from));
                    const auto t0 = std::chrono::steady_clock::now();
                    g.serve(0, from, d, 10.f, {});
                    if (ms) *ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                    vel0 = g.pl[0].ball.vel;
                    nearest = 1e9f;
                    for (int i = 0; i < 72 * 3 && g.pl[0].ball.state == BallState::Flying; ++i) {
                        nearest = std::min(nearest, length(g.pl[0].ball.pos - g.chestPoint(1)));
                        stepCopy(g, in);
                    }
                };
                float bOff, bOn, b26, sOff, sOn;
                Vec3 vbOff, vbOn, vb26, vsOff, vsOn;
                double msOn = 0;
                aimed(false, Tunables::kVerAll, true, 2.5f, bOff, vbOff, nullptr);
                aimed(true, Tunables::kVerAll, true, 2.5f, bOn, vbOn, &msOn);
                for (int i = 0; i < 4; ++i) {   // (the quickest of five: the time it takes, not the first run's warm-up)
                    double m; float n; Vec3 v;
                    aimed(true, Tunables::kVerAll, true, 2.5f, n, v, &m);
                    msOn = std::min(msOn, m);
                }
                aimed(true, 3026, true, 2.5f, b26, vb26, nullptr);
                aimed(false, Tunables::kVerAll, false, 2.f, sOff, vsOff, nullptr);
                aimed(true, Tunables::kVerAll, false, 2.f, sOn, vsOn, nullptr);
                std::printf("       (a bank off the side wall 2.5 degrees wide at 10 m/s: nearest the chest %.2f m; AIM OFF WALLS %.2f, "
                            "%.1f ms to choose on this computer; a straight throw 2 degrees wide: %.2f, %.2f)\n", bOff, bOn, msOn, sOff, sOn);
                CHECK(bOn < bOff - 0.2f && bOn < 0.3f,
                      "AIM OFF WALLS: a bank aimed a little wide is helped to land (AIM ASSIST alone pulls it toward the straight line)");
                CHECK(length(vsOn - vsOff) < 1e-4f && length(vb26 - vbOff) < 1e-4f,
                      "AIM OFF WALLS: a straight throw turned as before; with a 0.3.26 player in the match, today's AIM ASSIST");
                Tunables aw; aw.aimOffWalls = true;
                Tunables aw26 = aw; aw26.matchVersion = 3026;
                CHECK(aw.aimOffWallsNow() && !aw26.aimOffWallsNow() && aw.statsMode() == 2 && !Tunables().aimOffWallsNow(),
                      "AIM OFF WALLS: off by default, custom in the stats; a 0.3.26 player: off");
            }
            {   // THE GUTTER (0.3.27): its facets, and a low ball into the foot of a side wall
                bool shape = true;
                for (int kind : {ARENA_CLASSIC, ARENA_DIAMOND}) {
                    const std::vector<GutterStrip> st = gutterStrips(kind, 0.25f);
                    size_t mains = 0;
                    for (size_t i = 0; i < st.size(); ++i) {
                        shape = shape && std::fabs(length(st[i].n) - 1.f) < 1e-4f && std::fabs(dot(st[i].n, st[i].b - st[i].a)) < 1e-4f;
                        if (i % 7 != 6) shape = shape && length(st[i].b - st[i + 1].a) < 1e-4f;   // (each facet meets the next)
                        if (!(st[i].tags & TAG_FOUL)) ++mains;
                    }
                    shape = shape && mains == (kind == ARENA_CLASSIC ? 28u : 28u) && st.size() == (kind == ARENA_CLASSIC ? 84u : 28u);
                }
                // (FOUR CORNERS: the floor and ceiling of each wall's side-wall strips, not the back walls: two players,
                // the strips not at x beyond 7.1 (6 of 8 a wall); four, nor at z beyond it either (4 of 8))
                const std::vector<GutterStrip> c2 = gutterStrips(ARENA_CORNERS, 0.12f), c4 = gutterStrips(ARENA_FOURCORNERS, 0.12f);
                bool along = true;
                for (const GutterStrip& s : c4) {
                    const Vec3 m = (s.a + s.b) * 0.5f + s.dir * (0.5f * (s.x0 + s.x1));
                    along = along && std::fabs(m.x) < exparena::kBackX && std::fabs(m.z) < exparena::kBackX && std::fabs(s.dir.y) < 1e-5f;
                }
                shape = shape && c2.size() == 4u * 6u * 2u * 7u && c4.size() == 4u * 4u * 2u * 7u && along;
                const std::vector<GutterStrip> sq = gutterStrips(ARENA_CLASSIC, 0.25f);
                // (the first cove: the floor to the wall at z = -2.5, its ends on the two)
                shape = shape && std::fabs(sq[0].a.y) < 1e-4f && std::fabs(sq[6].b.z + 2.5f) < 1e-4f && sq[3].n.y > 0.69f && sq[3].n.z > 0.69f;
                CHECK(shape && gutterStrips(ARENA_OCTAGON, 0.25f).empty() && gutterStrips(ARENA_CLASSIC, 0.f).empty(),
                      "THE GUTTER: 7 facets a cove, each meeting the next, its ends on the floor (or ceiling) and the wall; the SQUARE's foul zones their own");
                // a ball 15 cm over the floor, 60 degrees into the side wall at 10 m/s
                auto low = [&](int level, int version, float& upDeg, float& speed) {
                    PlayerInput in[2]; Game g = makeGame(tris, in);
                    g.tun.gutter = level; g.tun.matchVersion = version;
                    g.useArena(ARENA_CLASSIC, tris);
                    const float a = deg2rad(60.f);
                    g.serve(0, Vec3{-2.f, 0.15f, 0}, Vec3{std::cos(a), 0, std::sin(a)}, 10.f, {}, false);
                    upDeg = speed = -1.f;
                    for (int i = 0; i < 72 * 2; ++i) {
                        stepCopy(g, in);
                        const Ball& b = g.pl[0].ball;
                        if (hasEvent(g.events, EventType::Bounce, 0)) {
                            upDeg = rad2deg(std::asin(clampf(b.vel.y / std::max(1e-3f, length(b.vel)), -1.f, 1.f)));
                            speed = length(b.vel);
                            break;
                        }
                    }
                    return g.arenaGutter;
                };
                float u0, s0g, u1, s1g, u2, s2g, u3, s3g, uOld, sOld;
                const int made0 = low(0, Tunables::kVerAll, u0, s0g), made1 = low(1, Tunables::kVerAll, u1, s1g), made2 = low(2, Tunables::kVerAll, u2, s2g);
                const int made3 = low(3, Tunables::kVerAll, u3, s3g), madeOld = low(2, 3026, uOld, sOld);
                std::printf("       (a ball 15 cm up, 60 degrees into the side wall: no gutter, out at %.1f degrees up; 12 CM %.1f; 25 CM %.1f; 40 CM %.1f; "
                            "with a 0.3.26 player %.1f)\n", u0, u1, u2, u3, uOld);
                CHECK(made0 == 0 && made1 == 1 && made2 == 2 && made3 == 3 && madeOld == 0 && std::fabs(u0) < 1.f && u2 > 10.f && u3 > 10.f &&
                          std::fabs(uOld) < 1.f && s2g > 5.f,
                      "THE GUTTER: a low ball into the foot of the wall is kicked up off it (none: straight back); a 0.3.26 player: none");
                Tunables t; t.gutter = 2;
                Tunables t26 = t; t26.matchVersion = 3026;
                Tunables cr = t; cr.experimental = true; cr.expRoom = ROOM_CORNERS;
                Tunables dm = t; dm.experimental = true; dm.expRoom = ROOM_DIAMOND;
                Tunables bz = t; bz.experimental = true; bz.expRoom = ROOM_BLITZ;
                Tunables off; off.gutter = 0;
                Tunables std26; std26.matchVersion = 3026;
                // (a 0.3.26 player: custom from 0.3.31, as neither STANDARD, whose CURVE ASSIST and gutter it lacks, nor LESSER
                // plays; the code review, 2026-12-13. To 0.3.30 the match counted as standard)
                CHECK(t.gutterNow() == 2 && t26.gutterNow() == 0 && cr.gutterNow() == 2 && dm.gutterNow() == 2 && bz.gutterNow() == 0 &&
                          t.statsMode() == 2 && off.statsMode() == 2 && Tunables().gutterNow() == 1 && Tunables().statsMode() == 0 &&
                          std26.statsMode() == Tunables::MODE_CUSTOM,
                      "THE GUTTER: 12 CM the standard, on by default (another size or none: custom); the SQUARE, DIAMOND and FOUR CORNERS; "
                      "a 0.3.26 player: none (the STANDARD's match then custom)");
            }
            CHECK(std::fabs(s3 - 9.f) < 0.02f && w3 < 0.01f, "BOUNCES FAIR MATCHES: a player on 0.3.21 in the match: STANDARD, for both");
            // BANK ASSIST: a bank set to cross the other player's plane half a metre wide of their chest
            auto banked = [&](int level, int version, float& closest, float& turnDeg) {
                PlayerInput in[2]; Game g = makeGame(tris, in);
                g.tun.aimAssist = 0;   // (AIM ASSIST off: the throw goes where it's sent)
                g.tun.bankAssist = level; g.tun.matchVersion = version;
                g.tun.wallsLively = false;   // (LESSER's walls, the standard to 0.3.29: OFF the same as a 0.3.21 game's)
                const Vec3 from = g.tun.start[0] + Vec3{0.6f, 1.3f, 0}, chest = g.chestPoint(1);
                const float wall = 2.5f - g.ballRadius(0);
                const Vec3 mirror{chest.x, chest.y, 2.f * wall - (chest.z + 0.5f)};   // (the far end, seen in the wall)
                g.serve(0, from, normalize(mirror - from), 10.f, {}, true);
                closest = 1e9f; turnDeg = 0.f;
                bool bounced = false;
                for (int i = 0; i < 72 * 3; ++i) {
                    stepCopy(g, in);
                    const Ball& b = g.pl[0].ball;
                    if (!bounced && hasEvent(g.events, EventType::Bounce, 0)) { bounced = true; turnDeg = rad2deg(length(b.bankTurn)); }
                    if (b.state != BallState::Flying) break;
                    if (bounced) closest = std::min(closest, length(b.pos - chest));
                }
            };
            float c0, t0, c3, t3, cOld, tOld;
            banked(0, Tunables::kVerAll, c0, t0);
            banked(3, Tunables::kVerAll, c3, t3);
            banked(3, 3021, cOld, tOld);
            std::printf("       (a bank 0.5 m wide of the chest: OFF passes %.2f m from it; HIGH turns it %.2f deg and passes %.2f m)\n", c0, t3, c3);
            CHECK(t0 == 0.f && t3 > 0.5f && t3 <= 2.4f + 1e-3f && c3 < c0 - 0.1f,
                  "BANK ASSIST HIGH: the leg after the bounce is turned toward the other player (at most 2.4 degrees) and passes nearer");
            CHECK(tOld == 0.f && std::fabs(cOld - c0) < 1e-3f, "BANK ASSIST FAIR MATCHES: a player on 0.3.21 in the match: none");
            Tunables f; rules0330(f);
            f.wallGrip = true;
            const int gripMode = f.statsMode();
            f.wallGrip = false; f.bankAssist = 1;
            const int bankMode = f.statsMode();
            f.experimental = true; f.expRoom = ROOM_CORNERS; f.wallsLively = true; f.wallGrip = true;
            const bool corners = !f.bouncesStandard();   // (BOUNCES IN FOUR CORNERS, 0.3.26)
            Tunables fOld = f; fOld.matchVersion = 3025;
            Tunables fBlitz = f; fBlitz.expRoom = ROOM_BLITZ;
            CHECK(gripMode == 2 && bankMode == 2 && corners && fOld.bouncesStandard() && fBlitz.bouncesStandard() &&
                      Tunables().statsMode() == 0,
                  "BOUNCES: any of them alone makes 0.3.30's rules custom; FOUR CORNERS has them (0.3.26: STANDARD with an older player), "
                  "FIREBALL BLITZ not");
            // (what BANK ASSIST costs a bot reading your banks: its reads and tryouts fly the turn too; the PC's time a step)
            double avg[2] = {0, 0}, worst[2] = {0, 0};
            for (int k = 0; k < 2; ++k) {
                Game g; g.setArena(tris); g.tun.meetTime = 0; g.tun.basicMatchTime = 0; g.tun.botLevel = kBotLevels - 1;
                g.tun.bankAssist = k ? 3 : 0; g.tun.aimAssist = 0; g.tun.wallGrip = k == 1;
                g.reset(true);
                PlayerInput in[2] = {standing(g, 0), {}};
                for (int i = 0; i < 72 * 4 && g.match != MatchState::InProgress; ++i) stepCopy(g, in);
                int steps = 0;
                double total = 0;
                for (int n = 0; n < 16; ++n) {
                    const Vec3 from = g.tun.start[0] + Vec3{0.6f, 1.3f, 0}, chest = g.chestPoint(1);
                    const float side = n % 2 ? -1.f : 1.f, wall = 2.5f - g.ballRadius(0);
                    const Vec3 mirror{chest.x, chest.y, side * (2.f * wall - 0.5f) - chest.z};
                    g.serve(0, from, normalize(mirror - from), 11.f, {}, true);
                    for (int i = 0; i < 72 * 3 && g.pl[0].ball.state == BallState::Flying; ++i) {
                        in[0] = standing(g, 0);
                        const auto t0 = std::chrono::steady_clock::now();
                        stepCopy(g, in);
                        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                        total += ms; ++steps; worst[k] = std::max(worst[k], ms);
                    }
                    for (int i = 0; i < 72 * 2; ++i) { in[0] = standing(g, 0); stepCopy(g, in); }
                }
                avg[k] = steps ? total / steps : 0;
            }
            std::printf("       (UNBEATABLE reading 16 banks, a step on this PC: STANDARD %.3f ms (at most %.2f); WALL GRIP and BANK ASSIST HIGH "
                        "%.3f ms (at most %.2f))\n", avg[0], worst[0], avg[1], worst[1]);
        }
        {   // ROUNDS: BEST OF 5 is three rounds won (5 s rounds here: the one ahead at time takes each)
            PlayerInput in[2];
            Game g; g.setArena(tris); g.tun.advanced = true; g.tun.meetTime = 0; g.tun.advancedRoundTime = 5.f;
            g.tun.advancedRoundsToWin = 3;
            g.reset(false);
            in[0] = standing(g, 0); in[1] = standing(g, 1);
            run(g, in, 3.6f);
            const bool custom = g.tun.statsMode() == 2;
            int rounds = 0;
            for (int r = 0; r < 6 && g.match != MatchState::MatchSummary; ++r) {
                if (g.match == MatchState::InProgress) { g.pl[0].score = 3; ++rounds; }
                run(g, in, 6.f);
                if (g.match != MatchState::MatchSummary) run(g, in, g.tun.roundSummaryTime + g.tun.countdown + 0.5f);
            }
            Tunables old; old.advanced = true; old.advancedRoundsToWin = 3; old.matchVersion = 3020;
            Tunables d; d.experimental = true; d.expRoom = ROOM_DIAMOND; d.advanced = true; d.advancedRoundsToWin = 9;
            const bool diamondRounds = d.roundsToWinNow() == 5 && d.aimAssistNow() == 1 && !d.knuckleGuards() && d.statsMode() == 2;
            std::printf("       (BEST OF 5: the match ended after %d rounds, %d won)\n", rounds, g.pl[0].roundWins);
            CHECK(custom && g.match == MatchState::MatchSummary && g.pl[0].roundWins == 3 && rounds == 3 && old.roundsToWinNow() == 2,
                  "ROUNDS: BEST OF 5 ends at the third round won (a custom match); with a player on 0.3.20, BEST OF 3");
            CHECK(diamondRounds, "DIAMOND plays rounds too (its rules' LOW aim assist, no knuckle guards); at most BEST OF 9");
        }
    }
    {
        std::printf("[FOUL LINE: a host's option to move the line, 0.5 m a step]\n");
        Tunables t;
        CHECK(t.foulShift == 0 && t.foulMove() == 0.f && t.statsMode() == 0, "where the arena has it by default, and standard");
        t.foulShift = 2;
        CHECK(t.foulMove() == 1.0f && t.statsMode() == 2, "LONGER 2: 1 m toward the centre; the match counts as custom");
        t.foulShift = -9;
        CHECK(t.foulMove() == -1.0f, "at most 2 steps either way");
        t.experimental = true; t.expRoom = ROOM_CORNERS;
        CHECK(t.foulMove() == 0.f, "the four-player rooms keep their own");
        t.expRoom = ROOM_DIAMOND;
        CHECK(t.foulMove() == 0.f, "DIAMOND too (its foul zone is the platform)");
        {   // FAIR MATCHES: an option plays only when every player's game has it
            Tunables f;
            f.foulShift = 2; f.strikeSpeed = 2;
            f.matchVersion = 3020;
            CHECK(f.foulMove() == 1.0f && f.perStrike() == 1.5f, "FAIR MATCHES: every player on 0.3.20: both options play");
            f.matchVersion = 3019;
            CHECK(f.foulMove() == 0.f && f.perStrike() == 1.5f, "... a player on 0.3.19: the foul line at regulation, faster strikes still");
            f.matchVersion = 0;
            CHECK(f.foulMove() == 0.f && f.perStrike() == 0.5f && f.statsMode() == Tunables::MODE_LESSER,
                  "... a game that doesn't say its version: both at regulation, and the match counts as LESSER's (the rules as they were)");
            CHECK(f.foulShift == 2 && f.strikeSpeed == 2, "... the host's choice itself kept");
        }
        // your own ball landing on your own end's floor at x = -4.3 (just short of the arena's line at 4.75)
        auto landsAt = [&](int shift, float x, bool& fouled, bool& bounced) {
            PlayerInput in[2]; Game g = makeGame(tris, in);
            g.tun.foulShift = shift;
            Ball& b = g.pl[0].ball;
            b.state = BallState::Flying; b.instigator = 0; b.rechargePending = false; b.scored = false; b.spin = {};
            b.pos = {x + 1.2f, 1.0f, 0.5f}; b.speedLimit = 7.f; b.vel = normalize(Vec3{x, 0.f, 0.5f} - b.pos) * 7.f;
            b.progX = b.pos.x; b.progT = 0; b.timer = 0;
            std::vector<GameEvent> log;
            fouled = bounced = false;
            for (int i = 0; i < 72 && !fouled && !bounced; ++i) {
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                log.insert(log.end(), g.events.begin(), g.events.end());
                fouled = hasEvent(log, EventType::Foul, 0);
                bounced = hasEvent(log, EventType::Bounce, 0);
            }
        };
        bool f, bo;
        landsAt(0, -4.3f, f, bo);
        CHECK(!f && bo, "regulation: landing 4.3 m from the centre, short of the line, just bounces");
        landsAt(2, -4.3f, f, bo);
        CHECK(f, "LONGER 2 (the line at 3.73 m): the same throw is a foul");
        landsAt(1, -4.6f, f, bo);   // (the ball meets the floor ~0.15 m before where it is aimed)
        CHECK(f, "LONGER 1 (4.23 m): landing 4.6 m from the centre is a foul");
        landsAt(0, -5.3f, f, bo);
        CHECK(f, "regulation: landing 5.3 m from the centre is a foul");
        landsAt(-2, -5.3f, f, bo);
        CHECK(!f && bo, "SHORTER 2 (the line at 5.73 m): the same throw just bounces");
        landsAt(-2, -6.2f, f, bo);
        CHECK(f, "SHORTER 2: past the moved line it is still a foul");
        // the recharge: a throw crossing 4.3 m recharges on regulation, not on LONGER 2 until it crosses 3.73 m
        PlayerInput in[2]; Game g = makeGame(tris, in);
        g.tun.foulShift = 2;
        CHECK(std::fabs(g.foulLine() - 3.73f) < 1e-4f, "the game's line follows the option");
        g.tun.foulShift = -1;
        CHECK(std::fabs(g.foulLine() - 5.23f) < 1e-4f, "... either way");
    }
    {
        std::printf("[a short throw comes back to the spawner]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        grabBall(g, in);
        std::vector<GameEvent> log;
        swingAndRelease(g, in, {1, 0, 0}, 0.7f, log);              // just above the drop threshold: a weak throw
        CHECK(hasEvent(log, EventType::Throw), "weak release is still a throw");
        run(g, in, 0.2f, &log);
        CHECK(g.pl[0].ball.state == BallState::Idle, "slow and short of the foul line: back to the spawner");
        run(g, in, 1.5f, &log);
        CHECK(length(g.pl[0].ball.pos - g.idlePoint(0)) < 0.10f, "it settles on the spawner again");
    }
    {
        std::printf("[warm-up throws while waiting for an opponent]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        in[1].headTracked = false;   // nobody at the other end yet
        g.reset(false);
        run(g, in, 2.0f);
        CHECK(g.match == MatchState::WaitingForPlayers, "alone: still waiting for an opponent");
        grabBall(g, in);
        std::vector<GameEvent> log;
        swingAndRelease(g, in, {1, 0, 0}, 5.0f, log);
        CHECK(hasEvent(log, EventType::Throw), "a fast release throws while waiting (warm-up)");
        run(g, in, 4.0f, &log);
        CHECK(g.pl[0].score == 0 && g.pl[1].score == 0 && g.pl[1].strikesAgainst == 0, "warm-up throws score nothing");
        CHECK(g.pl[0].ball.state == BallState::Idle || g.pl[0].ball.state == BallState::Held, "the ball comes back to its spawner");
        in[1].headTracked = true;
        run(g, in, 0.2f);
        CHECK(g.match != MatchState::WaitingForPlayers, "an opponent arrives: the match starts as before");
    }
    {
        std::printf("[direct hit]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        grabBall(g, in);
        std::vector<GameEvent> log;
        swingAndRelease(g, in, normalize(g.chestPoint(1) - g.launcherPoint(0, 1)), 5.0f, log);
        CHECK(hasEvent(log, EventType::Throw), "fast release launches projectile");
        float sp = 0; for (auto& e : log) if (e.type == EventType::Throw) sp = e.value;
        CHECK(sp > 9.f && sp < 12.f, "5 m/s hand speed -> ~10.8 m/s ball (recovered 0-14 m/s mapping)");
        run(g, in, 2.5f, &log);
        CHECK(hasEvent(log, EventType::HitPlayer, 1), "projectile hits opponent");
        CHECK(g.pl[0].score == 1, "thrower scores a point");
    }
    {
        std::printf("[miss: far wall bounce, own back wall respawn]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        // (STRAIGHT, a 0.3.31 player in the match: from 0.3.32 every return homes, and a side-step no longer clears it;
        // RETURNS: HOMING's tests, the classic ball)
        g.tun.matchVersion = 3031;
        in[1].head.p.z = 2.0f;   // opponent dodged
        grabBall(g, in);
        std::vector<GameEvent> log;
        swingAndRelease(g, in, normalize(Vec3{1, 0.02f, -0.03f}), 6.0f, log);
        for (int i = 0; i < 80 && !hasEvent(log, EventType::Returned, 0); ++i) run(g, in, 0.05f, &log);
        in[0].head.p.z = 1.2f;   // owner side-steps the slow return as soon as it starts
        bool far = false;
        for (auto& e : log) if (e.type == EventType::Bounce && e.pos.x > 9.0f) far = true;
        (void)far;
        CHECK(hasEvent(log, EventType::Returned, 0), "hitting the opponent's back wall starts the return");
        run(g, in, 6.0f, &log);   // return flight + the ~2.3 s respawn sequence
        CHECK(g.pl[0].ball.state == BallState::Idle && length(g.pl[0].ball.pos - g.idlePoint(0)) < 0.1f,
              "returning ball flies past into the owner's back wall and respawns at the spawner");
        CHECK(g.pl[0].score == 0 && g.pl[1].score == 0, "a dodged return scores nothing");
        CHECK(g.pl[0].score == 0, "no score on a miss");
    }
    {
        std::printf("[shield block drains charge; throw past foul line recharges]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        grabBall(g, in, 1);
        // raise the shield arm in front of the face: plate normal (+Y grip) toward the ball
        Quat q = fromTo({0, 1, 0}, {1, 0, 0});
        Vec3 face = g.pl[0].in.head.p;
        // place the grip so the shield plate (current placement, normal = local +Y) faces the ball 0.45 m ahead
        Pose sl = g.shieldLocal(1);
        Quat gq = q * sl.q.conj();
        in[0].hand[1].grip = {gq, face + Vec3{0.45f, 0, 0} - gq.rotate(sl.p)};
        run(g, in, 0.05f);
        CHECK(g.pl[0].hands[1].shieldUp, "shield is up");
        fireOpponentBall(g, face);
        std::vector<GameEvent> log;
        run(g, in, 2.0f, &log);
        CHECK(hasEvent(log, EventType::ShieldBlock, 0), "shield deflects the incoming ball");
        CHECK(!g.pl[0].ball.charged && !g.pl[0].hands[1].shieldUp, "shield breaks on hit; ball loses its charge");
        CHECK(g.pl[1].score == 0, "blocked ball does not score");
        // now throw (still holding) past the foul line to recharge
        in[0] = standing(g, 0);
        in[0].hand[1].trigger = 1;
        in[0].hand[1].grip.p = g.pl[0].ball.pos - in[0].hand[1].grip.q.rotate(g.holdLocal(1));   // (the palm on it)
        run(g, in, 0.05f);
        log.clear();
        swingAndRelease(g, in, normalize(Vec3{1, 0.05f, 0.5f}), 5.0f, log);
        run(g, in, 0.8f, &log);
        CHECK(hasEvent(log, EventType::Recharge, 0), "throwing past your foul line recharges the ball");
    }
    {   // a player's report (11-11: "a shield held low in front didn't deflect the ball; always got hit"): the right hand
        // holding its charged ball low in front (fist at 1.0 m, 0.30 m ahead), the forearm from level to pointing well
        // down, the wrist rolled every 30 degrees; a ball at the plate's middle along the court. Offline every one
        // blocks; online a late block failed for the player who isn't hosting (tools/run_shield_test.py)
        std::printf("[a shield held low in front blocks]\n");
        int blocks = 0, hits = 0, misses = 0;
        for (int pitch = 0; pitch <= 60; pitch += 30)
        for (int roll = -90; roll <= 90; roll += 30) {
            PlayerInput in[2]; Game g = makeGame(tris, in);
            grabBall(g, in, 1);
            const Quat q = kFaceP0 * Quat::axisAngle({1, 0, 0}, deg2rad(-float(pitch))) * Quat::axisAngle({0, 0, 1}, deg2rad(float(roll)));
            in[0].hand[1].grip = {q, g.tun.start[0] + Vec3{0.30f, 1.0f, 0.08f}};
            run(g, in, 0.05f);
            const Pose s = g.shieldPose(0, 1);
            const Vec3 n = s.q.rotate({0, 1, 0});
            Vec3 aim = s.p;
            fireOpponentBall(g, aim);
            std::vector<GameEvent> log;
            run(g, in, 2.0f, &log);
            const bool blocked = hasEvent(log, EventType::ShieldBlock, 0), hit = g.pl[1].score > 0;
            blocks += blocked; hits += !blocked && hit; misses += !blocked && !hit;
            const Vec3 ax = g.pl[0].in.head.p - Vec3{0, g.tun.torsoTop, 0};
            if (!blocked)
                std::printf("  pitch %2d roll %4d: plate at %.2f m (%.2f m in front of the body's axis), face-on %.2f -> %s\n",
                            pitch, roll, s.p.y, s.p.x - ax.x, std::fabs(n.x), hit ? "HIT" : "missed");
        }
        CHECK(blocks == 21 && hits == 0 && misses == 0, "held low, the forearm level to well down, the wrist rolled every way: it blocks");
    }
    {   // BLOCKS ONLINE: player 0 as a player who isn't hosting (a 200 ms round trip): the ball reaches them with their
        // shield out to the side; their block, as they made it then, arrives during the wait
        std::printf("[BLOCKS ONLINE: a block that was in time on the player's screen counts]\n");
        for (int mode = 0; mode < 4; ++mode) {   // 0 the block arrives, 1 none, 2 the rule off, 3 a 400 ms round trip (past the cap)
            PlayerInput in[2]; Game g = makeGame(tris, in);
            grabBall(g, in, 1);
            g.tun.knuckleMode = 0;   // (the shield alone)
            g.lateBlock = mode != 2;
            const Pose sl = g.shieldLocal(1);
            const Quat gq = fromTo({0, 1, 0}, {1, 0, 0}) * sl.q.conj();   // the plate facing the ball
            const Vec3 chest = g.pl[0].in.head.p - Vec3{0, 0.45f, 0};
            in[0].hand[1].grip = {gq, chest + Vec3{0.45f, 0, 0.9f} - gq.rotate(sl.p)};   // out to the side
            run(g, in, 0.05f);
            g.seenLate[0] = mode == 3 ? 0.4f : 0.2f;
            fireOpponentBall(g, chest);
            std::vector<GameEvent> log;
            float t = 0;
            for (; t < 2.f && g.pl[1].ball.blockWaitAt < 0.f && !hasEvent(log, EventType::HitPlayer, 0); t += 1.f / 72) {
                stepCopy(g, in); log.insert(log.end(), g.events.begin(), g.events.end());
                g.seenLate[0] = mode == 3 ? 0.4f : 0.2f;   // (the host sets it each frame)
            }
            const bool waited = g.pl[1].ball.blockWaitAt >= 0.f;
            const Vec3 dir = normalize(g.pl[1].ball.blockWaitVel), at = g.pl[1].ball.pos;
            const float rtt = mode == 3 ? 0.4f : 0.2f, before = 0.45f / length(g.pl[1].ball.blockWaitVel);
            for (float u = 0; u < 0.6f; u += 1.f / 72) {
                // their shield onto the ball's path 0.45 m before it reached them, as they did then: it arrives here
                // their round trip after the ball was there
                if ((mode == 0 || mode == 3) && u >= rtt - before) in[0].hand[1].grip = {gq, at - dir * 0.45f - gq.rotate(sl.p)};
                stepCopy(g, in); log.insert(log.end(), g.events.begin(), g.events.end());
                g.seenLate[0] = mode == 3 ? 0.4f : 0.2f;
            }
            const bool blocked = hasEvent(log, EventType::ShieldBlock, 0), hit = hasEvent(log, EventType::HitPlayer, 0);
            if (mode == 0) CHECK(waited && blocked && !hit && g.pl[1].ball.vel.x > 0.f, "a block arriving within the round trip counts; the ball goes back");
            if (mode == 1) CHECK(waited && !blocked && hit, "no block: the hit counts after the wait");
            if (mode == 2) CHECK(!waited && hit, "the rule off: the hit at once, as before");
            if (mode == 3) CHECK(waited && !blocked && hit, "a round trip past lateBlockMax (0.25 s): a block that late does not count");
        }
    }
    {   // THE REACH ROUND THE FIST (two players' report, 2026-11-17: picking a ball up "too small", "hard to tell where
        // the hitbox is"): the ball on its spawner, the right fist put beside it, behind it or in front of it, the trigger
        // pulled; as before (a match with an older game: FAIR MATCHES) and now
        std::printf("[the reach round the fist]\n");
        struct Place { const char* name; Vec3 d; bool before, now; };   // the ball from the fist (m: forward, right, up)
        const Place places[] = {{"30 cm beside the fist", {0, 0.32f, 0}, false, true},
                                {"25 cm behind the fist", {-0.25f, 0, 0}, false, true},
                                {"15 cm under the fist", {0, 0, -0.15f}, true, true},
                                {"50 cm in front", {0.50f, 0, 0}, true, true},
                                {"60 cm in front", {0.60f, 0, 0}, false, false},
                                {"45 cm beside the fist", {0, 0.45f, 0}, false, false}};
        bool right = true, cueRight = true;
        for (const Place& pl : places)
            for (int now = 0; now < 2; ++now) {
                PlayerInput in[2]; Game g = makeGame(tris, in);
                g.tun.matchVersion = now ? Tunables::kVerPickup - 1 : Tunables::kVerReach - 1;   // (the old pickup: [the pickup])
                const Quat q = kFaceP0;
                const Vec3 fwd = q.rotate({0, 0, -1}), side = q.rotate({1, 0, 0}), up = {0, 1, 0};
                const Vec3 ball = g.pl[0].ball.pos;
                const Vec3 fist = ball - (fwd * pl.d.x + side * pl.d.y + up * pl.d.z);
                in[0].hand[1].grip = {q, fist - q.rotate(g.tun.fistReachOffset)};
                in[0].hand[1].trigger = 0;
                stepCopy(g, in);
                const bool cue = g.ballInReach(0, 1);
                in[0].hand[1].trigger = 1;
                std::vector<GameEvent> log;
                run(g, in, 0.05f, &log);
                const bool took = hasEvent(log, EventType::Grab, 0);
                const bool want = now ? pl.now : pl.before;
                if (took != want) {
                    right = false;
                    std::printf("  %s, %s: %s\n", pl.name, now ? "now" : "before", took ? "taken" : "not taken");
                }
                if (cue != took) cueRight = false;
            }
        CHECK(right, "beside and behind the fist a ball is taken now (not before); in front as far as before, and no further");
        CHECK(cueRight, "the ball shows it is in reach exactly when the trigger would take it");
    }
    {   // THE PICKUP (0.3.29; the owner, 2026-12-07, on MOJO: "the ball is getting picked up by the tractor beam too far
        // from the ball", 49 to 53 cm; then, 25 cm tried as a host option: "close is better, don't make that a choice
        // just make it default", "it could be a little closer but not much more"): the ball on its spawner, the right
        // palm put in front of it, beside it, nearer or further, the trigger pressed and held. Within 20 cm of where it
        // will sit in the palm (25 on hands); the old way with a 0.3.28 player in the match, and for a guest whose host
        // plays it so
        std::printf("[the pickup: near the palm]\n");
        struct Place { const char* name; Vec3 d; bool hands, now, old; };   // the ball from the palm (m: fwd, right, up)
        const Place places[] = {{"15 cm in front of the palm", {0.15f, 0, 0}, false, true, true},
                                {"18 cm beside the palm", {0, 0.18f, 0}, false, true, true},
                                {"12 cm under the palm", {0, 0, -0.12f}, false, true, true},
                                {"23 cm in front (taken at 25 cm, the option tried)", {0.23f, 0, 0}, false, false, true},
                                {"50 cm in front (MOJO's)", {0.50f, 0, 0}, false, false, true},
                                {"60 cm in front", {0.60f, 0, 0}, false, false, false},
                                {"24 cm in front, on hands", {0.24f, 0, 0}, true, true, true},
                                {"27 cm in front, on hands", {0.27f, 0, 0}, true, false, true}};
        bool right = true, cueRight = true;
        for (const Place& pl : places)
            for (int mode = 0; mode < 3; ++mode) {   // (0.3.29; a 0.3.28 player in the match; a guest, its host the old way)
                PlayerInput in[2]; Game g = makeGame(tris, in);
                g.tun.matchVersion = mode == 1 ? Tunables::kVerPickup - 1 : Tunables::kVerAll;
                g.tun.pickupOldWay = mode == 2;
                g.pl[0].onHands = pl.hands;
                const Quat q = kFaceP0;
                const Vec3 fwd = q.rotate({0, 0, -1}), side = q.rotate({1, 0, 0}), up = {0, 1, 0};
                const Vec3 ball = g.pl[0].ball.pos;
                const Vec3 palm = ball - (fwd * pl.d.x + side * pl.d.y + up * pl.d.z);
                in[0].hand[1].grip = {q, palm - q.rotate(g.holdLocal(1))};
                in[0].hand[1].trigger = 0;
                stepCopy(g, in);
                const bool cue = g.ballInReach(0, 1);
                in[0].hand[1].trigger = 1;
                std::vector<GameEvent> log;
                run(g, in, 0.05f, &log);
                const bool took = hasEvent(log, EventType::Grab, 0);
                const bool want = mode == 0 ? pl.now : pl.old;
                if (took != want) {
                    right = false;
                    std::printf("  %s, %s: %s\n", pl.name, mode == 0 ? "0.3.29" : mode == 1 ? "a 0.3.28 player in the match" : "a guest, the host's old way",
                                took ? "taken" : "not taken");
                }
                if (mode == 0 && !pl.hands && cue != took) cueRight = false;
                if (mode == 0 && took && length(g.pl[0].ball.pos - palm) > 1e-3f) right = false;   // (in the palm, as ever)
            }
        CHECK(right, "the pickup: off the spawner only within 20 cm of the palm (25 on hands); the old way with 0.3.28 in the match, and as a guest of a host playing it");
        CHECK(cueRight, "the pickup: the ball shows it is in reach exactly when the trigger would take it");
        {   // a guest's own look-ahead (lookAhead, not the host's step: the review, 12-07): its host's way, near the palm,
            // or the old way when the host plays it (bit 6 of the feel byte; none from an older host)
            bool guestRight = true;
            for (int old = 0; old < 2; ++old)
                for (float dist : {0.15f, 0.50f}) {
                    PlayerInput in[2]; Game g = makeGame(tris, in);
                    g.tun.pickupOldWay = old == 1;
                    const Quat q = kFaceP0;
                    const Vec3 palm = g.pl[0].ball.pos - q.rotate({0, 0, -1}) * dist;
                    HandInput& hi = g.pl[0].in.hand[1];
                    hi.tracked = true;
                    hi.grip = {q, palm - q.rotate(g.holdLocal(1))};
                    hi.trigger = 0;
                    g.lookAhead(0, 0.1f, 1.f / 72);
                    hi.trigger = 1;
                    g.lookAhead(0, 0.1f, 1.f / 72);
                    const bool want = dist < 0.2f || old == 1;
                    if (g.ahead.held != want) {
                        guestRight = false;
                        std::printf("  a guest, %.0f cm in front, %s: %s\n", dist * 100, old ? "its host's old way" : "near the palm",
                                    g.ahead.held ? "taken" : "not taken");
                    }
                }
            CHECK(guestRight, "the pickup: a guest looks ahead its host's way (15 cm out taken either way, 50 cm only the old way)");
        }
        for (int cls = 0; cls < 2; ++cls)
            for (int slow = 0; slow < 2; ++slow) {   // BALL LOOK-AHEAD: what the snapshots don't say of a flight (Game::knowFlights, 2026-12-26):
                // a slow ball drawn going home as if stuck, a throw into my own foul zone drawn bouncing on to the wall
                PlayerInput in[2]; Game host = makeGame(tris, in);
                host.tun.setEffort(cls ? Tunables::EFFORT_CLASSIC : Tunables::EFFORT_STANDARD);
                Game guest = host;
                for (int q = 0; q < 2; ++q) in[q].hand[0].grip.p = in[q].hand[1].grip.p = in[q].head.p + Vec3{0, 0.5f, 0};   // (out of the way)
                host.serve(0, slow ? Vec3{-4.f, 1.6f, 1.5f} : host.tun.start[0] + Vec3{0.3f, 1.f, 0.6f},
                           slow ? Vec3{1.f, 0.05f, 0.f} : Vec3{0.62f, -0.6f, 0.5f}, slow ? 2.4f : 7.f, {}, false);
                const float lead = 0.2f, dt = 1.f / 72;
                std::vector<Vec3> path, drawn;
                std::vector<float> ahead;
                std::vector<bool> flies;
                for (int i = 0; i < 100; ++i) {
                    stepCopy(host, in);
                    const Ball& h = host.pl[0].ball;
                    path.push_back(h.pos);
                    flies.push_back(h.state == BallState::Flying || h.state == BallState::Returning);
                    Ball& b = guest.pl[0].ball;   // (as net.cpp's readState has it: the rest stays as the last frame left it)
                    b.state = h.state; b.pos = h.pos; b.vel = h.vel; b.spin = h.spin; b.heldHand = h.heldHand; b.instigator = h.instigator;
                    b.scale = h.scale; b.charged = h.charged; b.scored = h.scored; b.speedLimit = length(h.vel); b.bounces = h.bounces;
                    b.fouled = h.fouled; b.homing = h.homing; b.juggling = h.juggling; b.bankAimPending = h.bankAimPending; b.bankTurn = h.bankTurn;
                    guest.match = host.match; guest.events = host.events; guest.ahead.snapNow = host.now;
                    for (int q = 0; q < 2; ++q) guest.pl[q].in = in[q];
                    ahead.push_back(lead * clampf((h.pos.x - host.tun.start[1].x) / (host.tun.start[0].x - host.tun.start[1].x), 0.f, 1.f));
                    guest.lookAhead(0, lead, dt);
                    drawn.push_back(guest.pl[0].ball.pos);
                }
                float off = 0; int seen = 0;
                for (size_t i = 1; i < path.size(); ++i) {   // where the host's own ball is that much later
                    const float at = i + ahead[i] / dt;
                    const size_t k = (size_t)at;
                    if (k + 1 >= path.size() || !flies[i] || !flies[k + 1]) continue;
                    off = std::max(off, length(drawn[i] - lerp(path[k], path[k + 1], at - k)));
                    ++seen;
                }
                char m[160];
                std::snprintf(m, sizeof m, "look-ahead: %s is drawn where the host will have it (%s, %d looks, at most %.0f cm off)",
                              slow ? "a slow ball" : "a throw into my own foul zone", cls ? "CLASSIC" : "STANDARD", seen, off * 100);
                CHECK(seen > 10 && off < 0.30f, m);
            }
        {   // a ball caught in flight: as ever (the owner: "so we can slap shot")
            PlayerInput in[2]; Game g = makeGame(tris, in);
            Ball& b = g.pl[0].ball;
            b.state = BallState::Flying; b.instigator = 0;
            const Vec3 c = g.catcherPoint(0, 1);
            b.pos = c + Vec3{1.0f, 0, 0.30f}; b.vel = Vec3{-6, 0, 0}; b.speedLimit = 6;   // (30 cm beside the catcher: half a metre from the palm)
            in[0].hand[1].trigger = 1;
            std::vector<GameEvent> log;
            run(g, in, 0.4f, &log);
            CHECK(g.tun.pickupCloseNow() && hasEvent(log, EventType::Caught, 0) && g.pl[0].ball.state == BallState::Held,
                  "the pickup: a ball coming back is caught as far out as ever");
        }
        {   // the bots: they reach for their ball as they always have
            Game g; g.setArena(tris); g.tun.basicMatchTime = 0; g.tun.meetTime = 0; g.tun.botLevel = 0; g.reset(true);
            PlayerInput in[2] = {standing(g, 0), {}};
            std::vector<GameEvent> log;
            for (int i = 0; i < 72 * 20 && !hasEvent(log, EventType::Grab, 1); ++i) {
                stepCopy(g, in);
                log.insert(log.end(), g.events.begin(), g.events.end());
            }
            CHECK(g.tun.pickupCloseNow() && hasEvent(log, EventType::Grab, 1), "the pickup: the bot still takes its ball");
        }
        {   // the standard, not an option: the stats and BOUNCES & POWER as before
            Tunables t, o; rules0330(o);
            CHECK(t.pickupCloseNow() && t.statsMode() == 0 && o.pickupCloseNow() && o.feelStandard(),
                  "the pickup: the standard (STANDARD in the stats; on 0.3.30's rules BOUNCES & POWER as they were)");
        }
    }
    {   // a player's report (11-11: "slap shots work from the side but hardly on a ball coming straight on"): a ball
        // straight at the chest; the right fist sweeps across its path 0.5 m in front, through the ball's middle at the
        // moment it gets there (every one a real touch), at several hand speeds and wrist turns. Offline every one is
        // punched back; online a late one failed for the player who isn't hosting until BLOCKS ONLINE
        // (PA_GUARD=knuckle tools/run_shield_test.py)
        std::printf("[slap shots at a ball coming straight on]\n");
        int punchedBack = 0, total = 0;
        const char* turns[] = {"fist forward", "knuckles up", "fist sideways", "backhand"};
        for (int turn = 0; turn < 4; ++turn)
        for (float hs : {1.f, 3.f, 5.f, 8.f})
        for (float bs : {10.f, 14.f}) {
            PlayerInput in[2]; Game g = makeGame(tris, in);
            g.tun.knuckleMode = 1;
            Quat q = kFaceP0;
            if (turn == 1) q = q * Quat::axisAngle({0, 0, 1}, deg2rad(90.f));
            if (turn == 2) q = q * Quat::axisAngle({0, 1, 0}, deg2rad(90.f));    // the fist pointing across, along the sweep
            if (turn == 3) q = q * Quat::axisAngle({0, 1, 0}, deg2rad(-90.f));   // the back of the hand leading
            const Vec3 chest = g.pl[0].in.head.p - Vec3{0, 0.45f, 0};
            fireOpponentBall(g, chest, bs);
            const Vec3 kOff = q.rotate(g.tun.knuckleOffset);
            const float planeX = g.tun.start[0].x + 0.5f;
            std::vector<GameEvent> log;
            for (float t = 0; t < 2.f; t += 1.f / 72) {
                const Ball& b = g.pl[1].ball;
                const float tt = b.vel.x < -1e-3f ? (planeX - b.pos.x) / b.vel.x : 0.f;   // s until it reaches the plane
                const Vec3 meet = b.pos + b.vel * tt;
                // the guard's middle sweeps along +Z through the meeting point, at hs m/s
                const Vec3 at = Vec3{planeX, meet.y, meet.z} + Vec3{0, 0, -hs * tt};
                in[0].hand[1].grip = {q, at - kOff};
                stepCopy(g, in); log.insert(log.end(), g.events.begin(), g.events.end());
                if (hasEvent(log, EventType::KnuckleBlock, 0) || hasEvent(log, EventType::HitPlayer, 0)) break;
            }
            const bool punched = hasEvent(log, EventType::KnuckleBlock, 0);
            ++total;
            if (punched && g.pl[1].ball.vel.x > 0) ++punchedBack;
            else std::printf("  %-13s hand %.0f m/s, ball %2.0f m/s: %s\n", turns[turn], hs, bs,
                             punched ? "punched, not back" : hasEvent(log, EventType::HitPlayer, 0) ? "went through: hit" : "went through: missed");
        }
        CHECK(punchedBack == total, "every wrist turn, hands at 1 to 8 m/s, balls at 10 and 14 m/s: punched back");
    }
    {
        std::printf("[knuckle guards (Basic)]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        Vec3 face = g.pl[0].in.head.p;
        in[0].hand[0].grip.p = face + Vec3{0.4f, 0, 0} - in[0].hand[0].grip.q.rotate(g.tun.knuckleOffset);
        in[0].hand[0].trigger = 0;
        run(g, in, 0.05f);
        fireOpponentBall(g, face);
        std::vector<GameEvent> log;
        run(g, in, 2.0f, &log);
        CHECK(hasEvent(log, EventType::KnuckleBlock, 0), "fist knuckle guard deflects the ball");
        CHECK(!hasEvent(log, EventType::Returned, 1) || g.pl[1].ball.pos.x > -9.0f, "knuckled ball is sent back toward the opponent");
        {   // glancing hit: fist turned sideways at hip height still punches the ball forward
            PlayerInput gi[2]; Game gg = makeGame(tris, gi);
            Quat side = Quat::axisAngle({0, 1, 0}, deg2rad(-90)) * Quat::axisAngle({0, 1, 0}, deg2rad(80));
            gi[0].hand[0].grip.q = side;
            Vec3 tgt = gg.tun.start[0] + Vec3{0.45f, 0.75f, -0.2f};
            gi[0].hand[0].grip.p = tgt - side.rotate(Vec3{-gg.tun.knuckleOffset.x, gg.tun.knuckleOffset.y, gg.tun.knuckleOffset.z});
            run(gg, gi, 0.1f);
            fireOpponentBall(gg, tgt);
            std::vector<GameEvent> gl;
            bool fwd = false;
            for (int i = 0; i < 200; ++i) {
                PlayerInput tmp[2] = {gi[0], gi[1]};
                gg.step(1.f / 72, tmp);
                for (auto& e : gg.events) gl.push_back(e);
                if (hasEvent(gl, EventType::KnuckleBlock, 0) && gg.pl[1].ball.state == BallState::Flying && gg.pl[1].ball.vel.x > 2.f) fwd = true;
            }
            CHECK(hasEvent(gl, EventType::KnuckleBlock, 0) && fwd, "glancing knuckle hit still punches the ball toward the opponent");
        }
        // same again with the trigger pulled -> guard is off -> hit
        PlayerInput in2[2]; Game g2 = makeGame(tris, in2);
        in2[0].hand[0].grip.p = face + Vec3{0.4f, 0, 0} - in2[0].hand[0].grip.q.rotate(g2.tun.knuckleOffset);
        in2[0].hand[0].trigger = 1;
        run(g2, in2, 0.05f);
        fireOpponentBall(g2, face);
        log.clear();
        run(g2, in2, 2.0f, &log);
        CHECK(hasEvent(log, EventType::KnuckleBlock, 0), "Basic: knuckle guard stays active with the trigger pulled");
        {   // punch: fist moving into the ball at 4 m/s returns it faster than a still fist
            auto punchOut = [&](float fistSpeed) {
                PlayerInput pi[2]; Game gp = makeGame(tris, pi);
                Vec3 face = gp.pl[0].in.head.p;
                Vec3 ko = gp.tun.knuckleOffset; ko.x = -ko.x;   // left hand
                Vec3 start = face + Vec3{0.30f, 0, 0} - pi[0].hand[0].grip.q.rotate(ko);
                pi[0].hand[0].grip.p = start;
                run(gp, pi, 0.1f);
                fireOpponentBall(gp, face, 8.f);
                float out = 0;
                for (int i = 0; i < 200 && out == 0; ++i) {
                    float distToFist = gp.pl[1].ball.pos.x - gp.knucklePoint(0, 0).x;
                    if (distToFist < 0.6f) pi[0].hand[0].grip.p.x += fistSpeed / 72;   // punch forward (+X)
                    PlayerInput tmp[2] = {pi[0], pi[1]};
                    gp.step(1.f / 72, tmp);
                    for (auto& e : gp.events) if (e.type == EventType::KnuckleBlock) out = e.value;
                }
                return out;
            };
            float still = punchOut(0.f), punch = punchOut(4.f);
            std::printf("  outgoing speed: still fist %.2f m/s, 4 m/s punch %.2f m/s\n", still, punch);
            CHECK(still > 6.5f && still < 8.5f, "still fist returns the ball (~0.9 restitution)");
            CHECK(punch > still + 2.5f, "punching adds the fist's speed");
        }
        PlayerInput in3[2]; Game g3 = makeGame(tris, in3, true);
        CHECK(!g3.pl[0].hands[0].knuckleUp, "Advanced: no knuckle guards");
    }
    {
        std::printf("[spin curves the throw]\n");
        auto lateral = [&](Vec3 spin) {
            PlayerInput in[2]; Game g = makeGame(tris, in);
            g.tun.aimCorrectBasicDeg = 0;   // isolate the spin effect from aim assist
            in[1].head.p.z = 2.4f;   // keep the opponent out of the way
            grabBall(g, in);
            in[0].hand[1].angVel = spin;
            std::vector<GameEvent> log;
            swingAndRelease(g, in, normalize(Vec3{1, 0.03f, 0}), 6.0f, log);
            float maxDz = 0;
            for (int i = 0; i < 60; ++i) {
                run(g, in, 1.f / 72);
                if (g.pl[0].ball.state == BallState::Flying && g.pl[0].ball.pos.x < 6.0f) maxDz = g.pl[0].ball.pos.z;
            }
            return maxDz;
        };
        float none = lateral({0, 0, 0}), left = lateral({0, 25, 0}), rightS = lateral({0, -25, 0});
        std::printf("  lateral offset at x=6: none %.2f  spin+ %.2f  spin- %.2f\n", none, left, rightS);
        CHECK(std::fabs(none) < 0.2f, "no spin: straight flight");
        CHECK(std::fabs(left - none) > 0.4f && (left - none) * (rightS - none) < 0, "spin bends the flight, direction follows spin sign");
    }
    {
        std::printf("[catch your own ball]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        Ball& b = g.pl[0].ball;
        b.state = BallState::Flying; b.instigator = 0;
        Vec3 c = g.catcherPoint(0, 1);
        b.pos = c + Vec3{1.0f, 0, 0}; b.vel = Vec3{-6, 0, 0}; b.speedLimit = 6;
        in[0].hand[1].trigger = 1;
        std::vector<GameEvent> log;
        run(g, in, 0.4f, &log);
        CHECK(hasEvent(log, EventType::Caught, 0) && g.pl[0].ball.state == BallState::Held, "trigger + catcher catches own ball");
    }
    {   // HANDS (the competition build, the owner's test 2026-11-15; dev 0.3.27, hands players only): a ball just thrown
        // isn't caught straight back on hands; with a controller, as ever
        std::printf("[on hands, a ball just thrown isn't caught straight back]\n");
        bool early[2], later = false;
        for (int onHands = 0; onHands < 2; ++onHands) {
            PlayerInput in[2]; Game g = makeGame(tris, in);
            g.pl[0].onHands = onHands != 0;
            const Vec3 c = g.catcherPoint(0, 0);   // (the other hand, closed, right where the ball goes)
            in[0].hand[0].trigger = 1;
            g.serve(0, c + Vec3{-0.05f, 0, 0}, {1, 0, 0}, 0.4f, {}, false);
            std::vector<GameEvent> log;
            run(g, in, 0.3f, &log);
            early[onHands] = hasEvent(log, EventType::Caught, 0);
            if (!onHands) continue;
            Ball& b = g.pl[0].ball;   // (a moment later, back by that hand: caught as ever)
            b.state = BallState::Flying; b.pos = g.catcherPoint(0, 0) + Vec3{0.3f, 0, 0}; b.vel = {-1, 0, 0}; b.speedLimit = 1;
            log.clear();
            run(g, in, 0.5f, &log);
            later = hasEvent(log, EventType::Caught, 0);
        }
        CHECK(early[0] && !early[1] && later, "on hands: not caught in the first 0.4 s after the throw, caught after; a controller: as ever");
    }
    {   // HANDS: a player on hands reaches a little further for their ball coming back (owner and a player, 2026-11-15)
        std::printf("[on hands, a ball coming back is caught a little further out]\n");
        bool got[2];
        for (int onHands = 0; onHands < 2; ++onHands) {
            PlayerInput in[2]; Game g = makeGame(tris, in);
            g.pl[0].onHands = onHands != 0;
            in[0].hand[1].trigger = 1;
            Ball& b = g.pl[0].ball;   // (passing 0.30 m from the catcher, just outside a controller's reach)
            b.state = BallState::Flying; b.instigator = 0;
            b.pos = g.catcherPoint(0, 1) + Vec3{1.0f, 0, g.tun.catchHalfHeight + g.ballRadius(0) + 0.03f}; b.vel = {-4, 0, 0}; b.speedLimit = 4;
            std::vector<GameEvent> log;
            run(g, in, 0.5f, &log);
            got[onHands] = hasEvent(log, EventType::Caught, 0);
        }
        CHECK(!got[0] && got[1], "3 cm past a controller's reach: missed with a controller, caught on hands");
    }
    {   // HANDS: a hand lost behind you holds its last place; on hands the throw is measured only from frames it was seen
        std::printf("[on hands, a throw measured only from frames the hand was seen]\n");
        float speed[2];
        for (int onHands = 0; onHands < 2; ++onHands) {
            PlayerInput in[2]; Game g = makeGame(tris, in);
            g.pl[0].onHands = onHands != 0;
            const Pose start = in[0].hand[1].grip;
            in[0].hand[1].tracked = false;   // (out of view behind the shoulder: its last place, for a while)
            in[0].hand[1].grip.p = start.p + Vec3{-0.6f, 0.2f, 0};
            run(g, in, 0.25f);
            in[0].hand[1].tracked = true;    // (back in view in front, moving forward at 5 m/s)
            Vec3 at = start.p + Vec3{0.3f, 0, 0};
            for (int i = 0; i < 4; ++i) { in[0].hand[1].grip.p = at; run(g, in, 1.f / 72); at = at + Vec3{5.f / 72, 0, 0}; }
            speed[onHands] = length(g.handVelocity(0, 1, g.now));
        }
        char msg[160];
        std::snprintf(msg, sizeof msg, "on hands, the hand's own speed (%.1f m/s), not the jump from where it was lost; a controller, as ever (%.1f)",
                      speed[1], speed[0]);
        CHECK(std::fabs(speed[1] - 5.f) < 0.6f && std::fabs(speed[0] - speed[1]) > 0.3f, msg);
    }
    {   // HANDS, RELEASE: SWING (0.3.29): a bare hand on SWING has its throw measured over swingThrowWindow (0.08 s), the
        // hand's speed as it lets go; on FINGERS, a controller, or off the hands rules, over 0.15 s as ever
        std::printf("[on hands, RELEASE: SWING: a throw measured over its own window]\n");
        float speed[4];
        for (int k = 0; k < 4; ++k) {   // (0 FINGERS; 1 SWING; 2 SWING's flag on a controller; 3 SWING off the hands rules)
            PlayerInput in[2]; Game g = makeGame(tris, in);
            g.pl[0].onHands = k != 3;
            in[0].hand[1].bare = k != 2;
            in[0].hand[1].swing = k != 0;
            Vec3 at = in[0].hand[1].grip.p;
            for (int i = 0; i < 25; ++i) {   // (1 m/s for 20 frames, then 6 m/s for 5: a swing's last stretch, at 72 Hz)
                in[0].hand[1].grip.p = at;
                run(g, in, 1.f / 72);
                at = at + Vec3{(i < 20 ? 1.f : 6.f) / 72, 0, 0};
            }
            speed[k] = length(g.handVelocity(0, 1, g.now));
        }
        char msg[200];
        std::snprintf(msg, sizeof msg, "on hands, SWING's throw measured over 0.08 s (%.1f m/s), FINGERS' over 0.15 s (%.1f); "
                      "SWING's flag on a controller (%.1f) or off the hands rules (%.1f): 0.15 s", speed[1], speed[0], speed[2], speed[3]);
        CHECK(speed[1] > speed[0] + 1.5f && std::fabs(speed[2] - speed[0]) < 0.01f && std::fabs(speed[3] - speed[0]) < 0.01f, msg);
    }
    {   // THE THROW LOG (0.3.29): a throw's spin as its bend over 10 m (Game::bendOver), the game's own flight
        std::printf("[the throw log: a throw's spin as its bend]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        const Vec3 v{0, 0, -16};   // (16 m/s straight on: right is +x)
        const Vec3 b = g.bendOver(v, {0, 25, 0}, 10.f), none = g.bendOver(v, {}, 10.f);
        const Vec3 over = g.bendOver(v, {0, 300, 0}, 10.f), capped = g.bendOver(v, {0, g.tun.maxSpin, 0}, 10.f);
        const Vec3 topspin = g.bendOver(v, {-25, 0, 0}, 10.f);
        char msg[200];
        std::snprintf(msg, sizeof msg, "16 m/s, 25 rad/s round the up axis: %.2f m left over 10 m (about 1.2: 6.4 m/s2 for "
                      "0.63 s, the spin fading); none without spin; 300 rad/s as the cap's 30", -b.x);
        CHECK(b.x < -0.9f && b.x > -1.4f && std::fabs(b.y) < 1e-3f && length(none) < 1e-4f &&
                  length(over - capped) < 1e-4f, msg);
        CHECK(topspin.y < -0.9f && std::fabs(topspin.x) < 1e-3f, "... and round the throw's right-hand axis backwards: down (topspin)");
    }
    {
        std::printf("[own ball: the slow return can hit its owner]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        in[1].head.p.z = 2.0f;   // opponent dodged the throw
        grabBall(g, in);
        std::vector<GameEvent> log;
        swingAndRelease(g, in, normalize(Vec3{1, 0.02f, -0.03f}), 6.0f, log);
        run(g, in, 8.0f, &log);   // owner stands still in the return's path
        CHECK(hasEvent(log, EventType::Returned, 0), "return started");
        CHECK(hasEvent(log, EventType::HitPlayer, 0) && g.pl[1].score == 1, "own returning ball hits its owner; opponent scores");
    }
    {
        std::printf("[own ball: no self-hit right after the throw]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        grabBall(g, in);
        std::vector<GameEvent> log;
        swingAndRelease(g, in, normalize(g.chestPoint(1) - g.launcherPoint(0, 1)), 5.0f, log);
        run(g, in, 0.3f, &log);
        CHECK(!hasEvent(log, EventType::HitPlayer, 0), "a fresh throw never hits the thrower");
    }
    {
        std::printf("[strikes: cap 42, stepped size growth]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        g.match = MatchState::InProgress;
        float prev = g.strikeScale(0);
        bool monotonic = true;
        for (int n = 1; n <= 42; ++n) { float sc = g.strikeScale(n); if (sc < prev) monotonic = false; prev = sc; }
        std::printf("  scale at 0/1/4/10/24/42 strikes: %.2f %.2f %.2f %.2f %.2f %.2f\n", g.strikeScale(0), g.strikeScale(1),
                    g.strikeScale(4), g.strikeScale(10), g.strikeScale(24), g.strikeScale(42));
        CHECK(monotonic && g.strikeScale(1) > g.strikeScale(0) && g.strikeScale(10) > g.strikeScale(4), "size steps up per strike");
        CHECK(g.strikeScale(42) <= g.tun.maxBallScaleNow() + 1e-4f && std::fabs(g.strikeScale(42) - 2.75f) < 1e-4f,
              "size capped: 2.75x at 42 strikes (0.3.27)");
        {
            Game o = g; o.tun.matchVersion = 3026;
            CHECK(std::fabs(o.strikeScale(42) - 3.f) < 1e-4f, "size capped: a 0.3.26 player in the match, 3x as their game grows it");
        }
        for (int i = 0; i < 60; ++i) g.addStrike(0, {});
        CHECK(g.pl[0].strikesAgainst == 42, "strike count stops at MaxStrikes 42");
        float s42 = g.throwSpeedFromHandSpeed(6.5f, 1);
        CHECK(s42 > 34.f && s42 < 36.f, "speed at 42 strikes = 14 + 42 x 0.5 m/s");
    }
    {
        std::printf("[strike: opponent ball through your strike-zone ring]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        in[0].head.p.z = -1.5f; g.pl[0].in.head.p.z = -1.5f;   // dodge
        fireOpponentBall(g, g.strikeZoneCenter(0) + Vec3{-0.5f, 0, 0});
        std::vector<GameEvent> log;
        run(g, in, 2.0f, &log);
        CHECK(hasEvent(log, EventType::Strike, 0), "strike against the player whose zone was passed");
        run(g, in, 6.0f);   // let the opponent's ball finish and respawn
        CHECK(g.ballRadius(1) > g.tun.projectileRadius * 1.2f, "opponent's ball grows with strikes against you");
    }
    {
        std::printf("[arena is watertight]\n");
        PlayerInput in[2]; Game g = makeGame(tris, in);
        in[1].head.p = {0, -5, 0}; in[0].head.p = {0, -5, 0};   // players out of the way
        g.pl[0].in = in[0]; g.pl[1].in = in[1];
        uint32_t r = 1234567;
        auto rnd = [&]() { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return (r & 0xFFFF) / 65535.f; };
        int escaped = 0;
        for (int k = 0; k < 300; ++k) {
            Ball& b = g.pl[0].ball;
            b.state = BallState::Flying; b.instigator = 0; b.scored = true; b.rechargePending = false;
            b.pos = {(rnd() - 0.5f) * 8.f, 0.5f + rnd() * 3.f, (rnd() - 0.5f) * 4.f};
            Vec3 d = normalize(Vec3{rnd() - 0.5f, rnd() - 0.5f, rnd() - 0.5f});
            b.vel = d * 14.f; b.speedLimit = 14.f; b.bounces = 0; b.timer = 0; b.spin = {};
            for (int i = 0; i < 40 && b.state == BallState::Flying; ++i) {
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                if (std::fabs(b.pos.z) > 2.6f || b.pos.y < -0.05f || b.pos.y > 4.1f || std::fabs(b.pos.x) > 9.6f) { ++escaped; break; }
            }
        }
        std::printf("  escaped %d / 300\n", escaped);
        CHECK(escaped == 0, "no ball ever leaves the court volume");
    }
    for (int adv = 0; adv < 2; ++adv) {
        std::printf("[full match vs bot: %s]\n", adv ? "Advanced" : "Basic");
        Game g; g.setArena(tris); g.tun.advanced = adv; g.tun.basicMatchTime = 40; g.reset(true);
        PlayerInput in[2] = {standing(g, 0), {}};
        std::vector<GameEvent> log;
        bool nan = false;
        float t = 0, nextThrow = 4;
        for (int i = 0; i < 72 * 400 && g.match != MatchState::MatchSummary; ++i, t += 1.f / 72) {
            if (g.match == MatchState::InProgress && t > nextThrow && g.pl[0].ball.state == BallState::Idle) {
                grabBall(g, in);
                swingAndRelease(g, in, normalize(g.chestPoint(1) - g.launcherPoint(0, 1)), 5.5f, log);
                nextThrow = t + 2.0f;
                in[0] = standing(g, 0);
            }
            PlayerInput tmp[2] = {in[0], in[1]};
            g.step(1.f / 72, tmp);
            log.insert(log.end(), g.events.begin(), g.events.end());
            for (int p = 0; p < 2; ++p) if (std::isnan(g.pl[p].ball.pos.x)) nan = true;
        }
        int hits = 0, blocks = 0, knuck = 0, botThrows = 0;
        for (auto& e : log) { hits += e.type == EventType::HitPlayer; blocks += e.type == EventType::ShieldBlock; knuck += e.type == EventType::KnuckleBlock; botThrows += (e.type == EventType::Throw && e.player == 1); }
        std::printf("  score %d-%d rounds %d-%d, hits=%d shieldBlocks=%d knuckleBlocks=%d botThrows=%d\n", g.pl[0].score, g.pl[1].score, g.pl[0].roundWins, g.pl[1].roundWins, hits, blocks, knuck, botThrows);
        CHECK(!nan, "no NaNs during a full match");
        CHECK(g.match == MatchState::MatchSummary, "match reaches a winner");
        CHECK(botThrows > 3 && hits > 0, "bot throws and points are scored");
    }
    {
        std::printf("[MATCH OPTIONS: hotdog mode, knuckle guards, free play, timed Advanced rounds]\n");
        auto setup = [&](PlayerInput in[2], bool adv, bool shields, int knuckles, float matchT, float roundT) {
            Game g; g.setArena(tris); g.tun.advanced = adv; g.tun.meetTime = 0;
            g.tun.shields = shields; g.tun.knuckleMode = knuckles; g.tun.basicMatchTime = matchT; g.tun.advancedRoundTime = roundT;
            g.reset(false);
            in[0] = standing(g, 0); in[1] = standing(g, 1);
            run(g, in, 3.6f);
            return g;
        };
        {   // HOTDOG: holding a charged ball raises no shield; the ball that would have been blocked scores
            PlayerInput in[2]; Game g = setup(in, false, false, 0, 180, 0);
            grabBall(g, in, 1);
            Quat q = fromTo({0, 1, 0}, {1, 0, 0});
            Vec3 face = g.pl[0].in.head.p;
            Pose sl = g.shieldLocal(1);
            Quat gq = q * sl.q.conj();
            in[0].hand[1].grip = {gq, face + Vec3{0.45f, 0, 0} - gq.rotate(sl.p)};
            run(g, in, 0.05f);
            CHECK(!g.pl[0].hands[1].shieldUp && g.pl[0].ball.charged, "hotdog mode: no shield, even holding a charged ball");
            fireOpponentBall(g, face);
            std::vector<GameEvent> log;
            run(g, in, 2.0f, &log);
            CHECK(!hasEvent(log, EventType::ShieldBlock) && g.pl[1].score == 1, "hotdog mode: the ball goes through and scores");
        }
        {
            PlayerInput in[2];
            Game b = setup(in, false, true, -1, 180, 0);
            CHECK(b.pl[0].hands[0].knuckleUp, "Basic: knuckle guards on as the rules say");
            Game b0 = setup(in, false, true, 0, 180, 0);
            CHECK(!b0.pl[0].hands[0].knuckleUp, "Basic with knuckle guards off: none");
            Game a1 = setup(in, true, true, 1, 0, 0);
            CHECK(a1.pl[0].hands[0].knuckleUp, "Advanced with knuckle guards on: there");
            Game a0 = setup(in, true, true, -1, 0, 0);
            CHECK(!a0.pl[0].hands[0].knuckleUp, "Advanced: no knuckle guards as the rules say");
        }
        {   // FREE PLAY: no clock, no winner
            PlayerInput in[2]; Game g = setup(in, false, true, -1, 0, 0);
            std::vector<GameEvent> log;
            run(g, in, 240.f, &log);
            CHECK(g.match == MatchState::InProgress && !hasEvent(log, EventType::MatchEnd) && !hasEvent(log, EventType::Overtime),
                  "free play: still playing after 4 minutes, no match end, no overtime");
        }
        {   // Advanced, 1 minute rounds: at time the one ahead wins the round
            PlayerInput in[2]; Game g = setup(in, true, true, -1, 180, 60);
            CHECK(g.match == MatchState::InProgress && g.roundClock > 50.f && g.roundClock <= 60.f, "timed round: the clock runs from 1:00");
            g.pl[1].score = 2;
            std::vector<GameEvent> log;
            run(g, in, 61.f, &log);
            CHECK(hasEvent(log, EventType::RoundEnd, 1) && g.pl[1].roundWins == 1, "timed round: at time the one ahead (2-0) wins it");
            run(g, in, g.tun.roundSummaryTime + g.tun.countdown + 0.5f);
            CHECK(g.match == MatchState::InProgress && g.round == 2 && g.roundClock > 55.f && !g.overtime, "the next round starts its own 1:00");
        }
        {   // Advanced, timed, tied at time: sudden death, the next point wins the round
            PlayerInput in[2]; Game g = setup(in, true, true, -1, 180, 60);
            std::vector<GameEvent> log;
            run(g, in, 61.f, &log);
            CHECK(g.overtime && hasEvent(log, EventType::Overtime) && g.match == MatchState::InProgress, "timed round tied 0-0 at time: sudden death");
            log.clear();
            fireOpponentBall(g, g.pl[0].in.head.p - Vec3{0, 0.3f, 0});
            run(g, in, 2.0f, &log);
            CHECK(hasEvent(log, EventType::RoundEnd, 1) && g.pl[1].roundWins == 1 && g.pl[1].score == 1,
                  "sudden death: one point (1-0, short of 4) wins the round");
        }
        {
            Tunables t;
            CHECK(t.statsMode() == 0, "stats mode: the rules as they come are standard");
            t.shields = false; t.basicMatchTime = 300;
            CHECK(t.statsMode() == 1, "stats mode: any match without shields is HOTDOG");
            t.shields = true;
            CHECK(t.statsMode() == 2, "stats mode: other options are custom");
            t.advanced = true; t.basicMatchTime = 180; t.advancedRoundTime = 0;
            CHECK(t.statsMode() == 0 && !t.freePlay() && !t.timed(), "Advanced without a round time is standard and untimed");
            t.knuckleMode = 0;   // "off" chosen, then Advanced (which has none): still the rules as they come
            CHECK(t.statsMode() == 0, "knuckle guards count by what is in play, not by how they were chosen");
        }
    }
    {
        std::printf("[foul ball: stays in the arena (owner, 2026-10-21)]\n");
        {   // a low ball landing just short of the far foul line: it bounces on as off the floor (2026-10-28: the zone's
            // edge sent it nearly straight up, then it bounced between floor and ceiling)
            PlayerInput in[2]; Game g0 = makeGame(tris, in);
            int upright = 0;
            for (int k = 0; k < 40 * 5; ++k) {   // landing spots 1 cm apart across the line, for every ball size
                Game g = g0;
                Ball& b = g.pl[0].ball;
                g.pl[1].strikesAgainst = k / 40;
                b.scale = 1.f + g.tun.scaleIncreasePerStrike * (k / 40);
                b.state = BallState::Flying; b.instigator = 0; b.rechargePending = false; b.scored = false; b.spin = {};
                b.pos = {4.0f + 0.01f * (k % 40), 0.6f, -1.6f};
                b.speedLimit = 7.f; b.vel = normalize(Vec3{6.5f, -3.7f, 2.0f}) * 7.f;
                const float vx = b.vel.x;
                bool bounced = false;
                for (int i = 0; i < 72 && !bounced; ++i) {
                    PlayerInput tmp[2] = {in[0], in[1]};
                    g.step(1.f / 72, tmp);
                    bounced = hasEvent(g.events, EventType::Bounce, 0);
                }
                if (!bounced || b.vel.x < 0.8f * vx) ++upright;
            }
            CHECK(upright == 0, "a ball landing at the foul line bounces on along the court, not straight up");
        }
        {   // your throw landing in the OTHER player's foul zone is no foul: it bounces on as off any floor (owner, 2026-10-28)
            PlayerInput in[2]; Game g = makeGame(tris, in);
            Ball& b = g.pl[0].ball;
            b.state = BallState::Flying; b.instigator = 0; b.rechargePending = false; b.scored = false; b.spin = {};
            b.pos = {4.6f, 1.0f, 1.0f}; b.speedLimit = 9.f; b.vel = normalize(Vec3{6.2f, 0.f, 1.2f} - b.pos) * 9.f;
            b.progX = b.pos.x; b.progT = 0; b.timer = 0;
            std::vector<GameEvent> log;
            bool bounced = false;
            for (int i = 0; i < 36 && !bounced; ++i) {
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                log.insert(log.end(), g.events.begin(), g.events.end());
                bounced = hasEvent(g.events, EventType::Bounce, 0);
            }
            CHECK(bounced && !hasEvent(log, EventType::Foul) && b.state == BallState::Flying && b.vel.y > 0 && !b.homing,
                  "your throw landing in their foul zone just bounces (no foul)");
        }
        {   // your ball blocked or punched into THEIR own foul zone: their strike, and it comes back at you as from their
            // back wall, live (owner, 2026-10-29)
            PlayerInput in[2]; Game g = makeGame(tris, in);
            Ball& b = g.pl[0].ball;
            b.state = BallState::Flying; b.instigator = 1; b.rechargePending = false; b.scored = false; b.spin = {};   // (their touch)
            b.pos = {5.6f, 0.9f, 0.3f}; b.speedLimit = 8.f; b.vel = normalize(Vec3{0.4f, -1.f, 0.f}) * 8.f;
            b.progX = b.pos.x; b.progT = 0; b.timer = 0;
            std::vector<GameEvent> log;
            for (int i = 0; i < 72 * 4 && !hasEvent(log, EventType::HitPlayer); ++i) {
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                log.insert(log.end(), g.events.begin(), g.events.end());
            }
            bool strikeThem = false, hitMe = false;
            for (const GameEvent& e : log) {
                strikeThem |= e.type == EventType::Strike && e.player == 1;
                hitMe |= e.type == EventType::HitPlayer && e.player == 0;
            }
            CHECK(strikeThem && hasEvent(log, EventType::Returned, 0), "their block into their own foul zone's floor: their strike, and it comes back");
            CHECK(hitMe, "... live: standing still, its owner is hit by it");
            CHECK(!hasEvent(log, EventType::Foul), "... and no FOUL shown for it (it was never their throw)");
        }
        {   // ... but off their own end's side wall it is a wall: it bounces on (owner, 2026-10-30)
            PlayerInput in[2]; Game g = makeGame(tris, in);
            Ball& b = g.pl[0].ball;
            b.state = BallState::Flying; b.instigator = 1; b.rechargePending = false; b.scored = false; b.spin = {};   // (their touch)
            b.pos = {6.5f, 1.5f, 1.6f}; b.speedLimit = 8.f; b.vel = normalize(Vec3{0.3f, 0.f, 1.f}) * 8.f;
            b.progX = b.pos.x; b.progT = 0; b.timer = 0;
            std::vector<GameEvent> log;
            for (int i = 0; i < 36; ++i) {
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                log.insert(log.end(), g.events.begin(), g.events.end());
            }
            bool strikeThem = false, bounced = false;
            for (const GameEvent& e : log) { strikeThem |= e.type == EventType::Strike && e.player == 1; bounced |= e.type == EventType::Bounce; }
            CHECK(bounced && !strikeThem && !hasEvent(log, EventType::Foul) && b.instigator == 1,
                  "their block off their own end's side wall: a plain bounce (no strike, no foul)");
        }
        {   // past the foul line, then back down into its own foul zone: bounce, wall, home; harmless
            PlayerInput in[2]; Game g = makeGame(tris, in);
            Ball& b = g.pl[0].ball;
            b.state = BallState::Flying; b.instigator = 0; b.rechargePending = false; b.scored = false; b.spin = {};
            b.pos = {-3.6f, 1.3f, 0.4f};
            b.speedLimit = 8.f; b.vel = normalize(Vec3{-5.6f, 0.f, 1.2f} - b.pos) * 8.f;
            std::vector<GameEvent> log;
            bool dissolved = false, homeBound = false;
            for (int i = 0; i < 72 * 8 && b.state != BallState::Idle; ++i) {
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                log.insert(log.end(), g.events.begin(), g.events.end());
                dissolved |= b.state == BallState::Spawning || b.state == BallState::Dead;
                homeBound |= b.homing;
            }
            CHECK(hasEvent(log, EventType::Foul, 0), "a ball landing in its owner's foul zone is a foul");
            CHECK(!dissolved && !hasEvent(log, EventType::SpawnRise), "it no longer dissolves or rises from under the floor");
            CHECK(homeBound && b.state == BallState::Idle && length(b.pos - g.idlePoint(0)) < 0.6f,
                  "it bounces off the wall it was heading for and flies home to its launch spot");
            CHECK(g.pl[0].score == 0 && g.pl[1].score == 0 && !hasEvent(log, EventType::HitPlayer), "nobody scores from a fouled ball");
        }
        for (int classic = 0; classic < 2; ++classic) {   // a hit: the thrower's ball comes home up from the floor (the owner, 2026-12-23)
            PlayerInput in[2]; Game g = makeGame(tris, in);
            if (classic) { g.tun.returnsHoming = false; g.tun.throwPower = 4; g.tun.knuckleReturns = 4; }
            Ball& b = g.pl[0].ball;
            const Vec3 chest = in[1].head.p - Vec3{0, 0.35f, 0};
            b.state = BallState::Flying; b.instigator = 0; b.rechargePending = false; b.scored = false; b.timer = 0.3f;
            b.charged = false;
            b.pos = chest + Vec3{-1.5f, 0.f, 0.f}; b.speedLimit = 10.f; b.vel = {10.f, 0.f, 0.f}; b.spin = {0, 12.f, 0};
            std::vector<GameEvent> log;
            float hit = -1, rise = -1, take = -1, home = -1, last = -9.f;
            bool jumped = false, seenAtOnce = false;
            for (int i = 0; i < 72 * 3 && home < 0; ++i) {
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                const float t = i / 72.f;
                for (const GameEvent& e : g.events) {
                    if (e.type == EventType::HitPlayer && e.player == 1 && hit < 0) hit = t;
                    if (e.type == EventType::SpawnRise && e.player == 0) rise = t;
                    if (e.type == EventType::Spawn && e.player == 0) home = t;
                }
                if (hit < 0) continue;
                if (take < 0 && g.grabbable(b) && b.pos.y > 0.f) take = t;
                if (rise < 0 && b.pos.y > 0.f && t > hit + 0.02f) seenAtOnce = true;
                if (last > 0.f && b.pos.y - last > 0.08f) jumped = true;   // (a step of the rise is under 5 cm)
                last = b.pos.y;
            }
            std::printf("  (hit at %.2f s: rises after %.2f, can be taken after %.2f, on its pad after %.2f)\n", hit, rise - hit, take - hit, home - hit);
            CHECK(hit >= 0 && rise > hit && !seenAtOnce && !jumped && b.state == BallState::Idle && length(b.pos - g.idlePoint(0)) < 0.02f &&
                      length(b.spin) == 0.f, classic ? "... and with the CLASSIC rules" :
                  "after a hit the thrower's ball rises onto its pad from the floor, never there at once, and not turning");
            CHECK(take - hit < 0.3f && home - hit < 1.2f && !b.charged, "... to be taken on its way up, its charge as it was");
        }
        {   // never crossed the foul line: springs straight back to its float position
            PlayerInput in[2]; Game g = makeGame(tris, in);
            Ball& b = g.pl[0].ball;
            b.state = BallState::Flying; b.instigator = 0; b.rechargePending = true; b.scored = false; b.spin = {};
            b.pos = {-5.4f, 0.9f, 0.6f}; b.speedLimit = 8.f; b.vel = normalize(Vec3{-5.2f, 0.f, 0.8f} - b.pos) * 8.f;
            std::vector<GameEvent> log;
            bool dissolved = false;
            float home = -1;
            for (int i = 0; i < 72 * 3; ++i) {
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                log.insert(log.end(), g.events.begin(), g.events.end());
                dissolved |= b.state == BallState::Spawning || b.state == BallState::Dead;
                if (home < 0 && b.state == BallState::Idle) home = i / 72.f;
            }
            std::printf("  (back at its float position after %.2f s)\n", home);
            CHECK(!dissolved && b.state == BallState::Idle && length(b.pos - g.idlePoint(0)) < 0.2f,
                  "a ball that never crossed the foul line bounces and is drawn back to its float position (no dissolving)");
            CHECK(home > 0 && home < 1.0f, "and it is back within a second (the magnetic pull)");
        }
        {   // stuck balls (2026-10-28): no headway along the court, or slowed to a crawl, go home harmless
            auto fly = [&](Vec3 pos, Vec3 vel, float seconds, std::vector<GameEvent>& log, bool& home, float& at) {
                PlayerInput in[2]; Game g = makeGame(tris, in);
                Ball& b = g.pl[0].ball;
                b.state = BallState::Flying; b.instigator = 0; b.rechargePending = false; b.scored = false; b.spin = {};
                b.pos = pos; b.vel = vel; b.speedLimit = length(vel); b.timer = 0; b.progX = pos.x; b.progT = 0;
                home = false; at = -1;
                for (int i = 0; i < int(72 * seconds); ++i) {
                    PlayerInput tmp[2] = {in[0], in[1]};
                    g.step(1.f / 72, tmp);
                    log.insert(log.end(), g.events.begin(), g.events.end());
                    if (b.homing && at < 0) at = i / 72.f;
                    home |= b.state == BallState::Idle;
                }
            };
            std::vector<GameEvent> log;
            bool home; float at;
            fly({1.0f, 1.8f, 0.3f}, {0.2f, 9.f, 0.1f}, 6.f, log, home, at);   // between floor and ceiling, all but upright
            CHECK(home && at > 1.8f && at < 2.6f && !hasEvent(log, EventType::HitPlayer),
                  "a ball bouncing up and down without getting anywhere goes home after 2 s, harmless");
            log.clear();
            fly({-2.0f, 1.5f, 0.f}, {1.7f, 0.f, 0.3f}, 4.f, log, home, at);   // a crawl past the foul line
            CHECK(home && at > 0.9f && at < 1.2f, "a ball crawling under 2 m/s goes home (after a second)");
            log.clear();
            fly({-2.0f, 1.5f, 0.f}, {12.f, 0.5f, 3.f}, 1.2f, log, home, at);   // a real throw: untouched
            CHECK(at < 0, "a throw on its way down the court is left alone");
        }
        {   // a fouled ball keeps its own speed to the wall, not a jump to 12 m/s (2026-10-28)
            PlayerInput in[2]; Game g = makeGame(tris, in);
            Ball& b = g.pl[1].ball;   // orange's ball, knocked back into orange's own zone
            b.state = BallState::Flying; b.instigator = 1; b.rechargePending = false; b.scored = false; b.spin = {};
            b.pos = {5.4f, 0.8f, 0.3f}; b.speedLimit = 6.f; b.vel = normalize(Vec3{0.6f, -1.f, 0.f}) * 6.f;
            b.progX = b.pos.x; b.progT = 0; b.timer = 0;
            float speedAfter = -1;
            for (int i = 0; i < 72 && speedAfter < 0; ++i) {
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                if (hasEvent(g.events, EventType::Foul)) speedAfter = b.speedLimit;
            }
            CHECK(speedAfter > 5.9f && speedAfter < 6.1f, "a fouled ball keeps its own speed");
        }
        {   // a weak throw that never reaches the foul line: drawn home by the same pull
            PlayerInput in[2]; Game g = makeGame(tris, in);
            Ball& b = g.pl[0].ball;
            b.state = BallState::Flying; b.instigator = 0; b.rechargePending = true; b.scored = false; b.spin = {};
            b.pos = {-5.6f, 1.4f, 0.2f}; b.speedLimit = 2.f; b.vel = Vec3{-0.4f, 0.3f, 0.f};
            float home = -1;
            for (int i = 0; i < 72 * 3 && home < 0; ++i) {
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                if (b.state == BallState::Idle) home = i / 72.f;
            }
            CHECK(home > 0 && home < 1.0f, "a weak throw is drawn back home within a second");
        }
    }
    {
        std::printf("[match statistics: throw accuracy is literal, returns count apart (GitHub #14)]\n");
        auto ev = [](EventType t, int p, float v, int ball) { GameEvent e{t, p, -1, {}, v}; e.ball = ball; return e; };
        // what the community server accepts (server/projectarena_relay.py, 0.3.9)
        auto valid = [](const MatchTally& s) {
            return s.onTarget <= s.throws && s.returnHits <= s.hits && s.returnHits <= s.blocks &&
                   s.hits - s.returnHits <= s.onTarget && s.blocks <= s.faced;
        };
        {   // the issue's case: 0 throws, 1 blocks it back, the return hits 0
            StatCounter c;
            c.add(ev(EventType::Throw, 0, 9.f, -1));
            c.add(ev(EventType::ShieldBlock, 1, 0, 0));
            c.add(ev(EventType::HitPlayer, 0, 1.f, 0));
            const MatchTally &a = c.s[0], &b = c.s[1];
            CHECK(a.throws == 1 && a.onTarget == 1 && a.hits == 0 && a.faced == 1, "the thrower: one throw, on target (it was blocked)");
            CHECK(b.throws == 0 && b.onTarget == 0 && b.hits == 1 && b.returnHits == 1 && b.blocks == 1,
                  "the defender: a point from a return, no throw on target");
            CHECK(valid(a) && valid(b), "the server accepts both players' numbers");
        }
        {   // one throw that strikes and then hits: on target once
            StatCounter c;
            c.add(ev(EventType::Throw, 0, 9.f, -1));
            c.add(ev(EventType::Strike, 1, 1.f, 0));
            c.add(ev(EventType::HitPlayer, 1, 0.f, 0));
            CHECK(c.s[0].onTarget == 1 && c.s[0].hits == 1 && c.s[0].strikes == 1 && c.s[0].returnHits == 0 && c.s[1].faced == 1,
                  "a throw that strikes and then hits is on target once");
        }
        {   // KNUCKLE RETURNS: CLASSIC: your own ball off your own guard, juggled, then thrown on by the fist: no attack of
            // anybody's blocked, and the hit is the throw's (the 0.3.33 review)
            StatCounter c;
            c.add(ev(EventType::Throw, 0, 2.f, -1));
            for (int i = 0; i < 10; ++i) c.add(ev(EventType::KnuckleBlock, 0, 4.f, 0));
            c.add(ev(EventType::HitPlayer, 1, 0.f, 0));
            CHECK(c.s[0].blocks == 0 && c.s[0].faced == 0 && c.s[0].hits == 1 && c.s[0].returnHits == 0 && c.s[0].onTarget == 1 &&
                      c.s[1].faced == 1 && valid(c.s[0]) && valid(c.s[1]),
                  "your own ball juggled off your guard: no blocks counted, and its hit is a throw's");
        }
        {   // your own ball hits you: the other player's point, but nobody's shot
            StatCounter c;
            c.add(ev(EventType::Throw, 0, 9.f, -1));
            c.add(ev(EventType::HitPlayer, 0, 1.f, 0));
            CHECK(c.s[1].hits == 0 && c.s[1].onTarget == 0 && c.s[0].onTarget == 0, "an own goal is nobody's hit or throw on target");
        }
        {   // the shot clock's automatic strike belongs to no ball
            StatCounter c;
            c.add(ev(EventType::Throw, 0, 9.f, -1));
            c.add(ev(EventType::Strike, 1, 1.f, -1));
            CHECK(c.s[0].strikes == 1 && c.s[0].onTarget == 0, "an automatic strike counts as a strike, not a throw on target");
        }
        {   // a returned ball blocked back again: the first thrower's throw on target once, then it's a return again
            StatCounter c;
            c.add(ev(EventType::Throw, 0, 9.f, -1));
            c.add(ev(EventType::KnuckleBlock, 1, 9.f, 0));
            c.add(ev(EventType::ShieldBlock, 0, 0, 0));
            c.add(ev(EventType::HitPlayer, 1, 0.f, 0));
            CHECK(c.s[0].onTarget == 1 && c.s[0].hits == 1 && c.s[0].returnHits == 1 && c.s[1].onTarget == 0 && valid(c.s[0]) &&
                  valid(c.s[1]), "a rally of blocks: each throw on target once; the last return scores");
        }
        {   // four players (FOUR CORNERS, 0.3.23, for The Crowd): the one attacking is whoever threw or returned that ball
            StatCounter c;
            c.np = 4;
            c.add(ev(EventType::Throw, 2, 11.f, -1));     // 2 throws its ball
            c.add(ev(EventType::ShieldBlock, 3, 0, 2));   // 3 blocks it: 2's throw on target, now 3's return
            c.add(ev(EventType::HitPlayer, 0, 3.f, 2));   // the return hits 0: 3 scores
            c.add(ev(EventType::Throw, 1, 8.f, -1));      // 1 throws, and strikes 2
            c.add(ev(EventType::Strike, 2, 1.f, 1));
            c.add(ev(EventType::Caught, 1, 0, -1));
            CHECK(c.s[2].throws == 1 && c.s[2].onTarget == 1 && c.s[2].hits == 0 && c.s[2].topSpeed == 11.f,
                  "four players: a blocked throw is on target once, for its thrower");
            CHECK(c.s[3].blocks == 1 && c.s[3].faced == 1 && c.s[3].hits == 1 && c.s[3].returnHits == 1 && c.s[0].faced == 1,
                  "... the blocker's return scores, as theirs, against the one it hit");
            CHECK(c.s[1].strikes == 1 && c.s[1].onTarget == 1 && c.s[2].faced == 1 && c.s[1].catches == 1 && c.s[3].strikes == 0 &&
                  c.s[0].strikes == 0, "... a strike goes to whoever threw that ball (not to player 1 - p)");
            bool ok = true;
            for (int p = 0; p < 4; ++p) ok = ok && valid(c.s[p]);
            CHECK(ok, "... and the server's checks hold for all four");
        }
        {   // real matches: two lively bots for ten minutes; every event behind a point names its ball
            Game g; g.setArena(tris); g.reset(true);
            g.pl[0].isBot = true;
            PlayerInput in[2] = {standing(g, 0), {}};
            std::vector<GameEvent> log;
            run(g, in, 600.f, &log);
            StatCounter c;
            int untagged = 0, points[2] = {0, 0};
            bool ok = true;
            for (const GameEvent& e : log) {
                if (e.type == EventType::RoundStart && (int)e.value <= 1) c = StatCounter{};
                if ((e.type == EventType::HitPlayer || e.type == EventType::ShieldBlock || e.type == EventType::KnuckleBlock) && e.ball < 0)
                    ++untagged;
                if (e.type == EventType::HitPlayer) ++points[(int)e.value & 1];
                c.add(e);
                ok = ok && valid(c.s[0]) && valid(c.s[1]);
            }
            int returns = 0, blocks = 0;
            for (const GameEvent& e : log) blocks += e.type == EventType::ShieldBlock || e.type == EventType::KnuckleBlock;
            for (int p = 0; p < 2; ++p) returns += c.s[p].returnHits;
            std::printf("       (bots: %d + %d points, %d blocks, %d events)\n", points[0], points[1], blocks, (int)log.size());
            CHECK(points[0] + points[1] > 4 && blocks > 2, "(test setup: the bots score and block)");
            CHECK(untagged == 0, "every hit and block names the ball behind it");
            CHECK(ok, "the counts stay acceptable to the server all through ten minutes of bot matches");
        }
    }
    avatarTests(tris);
    testClassicKnuckles(tris);
    testClassicThrow(tris);
    wristMeetsArmTests(tris);
    botTests(tris);
    matchLevelTests(tris);
    stanceTests(tris);
    recordTests(tris);
    trainingTests(tris);
    octagonTests(tris);
    {   // BALL IN FLIGHT (0.3.24; the owner, 2026-11-20: "it's not increasing sound as it gets closer"): how a ball sounds
        std::printf("[BALL IN FLIGHT: hear it coming]\n");
        const Vec3 head{0, 1.6f, 0}, right{1, 0, 0};   // (facing -Z)
        const FlightParams far = flightParams({0, 1.5f, -12}, {0, 0, 11}, head, right), mid = flightParams({0, 1.5f, -6}, {0, 0, 11}, head, right),
                           close = flightParams({0, 1.5f, -1.5f}, {0, 0, 11}, head, right);
        CHECK(far.gain > 0.1f && mid.gain > far.gain * 1.5f && close.gain > mid.gain * 1.5f && close.bright > mid.bright && mid.bright > far.bright,
              "a ball coming at you: louder and brighter the nearer it is (heard from across the court)");
        const FlightParams past = flightParams({-2.f, 1.5f, -6}, {0, 0, 11}, head, right);
        CHECK(past.gain < mid.gain * 0.6f && past.pan < -0.2f && mid.pan > -0.05f && mid.pan < 0.05f,
              "one that will pass 2 m to your left: quieter than one at you, and on your left");
        const FlightParams away = flightParams({0, 1.5f, -6}, {0, 0, -11}, head, right), slow = flightParams({0, 1.5f, -6}, {0, 0, 4}, head, right);
        CHECK(away.gain < 0.01f && slow.pitch < mid.pitch && mid.pitch > 1.3f,
              "going away: silent; the hum rises with how fast it comes at you");
        FlightSynth syn;
        syn.want = close;
        std::vector<float> buf(48000 / 10 * 2, 0.f);
        syn.render(buf.data(), 48000 / 10, 1.f);
        float peak = 0, rms = 0;
        bool finite = true;
        for (float x : buf) { peak = std::max(peak, std::fabs(x)); rms += x * x; finite &= std::isfinite(x); }
        rms = std::sqrt(rms / buf.size());
        FlightSynth off;
        std::vector<float> quiet(48000 / 10 * 2, 0.f);
        off.render(quiet.data(), 48000 / 10, 0.f);
        float q = 0;
        for (float x : quiet) q = std::max(q, std::fabs(x));
        char msg[160];
        // (heard: over -40 dB at 1.5 m, about 10 dB over the arena ambience; the late swish since 0.3.27, quieter than B)
        std::snprintf(msg, sizeof msg, "the sound: heard, never past full scale (peak %.2f, loudness %.3f); BALL SOUND off: silent", peak, rms);
        CHECK(finite && rms > 0.01f && peak < 0.95f && q == 0.f, msg);
        // 0.3.27 (the owner, 2026-11-28: "i liked late swish"): every style sound and safe; the game's comes up late
        auto loud = [&](int style, const FlightParams& f) {
            FlightSynth s;
            s.style = style;
            s.want = f;
            std::vector<float> b(48000 / 5 * 2, 0.f);
            s.render(b.data(), 48000 / 5, 1.f);
            double acc = 0;
            bool ok = true;
            for (size_t i = b.size() / 2; i < b.size(); ++i) { acc += b[i] * b[i]; ok &= std::isfinite(b[i]) && std::fabs(b[i]) < 0.95f; }
            return ok ? (float)std::sqrt(acc / (b.size() / 2)) : -1.f;   // (after 0.1 s: settled)
        };
        bool every = true;
        for (int s = 0; s < kFlightStyleCount; ++s) every &= loud(s, close) > 0.005f && loud(s, far) >= 0.f;
        CHECK(every, "every ball sound (the first .. G): heard close up, never past full scale");
        const float gMid = loud(kFlightStyle, mid), gClose = loud(kFlightStyle, close), bMid = loud(2, mid), bClose = loud(2, close);
        std::snprintf(msg, sizeof msg, "LATE SWISH (the game's): quieter than B at 6 m by more than at 1.5 m (%.1f dB vs %.1f dB under)",
                      20 * std::log10(bMid / std::max(gMid, 1e-6f)), 20 * std::log10(bClose / std::max(gClose, 1e-6f)));
        CHECK(kFlightStyle == 7 && gClose > 0.f && gMid * 3.f < bMid && gClose * 3.f > bClose * 0.75f, msg);
    }
    {   // SOUND LEVELS (0.3.27; the owner, 2026-11-28: "the shield sound is also loudly pronounced"; "16db down"; "my ball
        // throwing sound was too loud now"; "Make them both the same including the return ball sound"; 6 dB near to far
        // as in their recording of another game; "the ball sounds need to be slightly louder maybe by a couple db"; "the
        // ball spawn sound is also louder than i want"; watching the lobby's bots, "make them match", "meet in the middle")
        std::printf("[SOUND LEVELS: a ball's sounds alike, whoever's; 6 dB from your end to the far end]\n");
        const float near = 20 * std::log10(eventLevel("ShieldBreak", 0.5f, false));
        bool same = near < -13.5f && near > -14.5f;
        for (const char* k : {"ThrowSlow", "ThrowMed", "ThrowFast", "ThrowFull", "ThrowFail", "ShieldBlock", "ShieldBreak", "Strike"})
            same &= eventLevel(k, 0.4f, false) == eventLevel("ShieldBreak", 0.5f, false) &&
                    std::fabs(20 * std::log10(eventLevel(k, 13.f, false) / eventLevel(k, 0.4f, false)) + 6.f) < 0.1f;
        CHECK(same, "playing: throws (and one that fails), shield blocks and breaks and strikes 14 dB down at your end, 6 dB under that at the far end (whoever's)");
        const float travel = 20 * std::log10(eventLevel("Bounce", 0.5f, false)), back = eventLevel("Returned", 2.8f, false), far = eventLevel("Returned", 15.8f, false);
        CHECK(travel < -5.5f && travel > -6.5f && std::fabs(20 * std::log10(far / eventLevel("Bounce", 0.5f, false)) + 6.f) < 0.1f &&
              back < eventLevel("Bounce", 0.5f, false) && back > far * 1.4f && back < eventGain(2.8f) && far > eventGain(15.8f) * 1.3f,
              "playing: bounces and the return 6 dB down near you, 6 dB under that at the far end: the bot's at the wall behind you 2 dB under, yours 16 m off 6 dB");
        const float spawn = 20 * std::log10(eventLevel("Spawn", 1.f, false));
        CHECK(spawn < -9.5f && spawn > -10.5f && eventLevel("SpawnRise", 1.45f, false) < eventLevel("Spawn", 1.f, false) &&
              std::fabs(20 * std::log10(eventLevel("Spawn", 13.f, false) / eventLevel("Spawn", 1.f, false)) + 6.f) < 0.1f,
              "playing: your new ball's sounds 10 dB down at your spot, the bot's 6 dB under that");
        CHECK(eventLevel("Caught", 0.3f, false) == 1.f && eventLevel("Grab", 0.3f, false) == 1.f && eventLevel("HitPlayerSelf", 0.2f, false) == 1.f &&
              eventLevel("Caught", 13.f, false) == eventGain(13.f),
              "your catches, grabs and the hits on you by distance, as they were");
        CHECK(eventGain(0.5f) == 1.f && std::fabs(eventGain(9.f) - 0.2f) < 1e-4f && eventGain(30.f) == 0.15f,
              "nearer, louder: all of it within a metre, a fifth at 9 m, never under 0.15");
        bool alike = true;
        for (const char* k : {"ThrowFast", "ThrowFail", "ShieldBlock", "ShieldBreak", "Strike"})
            alike &= std::fabs(20 * std::log10(eventLevel(k, 6.f, true) / eventGain(6.f)) + 8.f) < 0.1f;
        CHECK(alike && eventLevel("Caught", 6.f, true) == eventGain(6.f) && eventLevel("Returned", 6.f, true) == eventGain(6.f),
              "watching (the lobby's bots, spectating): by distance, both players' throws, shields and strikes 8 dB down; the rest as they were");
        // WARMER: the game's sounds through a high shelf; your new ball's clips deeper and softer
        char msg[160];
        auto tone = [](float hz, int n) { std::vector<float> s(n * 2); for (int i = 0; i < n; ++i) s[2 * i] = s[2 * i + 1] = std::sin(6.2831853f * hz * i / 48000.f) * 0.5f; return s; };
        auto rmsDb = [](const std::vector<float>& s, size_t from) { double a = 0; for (size_t i = from; i < s.size(); ++i) a += s[i] * s[i]; return 20 * std::log10(std::sqrt(a / (s.size() - from)) + 1e-12); };
        std::vector<float> lo = tone(150.f, 9600), hi = tone(8000.f, 9600);
        const double loIn = rmsDb(lo, 4800), hiIn = rmsDb(hi, 4800);
        HighShelf w1, w2;
        w1.set(kWarmHz, kWarmDb);
        w2.set(kWarmHz, kWarmDb);
        w1.run(lo.data(), 9600);
        w2.run(hi.data(), 9600);
        const double loDb = rmsDb(lo, 4800) - loIn, hiDb = rmsDb(hi, 4800) - hiIn;
        std::snprintf(msg, sizeof msg, "WARMER: the game's sounds 6 dB down above 2 kHz (8 kHz: %.1f dB), the low end as it was (150 Hz: %.1f dB)", hiDb, loDb);
        CHECK(std::fabs(hiDb - kWarmDb) < 0.5 && std::fabs(loDb) < 0.3, msg);
        std::vector<float> sp = tone(500.f, 4800);
        warmClip(sp, 2);
        int ups = 0;
        for (size_t i = 2; i < sp.size(); i += 2) ups += sp[i - 2] < 0.f && sp[i] >= 0.f;
        const float hz = ups / (sp.size() / 2 / 48000.f);
        std::snprintf(msg, sizeof msg, "your new ball's clip deeper and softer: a 500 Hz tone at %.0f Hz, a quarter longer", hz);
        CHECK(sp.size() / 2 >= 5990 && sp.size() / 2 <= 6010 && hz > 390.f && hz < 410.f, msg);
    }
    {   // THE BALL'S WEIGHT, HEARD (0.3.30; the owner, 2026-12-12: "deeper, echoeyier"): with no shape the mixer plays
        // every clip exactly as before; a shape lower (12 semitones: an octave, twice as long), softer and into the arena
        // echo; the swell low and short; a ball's shape by how far it has grown
        std::printf("[THE BALL'S WEIGHT, HEARD: deeper, softer, echoing as it grows]\n");
        char msg[200];
        auto oldMix = [](const std::vector<float>& s, int ch, bool loop, size_t& pos, float gl, float gr, float dk, float* out, int frames) {
            for (int32_t f = 0; f < frames; ++f) {   // (Audio::mix's loop to 0.3.29, word for word)
                size_t frameCount = s.size() / ch;
                if (pos >= frameCount) { if (loop) pos = 0; else break; }
                float l, r;
                if (ch == 2) { l = s[pos * 2]; r = s[pos * 2 + 1]; }
                else l = r = s[pos];
                out[f * 2] += l * gl * dk;
                out[f * 2 + 1] += r * gr * dk;
                ++pos;
            }
        };
        uint32_t seed = 12345;
        auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return (float)(int32_t)seed * (1.f / 2147483648.f); };
        bool same = true;
        for (int ch = 1; ch <= 2; ++ch)
            for (int loop = 0; loop < 2; ++loop) {
                std::vector<float> clip(3001 * ch);
                for (float& x : clip) x = rnd() * 0.7f;
                std::vector<float> was(1000 * 2), now(1000 * 2), send(1000 * 2, 0.f);
                for (size_t i = 0; i < was.size(); ++i) was[i] = now[i] = rnd() * 0.1f;   // (other sounds in the block)
                size_t pw = 0, pn = 0;
                VoiceShape vs = voiceShape(SoundShape{});
                same &= vs.plain;
                for (int blk = 0; blk < 5; ++blk) {
                    const int frames = blk == 2 ? 777 : 1000;
                    oldMix(clip, ch, loop != 0, pw, 0.61f, 0.43f, 0.32f, was.data(), frames);
                    same &= !mixVoice(clip.data(), clip.size() / ch, ch, loop != 0, pn, vs, 0.61f, 0.43f, 0.32f, now.data(), send.data(), frames);
                }
                same &= pw == pn && std::memcmp(was.data(), now.data(), was.size() * sizeof(float)) == 0;
                for (float x : send) same &= x == 0.f;
                ArenaEcho idle;
                idle.prepare();
                idle.run(send.data(), now.data(), 1000, false);
                same &= idle.idle() && std::memcmp(was.data(), now.data(), was.size() * sizeof(float)) == 0;
            }
        CHECK(same, "no shape (BALL SOUND BY SIZE off, and every sound not a ball's): each clip mixed bit for bit as before; nothing sent, the echo idle");
        // lower: 12 semitones down, a 1 kHz tone at 500 Hz and twice as long
        std::vector<float> tone(4800);
        for (int i = 0; i < 4800; ++i) tone[i] = 0.5f * std::sin(6.2831853f * 1000.f * i / 48000.f);
        SoundShape oct;
        oct.semitones = -12.f;
        VoiceShape vo = voiceShape(oct);
        std::vector<float> out(12000 * 2, 0.f);
        size_t pos = 0;
        mixVoice(tone.data(), tone.size(), 1, false, pos, vo, 1.f, 1.f, 1.f, out.data(), nullptr, 12000);
        size_t len = 0;
        int ups = 0;
        size_t first = 0, last = 0;
        for (size_t i = 1; i < 12000; ++i) {
            if (out[i * 2] != 0.f) len = i + 1;
            if (out[(i - 1) * 2] < 0.f && out[i * 2] >= 0.f) { if (!ups) first = i; last = i; ++ups; }
        }
        const double hz = ups > 1 ? (ups - 1) * 48000.0 / double(last - first) : 0.0;
        std::snprintf(msg, sizeof msg, "12 semitones down: a 1 kHz tone at %.1f Hz, %.3f s long (0.1 s as recorded); 5 down: played at %.4f", hz,
                      len / 48000.0, semitoneRate(-5.f));
        CHECK(std::fabs(hz - 500.0) < 2.0 && len >= 9590 && len <= 9610 && pos >= 4800 && vo.rate == 0.5f &&
              std::fabs(semitoneRate(-5.f) - 0.7492f) < 1e-3f, msg);
        // softer: the largest ball's 0.6 takes the top off and leaves the low end
        auto through = [](float f, const SoundShape& sh) {   // (dB: a tone through the shape, once settled)
            std::vector<float> t(9600), o(9600 * 2, 0.f);
            for (int i = 0; i < 9600; ++i) t[i] = 0.5f * std::sin(6.2831853f * f * i / 48000.f);
            VoiceShape v = voiceShape(sh);
            size_t p = 0;
            mixVoice(t.data(), t.size(), 1, false, p, v, 1.f, 1.f, 1.f, o.data(), nullptr, 9600);
            double ai = 0, ao = 0;
            for (int i = 4800; i < 9600; ++i) { ai += t[i] * t[i]; ao += o[i * 2] * o[i * 2]; }
            return 10 * std::log10(ao / ai);
        };
        SoundShape soft;
        soft.soften = 0.6f;
        const double hiDb = through(6000.f, soft), loDb = through(150.f, soft);
        std::snprintf(msg, sizeof msg, "softer (0.6, the largest ball's): 6 kHz %.1f dB, 150 Hz %.2f dB", hiDb, loDb);
        CHECK(hiDb < -5.0 && loDb > -0.3, msg);
        // the arena echo: an impulse on the left comes back on the left at 105 ms, then on the right at about 229 ms,
        // quieter; gone, and the echo idle (silent, not run), 2 s after the last send
        ArenaEcho ec;
        ec.prepare();
        const int blocks = 48000 * 3 / 480;
        std::vector<float> ein(48000 * 3 * 2, 0.f), eout(48000 * 3 * 2, 0.f);
        ein[0] = 1.f;
        bool idleAt = false;
        for (int b = 0; b < blocks; ++b) {
            ec.run(ein.data() + b * 960, eout.data() + b * 960, 480, b == 0);
            if (b * 480 >= 48000 * 2 + 960 && !idleAt) idleAt = ec.idle();
        }
        size_t peakAt = 0;
        double lFirst = 0, rFirst = 0, before = 0, late = 0, after = 0;
        float peak = 0;
        bool finite = true, rEarly = false;
        for (size_t i = 0; i < eout.size() / 2; ++i) {
            const float l = eout[i * 2], r = eout[i * 2 + 1];
            finite &= std::isfinite(l) && std::isfinite(r);
            if (std::fabs(l) > peak) { peak = std::fabs(l); peakAt = i; }
            if (i < 5040) before += l * l + r * r;
            if (i >= 5040 && i < 6040) lFirst += l * l;
            if (i < 10900 && r != 0.f) rEarly = true;   // (the right: nothing before its first return)
            if (i >= 10900 && i < 11900) rFirst += r * r;
            if (i >= 48000 + 24000 && i < 96000) late += l * l + r * r;
            if (i >= 96000 + 960) after += std::fabs(l) + std::fabs(r);
        }
        std::snprintf(msg, sizeof msg, "the arena echo: back on the left at %.1f ms, the right's first return %.1f dB under it, %.0f dB down by 1.5 s; "
                      "silent and idle after 2 s", peakAt / 48.0, 10 * std::log10(rFirst / std::max(lFirst, 1e-30)),
                      10 * std::log10(std::max(late, 1e-30) / std::max(lFirst, 1e-30)));
        CHECK(finite && before == 0 && peakAt >= 5040 && peakAt < 5060 && peak < 0.3f && !rEarly && rFirst > 0 && rFirst < lFirst * 0.25 &&
              late < lFirst * 1e-4 && after == 0 && idleAt, msg);
        // a voice's send goes to the echo; its own sound as without one
        {
            SoundShape e1;
            e1.echo = 0.5f;
            VoiceShape ve = voiceShape(e1);
            std::vector<float> o(4800 * 2, 0.f), se(4800 * 2, 0.f);
            size_t p = 0;
            const bool sent = mixVoice(tone.data(), tone.size(), 1, false, p, ve, 0.8f, 0.6f, 1.f, o.data(), se.data(), 4800);
            bool ok = sent && !ve.plain && ve.rate == 1.f;
            for (int i = 0; i < 4800; ++i)
                ok &= std::fabs(o[i * 2] - tone[i] * 0.8f) < 1e-6f && std::fabs(o[i * 2 + 1] - tone[i] * 0.6f) < 1e-6f &&
                      std::fabs(se[i * 2] - o[i * 2] * 0.5f) < 1e-6f && std::fabs(se[i * 2 + 1] - o[i * 2 + 1] * 0.5f) < 1e-6f;
            CHECK(ok, "an echo send alone: the sound as it was, half of it (each side as panned) to the arena echo");
        }
        // THE SWELL: short and low, deeper and longer the bigger the ball
        auto spectrum = [](const std::vector<float>& x, float lo, float hi, double& centroid) {   // (its energy's share lo..hi Hz)
            double in = 0, all = 0, wsum = 0;
            for (float f = 20.f; f <= 4000.f; f += 5.f) {   // (Goertzel, 5 Hz apart)
                const double c = 2 * std::cos(2 * 3.14159265358979 * f / 48000.0);
                double s1 = 0, s2 = 0;
                for (float v : x) { const double s0 = v + c * s1 - s2; s2 = s1; s1 = s0; }
                const double pw = s1 * s1 + s2 * s2 - c * s1 * s2;
                all += pw;
                wsum += pw * f;
                if (f >= lo && f <= hi) in += pw;
            }
            centroid = wsum / all;
            return in / all;
        };
        std::vector<float> sw0, sw1;
        makeSwell(0.f, sw0);
        makeSwell(1.f, sw1);
        float p0 = 0, p1 = 0;
        bool swFinite = true;
        for (float x : sw0) { p0 = std::max(p0, std::fabs(x)); swFinite &= std::isfinite(x); }
        for (float x : sw1) { p1 = std::max(p1, std::fabs(x)); swFinite &= std::isfinite(x); }
        double c0 = 0, c1 = 0;
        const double b0 = spectrum(sw0, 90.f, 330.f, c0), b1 = spectrum(sw1, 90.f, 330.f, c1);
        std::snprintf(msg, sizeof msg, "the swell: %.2f s and %.2f s long, %.0f%% and %.0f%% of it at 90-330 Hz (its middle %.0f Hz, %.0f Hz at the largest)",
                      sw0.size() / 48000.0, sw1.size() / 48000.0, b0 * 100, b1 * 100, c0, c1);
        CHECK(swFinite && sw0.size() == 17280 && sw1.size() == 24000 && std::fabs(p0 - 0.35f) < 1e-3f && std::fabs(p1 - 0.45f) < 1e-3f &&
              b0 > 0.8 && b1 > 0.8 && c1 < c0 && c0 < 300.0 && std::fabs(sw0.back()) < 1e-4f && std::fabs(sw1.back()) < 1e-4f && sw0.front() == 0.f, msg);
        // a ball's shape by how far it has grown: none at the start, all of it at the largest the rules allow (BALL
        // GROWTH QUARTER's largest too); WEIGHT: HEAVY lower and softer
        Game g;
        const float most = g.strikeScale(g.tun.maxStrikes);
        const SoundShape s0 = ballSoundShape(grownShare(g.strikeScale(0), most), false), s1 = ballSoundShape(grownShare(most, most), false),
                         h1 = ballSoundShape(1.f, true), h0 = ballSoundShape(0.f, true);
        const float mid = grownShare(g.strikeScale(4), most);
        Game q;
        q.tun.ballGrowth = 1;
        Game none;
        none.tun.ballGrowth = 0;
        const float qMost = q.strikeScale(q.tun.maxStrikes);
        CHECK(s0.semitones == 0.f && s0.soften == 0.f && std::fabs(s0.echo - 0.15f) < 1e-6f && s1.semitones == -5.f && std::fabs(s1.soften - 0.6f) < 1e-6f &&
              std::fabs(s1.echo - 0.6f) < 1e-6f && h1.semitones == -6.5f && std::fabs(h1.soften - 0.75f) < 1e-6f && h0.semitones == -1.5f &&
              std::fabs(h0.soften - 0.15f) < 1e-6f && mid > 0.5f && mid < 0.6f && grownShare(qMost, qMost) == 1.f && qMost < 1.5f &&
              grownShare(none.strikeScale(none.tun.maxStrikes), none.strikeScale(none.tun.maxStrikes)) == 0.f,
              "a ball's shape: as recorded with an echo at the start, 5 semitones lower, softer (0.6) and more echo (0.6) at the largest (BALL GROWTH's largest); HEAVY 1.5 lower, 0.15 softer");
        // BALL SOUND: CLASSIC DEEP (0.3.33): 4 semitones lower from the start, 6.5 at the largest, softer, more echo
        const SoundShape cd0 = classicSoundShape(0.f, false), cd1 = classicSoundShape(1.f, false);
        CHECK(cd0.semitones == -4.f && std::fabs(cd0.soften - 0.25f) < 1e-6f && std::fabs(cd0.echo - 0.25f) < 1e-6f &&
                  cd1.semitones == -6.5f && std::fabs(cd1.soften - 0.55f) < 1e-6f && std::fabs(cd1.echo - 0.475f) < 1e-6f &&
                  !voiceShape(cd0).plain && voiceShape(cd0).rate < 0.8f,
              "BALL SOUND: CLASSIC DEEP: 4 semitones lower from the start, 6.5 at the largest, softer and with more echo");
    }
    {   // NEW BOT (0.3.23; the owner, 2026-11-20: "hosts may not want it to change so we need a push to change button"):
        // the bot's stance comes from botLook: the same every match until a new one; beginners an open one
        std::printf("[NEW BOT: a stance until a new one]\n");
        auto stanceAfter = [&](uint32_t look, int level, int matches) {
            Game g; g.setArena(tris); g.tun.botLevel = level; g.botLook = look; g.reset(true);
            std::vector<int> seen;
            for (int m = 0; m < matches; ++m) {
                g.resetWithBots(2);   // (a new match: the stance is picked again)
                PlayerInput in[2] = {standing(g, 0), {}};
                run(g, in, 0.3f);
                seen.push_back(g.pl[1].botStance);
            }
            return seen;
        };
        const std::vector<int> kept = stanceAfter(0xC0FFEEu, 3, 4);
        bool same = kept[0] >= 0;
        for (int s : kept) same &= s == kept[0];
        CHECK(same, "the bot keeps its stance match after match (the same botLook)");
        bool open = true;
        int kinds = 0;
        unsigned seenMask = 0;
        for (uint32_t look = 1; look <= 40; ++look) {
            const int s = stanceAfter(look * 7919u, 3, 1)[0];
            if (s >= 0 && s < kBotStances && !((seenMask >> s) & 1u)) { seenMask |= 1u << s; ++kinds; }
            const int r = stanceAfter(look * 7919u, 0, 1)[0];   // (ROOKIE: no guard)
            open &= r == STANCE_KITTEN || r == STANCE_RELAXED || r == STANCE_MONKEY;
        }
        char msg[112];
        std::snprintf(msg, sizeof msg, "NEW BOT's other looks bring other stances (%d of %d over 40), a ROOKIE only open ones", kinds, kBotStances);
        CHECK(kinds >= 5 && open, msg);
        Game four; four.botLook = 0xC0FFEEu;
        bool differ = false;
        for (int p = 1; p < 4; ++p) differ |= four.botStanceFor(p, 3.f) != four.botStanceFor(0, 3.f);
        CHECK(differ && four.botStanceFor(1, 3.f) == four.botStanceFor(1, 3.f), "four-player bots: each corner a stance of its own");
    }
    {   // the slap shot (owner, 2026-10-29): the stronger bots send a caught ball straight back; the beginners never do
        std::printf("[bots: the slap shot]\n");
        int slaps[2] = {0, 0}, catches[2] = {0, 0}, shaped = 0;   // (shaped: UNBEATABLE's slaps curved or off a wall)
        for (int k = 0; k < 2; ++k) {
            Game g; g.setArena(tris); g.tun.botLevel = k ? kBotLevels - 1 : 0; g.tun.basicMatchTime = 0; g.tun.meetTime = 0;
            g.resetWithBots(3u);
            PlayerInput in[2];
            float caughtAt[2] = {-9, -9};
            for (int i = 0; i < 72 * 180; ++i) {
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                for (const GameEvent& e : g.events) {
                    if (e.player < 0 || e.player > 1) continue;
                    if (e.type == EventType::Caught) { caughtAt[e.player] = g.now; ++catches[k]; }
                    if (e.type == EventType::Throw && g.now - caughtAt[e.player] < 0.6f) {
                        ++slaps[k];
                        const Ball& b = g.pl[e.player].ball;
                        const Vec3 to = normalize(g.chestPoint(1 - e.player) - b.pos), v = normalize(b.vel);
                        if (k && (length(b.spin) > 3.f || dot(normalize(Vec3{to.x, 0, to.z}), normalize(Vec3{v.x, 0, v.z})) < 0.96f)) ++shaped;
                    }
                }
            }
        }
        std::printf("       ROOKIE: %d catches, %d slap shots; UNBEATABLE: %d catches, %d slap shots (%d curved or off a wall)\n", catches[0],
                    slaps[0], catches[1], slaps[1], shaped);
        // (a shape only when its trial flight would score; against itself, with the knuckle guards on the fist (2026-11-17),
        // it catches and slaps more, the shaped ones as many as before (2), the rest straight: 1 in 5 became 1 in 11)
        CHECK(shaped * 12 >= slaps[1] && shaped >= 2, "UNBEATABLE's slaps curve and bank too (planned while its ball comes back)");
        CHECK(slaps[0] == 0 && catches[1] > 4 && slaps[1] * 3 >= catches[1], "UNBEATABLE often sends its caught ball straight back; ROOKIE never");
    }
    {   // the attack plan (testers, 2026-10-30): CHAMPION and UNBEATABLE go for strikes, left and right of the ring in turn,
        // one throw in seven at the player; holding 3 strikes (a big, fast ball), nearly every throw at the player
        std::printf("[bots: the attack plan]\n");
        // (and every shape of throw, testers 2026-10-30: curved, off the walls, curved off the walls, off the floor)
        int shapes[6] = {0, 0, 0, 0, 0, 0}, landedCurved = 0, landedBounced = 0, landedBoth = 0;
        for (int adv = 0; adv < 2; ++adv) {
            Game g; g.setArena(tris); g.tun.advanced = adv; g.tun.botPlay = adv; g.tun.basicMatchTime = 0; g.tun.meetTime = 0;
            // (0.3.30's rules, the counts' own: on the STANDARD from 0.3.31 BANK and CURVE ASSIST turn its banks and curves
            // toward the player too, so fewer of its throws are strikes and more hit; Advanced, 4 minutes: 6 strikes,
            // 0.42 m out, 13 hits)
            rules0330(g.tun);
            g.tun.botLevel = kBotLevels - 1; g.reset(true);   // (timed with the BRAWLER, rounds with the DUELLIST)
            g.tun.botIdle = false;   // (BOT IDLE MOTION off: these counts come from fixed seeds; with it each level measures the same: PA_BOT_MEASURE)
            PlayerInput in[2] = {standing(g, 0), {}};
            bool thrownCurved = false;
            int throwsCold = 0, atCold = 0, throwsHot = 0, atHot = 0, strikes = 0, onSide = 0, sides[2] = {0, 0}, hits = 0;
            float outSum = 0;   // (how far out from the ring's middle its strikes cross)
            // (12 minutes, 2026-12-19: in 4 its few strikes' spread was a matter of chance: Advanced 0.52 m from 14 when
            // returns took their aim at the head; 0.60 m from 42 in 12)
            for (int i = 0; i < 72 * 720; ++i) {
                in[0].buttonA = g.match == MatchState::MatchSummary || g.match == MatchState::RoundSummary;
                const int held = g.strikesHeld(1);
                PlayerInput tmp[2] = {in[0], in[1]};
                g.step(1.f / 72, tmp);
                for (const GameEvent& e : g.events) {
                    if (e.type == EventType::Throw && e.player == 1) {
                        ++shapes[std::max(0, std::min(5, g.pl[1].botStyle))];
                        thrownCurved = length(g.pl[1].ball.spin) > 3.f;   // (as it leaves the hand: spin fades in flight)
                        if (held >= 3) { ++throwsHot; atHot += g.pl[1].botIntent == 1; }
                        else { ++throwsCold; atCold += g.pl[1].botIntent == 1; }
                    }
                    if (e.type == EventType::Strike && e.player == 0 && e.ball == 1) {   // (not the shot clock's)
                        const float side = e.pos.z - g.strikeZoneCenter(0).z;
                        onSide += side * g.pl[1].botStrikeSide < 0;   // (the side it meant: flipped for the next one as it threw)
                        sides[side > 0] += 1;
                        outSum += std::fabs(side);
                        ++strikes;
                    }
                    hits += e.type == EventType::HitPlayer && e.player == 0;
                    if ((e.type == EventType::HitPlayer && e.player == 0) || (e.type == EventType::Strike && e.player == 0 && e.ball == 1)) {
                        const Ball& b = g.pl[1].ball;
                        const bool curved = thrownCurved, bounced = b.bounces > 0;
                        landedCurved += curved; landedBounced += bounced; landedBoth += curved && bounced;
                    }
                }
            }
            const char* mode = adv ? "Advanced" : "Basic";
            std::printf("       %s: %d throws under 3 strikes (%d at the player), %d at 3 (%d at the player); %d strikes (%d / %d each side, %d where it meant, %.2f m out on average), %d hits\n",
                        mode, throwsCold, atCold, throwsHot, atHot, strikes, sides[0], sides[1], onSide, outSum / std::max(1, strikes), hits);
            char msg[112];
            // (STRIKE BY TOUCH: toward the edge of what counts, as far from the body as it can, 0.68 m with a new ball;
            // 0.42 m before, the owner's option 1, 2026-11-27)
            std::snprintf(msg, sizeof msg, "%s: its strikes cross out toward the ring's edge (more than 0.55 m from its middle)", mode);
            CHECK(strikes > 6 && outSum / strikes > 0.55f, msg);
            if (!adv) {
                std::snprintf(msg, sizeof msg, "%s: under 3 strikes it goes for strikes, about one throw in seven at the player", mode);
                CHECK(throwsCold > 20 && atCold * 20 >= throwsCold && atCold * 4 <= throwsCold && strikes * 2 >= throwsCold - atCold, msg);
                std::snprintf(msg, sizeof msg, "%s: its strikes go left and right of the ring in turn", mode);
                // (where it meant: 35 of 37 with the walls to 0.3.29, 32 of 37 with LIVELY WALLS, 0.3.30: a strike off a side
                // wall keeps more of its speed and angle)
                CHECK(strikes > 10 && onSide * 20 >= strikes * 17 && sides[0] * 3 >= strikes && sides[1] * 3 >= strikes, msg);
                std::snprintf(msg, sizeof msg, "%s: holding 3 strikes, nearly every throw is at the player, and hits", mode);
                CHECK(throwsHot > 5 && atHot * 10 >= throwsHot * 7 && hits > 5, msg);
            } else {   // (BOT STYLES, 2026-11-17: ADVANCED's duellist, first to 4 points, goes at you more, and at once when
                       // you have no shield; its strikes still alternate)
                // (a fifth, not a quarter, since STRIKE BY TOUCH's 10 cm to spare, 2026-11-26: its own strikes land
                // sooner, so fewer throws come before its third; measured 9 of 37 at the player)
                std::snprintf(msg, sizeof msg, "%s (the duellist): under 3 strikes a fifth to three quarters of its throws at the player", mode);
                CHECK(throwsCold > 20 && atCold * 5 >= throwsCold && atCold * 4 <= throwsCold * 3, msg);
                // (four in five where it meant, not nine in ten, since its strikes aim at the edge of what counts,
                // 2026-11-27: a bank off the far wall now and then comes through the ring's other side; measured 17 of 20.
                // Two in three since SPEKKIOCT's shapes, 2026-12-01: more banks and curved banks at a person, more of
                // them through the other side; measured 12 of 18, 10 and 8 each side)
                std::snprintf(msg, sizeof msg, "%s: its strikes go left and right of the ring in turn", mode);
                CHECK(strikes > 6 && onSide * 3 >= strikes * 2 && sides[0] * 4 >= strikes && sides[1] * 4 >= strikes, msg);
                std::snprintf(msg, sizeof msg, "%s: holding 3 strikes, nearly every throw is at the player, and it hits", mode);
                CHECK(atHot * 10 >= throwsHot * 7 && hits > 10, msg);
            }
        }
        std::printf("       shapes thrown: %d straight, %d curved, %d off a wall, %d curved off a wall, %d off the floor, %d lobs off the "
                    "ceiling; points and strikes: %d curved, %d off a wall, the floor or the ceiling, %d both\n",
                    shapes[0], shapes[1], shapes[2], shapes[3], shapes[4], shapes[5], landedCurved, landedBounced, landedBoth);
        // (lobs off the ceiling at a person: the owner, 2026-12-01, "ceiling lobs or floor bounces too")
        CHECK(shapes[0] > 0 && shapes[1] > 0 && shapes[2] > 0 && shapes[3] > 0 && shapes[4] > 0 && shapes[5] > 0, "it throws every shape");
        // (SPEKKIOCT, 2026-12-01: "way less frequency on the straight shots"; at a person a tenth straight: measured 14 of
        // 134 with the lobs; it was 55 of 137)
        const int allShapes = shapes[0] + shapes[1] + shapes[2] + shapes[3] + shapes[4] + shapes[5];
        CHECK(allShapes > 50 && shapes[0] * 5 < allShapes, "at a person, under one throw in five straight");
        CHECK(landedCurved > 5 && landedBounced > 5 && landedBoth > 0, "and they land: curves, banks, curves off the walls");
    }
    std::printf("[HOST HANDOFF: a match taken over goes on from where it was (0.3.13)]\n");
    {
        Game g;
        g.tun.advanced = false;
        g.resetWithBots(3u);
        PlayerInput in[kMaxPlayers];
        for (int i = 0; i < 90 * 20 && g.match != MatchState::InProgress; ++i) g.step(1.f / 90.f, in);
        g.pl[0].score = 5; g.pl[1].score = 4;
        g.serve(0, g.tun.start[0] + Vec3{0, 1.3f, 0}, Vec3{0, 0, 1}, 8.f, {}, false);
        const float clock = g.roundClock;
        const bool flying = g.pl[0].ball.state == BallState::Flying;
        g.resumeAfterHandoff();
        CHECK(flying && g.pl[0].ball.state == BallState::Spawning, "a ball in the air goes back to its thrower");
        CHECK(g.match == MatchState::Countdown && g.pl[0].score == 5 && g.pl[1].score == 4 && g.roundClock == clock,
              "a match being played counts down again, the score and the clock as they were");
        for (int i = 0; i < 90 * 6 && g.match == MatchState::Countdown; ++i) g.step(1.f / 90.f, in);
        CHECK(g.match == MatchState::InProgress && g.pl[0].score == 5 && g.roundClock <= clock && g.roundClock > clock - 1.f,
              "then it plays on: nothing reset");
    }
    std::printf("[READY UP: a room for four starts when every person in it pressed A (0.3.14)]\n");
    for (int room = 1; room <= 2; ++room) {   // FOUR CORNERS and FIREBALL BLITZ: two people, two bots
        Game g;
        g.tun.experimental = true; g.tun.expRoom = room; g.tun.players = 4;
        if (room == ROOM_BLITZ) g.useArena(ARENA_OCTAGON, {});
        g.tun.readyUp = true;
        g.resetWithBots(0xCu);
        PlayerInput in[kMaxPlayers];
        auto run = [&](float secs, bool a0, bool a1) {
            for (int i = 0; i < (int)(secs * 90); ++i) {
                for (int p = 0; p < 2; ++p) {
                    in[p] = PlayerInput(); in[p].headTracked = true;
                    in[p].head = {Quat{}, g.tun.start[p] + Vec3{0, 1.6f, 0}};
                    in[p].buttonA = p == 0 ? a0 : a1;
                }
                g.step(1.f / 90.f, in);
            }
        };
        run(3.f, false, false);
        const bool waited = g.match == MatchState::WaitingForPlayers;
        run(0.2f, true, false);
        run(3.f, false, false);
        const bool waitedForOne = g.match == MatchState::WaitingForPlayers && g.pl[0].ready && !g.pl[1].ready;
        run(0.2f, false, true);
        run(0.3f, false, false);
        char msg[112];
        std::snprintf(msg, sizeof msg, "%s: nothing starts until everyone is READY, then the countdown", room == 1 ? "FOUR CORNERS" : "FIREBALL BLITZ");
        CHECK(waited && waitedForOne && g.match == MatchState::Countdown, msg);
    }
    {   // ELBOWS OUT OF THE BODY (owner, 2026-11-16, her video in the builder's mirror: hands together at the chest, the
        // elbows sank into the torso): the elbow swings out round the shoulder-to-wrist line only as far as it must
        std::printf("[elbows out of the body]\n");
        struct HandPose { Vec3 p; float pitch, yaw; };
        auto make = [](int body, const HandPose& l, const HandPose& r, AvatarDesc& d) {   // facing +Z, as tools/avatar_pose.cpp
            d = avatar::preset(0);
            d.body = (uint8_t)body;
            const Quat face = Quat::axisAngle({0, 1, 0}, kPi);
            PlayerInput in;
            in.headTracked = true;
            in.head = {face, {0, 1.62f, 0}};
            const HandPose hp[2] = {l, r};
            for (int h = 0; h < 2; ++h) {
                const Quat q = face * Quat::axisAngle({0, 1, 0}, deg2rad(hp[h].yaw)) * Quat::axisAngle({1, 0, 0}, deg2rad(hp[h].pitch));
                in.hand[h].tracked = true;
                in.hand[h].grip = {q, face.rotate({hp[h].p.x, 0, -hp[h].p.z}) + Vec3{0, hp[h].p.y, 0}};
            }
            in.avatar = d;
            return in;
        };
        avatar::RigTuning& T = avatar::rigTuning();
        const float allow = T.elbowAllow;
        auto solve = [&](const PlayerInput& in, const AvatarDesc& d, bool swing) {
            T.elbowAllow = swing ? allow : 1e9f;
            const avatar::Rig r = avatar::solveRig(in, d);
            T.elbowAllow = allow;
            return r;
        };
        struct Named { const char* name; HandPose l, r; bool deep = true; };
        const Named usual[] = {{"rest", {{-0.24f, 0.92f, 0.12f}, -60, 0}, {{0.24f, 0.92f, 0.12f}, -60, 0}},
                               {"ready", {{-0.21f, 1.08f, 0.30f}, -22, 8}, {{0.21f, 1.08f, 0.30f}, -22, -8}},
                               {"throw", {{-0.22f, 1.22f, 0.36f}, 10, 10}, {{0.30f, 1.58f, -0.12f}, 35, -10}}};
        // (the far reach turns the torso 40 degrees toward that hand: the other arm, still in front, would cross it)
        const Named inside[] = {{"the far reach", {{-0.21f, 1.08f, 0.30f}, -22, 8}, {{0.80f, 1.10f, 0.35f}, 0, -60}, false},
                                {"at the chest", {{-0.05f, 1.27f, 0.24f}, 40, 30}, {{0.05f, 1.27f, 0.24f}, 40, -30}},
                                {"at the belly", {{-0.06f, 1.05f, 0.20f}, 0, 30}, {{0.06f, 1.05f, 0.20f}, 0, -30}},
                                {"at the chin", {{-0.05f, 1.45f, 0.22f}, 60, 30}, {{0.05f, 1.45f, 0.22f}, 60, -30}}};
        bool kept = true, cleared = true, wereIn = true, lengths = true;
        for (int body = 0; body < 2; ++body) {
            for (const Named& p : usual) {   // (an arm already clear of the body keeps its elbow; one in it, out)
                AvatarDesc d;
                const PlayerInput in = make(body, p.l, p.r, d);
                const avatar::Rig a = solve(in, d, false), b = solve(in, d, true);
                for (int k = 0; k < 2; ++k) {
                    const float moved = length(a.upper[k].b - b.upper[k].b), before = avatar::armInBody(a, d, k), after = avatar::armInBody(b, d, k);
                    if (moved > 0.001f)
                        std::printf("       %s, body %d: %.0f mm in, the elbow moved %.0f mm, then %.0f mm in\n", p.name, body, before * 1000, moved * 1000, after * 1000);
                    if ((before <= allow && moved > 0.001f) || after > 0.020f) kept = false;
                }
            }
            for (const Named& p : inside) {
                AvatarDesc d;
                const PlayerInput in = make(body, p.l, p.r, d);
                const avatar::Rig a = solve(in, d, false), b = solve(in, d, true);
                for (int k = 0; k < 2; ++k) {
                    const float before = avatar::armInBody(a, d, k), after = avatar::armInBody(b, d, k);
                    if (p.deep) wereIn &= before > 0.04f;
                    if (after > 0.030f) { cleared = false; std::printf("       %s, body %d: %.0f mm in (%.0f before)\n", p.name, body, after * 1000, before * 1000); }
                    lengths &= std::fabs(length(b.upper[k].b - b.upper[k].a) - length(a.upper[k].b - a.upper[k].a)) < 1e-3f &&
                               std::fabs(length(b.fore[k].b - b.upper[k].b) - length(a.fore[k].b - a.upper[k].b)) < 1e-3f;
                }
            }
        }
        // (the PR #25 masculine body is broad, its arms thick: standing and ready, its arms were in it)
        CHECK(kept, "standing, ready and throwing, an elbow stays where it was unless its arm was in the body, then out of it");
        CHECK(wereIn, "(test setup: hands at the chest, the belly and the chin put the arms 4 cm or more into the body)");
        // (within 1 cm, but for the hands at the belly: the straight forearm across its curve, the PR #25 masculine body's
        // 2.6 cm in; issue #24's far reach, past what an avatar's arm reaches even sized: the torso turned 40 degrees, the
        // other arm in front of it)
        CHECK(cleared, "there, the elbows swing out until the arms clear the body (to within 3 cm, from 7 to 14 cm in)");
        CHECK(lengths, "the upper arm and forearm keep their lengths");
        // the hands brought in from ready to the chest and down to the belly, 3 mm a step: the elbows never jump
        float jump = 0;
        for (int body = 0; body < 2; ++body) {
            Vec3 prev[2];
            const int steps = 120;
            for (int i = 0; i <= steps; ++i) {
                const float t = float(i) / steps;
                const Vec3 a{0.21f, 1.08f, 0.30f}, b{0.05f, 1.27f, 0.24f}, c{0.06f, 1.05f, 0.20f};
                const Vec3 p = t < 0.5f ? lerp(a, b, t * 2) : lerp(b, c, t * 2 - 1);
                const float pitch = t < 0.5f ? -22 + 62 * t * 2 : 40 - 40 * (t * 2 - 1), yaw = t < 0.5f ? -8 - 22 * t * 2 : -30;
                AvatarDesc d;
                const PlayerInput in = make(body, {{-p.x, p.y, p.z}, pitch, -yaw}, {p, pitch, yaw}, d);
                const avatar::Rig r = solve(in, d, true);
                for (int k = 0; k < 2; ++k) {
                    if (i) jump = std::max(jump, length(r.upper[k].b - prev[k]));
                    prev[k] = r.upper[k].b;
                }
            }
        }
        std::printf("       (hands brought in to the chest and the belly, 3 mm a step: an elbow moved at most %.0f mm a step)\n", jump * 1000);
        CHECK(jump < 0.03f, "brought in a few millimetres at a time, the elbows never jump");
    }
    {   // ELBOWS OUT, BEHIND (the owner and astrobleem jumping rope in the builder, 2026-11-27, their MOTION LOG replayed):
        // swung back behind the hip, a hand's elbow went in behind the back toward the spine and then snapped 30 cm out
        // in a frame, once every turn. A turn like theirs (from the side a loop 60 cm round, a hand's width behind the
        // head at its middle, 32 cm out; a jump a turn), 90 frames a second: the elbows move as the hands do
        std::printf("[elbows through a rope's turn]\n");
        avatar::RigTuning& T = avatar::rigTuning();
        auto turn = [&](bool fixes, int body, float& step, float& inward, float& depth, int& inRun, int& wings) {
            const avatar::RigTuning keep = T;
            if (!fixes) { T.elbowHang = 0.f; T.elbowBehind = 0.f; T.clearInCost = 1.5f; T.elbowSwing = 0.f; T.clearCap = 0.f; }
            AvatarDesc d;
            d.body = (uint8_t)body;
            avatar::RigState st;
            Vec3 prev[2];
            step = inward = depth = 0.f;
            inRun = wings = 0;
            int run[2] = {0, 0};
            for (int f = 0; f < 90 * 4; ++f) {
                const float t = f / 90.f, ph = 2.f * kPi * 1.05f * t;
                PlayerInput in;
                in.headTracked = true;
                in.head = {Quat{}, {0, 1.62f + 0.06f * std::fabs(std::sin(ph)), 0}};
                for (int k = 0; k < 2; ++k) {
                    const float side = k ? 1.f : -1.f;
                    in.hand[k].tracked = true;
                    in.hand[k].grip = {Quat::axisAngle({0, 1, 0}, deg2rad(-side * 10.f)) * Quat::axisAngle({1, 0, 0}, deg2rad(-40.f + 30.f * std::sin(ph))),
                                       in.head.p + Vec3{side * (0.32f + 0.08f * std::sin(ph)), -0.38f + 0.30f * std::sin(ph), 0.07f - 0.30f * std::cos(ph)}};
                }
                in.avatar = d;
                avatar::stepRig(st, in, d, 1000.0 + t, 1000.0 + t);
                const avatar::Rig r = avatar::solveRig(in, d, &st);
                const Quat iq = r.torso.q.conj();
                for (int k = 0; k < 2; ++k) {
                    const float side = k ? 1.f : -1.f;
                    if (f > 90) {   // (after a second: ARM SIZING settled)
                        step = std::max(step, length(r.upper[k].b - prev[k]));
                        const Vec3 S = iq.rotate(r.upper[k].a - r.torso.p), E = iq.rotate(r.upper[k].b - r.torso.p);
                        inward = std::max(inward, (S.x - E.x) * side);
                        const float dk = avatar::armInBody(r, d, k);
                        depth = std::max(depth, dk);
                        run[k] = dk > 0.03f ? run[k] + 1 : 0;   // (in the body: for how many frames on end)
                        inRun = std::max(inRun, run[k]);
                        const Vec3 Wl = iq.rotate(r.fore[k].b - r.torso.p);
                        if (S.y - Wl.y > 0.20f && S.y - E.y < 0.05f) ++wings;   // (the hand low, the elbow up by the shoulder)
                    }
                    prev[k] = r.upper[k].b;
                }
            }
            T = keep;
        };
        bool smooth = true, outside = true, reproduced = false;   // (reproduced: on either body)
        for (int body = 0; body < 2; ++body) {
            float s0, i0, d0, s1, i1, d1;
            int r0, r1, w0, w1;
            turn(false, body, s0, i0, d0, r0, w0);
            turn(true, body, s1, i1, d1, r1, w1);
            std::printf("       (body %d: an elbow's largest move in a frame %.0f mm, before %.0f; in the body at most %.0f mm, for %d frames "
                        "on end, before %.0f, %d; its elbow up by its shoulder with the hand low %d frames, before %d)\n", body, s1 * 1000, s0 * 1000,
                        d1 * 1000, r1, d0 * 1000, r0, w1, w0);
            if (s1 > 0.06f) smooth = false;
            // (NO WINGS, 2026-11-27: an elbow swings the short way round, through the back for a moment, rather than
            // over the top: in the body no more than 0.15 s on end, and fewer wings than before; THE ROPE's own bot, the
            // one the owner watched, has none: its test)
            if (r1 > 13 || w1 >= w0) outside = false;
            if (s0 >= 0.08f || i0 >= 0.05f) reproduced = true;
        }
        {   // INSIDE OUT (the owner, 2026-11-27, slow arm circles in the builder's mirror: "at a specific point in the
            // rotation the elbows flip inside out"): circles out and up to the sides and down past the hips, a little
            // behind, the controllers held level, 90 frames a second: the upper arm never turns over in a frame
            auto circles = [&](bool fixed, float& upperTurn, float& twistTurn) {
                const avatar::RigTuning keep = T;
                if (!fixed) T.insideOut = false;
                AvatarDesc d;
                d.body = 1;
                avatar::RigState st;
                Vec3 prevF[2];
                float prevT[2] = {0, 0};
                upperTurn = twistTurn = 0.f;
                for (int f = 0; f < 90 * 6; ++f) {
                    const float t = f / 90.f, ph = 2.f * kPi * t / 1.5f;
                    PlayerInput in;
                    in.headTracked = true;
                    in.head = {Quat{}, {0, 1.45f, 0}};
                    for (int k = 0; k < 2; ++k) {
                        const float side = k ? 1.f : -1.f;
                        in.hand[k].tracked = true;
                        in.hand[k].grip = {Quat::axisAngle({0, 1, 0}, deg2rad(-side * 20.f)) * Quat::axisAngle({1, 0, 0}, deg2rad(-10.f + 15.f * std::sin(ph))),
                                           {side * (0.32f + 0.14f * std::cos(ph)), 1.45f - 0.44f + 0.21f * std::cos(ph), 0.10f + 0.12f * std::sin(ph)}};
                    }
                    in.avatar = d;
                    avatar::stepRig(st, in, d, 1000.0 + t, 1000.0 + t);
                    const avatar::Rig r = avatar::solveRig(in, d, &st);
                    for (int k = 0; k < 2; ++k) {
                        const Vec3 ya = normalize(r.upper[k].a - r.upper[k].b);
                        Vec3 fr = r.upper[k].front - ya * dot(r.upper[k].front, ya);
                        fr = normalize(fr);
                        const float tw = r.twist[(2 + k) * 4 + 3];
                        if (f > 90) {
                            upperTurn = std::max(upperTurn, rad2deg(std::acos(clampf(dot(fr, prevF[k]), -1.f, 1.f))));
                            const float dtw = std::remainder(tw - prevT[k], 2.f * kPi);   // (the shorter way round)
                            twistTurn = std::max(twistTurn, rad2deg(std::fabs(dtw)));
                        }
                        prevF[k] = fr;
                        prevT[k] = tw;
                    }
                }
                T = keep;
            };
            float u0, t0, u1, t1;
            circles(false, u0, t0);
            circles(true, u1, t1);
            std::printf("       (slow arm circles: the upper arm turned at most %.0f deg in a frame, before %.0f; the forearm's twist %.0f, "
                        "before %.0f)\n", u1, u0, t1, t0);
            CHECK(u0 > 30.f && u1 < 20.f && t1 < 30.f,
                  "INSIDE OUT: through slow arm circles the elbow's crease keeps to its side (the upper arm turned over before)");
        }
        CHECK(reproduced, "the rope's turn as it was: an elbow snapped or went in behind the back (the test sees it)");
        CHECK(smooth, "through a rope's turn, the elbows move with the hands: never 6 cm in a frame");
        CHECK(outside, "and fewer wings (an elbow up by the shoulder with the hand low), through the body only for a moment");
    }
    {   // THE REACH (astrobleem's PR #25 and issue #24; ARM SIZING, the owner's go 2026-11-17)
        std::printf("[the reach]\n");
        struct HandPose { Vec3 p; float pitch, yaw; };
        auto make = [](int body, const HandPose& l, const HandPose& r, AvatarDesc& d) {   // facing +Z, as tools/avatar_pose.cpp
            d = avatar::preset(0);
            d.body = (uint8_t)body;
            const Quat face = Quat::axisAngle({0, 1, 0}, kPi);
            PlayerInput in;
            in.headTracked = true;
            in.head = {face, {0, 1.62f, 0}};
            const HandPose hp[2] = {l, r};
            for (int h = 0; h < 2; ++h) {
                const Quat q = face * Quat::axisAngle({0, 1, 0}, deg2rad(hp[h].yaw)) * Quat::axisAngle({1, 0, 0}, deg2rad(hp[h].pitch));
                in.hand[h].tracked = true;
                in.hand[h].grip = {q, face.rotate({hp[h].p.x, 0, -hp[h].p.z}) + Vec3{0, hp[h].p.y, 0}};
            }
            in.avatar = d;
            return in;
        };
        auto xf = [](const Mat4& m, const Vec3& v) {
            return Vec3{m.m[0] * v.x + m.m[4] * v.y + m.m[8] * v.z + m.m[12], m.m[1] * v.x + m.m[5] * v.y + m.m[9] * v.z + m.m[13],
                        m.m[2] * v.x + m.m[6] * v.y + m.m[10] * v.z + m.m[14]};
        };
        const HandPose ready[2] = {{{-0.21f, 1.08f, 0.30f}, -22, 8}, {{0.21f, 1.08f, 0.30f}, -22, -8}};
        const HandPose far = {{0.80f, 1.10f, 0.35f}, 0, -60};    // the reach fixture of issue #24
        const HandPose overhead = {{0.25f, 2.15f, 0.10f}, 80, 0};
        const avatar::RigTuning& T = avatar::rigTuning();
        bool clavFollows = true, neverStretched = true, leans = true;
        for (int body = 0; body < 2; ++body)
            for (const HandPose& rp : {far, overhead, ready[1]}) {
                AvatarDesc d;
                const PlayerInput in = make(body, ready[0], rp, d);
                const avatar::Rig r = avatar::solveRig(in, d);
                const avatar::BodyBind& K = avatar::bodyBind(body);
                for (int k = 0; k < 2; ++k) {
                    // #24: the collarbone's skin carries the shoulder the arm hangs from (it slid away from it)
                    if (length(xf(r.skin[avatar::BONE_CLAV_L + k], K.shoulder[k]) - r.upper[k].a) > 0.001f + length(T.shoulder)) clavFollows = false;
                    const float L1 = length(K.elbow[k] - K.shoulder[k]) * T.upperLen, L2 = length(K.wrist[k] - K.elbow[k]) * T.foreLen;
                    if (length(r.upper[k].b - r.upper[k].a) > L1 * 1.0005f || length(r.fore[k].b - r.fore[k].a) > L2 * 1.0005f) neverStretched = false;
                }
                if (&rp == &far || rp.p.x == far.p.x) {
                    // the torso turned and leant toward the far hand, so less is left over than the shoulder alone leaves
                    const Vec3 up = r.torso.q.rotate({0, 1, 0}), front = r.torso.q.rotate({0, 0, -1});
                    const float turned = rad2deg(std::acos(clampf(dot(front, Vec3{0, 0, 1}), -1.f, 1.f)));
                    const float leant = rad2deg(std::acos(clampf(up.y, -1.f, 1.f)));
                    std::printf("       (body %d, the far reach: the torso turned %.0f deg, leant %.0f; the forearm %.0f mm short)\n", body, turned, leant, r.reachGap[1] * 1000);
                    // ... bending at the waist: the hips stay upright under the leant chest
                    const Vec3 hipsUp = normalize(Vec3{r.pelvis.m[4], r.pelvis.m[5], r.pelvis.m[6]});
                    std::printf("       (body %d: the hips lean %.1f deg)\n", body, rad2deg(std::acos(clampf(hipsUp.y, -1.f, 1.f))));
                    leans &= turned + leant > 5.f && leant > 5.f && r.bent && hipsUp.y > 0.9995f;
                }
            }
        CHECK(clavFollows, "the collarbone's skin moves with the shoulder (issue #24: it stayed while the shoulder slid)");
        CHECK(neverStretched, "no arm is ever longer than its bones, however far the hand");
        CHECK(leans, "a hand out of reach turns and leans the chest toward it, bending at the waist: the hips stay upright");
        // a state stepped at 90 frames a second: the torso never turns faster than 120 degrees a second
        {
            AvatarDesc d;
            avatar::RigState st;
            double t = 0;
            float fastest = 0, gapEnd = 1;
            Quat prev;
            for (int i = 0; i < 180; ++i, t += 1.0 / 90) {
                const PlayerInput in = make(0, ready[0], i < 30 ? ready[1] : far, d);
                avatar::stepRig(st, in, d, t);
                const avatar::Rig r = avatar::solveRig(in, d, &st);
                if (i) {
                    const float c = std::fabs(prev.x * r.torso.q.x + prev.y * r.torso.q.y + prev.z * r.torso.q.z + prev.w * r.torso.q.w);
                    fastest = std::max(fastest, rad2deg(2.f * std::acos(clampf(c, 0.f, 1.f))) * 90.f);
                }
                prev = r.torso.q;
                gapEnd = r.reachGap[1];
            }
            AvatarDesc d2;
            const avatar::Rig target = avatar::solveRig(make(0, ready[0], far, d2), d2);
            std::printf("       (a hand thrown out to the far reach: the torso at most %.0f deg/s; after 1.5 s %.0f mm short, the moment's posture %.0f)\n",
                        fastest, gapEnd * 1000, target.reachGap[1] * 1000);
            CHECK(fastest <= 121.f, "the torso follows smoothly, never faster than 120 degrees a second");
        }
        // the chest's follow-through (issue #31's patch; slightly livelier, 2026-11-27: "slightly ... dont be obscene"): a
        // feminine TANK TOP, up 12 cm in 0.1 s and still; it moves, never past 8 mm, rebounds a little, settles, and the same
        // at 72 and 90 frames a second
        {
            auto run = [&](double hz, float& peak, float& rebound, float& after1s, int suit = 6) {
                AvatarDesc d;
                avatar::RigState st;
                peak = rebound = after1s = 0;
                std::vector<float> ys;
                for (int i = 0; i < int(2.0 * hz); ++i) {
                    const double t = i / hz;
                    PlayerInput in = make(1, ready[0], ready[1], d);
                    in.avatar.suit = (uint8_t)suit;
                    const float up = t < 0.2 ? 0.f : t < 0.3 ? 0.12f * float((t - 0.2) / 0.1) : 0.12f;   // (up 12 cm, then still)
                    in.head.p.y += up;
                    for (int h = 0; h < 2; ++h) in.hand[h].grip.p.y += up;
                    avatar::stepRig(st, in, in.avatar, t, t, true);
                    const float m = length(st.chest.offset);
                    peak = std::max(peak, m);
                    if (t >= 0.36) ys.push_back(st.chest.offset.y);   // (its swing as it stops, then the rebound: the spring's own)
                    if (t > 1.3) after1s = std::max(after1s, m);
                }
                size_t at = 0;
                for (size_t k = 0; k < ys.size(); ++k) if (std::fabs(ys[k]) > std::fabs(ys[at])) at = k;
                for (size_t k = at; k < ys.size(); ++k) if (ys[k] * ys[at] < 0) rebound = std::max(rebound, std::fabs(ys[k]));
            };
            float p90, r90, s90, p72, r72, s72;
            run(90, p90, r90, s90);
            run(72, p72, r72, s72);
            std::printf("       (the chest, up 12 cm and still: %.1f mm at most, its rebound %.1f mm, %.2f mm a second after; at 72 a second %.1f / %.1f)\n",
                        p90 * 1000, r90 * 1000, s90 * 1000, p72 * 1000, r72 * 1000);
            CHECK(p90 >= 0.002f && p90 <= 0.0081f && r90 <= 0.35f * p90 && s90 < 0.0003f && std::fabs(p90 - p72) < 0.0015f,
                  "the chest's follow-through: it moves, at most 8 mm, a small rebound, settled within a second, the same at 72 and 90");
            // (VANGUARD, PILOT and NIGHTFORGE too: their plates and harness with it; the owner, 2026-11-30: "vanguard and
            // one other newer costume doesn't allow the chest movement")
            bool all = true;
            for (int suit : {2, 7, 15}) {
                float p, r, a1;
                run(90, p, r, a1, suit);
                all &= std::fabs(p - p90) < 1e-4f;
            }
            CHECK(all, "VANGUARD, PILOT and NIGHTFORGE: the chest's follow-through as every other feminine top's");
        }
        // FACIAL HAIR's swing (2026-11-27, the owner: "the beards will need some wave they can't be still and stiff"): a
        // masculine LONG BEARD, the head swung 20 cm sideways in 0.15 s and still: the beard lags, swings back a few times,
        // never past 25 mm, then only its own slow sway (under 4 mm); none without facial hair or under a mask
        {
            auto run = [&](double hz, int style, int mask, float& peak, float& waves, float& late) {
                AvatarDesc d, look;   // (make() puts its own look in d)
                avatar::set(look, avatar::F_FACIALHAIR, style);
                look.mask = (uint8_t)mask;
                avatar::RigState st;
                peak = late = 0;
                waves = 0;
                float last = 0;
                for (int i = 0; i < int(4.0 * hz); ++i) {
                    const double t = i / hz;
                    PlayerInput in = make(0, ready[0], ready[1], d);
                    in.avatar = look;
                    const float side = t < 0.3 ? 0.f : t < 0.45 ? 0.20f * float((t - 0.3) / 0.15) : 0.20f;
                    in.head.p.x += side;
                    for (int h = 0; h < 2; ++h) in.hand[h].grip.p.x += side;
                    avatar::stepRig(st, in, in.avatar, t, t, true);
                    const float x = st.beard.offset.x;
                    peak = std::max(peak, length(st.beard.out));
                    if (t > 0.45 && x * last < 0) waves += 1;   // (each swing back through the middle)
                    if (t > 0.45) last = x;
                    if (t > 3.0) late = std::max(late, length(st.beard.out));
                }
            };
            float p90, w90, l90, p72, w72, l72, pNone, wNone, lNone, pMask, wMask, lMask;
            run(90, 4, 0, p90, w90, l90);
            run(72, 4, 0, p72, w72, l72);
            run(90, 0, 0, pNone, wNone, lNone);
            run(90, 4, 3, pMask, wMask, lMask);
            std::printf("       (a long beard, the head 20 cm sideways and still: %.1f mm at most, %.0f swings back, %.1f mm after 3 s; at 72 a second %.1f mm)\n",
                        p90 * 1000, w90, l90 * 1000, p72 * 1000);
            CHECK(p90 >= 0.008f && p90 <= 0.0255f && w90 >= 2 && l90 < 0.0045f && std::fabs(p90 - p72) < 0.003f && pNone == 0 && pMask == 0,
                  "FACIAL HAIR swings: it lags the head, a few swings back, at most 25 mm, then only its slow sway; none without it or under a mask");
        }
        // ARM SIZING: reaching again and again a little past the arm closes the gap; within reach, the arms stay
        {
            // (the right elbow's bend at the reach: 0 a straight arm; a player's video, 2026-11-17: arms fully extended in
            // life, the avatar's elbows bent)
            float lastBend = 0;
            auto bendOf = [](const avatar::Rig& r) {
                const Vec3 a = normalize(r.upper[1].a - r.upper[1].b), b = normalize(r.fore[1].b - r.fore[1].a);
                return 180.f - rad2deg(std::acos(clampf(dot(a, b), -1.f, 1.f)));
            };
            auto play = [&](int body, const HandPose& out, int glitchAt, float& gapStart, float& gapEnd) {
                AvatarDesc d;
                avatar::RigState st;
                double t = 0;
                gapStart = -1;
                for (int i = 0; i < 90 * 40; ++i, t += 1.0 / 90) {   // 40 s: a punch out and back every second
                    const bool outNow = (i % 90) >= 40 && (i % 90) < 60;
                    PlayerInput in = make(body, ready[0], outNow ? out : ready[1], d);
                    if (i == glitchAt) in.hand[1].grip.p = in.hand[1].grip.p + Vec3{2.f, 0, 0};   // (tracking: one frame 2 m off)
                    avatar::stepRig(st, in, d, t);
                    const avatar::Rig r = avatar::solveRig(in, d, &st);
                    if (outNow && (i % 90) == 59) { if (gapStart < 0) gapStart = r.reachGap[1]; gapEnd = r.reachGap[1]; lastBend = bendOf(r); }
                }
                return st.armScale;
            };
            // a long-armed player's full reaches, past each body's arm and what its shoulder's swing covers (about 1.12
            // and 1.16 the avatar's arms: real arms are 5 to 20% longer than these avatars')
            const HandPose pastM = {{0.50f, 1.30f, 0.60f}, 0, -40}, pastF = {{0.45f, 1.30f, 0.50f}, 0, -40};
            float g0, g1, f0, f1, w0, w1, s0, s1;
            const float mScale = play(0, pastM, -1, g0, g1);
            const float mBend = lastBend;
            const float fScale = play(1, pastF, -1, f0, f1);
            const float fBend = lastBend;
            const float glitchScale = play(0, ready[1], 900, s0, s1);
            const float farScale = play(1, far, -1, w0, w1);
            std::printf("       (reaching past the arm, 40 punches: masculine x%.2f, short %.0f mm at first, %.0f at the end; feminine x%.2f, %.0f -> %.0f mm)\n",
                        mScale, g0 * 1000, g1 * 1000, fScale, f0 * 1000, f1 * 1000);
            std::printf("       (the far reach, feminine: x%.2f, %.0f -> %.0f mm short; within reach with a 2 m glitch: x%.3f)\n", farScale, w0 * 1000,
                        w1 * 1000, glitchScale);
            CHECK(g1 < 0.005f && f1 < 0.005f, "ARM SIZING: reaching past the arm again and again, the arms lengthen until the forearm meets the gauntlet (both bodies)");
            std::printf("       (the elbow at those full reaches: masculine bent %.0f deg, feminine %.0f)\n", mBend, fBend);
            CHECK(mBend < 8.f && fBend < 8.f, "ARM SIZING: a full reach is a straight arm, not bent at the elbow (both bodies)");
            // (the PR #25 bodies' arms are shorter than the MPFB bodies': the masculine 49 cm, x1.27 for this reach)
            CHECK(mScale > 1.05f && mScale < 1.3f && fScale > 1.05f && fScale < 1.3f, "ARM SIZING: to the player's reach, not to the limit");
            CHECK(farScale <= 1.35f, "ARM SIZING: never more than 35% longer");
            CHECK(glitchScale <= 1.f && glitchScale >= 0.8f, "ARM SIZING: within reach the arms never lengthen (a tracking jump is no reach), at most 20% shorter");
            // the owner's mirror (2026-11-17): arms that grew too long (or bodies whose arms are longer than the player's)
            // shorten to the reach the hands show, so a full reach is a straight arm; and a hand across the body is no reach
            auto play2 = [&](int body, float startScale, const HandPose& out, float seconds, float& gapEnd) {
                AvatarDesc d;
                avatar::RigState st;
                double t = 0;
                bool first = true;
                for (int i = 0; i < (int)(90 * seconds); ++i, t += 1.0 / 90) {   // a reach out and back every second
                    const bool outNow = (i % 90) >= 40 && (i % 90) < 60;
                    PlayerInput in = make(body, ready[0], outNow ? out : ready[1], d);
                    avatar::stepRig(st, in, d, t);
                    if (first) { st.armScale = startScale; st.reachPeak = startScale; first = false; }
                    const avatar::Rig r = avatar::solveRig(in, d, &st);
                    if (outNow && (i % 90) == 59) gapEnd = r.reachGap[1];
                }
                const float scale = st.armScale;
                for (int i = 0; i < 90; ++i, t += 1.0 / 90) {   // (then the reach held a second, as in a mirror: the elbow)
                    const PlayerInput in = make(body, ready[0], out, d);
                    avatar::stepRig(st, in, d, t);
                    lastBend = bendOf(avatar::solveRig(in, d, &st));
                }
                return scale;
            };
            const HandPose nearM = {{0.30f, 1.30f, 0.40f}, 0, -30}, across = {{-0.45f, 1.25f, 0.45f}, 0, 40};
            float n1 = 0, n2 = 0, a1 = 0, u1 = 0, u2 = 0;
            const float shortM = play2(0, 1.25f, nearM, 90.f, n1);
            const float nBendM = lastBend;
            const float shortF = play2(1, 1.25f, nearM, 90.f, n2);
            const float nBendF = lastBend;
            const float acrossScale = play2(0, 1.f, across, 40.f, a1);
            // both arms straight up, as in the player's video: a hand 60 cm over the shoulder, again and again
            const HandPose up = {{0.24f, 2.05f, 0.04f}, 80, 0};
            play2(0, 1.f, up, 40.f, u1);
            const float upBendM = lastBend;
            play2(1, 1.f, up, 40.f, u2);
            const float upBendF = lastBend;
            std::printf("       (arms at x1.25, a shorter full reach for 90 s: masculine x%.2f, feminine x%.2f, short %.0f / %.0f mm at the reach, "
                        "the elbow bent %.0f / %.0f deg; reaching across the body for 40 s: x%.2f; straight up: bent %.0f / %.0f deg, %.0f / %.0f mm short)\n",
                        shortM, shortF, n1 * 1000, n2 * 1000, nBendM, nBendF, acrossScale, upBendM, upBendF, u1 * 1000, u2 * 1000);
            CHECK(shortM < 1.15f && shortF < 1.15f && shortM >= 0.8f && shortF >= 0.8f && n1 < 0.005f && n2 < 0.005f,
                  "ARM SIZING: arms longer than the reach shown shorten toward it (a full reach is a straight arm; it still meets the gauntlet)");
            CHECK(nBendM < 8.f && nBendF < 8.f && upBendM < 8.f && upBendF < 8.f,
                  "ARM SIZING: arms that shortened to the reach are straight at it; both arms straight up are straight (the elbows not bent)");
            CHECK(acrossScale <= 1.f, "ARM SIZING: a hand reaching across the body never lengthens the arms");
        }
        // FOREARM TWIST (PR #25): the forearm bone turns with the hand; the shader turns its skin back toward the elbow.
        // Here the shader's sum for one forearm influence (render.cpp), on rings round the forearm near each end
        std::printf("[forearm twist]\n");
        auto wrapAngle = [](float a) { while (a > kPi) a -= 2 * kPi; while (a < -kPi) a += 2 * kPi; return a; };
        auto twisted = [&](const avatar::Rig& r, int k, const Vec3& bp, bool on) {
            const float* t = r.twist;
            auto v4 = [&](int i) { return Vec3{t[i * 4], t[i * 4 + 1], t[i * 4 + 2]}; };
            const Vec3 p = xf(r.skin[avatar::BONE_FORE_L + k], bp);
            if (!on) return p;
            const float s = clampf(dot(bp - v4(k), v4(2 + k)) * t[k * 4 + 3], 0.f, 1.f);
            const float th = -t[(2 + k) * 4 + 3] * (1.f - s * s * (3.f - 2.f * s));
            const Vec3 E = v4(4 + k);
            return E + Quat::axisAngle(v4(6 + k), th).rotate(p - E);
        };
        // the right hand held out in front at chest height, turned about its own forward axis by `roll` degrees
        auto held = [&](int body, float roll, AvatarDesc& d) {
            PlayerInput in = make(body, ready[0], {{0.21f, 1.22f, 0.42f}, 0, 0}, d);
            in.hand[1].grip.q = in.hand[1].grip.q * Quat::axisAngle({0, 0, 1}, deg2rad(roll));
            return in;
        };
        // a ring's turn about the forearm, against the shoulder seen from the elbow
        auto ringTurn = [&](const avatar::Rig& r, int body, float at, bool on) {
            const avatar::BodyBind& K = avatar::bodyBind(body);
            const Vec3 a = K.elbow[1], b = K.wrist[1], ax0 = normalize(b - a);
            const Vec3 side = normalize(cross(ax0, Vec3{0, 1, 0}));
            const Vec3 bp = a + (b - a) * at + side * 0.04f;
            const Vec3 E = r.fore[1].a, ax = normalize(r.fore[1].b - r.fore[1].a);
            Vec3 u = twisted(r, 1, bp, on) - E, ref = r.upper[1].a - E;
            u = u - ax * dot(u, ax);
            ref = ref - ax * dot(ref, ax);
            return std::atan2(dot(cross(ref, u), ax), dot(ref, u));
        };
        bool restNone = true, follows = true, elbowStays = true, wristTurns = true, smooth = true;
        float worstElbow = 0, worstJump = 0, worstWrist = 0;
        for (int body = 0; body < 2; ++body) {
            AvatarDesc d;
            PlayerInput rest = make(body, ready[0], ready[1], d);
            rest.hand[0].tracked = rest.hand[1].tracked = false;
            const avatar::Rig r0 = avatar::solveRig(rest, d);
            if (r0.twisted || std::fabs(r0.roll[0]) > 1e-4f || std::fabs(r0.roll[1]) > 1e-4f) restNone = false;
            for (float base : {-60.f, 0.f, 40.f}) {
                const avatar::Rig ra = avatar::solveRig(held(body, base, d), d), rb = avatar::solveRig(held(body, base + 50.f, d), d);
                const float dRoll = rad2deg(wrapAngle(rb.roll[1] - ra.roll[1]));
                // the roll is the hand's turn about the forearm (the grip's z points back along it: its +50 is the forearm's -50)
                if (dRoll > -40.f || dRoll < -60.f) follows = false;
                // near the elbow (4% of the way) the skin keeps its turn whatever the hand does; untwisted it turned with it
                const float tOn = rad2deg(wrapAngle(ringTurn(rb, body, 0.04f, true) - ringTurn(ra, body, 0.04f, true)));
                const float tOff = rad2deg(wrapAngle(ringTurn(rb, body, 0.04f, false) - ringTurn(ra, body, 0.04f, false)));
                worstElbow = std::max(worstElbow, std::fabs(tOn));
                if (std::fabs(tOn) > 6.f || std::fabs(tOff) < 40.f) elbowStays = false;
                // at the wrist the skin turns with the hand, as the bone does
                const float wOn = rad2deg(wrapAngle(ringTurn(rb, body, 1.f, true) - ringTurn(ra, body, 1.f, true)));
                if (std::fabs(wOn - dRoll) > 6.f) wristTurns = false;
            }
            // the hand turned all the way round, 2 degrees a step: what the shader undoes follows the turn within a wrist's
            // reach (105 degrees either way from thumbs up; a real wrist turns about 90), and never jumps (past 135 it
            // fades out, quickly: at 180 the turn's side is a guess). (INSIDE OUT, 2026-11-27: the upper arm's front is
            // the forearm's way, without the forward nudge that turned it over, so it turns as the elbow swings round
            // with the hand's turn, and the forearm's twist against it is a little more than the hand's: on the
            // masculine body, held out like this and turned 110 degrees, the fade begins. 120 to 105, 15 to 17)
            float last = 0;
            for (int i = 0; i <= 360; i += 2) {
                const avatar::Rig r = avatar::solveRig(held(body, -180.f + (float)i, d), d);
                const float undo = rad2deg(r.twist[(2 + 1) * 4 + 3]);
                if (i > 0) worstJump = std::max(worstJump, std::fabs(undo - last));
                if (i > 0 && std::fabs(-180.f + (float)i) <= 105.f) worstWrist = std::max(worstWrist, std::fabs(undo - last));
                last = undo;
            }
        }
        smooth = worstJump < 17.f && worstWrist < 3.f;
        std::printf("       (the skin near the elbow turned at most %.1f deg with the hand turned 50; the undone turn moves at most %.1f deg a 2 deg step within a wrist's turn, %.1f past it)\n",
                    worstElbow, worstWrist, worstJump);
        CHECK(restNone, "FOREARM TWIST: arms at rest are untwisted");
        CHECK(follows, "FOREARM TWIST: the roll follows the hand's turn about the forearm");
        CHECK(elbowStays, "FOREARM TWIST: near the elbow the skin keeps its turn when the hand turns (untwisted, it turned with the hand)");
        CHECK(wristTurns, "FOREARM TWIST: at the wrist the skin turns with the hand");
        CHECK(smooth, "FOREARM TWIST: turning the hand all the way round, the twist never jumps");
        // TENNIS SKIRT and KILT (PR #25, his swish): the swing, stepped at 90 frames a second
        std::printf("[skirts]\n");
        {
            AvatarDesc d = avatar::preset(0);
            d.lower = 5;
            bool kinds = avatar::swishKind(d) == 0;
            d.lower = 6;
            kinds &= avatar::swishKind(d) == 1;
            d.lower = 4;
            kinds &= avatar::swishKind(d) == -1;
            CHECK(kinds, "SKIRTS: the tennis skirt and the kilt sway, nothing else does");
            const float maxOff[3] = {0.065f, 0.05f, 0.17f}, maxTw[3] = {0.23f, 0.17f, 0.55f};
            bool trails = true, bounded = true, settles = true, lags = true, fresh = true;
            float most = 0, after = 1, mostKind[3] = {0, 0, 0}, twirl[3] = {0, 0, 0};
            for (int kind = 0; kind < 3; ++kind) {
                avatar::Swish s;
                double t = 0;
                float x = 0, yaw = 0;
                avatar::stepSwish(s, kind, x, 0, yaw, t);
                // a sidestep: 1 m/s along +x for half a second, facing -z (yaw 0): the hem trails toward -x
                for (int i = 0; i < 45; ++i) {
                    t += 1.0 / 90; x += 1.f / 90;
                    avatar::stepSwish(s, kind, x, 0, yaw, t);
                    if (std::hypot(s.x, s.z) > maxOff[kind] + 1e-5f || !std::isfinite(s.x)) bounded = false;
                    most = std::max(most, std::hypot(s.x, s.z));
                    mostKind[kind] = std::max(mostKind[kind], std::hypot(s.x, s.z));
                }
                if (s.x > -0.01f) trails = false;
                // stopped: back to rest within 1.5 s (the circle skirt, slower and swinging back, within 2.5 s)
                for (int i = 0; i < (kind == 2 ? 225 : 135); ++i) { t += 1.0 / 90; avatar::stepSwish(s, kind, x, 0, yaw, t); }
                after = std::max(after == 1 ? 0.f : after, std::hypot(s.x, s.z));
                if (std::hypot(s.x, s.z) > 0.002f) settles = false;
                // a quick turn to the left (yaw growing): the skirt lags, turned the other way, never past its limit
                float least = 0;
                for (int i = 0; i < 30; ++i) {
                    t += 1.0 / 90; yaw += 3.f / 90;
                    avatar::stepSwish(s, kind, x, 0, yaw, t);
                    least = std::min(least, s.twist);
                    if (std::fabs(s.twist) > maxTw[kind] + 1e-5f) bounded = false;
                }
                twirl[kind] = -least;
                if (least > -0.05f) lags = false;
                // a jump (a teleport, a respawn): afresh, at rest
                t += 1.0 / 90;
                avatar::stepSwish(s, kind, x + 2.f, 0, yaw, t);
                if (s.x != 0 || s.z != 0 || s.twist != 0) fresh = false;
            }
            std::printf("       (a sidestep swings the hem out %.0f mm at most; stopped, %.1f mm left after 1.5 s)\n", most * 1000, after * 1000);
            std::printf("       (the sidestep: tennis %.0f mm, kilt %.0f, poodle %.0f; a quick turn's twirl: %.2f, %.2f, %.2f rad)\n",
                        mostKind[0] * 1000, mostKind[1] * 1000, mostKind[2] * 1000, twirl[0], twirl[1], twirl[2]);
            CHECK(mostKind[2] > 1.8f * mostKind[0] && twirl[2] > 1.8f * twirl[0],
                  "SKIRTS: the poodle skirt, a circle skirt, swings and twirls much further than the tennis skirt");
            CHECK(trails, "SKIRTS: stepping sideways, the hem trails the way it came");
            CHECK(bounded, "SKIRTS: never further than the skirt's limits (out, twist)");
            CHECK(settles, "SKIRTS: stopped, the skirt settles back to rest");
            CHECK(lags, "SKIRTS: turning, the skirt lags the turn");
            CHECK(fresh, "SKIRTS: after a jump, at rest again");
        }
    }
    {   // HANDS APART (owner, 2026-11-16, her video: with the controllers held together the gauntlets crossed): the
        // shapes of the real gauntlet models, and the two drawn hands moved apart until they only touch
        std::printf("[hands apart]\n");
        std::string dir = col;
        dir = dir.substr(0, dir.find_last_of("/\\") + 1);
        auto readFile = [](const std::string& path) {
            std::vector<uint8_t> out;
            if (FILE* f = std::fopen(path.c_str(), "rb")) {
                uint8_t buf[4096];
                for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) out.insert(out.end(), buf, buf + n);
                std::fclose(f);
            }
            return out;
        };
        const Mat4 lancer = avatar::ueLocalToGrip({1, -0.5f, 0}, {5, 0, 0}, {1, 1, 1});
        avatar::HandShape fist, cuff;
        const std::vector<uint8_t> fm = readFile(dir + "gauntlet_0_hand.mdl"), cm = readFile(dir + "gauntlet_0_cuff.mdl");
        const auto t0 = std::chrono::steady_clock::now();
        const bool built = !fm.empty() && !cm.empty() && avatar::handShapeFromModel(fist, fm.data(), fm.size(), lancer, 5) &&
                           avatar::handShapeFromModel(cuff, cm.data(), cm.size(), lancer, 4);
        const double buildMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::printf("       (the STRIKER fist and cuff: %zu and %zu points, built in %.0f ms)\n", fist.pts.size(), cuff.pts.size(), buildMs);
        CHECK(built, "the gauntlet's fist and cuff become shapes");
        if (built) {   // KNUCKLES ON THE FIST (two players' report, 2026-11-17): the bumper's front face at the drawn knuckles
            const Pose fp = avatar::fistPose();
            float front = 1e9f;
            for (const Vec3& p : fist.pts) front = std::min(front, fp.transform(p).z);
            const Tunables tn;
            const float boxFront = tn.knuckleOffset.z - tn.knuckleHalf.z, oldFront = tn.knuckleOffsetOld.z - tn.knuckleHalf.z;
            std::printf("       (the drawn fist's front %.1f cm out from the grip; the knuckle bumper's front %.1f cm, before %.1f)\n",
                        -front * 100, -boxFront * 100, -oldFront * 100);
            CHECK(std::fabs(boxFront - front) < 0.005f, "KNUCKLES ON THE FIST: the knuckle bumper's front face is at the drawn knuckles (within 5 mm)");
        }
        if (built) {
            std::vector<float> on;
            for (const Vec3& p : fist.pts) on.push_back(std::fabs(fist.dist(p)));
            std::sort(on.begin(), on.end());
            std::printf("       (its surface points from its surface: half within %.1f mm, 90%% within %.1f; 30 cm off: %.0f mm out)\n",
                        on[on.size() / 2] * 1000, on[on.size() * 9 / 10] * 1000, fist.dist(fist.c + Vec3{0.3f, 0, 0}) * 1000);
            CHECK(on[on.size() / 2] < 0.002f && fist.dist(fist.c + Vec3{0.3f, 0, 0}) > 0.2f, "its surface points are on its surface; far away is outside");
            // the drawn parts of both hands, as main.cpp handsApart places them (the left mirrored)
            auto parts = [&](const Pose grip[2], avatar::HandPart P[2][2]) {
                for (int h = 0; h < 2; ++h) {
                    Mat4 mirror = Mat4::identity();
                    if (h == 0) mirror.m[0] = -1;
                    const Mat4 gm = Mat4::fromPose(grip[h]) * mirror;
                    P[h][0].shape = &fist; P[h][0].place = gm * Mat4::fromPose(avatar::fistPose());
                    P[h][1].shape = &cuff; P[h][1].place = gm * Mat4::fromPose(avatar::cuffPose(false));
                    for (avatar::HandPart& p : P[h]) p.inv = avatar::affineInverse(p.place);
                }
            };
            // the picture tool's poses (main.cpp --handstouch): 0 the tops together, 1 the palms, 2 the knuckles, 3 crossed
            auto pose = [](int k, float gap, Pose grip[2]) {
                Quat qr, ql;
                Vec3 dr{gap, 0, 0}, dl{-gap, 0, 0};
                if (k == 0) { qr = Quat::axisAngle({0, 0, 1}, kPi * 0.25f); ql = Quat::axisAngle({0, 0, 1}, -kPi * 0.25f); }
                if (k == 2) { qr = Quat::axisAngle({0, 1, 0}, kPi * 0.5f); ql = Quat::axisAngle({0, 1, 0}, -kPi * 0.5f); }
                if (k == 3) { qr = Quat::axisAngle({0, 1, 0}, kPi * 0.20f); ql = Quat::axisAngle({0, 1, 0}, -kPi * 0.20f); dr = {-gap, 0.035f, 0}; dl = {gap, -0.005f, 0}; }
                grip[1] = {qr, Vec3{0, 1.2f, -0.4f} + dr};
                grip[0] = {ql, Vec3{0, 1.2f, -0.4f} + dl};
            };
            bool cleared = true, small = true, sideways = true, overlapped = false;
            double worstMs = 0;
            for (int k = 0; k < 4; ++k)
                for (float gap = 0.015f; gap < 0.071f; gap += 0.005f) {
                    Pose grip[2];
                    pose(k, gap, grip);
                    avatar::HandPart P[2][2];
                    parts(grip, P);
                    const float before = avatar::handsApartDepth(P[0], 2, P[1], 2, {0, 0, 0});
                    const auto s0 = std::chrono::steady_clock::now();
                    const Vec3 S = avatar::handsApartShift(P[0], 2, P[1], 2, 0.06f);
                    worstMs = std::max(worstMs, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s0).count());
                    const float after = avatar::handsApartDepth(P[0], 2, P[1], 2, S);
                    overlapped |= before > 0.01f;
                    if (length(S) < 0.0595f && after > 0.0025f) {
                        cleared = false;
                        std::printf("       pose %d, %.0f mm out: %.1f mm deep after %.1f mm apart (%.1f before)\n", k, gap * 1000, after * 1000, length(S) * 1000, before * 1000);
                    }
                    small &= length(S) <= 0.0601f && (before > 0 || length(S) == 0);
                    if (k < 3 && length(S) > 0.004f && std::fabs(S.x) < 0.7f * length(S)) {
                        sideways = false;
                        std::printf("       pose %d, %.0f mm out: moved (%.1f %.1f %.1f) mm\n", k, gap * 1000, S.x * 1000, S.y * 1000, S.z * 1000);
                    }
                }
            std::printf("       (the slowest: %.2f ms)\n", worstMs);
            CHECK(overlapped, "(test setup: the poses' gauntlets cross)");
            CHECK(cleared, "moved apart, the gauntlets no longer cross (under 2.5 mm), unless the 3 cm each way ran out");
            CHECK(small, "they move only when they cross, and at most 3 cm each");
            CHECK(sideways, "side by side, they move apart sideways (not forward or up)");
            {   // drawing them 30 cm apart: nothing; sliding them together: no jumps
                Pose grip[2];
                pose(1, 0.15f, grip);
                avatar::HandPart P[2][2];
                parts(grip, P);
                CHECK(length(avatar::handsApartShift(P[0], 2, P[1], 2, 0.06f)) == 0.f, "hands apart are left where they are");
                float worst = 0;
                for (int k : {0, 1, 3}) {   // the tops, the palms, the wrists crossed
                    float jump = 0;
                    Vec3 prev{0, 0, 0};
                    for (float gap = 0.07f; gap > 0.025f; gap -= 0.001f) {
                        pose(k, gap, grip);
                        parts(grip, P);
                        const Vec3 S = avatar::handsApartShift(P[0], 2, P[1], 2, 0.06f);
                        if (gap < 0.0695f) jump = std::max(jump, length(S - prev));
                        prev = S;
                    }
                    std::printf("       (pose %d slid together 1 mm at a time: the biggest step %.1f mm)\n", k, jump * 1000);
                    worst = std::max(worst, jump);
                }
                CHECK(worst < 0.006f, "slid together a millimetre at a time, the drawn hands never jump");
            }
        }
    }
    testEffort();
    testBodyMap();
    testUnits();
    testSendSettings();
    testPassthroughLook();
    testCodeRain();
    testGauntletFx(tris);
    testBuzzFeel(tris);
    testHeldTrail();
    testArmsAndShield();
    testLevelFacing();
    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
