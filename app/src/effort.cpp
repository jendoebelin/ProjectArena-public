// EFFORT (0.3.29): the player's own effort, estimated from the headset's tracking (see effort.h for the model)
#include "effort.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace effort {

namespace {

constexpr float kG = 9.81f;
constexpr double kJPerKcal = 4184.0;
constexpr double kWPerMetKg = 4184.0 / 3600.0;   // 1 MET (1 kcal a kilogram an hour) in watts a kilogram
constexpr float kPosEff = 0.25f;        // positive work: a quarter of the food's energy becomes work
constexpr float kNegEff = 1.20f;        // braking (eccentric work): a joule absorbed costs 1/1.2 J
constexpr float kRestMet = 1.3f;        // standing and playing
constexpr float kHoldWPerNm = 1.5f;     // holding an arm out
constexpr float kStepJPerKgM = 2.5f;    // stepping across the floor
constexpr float kCtrlKg = 0.15f;        // a controller with its battery
constexpr float kArmKeShare = 0.015f;   // an arm's effective mass at the hand, for its speed (of the body's)
constexpr float kArmPeShare = 0.020f;   // ... for its height (an arm is 5% of the body; its centre rises 0.4 of the hand)
constexpr float kArmHoldShare = 0.05f * 0.45f;   // holding it out: the arm's weight at 45% of the reach
constexpr float kBodyComOfNeck = 0.6f;  // the body's centre of mass moves 60% of the neck's height change (a duck bends)
constexpr float kBodyMovingShare = 0.75f;   // the part of the body a quick shift moves (the feet often stay)
// the neck (the head's pivot) to the eyes, in the head's frame: 8 cm up and 8 cm forward. Nodding and turning the head
// move the eyes, not the neck: nothing of the body's counts from them
const Vec3 kEyeFromNeck{0.f, 0.08f, -0.08f};

// where each kind of work goes (ARM_L, ARM_R, SHOULDERS, CHEST, BACK, CORE, LEGS). For their size the legs come out
// hottest from ducks and steps, the core close behind (it holds the trunk as it bends and leans)
const float kVertShare[kRegions] = {0, 0, 0, 0, 0.10f, 0.10f, 0.80f};    // ducks and squats: legs; the back bends
const float kStepShare[kRegions] = {0, 0, 0, 0, 0, 0.15f, 0.85f};        // steps
const float kShiftShare[kRegions] = {0, 0, 0, 0, 0, 0.15f, 0.85f};       // quick shifts and leans: legs, the obliques

const char* const kRegionKey[kRegions] = {"workLeftArm", "workRightArm", "workShoulders", "workChest", "workBack",
                                          "workCore", "workLegs"};
// effort.cfg's spans by level (0.3.30)
const char* const kLevelKey[kLevels] = {"lesser", "standard", "harder", "custom", "classic"};
// effort.cfg's version: 2 from 0.3.30, the hands' speeds held (a file before it: its FASTEST HAND and STRONGEST
// THROW records were tracking jumps, left out once on reading it); 3 from 0.3.31, STANDARD the owner's save of
// 2026-12-13 (a file before it: its STANDARD span was 0.3.30's, LIVELY WALLS alone, custom now: added into CUSTOM's)
constexpr int kFileVersion = 3;

float alpha(float dt, float hz) { return 1.f - std::exp(-dt * 2.f * kPi * hz); }

// one frame of an arm's work: the parts it goes to. v: the hand against the body; fwd, right: the body's way and its
// right; speeding: the arm's energy rising (the muscles moving it) or falling (braking it: the other side's); speed:
// the hand through the room (a fast swing comes partly from the trunk turning and the legs pushing)
void armShare(int h, const Vec3& v, const Vec3& fwd, const Vec3& right, bool speeding, float speed, float out[kRegions]) {
    for (int r = 0; r < kRegions; ++r) out[r] = 0;
    const float vf = dot(v, fwd), vu = v.y, vo = dot(v, right) * (h == 1 ? 1.f : -1.f);   // vo: away from the middle
    const float wf = vf * vf, wu = vu * vu, wo = vo * vo, W = wf + wu + wo;
    out[h == 0 ? ARM_L : ARM_R] = 0.40f;
    out[SHOULDERS] = 0.20f;
    if (W < 1e-8f) {
        out[SHOULDERS] += 0.40f;
    } else {
        const float d = 0.40f / W;
        if (speeding) {
            out[vf >= 0 ? CHEST : BACK] += wf * d;        // pushing forward: the chest; pulling back: the back
            out[vo >= 0 ? SHOULDERS : CHEST] += wo * d;   // out to the side: the shoulders; across the body: the chest
        } else {
            out[vf >= 0 ? BACK : CHEST] += wf * d;        // braking a push: the back; a pull: the chest
            out[vo >= 0 ? CHEST : BACK] += wo * d;
        }
        out[SHOULDERS] += wu * d;                         // lifting and lowering: the shoulders
    }
    const float c = 0.40f * clampf((speed - 3.f) / 5.f, 0.f, 1.f);   // up to 40%, from 3 m/s to 8
    if (c > 0) {
        for (int r = 0; r < kRegions; ++r) out[r] *= 1.f - c;
        out[CORE] += 0.6f * c;
        out[LEGS] += 0.4f * c;
    }
}

// a Swing's next value: the amount just confirmed (> 0: a rise, < 0: a fall; 0: none yet) and the parts it goes to
double swingStep(Tracker::Swing& s, double x, double eps, const float share[kRegions], float paid[kRegions]) {
    if (!s.on) {
        s = Tracker::Swing{};
        s.on = true;
        s.ext = s.from = s.last = x;
        return 0;
    }
    const double dx = x - s.last;
    s.last = x;
    const int way = dx >= 0 ? 0 : 1;
    for (int r = 0; r < kRegions; ++r) s.w[way][r] += std::fabs(dx) * share[r];
    double out = 0;
    int side = -1;
    if (s.dir == 0) {   // not moving yet: ext and from hold the highest and lowest so far (it may start mid-swing)
        s.ext = std::max(s.ext, x);
        s.from = std::min(s.from, x);
        if (x - s.from > eps) {
            s.dir = 1;   // rising, from the lowest
            s.ext = x;
        } else if (s.ext - x > eps) {
            s.dir = -1;   // falling, from the highest
            s.from = s.ext;
            s.ext = x;
        }
    } else if (s.dir > 0) {
        if (x > s.ext) s.ext = x;
        else if (s.ext - x > eps) { out = s.ext - s.from; side = 0; s.from = s.ext; s.dir = -1; s.ext = x; }
    } else {
        if (x < s.ext) s.ext = x;
        else if (x - s.ext > eps) { out = s.ext - s.from; side = 1; s.from = s.ext; s.dir = 1; s.ext = x; }
    }
    if (side >= 0) {
        double sum = 0;
        for (int r = 0; r < kRegions; ++r) sum += s.w[side][r];
        for (int r = 0; r < kRegions; ++r) {
            paid[r] = sum > 0 ? float(s.w[side][r] / sum) : share[r];
            s.w[side][r] = 0;
        }
    }
    return out;
}

void putSpan(std::string& o, const char* n, const Totals& s) {
    char b[160];
    auto put = [&](const char* k, double v) {
        snprintf(b, sizeof b, "%s.%s=%.9g\n", n, k, v);
        o += b;
    };
    put("seconds", s.seconds);
    put("kgHours", s.kgHours);
    put("kcal", s.kcal);
    put("activeKcal", s.activeKcal);
    put("armPathL", s.armPath[0]);
    put("armPathR", s.armPath[1]);
    put("armWork", s.armWork);
    put("moved", s.moved);
    for (int r = 0; r < kRegions; ++r) put(kRegionKey[r], s.region[r]);
    put("fastestHand", s.fastestHand);
    put("bestThrowW", s.bestThrowW);
    put("bestThrowJ", s.bestThrowJ);
    put("deepestDuck", s.deepestDuck);
    put("throws", s.throws);
    put("ducks", s.ducks);
    put("dodges", s.dodges);
    put("matches", s.matches);
}

void setField(Totals& s, const std::string& k, double v) {
    if (!std::isfinite(v) || v < 0 || v > 1e12) return;   // (a damaged value: left out)
    const int n = (int)std::min(v, 2e9);
    if (k == "seconds") s.seconds = v;
    else if (k == "kgHours") s.kgHours = v;
    else if (k == "kcal") s.kcal = v;
    else if (k == "activeKcal") s.activeKcal = v;
    else if (k == "armPathL") s.armPath[0] = v;
    else if (k == "armPathR") s.armPath[1] = v;
    else if (k == "armWork") s.armWork = v;
    else if (k == "moved") s.moved = v;
    else if (k == "fastestHand") s.fastestHand = (float)v;
    else if (k == "bestThrowW") s.bestThrowW = (float)v;
    else if (k == "bestThrowJ") s.bestThrowJ = (float)v;
    else if (k == "deepestDuck") s.deepestDuck = (float)v;
    else if (k == "throws") s.throws = n;
    else if (k == "ducks") s.ducks = n;
    else if (k == "dodges") s.dodges = n;
    else if (k == "matches") s.matches = n;
    else
        for (int r = 0; r < kRegions; ++r)
            if (k == kRegionKey[r]) s.region[r] = v;
}

}   // namespace

