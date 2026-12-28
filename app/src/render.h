// GLES 3.0 renderer for Project Arena's baked assets (.mdl / .tex, see tools/build_open_assets.py).
#pragma once
#include "gl.h"
#include <string>
#include <vector>
#include <map>
#include "math3d.h"


// SH_LIGHTMAP: baked (Cycles) diffuse lighting in the diffuse texture (uv1) x tint, plus glossy reflections of the
// arena: emissive.rgb = specular colour F0, emissive.a = gloss strength.
enum ShaderKind : uint32_t { SH_LIT = 0, SH_COURTMASK = 1, SH_ADDITIVE = 2, SH_UNLIT = 3, SH_TRANSLUCENT = 4, SH_LIGHTMAP = 5, SH_ARENA_REFLECTION = 6 };
// material flags: bit 0 two-sided; bit 4 avatar pattern (SH_LIT: the DrawParams pattern mask on uv0);
// bits 8..11 avatar colour channel (1 primary, 2 secondary, 3 glow, 4 skin, 5 visor, 6 hair, 7 trim; 0 = none),
// or a team end's light / glow / glass (8 the blue end, 9 the orange end: NATIONS recolours them, setSideColors);
// bit 7 a soft line (SH_ADDITIVE: a ribbon turned about its line to face the eye, render.cpp kVS uSoftLine)
enum : uint32_t { MAT_TWOSIDED = 1, MAT_PATTERN = 16, MAT_DESIGN = 32, MAT_CLOTH = 64, MAT_SOFTLINE = 128 };   // CLOTH: garment fabric   // DESIGN: mask texture R trim, G glow, B white
inline uint32_t matChannel(uint32_t flags) { return (flags >> 8) & 15u; }
inline uint32_t matFabric(uint32_t flags) { return (flags >> 12) & 7u; }   // MAT_CLOTH's cloth (0.3.33): tools/fabrics.py, render.cpp kFabric
// SH_LIT: emissive.a = gloss (reflections of the arena; visors, polished armour)

struct Material {
    uint32_t shader = SH_LIT;
    float tint[4] = {1, 1, 1, 1};
    float emissive[4] = {0, 0, 0, 0};
    uint32_t uv = 0, flags = 0;
    GLuint diffuse = 0, mask = 0;
    bool eye = false;   // an eyeball (its texture's name has "eye" or "iris"): THE EYES, render.cpp
};

struct Section { uint32_t first, count, material; };

// CODE RAIN: where a part's surface ends, as rings its columns fall from (Model::rainRing; in the part's own bind space):
// the middle (x, z), radii, the height, and the 16 sectors round it its outline covers (bit k: angles k/16 of a turn from
// -x, as atan2(z, x) + pi runs); a drawn ring in the world (Renderer::drawCodeRain)
struct RainShape { float cx = 0, cz = 0, rx = 0, rz = 0, y = 0; uint32_t mask = 0; };
struct RainRing { Vec3 top, ax, az; float rx = 0, rz = 0; uint32_t mask = 0; };

struct Model {
    GLuint vao = 0, vbo = 0, ibo = 0;
    std::vector<Section> sections;
    std::vector<Material> mats;
    Vec3 bmin, bmax;
    std::vector<Vec3> secMin, secMax;   // each section's bounds (model space; the court's foul lines are found by them)
    std::vector<Section> sideSections;   // the floor's: each section's upright faces (THE FLOOR IN ONE PASS; loadModel)
    bool skinned = false;   // v3 model: per-vertex bone indices / weights (avatar bodies)
    // FAR AWAY (0.3.22; <model>.lod, tools/make_lods.cpp): the same vertices, about a quarter of the triangles, each
    // section's own; DrawParams::distant draws them. lodType: GL_UNSIGNED_SHORT or GL_UNSIGNED_INT; 0: none
    GLuint vaoLod = 0, iboLod = 0;
    std::vector<Section> lodSections;
    GLenum lodType = 0;
    int lid = -1;   // BLINKING: a head's own eyes and lids (render.cpp kLids), -1: not a head
    bool ownSkin = false;   // FACE 5 and 6: the skin lit as in 0.3.27, untinted (render.cpp kOwnSkin)
    int rainRings = 0;          // CODE RAIN: its end's outline, a ring for each leg (or one for a hem all round); 0: none
    RainShape rainRing[2];
    std::vector<GLuint> ownTextures;   // textures made for this model alone (gltf_model.cpp): freeModel frees them
    bool valid() const { return vao != 0; }
};

// BLINKING (render.cpp kLids): a FACE's eyes and upper lids, measured off its head model
struct LidShape {
    const char* model;
    float c[3], r;               // the right eye's centre and the eyeball's radius (head space, m)
    float browD, browN[3];       // the brow line: a plane past which the brows' section is the brows (no lashes)
    float up[12], turn[12];      // across the eye: the upper lid's rim and how far it turns to shut (degrees)
    float top[12], bottom[12];   // ... the opening seen from the front, its top and bottom (eyeball radii)
    float uv[2];                 // the upper lid's skin, where its texture has it (FACE 5 and 6 paint theirs)
};

