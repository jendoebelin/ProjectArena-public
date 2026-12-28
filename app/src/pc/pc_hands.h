// BARE HANDS ON A PC. On Quest the headset says when a hand is bare (it holds a simple controller, or a hand's own
// profile). SteamVR passes a bare hand to a game as a Touch controller, so here it is told by where the finger joints
// come from (XR_EXT_hand_tracking_data_source): the cameras' (UNOBSTRUCTED) or a held controller's. The pinch and the
// menu's gesture come from the joints too: SteamVR keeps the left palm's own pinch (the index finger's) for its menu,
// as it keeps the controller's menu button. No OpenXR here, so the rules can be tried without a headset
// (app/tests/test_pchands.cpp). Joints as XrHandJointEXT: 0 palm, 1 wrist, 5 the thumb's tip, 10 15 20 25 the fingers'
#pragma once
#include <algorithm>
#include "../math3d.h"

namespace pchands {

constexpr double kBareAfter = 0.25, kHeldAfter = 0.10;   // (seconds: a frame or two of either isn't a change)
struct Which {   // which a hand is: bare or not
    bool bare = false;
    double camSince = -1, ctlSince = -1;
    // held, cams: this frame's joints from a controller, from the cameras. Both: the controller. Neither (out of view,
    // asleep): as it was, so a hand lost behind the back doesn't turn into a controller. True when it changed
    bool step(bool held, bool cams, double now) {
        if (held) cams = false;
        if (!cams) camSince = -1; else if (camSince < 0) camSince = now;
        if (!held) ctlSince = -1; else if (ctlSince < 0) ctlSince = now;
        const bool was = bare;
        if (!bare && cams && now - camSince >= kBareAfter) bare = true;
        if (bare && held && now - ctlSince >= kHeldAfter) bare = false;
        return bare != was;
    }
};

// the thumb's tip to the index's: 1 pinched (within 1.5 cm), 0 from 4.5 cm on
inline float pinch(const Pose J[]) { return std::clamp((0.045f - length(J[5].p - J[10].p)) / 0.030f, 0.f, 1.f); }

// THE MENU: the palm turned to your face, the thumb's tip on the middle finger's, the index, ring and little fingers out
// (a fist round a ball, or the index's pinch, isn't it). J and head in the same space
inline bool menuPose(const Pose J[], const Vec3& head) {
    const Vec3 palm = J[0].p, to = head - palm;
    if (length(to) < 0.05f) return false;
    if (dot(J[0].q.rotate({0, -1, 0}), normalize(to)) < 0.6f) return false;   // (OpenXR: a palm's -Y is out of it)
    if (length(J[5].p - J[15].p) > 0.025f || length(J[5].p - J[10].p) < 0.035f) return false;
    const float size = std::max(0.05f, length(J[12].p - J[1].p));
    for (int tip : {10, 20, 25})
        if (length(J[tip].p - palm) < 0.70f * size) return false;
    return true;
}
constexpr double kMenuHold = 0.4;   // (as holding Y: controls.h)
struct MenuHold {
    double since = -1;
    bool step(bool posed, double now) {
        if (!posed) { since = -1; return false; }
        if (since < 0) since = now;
        return now - since >= kMenuHold;
    }
};

// where a bare hand points, when the runtime gives no aim of its own: from the shoulder through the index's knuckle
inline Pose aimRay(const Pose J[], const Pose& head, int h) {
    Vec3 f = head.q.rotate({0, 0, -1});
    f.y = 0;
    f = length(f) > 1e-3f ? normalize(f) : Vec3{0, 0, -1};
    const Vec3 right = {-f.z, 0, f.x};
    const Vec3 sh = head.p + Vec3{0, -0.20f, 0} + right * (h == 0 ? -0.17f : 0.17f);
    const Vec3 from = J[7].p, d = normalize(from - sh);
    const float yaw = std::atan2(-d.x, -d.z), up = std::asin(std::clamp(d.y, -1.f, 1.f));
    return {Quat::axisAngle({0, 1, 0}, yaw) * Quat::axisAngle({1, 0, 0}, up), from};
}

}   // namespace pchands