const char* regionName(int r) {
    static const char* const k[kRegions] = {"LEFT ARM", "RIGHT ARM", "SHOULDERS", "CHEST", "BACK", "CORE", "LEGS"};
    return r >= 0 && r < kRegions ? k[r] : "?";
}

const char* levelName(int lv) {
    static const char* const k[kLevels] = {"LESSER", "STANDARD", "HARDER", "CUSTOM", "CLASSIC"};
    return lv >= 0 && lv < kLevels ? k[lv] : "?";
}

float regionMuscleShare(int r) {
    // of the body's muscle (rounded): the legs and hips half of it, the arms a little each
    static const float k[kRegions] = {0.06f, 0.06f, 0.07f, 0.07f, 0.14f, 0.10f, 0.50f};
    return r >= 0 && r < kRegions ? k[r] : 1.f;
}

void Totals::add(const Totals& o) {
    seconds += o.seconds;
    kgHours += o.kgHours;
    kcal += o.kcal;
    activeKcal += o.activeKcal;
    armPath[0] += o.armPath[0];
    armPath[1] += o.armPath[1];
    armWork += o.armWork;
    moved += o.moved;
    for (int r = 0; r < kRegions; ++r) region[r] += o.region[r];
    fastestHand = std::max(fastestHand, o.fastestHand);
    bestThrowW = std::max(bestThrowW, o.bestThrowW);
    bestThrowJ = std::max(bestThrowJ, o.bestThrowJ);
    deepestDuck = std::max(deepestDuck, o.deepestDuck);
    throws += o.throws;
    ducks += o.ducks;
    dodges += o.dodges;
    matches += o.matches;
}