// a skirt's sway (TENNIS SKIRT / KILT, <model>.swish): the body's radii as a texture, the hips' centre and the most a
// vertex moves (c: x, z, max, 0), the rows (p: first row's height, 1 / row step, rows, columns), its height (waist, hem)
struct SwishShape { GLuint tex = 0; float c[4] = {0, 0, 0, 0}, p[4] = {0, 0, 0, 0}; float waistY = 0, hemY = 0; int kind = 0; };

struct DrawParams {
    float tintMul[4] = {1, 1, 1, 1};
    float emissiveAdd[4] = {0, 0, 0, 0};
    float alphaMul = 1.f;
    int forceShader = -1;
    bool mirrored = false;   // negative-determinant model matrix: flip front-face winding
    float glassMul = 1.f;    // translucent (glass) sections' opacity times this (PASSTHROUGH > GLASS WALLS)
    float glowMul = 1.f;     // additive (glowing) sections' brightness times this (the PC spectator's ARENA GLASS)
    // PASSTHROUGH: PORTAL (the owner, 2026-12-14): the world plane where the virtual side begins, (ux, uz, start, soft):
    // drawn in full where x*ux + z*uz is under start, nothing (your room) past it, a soft band of width soft between
    const float* portal = nullptr;
    // ... and its WINDOW (the owner, 2026-12-14 evening: PORTAL's WIDTH and HEIGHT dials): (half-width, top, soft edge,
    // 1 the far side only through it / 2 a court: your side whole, the far side through it); null or 0 sides: open
    const float* portalWin = nullptr;
    // AROUND THE ARM (0.3.33; not with a portal): the shield left out where its own arm still goes through it: 8 floats, a
    // point on the arm (world) and minus the clear distance round it (m, 2 cm soft past it), the arm's way (unit), 0
    const float* armHole = nullptr;
    float uvOff[2] = {0, 0};   // additive: UV scroll
    float erode = 0.f;         // additive: dissolve threshold 0..1
    uint64_t skip = 0;         // sections (the first 64, by index) not drawn
    int only = -1;             // >= 0: only this section is drawn
    // avatars: per-channel colours (index = material channel, 8 entries; rgb multiply the material tint),
    // a fresnel rim light (rgb * a) and the suit pattern mask (R -> channel 2 colour, G -> channel 3 glow)
    const float (*channels)[4] = nullptr;
    float rim[4] = {0, 0, 0, 0};
    GLuint pattern = 0;
    const Mat4* bones = nullptr;   // skinned models: the 9 avatar bone matrices (avatar.h BONE_*; bind -> world, before `model`)
    // THE REACH: the body bending at the waist: bone 0 (the torso) is `pelvis` below the waist, bones[0] above it, blended
    // over the waist by the bind-space height (avatar.h kWaistLow / kWaistHigh); null: the torso one piece
    const Mat4* pelvis = nullptr;
    Vec3 chestMotion{};   // bind-space display offset, for the current flexible feminine tops and attached pulses
    Vec3 beardMotion{};   // FACIAL HAIR's (bind space; each vertex by its UV1.x share)
    const float* twist = nullptr;   // FOREARM and UPPER ARM TWIST: 16 vec4 (avatar::Rig::twist); null: none
    // YOUR FOREARMS IN YOUR CUFFS: 8 floats, in the model's space: the plane where an arm ends (n.xyz unit, d: n.p > d
    // past it), then its end's middle on it and how far back the arm narrows to that point (rounded, darkening: no cut
    // face); every vertex past the plane goes to the point; null: none
    const float* armCut = nullptr;
    // CLASSIC's CUFF: 24 floats, in the model's space, for each forearm (left, right): its end and the cuff band's
    // inside radius at the front (xyz, r; r 0: none), the way toward the elbow and how far the cuff goes (xyz, len),
    // the forearm's bone, the band's front edge along it, the band's inside radius at its back; null: none
    const float* armFit = nullptr;
    // ARM GAP (the owner, 2026-12-14 night, the elbow's underside in the mirror): a top's skin drawn from both sides, so
    // where a bent elbow folds the arm's skin inside out it shows skin, not a hole through the arm
    bool skinBothSides = false;
    // TENNIS SKIRT / KILT: the swing (x, z, twist, lift: avatar::Swish) and the garment's shape (its .swish file)
    const float* swish = nullptr;
    float swishFlow[2] = {0, 0};   // (HOPLITE CLOAK: its ripple's phase (rad) and size (m where the weight is 1))
    const struct SwishShape* swishShape = nullptr;
    // hair under headgear: a tuckTexture() (per direction from tuckC, model space, the radius the hair stays inside)
    GLuint tuck = 0;
    float tuckC[3] = {0, 0, 0};
    // printed on a skinned garment (NATIONS: the flag on the jersey's back and chest): up to two boxes in the model's
    // bind space (decal[i]: bind space -> a unit box, x / y across the print, z through the cloth); the texture is
    // printed where the cloth lies inside a box and faces along its +z, so it bends with the cloth
    int decals = 0;
    Mat4 decal[2];
    GLuint decalTex = 0;
    float patch[4] = {0, 0, 0, 0};   // (a team's: sewn on, its corners round, its stitched edge this colour (linear); [3] 0: a plain print)
    bool distant = false;   // the model's lighter triangles if it has them (Model::vaoLod: an avatar far away)
    // the floor's mirrored court (FLOOR REFLECTIONS, 0.3.27): x how deep under the floor it fades (m: half as bright
    // at 0.83 x, nearly gone at 2 x), y how much is left looking straight down (1 at a grazing look across the floor); 0: none
    float reflFade[2] = {0, 0};
    // BUILD's own bodies (0.3.27): every vertex moved, before skinning, by this 3D grid over the rest pose (0: none)
    GLuint shapeTex = 0;
    float shapeMin[3] = {0, 0, 0}, shapeInv[3] = {0, 0, 0};
    float blink = 0.f;   // BLINKING (0.3.28): how far the eyelids are closed, 0 open .. 1 shut (main.cpp blinkAt)
    // THE FLOOR IN ONE PASS (0.3.30; lean only, lightmap sections: main.cpp floorBakeReady): 2 the floor being baked
    // (Renderer::floorBakeBegin), 1 the floor drawn from its bake (in the blended pass, over what is there, no depth written)
    int floorBake = 0;
    // CODE RAIN (code_rain.h; skinned avatar parts): 8 floats: the part's end (bind-space height), the dissolve band's
    // height over it, the time (s), the strength (0..1: the distance fade); the avatar's glow (rgb) and its seed; null: none
    const float* rain = nullptr;
};

