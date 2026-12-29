// Project Arena avatars option tables and colour palettes, the body rig (torso, neck and two-bone IK arms
// solved from the tracked head and hands) and avatar.cfg persistence. Platform independent and unit-tested;
// drawing and the in-game builder live in avatar_draw.cpp.
// Avatar parts are separate models (tools/blender/make_avatar.py):
//   head space   origin = between the eyes (the HMD pose), +X right, +Y up, -Z forward: av_head, av_hair_N,
//                av_gear_N, av_visor_N, av_mask_N
//   torso space  origin = neck base, yaw-only (upright), -Z forward: av_torso_N (scaled by the build)
//   bone space   joint at the origin, the bone runs down -Y for its natural length, front = -Z, outside = +X
//                (right side; the left side is drawn mirrored): av_upper_N, av_fore_N, av_neck
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "game.h"

namespace avatar {

// (CH_EYE: no material uses it; the eyes' colour for the renderer, a 1 when one is chosen: EYE COLOR)
enum Channel { CH_NONE = 0, CH_PRIMARY, CH_SECONDARY, CH_GLOW, CH_SKIN, CH_VISOR, CH_HAIR, CH_TRIM, CH_EYE, CH_COUNT };

// builder rows, in display order
enum Field { F_SUIT, F_BUILD, F_PATTERN, F_PRIMARY, F_SECONDARY, F_GLOW, F_HAIR, F_HAIRCOLOR, F_HEADGEAR, F_VISOR,
             F_VISORTINT, F_MASK, F_SKIN, F_LOWER, F_BODY, F_GAUNTLET, F_FACE, F_NATION, F_FACIALHAIR, F_SIDECOLOR,
             F_EYECOLOR, F_COUNT };
// FACE shares AvatarDesc::body (sent raw, no spare byte): bit 0 = the body type, bits 1-2 = the face. Older builds wrap
// body % 2, so they still see the right body type (with its first face).
// FACE 5 and 6 (0.3.27, the owner, 2026-11-26: "add them properly"; four more characters, as variations like any
// other): the face's third bit rides in VISOR TINT's top bit (kFaceHighBit; tints use 0-5), the least seen of the
// spare bits. Older builds read FACE 5 / 6 as FACE 1 / 2 (their 2 bits) and that tint as SMOKE (0): only a face
// shield's tint, and only for a FACE 5 / 6 wearing one
constexpr int kFaces = 6;
constexpr uint8_t kFaceHighBit = 0x80;
// FACIAL HAIR (0.3.27, the owner, 2026-11-27: "longer beard, mustache, and goatee options"): NONE, MUSTACHE, GOATEE,
// SHORT BEARD, LONG BEARD, fitted to every face (tools/build_facial_hair.py), in the hair colour. It rides in VISOR
// TINT's bits 3-5 (kFacialHairBits; tints use bits 0-2). Older builds read a tint out of range and wear SMOKE: only a
// face shield's tint, only with a beard; they show no facial hair
constexpr uint8_t kTintBits = 0x07, kFacialHairBits = 0x38;
constexpr int kFacialHairShift = 3;
inline int facialHairOf(const AvatarDesc& d) { return (d.visorTint & kFacialHairBits) >> kFacialHairShift; }
// EYE COLOR (0.3.28, the owner, 2026-11-29: "eye color options to the avatar menu especially now that they blink"):
// STANDARD (the face's own eyes), natural shades and fantasy ones, the iris recoloured as it is drawn (render.cpp kFS).
// It rides in MASK's bits 3-7 (kEyeBits; masks use bits 0-2). Older builds read a mask out of range and wear none: only a mask,
// only with a chosen eye colour; they show the face's own eyes
constexpr uint8_t kMaskBits = 0x07, kEyeBits = 0xF8;   // (EYE COLOR: bits 3-7, up to 32)
constexpr int kEyeShift = 3;
inline int maskOf(const AvatarDesc& d) { return d.mask & kMaskBits; }
inline int eyeColorOf(const AvatarDesc& d) { return (d.mask & kEyeBits) >> kEyeShift; }
inline int bodyType(const AvatarDesc& d) { return d.body & 1; }
inline int faceOf(const AvatarDesc& d) {
    return (((d.body >> 1) & 3) | ((d.visorTint & kFaceHighBit) ? 4 : 0)) % kFaces;
}

// NATION (country presets: the team jersey in the flag's colours, that end of the court, flags on the banners). The
// country number (1.., 0 = none; app/src/nations.inc, append-only) rides in spare bits sent with the avatar: its low
// 5 bits in body bits 3-7, its high 3 bits in gauntlet bits 5-7 (GAUNTLET itself uses bits 0-4). Older builds (0.3.5
// and before) don't know it: they show such a player with FACE 1 and, for countries above 31, the first gauntlet.
struct Nation {
    const char* code;      // "USA"
    const char* name;      // "UNITED STATES"
    const char* flag;      // texture "flag_usa" (192 x 128)
    uint8_t kit[3][3];     // jersey: main, trim, accent (sRGB)
    float team[2][3];      // the glow colour for that end of the court, and a second choice (linear, brightest 1)
};
int nationCount();
const Nation* nation(int n);                   // nullptr for 0 (none) or out of range
// SIDE COLOR (0.3.27; the owner, 2026-11-27: "If there isn't a way for the player to choose their side color, we need to
// add it"; "When the player chooses to do country, the side color fills that side, if they choose modifications off of
// that, it breaks the country code and moves into regular custom no country representations no flags"): your end of the
// arena and your ball in a colour you choose, without a country. It rides where the country does (the same 8 bits, from
// kSideBase up), so the two can't both be on; older versions read a country out of their range: none, blue and orange
constexpr int kSideBase = 241;
// TEAM LOGO (0.3.28; astrobleem's 30 teams; the owner, 2026-12-01: "a separate preset just like country flag, team
// logos, replace all flag placements with these team logos"): the teams are countries in every way the game has one
// (their logo where a flag goes, their kit, their end's glow), numbered from here; the builder lists them apart
constexpr int kFirstTeam = 206;
inline bool isTeam(int n) { return n >= kFirstTeam && n < kSideBase; }
inline int rawNationOf(const AvatarDesc& d) { return ((d.body >> 3) & 31) | ((d.gauntlet >> 5) << 5); }
inline int nationOf(const AvatarDesc& d) { const int n = rawNationOf(d); return n < kSideBase ? n : 0; }   // (a country)
inline int sideColorOf(const AvatarDesc& d) { const int n = rawNationOf(d); return n >= kSideBase ? n - kSideBase + 1 : 0; }
inline int gauntletOf(const AvatarDesc& d) { return d.gauntlet & 31; }
// GAUNTLET: 0-2 the plate gauntlets (STRIKER, TITAN, PHANTOM), 3 the CONTROLLER (the lancer in a glove), 4-7 the
// grapple gauntlets (GRAPPLER, ARC CLAW, REGALIA, CLASSIC: plate gauntlets whose fingers open on the trigger)
constexpr int kGauntletStyles = 8;
// the gauntlets a player can pick: CLASSIC (7) taken out (the owner, 2026-12-18: "I do not like our classic gauntlet"); its
// code and models kept, but a 7 (a saved look, another game's) is STRIKER here, as in 0.3.31. 8 puts it back
constexpr int kGauntletChoices = 7;
// and CONTROLLER (3), your own hand round the controller, for now (the owner, 2026-12-24: "technically the energy ball should
// be too spicy for you to touch barehanded"): passed over in the choices, a 3 is STRIKER, its code and models kept. true
// puts it back
constexpr bool kControllerLook = false;
inline bool gauntletOffered(int k) { return k >= 0 && k < kGauntletChoices && (k != 3 || kControllerLook); }
inline bool plateGauntlet(int k) { return k != 3 && k >= 0 && k < kGauntletStyles; }
inline bool grappleGauntlet(int k) { return k >= 4 && k < kGauntletStyles; }
// THE CONTROLLER IN YOUR HAND: where the forearm ends in that glove, in hand h's own grip frame (main sets it once the
// headset's controller model for that hand is in: the glove sits round the real controller; until then the lancer's
// wrist ring)
void setControllerWrist(int h, const Vec3& p);
// THE LIVE HAND (astrobleem's): where your own hand's wrist is (the forearm's end, in hand h's own grip frame) while the
// headset poses your hands (main.cpp); the arm reaches it in place of the CONTROLLER hand's. Only for the hand whose
// frame is exactly `grip` (yours: anyone else's keeps the CONTROLLER hand's wrist)
void setLiveWrist(int h, bool ok, const Vec3& inGrip, const Pose& grip);
// EVERY GAUNTLET ROUND THE CONTROLLER (0.3.28): the plate and grapple styles (a bit each) drawn round the controller in
// hand h, and where the forearm ends in that hand (its own grip frame); the arm reaches it in place of the cuff's, and
// your own hand's live wrist (setLiveWrist) when the headset poses it
void setRoundWrist(int h, uint32_t styles, const Vec3& inGrip);
// SUIT 18 PELURU LAYERED DRESS (PR #30): its skirt takes the LOWER BODY's place, and it has hoop earrings (av_top_18e)
constexpr int kSuitDress = 18;
// SUIT 19 DRAGON SILK QIPAO, 20 CHERRY POODLE SKIRT (0.3.27, the owner's outfit kits, 2026-11-27): dresses as the PELURU
// dress is, their skirts in the LOWER BODY's place; the poodle skirt sways (av_top_20_*.swish). Their own colours (silk,
// felt), not MAIN or TRIM COLOR; under a COUNTRY KIT of MY OUTFIT their country versions, in the flag's colours
// (av_top_19c_* / av_top_20c_*, tools/build_country_kits.py). Older versions see GRID RUNNER
constexpr int kSuitQipao = 19, kSuitPoodle = 20;
inline bool fullDress(int suit) { return suit == kSuitDress || suit == kSuitQipao || suit == kSuitPoodle; }
// The machines (0.3.28, the owner, 2026-11-29; tools/build_sentinel.py): SCARAB, SUIT 21 and HEADGEAR 11 (a gunmetal
// android with wiggling antennae, av_gear_11a: they swing as hair does), and the SENTINEL suit, SUIT 22 (a machine's
// ribbed frame: astrobleem's idea, our model; worn with any head; its skull helmet taken out, the owner, 2026-11-30).
// SCARAB's head is a whole head: no hair, beard, face shield or mask is drawn under it (their rows greyed in the
// builder). Older versions: GRID RUNNER and no headgear. Bots: one in eight is a machine, SCARAB's head over either suit
constexpr int kSuitScarab = 21, kGearScarab = 11, kSuitSentinel = 22;
// SUIT 23, 24 HOPLITE CUIRASS and HOPLITE CLOAK, HEADGEAR 12 HOPLITE HELM (ProjectArena-public PR #32, astrobleem;
// contrib/outfit/hoplite-cuirass, contrib/headgear/hoplite-helm; tools/import_hoplite.py): leather strips that sway
// (swishKind 3), the cloak's version its cloak too (4). The pull request asked for 21, 22 and 11, which 0.3.28's
// machines had taken. Older versions: GRID RUNNER and no headgear
constexpr int kSuitHoplite = 23, kSuitHopliteCloak = 24, kGearHoplite = 12;
// LOWER BODY 7 HOPLITE PTERUGES: the cuirass's leather strips as a lower body of their own, worn with any suit (the owner,
// 2026-11-30: "The skirt of the outfit should go in the lower body items separate of the suit"); they sway (swishKind 3).
// The HOPLITE CLOAK's cloak sways on its own (capeKind 4: a second swing, so cloak and skirt each move their own way),
// and the helm's horsehair, av_gear_12a, swings as hair does (the brush in three sections, the tassel hanging)
constexpr int kLowerHoplite = 7;
// SUIT 25 JUNGLE FIELD SHIRT and 26 JUNGLE CROP TOP (0.3.33; astrobleem's Arena-Jungle-Explorer-Four-Outfits, 2026-12-19):
// olive explorer shirts, each on both bodies (the owner, 2026-12-19: every outfit on both, two outfits; his four tops
// joined in pairs: the field shirt open at the front, tucked on a feminine body; the cropped shirt, tied over a bra top
// on a feminine body). Both wear their own khaki UTILITY SHORTS (av_bottom_jungle_*) in the LOWER BODY's place (the row
// greyed, kept, as under a dress). Their own colours, not MAIN or TRIM COLOR, so bots never draw them (random()).
// Older versions: GRID RUNNER
constexpr int kSuitJungleField = 25, kSuitJungleCrop = 26;
inline bool jungleSuit(int suit) { return suit == kSuitJungleField || suit == kSuitJungleCrop; }
inline bool machineHead(const AvatarDesc& d) { return d.headgear == kGearScarab; }
// HIGH PIGTAILS under a helmet that closes round the sides of the head (GRID, RACER, HOOD, CREST, HORNED, VECTOR,
// HOPLITE): their tails, tied high where the helmet is, aren't drawn (the owner, 2026-11-30: "might make sense to hide
// them when certain helmets are selected"; pulled inside, they hung loose from under the helmet's back edge). Open
// headgear keeps them: HEADPHONES, CAP, the KABUTO and the SOMBRERO (they hang below its brim)
constexpr int kHairHighPigtails = 9, kHairDreadlocks = 10;
inline bool closedHelmet(int headgear) {
    return headgear == 1 || headgear == 2 || headgear == 3 || headgear == 4 || headgear == 7 || headgear == 8 || headgear == 12;
}
// DREADLOCKS under the same helmets: none of it drawn (the owner's screenshot, 2026-11-30, the HOPLITE HELM: "the hair
// is clipping into the back"). Those helmets reach down to the nape, so the locs were nearly all kept inside, held still
// with the head, while their free ends swung out over the back: broken pieces of locs on the shoulders. Nothing of them
// showed in front either. Open headgear keeps them, hanging as ever
inline bool hiddenUnder(const AvatarDesc& d) { return d.hair == kHairDreadlocks && closedHelmet(d.headgear); }
// SUIT 17 PELURU TUXEDO: its coat skirt goes right round the hips (the tails at the back), so every LOWER BODY under it
// is its own, kept inside the coat and out from under its hem (av_sbottom_17_<1-6>_*, tools/tuck_under_tuxedo.py, the
// TENNIS SKIRT's tools/build_tennis_skirt.py; the owner, 2026-11-28: "this tuxedo overlaps some lower body outfits and
// clips into the jacket"). With the HOPLITE PTERUGES the coat has no skirt (av_top_17s_*, the jacket to the waist) and
// the skirt is as ever (the owner, 2026-11-30: "The tuxedo outer part just looks odd when we add other lower bottoms,
// can we maybe remove it with the hoplite skirt?")
constexpr int kSuitTuxedo = 17;
inline bool coatWithoutSkirt(int suit, int lower) { return suit == kSuitTuxedo && lower == kLowerHoplite; }
// VECTOR and NIGHTFORGE's own shorts (LOWER BODY 1-4), the TUXEDO's own lower bodies (1-6): av_sbottom_<suit>_<lower>_*
inline bool ownLower(int suit, int lower) {
    return lower >= 1 && ((lower <= 4 && (suit == 14 || suit == 15)) || (lower <= 6 && suit == kSuitTuxedo));
}
void setNation(AvatarDesc& d, int n);
// the builder's COUNTRY order (0.3.23; the owner, 2026-11-20: "reordered by frequently chosen and then
// alphabetically ... if it's the first time chosen there isn't a frequent chosen"): the countries this player has
// chosen, the most often first (equal counts A-Z), then the rest A-Z by name, a leading "THE " left out (THE GALAXY
// under G). picks[n] is how often country n was chosen (n = 1..nationCount(); picks[0] unused); every country number
// comes back once. Nothing chosen yet: all of them A-Z. The country numbers themselves stay as they are (append-only)
std::vector<int> nationOrder(const int* picks, bool teams = false);   // (teams: TEAM LOGO's list, the teams only;
                                                                       //  else the countries only)
// COUNTRY KIT (0.3.22; the owner, 2026-11-18): with a country, TEAM JERSEY (as before, and the default) wears the team
// kit below; MY OUTFIT keeps your own suit, pattern and lower body and puts the country on them: its colours and its
// two prints. It rides in PATTERN's top bit, only with a country (sanitize clears it without one). Builds before 0.3.22
// read that as an unknown pattern, clear it and put the team jersey on, so they show such a player as before.
constexpr uint8_t kOwnKitBit = 0x80;
inline bool ownKit(const AvatarDesc& d) { return (d.pattern & kOwnKitBit) != 0 && nationOf(d) != 0; }
void setOwnKit(AvatarDesc& d, bool own);       // (only with a country)
// the look as drawn. With a country: the team kit (ARENA JERSEY, no pattern, athletic shorts, the nearest colour
// swatches, so builds that don't know countries still show a jersey in about the right colours), or with MY OUTFIT
// your own outfit and the nearest swatches; the COUNTRY KIT bit cleared. Without: unchanged
AvatarDesc uniform(const AvatarDesc& d);
// the look as sent to the others: uniform(), with MY OUTFIT's bit (so 0.3.22 shows your outfit; older builds the jersey)
AvatarDesc sentLook(const AvatarDesc& d);
// the colours of the two ends of the court (linear, brightest channel 1): blue / orange, or the players' countries;
// two close colours (FRANCE against the blue end, or the same country twice) move the second end to its other colour
// each end's colour from its player's country or SIDE COLOR (rawNationOf; 0: the end's own, blue / orange). The home
// end (0) has its own always; the away end (1), when too alike: a country its own alternative (of its three colours, the
// one furthest from its first), and if that's still alike, or with no country, the natural opposite of home's (the
// owner, 2026-11-27: "home team ... gets their real colors and the second player, away, gets a natural opposite, don't
// give them options for a second color")
void sideColors(int nation0, int nation1, float out[2][3]);
// a look that leaves its country for custom (SIDE COLOR, or a row the country decides, changed in the builder): as it
// looks (the team kit or MY OUTFIT in the flag's colours, as its own MAIN, TRIM and GLOW), without the country and flags
AvatarDesc leaveCountry(const AvatarDesc& d);
int nearestSideColor(const float rgb[3]);   // the SIDE COLOR nearest a colour (linear), 1 ..
const float* sideColorRGB(int i);           // SIDE COLOR i's colour (linear, brightest 1); nullptr for 0

int fieldCount(Field f);                       // number of options
const char* fieldName(Field f);
const char* optionName(Field f, int i);
// the next option in the builder's order (dir +1 / -1): HAIR COLOR and SKIN list their natural shades dark to light,
// then the fantasy ones (0.3.28; the numbers saved and sent stay as they were, new ones appended)
int stepOption(Field f, int cur, int dir);
uint8_t get(const AvatarDesc& d, Field f);
void set(AvatarDesc& d, Field f, int v);       // wraps into range
bool isColor(Field f);
// display colour of option i of a colour field (linear rgb); team = the wearer's team colour (for "TEAM")
void optionColor(Field f, int i, const float team[3], float out[3]);
void sanitize(AvatarDesc& d);

int presetCount();
const char* presetName(int i);
AvatarDesc preset(int i);
AvatarDesc randomLook(uint32_t seed);          // a random but coherent look (bots, the RANDOM button)

// colours for every channel, linear rgb + 1 (out[CH_NONE] = white)
void channelColors(const AvatarDesc& d, const float team[3], float out[CH_COUNT][4]);
bool neonHair(const AvatarDesc& d);            // hair glows (HAIR COLOUR = NEON)
const char* shownName(const AvatarDesc& d, Field f);   // an option's name as this look shows it (BUILD 5: LEAN or SOFT)
constexpr int kShapedBuild = 4;   // BUILD 4 and 5: bodies of their own, shaped by av_build_<m|f><4|5>.grd
const char* patternTexture(int pattern);       // "open_pat_..." or nullptr

std::string toText(const AvatarDesc& d);       // "suit=0\nbuild=1\n..." (avatar.cfg)
bool fromText(const std::string& s, AvatarDesc& d);

// ---------------------------------------------------------------- rig
// The skinned bodies (tools/build_body_parts.py, MPFB2): bind-pose joints in app space, origin = the neck base.
struct BodyBind { Vec3 eye, neckTop, shoulder[2], elbow[2], wrist[2], thumb[2]; };
const BodyBind& bodyBind(int body);
enum : int { BONE_TORSO, BONE_NECK, BONE_HEAD, BONE_UPPER_L, BONE_UPPER_R, BONE_FORE_L, BONE_FORE_R, BONE_CLAV_L, BONE_CLAV_R,
             BONE_COUNT };
struct Build { float width, depth, arm; bool curved; };   // torso x / z scale, arm thickness
Build buildOf(int build);

constexpr float kUpperArm = 0.285f, kForeArm = 0.265f, kNeck = 0.115f;   // natural bone lengths (m)
constexpr float kHeadScale = 1.0f;    // the MPFB heads are drawn at their true size

struct Bone {
    Vec3 a, b;        // joint -> joint
    Vec3 front;       // reference for the mesh's front (-Z); need not be perpendicular to the bone
    float natural;    // the mesh's authored length
};

struct Rig {
    Pose torso;                    // neck base, upright, -Z = facing
    Bone neck;
    bool arm[2] = {false, false};  // hand tracked
    Bone upper[2], fore[2];        // 0 = left, 1 = right
    Mat4 skin[BONE_COUNT];         // bind -> world for the skinned parts
    float gapCovered[2] = {0, 0};  // (THE ARM COVERS THE GAP: how much of it the arm is drawn longer by, m)
    Vec3 foreShort[2];             // (... and where the forearm would end without)
    float reachGap[2] = {0, 0};    // THE REACH: how far each forearm ends short of its gauntlet (m; the arm never stretches)
    Vec3 wrist[2];                 // THE WRIST BENDS: where each forearm is meant to end, in its gauntlet (fore.b, short by reachGap)
    // THE WRIST JOINT: the point each forearm and its cuff turn about (wrist, unless the joint took over: RigTuning
    // wristPivot), the forearm's line from it toward the elbow as a straight wrist holds it and the elbow's way from it
    // as drawn (world, unit), how far the joint took over (0 .. 1), and the wrist's bend as drawn (degrees, between them)
    Vec3 pivot[2], foreLine[2], foreTo[2];
    float pivotWeight[2] = {0, 0};
    float wristBend[2] = {0, 0};
    // THE REACH: the torso leans at the waist: below it the hips stay upright (pelvis: bone 0 there, bind -> world; the
    // shader blends it into skin[BONE_TORSO] over the waist, render.cpp); bent: it differs from the torso
    Mat4 pelvis;
    bool bent = false;
    float armScale = 1.f;          // ARM SIZING: the arms' length against the avatar's own
    // FOREARM TWIST (PR #25): the forearm bone turns with the hand (its front is the controller's top), so a turned hand
    // twisted the skin all at the elbow; the shader turns it back there, less and less toward the wrist (render.cpp).
    // 8 vec4, per forearm k (0 left, 1 right): [k] the bind elbow, 1 / (0.96 |d|^2); [2+k] d = bind elbow -> wrist, the
    // roll (rad); [4+k] the elbow (world), 1 / (0.96 length); [6+k] the forearm's axis (world). twisted: a roll to undo
    // ELBOW SWING: where each elbow wants to be round its shoulder-to-wrist line this frame (torso space: the unit way
    // out from the line, and the line's own way, shoulder to wrist), for stepRig; Ok: an arm bent enough to have one
    Vec3 elbowWant[2], elbowAxis[2];
    bool elbowWantOk[2] = {false, false};
    struct ElbowOf { Vec3 S, aim, C; float rho = 0.f; } elbowOf[2];   // (... its shoulder, wrist, circle: world)
    // UPPER ARM TWIST (0.3.27): the same for each upper arm against its collarbone, turned back at the shoulder, less and
    // less toward the elbow: twist[32..63], 8 more vec4 laid out as the forearms' (the bind shoulder and shoulder ->
    // elbow, the shoulder (world), the upper arm's axis); upperRoll: the roll (rad; with the rig's state it goes on past
    // half a turn from the last frame's)
    float twist[64] = {};
    float roll[2] = {0, 0};        // each forearm's turn against the upper arm's, untwisted (rad, -pi .. pi)
    float upperRoll[2] = {0, 0};
    bool twisted = false;
};

// TENNIS SKIRT and KILT (PR #25, his swish): a skirt's swing about the hips, one avatar's own: the hem trails the way
// the body moves and lags its turns, a damped spring, bounded; it starts afresh after a jump, a stall or a new skirt.
// Stepped with the rig (stepRig); the shader moves each vertex by it, by its weight, and keeps it out of the body
// (render.cpp uSwish)
struct Swish {
    int kind = -1;                       // 0 the tennis skirt, 1 the kilt, 2 the poodle skirt; -1 none
    bool ready = false;
    double time = 0;
    float px = 0, pz = 0, yaw = 0;       // the hips last step (world)
    float fvx = 0, fvz = 0, fturn = 0;   // their speed (m/s) and turn (rad/s), filtered
    float x = 0, z = 0, twist = 0;       // the swing, in the garment's frame (m, rad)
    float vx = 0, vz = 0, vt = 0;
    float flow = 0;                      // (the HOPLITE CLOAK: the ripple's phase, rad; faster as you move)
};
int swishKind(const AvatarDesc& d);      // the skirt worn: 0 tennis, 1 kilt, 2 poodle (a circle skirt), 3 the HOPLITE
                                         // SKIRT's strips, -1 none
int capeKind(const AvatarDesc& d);       // a cloak worn: 4 the HOPLITE CLOAK's, -1 none
float flowAmount(const Swish& s);        // the cloak's ripple now (m at its hem): a little at rest, more on the move
void stepSwish(Swish& s, int kind, float px, float pz, float yaw, double now);

// THE REACH (PR #25; ARM SIZING): one avatar's rig across frames, its own (never shared): the torso's
// smoothed turn and lean toward a hand out of reach, each shoulder's swing, and how long its arms have grown to the
// reach its hands show. Stepped once a frame (stepRig), read by every draw of that frame (solveRig).
// Cosmetic, bind-space upper-body follow-through. Never used by IK, hit tests or networking.
struct ChestMotion {
    int outfit = -1;
    double time = 0;
    Vec3 anchor{}, speed{}, offset{}, rate{};
};
// FACIAL HAIR's motion (0.3.27, the owner, 2026-11-27: "the beards will need some wave they can't be still and stiff"):
// a spring per avatar the chin's movement drives (the beard lags a move or a turn of the head, swings back and settles
// in a few waves), and a slow, slight sway of its own; bind / head-local metres. Each beard vertex moves by it times its
// own share (the model's UV1.x: LONG BEARD's point 1, the lower edge of a beard a little, a mustache's ends barely;
// tools/build_facial_hair.py), before skinning (render.cpp uBeardMotion). Cosmetic: nothing else reads it.
struct BeardMotion {
    int style = -1;
    double time = 0;
    Vec3 anchor{}, speed{}, offset{}, rate{};
    Vec3 out{};          // offset + the sway: what is drawn
    float phase = 0;     // (each avatar's sway its own)
};
struct RigState {
    bool started = false;
    double time = 0;              // (the caller's clock, s) when last stepped
    Vec3 torso{0, 0, 0};          // heading (world), pitch, roll
    Vec3 slide[2];                // each shoulder's swing toward its hand (m)
    float armScale = 1.f;         // 0.8 .. 1.35
    float reachPeak = 1.f;        // ARM SIZING: the longest reach the hands have shown lately (against the arm's own)
    double peakAt = 0;            // ... when a reach last came up to it
    Vec3 lastW[2];                // (each wrist last frame: a jump faster than a hand is tracking, not a reach)
    bool handSeen[2] = {false, false};
    Swish swish;                  // TENNIS SKIRT / KILT
    Swish cape;                   // HOPLITE CLOAK: its cloak, apart from any skirt
    ChestMotion chest;
    BeardMotion beard;            // FACIAL HAIR
    Vec3 elbowDir[2];             // ELBOW SWING: each elbow's way out from its shoulder-to-wrist line (torso space)
    bool elbowKnown[2] = {false, false};
    float elbowPush[2] = {0, 0};  // ... and turned on from there by this, out of the body (rad; RigTuning swingClear)
    // UPPER ARM TWIST: each upper arm's roll as last drawn, so the next goes on from it past half a turn instead of
    // flipping to the other side (kept by solveRig itself: the drawn rig is the one that knows it)
    mutable float upperRoll[2] = {0, 0};
    mutable bool upperKnown[2] = {false, false};
    // THE WRIST JOINT: how far each arm's joint has taken over (eased by stepRig's clock, RigTuning pivotRate: never a
    // jump of the forearm's end), as of the last clock tick (Base) and this one (Now)
    mutable float pivotBase[2] = {0, 0}, pivotNow[2] = {0, 0};
    mutable double pivotBaseAt[2] = {-1.0, -1.0}, pivotNowAt[2] = {-1.0, -1.0};
    // AT REST (0.3.30): each hand as last seen tracked (its grip in the head's place and heading then), and when (the
    // caller's clock): a hand that has just lost tracking is held there a moment, then eased down to its side
    HandInput seen[2];
    double seenAt[2] = {-1.0, -1.0};
    // THE WRIST BENDS (0.3.30): each arm as its body was last drawn (main.cpp drawAvatarBody), in its hand's grip frame
    // (the left's own, unmirrored): the forearm's line from the wrist toward the elbow, and where the forearm is meant to
    // end (Rig::wrist); known: that arm reached for its hand. The cuff on that hand turns with it (cuffTurn)
    Vec3 foreDir[2] = {{0, 0, 1}, {0, 0, 1}};
    Vec3 foreEnd[2];
    bool foreKnown[2] = {false, false};
    Vec3 foreB[2] = {{0, 0, 0}, {0, 0, 0}};   // (the forearm's end by the hand, in the grip's axes from it: the wrist strap)
    // THE WRIST JOINT: the cuff turns about foreEnd (Rig::pivot) carrying foreLine onto foreTurnTo (the elbow's way from
    // the joint), both grip frame, no further than kWristMostDeg until the joint takes over (pivotWeight: then all the way)
    Vec3 foreLine[2] = {{0, 0, 1}, {0, 0, 1}}, foreTurnTo[2] = {{0, 0, 1}, {0, 0, 1}};
    float pivotWeight[2] = {0, 0};
    // THE WRIST MEETS THE ARM (astrobleem's issue #36): each hand's drawn shift onto its forearm's end (grip frame, the
    // left's own), its weight (eased off while that hand holds the ball), when last eased (st.time), and the elbow
    Vec3 handShift[2];
    float shiftSlack[2] = {0, 0};     // (the gap left showing, m)
    float freeWeight[2] = {0, 0};     // (1: the hand is free of the ball)
    double shiftAt = -1.0;
    Vec3 foreElbow[2];
    // OFF ITS OWN SHIELD (0.3.33): the raised shield's pane on each hand, set by whoever draws the body before it is
    // stepped (main.cpp drawAvatarBody): the pane in the hand's grip frame (its normal the pane's y) and its half sizes
    // (soon: up, or about to be: the hand holds the ball it rises with; the elbow is on its way before the shield is there)
    struct Pane { bool up = false, soon = false; Pose at; float hx = 0.f, hz = 0.f; } pane[2];
    // HANDS OUT OF THE BODY (0.3.33): how far each hand is drawn moved out of the torso (world, m), and when last eased
    Vec3 outShift[2];
    double outAt = -1.0;
};

// Skeleton and arm-attachment values the rig uses, adjustable live in developer mode (MENU > SETTINGS > TUNING; the
// app keeps them in files/tuning.cfg). The defaults are the shipped rig. Right-hand / right-side values; the left
// side is mirrored.
struct RigTuning {
    Vec3 shoulder{0, 0, 0};                     // added to both shoulders (x = outward, y = up, z = back)
    float upperLen = 1.f, foreLen = 1.f;        // bone length scales
    float armThick = 1.f;                       // arm cross-section scale (with the build's)
    Vec3 elbowPole{0.35f, -1.0f, 0.25f};        // the elbow's pull: out, down, back (torso frame)
    float elbowPull = 0.12f;                    // how far toward the pole (m)
    // ELBOWS OUT OF THE BODY (owner, 2026-11-16): the elbow swings out once the arm is deeper in the torso than
    // elbowAllow (m); the arm kept clear by this share of its thickness (at rest it lies against the body by design)
    float elbowAllow = 0.010f, armClearShare = 0.6f;
    // THE ARMS HANG (the owner's jump rope, 2026-11-27): a hand this far and more below the shoulder (m, from-to) is
    // held by an arm hanging from it, the elbow at the side, by this share at most (0: off, the straight wrist only)
    float elbowHang = 0.9f, hangFrom = 0.20f, hangAt = 0.45f;
    // ELBOWS OUT, BEHIND (the owner's jump rope, 2026-11-27): a hand below the shoulder and this far behind it (m,
    // from-to) aims its elbow out to the side, by this share at most (0: off, the straight wrist only). From 12 cm
    // behind (the third take, small hops with the hands by the hips: from 4 cm in front, the elbows went out and the
    // wrists bent past 60 degrees 57% of the time, 7% before; now 7%)
    float elbowBehind = 1.f, behindFrom = 0.12f, behindAt = 0.26f;
    Vec3 behindPole{1.f, -0.6f, 0.3f};          // ... where it aims the elbow: out, up (down: less), back (torso frame)
    // ELBOWS OUT OF THE BODY: swung in rather than out only when out is this many times further round
    float clearInCost = 100.f;
    // NO WINGS: an elbow lower than this under the shoulder is swung out of the body no higher (m; 0: as high as it takes)
    float clearCap = 0.12f;
    // ELBOW SWING (the jump rope, 2026-11-27): how fast an elbow may swing round its shoulder-to-wrist line (radians a
    // second; 0: as each frame's rig puts it, as before). A real elbow swings; a rule that changes its mind jumped it
    float elbowSwing = 18.85f;
    // ... and on its way round, kept out of the body (on since 0.3.33): pushed, swing and push together no
    // faster than pushSpeed (radians a second)
    bool swingClear = true;
    float pushSpeed = 18.85f;
    // OFF ITS OWN SHIELD (0.3.33): an elbow whose forearm would go through its own raised shield swings to the shield's
    // near side, where that keeps the arm out of the body too and bends the wrist no further. Drawing only: the shield and its blocks are untouched
    bool shieldClear = true;
    // THE ARM COVERS THE GAP (0.3.33): the gap left showing at a hand that holds the ball (noteArms), covered by the arm
    // drawn that much longer, both bones by their share, for the moment it lasts
    bool gapCover = true;
    bool handsOut = true;                       // HANDS OUT OF THE BODY (0.3.33): handsOutOfBody
    bool swingLong = false;                     // ... the long way round when the short way is through the body (tried on for
                                                // 0.3.33: THE ROPE's elbows lifted like wings again, its upper arms spun)
    bool insideOut = true;                      // INSIDE OUT: the arms' bones turned so they can't flip (avatar.cpp)
    bool foreStraight = false;                  // ... the forearm's front from a straightened wrist (tried: its twist flipped more)
    bool upperTwist = true;                     // UPPER ARM TWIST: the upper arm's roll spread along it from the shoulder
    // THE WRIST JOINT (the owner's MOTION LOG, 2026-12-15, forearms crossed at the chest: "big gaps in the wrists"): a
    // plate gauntlet's forearm turns about the wrist's joint (the cuff's, kCuffPivot as cuffPose places it), not about
    // its own end deep in the cuff, once the straight wrist's elbow leaves the wrist bent more than pivotFrom degrees,
    // fully from pivotAt (below pivotFrom every arm is drawn as before), an arm reaching out excepted (its elbow straight
    // and its reach kept, as FULL REACH draws them: pivotReach). Off: the forearm's end fixed in the gauntlet
    bool wristPivot = true;
    float pivotFrom = 55.f, pivotAt = 85.f;
    float pivotReach[2] = {0.85f, 0.93f};       // ... none for a hand this far out (from - to, the arm's length's share)
    float pivotFront[2] = {0.02f, 0.12f};       // ... only for a hand in front of its shoulder (m, from - to; behind it
                                                // the arm's own rules hold: THE ARMS HANG, ELBOWS OUT BEHIND, NO WINGS)
    float pivotRate = 5.f;                      // ... taken over or given back no faster than this (a share a second)
    float reach = 0.09f;                       // the shoulder follows a hand out of reach by up to this (m; 7 cm
                                                // until the cuff moved under the fist, 2026-11-16, its wrist 4.5 cm lower)
    float reachStart = 1.0f;                    // ... once the hand is beyond this share of the arm's length (0.97 until
                                                // 2026-11-17: the shoulder came out to meet a hand the arm still
                                                // reached, so every full reach held the elbow bent; a player's video)
    float shrug = 0.06f;                        // how far a shoulder lifts with its hand straight overhead (m)
    float torsoFollow = 0.6f;                   // how much the chest turns toward the hands
    float torsoLimitDeg = 50.f;                 // never more than this from the head's heading
    Vec3 neck{0, 0, 0};                         // the neck top against the head (head frame: up, back = +y, +z)
    // where the forearm ends inside a plate gauntlet's cuff (grip space), and the cuff's own pose against the hand:
    // a rotation (pitch / yaw / roll degrees, gripEuler) about the wrist pivot, then an offset
    Vec3 forearmEnd{0.0247f, 0.0382f, 0.0876f};
    // the cuff against the hand: the owner's TUNING export (2026-10-19: 1.6 right, 2.2 up, 2.6 back (cm), pitched 17 deg,
    // yaw and roll -1), then lined up behind the fist when it was turned in line with the forearm (owner, 2026-11-16,
    // main.cpp drawGauntlet): swung 12 degrees about its own wrist point and 3.5 cm toward the little finger's side
    Vec3 cuffPos{0.016f, -0.013f, 0.026f}, cuffRot{28.99f, -2.19f, -1.78f};
};
RigTuning& rigTuning();
constexpr Vec3 kCuffPivot{0.004f, 0.005f, 0.050f};   // the wrist joint of the plate gauntlets (make_props.py, grip space)
// the cuff's pose against the hand (grip space; left = mirrored), from rigTuning()
Pose cuffPose(bool left);
// the plate gauntlets' fist against the hand (grip space, the right hand; the left is drawn mirrored): turned in line
// with the cuff and the forearm (owner, 2026-11-16; main.cpp drawGauntlet)
Pose fistPose();

// HANDS APART (owner, 2026-11-16, her video: with the controllers held together, the two gauntlets crossed into each
// other; armour is bigger than a hand round a controller): each part of a drawn gauntlet (the fist, the cuff) as a
// grid of its signed distance (inside negative) with points on its surface, so the two hands can be drawn just apart.
// Drawing only: the game keeps the tracked hands.
struct HandShape {
    Vec3 lo{0, 0, 0};                  // the grid's first point (the part's own frame)
    float h = 0;                       // the grid's spacing (m)
    int n[3] = {0, 0, 0};
    std::vector<int8_t> d;             // the signed distance at each point (mm, clamped)
    std::vector<Vec3> pts;             // points on its outside, about a centimetre apart
    Vec3 c{0, 0, 0};                   // a sphere round the points
    float r = 0;
    bool valid() const { return !pts.empty(); }
    float dist(const Vec3& p) const;   // (m) trilinear; off the grid, its edge value plus the way off
    Vec3 normal(const Vec3& p) const;  // the way out (unit)
};
// from a model's vertex positions (`stride` bytes apart, three floats first) and triangles, placed by toFrame. A point
// is inside when the surface lies on at least `sides` of its six axis directions (5 for a fist, whose plates have
// gaps between them; 4 for a tube open at both ends, such as a cuff)
void buildHandShape(HandShape& s, const uint8_t* verts, int stride, int nv, const uint32_t* idx, int ni, const Mat4& toFrame,
                    int sides);
// one part of a drawn hand: its shape, where it is drawn (place may mirror) and the way back
struct HandPart { const HandShape* shape = nullptr; Mat4 place, inv; };
Mat4 affineInverse(const Mat4& m);
// The level way a head faces, without turning round when it looks straight up or down (the owner's bug report, 2026-12-28:
// "BANDANA FLIPS AT HIGHSPEED WHEN NECK IS BENT": the nose's level direction reverses there from one frame to the next,
// and the body and all that hangs turned with it). The nose's, as ever, up to 60 degrees of nod; past 75 the head's own
// turn about the vertical (its twist), which goes on through 90; between them, from one to the other
Vec3 levelFacing(const Quat& head);
// how far to move hand b (hand a moving the other way: half each) so that no surface point of either is inside the
// other, at most maxShift; zero when they don't meet
Vec3 handsApartShift(const HandPart* a, int na, const HandPart* b, int nb, float maxShift);
// the deepest any surface point of either hand is inside the other (m), with hand b moved S against hand a
float handsApartDepth(const HandPart* a, int na, const HandPart* b, int nb, const Vec3& S);
// buildHandShape from a whole model file (.mdl); false when it isn't one
bool handShapeFromModel(HandShape& s, const uint8_t* data, size_t size, const Mat4& toFrame, int sides);
// a hand prop's model space -> the grip (gltf metres -> UE centimetres -> the UE motion controller's transform -> the
// OpenXR grip: see tools/frames.py); main.cpp draws the gauntlets with ueLocalToGrip({1, -0.5, 0}, {5, 0, 0}, {1, 1, 1})
Mat4 ueLocalToGrip(Vec3 locCm, Vec3 pyrDeg, Vec3 scale);

// The two-bone IK elbow for shoulder s, wrist w and bone lengths l1, l2: on the circle of valid elbows, the point
// toward `pole`. Out of reach the arm points straight at the wrist.
Vec3 elbowIK(const Vec3& s, const Vec3& w, float l1, float l2, const Vec3& pole);
// the rig: with st, as it stands this frame (stepRig); without, the posture the moment asks for, arms unsized
Rig solveRig(const PlayerInput& in, const AvatarDesc& d, const RigState* st = nullptr);
#if defined(PA_ASTER_QUEST_PORT)
struct MirrorArmVisualState {
    struct Arm {
        Vec3 orbit{}, aim{}, upperFront{}, upperAxis{};
        double frame = -1.0;
        float upperPhase = 0.f;
        bool directionKnown = false, upperKnown = false;
    } arm[2];
    Rig cached;
    double cachedFrame = -1.0;
};
Rig mirrorArmVisuals(const AvatarDesc& d, const Rig& canonical, MirrorArmVisualState& visual, double frame);
#endif
// AT REST (0.3.30; the owner, 2026-12-08, of MOJO up close in the PICO trailer: "there is graphic glitching happening
// in the video"): drawing only. Each untracked hand of `in` posed at rest, the arm hanging at its side and the hand
// turned as real players hold one there, tracked and marked resting: the body draws that arm down and the caller its
// glove. An untracked arm had been drawn in its bind pose, held out stiff, with no glove: the sleeve's
// empty end, up close. Its torso is the rig's (st: its lean and its arms' sizing, when it has them); a resting hand
// never turns the torso, leans it or sizes the arms. A hand lost a moment ago (st, now: stepRig's clock) is held where
// it was last seen, then eased down; heldHand: the hand the ball is held in, left where the game holds the ball
PlayerInput restingHands(const PlayerInput& in, const RigState* st = nullptr, double now = 0.0, int heldHand = -1);
// THE WRIST BENDS (0.3.30; the owner, 2026-12-08, of the 12-07 night's close-ups for the store's cover: "is there
// something you can do to fix the hands on these?"): drawing only. A gauntlet's cuff, a bell open at both ends, was drawn
// fixed on the hand while the forearm runs into it from the elbow, so a bent wrist swung it off the forearm and showed
// its inside: a cup hanging off the arm. Now it turns with the forearm, about where the forearm ends in it.
// kStraightWrist: the forearm's line as a straight wrist holds it, from the wrist toward the elbow (grip space; solveRig
// aims the elbow along it). cuffTurn: the turn carrying `straight` onto the forearm's line `fore` (one frame), at most
// kWristMostDeg (no real wrist bends further: past it, tracking's or the rig's slips); none at a straight wrist, so every
// cuff looks there as it always has
constexpr Vec3 kStraightWrist{0.f, -0.047f, 1.f};
constexpr float kWristMostDeg = 90.f;
Quat cuffTurn(const Vec3& straight, const Vec3& fore, float mostDeg = kWristMostDeg);   // (mostDeg: THE WRIST JOINT's 180)
// each arm as its body is drawn (r: solveRig's for `in`), noted in st for that hand's cuff (main.cpp drawAvatarBody)
void noteArms(RigState& st, const Rig& r, const PlayerInput& in);
// HANDS OUT OF THE BODY (0.3.33): `in` with a hand drawn inside its own torso (the headset guesses where the body is, and
// a hand resting at the waist lands in it) moved out to the body's surface: kOutMost at most, eased at kOutSpeed; never a
// hand that holds the ball or a raised shield (they stay where the game has them). Drawing only, never your own live hands
constexpr float kOutMost = 0.12f, kOutSpeed = 0.8f;
PlayerInput handsOutOfBody(const PlayerInput& in, RigState& st, double now);
// hand h's cuff turned with its forearm, about where the forearm is meant to end, as st last noted them: in the frame
// the gauntlet is drawn in (the hand's grip frame, the left's mirrored across its x); none when that arm wasn't noted
Pose cuffBend(const RigState& st, int h);
// THE WRIST MEETS THE ARM (astrobleem's issue #36, drawing only): the arm never stretches, so a hand that outruns the
// body (a throw's release and full extension: the torso and shoulders are rate-limited, stepRig) left its forearm ending
// short of the gauntlet (Rig::reachGap, up to 13 cm at the bot's release), and the plate cuff turned its own line about
// 30 degrees off the forearm (THE WRIST BENDS turned kStraightWrist onto the forearm, but the cuff's mesh runs along
// its two rims' centres, cuffPose's 29 degree pitch away from that).
// Drawing only, for every avatar drawn with its body (tracked players, bare hands and bots), never your own hands (they
// stay where your hands are): the grip, the ball and the hit boxes are untouched.
// handShift: how far hand h's gauntlet is drawn moved onto its forearm's end (the gauntlet's frame, as cuffBend's): the
// whole gap, at most kHandShiftMost, except while that hand holds the ball (the ball stays in the fist); the gap left
// showing closes or opens no faster than kHandShiftSpeed, so the gauntlet never jumps.
// handPose: that shift, and the hand turned about the forearm's end toward the forearm when it bends further than
// kWristBendMost from it (a throw's follow-through left the hand cocked 65-85 degrees off the forearm), eased in over
// kHandFreeEase once the ball has left that hand: the gauntlet's pose in its drawn frame (gm * handPose).
// cuffBendFor: the cuff, in handPose's frame (moved: handPose applied), turned with the forearm as THE WRIST BENDS turns
// it (kStraightWrist, the line every cuff was built and fitted along, onto the forearm, about its end), for every
// gauntlet; style: handPose's. At most kWristMostDeg. (Turning a plate cuff's rim-to-rim line onto the elbow instead,
// 3c78773, tilted it ~20 degrees off its fit: ARM GAP, the owner, 2026-12-14 night.)
constexpr float kHandShiftMost = 0.20f, kHandShiftSpeed = 2.0f, kHandFreeEase = 0.08f, kWristBendMost = 45.f;
Vec3 handShift(const RigState& st, int h);
Pose handPose(const RigState& st, int h, int style);
Vec3 cuffRingAxis(int style);   // a plate cuff's line, wrist rim to elbow rim (grip space, before cuffPose)
Pose cuffBendFor(const RigState& st, int h, int style, bool moved);
// Cosmetic pose on a freshly solved bot rig only. sideMetres is the sideways step from its court mark,
// positive to the bot's right. No clock: repeated draws of a pose (eyes, passes, replays) agree.
void poseBotHips(Rig& r, const PlayerInput& in, int slot, float sideMetres);
// THE REACH: one step of an avatar's rig state, to `now` (s, the caller's clock).
// visualFrame gives chest motion one common timestamp for all passes/eyes; miniatures skip it.
inline unsigned long long rigSteps = 0;   // (postures worked out, all players: the perf line; one a frame for each body)
void stepRig(RigState& st, const PlayerInput& in, const AvatarDesc& d, double now, double visualFrame = -1.0,
             bool chestVisible = true);
// ELBOWS OUT OF THE BODY: how deep arm k of a solved rig is inside its torso (m, beyond RigTuning armClearShare of the
// arm's thickness; 0: clear). The torso's shape: app/src/avatar_torso.inc (tools/measure_torso.py)
float armInBody(const Rig& r, const AvatarDesc& d, int k);
// Model matrix for a bone mesh: joint a at the origin, -Y along the bone (scaled to its length), -Z toward front;
// mirrorX for the left side (negative determinant: flip the winding when drawing); thick scales the cross-section.
Mat4 boneMatrix(const Bone& b, bool mirrorX, float thick = 1.f);

// What to draw for one avatar (hands / gauntlets are drawn by the caller): model name, world matrix, winding.
// part glows (neon hair); skinned body part (uses the rig's skin); its texture scrolls along v (CIRCUIT RUNNER pulses)
// PART_HAIR: hair (head space). The game swings the styles that move (their spring chains: av_hair_*.swing) and tucks
// hair inside the headgear and face shield worn (av_gear_* / av_visor_*.tuck)
enum : uint8_t { PART_NEON = 1, PART_SKINNED = 2, PART_PULSE = 4, PART_HAIR = 8, PART_CHEST_MOTION = 16, PART_BEARD_MOTION = 32 };
struct PartDraw { char model[24]; Mat4 m; bool mirrored; uint8_t flags; };
void drawList(const Rig& r, const PlayerInput& in, const AvatarDesc& d, std::vector<PartDraw>& out, bool lod = false);

}  // namespace avatar