double Totals::regionTotal() const {
    double t = 0;
    for (int r = 0; r < kRegions; ++r) t += region[r];
    return t;
}

void Totals::heat(float out[kRegions]) const {
    const double tot = regionTotal();
    float load[kRegions], mx = 0;
    for (int r = 0; r < kRegions; ++r) {
        load[r] = tot > 0 ? float(region[r] / tot) / regionMuscleShare(r) : 0.f;
        mx = std::max(mx, load[r]);
    }
    // (under 100 J, a fortieth of a kcal: nothing to show yet; a single throw shows)
    for (int r = 0; r < kRegions; ++r) out[r] = tot >= 100.0 && mx > 0 ? load[r] / mx : 0.f;
}

float Tracker::stature() const { return clampf(eyeHeight / 0.936f, 1.30f, 2.05f); }

float Tracker::massKg() const {
    const float s = stature();
    return 23.f * s * s;
}

float Tracker::liveMets() const {
    return float(liveW_ / (massKg() * kWPerMetKg));
}

void Tracker::setDay(int d) {
    if (d <= 0 || d == day) return;
    day = d;
    today = Totals{};
}

void Tracker::beginMatch(int lv) {
    last = Totals{};
    lastLevel = lv >= 0 && lv < kLevels ? lv : -1;
    std::fill(heightBins_, heightBins_ + kBins, 0.f);
    heightTime_ = heightCheck_ = 0;
    liveW_ = kRestMet * massKg() * kWPerMetKg;
    pause();
}