class Renderer {
public:
    uint64_t drawCalls = 0;   // draws handed to the graphics driver (the CPU's cost of a frame goes by these; the perf line)
    uint64_t trisDrawn = 0;   // triangles submitted through draw() (the game logs it per frame: performance checks)
    // DrawParams::reflFade for every draw() that has none of its own (the players in the floor: drawn by the avatar's
    // own code, which makes its own DrawParams); 0 0 after
    float reflFadeAll[2] = {0, 0};
    // a BUILD's grid (<name>.grd, tools/bake_build_shapes.py) as a 3D texture; its box's corner and 1 / size; 0 if missing
    GLuint makeEnvCube();   // (the stadium's reflection: kFS's arenaEnvRough as a cube, render.cpp)
    // THE FLOOR IN ONE PASS (0.3.30, the PICO 4 at 72 with the look kept): the court's floor as its layers came out through
    // the blending, seen from straight above, made into a texture: floorBakeBegin, the floor drawn (DrawParams::floorBake
    // 2, its own blending), floorBakeEnd. box: x0 x1 z0 z1, the texture's edges. Lean programs only. false: can't
    bool floorBakeBegin(int w, int h, const float box[4]);
    void floorBakeEnd();
    GLuint floorBakeTexture() const { return floorBake_.tex; }
    GLuint loadShapeGrid(const char* name, float mn[3], float inv[3]);
    bool init();
    bool hasArenaReflection() const { return arenaCube_ != 0; }
    // (the bake has the default ends: a country or a SIDE COLOR needs the live mirrors; a crowd flare alone keeps it,
    // or every cheer swapped the floor between the two looks for a second: the code review, 2026-12-06)
    bool canReflectArenaFloor() const { return arenaCube_ && floorHex_ && !customSides_ && eye_.y > 0.01f; }
    void drawArenaFloorReflection(float brightness, float fadeDepth, float downShare);
    bool loadModel(const char* name, Model& out);
    // a model from memory (gltf_model.cpp: a controller's model, 0.3.28), its freeing, and textures from memory
    bool createModel(Model& m, const void* verts, uint32_t nv, bool skinned, const uint32_t* idx, uint32_t ni,
                     const std::vector<Section>& secs, const std::vector<Material>& mats, const char* name);
    void freeModel(Model& m);
    // a model's vertices replaced (the same count and layout: THE LIVE HAND, posed on the CPU each frame)
    // FAR AWAY for a model made at run time: its lighter triangles over the same vertices, a section for each of its own
    void addFar(Model& m, const std::vector<uint32_t>& idx, const std::vector<Section>& secs);
    void updateVertices(Model& m, const void* verts, size_t bytes);
    GLuint createTexture(int w, int h, const uint8_t* rgba, bool srgb);
    // pass 0 = opaque, pass 1 = blended
    void draw(const Model& m, const Mat4& model, const DrawParams& dp, int pass);
    void beginEye(const Mat4& view, const Mat4& proj, const Vec3& eyePos);
    // CODE RAIN (code_rain.h): glyph columns falling from where an avatar's legs end, in one additive draw: up to 4 rings
    // (each leg's cut, a skirt's or a cloak's hem), fall how far down (m); rgb the glow, strength the distance fade, t the
    // time (s), seed the avatar's own
    void drawCodeRain(int n, const struct RainRing* rings, float fall, const float rgb[3], float strength, float t, float seed);
    void setTeamColors(const float c0[4], const float c1[4], float glow0, float glow1);
    // NATIONS: the two ends' colours for the arena's team-marked materials (channels 8 / 9); off = as built
    void setSideColors(bool on, const float c0[3], const float c1[3], bool custom);   // custom: a country or SIDE COLOR
    // simple geometry
    void drawSphere(const Vec3& c, float r, const float rgba[4], bool additive);
    void drawBox(const Mat4& model, const float rgba[4], bool additive);
    void drawText(const std::string& s, const Pose& pose, float height, const float rgba[4]);   // 7-segment HUD text
    // UI BATCH (0.3.27): flat panels and lines of text collected between uiBegin and uiEnd, then drawn in two draws: the
    // panels in the order given, then the text over them, each in its own colour. (The avatar builder's two panels were
    // some 200 draws an eye, panels and text taking turns, each line of text a fresh buffer; on a Quest 3 their drawing
    // took 13-14 ms of a frame's CPU and held the builder to 63-70 frames a second, 2026-11-27.) As drawPanel and drawText
    // draw them, but for the order: the text after every panel of the batch, so a panel given after a line of text
    // doesn't cover it
    void uiBegin();
    void uiQuad(const Mat4& model, const float rgba[4]);
    void uiText(const std::string& s, const Pose& pose, float height, const float rgba[4]);
    void uiEnd();
    void drawQuad(const Mat4& model, const float rgba[4], bool additive);
    void drawPanel(const Mat4& model, const float rgba[4]);   // unlit, alpha-blended UI quad
    void drawDisc(const Mat4& model, const float rgba[4]);    // ... a disc of radius 1 in XY, facing +Z (both sides)
    // unlit and solid (rgb; drawn in the opaque pass, 0): it hides what is behind it from the graphics chip, which then
    // doesn't draw it (the lobby balcony's floor, 2026-11-21: the start screen over its budget)
    void drawPanelSolid(const Mat4& model, const float rgb[3]);
    // additive camera-facing glow sprite; tex 0 = soft gaussian blob, 1 = soft ring. Faces `viewer`, rolled by `roll`.
    void drawSprite(const Vec3& c, float size, const float rgba[4], const Vec3& viewer, int tex = 0, float roll = 0.f);
    // flat sprite lying in the plane with normal `n` (e.g. a glow on the floor)
    void drawSpriteFlat(const Vec3& c, float size, const float rgba[4], const Vec3& n, int tex = 0);
    // GLOW BATCH (0.3.33): the soft-blob sprites given between glowBegin and glowEnd, camera-facing and flat, in one draw.
    // They only add light, so their order changes nothing: the same picture (FIREBALL BLITZ's twelve fireballs were some
    // 500 draws a frame, half of them these, and a Quest 3 fell to 75-85 frames a second; ASTROBLEEM's log, 2026-12-26)
    // MANY AT ONCE: draws that only add light, given between these two, in one instanced draw for each model's section
    bool instOff = false;   // (to compare: PA_INSTCHECK)
    void instBegin();
    void instEnd();
    void glowBegin();
    void glowEnd();
    // a row of n flat sprites' soft blobs (size across, `spacing` apart along the pose's x, blob i weighted w[i], the first
    // at -x; flipX: at +x) drawn as one additive quad: their sum made once into a texture of its own (`slot`, 0..3; made
    // again if the row changes). The same light as the n sprites, one layer of blending where they were up to three
    // (THE TEAM ACCENTS, 2026-12-12: 96 sprites a frame, 8 rows now; the PICO 4's blending is dear)
    void drawGlowRow(int slot, const Pose& pose, bool flipX, int n, float size, float spacing, const float* w,
                     const float rgba[4]);
    // a soft dark blob lying in the plane with normal `n`, darkening what's under it by up to `alpha` (contact shadows)
    void drawShadowFlat(const Vec3& c, float size, float alpha, const Vec3& n);
    GLuint softTexture(int kind);   // the sprites' soft blob (0) or soft ring (1), for blended marks
    // camera-facing additive light ribbon through pts[0..n) (oldest first); width/alpha taper toward the tail
    void drawRibbon(const Vec3* pts, int n, float width, const float rgba[4], bool taper = true);   // taper: a trail (thin, faint tail)
    // several ribbons in one upload and one draw (each its own colour, carried in its vertices), the same
    // look as drawing each with drawRibbon: one triangle strip, the ribbons joined by degenerate triangles
    struct Ribbon { const Vec3* pts; int n; float width; float rgba[4]; bool taper; };
    void drawRibbons(const Ribbon* rs, int count);
    GLuint texture(const char* name, bool srgb) { return loadTexture(name, srgb); }   // tex/<name>.tex, cached
    // a hair tuck map (w x h radius bytes, rows from straight down; tools/build_open_assets.py write_tuck) as a texture
    GLuint tuckTexture(int w, int h, const uint8_t* v);
    GLuint swishTexture(int cols, int rows, const float* v);
    void drawScreenTexture(GLuint tex, float alpha, bool behind = false);   // full-view overlay (cross-fades), bottom-up texture
    // a finished frame (sRGB texture, premultiplied, transparent behind) to the bound framebuffer as straight alpha for a
    // capture that keeps transparency (OBS Game Capture > Allow Transparency); additive glows become see-through light
    void transparentOut(GLuint srgbTex);
    void fadeToRoom(float k);   // PASSTHROUGH: the whole image (colour and coverage) times 1 - k: the room shows through
    // PASSTHROUGH: the things that stay solid (the owner, 2026-12-14: the ball, the players and bots, their shields, the
    // strike zones). setKeeper marks what is drawn next as one of them. setSolidKeepers (a passthrough view): they cover
    // the room (alpha 1; glows by their brightness), where they had let it show through. setKeepPhase (PEEK: KEEP BALL):
    // 1 everything but them, 2 only them (drawn again over the fade), 0 all
    void setKeeper(bool k) { keeper_ = k; }
    void setSolidKeepers(bool on) { solidKeepers_ = on; }
    void setKeepPhase(int ph) { keepPhase_ = ph; }
    bool keepPhaseNow() const { return keepPhase_ == 1; }
    bool gated() const { return (keepPhase_ == 1 && keeper_) || (keepPhase_ == 2 && !keeper_); }
    // PORTAL: a dark box far round the arena, solid where it is on the virtual side (nothing of your room shows there)
    void drawBackdrop(const float portal[4], const float rgb[3], const float* win = nullptr);
    // PASSTHROUGH > WINDOW with environment depth: on the given quads (the court's walls, just outside the glass), fill
    // in rgba *under* what is drawn wherever the real surface there (depth texture array, layer = eye) is nearer
    // than the quad: things in your room inside the court stop showing through the glass
    void drawDepthBacking(const Mat4* quads, int n, GLuint depthTex, int layer, const Mat4& depthView, const Mat4& depthProj,
                          float nearZ, float farZ, const float rgba[4]);
    // a quad showing a texture: flipV for render targets (bottom-up), false for loaded images
    // uv: a part of the texture (scale u, scale v, offset u, offset v; for loaded images), e.g. one strip of a flag
    void drawTexturedPanel(const Mat4& model, GLuint tex, const float rgba[4], bool flipV = true, const float* uv = nullptr);

