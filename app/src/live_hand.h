// THE LIVE HAND: your own hand round the controller as the headset itself poses it (OpenXR XR_EXT_hand_tracking with
// XR_EXT_hand_tracking_data_source's CONTROLLER source: Meta's Capsense on Quest, SteamVR's skeletal input), the
// fingers lifting off the controller when yours do. WebXR's generic-hand (hand_live_<side>.mdl, MIT licence), its bones
// the OpenXR hand joints themselves, skinned on the CPU (about 1500 vertices a hand) from the 26 joints each frame.
// contrib/props/controllers/make_live_hand.py makes the model and its weights (hand_live_<side>.skw).
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
#include "math3d.h"

namespace livehand {

constexpr int kJoints = 26;   // XrHandJointEXT: 0 palm, 1 wrist, 2-5 thumb, 6-10 index ... 21-25 little

struct Skin {
    uint32_t nv = 0;
    std::vector<uint8_t> jw;     // nv x (4 joints, 4 weights / 255)
    std::vector<uint8_t> rest;   // the .mdl's own vertices (44 bytes each: position, normal, uv0, uv1, colour)
    Mat4 ibm[kJoints];           // inverse bind matrices (the rest pose's joints, inverted)
};

// .skw and its .mdl -> s; false if they don't belong together
bool parse(const uint8_t* skw, size_t skwSize, const uint8_t* mdl, size_t mdlSize, Skin& s);

// the 26 joints (in the space the hand is drawn in) -> the posed vertices (out: nv x 44 bytes, the .mdl's layout)
void pose(const Skin& s, const Pose joints[kJoints], std::vector<uint8_t>& out);

// a joint set the hand can be drawn from: every joint where it can be (finite, the hand under 30 cm across, each
// bone shorter than 12 cm)
bool plausible(const Pose joints[kJoints]);

}  // namespace livehand