void Tracker::endMatch(bool countMatch) {
    updateHeight();
    if (countMatch && last.seconds >= 5.0) each([](Totals& s) { ++s.matches; });
    pause();
}

void Tracker::pause() {
    have_ = false;
    handHave_[0] = handHave_[1] = false;
    vert_.on = arm_[0].on = arm_[1].on = false;
    ducking_ = false;
    threatT_ = 0;
    dodged_ = false;
    keN_[0] = keN_[1] = 0;
    placeN_[0] = placeN_[1] = 0;
}

// the speed the hand held (0.3.30): back over its frames to 35 ms or more (3 frames' moves at least: 3 at 72 Hz, 4 at
// 90, 5 at 120), the third fastest of those moves. A jump of a frame or two is one or two fast moves, so the third
// fastest is never one of them; a real swing is fast over all of them (at its peak, 3-6% under it: a 15 m/s overhand
// throw reads 14.1 at 72 Hz, 14.5 at 90). A path that doubles back (a jump out and back, two places flickered
// between: each move fast, the hand going nowhere) is no swing: nothing
float Tracker::heldSpeed(int h) const {
    if (h < 0 || h > 1) return 0;
    const int n = placeN_[h];
    auto at = [&](int i) -> const Place& { return place_[h][(placeHead_[h] - 1 - i + 2 * kPlaces) % kPlaces]; };
    float top[3] = {0, 0, 0};   // (the three fastest moves, fastest first)
    Vec3 prevStep{};
    for (int i = 1; i < n; ++i) {
        const Place &a = at(i - 1), &b = at(i);
        const double dt = a.t - b.t;
        if (!(dt > 1e-6)) return 0;
        const Vec3 step = (a.p - b.p) / (float)dt;
        const float sp = length(step), spPrev = length(prevStep);
        // (smooth: each move turns less than 60 degrees from the next; under 1 m/s the jitter turns it any way)
        if (i > 1 && sp > 1.f && spPrev > 1.f && dot(step, prevStep) < 0.5f * sp * spPrev) return 0;
        prevStep = step;
        if (sp > top[0]) { top[2] = top[1]; top[1] = top[0]; top[0] = sp; }
        else if (sp > top[1]) { top[2] = top[1]; top[1] = sp; }
        else if (sp > top[2]) top[2] = sp;
        if (i >= 3 && at(0).t - b.t >= kHeldWindow - 1e-6) return top[2];
    }
    return 0;   // (not yet 35 ms of frames)
}

void Tracker::updateHeight() {
    if (!heightKnown()) return;
    // where the eyes are most of the time, standing: 85% of the time lower (ducks below it, the odd stretch above)
    const float want = 0.85f * heightTime_;
    float acc = 0;
    for (int b = 0; b < kBins; ++b) {
        acc += heightBins_[b];
        if (acc >= want) {
            eyeHeight = 0.90f + ((float)b + 0.5f) * 0.01f;
            return;
        }
    }
}

void Tracker::addEnergy(double j, const float share[kRegions]) {
    if (!(j > 0)) return;
    frameJ_ += j;
    const double kc = j / kJPerKcal;
    each([&](Totals& s) {
        s.kcal += kc;
        s.activeKcal += kc;
        for (int r = 0; r < kRegions; ++r) s.region[r] += j * share[r];
    });
}