    // GRAPHICS (0.3.22). COLOR GRADING: the filmic grade at the end of every surface's shading, from the next beginEye
    void setGrade(bool on) { grade_ = on; }
    void setGradeK(float exposure, float saturation) { gradeExp_ = exposure; gradeSat_ = saturation; }   // (its strengths)
    // THE CUTAWAY (the PC spectator's preset cameras, 2026-11-19): until set again with n = 0, what the main shader draws
    // within w of any of n planes (n.xyz, d: the points where dot(n, p) = d; up to 4) is left out, where (y - y0) * sign
    // > 0 (sign -1: below y0, the floor's mirror image); roof (null: none): its height, footprint and shape (as uRoof in
    // the shader), what lies within w of it inside the footprint left out too. Nothing is left out while n = 0 and no
    // roof (the default)
    void setCut(int n, const float (*planes)[4], float y0, float sign, float w, const float* roof = nullptr);
    const Vec3& eyePos() const { return eye_; }
    // FAR AWAY off for everything (pictures: --nofar, to compare), or on (the default)
    void setFarOff(bool off) { lodOff_ = off; }
    // PHYSICALLY BASED CHARACTERS (0.3.28, charLight): on by default; off, the avatars lit as in 0.3.27 (to compare, and
    // to measure: gpu_profile)
    void setCharacterLighting(bool pbr) { charPBR_ = pbr; }
    bool characterLighting() const { return charPBR_; }
    // AVATAR LIGHT (2026-12-11, the owner's choice for the PICO 4: "Yes, that one"): on, every draw of a player (one with
    // the team's rim light) goes through a second main program, made from the same shaders with PA_AVLIGHT: the avatars
    // in 0.3.28's lighting (the 0.3.27 one) and without blinking, nothing else changed; half the main program's cost
    // per pixel. Made the first time it is asked for. Only for this headset's own picture: the others see their own
    void setAvatarLight(bool on) { avLight_ = on || avForce_; }   // (avForce_: PA_AVLIGHT_ENV=1, the PC's pictures)
    bool avatarLight() const { return avLight_; }
    // AVATAR LIGHT made now and warmed: the next players' draws (a dozen) each drawn once more through it with nothing
    // written to the picture, so the driver has built all it needs before the guard's step (the owner, 2026-12-12: "this
    // should be seamless"; Adreno builds a program's code at its first draws)
    void prepareAvatarLight() { if (!avProg_ && !avTried_) initAvLight(); avWarmLeft_ = avProg_ ? 12 : 0; }
    // THE LEAN SHADER (2026-12-11, the PICO 4's frame rate: GRAPHICS TEST 382 found every big surface about twice as dear
    // as in 0.3.26.1, none on its own the cause, as the one shader everything is drawn with has nearly doubled since):
    // on, a draw with nothing of the avatars' (no skinning, prints, patterns, designs, eyes, lids, rim, shape or tuck)
    // goes through a second program, the same kVS and kFS with PA_LEAN defined, everything only the avatars use left
    // out. The same picture (pixel for pixel on the PC); off (the default until a headset shows it helps), as before
    void setLeanEnvironment(bool on) { leanOn_ = on && leanReady_; }
    bool leanEnvironment() const { return leanOn_; }
    void setLeanSplit(bool on) { leanSplit_ = on; }   // (off: 383's one lean program for every kind; GPU PROFILE "lean")
    void setLeanNoGloss(bool on) { leanNoGloss_ = on; }   // (off: lit draws without gloss in the lit program; GPU PROFILE)
    void setLeanEnvMath(bool on) { leanEnvMath_ = on; }   // (on: the lightmap's reflection worked out, not looked up; GPU PROFILE)
    uint64_t leanDrawn = 0;
    uint64_t avDrawn = 0;     // (draws through AVATAR LIGHT's program: the game sees the first frame drawn with it)   // (of trisDrawn, the triangles drawn through the lean program)
    // a mesh of the game's own making (v: position, normal, uv a vertex; one section, one material: set m.mats[0])
    void buildMesh(Model& m, const std::vector<float>& v, const std::vector<uint32_t>& idx) { buildPrimitive(m, v, idx); }
    // BLOOM: the bright parts of a finished frame (`src`, an sRGB texture w x h) blurred and their light added to
    // `dst` (a framebuffer holding that frame); `overAlpha`: only over what is drawn (passthrough's room, a keyed
    // background). Leaves `dst` bound, the viewport the frame's
    void bloom(GLuint src, int w, int h, GLuint dst, float threshold, float strength, bool overAlpha);
    void setBloomReloads(bool on) { bloomReloads_ = on; }   // (a measurement's: its targets read back in first, as to 0.3.32)
    // AMBIENT OCCLUSION and VIGNETTE (the PC spectator): `dst` (holding the frame `col`, its depth `depth`) darkened
    // where the depth says it is enclosed (ao: how much, 0 none; px, py the projection's x and y scale) and toward the
    // edges (vignette: how much at the corners). Leaves `dst` bound, the viewport the frame's
    void darken(GLuint col, GLuint depth, int w, int h, GLuint dst, float px, float py, float nearZ, float farZ, float ao, float vignette);

