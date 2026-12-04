// glTF binary (.glb) -> a drawable Model, at run time: the controllers' models (THE CONTROLLER IN YOUR HAND, 0.3.28; from
// astrobleem's controllers patch, 2026-12-01):
// every node's mesh in its place in the scene (its transforms applied), its triangles grouped by material; a material's
// base colour (factor x texture, PNG or JPEG, decoded by stb_image) on the lit shader. Morph targets, cameras and lights
// are left out; so is any node whose name has "touched_value" in it (the WebXR controller models' touchpad dot, shown
// only while a thumb is on the pad) or "batteryIndicator" (the headset's models' battery quad, shown by the system).
// A skin is read only for a GltfRig: the parts that move with the trigger and the grip.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include "render.h"

// THE CONTROLLER IN YOUR HAND: a controller's trigger and grip button, which move with the player's (the headset's own
// models, XR_FB_render_model: skinned, each part a joint, pressed at some moment of the model's one animation). Each such
// joint: its slot in the model's bones (DrawParams::bones; 0 is the rest of the model, unmoved), its rest and pressed
// local poses (the pressed one: the animation's key furthest from rest), and what is around it (A: its parent's world
// matrix; B: its own rest local matrix inverted, then A inverted), so the part is A * local(pressed amount) * B
struct GltfRig {
    struct Joint {
        int slot = 0;
        int role = 0;   // 1 the trigger, 2 the grip
        Vec3 restT{0, 0, 0}, pressT{0, 0, 0}, scale{1, 1, 1};
        Quat restQ, pressQ;
        Mat4 A, B;
    };
    Joint joint[8];
    int count = 0;   // (none: the model is drawn still)
};

// glb: the whole file; name: for the log. false (and out untouched) when the file can't be read as glTF 2.0 binary.
// rig: when given and the model has a skin whose joints include a trigger or a grip with a pressed pose in its
// animation, the model is made skinned and rig filled (else rig->count is 0 and the model still)
bool gltfToModel(Renderer& r, const uint8_t* glb, size_t size, Model& out, const char* name, std::string* err = nullptr,
                 GltfRig* rig = nullptr);

// the 9 bone matrices for a rigged model (DrawParams::bones): trigger and squeeze 0..1, each part pressed that far
void gltfRigBones(const GltfRig& rig, float trigger, float squeeze, Mat4 bones[9]);