void Tracker::step(const Frame& in, float dt) {
    // (a pose that isn't a number, as a runtime can give once in a while, taken as not tracked: one would have made
    // every total NaN, written as "nan" and left out on the next load, ALL TIME back to nothing; the code review,
    // 2026-12-05)
    Frame f = in;
    auto finite = [](const Pose& p) {
        return std::isfinite(p.p.x) && std::isfinite(p.p.y) && std::isfinite(p.p.z) && std::isfinite(p.q.x) &&
               std::isfinite(p.q.y) && std::isfinite(p.q.z) && std::isfinite(p.q.w);
    };
    f.headOk = f.headOk && finite(f.head);
    for (int h = 0; h < 2; ++h) f.handOk[h] = f.handOk[h] && finite(f.hand[h]);
    if (!(dt > 0.f) || dt > 0.25f) {   // a gap (a long hitch): nothing counts across it
        pause();
        return;
    }
    clock_ += dt;
    frameJ_ = 0;
    const float M = massKg(), k = stature() / 1.75f;
    {   // the time, and standing
        const double hr = dt / 3600.0;
        each([&](Totals& s) {
            s.seconds += dt;
            s.kgHours += M * hr;
            s.kcal += kRestMet * M * hr;
            s.activeKcal += (kRestMet - 1.f) * M * hr;
        });
        frameJ_ += kRestMet * M * kWPerMetKg * dt;
    }
    if (!f.headOk) {
        pause();   // (the time goes on; the filters start afresh when the head is back)
    } else {
        const Vec3 neck = f.head.p - f.head.q.rotate(kEyeFromNeck);
        {   // the height: time at each height of the eyes with the head level (from the neck: looking up or down
            // moves the eyes, not the body)
            const int b = (int)std::floor((neck.y + kEyeFromNeck.y - 0.90f) * 100.f);
            if (b >= 0 && b < kBins) {
                heightBins_[b] += dt;
                heightTime_ += dt;
            }
            if ((heightCheck_ += dt) >= 1.f) {
                heightCheck_ = 0;
                updateHeight();
            }
        }
        {   // the body's way: the head's, followed slowly (a look round turns the head, not the shoulders)
            Vec3 fw = f.head.q.rotate({0, 0, -1});
            fw.y = 0;
            if (length(fw) > 0.2f) {   // (looking straight up or down: the way it last faced)
                const Vec3 t = have_ ? fwd_ + (normalize(fw) - fwd_) * (1.f - std::exp(-dt / 2.f)) : fw;
                if (length(t) > 1e-3f) fwd_ = normalize(t);
            }
        }
        const Vec3 right{-fwd_.z, 0, fwd_.x};
        if (have_ && length(neck - neckF_) > 0.35f) pause();   // a jump (the floor found again): afresh
        if (!have_) {
            have_ = true;
            neckF_ = neckPrev_ = anchor_ = neck;
            neckVel_ = {};
            bodyKE_ = 0;
        } else {
            neckPrev_ = neckF_;
            neckF_ = neckF_ + (neck - neckF_) * alpha(dt, 6.f);
            neckVel_ = neckVel_ + ((neckF_ - neckPrev_) / dt - neckVel_) * alpha(dt, 4.f);
        }
        float paid[kRegions];
        {   // rising and dropping: the body's weight lifted and lowered (past a centimetre and a half)
            const double v = swingStep(vert_, neckF_.y, 0.015, kVertShare, paid);
            if (v != 0) {
                const double w = M * kG * kBodyComOfNeck * std::fabs(v);
                addEnergy(v > 0 ? w / kPosEff : w / kNegEff, paid);
            }
        }
        {   // steps: the body's place, past a lean's 12 cm
            const Vec3 d{neckF_.x - anchor_.x, 0, neckF_.z - anchor_.z};
            const float dl = length(d), R = 0.12f;
            if (dl > R) {
                const float s = dl - R;
                anchor_ = anchor_ + d * (s / dl);
                each([&](Totals& t) { t.moved += s; });
                addEnergy(kStepJPerKgM * M * s, kStepShare);
            }
        }
        {   // quick shifts: the body's starts and stops across the floor
            const Vec3 vh{neckVel_.x, 0, neckVel_.z};
            const double ke = 0.5 * kBodyMovingShare * M * dot(vh, vh);
            const double dk = ke - bodyKE_;
            bodyKE_ = ke;
            addEnergy(dk > 0 ? dk / kPosEff : -dk / kNegEff, kShiftShare);
        }
        if (heightKnown()) {   // ducks: the head 20 cm below standing (for 1.75 m), until back within 10
            const float depth = (eyeHeight - kEyeFromNeck.y) - neckF_.y;
            if (!ducking_ && depth > 0.20f * k) {
                ducking_ = true;
                each([](Totals& s) { ++s.ducks; });
            }
            if (ducking_) {
                const float d = std::min(depth, 1.2f);
                each([&](Totals& s) { s.deepestDuck = std::max(s.deepestDuck, d); });
                if (depth < 0.10f * k) ducking_ = false;
            }
        }
        {   // dodges: a quick move while a rival's ball comes (one a ball)
            if (f.threat) threatT_ = 0.8f;
            else if (threatT_ > 0 && (threatT_ -= dt) <= 0) {
                threatT_ = 0;
                dodged_ = false;
            }
            const float hs = std::sqrt(neckVel_.x * neckVel_.x + neckVel_.z * neckVel_.z);
            if (threatT_ > 0 && !dodged_ && (hs > 0.8f || neckVel_.y < -0.8f)) {
                dodged_ = true;
                each([](Totals& s) { ++s.dodges; });
            }
        }
        // the arms
        for (int h = 0; h < 2; ++h) {
            const float ctrl = f.controller[h] ? kCtrlKg : 0.f;   // (each hand's own: HAND + CONTROLLER has one of each)
            const float mk = kArmKeShare * M + ctrl, mp = kArmPeShare * M + ctrl, mh = kArmHoldShare * M + ctrl;
            if (!f.handOk[h]) {
                handHave_[h] = false;
                arm_[h].on = false;
                continue;
            }
            const Vec3 p = f.hand[h].p, rel = p - neck;
            if (handHave_[h] && (length(rel - handRelF_[h]) > 0.5f || length(p - handF_[h]) > 0.5f)) {
                handHave_[h] = false;   // a jump (tracking found again): afresh
                arm_[h].on = false;
            }
            if (!handHave_[h]) placeN_[h] = 0;
            {   // (its place, for the held speed)
                Place& pl = place_[h][placeHead_[h]];
                pl.t = clock_;
                pl.p = p;
                placeHead_[h] = (placeHead_[h] + 1) % kPlaces;
                placeN_[h] = std::min(placeN_[h] + 1, kPlaces);
            }
            if (!handHave_[h]) {
                handHave_[h] = true;
                handRelF_[h] = handRelPrev_[h] = pathAnchor_[h] = rel;
                handF_[h] = handPrev_[h] = p;
                handRelVel_[h] = handVel_[h] = {};
                continue;
            }
            // (against the body, for the work: smoothed at 15 and 10 Hz; through the room, for the fastest hand and the
            // throws: 30 and 20, a throw's peak is over in a few frames)
            const float a = alpha(dt, 15.f), av = alpha(dt, 10.f), aw = alpha(dt, 30.f), awv = alpha(dt, 20.f);
            handRelPrev_[h] = handRelF_[h];
            handRelF_[h] = handRelF_[h] + (rel - handRelF_[h]) * a;
            handRelVel_[h] = handRelVel_[h] + ((handRelF_[h] - handRelPrev_[h]) / dt - handRelVel_[h]) * av;
            handPrev_[h] = handF_[h];
            handF_[h] = handF_[h] + (p - handF_[h]) * aw;
            handVel_[h] = handVel_[h] + ((handF_[h] - handPrev_[h]) / dt - handVel_[h]) * awv;
            const float speed = length(handVel_[h]);
            {   // the swing's length: the hand against the body, past a centimetre of jitter
                const Vec3 d = handRelF_[h] - pathAnchor_[h];
                const float dl = length(d);
                if (dl > 0.01f) {
                    const float s = dl - 0.01f;
                    pathAnchor_[h] = pathAnchor_[h] + d * (s / dl);
                    each([&](Totals& t) { t.armPath[h] += s; });
                }
            }
            // FASTEST HAND and the throws' energy: the speed as held (0.3.30; to 0.3.29 the smoothed speed, any under
            // 20 m/s: a tracking jump of a frame read up to 19.97 and set every span's record, the owner's, 12-12)
            const float held = heldSpeed(h);
            const bool real = held <= kHandCeiling;
            if (real) each([&](Totals& t) { t.fastestHand = std::max(t.fastestHand, held); });
            {   // (for the throws' look back)
                KeSample& ks = keHist_[h][keHead_[h]];
                ks.t = clock_;
                ks.ke = real ? 0.5f * mk * held * held : -1.f;
                keHead_[h] = (keHead_[h] + 1) % kKe;
                keN_[h] = std::min(keN_[h] + 1, kKe);
            }
            // the arm's energy against the body: its speed and its height (past 0.12 J of jitter: a hand raised 7 cm,
            // or moving at half a metre a second, counts)
            const Vec3 v = handRelVel_[h];
            const double E = 0.5 * mk * dot(v, v) + mp * kG * handRelF_[h].y;
            float share[kRegions];
            armShare(h, v, fwd_, right, !arm_[h].on || E >= arm_[h].last, speed, share);
            const double w = swingStep(arm_[h], E, 0.12, share, paid);
            if (w > 0) {
                each([&](Totals& t) { t.armWork += w; });
                addEnergy(w / kPosEff, paid);
            } else if (w < 0) {
                addEnergy(-w / kNegEff, paid);
            }
            // holding it out: the shoulder (from the neck, by the body's size) to the hand, across
            const Vec3 sh = neck + right * ((h == 1 ? 0.18f : -0.18f) * k) + Vec3{0, -0.15f * k, 0};
            const Vec3 d = p - sh;
            const float reach = std::min(std::sqrt(d.x * d.x + d.z * d.z), 0.75f * k);
            float hold[kRegions] = {};
            hold[h == 0 ? ARM_L : ARM_R] = 0.25f;
            hold[SHOULDERS] = 0.75f;
            addEnergy(kHoldWPerNm * kG * std::max(0.f, reach - 0.08f) * mh * dt, hold);
        }
    }
    liveW_ += (frameJ_ / dt - liveW_) * std::min(1.0, dt / 30.0);   // (about the last 30 s)
}

