// THE CONTROLLER IN YOUR HAND on PC VR: the controllers' models from SteamVR (XR_EXT_render_model with
// XR_EXT_interaction_render_model), which has no XR_FB_render_model. A thread of its own asks for them (each takes
// SteamVR about 140 ms: never on the frame loop) and the game picks them up when they are in.
// Only a controller the gauntlets are known to fit is handed on: the Quest 3's Touch Plus, known by its shape. Any other
// leaves the hands as they were, with a line in the log.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
#include <openxr/openxr.h>

namespace ctlext {

// the extensions to enable, all three or none
inline constexpr const char* kExtensions[3] = {"XR_EXT_uuid", "XR_EXT_render_model", "XR_EXT_interaction_render_model"};

// asks for both hands' models from now on, until both are in or it has asked long enough (once a session: a second call
// for the same one does nothing)
void begin(XrInstance instance, XrSession session);
// hand h holds another controller now: its model asked for again
void again(int h);
// the thread ended and waited for (3 s at most, should SteamVR hang): before the session or the instance is destroyed
void end();
// hand h's model, once, when it has come in: a glb as Quest's own is (its origin the grip pose, its trigger and grip
// button joints with a pressed pose), so what reads and fits that one does for this one too
bool take(int h, std::vector<uint8_t>& glb);

// SteamVR's glb of a Touch Plus made into such a glb; false (glb untouched) when it is any other controller
bool asTouchPlus(std::vector<uint8_t>& glb, int h);

}   // namespace ctlext