    Model sphere, box, quad, cylinder, disc;   // cylinder: radius 1, from y = -1 up to its top at y = 0 (the experimental platforms)

private:
    GLuint loadTexture(const std::string& rel, bool srgb);
    GLuint floorHex_ = 0, arenaCube_ = 0, envCube_ = 0;   // arena_reflection.cube and the end zones' hex: the floor's baked reflection
    GLuint prog_ = 0;
    GLuint depthProg_ = 0, alphaProg_ = 0;
    GLuint rainProg_ = 0;   // (CODE RAIN: drawCodeRain's program, made the first time; its uniforms' places below)
    bool rainTried_ = false;
    GLint rVP_ = -1, rEye_ = -1, rC_ = -1, rAx_ = -1, rAz_ = -1, rP_ = -1, rCol_ = -1, rSolid_ = -1, rSeed_ = -1, rRing_ = -1;
    GLuint rainVao_ = 0;
    GLint uRain_ = -1, uRainC_ = -1;
    bool sidesOn_ = false, customSides_ = false;
    float side_[2][3] = {{0.1f, 0.7f, 1.0f}, {1.0f, 0.4f, 0.1f}};
    GLint dMVP_ = -1, dModel_ = -1, dDepthVP_ = -1, dDepthView_ = -1, dNearFar_ = -1, dLayer_ = -1, dTex_ = -1, dCol_ = -1;
    GLint uShape_ = -1, uShapeMin_ = -1, uShapeInv_ = -1;
    GLint uChestMotion_ = -1, uBeardMotion_ = -1;
    GLint uPortal_ = -1, uSolidA_ = -1, uPortalWin_ = -1;
    bool keeper_ = false, solidKeepers_ = false;
    int keepPhase_ = 0;
    GLint uUVOff_ = -1, uErode_ = -1, uRefl_ = -1, uRim_ = -1, uPattern_ = -1, uPatCol_ = -1, uPatGlow_ = -1;
    GLint uSoftLine_ = -1, uEyeM_ = -1, uSoftMin_ = -1;
    GLint uSkinned_ = -1, uBones_ = -1, uBend_ = -1, uPelvis_ = -1, uTwist_ = -1, uTw_ = -1, uArmCut_ = -1, uArmEnd_ = -1, uArmFit_ = -1, uSwish_ = -1, uSw_ = -1, uSwC_ = -1, uSwP_ = -1, uSwF_ = -1, uDesign_ = -1, uDesCol_ = -1, uDesGlow_ = -1;
    GLint uChar_ = -1, uCloth_ = -1, uSkin_ = -1, uHair_ = -1, uEyeball_ = -1, uLid_ = -1, uLidA_ = -1, uLidB_ = -1, uLidT_ = -1, uLidG_ = -1, uLidY_ = -1, uLidS_ = -1, uLidUV_ = -1, uEyeCol_ = -1, uCharPBR_ = -1, uTuck_ = -1, uTuckC_ = -1, uDecals_ = -1, uDecalM_ = -1, uPatch_ = -1;
    bool charPBR_ = true;
    GLint uFab_ = -1;
    GLuint fabricTex_[8] = {};   // the weave of each cloth (matFabric), 0 open_fabric: the knit
    GLint uMVP_, uModel_, uShader_, uTint_, uEmissive_, uUV_, uHasDiffuse_, uHasMask_, uTeam0_, uTeam1_, uEye_, uLightDir_;
    Mat4 view_, proj_, viewProj_;
    Vec3 eye_;
    GLuint ribbonVao_ = 0, ribbonVbo_ = 0;
    GLuint ribbonsVao_ = 0, ribbonsVbo_ = 0;   // (drawRibbons')
    GLuint textVao_ = 0, textVbo_ = 0, textIbo_ = 0;   // drawText: a line's glyphs in one draw (2026-11-21)
    GLint uVColFade_ = -1;
    GLint uVColTint_ = -1;   // (UI BATCH: each vertex its own colour)
    struct InstVert { float m[12], tint[4], uv[2]; };   // (the matrix by rows)
    struct InstGroup { GLuint vbo = 0, ibo = 0, tex = 0; uint32_t first = 0, count = 0; GLenum type = 0; std::vector<InstVert> at; };
    struct InstVao { GLuint vbo, ibo, vao; };
    bool instOn_ = false;
    size_t instGroups_ = 0;            // (how many of inst_ this batch uses: their room kept)
    std::vector<InstGroup> inst_;
    std::vector<InstVao> instVaos_;
    GLuint instVbo_ = 0;
    bool instTake(const Model& m, const Mat4& model, const DrawParams& dp);
    struct GlowVert { float p[3], nrm[3], uv[2], c[4]; };
    void glowQuad(const Mat4& m, const float rgba[4]);
    bool glowOn_ = false;
    std::vector<GlowVert> glow_;
    GLuint glowVao_ = 0, glowVbo_ = 0, glowIbo_ = 0;
    size_t glowCap_ = 0;
    struct UiVert { float p[3], nrm[3], uv0[2], uv1[2]; uint8_t c[4]; };
    std::vector<UiVert> uiQuads_, uiText_;
    bool uiOn_ = false;
    GLuint uiVao_ = 0, uiVbo_ = 0, uiIbo_ = 0, whiteTex_ = 0;
    size_t uiCap_ = 0;   // (quads the index buffer covers)
    void uiGlyphs(std::vector<UiVert>& out, const std::string& s, const Mat4& m, float height, const float rgba[4]);
    float team0_[4] = {0.1f, 0.7f, 1, 1}, team1_[4] = {1, 0.4f, 0.1f, 1};
    std::map<std::string, GLuint> texCache_;
    void buildPrimitive(Model& m, const std::vector<float>& v, const std::vector<uint32_t>& idx);
    // GRAPHICS' passes (their programs made when first used) and their pictures
    enum { PP_BLOOM_PRE, PP_BLOOM_DOWN, PP_BLOOM_UP, PP_BLOOM_OUT, PP_AO, PP_AO_BLUR, PP_DARKEN, kPostProgs };
    static constexpr int kBloomLevels = 5;   // (a quarter of the frame, then halved four times)
    GLuint postProgram(int k);
    void samplers();
    GLuint postProg_[kPostProgs] = {};
    GLuint bloomTex_[kBloomLevels] = {}, bloomFbo_[kBloomLevels] = {};
    int bloomLW_[kBloomLevels] = {}, bloomLH_[kBloomLevels] = {};
    int bloomW_ = 0, bloomH_ = 0;
    bool bloomReloads_ = false;
    GLuint aoTex_[2] = {}, aoFbo_[2] = {};
    int aoW_ = 0, aoH_ = 0;
    GLuint linear_ = 0, nearest_ = 0;
    bool grade_ = false, lodOff_ = false;
    float gradeExp_ = 1.35f, gradeSat_ = 1.12f;
    GLint uGradeK_ = -1, uGrade_ = -1, uCutN_ = -1, uCut_ = -1, uCutY_ = -1, uRoof_ = -1;
    // the main program's uniforms as last set (0.3.27): a value set again as it already is doesn't go to GL. Each draw
    // set some fifty, nearly all unchanged (a panel's quad as many as an avatar's part), and with the avatar builder's
    // two hundred draws an eye a Quest 3 ran it at 60 frames a second (2026-11-27). Every write to these uniforms goes
    // through su*(); matrices, which change from draw to draw, go to GL as they are
    struct UVal { int n = 0; bool isInt = false; float f[4] = {0, 0, 0, 0}; int i = 0; };
    static constexpr int kUCache = 256;
    UVal ucacheAll_[4][kUCache];      // (one for each main program: the standard one, AVATAR LIGHT's, and each's DISSOLVE)
    UVal* ucache_ = ucacheAll_[0];    // (the bound one's)
    // AVATAR LIGHT: the second main program, and both programs' uniform places. The members (uTint_ and the rest, and
    // g_uUVRect) hold the bound program's; useMain() puts the other's in, so draw() and su*() work on either unchanged
    static constexpr int kMainU = 112;
    GLint* mainPtr_[kMainU] = {};
    const char* mainName_[kMainU] = {};
    GLint mainLoc_[4][kMainU] = {};
    int mainN_ = 0, mainCur_ = 0;
    struct GlowRow { GLuint tex = 0; int n = 0; float size = 0, spacing = 0, w[16] = {}, peak = 1.f; };   // (drawGlowRow)
    GlowRow glowRows_[4];
    GLuint avProg_ = 0;
    bool avLight_ = false, avTried_ = false, avForce_ = false, avWarming_ = false;
    int avWarmLeft_ = 0;
    unsigned avGen_ = 0;
    // CODE RAIN's DISSOLVE programs (the 0.3.32 review): the main shaders (2) and AVATAR LIGHT's (3) with PA_DISSOLVE, the
    // only ones that write gl_SampleMask: a program that writes it moves the depth test after the shader on every pixel
    // it draws, so only a draw with CODE RAIN on goes through them. Made when first asked for; failed: the plain one
    GLuint disProg_[2] = {};
    bool disTried_[2] = {};
    unsigned disGen_[2] = {};
    bool initDissolve(int av);
    // (the bones, waist and arm twists each main program holds: a body's parts share them, sent once, not once a part:
    // the owner's match in THE SQUARE, 2026-12-24, 83 fps, the CPU's drawing 10 ms)
    struct RigSent { float bones[144], pelvis[16], twist[64]; bool b = false, p = false, t = false; } rigSent_[4];
    bool armFitLive_[4] = {};   // (CLASSIC's CUFF: whether that main program holds one, draw())
    float arenaMaxLod_ = 0.f;   // (the arena cube's last mip: a main program made later needs it)
    void mainLoc(GLint& l, const char* name);
    void mainDefaults(GLuint p);
    bool initAvLight();
    void useMain(int which);
    // THE LEAN SHADER: its programs, one for each kind of surface (PA_SH: only that kind's code, so each pixel holds the
    // registers its own kind needs; SH_TRANSLUCENT shares SH_LIT's), their uniforms' places (the main program's draw()
    // values copied over: leanSync) and their values as last set
    bool leanReady_ = false, leanOn_ = false, leanSplit_ = true, leanNoGloss_ = true, leanEnvMath_ = false;
    enum { LU_MVP, LU_MODEL, LU_SHADER, LU_TINT, LU_EMISSIVE, LU_UV, LU_UVRECT, LU_HASDIFFUSE, LU_HASMASK, LU_VCOLFADE,
           LU_VCOLTINT, LU_UVOFF, LU_ERODE, LU_SOFTLINE, LU_EYEM, LU_REFL, LU_EYE, LU_SOFTMIN, LU_LIGHTDIR, LU_TEAM0, LU_TEAM1,
           LU_GRADE, LU_GRADEK, LU_CUTN, LU_CUT, LU_CUTY, LU_ROOF, LU_FLOORBAKE, LU_PORTAL, LU_SOLIDA, LU_PORTALWIN, kLeanU };
    static constexpr int kLeanVars = 7;
    struct LeanVar { GLuint prog = 0; GLint loc[kLeanU] = {}; UVal val[kLeanU]; unsigned gen = 0; };
    static constexpr int kLeanInst = kLeanVars + 3;   // (MANY AT ONCE's, optional as the two before it)
    LeanVar lean_[kLeanVars + 4];   // (then: no PA_SH, every kind's code, as in 383: setLeanSplit(false); then the lightmap
                                    //  with its reflection worked out: setLeanEnvMath(true); then THE FLOOR IN ONE PASS's)
    struct FloorBake {   // (THE FLOOR IN ONE PASS: the texture, and what floorBakeBegin keeps to put back)
        GLuint tex = 0, fbo = 0;
        GLenum fmt = 0;
        int w = 0, h = 0;
        GLint fboWas[2] = {}, viewport[4] = {}, blendFn[4] = {};
        GLfloat clearWas[4] = {};
        bool depthWas = false, blendWas = false, cullWas = false, scissorWas = false, maskWas = true, srgbWas = false;
        bool gradeWas = false;
        Mat4 view, proj;
        Vec3 eye;
        int cutN = 0;
        float cut[4][4] = {}, cutY[3] = {}, roof[4] = {};
    } floorBake_;
    static int leanVar(uint32_t sh, float gloss) {   // (lit and translucent with no gloss: the last, without its code)
        static const int k[7] = {0, 1, 2, 3, 0, 4, 5};
        return (sh == SH_LIT || sh == SH_TRANSLUCENT) && gloss <= 0.f ? kLeanVars - 1 : sh < 7 ? k[sh] : 0;
    }
    void leanSync(LeanVar& v, const Mat4& mvp, const Mat4& model);
    void initLean();
    unsigned globalsGen_ = 0;   // (beginEye's and setCut's calls; each lean program's gen: the last it has)
    float softMin_ = 0.f, cut_[4][4] = {}, cutY_[3] = {0, 0, 0}, roof_[4] = {0, 0, 0, 0};
    int cutN_ = 0;
    void su1i(GLint l, int v);
    void suf(GLint l, int n, const float* v);
    void su1f(GLint l, float a) { suf(l, 1, &a); }
    void su2f(GLint l, float a, float b) { const float v[2] = {a, b}; suf(l, 2, v); }
    void su3f(GLint l, float a, float b, float c) { const float v[3] = {a, b, c}; suf(l, 3, v); }
    void su4f(GLint l, float a, float b, float c, float d) { const float v[4] = {a, b, c, d}; suf(l, 4, v); }
    void su3fv(GLint l, const float* v) { suf(l, 3, v); }
    void su4fv(GLint l, const float* v) { suf(l, 4, v); }
};