void Tracker::onThrow(int h) {
    each([](Totals& s) { ++s.throws; });
    if (h < 0 || h > 1 || keN_[h] < 2) return;
    auto at = [&](int i) -> const KeSample& { return keHist_[h][(keHead_[h] - 1 - i + 2 * kKe) % kKe]; };
    // the hand's fastest in the last 0.6 s (the event comes just after the release; online, a round trip later) ...
    // (from its held speed; a frame past the ceiling, -1, is no hand's and never counts)
    int pk = -1;
    float kePk = -1;
    for (int i = 0; i < keN_[h] && clock_ - at(i).t <= 0.6; ++i)
        if (at(i).ke > kePk) { kePk = at(i).ke; pk = i; }
    if (pk < 0) return;
    // ... and back from there to where the throw started: its slowest, before it speeds up again going back (the
    // wind-up's own swing), at most half a second back
    const double tPk = at(pk).t;
    float keLo = kePk;
    double tLo = tPk;
    for (int i = pk + 1; i < keN_[h] && tPk - at(i).t <= 0.5; ++i) {
        if (at(i).ke < 0) break;   // (past the ceiling: as far back as it can be told)
        if (at(i).ke < keLo) {
            keLo = at(i).ke;
            tLo = at(i).t;
        } else if (at(i).ke > keLo + std::max(0.5f, 0.1f * kePk)) {
            break;
        }
    }
    const float J = kePk - keLo;
    const float W = J / (float)std::max(0.05, tPk - tLo);
    each([&](Totals& s) {
        s.bestThrowJ = std::max(s.bestThrowJ, J);
        s.bestThrowW = std::max(s.bestThrowW, W);
    });
}

