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
#include <map>
#include <string>
#include <vector>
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
    // THE TALK BUTTON LIT (0.3.30): what each bone slot carries, by its joint's name (PART_*; slot 0, the still rest of
    // the model, none), and the middle of the vertices on it at rest, in the model's space (hasCentre: it carries some),
    // so one part can be drawn alone over the rest (gltfPartBones)
    enum { PART_NONE, PART_TRIGGER, PART_GRIP, PART_A, PART_B, PART_X, PART_Y, PART_STICK, PART_MENU, PART_SYSTEM };
    uint8_t part[9] = {};
    bool hasCentre[9] = {};
    Vec3 centre[9];
};

// glb: the whole file; name: for the log. false (and out untouched) when the file can't be read as glTF 2.0 binary.
// rig: when given and the model has a skin whose joints include a trigger or a grip with a pressed pose in its
// animation, the model is made skinned and rig filled (else rig->count is 0 and the model still)
bool gltfToModel(Renderer& r, const uint8_t* glb, size_t size, Model& out, const char* name, std::string* err = nullptr,
                 GltfRig* rig = nullptr);
// ...in its two halves: everything but the graphics calls, on any thread, then the upload (EVERYONE'S OWN CONTROLLER: a
// player who comes in mid-match with a controller not seen yet is no hitch)
struct GltfPrepared {
    struct Image { int w = 0, h = 0; std::vector<uint8_t> rgba; };
    std::map<int, Image> images;   // (by the picture's place in the file)
    std::vector<uint8_t> vertices;
    uint32_t vertexCount = 0;
    bool skinned = false;
    std::vector<uint32_t> indices;
    std::vector<Section> sections;
    std::vector<uint32_t> farIndices;   // (FAR AWAY: gltfReadFar's, none without it)
    std::vector<Section> farSections;
    std::vector<Material> materials;
    std::vector<int> imageOf;      // (each material's picture, -1 none)
    std::map<int, GLuint> textures;   // (the upload's so far)
};
bool gltfPrepare(const uint8_t* glb, size_t size, GltfPrepared& out, const char* name, std::string* err = nullptr,
                 GltfRig* rig = nullptr);
// FAR AWAY: a model's lighter triangles from its .lod (tools/ctl_lods.py); false and none when it isn't this model's
bool gltfReadFar(GltfPrepared& p, const uint8_t* lod, size_t size);
// (one graphics step a call, a picture or at the end the mesh, so a frame takes one: 0 more to do, 1 in, -1 failed)
int gltfUploadStep(Renderer& r, GltfPrepared& p, Model& out, const char* name);

// the 9 bone matrices for a rigged model (DrawParams::bones): trigger and squeeze 0..1, each part pressed that far
void gltfRigBones(const GltfRig& rig, float trigger, float squeeze, Mat4 bones[9]);

// THE TALK BUTTON LIT (0.3.30): the bones that draw one part (GltfRig::PART_*) alone, as gltfRigBones places it, grown
// `grow` times about its own middle; every other slot, the still rest of the model with them, shrunk to a point inside it
// (their triangles nothing). centre: the part's middle as placed, in the model's space. false: the rig has no such part
bool gltfPartBones(const GltfRig& rig, float trigger, float squeeze, int part, float grow, Mat4 bones[9], Vec3* centre);

// a joint's part by its name (GltfRig::PART_*): the headset's own models ("b_trigger_grip", "b_button_y",
// "b_thumbstick") and the WebXR ones ("xr_standard_squeeze...", "a_button...")
int gltfPartOfName(const std::string& name);
