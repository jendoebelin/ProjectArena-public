// Project Arena gameplay simulation. See game.h for provenance conventions; rules quoted from the original's
// English text are in docs/game_text_en.txt.
#include "game.h"
#include <algorithm>
#include <chrono>
#include <cstring>

static const Vec3 kUp{0, 1, 0};

float Game::rnd() {
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return (rng & 0xFFFFFF) / float(0x1000000);
}

Pose Game::handPose(int p, int h) const {
    const PlayerState& s = pl[p];
    Pose g = s.in.hand[h].grip;
    if (s.isBot && s.botHandSet) g.q = s.botPhysQ[h];   // (a bot through a throw: its arm drawn turned, its rules as before)
    return g;
}
Vec3 Game::launcherPoint(int p, int h) const { return handPose(p, h).transform(launcherLocal(h)); }
Vec3 Game::catcherPoint(int p, int h) const { return handPose(p, h).transform(tun.catcherOffset); }
// how far from the catcher a ball is caught: its half height and the ball's size (HANDS: further on hands)
float Game::catchReach(int p) const { return tun.catchHalfHeight * (pl[p].onHands ? tun.handsReach : 1.f) + ballRadius(p); }
Vec3 Game::knucklePoint(int p, int h) const { return knucklePose(p, h).p; }
Pose Game::knucklePose(int p, int h) const {
    Vec3 o = tun.knuckleOffsetNow();
    if (h == 0) o.x = -o.x;   // left hand mirror (HandnessRoot)
    const Pose g = handPose(p, h);
    return {g.q, g.transform(o)};
}
Vec3 Game::recentHandVel(int p, int h, const Vec3& local, float t) const {
    // velocity of a grip-local point over a short window, from the recorded grip poses
    const HandState& hs = pl[p].hands[h];
    if (hs.histN < 2) return {};
    int newest = (hs.histHead + 63) & 63, oldest = newest;
    (void)t;   // (counted back from the newest sample: HAND TIMES, see handVelocity)
    for (int i = 1; i < hs.histN; ++i) {
        int k = (newest - i + 64) & 63;
        oldest = k;
        if (hs.histT[newest] - hs.histT[k] >= tun.handVelWindow) break;
    }
    float dt = hs.histT[newest] - hs.histT[oldest];
    if (dt <= 1e-4f) return {};
    return (hs.gripHist[newest].transform(local) - hs.gripHist[oldest].transform(local)) / dt;
}
bool Game::hitsBox(const Pose& box, const Vec3& half, const Vec3& from, const Vec3& to, float r, Vec3& n,
                   float* entry) const {
    Quat inv = box.q.conj();
    Vec3 a = inv.rotate(from - box.p), b = inv.rotate(to - box.p);
    Vec3 e = half + Vec3{r, r, r};
    float t0 = 0, t1 = 1;
    Vec3 d = b - a;
    const float* pa = &a.x; const float* pd = &d.x; const float* pe = &e.x;
    int axis = -1;
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(pd[i]) < 1e-8f) { if (pa[i] < -pe[i] || pa[i] > pe[i]) return false; continue; }
        float ta = (-pe[i] - pa[i]) / pd[i], tb = (pe[i] - pa[i]) / pd[i];
        if (ta > tb) std::swap(ta, tb);
        if (ta > t0) { t0 = ta; axis = i; }
        t1 = std::min(t1, tb);
        if (t0 > t1) return false;
    }
    if (axis < 0) {   // already overlapping at segment start: push out along the least-penetrated face
        float best = 1e9f;
        for (int i = 0; i < 3; ++i) { float pen = pe[i] - std::fabs(pa[i]); if (pen < best) { best = pen; axis = i; } }
    }
    Vec3 ln{};
    (&ln.x)[axis] = (pa[axis] + pd[axis] * t0) >= 0 ? 1.f : -1.f;
    n = box.q.rotate(ln);
    if (dot(n, to - from) > 0) n = -n;
    if (entry) *entry = t0;
    return true;
}
// WALL GRIP (BOUNCES, 0.3.22; the contact from pull request #26): the ball, a solid sphere of this radius, meets a
// surface (normal n toward the ball, moving at surfaceVel). Per unit mass: the normal impulse jn = -(1 + e) un; the
// slip at the contact point (the arm -R n) is the sideways motion plus spin x arm; the impulse that would stop it is
// -2/7 of it (inertia 2/5 m R^2), at most friction * jn (Coulomb). It changes the spin by 5 / (2 R^2) (arm x jt) (at most
// maxSpin). Returns the new velocity (the spin changed in b); a ball already leaving keeps its own
static Vec3 bounceWithFriction(Ball& b, const Vec3& n, const Vec3& surfaceVel, float radius, float restitution,
                               float friction, float maxSpin) {
    const Vec3 rel = b.vel - surfaceVel;
    const float un = dot(rel, n);
    if (un >= 0.f) return b.vel;
    const float jn = -(1.f + restitution) * un;
    const Vec3 arm = -n * radius;
    const Vec3 slip = rel - n * un + cross(b.spin, arm);
    Vec3 jt = slip * (-2.f / 7.f);
    const float m = length(jt);
    if (m > friction * jn) jt *= friction * jn / m;
    b.spin += cross(arm, jt) * (2.5f / (radius * radius));
    const float s = length(b.spin);
    if (s > maxSpin) b.spin *= maxSpin / s;
    return b.vel + n * jn + jt;
}
Vec3 Game::deflectVelocity(Ball& b, const Vec3& n, const Vec3& vs, bool punch, float contactRadius) const {
    Vec3 out;
    // (KNUCKLE RETURNS: PUNCH, 0.3.25: less of the incoming speed back, and the fist's own speed along the guard's face
    // counting more; a shield's block as ever)
    const bool punchFeel = punch && tun.punchReturnsNow();
    const bool fullPunch = punchFeel && tun.fullPunchNow();   // (FULL EFFORT, 0.3.26: PUNCH's numbers over fullEffort)
    const float e = fullPunch ? tun.punchRestitution / tun.punchEffortNow() : punchFeel ? tun.punchRestitution : tun.deflectRestitution;
    if (contactRadius > 0.f) {   // (WALL GRIP: the guard grips it; its spin as the contact leaves it)
        out = bounceWithFriction(b, n, vs, contactRadius, e, tun.knuckleFriction, tun.maxSpin);
    } else {
        Vec3 rel = b.vel - vs;
        float vn = dot(rel, n);
        if (vn < 0) rel = rel - n * ((1.f + e) * vn);
        out = rel + vs;
        b.spin *= 0.5f;
    }
    if (punchFeel) {
        const float into = dot(vs, n);   // (the fist driven out through the ball: its speed that way)
        if (into > 0.f) out += n * ((fullPunch ? tun.punchGain / tun.punchEffortNow() : tun.punchGain) * into);   // (MAX EFFORT, 0.3.27)
    }
    return out;
}
void Game::deflectMoving(Ball& b, const Vec3& n, const Vec3& vs, int deflector, float assistDeg, const Vec3& from,
                         bool punch, float contactRadius) {
    Vec3 out = deflectVelocity(b, n, vs, punch, contactRadius);
    if (punch) {
        // a knuckle-guard hit is a punch: follow the fist's motion and always send the ball toward the opponent's end
        float hs = length(vs);
        if (hs > 1.5f) out = normalize(lerp(normalize(out), vs / hs, 0.5f)) * length(out);
        // (toward: the deflector's facing; two players: +X for player 0, -X for player 1, as it always was)
        const Vec3 toward = facing(deflector);
        float sp0 = length(out);
        Vec3 d = sp0 > 1e-4f ? out / sp0 : toward;
        const float along = dot(d, toward);
        if (along < 0.35f) { d = d - toward * along + toward * 0.35f; d = normalize(d); }
        out = d * sp0;
    }
    float cap = tun.projectileMaxSpeed + tun.perStrike() * strikesHeld(deflector);
    float sp = clampf(length(out), tun.minSpeed, cap);
    Vec3 dir = normalize(out), tgt = assistDir(deflector, from, normalize(out));
    float ang = std::acos(clampf(dot(dir, tgt), -1.f, 1.f));
    if (ang > 1e-4f) dir = normalize(lerp(dir, tgt, std::min(1.f, deg2rad(assistDeg) / ang)));
    b.vel = dir * sp;
    b.speedLimit = sp;
    b.instigator = deflector;
    b.bankAimPending = false;   // (BANK ASSIST: a throw's, not a block's)
    b.bankTurn = {};
    b.rechargePending = false;
    b.scored = false;
    b.timer = 0;   // (the self-hit grace, after a block as after a throw)
    b.progX = b.pos.x; b.progZ = b.pos.z; b.progT = 0;
}
void Game::classicDeflect(Ball& b, int owner, int q, bool knuckle, const Vec3& n, const Vec3& vs, const Vec3& from) {
    const Vec3 vin = b.vel;
    const float sIn = length(vin), hs = length(vs);
    const bool own = knuckle && owner == q;   // (your own ball off your guard: JUGGLING)
    Vec3 rel = vin - vs;
    const float vn = dot(rel, n);
    if (vn < 0.f) rel -= n * (2.f * vn);   // (off the plane, its speed against the hand's)
    const Vec3 dr = length(rel) > 1e-4f ? normalize(rel) : n;
    float t = std::min(1.f, hs / tun.classicFullHand);
    if (!knuckle && dot(vs, vin) > 0.f) t = 0.f;   // (a shield moving away with the ball: a plain bounce)
    const Vec3 dv = hs > 1e-4f ? vs / hs : dr;
    Vec3 out = lerp(dr, dv, t) * (sIn + tun.classicDeflectAdd * t);   // (not made whole again, as the reference's)
    if (!knuckle) {   // (a shield's glance: the ball's slide across its face spins it)
        const Vec3 slide = (vin - vs) - n * dot(vin - vs, n);
        b.spin += cross(n, slide) * (tun.classicFriction * ballRadius(owner));
        const float w = length(b.spin);
        if (w > tun.classicMaxSpin) b.spin *= tun.classicMaxSpin / w;
    }
    const float cap = tun.projectileMaxSpeed + tun.classicCapExtra + tun.speedIncreasePerStrike * strikesHeld(q);
    const float sp = clampf(length(out), tun.minSpeed, cap);
    Vec3 dir = length(out) > 1e-4f ? normalize(out) : dr;
    if (!own && sp > tun.classicTossSpeed) {
        if (!knuckle && tun.curveAssistNow() && q < np && !pl[q].isBot && !octagon())   // (CURVE ASSIST, as a throw's)
            b.spin = curveAssistSpin(q, from, dir, sp, b.spin);
        const float deg = knuckle ? tun.classicKnuckleAssistDeg : tun.classicShieldAssistDeg;   // (the reference's pro, either format)
        const Vec3 tgt = assistDir(q, from, dir);
        const float ang = std::acos(clampf(dot(dir, tgt), -1.f, 1.f));
        if (ang > 1e-4f) dir = normalize(lerp(dir, tgt, std::min(1.f, deg2rad(deg) / ang)));
    }
    b.vel = dir * sp;
    b.speedLimit = sp;
    b.instigator = q;
    b.bankAimPending = false;
    b.bankTurn = {};
    b.rechargePending = false;
    b.scored = false;
    b.timer = 0;
    b.progX = b.pos.x; b.progZ = b.pos.z; b.progT = 0;
    b.quietUntil = now + tun.classicQuiet;
    b.juggling = own;
    if (own) { b.state = BallState::Flying; b.homing = b.fouled = false; }
}
Pose Game::shieldLocal(int h) const {
    // Candidate placements (grip space: +X right, +Y up/thumb, -Z forward). side = +1 right hand, -1 left hand.
    float side = h == 1 ? 1.f : -1.f;
    if (tun.classicThrowNow())   // (THE CLASSIC HOLD: the original's own place, the held ball before it)
        return {gripEuler(tun.classicShieldRot, h == 0), {side * tun.classicShieldPos.x, tun.classicShieldPos.y, tun.classicShieldPos.z}};
    switch (tun.shieldPlacement & 3) {
    default:
    case 0: return {Quat{}, tun.shieldOffset};                                                // above, ahead (ShieldTransform)
    // on the back of the hand, standing out from the outside of the arm and running back along the forearm (plate
    // normal = grip X, long side along the forearm), as in the owner's reference from the original (2026-10-17)
    case 1: return {gripEuler(tun.shieldBackRot, h == 0), {side * tun.shieldBackPos.x, tun.shieldBackPos.y, tun.shieldBackPos.z}};
    case 2: return {Quat::axisAngle({0, 0, 1}, -side * kPi * 0.5f), {side * 0.10f, 0.0f, -0.08f}};   // back of the hand
    case 3: return {Quat::axisAngle({0, 0, 1}, side * kPi * 0.5f), {-side * 0.10f, 0.0f, -0.08f}};   // palm side
    }
}
static float segSegDist(const Vec3& p1, const Vec3& q1, const Vec3& p2, const Vec3& q2) {
    const Vec3 d1 = q1 - p1, d2 = q2 - p2, r = p1 - p2;
    const float a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r), c = dot(d1, r), b = dot(d1, d2);
    float s = 0, t = 0;
    const float den = a * e - b * b;
    if (den > 1e-9f) s = clampf((b * f - c * e) / den, 0.f, 1.f);
    t = e > 1e-9f ? (b * s + f) / e : 0.f;
    if (t < 0) { t = 0; s = a > 1e-9f ? clampf(-c / a, 0.f, 1.f) : 0.f; }
    else if (t > 1) { t = 1; s = a > 1e-9f ? clampf((b - c) / a, 0.f, 1.f) : 0.f; }
    return length((p1 + d1 * s) - (p2 + d2 * t));
}
float Game::fistGap(int p0, int h0, int p1, int h1) const {
    const Pose& g0 = pl[p0].in.hand[h0].grip;
    const Pose& g1 = pl[p1].in.hand[h1].grip;
    return segSegDist(g0.transform(tun.fistBack), g0.transform(tun.fistFront), g1.transform(tun.fistBack), g1.transform(tun.fistFront));
}
Pose Game::shieldPose(int p, int h) const { return handPose(p, h) * shieldLocal(h); }
Vec3 Game::strikeZoneCenter(int p) const {
    if (p < 2) {   // (as it always was: behind player 0 is -X)
        float back = p == 0 ? -1.f : 1.f;
        return tun.start[p] + Vec3{back * tun.strikeZoneBack, tun.strikeZoneHeight, 0};
    }
    return tun.start[p] - facing(p) * tun.strikeZoneBack + Vec3{0, tun.strikeZoneHeight, 0};
}
Vec3 Game::peakAngVel(int p, int h, float t) const {
    const HandState& hs = pl[p].hands[h];
    Vec3 best{};
    for (int i = 0; i < hs.histN; ++i) {
        int k = (hs.histHead - 1 - i + 128) & 63;
        if (hs.histT[(hs.histHead + 63) & 63] - hs.histT[k] > tun.spinWindow) break;   // (from the newest sample)
        if (length2(hs.angHist[k]) > length2(best)) best = hs.angHist[k];
    }
    return best;
}
// THE CLASSIC THROW's spin: the hand's turn from classicSpinHalf before the release to its newest sample (classicSpinHalf
// after), as the original's (Tunables::classicSpinHalf)
Vec3 Game::classicSpin(int p, int h, float releaseT) const {
    const HandState& hs = pl[p].hands[h];
    if (hs.histN < 2 || releaseT < 0) return {};
    const int newest = (hs.histHead + 63) & 63;
    const float want = releaseT - tun.classicSpinHalf;
    int k0 = newest;
    float best = 1e9f;
    for (int i = 0; i < hs.histN; ++i) {
        const int k = (newest - i + 64) & 63;
        const float d = std::fabs(hs.histT[k] - want);
        if (d < best) { best = d; k0 = k; }
        if (hs.histT[k] < want - 0.05f) break;
    }
    const float dt = hs.histT[newest] - hs.histT[k0];
    if (dt < 0.01f) return {};
    Quat q = hs.gripHist[newest].q * hs.gripHist[k0].q.conj();
    if (q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};   // (the shorter way round)
    const float s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    if (s < 1e-6f) return {};
    const float rate = std::min(2.f * std::atan2(s, q.w) / dt, tun.maxSpin);
    return Vec3{q.x, q.y, q.z} * (rate / s);
}
Vec3 Game::chestPoint(int p) const { return pl[p].in.head.p - Vec3{0, 0.35f, 0}; }
int Game::team(int p) const {
    if (np == 2) return p;
    const int m = teamsNow();   // (FIREBALL BLITZ: everyone for themselves, unless the room can play in teams: 0.3.24)
    if (m == TEAMS_2V2) return p < 2 ? 0 : 1;   // partners in opposite corners (FIREBALL BLITZ: across the ring)
    if (m == TEAMS_3V1) return p == tun.theOne ? 1 : 0;
    return p;
}
int Game::teamsIn() const {
    unsigned in = 0;
    for (int p = 0; p < np; ++p) if (alive(p)) in |= 1u << (team(p) & 3);
    int n = 0;
    for (; in; in &= in - 1) ++n;
    return n;
}
int Game::maxHealth(int p) const {
    return std::max(1, tun.health) * (np == 4 && teamsNow() == TEAMS_3V1 && p == tun.theOne ? 3 : 1);
}
int Game::leader() const {
    int w = -1, top = -1;
    for (int t = 0; t < teamCount(); ++t) {
        const int sc = teamScore(t);
        if (sc > top) { top = sc; w = t; } else if (sc == top) w = -1;
    }
    return w;
}
int Game::teamScore(int t) const {
    int s = 0;
    for (int p = 0; p < np; ++p) if (team(p) == t) s += pl[p].score;
    return s;
}
Vec3 Game::facing(int p) const {
    Vec3 d{-tun.start[p].x, 0, -tun.start[p].z};
    const float l = length(d);
    return l > 1e-4f ? d / l : Vec3{p == 1 ? -1.f : 1.f, 0, 0};
}
int Game::aimTarget(int p, const Vec3& from, const Vec3& dir) const {
    if (np == 2) return 1 - p;
    int best = -1;
    float bd = -2.f;
    for (int q = 0; q < np; ++q) {
        if (!rivals(p, q)) continue;
        const float d = dot(normalize(chestPoint(q) - from), dir);
        if (d > bd) { bd = d; best = q; }
    }
    return best >= 0 ? best : (p + 1) % np;
}

Vec3 Game::assistDir(int p, const Vec3& from, const Vec3& dir) const {
    if (aimAt[p].empty()) return normalize(chestPoint(aimTarget(p, from, dir)) - from);
    Vec3 to = dir;   // (TRAINING: the point nearest the ball's line)
    float best = -2.f;
    for (const Vec3& t : aimAt[p]) {
        const Vec3 d = normalize(t - from);
        if (dot(d, dir) > best) { best = dot(d, dir); to = d; }
    }
    return to;
}
float Game::throwSpeedFromHandSpeed(float s, int thrower) const {
    // lerp(minThrown, maxThrown + strikes * SpeedIncreasePerStrike, t)
    float t = clampf((s - tun.minInputSpeed) / std::max(1e-3f, tun.maxInputSpeed - tun.minInputSpeed), 0.f, 1.f);
    // (THROW POWER: NATURAL, 0.3.25: a person's throw on a curve, light throws slow; a bot's arm is its level, as ever)
    if (tun.naturalThrowNow() && thrower >= 0 && thrower < kMaxPlayers && !pl[thrower].isBot) {
        // (FULL EFFORT, 0.3.26: top speed only from fullEffort times the hand speed; FIRM, 0.3.27: firmThrowEffort)
        if (tun.fullThrowNow())
            t = clampf((s - tun.minInputSpeed) / std::max(1e-3f, (tun.maxInputSpeed - tun.minInputSpeed) * tun.throwEffortNow()), 0.f, 1.f);
        t = std::pow(t, tun.throwCurve);
    }
    int strikes = strikesHeld(thrower);
    return lerpf(tun.projectileMinSpeed, tun.projectileMaxSpeed + strikes * tun.perStrike(), t);
}

Vec3 Game::handVelocity(int p, int h, float t) const {
    // Average velocity of the launcher point over ThrowHandler.AverageVelocityWindowSizeSeconds.
    const HandState& hs = pl[p].hands[h];
    if (hs.histN < 2) return {};
    int newest = (hs.histHead + 63) & 63;
    int oldest = newest, seen = 1;
    const bool hands = pl[p].onHands;
    // (HANDS: a bare hand on RELEASE: SWING over its own window: Tunables::swingThrowWindow)
    float window = hands && pl[p].in.hand[h].bare && pl[p].in.hand[h].swing ? tun.swingThrowWindow : tun.throwVelocityWindow;
    // (THE CLASSIC THROW, on controllers: a SLAP SHOT's hand counts since the catch only, Tunables::classicSlapMin)
    if (tun.classicThrowNow() && !pl[p].in.hand[h].bare && hs.heldT >= 0 && hs.heldT <= hs.histT[newest])
        window = std::min(window, std::max(tun.classicSlapMin, hs.histT[newest] - hs.heldT));
    for (int i = 1; i < hs.histN; ++i) {
        int k = (newest - i + 64) & 63;
        // (HANDS: only from samples where the hand was seen, once there are enough of them: on hands, one lost behind the
        // back holds its last place, and the jump back to the real hand made a throw out of view a drop or a wild throw;
        // with too few seen since (a hand just back in view), from before the gap too: 2 samples read as standing
        // still; owner's tests, 2026-11-15. Controllers: every sample, as ever)
        if (hands) {
            if (!hs.histSeen[k]) { if (seen >= 4) break; }
            else ++seen;
        }
        oldest = k;
        // (counted back from the newest sample, not from `t`: a player's samples online are timed by their headset
        // and run a fixed delay behind the host's clock, which cut the window short and made throws faster, owner's
        // tests 2026-11-11; the same as before wherever the newest sample is now)
        if (hs.histT[newest] - hs.histT[k] >= window) break;
    }
    float dt = hs.histT[newest] - hs.histT[oldest];
    if (dt <= 1e-4f) return {};
    // (THROW POWER: CLASSIC, 0.3.33: the controller's own speed, as the original's, not the launcher point's)
    if (tun.classicThrowNow()) return (hs.gripHist[newest].p - hs.gripHist[oldest].p) / dt;
    return (hs.hist[newest] - hs.hist[oldest]) / dt;
}

const char* eventName(EventType t) {
    switch (t) {
    case EventType::Spawn: return "Spawn";               case EventType::Grab: return "Grab";
    case EventType::Throw: return "Throw";               case EventType::ThrowFail: return "ThrowFail";
    case EventType::Bounce: return "Bounce";             case EventType::ShieldBlock: return "ShieldBlock";
    case EventType::ShieldBreak: return "ShieldBreak";   case EventType::HitPlayer: return "HitPlayer";
    case EventType::Returned: return "Returned";         case EventType::Caught: return "Caught";
    case EventType::Foul: return "Foul";                 case EventType::RoundStart: return "RoundStart";
    case EventType::RoundEnd: return "RoundEnd";         case EventType::MatchEnd: return "MatchEnd";
    case EventType::Countdown: return "Countdown";       case EventType::KnuckleBlock: return "KnuckleBlock";
    case EventType::Recharge: return "Recharge";         case EventType::Strike: return "Strike";
    case EventType::Overtime: return "Overtime";         case EventType::SpawnRise: return "SpawnRise";
    case EventType::FistBump: return "FistBump";       case EventType::LeadChange: return "LeadChange";
    case EventType::Knockout: return "Knockout";       case EventType::Fizzle: return "Fizzle";
    case EventType::RingClose: return "RingClose";
    }
    return "?";
}

void Game::setArena(const std::vector<CollisionTri>& tris) {
    arenaKind = -1;
    auto A = std::make_shared<ArenaData>();
    A->tris = tris;
    if (tris.empty()) { arena = A; return; }
    Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    auto grow = [](Vec3& l, Vec3& h, const Vec3& v) {
        l = {std::min(l.x, v.x), std::min(l.y, v.y), std::min(l.z, v.z)};
        h = {std::max(h.x, v.x), std::max(h.y, v.y), std::max(h.z, v.z)};
    };
    for (CollisionTri& t : A->tris) {
        t.mid = (t.a + t.b + t.c) / 3.f;
        t.rad = std::max(length(t.a - t.mid), std::max(length(t.b - t.mid), length(t.c - t.mid)));
        for (const Vec3* v : {&t.a, &t.b, &t.c}) grow(lo, hi, *v);
    }
    if (A->tris.size() > 65535) { arena = A; return; }   // (no grid: every triangle is tested)
    const Vec3 pad{ArenaData::kPad, ArenaData::kPad, ArenaData::kPad};
    A->lo = lo - pad;
    for (int i = 0; i < 3; ++i) A->n[i] = std::max(1, (int)std::ceil(((&hi.x)[i] + ArenaData::kPad - (&A->lo.x)[i]) / ArenaData::kCell));
    const size_t cells = size_t(A->n[0]) * A->n[1] * A->n[2];
    // each triangle in every cell its box (grown by kPad) touches: count, then fill, in triangle order
    auto range = [&](const CollisionTri& t, int c0[3], int c1[3]) {
        Vec3 l{1e9f, 1e9f, 1e9f}, h{-1e9f, -1e9f, -1e9f};
        for (const Vec3* v : {&t.a, &t.b, &t.c}) grow(l, h, *v);
        for (int i = 0; i < 3; ++i) {
            c0[i] = std::max(0, (int)std::floor(((&l.x)[i] - ArenaData::kPad - (&A->lo.x)[i]) / ArenaData::kCell));
            c1[i] = std::min(A->n[i] - 1, (int)std::floor(((&h.x)[i] + ArenaData::kPad - (&A->lo.x)[i]) / ArenaData::kCell));
        }
    };
    std::vector<uint32_t> count(cells + 1, 0);
    for (int pass = 0; pass < 2; ++pass) {
        if (pass == 1) {
            A->first.assign(cells + 1, 0);
            for (size_t c = 0; c < cells; ++c) A->first[c + 1] = A->first[c] + count[c];
            A->items.resize(A->first[cells]);
            A->planes.resize(A->items.size());
            std::fill(count.begin(), count.end(), 0);
        }
        for (size_t k = 0; k < A->tris.size(); ++k) {
            int c0[3], c1[3];
            range(A->tris[k], c0, c1);
            const CollisionTri& tk = A->tris[k];
            Vec3 pn = cross(tk.b - tk.a, tk.c - tk.a);
            const float area = length(pn);
            pn = area > 1e-6f ? pn / area : Vec3{};
            const ArenaData::Plane pl1{pn, dot(pn, tk.a)};
            for (int z = c0[2]; z <= c1[2]; ++z)
                for (int y = c0[1]; y <= c1[1]; ++y)
                    for (int x = c0[0]; x <= c1[0]; ++x) {
                        const size_t c = (size_t(z) * A->n[1] + y) * A->n[0] + x;
                        if (pass == 1) {
                            A->items[A->first[c] + count[c]] = (uint16_t)k;
                            A->planes[A->first[c] + count[c]] = pl1;
                        }
                        ++count[c];
                    }
        }
    }
    arena = A;
}

void Game::reset(bool player1IsBot) { resetWithBots(player1IsBot ? 2u : 0u); }
void Game::resetWithBots(uint32_t botMask) {
    np = tun.players == 4 ? 4 : 2;
    if (np == 4) tun.advanced = false;   // FOUR CORNERS: Basic's rules (and no shot clock: stepPlayer)
    // FIREBALL BLITZ: everyone in the ring until the countdown (who is there plays), no fireballs
    startMask = ringMask = (uint8_t)((1u << np) - 1u);
    ringCloseAt = -1;
    lastKnockBy = -1;
    for (auto& row : fire) for (Ball& f : row) { f = Ball{}; f.state = BallState::Dead; }
    if (octagon()) layoutRing(ringMask);
    for (int p = 0; p < kMaxPlayers; ++p) {
        PlayerState& s = pl[p];
        s = PlayerState{};
        if (p >= np) continue;
        s.isBot = (botMask >> p) & 1u;
        s.botStance = -1;   // (a bot's stance: picked as its first step, new each match)
        s.in.head.p = tun.start[p] + Vec3{0, 1.65f, 0};
        spawnBall(p);
        s.ball.pos = idlePoint(p);
        s.botTimer = 1.0f;
        s.health = tun.health;
    }
    match = MatchState::WaitingForPlayers;
    stateTimer = 0;
    meetBumped = false;
    meetLitT[0] = meetLitT[1] = -1;
    round = 0;
    overtime = false;
    roundClock = tun.advanced ? tun.advancedRoundTime : tun.basicMatchTime;
    lastRoundWinner = matchWinner = -1;
    events.clear();
}

Vec3 Game::meetRing(int p) const {
    float y = 0.5f * ((pl[0].in.headTracked ? pl[0].in.head.p.y : 1.62f) + (pl[1].in.headTracked ? pl[1].in.head.p.y : 1.62f));
    return {p == 0 ? -tun.meetRingX : tun.meetRingX, clampf(y - 0.45f, 0.9f, 1.5f), 0.f};   // chest height between them
}
bool Game::inMeetRing(int p, int h) const {
    const HandInput& hi = pl[p].in.hand[h];
    if (!hi.tracked) return false;
    const Vec3 d = handPose(p, h).transform(tun.fistFront) - meetRing(p);
    return std::fabs(d.x) < tun.meetRingDepth && d.y * d.y + d.z * d.z < tun.meetRingRadius * tun.meetRingRadius;
}
bool Game::meetLit(int p, int h) const {
    const HandInput& hi = pl[p].in.hand[h];
    return (hi.trigger > 0.5f || hi.squeeze > 0.5f) && inMeetRing(p, h);
}
void Game::useArena(int kind, const std::vector<CollisionTri>& classic) {
    using namespace exparena;
    const int gut = kind != ARENA_OCTAGON ? tun.gutterNow() : 0;   // (THE GUTTER, 0.3.27)
    if (arenaKind != kind || arenaGutter != gut) {   // (the collision only when it changes: callers may ask every frame)
        const bool wasOct = arenaKind == ARENA_OCTAGON, sameKind = arenaKind == kind;
        std::vector<CollisionTri> tris = kind == ARENA_CORNERS ? collision() : kind == ARENA_FOURCORNERS ? collision(true)
                 : kind == ARENA_DIAMOND ? diamondCollision(tun.solidPlatforms) : kind == ARENA_OCTAGON ? std::vector<CollisionTri>{} : classic;
        // (THE GUTTER: its facets as strips a metre long, two triangles each, facing into the room)
        for (const GutterStrip& s : gutterStrips(kind, Tunables::gutterRadiusOf(gut))) {
            const int seg = std::max(1, (int)std::ceil((s.x1 - s.x0) - 1e-3f));
            for (int i = 0; i < seg; ++i) {
                const float x0 = s.x0 + (s.x1 - s.x0) * i / seg, x1 = s.x0 + (s.x1 - s.x0) * (i + 1) / seg;
                const Vec3 p[4] = {s.a + s.dir * x0, s.b + s.dir * x0, s.b + s.dir * x1, s.a + s.dir * x1};
                for (int k = 0; k < 2; ++k) {
                    CollisionTri t;
                    t.a = p[0]; t.b = p[1 + k]; t.c = p[2 + k];
                    if (dot(cross(t.b - t.a, t.c - t.a), s.n) < 0) std::swap(t.b, t.c);
                    t.n = s.n; t.tags = s.tags;
                    tris.push_back(t);
                }
            }
        }
        setArena(tris);
        arenaKind = kind;
        arenaGutter = gut;
        if (!sameKind && (wasOct || kind == ARENA_OCTAGON)) {   // (FIREBALL BLITZ moves the players; everywhere else they stand where they always did; THE GUTTER alone: they stay)
            const Tunables def;
            for (int p = 0; p < kMaxPlayers; ++p) { tun.start[p] = def.start[p]; tun.spawner[p] = def.spawner[p]; }
            uint32_t bots = 0;
            for (int p = 0; p < np; ++p) bots |= pl[p].isBot ? 1u << p : 0u;
            resetWithBots(bots);
        }
    }
    if (kind == ARENA_OCTAGON) {
        tun.foulLineX = 0.f;   // (no foul line: every throw is out in the room)
        tun.outLow = -1.f; tun.outHigh = kOctH + 1.f; tun.outX = tun.outZ = 12.f;
        return;
    }
    if (kind == ARENA_CORNERS || kind == ARENA_FOURCORNERS) {
        tun.foulLineX = kFoulLineX;
        tun.outLow = kFloor - 0.6f; tun.outHigh = kCeiling + 0.6f; tun.outX = tun.outZ = kCorner + 0.7f;
    } else if (kind == ARENA_DIAMOND) {
        tun.foulLineX = 4.73f;
        tun.outLow = kRollCY - kRollReach - 0.6f; tun.outHigh = kRollCY + kRollReach + 0.6f;
        tun.outX = kRollLen + 0.7f; tun.outZ = kRollReach + 0.35f * (kRollW - kRollH) + 0.6f;
    } else {
        tun.foulLineX = 4.73f;
        tun.outLow = -1.f; tun.outHigh = 6.f; tun.outX = 11.f; tun.outZ = 4.f;
    }
}
void Game::spawnBall(int p) {
    Ball& b = pl[p].ball;
    b.state = BallState::Spawning;
    b.timer = tun.respawnDelay + tun.postSpawnDelay + tun.spawnPreTime + tun.spawnRiseTime;
    b.vel = {};
    b.spin = {};
    b.bankTurn = {};
    b.bankAimPending = false;
    b.heldHand = -1;
    b.instigator = p;
    b.charged = true;              // ABrawlProjectileSpawner::SpawnProjectileWithShieldRecharge
    b.scored = false;
    b.rechargePending = false;
    b.bounces = 0;
    b.fouled = b.homing = false;
    b.hitWaitAt = b.blockWaitAt = -1;
    b.scale = strikeScale(strikesHeld(p));
}

// A ball that hit someone comes home up from the floor as every other does (the owner, 2026-12-23, the 0.3.33 match with
// astrobleem: "the ball appeared in front of you not spinning. It didn't spawn from the floor like normal"): from the
// first version it was out of sight 0.7 s, then on its pad at once. Hidden respawnDelay + postSpawnDelay (0.2 s), then
// the whole rise, to be taken from its start (grabbable), so nobody waits longer for it. Its charge stays as it was
void Game::riseAfterHit(Ball& b) {
    b.state = BallState::Spawning;
    b.timer = tun.respawnDelay + tun.postSpawnDelay + tun.spawnRiseTime;
    b.spin = {};
}

float Game::strikeScale(int n) const {
    // (BALL GROWTH: CLASSIC, 0.3.32: the reference's, its volume a quarter more a strike; within the cap all the same)
    // (no cap but the reference's last strike: the owner, 2026-12-21, "the same values they remember"; 22.6 cm at 42)
    if (tun.ballGrowthNow() == 4) return std::cbrt(1.f + tun.scaleIncreasePerStrike * (float)std::max(0, std::min(n, tun.classicMaxStrikes)));
    int early = std::min(n, tun.fullScaleSteps), late = std::max(0, n - tun.fullScaleSteps);
    const float full = std::min(tun.maxBallScaleNow(), 1.f + tun.scaleIncreasePerStrike * early + tun.lateScaleIncreasePerStrike * late);
    return 1.f + (full - 1.f) * tun.growthShare();   // (BALL GROWTH: that share of the regulation growth)
}

void Game::launch(int p, int h, Vec3 dir, float speed, Vec3 spin, bool assist) {
    Ball& b = pl[p].ball;
    // (CURVE ASSIST, 0.3.27: a person's throw with spin, before AIM ASSIST, as the reference game's)
    if (assist && !octagon() && tun.curveAssistNow() && p < np && !pl[p].isBot && aimAt[p].empty())
        spin = tun.classicThrowNow() ? classicCurveSpin(p, b.pos, normalize(dir), speed, spin)
                                     : curveAssistSpin(p, b.pos, normalize(dir), speed, spin);
    if (assist && !octagon()) {   // (FIREBALL BLITZ: none; a fireball's drop is part of the aim)
        const Vec3 raw = dir, to = assistDir(p, b.pos, dir);
        const float deg = tun.aimAssistDeg();   // (AIM ASSIST: the rules' own, Basic MEDIUM and Advanced LOW, or the room's)
        const float ang = std::acos(clampf(dot(dir, to), -1.f, 1.f));
        if (ang > 1e-4f) dir = normalize(lerp(dir, to, std::min(1.f, deg2rad(deg) / ang)));
        // (AIM OFF WALLS, 0.3.27: a person's throw, its bounces counted; TRAINING's targets as ever)
        if (deg > 0.f && tun.aimOffWallsNow() && p < np && !pl[p].isBot && aimAt[p].empty())
            dir = aimOffWallsDir(p, b.pos, raw, dir, speed, spin);
    }
    // (BANK ASSIST, BOUNCES: a player's own throw at the other player may have a bank's last leg turned; not the bots',
    // nor TRAINING's throws at its targets)
    b.bankAimPending = assist && tun.bankAssistNow() > 0 && !pl[p].isBot && aimAt[p].empty();   // (its rooms: bouncesNow)
    b.bankTurn = {};
    float sl = length(spin);
    if (sl > tun.maxSpin) spin *= tun.maxSpin / sl;
    b.state = BallState::Flying;
    b.vel = dir * std::max(speed, tun.minSpeed);
    b.speedLimit = length(b.vel);
    b.spin = spin;
    b.heldHand = -1;
    b.instigator = p;
    b.scored = false;
    b.rechargePending = true;      // "To recharge your ball, you must throw it past your foul line"
    b.bounces = 0;
    b.timer = 0;
    b.catchFrom = now + tun.recatchDelay;   // (HANDS: not caught straight back on hands)
    b.fouled = b.homing = false;
    b.hitWaitAt = b.blockWaitAt = -1;
    b.progX = b.pos.x; b.progZ = b.pos.z; b.progT = 0;
    // (THROW POWER: CLASSIC, 0.3.33: a person's throw at or under classicTossSpeed is the original's slow toss: the same
    // fields as juggling (re/knuckle/Knuckle_Returns_Research.md: small, the fixed speed off, its spawner's spring home);
    // the owner, 2026-12-22: her first throws in the original "almost fall to the ground")
    b.juggling = tun.classicThrowNow() && p >= 0 && p < np && !pl[p].isBot && speed <= tun.classicTossSpeed;
    emit(EventType::Throw, p, h, b.pos, b.speedLimit);
    if (octagon()) toFire(p);
}

void Game::serve(int p, const Vec3& from, const Vec3& dir, float speed, const Vec3& spin, bool assist) {
    pl[p].ball.pos = from;
    launch(p, -1, normalize(dir), speed, spin, assist);
    served_.push_back(events.back());   // (served between steps: the next step's events say so)
}

void Game::parkBall(int p) {
    Ball& b = pl[p].ball;
    b.state = BallState::Dead;
    b.timer = 1e9f;
    b.vel = b.spin = {};
    b.heldHand = -1;
    b.pos = tun.spawner[p] + Vec3{0, -2.f * tun.spawnDepth, 0};
}

void Game::trialFlight(int p, const Vec3& from, const Vec3& dir, float speed, const Vec3& spin, bool assist, float horizon,
                       float dt, std::vector<BallPathPt>& out) const {
    out.clear();
    Game g = *this;
    for (int q = 0; q < np; ++q) {   // (everyone out of the way)
        g.pl[q].in.head.p = {0, -50, 0};
        g.pl[q].in.headTracked = false;
        for (HandState& hs : g.pl[q].hands) hs.shieldUp = hs.knuckleUp = false;
    }
    g.serve(p, from, dir, speed, spin, assist);
    const Ball& b = g.pl[p].ball;
    out.push_back({g.now, b.pos, b.vel, false, b});
    for (float t = 0; t < horizon; t += dt) {
        g.now += dt;
        g.events.clear();
        g.stepBall(p, dt);
        bool strike = false;
        for (const GameEvent& e : g.events) strike |= e.type == EventType::Strike;
        out.push_back({g.now, b.pos, b.vel, strike, b});
        if (b.state != BallState::Flying) break;
    }
}

void Game::deflect(Ball& b, const Vec3& n, int deflector, float assistDeg, const Vec3& from) {
    float sp = length(b.vel);
    Vec3 r = b.vel - n * (2 * dot(b.vel, n));
    Vec3 dir = normalize(r), tgt = assistDir(deflector, from, dir);
    float ang = std::acos(clampf(dot(dir, tgt), -1.f, 1.f));
    if (ang > 1e-4f) dir = normalize(lerp(dir, tgt, std::min(1.f, deg2rad(assistDeg) / ang)));
    b.vel = dir * sp;
    b.instigator = deflector;      // OnRep_Instigator: scoring / zone rules follow the last deflector
    b.bankAimPending = false;      // (BANK ASSIST: a throw's, not a block's)
    b.bankTurn = {};
    b.rechargePending = false;
    b.scored = false;
    b.spin *= 0.5f;
    b.timer = 0;   // (the self-hit grace, after a block as after a throw)
    b.progX = b.pos.x; b.progZ = b.pos.z; b.progT = 0;
}

bool Game::sweepArena(const Vec3& from, const Vec3& to, float r, Vec3& hitPos, Vec3& hitN, uint32_t& tags) const {
    // Discrete test at the end point (callers sub-step finely). Picks the deepest penetration,
    // preferring tagged zones (foul/return) over plain walls when both overlap.
    float best = 1e9f;
    bool hit = false;
    Vec3 motion = to - from;
    if (!arena) return false;
    const ArenaData& A = *arena;
    auto test = [&](const CollisionTri& t) {
        if (t.rad >= 0 && length2(to - t.mid) > (t.rad + r) * (t.rad + r)) return;   // nowhere near it
        Vec3 ab = t.b - t.a, ac = t.c - t.a, ap = to - t.a;
        float d1 = dot(ab, ap), d2 = dot(ac, ap);
        Vec3 q;
        if (d1 <= 0 && d2 <= 0) q = t.a;
        else {
            Vec3 bp = to - t.b; float d3 = dot(ab, bp), d4 = dot(ac, bp);
            if (d3 >= 0 && d4 <= d3) q = t.b;
            else {
                float vc = d1 * d4 - d3 * d2;
                if (vc <= 0 && d1 >= 0 && d3 <= 0) q = t.a + ab * (d1 / (d1 - d3));
                else {
                    Vec3 cp = to - t.c; float d5 = dot(ab, cp), d6 = dot(ac, cp);
                    if (d6 >= 0 && d5 <= d6) q = t.c;
                    else {
                        float vb = d5 * d2 - d1 * d6;
                        if (vb <= 0 && d2 >= 0 && d6 <= 0) q = t.a + ac * (d2 / (d2 - d6));
                        else {
                            float va = d3 * d6 - d5 * d4;
                            if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) q = t.b + (t.c - t.b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
                            else { float den = 1.f / (va + vb + vc); q = t.a + ab * (vb * den) + ac * (vc * den); }
                        }
                    }
                }
            }
        }
        Vec3 d = to - q;
        float dist = length(d);
        if (dist >= r) return;
        Vec3 n = dist > 1e-6f ? d / dist : t.n;
        // the foul zones are a slab 5 cm over the floor with no face at the line: a ball touching its edge bounced off
        // the corner, nearly straight up, then between floor and ceiling (players, 2026-10-28). They bounce as floor.
        if (t.tags & TAG_FOUL) n = t.n;
        if (dot(motion, n) >= 0) return;   // already separating
        float score = dist - ((t.tags & (TAG_FOUL | TAG_RETURN)) ? 0.05f : 0.f);
        if (score < best) { best = score; hitPos = q + n * r; hitN = n; tags = t.tags; hit = true; }
    };
    if (r <= ArenaData::kPad && !A.first.empty()) {   // only the triangles listed for the ball's cell can touch it
        int c[3];
        for (int i = 0; i < 3; ++i) {
            c[i] = (int)std::floor(((&to.x)[i] - (&A.lo.x)[i]) / ArenaData::kCell);
            if (c[i] < 0 || c[i] >= A.n[i]) return false;   // (outside the grid: nothing within kPad)
        }
        const size_t cell = (size_t(c[2]) * A.n[1] + c[1]) * A.n[0] + c[0];
        const float near_ = r + 1e-3f;   // (1 mm to spare for rounding: the exact test below decides as ever)
        for (uint32_t k = A.first[cell]; k < A.first[cell + 1]; ++k) {
            const ArenaData::Plane& P = A.planes[k];
            if (std::fabs(dot(P.n, to) - P.d) > near_) continue;
            test(A.tris[A.items[k]]);
        }
    } else {
        for (const CollisionTri& t : A.tris) test(t);
    }
    return hit;
}

// CLASSIC's body, as the original's (0.3.33): two shapes only, a head and a torso; hips and arms are never hit. Their
// sizes are its own (the owner's copy, 2026-12-23): the head 22.7 cm deep, 17.9 wide, 25.3 high, at the eyes and turning
// with them; the torso 26.2 deep and 40.2 wide, from 7 cm over the neck to 60.5 under it, its top and bottom edges cut at 45
// degrees (the steps below); the neck 18.3 cm under the eyes and 4.9 behind them (astrobleem's test 6, 7,017 poses). His
// eight hits there lie on it: the lowest 60.5 cm under the neck, one 17 cm out at the shoulder. Ours: a ball 24 cm across
// and a capsule 33 across, down to a metre under the eyes
Pose Game::facingMiddle(const Vec3& head) { return {Quat::axisAngle({0, 1, 0}, head.x > 0 ? kPi * 0.5f : -kPi * 0.5f), head}; }
bool Game::classicBodyTouches(const Pose& head, const Vec3& pos, float r) {
    const auto near2 = [](const Vec3& q, const Vec3& c, const Vec3& half) {   // (squared, from a box)
        const float x = std::max(std::fabs(q.x - c.x) - half.x, 0.f), y = std::max(std::fabs(q.y - c.y) - half.y, 0.f),
                    z = std::max(std::fabs(q.z - c.z) - half.z, 0.f);
        return x * x + y * y + z * z;
    };
    if (length2(pos - head.p) > (1.f + r) * (1.f + r)) return false;
    if (near2(head.q.conj().rotate(pos - head.p), {0, 0, 0.0146f}, {0.0893f, 0.1267f, 0.1134f}) < r * r) return true;
    Vec3 f = head.q.rotate({0, 0, -1});
    f.y = 0;
    if (length2(f) < 1e-4f) f = facingMiddle(head.p).q.rotate({0, 0, -1});   // (looking straight up or down)
    f = normalize(f);
    const Vec3 right{-f.z, 0, f.x};
    const Vec3 d = pos - (head.p - f * 0.049f - Vec3{0, 0.183f, 0});   // (from the neck)
    const Vec3 q{dot(d, right), d.y, -dot(d, f)};
    static const float kStep[][4] = {   // under the neck: from, to; half its width, half its depth
        {-0.451f, -0.023f, 0.201f, 0.131f}, {-0.490f, -0.451f, 0.182f, 0.131f}, {-0.530f, -0.490f, 0.142f, 0.126f},
        {-0.570f, -0.530f, 0.102f, 0.100f}, {-0.605f, -0.570f, 0.064f, 0.062f}, {-0.023f, 0.023f, 0.178f, 0.108f},
        {0.023f, 0.070f, 0.132f, 0.062f}};
    for (const auto& s : kStep)
        if (near2(q, {0, (s[0] + s[1]) * 0.5f, 0.012f}, {s[2], (s[1] - s[0]) * 0.5f, s[3]}) < r * r) return true;
    return false;
}
bool Game::hitsBody(int v, const Vec3& pos, float r) const {
    if (noBodies) return false;
    return tun.classicThrowNow() ? classicBodyTouches(pl[v].in.head, pos, r) : bodyTouches(pl[v].in.head.p, pos, r);
}
bool Game::bodyTouches(const Vec3& head, const Vec3& pos, float r) const {
    if (tun.classicThrowNow()) return classicBodyTouches(facingMiddle(head), pos, r);
    if (length(pos - head) < tun.headRadius + r) return true;
    Vec3 a = head - Vec3{0, tun.torsoTop, 0};
    Vec3 b = head - Vec3{0, tun.torsoBottom, 0};
    if (b.y < 0.3f) b.y = 0.3f;
    Vec3 ab = b - a;
    float t = clampf(dot(pos - a, ab) / std::max(1e-6f, dot(ab, ab)), 0.f, 1.f);
    if (length(pos - (a + ab * t)) < tun.torsoRadius + r) return true;
    if (!octagon()) return false;
    const Vec3 hip0 = b, hip1 = head - Vec3{0, tun.hipBottom, 0};   // (FIREBALL BLITZ: the hips and seat too)
    if (hip1.y < 0.3f) return false;
    const float u = clampf((pos.y - hip1.y) / std::max(1e-4f, hip0.y - hip1.y), 0.f, 1.f);
    return length(pos - lerp(hip1, hip0, u)) < tun.hipRadius + r;
}

bool Game::bodyTouchesPath(const Vec3& head, const Vec3& from, const Vec3& to, float r) const {
    if (tun.classicThrowNow()) {
        const Pose h = facingMiddle(head);
        const int n = std::max(1, (int)std::ceil(length(to - from) / 0.04f));
        for (int i = 0; i <= n; ++i)
            if (classicBodyTouches(h, from + (to - from) * (float(i) / n), r)) return true;
        return false;
    }
    if (segSegDist(from, to, head, head) < tun.headRadius + r) return true;
    Vec3 a = head - Vec3{0, tun.torsoTop, 0}, b = head - Vec3{0, tun.torsoBottom, 0};
    if (b.y < 0.3f) b.y = 0.3f;
    return segSegDist(from, to, a, b) < tun.torsoRadius + r;
}

bool Game::hitsShield(int p, int h, const Vec3& from, const Vec3& to, float r, Vec3& n) const {
    if (!pl[p].hands[h].shieldUp) return false;
    Pose s = shieldPose(p, h);
    Quat inv = s.q.conj();
    Vec3 a = inv.rotate(from - s.p), b = inv.rotate(to - s.p);
    Vec3 e = tun.shieldHalfNow() + Vec3{r, r, r};   // (SHIELD SIZE)
    float t0 = 0, t1 = 1;
    Vec3 d = b - a;
    const float* pa = &a.x; const float* pd = &d.x; const float* pe = &e.x;
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(pd[i]) < 1e-8f) { if (pa[i] < -pe[i] || pa[i] > pe[i]) return false; continue; }
        float ta = (-pe[i] - pa[i]) / pd[i], tb = (pe[i] - pa[i]) / pd[i];
        if (ta > tb) std::swap(ta, tb);
        t0 = std::max(t0, ta); t1 = std::min(t1, tb);
        if (t0 > t1) return false;
    }
    Vec3 up = s.q.rotate(kUp);
    n = dot(to - from, up) > 0 ? -up : up;
    return true;
}

void Game::scorePoint(int scorer, int victim, const Vec3& where, int ball) {
    if (match != MatchState::InProgress) return;
    const int ledBy = np == 4 ? leader() : -1;
    // (3 v 1: THE ONE's hits count double)
    pl[scorer].score += np == 4 && tun.teamMode == TEAMS_3V1 && scorer == tun.theOne ? tun.onePoints : 1;
    if (np == 2 && tun.botAdapt && pl[scorer].isBot != pl[victim].isBot)   // MATCH MY LEVEL: toward close matches
        tun.botMatch = clampf(tun.botMatch + (pl[scorer].isBot ? -tun.botMatchStep : tun.botMatchStep), 0.f, kBotLevels - 1.f);
    pl[victim].strikesAgainst = 0;   // "If you get hit, any strikes against you are removed."
    pl[victim].strikesFor = 0;       // (four players: and the strikes they held)
    emit(EventType::HitPlayer, victim, -1, where, float(scorer), ball);
    if (np == 4 && !overtime && leader() >= 0 && leader() != ledBy) emit(EventType::LeadChange, -1, -1, {}, float(leader()));
    if (!tun.advanced) {
        if (overtime) {   // sudden death
            matchWinner = team(scorer);
            match = MatchState::MatchSummary;
            emit(EventType::MatchEnd, matchWinner, -1, {}, 0);   // (the winning team, as on the clock)
        }
    } else if (overtime || pl[scorer].score >= tun.advancedPointsToWin) {   // (overtime: a timed round's sudden death)
        endRound(scorer);
    }
}

void Game::endRound(int scorer) {
    lastRoundWinner = scorer;
    pl[scorer].roundWins++;
    match = MatchState::RoundSummary;
    stateTimer = tun.roundSummaryTime;
    emit(EventType::RoundEnd, scorer, -1, {}, float(round));
}

void Game::addStrike(int against, const Vec3& where, int ball, int by) {
    if (match != MatchState::InProgress) return;
    if (pl[against].strikesAgainst >= tun.maxStrikes) return;
    pl[against].strikesAgainst++;
    if (np == 4 && by >= 0 && by < np && pl[by].strikesFor < tun.maxStrikes) pl[by].strikesFor++;
    emit(EventType::Strike, against, -1, where, float(pl[against].strikesAgainst), ball);
}

// a flying ball's turn over h seconds: BANK ASSIST's turn still to come (BOUNCES), then the Magnus curve from its spin,
// at constant speed (SpeedLimit FixedToInitialSpeed)
static void advanceFlight(Ball& b, const Tunables& tun, float h) {
    if (length2(b.bankTurn) > 0.f && b.state == BallState::Flying && !b.fouled && !b.homing) {
        const float left = length(b.bankTurn);
        const float turn = std::min(left, deg2rad(tun.bankTurnRate) * h);
        b.vel = Quat::axisAngle(b.bankTurn / left, turn).rotate(b.vel);
        b.bankTurn *= (left - turn) / left;
    }
    if (length2(b.spin) > 1e-4f) {
        if (tun.wallsClassicNow()) {   // (CLASSIC, 0.3.27: the reference's curve, stronger the faster it flies; the spin kept)
            const float sp = length(b.vel), w = length(b.spin);
            const float side = sp > 1e-4f ? 1.f - std::fabs(dot(b.spin / w, b.vel / sp)) : 0.f;
            b.vel += cross(b.spin, b.vel) * (tun.classicMagnus * sp * side * h);
            b.vel = normalize(b.vel) * b.speedLimit;
        } else {
            b.vel += cross(b.spin, b.vel) * (tun.magnusFactor * h);
            b.vel = normalize(b.vel) * b.speedLimit;
            b.spin *= std::exp(-tun.spinDecayPerSecond * h);
        }
    }
}

// CURVE ASSIST (0.3.27): the throw flown (the game's own flight, 1/60 s steps, up to 5 s) with its spin and with it
// turned about the throw by -1, -1/2, +1/2 and +1 of curveAssistDeg, each at its rate and that times 1 -/+ curveAssistPct;
// it stops at the first surface or past the target's plane. The spin whose flight passes nearest the target is kept
// (its own on a tie): so a curve meant for them bends a little more their way, as the reference game's did
Vec3 Game::bendOver(const Vec3& vel, Vec3 spin, float dist) const {
    const float sp = length(vel), sl = length(spin);
    if (sp < 0.1f) return {};
    if (sl > tun.maxSpin) spin *= tun.maxSpin / sl;
    const Vec3 d0 = vel / sp;
    Ball f;
    f.state = BallState::Flying;
    f.vel = vel;
    f.speedLimit = sp;
    f.spin = spin;
    const float step = 1.f / 240.f;
    for (int i = 0; i < 2400 && dot(f.pos, d0) < dist; ++i) {
        advanceFlight(f, tun, step);
        f.pos += f.vel * step;
    }
    return f.pos - d0 * dot(f.pos, d0);
}

Vec3 Game::curveAssistSpin(int p, const Vec3& from, const Vec3& dir, float speed, const Vec3& spin) const {
    if (length(spin) < 1.f) return spin;
    const int q = aimTarget(p, from, dir);
    if (q < 0 || q >= np || q == p) return spin;
    const Vec3 target = chestPoint(q);
    Vec3 flat{target.x - from.x, 0, target.z - from.z};
    if (length2(flat) < 1e-4f) return spin;
    flat = normalize(flat);
    const bool pro = tun.advanced || tun.effortNow() == Tunables::EFFORT_CLASSIC;   // (CLASSIC: the pro numbers, either format)
    const float deg = pro ? tun.curveAssistDegAdvanced : tun.curveAssistDegBasic;
    const float pct = pro ? tun.curveAssistPctAdvanced : tun.curveAssistPctBasic;
    const float r = ballRadius(p), step = 1.f / 60.f;
    auto miss = [&](const Vec3& s) {
        Ball f;
        f.state = BallState::Flying;
        f.pos = from;
        f.vel = dir * std::max(speed, tun.minSpeed);
        f.speedLimit = length(f.vel);
        f.spin = s;
        float best = length(target - from);
        for (float t = 0; t < 5.f; t += step) {
            advanceFlight(f, tun, step);
            const Vec3 next = f.pos + f.vel * step, seg = next - f.pos;
            const float l2 = length2(seg), u = l2 > 1e-9f ? clampf(dot(target - f.pos, seg) / l2, 0.f, 1.f) : 0.f;
            best = std::min(best, length(f.pos + seg * u - target));
            Vec3 hp, hn;
            uint32_t tags;
            if (dot(next - target, flat) > 0.f || sweepArena(f.pos, next, r, hp, hn, tags)) break;
            f.pos = next;
        }
        return best;
    };
    Vec3 best = spin;
    float bestMiss = miss(spin);
    for (int i = -2; i <= 2; ++i)
        for (int j = -1; j <= 1; ++j) {
            if (i == 0 && j == 0) continue;
            Vec3 s = Quat::axisAngle(dir, deg2rad(deg * 0.5f * i)).rotate(spin) * (1.f + pct * j);
            const float sl = length(s);
            if (sl > tun.maxSpin) s *= tun.maxSpin / sl;
            const float m = miss(s);
            if (m < bestMiss - 1e-3f) { bestMiss = m; best = s; }
        }
    return best;
}

// THE CLASSIC THROW's curve help (0.3.33), as the reference's rooms play it: the throw flown on a copy of the game
// (everyone out of the way), its bounces counted, up to 5 s, in two passes; each tries the spin as it is, its axis turned
// about the throw (30 degrees in the first pass, 15 in the second, the one way only), its rate cut by curveAssistPctBasic
// and its rate raised as much (past maxSpin: halfway to it instead), and keeps the one passing nearest a rival's body.
// From the owner's own 49 throws there (2026-12-13 and 12-22, both ends of each known): the axis turned by 0, 15, 30 or
// 45 degrees in all, the rate cut once or twice in a third of the hard-spun ones, nothing changed after the launch
Vec3 Game::classicCurveSpin(int p, const Vec3& from, const Vec3& dir, float speed, Vec3 spin) const {
    const float rate0 = length(spin);
    if (rate0 < 1e-3f || speed <= tun.classicTossSpeed) return spin;   // (a slow toss: none)
    float rate = std::min(rate0, tun.maxSpin);
    Vec3 axis = spin / rate0;
    Vec3 body[kMaxPlayers * 4];
    int nt = 0;
    for (int q = 0; q < np; ++q)
        if (q != p && rivals(p, q))
            for (int i = 0; i < 4; ++i) body[nt++] = pl[q].in.head.p - Vec3{0, 0.3f * i, 0};
    if (nt == 0) return axis * rate;
    const auto t0 = std::chrono::steady_clock::now();
    Game g = *this;
    for (int q = 0; q < np; ++q) {   // (everyone out of the way, as aimOffWallsDir)
        g.pl[q].in.head.p = {0, -50, 0};
        g.pl[q].in.headTracked = false;
        for (HandState& hs : g.pl[q].hands) hs.shieldUp = hs.knuckleUp = false;
    }
    g.noBodies = tun.aimSharpNow();   // (SHARP: none left in the middle of the court)
    g.tun.flightSubstep = tun.aimOffWallsSubstep;
    const Ball keep = pl[p].ball;
    const float step = 1.f / 60.f;
    auto miss = [&](const Vec3& s) {
        g.pl[p].ball = keep;
        g.pl[p].ball.pos = from;
        if (g.noBodies)   // (SHARP: each try at the strikes as they are)
            for (int q = 0; q < np; ++q) { g.pl[q].strikesAgainst = pl[q].strikesAgainst; g.pl[q].strikesFor = pl[q].strikesFor; }
        g.now = now;
        g.events.clear();
        g.launch(p, -1, dir, speed, s, false);
        const Ball& f = g.pl[p].ball;
        float best = 1e9f;
        for (float t = 0; t < 5.f; t += step) {
            const Vec3 was = f.pos;
            g.now += step;
            g.events.clear();
            g.stepBall(p, step);
            const Vec3 seg = f.pos - was;
            const float l2 = length2(seg);
            for (int i = 0; i < nt; ++i) {
                const float u = l2 > 1e-9f ? clampf(dot(body[i] - was, seg) / l2, 0.f, 1.f) : 0.f;
                best = std::min(best, length(was + seg * u - body[i]));
            }
            if (f.state != BallState::Flying || f.fouled || f.homing) break;
            if ((f.pos.x - body[0].x) * dir.x > 1.f) break;   // (a metre past them: on its way out, done)
        }
        return best;
    };
    float best = miss(axis * rate);
    for (int pass = 0; pass < 2; ++pass) {
        const float more = rate * (1.f + tun.curveAssistPctBasic);
        const Vec3 turned = Quat::axisAngle(dir, -deg2rad(tun.curveAssistDegBasic * (pass ? 0.5f : 1.f))).rotate(axis);
        const Vec3 ax[3] = {turned, axis, axis};
        const float rt[3] = {rate, rate * (1.f - tun.curveAssistPctBasic), more <= tun.maxSpin ? more : (rate + tun.maxSpin) * 0.5f};
        for (int i = 0; i < 3; ++i) {
            const float m = miss(ax[i] * rt[i]);
            if (m < best - 1e-4f) { best = m; axis = ax[i]; rate = rt[i]; }
        }
    }
    curveHelpMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return axis * rate;
}

// AIM OFF WALLS (0.3.27): the throw flown on a copy of the game (everyone out of the way, as trialFlight), in the
// game's own flight and bounces, aimOffWallsStep steps for up to aimOffWallsHorizon, through aimOffWallsBounces bounces at
// most, until it stops flying, fouls or heads home. Tried: today's turn (`straight`) first, the throw as thrown, then
// rings of 8 directions around it at the whole and half of AIM ASSIST's angle, then 8 at a quarter around the best so
// far (none beyond the whole angle from the throw). Kept: the one whose path passes nearest a rival's chest, by 2 cm or
// more (today's turn on a tie). So a bank aimed near them is helped to land, and a throw that would hit them is as before
Vec3 Game::aimOffWallsDir(int p, const Vec3& from, const Vec3& raw, const Vec3& straight, float speed, const Vec3& spin) const {
    const float cone = deg2rad(tun.aimAssistDeg());
    if (cone <= 0.f) return straight;
    Vec3 targets[kMaxPlayers];
    int nt = 0;
    for (int q = 0; q < np; ++q)
        if (q != p && rivals(p, q)) targets[nt++] = chestPoint(q);
    if (nt == 0) return straight;
    const auto t0 = std::chrono::steady_clock::now();
    Game g = *this;
    for (int q = 0; q < np; ++q) {   // (everyone out of the way: the nearest pass measured, not a hit)
        g.pl[q].in.head.p = {0, -50, 0};
        g.pl[q].in.headTracked = false;
        for (HandState& hs : g.pl[q].hands) hs.shieldUp = hs.knuckleUp = false;
    }
    g.noBodies = tun.aimSharpNow();   // (SHARP: none left in the middle of the court)
    g.tun.flightSubstep = tun.aimOffWallsSubstep;   // (its tries in longer steps: a few cm off, a third of the time)
    const Ball keep = pl[p].ball;
    const float step = std::max(1.f / 240.f, tun.aimOffWallsStep);
    auto miss = [&](const Vec3& d) {
        g.pl[p].ball = keep;
        g.pl[p].ball.pos = from;
        if (g.noBodies)   // (SHARP: each try at the strikes as they are)
            for (int q = 0; q < np; ++q) { g.pl[q].strikesAgainst = pl[q].strikesAgainst; g.pl[q].strikesFor = pl[q].strikesFor; }
        g.now = now;
        g.events.clear();
        g.launch(p, -1, d, speed, spin, false);
        const Ball& f = g.pl[p].ball;
        float best = 1e9f;
        auto pass = [&](const Vec3& a, const Vec3& b) {   // (the segment's nearest point to each chest)
            const Vec3 seg = b - a;
            const float l2 = length2(seg);
            for (int i = 0; i < nt; ++i) {
                const float u = l2 > 1e-9f ? clampf(dot(targets[i] - a, seg) / l2, 0.f, 1.f) : 0.f;
                best = std::min(best, length(a + seg * u - targets[i]));
            }
        };
        pass(f.pos, f.pos);
        for (float t = 0; t < tun.aimOffWallsHorizon && best > 0.02f; t += step) {
            const Vec3 was = f.pos;
            g.now += step;
            g.events.clear();
            g.stepBall(p, step);
            pass(was, f.pos);
            if (f.state != BallState::Flying || f.fouled || f.homing || f.bounces > tun.aimOffWallsBounces) break;
            float now_ = 1e9f;   // (past its nearest by a metre and a half: on its way out, done)
            for (int i = 0; i < nt; ++i) now_ = std::min(now_, length(f.pos - targets[i]));
            if (now_ > best + 1.5f) break;
        }
        return best;
    };
    Vec3 bestDir = straight;
    float bestMiss = miss(straight);
    auto tryDir = [&](const Vec3& d) {
        if (std::acos(clampf(dot(d, raw), -1.f, 1.f)) > cone + 1e-4f) return;
        const float m = miss(d);
        if (m < bestMiss - 0.02f) { bestMiss = m; bestDir = d; }
    };
    // (a ring of 8 around `c`, `a` radians from it)
    auto ring = [&](const Vec3& c, float a) {
        Vec3 u = cross(c, Vec3{0, 1, 0});
        if (length2(u) < 1e-6f) u = cross(c, Vec3{1, 0, 0});
        u = normalize(u);
        const Vec3 v = cross(u, c);
        for (int k = 0; k < 8; ++k) {
            const float t = k * 0.7853982f;
            tryDir(normalize(c * std::cos(a) + (u * std::cos(t) + v * std::sin(t)) * std::sin(a)));
        }
    };
    if (length(raw - straight) > 1e-5f) tryDir(raw);
    ring(raw, cone);
    ring(raw, cone * 0.5f);
    ring(bestDir, cone * 0.25f);
    aimOffWallsMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return bestDir;
}

// BANK ASSIST (BOUNCES, 0.3.22; from pull request #26): at a bounce of a player's own throw, the leg after it is
// flown on (no further bounce: a surface ahead means it is still setting up another bank) to the other player's
// plane. If it would miss them by at most 0.85 m and the turn it needs, atan2(miss, V (T - 0.08)), is at most 8 degrees,
// it is turned toward their chest by that or bankAssistDeg(), whichever is less (bankTurnRate a second, its speed
// kept), if that brings it nearer. Planned once; their moves after it don't steer it
void Game::planBankAim(Ball& b, const Vec3& from, float radius) const {
    if (!b.bankAimPending || tun.bankAssistNow() == 0 || (np != 2 && np != 4) || b.state != BallState::Flying || b.fouled ||
        b.homing || b.instigator < 0 || b.instigator >= np || b.speedLimit < tun.recallSpeed) return;
    const float step = std::min(1.f / 120.f, 0.05f / b.speedLimit);
    // a turn toward rival q, flying the leg on to the plane through their chest across `axis` (two players: along the
    // court, as always; FOUR CORNERS, 0.3.26: across the line from the bounce to them). False: none for them
    auto tryRival = [&](int q, const Vec3& axis, Vec3& turn, float& missLeft) {
        if (!pl[q].in.headTracked) return false;
        const Vec3 head = pl[q].in.head.p;
        const Vec3 target = chestPoint(q);
        if (dot(target - from, axis) < 0.1f || dot(b.vel, axis) <= 0.f) return false;
        // (the leg flown on to their plane: false if it meets the court first, or, unturned, them)
        auto arrival = [&](Ball flight, bool missOnly, Vec3& at, float& elapsed) {
            flight.pos = from;
            for (float t = 0; t < 2.5f; t += step) {
                advanceFlight(flight, tun, step);
                Vec3 next = flight.pos + flight.vel * step;
                const bool crosses = dot(next - target, axis) >= 0.f;
                const float fraction = crosses ? dot(target - flight.pos, axis) / dot(next - flight.pos, axis) : 1.f;
                next = lerp(flight.pos, next, fraction);
                Vec3 hit, normal;
                uint32_t tags;
                if (sweepArena(flight.pos, next, radius, hit, normal, tags) ||
                    (missOnly && bodyTouchesPath(head, flight.pos, next, radius))) return false;
                if (crosses) { at = next; elapsed = t + step * fraction; return true; }
                flight.pos = next;
            }
            return false;
        };
        Vec3 at;
        float elapsed;
        if (!arrival(b, true, at, elapsed)) return false;
        const Vec3 miss = target - at;
        const float distance = length(miss);
        const float needed = std::atan2(distance, b.speedLimit * std::max(0.01f, elapsed - 0.08f));
        if (distance > 0.85f || needed > deg2rad(8.f) || length2(cross(b.vel, miss)) < 1e-10f) return false;
        Ball steered = b;
        steered.bankTurn = normalize(cross(b.vel, miss)) * std::min(needed, deg2rad(tun.bankAssistDeg()));
        if (!(arrival(steered, false, at, elapsed) && length2(target - at) < length2(miss))) return false;
        turn = steered.bankTurn;
        missLeft = distance;
        return true;
    };
    if (np == 2) {
        if (b.instigator >= 2) return;
        Vec3 turn;
        float miss;
        if (tryRival(1 - b.instigator, Vec3{facing(b.instigator).x, 0, 0}, turn, miss)) { b.bankTurn = turn; b.bankAimPending = false; }
        return;
    }
    // FOUR CORNERS: the rival its leg would pass nearest (its teammates never)
    float best = 1e9f;
    Vec3 bestTurn;
    for (int q = 0; q < np; ++q) {
        if (q == b.instigator || !rivals(b.instigator, q)) continue;
        Vec3 across = chestPoint(q) - from;
        across.y = 0;
        if (length2(across) < 1e-6f) continue;
        Vec3 turn;
        float miss;
        if (tryRival(q, normalize(across), turn, miss) && miss < best) { best = miss; bestTurn = turn; }
    }
    if (best < 1e8f) { b.bankTurn = bestTurn; b.bankAimPending = false; }
}

void Game::stepBall(int p, float dt, int ignoredPlayer) {
    PlayerState& s = pl[p];
    Ball& b = s.ball;
    if (b.state != BallState::Flying) b.juggling = false;   // (JUGGLING: caught, home or gone)
    // stepped growth: ease toward the size for the current strike count
    {
        float tgt = strikeScale(strikesHeld(p));
        b.scale += (tgt - b.scale) * std::min(1.f, dt * tun.scaleGrowRate);
    }
    switch (b.state) {
    case BallState::Dead:
    case BallState::Spawning: {
        b.timer -= dt;
        const float pre = tun.respawnDelay + tun.postSpawnDelay + tun.spawnPreTime;
        const float total = pre + tun.spawnRiseTime;
        const float e = b.state == BallState::Spawning ? clampf(total - b.timer, 0.f, total) : 0.f;
        if (e < pre) {   // hidden under the platform while the pre-spawn rings play
            b.pos = tun.spawner[p] + Vec3{0, -2.f * tun.spawnDepth + tun.spawnDepth * (e / pre), 0};
        } else {         // appears at the launcher point and springs up to the idle point (slight overshoot)
            if (e - dt < pre) emit(EventType::SpawnRise, p, -1, tun.spawner[p] + Vec3{0, tun.spawnLauncherHeight, 0});
            float r = clampf((e - pre) / std::max(1e-3f, tun.spawnRiseTime), 0.f, 1.f);
            r = r * r * (3.f - 2.f * r);   // ease in as well as out: a smooth journey up
            const float c1 = 0.9f, c3 = c1 + 1.f;
            float k = 1.f + c3 * std::pow(r - 1.f, 3.f) + c1 * std::pow(r - 1.f, 2.f);   // easeOutBack
            b.pos = lerp(tun.spawner[p] + Vec3{0, tun.spawnLauncherHeight, 0}, idlePoint(p), k);
        }
        b.vel = {};
        if (b.timer <= 0) {
            b.state = BallState::Idle;
            b.pos = idlePoint(p);
            b.spin = {};   // (after a strike it had kept the throw's: turning on the pad; the owner, 2026-12-22)
            emit(EventType::Spawn, p, -1, b.pos);
        }
        return;
    }
    case BallState::Idle: {
        Vec3 acc = (idlePoint(p) - b.pos) * tun.springK - b.vel * tun.springDamping;   // DampedSpringComponent
        b.vel += acc * dt;
        b.pos += b.vel * dt;
        return;
    }
    case BallState::Held:
        b.pos = handPose(p, b.heldHand).transform(holdLocal(b.heldHand));   // in the fist (throws use the launcher)
        return;
    case BallState::Returning:
    case BallState::Flying: break;
    }

    if (b.blockWaitAt >= 0.f) {   // BLOCKS ONLINE: it reached a player who isn't hosting; held there until their block could have come
        const int v = b.blockWaitBy;
        const float late = v >= 0 && v < np ? std::min(seenLate[v], lateBlockMax) : 0.f;
        const Vec3 held = b.pos;
        const float r = ballRadius(p);
        // their hands as they arrive now, against the ball's path as they saw it (about their round trip ago), up to
        // where it reached them
        const BallTrack& k = track[p];
        const float t0 = now - late - lateCatchSlack, t1 = now - late + lateCatchSlack;
        for (int pass = 0; pass < 2; ++pass)
            for (int hh = 0; hh < 2; ++hh)
                for (int i = 0; i + 1 < k.n; ++i) {   // newest first: each stretch of the path between two steps
                    const int i1 = (k.head + BallTrack::kN - 1 - i) % BallTrack::kN, i0 = (i1 + BallTrack::kN - 1) % BallTrack::kN;
                    if (k.t[i1] < t0) break;
                    if (k.t[i0] > t1 || k.t[i1] > b.blockWaitAt + 1e-4f) continue;
                    b.pos = k.p[i0];
                    b.vel = b.blockWaitVel;
                    if (tryBlock(b, p, v, hh, pass, k.p[i0], k.p[i1], r)) {   // blocked in time, as they saw it
                        b.blockWaitAt = -1;
                        ++lateBlocks; lateLastPlayer = v; lateLastKind = pass; lateLastRtt = seenLate[v];
                        return;
                    }
                }
        b.pos = held;
        b.vel = {};
        if (now - b.blockWaitAt < late + lateCatchSlack) return;
        b.blockWaitAt = -1;   // no block came: the hit, as it would have been
        ++lateWaitHits; lateLastPlayer = v; lateLastKind = 2; lateLastRtt = v >= 0 && v < np ? seenLate[v] : 0.f;
        b.scored = true;
        scorePoint(b.instigator, v, b.pos, p);
        riseAfterHit(b);
        return;
    }
    if (b.hitWaitAt >= 0.f) {   // CATCHES ONLINE: it reached its owner; held there until their catch could have come
        b.vel = {};
        const int self = b.instigator;
        const float wait = self >= 0 && self < np ? std::min(seenLate[self], lateCatchMax) + lateCatchSlack : 0.f;
        if (now - b.hitWaitAt < wait) return;
        b.hitWaitAt = -1;   // no catch came: the hit, as it would have been
        b.scored = true;
        if (np == 2 && self >= 0 && self < 2) scorePoint(1 - self, self, b.pos, p);
        riseAfterHit(b);
        return;
    }
    b.timer += dt;
    if (b.homing) {   // a fouled ball on its way home after its bounce off the wall
        const Vec3 d = idlePoint(p) - b.pos;
        if (length(d) < 0.35f || b.timer > 6.f) {
            b.state = BallState::Idle;
            b.homing = b.fouled = false;
            b.vel = b.vel * 0.3f;
            b.spin = {};
            return;
        }
        // a magnetic pull: the velocity swings toward home (a curve, not a sharp turn) at the return speed
        const Vec3 want = normalize(d) * tun.foulReturnSpeed;
        b.vel += (want - b.vel) * std::min(1.f, dt * 7.f);
    }
    auto goHome = [&]() {   // drawn home, harmless, by the same magnetic pull as a foul
        b.state = BallState::Returning;
        b.juggling = false;
        b.heldHand = -1;
        b.instigator = p;
        b.spin = {};
        b.scored = true;
        b.fouled = false;
        b.homing = true;
        b.rechargePending = false;
        b.timer = 0;
        b.speedLimit = tun.foulReturnSpeed;
        emit(EventType::ThrowFail, p, -1, b.pos, length(b.vel));
    };
    // a short throw goes home: not yet past the owner's foul line, and slow, heading back, or taking too long
    if (b.state == BallState::Flying && b.instigator == p && b.rechargePending && !tun.classicPlayNow()) {   // (CLASSIC: none)
        // (along the player's facing: two players, +X or -X exactly as it always was)
        const bool behind = dot(b.pos, facing(p)) < -foulLine();
        const float forward = dot(b.vel, facing(p));   // toward the opponent
        if (behind && (b.speedLimit < tun.recallSpeed || forward < 0 || b.timer > tun.recallTime)) { goHome(); return; }
    }
    // a stuck ball goes home: no headway along the court, or slowed to a crawl by its bounces (see Tunables)
    if (b.state == BallState::Flying && !b.juggling && !tun.classicPlayNow()) {   // (JUGGLING: on its spring home; CLASSIC: its 16 bounces)
        // (headway: along the court; four players, across the room's floor plan)
        const float moved = np == 2 ? std::fabs(b.pos.x - b.progX) : length(Vec3{b.pos.x - b.progX, 0, b.pos.z - b.progZ});
        if (moved >= tun.stuckDistance) { b.progX = b.pos.x; b.progZ = b.pos.z; b.progT = b.timer; }
        if (b.timer - b.progT > tun.stuckTime || (b.speedLimit < tun.recallSpeed && b.timer > tun.slowGrace)) { goHome(); return; }
    }
    // a fouled ball that finds no wall to turn home from (bouncing between floor and ceiling) turns home anyway
    if (b.fouled && b.timer > tun.stuckTime) {
        b.fouled = false;
        b.homing = true;
        b.timer = 0;
        b.speedLimit = tun.foulReturnSpeed;
    }
    const float r = ballRadius(p);
    const int sub = std::max(1, int(std::ceil(length(b.vel) * dt / std::max(0.005f, tun.flightSubstep))));   // (2 cm; AIM OFF WALLS' tries longer)
    const float h = dt / sub;
    for (int i = 0; i < sub; ++i) {
        if (b.juggling) {   // (KNUCKLE RETURNS: CLASSIC: the reference's damped spring to the spawner, overdamped)
            const Vec3 d = b.pos - idlePoint(p);
            const float dist = length(d);
            if (dist < 0.2f) {   // (home: held there, as a ball always waits)
                b.state = BallState::Idle;
                b.juggling = false;
                b.vel = b.spin = {};
                return;
            }
            Vec3 acc = d * -(tun.juggleSpring + tun.juggleSquare * dist);
            const Vec3 u = d / dist;
            const float vr = dot(b.vel, u);
            acc -= (b.vel - u * vr) * tun.juggleDamp;
            if (vr < 0.f) acc -= u * (vr * tun.juggleDamp);   // (only as it comes in: no overshoot)
            b.vel += acc * h;
            b.speedLimit = std::max(0.01f, length(b.vel));
            b.spin *= std::max(0.f, 1.f - tun.juggleSpinFade * h);
        }
        advanceFlight(b, tun, h);   // (BANK ASSIST's turn, then the Magnus curve from spin)
        // (the seeking kept for later, off in every match: homingSeeks. A return turns toward its owner's head,
        // homingTurnRate degrees a second at most, its speed kept, all the while it is returning; not a fouled or short
        // ball's way home. HOMING itself, from 2026-12-19: aimed at the head as it starts, then straight: returnAim)
        if (b.state == BallState::Returning && !b.homing && !b.fouled && tun.returnsSeekNow() && b.instigator == p) {
            const Vec3 to = homingTarget(p) - b.pos;   // (the owner's head; predictBall's copy: where the reader's head will be)
            const float sp = length(b.vel), d = length(to);
            if (sp > 1e-4f && d > 1e-3f) {
                const Vec3 v = b.vel / sp, w = to / d;
                const float ang = std::acos(clampf(dot(v, w), -1.f, 1.f)), turn = std::min(ang, deg2rad(tun.homingTurnRate) * h);
                const Vec3 axis = cross(v, w);
                if (turn > 1e-6f && length2(axis) > 1e-12f) b.vel = normalize(Quat::axisAngle(normalize(axis), turn).rotate(v)) * sp;
            }
        }
        Vec3 from = b.pos, to = b.pos + b.vel * h;
        // recharge once the owner's throw crosses the owner's foul line
        if (b.rechargePending && b.instigator == p && dot(to, facing(p)) > -foulLine()) {
            b.rechargePending = false;
            if (!b.charged) emit(EventType::Recharge, p, -1, to);
            b.charged = true;
            pl[p].shotClock = tun.shotClockSeconds;                         // throw past the foul line resets it
            if (np == 2 && tun.useShotClock && pl[1 - p].shotClock <= 0) addStrike(1 - p, to);   // automatic strike (no ball's doing)
        }
        bool handled = false;
        // (KNUCKLE RETURNS: CLASSIC: your own ball, flying or on its way back, off your own guard: JUGGLING; not as it
        // leaves your hand)
        if (tun.classicDeflectNow() && !b.homing && !b.fouled && b.timer > tun.classicQuiet)
            for (int hh = 0; hh < 2 && !handled; ++hh)
                if (pl[p].hands[hh].knuckleUp && tryBlock(b, p, p, hh, 1, from, to, r)) { to = from + b.vel * h; handled = true; }
        handled = handled || b.state == BallState::Returning;   // a returning ball can't be blocked / score
        // shields and knuckle guards of the player who did NOT last touch the ball (four players: every rival of the
        // one who did; a teammate's ball passes through you)
        // shields take priority over the knuckle bumpers when both are in the ball's path
        const int by0 = b.instigator;
        for (int pass = 0; pass < 2 && !handled; ++pass)
        for (int qi = 0; qi < np && !handled; ++qi) {
        const int q = np == 2 ? 1 - by0 : qi;
        if (np == 2 ? qi > 0 : !rivals(by0, q)) continue;
        for (int hh = 0; hh < 2 && !handled; ++hh) {
            if (!(pass == 0 ? pl[q].hands[hh].shieldUp : pl[q].hands[hh].knuckleUp)) continue;   // (nothing up there to meet it)
            if (tryBlock(b, p, q, hh, pass, from, to, r)) {
                to = from + b.vel * h;
                handled = true;
            }
        }
        }
        // the player who did not last touch the ball gets hit (four players: any rival of the one who did)
        for (int vi = 0; vi < np; ++vi) {
        const int victim = np == 2 ? 1 - b.instigator : vi;
        if (np == 2 ? vi > 0 : !rivals(b.instigator, victim)) continue;
        {   // strike: a flying ball crosses the victim's strike-zone ring inside its radius
            // (a step that ends on the ring's plane counts, and the next, starting there, doesn't: once; pull request #26)
            auto crossesPlane = [](float a0, float a1) { return (a0 < 0.f && a1 >= 0.f) || (a0 > 0.f && a1 <= 0.f); };
            Vec3 c = strikeZoneCenter(victim);
            const bool flying = b.state == BallState::Flying;
            auto note = [&](const Vec3& x, float dist, float reach) {   // (for the log)
                const bool counted = flying && dist < reach && match == MatchState::InProgress &&
                                     pl[victim].strikesAgainst < tun.maxStrikes;
                if (zoneCrosses.size() < 16) zoneCrosses.push_back({p, victim, int(b.state), dist, reach, b.scale, x, counted});
            };
            // (STRIKE BY TOUCH: any part of the ball as it is, grown too, so its middle up to its own radius past the
            // zone's edge. For an hour on 2026-11-26 a grown ball was judged as a regulation one, against snowballing;
            // a player's grown ball then crossed the zone plainly and scored nothing, and the owner: "he feels like it
            // should count where it was hitting and that is a user experience that holds true")
            // (and 10 cm more: from the far end a ball passing just outside the zone's edge looks as if it touched, the
            // zone a flat disc behind the player; the log showed misses 5-11 cm out, the owner: "yes add it")
            auto reachNow = [&] { return tun.strikeRadius() + (tun.strikeTouchNow() ? ballRadius(p) + tun.strikeGraceNow() : 0.f); };
            if (np == 2) {
                // (STRIKE ZONE: CLASSIC: only from the front, as the original's (the researcher, 2026-12-22, answer 12))
                if (crossesPlane(from.x - c.x, to.x - c.x) &&
                    (tun.strikeZoneNow() != 3 || (from.x - c.x) * facing(victim).x > 0)) {
                    const float strikeReach = reachNow();
                    float t = (c.x - from.x) / (to.x - from.x);
                    Vec3 x = from + (to - from) * t;
                    const float dist = length(Vec3{0, x.y - c.y, x.z - c.z});
                    note(x, dist, strikeReach);
                    if (flying && dist < strikeReach) addStrike(victim, x, p);   // (STRIKE ZONE)
                }
            } else {   // (the ring faces its player's facing)
                const Vec3 f = facing(victim);
                const float a0 = dot(from - c, f), a1 = dot(to - c, f);
                if (crossesPlane(a0, a1)) {
                    const float strikeReach = reachNow();
                    const Vec3 x = from + (to - from) * (a0 / (a0 - a1));
                    const Vec3 off = x - c;
                    const float dist = length(off - f * dot(off, f));
                    note(x, dist, strikeReach);
                    if (flying && dist < strikeReach) addStrike(victim, x, p, b.instigator);
                }
            }
        }
        if (!handled && !b.scored && victim != ignoredPlayer && hitsBody(victim, to, r)) {
            if (lateBlock && seenLate[victim] > 0.f &&
                (pl[victim].hands[0].shieldUp || pl[victim].hands[1].shieldUp || pl[victim].hands[0].knuckleUp ||
                 pl[victim].hands[1].knuckleUp)) {   // (BLOCKS ONLINE: their block may still be coming)
                b.blockWaitVel = b.vel;
                b.pos = to;
                b.vel = {};
                b.blockWaitAt = now;
                b.blockWaitBy = victim;
                return;
            }
            b.scored = true;
            scorePoint(b.instigator, victim, to, p);
            riseAfterHit(b);
            return;
        }
        }
        // your own ball can hit you on its way back (rebound or slow return); the opponent gets the point
        {
            int self = b.instigator;
            Vec3 toSelf = pl[self].in.head.p - to;
            if (tun.selfHitScores && !b.scored && b.timer > tun.selfHitGrace && dot(b.vel, toSelf) > 0 &&
                self != ignoredPlayer && pl[self].in.headTracked && hitsBody(self, to, r)) {
                if (lateCatch && seenLate[self] > 0.f) {   // (CATCHES ONLINE: their catch may still be coming)
                    b.pos = to;
                    b.vel = {};
                    b.hitWaitAt = now;
                    return;
                }
                b.scored = true;
                if (np == 2) scorePoint(1 - self, self, to, p);   // (four players: nobody's point, the ball is spent)
                riseAfterHit(b);
                return;
            }
        }
        {
            Vec3 hp, hn; uint32_t tags = 0;
            if (sweepArena(from, to, r, hp, hn, tags)) {
                if (arenaKind <= ARENA_CLASSIC && np == 2 && tun.foulMove() != 0.f && !(tags & TAG_RETURN)) {
                    // FOUL LINE moved: each end's floor, ceiling and side walls past its line are its player's foul zone (the
                    // arena's own zone starts at 4.75 m; the back walls stay as they are)
                    tags &= ~uint32_t(TAG_FOUL | TAG_TEAM0 | TAG_TEAM1);
                    const int end = hp.x < 0.f ? 0 : 1;
                    if (dot(hp, facing(end)) < -foulLine()) tags |= TAG_FOUL | (end ? TAG_TEAM1 : TAG_TEAM0);
                }
                int zoneTeam = (tags & TAG_TEAM0) ? 0 : (tags & TAG_TEAM1) ? 1 : (tags & TAG_TEAM2) ? 2 : (tags & TAG_TEAM3) ? 3 : -1;
                bool own = (zoneTeam >= 0 && zoneTeam == b.instigator);   // team gating
                bool returning = b.state == BallState::Returning;
                // (the other player's ball you blocked or punched: only your end's floor counts, owner 2026-10-30; its walls
                // and ceiling are walls)
                const bool deflectedIn = b.instigator != p;
                if ((tags & TAG_FOUL) && own && !returning && (!deflectedIn || (hn.y > 0.7f && !(tags & TAG_GUTTER)))) {   // (THE GUTTER: a wall)
                    // a foul. Deflecting the opponent's ball into your own foul zone gives them a strike.
                    // The original dissolved the ball; here (owner, 2026-10-21) it stays in the arena: a ball that never
                    // crossed its owner's foul line springs straight back to its float position; one that did bounces on,
                    // off the wall it is heading for, and flies home, harmless (it can't hit or score; its owner can catch it)
                    // (their ball off your floor: their strike, but no FOUL shown: it was never your throw, owner 2026-10-30)
                    if (!deflectedIn) emit(EventType::Foul, b.instigator, -1, hp, float(zoneTeam));
                    if (b.instigator != p) {
                        // blocked or punched into the blocker's own zone: their strike, and the ball comes back to its
                        // owner as from their back wall, live: catch it, move, or be hit (owner, 2026-10-29)
                        addStrike(b.instigator, hp, p);
                        emit(EventType::Returned, p, -1, hp, 0.f);
                        b.state = BallState::Returning;
                        b.instigator = p;
                        b.rechargePending = false;
                        b.scored = false;
                        b.fouled = b.homing = false;
                        b.pos = hp + hn * 0.01f;
                        b.vel = normalize(returnAim(p, b.pos) - b.pos) * returnSpeedOf(p);   // (STRIKES: RETURNS ONLY, 0.3.32; HOMING: at the head)
                        b.speedLimit = returnSpeedOf(p);
                        b.spin = tun.returnsHomingNow() || tun.returnsClassicNow() ? Vec3{} : b.spin * 0.3f;   // (CLASSIC too: the reference clears it, 2026-12-21)   // (HOMING: no spin, straight at the head as aimed; the owner 2026-12-19: "the ball doesn't seem to be aiming for me at all". An older game's: its curve, as it plays)
                        b.bounces = 0;
                        b.timer = 0;
                        return;
                    }
                    if (b.instigator == p && b.rechargePending) {   // bounce off, then drawn home (owner: faster, magnetic)
                        b.state = BallState::Returning;
                        b.heldHand = -1;
                        b.spin = {};
                        b.rechargePending = false;
                        b.scored = true;
                        b.fouled = false;
                        b.homing = true;
                        b.timer = 0;
                        b.speedLimit = tun.foulReturnSpeed;
                        b.vel = (b.vel - hn * (2 * dot(b.vel, hn))) * 0.6f;
                        b.pos = hp + hn * 0.01f;
                        return;
                    }
                    b.state = BallState::Returning;
                    b.instigator = p;
                    b.rechargePending = false;
                    b.scored = true;
                    b.fouled = true;
                    b.homing = false;
                    b.timer = 0;
                    b.speedLimit = std::max(tun.foulMinSpeed, std::min(b.speedLimit, tun.foulReturnSpeed));   // its own speed
                    b.vel = normalize(b.vel - hn * (2 * dot(b.vel, hn))) * b.speedLimit;   // bounce off the floor
                    b.pos = hp + hn * 0.01f;
                    return;
                }
                if (b.fouled && std::fabs(hn.y) < 0.7f) {   // the wall it was heading for: bounce, then home
                    b.fouled = false;
                    b.homing = true;
                    b.timer = 0;
                    b.speedLimit = tun.foulReturnSpeed;
                    b.pos = hp + hn * 0.01f;
                    b.vel = normalize(idlePoint(p) - b.pos) * b.speedLimit;
                    emit(EventType::Bounce, p, -1, hp, 0.f);
                    return;
                }
                if (tags & TAG_RETURN) {
                    bool ownerWall = (zoneTeam == p);
                    if (ownerWall) {
                        // "Your ball has gone past you and hit your back wall ... your ball will respawn in front of you."
                        emit(EventType::Returned, p, -1, hp, 1.f);
                        spawnBall(p);
                        return;
                    }
                    if (!returning) {
                        // opponent's back wall: start the slow return toward the owner's end (not homing on the owner)
                        emit(EventType::Returned, p, -1, hp, 0.f);
                        // initial trajectory toward where the owner is now; it does not keep seeking afterwards (RETURNS: HOMING,
                        // 0.3.32: toward their head, the owner 2026-12-19: then straight as ever)
                        Vec3 aim = returnAim(p, hp);   // (HOMING: the head, then straight; CLASSIC: the reference's spot; an older game's STRAIGHT: the chest)
                        b.state = BallState::Returning;
                        b.instigator = p;
                        b.rechargePending = false;
                        b.vel = normalize(aim - hp) * returnSpeedOf(p);   // (STRIKES: RETURNS ONLY, 0.3.32)
                        b.speedLimit = returnSpeedOf(p);
                        b.spin = tun.returnsHomingNow() || tun.returnsClassicNow() ? Vec3{} : b.spin * 0.3f;   // (CLASSIC too: the reference clears it, 2026-12-21)   // (HOMING: no spin, straight at the head as aimed; the owner 2026-12-19: "the ball doesn't seem to be aiming for me at all". An older game's: its curve, as it plays)
                        b.bounces = 0;
                        b.timer = 0;
                        b.pos = hp + hn * 0.01f;
                        return;
                    }
                }
                // BOUNCES (0.3.22, the host's): WALLS: LIVELY, a side wall cuts only the ball's speed into it
                // (sideWallElasticity); WALL GRIP, the floor, ceiling and side walls grip it as a solid sphere (its
                // sideways motion and spin traded: it leaves spinning, and curves). STANDARD: the mirror, the original's
                // spin kick, and the whole speed cut to elasticity. (A side wall: the classic court's by its facing, the
                // rooms built here by their tag)
                const bool sideWall = (tags & TAG_GUTTER) ||   // (THE GUTTER, 0.3.27: as the side wall it joins)
                                      (arenaKind <= ARENA_CLASSIC ? std::fabs(hn.z) > 0.9f : (tags & TAG_SIDE_WALL) != 0);
                const bool lively = sideWall && tun.wallsLivelyNow();   // (its rooms: Tunables::bouncesNow)
                if (!returning && tun.bouncesChangeSpeed && tun.wallsClassicNow()) {
                    // (CLASSIC, 0.3.27: the speed into the surface cut to elasticity, the speed along it kept, and that the
                    // ball's speed; then the spin's push across the surface turns it, its speed as it is; the spin kept)
                    Vec3 v = b.vel - hn * ((1.f + tun.elasticity) * dot(b.vel, hn));
                    b.speedLimit = std::max(tun.minSpeed, length(v));
                    const float w = length(b.spin);
                    if (w > 1e-4f) {
                        const Vec3 axis = b.spin / w;
                        v += cross(axis, hn) * (tun.classicSpinBounce * w * (1.f - std::fabs(dot(axis, hn))));
                        // (the CLASSIC level, 0.3.33: the push changes the speed as well, topspin faster, backspin slower:
                        //  the reference's bounces in the owner's recording of 2026-12-22, 5.96 m/s in, 8.01 out)
                        if (tun.classicPlayNow()) b.speedLimit = std::max(tun.minSpeed, length(v));
                    }
                    b.vel = normalize(v) * b.speedLimit;
                } else
                if (!returning && tun.bouncesChangeSpeed && (gripsNow() || lively)) {
                    const float e = lively ? tun.sideWallElasticity : tun.elasticity;
                    Vec3 v;
                    float sp;
                    if (gripsNow()) {
                        v = bounceWithFriction(b, hn, {}, r, e, tun.bankFriction, tun.maxSpin);
                        sp = length(v);
                    } else {   // (LIVELY alone: the speed into the wall cut, then the original's spin kick, which turns it)
                        v = b.vel - hn * ((1.f + e) * dot(b.vel, hn));
                        sp = length(v);
                        v += cross(b.spin, hn) * (tun.spinBounceFactor * r);
                        b.spin *= (1.f - tun.spinBounceFactor);
                    }
                    b.speedLimit = std::max(tun.minSpeed, sp);
                    b.vel = normalize(v) * b.speedLimit;
                } else {
                    Vec3 v = b.vel - hn * (2 * dot(b.vel, hn));
                    // spin grips the wall: tangential kick, then lose some spin
                    v += cross(b.spin, hn) * (tun.spinBounceFactor * r);
                    b.spin *= (1.f - tun.spinBounceFactor);
                    if (tun.bouncesChangeSpeed && !returning) b.speedLimit = std::max(tun.minSpeed, b.speedLimit * tun.elasticity);
                    b.vel = normalize(v) * b.speedLimit;
                }
                b.bankTurn = {};             // (BANK ASSIST: a turn is for the leg it was planned for;
                planBankAim(b, hp, r);       //  this leg's, if it may have one)
                b.bounces++;
                emit(EventType::Bounce, p, -1, hp, b.speedLimit);
                to = hp;
                if (b.bounces > tun.maxBounces) { spawnBall(p); return; }
            }
        }
        b.pos = to;
        if (b.pos.y < tun.outLow || b.pos.y > tun.outHigh || std::fabs(b.pos.x) > tun.outX || std::fabs(b.pos.z) > tun.outZ) { spawnBall(p); return; }
    }
    if (b.timer > 10.f) spawnBall(p);
}

// ------------------------------------------------------------------ FIREBALL BLITZ
static float moveTime(float d, float vmax, float amax);
int Game::fireCount(int p) const {
    int n = 0;
    for (const Ball& f : fire[p]) n += f.state == BallState::Flying;
    return n;
}
int Game::aliveCount() const {
    int n = 0;
    for (int p = 0; p < np; ++p) n += alive(p);
    return n;
}
void Game::layoutRing(uint8_t mask) {
    // round the ring in the order the four always stand (0 at -X, then 2, 1, 3), spread evenly for how many there are;
    // four are exactly FOUR CORNERS' places
    static const int kOrder[4] = {0, 2, 1, 3};
    int n = 0;
    for (int p : kOrder) n += p < np && ((mask >> p) & 1);
    const float R = exparena::octRing(n);
    ringApothem = R + exparena::kOctMargin;
    int j = 0;
    for (int p : kOrder) {
        if (p >= np || !((mask >> p) & 1)) continue;
        const float a = kPi + 2.f * kPi * (float)j++ / (float)std::max(1, n);
        tun.start[p] = {R * std::cos(a), 0, R * std::sin(a)};
        tun.spawner[p] = tun.start[p] + facing(p) * 0.52f;
    }
}
void Game::toFire(int p) {
    Ball& b = pl[p].ball;
    int k = 0;
    for (int i = 0; i < kMaxFire; ++i) if (fire[p][i].state != BallState::Flying) { k = i; break; }
    Ball& f = fire[p][k];
    f = b;
    f.state = BallState::Flying;
    f.speedLimit = std::max(tun.fireMinSpeed, length(Vec3{b.vel.x, 0, b.vel.z}));   // (its speed along the floor)
    f.bounces = 0;
    f.timer = 0;
    f.instigator = p;
    f.heldHand = -1;
    if (fireCount(p) < fireLimit() && alive(p)) {   // another on the tee (RAPID FIRE: at once)
        spawnBall(p);
        b.timer = tun.fireBalls >= 4 ? 0.2f : 0.7f;   // (FIREBALL BLITZ: back on the tee quickly)
    } else {
        parkBall(p);   // (the tee waits for one of them to fizzle)
    }
}
void Game::fizzle(int p, int k, bool show) {
    Ball& f = fire[p][k];
    if (f.state != BallState::Flying) return;
    if (show) emit(EventType::Fizzle, p, -1, f.pos, 0);
    f.state = BallState::Dead;
    f.vel = f.spin = {};
}
int Game::fireSub(Ball& b, float h, Vec3& at) const {
    const float r = tun.projectileRadius * b.scale;
    int hits = 0;
    if (length2(b.spin) > 1e-4f) {   // a curve: along the floor only (the hop stays the hop)
        Vec3 a = cross(b.spin, b.vel) * tun.magnusFactor;
        a.y = 0;
        b.vel += a * h;
        b.spin *= std::exp(-tun.spinDecayPerSecond * h);
    }
    Vec3 flat{b.vel.x, 0, b.vel.z};
    const float fl = length(flat);
    if (fl > 1e-4f) { flat *= b.speedLimit / fl; b.vel.x = flat.x; b.vel.z = flat.z; }
    b.vel.y -= tun.fireGravity * h;
    Vec3 to = b.pos + b.vel * h;
    if (to.y < r && b.vel.y < 0) {   // the floor: back up to its hop's height
        to.y = r + (r - to.y);
        b.vel.y = std::sqrt(2.f * tun.fireGravity * std::max(0.05f, tun.fireHop - r));
        at = {to.x, 0, to.z};
        ++hits;
    }
    if (to.y > exparena::kOctH - r && b.vel.y > 0) {   // the ceiling
        to.y = 2.f * (exparena::kOctH - r) - to.y;
        b.vel.y = -b.vel.y;
        at = to;
        ++hits;
    }
    for (int i = 0; i < 8; ++i) {   // the walls (one behind each of the four places, and four between)
        const float a = (float)i * 0.25f * kPi;
        const Vec3 n{std::cos(a), 0, std::sin(a)};
        const float d = dot(to, n) - (ringApothem - r);
        if (d > 0 && dot(b.vel, n) > 0) {
            b.vel -= n * (2.f * dot(b.vel, n));
            to -= n * (2.f * d);
            at = to;
            ++hits;
        }
    }
    b.pos = to;
    return hits;
}
void Game::stepFire(int p, int k, float dt) {
    Ball& b = fire[p][k];
    if (b.state != BallState::Flying) return;
    // (the room about to close in: a ceasefire, no cheap shots while everyone moves; owner, 2026-11-02)
    if (ringCloseAt >= 0) { fizzle(p, k); return; }
    b.timer += dt;
    if (b.timer > tun.fireLife) { fizzle(p, k); return; }
    const float r = tun.projectileRadius * b.scale;
    const int sub = std::max(1, int(std::ceil(length(b.vel) * dt / 0.02f)));
    const float h = dt / sub;
    for (int i = 0; i < sub; ++i) {
        const Vec3 from = b.pos;
        Vec3 at;
        const int bounced = fireSub(b, h, at);
        Vec3 to = b.pos;
        // shields, then knuckle guards, of everyone but whoever last touched it
        bool handled = false;
        for (int pass = 0; pass < 2 && !handled; ++pass)
            for (int q = 0; q < np && !handled; ++q) {
                if (q == b.instigator || !alive(q) || friendly(q, b.instigator)) continue;   // (teams: a teammate's passes)
                for (int hh = 0; hh < 2 && !handled; ++hh) {
                    Vec3 n;
                    const float rg = r + tun.fireGuardPad;
                    if (pass == 0 && hitsShield(q, hh, from, to, rg, n)) {
                        deflectMoving(b, n, recentHandVel(q, hh, shieldLocal(hh).p, now), q, tun.shieldAimAssistBasicDeg, from);
                        pl[q].ball.charged = false;
                        pl[q].hands[hh].shieldUp = false;
                        emit(EventType::ShieldBlock, q, hh, from, 0, p);
                        emit(EventType::ShieldBreak, q, hh, from);
                        handled = true;
                    } else if (pass == 1 && pl[q].hands[hh].knuckleUp && hitsBox(knucklePose(q, hh), tun.knuckleHalf, from, to, rg, n)) {
                        Vec3 lo = tun.knuckleOffsetNow();
                        if (hh == 0) lo.x = -lo.x;
                        Vec3 face = knucklePose(q, hh).q.rotate({0, 0, -1});
                        const Vec3 vs = recentHandVel(q, hh, lo, now);
                        if (dot(face, b.vel - vs) > 0) face = -face;
                        deflectMoving(b, normalize(face * 0.75f + n * 0.25f), vs, q, tun.knuckleAimAssistDeg, from, true);
                        emit(EventType::KnuckleBlock, q, hh, from, length(b.vel), p);
                        handled = true;
                    }
                }
            }
        if (handled) {   // (sent on as a fireball: its new speed along the floor)
            b.speedLimit = std::max(tun.fireMinSpeed, length(Vec3{b.vel.x, 0, b.vel.z}));
            b.pos = to = from + b.vel * h;
            b.state = BallState::Flying;
        }
        if (match == MatchState::InProgress)
            for (int q = 0; q < np; ++q) {   // a hit: anyone in the room but whoever last touched it (and their team)
                if (q == b.instigator || !alive(q) || friendly(q, b.instigator) || !hitsBody(q, to, r)) continue;
                const int by = b.instigator;
                pl[q].health = std::max(0, pl[q].health - 1);
                if (by >= 0 && by < np) pl[by].score++;
                emit(EventType::HitPlayer, q, -1, to, float(by), p);
                b.state = BallState::Dead;
                b.vel = b.spin = {};
                if (pl[q].health <= 0) knockOut(q, by, to);
                return;
            }
        if (bounced) {
            b.bounces += bounced;
            if (b.bounces >= tun.fireBounces) { b.pos = at; fizzle(p, k); return; }
            emit(EventType::Bounce, p, -1, at, b.speedLimit);
        }
    }
}
void Game::knockOut(int q, int by, const Vec3& at) {
    const bool wasIn = (startMask >> q) & 1;
    pl[q].health = 0;
    if (!wasIn) return;
    for (int k = 0; k < kMaxFire; ++k) fizzle(q, k);
    parkBall(q);
    lastKnockBy = by;
    const int left = aliveCount();
    emit(EventType::Knockout, q, by, at, float(left));
    if (teamsIn() >= 2) {   // the room closes in on those left, after a warning (a ceasefire till then: every fireball out)
        ringCloseAt = now + tun.ringWarn;
        for (int o = 0; o < np; ++o) for (int k = 0; k < kMaxFire; ++k) fizzle(o, k);
        emit(EventType::RingClose, -1, -1, {}, tun.ringWarn);
    }
}
float Game::fireHitTime(const Ball& b0, const Vec3& head, float horizon) const {
    Ball b = b0;
    const float r = tun.projectileRadius * b.scale, h = 1.f / 120;
    int bounces = b.bounces;
    for (float t = 0; t < horizon; t += h) {
        Vec3 at;
        bounces += fireSub(b, h, at);
        if (bounces >= tun.fireBounces) return -1.f;
        if (bodyTouches(head, b.pos, r)) return t;
    }
    return -1.f;
}
Vec3 Game::botFireAim(int p, int h, const BotSkill& sk, Vec3& spinOut) {
    // at its target's body as the fireball would hop: tried out, straight, curved either way, and off the walls (owner,
    // 2026-11-02: no wall bounces). The best levels (BotSkill::hunts) pick a shape (half the time straight, a quarter
    // curved, a quarter off a wall); the others the one that gets there soonest; then its aim's error
    spinOut = {};
    int q = botAim(p);
    if (!rivals(p, q)) q = aimTarget(p, pl[p].in.head.p, facing(p));
    const Vec3 from = launcherPoint(p, h);
    const Vec3 tgt = pl[q].in.head.p;
    Vec3 flat{tgt.x - from.x, 0, tgt.z - from.z};
    flat = length(flat) > 1e-3f ? normalize(flat) : facing(p);
    const float speed = throwSpeedFromHandSpeed(sk.throwHand, p);
    const Vec3 side = normalize(cross(flat, kUp));
    // the ways along the floor to try: straight at it; curved (aimed out to one side, spun to bend back in); and off each
    // of the eight walls, aimed at the target's mirror image across it (a wall turns the ball along the floor exactly
    // as a mirror would; the hop goes on as it was: owner, 2026-11-02, banks were rare when aimed by guesswork)
    struct Way { Vec3 dir; float spin; int shape; };
    std::vector<Way> ways = {{flat, 0.f, 0}};
    if (sk.hunts) {
        // (curved: aimed out 9, 14 or 20 degrees, spun to bend back in about as much; one angle found too few at the
        // distances a match brings, 2026-11-17)
        for (float yawOff : {-0.35f, -0.25f, -0.15f, 0.15f, 0.25f, 0.35f}) {
            const float spin = (yawOff > 0 ? -1.f : 1.f) * 64.f * std::fabs(yawOff) * (dot(cross(kUp, flat), side) >= 0 ? 1.f : -1.f);
            ways.push_back({normalize(flat + side * std::tan(yawOff)), spin, 1});
        }
        const Vec3 T{tgt.x, 0, tgt.z}, F{from.x, 0, from.z};
        const float wall = ringApothem - tun.projectileRadius;
        for (int i = 0; i < 8; ++i) {
            const float a = (float)i * 0.25f * kPi;
            const Vec3 n{std::cos(a), 0, std::sin(a)};
            const Vec3 mirror = T - n * (2.f * (dot(T, n) - wall));
            const Vec3 d = mirror - F;
            // (toward that wall, and well off the straight line: the wall behind the target is only a straight throw)
            if (length(d) > 1e-3f && dot(normalize(d), n) > 0.15f && dot(normalize(d), flat) < 0.9f) ways.push_back({normalize(d), 0.f, 2});
        }
    }
    struct Try { float t, pitch; Vec3 dir; float spin; };
    Try best[3] = {{1e9f, -0.15f, flat, 0}, {1e9f, 0, flat, 0}, {1e9f, 0, flat, 0}};   // straight, curved, off a wall: the soonest of each
    for (const Way& w : ways)
        for (float deg : {-30.f, -22.f, -15.f, -9.f, -4.f, 0.f, 5.f, 10.f, 15.f}) {
            const float a = deg2rad(deg);
            Ball b;
            b.pos = from;
            b.vel = (w.dir * std::cos(a) + kUp * std::sin(a)) * speed;
            b.speedLimit = std::max(tun.fireMinSpeed, speed * std::cos(a));
            b.spin = kUp * w.spin;
            b.scale = 1.f;
            const float t = fireHitTime(b, tgt, 3.f);
            if (t >= 0 && t < best[w.shape].t) best[w.shape] = {t, a, w.dir, w.spin};
        }
    int pick = 0;
    if (sk.hunts) {   // (a shape: half straight, a quarter curved, a quarter off a wall; one that found nothing: straight.
        const float r = rnd();   //  At a person a quarter straight, the rest curved or off a wall: SPEKKIOCT, 2026-12-01)
        pick = pl[q].isBot ? (r < 0.5f ? 0 : r < 0.75f ? 1 : 2) : (r < 0.25f ? 0 : r < 0.65f ? 1 : 2);
        if (best[pick].t > 1e8f) pick = 0;
    }
    const Try& c = best[pick];
    spinOut = kUp * c.spin;
    const float yaw = (rnd() - 0.5f) * sk.aimError * 0.25f, pitch = c.pitch + (rnd() - 0.5f) * sk.aimError * 0.15f;
    const Vec3 f2 = Quat::axisAngle(kUp, yaw).rotate(c.dir);
    return normalize(f2 * std::cos(pitch) + kUp * std::sin(pitch));
}
bool Game::botFireDodge(int p, const BotSkill& sk, const Vec3& right, Vec3& bodyWant) {
    // the fireballs coming at it: once it has seen one (its reaction time), it does something about it (its level's
    // chance): a step to the side that clears every one it acts on, in time
    PlayerState& s = pl[p];
    const Vec3 stand = tun.start[p] + Vec3{0, 1.62f, 0};
    float soonest = 1e9f;
    std::vector<const Ball*> acting;
    for (int o = 0; o < np; ++o)
        for (int k = 0; k < kMaxFire; ++k) {
            const uint16_t bit = (uint16_t)(1u << (o * kMaxFire + k));
            const Ball& b = fire[o][k];
            if (b.state != BallState::Flying || b.instigator == p || friendly(p, b.instigator) || !alive(p)) {   // (a teammate's passes)
                s.fireSeen &= (uint16_t)~bit; s.fireAct &= (uint16_t)~bit; continue;
            }
            if (!(s.fireSeen & bit) && b.timer >= sk.reaction) {
                s.fireSeen |= bit;
                if (rnd() < sk.defend) s.fireAct |= bit;
            }
            if (!(s.fireAct & bit)) continue;
            const float t = fireHitTime(b, stand + s.botBody, 1.5f);
            if (t < 0) continue;
            acting.push_back(&b);
            soonest = std::min(soonest, t);
        }
    if (!acting.empty()) {
        float bestMove = 1e9f;
        for (float x : {0.35f, -0.35f, 0.6f, -0.6f, 0.9f, -0.9f, 0.f}) {
            const Vec3 o = right * x;
            const float move = length(o - s.botBody);
            if (moveTime(move, sk.bodySpeed, sk.bodyAccel) > soonest) continue;
            bool clear = true;
            for (const Ball* b : acting) clear &= fireHitTime(*b, stand + o, 1.5f) < 0;
            if (clear && move < bestMove) { bestMove = move; s.botDodge = o; }
        }
        if (bestMove < 1e8f) s.botDodgeUntil = now + 0.6f;
    }
    if (now < s.botDodgeUntil) { bodyWant = s.botDodge; return true; }
    return false;
}

void Game::stepPlayer(int p, float dt) {
    PlayerState& s = pl[p];
    Ball& b = s.ball;
    // shot clock runs while my ball is in my end of the court
    if (match == MatchState::InProgress && tun.useShotClock && np == 2) {
        bool inMyEnd = (b.state != BallState::Flying) || dot(b.pos, facing(p)) < -foulLine();
        if (inMyEnd) s.shotClock = std::max(0.f, s.shotClock - dt);
    } else {
        s.shotClock = tun.shotClockSeconds;
    }
    for (int h = 0; h < 2; ++h) {
        HandState& hs = s.hands[h];
        HandInput hi = s.in.hand[h];   // (THE CLASSIC THROW: its trigger read the original's way, Tunables::classicTrigger)
        if (tun.classicThrowNow() && !hi.bare) hi.trigger = tun.classicTrigger(hi.trigger);
        recordHand(p, h);

        bool pressed = hi.trigger > 0.55f && hs.prevTrigger <= 0.55f;
        bool released = hi.trigger < 0.35f;
        bool holding = (b.state == BallState::Held && b.heldHand == h);
        const bool clsThrow = tun.classicThrowNow() && !hi.bare;
        if (!holding) hs.releaseT = -1;
        const float handT = hs.histN ? hs.histT[(hs.histHead + 63) & 63] : now;
        // (THE CLASSIC THROW: let go... and only a hand that is seen lets go: a controller that is away for a moment reads as
        // trigger 0, and the ball flew off when it was back, its trigger still pulled; the 0.3.33 review, 2026-12-26. As
        // a guest's own look-ahead, below)
        if (!hi.tracked) hs.releaseT = -1;
        else if (clsThrow && holding && released && hs.releaseT < 0) hs.releaseT = handT;
        const bool waitClassic = clsThrow && holding && hs.releaseT >= 0 && handT - hs.releaseT < tun.classicSpinHalf;
        if (!s.isBot && hi.tracked && !waitClassic) {   // (... and launched classicSpinHalf on, the ball in hand till then)
            if (holding && (released || (clsThrow && hs.releaseT >= 0))) {
                Vec3 v = handVelocity(p, h, now);
                float sp = length(v);
                if (clsThrow && sp < 1e-3f) v = facing(p) * 1e-3f;   // (THE CLASSIC THROW: every release launches)
                // throws count in a match, and as warm-up while waiting for an opponent (scoring needs a match)
                const bool canThrow = match == MatchState::InProgress || match == MatchState::WaitingForPlayers;
                if ((sp < tun.throwMinHandSpeed && !clsThrow) || !canThrow) {
                    // dropped: the spawner's damped spring pulls the ball back to its idle point
                    b.state = BallState::Idle;
                    b.heldHand = -1;
                    b.vel = v;
                    emit(EventType::ThrowFail, p, h, b.pos, sp);
                } else {
                    launch(p, h, normalize(v), throwSpeedFromHandSpeed(sp, p), clsThrow ? classicSpin(p, h, hs.releaseT) : peakAngVel(p, h, now));
                    hs.releaseT = -1;
                }
            } else if (grabbable(b) && pickupInReach(p, h, b.pos, pressed, hi.trigger)) {
                // off the spawner: a trigger press at the ball, or a swing through it with the trigger already held
                // (THE PICKUP, 0.3.29: either only near the palm)
                b.state = BallState::Held; b.heldHand = h; b.vel = {};
                hs.heldT = handT;
                emit(EventType::Grab, p, h, b.pos);
            } else if (hi.trigger > 0.5f && (b.state == BallState::Flying || b.state == BallState::Returning) &&
                       (!s.onHands || now >= b.catchFrom) &&   // (HANDS: not straight back)
                       // (your own ball, whoever touched it last: owner, 2026-11-11, a player found a ball in their
                       // colour that the other player had blocked floating beside them, and it couldn't be caught)
                       (inReach(p, h, b.pos, catchReach(p)) || sawBallNear(p, catcherPoint(p, h), catchReach(p)) ||
                        (tun.fistReachNow() && !tun.classicPlayNow() && sawBallNear(p, fistPoint(p, h), catchReach(p))))) {
                // catch your own ball ("You can't catch your opponent's ball!")
                b.state = BallState::Held; b.heldHand = h; b.vel = {}; b.spin = {};
                b.hitWaitAt = -1;   // (CATCHES ONLINE: a catch that came while the hit waited wins)
                hs.heldT = handT;
                emit(EventType::Caught, p, h, b.pos);
            }
        }
        holding = (b.state == BallState::Held && b.heldHand == h);
        // "To activate your shield, you must first hold a charged ball."
        hs.shieldUp = hi.tracked && holding && shieldCharged(b) && tun.shields;   // (shields off = HOTDOG MODE; MAIDEN: any ball)
        // in Basic the gauntlet bumpers are always active, trigger or not. (The tutorial line "Pulling the trigger will
        // deactivate the knuckle guard on that hand" belongs to the tutorial's own setup, not Brawl Basic.)
        hs.knuckleUp = tun.knuckleGuards() && hi.tracked;   // (MATCH OPTIONS can turn them on or off in either rules)
        hs.prevTrigger = hi.trigger;
    }
}

// ---- the practice bot (owner, 2026-10-26): a person's body and limits, its skill set by its level. Throws
// raised 2026-10-27 from the owner's recorded matches (their median throw 14.5 m/s, at the game's top speed): ROOKIE
// about 9 m/s, PRO 12, UNBEATABLE 14 (the most a throw gives)
static const float OWN_READ_K = 0.5f;
static const BotSkill kBotSkills[kBotLevels] = {
    //  name         react  defend reads  misread hand body  accel throw  aim    hold         catch plan   strikes slap  hunts  shaped
    {"ROOKIE",      0.45f, 0.30f, false, 0.30f, 2.5f, 1.0f, 4.f,  4.2f, 0.60f, 2.0f, 4.0f, 0.2f, false, false, 0.00f, false, 0.70f},
    {"AMATEUR",     0.35f, 0.50f, false, 0.18f, 3.0f, 1.4f, 6.f,  4.8f, 0.45f, 1.6f, 3.4f, 0.5f, false, false, 0.00f, false, 0.70f},
    {"PRO",         0.25f, 0.65f, true,  0.10f, 3.8f, 1.8f, 7.f,  5.6f, 0.35f, 1.2f, 3.0f, 0.7f, false, false, 0.30f, false, 0.80f},
    {"ALL-STAR",    0.20f, 0.80f, true,  0.05f, 4.5f, 2.2f, 9.f,  6.0f, 0.20f, 0.9f, 2.2f, 0.9f, true,  false, 0.50f, false, 0.80f},
    {"CHAMPION",    0.17f, 0.92f, true,  0.02f, 5.2f, 2.6f, 11.f, 6.3f, 0.10f, 0.45f, 1.0f, 1.0f, true, true,  0.80f, true,  0.85f},
    {"UNBEATABLE",  0.15f, 1.00f, true,  0.00f, 6.0f, 3.0f, 12.f, 6.5f, 0.00f, 0.30f, 0.70f, 1.0f, true, true,  0.90f, true,  0.85f},
};
const BotSkill& botSkill(int level) { return kBotSkills[level < 0 ? 0 : level >= kBotLevels ? kBotLevels - 1 : level]; }
BotSkill botSkillAt(float level) {
    level = clampf(level, 0.f, kBotLevels - 1.f);
    const int i = std::min((int)level, kBotLevels - 2);
    const float f = level - i;
    const BotSkill &a = kBotSkills[i], &b = kBotSkills[i + 1];
    BotSkill s = f < 0.5f ? a : b;
    auto mix = [&](float BotSkill::*m) { s.*m = a.*m + (b.*m - a.*m) * f; };
    for (float BotSkill::*m : {&BotSkill::reaction, &BotSkill::defend, &BotSkill::readError, &BotSkill::handSpeed, &BotSkill::bodySpeed,
                               &BotSkill::bodyAccel, &BotSkill::throwHand, &BotSkill::aimError, &BotSkill::holdMin, &BotSkill::holdMax,
                               &BotSkill::catchChance, &BotSkill::slap, &BotSkill::shaped})
        mix(m);
    return s;
}
BotSkill Game::botSkillOf(int p) const {
    if (pl[p].botLevel >= 0) return botSkill(pl[p].botLevel);
    return tun.botAdapt ? botSkillAt(tun.botMatch) : botSkill(tun.botLevel);
}

// the stances: each hand's grip from the head (head frame: x right, y up, z back; the right hand, the left mirrored)
// and its controller's pitch / yaw / roll (degrees), how low it crouches, and how much it bobs
struct BotStance { const char* name; Vec3 pos[2]; Vec3 rot[2]; float crouch, bob; };
static const BotStance kStances[kBotStances] = {
    // (the avatar puts an elbow behind its hand, along the hand's direction: hands tipped up keep the elbows down by
    // the ribs; owner, 2026-10-28: elbows stuck out in every stance. Where the hands are is the bot's defence: kept)
    {"KITTEN",  {{-0.25f, -0.40f, -0.25f}, {0.25f, -0.40f, -0.25f}}, {{28, 0, 0}, {28, 0, 0}}, 0.00f, 1.0f},       // paws up
    {"RELAXED", {{-0.19f, -0.86f, -0.02f}, {0.19f, -0.86f, -0.02f}}, {{-88, 0, 0}, {-88, 0, 0}}, 0.00f, 0.7f},     // arms down
    {"BOXER",   {{-0.11f, -0.17f, -0.34f}, {0.13f, -0.21f, -0.22f}}, {{50, -10, 25}, {50, 10, -25}}, 0.05f, 1.8f},  // fists up
    {"KARATE",  {{-0.06f, -0.34f, -0.44f}, {0.22f, -0.60f, 0.02f}}, {{10, 0, 70}, {0, 0, -90}}, 0.08f, 0.8f},     // lead hand out, one chambered
    {"MANTIS",  {{-0.14f, -0.10f, -0.34f}, {0.14f, -0.10f, -0.34f}}, {{40, 0, 0}, {40, 0, 0}}, 0.06f, 1.0f},      // raised, forearms up
    {"MONKEY",  {{-0.30f, -0.60f, -0.30f}, {0.30f, -0.60f, -0.30f}}, {{-20, 0, 0}, {-20, 0, 0}}, 0.18f, 2.2f},    // low, loose, bouncing
};
const char* botStanceName(int stance) { return kStances[stance < 0 ? 0 : stance >= kBotStances ? kBotStances - 1 : stance].name; }
int Game::botStanceFor(int p, float level) const {   // (NEW BOT: from botLook, each corner its own; beginners an open one)
    static const int kOpen[3] = {STANCE_KITTEN, STANCE_RELAXED, STANCE_MONKEY};
    uint32_t h = botLook ^ (0x9E3779B9u * (uint32_t)(p + 1));
    h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16;
    return level < 1.5f ? kOpen[h % 3] : (int)(h % kBotStances);
}

// a person's movement toward a target: never faster than vmax, speeding up and slowing down at most amax (no
// teleporting, no instant stops)
static void approach(Vec3& x, Vec3& v, const Vec3& target, float vmax, float amax, float dt) {
    const Vec3 e = target - x;
    const float d = length(e);
    const Vec3 want = d > 1e-5f ? e / d * std::min(vmax, std::sqrt(2.f * amax * d)) : Vec3{};
    Vec3 dv = want - v;
    const float l = length(dv), m = amax * dt;
    if (l > m) dv *= m / l;
    v += dv;
    x += v * dt;
    if (d < 0.003f && length(v) < 0.5f) { x = target; v = {}; }   // there: settled (not trembling about it)
}
// a bot's hands (the owner, 2026-12-26: "add the calmer hands to our practice bot"): as approach, but the last stretch
// eased in (within amax / k^2 the speed falls with the distance, k a second), so a hand kept on a spot that itself moves
// a little no longer overshoots it and turns back at full acceleration, frame after frame: that read as trembling
static void approachCalm(Vec3& x, Vec3& v, const Vec3& target, float vmax, float amax, float dt, float k) {
    const Vec3 e = target - x;
    const float d = length(e), c = amax / k;
    const Vec3 want = d > 1e-5f ? e / d * std::min(vmax, std::sqrt(c * c + 2.f * amax * d) - c) : Vec3{};
    Vec3 dv = want - v;
    const float l = length(dv), m = amax * dt;
    if (l > m) dv *= m / l;
    v += dv;
    x += v * dt;
}
constexpr float kBotHandCalm = 36.f;
static float moveTime(float d, float vmax, float amax) {   // from standing still to standing still, d metres away
    return d < vmax * vmax / amax ? 2.f * std::sqrt(d / amax) : d / vmax + vmax / amax;
}

Quat Game::botFacing(int p) const {
    const PlayerState& s = pl[p];
    return s.isBot && s.botFaceSet ? s.botFace : s.in.head.q;   // (BOT IDLE MOTION: not its glances)
}
// its facing turned by `turn` about up from its rules' own (PIVOT AND REACH), its bow left out: where its shoulders go
Quat Game::botFacingAt(int p, float turn) const {
    const float a = p < 2 && !octagon() ? deg2rad(p == 0 ? -90.f : 90.f) : std::atan2(-facing(p).x, -facing(p).z);
    return Quat::axisAngle(kUp, a + turn);
}
// A catching hand's turn (the owner, 2026-12-19: catching its own return at its head, its arm "a chicken wing thing"):
// the rig draws the elbow where the back of the hand points. Low, the hand as at rest (as every catch was); from the
// chest up, the forearm raised, the palm toward the ball coming, the back of the hand toward the body, so the elbow
// hangs down behind the hand, as a person catches a ball at their face. Between, blended. Its catch zone (catcherOffset)
// goes with it: botBlockGrip and botHomingCatch place the hand from this turn
Quat Game::botCatchQ(int p, int h, const Vec3& at, const Vec3& ballVel) const {
    const Quat face = botFacing(p);
    const Quat rest = face * Quat::axisAngle({1, 0, 0}, deg2rad(-20));
    const float sd = h == 1 ? 1.f : -1.f;
    const float y0 = botShoulder(p, h).y;
    const float e = clampf((at.y - (y0 - 0.25f)) / 0.25f, 0.f, 1.f);   // (0 a chest's height and below, 1 at the shoulder)
    if (e <= 0.f) return rest;
    const Vec3 fwd = face.rotate({0, 0, -1}), up{0, 1, 0};
    const Vec3 line = normalize(up * 0.85f + fwd * 0.35f + face.rotate({sd * 0.15f, 0, 0}));   // (the forearm: up, a little out)
    Vec3 palm = length2(ballVel) > 1e-6f ? normalize(ballVel) * -1.f : fwd;   // (toward the ball)
    palm = palm - line * dot(palm, line);
    if (length2(palm) < 0.01f) palm = fwd - line * dot(fwd, line);   // (a ball down the forearm's line: the palm forward)
    palm = normalize(palm);
    const Vec3 lineL = normalize(Vec3{0, 0.047f, -1.f}), palmL{-sd, 0, 0};   // (the hand's own: as the bots' wrists have it)
    Quat t = fromTo(lineL, line);
    Vec3 have = t.rotate(palmL);
    have = have - line * dot(have, line);
    if (length2(have) > 1e-8f) {
        have = normalize(have);
        t = Quat::axisAngle(line, std::atan2(dot(cross(have, palm), line), dot(have, palm))) * t;
    }
    return nlerp(rest, t, e);
}

Vec3 Game::botShoulder(int p, int h) const {
    const Pose& hd = pl[p].in.head;   // (the bot's head stays level, facing the court)
    const Vec3 o = tun.botShoulder;
    return hd.p + botFacing(p).rotate({h == 1 ? o.x : -o.x, 0, o.z}) + Vec3{0, o.y, 0};
}
Vec3 Game::botWrist(int h, const Pose& grip) const {
    const Vec3 w = tun.botWrist;
    return grip.transform({h == 1 ? w.x : -w.x, w.y, w.z});
}
Pose Game::botTuck(int p, int h, const Vec3& head) const {
    const Quat q = botFacing(p);
    return {q * Quat::axisAngle({1, 0, 0}, deg2rad(-20)),
            head + q.rotate({h == 1 ? 0.20f : -0.20f, 0, 0.12f}) + Vec3{0, -0.48f, 0}};
}
Vec3 Game::botInReach(int p, int h, const Pose& grip) const {
    const Vec3 sh = botShoulder(p, h), w = botWrist(h, grip), d = w - sh;
    const float l = length(d);
    return l > tun.botArm ? grip.p + d * (tun.botArm / l - 1.f) : grip.p;   // (the hand moves in with its wrist)
}

// What flying a ball on goes by and the snapshots don't say (2026-12-26, tools/run_lag_test.py's jumps): how long it has
// flown, its headway, and whether its owner's throw has crossed their foul line. The copy's own were kept from frame to
// frame, so its clock ran on by the whole lead each frame, some ten times too fast: a slow ball was soon taken for a stuck
// one and drawn going home, and a throw into its owner's own foul zone drawn bouncing on to the wall (up to 1.5 m off)
void Game::knowFlights(float lead) {
    const float at = ahead.snapNow >= 0.f ? ahead.snapNow : now - lead;
    for (int p = 0; p < np; ++p) {
        Ball& b = pl[p].ball;
        Ahead::Flight& f = ahead.flight[p];
        const bool flies = b.state == BallState::Flying, back = b.state == BallState::Returning;
        if (!flies && !back) { f.kind = 0; f.pending = false; continue; }
        bool thrown = f.kind == 0;
        for (const GameEvent& e : events) thrown |= e.type == EventType::Throw && e.player == p;   // (caught and thrown between two)
        const int kind = 1 | (back ? 2 : 0) | (b.homing ? 4 : 0) | (b.fouled ? 8 : 0) | (b.juggling ? 16 : 0) | (b.instigator + 1) << 5;
        if (thrown || kind != f.kind) {   // (each of these starts its clock again on the host: a throw, a block, the way back)
            f.pending = thrown && flies && b.instigator == p;
            f.kind = kind;
            f.since = at;
            f.progX = b.pos.x; f.progZ = b.pos.z; f.progT = 0;
        }
        b.timer = std::max(0.f, at - f.since);
        if (dot(b.pos, facing(p)) > -foulLine()) f.pending = false;
        const float moved = np == 2 ? std::fabs(b.pos.x - f.progX) : length(Vec3{b.pos.x - f.progX, 0, b.pos.z - f.progZ});
        if (moved >= tun.stuckDistance) { f.progX = b.pos.x; f.progZ = b.pos.z; f.progT = b.timer; }
        b.rechargePending = f.pending;
        b.progX = f.progX; b.progZ = f.progZ; b.progT = f.progT;
    }
}

void Game::guestFrame(int L, float dt) {
    if (dt <= 0) return;
    now += std::min(dt, 0.05f);
    if (L < 0 || L >= np) return;
    PlayerState& me = pl[L];
    for (int h = 0; h < 2; ++h) recordHand(L, h);
    Ball& mb = me.ball;
    if (mb.state == BallState::Held && mb.heldHand >= 0 && mb.heldHand < 2)
        mb.pos = me.in.hand[mb.heldHand].grip.transform(holdLocal(mb.heldHand));
}
bool Game::lookAhead(int L, float lead, float dt) {
    // (two players; four in FOUR CORNERS from hosts that send what it takes, 0.3.24: their clock with the balls' spin
    // and bounces, ahead.snapNow; FIREBALL BLITZ's fireballs from hosts that send their spin and bounces and the clock,
    // ahead.fireKnown, 0.3.24. An older host's four-player room or FIREBALL BLITZ: the snapshots as they come)
    const bool oct = octagon();
    if (L < 0 || L >= np || dt <= 0) return false;
    if (oct ? !ahead.fireKnown : (np != 2 && !(np == 4 && ahead.snapNow >= 0.f))) return false;
    dt = std::min(dt, 0.05f);
    lead = clampf(lead, 0.f, 0.4f);
    now += dt;   // (a client's game isn't stepped: its clock runs here, for the hands' history)
    knowFlights(lead);
    PlayerState& me = pl[L];
    for (int h = 0; h < 2; ++h) recordHand(L, h);
    auto flying = [](const Ball& b) { return b.state == BallState::Flying || b.state == BallState::Returning; };
    const bool canThrow = match == MatchState::InProgress || match == MatchState::WaitingForPlayers;
    Ball& mb = me.ball;
    // my grab (off the tee) or catch: in my hand at once, by the game's own rules (the host takes it when my trigger
    // reaches it). A catch is judged against the ball as drawn: where the host will have it when my hand gets there
    if (ahead.held) {
        if (mb.state == BallState::Held || ahead.mine || !canThrow || now - ahead.heldAt > lead + 0.5f) ahead.held = false;
    } else if (!ahead.mine && canThrow && mb.state != BallState::Held && lead > 0.02f) {
        const Vec3 drawn = ahead.valid[L] ? ahead.shown[L] : mb.pos;
        for (int h = 0; h < 2 && !ahead.held; ++h) {
            HandInput hi = me.in.hand[h];
            if (!hi.tracked) continue;
            if (tun.classicThrowNow() && !hi.bare) hi.trigger = tun.classicTrigger(hi.trigger);   // (THE CLASSIC THROW)
            const bool pressed = hi.trigger > 0.55f && ahead.prevTrig[h] <= 0.55f;
            const float reach = catchReach(L);
            const bool grab = grabbable(mb) && pickupInReach(L, h, mb.pos, pressed, hi.trigger);   // (THE PICKUP, 0.3.29)
            const bool caught = hi.trigger > 0.5f && flying(mb) && (!me.onHands || now >= mb.catchFrom) &&
                                inReach(L, h, drawn, reach);   // (your own ball, always; HANDS: not straight back)
            if (grab || caught) { ahead.held = true; ahead.heldHand = h; ahead.heldAt = now; }
        }
    }
    for (int h = 0; h < 2; ++h)
        ahead.prevTrig[h] = tun.classicThrowNow() && !me.in.hand[h].bare ? tun.classicTrigger(me.in.hand[h].trigger) : me.in.hand[h].trigger;
    if (ahead.held) { mb.state = BallState::Held; mb.heldHand = ahead.heldHand; mb.vel = mb.spin = {}; ahead.valid[L] = false; }
    // (THE CLASSIC THROW: when it came to my hand, as the host's step has it: a slap shot's speed counts from there)
    const int holds = mb.state == BallState::Held && !ahead.mine && mb.heldHand >= 0 && mb.heldHand < 2 ? mb.heldHand : -1;
    if (holds >= 0 && holds != ahead.holds && me.hands[holds].histN)
        me.hands[holds].heldT = me.hands[holds].histT[(me.hands[holds].histHead + 63) & 63];
    ahead.holds = holds;
    // a ball in my hand is drawn in my hand as it is now (the snapshot has my hand as the host last heard of it), and
    // its shield is up at once
    if (mb.state == BallState::Held && mb.heldHand >= 0 && mb.heldHand < 2) mb.pos = me.in.hand[mb.heldHand].grip.transform(holdLocal(mb.heldHand));
    for (int h = 0; h < 2; ++h)
        me.hands[h].shieldUp = me.in.hand[h].tracked && mb.state == BallState::Held && mb.heldHand == h && shieldCharged(mb) && tun.shields &&
                               !ahead.mine;   // (thrown here: the snapshots still have it in my hand for a round trip)
    // my throw: the host launches it when my let-go reaches it, from the same hand motion; here it leaves at once
    if (ahead.mine) {
        // the host has it once its own Throw (or ThrowFail) for me has come (owner's test, 2026-11-05: a ball caught and
        // sent straight back was taken as the host's at once, its snapshot still had my ball flying home, mine, and the
        // throw drawn here was dropped: the ball flew on past me and snapped back 3.5 m)
        for (const GameEvent& e : events)
            if ((e.type == EventType::Throw || e.type == EventType::ThrowFail) && e.player == L) ahead.mineHost = true;
        const bool hostHas = ahead.mineHost && (mb.state != BallState::Held || mb.heldHand < 0);
        if (hostHas || !canThrow || now - ahead.mineAt > lead + 0.5f) {
            ahead.mine = false;
            if (!hostHas) ahead.valid[L] = false;   // (the host didn't throw it: back to what it says)
            const int k = ahead.mineSlot;
            if (oct && k >= 0 && k < kMaxFire) {   // (FIREBALL BLITZ: my fireball, drawn in the slot the host would pick)
                if (!hostHas) ahead.fireValid[L][k] = false;
                else if (fire[L][k].state != BallState::Flying)   // (the host put it in another: its glide goes with it)
                    for (int j = 0; j < kMaxFire; ++j)
                        if (j != k && fire[L][j].state == BallState::Flying && !ahead.fireValid[L][j]) {
                            ahead.fireShown[L][j] = ahead.fireShown[L][k]; ahead.fireTarget[L][j] = ahead.fireTarget[L][k];
                            ahead.fireTvel[L][j] = ahead.fireTvel[L][k]; ahead.fireErr[L][j] = ahead.fireErr[L][k];
                            ahead.fireValid[L][j] = ahead.fireValid[L][k];
                            ahead.fireValid[L][k] = false;
                            break;
                        }
                ahead.mineSlot = -1;
            }
        }
    } else if (mb.state == BallState::Held && mb.heldHand >= 0 && mb.heldHand < 2 && canThrow && lead > 0.02f) {
        const int h = mb.heldHand;
        HandInput hi = me.in.hand[h];
        if (tun.classicThrowNow() && !hi.bare) hi.trigger = tun.classicTrigger(hi.trigger);   // (THE CLASSIC THROW)
        Vec3 v = handVelocity(L, h, now);
        float sp = length(v);
        // (THE CLASSIC THROW: as the host's step: launched classicSpinHalf after the trigger let go, whatever the speed)
        const bool clsThrow = tun.classicThrowNow() && !hi.bare;
        const HandState& hsw = me.hands[h];
        const float handT = hsw.histN ? hsw.histT[(hsw.histHead + 63) & 63] : now;
        if (!clsThrow || !hi.tracked) ahead.relT[h] = -1;
        else if (ahead.relT[h] < 0 && hi.trigger < 0.35f) ahead.relT[h] = handT;
        if (clsThrow && sp < 1e-3f) { v = facing(L) * 1e-3f; sp = 1e-3f; }
        const bool goes = clsThrow ? ahead.relT[h] >= 0 && handT - ahead.relT[h] >= tun.classicSpinHalf
                                   : hi.trigger < 0.35f && sp >= tun.throwMinHandSpeed;
        if (hi.tracked && goes) {
            const Ball keep = mb;
            const size_t ne = events.size();
            // (from where the host launches it: the ball in the fist, where the last step left it, not the
            // launcher point 25 cm ahead: 17 cm apart, owner's tests 2026-11-11)
            const HandState& hs = me.hands[h];
            const Pose was = hs.histN >= 2 ? hs.gripHist[(hs.histHead + 62) & 63] : hi.grip;
            mb.pos = was.transform(holdLocal(h));
            Ball fireKeep[kMaxFire];
            for (int k = 0; k < kMaxFire; ++k) fireKeep[k] = fire[L][k];
            launch(L, h, normalize(v), throwSpeedFromHandSpeed(sp, L), clsThrow ? classicSpin(L, h, ahead.relT[h]) : peakAngVel(L, h, now));
            ahead.relT[h] = -1;
            events.resize(ne);   // (the host's Throw comes with a snapshot: its sound plays once)
            ahead.mineBall = mb;   // (as launched: each frame flies it on from here)
            if (oct) {   // (FIREBALL BLITZ: the launch made it a fireball, in the first free slot, as the host's will)
                ahead.mineSlot = 0;
                for (int k = 0; k < kMaxFire; ++k) if (fireKeep[k].state != BallState::Flying) { ahead.mineSlot = k; break; }
                ahead.mineBall = fire[L][ahead.mineSlot];
                for (int k = 0; k < kMaxFire; ++k) fire[L][k] = fireKeep[k];   // (the snapshot's, till the host has it)
                ahead.fireValid[L][ahead.mineSlot] = false;
            }
            mb = keep;
            ahead.mine = true;
            ahead.mineHost = false;
            ahead.mineAt = now;
            ahead.valid[L] = false;
        }
    }
    // the balls as the host will have them: a copy of the game flies them on from the snapshot (my hands where they
    // are now: where the host will have them then; the other's as last sent). How far: all the lead at my end of the
    // court, where my hands meet a ball (what I do there lands); none at the other's end, where what they do with it
    // (a block, a catch) is drawn where it happens instead of flying on past it and snapping back. A ball coming at me
    // looks a little quicker, one going away a little slower (owner's test, 2026-11-05: snaps of up to 3.5 m when the
    // whole lead flew on past the other's blocks)
    Game c = *this;
    c.events.clear();
    // (FIREBALL BLITZ: nobody is knocked out in the copy. A knockout puts out every fireball in the room, and the
    // fireballs flown on after it in this copy would be drawn gone with it)
    if (oct) for (int q = 0; q < np; ++q) if (c.alive(q)) c.pl[q].health = 1000;
    const float step = 1.f / 90.f;
    const bool two = np == 2 && !oct;
    const float xMe = tun.start[L].x, xThem = two ? tun.start[1 - L].x : 0.f;
    // (four players, and FIREBALL BLITZ's ring: by the nearest other player still in instead of the other end; all the
    // lead at my place, none at theirs, where what they do with it is drawn where it happens. Across the floor: everyone
    // stands at the same height)
    auto flat = [](const Vec3& a, const Vec3& b) { const float x = a.x - b.x, z = a.z - b.z; return std::sqrt(x * x + z * z); };
    auto weight = [&](const Vec3& at) {
        if (two) return std::fabs(xMe - xThem) < 1.f ? 1.f : clampf((at.x - xThem) / (xMe - xThem), 0.f, 1.f);
        const float mine = flat(at, tun.start[L]);
        float theirs = 1e9f;
        for (int q = 0; q < np; ++q) if (q != L && alive(q)) theirs = std::min(theirs, flat(at, tun.start[q]));
        return mine + theirs < 1e-3f || theirs > 1e8f ? 1.f : clampf(theirs / (mine + theirs), 0.f, 1.f);
    };
    auto away = [&](const Ball& sb) {   // (going away from me: off my block, as the host has it once it has the block)
        if (two) return sb.vel.x * (xThem - xMe) > 0.f;
        return sb.vel.x * (sb.pos.x - tun.start[L].x) + sb.vel.z * (sb.pos.z - tun.start[L].z) > 0.f;
    };
    // a guess the snapshots correct glides over (about a tenth of a second); a big one snaps. Only a jump in the
    // guess is a correction: where last frame's guess would have the ball now, at its own speed, against where this
    // one has it. A bounce or a block in the guess is the ball's own path, drawn as it is (owner, 2026-11-10: the
    // ball wobbled with no lag at all: the glide had kept each ball going the way it was drawn going, so at every
    // bounce and block it flew on into the wall or the hand and swung back and forth across its path, up to 1.15 m,
    // for half a second; tools/run_lag_test.py, the swing after a turn). Returns the ball as drawn
    auto glide = [&](const Ball& b, Vec3& shown, Vec3& target, Vec3& tvel, Vec3& err, bool& valid, bool mine) {
        if (valid) {
            Vec3 jump{};
            const float sv = length(b.vel), st = length(tvel);
            if (sv < 0.5f || st < 0.5f || dot(b.vel, tvel) > 0.9f * sv * st)   // (turned: a bounce, not a correction)
                jump = target + tvel * dt - b.pos;
            const Vec3 corr = err + jump;
            // (my own throw: a softer glide, over about a fifth of a second: the host's throw, from my hand motion as it
            // arrived, differs a little from the one launched here)
            err = length(corr) < 3.f ? corr * std::exp(-dt * (mine ? 5.f : 10.f)) : Vec3{};
        } else {
            err = {};
        }
        target = b.pos;
        tvel = b.vel;
        Ball out = b;
        out.pos = b.pos + err;
        shown = out.pos;
        valid = true;
        return out;
    };
    if (oct) {   // FIREBALL BLITZ (0.3.24): the fireballs, as the balls are below (a player's own ball never flies
        // there): each one flown on in the copy; my throw's from when I let go, in the slot the host will put it in;
        // my block of one kept until the host has it
        for (int p = 0; p < np; ++p)
            for (int k = 0; k < kMaxFire; ++k) {
                if (ahead.fireBlk[p][k]) {   // (my block, kept until the snapshots show the host's)
                    const Ball& sf = fire[p][k];
                    const bool hostHas = sf.state == BallState::Flying && sf.instigator == L && away(sf);
                    if (hostHas || sf.state != BallState::Flying || now - ahead.fireBlkReal[p][k] > lead + 0.5f) ahead.fireBlk[p][k] = false;
                }
                Ball& b = c.fire[p][k];
                const bool mineHere = p == L && ahead.mine && k == ahead.mineSlot;
                if (mineHere || ahead.fireBlk[p][k]) {   // (a flight launched here: flown from then, as a ball's is)
                    const Ball& from = mineHere ? ahead.mineBall : ahead.fireBlkBall[p][k];
                    const float at = mineHere ? ahead.mineAt : ahead.fireBlkAt[p][k];
                    const float w = weight(ahead.fireValid[p][k] ? ahead.fireShown[p][k] : from.pos);
                    const float fly = std::max(0.f, (now - (1.f - w) * lead) - at);
                    b = from;
                    for (float t = 0; t < fly - 1e-4f && b.state == BallState::Flying; t += step) c.stepFire(p, k, std::min(step, fly - t));
                } else if (b.state == BallState::Flying) {
                    const float l = lead * weight(b.pos);
                    for (float t = 0; t < l - 1e-4f && b.state == BallState::Flying; t += step) {
                        const float h = std::min(step, l - t);
                        const size_t ne = c.events.size();
                        c.stepFire(p, k, h);
                        bool myBlock = false;
                        for (size_t i = ne; i < c.events.size(); ++i)
                            myBlock |= (c.events[i].type == EventType::ShieldBlock || c.events[i].type == EventType::KnuckleBlock) && c.events[i].player == L;
                        if (myBlock && b.state == BallState::Flying && !ahead.fireBlk[p][k]) {
                            ahead.fireBlk[p][k] = true;
                            ahead.fireBlkBall[p][k] = b;
                            ahead.fireBlkAt[p][k] = now - lead + t + h;
                            ahead.fireBlkReal[p][k] = now;
                        }
                    }
                } else {
                    ahead.fireValid[p][k] = false;
                    ahead.fireErr[p][k] = {};
                    continue;
                }
                if (b.state != BallState::Flying) {   // (it fizzles or hits someone within the lead: as the copy has it)
                    ahead.fireValid[p][k] = false;
                    ahead.fireErr[p][k] = {};
                    fire[p][k] = b;
                    continue;
                }
                fire[p][k] = glide(b, ahead.fireShown[p][k], ahead.fireTarget[p][k], ahead.fireTvel[p][k], ahead.fireErr[p][k],
                                   ahead.fireValid[p][k], p == L);
            }
        if (ahead.mine) { mb.state = BallState::Dead; mb.heldHand = -1; }   // (out of my hand: the host's tee ball comes)
        return true;
    }
    // my block, once seen, is kept until the snapshots show the host's (owner's test, 2026-11-05: flown again from each
    // snapshot against my hand as it is now, gone on past the block, the ball flipped between two paths every other
    // frame: a zigzagging tail)
    for (int p = 0; p < np; ++p) {
        if (!ahead.blk[p]) continue;
        const Ball& sb = pl[p].ball;
        const bool hostHas = flying(sb) && sb.instigator == L && away(sb);
        if (hostHas || !flying(sb) || now - ahead.blkReal[p] > lead + 0.5f) ahead.blk[p] = false;
    }
    for (int p = 0; p < np; ++p) {
        Ball& b = c.pl[p].ball;
        // a flight launched here (my throw, my block): flown from then on by the time the ball is drawn at. That time
        // runs `lead` ahead at my end and with the snapshots at the other's: here (now - (1 - w) * lead) on my clock
        const bool local = (p == L && ahead.mine) || ahead.blk[p];
        if (local) {
            const Ball& from = p == L && ahead.mine ? ahead.mineBall : ahead.blkBall[p];
            const float at = p == L && ahead.mine ? ahead.mineAt : ahead.blkAt[p];
            const float w = weight(ahead.valid[p] ? ahead.shown[p] : from.pos);
            const float fly = std::max(0.f, (now - (1.f - w) * lead) - at);
            b = from;
            for (float t = 0; t < fly - 1e-4f && flying(b); t += step) c.stepBall(p, std::min(step, fly - t));
        } else if (flying(b)) {
            const float l = lead * weight(b.pos);
            for (float t = 0; t < l - 1e-4f && flying(b); t += step) {
                const float h = std::min(step, l - t);
                const size_t ne = c.events.size();
                c.stepBall(p, h);
                bool myBlock = false;
                for (size_t i = ne; i < c.events.size(); ++i)
                    myBlock |= (c.events[i].type == EventType::ShieldBlock || c.events[i].type == EventType::KnuckleBlock) && c.events[i].player == L;
                if (myBlock && flying(b) && !ahead.blk[p]) {   // (blocked at the time it is drawn at, t + h after the snapshot)
                    ahead.blk[p] = true;
                    ahead.blkBall[p] = b;
                    ahead.blkAt[p] = now - lead + t + h;
                    ahead.blkReal[p] = now;
                }
            }
        } else {
            ahead.valid[p] = false;
            ahead.err[p] = {};
            continue;
        }
        if (!flying(b)) {   // (it lands, is caught or goes home within the lead: drawn as the copy has it)
            ahead.valid[p] = false;
            ahead.err[p] = {};
            pl[p].ball = b;
            continue;
        }
        pl[p].ball = glide(b, ahead.shown[p], ahead.target[p], ahead.tvel[p], ahead.err[p], ahead.valid[p], p == L);
    }
    return true;
}


// player q's hand hh blocks ball `ball` moving from -> to: its shield (pass 0) or its knuckle guard (pass 1); the ball
// deflected off it, the events emitted. (The step's own check and BLOCKS ONLINE's late one)
bool Game::tryBlock(Ball& b, int ball, int q, int hh, int pass, const Vec3& from, const Vec3& to, float r) {
    Vec3 n;
    const bool cls = tun.classicDeflectNow();   // (KNUCKLE RETURNS: CLASSIC, 0.3.33)
    if (cls && now < b.quietUntil) return false;   // (just blocked: one swing, one hit)
    if (pass == 0 && hitsShield(q, hh, from, to, r, n)) {
        Vec3 vs = recentHandVel(q, hh, shieldLocal(hh).p, now);
        const float into = std::fabs(dot(b.vel - vs, n));   // (the ball's speed into the shield: the event's value, BUZZ: CLASSIC's)
        if (cls) classicDeflect(b, ball, q, false, n, vs, from);
        else deflectMoving(b, n, vs, q, tun.advanced ? tun.shieldAimAssistAdvancedDeg : tun.shieldAimAssistBasicDeg, from);
        if (tun.maidenNow()) {   // SHIELDS: ALWAYS ON (MAIDEN): a block, and the shield stays
            emit(EventType::ShieldBlock, q, hh, from, into, ball);
            return true;
        }
        if (!(np == 4 && tun.teamMode == TEAMS_3V1 && q == tun.theOne)) {   // (THE ONE's shield never breaks)
            pl[q].ball.charged = false;        // "Shield breaks on hit": the held ball loses its charge
            pl[q].hands[hh].shieldUp = false;
        }
        emit(EventType::ShieldBlock, q, hh, from, into, ball);
        emit(EventType::ShieldBreak, q, hh, from);
        return true;
    }
    float entry = 0.f;
    if (pass == 1 && pl[q].hands[hh].knuckleUp && hitsBox(knucklePose(q, hh), tun.knuckleHalf, from, to, r, n, &entry)) {
        const Pose guard = knucklePose(q, hh);
        Vec3 lo = tun.knuckleOffsetNow();
        if (hh == 0) lo.x = -lo.x;
        // (WALL GRIP: the guard's speed where the ball meets it, its nearest point (the guard's frame is the grip's), so
        // a guard turning as it punches spins the ball one way or the other; pull request #26)
        const bool grip = gripsNow();
        if (grip) {
            const Vec3 at = guard.q.conj().rotate(lerp(from, to, entry) - guard.p), hf = tun.knuckleHalf;
            lo += Vec3{clampf(at.x, -hf.x, hf.x), clampf(at.y, -hf.y, hf.y), clampf(at.z, -hf.z, hf.z)};
        }
        Vec3 vs = recentHandVel(q, hh, lo, now);
        if (cls) {   // (off the plane the player faces, as the reference's)
            classicDeflect(b, ball, q, true, facing(q), vs, from);
            emit(EventType::KnuckleBlock, q, hh, from, length(b.vel), ball);
            return true;
        }
        // bounce off the guard's front face (fist forward), not whichever box face was entered first
        Vec3 face = guard.q.rotate({0, 0, -1});
        if (dot(face, b.vel - vs) > 0) face = -face;
        n = normalize(face * 0.75f + n * 0.25f);
        deflectMoving(b, n, vs, q, tun.knuckleAimAssistDeg, from, true, grip ? r : 0.f);
        emit(EventType::KnuckleBlock, q, hh, from, length(b.vel), ball);
        return true;
    }
    return false;
}

bool Game::sawBallNear(int p, const Vec3& at, float reach) const {
    const float late = std::min(seenLate[p], lateCatchMax);
    if (!lateCatch || late <= 0.f) return false;
    const BallTrack& k = track[p];
    const float from = now - late - lateCatchSlack, to = now - late + lateCatchSlack;
    for (int i = 0; i + 1 < k.n; ++i) {   // newest first: each stretch of the path between two steps
        const int i1 = (k.head + BallTrack::kN - 1 - i) % BallTrack::kN, i0 = (i1 + BallTrack::kN - 1) % BallTrack::kN;
        if (k.t[i1] < from) break;
        if (k.t[i0] > to) continue;
        const Vec3 a = k.p[i0], ab = k.p[i1] - a;
        const float u = clampf(dot(at - a, ab) / std::max(1e-6f, dot(ab, ab)), 0.f, 1.f);
        if (length(at - (a + ab * u)) < reach) return true;
    }
    return false;
}

void Game::recordHand(int p, int h) {
    HandState& hs = pl[p].hands[h];
    const HandInput& hi = pl[p].in.hand[h];
    float t = now;
    if (pl[p].in.sampleT >= 0.f) {   // HAND TIMES: the headset's own time for it; a sample already recorded isn't again
        t = pl[p].in.sampleT;
        if (hs.histN && t <= hs.histT[(hs.histHead + 63) & 63] + 1e-5f) return;
    }
    hs.hist[hs.histHead] = launcherPoint(p, h);
    hs.angHist[hs.histHead] = hi.angVel;
    hs.gripHist[hs.histHead] = hi.grip;
    hs.histT[hs.histHead] = t;
    hs.histSeen[hs.histHead] = hi.tracked;   // (HANDS)
    hs.histHead = (hs.histHead + 1) & 63;
    hs.histN = std::min(64, hs.histN + 1);
}

void Game::predictBall(int owner, int reader, float horizon, float dt, std::vector<BallPathPt>& out, const Vec3* chest) const {
    out.clear();
    Game g = *this;
    PlayerState& r = g.pl[reader];
    // (RETURNS: HOMING, 0.3.32: its return homes on the reader's chest where it will be, not where the copy moves them)
    g.homeFor = reader;
    g.homeChest = chest ? *chest : homingPoint(reader);
    // the reader out of the way: no hit, no block (BANK ASSIST, BOUNCES: a ball that may still be turned toward them at
    // a bounce is read with the reader where they are, so the turn is in the read, and passes through them; PR #26)
    const bool keepReader = g.pl[owner].ball.bankAimPending && tun.bankAssistNow() > 0;
    if (!keepReader) r.in.head.p = {0, -50, 0};
    for (HandState& hs : r.hands) hs.shieldUp = hs.knuckleUp = false;
    const Ball& b = g.pl[owner].ball;
    const int by = b.instigator;
    // (read during a step, before that step moves the ball: the ball is where the step before left it, and this
    // step's move comes first, at this step's time)
    out.push_back({g.now - dt, b.pos, b.vel, false, b});
    for (float t = 0; t < horizon; t += dt, g.now += dt) {
        g.events.clear();
        g.stepBall(owner, dt, keepReader ? reader : -1);
        // (a returning ball can only reach its owner)
        if ((b.state != BallState::Flying && b.state != BallState::Returning) || b.instigator != by ||
            (b.state == BallState::Returning && owner != reader))
            break;
        bool strike = false;
        for (const GameEvent& e : g.events) strike |= e.type == EventType::Strike && e.player == reader;
        out.push_back({g.now, b.pos, b.vel, strike, b});
    }
}

Pose Game::botBlockGrip(int p, int h, int plan, const BallPathPt& x) const {
    // the surface faces where the ball comes from; a good reader angles it to send the ball back at the opponent
    // (the reflection of the ball's direction d onto t needs a normal along t - d), never more than 60 deg off square
    const Vec3 d = normalize(x.vel);
    Vec3 n = -d;
    if (plan != BOT_CATCH && botSkillOf(p).readsFlight) {
        const Vec3 aim = normalize(normalize(chestPoint(botAim(p)) - x.pos) - d);
        n = dot(aim, -d) >= 0.5f ? aim : normalize(aim - d);
    }
    // turn `g` about n so that its local `upLocal` is as near `upWorld` as it goes
    auto roll = [&](Quat g, const Vec3& upLocal, const Vec3& upWorld) {
        Vec3 cur = g.rotate(upLocal), want = upWorld - n * dot(upWorld, n);
        cur = cur - n * dot(cur, n);
        if (length2(cur) > 1e-6f && length2(want) > 1e-6f) g = fromTo(normalize(cur), normalize(want)) * g;
        return g;
    };
    if (plan == BOT_SHIELD) {   // the plate (its normal = local +Y) facing n, its long side down
        const Quat plate = roll(fromTo({0, 1, 0}, n), {0, 0, 1}, {0, -1, 0});
        const Pose sl = shieldLocal(h);
        const Quat gq = plate * sl.q.conj();   // grip * shieldLocal = plate
        return {gq, x.pos - gq.rotate(sl.p)};
    }
    if (plan == BOT_KNUCKLE) {   // the front of the fist facing n, knuckles up
        const Quat gq = roll(fromTo({0, 0, -1}, n), {0, 1, 0}, {0, 1, 0});
        Vec3 ko = tun.knuckleOffsetNow();
        if (h == 0) ko.x = -ko.x;
        return {gq, x.pos - gq.rotate(ko)};
    }
    const Quat gq = botCatchQ(p, h, x.pos, x.ball.vel);   // a catch: as at rest low; raised, palm to the ball, up high
    return {gq, x.pos - gq.rotate(tun.catcherOffset)};
}

int Game::botTry(int p, int k, int owner, int plan, int h, const Pose& grip, const Vec3& body, int tuck, float turn) const {
    if (botTriesLeft <= 0) { botTriesOut = true; return -1; }   // (none left this step: not known yet)
    --botTriesLeft;
    Game g = *this;
    g.botFrozen = true;
    PlayerState& s = g.pl[p];
    PlayerState::BotRead& r = s.botRead[k];
    r.plan = plan; r.hand = h; r.grip = grip.p; r.gripQ = grip.q; r.body = body; r.tuck = tuck; r.turn = turn;
    const BallPath& path = pl[p].botRead[k].path;   // (the read stays here: copies don't carry it)
    const Vec3 stand = tun.start[p] + Vec3{0, 1.62f, 0};
    Ball& b = g.pl[owner].ball;
    const int by = b.instigator;
    bool touched = false, near = false;
    int result = 2;
    // (while the ball is still far off, nothing of the bot can touch it: it follows the flight already read, so only
    // the part near the bot is played out; the read is from this step, in the same steps)
    const bool skip = botSkillOf(p).readsFlight && !path.empty() && std::fabs(path[0].t - (now - lastDt)) < 1e-5f;
    // (the other ball coming at it meanwhile, its own coming home or an attack, played out too: a plan for one mustn't
    // step into the other. Until 0.3.31 it wasn't: with WALL GRIP, the STANDARD from then, its own ball comes home off
    // the far back wall and up off the floor in front of it at nearly full speed, and a block of an attack put it in
    // that ball's way. A plan the other ball gets is one that fails: it costs the point the same. (Counted as one that
    // only half works, as a strike does, it was taken over a strike: CHAMPION was hit by its own ball 70 times in 1200
    // in Advanced, not 5, and UNBEATABLE 64 times in all, not 3; measured 2026-12-13)
    const PlayerState::BotRead& ro = pl[p].botRead[1 - k];
    const BallState os = ro.owner >= 0 ? pl[ro.owner].ball.state : BallState::Dead;
    int other = ro.mode != 0 && ro.owner >= 0 && ro.owner != owner && (os == BallState::Flying || os == BallState::Returning) ? ro.owner : -1;
    int step = 0;
    for (float t = 0; t < 3.f; t += lastDt) {
        if (step++ > 0) g.now += lastDt;   // (the first: the rest of this step, as the bot's own goes on from here)
        g.events.clear();
        g.stepBot(p, lastDt);
        g.stepPlayer(p, lastDt);
        if (other >= 0) {
            g.stepBall(other, lastDt);
            for (const GameEvent& e : g.events)
                if (e.type == EventType::HitPlayer && e.player == p && e.ball == other) return 0;
            // (done with it once it stops, or is on its way off and 8 m away, as with this one below: a tryout costs less)
            const Ball& ob = g.pl[std::max(0, other)].ball;
            if (other >= 0 && ((ob.state != BallState::Flying && ob.state != BallState::Returning) ||
                               (dot(ob.vel, ob.pos - stand) > 0 && length(ob.pos - stand) > 8.f)))
                other = -1;
        }
        if (!near && skip && step < (int)path.size() && length(path[step].pos - stand) > 3.f) {
            b = path[step].ball;
            continue;
        }
        near = true;
        // (on its way off and 8 m away: should it come back, there is time to read it again)
        if (dot(b.vel, b.pos - stand) > 0 && length(b.pos - stand) > 8.f) break;
        g.stepBall(owner, lastDt);
        for (const GameEvent& e : g.events) {
            if (e.ball != owner) continue;   // (the other ball's hit, strikes and blocks: not this one's)
            if (e.type == EventType::HitPlayer && e.player == p) return 0;
            if (e.type == EventType::Strike && e.player == p) result = 1;
            touched |= (e.type == EventType::ShieldBlock || e.type == EventType::KnuckleBlock) && e.player == p;
        }
        // done: it stops, the opponent sends it back (a new ball to read), or it goes home to the opponent
        if (b.state != BallState::Flying && b.state != BallState::Returning) break;
        if ((touched || by == p) && rivals(b.instigator, p)) break;
        if (b.state == BallState::Returning && b.instigator != p) break;
    }
    return result;
}

bool Game::botReachable(int p, int h, const Pose& grip, float by) const {
    if (length(botWrist(h, grip) - botShoulder(p, h)) > tun.botArm - 0.02f) return false;
    const BotSkill& sk = botSkillOf(p);
    // (there a moment early, to settle: a hand still moving changes where the ball goes)
    return now + moveTime(length(grip.p - pl[p].botHand[h]), sk.handSpeed, tun.botHandAccel) + 0.10f <= by;
}

void Game::botWatch(int p, int k, const BotSkill& sk) {
    // (its own return, every level: it watches it all the way home, as anyone watches their own ball come back, the
    // owner 2026-12-19 ("I would like rookie and amateur to have lower numbers"): its real flight read (off the floor
    // too, since WALL GRIP), and half its misread. Hands, reach and reaction stay its level's)
    if (k == 1 && pl[p].ball.state == BallState::Returning && pl[p].ball.instigator == p && !pl[p].ball.homing &&
        (!sk.readsFlight || sk.readError > 0.f)) {
        BotSkill own = sk;
        own.readsFlight = true;
        own.readError *= OWN_READ_K;
        if (own.readError != sk.readError || own.readsFlight != sk.readsFlight) { botWatchAs(p, k, own); return; }
    }
    botWatchAs(p, k, sk);
}

void Game::botWatchAs(int p, int k, const BotSkill& sk) {
    PlayerState& s = pl[p];
    PlayerState::BotRead& r = s.botRead[k];
    const int owner = k == 0 ? botThreat(p) : p;
    const Ball& B = pl[owner].ball;
    int mode = 0;
    if (B.state == BallState::Flying && rivals(B.instigator, p) && !B.scored) mode = 1;   // coming at it
    else if ((B.state == BallState::Flying || (B.state == BallState::Returning && owner == p)) && B.instigator == p &&
             !B.homing && !B.scored && dot(B.vel, s.in.head.p - B.pos) > 0)
        mode = 2;   // one it threw or deflected, coming back at it (off a wall, or returned)
    if (mode != r.mode || owner != r.owner) { r = PlayerState::BotRead{}; r.mode = mode; r.owner = owner; }   // (a new ball, or one that changed hands)
    if (!mode) return;
    if (r.noticeT < 0) {
        r.noticeT = now;
        // it stops where it is (a body still moving comes to rest a little further on) and watches
        r.body = s.botBody + s.botBodyVel * (length(s.botBodyVel) / (2.f * sk.bodyAccel));
        for (int h = 0; h < 2; ++h) { r.rel[h] = s.botHand[h] - s.in.head.p; r.relQ[h] = s.botPhysQ[h]; }
        r.act = rnd() < sk.defend;
        // (its own ball coming back, or sent back at it: its own to catch, whoever touched it last, 0.3.19's rule)
        // (its own ball, every level, every time: it goes for the catch, the owner 2026-12-19: "everyone catches their own
        // ball if they can, it should be natural not random". Whether it makes it is its reach, hand speed, reaction and
        // read; no roll of its level's catchChance any more. Four players: as they were, their own ball only)
        r.catchIt = mode == 2 || (k == 1 && twoPlayerRoom());
        if (mode == 2 || (k == 1 && twoPlayerRoom())) (void)rnd();   // (the old roll's draw kept: every later choice of the bot's as it was)
        const Vec3 e{rnd() - 0.5f, rnd() - 0.5f, rnd() - 0.5f};
        r.err = normalize(e) * (sk.readError * rnd());
    }
    if (now - r.noticeT < sk.reaction) return;   // not seen yet
    bool fresh = r.path.empty();
    if (!fresh && sk.readsFlight) {   // still the flight it read? (where the read says the last step left the ball)
        const float tb = now - lastDt;
        size_t i = 0;
        while (i + 1 < r.path.size() && r.path[i].t < tb) ++i;
        Vec3 at = r.path[i].pos;
        if (i > 0 && r.path[i].t > r.path[i - 1].t)
            at = lerp(r.path[i - 1].pos, at, clampf((tb - r.path[i - 1].t) / (r.path[i].t - r.path[i - 1].t), 0.f, 1.f));
        // (and read on before it runs out: a slow ball can be in the air longer than one read reaches; BANK ASSIST: read
        // again when a bounce planned a turn the read didn't have, or didn't plan the one it had)
        const bool turnChanged = tun.bankAssistNow() > 0 && r.path[i].ball.bankAimPending != B.bankAimPending;
        fresh = turnChanged || r.path.back().t < now + (r.full ? 1.f : 0.f) || length(at - r.err - B.pos) > 0.08f;
    } else if (!fresh) {
        fresh = now - r.readT > 0.12f;   // a straight-line read, taken again as the ball comes
    }
    // (a shield up or down since it planned (it caught its ball, or blocked with it): its plan was tried out without
    // that, so a new one)
    const int hands = (s.hands[0].shieldUp ? 1 : 0) | (s.hands[1].shieldUp ? 2 : 0);
    if (!fresh && r.hands >= 0 && hands != r.hands && !r.path.empty()) {
        const PlayerState::BotRead was = r;
        r.hands = hands;
        r.tried.clear();
        botPlan(p, k, sk);
        if (sk.hunts && r.plan == BOT_NONE && was.plan != BOT_NONE) {   // (nothing new in time: the plan it had goes on; it
            r.plan = was.plan; r.hand = was.hand; r.grip = was.grip;     //  caught its ball as a throw came, 2026-10-30)
            r.gripQ = was.gripQ; r.body = was.body; r.tuck = was.tuck;
        }
        return;
    }
    r.hands = hands;
    // (its own ball coming at it while an attack is in the air too: the attack has its body and maybe a hand, so its plan
    // for its own ball may come to nothing, or its body is no longer where that plan starts. Once the attack is over, a
    // bot that tries its answers out (the best) tries that plan from where it is now, and if the ball would hit it, plans
    // again from there. Until 0.3.31 none did, and the ball hit them: rarely, until WALL GRIP became the STANDARD; a
    // ball coming home off the far back wall then kicks up off the floor in front of it at nearly full speed, and
    // UNBEATABLE was hit by its own ball 157 times in 1200 throws, not once)
    if (k == 1 && s.botRead[0].mode) {
        r.otherBusy = true;
    } else if (!fresh && k == 1 && r.otherBusy && sk.planShots && !sk.guardsStrikes) {
        // (ALL-STAR, which doesn't try its answers out: it plans again from where it is. Until 0.3.31 it didn't, and was
        // hit by its own ball 157 times in 1200 throws under the STANDARD from then, 17 under 0.3.30's)
        r.otherBusy = false;
        r.again = true;
        r.tried.clear();
        r.body = s.botBody + s.botBodyVel * (length(s.botBodyVel) / (2.f * sk.bodyAccel));
    } else if (!fresh && k == 1 && r.otherBusy && sk.guardsStrikes) {
        const int v = r.plan == BOT_NONE ? (r.hitT >= now ? 0 : 2)
                                         : botTry(p, k, p, r.plan, r.hand, {r.gripQ, r.grip}, r.body, r.tuck, r.turn);
        if (v >= 0) r.otherBusy = false;   // (no tryout left this step: the next)
        if (v == 0) {
            r.again = true;
            r.tried.clear();
            r.body = s.botBody + s.botBodyVel * (length(s.botBodyVel) / (2.f * sk.bodyAccel));
        }
    }
    if (!fresh && !r.again) return;
    if (!fresh) {   // the rest of a plan, the read unchanged
        r.again = false;
        botPlan(p, k, sk);
        return;
    }
    if (sk.readsFlight) {
        // (RETURNS: HOMING: its own return homes on its chest as it will stand, where it settles to watch)
        const Vec3 chest = homingPoint(p) + (r.body - s.botBody);   // (its head: the homing point, 2026-12-17)
        predictBall(owner, p, 2.5f, lastDt, r.path, &chest);
        r.full = r.path.back().t >= now + 2.5f - 2.f * lastDt;
    } else {
        r.path.clear();
        for (int i = 0; i <= 600; ++i) r.path.push_back({now + i / 240.f, B.pos + B.vel * (i / 240.f), B.vel, false, B});
    }
    for (BallPathPt& x : r.path) x.pos += r.err;
    r.tried.clear();
    r.readT = now;
    // (RETURNS: HOMING, 0.3.32: its own return homes on its chest as it is, a breath or a lean off the read, so the
    // read is taken again as it comes in; its hand is already there, so a catch planned stays planned if the new read
    // finds no catch in time, as a person's hand already up for a ball stays up. It meets the ball within its catch's
    // reach all the same)
    const bool keepCatch = k == 1 && owner == p && tun.returnsSeekNow() && B.state == BallState::Returning &&   // (aimed: a fresh read may dodge)
                           r.plan == BOT_CATCH && r.hand >= 0;
    const int wasHand = r.hand, wasTuck = r.tuck;
    const Vec3 wasGrip = r.grip, wasBody = r.body;
    const Quat wasGripQ = r.gripQ;
    const float wasTurn = r.turn;
    botPlan(p, k, sk);
    if (keepCatch && r.plan != BOT_CATCH) {
        r.plan = BOT_CATCH; r.hand = wasHand; r.grip = wasGrip; r.gripQ = wasGripQ;
        r.body = wasBody; r.tuck = wasTuck; r.turn = wasTurn;
    }
}

// RETURNS: HOMING (0.3.32): its own return homes on its chest as it is, so in its last moments it comes wherever the
// bot's body has gone (stepped out of an attack's way, leaning into a block): a bot that means to catch it keeps its
// hand on the ball's way in, as a person's hand follows a ball coming at their chest, at its level's hand speed. Where
// the ball will come within half a metre of its chest, played out as the game turns it (homingTurnRate, its speed
// kept); the catching hand the one it planned, or the other if an attack's block has that one. A homing return always
// meets it square in front of its chest, an attack's way in: its hand waits where it would be (at rest, or in its guard)
// until it is time to go (held out there the whole way it knocked attacks into its own floor, and out of its guard it let
// them through: 3 times the strikes on CHAMPION). A dodge can't clear a ball that follows it, so this is its answer.
// Also in its tryouts' copies, so a plan for an attack is tried with its catch as it will be. STRAIGHT, as ever
void Game::botHomingCatch(int p, const BotSkill& sk) {
    PlayerState& s = pl[p];
    PlayerState::BotRead& r = s.botRead[1];
    const Ball& B = s.ball;
    r.homingWait = false;
    if (!tun.returnsHomingNow() || r.mode != 2 || r.owner != p || !r.catchIt || now - r.noticeT < sk.reaction) return;
    if (B.state != BallState::Returning || B.instigator != p || B.homing || B.fouled || B.scored) return;
    const Vec3 chest = homingTarget(p);   // (where stepBall homes it: the head since 2026-12-17; the 0.3.32 review)
    const float meet = 0.5f;   // (beyond its body's reach: the torso and the ball, with a little to spare)
    Vec3 x = B.pos, v = B.vel;
    const float sp = length(v);
    if (sp < 1e-3f || length(x - chest) <= meet) return;
    // (played out, 1/240 s at a time, as stepBall turns it; a second at most)
    const float h = 1.f / 240.f;
    float tm = -1.f;
    for (int i = 0; i < 240; ++i) {
        const Vec3 to = chest - x;
        const float d = length(to);
        if (d <= meet) { tm = i * h; break; }
        if (tun.returnsSeekNow()) {   // (the seeking, kept off: it turns; aimed (2026-12-19): straight on, as it flies)
            const Vec3 u = v / sp, w = to / d;
            const float ang = std::acos(clampf(dot(u, w), -1.f, 1.f)), turn = std::min(ang, deg2rad(tun.homingTurnRate) * h);
            const Vec3 axis = cross(u, w);
            if (turn > 1e-6f && length2(axis) > 1e-12f) v = normalize(Quat::axisAngle(normalize(axis), turn).rotate(u)) * sp;
        }
        x += v * h;
    }
    // (aimed, it flies straight: a line that never comes within reach is botPlan's to answer, a dodge or a block; only a
    // seeking ball, which follows it, is always caught here. The 0.3.32 review, 2026-12-19: it stood still, hand down)
    if (tm < 0 && !tun.returnsSeekNow()) return;
    // the hand: the one planned; else (an attack's block took it, or no catch was found in time) a free one
    const PlayerState::BotRead& o = s.botRead[0];
    auto blocking = [&](int hh) { return (o.plan == BOT_SHIELD || o.plan == BOT_KNUCKLE) && o.hand == hh; };
    auto gripAt = [&](int hh) {
        const Quat gq = botCatchQ(p, hh, x, v);   // (a catch: as at rest low; raised, palm to the ball, at its head)
        Pose g{gq, x - gq.rotate(tun.catcherOffset)};
        const Vec3 d = botWrist(hh, g) - botShoulder(p, hh);
        const float l = length(d), over = l - (tun.botArm - 0.03f);
        if (over > 0.f) g.p -= d * (over / l);   // (as near as its arm reaches)
        return g;
    };
    int hand = r.plan == BOT_CATCH && r.hand >= 0 && !blocking(r.hand) ? r.hand : -1;
    if (hand < 0) {
        float best = 1e9f;
        for (int hh = 0; hh < 2; ++hh) {
            if (blocking(hh)) continue;
            const float d = tm >= 0 ? length(gripAt(hh).p - s.botHand[hh]) : (float)hh;
            if (d < best) { best = d; hand = hh; }
        }
    }
    if (hand < 0) return;
    const Pose g = gripAt(hand);
    if (r.plan != BOT_CATCH) { r.body = s.botBody; r.turn = 0; r.tuck = -1; }
    r.plan = BOT_CATCH; r.hand = hand; r.grip = g.p; r.gripQ = g.q;
    // (time to go: its hand there a moment early, to settle, as botReachable has it; until then where it would be, in
    // its guard if an attack comes)
    const float go = moveTime(length(g.p - s.botHand[hand]), sk.handSpeed, tun.botHandAccel) + 0.12f;
    r.homingWait = tm < 0 || tm > go;
}

int Game::botThreat(int p) const {
    if (np == 2) return 1 - p;
    // the attack that reaches it soonest (and nearest): a ball a rival last touched, flying its way. It keeps the one it
    // watches unless another is clearly sooner (a read changing every step would never get anywhere)
    const Vec3 head = pl[p].in.head.p;
    const int cur = pl[p].botRead[0].owner;
    int best = cur >= 0 && cur != p ? cur : -1;
    float bu = 1e9f, cu = 1e9f;
    for (int o = 0; o < np; ++o) {
        if (o == p) continue;
        const Ball& B = pl[o].ball;
        if (B.state != BallState::Flying || B.scored || !rivals(B.instigator, p)) continue;
        const Vec3 d = head - B.pos;
        const float v2 = length2(B.vel);
        if (v2 < 1e-4f || dot(B.vel, d) <= 0) continue;
        const float tca = dot(d, B.vel) / v2, miss = length(B.pos + B.vel * tca - head);
        const float u = tca + 0.25f * miss;
        if (o == cur) cu = u;
        if (u < bu) { bu = u; best = o; }
    }
    if (cur >= 0 && cur != p && cu < 1e8f && cu < bu + 0.15f) return cur;
    return best >= 0 ? best : (p + 1) % np;
}
int Game::botPickTarget(int p) {
    int r[kMaxPlayers], n = 0;
    for (int q = 0; q < np; ++q) if (rivals(p, q)) r[n++] = q;
    return n ? r[std::min(n - 1, (int)(rnd() * n))] : -1;
}

void Game::botPlan(int p, int k, const BotSkill& sk) {
    PlayerState& s = pl[p];
    PlayerState::BotRead& r = s.botRead[k];
    const Ball& B = pl[k == 0 ? (s.botRead[0].owner >= 0 ? s.botRead[0].owner : botThreat(p)) : p].ball;
    const float br = tun.projectileRadius * B.scale;
    // (it plans from where it stands still: r.body, chosen when it noticed the ball; its hands hold where they come
    // to rest now)
    const Vec3 still = r.body;
    for (int h = 0; h < 2; ++h) {
        const Vec3 v = s.botHand[h] + s.botHandVel[h] * (length(s.botHandVel[h]) / (2.f * tun.botHandAccel)) - s.in.head.p;
        r.rel[h] = v;
        r.relQ[h] = s.botPhysQ[h];
        if (r.mode == 1) {   // a ball coming at it: from its stance into the ready one (hands up in a guard catch balls by
            const BotStance& k = kStances[STANCE_KITTEN];   // themselves, and send some into its own foul zone)
            r.rel[h] = botFacing(p).rotate(k.pos[h]);
            r.relQ[h] = botFacing(p) * Quat::axisAngle({1, 0, 0}, deg2rad(k.rot[h].x));
        }
    }
    // (and its head steady: it stops bobbing while it watches)
    const Vec3 head = (match == MatchState::Meet ? Vec3{p == 0 ? -tun.meetSpot : tun.meetSpot, 1.62f, 0} : tun.start[p] + Vec3{0, 1.62f, 0}) + still;
    r.plan = BOT_NONE; r.hand = -1; r.hitT = -1; r.tuck = -1; r.turn = 0;
    float strikeT = -1;
    // the stretches of the read still to come that pass anywhere near where its body can be (within its reach of
    // steps, leans and ducks): only those can touch it. (The whole stretch between two points read: a fast ball moves
    // 15 cm or more between two.)
    std::vector<int> near;
    const Vec3 mid = tun.start[p] + Vec3{0, 1.2f, 0};
    const float reach = length(tun.botBodyRange) + 0.5f * tun.torsoBottomNow() + tun.torsoRadiusNow() + br + 0.1f;
    for (size_t i = 1; i < r.path.size(); ++i) {
        if (r.path[i].t < now) continue;
        if (segSegDist(r.path[i - 1].pos, r.path[i].pos, mid, mid) < reach) near.push_back((int)i);
        if (strikeT < 0 && r.path[i].strike) strikeT = r.path[i].t;
    }
    for (int i : near)
        if (bodyTouchesPath(head, r.path[i - 1].pos, r.path[i].pos, br + 0.06f)) { r.hitT = r.path[i].t; break; }
    // (an attack's dodge, at the levels that plan their throws: clear of its own ball too, where that comes back at it
    // while the dodge holds. Until 0.3.31 it wasn't: with WALL GRIP, the STANDARD from then, its own ball comes home
    // off the far back wall at nearly full speed, and ALL-STAR, dodging a throw as its own ball came, was hit by it 32
    // times in 1200 throws in Advanced, 19 under 0.3.30's STANDARD; measured 2026-12-13)
    const PlayerState::BotRead& ro = s.botRead[1];
    std::vector<int> nearOwn;
    const float bro = tun.projectileRadius * pl[p].ball.scale;
    if (k == 0 && sk.planShots && ro.mode == 2 && ro.owner == p) {
        const float until = (r.hitT >= 0 ? r.hitT : now + 1.f) + 0.4f;
        for (size_t i = 1; i < ro.path.size() && ro.path[i - 1].t <= until; ++i)
            if (ro.path[i].t >= now && segSegDist(ro.path[i - 1].pos, ro.path[i].pos, mid, mid) < reach + bro - br)
                nearOwn.push_back((int)i);
    }
    if (!r.act && !r.catchIt) return;
    const int owner = k == 0 ? (s.botRead[0].owner >= 0 ? s.botRead[0].owner : botThreat(p)) : p;
    const bool tries = sk.guardsStrikes;   // (the best try their answer out first)
    botTriesOut = false;
    struct Again {   // a plan that ran out of tryouts, with nothing found yet, goes on next step
        PlayerState::BotRead& r; const bool& out;
        ~Again() { if (out && r.plan == BOT_NONE) r.again = true; }
    } again_{r, botTriesOut};
    // a tryout, or how it went the last time (a plan carried on over steps goes on from where it was)
    auto tryOut = [&](uint32_t key, int plan, int h, const Pose& g, const Vec3& body, int tuck, float turn = 0.f) {
        for (const auto& c : r.tried) if (c.first == key) return (int)c.second;
        const int v = botTry(p, k, owner, plan, h, g, body, tuck, turn);
        if (v >= 0) r.tried.push_back({key, (int8_t)v});
        return v;
    };
    const Pose none{};
    // how far the ball's path stays from a body standing at offset o: below zero, it touches (a dodge's measure, and a
    // block's lean's)
    const Vec3 stand = tun.start[p] + Vec3{0, 1.62f, 0};
    auto gap = [&](const Vec3& o) {
        const Vec3 hd = stand + o, a = hd - Vec3{0, tun.torsoTop, 0};
        Vec3 b2 = hd - Vec3{0, tun.torsoBottomNow(), 0};
        if (b2.y < 0.3f) b2.y = 0.3f;
        float g = 9.f;
        for (int i : near) {
            const Vec3 &x0 = r.path[i - 1].pos, &x1 = r.path[i].pos;
            g = std::min(g, std::min(segSegDist(x0, x1, hd, hd) - tun.headRadius, segSegDist(x0, x1, a, b2) - tun.torsoRadiusNow()) - br);
        }
        for (int i : nearOwn) {
            const Vec3 &x0 = ro.path[i - 1].pos, &x1 = ro.path[i].pos;
            g = std::min(g, std::min(segSegDist(x0, x1, hd, hd) - tun.headRadius, segSegDist(x0, x1, a, b2) - tun.torsoRadiusNow()) - bro);
        }
        return g;
    };
    // PIVOT AND REACH (0.3.27; the owner, 2026-11-27: the bots' blocks were "unnatural stances ... sometimes they reach
    // their arms out and sometimes moves the whole body and torso ... they need to pivot and reach"). A block was the
    // arm alone, the body held where it stood, square to the court. Now its chest turns toward where it blocks (up to
    // 30 degrees; drawn, as its glance is: its rules' reach as it was), it sinks into a low ball, and its body leans
    // toward the ball so the arm reaches about three quarters of its length: the lean and the sink only as far as it
    // gets there in time and the body stays as clear of the ball's way as it stood (tried out as it will be done)
    struct Posture { Vec3 body; float turn; };
    auto posture = [&](int h, const Pose& g, float t) {
        Posture best{still, 0.f};
        const Vec3 w = botWrist(h, g), o = tun.botShoulder;
        const float target = 0.72f * tun.botArm;
        auto shoulderAt = [&](const Vec3& body, float turn) {   // (its rules' shoulder: the turn is drawn, not counted)
            (void)turn;
            const Quat f = botFacingAt(p, 0.f);
            return stand + body + f.rotate({h == 1 ? o.x : -o.x, 0, o.z}) + Vec3{0, o.y, 0};
        };
        // the turn: its chest toward where it blocks, most of the way, 30 degrees at most
        const Quat fq = botFacingAt(p, 0.f);
        {
            const Vec3 loc = fq.conj().rotate(w - (stand + still));
            if (loc.x * loc.x + loc.z * loc.z > 1e-4f) best.turn = clampf(0.8f * std::atan2(-loc.x, -loc.z), -0.52f, 0.52f);
        }
        // a low ball: it sinks into it (bent knees), its shoulder brought down toward a hand below its hip, 25 cm at most
        Vec3 sink{0, 0, 0};
        {
            const float below = shoulderAt(still, best.turn).y - w.y - 0.35f;
            if (below > 0) sink.y = -std::min(0.25f, 0.6f * below);
        }
        const Vec3 d = w - shoulderAt(still + sink, best.turn);
        const float l = length(d);
        // the lean: along the way to the wrist, by what the arm can't comfortably reach (with the sink), at most 25 cm,
        // never up, a little forward at most; then less, until it's there in time and no nearer the ball's way than it stood
        Vec3 lean = l > target ? d * ((l - target) / l) : Vec3{0, 0, 0};
        lean.y = std::min(0.f, lean.y);
        lean += sink;
        if (length2(lean) < 1e-6f) return best;
        const Vec3 fwd = fq.rotate({0, 0, -1});
        const float ahead = dot(lean, fwd);
        if (ahead > 0.10f) lean = lean - fwd * (ahead - 0.10f);
        if (length(lean) > 0.25f) lean = lean * (0.25f / length(lean));
        const BotSkill& skl = botSkillOf(p);
        const float clear0 = std::min(gap(still), 0.10f);
        for (float k = 1.f; k > 0.05f; k -= 0.25f) {
            const Vec3 body = still + lean * k;
            if (now + moveTime(length(body - s.botBody), skl.bodySpeed, skl.bodyAccel) + 0.05f > t) continue;
            if (gap(body) < clear0) continue;
            best.body = body;
            break;
        }
        return best;
    };
    // the hand holding its ball, its shield up: unless it blocks with it, the best pull it in to their side as a ball
    // comes (a shield where it happens to be can catch the ball, and send it back into them)
    const int sh = tries && r.mode == 1 && s.ball.state == BallState::Held && s.hands[s.ball.heldHand].shieldUp ? s.ball.heldHand : -1;
    // the ball misses its body: would it still get it, off a hand where it is (or tucked in)?
    int passive = 2;
    if (tries && r.mode == 1 && r.hitT < 0) {
        if (sh >= 0) passive = tryOut(0xFFFFFFFEu, BOT_NONE, -1, none, still, sh);
        if (passive == 2 && sh >= 0) r.tuck = sh;
        else passive = std::max(passive, tryOut(0xFFFFFFFFu, BOT_NONE, -1, none, still, -1));
        if (passive == 0)   // (its answer must come before the ball reaches it)
            for (const BallPathPt& x : r.path)
                if (x.t >= now && dot(x.pos - head, botFacing(p).rotate({0, 0, -1})) < 0.6f) { r.hitT = x.t; break; }
    }
    const PlayerState::BotRead& other = s.botRead[1 - k];
    // (its defence may take the hand a catch of its own ball has: that catch plans again, the owner 2026-11-17)
    const int busy = other.plan == BOT_SHIELD || other.plan == BOT_KNUCKLE ||
                     (other.plan == BOT_CATCH && (k != 0 || !twoPlayerRoom())) ? other.hand : -1;   // (four players: as they were)
    bool fixedStill[2] = {false, false};   // (each hand's pick: its tryout worked only as it stands)
    // (RETURNS: HOMING, 0.3.32: its own return homes on its chest, so it comes in square at the body, and the last of
    // its way before it touches is just beyond the arm's reach: a catch there takes the ball off the hand's side, the
    // catcher as near the ball's way as the arm reaches, within half its catch's reach of it, as a person's hand meets
    // a ball coming at their chest. STRAIGHT, and every other plan: on the ball's way, as ever)
    const bool homes = tun.returnsHomingNow() && k == 1 && owner == p;
    auto gripFor = [&](int h, int plan, const BallPathPt& x) {
        Pose g = botBlockGrip(p, h, plan, x);
        if (plan != BOT_CATCH || !homes || x.ball.state != BallState::Returning) return g;
        const Vec3 d = botWrist(h, g) - botShoulder(p, h);
        const float l = length(d), over = l - (tun.botArm - 0.03f);
        if (over > 0.f && over < 0.5f * catchReach(p)) g.p -= d * (over / l);
        return g;
    };
    // the point of the path where hand h meets the ball best (in reach, in time, before `until`): nearest its shoulder
    // (tried out: it must take the ball and not send it back into it, nor into its own foul zone unless `need` allows)
    auto pick = [&](int h, int plan, float until, float& dist, int need) {
        dist = 1e9f;
        if (h < 0 || h == busy) return -1;
        std::vector<std::pair<float, int>> ok;
        for (size_t i = 0; i < r.path.size(); ++i) {
            const BallPathPt& x = r.path[i];
            if (x.t <= now || x.t > until) continue;
            const Pose g = gripFor(h, plan, x);
            if (botReachable(p, h, g, x.t)) ok.push_back({length(botWrist(h, g) - botShoulder(p, h)), (int)i});
        }
        std::sort(ok.begin(), ok.end());
        for (size_t j = 0; j < ok.size() && j < 6; ++j) {
            if (plan != BOT_CATCH && tries) {   // (as it will block: turned and leaning into it; else as it stands)
                const Pose g = botBlockGrip(p, h, plan, r.path[ok[j].second]);
                const Posture pz = posture(h, g, r.path[ok[j].second].t);
                const uint32_t key = uint32_t(plan) << 24 | uint32_t(h) << 20 | uint32_t(ok[j].second);
                fixedStill[h] = false;
                if (tryOut(key | 0x20000000u, plan, h, g, pz.body, -1, pz.turn) < need) {
                    // (the turn is drawn, not counted: without a lean it was this same block; else as it stands)
                    if (length2(pz.body - still) < 1e-8f) continue;
                    if (tryOut(key, plan, h, g, still, -1, pz.turn) < need) continue;
                    fixedStill[h] = true;
                }
            }
            dist = ok[j].first;
            return ok[j].second;
        }
        return -1;
    };
    auto take = [&](int h, int plan, int i) {
        const Pose g = gripFor(h, plan, r.path[i]);
        r.plan = plan; r.hand = h; r.grip = g.p; r.gripQ = g.q;
        // (PIVOT AND REACH: turned and leaning into it, as its tryout had it; a block that only works as it stands held
        // still for it, still turned; a catch as it was)
        if (plan != BOT_CATCH) {
            const Posture pz = posture(h, g, r.path[i].t);
            r.body = fixedStill[h] ? still : pz.body; r.turn = pz.turn;
        } else {
            r.body = still; r.turn = 0;
        }
        PlayerState::BotRead& o = s.botRead[1 - k];
        if (k == 0 && twoPlayerRoom() && o.plan == BOT_CATCH && o.hand == h) { o.plan = BOT_NONE; o.hand = -1; o.again = true; }   // (its own: again)
    };
    auto either = [&](int plan, float until, int need) {   // the better of the two hands
        float d0, d1;
        const int i0 = pick(0, plan, until, d0, need), i1 = pick(1, plan, until, d1, need);
        if (i0 < 0 && i1 < 0) return false;
        if (i1 >= 0 && (i0 < 0 || d1 < d0)) take(1, plan, i1); else take(0, plan, i0);
        return true;
    };
    // out of the ball's way: the smallest step, lean or duck that clears it, made in time
    // (tried out: its hands come along, and a shield up must not catch the ball on the way)
    auto dodge = [&](int need) {
        const Vec3 right = botFacingAt(p, 0.f).rotate({1, 0, 0});
        struct Spot { float cost; Vec3 o; uint32_t key; };
        std::vector<Spot> ok;
        const Vec3 fwd = botFacingAt(p, 0.f).rotate({0, 0, -1});
        const float steps[3] = {0.f, 0.3f, -0.15f};   // (a step forward or back, for a ball coming in on a slant)
        float bestGap = -9.f;
        Vec3 bestO = still;
        for (int iff = 0; iff < 3; ++iff)
        for (int iy = 0; iy < 4; ++iy)
            for (int ix = -10; ix <= 10; ++ix) {
                const Vec3 o = right * (tun.botBodyRange.x * 0.1f * ix) + Vec3{0, -tun.botBodyRange.y * iy / 3.f, 0} + fwd * steps[iff];
                const float move = length(o - still);
                if (now + moveTime(move, sk.bodySpeed, sk.bodyAccel) + 0.02f > r.hitT) continue;
                const float g = gap(o);
                if (g > bestGap) { bestGap = g; bestO = o; }
                if (g > 0.06f) ok.push_back({move - 0.3f * o.y, o, 0x40000000u | uint32_t(iff * 4 + iy) << 8 | uint32_t(ix + 10)});   // (ducking costs a little more)
            }
        // (stable: spots of equal cost, a step left and one right, in one order on every platform, and in the Unity port)
        std::stable_sort(ok.begin(), ok.end(), [](const Spot& a, const Spot& b) { return a.cost < b.cost; });
        // each as it stands, or with the arm holding its ball (shield up) pulled in, if that hand gets there in time
        int tried = 0;
        for (size_t j = 0; j < ok.size() && tried < 16; ++j)
            for (int v = 0; v < (sh >= 0 ? 2 : 1) && tried < 16; ++v) {
                const int tuck = v ? -1 : sh;   // (tucked in first)
                Pose g = none;
                if (tuck >= 0) {
                    g = botTuck(p, tuck, {});   // (from its head)
                    if (now + moveTime(length(stand + ok[j].o + g.p - s.botHand[tuck]), sk.handSpeed, tun.botHandAccel) + 0.05f > r.hitT)
                        continue;
                }
                ++tried;
                if (tries && tryOut(ok[j].key | uint32_t(v) << 16, BOT_DODGE, -1, none, ok[j].o, tuck) < need) continue;
                r.plan = BOT_DODGE; r.body = ok[j].o; r.tuck = tuck;
                return true;
            }
        if (need == 1 && ok.empty() && bestGap > -8.f) {   // nowhere clear in time: as far from it as it can get
            r.plan = BOT_DODGE; r.body = bestO; r.tuck = sh;
            return true;
        }
        return false;
    };
    float d;
    if (r.mode == 2) {   // a ball of its own coming back: catch it (only its own ball), or step out of its way
        if (k == 1 && r.catchIt && either(BOT_CATCH, r.hitT >= 0 ? r.hitT - 0.02f : 1e9f, 2)) return;
        // (a ball coming at it decides where its body goes: only then may it step out of its own ball's way. The top three
        // levels, those that plan their throws, step out of its way when they meant to catch it and no hand gets there in
        // time, as they'd have done had they meant to do something about it. Until 0.3.31 they didn't: with WALL GRIP,
        // the STANDARD from then, a ball home off the far back wall comes up off the floor in front of them at nearly
        // full speed, too fast to catch more often, and CHAMPION was hit by its own ball 60 times in 1200 throws, not 1)
        const bool meant = r.act || (r.catchIt && sk.planShots);
        if (meant && r.hitT >= 0 && (k == 0 || !s.botRead[0].mode) && !dodge(2)) dodge(1);
        return;
    }
    // its own ball sent back at it (punched or blocked: the opponent touched it last): it catches it, as its level
    // catches (the owner, 2026-11-17: not dodge it; and slap it straight back, as its catch does); a block or a
    // dodge only when no hand gets there in time
    if (k == 1 && r.catchIt && either(BOT_CATCH, r.hitT >= 0 ? r.hitT - 0.02f : 1e9f, 2)) return;
    if (!r.act) return;
    const float until = r.hitT >= 0 ? r.hitT - 0.02f : sk.guardsStrikes && strikeT >= 0 ? strikeT - 0.02f : -1.f;
    if (until < 0) return;   // it misses (and the strike zone, or it doesn't mind)
    // the shield (on the hand holding a charged ball), then a knuckle guard, then a dodge; a block that fouls only when
    // nothing else will do
    const bool shield = s.ball.state == BallState::Held && shieldCharged(s.ball) && tun.shields;
    for (int need = 2; need >= 1; --need) {
        if (shield) {
            const int i = pick(s.ball.heldHand, BOT_SHIELD, until, d, need);
            if (i >= 0) { take(s.ball.heldHand, BOT_SHIELD, i); return; }
        }
        if (tun.knuckleGuards() && either(BOT_KNUCKLE, until, need)) return;
        if (r.hitT >= 0 && dodge(need)) return;
    }
}

// the shapes of its throws (testers 2026-10-30: accurate curves, off the walls, every kind of geometry)
enum : int { HUNT_STRAIGHT, HUNT_CURVE, HUNT_BANK, HUNT_CURVED_BANK, HUNT_FLOOR, HUNT_CEILING, HUNT_SHAPES };
static const float kSideWall = 2.5f;   // the classic arena's side walls (training.h's kSideZ)
static const float kClassicCeiling = 4.f;   // ... and its ceiling (arena.col; the owner, 2026-12-01: "ceiling lobs")

float Game::botHoldTime(const BotSkill& sk) {
    return lerpf(sk.holdMin, sk.holdMax, rnd()) * (np == 4 ? 0.5f : 1.f) * (octagon() && tun.fireBalls >= 4 ? 0.35f : 1.f) *
           (brawler() ? 0.65f : 1.f);   // (BOT STYLES: BASIC's brawler keeps up the pace)
}

void Game::botChooseIntent(int p, const BotSkill& sk) {
    PlayerState& s = pl[p];
    s.botIntent = 0;
    s.botStyle = HUNT_STRAIGHT;
    if (!sk.hunts) return;
    const bool hot = strikesHeld(p) >= 3;   // (a big, fast ball: go for the player)
    s.botIntent = hot ? (rnd() < 0.9f ? 1 : 0) : (rnd() < (duelist() ? 0.35f : 0.15f) ? 1 : 0);   // (the duellist: at you more)
    // and its shape: strikes every way; at the player more straight than off the walls. At a person (SPEKKIOCT,
    // 2026-12-01: curves and the walls as often as people throw them; the owner: "way less frequency on the straight
    // shots", then "i want more, ceiling lobs or floor bounces too"): a tenth straight, the floor and a lob off the
    // ceiling as often as a curved bank; at a bot as before (no lobs)
    static const float kStrike[HUNT_SHAPES] = {0.30f, 0.25f, 0.20f, 0.15f, 0.10f, 0.f}, kAt[HUNT_SHAPES] = {0.55f, 0.12f, 0.20f, 0.08f, 0.05f, 0.f};
    static const float kStrikeP[HUNT_SHAPES] = {0.10f, 0.25f, 0.20f, 0.15f, 0.15f, 0.15f}, kAtP[HUNT_SHAPES] = {0.10f, 0.20f, 0.25f, 0.15f, 0.15f, 0.15f};
    const bool person = !pl[botAim(p)].isBot;
    const float* w = s.botIntent ? (person ? kAtP : kAt) : (person ? kStrikeP : kStrike);
    const int last = person ? HUNT_SHAPES - 1 : HUNT_FLOOR;   // (at a bot: the five shapes, as before)
    float r = rnd();
    int k = 0;
    while (k < last && r >= w[k]) r -= w[k++];
    s.botStyle = k;
}

// where it aims a throw of that shape, and its spin; j (0..7) is which of the shape's ways it tries: bit 0 which way
// it bends (or how high), bit 1 which wall (near or far) or which side of the player, bit 2 how much it bends
Vec3 Game::botHuntAim(int p, int style, int j, Vec3& spin, float aimError) {
    PlayerState& s = pl[p];
    const int opp = botAim(p);
    const Vec3 across = np == 2 ? Vec3{0, 0, 1} : normalize(cross(kUp, facing(opp)));
    spin = {};
    Vec3 at;
    float side;   // the side it goes for: the ring's side for a strike; for the player, either
    if (s.botIntent == 0) {   // a strike: through the ring beside the body, this throw's side
        side = (float)s.botStrikeSide;
        const float dy = (j & 1) ? 0.15f : -0.05f;
        // (0.42 m out in a regulation ring. STRIKE BY TOUCH: out toward the edge of what counts, the ring and the ball's
        // own size and the grace, less 22 cm and half its aim error: 0.68 m with a new ball. The owner, 2026-11-27, option
        // 1: the touch rule had made strikes on it much easier, its own aimed as before. Against a defending bot over 10
        // seeds (test_game PA_STRIKE_MEASURE), UNBEATABLE's strikes in Basic: on ALL-STAR 92 -> 115, on UNBEATABLE 63 -> 85;
        // Advanced as before (276 -> 274). Margins of 6 and 14 cm: as many in Basic, fewer in Advanced, more throws missing)
        float out = 0.6f * tun.strikeRadius();
        if (tun.strikeTouchNow()) {
            const float r = tun.strikeRadius() + ballRadius(p) + tun.strikeGraceNow() - (0.22f + 0.5f * aimError);
            out = std::max(out, std::sqrt(std::max(0.f, r * r - dy * dy)));
        }
        at = strikeZoneCenter(opp) + across * (side * out) + Vec3{0, dy, 0};
    } else {   // at the player: where they usually stand (one throw in seven), or where they are, at 3 strikes
        side = (j & 2) ? 1.f : -1.f;
        at = strikesHeld(p) >= 3 || !s.botOppSpotSet ? chestPoint(opp) : Vec3{s.botOppSpot.x, chestPoint(opp).y, s.botOppSpot.z};
        if (style == HUNT_STRAIGHT) at.y += (j % 3 == 1) ? 0.25f : (j % 3 == 2) ? -0.3f : 0.f;   // (the head, the hips)
    }
    if (style == HUNT_BANK || style == HUNT_CURVED_BANK) {   // off a side wall: the near one, or across off the far one
        const float wall = (s.botIntent == 0 && (j & 2)) ? -side : side;
        if (np == 2 && !tun.experimental) at.z = 2.f * wall * (kSideWall - 0.1f) - at.z;   // (its mirror: the ball's centre
        else at += across * (wall * 3.f);                                                  //  turns a radius off the wall)
    }
    if (style == HUNT_CEILING && (np != 2 || tun.experimental)) style = HUNT_FLOOR;   // (a lob: the classic court's ceiling)
    if (style == HUNT_FLOOR) at.y = 2.f * tun.projectileRadius - at.y;   // off the floor on the way
    if (style == HUNT_CEILING) at.y = 2.f * (kClassicCeiling - tun.projectileRadius) - at.y;   // a lob off the ceiling
    if (style == HUNT_CURVE || style == HUNT_CURVED_BANK || ((style == HUNT_FLOOR || style == HUNT_CEILING) && (j & 4))) {
        // it bends toward `bend`: a strike round the body into the ring, from an aim out the other side
        const float bend = style == HUNT_CURVE && s.botIntent == 0 ? side : (j & 1) ? 1.f : -1.f;
        const float amount = (j & 4) ? 24.f : 15.f, off = style == HUNT_CURVE ? ((j & 4) ? 1.3f : 0.8f) : 0.4f;
        const Vec3 v = normalize(at - s.in.head.p);
        spin = kUp * (bend * amount * (dot(cross(kUp, v), across) >= 0 ? 1.f : -1.f));   // (the curve: spin x velocity)
        at -= across * (bend * off);
    }
    return at;
}

void Game::botPlanShot(int p, const BotSkill& sk, int hand) {
    if (sk.hunts) {   // the attack plan: this throw's aim, tried as it would fly (strike first, or at the player)
        PlayerState& s = pl[p];
        const int opp = botAim(p), k = s.botShotsTried++, h = hand >= 0 ? hand : s.ball.heldHand;
        const Vec3 fwd = botFacing(p).rotate({0, 0, -1});
        const Vec3 rel = botShoulder(p, h) + fwd * 0.45f;
        Vec3 spin;
        // (its shape, eight ways; then straight, if none works. At a person, other shapes first: a bank, a curve, off the
        // floor, a lob; straight only if none of them works either: the owner's match, 2026-12-01, 4 of 18 curved)
        static const int kAlt[4] = {HUNT_BANK, HUNT_CURVE, HUNT_FLOOR, HUNT_CEILING};
        const bool person = !pl[opp].isBot;
        const int style = k < 8 ? s.botStyle : person && s.botStyle != HUNT_STRAIGHT ? kAlt[(k - 8) & 3] : HUNT_STRAIGHT;
        const float later = k < 8 ? 0.f : 150.f;
        const Vec3 aim = botHuntAim(p, style, k & 7, spin, sk.aimError);
        const Vec3 dir = normalize(aim - rel);
        Game g = *this;
        Ball& gb = g.pl[p].ball;
        gb.pos = rel;
        g.launch(p, h, dir, throwSpeedFromHandSpeed(sk.throwHand, p), spin, false);
        float score = -100;
        const float dt = 1.f / 120;
        for (float t = 0; t < 2.5f && (gb.state == BallState::Flying); t += dt) {
            g.events.clear();
            g.now += dt;
            g.stepBall(p, dt);
            bool done = false;
            for (const GameEvent& e : g.events) {
                if (e.type == EventType::Strike && e.player == opp) {   // (a strike: best through this throw's side of the ring)
                    const Vec3 across = np == 2 ? Vec3{0, 0, 1} : normalize(cross(kUp, facing(opp)));
                    const bool side = dot(e.pos - strikeZoneCenter(opp), across) * (float)s.botStrikeSide > 0;
                    score = std::max(score, (s.botIntent == 0 ? (side ? 900.f : 250.f) : 300.f) - 100.f * t - later);
                }
                if (e.type == EventType::HitPlayer && e.player == opp) {
                    score = std::max(score, (s.botIntent == 1 ? 1000.f : 600.f) - 120.f * t - later);
                    done = true;
                } else if ((e.type == EventType::ShieldBlock || e.type == EventType::KnuckleBlock) && e.player == opp) {
                    score = std::min(score, -500.f);
                    done = true;
                }
            }
            if (done) break;
        }
        if (score > s.botShotScore) { s.botShotScore = score; s.botShotDir = dir; s.botShotSpin = spin; }
        return;
    }
    PlayerState& s = pl[p];
    const int opp = botAim(p), k = s.botShotsTried++, h = s.ball.heldHand;
    const Vec3 fwd = botFacing(p).rotate({0, 0, -1});
    const Vec3 rel = botShoulder(p, h) + fwd * 0.45f;   // about where its hand lets go
    const bool person = !pl[opp].isBot;   // (SPEKKIOCT's shapes: at a person)
    Vec3 aim = chestPoint(opp) + Vec3{rnd() - 0.5f, rnd() - 0.5f, rnd() - 0.5f} * 0.15f, spin{};
    const float sgn = rnd() < 0.5f ? -1.f : 1.f;
    const int kind = person ? k % 8 : k % 6;   // (at a person: off the floor and a lob off the ceiling too)
    switch (kind) {
    case 0: break;                                          // the chest
    case 1: aim.y += sgn > 0 ? 0.25f : -0.30f; break;       // the head or the hips
    case 2: aim.z += sgn * 0.22f; break;                    // a side
    case 3:                                                 // off the side wall (at a person: at their mirror in it)
        if (person && np == 2 && !tun.experimental) aim.z = 2.f * sgn * (kSideWall - 0.1f) - aim.z;
        else aim.z += sgn * 3.0f;
        break;
    case 7:                                                 // a lob off the ceiling (the classic court; else the floor)
        if (np == 2 && !tun.experimental) { aim.y = 2.f * (kClassicCeiling - tun.projectileRadius) - aim.y; break; }
        [[fallthrough]];
    case 6: aim.y = 2.f * tun.projectileRadius - aim.y; break;   // off the floor
    default: {                                              // a curve (spin about up bends it along cross(up, fwd))
        spin = kUp * (sgn * lerpf(14.f, 26.f, rnd()));
        aim -= cross(kUp, fwd) * (sgn * lerpf(0.8f, 1.5f, rnd()));
    }
    }
    const Vec3 dir = normalize(aim - rel);
    Game g = *this;
    Ball& gb = g.pl[p].ball;
    gb.pos = rel;
    const bool surface = kind == 3 || kind == 6 || kind == 7;   // (off a wall, the floor or the ceiling)
    const bool shapedTry = length2(spin) > 0 || surface;
    g.launch(p, h, dir, throwSpeedFromHandSpeed(sk.throwHand, p), spin, !(person && shapedTry));   // (tried as it will go)
    float score = -100;
    const float dt = 1.f / 120;
    for (float t = 0; t < 2.5f && gb.state == BallState::Flying; t += dt) {
        g.events.clear();
        g.now += dt;
        g.stepBall(p, dt);
        bool done = false;
        for (const GameEvent& e : g.events) {
            if (e.type == EventType::HitPlayer && e.player == opp) {   // it scores: soon, and far from their hands
                float far = 1.f;
                for (int hh = 0; hh < 2; ++hh) far = std::min(far, length(pl[opp].in.hand[hh].grip.p - e.pos));
                // (at a person: this ball's shape, if it is to be shaped, before any other; another shape before a
                // straight one; a ball not to be shaped, straight first)
                const int cls = kind == 3 ? 0 : kind == 6 ? 2 : kind == 7 ? 3 : 1;
                const float bonus = !shapedTry ? 0.f : !person ? 60.f : !s.botShapeFirst ? -150.f : cls == s.botPrefKind ? 400.f : 150.f;
                score = 1000.f - 150.f * t + 200.f * far + bonus;
                done = true;
            } else if ((e.type == EventType::ShieldBlock || e.type == EventType::KnuckleBlock) && e.player == opp) {
                score = -500;
                done = true;
            } else if (e.type == EventType::Strike && e.player == opp) {
                score = std::max(score, 300.f);
            }
        }
        if (done) break;
    }
    if (score > s.botShotScore) { s.botShotScore = score; s.botShotDir = dir; s.botShotSpin = spin; s.botShotBank = surface; }
}

// BOT IDLE MOTION's celebrations, chosen by the moment they happen (no random draw: the bot's choices stay as they were)
static uint32_t momentHash(float now, int p, uint32_t salt) {
    uint32_t h = (uint32_t)(now * 1000.f) * 2654435761u ^ ((uint32_t)p * 40503u + salt * 0x9E3779B9u);
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}

bool Game::botGuitar(int p, const PlayerInput& in, Mat4& place, float& show) const {
    if (p < 0 || p >= np) return false;
    const PlayerState& s = pl[p];
    if (!s.isBot || s.botProp < 0.02f || !in.headTracked || !in.hand[0].tracked) return false;
    // slung across it: the body at its ribs, the neck through the hand that holds it (its left), the face to the front
    const Quat q = botFacing(p);
    const Vec3 right = q.rotate({1, 0, 0}), fwd = q.rotate({0, 0, -1});
    const Vec3 body = in.head.p + right * 0.10f + fwd * 0.10f - kUp * 0.44f;
    Vec3 neck = in.hand[0].grip.p - body;
    if (length2(neck) < 0.04f) return false;   // (the hand not out on a neck: nothing to hold it by)
    neck = normalize(neck);
    Vec3 face = fwd - neck * dot(fwd, neck);
    if (length2(face) < 1e-4f) return false;
    face = normalize(face);
    const Vec3 z = face * -1.f, y = cross(z, neck);
    const float k = 0.7f + 0.3f * s.botProp;   // (it grows into its hands)
    place = Mat4::identity();
    const Vec3 col[3] = {neck * k, y * k, z * k};
    for (int c = 0; c < 3; ++c) { place.m[c * 4] = col[c].x; place.m[c * 4 + 1] = col[c].y; place.m[c * 4 + 2] = col[c].z; }
    place.m[12] = body.x; place.m[13] = body.y; place.m[14] = body.z;
    show = s.botProp;
    return true;
}

// THE ROPE (0.3.27): the owner's and astrobleem's turn of the rope, their MOTION LOG averaged (24 keyframes a turn,
// from the right hand at the front): each hand from the eyes (x right, y up, z forward; fitted to a bot's arms), the
// grip's forward (-Z) and up (+Y), and the body's lift (m; their jump, 0.6 of it)
struct RopeKey { float L[3], Lf[3], Lu[3], R[3], Rf[3], Ru[3], lift; };
static const RopeKey kRopeKeys[24] = {
    {{-0.429f, -0.327f, 0.168f}, {-0.564f, 0.650f, 0.510f}, {0.528f, 0.758f, -0.383f}, {0.458f, -0.345f, 0.138f}, {0.767f, 0.524f, 0.372f}, {-0.319f, 0.813f, -0.488f}, 0.000f},
    {{-0.394f, -0.408f, 0.189f}, {-0.418f, 0.420f, 0.805f}, {0.480f, 0.855f, -0.197f}, {0.429f, -0.421f, 0.139f}, {0.727f, 0.292f, 0.621f}, {-0.171f, 0.954f, -0.248f}, 0.001f},
    {{-0.362f, -0.506f, 0.146f}, {-0.391f, 0.075f, 0.917f}, {0.418f, 0.902f, 0.104f}, {0.392f, -0.504f, 0.108f}, {0.736f, -0.050f, 0.675f}, {0.005f, 0.998f, 0.068f}, 0.022f},
    {{-0.403f, -0.557f, 0.076f}, {-0.375f, -0.087f, 0.923f}, {0.412f, 0.876f, 0.250f}, {0.416f, -0.556f, 0.054f}, {0.832f, -0.187f, 0.522f}, {0.094f, 0.975f, 0.200f}, 0.049f},
    {{-0.394f, -0.619f, 0.026f}, {-0.495f, -0.308f, 0.813f}, {0.344f, 0.789f, 0.509f}, {0.418f, -0.614f, -0.008f}, {0.869f, -0.377f, 0.319f}, {0.223f, 0.876f, 0.427f}, 0.071f},
    {{-0.395f, -0.646f, -0.038f}, {-0.604f, -0.443f, 0.663f}, {0.186f, 0.730f, 0.657f}, {0.421f, -0.640f, -0.064f}, {0.910f, -0.415f, 0.005f}, {0.375f, 0.826f, 0.421f}, 0.093f},
    {{-0.401f, -0.639f, -0.088f}, {-0.736f, -0.494f, 0.463f}, {0.057f, 0.636f, 0.770f}, {0.433f, -0.625f, -0.115f}, {0.909f, -0.380f, -0.169f}, {0.408f, 0.737f, 0.539f}, 0.088f},
    {{-0.381f, -0.684f, -0.129f}, {-0.690f, -0.643f, 0.334f}, {-0.075f, 0.522f, 0.850f}, {0.392f, -0.666f, -0.156f}, {0.767f, -0.539f, -0.348f}, {0.641f, 0.626f, 0.443f}, 0.113f},
    {{-0.400f, -0.659f, -0.185f}, {-0.767f, -0.641f, 0.020f}, {-0.316f, 0.405f, 0.858f}, {0.395f, -0.654f, -0.203f}, {0.694f, -0.432f, -0.576f}, {0.694f, 0.614f, 0.375f}, 0.118f},
    {{-0.429f, -0.604f, -0.246f}, {-0.662f, -0.490f, -0.567f}, {-0.750f, 0.418f, 0.513f}, {0.372f, -0.631f, -0.267f}, {0.431f, -0.217f, -0.876f}, {0.715f, 0.675f, 0.185f}, 0.097f},
    {{-0.425f, -0.594f, -0.360f}, {-0.417f, -0.270f, -0.868f}, {-0.846f, 0.464f, 0.262f}, {0.367f, -0.619f, -0.353f}, {0.309f, -0.254f, -0.917f}, {0.851f, 0.504f, 0.147f}, 0.094f},
    {{-0.481f, -0.524f, -0.377f}, {-0.186f, -0.047f, -0.981f}, {-0.558f, 0.827f, 0.066f}, {0.448f, -0.557f, -0.388f}, {0.127f, 0.136f, -0.983f}, {0.516f, 0.837f, 0.182f}, 0.097f},
    {{-0.477f, -0.531f, -0.390f}, {-0.218f, 0.023f, -0.976f}, {-0.557f, 0.818f, 0.144f}, {0.552f, -0.501f, -0.404f}, {-0.009f, 0.394f, -0.919f}, {0.381f, 0.851f, 0.361f}, 0.137f},
    {{-0.534f, -0.487f, -0.325f}, {-0.005f, 0.267f, -0.964f}, {-0.371f, 0.895f, 0.250f}, {0.568f, -0.438f, -0.335f}, {-0.031f, 0.372f, -0.928f}, {0.133f, 0.921f, 0.365f}, 0.131f},
    {{-0.597f, -0.366f, -0.268f}, {-0.060f, 0.238f, -0.969f}, {-0.062f, 0.968f, 0.241f}, {0.604f, -0.340f, -0.316f}, {-0.023f, 0.344f, -0.939f}, {-0.212f, 0.916f, 0.341f}, 0.098f},
    {{-0.603f, -0.348f, -0.235f}, {-0.160f, 0.274f, -0.948f}, {0.165f, 0.955f, 0.248f}, {0.616f, -0.312f, -0.259f}, {0.078f, 0.417f, -0.905f}, {-0.323f, 0.870f, 0.373f}, 0.089f},
    {{-0.608f, -0.304f, -0.183f}, {-0.228f, 0.336f, -0.914f}, {0.385f, 0.893f, 0.233f}, {0.621f, -0.276f, -0.204f}, {0.171f, 0.460f, -0.871f}, {-0.509f, 0.798f, 0.322f}, 0.082f},
    {{-0.574f, -0.171f, -0.108f}, {-0.268f, 0.481f, -0.835f}, {0.736f, 0.661f, 0.145f}, {0.604f, -0.189f, -0.162f}, {0.226f, 0.572f, -0.789f}, {-0.770f, 0.601f, 0.215f}, 0.055f},
    {{-0.565f, -0.174f, -0.069f}, {-0.412f, 0.661f, -0.627f}, {0.821f, 0.569f, 0.060f}, {0.590f, -0.194f, -0.123f}, {0.349f, 0.731f, -0.587f}, {-0.825f, 0.536f, 0.177f}, 0.050f},
    {{-0.523f, -0.139f, 0.003f}, {-0.391f, 0.780f, -0.488f}, {0.913f, 0.398f, -0.096f}, {0.557f, -0.165f, -0.057f}, {0.376f, 0.821f, -0.429f}, {-0.913f, 0.407f, -0.022f}, 0.037f},
    {{-0.509f, -0.163f, 0.049f}, {-0.469f, 0.783f, -0.408f}, {0.880f, 0.452f, -0.145f}, {0.537f, -0.181f, 0.008f}, {0.433f, 0.835f, -0.339f}, {-0.901f, 0.413f, -0.134f}, 0.032f},
    {{-0.491f, -0.193f, 0.092f}, {-0.577f, 0.782f, -0.237f}, {0.811f, 0.511f, -0.285f}, {0.520f, -0.223f, 0.057f}, {0.583f, 0.797f, -0.161f}, {-0.797f, 0.522f, -0.303f}, 0.030f},
    {{-0.457f, -0.220f, 0.141f}, {-0.543f, 0.836f, 0.075f}, {0.732f, 0.515f, -0.445f}, {0.489f, -0.246f, 0.107f}, {0.640f, 0.767f, 0.040f}, {-0.666f, 0.580f, -0.470f}, 0.020f},
    {{-0.438f, -0.268f, 0.166f}, {-0.503f, 0.795f, 0.341f}, {0.624f, 0.606f, -0.493f}, {0.464f, -0.287f, 0.137f}, {0.697f, 0.675f, 0.243f}, {-0.474f, 0.687f, -0.551f}, 0.010f},
};
static const float kRopeMid[2] = {-0.111f, -0.424f};   // (the right hand's loop: its middle, forward and up from the eyes)

namespace {
constexpr float kRopeRate = 0.95f;    // turns a second (theirs: 0.85 to 1.07)
constexpr float kRopeReach = 1.25f;   // how far the rope's middle swings out from between the hands (m): onto the floor
constexpr float kRopeLag = 0.35f;     // (radians) its middle behind the hands as they turn it
constexpr float kRopeTrail = 0.25f;   // ... and its middle behind its ends
constexpr float kRopeOnFloor = 0.006f;   // (lying on the floor: this far over it)
// (its wrists from its own arms, their palms: below; Tunables ropeOwnWrists)
constexpr float kRopeBend = 0.10f;      // (how round it curves onto the floor, m)

// the turn at u (turns; 0 the right hand at the front), smoothly through the keyframes (Catmull-Rom; the grips'
// directions blended)
RopeKey ropeAt(float u) {
    const int n = (int)(sizeof kRopeKeys / sizeof kRopeKeys[0]);
    const float x = (u - std::floor(u)) * (float)n;
    const int i1 = std::min(n - 1, (int)x);
    const float t = x - (float)i1;
    const RopeKey& k0 = kRopeKeys[(i1 + n - 1) % n];
    const RopeKey& k1 = kRopeKeys[i1];
    const RopeKey& k2 = kRopeKeys[(i1 + 1) % n];
    const RopeKey& k3 = kRopeKeys[(i1 + 2) % n];
    auto cr = [t](float a, float b, float c, float d) {
        return 0.5f * (2.f * b + (c - a) * t + (2.f * a - 5.f * b + 4.f * c - d) * t * t + (3.f * b - a - 3.f * c + d) * t * t * t);
    };
    RopeKey r;
    for (int j = 0; j < 3; ++j) {
        r.L[j] = cr(k0.L[j], k1.L[j], k2.L[j], k3.L[j]);
        r.R[j] = cr(k0.R[j], k1.R[j], k2.R[j], k3.R[j]);
        r.Lf[j] = k1.Lf[j] + (k2.Lf[j] - k1.Lf[j]) * t;
        r.Lu[j] = k1.Lu[j] + (k2.Lu[j] - k1.Lu[j]) * t;
        r.Rf[j] = k1.Rf[j] + (k2.Rf[j] - k1.Rf[j]) * t;
        r.Ru[j] = k1.Ru[j] + (k2.Ru[j] - k1.Ru[j]) * t;
    }
    r.lift = std::max(0.f, cr(k0.lift, k1.lift, k2.lift, k3.lift));
    return r;
}

// the middle of the hands' loops: forward (f) and up (u) from the eyes, both hands over the turn
void ropeMid(float& f, float& u) {
    static float mf = 1e9f, mu = 0.f;
    if (mf > 1e8f) {
        const int n = (int)(sizeof kRopeKeys / sizeof kRopeKeys[0]);
        float a = 0.f, b = 0.f;
        for (const RopeKey& k : kRopeKeys) { a += (k.L[2] + k.R[2]) * 0.5f; b += (k.L[1] + k.R[1]) * 0.5f; }
        mu = b / (float)n;
        mf = a / (float)n;
    }
    f = mf;
    u = mu;
}

// a grip turned as the keyframe has it: its forward (-Z) and up (+Y), from the eyes (x right, y up, z forward)
Quat ropeGrip(const float f[3], const float u[3], const Vec3& right, const Vec3& up, const Vec3& fwd) {
    const Vec3 F = normalize(right * f[0] + up * f[1] + fwd * f[2]);
    const Vec3 U = right * u[0] + up * u[1] + fwd * u[2];
    Quat t = fromTo({0, 0, -1}, F);
    Vec3 to = U - F * dot(U, F);
    if (length2(to) > 1e-6f) {
        to = normalize(to);
        const Vec3 have = t.rotate({0, 1, 0});
        t = Quat::axisAngle(F, std::atan2(dot(cross(have, to), F), dot(have, to))) * t;
    }
    return t;
}
}  // namespace

bool Game::botRopeShape(int p, const PlayerInput& in, Vec3* pts, float& floor, Vec3& touch, Vec3& slide, float& show) const {
    if (p < 0 || p >= np) return false;
    const PlayerState& s = pl[p];
    if (!s.isBot || s.botRope < 0.02f || !in.headTracked || !in.hand[0].tracked || !in.hand[1].tracked) return false;
    const Vec3 fwd = botFacing(p).rotate({0, 0, -1});
    // (the rope leaves each fist at its little finger: the handle's end, along the grip's -Y)
    const Vec3 A = in.hand[0].grip.transform({0, -0.075f, 0}), B = in.hand[1].grip.transform({0, -0.075f, 0});
    // the turn as the hands show it (the same for everyone who sees them): where they are round their loops, 0 at the
    // front, a quarter at the bottom (a forward rope: down in front, back under the feet, up behind, over the head)
    float mf, mu;
    ropeMid(mf, mu);
    const Vec3 m = (in.hand[0].grip.p + in.hand[1].grip.p) * 0.5f - in.head.p;
    const float ang = std::atan2(-(m.y - mu), dot(m, fwd) - mf) - kRopeLag;
    const float reach = kRopeReach * (0.55f + 0.45f * s.botRope);   // (it swings out as it comes to its hands)
    slide = fwd * -1.f;   // (on the floor it goes back under the feet)
    floor = 0.f;
    touch = {};
    float weight = 0.f;
    for (int i = 0; i < kRopePts; ++i) {
        // (never below 0: at u = 1 the float sin of kPi is -9e-8, and its pow(.., 0.7) was NaN, the rope's last point
        // NaN every frame; found by the asset viewer's THE ROPE, 2026-11-28)
        const float u = (float)i / (float)(kRopePts - 1), bow = std::max(0.f, std::sin(kPi * u));
        const float a = ang - kRopeTrail * bow;
        Vec3 P = A + (B - A) * u + (fwd * std::cos(a) - kUp * std::sin(a)) * (reach * std::pow(bow, 0.7f));
        // (near the floor it curves down onto it, a bend about kRopeBend round; past it, it lies along it, the rest of
        // its swing sliding it on)
        const float x = (P.y - kRopeOnFloor) / kRopeBend;
        if (x < 1.f) {
            P.y = kRopeOnFloor + kRopeBend * (x <= -1.f ? 0.f : (x + 1.f) * (x + 1.f) * 0.25f);
            const float under = std::max(0.f, -x * kRopeBend);
            if (under > 0.f) {
                P = P + slide * (0.5f * under);
                floor = std::max(floor, under);
                touch = touch + P * under;
                weight += under;
            }
        }
        pts[i] = P;
    }
    if (weight > 0.f) touch = touch / weight;
    show = s.botRope;
    return true;
}

void Game::stepBot(int p, float dt) {
    // Practice opponent following the same rules (shield only while holding a charged ball), moving as a person
    // can: a body that steps, leans and ducks, two arms of a person's reach and speed, either hand for everything
    PlayerState& s = pl[p];
    const BotSkill& sk = botSkillOf(p);
    if (np == 4 && (s.botTarget < 0 || !rivals(p, s.botTarget))) s.botTarget = botPickTarget(p);
    const int opp = botAim(p);
    if (sk.hunts && match == MatchState::InProgress && pl[opp].in.headTracked) {   // (where they usually stand)
        const Vec3 hp = pl[opp].in.head.p;
        if (!s.botOppSpotSet) { s.botOppSpot = hp; s.botOppSpotSet = true; }
        s.botOppSpot += (hp - s.botOppSpot) * std::min(1.f, dt * 0.3f);
    }
    // (facing the centre: two players exactly as they always were)
    const Quat q = Quat::axisAngle(kUp, p < 2 && !octagon() ? deg2rad(p == 0 ? -90.f : 90.f) : std::atan2(-facing(p).x, -facing(p).z));
    const Vec3 right = q.rotate({1, 0, 0}), fwd = q.rotate({0, 0, -1});
    // where it stands: its end, or its side of the centre for a fist bump
    const bool meet = match == MatchState::Meet;
    const Vec3 stand = meet ? Vec3{p == 0 ? -tun.meetSpot : tun.meetSpot, 1.62f, 0} : tun.start[p] + Vec3{0, 1.62f, 0};
    if (s.botStance < 0 && s.coach.on) s.botStance = s.coach.stance;
    if (s.botStance < 0) {   // its stance this match. Beginners hold no guard (hands up in front block by themselves)
        static const int kOpen[3] = {STANCE_KITTEN, STANCE_RELAXED, STANCE_MONKEY};
        const float level = s.botLevel >= 0 ? (float)s.botLevel : tun.botAdapt ? tun.botMatch : (float)tun.botLevel;
        s.botStance = botLook ? botStanceFor(p, level)   // (NEW BOT: the one it has until a new one; 0: a new one each match)
                              : level < 1.5f ? kOpen[(int)(rnd() * 3) % 3] : (int)(rnd() * kBotStances) % kBotStances;
    }
    const BotStance& st = kStances[s.botStance >= kBotStances ? 0 : s.botStance];
    // (steady while it watches a ball, and at the fist bump: a body swaying against a fist held out folded the arm into
    // the torso, owner's report 2026-10-29)
    s.botSteady += ((s.botRead[0].mode || s.botRead[1].mode || meet ? 1.f : 0.f) - s.botSteady) * std::min(1.f, dt * 5.f);
    auto bob = [&]() { return Vec3{0, 0.03f * st.bob * (1.f - s.botSteady) * std::sin(now * 2.1f * std::sqrt(st.bob)), 0}; };
    // BOT IDLE MOTION (0.3.26): the match won (its team's), its victory pose until the next match
    const bool wonMatch = tun.botIdle && match == MatchState::MatchSummary && matchWinner >= 0 && team(p) == matchWinner &&
                          !s.coach.on && !botFrozen;
    if (wonMatch && !s.botWonSeen)   // (a new win: which celebration; BOT WINS in developer mode: the one asked for)
        s.botWinKind = tun.botWinForce >= 0 ? tun.botWinForce % 4 : (int)(momentHash(now, p, 2) % 4u);
    s.botWonSeen = wonMatch;
    // (AIR GUITAR's guitar comes to its hands once they are up to it, and goes with the pose)
    s.botProp = wonMatch && s.botWinKind == 1 ? std::min(1.f, s.botProp + dt * 1.6f) : std::max(0.f, s.botProp - dt * 4.f);
    // (THE ROPE's rope the same way; its body jumps higher and quicker than a bot steps)
    const bool roping = wonMatch && s.botWinKind == 3;
    s.botRope = roping ? std::min(1.f, s.botRope + dt * 1.6f) : std::max(0.f, s.botRope - dt * 4.f);
    const bool ownPose = wonMatch && s.botWinKind == 0;   // (its stance's own: KARATE's is its bow)
    // a bow (KARATE, at the fist bump; and its victory pose): the head down and forward
    s.botBow += ((s.botStance == STANCE_KARATE && ((meet && meetBumped) || ownPose) ? 1.f : 0.f) - s.botBow) * std::min(1.f, dt * 6.f);
    const float rhythm = 1.7f * p + 0.9f * s.botStance;   // (BOT IDLE MOTION: each bot its own)
    auto headAt = [&]() {
        // (its rules' turn as it always was, botFace; drawn and sent with its glance, botLook; a breath when at ease)
        s.botFace = q * Quat::axisAngle({1, 0, 0}, -0.6f * s.botBow);
        s.botFaceSet = true;
        const Vec3 breath{0, 0.006f * s.botIdle * std::sin(now * 1.55f + rhythm), 0};
        // (PIVOT AND REACH: its shoulders' turn drawn as its glance is, with its head and chest; its rules' facing, its
        // reach, throws and catches, as they were: turned by the rules, the four AMATEUR bots in FOUR CORNERS scored
        // nothing in two minutes)
        return Pose{q * Quat::axisAngle(kUp, s.botTurn) * Quat::axisAngle({1, 0, 0}, -0.6f * s.botBow) * s.botLook,
                    stand + s.botBody + bob() + breath + fwd * (0.10f * s.botBow) - Vec3{0, 0.12f * s.botBow, 0}};
    };
    Ball& b = s.ball;
    s.in.headTracked = true;
    s.in.head = headAt();
    auto side = [&](int h) { return right * (h == 1 ? 1.f : -1.f); };
    auto stanceQ = [&](int h) {
        const Vec3 r = st.rot[h];
        return q * Quat::axisAngle({1, 0, 0}, deg2rad(r.x)) * Quat::axisAngle({0, 1, 0}, deg2rad(r.y)) * Quat::axisAngle({0, 0, 1}, deg2rad(r.z));
    };
    const Quat restQ = q * Quat::axisAngle({1, 0, 0}, deg2rad(-20));   // (a hand reaching for something: forward, a little down)
    auto rest = [&](int h) { return s.in.head.p + q.rotate(st.pos[h]); };
    if (!s.botHandSet) {
        for (int h = 0; h < 2; ++h) { s.botHand[h] = rest(h); s.botHandVel[h] = {}; s.botHandQ[h] = s.botPhysQ[h] = stanceQ(h); }
        s.botHandSet = true;
    }
    for (int h = 0; h < 2; ++h) {
        HandInput& hi = s.in.hand[h];
        hi.tracked = true;
        hi.trigger = 0;
        hi.angVel = {};
        hi.grip = {s.botHandQ[h], s.botHand[h]};
    }
    s.botTimer -= dt;
    botTriesLeft = kBotTriesPerStep;
    if (!botFrozen && !(s.coach.on && !s.coach.watch)) {   // (in a tryout: the plan being tried, as it is)
        botWatch(p, 0, sk);
        botWatch(p, 1, sk);
    }
    if (!(s.coach.on && !s.coach.watch)) botHomingCatch(p, sk);   // (RETURNS: HOMING; in a tryout too)
    const PlayerState::BotRead* reads[2] = {&s.botRead[0], &s.botRead[1]};
    auto handBusy = [&](int h) {
        for (const PlayerState::BotRead* r : reads)
            if (r->hand == h && (r->plan == BOT_SHIELD || r->plan == BOT_KNUCKLE || (r->plan == BOT_CATCH && !r->homingWait))) return true;
        return false;
    };
    // where everything goes: the hands at rest (the ball held ready), the body swaying a little where it stands
    Pose want[2] = {{stanceQ(0), rest(0)}, {stanceQ(1), rest(1)}};
    Quat turnQ[2];   // (a throwing hand's drawn turn; turned: it has one)
    bool turned[2] = {false, false};
    float speed[2] = {sk.handSpeed, sk.handSpeed};
    if (b.state == BallState::Held) want[b.heldHand].p = s.in.head.p + Vec3{0, -0.15f, 0} + side(b.heldHand) * 0.30f - fwd * 0.10f;
    // (it stops swaying while it watches a ball)
    Vec3 bodyWant = right * (meet ? 0.f : 0.15f * std::sin(now * 0.9f)) - Vec3{0, st.crouch, 0};
    // BOT IDLE MOTION (0.3.26; the owner, 2026-11-22: "idle animations for the bots to help make them less stiff between
    // shots"; "taunt if someone isn't throwing and victory poses also"). At ease between shots it breathes, its hands
    // drift a little on their own, its weight shifts and it glances about; someone holding their ball without throwing
    // gets a taunt, stronger the longer they wait; a point won, a fist pump; the match won, its stance's victory pose.
    // Its real hands move (a ball thrown mid-taunt can catch it out: "that's more human like than anything. we get hit
    // while taunting and not focused"), back to its guard at its level's speed; the best taunt closer to their guard.
    // Not for a coach (TRAINING) or in its tryouts; no random draws (its choices as before)
    const bool still = !tun.botIdle || s.coach.on || botFrozen || (octagon() && !alive(p));
    const bool atEaseNot = reads[0]->mode || reads[1]->mode || meet || s.botThrow != 0 || still;
    s.botIdle += ((atEaseNot ? 0.f : 1.f) - s.botIdle) * std::min(1.f, dt * (atEaseNot ? 12.f : 1.5f));
    const float levelF = clampf((s.botLevel >= 0 ? (float)s.botLevel : (float)tun.botLevel) / std::max(1.f, kBotLevels - 1.f), 0.f, 1.f);
    auto freeHand = [&](int h) { return !(b.state == BallState::Held && b.heldHand == h) && !handBusy(h); };
    const Vec3 up = kUp;
    // THE WRISTS (0.3.26; the owner, 2026-11-24, the animations seen in the asset viewer: "check all the animations for
    // correct wrist movements"): a gesture's hand turned as its arm has it. The rig draws the elbow where the back of
    // the hand points, as near as the arm's two bones allow (avatar.cpp solveRig), so a hand turned by a set angle bent
    // the wrist wherever the two disagreed (a clap's by 100 degrees). Here the elbow comes first, where an arm hangs
    // (down, a little out and back; out to the side for a hand over its shoulder), the back of the hand turned to it,
    // its palm toward `palm` as far as that leaves free; then bent at the wrist by `flex` (rad, toward the palm).
    // For where the hand is now, not where it is going: its wrist is straight all the way there. (elbowWay: where the
    // elbow goes instead, from the wrist: a guitarist's strumming arm, its elbow out behind the guitar)
    auto armTurn = [&](int h, const Vec3& palm, float flex = 0.f, const Vec3* elbowWay = nullptr) {
        // (the avatars' arms as the rig sizes them to a bot's reach, about 52 cm, and their shoulders: avatar.cpp)
        const float sd = h == 1 ? 1.f : -1.f, kU = 0.272f, kF = 0.248f;
        const Vec3 at = s.botHand[h], S = s.in.head.p + q.rotate({sd * 0.21f, 0, 0.14f}) - up * 0.25f;
        const Vec3 lineL = normalize(Vec3{0, 0.047f, -1.f}), palmL{-sd, 0, 0}, wristL{sd * 0.004f, -0.042f, 0.105f};
        Vec3 f = length2(at - S) > 1e-6f ? normalize(at - S) : fwd;   // (the forearm's way, elbow to wrist)
        Quat t = q;
        for (int it = 0; it < 3; ++it) {
            t = fromTo(lineL, f);
            Vec3 to = palm - f * dot(palm, f);
            if (length2(to) > 1e-6f) {   // (about the forearm, until the palm is as near `palm` as it gets)
                to = normalize(to);
                const Vec3 have = t.rotate(palmL);
                t = Quat::axisAngle(f, std::atan2(dot(cross(have, to), f), dot(have, to))) * t;
            }
            const Vec3 d = at + t.rotate(wristL) - S;   // (the elbow for it: two bones from its shoulder to this wrist)
            const float len = clampf(length(d), 0.05f, kU + kF - 1e-3f);
            const Vec3 dn = length2(d) > 1e-8f ? normalize(d) : fwd;
            // (a full reach is drawn straight, from 96% of the arm: solveWith's FULL REACH, STRAIGHT)
            const float ext = len / (kU + kF), bent = 1.f - clampf((ext - 0.96f) / 0.025f, 0.f, 1.f);
            const float e = clampf(dot(dn, up) * 1.4f, 0.f, 1.f);
            Vec3 pole = elbowWay ? *elbowWay : lerp(q.rotate({sd * 0.35f, -1.f, 0.25f}), q.rotate({sd, 0.15f, 0.35f}), e);
            pole = pole - dn * dot(pole, dn);
            if (length2(pole) < 1e-6f) break;
            const float along = (kU * kU - kF * kF + len * len) / (2.f * len);
            const Vec3 E = S + dn * along + normalize(pole) * (bent * std::sqrt(std::max(0.f, kU * kU - along * along)));
            f = normalize(S + dn * len - E);
        }
        if (flex != 0.f) {
            const Vec3 axis = cross(f, t.rotate(palmL));
            if (length2(axis) > 1e-6f) t = Quat::axisAngle(normalize(axis), flex) * t;
        }
        return t;
    };
    if (s.botIdle > 0.001f) {   // breathing (the guard easing with it), each hand's own drift, the weight shifting
        // (the better its level the less it moves: UNBEATABLE's guard barely shifts)
        const float breath = std::sin(now * 1.55f + rhythm), k = s.botIdle * (1.f - 0.85f * levelF);
        for (int h = 0; h < 2; ++h)
            if (freeHand(h))
                want[h].p += (right * (0.025f * std::sin(now * 0.71f + rhythm + h * 2.1f)) +
                              up * (0.02f * std::sin(now * 0.53f + rhythm * 1.3f + h) + 0.012f * breath) +
                              fwd * (0.015f * std::sin(now * 0.37f + h))) * k;
        bodyWant.y -= 0.02f * k * std::fabs(std::sin(now * 0.9f));
    }
    {   // TAUNTS WHEN SOMEONE STALLS: the one it aims at holding their ball 4 s without throwing. Between its own throws
        // (no ball coming at it, not mid-throw): three seconds of taunt, its throw waiting, then two to throw in, while they
        // keep holding (0.3.26, the owner's test: a taunt waited for the bot to be at ease, and one attacking you never is:
        // "I also held the ball but never saw a taunt, just kept throwing balls at me")
        const bool stalling = match == MatchState::InProgress && opp != p && pl[opp].ball.state == BallState::Held && !still;
        s.botStall = stalling ? s.botStall + dt : 0.f;
        bool attacked = false;
        for (const PlayerState::BotRead* r : reads) attacked |= r->mode == 1;
        const float beat = std::fmod(std::max(0.f, s.botStall - 4.f), 5.f);
        const bool taunt = stalling && s.botStall > 4.f && beat < 3.f && !attacked && s.botThrow == 0 && !meet;
        s.botTaunt += ((taunt ? 1.f : 0.f) - s.botTaunt) * std::min(1.f, dt * (taunt ? 2.5f : 12.f));
        if (taunt && b.state == BallState::Held) s.botTimer = std::max(s.botTimer, 0.3f);   // (its throw waits for the taunt)
    }
    bool tauntFists = false;   // (pounding its chest: both fists clenched)
    if (s.botTaunt > 0.001f) {
        const float amp = s.botTaunt * (1.f - 0.6f * levelF);   // (the best keep closer to their guard)
        const Vec3 hp = s.in.head.p;
        // a beckon first; then arms spread wide (or a shrug); then its stance's own; and round again while they wait
        int g = s.botStall < 7.f ? 0 : s.botStall < 10.f ? 1 + (p & 1) : 3;
        if (s.botStall >= 13.f) g = 1 + (int)((s.botStall - 13.f) / 3.f) % 3;
        Pose tw[2] = {want[0], want[1]};
        const int one = freeHand(1) ? 1 : 0;   // (the hand it gestures with)
        bool armed = false;   // (THE WRISTS: the hands' turn is their arms' own, whole, however far the hands go)
        bool chest = false;
        if (g == 0) {   // come on: palms up, both forearms reaching out and curling in (one, its ball in the other)
            // (0.3.26, the owner in the asset viewer: a fist by its belly, rocking a few centimetres, didn't read. Then:
            // "the elbows move into the body unnaturally": the curl turned the knuckles outward, the wrists and forearms
            // in across its chest. Now the fingers tip up toward it, the hands a little wider and lower, elbows at its sides)
            const float curl = 0.5f + 0.5f * std::sin(now * 7.f);
            // (THE WRISTS: the curl is the wrist's own now, the forearms lifting with it)
            armed = true;
            for (int k = 0; k < 2; ++k)
                tw[k] = {armTurn(k, up, 0.6f * curl),
                         hp + fwd * (0.18f + 0.12f * (1.f - curl)) - up * (0.50f - 0.16f * curl) + side(k) * 0.24f};
        } else if (g == 1) {   // here I am: arms spread wide, palms to the front
            armed = true;
            for (int h = 0; h < 2; ++h) tw[h] = {armTurn(h, fwd + up * 0.5f), hp + side(h) * 0.62f - up * 0.22f + fwd * 0.08f};
        } else if (g == 2) {   // a shrug: hands out low, palms up, the shoulders lifting
            armed = true;
            for (int h = 0; h < 2; ++h)
                tw[h] = {armTurn(h, up), hp + side(h) * 0.38f - up * (0.62f - 0.06f * std::fabs(std::sin(now * 3.f))) + fwd * 0.18f};
        } else if (s.botStance == STANCE_BOXER) {   // its gloves tapped together, knuckles to knuckles
            armed = true;
            for (int h = 0; h < 2; ++h)
                tw[h] = {armTurn(h, up * -1.f), hp + fwd * 0.30f - up * 0.16f + side(h) * (0.05f + 0.05f * std::fabs(std::sin(now * 6.f)))};
        } else if (s.botStance == STANCE_MONKEY) {   // bouncing, its arms shaken out
            bodyWant.y += 0.12f * amp * std::fabs(std::sin(now * 5.f));
            for (int h = 0; h < 2; ++h) tw[h] = {stanceQ(h), hp + side(h) * 0.45f - up * (0.35f + 0.1f * std::sin(now * 10.f + h)) + fwd * 0.1f};
        } else {   // pounding its chest: a fist drawn back and driven into the top of its chest, over and over
            // (0.3.26, the owner in the asset viewer, 2026-11-24: "tap on chest should be higher on chest and more
            // aggressive": it patted its belly, 5 cm of travel. Now 11 cm higher, a 20 cm wind-up struck fast and drawn
            // back slower, its chest thrown out at each blow, the other fist clenched out at its side)
            armed = chest = true;
            const float ph = now * 2.f - std::floor(now * 2.f);
            const float back = ph < 0.25f ? 1.f - (ph / 0.25f) * (ph / 0.25f)        // (1 drawn back .. 0 the blow, held
                                          : ph < 0.4f ? 0.f : (ph - 0.4f) / 0.6f;     // a moment on its chest)
            const Vec3 elbowOut = side(one) - up * 0.25f;   // (its elbow out to the side, the forearm across its chest)
            tw[one] = {armTurn(one, fwd * -1.f, 0.f, &elbowOut),
                       hp + fwd * (0.02f + 0.22f * back) - up * 0.27f + side(one) * (0.05f + 0.07f * back)};
            tw[1 - one] = {armTurn(1 - one, side(1 - one) * -1.f), hp + side(1 - one) * 0.36f - up * 0.52f + fwd * 0.04f};
            bodyWant = bodyWant + fwd * (0.05f * amp * (1.f - back));
            if (!reads[0]->mode && !reads[1]->mode && s.botTaunt > 0.9f) speed[one] = std::max(speed[one], 3.5f);   // (a blow)
        }
        for (int h = 0; h < 2; ++h)
            if (freeHand(h)) want[h] = {nlerp(want[h].q, tw[h].q, armed ? std::min(1.f, s.botTaunt * 3.f) : amp), lerp(want[h].p, tw[h].p, amp)};
        tauntFists = chest;
    }
    // a point won: one of four, chosen by the moment it comes (0.3.26, the owner: "a little variety for the in game point
    // fist pump, it just kept repeating the same animation every time it hit me"): a fist pump, a double pump, a point
    // at them, a clap (both hands free; otherwise a double pump); and a look up at the stands
    if (s.botScoreSeen >= 0 && s.score > s.botScoreSeen && match == MatchState::InProgress && !still) {
        s.botCheer = 1.1f;
        s.botCheerKind = (int)(momentHash(now, p, 1) % 4u);
    }
    s.botScoreSeen = s.score;
    s.botCheer = std::max(0.f, s.botCheer - dt);
    const int cheerKind = s.botCheerKind == 3 && !(freeHand(0) && freeHand(1)) ? 1 : s.botCheerKind;
    if (s.botCheer > 0 && !wonMatch) {
        const int h = freeHand(1) ? 1 : freeHand(0) ? 0 : -1;
        const float t = 1.1f - s.botCheer;
        const float ease = t < 0.2f ? t / 0.2f : t > 0.8f ? std::max(0.f, (1.1f - t) / 0.3f) : 1.f;   // (in, held, out)
        const Vec3 hp = s.in.head.p;
        if (h >= 0 && cheerKind == 0) {   // the fist pump
            const float lift = t < 0.25f ? t / 0.25f : t < 0.7f ? 1.f - 0.35f * std::fabs(std::sin((t - 0.25f) * 14.f))
                                                                : std::max(0.f, 1.f - (t - 0.7f) / 0.4f);
            want[h] = {nlerp(want[h].q, q * Quat::axisAngle({1, 0, 0}, 1.2f), lift),
                       lerp(want[h].p, hp + up * 0.05f + side(h) * 0.22f + fwd * 0.18f, lift)};
            speed[h] = std::max(speed[h], 3.f);
        } else if (h >= 0 && cheerKind == 1) {   // a double pump: both fists (the free ones) thrust up over its head, twice
            // (0.3.26, the owner in the asset viewer, 2026-11-24: "some aren't quite getting the animation": one fist
            // lifted twice by its face looked just like the fist pump)
            const float pump = t < 0.2f || t > 0.8f ? 0.f : std::fabs(std::sin((t - 0.2f) * kPi / 0.3f));
            for (int k = 0; k < 2; ++k)
                if (freeHand(k)) {
                    want[k] = {nlerp(want[k].q, armTurn(k, fwd - side(k) * 0.6f), std::min(1.f, ease * 2.f)),
                               lerp(want[k].p, hp + up * (0.30f * pump - 0.04f) + side(k) * 0.26f - fwd * 0.04f, ease)};
                    speed[k] = std::max(speed[k], 3.5f);
                }
        } else if (h >= 0 && cheerKind == 2) {   // a point at them: its arm out at its shoulder, the fist at them, two jabs
            // (0.3.26, the owner in the asset viewer: "the point at you" kept its guard's turn, the fist up and back, and
            // looked away at the stands; now the knuckles go at them, as they look, with "you!" twice)
            const Vec3 sh = hp + side(h) * 0.16f - up * 0.27f;
            Vec3 to = pl[opp].in.head.p - sh;
            to = length2(to) > 1e-4f ? normalize(to) : fwd;
            const float jab = t > 0.3f && t < 0.75f ? std::fabs(std::sin((t - 0.3f) * kPi / 0.225f)) : 0.f;
            want[h] = {nlerp(want[h].q, armTurn(h, side(h) * -1.f - up * 0.4f), std::min(1.f, ease * 2.f)),
                       lerp(want[h].p, sh + to * (0.46f + 0.06f * jab), ease)};
            speed[h] = std::max(speed[h], 3.f);
        } else if (cheerKind == 3) {   // a clap: both hands together in front, three times
            const float apart = 0.02f + 0.13f * (0.5f + 0.5f * std::cos(t * 2.f * kPi / 0.3f));
            for (int k = 0; k < 2; ++k) {
                const Pose c{armTurn(k, side(k) * -1.f), hp + fwd * 0.32f - up * 0.36f + side(k) * apart};   // (palm to palm)
                want[k] = {nlerp(want[k].q, c.q, std::min(1.f, ease * 2.f)), lerp(want[k].p, c.p, ease)};
                speed[k] = std::max(speed[k], 4.f);
            }
        }
    }
    if (wonMatch) {   // VICTORY POSES: each stance its own, or (0.3.26, the owner: "air guitar for example") one of two more
        const Vec3 hp = s.in.head.p;
        Pose vp[2] = {want[0], want[1]};
        // (THE WRISTS: every pose's hands turned as their arms have them, armTurn)
        if (s.botWinKind == 1) {
            // AIR GUITAR, as a guitar is played (0.3.26, the owner in the asset viewer, 2026-11-24: a fist jerking up
            // and down at its hip read as something else entirely: "we can't leave that like that"). The guitar slung
            // across it, its neck up and out to its left: the left hand high on the neck, palm to its face, sliding
            // along it, its fingers working the frets; the right hand an open pick hand.
            // THE STROKE (the owner, 2026-11-24: "the guitar should be a slow and exaggerated guitar stroke"): quick
            // strumming from the wrist is gone. Three slow strokes a bar, 1.8 s each: the hand raised out by its right
            // shoulder, swept down across the strings and on past its hip (0.6 s), left there while the chord rings,
            // then raised again round the outside; the third from over its head, the neck lifted for it. Its knees
            // sink into each one
            const Vec3 neck = normalize(up * 0.45f - right * 0.85f + fwd * 0.15f);
            const float kStroke = 1.8f;
            const float bar = std::fmod(now, 3.f * kStroke), ph = std::fmod(bar, kStroke) / kStroke;
            const bool big = bar >= 2.f * kStroke;   // (the third: from over its head)
            const float lead = big ? 0.22f : 0.f;                 // (the lift before it, as part of the stroke's time)
            const float downEnd = lead + 0.6f / kStroke, ringEnd = downEnd + (big ? 0.12f : 0.17f);
            auto ease = [](float t) { t = std::max(0.f, std::min(1.f, t)); return t * t * (3.f - 2.f * t); };
            const Vec3 top = hp + right * 0.30f + fwd * 0.06f + up * 0.20f;     // over its head, on its right
            const Vec3 high = hp + right * 0.30f + fwd * 0.22f - up * 0.05f;    // out by its right shoulder
            const Vec3 strings = hp + right * 0.07f + fwd * 0.16f - up * 0.42f; // the strings, over the guitar's body
            const Vec3 low = hp + right * 0.24f + fwd * 0.04f - up * 0.70f;     // past its hip, the arm long
            auto through = [](const Vec3* pt, int n, float u) {   // a smooth line through the points (Catmull-Rom)
                const float x = std::max(0.f, std::min(1.f, u)) * (float)(n - 1);
                const int i = std::min(n - 2, (int)x);
                const float t = x - (float)i;
                const Vec3& p0 = pt[std::max(0, i - 1)];
                const Vec3& p1 = pt[i];
                const Vec3& p2 = pt[i + 1];
                const Vec3& p3 = pt[std::min(n - 1, i + 2)];
                return (p1 * 2.f + (p2 - p0) * t + (p0 * 2.f - p1 * 5.f + p2 * 4.f - p3) * (t * t) +
                        (p1 * 3.f - p0 - p2 * 3.f + p3) * (t * t * t)) * 0.5f;
            };
            Vec3 pick;
            float sweep = 0.f;   // (0 raised .. 1 at the end of the stroke: the wrist leads, the knees sink)
            float hit = 0.f;     // (1 as the hand crosses the strings)
            if (ph < lead) {                 // (the third stroke: up over its head first)
                const float e = ease(ph / lead);
                pick = high + (top - high) * e + right * (0.06f * std::sin(e * kPi));
            } else if (ph < downEnd) {       // (the stroke)
                sweep = ease((ph - lead) / (downEnd - lead));
                if (big) { const Vec3 pt[4] = {top, high, strings, low}; pick = through(pt, 4, sweep); }
                else { const Vec3 pt[3] = {high, strings, low}; pick = through(pt, 3, sweep); }
                hit = std::sin(sweep * kPi);
                speed[1] = std::max(speed[1], big ? 4.5f : 3.f);
            } else if (ph < ringEnd) {       // (the chord rings: the hand left where the stroke ended)
                sweep = 1.f;
                pick = low;
            } else {                         // (raised again, round the outside)
                const float e = ease((ph - ringEnd) / (1.f - ringEnd));
                sweep = 1.f - e;
                pick = low + (high - low) * e + (right * 0.12f + fwd * 0.05f) * std::sin(e * kPi);
            }
            const float lift = big ? std::sin(std::min(1.f, ph / downEnd) * kPi) : 0.f;
            vp[0] = {armTurn(0, hp - s.botHand[0] + up * 0.25f),
                     hp - right * 0.40f + fwd * 0.22f - up * 0.10f + neck * (0.05f * std::sin(now * 1.7f)) + up * (0.07f * lift)};
            const Vec3 elbowOut = right * 0.8f - fwd * 0.5f - up * 0.1f;   // (the forearm lies across the guitar)
            vp[1] = {armTurn(1, fwd * -1.f - up * 0.3f, -0.3f + 0.5f * sweep, &elbowOut), pick};
            bodyWant.y -= 0.02f + 0.05f * std::max(hit, ph >= downEnd && ph < ringEnd ? 0.6f : 0.f);   // (its knees into the stroke)
        } else if (s.botWinKind == 2) {   // RAISE THE ROOF: elbows bent, hands by its head, pushed up over it and back
            // (0.3.26, the owner in the asset viewer: arms held up, moving 10 cm at the top of its reach, looked like
            // the other arms-up poses; now from its head to over it, its knees bouncing with each push; the palms tipped
            // back to the roof as far as a wrist goes)
            const float push = std::fabs(std::sin(now * 4.f));
            for (int h = 0; h < 2; ++h)
                vp[h] = {armTurn(h, fwd, -0.45f), hp + up * (0.02f + 0.30f * push) + side(h) * 0.30f - fwd * 0.04f};
            bodyWant.y -= 0.05f * (1.f - push);
        } else if (s.botWinKind == 3) {
            // THE ROPE (0.3.27; the owner, 2026-11-27: "I want the bot to pull out a jump rope and do some training for
            // the win animation"; "copy our big circles"): the owner's and astrobleem's own turn of the rope, recorded in
            // the builder (the MOTION LOG): big circles from the shoulders, the hands down in front, back along the
            // bottom, up behind and over the top, a jump a turn while the rope goes under. Two winners turn their
            // ropes out of step
            const RopeKey k = ropeAt(now * kRopeRate + 0.37f * (float)p);
            // (the wrists as its own arms have them, the palms turned as theirs were: their grips' angles on a bot's
            // shorter arms bent its wrists past 60 degrees a sixth of each turn; the owner, 2026-11-27: "the arms part")
            const Quat gl = ropeGrip(k.Lf, k.Lu, right, up, fwd), gr = ropeGrip(k.Rf, k.Ru, right, up, fwd);
            // (its hands out wider as they pass behind it, by up to ropeBackOut: an avatar's back is broader than a
            // person's, its arms went into it there and were swung out of it up to its shoulders, its elbows lifted
            // like wings once a turn; the owner's video from the far end, 2026-11-27)
            auto at = [&](const float* P, float sd) {
                const float b = clampf((-P[2] - 0.15f) / 0.15f, 0.f, 1.f);
                return hp + right * (P[0] + sd * tun.ropeBackOut * b * b * (3.f - 2.f * b)) + up * P[1] + fwd * P[2];
            };
            vp[0] = {tun.ropeOwnWrists ? armTurn(0, gl.rotate({1, 0, 0})) : gl, at(k.L, -1.f)};
            vp[1] = {tun.ropeOwnWrists ? armTurn(1, gr.rotate({-1, 0, 0})) : gr, at(k.R, 1.f)};
            for (int h = 0; h < 2; ++h) speed[h] = std::max(speed[h], 6.f);
            bodyWant = Vec3{0, k.lift, 0};   // (stood up tall, a jump a turn)
        } else switch (s.botStance) {
        case STANCE_BOXER:   // flexing: fists by its ears, elbows out, the wrists curled in
            for (int h = 0; h < 2; ++h)
                vp[h] = {armTurn(h, side(h) * -1.f, 0.4f), hp + side(h) * 0.30f + up * (0.02f + 0.03f * std::sin(now * 4.f)) - fwd * 0.10f};
            break;
        case STANCE_KARATE:   // a bow (botBow), its fist in the other palm
            vp[1] = {armTurn(1, up * -1.f), hp + fwd * 0.30f - up * 0.34f + right * 0.05f};
            vp[0] = {armTurn(0, right), hp + fwd * 0.30f - up * 0.32f - right * 0.07f};
            break;
        case STANCE_MONKEY:   // jumping, its arms up
            bodyWant.y = -st.crouch + 0.2f * std::fabs(std::sin(now * 4.5f));
            for (int h = 0; h < 2; ++h) vp[h] = {armTurn(h, fwd), hp + up * 0.38f + side(h) * 0.25f - fwd * 0.06f};
            break;
        case STANCE_KITTEN: {   // a big wave: one open hand high over its shoulder, swung side to side from the elbow
            // (0.3.26, the owner in the asset viewer, 2026-11-24: its two fists waggling by its face, "waving its
            // paws", were "weird and not very obvious what it is doing and again is suggestive". A wave is a wave)
            const int w = !handBusy(1) && !(b.state == BallState::Held && b.heldHand == 1) ? 1 : 0, o = 1 - w;
            const float a = 0.55f * std::sin(now * 5.5f);
            vp[w] = {armTurn(w, fwd), hp + side(w) * 0.30f - up * 0.06f - fwd * 0.04f + (side(w) * std::sin(a) + up * std::cos(a)) * 0.30f};
            vp[o] = {armTurn(o, side(o) * -1.f), hp + side(o) * 0.27f - up * 0.58f + fwd * 0.04f};   // (the other at its side)
            bodyWant.y -= 0.03f * std::fabs(std::sin(now * 2.75f));   // (a happy bounce)
            break;
        }
        default:   // RELAXED (and MANTIS): both arms raised
            for (int h = 0; h < 2; ++h) vp[h] = {armTurn(h, fwd - side(h) * 0.3f), hp + up * 0.42f + side(h) * 0.30f - fwd * 0.05f};
            break;
        }
        for (int h = 0; h < 2; ++h)   // (a ball still in its hand goes up with it: no play now)
            if (!handBusy(h)) { want[h] = vp[h]; speed[h] = std::max(speed[h], 2.5f); }
    }
    bool threatened = false;
    float turnWant = 0.f;
    for (const PlayerState::BotRead* r : reads) {
        // (no throw while a ball comes at it: a wind-up could swing its shield into it. Four players: only an attack that
        // reaches it within a second, or there would always be one on its way and the bot would hardly ever throw)
        threatened |= r->mode != 0 && (np == 2 || (r->mode == 1 && r->hitT >= 0 && r->hitT - now < 1.0f));
        if ((r->plan == BOT_SHIELD || r->plan == BOT_KNUCKLE || r->plan == BOT_CATCH) && !(r->plan == BOT_CATCH && r->homingWait))
            want[r->hand] = {r->gripQ, r->grip};
        // BOT STYLES, BASIC's brawler (the better levels): a knuckle block punched through, the fist cocked 15 cm back
        // and driven through the ball's way over its last tenth of a second (the punch sends it back faster)
        if (r->plan == BOT_KNUCKLE && brawler() && sk.planShots && r->hitT >= 0) {
            const float to = r->hitT - now;
            const float off = to > 0.08f ? -0.15f : -0.15f + (0.08f - to) * 2.1f;
            want[r->hand].p = r->grip + r->gripQ.rotate({0, 0, -1}) * clampf(off, -0.15f, 0.06f);
        }
        if (r->mode && r->plan != BOT_CATCH && (r == reads[0] || !reads[0]->mode)) bodyWant = r->body;   // (still while it watches; or its dodge)
        if (r->mode && (r->plan == BOT_SHIELD || r->plan == BOT_KNUCKLE)) turnWant = r->turn;   // (PIVOT AND REACH)
        // (and a ball coming that it dodges, or leaves to its guard: a dodge turns the shoulder on the ball's side away,
        // 20 degrees; a ball left to its guard, its chest and guard turned toward it, at most 20 degrees. For the ball
        // read 1.5 s ahead, passing within 1.5 m)
        if (r->mode == 1 && (r->plan == BOT_DODGE || r->plan == BOT_NONE) && (r == reads[0] || !reads[0]->mode)) {
            // (a dodge's side from where its head is going, steady all the way: from where it is, a ball at its face
            // read a hair to one side, then the other, and swung its chest from one way to the other)
            const Vec3 from = r->plan == BOT_DODGE ? stand + r->body : s.in.head.p;
            float best = 2.25f;
            Vec3 at{0, 0, 0};
            for (const BallPathPt& x : r->path)
                if (x.t >= now && x.t < now + 1.5f) {
                    const float d2 = length2(x.pos - from);
                    if (d2 < best) { best = d2; at = x.pos; }
                }
            if (best < 2.25f) {
                const Vec3 loc = q.conj().rotate(at - from);
                const float az = std::atan2(-loc.x, -loc.z);   // (+: on its left)
                turnWant = r->plan == BOT_DODGE ? (az > 0 ? 0.35f : -0.35f) : clampf(0.6f * az, -0.35f, 0.35f);
            }
        }
    }
    if (octagon()) threatened |= botFireDodge(p, sk, right, bodyWant);   // (FIREBALL BLITZ: out of the fireballs' way)
    // while it watches a ball, the hands it isn't using keep their place (from its head, so a dodge carries them):
    // what its tryouts assumed (a hand still moving could swing a shield into the ball)
    bool watching = false;
    Vec3 carried[2] = {{0, 0, 0}, {0, 0, 0}};   // (from its head: placed once the body has moved this step)
    for (int h = 0; h < 2; ++h) carried[h].y = 1e9f;
    for (const PlayerState::BotRead* r : reads) {
        if (!r->mode || watching) continue;
        watching = true;
        for (int h = 0; h < 2; ++h)
            if (!handBusy(h)) {
                want[h] = (r->plan == BOT_DODGE || r->plan == BOT_NONE) && r->tuck == h ? botTuck(p, h, s.in.head.p) : Pose{r->relQ[h], s.in.head.p + r->rel[h]};
                carried[h] = want[h].p - s.in.head.p;
            }
    }
    // its ball off the spawner, with the nearer free hand (four players: unless an attack reaches it within a second;
    // there is nearly always a ball to watch)
    bool soon = false;
    for (const PlayerState::BotRead* r : reads) soon |= r->mode == 1 && r->hitT >= 0 && r->hitT - now < 1.0f;
    if (match == MatchState::InProgress && b.state == BallState::Idle && (np == 2 ? !watching : !soon)) {
        int h = -1;
        float bd = 1e9f;
        for (int k = 0; k < 2; ++k) {
            const float d = length(botShoulder(p, k) - b.pos);
            if (!handBusy(k) && d < bd) { bd = d; h = k; }
        }
        if (s.coach.on && !handBusy(s.coach.hand)) h = s.coach.hand;
        if (h >= 0) {
            want[h] = {restQ, b.pos - restQ.rotate(launcherLocal(h))};
            if (length(launcherPoint(p, h) - b.pos) < 0.25f) {
                b.state = BallState::Held; b.heldHand = h; b.vel = {};
                emit(EventType::Grab, p, h, b.pos);
                s.botTimer = botHoldTime(sk);   // (four players, BASIC's brawler: quicker)
                s.botThrow = 0; s.botShotsTried = 0; s.botShotScore = -1e9f;
                s.botShapeFirst = !pl[botAim(p)].isBot && (momentHash(now, p, 0x5ba9e) % 1000u) < (uint32_t)(sk.shaped * 1000.f);
                {
                    const uint32_t k = momentHash(now, p, 0x1ce11) % 100u;
                    s.botPrefKind = k < 35 ? 0 : k < 70 ? 1 : k < 85 ? 2 : 3;
                }
                if (sk.hunts) botChooseIntent(p, sk);
            }
        }
    }
    // a throw: wind up behind the shoulder, swing through at a throw's hand speed, let go
    const bool holding = b.state == BallState::Held;
    if (!holding || match != MatchState::InProgress) s.botSlap = false;
    for (const PlayerState::BotRead* r : reads)   // (but not with a ball on its way into it: its shield goes with the ball)
        if (r->mode == 1 && (r->hitT >= 0 || r->plan != BOT_NONE)) s.botSlap = false;
    if (!holding || (threatened && !s.botSlap) || match != MatchState::InProgress) s.botThrow = 0;   // (a slap shot goes on)
    if (holding && !shieldCharged(b) && !s.coach.on) s.botTimer = std::min(s.botTimer, 0.35f);   // recharge by throwing
    if (holding && (!threatened || s.botSlap) && match == MatchState::InProgress) {
        const int h = b.heldHand;
        if (s.botThrow == 0 && s.coach.on) {   // a coach: the throw it is told, when it is told
            if (s.coach.fire) {
                s.coach.fire = false;
                s.botShotDir = normalize(s.coach.dir);
                s.botShotSpin = s.coach.spin;
                s.botThrow = 1;
                s.botThrowT = now;
            }
        } else if (s.botThrow == 0) {
            // one try a step while it waits (not in a step its reads already spent tryouts in)
            if (sk.planShots && !octagon() && s.botShotsTried < 12 && botTriesLeft == kBotTriesPerStep) botPlanShot(p, sk);
            // the best keep their ball (their shield) while the opponent can throw, unless their shot clock runs low
            const Ball& ob = pl[opp].ball;
            const bool patient = sk.guardsStrikes && tun.shields && !tun.knuckleGuards() && shieldCharged(b) &&
                                 (ob.state == BallState::Held || ob.state == BallState::Idle) && s.shotClock > 3.f &&
                                 s.botTimer > -4.f && (np == 2 && tun.useShotClock || s.botStall < 7.f);
            // (no shot clock running: 7 s of them holding theirs at most. Its taunts put its timer back each time, and it
            // waited for ever; no option of ours turns the clock off, the ReGenerator's bot plays without, 2026-12-23)
            // BOT STYLES, ADVANCED's duellist (the hunting levels): you without a shield (your ball away from you, or
            // uncharged): it throws now, at you (its shot tried out afresh for that)
            const bool exposed = duelist() && sk.hunts && tun.shields &&
                                 (ob.state == BallState::Flying || ob.state == BallState::Returning || ob.state == BallState::Spawning ||
                                  ob.state == BallState::Dead || !shieldCharged(ob));
            if (exposed && !s.botPounce) {
                s.botPounce = true;
                s.botIntent = 1;
                s.botShotsTried = 0; s.botShotScore = -1e9f;
                s.botTimer = std::min(s.botTimer, 0.15f);
            } else if (!exposed) {
                s.botPounce = false;
            }
            if (s.botTimer <= 0 && (!patient || s.botPounce)) {   // (the duellist doesn't wait on a player without a shield)
                if (octagon()) {   // a fireball: tried out against its target as it would hop
                    s.botShotDir = botFireAim(p, h, sk, s.botShotSpin);
                } else if (sk.hunts && s.botShotScore <= 0) {   // (the plan's own aim, straight)
                    Vec3 spin;
                    s.botShotDir = normalize(botHuntAim(p, HUNT_STRAIGHT, 0, spin, sk.aimError) - (botShoulder(p, h) + fwd * 0.45f));
                    s.botShotSpin = spin;
                } else if (!(sk.planShots && s.botShotScore > 0) && !pl[opp].isBot) {   // at a person: at the chest, off a
                    // side wall, or curved (SPEKKIOCT, 2026-12-01: off the walls and curved as often as people throw them).
                    // This ball's share (botShapeFirst): a bank aimed at the player's mirror in the wall or a curve aimed
                    // out to the side and spun to bend back in (35 % each), as the hunting levels' are; off the floor or a
                    // lob off the ceiling (15 % each; the owner, 2026-12-01: "ceiling lobs or floor bounces too"). Before
                    // (as at a bot, below): 30 % aimed 3 m to the side, which AIM ASSIST turned back toward the player,
                    // and 28 % spun at the chest, bending away: neither scored
                    const Vec3 rel = botShoulder(p, h) + fwd * 0.45f;
                    Vec3 target = chestPoint(opp) + Vec3{rnd() - 0.5f, rnd() - 0.5f, rnd() - 0.5f} * sk.aimError;
                    s.botShotSpin = {};
                    const float way = rnd() < 0.5f ? -1.f : 1.f;
                    const float pick = !s.botShapeFirst ? 1.f : s.botPrefKind == 0 ? 0.2f : s.botPrefKind == 1 ? 0.5f : s.botPrefKind == 2 ? 0.8f : 0.9f;
                    s.botShotBank = pick < 0.35f || (pick >= 0.70f && pick < 1.f);   // (off a wall, the floor or the ceiling)
                    const bool classic = np == 2 && !tun.experimental;
                    if (pick < 0.35f) {   // off a side wall (four players: to one side of the line to them)
                        if (classic) target.z = 2.f * way * (kSideWall - 0.1f) - target.z;
                        else target += normalize(cross(kUp, target - rel)) * (way * 3.0f);
                    } else if (pick >= 0.85f && pick < 1.f && classic) {   // a lob off the ceiling
                        target.y = 2.f * (kClassicCeiling - tun.projectileRadius) - target.y;
                    } else if (pick >= 0.70f && pick < 1.f) {   // off the floor
                        target.y = 2.f * tun.projectileRadius - target.y;
                    } else if (s.botShapeFirst) {   // curved: out to one side, bending back in
                        const Vec3 across = np == 2 ? Vec3{0, 0, 1} : normalize(cross(kUp, target - rel));
                        const Vec3 v = normalize(target - rel);
                        s.botShotSpin = kUp * (way * lerpf(15.f, 24.f, rnd()) * (dot(cross(kUp, v), across) >= 0 ? 1.f : -1.f));
                        target -= across * (way * lerpf(0.8f, 1.3f, rnd()));
                    }
                    s.botShotDir = normalize(target - rel);
                } else if (!(sk.planShots && s.botShotScore > 0)) {   // at a bot: at the chest, off the side wall, or curved
                    const Vec3 rel = botShoulder(p, h) + fwd * 0.45f;
                    Vec3 target = chestPoint(opp) + Vec3{rnd() - 0.5f, rnd() - 0.5f, rnd() - 0.5f} * sk.aimError;
                    s.botShotSpin = {};
                    s.botShotBank = false;
                    if (rnd() < 0.3f) {   // off a side wall (four players: to one side of the line to them)
                        const float sw = (rnd() < 0.5f ? -1.f : 1.f) * 3.0f;
                        if (np == 2) target.z += sw; else target += normalize(cross(kUp, target - rel)) * sw;
                    }
                    else if (rnd() < 0.4f) s.botShotSpin = kUp * ((rnd() < 0.5f ? -1.f : 1.f) * lerpf(12.f, 28.f, rnd()));
                    s.botShotDir = normalize(target - rel);
                } else {   // the planned throw, made as well as it can
                    s.botShotDir = normalize(s.botShotDir + Vec3{rnd() - 0.5f, rnd() - 0.5f, rnd() - 0.5f} * (sk.aimError * 0.1f));
                }
                s.botThrow = 1;
                s.botThrowT = now;
            }
        }
        // the throwing hand turns as a person's does through a throw (the owner, 2026-11-19: "the way the bots arms look
        // during throws is awful ... very unnatural", worst in FIREBALL BLITZ): it kept its guard's turn all the way, so
        // up behind the shoulder, and swung at someone off to the side (in the octagon it faces the centre), the forearm
        // twisted round. Now it points along the throw (toward who it throws at), tipped up as it is drawn back and
        // level as it comes through
        auto throwQ = [&](float pitchDeg) {
            Vec3 d{s.botShotDir.x, 0, s.botShotDir.z};
            d = length2(d) > 1e-6f ? normalize(d) : fwd;
            return Quat::axisAngle(kUp, std::atan2(-d.x, -d.z)) * Quat::axisAngle({1, 0, 0}, deg2rad(pitchDeg));
        };
        if (s.botThrow == 1) {   // wind up (a coach: always as long, so its throws leave when they are planned to)
            want[h].p = botShoulder(p, h) + Vec3{0, 0.12f, 0} - fwd * 0.22f + side(h) * 0.06f;
            turnQ[h] = throwQ(35.f);
            turned[h] = true;
            if (s.coach.on ? now - s.botThrowT >= 0.45f - 1e-4f : length(s.botHand[h] - want[h].p) < 0.06f || now - s.botThrowT > 0.6f) {
                s.botThrow = 2; s.botThrowT = now;
            }
        } else if (s.botThrow == 2) {   // the swing, forward along the throw
            if (s.botSlap && sk.hunts && s.botStyle != HUNT_STRAIGHT && !threatened && s.botShotsTried < 8 && botTriesLeft == kBotTriesPerStep)
                botPlanShot(p, sk);   // (a slap shot's shape, one try a step)
            Vec3 flat = s.botShotDir;
            flat.y *= 0.3f;
            want[h].p = botShoulder(p, h) + normalize(flat) * 0.50f;
            turnQ[h] = throwQ(-5.f);
            turned[h] = true;
            speed[h] = s.coach.on ? std::max(2.f, s.coach.speed / 2.2f) : sk.throwHand;
            if (s.coach.on ? now - s.botThrowT >= 0.25f - 1e-4f : length(s.botHand[h] - want[h].p) < 0.15f || now - s.botThrowT > 0.4f) {
                b.pos = launcherPoint(p, h);
                if (s.coach.on) {   // (the direction as it is now: a coach throwing at you aims where you are)
                    b.pos = s.coach.from;
                    launch(p, h, normalize(s.coach.dir), s.coach.speed, s.coach.spin, false);
                }
                else {   // (at a person, AIM ASSIST for the straight ones only: it turned a bank back toward the player)
                    const bool shaped = !pl[botAim(p)].isBot && (length2(s.botShotSpin) > 1.f || s.botShotBank);
                    launch(p, h, s.botShotDir, throwSpeedFromHandSpeed(sk.throwHand, p), s.botShotSpin, !sk.hunts && !shaped);
                }
                if (sk.hunts && s.botIntent == 0) s.botStrikeSide = -s.botStrikeSide;   // (the next strike: the other side)
                s.botThrow = 0;
                s.botSlap = false;
                s.botPounce = false;
                s.botTimer = botHoldTime(sk);   // (four players, BASIC's brawler: quicker)
                s.botShotsTried = 0;
                s.botShotScore = -1e9f;
                if (np == 4) s.botTarget = botPickTarget(p);   // (four players: someone, maybe someone else, next)
            }
        }
    }
    // move: the body (within a person's step, lean and duck), then each hand (never beyond its reach)
    approach(s.botBody, s.botBodyVel, bodyWant, roping ? std::max(sk.bodySpeed, 3.f) : sk.bodySpeed,
             roping ? std::max(sk.bodyAccel, 40.f) : sk.bodyAccel, dt);
    {   // its shoulders into a block and back (PIVOT AND REACH): about as quick as its body moves, ROOKIE 1.3 rad a
        // second, UNBEATABLE 4
        const float rate = 4.f * sk.bodySpeed / 3.f * dt;
        s.botTurn += clampf(turnWant - s.botTurn, -rate, rate);
    }
    {
        const Vec3 R = tun.botBodyRange;
        const float lat = clampf(dot(s.botBody, right), -R.x, R.x), fw = clampf(dot(s.botBody, fwd), -0.15f, R.z);
        const Vec3 o = right * lat + fwd * fw + Vec3{0, clampf(s.botBody.y, -R.y, roping ? 0.25f : 0.05f), 0};
        if (length2(o - s.botBody) > 1e-10f) s.botBodyVel = {};   // (at the edge of where it can go)
        s.botBody = o;
    }
    {   // its glances (BOT IDLE MOTION): a ball coming, its eyes on it; at ease, about the room (drawn and sent only)
        Vec3 at = s.in.head.p + fwd * 4.f;
        float nearest = 1e9f;
        for (int o = 0; o < np; ++o) {   // (busy: the nearest ball in flight)
            const Ball& ob = pl[o].ball;
            if (s.botIdle > 0.5f || (ob.state != BallState::Flying && ob.state != BallState::Returning)) continue;
            const float d = length(ob.pos - s.in.head.p);
            if (d < nearest) { nearest = d; at = ob.pos; }
        }
        if (s.botIdle > 0.5f) {
            const Vec3 them = pl[opp].in.head.p;
            // (THE WRISTS: the chest turns with the head, and a pose made for a body facing ahead was twisted 30 degrees
            // by a glance to one side: celebrating, it looks up the middle of the stands, or at them)
            if (wonMatch || (s.botCheer > 0 && cheerKind == 2)) at = them;   // (its win, or pointing at them: its eyes on them)
            else if (s.botCheer > 0) at = s.in.head.p + fwd * 3.f + up * 2.5f + right * ((p & 1) ? 0.4f : -0.4f);   // (the stands)
            else if (s.botStall > 1.f) at = lerp(them, pl[opp].ball.pos, 0.5f);   // (them and the ball they hold)
            else {   // (now and then: the one it aims at, the stands, back to the middle)
                const uint32_t seg = (uint32_t)std::max(0.f, (now + rhythm * 2.f) / 3.5f) * 2654435761u + (uint32_t)p * 40503u;
                const int pick = (int)((seg >> 13) % 6u);
                if (pick == 2 || pick == 3) at = them;
                else if (pick == 4) at = s.in.head.p + fwd * 6.f + up * 3.f + right * (((seg >> 7) & 1) ? 4.f : -4.f);
            }
        }
        // (from the way it faces, not its bow: KARATE's stays a bow; turned into a block, from there)
        const Vec3 d = (q * Quat::axisAngle(kUp, s.botTurn)).conj().rotate(at - s.in.head.p);
        const float yaw = clampf(std::atan2(-d.x, -d.z), -0.7f, 0.7f);
        const float pitch = clampf(std::atan2(d.y, std::sqrt(d.x * d.x + d.z * d.z)), -0.45f, 0.5f);
        // (none for a coach; KARATE's eyes down as it bows)
        const Quat look = (still && !wonMatch) || (ownPose && s.botStance == STANCE_KARATE) ? Quat{} : Quat::axisAngle(kUp, yaw) * Quat::axisAngle({1, 0, 0}, pitch);
        s.botLook = nlerp(s.botLook, look, std::min(1.f, dt * (s.botIdle > 0.5f ? 3.f : 8.f)));
    }
    s.in.head = headAt();
    int bump = -1;   // the fist bump (owner, 2026-10-28): one offers a fist in its ring, the other meets it there
    bool bumpClosed = false;
    if (meet && !meetBumped) {
        int oh = -1;
        float ox = 9.f;
        for (int k = 0; k < 2; ++k)
            if (pl[opp].in.hand[k].tracked && std::fabs(pl[opp].in.hand[k].grip.p.x) < ox) { ox = std::fabs(pl[opp].in.hand[k].grip.p.x); oh = k; }
        int lit = -1;   // their fist offered in their ring
        for (int k = 0; k < 2; ++k) if (meetLit(opp, k)) lit = k;
        if (lit >= 0) oh = lit;
        if (oh >= 0) {   // the nearer fist; a fist straight in front keeps the hand it has (no switching back and forth)
            const float across = dot(pl[opp].in.hand[oh].grip.p - s.in.head.p, right);
            if (std::fabs(across) > 0.08f) s.botBumpHand = across > 0 ? 1 : 0;
        }
        bump = s.botBumpHand;
        const Quat fq = q;   // the fist level, knuckles to the front
        const float waited = tun.meetTime - stateTimer;
        Vec3 at;
        if (lit >= 0 && meetLitT[opp] >= 0 && now - meetLitT[opp] > sk.reaction + 0.15f) {   // they offer: meet it, there
            at = pl[opp].in.hand[lit].grip.transform(tun.fistFront) - fq.rotate(tun.fistFront);
            bumpClosed = true;
        } else if (waited > 1.5f + sk.reaction) {   // nobody has offered (or not yet seen): it offers, its fist still in its ring
            at = meetRing(p) + fwd * 0.03f - fq.rotate(tun.fistFront);
            bumpClosed = true;
        } else {   // ready: the hand low in front, by its body
            at = s.in.head.p + fwd * 0.10f - Vec3{0, 0.55f, 0} + side(bump) * 0.15f;   // (outside its ring)
        }
        want[bump] = {fq, at};
        speed[bump] = std::min(speed[bump], 1.6f);   // a calm reach, not a punch
        carried[bump].y = 1e9f;
    }
    for (int h = 0; h < 2; ++h)   // the hands it holds still go with the body (in step with it, as its tryouts have them)
        if (carried[h].y < 1e8f) want[h].p = s.in.head.p + carried[h];
    for (int h = 0; h < 2; ++h) {
        approachCalm(s.botHand[h], s.botHandVel[h], botInReach(p, h, want[h]), speed[h],
                     tun.botHandAccel * (speed[h] > sk.handSpeed ? 2.f : 1.f), dt, kBotHandCalm);
        s.botPhysQ[h] = nlerp(s.botPhysQ[h], want[h].q, std::min(1.f, dt * 18.f));
        s.botHandQ[h] = nlerp(s.botHandQ[h], turned[h] ? turnQ[h] : want[h].q, std::min(1.f, dt * 18.f));
        s.botHand[h] = botInReach(p, h, {s.botPhysQ[h], s.botHand[h]});   // (an arm comes along with the body)
        HandInput& hi = s.in.hand[h];
        hi.grip = {s.botHandQ[h], s.botHand[h]};
        hi.trigger = (b.state == BallState::Held && b.heldHand == h) || (h == bump && bumpClosed) ? 1.f : 0.f;   // (a fist for the bump)
        // (BOT IDLE MOTION, drawn only: a bot's trigger changes no rule: a fist pumped or posed, a beckon's fingers)
        if (hi.trigger < 0.5f && freeHand(h)) {
            if (wonMatch && s.botWinKind == 1)   // (AIR GUITAR: a pick held loosely, the fingers on the frets working)
                hi.trigger = h == 1 ? 0.5f : 0.55f + 0.3f * std::sin(now * 9.f);
            else if (wonMatch && s.botWinKind == 2) hi.trigger = 0.f;                // (RAISE THE ROOF: open hands)
            else if (wonMatch) hi.trigger = s.botStance == STANCE_KITTEN ? 0.f : 1.f;   // (KITTEN: an open hand, waving)
            else if (s.botCheer > 0) hi.trigger = cheerKind == 3 ? 0.f : cheerKind == 2 ? 0.7f : 1.f;   // (a clap open, a point)
            else if (s.botTaunt > 0.3f && s.botStall < 7.f) hi.trigger = 0.5f + 0.5f * std::sin(now * 7.f);   // (the beckon's fingers)
            else if (s.botTaunt > 0.3f && tauntFists) hi.trigger = 1.f;
        }
    }
    // the slap shot's shape, planned while its ball comes back to it (owner, 2026-11-02: CHAMPION threw only straight
    // balls: a slap gave it a frame or two to try a curve or a bank, and it nearly never found one in time)
    if (sk.hunts && !octagon() && !s.coach.on && match == MatchState::InProgress && !holding &&
        (b.state == BallState::Flying || b.state == BallState::Returning) && s.botRead[1].plan == BOT_CATCH && s.botRead[1].hand >= 0 &&
        !threatened && botTriesLeft == kBotTriesPerStep) {   // (not while a ball comes at it: its defence comes first)
        if (!s.botPre) { botChooseIntent(p, sk); s.botPre = true; s.botShotsTried = 0; s.botShotScore = 0.f; }
        if (s.botStyle != HUNT_STRAIGHT && s.botShotsTried < 8) botPlanShot(p, sk, s.botRead[1].hand);
    }
    if (holding) s.botPre = false;
    // a catch: its own ball, in its catcher
    const PlayerState::BotRead& c = s.botRead[1];
    if (c.plan == BOT_CATCH && (b.state == BallState::Flying || b.state == BallState::Returning)) {   // (its own, whoever touched it)
        s.in.hand[c.hand].trigger = 1;
        // (the ball's way this step, not only where it is: a fast ball sent back at it covers 20-30 cm a step and could
        // pass the hand between two looks, as shields and knuckle guards check its whole path; four players: as they were)
        const Vec3 cp = catcherPoint(p, c.hand), seg = twoPlayerRoom() ? b.vel * lastDt : Vec3{};
        const float su = clampf(dot(cp - b.pos, seg) / std::max(1e-6f, dot(seg, seg)), 0.f, 1.f);
        if (length(b.pos + seg * su - cp) < tun.catchHalfHeight + ballRadius(p)) {
            b.state = BallState::Held; b.heldHand = c.hand; b.vel = {}; b.spin = {};
            emit(EventType::Caught, p, c.hand, b.pos);
            s.botTimer = botHoldTime(sk);   // (four players, BASIC's brawler: quicker)
            const bool pre = s.botPre && s.botShotScore > 0;   // (a shape found while it came back)
            const Vec3 preDir = s.botShotDir, preSpin = s.botShotSpin;
            s.botThrow = 0; s.botShotsTried = 0; s.botShotScore = -1e9f;
            // the slap shot (owner, 2026-10-29): caught on the swing and sent straight back, no hold, no wind-up
            if (sk.hunts && !s.botPre) botChooseIntent(p, sk);
            s.botPre = false;
            if (!s.coach.on && match == MatchState::InProgress && sk.slap > 0.f && rnd() < sk.slap && sk.hunts) {   // (by the plan)
                const Vec3 from = launcherPoint(p, c.hand);
                Vec3 spin;
                // (straight to start with; its shape, curved or off a wall, tried out during the swing: a shot that lands
                // replaces it, testers 2026-10-30: its slaps were always straight)
                s.botShotDir = normalize(botHuntAim(p, HUNT_STRAIGHT, 0, spin, sk.aimError) - from);
                s.botShotSpin = spin;
                s.botShotsTried = 0;
                s.botShotScore = 0.f;
                if (pre) { s.botShotDir = preDir; s.botShotSpin = preSpin; s.botShotsTried = 8; s.botShotScore = 1.f; }   // (planned)
                s.botThrow = 2;
                s.botThrowT = now;
                s.botSlap = true;
            } else if (!s.coach.on && match == MatchState::InProgress && sk.slap > 0.f && rnd() < sk.slap) {   // (its shot chosen as its throws are)
                const Vec3 from = launcherPoint(p, c.hand);
                Vec3 to = chestPoint(opp) + Vec3{rnd() - 0.5f, rnd() - 0.5f, rnd() - 0.5f} * sk.aimError;
                s.botShotSpin = {};
                if (rnd() < 0.3f) {   // off a side wall
                    const float sw = (rnd() < 0.5f ? -1.f : 1.f) * 3.0f;
                    if (np == 2) to.z += sw; else to += normalize(cross(kUp, to - from)) * sw;
                } else if (rnd() < 0.6f) {
                    s.botShotSpin = kUp * ((rnd() < 0.5f ? -1.f : 1.f) * lerpf(12.f, 28.f, rnd()));
                }
                s.botShotDir = normalize(to - from);
                s.botThrow = 2;
                s.botThrowT = now;
                s.botSlap = true;
            }
        }
    }
}

void Game::resumeAfterHandoff() {
    for (int p = 0; p < np; ++p) {
        for (int k = 0; k < kMaxFire; ++k) fizzle(p, k, false);
        if (pl[p].ball.state == BallState::Held) continue;
        if (octagon() && !alive(p)) { parkBall(p); continue; }
        spawnBall(p);
        if (octagon()) pl[p].ball.pos = idlePoint(p);
    }
    if (match == MatchState::InProgress) {   // (the countdown leaves the score, the clock and the round alone)
        match = MatchState::Countdown;
        stateTimer = tun.countdown;
    }
}

void Game::startCountdown() {
    if (octagon()) {   // FIREBALL BLITZ: the players who are here (practice: as many as asked) start, spread round the ring
        uint8_t m = 0;
        for (int p = 0; p < np; ++p) if (pl[p].in.headTracked && p < std::max(2, std::min(np, octCap))) m |= (uint8_t)(1u << p);
        startMask = ringMask = m;
        for (int p = 0; p < np; ++p) {
            pl[p].health = ((m >> p) & 1) ? maxHealth(p) : 0;   // (3 v 1: THE ONE three times HEALTH)
            if (!((m >> p) & 1)) parkBall(p);
        }
        layoutRing(ringMask);
        for (int p = 0; p < np; ++p) if ((m >> p) & 1) { spawnBall(p); pl[p].ball.pos = idlePoint(p); }
    }
    match = MatchState::Countdown;
    stateTimer = tun.countdown;
    round = 1;
    roundClock = tun.advanced ? tun.advancedRoundTime : tun.basicMatchTime;
    overtime = false;
    emit(EventType::Countdown, -1, -1, {}, tun.countdown);
}

void Game::stepMatch(float dt) {
    switch (match) {
    case MatchState::WaitingForPlayers: {
        bool all = true;
        for (int p = 0; p < np; ++p) all &= pl[p].in.headTracked;
        bool ready = true;   // READY UP: every person in the tank said so (a bot always has)
        if (tun.readyUp) for (int p = 0; p < np; ++p) ready &= pl[p].isBot || !pl[p].in.headTracked || pl[p].ready;
        if (octagon()) {   // (FIREBALL BLITZ: everyone asked for, or two or more for a moment: an empty place sits out)
            int here = 0;
            bool asked = true;
            for (int p = 0; p < np; ++p) {
                here += pl[p].in.headTracked;
                if (p < octCap) asked &= pl[p].in.headTracked;
            }
            stateTimer = here >= 2 ? stateTimer + dt : 0.f;
            all = here >= 2 && (asked || stateTimer > 1.5f || tun.readyUp);
        }
        if (all && ready) {
            // two people meet in the centre first; a person and the bot too when asked (practice); two bots never;
            // four players never (the centre is far from every corner)
            if (np == 2 && (pl[0].isBot != pl[1].isBot ? tun.botMeet : !pl[0].isBot) && tun.meetTime > 0) {
                match = MatchState::Meet;
                stateTimer = tun.meetTime;
            } else {
                startCountdown();
            }
        }
        break;
    }
    case MatchState::Meet: {
        stateTimer -= dt;
        bool bump = false;
        Vec3 at;
        float best = 9.f;
        auto closed = [](const HandInput& x) { return x.trigger > 0.5f || x.squeeze > 0.5f; };   // a fist
        bool offered[2];
        for (int p = 0; p < 2; ++p) {   // a fist lit in its ring: offered once it has been there meetOfferTime
            const bool lit = meetLit(p, 0) || meetLit(p, 1);
            if (!lit) meetLitT[p] = -1;
            else if (meetLitT[p] < 0) meetLitT[p] = now;
            offered[p] = meetLitT[p] >= 0 && now - meetLitT[p] >= tun.meetOfferTime;
        }
        for (int h0 = 0; h0 < 2; ++h0)
            for (int h1 = 0; h1 < 2; ++h1) {
                const HandInput& a = pl[0].in.hand[h0];
                const HandInput& b = pl[1].in.hand[h1];
                if (!a.tracked || !b.tracked) continue;
                const float gap = fistGap(0, h0, 1, h1);
                best = std::min(best, gap);
                // either fist closed is enough: in the headset the two triggers were rarely held at the same moment
                // (log 2026-10-17: fists 1-3 cm apart with triggers 1/0, 0/1)
                // only at the meeting point, and one of them offered first (nobody can force the start)
                if ((closed(a) || closed(b)) && gap < tun.fistBumpGap && inMeetRing(0, h0) && inMeetRing(1, h1) &&
                    (offered[0] || offered[1])) {
                    bump = true;
                    at = (a.grip.transform(tun.fistFront) + b.grip.transform(tun.fistFront)) * 0.5f;
                }
            }
        if (now - lastFistLog > 0.5f && best < 0.6f) {   // diagnostics while they reach for each other
            lastFistLog = now;
            const float t0 = std::max(pl[0].in.hand[0].trigger, pl[0].in.hand[1].trigger);
            const float t1 = std::max(pl[1].in.hand[0].trigger, pl[1].in.hand[1].trigger);
            meetLog = true; meetGap = best; meetTrig[0] = t0; meetTrig[1] = t1;
        }
        if (bump && !meetBumped) {   // confirm it (buzz, sound, FIST BUMP!) for a moment, then both go to their ends
            meetBumped = true;
            emit(EventType::FistBump, -1, -1, at, 0);
            stateTimer = std::min(stateTimer, tun.bumpPause);
        }
        if (stateTimer <= 0) { meetBumped = false; startCountdown(); }
        break;
    }
    case MatchState::Countdown: {
        float before = stateTimer;
        stateTimer -= dt;
        if (std::floor(before) != std::floor(stateTimer) && stateTimer > 0) emit(EventType::Countdown, -1, -1, {}, std::ceil(stateTimer));
        if (stateTimer <= 0) {
            match = MatchState::InProgress;
            emit(EventType::RoundStart, -1, -1, {}, float(round));
        }
        break;
    }
    case MatchState::InProgress:
        if (octagon()) {   // FIREBALL BLITZ: the ring closes in; the last one standing wins; at time, the most health
            if (ringCloseAt >= 0 && now >= ringCloseAt) {
                ringCloseAt = -1;
                uint8_t m = 0;
                for (int p = 0; p < np; ++p) if (alive(p)) m |= (uint8_t)(1u << p);
                for (int p = 0; p < np; ++p) for (int k = 0; k < kMaxFire; ++k) fizzle(p, k, false);
                ringMask = m;
                layoutRing(m);
                for (int p = 0; p < np; ++p) if (alive(p) && pl[p].ball.state != BallState::Held) { spawnBall(p); pl[p].ball.pos = idlePoint(p); }
            }
            const bool teams = teamsNow() != TEAMS_FFA;   // (0.3.24: a team wins when the other team is all out)
            if (teams ? teamsIn() <= 1 : aliveCount() <= 1) {
                int w = lastKnockBy;
                for (int p = 0; p < np; ++p) if (alive(p)) w = p;
                if (w < 0)   // (nobody left, nobody to credit: whoever landed the most hits; review 2026-11-02)
                    for (int p = 0; p < np; ++p)
                        if (((startMask >> p) & 1) && (w < 0 || pl[p].score > pl[w].score)) w = p;
                matchWinner = teams && w >= 0 ? team(w) : w;   // (teams: the team, as FOUR CORNERS' MatchEnd names it)
                match = MatchState::MatchSummary;
                emit(EventType::MatchEnd, matchWinner, -1, {}, 0);
                break;
            }
            if (tun.timed() && !overtime) {
                roundClock -= dt;
                if (roundClock <= 0) {
                    roundClock = 0;
                    // the most health left (teams: between the team's players still in); those below it are out
                    int left[4] = {0, 0, 0, 0};
                    for (int p = 0; p < np; ++p) if (alive(p)) left[teams ? team(p) & 3 : p & 3] += pl[p].health;
                    int top = 0;
                    for (int t = 0; t < 4; ++t) top = std::max(top, left[t]);
                    for (int p = 0; p < np; ++p) if (alive(p) && left[teams ? team(p) & 3 : p & 3] < top) knockOut(p, -1, pl[p].in.head.p);
                    if (teams ? teamsIn() > 1 : aliveCount() > 1) {   // a tie at the top: sudden death, one hit each
                        overtime = true;
                        for (int p = 0; p < np; ++p) if (alive(p)) pl[p].health = 1;
                        emit(EventType::Overtime, -1, -1, {}, 0);
                    }
                }
            }
            break;
        }
        // the clock: Basic's match time (none in FREE PLAY), Advanced's round time when the host set one
        if (tun.timed() && !overtime) {
            roundClock -= dt;
            if (roundClock <= 0) {
                roundClock = 0;
                const int w = leader();   // the team ahead (a tie: sudden death)
                if (w >= 0) {
                    if (tun.advanced) endRound(w);   // the round goes to the one ahead
                    else {
                        matchWinner = w;
                        match = MatchState::MatchSummary;
                        emit(EventType::MatchEnd, matchWinner, -1, {}, 0);
                    }
                } else {
                    overtime = true;   // "Sudden death overtime on a tie" (and a timed round's tie: the next point)
                    emit(EventType::Overtime, -1, -1, {}, 0);
                }
            }
        }
        break;
    case MatchState::RoundSummary:
        stateTimer -= dt;
        if (stateTimer <= 0) {
            int w = pl[0].roundWins >= tun.roundsToWinNow() ? 0 : pl[1].roundWins >= tun.roundsToWinNow() ? 1 : -1;   // (ROUNDS: BEST OF n)
            for (int p = 0; p < np; ++p) { pl[p].strikesAgainst = 0; pl[p].strikesFor = 0; spawnBall(p); }
            if (w >= 0) {
                matchWinner = w;
                match = MatchState::MatchSummary;
                emit(EventType::MatchEnd, w, -1, {}, 0);
            } else {
                round++;
                pl[0].score = pl[1].score = 0;
                overtime = false;
                roundClock = tun.advancedRoundTime;   // (a timed round starts its clock again)
                match = MatchState::Countdown;
                stateTimer = tun.countdown;
                emit(EventType::Countdown, -1, -1, {}, tun.countdown);
            }
        }
        break;
    case MatchState::MatchSummary:
        if (pl[0].in.buttonA) {
            uint32_t bots = 0;
            for (int p = 0; p < np; ++p) bots |= pl[p].isBot ? 1u << p : 0u;
            resetWithBots(bots);
        }
        break;
    }
}

void Game::step(float dt, PlayerInput* in) {
    events.clear();
    events.swap(served_);
    if (dt <= 0) return;
    dt = std::min(dt, 0.05f);
    now += dt;
    lastDt = dt;
    for (int p = 0; p < np; ++p) {
        if (pl[p].isBot) stepBot(p, dt);
        else pl[p].in = in[p];
        in[p] = pl[p].in;
        if (match == MatchState::WaitingForPlayers && (pl[p].isBot || (tun.readyUp && pl[p].in.buttonA && pl[p].in.headTracked)))
            pl[p].ready = true;
    }
    stepMatch(dt);
    for (int p = 0; p < np; ++p) stepPlayer(p, dt);
    for (int p = 0; p < np; ++p) stepBall(p, dt);
    for (int p = 0; p < np; ++p) {   // each flying ball's recent path (CATCHES ONLINE)
        const Ball& b = pl[p].ball;
        BallTrack& k = track[p];
        if (b.state != BallState::Flying && b.state != BallState::Returning) { k.n = 0; continue; }
        k.p[k.head] = b.pos; k.t[k.head] = now;
        k.head = (k.head + 1) % BallTrack::kN; k.n = std::min(BallTrack::kN, k.n + 1);
    }
    if (octagon()) {   // FIREBALL BLITZ: the fireballs; a tee waiting for room refills (RAPID FIRE: at once)
        for (int p = 0; p < np; ++p)
            for (int k = 0; k < kMaxFire; ++k) stepFire(p, k, dt);
        for (int p = 0; p < np; ++p) {
            Ball& b = pl[p].ball;
            if (!alive(p) || b.state != BallState::Dead || b.timer < 1e8f || fireCount(p) >= fireLimit()) continue;
            spawnBall(p);
            b.timer = tun.fireBalls >= 4 ? 0.2f : 0.7f;   // (FIREBALL BLITZ: back on the tee quickly)
        }
    }
}

namespace exparena {
std::vector<CollisionTri> collision(bool four) {
    std::vector<CollisionTri> out;
    auto tri = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 in, uint32_t tags) {   // in: the side its face looks to
        Vec3 n = normalize(cross(b - a, c - a));
        if (dot(n, in) < 0) { std::swap(b, c); n = -n; }
        CollisionTri t;
        t.a = a; t.b = b; t.c = c; t.n = n; t.tags = tags;
        out.push_back(t);
    };
    auto quad = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 in, uint32_t tags) { tri(a, b, c, in, tags); tri(a, c, d, in, tags); };
    const Vec3 corner[4] = {{-kCorner, 0, 0}, {0, 0, kCorner}, {kCorner, 0, 0}, {0, 0, -kCorner}};
    const int kSeg = 8;
    for (int w = 0; w < 4; ++w) {   // the walls, in strips; near a player's corner they are its back wall
        const Vec3 c0 = corner[w], c1 = corner[(w + 1) % 4];
        for (int i = 0; i < kSeg; ++i) {
            const Vec3 a = lerp(c0, c1, i / float(kSeg)), b = lerp(c0, c1, (i + 1) / float(kSeg)), mid = (a + b) * 0.5f;
            uint32_t tags = TAG_ARENA;
            if (std::fabs(mid.x) > kBackX) tags |= TAG_RETURN | (mid.x < 0 ? TAG_TEAM0 : TAG_TEAM1);
            else if (four && std::fabs(mid.z) > kBackX) tags |= TAG_RETURN | (mid.z < 0 ? TAG_TEAM2 : TAG_TEAM3);
            else tags |= TAG_SIDE_WALL;   // (BOUNCES IN FOUR CORNERS, 0.3.26: the walls between the corners' back walls)
            quad(a + Vec3{0, kFloor, 0}, b + Vec3{0, kFloor, 0}, b + Vec3{0, kCeiling, 0}, a + Vec3{0, kCeiling, 0},
                 Vec3{-mid.x, 0, -mid.z}, tags);
        }
    }
    for (int k = 0; k < 2; ++k) {   // the floor below and the ceiling
        const float y = k ? kCeiling : kFloor;
        quad(corner[0] + Vec3{0, y, 0}, corner[1] + Vec3{0, y, 0}, corner[2] + Vec3{0, y, 0}, corner[3] + Vec3{0, y, 0},
             Vec3{0, k ? -1.f : 1.f, 0}, TAG_ARENA);
    }
    const int kRim = four ? 0 : 24;   // (FOUR CORNERS: the ball goes through the platforms, as in DIAMOND)
    for (int p = 0; p < 2; ++p) {   // the platforms: the top is its player's foul zone; the rim and underside bounce
        const Vec3 c{p ? 7.f : -7.f, 0, 0};
        const uint32_t team = p ? TAG_TEAM1 : TAG_TEAM0;
        for (int i = 0; i < kRim; ++i) {
            const float a0 = i * (6.2831853f / kRim), a1 = (i + 1) * (6.2831853f / kRim);
            const Vec3 r0{std::cos(a0) * kPlatformR, 0, std::sin(a0) * kPlatformR}, r1{std::cos(a1) * kPlatformR, 0, std::sin(a1) * kPlatformR};
            const Vec3 dn{0, -kPlatformThick, 0};
            tri(c, c + r0, c + r1, {0, 1, 0}, TAG_ARENA | TAG_FOUL | team);
            tri(c + dn, c + r0 + dn, c + r1 + dn, {0, -1, 0}, TAG_ARENA);
            quad(c + r0, c + r1, c + r1 + dn, c + r0 + dn, (r0 + r1) * 0.5f, TAG_ARENA);
        }
    }
    return out;
}

void diamondEnd(Vec3 v[4]) {
    const float c = 0.70710678f, hw = 0.5f * kRollW, hh = 0.5f * kRollH;
    const float zy[4][2] = {{hw, hh}, {-hw, hh}, {-hw, -hh}, {hw, -hh}};
    // (shifted sideways so the V's bottom corner is straight under the platforms, were the end not square)
    const float shift = c * (hw - hh);
    for (int k = 0; k < 4; ++k) v[k] = {0, kRollCY + c * (zy[k][0] + zy[k][1]), c * (zy[k][0] - zy[k][1]) + shift};
}

std::vector<CollisionTri> diamondCollision(bool solidPlatforms) {
    std::vector<CollisionTri> out;
    auto tri = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 in, uint32_t tags) {   // in: the side its face looks to
        Vec3 n = normalize(cross(b - a, c - a));
        if (dot(n, in) < 0) { std::swap(b, c); n = -n; }
        CollisionTri t;
        t.a = a; t.b = b; t.c = c; t.n = n; t.tags = tags;
        out.push_back(t);
    };
    auto quad = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 in, uint32_t tags) { tri(a, b, c, in, tags); tri(a, c, d, in, tags); };
    const Vec3 ctr{0, kRollCY, 0};
    Vec3 v[4];
    diamondEnd(v);
    // along the court in strips (no foul zone in DIAMOND, owner 2026-10-29: every wall just bounces)
    std::vector<float> xs = {-kRollLen, -4.73f};
    for (float x = -4.f; x <= 4.01f; x += 1.f) xs.push_back(x);
    xs.push_back(4.73f); xs.push_back(kRollLen);
    for (size_t i = 0; i + 1 < xs.size(); ++i) {
        const float x0 = xs[i], x1 = xs[i + 1];
        for (int k = 0; k < 4; ++k) {
            // (BOUNCES: panels 1 and 3, z = -hw and +hw of diamondEnd's square before it was rolled, are its side walls)
            const uint32_t tags = TAG_ARENA | ((k % 2) ? TAG_SIDE_WALL : 0u);
            const Vec3 a = v[k], b = v[(k + 1) % 4];
            const Vec3 in = ctr - (a + b) * 0.5f;
            quad(a + Vec3{x0, 0, 0}, b + Vec3{x0, 0, 0}, b + Vec3{x1, 0, 0}, a + Vec3{x1, 0, 0}, {0, in.y, in.z}, tags);
        }
    }
    for (int p = 0; p < 2; ++p) {   // the ends: the back walls
        const float x = p ? kRollLen : -kRollLen;
        const Vec3 o{x, 0, 0};
        quad(v[0] + o, v[1] + o, v[2] + o, v[3] + o, {p ? -1.f : 1.f, 0, 0}, TAG_ARENA | TAG_RETURN | (p ? TAG_TEAM1 : TAG_TEAM0));
    }
    // the platforms: the ball goes through them by default (owner, 2026-10-29: so it comes up at you from below);
    // tun.solidPlatforms puts them back (they bounce; no foul zone in DIAMOND)
    const int kRim = solidPlatforms ? 24 : 0;
    for (int p = 0; p < 2; ++p) {   // the platforms, as in CORNERS
        const Vec3 c{p ? 7.f : -7.f, 0, 0};
        for (int i = 0; i < kRim; ++i) {
            const float a0 = i * (6.2831853f / kRim), a1 = (i + 1) * (6.2831853f / kRim);
            const Vec3 r0{std::cos(a0) * kPlatformR, 0, std::sin(a0) * kPlatformR}, r1{std::cos(a1) * kPlatformR, 0, std::sin(a1) * kPlatformR};
            const Vec3 dn{0, -kPlatformThick, 0};
            tri(c, c + r0, c + r1, {0, 1, 0}, TAG_ARENA);
            tri(c + dn, c + r0 + dn, c + r1 + dn, {0, -1, 0}, TAG_ARENA);
            quad(c + r0, c + r1, c + r1 + dn, c + r0 + dn, (r0 + r1) * 0.5f, TAG_ARENA);
        }
    }
    return out;
}
}

std::vector<GutterStrip> gutterStrips(int kind, float R) {
    std::vector<GutterStrip> out;
    if (R <= 0.f || (kind != ARENA_CLASSIC && kind != ARENA_DIAMOND && kind != ARENA_CORNERS && kind != ARENA_FOURCORNERS)) return out;
    // a cove where two faces meet at P (inward normals n1, n2, at right angles), from x0 to x1: 7 facets tangent to a
    // circle of radius R round C, each 11.25 degrees on from the last, from the first face's to the second's (the
    // reference court's 11.4 to 78.6); its ends on the two faces
    auto cove = [&](const Vec3& P, const Vec3& n1, const Vec3& n2, float x0, float x1, uint32_t tags, Vec3 dir = {1, 0, 0}) {
        const float step = 0.19634954f;   // (11.25 degrees)
        const Vec3 C = P + (n1 + n2) * R;
        const float rv = R / std::cos(0.5f * step);
        auto corner = [&](float ang) { return C - (n1 * std::cos(ang) + n2 * std::sin(ang)) * rv; };
        for (int k = 1; k <= 7; ++k) {
            GutterStrip s;
            s.a = corner((k - 0.5f) * step); s.b = corner((k + 0.5f) * step);
            s.n = normalize(n1 * std::cos(k * step) + n2 * std::sin(k * step));
            s.x0 = x0; s.x1 = x1; s.tags = tags; s.dir = dir;
            out.push_back(s);
        }
    };
    if (kind == ARENA_CLASSIC) {   // (arena.col: x -/+9.5, the floor y = 0, the ceiling 4, the side walls z = -/+2.5)
        const float HX = 9.5f, HY = 4.f, HZ = 2.5f;
        for (int top = 0; top < 2; ++top)
            for (int s = -1; s <= 1; s += 2) {
                const Vec3 n1{0, top ? -1.f : 1.f, 0}, n2{0, 0, -(float)s};
                cove({0, top ? HY : 0.f, s * HZ}, n1, n2, -HX, HX, TAG_ARENA | TAG_GUTTER);
                // (the foul zones, 4.75 to 9.5 at each end: their slab is 5 cm in from the floor and the side walls, 3 cm
                // from the ceiling (tools/build_open_assets.py); their own gutter there, so it is met first)
                for (int e = 0; e < 2; ++e)
                    cove({0, top ? HY - 0.03f : 0.05f, s * (HZ - 0.05f)}, n1, n2, e ? 4.75f : -HX, e ? HX : -4.75f,
                         TAG_ARENA | TAG_GUTTER | TAG_FOUL | (e ? TAG_TEAM1 : TAG_TEAM0));
            }
    } else if (kind == ARENA_CORNERS || kind == ARENA_FOURCORNERS) {
        // CORNERS and FOUR CORNERS (exparena::collision): the floor below and the ceiling to each wall, along its side-wall
        // strips (the back walls in the players' corners stay square), each strip its own length
        using namespace exparena;
        const bool four = kind == ARENA_FOURCORNERS;
        const Vec3 corner[4] = {{-kCorner, 0, 0}, {0, 0, kCorner}, {kCorner, 0, 0}, {0, 0, -kCorner}};
        const int kSeg = 8;
        for (int w = 0; w < 4; ++w) {
            const Vec3 c0 = corner[w], c1 = corner[(w + 1) % 4];
            const float len = length(c1 - c0), seg = len / kSeg;
            const Vec3 dir = (c1 - c0) / len, mid0 = (c0 + c1) * 0.5f, in = normalize(Vec3{-mid0.x, 0, -mid0.z});
            for (int i = 0; i < kSeg; ++i) {
                const Vec3 mid = lerp(c0, c1, (i + 0.5f) / kSeg);
                if (std::fabs(mid.x) > kBackX || (four && std::fabs(mid.z) > kBackX)) continue;   // (a back wall)
                for (int top = 0; top < 2; ++top)
                    cove(c0 + Vec3{0, top ? kCeiling : kFloor, 0}, {0, top ? -1.f : 1.f, 0}, in, i * seg, (i + 1) * seg,
                         TAG_ARENA | TAG_GUTTER, dir);
            }
        }
    } else {   // DIAMOND: its four long corners (no foul zone)
        using namespace exparena;
        Vec3 v[4];
        diamondEnd(v);
        const Vec3 ctr{0, kRollCY, 0};
        auto inward = [&](int i) {   // (the face from corner i to i + 1: toward the middle, square to it)
            const Vec3 e = normalize(v[(i + 1) % 4] - v[i]), m = (v[i] + v[(i + 1) % 4]) * 0.5f, toC = ctr - m;
            return normalize(toC - e * dot(toC, e));
        };
        for (int k = 0; k < 4; ++k) cove(v[k], inward((k + 3) % 4), inward(k), -kRollLen, kRollLen, TAG_ARENA | TAG_GUTTER);
    }
    return out;
}

std::vector<CollisionTri> parseCollision(const uint8_t* d, size_t size) {
    std::vector<CollisionTri> out;
    if (size < 8 || std::memcmp(d, "SCOL", 4) != 0) return out;
    uint32_t n;
    std::memcpy(&n, d + 4, 4);
    if (n > (size - 8) / 40) return out;
    for (const uint8_t* p = d + 8; n--; p += 40) {
        float v[9]; uint32_t tags;
        std::memcpy(v, p, 36); std::memcpy(&tags, p + 36, 4);
        CollisionTri t{{v[0], v[1], v[2]}, {v[3], v[4], v[5]}, {v[6], v[7], v[8]}, {}, tags};
        t.n = normalize(cross(t.b - t.a, t.c - t.a));
        out.push_back(t);
    }
    return out;
}

void StatCounter::add(const GameEvent& e) {
    auto bump = [](uint16_t& v) { if (v < 3000) ++v; };
    const int n = np == 4 ? 4 : 2;
    const int p = e.player, k = e.ball;
    if (p < 0 || p >= n) return;
    const bool known = k >= 0 && k < n;
    // who attacks with ball k: two players, the other one (as always); four, whoever threw or returned it last
    // (-1: nobody known, or p themselves)
    auto attacker = [&]() {
        if (n == 2) return 1 - p;
        const int by = known ? shot_[k].by : -1;
        return by != p ? by : -1;
    };
    // is ball k an attack by `who`? 0 no, 1 yes (already on target), 2 yes and now on target for the first time
    auto attack = [&](int who) {
        if (who < 0 || !known || shot_[k].by != who) return 0;
        if (shot_[k].counted) return 1;
        shot_[k].counted = true;
        if (shot_[k].thrown) bump(s[who].onTarget);
        return 2;
    };
    switch (e.type) {
    case EventType::Throw:   // a player throws their own ball
        bump(s[p].throws);
        s[p].topSpeed = std::max(s[p].topSpeed, e.value);
        shot_[p] = Shot{p, true, false};
        break;
    case EventType::HitPlayer: {   // player = the one hit, value = the scorer
        const int sc = (int)e.value, a = sc >= 0 && sc < n && sc != p ? attack(sc) : 0;
        if (a) {
            bump(s[sc].hits);
            if (!shot_[k].thrown) bump(s[sc].returnHits);
            if (a == 2) bump(s[p].faced);
        }
        break;
    }
    case EventType::Strike: {   // player = the one struck against
        const int by = attacker();
        if (by < 0) break;
        bump(s[by].strikes);
        if (attack(by) == 2) bump(s[p].faced);
        break;
    }
    case EventType::ShieldBlock: case EventType::KnuckleBlock:   // player = the blocker: the ball is now their return
        // (KNUCKLE RETURNS: CLASSIC, 0.3.33: a ball they sent themselves, off their own guard: juggling, nobody's attack
        // faced or blocked, and the throw stays the throw it was)
        if (known && shot_[k].by == p) break;
        bump(s[p].blocks);
        bump(s[p].faced);
        attack(attacker());
        if (known) shot_[k] = Shot{p, false, false};
        break;
    case EventType::Caught:
        bump(s[p].catches);
        break;
    default: break;
    }
}