std::string Tracker::serialize() const {
    std::string o = "# Project Arena: your effort (MY STATS > EFFORT). Estimates from your movement and height,\n"
                    "# kept on this headset only. The game never sends them anywhere.\n";
    char b[128];
    snprintf(b, sizeof b, "effver=%d\nday=%d\neye=%.3f\nlastLevel=%d\n", kFileVersion, day, eyeHeight, lastLevel);
    o += b;
    putSpan(o, "last", last);
    putSpan(o, "today", today);
    putSpan(o, "all", all);
    for (int lv = 0; lv < kLevels; ++lv)   // (by level, 0.3.30: those played at)
        if (level[lv].seconds > 0 || level[lv].matches > 0) putSpan(o, kLevelKey[lv], level[lv]);
    return o;
}

bool Tracker::parse(const std::string& text) {
    bool any = false;
    int ver = 0;
    size_t i = 0;
    while (i < text.size()) {
        size_t e = text.find('\n', i);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(i, e - i);
        i = e + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        const double v = std::strtod(line.c_str() + eq + 1, nullptr);
        if (key == "effver") { any = true; if (v > 0 && v < 1e6) ver = (int)v; continue; }
        if (key == "day") { if (v > 0 && v < 1e8) day = (int)v; continue; }
        if (key == "eye") { if (std::isfinite(v)) eyeHeight = clampf((float)v, 0.90f, 2.30f); continue; }
        if (key == "lastLevel") { lastLevel = v >= 0 && v < kLevels ? (int)v : -1; continue; }
        const size_t dot = key.find('.');
        if (dot == std::string::npos) continue;
        const std::string span = key.substr(0, dot), field = key.substr(dot + 1);
        Totals* s = span == "last" ? &last : span == "today" ? &today : span == "all" ? &all : nullptr;
        for (int lv = 0; lv < kLevels && !s; ++lv)
            if (span == kLevelKey[lv]) s = &level[lv];
        if (s) setField(*s, field, v);
    }
    // a file from 0.3.30: its STANDARD was LIVELY WALLS alone, custom from 0.3.31 (STANDARD is the owner's save of
    // 2026-12-13): its minutes and matches go to CUSTOM, once (the next save writes this version)
    if (any && ver == 2) {
        level[3].add(level[1]);
        level[1] = Totals();
        if (lastLevel == 1) lastLevel = 3;
    }
    // a file from before 0.3.30: its FASTEST HAND and STRONGEST THROW (power and energy) were set by tracking jumps
    // (a frame's jump under 20 m/s counted; the owner's read 19.95-19.97 m/s for every span, 12-12), so they're left
    // out, once: the next save writes this version. Every total is kept as it was
    recordsReset = false;
    if (any && ver < 2) {
        for (Totals* s : {&last, &today, &all}) {
            recordsReset = recordsReset || s->fastestHand > 0 || s->bestThrowW > 0 || s->bestThrowJ > 0;
            s->fastestHand = s->bestThrowW = s->bestThrowJ = 0;
        }
    }
    return any;
}

bool Tracker::save(const std::string& path) const {
    // written whole beside it (<path>.tmp, flushed to the storage), then put in its place in one step: a save cut off
    // part way (the app closed as it pauses, the battery out) leaves the last good file, not half of one, which parse
    // would have read as far as it went and the next save made the loss for good (the code review, 2026-12-05)
    const std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    const std::string s = serialize();
    bool ok = std::fwrite(s.data(), 1, s.size(), f) == s.size();
    ok = std::fflush(f) == 0 && ok;
#ifdef _WIN32
    ok = _commit(_fileno(f)) == 0 && ok;
#else
    ok = fsync(fileno(f)) == 0 && ok;
#endif
    ok = std::fclose(f) == 0 && ok;
    if (ok) {
#ifdef _WIN32
        ok = MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;   // (rename won't replace a file there)
#else
        ok = std::rename(tmp.c_str(), path.c_str()) == 0;
#endif
    }
    if (!ok) std::remove(tmp.c_str());
    return ok;
}

bool Tracker::load(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string s;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0 && s.size() < (1u << 20)) s.append(buf, n);
    std::fclose(f);
    return parse(s);
}

void Tracker::clearAll() {
    last = today = all = Totals{};
    for (Totals& s : level) s = Totals{};
    eyeHeight = 1.62f;
    std::fill(heightBins_, heightBins_ + kBins, 0.f);
    heightTime_ = heightCheck_ = 0;
    liveW_ = 0;
    pause();
}

}   // namespace effort
