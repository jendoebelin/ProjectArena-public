#include "avatar.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace avatar {

namespace {

struct Swatch { const char* name; uint8_t r, g, b; };   // sRGB

const char* kSuit[] = {"GRID RUNNER", "ARENA JERSEY", "VANGUARD", "STREET JACKET", "HOODIE", "ECHO SUIT", "TANK TOP", "PILOT",
                       "CIRCUIT VEST", "TRAINING TEE", "CIRCUIT RUNNER",   // 10: modelled traces with moving pulses
                       "GRID RUNNER LIVE", "ECHO SUIT LIVE", "CIRCUIT VEST LIVE",   // 11-13: their glow lines raised, pulsing
                       "VECTOR", "NIGHTFORGE",    // 14, 15: PR #25 (their own LOWER BODY 1-4; older versions: GRID RUNNER)
                       "RONIN WRAP",              // 16: PR #27, 0.3.22 (contrib/outfit/ronin-wrap; older versions: GRID RUNNER)
                       "PELURU TUXEDO", "PELURU LAYERED DRESS",    // 17, 18: PR #30, 0.3.22 (tools/build_peluru.py; the
                                                                   // dress its own skirt; older versions: GRID RUNNER)
                       "DRAGON SILK QIPAO", "CHERRY POODLE SKIRT",   // 19, 20: 0.3.27 (contrib/outfit; dresses, older: GRID RUNNER)
                       "SCARAB", "SENTINEL",       // 21, 22: 0.3.28 (tools/build_sentinel.py; older versions: GRID RUNNER)
                       "HOPLITE CUIRASS", "HOPLITE CLOAK",
                       "JUNGLE FIELD SHIRT", "JUNGLE CROP TOP"};   // 25, 26: 0.3.33, astrobleem (avatar.h); see 23, 24 below   // 23, 24: PR #32, 0.3.28 (contrib/outfit/hoplite-cuirass,
                                                              // tools/import_hoplite.py: leather strips that sway, 24 its
                                                              // cloak too; older versions: GRID RUNNER)
const char* kLower[] = {"NONE", "ATHLETIC SHORTS", "CIRCUIT SHORTS", "BIKE SHORTS",
                        "LONG SHORTS", "TENNIS SKIRT", "KILT",   // 4-6: PR #25 (the skirts sway; older versions: NONE)
                        "HOPLITE PTERUGES"};   // 7: PR #32's strips, 0.3.28 (tools/import_hoplite.py; they sway; older: NONE)
const char* kBody[] = {"MASCULINE", "FEMININE"};
const char* kGauntlet[] = {"STRIKER", "TITAN", "PHANTOM", "CONTROLLER",
                           "GRAPPLER", "ARC CLAW", "REGALIA",   // 4-6: the trigger opens them (older versions: STRIKER)
                           "CLASSIC"};   // 7 (0.3.32): a grapple gauntlet too, three ray nozzles in its fist (older: STRIKER)
const char* kFace[] = {"FACE 1", "FACE 2", "FACE 3", "FACE 4",   // tools/blender/make_body.py FACES (FACE 1 = the base)
                       "FACE 5", "FACE 6"};   // 4, 5: 0.3.27's four characters (masculine FACE 5, 6; feminine FACE 5, 6)
const char* kBuild[] = {"SLIM", "STANDARD", "BROAD", "ATHLETIC",
                        "STRONG", "LEAN"};   // 4, 5 (0.3.27): bodies of their own (feminine: STRONG, SOFT); older versions: SLIM
const char* kPattern[] = {"NONE", "CIRCUIT", "STRIPES", "CHEVRON", "HEX", "SPLIT", "PIXEL", "BANDS"};
const char* kPatternTex[] = {nullptr, "open_pat_circuit", "open_pat_stripes", "open_pat_chevron", "open_pat_hex",
                             "open_pat_split", "open_pat_pixel", "open_pat_bands"};
const char* kHair[] = {"NONE", "BUZZ CUT", "SWEPT", "PONYTAIL", "MOHAWK", "SPIKES", "BOB", "TOP KNOT", "TOUSLED",
                       "HIGH PIGTAILS", "DREADLOCKS",   // 9, 10: their tails and locs swing (older versions: NONE)
                       "SIDE PART", "FRENCH CROP", "SHORT CROP", "LOW PONYTAIL"};   // 11-14: 0.3.27's characters' (older: NONE)
const char* kHeadgear[] = {"NONE", "GRID HELMET", "RACER HELMET", "HOOD", "CREST HELMET", "HEADPHONES", "CAP",
                           "HORNED HELMET", "VECTOR HELMET",   // 7, 8: PR #25 (older versions: NONE)
                           "RONIN KABUTO",                     // 9: PR #27, 0.3.22 (contrib/headgear/ronin-kabuto; older: NONE)
                           "SOMBRERO",                         // 10: PR #30, 0.3.22 (tools/build_peluru.py; older: NONE)
                           "SCARAB",                           // 11: 0.3.28 (tools/build_sentinel.py; older: NONE)
                           "HOPLITE HELM"};                    // 12: PR #32, 0.3.28 (contrib/headgear/hoplite-helm; older: NONE)
const char* kVisor[] = {"NONE", "BAND VISOR", "FULL SHIELD", "SHADES", "GOGGLES", "HEADSET", "HALO", "SLIT VISOR"};
const char* kMask[] = {"NONE", "MOUTH GUARD", "CYBER JAW", "BREATHER", "BANDANA", "FACEPLATE",
                       "SUGAR SKULL"};   // 6: PR #30, 0.3.22 (a mask on each face; older versions: NONE)
const char* kFacialHair[] = {"NONE", "MUSTACHE", "GOATEE", "SHORT BEARD", "LONG BEARD"};   // 0.3.27 (older versions: NONE)
// SIDE COLOR (0.3.27): STANDARD is the end's own (blue / orange); the rest an end's glow, linear, brightest channel 1
struct SideCol { const char* name; float rgb[3]; };
const SideCol kSideCol[] = {{"STANDARD", {0, 0, 0}},
                            {"RED", {1.00f, 0.04f, 0.04f}},     {"ORANGE", {1.00f, 0.40f, 0.10f}}, {"GOLD", {1.00f, 0.72f, 0.05f}},
                            {"LIME", {0.55f, 1.00f, 0.05f}},    {"GREEN", {0.05f, 1.00f, 0.25f}},  {"TEAL", {0.05f, 1.00f, 0.75f}},
                            {"CYAN", {0.10f, 0.70f, 1.00f}},    {"BLUE", {0.10f, 0.25f, 1.00f}},   {"PURPLE", {0.55f, 0.15f, 1.00f}},
                            {"MAGENTA", {1.00f, 0.10f, 0.80f}}, {"PINK", {1.00f, 0.38f, 0.62f}},   {"WHITE", {1.00f, 1.00f, 1.00f}}};

const Swatch kSuitCol[] = {{"GRAPHITE", 52, 56, 64},  {"SILVER", 168, 174, 184}, {"WHITE", 226, 230, 236},
                           {"MIDNIGHT", 22, 30, 62},  {"COBALT", 30, 82, 196},   {"TEAL", 18, 150, 156},
                           {"EMERALD", 22, 150, 84},  {"LIME", 150, 210, 40},    {"GOLD", 214, 168, 52},
                           {"ORANGE", 232, 112, 24},  {"CRIMSON", 176, 22, 44},  {"MAGENTA", 196, 30, 150},
                           {"VIOLET", 104, 52, 190},  {"BLACK", 16, 16, 19},     {"BROWN", 92, 56, 36},
                           {"GREY", 92, 95, 104}};
const Swatch kGlowCol[] = {{"TEAM", 0, 0, 0},         {"WHITE", 235, 245, 255},  {"CYAN", 40, 230, 255},
                           {"BLUE", 50, 110, 255},    {"VIOLET", 150, 70, 255},  {"MAGENTA", 255, 40, 200},
                           {"RED", 255, 40, 50},      {"ORANGE", 255, 120, 20},  {"GOLD", 255, 200, 40},
                           {"LIME", 170, 255, 40},    {"GREEN", 40, 255, 120},   {"PINK", 255, 120, 190}};
const Swatch kHairCol[] = {{"BLACK", 22, 20, 20},     {"DARK BROWN", 54, 36, 26}, {"BROWN", 98, 64, 40},
                           {"AUBURN", 128, 52, 30},   {"COPPER", 184, 94, 44},    {"BLONDE", 214, 180, 110},
                           {"PLATINUM", 232, 224, 200}, {"SILVER", 170, 176, 184}, {"CRIMSON", 170, 20, 36},
                           {"COBALT", 34, 74, 200},   {"VIOLET", 110, 50, 190},  {"PINK", 240, 110, 170},
                           {"NEON", 0, 0, 0},
                           // 0.3.28 (the owner, 2026-11-29: "a variety of both realistic and cartoonish"): more natural
                           // shades between the ones above, then more fantasy (older versions: BLACK)
                           {"ASH BROWN", 96, 84, 72},   {"ASH BLONDE", 170, 156, 128}, {"LIGHT BROWN", 142, 102, 66},
                           {"MAHOGANY", 90, 36, 28},    {"STRAWBERRY BLONDE", 214, 150, 110}, {"DARK BLONDE", 150, 118, 76},
                           {"GOLDEN BLONDE", 222, 172, 80}, {"GREY", 130, 126, 122},  {"WHITE", 226, 222, 214},
                           {"ORANGE", 236, 112, 30},    {"GREEN", 50, 160, 70},     {"TEAL", 20, 150, 150},
                           {"LAVENDER", 184, 152, 224}};
constexpr int kNeonHair = 12;
const uint8_t kHairOrder[] = {0, 1, 16, 2, 13, 3, 15, 4, 18, 17, 14, 5, 19, 6, 20, 7, 21,   // natural, dark to light
                              8, 11, 22, 23, 24, 9, 10, 25, 12};                            // fantasy, NEON last
const Swatch kTint[] = {{"SMOKE", 30, 34, 42},   {"MIRROR", 150, 160, 175}, {"GOLD", 200, 150, 50},
                        {"ICE", 90, 170, 230},   {"MAGENTA", 190, 40, 150}, {"AMBER", 230, 130, 30},
                        {"EMERALD", 40, 170, 100}, {"TEAM", 0, 0, 0}};
const Swatch kSkin[] = {{"PORCELAIN", 246, 222, 206}, {"FAIR", 238, 200, 176}, {"LIGHT", 226, 180, 150},
                        {"TAN", 204, 150, 112},       {"OLIVE", 176, 134, 92}, {"BROWN", 140, 94, 62},
                        {"DEEP", 100, 64, 42},        {"EBONY", 62, 40, 28},   {"CHROME", 180, 186, 196},
                        {"ICE", 150, 200, 240},       {"GHOST", 230, 236, 245}, {"OBSIDIAN", 26, 26, 32},
                        // 0.3.28: natural shades between those, and more fantasy (older versions: PORCELAIN)
                        {"ROSY", 240, 200, 188},      {"LIGHT MEDIUM", 216, 166, 130}, {"HONEY", 196, 146, 100},
                        {"CARAMEL", 160, 112, 74},    {"RICH BROWN", 120, 78, 50},    {"ESPRESSO", 80, 52, 36},
                        {"GOLD", 214, 176, 92},       {"JADE", 112, 172, 142},        {"LILAC", 190, 170, 222},
                        {"CRIMSON", 150, 44, 44}};
const uint8_t kSkinOrder[] = {0, 12, 1, 2, 13, 3, 14, 4, 15, 5, 16, 6, 17, 7,   // natural, light to deep
                              10, 9, 20, 19, 18, 21, 8, 11};                     // fantasy

template <class T, size_t N> constexpr int count(T (&)[N]) { return (int)N; }

const char* kFieldName[F_COUNT] = {"SUIT", "BUILD", "PATTERN", "MAIN COLOR", "TRIM COLOR", "GLOW", "HAIR", "HAIR COLOR",
                                   "HEADGEAR", "FACE SHIELD", "SHIELD TINT", "MASK", "SKIN", "LOWER BODY", "BODY TYPE", "GAUNTLET", "FACE",
                                   "COUNTRY", "FACIAL HAIR", "SIDE COLOR", "EYE COLOR"};
const char* kKey[F_COUNT] = {"suit", "build", "pattern", "primary", "secondary", "glow", "hair", "haircolor",
                             "headgear", "visor", "visortint", "mask", "skin", "lower", "body", "gauntlet", "face", "nation",
                             "facialhair", "sidecolor", "eyecolor"};

const Nation kNations[] = {
#include "nations.inc"
};
// (countries, then the teams from kFirstTeam, all under kSideBase; one more team past 240 would be read as a SIDE COLOR
// by every headset, and the side colours must fit the 8 bits they ride in; review 2026-12-03)
static_assert(count(kNations) < kSideBase, "countries and teams must stay under kSideBase (241)");
static_assert(count(kNations) >= kFirstTeam - 1, "the teams start at kFirstTeam: the countries before them");
static_assert(kSideBase + count(kSideCol) - 1 <= 256, "SIDE COLOR's colours must fit in 8 bits");

float lin(uint8_t c) { return std::pow(c / 255.f, 2.2f); }
// EYE COLOR (0.3.28): STANDARD keeps the face's own iris (its swatch only for the builder); the rest an iris colour
// (the owner, 2026-11-29: the first list was "a little cartoonish": natural irises are muted; the fantasy ones after)
const Swatch kEyeCol[] = {{"STANDARD", 88, 56, 32},
                          {"DARK BROWN", 52, 32, 20},   {"BROWN", 86, 54, 30},      {"LIGHT BROWN", 120, 82, 46},
                          {"AMBER", 160, 108, 42},      {"HAZEL", 118, 94, 52},     {"HAZEL GREEN", 98, 102, 58},
                          {"GREEN", 76, 110, 68},       {"GREY GREEN", 104, 118, 102}, {"GREY", 120, 126, 130},
                          {"BLUE GREY", 102, 122, 140}, {"LIGHT BLUE", 118, 154, 186}, {"BLUE", 70, 108, 158},
                          {"DEEP BLUE", 40, 64, 118},
                          {"VIOLET", 128, 70, 190},     {"RED", 182, 30, 40},       {"GOLD", 220, 170, 40},
                          {"ICE", 192, 226, 246},       {"EMERALD", 20, 170, 84},   {"PINK", 232, 110, 172}};
constexpr int kEyeNatural = 14;   // (1-13 natural; 14 on fantasy)
void swatchLin(const Swatch& s, float out[3]) { out[0] = lin(s.r); out[1] = lin(s.g); out[2] = lin(s.b); }

uint8_t* ref(AvatarDesc& d, Field f) {
    switch (f) {
    case F_SUIT: return &d.suit;           case F_BUILD: return &d.build;       case F_PATTERN: return &d.pattern;
    case F_PRIMARY: return &d.primary;     case F_SECONDARY: return &d.secondary; case F_GLOW: return &d.glow;
    case F_HAIR: return &d.hair;           case F_HAIRCOLOR: return &d.hairColor; case F_HEADGEAR: return &d.headgear;
    case F_VISOR: return &d.visor;         case F_VISORTINT: return &d.visorTint; case F_MASK: return &d.mask;
    case F_SKIN: return &d.skin;           case F_LOWER: return &d.lower;       case F_BODY: return &d.body;
    case F_GAUNTLET: return &d.gauntlet;
    default: return &d.gauntlet;   // (F_FACE and F_NATION live in spare bits: get / set handle them)
    }
}

uint32_t rng(uint32_t& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
int pick(uint32_t& s, int n) { return (int)(rng(s) % (uint32_t)n); }

AvatarDesc make(int suit, int build, int pattern, int primary, int secondary, int glow, int hair, int hairColor,
                int headgear, int visor, int visorTint, int mask, int skin) {
    AvatarDesc d;
    const int v[F_COUNT] = {suit, build, pattern, primary, secondary, glow, hair, hairColor, headgear, visor, visorTint, mask, skin};
    for (int f = 0; f < F_COUNT; ++f) *ref(d, (Field)f) = (uint8_t)v[f];
    return d;
}

AvatarDesc withLower(AvatarDesc d, int lower, int body = 0) { d.lower = (uint8_t)lower; d.body = (uint8_t)body; return d; }

struct Preset { const char* name; AvatarDesc d; };
const Preset kPresets[] = {
    {"GRID RUNNER", make(0, 1, 1, 13, 0, 0, 0, 0, 1, 2, 0, 0, 2)},
    {"ROOKIE", make(1, 1, 2, 4, 2, 0, 2, 2, 5, 0, 0, 1, 3)},
    {"VANGUARD", make(2, 2, 4, 1, 3, 2, 1, 0, 4, 7, 0, 2, 5)},
    {"NIGHT RIDER", make(3, 1, 0, 13, 10, 6, 3, 5, 0, 3, 2, 4, 1)},
    {"ECHO", make(5, 0, 7, 2, 13, 1, 4, 12, 0, 6, 0, 0, 6)},
    {"SKY PILOT", make(7, 1, 0, 12, 13, 8, 1, 1, 0, 4, 5, 3, 4)},   // VIOLET, BLACK trim, GOLD glow (the owner, 2026-12-20: her MOJO screenshot 231822's look, "change the red to violet")
    {"GHOST", make(4, 1, 6, 0, 12, 5, 0, 0, 3, 5, 4, 0, 10)},
    {"STRIKER", make(6, 2, 3, 9, 13, 7, 5, 11, 0, 1, 3, 0, 7)},
    {"CHROME", make(0, 1, 1, 1, 13, 2, 0, 0, 0, 1, 1, 5, 8)},
    {"RACER", make(5, 1, 5, 10, 2, 0, 0, 0, 2, 2, 2, 0, 2)},
    {"CIRCUIT", withLower(make(8, 2, 0, 13, 13, 2, 8, 2, 0, 0, 0, 0, 2), 2)},
    {"TRAINER", withLower(make(9, 3, 0, 14, 4, 3, 3, 2, 0, 0, 0, 0, 3), 1, 1)},
    {"TANK AND SHORTS", withLower(make(6, 1, 0, 14, 4, 0, 0, 0, 0, 0, 0, 0, 3), 1)},
    {"TRAINING KIT", withLower(make(9, 1, 0, 13, 15, 0, 0, 0, 0, 0, 0, 0, 3), 3, 1)},
    // the full sets (the owner, 2026-11-19: "make the new outfits that have full sets into the presets menu ... and
    // don't forget to add night forge outfit and vector outfit"), in their makers' own colours where they gave them:
    {"RONIN", withLower(make(16, 1, 0, 4, 9, 2, 7, 0, 9, 0, 0, 4, 4), 4)},               // PR #27: wrap, kabuto, bandana
    {"PELURU TUXEDO", withLower(make(17, 1, 0, 13, 8, 11, 2, 0, 10, 0, 0, 6, 3), 4)},    // PR #30: sombrero, sugar skull
    {"PELURU DRESS", withLower(make(18, 1, 0, 13, 5, 11, 9, 0, 10, 0, 0, 6, 5), 0, 1)},
    {"VECTOR", withLower(make(14, 1, 0, 13, 1, 2, 6, 0, 8, 0, 0, 0, 1), 4, 1)},          // PR #25: its helmet, its shorts
    {"NIGHTFORGE", withLower(make(15, 3, 0, 13, 8, 2, 1, 0, 7, 0, 0, 0, 6), 4)},         // PR #25: the HORNED HELMET
    {"HOPLITE", withLower(make(kSuitHopliteCloak, 4, 0, 10, 8, 2, 0, 0, kGearHoplite, 0, 0, 0, 4), kLowerHoplite)},   // PR #32: crimson cloak, gilt trim, its skirt
};

}  // namespace

int fieldCount(Field f) {
    switch (f) {
    case F_SUIT: return count(kSuit);          case F_BUILD: return count(kBuild);     case F_PATTERN: return count(kPattern);
    case F_PRIMARY: case F_SECONDARY: return count(kSuitCol);
    case F_GLOW: return count(kGlowCol);       case F_HAIR: return count(kHair);       case F_HAIRCOLOR: return count(kHairCol);
    case F_HEADGEAR: return count(kHeadgear);  case F_VISOR: return count(kVisor);     case F_VISORTINT: return count(kTint);
    case F_MASK: return count(kMask);          case F_SKIN: return count(kSkin);       case F_LOWER: return count(kLower);    case F_BODY: return count(kBody);
    case F_GAUNTLET: return kGauntletChoices;   // (CLASSIC out: kGauntletChoices)
    case F_FACE: return kFaces;
    case F_NATION: return nationCount() + 1;
    case F_FACIALHAIR: return count(kFacialHair);
    case F_SIDECOLOR: return count(kSideCol);
    case F_EYECOLOR: return count(kEyeCol);
    default: return 1;
    }
}

const char* fieldName(Field f) { return f >= 0 && f < F_COUNT ? kFieldName[f] : ""; }

const char* shownName(const AvatarDesc& d, Field f) {   // (an option as this look shows it: BUILD 5 is SOFT on a feminine body)
    const int v = get(d, f);
    if (f == F_BUILD && v == 5 && bodyType(d) == 1) return "SOFT";
    if (f == F_LOWER && jungleSuit(d.suit)) return "UTILITY SHORTS";   // (the jungle outfits' own; the row greyed)
    return optionName(f, v);
}

const char* optionName(Field f, int i) {
    if (i < 0 || i >= fieldCount(f)) return "?";
    switch (f) {
    case F_SUIT: return kSuit[i];            case F_BUILD: return kBuild[i];        case F_PATTERN: return kPattern[i];
    case F_PRIMARY: case F_SECONDARY: return kSuitCol[i].name;
    case F_GLOW: return kGlowCol[i].name;    case F_HAIR: return kHair[i];          case F_HAIRCOLOR: return kHairCol[i].name;
    case F_HEADGEAR: return kHeadgear[i];    case F_VISOR: return kVisor[i];        case F_VISORTINT: return kTint[i].name;
    case F_MASK: return kMask[i];            case F_SKIN: return kSkin[i].name;     case F_LOWER: return kLower[i];        case F_BODY: return kBody[i];
    case F_GAUNTLET: return kGauntlet[i];
    case F_FACE: return kFace[i];
    case F_NATION: return i == 0 ? "NONE" : kNations[i - 1].name;
    case F_FACIALHAIR: return kFacialHair[i];
    case F_SIDECOLOR: return kSideCol[i].name;
    case F_EYECOLOR: return kEyeCol[i].name;
    default: return "?";
    }
}

uint8_t get(const AvatarDesc& d, Field f) {
    if (f == F_BODY) return (uint8_t)bodyType(d);
    if (f == F_FACE) return (uint8_t)faceOf(d);
    if (f == F_VISORTINT) return (uint8_t)(d.visorTint & kTintBits);   // (its top bit: FACE's third; bits 3-5 FACIAL HAIR)
    if (f == F_FACIALHAIR) return (uint8_t)facialHairOf(d);
    if (f == F_MASK) return (uint8_t)maskOf(d);           // (bits 3-5: EYE COLOR)
    if (f == F_EYECOLOR) return (uint8_t)eyeColorOf(d);
    if (f == F_SIDECOLOR) return (uint8_t)sideColorOf(d);
    if (f == F_NATION) return (uint8_t)nationOf(d);
    if (f == F_GAUNTLET) return (uint8_t)gauntletOf(d);
    if (f == F_PATTERN) return (uint8_t)(d.pattern & ~kOwnKitBit);   // (its top bit: COUNTRY KIT)
    return *ref(const_cast<AvatarDesc&>(d), f);
}

void set(AvatarDesc& d, Field f, int v) {
    int n = fieldCount(f);
    v = ((v % n) + n) % n;
    if (f == F_BODY) d.body = (uint8_t)((d.body & ~1) | v);
    else if (f == F_FACE) {
        d.body = (uint8_t)((d.body & ~6) | ((v & 3) << 1));
        d.visorTint = (uint8_t)((d.visorTint & ~kFaceHighBit) | ((v & 4) ? kFaceHighBit : 0));
    }
    // (each in its own bits: a tint of 12 in a hand-edited avatar.cfg was MAGENTA with a MUSTACHE; out of range: none)
    else if (f == F_VISORTINT) d.visorTint = (uint8_t)((d.visorTint & ~kTintBits) | (v >= 0 && v <= kTintBits ? v : 0));
    else if (f == F_FACIALHAIR) d.visorTint = (uint8_t)((d.visorTint & ~kFacialHairBits) | ((v >= 0 && v < 8 ? v : 0) << kFacialHairShift));
    else if (f == F_MASK) d.mask = (uint8_t)((d.mask & ~kMaskBits) | (v >= 0 && v <= kMaskBits ? v : 0));
    else if (f == F_EYECOLOR) d.mask = (uint8_t)((d.mask & ~kEyeBits) | ((v >= 0 && v < 32 ? v : 0) << kEyeShift));
    else if (f == F_NATION) setNation(d, v);
    // (STANDARD clears a side colour, never a country: avatar.cfg's sidecolor=0 comes after its nation)
    else if (f == F_SIDECOLOR) { if (v > 0) setNation(d, kSideBase + v - 1); else if (sideColorOf(d)) setNation(d, 0); }
    else if (f == F_GAUNTLET) d.gauntlet = (uint8_t)((d.gauntlet & ~31) | v);
    else if (f == F_PATTERN) d.pattern = (uint8_t)((d.pattern & kOwnKitBit) | v);
    else *ref(d, f) = (uint8_t)v;
}

bool isColor(Field f) {
    return f == F_PRIMARY || f == F_SECONDARY || f == F_GLOW || f == F_HAIRCOLOR || f == F_VISORTINT || f == F_SKIN || f == F_SIDECOLOR ||
           f == F_EYECOLOR;
}

void optionColor(Field f, int i, const float team[3], float out[3]) {
    out[0] = out[1] = out[2] = 0.5f;
    if (i < 0 || i >= fieldCount(f)) return;
    const Swatch* s = nullptr;
    switch (f) {
    case F_PRIMARY: case F_SECONDARY: s = &kSuitCol[i]; break;
    case F_GLOW: s = &kGlowCol[i]; break;
    case F_HAIRCOLOR: s = &kHairCol[i]; break;
    case F_VISORTINT: s = &kTint[i]; break;
    case F_SKIN: s = &kSkin[i]; break;
    case F_EYECOLOR: s = &kEyeCol[i]; break;
    case F_SIDECOLOR: {   // (STANDARD: the end's own)
        const float* c = i ? kSideCol[i].rgb : team;
        out[0] = c[0]; out[1] = c[1]; out[2] = c[2];
        return;
    }
    default: return;
    }
    if ((f == F_GLOW && i == 0) || (f == F_VISORTINT && i == count(kTint) - 1)) { out[0] = team[0]; out[1] = team[1]; out[2] = team[2]; return; }
    if (f == F_HAIRCOLOR && i == kNeonHair) { out[0] = team[0]; out[1] = team[1]; out[2] = team[2]; return; }   // NEON: shown in team colour
    swatchLin(*s, out);
}

void sanitize(AvatarDesc& d) {
    const bool own = (d.pattern & kOwnKitBit) != 0;   // (COUNTRY KIT: kept with a country)
    d.pattern = (uint8_t)(d.pattern & ~kOwnKitBit);
    const uint8_t faceHigh = (uint8_t)(d.visorTint & kFaceHighBit);   // (FACE's third bit, kept apart from the tint)
    int facial = facialHairOf(d);                                       // (FACIAL HAIR, the same)
    int eyes = eyeColorOf(d);                                           // (EYE COLOR, in MASK's bits 3-5)
    d.visorTint = (uint8_t)(d.visorTint & kTintBits);
    d.mask = (uint8_t)(d.mask & kMaskBits);
    for (int f = 0; f < F_COUNT; ++f) {
        if (f == F_BODY || f == F_FACE || f == F_NATION || f == F_GAUNTLET || f == F_FACIALHAIR || f == F_SIDECOLOR ||
            f == F_EYECOLOR) continue;
        uint8_t* v = ref(d, (Field)f);
        if (*v >= fieldCount((Field)f)) *v = 0;
    }
    // LOWER BODY NONE (the body ending at the waist in a fade) gone (the owner, 2026-12-15: "remove the option to have no
    // lower body"): every avatar has legs, so outfits and CODE RAIN fit to them; an old NONE (a saved look, an older
    // version's, a preset) is ATHLETIC SHORTS
    if (d.lower == 0) d.lower = 1;
    int n = rawNationOf(d), face = ((d.body >> 1) & 3) | (faceHigh ? 4 : 0);
    if (n > nationCount() && (n < kSideBase || n >= kSideBase + count(kSideCol) - 1)) n = 0;   // (a country, or a SIDE COLOR)
    if (face >= kFaces) face = 0;   // a face out of range: FACE 1
    if (!gauntletOffered(gauntletOf(d))) d.gauntlet = 0;
    d.body = (uint8_t)(bodyType(d) | ((face & 3) << 1));
    if (face & 4) d.visorTint = (uint8_t)(d.visorTint | kFaceHighBit);
    if (facial >= fieldCount(F_FACIALHAIR)) facial = 0;
    d.visorTint = (uint8_t)(d.visorTint | (facial << kFacialHairShift));
    if (eyes >= fieldCount(F_EYECOLOR)) eyes = 0;
    d.mask = (uint8_t)(d.mask | (eyes << kEyeShift));
    d.gauntlet = (uint8_t)gauntletOf(d);
    setNation(d, n);
    if (own && n && n < kSideBase) d.pattern = (uint8_t)(d.pattern | kOwnKitBit);
}

int nationCount() { return count(kNations); }
const Nation* nation(int n) { return n >= 1 && n <= count(kNations) ? &kNations[n - 1] : nullptr; }

void setNation(AvatarDesc& d, int n) {
    if (n < 0 || n > 255) n = 0;
    d.body = (uint8_t)((d.body & 7) | ((n & 31) << 3));
    d.gauntlet = (uint8_t)((d.gauntlet & 31) | ((n >> 5) << 5));
}

void setOwnKit(AvatarDesc& d, bool own) {
    d.pattern = (uint8_t)((d.pattern & ~kOwnKitBit) | (own && nationOf(d) ? kOwnKitBit : 0));
}

std::vector<int> nationOrder(const int* picks, bool teams) {
    auto key = [](int n) {
        const char* s = kNations[n - 1].name;
        return std::strncmp(s, "THE ", 4) == 0 ? s + 4 : s;
    };
    std::vector<int> v;
    for (int n = 1; n <= nationCount(); ++n)
        if (isTeam(n) == teams) v.push_back(n);
    std::stable_sort(v.begin(), v.end(), [&](int x, int y) {
        const int px = picks ? std::max(0, picks[x]) : 0, py = picks ? std::max(0, picks[y]) : 0;
        if (px != py) return px > py;
        return std::strcmp(key(x), key(y)) < 0;
    });
    return v;
}

namespace {
int nearest(const Swatch* s, int n, int from, const uint8_t c[3]) {
    int best = from;
    float bd = 1e9f;
    for (int i = from; i < n; ++i) {
        const float dr = lin(s[i].r) - lin(c[0]), dg = lin(s[i].g) - lin(c[1]), db = lin(s[i].b) - lin(c[2]);
        const float dd = dr * dr * 0.3f + dg * dg * 0.59f + db * db * 0.11f;
        if (dd < bd) { bd = dd; best = i; }
    }
    return best;
}
// the kit's trim (ribbed collar, sleeve bands, side stripes, number panel, gloves): the flag's accent colour, or its
// second colour when the accent is the jersey's own (CANADA: red, white, red)
int kitTrim(const Nation* N) {
    int d = 0;
    for (int k = 0; k < 3; ++k) d += std::abs(int(N->kit[2][k]) - int(N->kit[0][k]));
    return d > 90 ? 2 : 1;
}
void glowOf(const uint8_t c[3], const float fallback[3], float out[3]) {   // a kit colour as a glow (brightest 1)
    float v[3] = {lin(c[0]), lin(c[1]), lin(c[2])};
    const float m = std::max(v[0], std::max(v[1], v[2]));
    for (int k = 0; k < 3; ++k) out[k] = m < 0.02f ? fallback[k] : v[k] / m;
}
}  // namespace

AvatarDesc uniform(const AvatarDesc& in) {
    AvatarDesc d = in;
    sanitize(d);
    const Nation* N = nation(nationOf(d));
    if (!N) return d;
    if (d.pattern & kOwnKitBit) {   // COUNTRY KIT = MY OUTFIT: your suit, pattern and lower body stay
        d.pattern = (uint8_t)(d.pattern & ~kOwnKitBit);
    } else {
        d.suit = 1;      // ARENA JERSEY
        d.pattern = 0;
        if (d.lower == 0 || d.lower == 2) d.lower = 1;   // ATHLETIC SHORTS (BIKE, LONG SHORTS and the skirts stay)
    }
    d.primary = (uint8_t)nearest(kSuitCol, count(kSuitCol), 0, N->kit[0]);
    d.secondary = (uint8_t)nearest(kSuitCol, count(kSuitCol), 0, N->kit[kitTrim(N)]);
    d.glow = (uint8_t)nearest(kGlowCol, count(kGlowCol), 1, N->kit[2]);
    return d;
}

AvatarDesc sentLook(const AvatarDesc& in) {
    AvatarDesc s = in;
    sanitize(s);
    AvatarDesc d = uniform(s);
    if (ownKit(s)) d.pattern = (uint8_t)(d.pattern | kOwnKitBit);
    return d;
}

const float* sideColorRGB(int i) { return i >= 1 && i < count(kSideCol) ? kSideCol[i].rgb : nullptr; }

int nearestSideColor(const float rgb[3]) {
    int best = 1;
    float bd = 1e9f;
    for (int i = 1; i < count(kSideCol); ++i) {
        float s = 0;
        for (int k = 0; k < 3; ++k) s += (kSideCol[i].rgb[k] - rgb[k]) * (kSideCol[i].rgb[k] - rgb[k]);
        if (s < bd) { bd = s; best = i; }
    }
    return best;
}

void sideColors(int n0, int n1, float out[2][3]) {
    static const float def[2][3] = {{0.10f, 0.70f, 1.00f}, {1.00f, 0.40f, 0.10f}};
    auto dist = [](const float* a, const float* b) {
        float s = 0;
        for (int k = 0; k < 3; ++k) s += (a[k] - b[k]) * (a[k] - b[k]);
        return std::sqrt(s);
    };
    auto own = [&](int n, int end, float c[3]) {   // an end's own colour: its country's first, its SIDE COLOR, or blue / orange
        const Nation* N = n < kSideBase ? nation(n) : nullptr;
        const float* s = n >= kSideBase ? sideColorRGB(n - kSideBase + 1) : nullptr;
        const float* v = N ? N->team[0] : s ? s : def[end];
        for (int k = 0; k < 3; ++k) c[k] = v[k];
    };
    own(n0, 0, out[0]);   // home: its own, always
    own(n1, 1, out[1]);
    if (dist(out[1], out[0]) >= 0.55f) return;
    // away, too alike: a country's own alternative, the one of its colours (its second glow, its flag's three) furthest
    // from its first (CANADA's white, the USA's red)
    if (const Nation* N = n1 < kSideBase ? nation(n1) : nullptr) {
        float alt[3] = {N->team[1][0], N->team[1][1], N->team[1][2]};
        float ad = dist(alt, N->team[0]);
        for (int j = 0; j < 3; ++j) {
            float g[3];
            glowOf(N->kit[j], N->team[0], g);
            if (dist(g, N->team[0]) > ad) { ad = dist(g, N->team[0]); for (int k = 0; k < 3; ++k) alt[k] = g[k]; }
        }
        if (dist(alt, out[0]) >= 0.55f) { for (int k = 0; k < 3; ++k) out[1][k] = alt[k]; return; }
    }
    // else home's natural opposite: its hue turned half way round (a white or grey home: the other end's standard)
    const float* h = out[0];
    const float mx = std::max(h[0], std::max(h[1], h[2])), mn = std::min(h[0], std::min(h[1], h[2]));
    if (mx < 1e-4f || (mx - mn) / mx < 0.3f) {
        const float* o = dist(def[1], h) >= dist(def[0], h) ? def[1] : def[0];
        for (int k = 0; k < 3; ++k) out[1][k] = o[k];
        return;
    }
    float opp[3];
    for (int k = 0; k < 3; ++k) opp[k] = mx + mn - h[k];   // (the complement, its brightest kept)
    const float m2 = std::max(opp[0], std::max(opp[1], opp[2]));
    for (int k = 0; k < 3; ++k) out[1][k] = m2 > 1e-4f ? opp[k] / m2 : def[1][k];
}

AvatarDesc leaveCountry(const AvatarDesc& in) {
    AvatarDesc d = uniform(in);   // (as it looks: the team kit, or your outfit in the flag's colours)
    if (!nationOf(d)) return d;
    setNation(d, 0);
    d.pattern = (uint8_t)(d.pattern & ~kOwnKitBit);
    return d;
}

int presetCount() { return count(kPresets); }
const char* presetName(int i) { return kPresets[((i % presetCount()) + presetCount()) % presetCount()].name; }
AvatarDesc preset(int i) {
    AvatarDesc d = kPresets[((i % presetCount()) + presetCount()) % presetCount()].d;
    if (d.lower == 0) d.lower = 1;   // (LOWER BODY NONE gone, 2026-12-15: ATHLETIC SHORTS)
    d.pattern = 0;   // (PATTERN: NONE in every preset, the owner, 2026-12-21: ROOKIE's STRIPES lay over the ARENA JERSEY's own)
    return d;
}

AvatarDesc randomLook(uint32_t seed) {
    uint32_t s = seed * 2654435761u + 0x9E3779B9u;
    if (!s) s = 1;
    for (int i = 0; i < 4; ++i) rng(s);
    AvatarDesc d;
    d.suit = (uint8_t)pick(s, kSuitJungleField);   // (the jungle outfits' own colours hide a team's: never a bot's, and the old
                                                   // looks stay as they were)
    {   // (SLIM, BROAD, STRONG and LEAN / SOFT now and then; STANDARD most)
        const int b = pick(s, 9);
        d.build = (uint8_t)(b == 0 ? 0 : b == 1 ? 2 : b == 2 ? 4 : b == 3 ? 5 : 1);
    }
    d.pattern = (uint8_t)(pick(s, 3) == 0 ? 0 : pick(s, count(kPattern)));
    d.primary = (uint8_t)pick(s, count(kSuitCol));
    // a trim colour that reads against the main colour (luminance apart)
    float p3[3], s3[3];
    swatchLin(kSuitCol[d.primary], p3);
    for (int tries = 0; tries < 12; ++tries) {
        d.secondary = (uint8_t)pick(s, count(kSuitCol));
        swatchLin(kSuitCol[d.secondary], s3);
        float lp = 0.2126f * p3[0] + 0.7152f * p3[1] + 0.0722f * p3[2], ls = 0.2126f * s3[0] + 0.7152f * s3[1] + 0.0722f * s3[2];
        if (d.secondary != d.primary && std::fabs(std::sqrt(lp) - std::sqrt(ls)) > 0.18f) break;
    }
    d.glow = (uint8_t)(pick(s, 5) < 2 ? 0 : pick(s, count(kGlowCol)));
    d.headgear = (uint8_t)(pick(s, 2) == 0 ? 0 : pick(s, count(kHeadgear)));
    d.hair = (uint8_t)pick(s, count(kHair));
    d.hairColor = (uint8_t)(pick(s, 5) == 0 ? 7 + pick(s, count(kHairCol) - 7) : pick(s, 7));   // (re-drawn below: 0.3.28)
    d.visor = (uint8_t)(pick(s, 10) < 3 ? 0 : pick(s, count(kVisor)));
    d.visorTint = (uint8_t)pick(s, count(kTint));   // (FACE's third bit set below, with the face)
    d.mask = (uint8_t)(pick(s, 10) < 6 ? 0 : pick(s, count(kMask)));
    d.skin = (uint8_t)(pick(s, 10) == 0 ? 8 + pick(s, 4) : pick(s, 8));
    d.lower = (uint8_t)(pick(s, 2) == 0 ? 1 : 1 + pick(s, count(kLower) - 1));   // (NONE gone: ATHLETIC SHORTS)
    d.body = (uint8_t)pick(s, 2);
    set(d, F_FACE, pick(s, kFaces));
    d.gauntlet = (uint8_t)pick(s, 3);
    // FACIAL HAIR: a masculine face now and then (a third of them), drawn last so the looks before stay as they were
    if (bodyType(d) == 0 && pick(s, 3) == 0) set(d, F_FACIALHAIR, 1 + pick(s, count(kFacialHair) - 1));
    // EYE COLOR (0.3.28): half keep the face's own; drawn last too
    if (pick(s, 2) == 0) set(d, F_EYECOLOR, pick(s, 5) ? 1 + pick(s, kEyeNatural - 1) : kEyeNatural + pick(s, count(kEyeCol) - kEyeNatural));
    // HAIR COLOR and SKIN from the 0.3.28 lists: mostly natural (17 and 14 of them), now and then a fantasy one
    d.hairColor = kHairOrder[pick(s, 6) ? pick(s, 17) : 17 + pick(s, count(kHairOrder) - 17)];
    d.skin = kSkinOrder[pick(s, 10) ? pick(s, 14) : 14 + pick(s, count(kSkinOrder) - 14)];
    // the machines (0.3.28): one bot in eight, SCARAB's head over the SCARAB or SENTINEL suit, in machine colours (black
    // or graphite under TRIM metal of silver or white, OBSIDIAN or CHROME at the joints), waist up; its GLOW as drawn
    if (pick(s, 8) == 0) {
        d.suit = (uint8_t)(pick(s, 2) == 0 ? kSuitSentinel : kSuitScarab);
        d.headgear = (uint8_t)kGearScarab;
        d.primary = (uint8_t)(pick(s, 3) ? 13 : 0);
        d.secondary = (uint8_t)(pick(s, 3) ? 1 : 2);
        d.skin = (uint8_t)(pick(s, 3) ? 11 : 8);
        d.lower = 1;   // (once waist up; LOWER BODY NONE gone, 2026-12-15)
    }
    return d;
}

void channelColors(const AvatarDesc& in, const float team[3], float out[CH_COUNT][4]) {
    AvatarDesc d = in;
    sanitize(d);
    for (int c = 0; c < CH_COUNT; ++c) { out[c][0] = out[c][1] = out[c][2] = out[c][3] = 1; }
    optionColor(F_PRIMARY, d.primary, team, out[CH_PRIMARY]);
    optionColor(F_SECONDARY, d.secondary, team, out[CH_SECONDARY]);
    optionColor(F_GLOW, d.glow, team, out[CH_GLOW]);
    if (const Nation* N = nation(nationOf(d))) {   // the team kit in the flag's own colours
        const int t = kitTrim(N);
        for (int k = 0; k < 3; ++k) { out[CH_PRIMARY][k] = lin(N->kit[0][k]); out[CH_SECONDARY][k] = lin(N->kit[t][k]); }
        glowOf(N->kit[2], N->team[0], out[CH_GLOW]);
    }
    optionColor(F_SKIN, d.skin, team, out[CH_SKIN]);
    if (const int e = eyeColorOf(d)) optionColor(F_EYECOLOR, e, team, out[CH_EYE]);   // (alpha 1: recoloured)
    else out[CH_EYE][3] = 0;                                                             // (the face's own)
    const int tint = d.visorTint & kTintBits;   // (its top bit is FACE's, bits 3-5 FACIAL HAIR)
    optionColor(F_VISORTINT, tint, team, out[CH_VISOR]);
    if (neonHair(d)) for (int k = 0; k < 3; ++k) out[CH_HAIR][k] = out[CH_GLOW][k];
    else optionColor(F_HAIRCOLOR, d.hairColor, team, out[CH_HAIR]);
    if (tint == count(kTint) - 1) for (int k = 0; k < 3; ++k) out[CH_VISOR][k] *= 0.45f;   // TEAM tint: dark glass
    // trim: brushed metal leaning toward the trim colour
    const float metal[3] = {0.50f, 0.52f, 0.56f};
    for (int k = 0; k < 3; ++k) out[CH_TRIM][k] = metal[k] * 0.7f + out[CH_SECONDARY][k] * 0.3f;
    for (int k = 0; k < 3; ++k) out[CH_GLOW][k] *= 1.15f;   // glow lines are unlit: a little over white for punch
}

bool neonHair(const AvatarDesc& d) { return d.hairColor == kNeonHair; }

int stepOption(Field f, int cur, int dir) {
    const uint8_t* order = f == F_HAIRCOLOR ? kHairOrder : f == F_SKIN ? kSkinOrder : nullptr;
    const int n = f == F_HAIRCOLOR ? count(kHairOrder) : f == F_SKIN ? count(kSkinOrder) : fieldCount(f);
    if (f == F_LOWER) {   // (NONE skipped: LOWER BODY 1 on)
        int v = ((cur + dir) % n + n) % n;
        if (v == 0) v = ((v + dir) % n + n) % n;
        return v;
    }
    if (f == F_GAUNTLET) {   // (one taken out passed over: gauntletOffered)
        int v = cur;
        do v = ((v + dir) % n + n) % n; while (!gauntletOffered(v) && v != cur && dir);
        return v;
    }
    if (!order) return ((cur + dir) % n + n) % n;
    int at = 0;
    for (int i = 0; i < n; ++i) if (order[i] == cur) at = i;
    return order[((at + dir) % n + n) % n];
}
const char* patternTexture(int pattern) { return pattern > 0 && pattern < count(kPattern) ? kPatternTex[pattern] : nullptr; }

std::string toText(const AvatarDesc& d) {
    std::string s;
    char buf[48];
    for (int f = 0; f < F_COUNT; ++f) {
        std::snprintf(buf, sizeof buf, "%s=%d\n", kKey[f], (int)get(d, (Field)f));
        s += buf;
    }
    if (ownKit(d)) s += "kit=1\n";   // COUNTRY KIT = MY OUTFIT (builds before 0.3.22 skip the key: the team jersey)
    return s;
}

bool fromText(const std::string& s, AvatarDesc& d) {
    bool any = false, own = false;
    size_t i = 0;
    while (i < s.size()) {
        size_t e = s.find('\n', i);
        if (e == std::string::npos) e = s.size();
        std::string line = s.substr(i, e - i);
        i = e + 1;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        int v = std::atoi(line.c_str() + eq + 1);
        for (int f = 0; f < F_COUNT; ++f)
            if (k == kKey[f] && v >= 0 && v < fieldCount((Field)f)) { set(d, (Field)f, v); any = true; }
        if (k == "kit") own = v == 1;
    }
    sanitize(d);
    setOwnKit(d, own);   // (no kit line: TEAM JERSEY)
    return any;
}

// ---------------------------------------------------------------- rig
Build buildOf(int b) {
    // CURVED uses the curved torso meshes (bust, waist) at a slightly slimmer scale; STRONG and LEAN / SOFT (0.3.27): the
    // standard scale, their shape their own (the game moves every outfit by av_build_*.grd: tools/bake_build_shapes.py)
    static const Build k[6] = {{0.94f, 0.96f, 0.92f, false}, {1.f, 1.f, 1.f, false}, {1.07f, 1.05f, 1.10f, false},
                               {1.03f, 1.02f, 1.05f, false}, {1.f, 1.f, 1.f, false}, {1.f, 1.f, 1.f, false}};
    return k[b < 0 ? 0 : b > 5 ? 5 : b];
}

Vec3 elbowIK(const Vec3& s, const Vec3& w, float l1, float l2, const Vec3& pole) {
    Vec3 d = w - s;
    float dist = length(d);
    if (dist < 1e-4f) return s + normalize(pole - s) * l1;
    Vec3 u = d / dist;
    if (dist >= l1 + l2 - 1e-4f) return s + u * (dist * l1 / (l1 + l2));   // out of reach: straight, both bones stretch
    dist = std::max(dist, std::fabs(l1 - l2) + 1e-3f);
    float a = (l1 * l1 - l2 * l2 + dist * dist) / (2 * dist);
    float h = std::sqrt(std::max(0.f, l1 * l1 - a * a));
    Vec3 c = s + u * a;
    Vec3 p = pole - c;
    p = p - u * dot(p, u);
    if (length2(p) < 1e-10f) p = std::fabs(u.y) < 0.9f ? cross(u, Vec3{0, 1, 0}) : cross(u, Vec3{1, 0, 0});
    return c + normalize(p) * h;
}

#include "avatar_bodies.inc"
#include "avatar_torso.inc"

// ---------------------------------------------------------------- ELBOWS OUT OF THE BODY
// (owner, 2026-11-16, her video in the builder's mirror: hands together at the chest, the elbows sank into the torso and
// the forearms came out of the chest: the elbow was placed without the body in mind)
namespace {
// how deep a point (torso space with the build's scale taken out) is inside the torso grown by `grow` (0: outside,
// or above the chest / below the hips, where the shoulders and legs are). Only a depth over `atLeast` matters to the
// caller: a point further out than the slices' widest place is answered without its angle (0.3.33: the elbows' search asks
// this hundreds of times a player and the angle was a third of drawing the players; the answers are the same)
struct TorsoWidest {
    float r[2][kTorsoSlices];
    TorsoWidest() {
        for (int b = 0; b < 2; ++b)
            for (int i = 0; i < kTorsoSlices; ++i) {
                r[b][i] = 0.f;
                for (int k = 0; k < kTorsoSectors; ++k) r[b][i] = std::max(r[b][i], kTorsoShape[b].r[i][k]);
            }
    }
};
const TorsoWidest kTorsoWidest;

float torsoDepth(const TorsoShape& T, const Vec3& p, float grow, float atLeast) {
    const float fi = (p.y - kTorsoY0) / kTorsoDY;   // (the slices go down)
    if (fi < -0.5f || fi > kTorsoSlices - 0.5f) return 0.f;
    const int i0 = std::max(0, std::min(kTorsoSlices - 1, int(std::floor(fi))));
    const int i1 = std::min(kTorsoSlices - 1, i0 + 1);
    const float fy = clampf(fi - float(i0), 0.f, 1.f);
    const float cz = T.cz[i0] + (T.cz[i1] - T.cz[i0]) * fy;
    const float* widest = kTorsoWidest.r[&T - kTorsoShape];
    const float out2 = p.x * p.x + (p.z - cz) * (p.z - cz);
    const float far = std::max(widest[i0], widest[i1]) + grow - atLeast + 1e-5f;
    if (far <= 0.f || out2 >= far * far) return 0.f;
    const float out = std::sqrt(out2);
    const float fs = (std::atan2(p.z - cz, p.x) + kPi) / (2.f * kPi) * kTorsoSectors - 0.5f;
    const float fl = std::floor(fs);
    const int k0 = ((int(fl) % kTorsoSectors) + kTorsoSectors) % kTorsoSectors, k1 = (k0 + 1) % kTorsoSectors;
    const float fk = fs - fl;
    auto at = [&](int i) { return T.r[i][k0] + (T.r[i][k1] - T.r[i][k0]) * fk; };
    const float R = at(i0) + (at(i1) - at(i0)) * fy;
    return std::max(0.f, R + grow - out);
}

float armInTorso(const TorsoShape& T, const Pose& torso, const Vec3& scale, const Vec3& S, const Vec3& E, const Vec3& W,
                 float upperR, float foreR) {
    const Quat back = torso.q.conj();
    auto local = [&](const Vec3& p) {
        const Vec3 q = back.rotate(p - torso.p);
        return Vec3{q.x / scale.x, q.y, q.z / scale.z};
    };
    float worst = 0.f;
    for (int i = 0; i <= 4; ++i)   // the upper arm from halfway (by the shoulder it meets the body by design) to the elbow
        worst = std::max(worst, torsoDepth(T, local(lerp(S, E, 0.5f + 0.125f * i)), upperR, worst));
    for (int i = 1; i <= 4; ++i)   // the forearm from the elbow to the cuff's rim (its last half is inside the gauntlet's
        worst = std::max(worst, torsoDepth(T, local(lerp(E, W, 0.1375f * i)), foreR, worst));   // cuff, on the controller)
    return worst;
}

// the elbow E0 (on the circle the two bones allow round the shoulder-to-wrist line) swung the least way round it until
// the arm is no deeper in the torso than `allow`: out to the side rather than in (going in counts half as far again),
// and only as far as it must, so it starts from where it was as soon as the arm meets the body (no jumps)
Vec3 elbowClear(const TorsoShape& T, const Pose& torso, const Vec3& scale, float side, const Vec3& S, const Vec3& W,
                const Vec3& E0, float upperR, float foreR, float allow) {
    if (armInTorso(T, torso, scale, S, E0, W, upperR, foreR) <= allow) return E0;
    const Vec3 sw = W - S;
    const float d = length(sw);
    if (d < 1e-4f) return E0;
    const Vec3 n = sw / d;
    const Vec3 C = S + n * dot(E0 - S, n);
    Vec3 u = E0 - C;
    const float rho = length(u);
    if (rho < 0.01f) return E0;   // (the arm straight: nothing to swing)
    u = u / rho;
    const Vec3 v = cross(n, u);
    auto at = [&](float phi) { return C + (u * std::cos(phi) + v * std::sin(phi)) * rho; };
    auto depth = [&](float phi) { return armInTorso(T, torso, scale, S, at(phi), W, upperR, foreR); };
    // which way round is out: the way the elbow first moves away from the torso's middle line
    const Vec3 outward = torso.q.rotate({side, 0, 0});
    const float outSign = dot(v, outward) >= 0 ? 1.f : -1.f;
    const float step = deg2rad(4.f), most = deg2rad(140.f);
    float found[2] = {-1.f, -1.f};   // [0] outward, [1] inward: the first clear angle
    float bestPhi = 0.f, bestDepth = depth(0.f);
    // NO WINGS (THE ROPE's bot from the far end, the owner's video, 2026-11-27: once a turn its elbows lifted like wings;
    // the owner's own slow arm circles the same, "the elbows flip inside out"): a hand low behind the hip puts the elbow
    // in the back, and out of it "the outside way" is up, to the shoulder and over. An elbow under clearCap below the
    // shoulder is swung no higher than that: past it the arm stays a little in the back (unseen from in front) rather
    // than lift. (An elbow already up there, a hand raised, isn't held down)
    const Vec3 upT = torso.q.rotate({0, 1, 0});
    const float cap = rigTuning().clearCap;
    const bool capped = cap > 0.f && dot(E0 - S, upT) < -cap && dot(W - S, upT) < -0.20f;   // (the hand low: crossed arms lift)
    for (int w = 0; w < 2; ++w) {
        const float sgn = w == 0 ? outSign : -outSign;
        float prev = 0.f;
        for (float a = step; a <= most + 1e-4f; a += step) {
            // (out is clear, and in can't be chosen from here on, below: the rest of the way round isn't asked, 0.3.33)
            if (w == 1 && found[0] >= 0.f && found[0] <= prev * rigTuning().clearInCost) break;
            if (capped && dot(at(sgn * a) - S, upT) > -cap) break;
            const float dd = depth(sgn * a);
            if (dd < bestDepth - 1e-4f) { bestDepth = dd; bestPhi = sgn * a; }
            if (dd <= allow) {   // clear: halve back toward the last step that wasn't
                float lo = prev, hi = a;
                for (int i = 0; i < 4; ++i) {
                    const float mid = (lo + hi) * 0.5f;
                    (depth(sgn * mid) <= allow ? hi : lo) = mid;
                }
                found[w] = hi;
                break;
            }
            prev = a;
        }
    }
    float phi;
    if (found[0] >= 0 && (found[1] < 0 || found[0] <= found[1] * rigTuning().clearInCost)) phi = outSign * found[0];
    else if (found[1] >= 0) phi = -outSign * found[1];
    else phi = bestPhi;   // (it can't clear: the hand is inside the body; as clear as it gets)
    return at(phi);
}

// OFF ITS OWN SHIELD (0.3.33; the owner's recorded matches: in 305 of 353 raises the forearm was drawn through the shield
// on its own hand, whenever the wrist bent past some 60 degrees). `pane`: the raised shield in the world, normal y.
// Whether the forearm E-W goes through it (its outline grown by kPaneRim)
constexpr float kPaneRim = 0.01f;
bool throughPane(const Pose& pane, float hx, float hz, const Vec3& E, const Vec3& W) {
    const Quat iq = pane.q.conj();
    const Vec3 a = iq.rotate(E - pane.p), b = iq.rotate(W - pane.p);
    if (a.y * b.y >= 0.f) return false;
    const Vec3 c = lerp(a, b, a.y / (a.y - b.y));
    return std::fabs(c.x) <= hx + kPaneRim && std::fabs(c.z) <= hz + kPaneRim;
}
// the elbow E0 swung the least way round the shoulder-to-wrist line until its forearm is clear of the pane and the arm no
// deeper in the body than it was (or than `allow`); lifted no higher than the shoulder or the hand (no wings); E0 where
// nothing within reach clears both. foreEnd(E): where the forearm ends for that elbow
template <class End>
Vec3 elbowOffPane(const Pose& pane, float hx, float hz, const TorsoShape& T, const Pose& torso, const Vec3& scale, const Vec3& S,
                  const Vec3& W, const Vec3& E0, float upperR, float foreR, float allow, const Vec3& back, const End& foreEnd) {
    if (!throughPane(pane, hx, hz, E0, foreEnd(E0))) return E0;
    const Vec3 sw = W - S;
    const float d = length(sw);
    if (d < 1e-4f) return E0;
    const Vec3 n = sw / d;
    const Vec3 C = S + n * dot(E0 - S, n);
    Vec3 u = E0 - C;
    const float rho = length(u);
    if (rho < 0.01f) return E0;
    u = u / rho;
    const Vec3 v = cross(n, u);
    const Vec3 up = torso.q.rotate({0, 1, 0});
    const float high = std::max(dot(E0 - S, up), std::max(0.f, dot(W - S, up))) + 0.03f;
    const float deep = std::max(allow + 0.01f, armInTorso(T, torso, scale, S, E0, W, upperR, foreR));
    auto at = [&](float phi) { return C + (u * std::cos(phi) + v * std::sin(phi)) * rho; };
    // (how straight the wrist is, 1 straight: never bent further for it)
    auto straight = [&](const Vec3& E) { const Vec3 w = E - foreEnd(E); return dot(w, back) / std::max(1e-4f, length(w)); };
    const float bent = straight(E0) - 0.03f;
    auto clear = [&](float phi) {
        const Vec3 E = at(phi);
        return dot(E - S, up) <= high && straight(E) >= bent && !throughPane(pane, hx, hz, E, foreEnd(E)) &&
               armInTorso(T, torso, scale, S, E, W, upperR, foreR) <= deep;
    };
    const float step = deg2rad(8.f), most = deg2rad(144.f);
    for (float a = step; a <= most + 1e-4f; a += step)
        for (float sgn : {1.f, -1.f})
            if (clear(sgn * a)) {
                float lo = a - step, hi = a;
                for (int i = 0; i < 4; ++i) {
                    const float mid = (lo + hi) * 0.5f;
                    (clear(sgn * mid) ? hi : lo) = mid;
                }
                return at(sgn * hi);
            }
    return E0;
}
}  // namespace

float armInBody(const Rig& r, const AvatarDesc& d, int k) {
    const TorsoShape& T = kTorsoShape[bodyType(d)];
    const Build B = buildOf(d.build);
    const float thick = B.arm * rigTuning().armThick * rigTuning().armClearShare;
    return armInTorso(T, r.torso, {B.width, 1.f, B.depth}, r.upper[k].a, r.upper[k].b, r.fore[k].b, T.upperArm * thick,
                      T.foreArm * thick);
}

const BodyBind& bodyBind(int body) { return kBodyBind[body < 0 ? 0 : body > 1 ? 1 : body]; }

Vec3 levelFacing(const Quat& q) {
    Vec3 f = q.rotate({0, 0, -1});
    f.y = 0;
    const float lf = length(f), tw = std::sqrt(q.w * q.w + q.y * q.y);
    if (tw < 1e-3f) return lf > 1e-4f ? f / lf : Vec3{0, 0, -1};
    const Vec3 t = Quat{0, q.y / tw, 0, q.w / tw}.rotate({0, 0, -1});
    if (lf < 1e-4f || dot(f, t) <= 0.f) return t;   // (straight up or down, and past it)
    float w = std::min(1.f, std::max(0.f, (lf - 0.26f) / 0.24f));   // (level part: 0.5 at 60 degrees, 0.26 at 75)
    if (w >= 1.f) return f / lf;
    w = w * w * (3.f - 2.f * w);
    return normalize(t * (1.f - w) + f * (w / lf));
}

Mat4 affineInverse(const Mat4& m) {
    const float* a = m.m;   // column-major 3x3 + translation
    const float c00 = a[5] * a[10] - a[9] * a[6], c01 = a[8] * a[6] - a[4] * a[10], c02 = a[4] * a[9] - a[8] * a[5];
    const float det = a[0] * c00 + a[1] * c01 + a[2] * c02;
    const float id = std::fabs(det) > 1e-12f ? 1.f / det : 0.f;
    Mat4 r = Mat4::identity();
    r.m[0] = c00 * id;                               r.m[4] = c01 * id;                               r.m[8] = c02 * id;
    r.m[1] = (a[9] * a[2] - a[1] * a[10]) * id;      r.m[5] = (a[0] * a[10] - a[8] * a[2]) * id;      r.m[9] = (a[8] * a[1] - a[0] * a[9]) * id;
    r.m[2] = (a[1] * a[6] - a[5] * a[2]) * id;       r.m[6] = (a[4] * a[2] - a[0] * a[6]) * id;       r.m[10] = (a[0] * a[5] - a[4] * a[1]) * id;
    for (int i = 0; i < 3; ++i) r.m[12 + i] = -(r.m[i] * a[12] + r.m[4 + i] * a[13] + r.m[8 + i] * a[14]);
    return r;
}

static bool g_ctlWristOn[2] = {false, false};
static Vec3 g_ctlWrist[2];
void setControllerWrist(int h, const Vec3& p) {
    g_ctlWrist[h & 1] = p;
    g_ctlWristOn[h & 1] = true;
}
static uint32_t g_roundStyles[2] = {0, 0};
static Vec3 g_roundWrist[2];
void setRoundWrist(int h, uint32_t styles, const Vec3& inGrip) {
    g_roundStyles[h & 1] = styles;
    g_roundWrist[h & 1] = inGrip;
}
static struct { bool ok = false; Vec3 w; Pose grip; } g_liveWrist[2];
void setLiveWrist(int h, bool ok, const Vec3& inGrip, const Pose& grip) {
    if (h < 0 || h > 1) return;
    g_liveWrist[h].ok = ok;
    g_liveWrist[h].w = inGrip;
    g_liveWrist[h].grip = grip;
}
static bool liveWristOf(int h, const Pose& grip, Vec3& w) {
    const auto& L = g_liveWrist[h];
    if (!L.ok || length(L.grip.p - grip.p) > 1e-5f ||
        std::fabs(L.grip.q.x - grip.q.x) + std::fabs(L.grip.q.y - grip.q.y) + std::fabs(L.grip.q.z - grip.q.z) +
                std::fabs(L.grip.q.w - grip.q.w) > 1e-5f)
        return false;
    w = L.w;
    return true;
}

RigTuning& rigTuning() { static RigTuning t; return t; }

Pose cuffPose(bool left) {
    const RigTuning& T = rigTuning();
    const float s = left ? -1.f : 1.f;
    const Quat q = gripEuler(T.cuffRot, left);
    const Vec3 piv{s * kCuffPivot.x, kCuffPivot.y, kCuffPivot.z};
    return {q, piv + Vec3{s * T.cuffPos.x, T.cuffPos.y, T.cuffPos.z} - q.rotate(piv)};
}

Quat cuffTurn(const Vec3& straight, const Vec3& fore, float mostDeg) {
    const float ls = length(straight), lf = length(fore);
    if (!(ls > 1e-6f) || !(lf > 1e-6f)) return Quat{};
    const Vec3 s = straight / ls, f = fore / lf;
    const float angle = std::acos(clampf(dot(s, f), -1.f, 1.f));
    const Vec3 axis = cross(s, f);
    const float la = length(axis);
    if (angle < 1e-4f || !(la > 1e-6f)) return Quat{};   // (straight, or straight back along itself: no one way to turn)
    return Quat::axisAngle(axis / la, std::min(angle, deg2rad(mostDeg)));
}

// the gap left showing at hand k (gl: all of it), at the state's clock: all of it while the hand holds the ball, closed (or
// opened again) no faster than kHandShiftSpeed, so the gauntlet never jumps; never more than the gap itself
static float slackNow(const RigState& st, int k, float gl, bool holding) {
    if (st.shiftAt < 0.0) return holding ? gl : 0.f;
    const float step = kHandShiftSpeed * clampf(float(st.time - st.shiftAt), 0.f, 0.1f);
    return std::min(gl, holding ? st.shiftSlack[k] + step : std::max(0.f, st.shiftSlack[k] - step));
}

void noteArms(RigState& st, const Rig& r, const PlayerInput& in) {
    // (THE WRIST MEETS THE ARM: eased by stepRig's clock, so every draw of one frame agrees)
    const bool first = st.shiftAt < 0.0;
    const float dt = first ? 0.f : clampf(float(st.time - st.shiftAt), 0.f, 0.1f);
    for (int k = 0; k < 2; ++k) {
        const Vec3 fore = r.fore[k].a - r.fore[k].b;
        st.foreKnown[k] = r.arm[k] && in.hand[k].tracked && length(fore) > 1e-4f;
        const bool holding = in.hand[k].holding;
        const float want = holding ? 0.f : 1.f;
        st.freeWeight[k] = first ? want : st.freeWeight[k] + clampf(want - st.freeWeight[k], -dt / kHandFreeEase, dt / kHandFreeEase);
        if (!st.foreKnown[k]) { st.handShift[k] = {0, 0, 0}; st.shiftSlack[k] = 0.f; continue; }
        const Quat inv = in.hand[k].grip.q.conj();
        st.foreDir[k] = inv.rotate(fore / length(fore));
        st.foreB[k] = inv.rotate(r.fore[k].b - in.hand[k].grip.p);
        st.foreEnd[k] = inv.rotate(r.pivot[k] - in.hand[k].grip.p);   // (THE WRIST JOINT: where the cuff turns)
        st.foreLine[k] = inv.rotate(r.foreLine[k]);
        st.foreTurnTo[k] = inv.rotate(r.foreTo[k]);
        st.pivotWeight[k] = r.pivotWeight[k];
        st.foreElbow[k] = inv.rotate(r.fore[k].a - in.hand[k].grip.p);
        Vec3 gap = (r.arm[k] ? r.foreShort[k] : r.fore[k].b) - r.wrist[k];
        float gl = length(gap);
        if (gl > kHandShiftMost) { gap = gap * (kHandShiftMost / gl); gl = kHandShiftMost; }
        const float slack = slackNow(st, k, gl, holding);   // (the gap left showing: THE ARM COVERS THE GAP draws the arm over it)
        st.shiftSlack[k] = slack;
        st.handShift[k] = gl > 1e-6f ? inv.rotate(gap) * (1.f - slack / gl) : Vec3{0, 0, 0};
    }
    st.shiftAt = st.time;   // (after both: slackNow counts from it)
}

Vec3 handShift(const RigState& st, int h) {
    const int s = h & 1;
    if (!st.foreKnown[s]) return {0, 0, 0};
    const Vec3 v = st.handShift[s];
    return {s == 0 ? -v.x : v.x, v.y, v.z};
}

// each plate cuff's two rims' centres (gauntlet_<k>_cuff.mdl's trim rings, in grip space before cuffPose: the wrist's,
// then the elbow's; tools/blender/make_props.py); the CONTROLLER (3) has no cuff
static const Vec3 kCuffRims[kGauntletStyles][2] = {
    {{0.0166f, 0.0271f, 0.0525f}, {0.0289f, 0.0356f, 0.1160f}},   // STRIKER
    {{0.0233f, 0.0348f, 0.0501f}, {0.0203f, 0.0251f, 0.1150f}},   // TITAN
    {{0.0189f, 0.0143f, 0.0421f}, {0.0270f, 0.0308f, 0.1000f}},   // PHANTOM
    {{0, 0, 0}, {0, 0, 0}},
    {{0.0233f, 0.0348f, 0.0501f}, {0.0203f, 0.0251f, 0.1150f}},   // (TITAN's, dressed)
    {{0.0189f, 0.0143f, 0.0421f}, {0.0270f, 0.0308f, 0.1000f}},   // (PHANTOM's, dressed)
    {{0.0206f, 0.0174f, 0.0413f}, {0.0270f, 0.0284f, 0.1014f}},
    {{0, 0, 0}, {0, 0, 0}},   // (CLASSIC: made round the straight wrist's line itself, from the forearm's end)
};
static bool hasRims(int style) {
    return style >= 0 && style < kGauntletStyles && length(kCuffRims[style][1] - kCuffRims[style][0]) > 1e-4f;
}

Vec3 cuffRingAxis(int style) {
    return hasRims(style) ? normalize(kCuffRims[style][1] - kCuffRims[style][0]) : normalize(kStraightWrist);
}

// the hand's own line (the drawn frame): a plate cuff's rim to rim at rest (it was fitted in line with the fist), else
// the straight wrist's
static Vec3 handLine(int style) {
    return hasRims(style) ? cuffPose(false).q.rotate(cuffRingAxis(style)) : normalize(kStraightWrist);
}

Pose handPose(const RigState& st, int h, int style) {
    const int s = h & 1;
    if (!st.foreKnown[s]) return Pose{};
    const float x = s == 0 ? -1.f : 1.f;   // (the left's own frame -> the one it is drawn in, mirrored)
    const Vec3 S = handShift(st, h);
    const Vec3 at{x * st.foreEnd[s].x, st.foreEnd[s].y, st.foreEnd[s].z};
    const Vec3 E = Vec3{x * st.foreElbow[s].x, st.foreElbow[s].y, st.foreElbow[s].z} - S;   // (the elbow, the hand moved)
    const Vec3 line = handLine(style), to = E - at;
    Quat q{};
    const float lt = length(to);
    if (lt > 1e-4f) {
        const float bend = rad2deg(std::acos(clampf(dot(line, to / lt), -1.f, 1.f)));
        const float over = (bend - kWristBendMost) * clampf(st.freeWeight[s], 0.f, 1.f);
        const Vec3 axis = cross(line, to / lt);
        if (over > 0.f && length(axis) > 1e-6f) q = Quat::axisAngle(normalize(axis), deg2rad(over));
    }
    return {q, S + at - q.rotate(at)};
}

// THE WRIST JOINT: the cuff turned with the forearm all the way once the joint has taken over (from a third of the way:
// the forearm comes into it from the elbow whatever the bend, the cuff on it, never off it), no further than
// kWristMostDeg before
static float wristMost(const RigState& st, int s) {
    const float w = clampf(st.pivotWeight[s] / 0.3f, 0.f, 1.f);
    return kWristMostDeg + (180.f - kWristMostDeg) * w * w * (3.f - 2.f * w);
}

Pose cuffBendFor(const RigState& st, int h, int style, bool moved) {
    // (ARM GAP, the owner on MOJO, 2026-12-14 night: "a huge gap in my forearm and elbow": the plate cuffs had been turned
    // so their two rims' centres ran to the elbow, which tilted them some 20 degrees off the fit they were built and tuned
    // in (tools/blender/make_props.py: the wrist pieces along kStraightWrist), the elbow rim cutting across the bracer
    // and the cuff standing off the arm, her reflection's included. Every cuff now turns as THE WRIST BENDS turned it,
    // kStraightWrist onto the forearm about the forearm's end, in the moved hand's frame)
    const int s = h & 1;
    if (!st.foreKnown[s]) return Pose{};
    const float x = s == 0 ? -1.f : 1.f;
    const Pose hp = moved ? handPose(st, h, style) : Pose{};
    const Quat hi = hp.q.conj();
    const Vec3 at = hi.rotate(Vec3{x * st.foreEnd[s].x, st.foreEnd[s].y, st.foreEnd[s].z} - hp.p);   // (in the hand's frame)
    const Quat q = cuffTurn(Vec3{x * st.foreLine[s].x, st.foreLine[s].y, st.foreLine[s].z},   // (the line: the hand's own)
                            hi.rotate(Vec3{x * st.foreTurnTo[s].x, st.foreTurnTo[s].y, st.foreTurnTo[s].z}), wristMost(st, s));
    return {q, at - q.rotate(at)};
}

Pose cuffBend(const RigState& st, int h) {
    const int s = h & 1;
    if (!st.foreKnown[s]) return Pose{};
    const float x = s == 0 ? -1.f : 1.f;   // (the left's own frame -> the one it is drawn in, mirrored)
    const Vec3 at{x * st.foreEnd[s].x, st.foreEnd[s].y, st.foreEnd[s].z};
    const Quat q = cuffTurn({x * st.foreLine[s].x, st.foreLine[s].y, st.foreLine[s].z},
                            {x * st.foreTurnTo[s].x, st.foreTurnTo[s].y, st.foreTurnTo[s].z}, wristMost(st, s));
    return {q, at - q.rotate(at)};
}

Pose fistPose() {
    // turned 30 degrees about the knuckle bumper (game.h Tunables::knuckleOffset, as it stands by default), so the
    // knuckle glass and the ball stay on it; then 2 cm toward the thumb and 2.5 cm back into the cuff's opening
    const Vec3 kn{0, -0.026f, -0.057f};
    const Quat q = Quat::axisAngle({1, 0, 0}, deg2rad(30.f));
    return {q, kn + Vec3{0, 0.020f, 0.025f} - q.rotate(kn)};
}

// ---------------------------------------------------------------- HANDS APART
namespace {
constexpr float kShapeVoxel = 0.003f;   // the grid's spacing (m)
constexpr int kShapePad = 3;            // its border, in points
constexpr float kPointCell = 0.010f;    // one surface point per cell this size

Vec3 xfPoint(const Mat4& m, const Vec3& v) {
    return {m.m[0] * v.x + m.m[4] * v.y + m.m[8] * v.z + m.m[12], m.m[1] * v.x + m.m[5] * v.y + m.m[9] * v.z + m.m[13],
            m.m[2] * v.x + m.m[6] * v.y + m.m[10] * v.z + m.m[14]};
}
Vec3 xfDir(const Mat4& m, const Vec3& v) {
    return {m.m[0] * v.x + m.m[4] * v.y + m.m[8] * v.z, m.m[1] * v.x + m.m[5] * v.y + m.m[9] * v.z, m.m[2] * v.x + m.m[6] * v.y + m.m[10] * v.z};
}

// the exact squared distance transform along one line (Felzenszwalb and Huttenlocher), in place: f holds 0 at the
// features and kFar elsewhere
constexpr float kFar = 1e20f;
void edtLine(float* f, int n, std::vector<float>& g, std::vector<int>& v, std::vector<float>& z) {
    int first = 0;
    while (first < n && f[first] >= kFar) ++first;
    if (first == n) return;   // (nothing near on this line yet: it stays far)
    g.assign(f, f + n);
    v.resize(n);
    z.resize(n + 1);
    int k = 0;
    v[0] = first; z[0] = -1e30f; z[1] = 1e30f;
    for (int q = first + 1; q < n; ++q) {
        if (g[q] >= kFar) continue;
        float s = ((g[q] + float(q) * q) - (g[v[k]] + float(v[k]) * v[k])) / (2.f * (q - v[k]));
        while (k > 0 && s <= z[k]) {
            --k;
            s = ((g[q] + float(q) * q) - (g[v[k]] + float(v[k]) * v[k])) / (2.f * (q - v[k]));
        }
        ++k;
        v[k] = q; z[k] = s; z[k + 1] = 1e30f;
    }
    k = 0;
    for (int q = 0; q < n; ++q) {
        while (z[k + 1] < q) ++k;
        f[q] = float(q - v[k]) * (q - v[k]) + g[v[k]];
    }
}

// squared distance (in grid steps) from every point to the nearest feature point
std::vector<float> edt3(const std::vector<uint8_t>& feature, const int n[3]) {
    const size_t N = size_t(n[0]) * n[1] * n[2];
    std::vector<float> f(N);
    for (size_t i = 0; i < N; ++i) f[i] = feature[i] ? 0.f : kFar;
    std::vector<float> line, g, z;
    std::vector<int> v;
    const size_t stride[3] = {1, size_t(n[0]), size_t(n[0]) * n[1]};
    for (int ax = 0; ax < 3; ++ax) {
        const int a1 = (ax + 1) % 3, a2 = (ax + 2) % 3;
        line.resize(n[ax]);
        for (int j = 0; j < n[a1]; ++j)
            for (int k = 0; k < n[a2]; ++k) {
                const size_t base = j * stride[a1] + k * stride[a2];
                for (int i = 0; i < n[ax]; ++i) line[i] = f[base + i * stride[ax]];
                edtLine(line.data(), n[ax], g, v, z);
                for (int i = 0; i < n[ax]; ++i) f[base + i * stride[ax]] = line[i];
            }
    }
    return f;
}
}  // namespace

void buildHandShape(HandShape& s, const uint8_t* verts, int stride, int nv, const uint32_t* idx, int ni, const Mat4& toFrame,
                    int sides) {
    s = HandShape();
    if (nv <= 0 || ni < 3) return;
    std::vector<Vec3> P(nv);
    Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    for (int i = 0; i < nv; ++i) {
        float p[3];
        std::memcpy(p, verts + size_t(i) * stride, 12);
        P[i] = xfPoint(toFrame, {p[0], p[1], p[2]});
        lo = {std::min(lo.x, P[i].x), std::min(lo.y, P[i].y), std::min(lo.z, P[i].z)};
        hi = {std::max(hi.x, P[i].x), std::max(hi.y, P[i].y), std::max(hi.z, P[i].z)};
    }
    const float h = kShapeVoxel;
    s.h = h;
    s.lo = lo - Vec3{h, h, h} * float(kShapePad);
    const Vec3 span = hi - lo;
    s.n[0] = int(std::ceil(span.x / h)) + 2 * kShapePad + 1;
    s.n[1] = int(std::ceil(span.y / h)) + 2 * kShapePad + 1;
    s.n[2] = int(std::ceil(span.z / h)) + 2 * kShapePad + 1;
    if (s.n[0] * s.n[1] * s.n[2] > 400000) { s = HandShape(); return; }   // (not a hand)
    const int* n = s.n;
    const size_t N = size_t(n[0]) * n[1] * n[2];
    auto at = [&](int x, int y, int z) { return (size_t(z) * n[1] + y) * n[0] + x; };
    // the surface: each triangle sampled half a step apart, its grid points marked; one surface point kept for
    // each centimetre cell (the first one sampled there)
    std::vector<uint8_t> surf(N, 0);
    std::vector<Vec3> samples;
    const int cells[3] = {int(span.x / kPointCell) + 1, int(span.y / kPointCell) + 1, int(span.z / kPointCell) + 1};
    std::vector<uint8_t> cellTaken(size_t(cells[0]) * cells[1] * cells[2], 0);
    for (int t = 0; t + 2 < ni; t += 3) {
        if (idx[t] >= uint32_t(nv) || idx[t + 1] >= uint32_t(nv) || idx[t + 2] >= uint32_t(nv)) continue;
        const Vec3 A = P[idx[t]], B = P[idx[t + 1]], C = P[idx[t + 2]];
        const float e = std::max(length(B - A), std::max(length(C - B), length(A - C)));
        const int m = std::max(1, std::min(200, int(std::ceil(e / (h * 0.5f)))));
        for (int i = 0; i <= m; ++i)
            for (int j = 0; i + j <= m; ++j) {
                const float u = float(i) / m, w = float(j) / m;
                const Vec3 p = A * u + B * w + C * (1.f - u - w);
                const int gx = int(std::floor((p.x - s.lo.x) / h + 0.5f)), gy = int(std::floor((p.y - s.lo.y) / h + 0.5f)),
                          gz = int(std::floor((p.z - s.lo.z) / h + 0.5f));
                if (gx < 0 || gy < 0 || gz < 0 || gx >= n[0] || gy >= n[1] || gz >= n[2]) continue;
                surf[at(gx, gy, gz)] = 1;
                const int cx = std::min(cells[0] - 1, std::max(0, int((p.x - lo.x) / kPointCell)));
                const int cy = std::min(cells[1] - 1, std::max(0, int((p.y - lo.y) / kPointCell)));
                const int cz = std::min(cells[2] - 1, std::max(0, int((p.z - lo.z) / kPointCell)));
                uint8_t& taken = cellTaken[(size_t(cz) * cells[1] + cy) * cells[0] + cx];
                if (!taken) { taken = 1; samples.push_back(p); }
            }
    }
    // inside: the surface on at least `sides` of the six directions along the axes
    std::vector<uint8_t> count(N, 0);
    for (int ax = 0; ax < 3; ++ax) {
        const int a1 = (ax + 1) % 3, a2 = (ax + 2) % 3;
        for (int j = 0; j < n[a1]; ++j)
            for (int k = 0; k < n[a2]; ++k) {
                int c[3];
                c[a1] = j; c[a2] = k;
                bool seen = false;
                for (int i = 0; i < n[ax]; ++i) { c[ax] = i; const size_t q = at(c[0], c[1], c[2]); seen |= surf[q] != 0; count[q] += seen; }
                seen = false;
                for (int i = n[ax] - 1; i >= 0; --i) { c[ax] = i; const size_t q = at(c[0], c[1], c[2]); seen |= surf[q] != 0; count[q] += seen; }
            }
    }
    std::vector<uint8_t> solid(N), empty(N);
    for (size_t q = 0; q < N; ++q) { solid[q] = surf[q] || count[q] >= sides; empty[q] = !solid[q]; }
    const std::vector<float> toSolid = edt3(solid, n), toEmpty = edt3(empty, n);
    s.d.resize(N);
    for (size_t q = 0; q < N; ++q) {   // (zero through the outermost solid points: the surface runs through them)
        const float mm = solid[q] ? -(float(std::sqrt(toEmpty[q])) - 1.f) * h * 1000.f : float(std::sqrt(toSolid[q])) * h * 1000.f;
        s.d[q] = int8_t(std::max(-120.f, std::min(120.f, std::round(mm))));
    }
    // the surface points on its outside (not those within it, such as the dark grip inside the fist)
    for (const Vec3& p : samples)
        if (s.dist(p) > -h * 1.5f) s.pts.push_back(p);
    if (s.pts.empty()) { s = HandShape(); return; }
    Vec3 plo{1e9f, 1e9f, 1e9f}, phi{-1e9f, -1e9f, -1e9f};
    for (const Vec3& p : s.pts) {
        plo = {std::min(plo.x, p.x), std::min(plo.y, p.y), std::min(plo.z, p.z)};
        phi = {std::max(phi.x, p.x), std::max(phi.y, p.y), std::max(phi.z, p.z)};
    }
    s.c = (plo + phi) * 0.5f;
    for (const Vec3& p : s.pts) s.r = std::max(s.r, length(p - s.c));
    s.r += h;
}

float HandShape::dist(const Vec3& p) const {
    if (d.empty()) return 1.f;
    const float g[3] = {(p.x - lo.x) / h, (p.y - lo.y) / h, (p.z - lo.z) / h};
    float off2 = 0, f[3];
    int i0[3];
    for (int k = 0; k < 3; ++k) {
        const float c = std::max(0.f, std::min(float(n[k] - 1), g[k]));
        off2 += (g[k] - c) * (g[k] - c);
        i0[k] = std::min(n[k] - 2, int(c));
        f[k] = c - i0[k];
    }
    auto v = [&](int dx, int dy, int dz) { return float(d[(size_t(i0[2] + dz) * n[1] + (i0[1] + dy)) * n[0] + (i0[0] + dx)]); };
    const float x00 = v(0, 0, 0) + (v(1, 0, 0) - v(0, 0, 0)) * f[0], x10 = v(0, 1, 0) + (v(1, 1, 0) - v(0, 1, 0)) * f[0];
    const float x01 = v(0, 0, 1) + (v(1, 0, 1) - v(0, 0, 1)) * f[0], x11 = v(0, 1, 1) + (v(1, 1, 1) - v(0, 1, 1)) * f[0];
    const float y0 = x00 + (x10 - x00) * f[1], y1 = x01 + (x11 - x01) * f[1];
    return (y0 + (y1 - y0) * f[2]) * 0.001f + std::sqrt(off2) * h;
}

Vec3 HandShape::normal(const Vec3& p) const {
    const float e = h * 0.75f;
    const Vec3 g{dist(p + Vec3{e, 0, 0}) - dist(p - Vec3{e, 0, 0}), dist(p + Vec3{0, e, 0}) - dist(p - Vec3{0, e, 0}),
                 dist(p + Vec3{0, 0, e}) - dist(p - Vec3{0, 0, e})};
    const float l = length(g);
    if (l > 1e-6f) return g / l;
    const Vec3 o = p - c;   // (flat there: straight out from the middle)
    return length(o) > 1e-6f ? normalize(o) : Vec3{0, 1, 0};
}

namespace {
// how deep any surface point of either hand is inside the other, with hand b moved S against hand a; `vote` (when
// given) adds up each one's way out for hand b, by its depth; it stops early once one is deeper than `enough`
float apartDepth(const HandPart* a, int na, const HandPart* b, int nb, const Vec3& S, Vec3* vote, float enough) {
    float deepest = 0;
    for (int i = 0; i < na; ++i)
        for (int j = 0; j < nb; ++j) {
            const HandPart& A = a[i];
            const HandPart& B = b[j];
            if (!A.shape || !B.shape || !A.shape->valid() || !B.shape->valid()) continue;
            const Vec3 ca = xfPoint(A.place, A.shape->c), cb = xfPoint(B.place, B.shape->c) + S;
            if (length(ca - cb) > A.shape->r + B.shape->r) continue;
            for (const Vec3& p : A.shape->pts) {   // a's surface inside b: b goes back, the way out of b reversed
                const Vec3 w = xfPoint(A.place, p);
                if (length(w - cb) > B.shape->r) continue;
                const Vec3 q = xfPoint(B.inv, w - S);
                const float d = B.shape->dist(q);
                if (d >= 0) continue;
                deepest = std::max(deepest, -d);
                if (vote) *vote = *vote + xfDir(B.place, B.shape->normal(q)) * d;
                else if (deepest > enough) return deepest;
            }
            for (const Vec3& p : B.shape->pts) {   // b's surface inside a: b goes on, the way out of a
                const Vec3 w = xfPoint(B.place, p) + S;
                if (length(w - ca) > A.shape->r) continue;
                const Vec3 q = xfPoint(A.inv, w);
                const float d = A.shape->dist(q);
                if (d >= 0) continue;
                deepest = std::max(deepest, -d);
                if (vote) *vote = *vote + xfDir(A.place, A.shape->normal(q)) * -d;
                else if (deepest > enough) return deepest;
            }
        }
    return deepest;
}

constexpr float kApartTouch = 0.001f;   // deeper than this, they cross (m)
constexpr float kApartStep = 0.004f;

// the least distance along D from which, out to maxShift, the hands stay apart (stepped, then halved down); more
// than maxShift when they don't come apart within it
float apartAlong(const HandPart* a, int na, const HandPart* b, int nb, const Vec3& D, float maxShift) {
    float last = 0;   // the furthest step at which they still cross (0: only where they are)
    for (float t = kApartStep; t < maxShift + kApartStep * 0.5f; t += kApartStep)
        if (apartDepth(a, na, b, nb, D * t, nullptr, kApartTouch) > kApartTouch) last = t;
    if (last >= maxShift - kApartStep * 0.5f) return maxShift * 2.f;
    float lo = last, hi = std::min(maxShift, last + kApartStep);
    for (int i = 0; i < 3; ++i) {
        const float mid = (lo + hi) * 0.5f;
        (apartDepth(a, na, b, nb, D * mid, nullptr, kApartTouch) > kApartTouch ? lo : hi) = mid;
    }
    return hi;
}
}  // namespace

namespace {
// the closest points of segments p0-p1 and q0-q1
void closestOnSegments(const Vec3& p0, const Vec3& p1, const Vec3& q0, const Vec3& q1, Vec3& cp, Vec3& cq) {
    const Vec3 d1 = p1 - p0, d2 = q1 - q0, r = p0 - q0;
    const float a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r);
    float s = 0, t = 0;
    if (a < 1e-10f && e < 1e-10f) { cp = p0; cq = q0; return; }
    if (a < 1e-10f) {
        t = clampf(f / e, 0.f, 1.f);
    } else {
        const float c = dot(d1, r);
        if (e < 1e-10f) {
            s = clampf(-c / a, 0.f, 1.f);
        } else {
            const float b = dot(d1, d2), den = a * e - b * b;
            s = den > 1e-10f ? clampf((b * f - c * e) / den, 0.f, 1.f) : 0.5f;   // (parallel: their middles)
            t = (b * s + f) / e;
            if (t < 0) { t = 0; s = clampf(-c / a, 0.f, 1.f); }
            else if (t > 1) { t = 1; s = clampf((b - c) / a, 0.f, 1.f); }
        }
    }
    cp = p0 + d1 * s;
    cq = q0 + d2 * t;
}
}  // namespace

Vec3 handsApartShift(const HandPart* a, int na, const HandPart* b, int nb, float maxShift) {
    // The way apart: each hand's middle line (from its fist's middle to its cuff's), and the way from the nearest point
    // of one to the other's: across when the hands are side by side, over or under when the wrists cross (the way
    // they already are). Along it, the least distance from which they stay apart. (A way picked from the points inside
    // went back and forth: sliding apart, hands can first cross deeper, and more than half a fist across, the way out
    // of it points back; choosing between two ways flipped crossed wrists over and under.)
    if (na <= 0 || nb <= 0 || !a[0].shape || !b[0].shape || apartDepth(a, na, b, nb, {0, 0, 0}, nullptr, kApartTouch) <= kApartTouch)
        return {0, 0, 0};
    auto line = [](const HandPart* h, int n, Vec3& p0, Vec3& p1) {
        p0 = xfPoint(h[0].place, h[0].shape->c);
        p1 = n > 1 && h[1].shape && h[1].shape->valid() ? xfPoint(h[1].place, h[1].shape->c) : p0;
    };
    Vec3 a0, a1, b0, b1, ca, cb;
    line(a, na, a0, a1);
    line(b, nb, b0, b1);
    closestOnSegments(a0, a1, b0, b1, ca, cb);
    Vec3 D = cb - ca;
    if (length(D) < 0.001f) {   // (the middle lines meet: across both, the way from one fist to the other)
        D = cross(a1 - a0, b1 - b0);
        if (dot(D, b0 - a0) < 0) D = D * -1.f;
        if (length(D) < 1e-6f) D = b0 - a0;
        if (length(D) < 1e-6f) D = {1, 0, 0};
    }
    D = normalize(D);
    return D * std::min(maxShift, apartAlong(a, na, b, nb, D, maxShift));
}

float handsApartDepth(const HandPart* a, int na, const HandPart* b, int nb, const Vec3& S) {
    return apartDepth(a, na, b, nb, S, nullptr, 1e9f);
}

bool handShapeFromModel(HandShape& s, const uint8_t* data, size_t size, const Mat4& toFrame, int sides) {
    s = HandShape();
    if (size < 24 || std::memcmp(data, "SMDL", 4) != 0) return false;
    uint32_t hdr[5];
    std::memcpy(hdr, data + 4, sizeof hdr);
    const size_t vsz = hdr[0] >= 3 ? 52 : 44;
    if (size < 24 + size_t(hdr[1]) * vsz + size_t(hdr[2]) * 4) return false;
    std::vector<uint32_t> idx(hdr[2]);
    std::memcpy(idx.data(), data + 24 + size_t(hdr[1]) * vsz, idx.size() * 4);
    buildHandShape(s, data + 24, int(vsz), int(hdr[1]), idx.data(), int(hdr[2]), toFrame, sides);
    return s.valid();
}

Mat4 ueLocalToGrip(Vec3 locCm, Vec3 pyrDeg, Vec3 scale) {
    float p = deg2rad(pyrDeg.x), y = deg2rad(pyrDeg.y), r = deg2rad(pyrDeg.z);
    float sp = std::sin(p), cp = std::cos(p), sy = std::sin(y), cy = std::cos(y), sr = std::sin(r), cr = std::cos(r);
    float R[3][3] = {{cp * cy, cp * sy, sp}, {sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp}, {-(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp}};
    Mat4 T = Mat4::identity();
    for (int c = 0; c < 3; ++c) for (int rr = 0; rr < 3; ++rr) T.m[c * 4 + rr] = R[c][rr] * (&scale.x)[c];
    T.m[12] = locCm.x; T.m[13] = locCm.y; T.m[14] = locCm.z;
    Mat4 S{};   // gltf (x,y,z) m -> UE (x,z,y) cm
    S.m[0] = 100; S.m[6] = 100; S.m[9] = 100; S.m[15] = 1;
    Mat4 C{};   // UE cm -> grip (y, z, -x) m
    C.m[2] = -0.01f; C.m[4] = 0.01f; C.m[9] = 0.01f; C.m[15] = 1;
    return C * T * S;
}

// ---------------------------------------------------------------- THE REACH
// (ProjectArena-public PR #25 and issue #24, taken into the game 2026-11-17 with the owner's go: his
// reaching, plus ARM SIZING): a hand out of reach swings its shoulder forward about the collarbone's root, the
// collarbone's skin with it (in #24 the shoulder slid toward the hand while its skin stayed), turns and leans the
// torso toward it about the neck (the head and the neck's length stay), and the arm never stretches: what is left is a
// gap between the forearm and the gauntlet, which ARM SIZING closes by lengthening a player's arms to the reach their
// hands show. With a RigState (one per avatar, stepped once a frame) the torso and shoulders move smoothly; without
// one, the rig is the posture the moment asks for.
namespace {
// the torso leans at most 25 degrees (pitch and roll together) about the neck, bending at the waist: the hips stay
// upright under it (Rig::pelvis; leant whole, the hips and thighs swung out sideways: owner, 2026-11-17, the pictures,
// "I don't think that was a correct fix ... why can't we have a lean that is natural")
constexpr float kMaxTilt = 0.4363323f;
constexpr float kWaistY = -0.38f;            // the bend's middle (bind space; the shader blends from -0.50 to -0.26)
constexpr float kMaxProtract = 0.5235988f;   // a collarbone swings forward at most 30 degrees about its root
constexpr float kRigTau = 0.12f;             // the torso's and shoulders' smoothing (s)
constexpr float kTorsoSpeed = 2.0943951f;    // ... and their limits: 120 degrees a second
constexpr float kSlideSpeed = 0.4f;          // ... 40 cm a second
constexpr float kArmSizing = 1.5f;           // ARM SIZING: the arms lengthen toward a longer reach over this (s)
constexpr float kMaxArmScale = 1.35f;        // ... at most 35% longer (the feminine avatar's arms are 47 cm: a
                                             // tall player's reach is 1.3 times that)
// ... and they shorten toward the longest reach the hands have shown lately (the owner, 2026-11-17, her mirror videos:
// arms straight in life, the avatar's elbows bent, and nothing ever shortened them): that reach remembered, fading
// kPeakFall a second once kPeakHold has passed without a reach that long, while a hand is out kPeakOut of the arm's
// length or more (a full reach in play renews it; hands by the chest in a menu don't shorten them), the arms toward it
// over kArmShrink, never under kMinArmScale. (Held 20 s, then 0.5% a second until 2026-11-17: a player's and the
// owner's videos in the mirror, arms fully extended in life and the avatar's elbows bent, long forearms on the
// masculine body in the short-sleeved team kit; one long reach kept the arms long for minutes)
constexpr float kMinArmScale = 0.8f;
constexpr float kPeakHold = 5.f;
constexpr float kPeakFall = 0.03f;
constexpr float kPeakOut = 0.85f;
constexpr float kStraightFrom = 0.96f, kStraightAt = 0.985f;   // FULL REACH, STRAIGHT (solveWith)
constexpr float kUpperShare = 1.3f;   // the upper arm takes this much of ARM SIZING's change (its share of the length), the forearm the rest
constexpr float kArmShrink = 6.f;
constexpr float kTouch = 0.001f;             // an arm that comes within this of its hand reaches it (m)
float smooth01(float x) { x = clampf(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); }

float wrapAngle(float a) {
    while (a > kPi) a -= 2.f * kPi;
    while (a < -kPi) a += 2.f * kPi;
    return a;
}

struct RigFrame {
    const RigTuning* T;
    const BodyBind* K;
    Build B;
    Vec3 scale, neckTop;
    float headHeading = 0, restOffset = 0;   // the head's heading; the torso's at rest, against it (toward the hands)
    bool tracked[2];
    bool resting[2];   // AT REST: tracked as drawn only (restingHands): it never turns, leans or sizes the body
    Vec3 W[2];   // where each forearm reaches for: inside the gauntlet's cuff
    Vec3 J[2];   // THE WRIST JOINT: the cuff's joint, as cuffPose places it (a plate gauntlet's: joint[k])
    bool joint[2] = {false, false};
    float natural[2];   // each arm's length (tuned, not sized)
    const RigState::Pane* pane = nullptr;   // OFF ITS OWN SHIELD: the raised shields, by hand (none: no court's body)
};

RigFrame frameOf(const PlayerInput& in, const AvatarDesc& d) {
    RigFrame F;
    F.T = &rigTuning();
    F.K = &bodyBind(bodyType(d));
    F.B = buildOf(d.build);
    const RigTuning& T = *F.T;
    const BodyBind& K = *F.K;
    const Pose& h = in.head;
    F.scale = {F.B.width, 1.f, F.B.depth};
    // the head carries the neck top as in the bind pose; the torso hangs below it, so nodding or tilting the head never
    // swings the body
    F.neckTop = h.transform(K.neckTop - K.eye + T.neck);
    // at rest: the head's heading pulled toward the hands (looking aside while throwing keeps the chest on the throw),
    // never more than torsoLimitDeg from where the head looks
    const Vec3 hf = levelFacing(h.q);
    const Vec3 base0 = F.neckTop + Vec3{0, -K.neckTop.y, 0};
    Vec3 f = hf;
    Vec3 mid{0, 0, 0};
    int nt = 0;
    for (int k = 0; k < 2; ++k)
        if (in.hand[k].tracked && !in.hand[k].resting) { mid += in.hand[k].grip.p; ++nt; }
    if (nt) {
        Vec3 th = mid / float(nt) - base0;
        th.y = 0;
        if (length(th) > 0.12f) f = normalize(hf + normalize(th) * T.torsoFollow);
        const float c50 = std::cos(deg2rad(T.torsoLimitDeg)), s50 = std::sin(deg2rad(T.torsoLimitDeg));
        if (dot(f, hf) < c50) {
            Vec3 perp = f - hf * dot(f, hf);
            perp = length(perp) > 1e-5f ? normalize(perp) : Vec3{-hf.z, 0, hf.x};
            f = normalize(hf * c50 + perp * s50);
        }
    }
    F.headHeading = std::atan2(-hf.x, -hf.z);
    F.restOffset = wrapAngle(std::atan2(-f.x, -f.z) - F.headHeading);
    for (int k = 0; k < 2; ++k) {
        const float side = k == 1 ? 1.f : -1.f;
        F.tracked[k] = in.hand[k].tracked;
        F.resting[k] = in.hand[k].tracked && in.hand[k].resting;
        // the forearm ends inside the gauntlet's bracer or cuff (RigTuning forearmEnd, carried with the cuff when the
        // tuning tool moves it; the classic lancer's wrist ring, tools/blender/make_props.py)
        const Vec3 fe{side * T.forearmEnd.x, T.forearmEnd.y, T.forearmEnd.z};
        const int gk = gauntletOf(in.avatar);
        const bool round = plateGauntlet(gk) && (g_roundStyles[k] >> gk & 1u);   // (a plate round the controller)
        Vec3 fw = gk == 3 && g_ctlWristOn[k] ? g_ctlWrist[k]   // (the hand round the real controller)
                  : round                    ? g_roundWrist[k]
                                             : Vec3{side * 0.004f, -0.042f, 0.105f};
        // (THE LIVE HAND: yours, where it is posed; never a CONTROLLER drawn as its old fist, with no controller model:
        // its forearm ends in that fist, review 2026-12-03)
        if ((gk == 3 && g_ctlWristOn[k]) || round) liveWristOf(k, in.hand[k].grip, fw);
        // (every plate gauntlet's arm alike, CLASSIC's too: its cuff is drawn where this forearm ends, main.cpp
        // plateCuffAt. 381d136 had ended CLASSIC's at a point of its own with no wrist joint: its arm moved with the
        // hand, the elbow up to 35 cm off GRAPPLER's on the owner's motion log, 2026-12-16)
        F.W[k] = in.hand[k].grip.transform(plateGauntlet(gk) && !round ? cuffPose(k == 0).transform(fe) : fw);
        F.joint[k] = plateGauntlet(gk) && !round;
        F.J[k] = in.hand[k].grip.transform(cuffPose(k == 0).transform({side * kCuffPivot.x, kCuffPivot.y, kCuffPivot.z}));
        F.natural[k] = length(K.elbow[k] - K.shoulder[k]) * T.upperLen + length(K.wrist[k] - K.elbow[k]) * T.foreLen;
    }
    return F;
}

// the torso turned by a (x: heading against the head's, y: pitch, z: roll), about the neck
Quat torsoRot(const RigFrame& F, const Vec3& a) {
    return Quat::axisAngle({0, 1, 0}, F.headHeading + a.x) * Quat::axisAngle({0, 0, 1}, a.z) * Quat::axisAngle({1, 0, 0}, a.y);
}
Pose torsoAt(const RigFrame& F, const Vec3& a) {
    const Quat q = torsoRot(F, a);
    return {q, F.neckTop - q.rotate(F.K->neckTop)};
}
Vec3 constrain(const RigFrame& F, Vec3 a) {
    const float lim = deg2rad(F.T->torsoLimitDeg);
    a.x = clampf(a.x, -lim, lim);
    const float tilt = std::sqrt(a.y * a.y + a.z * a.z);
    if (tilt > kMaxTilt) { a.y *= kMaxTilt / tilt; a.z *= kMaxTilt / tilt; }
    return a;
}

// the shortest swing of the shoulder about the collarbone's root toward `wanted`, at most kMaxProtract (a swing,
// never the collarbone sliding)
Quat protraction(const Vec3& root, const Vec3& shoulder, const Vec3& wanted) {
    const Vec3 a = shoulder - root, b = wanted - root;
    if (length2(a) < 1e-8f || length2(b) < 1e-8f) return Quat{};
    const Vec3 na = normalize(a), nb = normalize(b);
    const float angle = std::acos(clampf(dot(na, nb), -1.f, 1.f));
    if (angle < 1e-6f) return Quat{};
    Vec3 axis = cross(na, nb);
    if (length2(axis) < 1e-10f) axis = cross(na, Vec3{0, 1, 0});
    return Quat::axisAngle(normalize(axis), std::min(angle, kMaxProtract));
}

struct Shoulder {
    Vec3 S;        // where the arm hangs from
    Vec3 S0;       // ... before the collarbone's forward swing
    Vec3 wanted;   // the swing the hand asks for (m, toward it)
    Mat4 clav;     // the collarbone's skin (bind -> world)
};

// arm k's shoulder on torso `torso`: lifted with a raised hand (a real one shrugs as the arm goes overhead: the
// collarbone turned up about a point near the neck, its skin with it, build_body_parts.py), then swung forward
// about the collarbone's root by `slide` (or as the hand asks, when null); `total`: the arm's length
Shoulder shoulderOf(const RigFrame& F, int k, const Pose& torso, const Mat4& torsoSkin, float total, const Vec3* slide) {
    const RigTuning& T = *F.T;
    const BodyBind& K = *F.K;
    const float side = k == 1 ? 1.f : -1.f;
    Shoulder o;
    const Vec3 rest = torso.transform({K.shoulder[k].x * F.scale.x + side * T.shoulder.x, K.shoulder[k].y + T.shoulder.y,
                                       K.shoulder[k].z * F.scale.z + T.shoulder.z});
    // e: 0 with the hand level or below, 1 straight up (the torso's up)
    const float e = F.tracked[k] ? clampf(dot(normalize(F.W[k] - rest), torso.q.rotate({0, 1, 0})) * 1.4f, 0.f, 1.f) : 0.f;
    // (the collarbone's root: near the neck; the new bodies bring their own, plan item 22)
    const Vec3 piv{side * 0.05f, K.shoulder[k].y, K.shoulder[k].z};
    const float ang = side * std::asin(clampf(T.shrug * e / (std::fabs(K.shoulder[k].x) - 0.05f), 0.f, 0.8f));
    const Quat cq = Quat::axisAngle({0, 0, 1}, ang);
    const Vec3 Kr = piv + cq.rotate(K.shoulder[k] - piv);
    o.S0 = torso.transform({Kr.x * F.scale.x + side * T.shoulder.x, Kr.y + T.shoulder.y, Kr.z * F.scale.z + T.shoulder.z});
    // a hand beyond reachStart of the arm's length draws the shoulder after it (a real shoulder blade slides), up to
    // T.reach: now a swing about the collarbone's root. As far as brings the hand in: a swing about the root doesn't
    // carry the shoulder straight at the hand, so it swings on by what is still left, within T.reach (started early, at
    // 97% of the arm, it covered that, but held every full reach's elbow bent: a player's video, 2026-11-17)
    const Vec3 root = torso.transform({piv.x * F.scale.x, piv.y, piv.z * F.scale.z});
    o.wanted = {0, 0, 0};
    if (F.tracked[k]) {
        const Vec3 SW = F.W[k] - o.S0;
        const float over = length(SW) - total * T.reachStart;
        if (over > 0) {   // (half a millimetre inside: the forearm then ends on the gauntlet exactly)
            const Vec3 dir = normalize(SW);
            const float inside = total * T.reachStart - 5e-4f;
            float amt = std::min(over + 5e-4f, T.reach);
            for (int it = 0; it < 4 && amt < T.reach; ++it) {
                const Vec3 Sx = root + protraction(root, o.S0, o.S0 + dir * amt).rotate(o.S0 - root);
                const float left = length(F.W[k] - Sx) - inside;
                if (left <= 0.f) break;
                amt = std::min(T.reach, amt + left);
            }
            o.wanted = dir * amt;
        }
    }
    const Quat pr = protraction(root, o.S0, o.S0 + (slide ? *slide : o.wanted));
    o.S = root + pr.rotate(o.S0 - root);
    o.clav = Mat4::fromPose({pr, root - pr.rotate(root)}) * torsoSkin * Mat4::fromPose({cq, piv - cq.rotate(piv)});
    return o;
}

// how far arm k falls short of its hand with the torso at a (0: it reaches)
float shortfall(const RigFrame& F, int k, const Vec3& a, float armScale, const Vec3* slide) {
    if (!F.tracked[k] || F.resting[k]) return 0.f;   // (AT REST: the arm hangs from wherever the torso goes)
    const Pose torso = torsoAt(F, a);
    const float total = F.natural[k] * armScale;
    const Shoulder s = shoulderOf(F, k, torso, Mat4::fromPose(torso, F.scale), total, slide);
    return std::max(0.f, length(F.W[k] - s.S) - total + 2e-4f);
}

// the torso the moment asks for: at rest, unless a hand is out of reach; then turned and leant the least that brings
// the hands in (both hands take part; an arm that reaches at rest is kept reaching), by a deterministic descent
Vec3 targetPosture(const RigFrame& F, float armScale) {
    Vec3 a = constrain(F, {F.restOffset, 0, 0});
    const float base[2] = {shortfall(F, 0, a, armScale, nullptr), shortfall(F, 1, a, armScale, nullptr)};
    if (base[0] <= kTouch && base[1] <= kTouch) return a;
    const Vec3 rest = a;
    auto cost = [&](const Vec3& p) {
        float c = 0.f;
        for (int k = 0; k < 2; ++k) {
            const float r = shortfall(F, k, p, armScale, nullptr);
            if (base[k] <= kTouch && r > kTouch) return 1000.f + r * r;   // (don't pull a reaching arm away)
            c += r * r;
        }
        return c + 0.00001f * length2(p - rest);
    };
    float best = cost(a);
    for (int it = 0; it < 100; ++it) {
        Vec3 g{};
        const float eps = 0.0002f;
        for (int ax = 0; ax < 3; ++ax) {
            Vec3 plus = a, minus = a;
            (ax == 0 ? plus.x : ax == 1 ? plus.y : plus.z) += eps;
            (ax == 0 ? minus.x : ax == 1 ? minus.y : minus.z) -= eps;
            (ax == 0 ? g.x : ax == 1 ? g.y : g.z) = (cost(constrain(F, plus)) - cost(constrain(F, minus))) / (2.f * eps);
        }
        const float g2 = length2(g);
        if (g2 < 1e-14f) break;
        Vec3 step = g * -std::min(best / g2, 0.05f / std::sqrt(g2));
        bool better = false;
        for (int b = 0; b < 14; ++b) {
            const Vec3 trial = constrain(F, a + step);
            const float v = cost(trial);
            if (v < best - 1e-12f) { a = trial; best = v; better = true; break; }
            step = step * 0.5f;
        }
        if (!better) break;
    }
    return a;
}

// the rig for torso a, the shoulders' swings (null: as the hands ask) and the arms' length
Rig solveWith(const RigFrame& F, const PlayerInput& in, const AvatarDesc& d, const Vec3& a, const Vec3* slides, float armScale,
              const RigState* swing = nullptr) {
    Rig r;
    const RigTuning& T = *F.T;
    const BodyBind& K = *F.K;
    const Build& B = F.B;
    const Quat q = torsoRot(F, a);
    r.torso = {q, F.neckTop - q.rotate(K.neckTop)};
    const Vec3 fwd = q.rotate({0, 0, -1});
    const float neckLen = length(K.neckTop);
    r.neck = {F.neckTop, r.torso.p, fwd, neckLen};
    const Bone bindNeck = {K.neckTop, {0, 0, 0}, {0, 0, -1}, neckLen};
    r.skin[BONE_TORSO] = Mat4::fromPose(r.torso, F.scale);
    r.skin[BONE_HEAD] = Mat4::fromPose(in.head) * Mat4::fromPose({Quat{}, Vec3{0, 0, 0} - K.eye});
    r.skin[BONE_NECK] = boneMatrix(r.neck, false, 1.f) * affineInverse(boneMatrix(bindNeck, false, 1.f));
    r.armScale = armScale;
    {   // the hips: the torso upright (its heading, no lean), hinged to it at the waist
        const TorsoShape& TS = kTorsoShape[bodyType(d)];
        const float wi = clampf((kWaistY - kTorsoY0) / kTorsoDY, 0.f, float(kTorsoSlices - 1));
        const int i0 = int(wi), i1 = std::min(kTorsoSlices - 1, i0 + 1);
        const Vec3 waist{0, kWaistY, TS.cz[i0] + (TS.cz[i1] - TS.cz[i0]) * (wi - float(i0))};
        const Vec3 waistScaled{0, waist.y, waist.z * F.scale.z};
        const Quat up = Quat::axisAngle({0, 1, 0}, F.headHeading + a.x);
        r.pelvis = Mat4::fromPose({up, r.torso.transform(waistScaled) - up.rotate(waistScaled)}, F.scale);
        r.bent = std::fabs(a.y) + std::fabs(a.z) > 1e-4f;
    }
    for (int k = 0; k < 2; ++k) {
        const float side = k == 1 ? 1.f : -1.f;
        // natural (bind) lengths for the meshes; the IK uses the tuned and sized ones (the meshes stretch to match)
        const float L1 = length(K.elbow[k] - K.shoulder[k]), L2 = length(K.wrist[k] - K.elbow[k]);
        // (ARM SIZING's change mostly above the elbow, the reach the same: these avatars' forearms are already as long as
        // their upper arms, a real one about 4/5; lengthened evenly a long arm's forearm read as Popeye's, the owner's
        // video of the masculine body in the short-sleeved team kit, 2026-11-17)
        const float L1u = L1 * T.upperLen, L2f = L2 * T.foreLen, g = armScale - 1.f;
        const float L1t = L1u * (1.f + g * kUpperShare), L2t = L2f * (1.f + g * (1.f - (kUpperShare - 1.f) * L1u / L2f));
        const Bone bu = {K.shoulder[k], K.elbow[k], (K.wrist[k] - K.elbow[k]) + Vec3{0, 0, -0.3f}, L1};
        const Bone bf = {K.elbow[k], K.wrist[k], K.thumb[k] - K.wrist[k], L2};
        const HandInput& hi = in.hand[k];
        r.skin[BONE_CLAV_L + k] = r.skin[BONE_TORSO];   // (the collarbone as bound, unless an arm moves it, below)
        if (!hi.tracked) {   // arms at rest: the bind pose, turned with the torso
            const Vec3 S = r.torso.transform({K.shoulder[k].x * F.scale.x + side * T.shoulder.x, K.shoulder[k].y + T.shoulder.y,
                                              K.shoulder[k].z * F.scale.z + T.shoulder.z});
            r.upper[k] = {S, r.torso.transform(K.elbow[k]), q.rotate(bu.front), L1};
            r.fore[k] = {r.upper[k].b, r.torso.transform(K.wrist[k]), q.rotate(bf.front), L2};
        } else {
            r.arm[k] = true;
            const Shoulder sh = shoulderOf(F, k, r.torso, r.skin[BONE_TORSO], L1t + L2t, slides ? &slides[k] : nullptr);
            r.skin[BONE_CLAV_L + k] = sh.clav;
            const Vec3 S = sh.S, W = F.W[k];
            const Vec3 back = hi.grip.q.rotate(normalize(kStraightWrist));
            // elbow: where a straight wrist would put it, nudged down / out / back so the IK stays stable; a hand raised
            // above the shoulder turns it out to the side instead of hanging down (owner's report 2026-10-27: arms
            // raised to the ceiling folded the shoulders in)
            const float e = clampf(dot(normalize(W - sh.S0), q.rotate({0, 1, 0})) * 1.4f, 0.f, 1.f);
            const Vec3 hang = q.rotate({side * T.elbowPole.x, T.elbowPole.y, T.elbowPole.z});
            const Vec3 out = q.rotate({side * 1.0f, 0.15f, 0.35f});
            Vec3 pole = W + back * (L2t * (1.f - 0.6f * e)) + normalize(lerp(hang, out, e)) * (T.elbowPull + 0.25f * e);
            // THE ARMS HANG (the owner, 2026-11-27, a jump rope in the builder's mirror: "the elbows clip into the body
            // and the rotation just looks awful"): a hand low by the hips is held by an arm hanging from the shoulder,
            // the elbow at the side and the wrist taking the controller's angle. The straight wrist alone put that
            // elbow inside the hips, ELBOWS OUT OF THE BODY then swung it out wide (hands on hips), and every turn of
            // the wrist swung the whole forearm round. From hangFrom below the shoulder to hangAt, the elbow's aim
            // moves (by elbowHang at most) to straight down from the shoulder, a little back
            if (T.elbowHang > 0.f) {
                const float below = dot(sh.S0 - W, q.rotate({0, 1, 0}));
                const float hw = T.elbowHang * smooth01((below - T.hangFrom) / std::max(1e-3f, T.hangAt - T.hangFrom));
                if (hw > 0.f) pole = lerp(pole, S + q.rotate(normalize(Vec3{0, -1.f, 0.25f})) * L1t, hw);
            }
            // ELBOWS OUT, BEHIND (the owner and astrobleem jumping rope in the builder, 2026-11-27, replayed from the
            // MOTION LOG): a hand swung back behind the hip had its straight-wrist elbow in behind the back, toward the
            // spine and up to 11 cm inside the body; ELBOWS OUT OF THE BODY swung it out of there one way or the other,
            // and the way it chose flipped as the hand moved: the elbow snapped 30 cm in a frame, once every turn of
            // the rope. A hand below the shoulder and behind it aims its elbow out to the side (down and a little back),
            // as a real arm reaching back does: from behindFrom behind the shoulder, fully from behindAt
            if (T.elbowBehind > 0.f) {
                const Vec3 fwdT = q.rotate({0, 0, -1}), upT = q.rotate({0, 1, 0});
                const float behind = -dot(W - sh.S0, fwdT), below = dot(sh.S0 - W, upT);
                const float wb = T.elbowBehind * smooth01((behind - T.behindFrom) / std::max(1e-3f, T.behindAt - T.behindFrom)) *
                                 smooth01(below / 0.15f);
                if (wb > 0.f) pole = lerp(pole, S + q.rotate(normalize(Vec3{side * T.behindPole.x, T.behindPole.y, T.behindPole.z})) * L1t, wb);
            }
            // never stretched: the forearm ends on the arm's reach; what is left is a gap to the gauntlet (ARM SIZING)
            const Vec3 SW = W - S;
            const float dist = length(SW);
            const Vec3 dir = dist > 1e-5f ? SW / dist : q.rotate({side, 0, 0});
            // FULL REACH, STRAIGHT (a player's video and the owner's, 2026-11-17: arms fully extended in life, the
            // avatar's elbows bent): a hand within kStraightAt of the arm's reach is a full reach, the arm drawn straight,
            // its bones that much shorter (from kStraightFrom, more and more so). An arm sized even 1% long was bent
            // 11 degrees there, and 3% short of its reach a real arm is bent 28: tracking can't tell those apart
            float Lu = L1t, Lf = L2t;
            {
                const float ext = dist / (L1t + L2t);
                if (ext > kStraightFrom && ext < 1.f) {
                    const float f1 = std::min(1.f, (dist + 2.5e-4f) / (L1t + L2t));
                    const float f = 1.f + (f1 - 1.f) * smooth01((ext - kStraightFrom) / (kStraightAt - kStraightFrom));
                    Lu *= f;
                    Lf *= f;
                }
            }
            Vec3 Wd = S + dir * clampf(dist, std::fabs(Lu - Lf) + 1e-3f, Lu + Lf - 2e-4f);
            r.reachGap[k] = length(W - Wd);
            r.wrist[k] = W;   // (THE WRIST BENDS: the cuff turns about it)
            Vec3 E = elbowIK(S, Wd, Lu, Lf, pole);
            // ELBOWS OUT OF THE BODY (owner, 2026-11-16): swung out round the shoulder-to-wrist line, only as far as
            // keeps the upper arm and forearm out of the torso (hands together at the chest put them inside it)
            const TorsoShape& TS = kTorsoShape[bodyType(d)];
            const float thick = B.arm * T.armThick * T.armClearShare;
            E = elbowClear(TS, r.torso, F.scale, side, S, Wd, E, TS.upperArm * thick, TS.foreArm * thick, T.elbowAllow);
            // THE WRIST JOINT (the owner's MOTION LOG, 2026-12-15, take 1 at 72-80 s: forearms crossed at the chest, the
            // right controller pointing up toward its own shoulder): the forearm ended at a point fixed 13 cm back in the
            // gauntlet along the straight wrist's line, so a hand the elbow can't get behind had its forearm run past the
            // hand to that point and in from the far side, the wrist bent 156 degrees, the cuff (turned at most 90) an
            // empty cup off the arm. A real forearm turns about the wrist's joint: from the elbow to the joint is a
            // fixed length (the forearm and the joint's offset, p, in the straight wrist's frame), so the IK reaches for
            // the joint and the forearm's end goes round it with the bend (o, turned as p is). Taken over from pivotFrom
            // degrees of the straight wrist's bend: the joint moves from the forearm's end to the cuff's joint (no jump)
            r.pivot[k] = W;
            r.foreLine[k] = back;
            r.pivotWeight[k] = 0.f;
            Vec3 aim = Wd;   // (what the IK reached for: the shoulder-to-wrist line the elbow swings round)
            float L2j = Lf;
            Vec3 jo{0, 0, 0}, jline = back;   // (the joint's offset to the forearm's end, the elbow's way at a straight wrist)
            if (T.wristPivot && F.joint[k] && length(E - Wd) > 1e-5f) {
                const float b0 = rad2deg(std::acos(clampf(dot(normalize(E - Wd), back), -1.f, 1.f)));
                // (an arm reaching out keeps its elbow straight, as FULL REACH draws it, and its reach: none from
                // pivotReach of the arm's length, to the forearm's end or to the joint, whichever is further)
                const Vec3 pf = W - F.J[k] + back * Lf;
                const float extJ = length(F.J[k] - S) / (Lu + length(pf)), extW = dist / (Lu + Lf);
                const float front = dot(W - S, fwd);
                float wj = smooth01((b0 - T.pivotFrom) / std::max(1e-3f, T.pivotAt - T.pivotFrom)) *
                           (1.f - smooth01((std::max(extJ, extW) - T.pivotReach[0]) / std::max(1e-3f, T.pivotReach[1] - T.pivotReach[0]))) *
                           smooth01((front - T.pivotFront[0]) / std::max(1e-3f, T.pivotFront[1] - T.pivotFront[0]));
                if (swing) {   // (eased: from where it was at the last tick of the rig's clock; every draw of a tick agrees)
                    if (swing->time != swing->pivotNowAt[k]) {
                        swing->pivotBase[k] = swing->pivotNowAt[k] < 0.0 ? wj : swing->pivotNow[k];
                        swing->pivotBaseAt[k] = swing->pivotNowAt[k] < 0.0 ? swing->time : swing->pivotNowAt[k];
                        swing->pivotNowAt[k] = swing->time;
                    }
                    const float most = T.pivotRate * clampf(float(swing->time - swing->pivotBaseAt[k]), 0.f, 0.1f);
                    wj = swing->pivotBase[k] + clampf(wj - swing->pivotBase[k], -most, most);
                    swing->pivotNow[k] = wj;
                }
                if (wj > 0.f) {
                    const Vec3 Jw = lerp(W, F.J[k], wj);
                    jo = W - Jw;
                    const Vec3 p = jo + back * Lf;
                    L2j = length(p);
                    jline = p / L2j;
                    const Vec3 SJ = Jw - S;
                    const float dj = length(SJ);
                    const Vec3 dirJ = dj > 1e-5f ? SJ / dj : dir;
                    aim = S + dirJ * clampf(dj, std::fabs(Lu - L2j) + 1e-3f, Lu + L2j - 2e-4f);
                    E = elbowIK(S, aim, Lu, L2j, pole);
                    E = elbowClear(TS, r.torso, F.scale, side, S, aim, E, TS.upperArm * thick, TS.foreArm * thick, T.elbowAllow);
                    r.reachGap[k] = length(Jw - aim);
                    r.pivot[k] = Jw;
                    r.foreLine[k] = jline;
                    r.pivotWeight[k] = wj;
                }
            }
            // (THE WRIST JOINT: where the forearm ends for an elbow at e)
            auto endFor = [&](const Vec3& e) {
                if (r.pivotWeight[k] <= 0.f) return aim;
                const Vec3 to = e - aim;
                return aim + fromTo(jline, length(to) > 1e-5f ? to / length(to) : jline).rotate(jo);
            };
            // OFF ITS OWN SHIELD (0.3.33)
            if (T.shieldClear && F.pane && F.pane[k].soon)
                E = elbowOffPane(hi.grip * F.pane[k].at, F.pane[k].hx, F.pane[k].hz, TS, r.torso, F.scale, S, aim, E,
                                 TS.upperArm * thick, TS.foreArm * thick, T.elbowAllow, back, endFor);
            // ELBOW SWING (the jump rope's MOTION LOG, 2026-11-27): where the elbow wants to be round the shoulder-to-
            // wrist line, for stepRig (r.elbowWant, torso space); and where it is, from the state: it swings round that
            // line no faster than RigTuning elbowSwing. Every rule above that picks the elbow's side (the straight wrist,
            // the hang, out behind, out of the body) can flip at some hand: a real elbow swings there, it doesn't jump
            {
                const Vec3 sw = aim - S;
                const float sl = length(sw);
                if (sl > 1e-4f) {
                    const Vec3 n = sw / sl, C = S + n * dot(E - S, n), u = E - C;
                    const float rho = length(u);
                    if (rho > 0.01f) {
                        const Quat iq = r.torso.q.conj();
                        r.elbowWant[k] = iq.rotate(u / rho);
                        r.elbowAxis[k] = iq.rotate(n);
                        r.elbowWantOk[k] = true;
                        r.elbowOf[k] = {S, aim, C, rho};
                        if (swing && swing->elbowKnown[k]) {
                            Vec3 dw = r.torso.q.rotate(swing->elbowDir[k]);
                            dw = dw - n * dot(dw, n);
                            if (length(dw) > 0.2f) {
                                dw = normalize(dw);
                                // (on its way round, kept out of the body: stepRig's elbowPush, itself never a jump)
                                const float by = T.swingClear ? swing->elbowPush[k] : 0.f;
                                E = C + (dw * std::cos(by) + cross(n, dw) * std::sin(by)) * rho;
                            }
                        }
                    }
                }
            }
            // THE WRIST JOINT: the forearm's end, round the joint with the bend (the elbow where it is now)
            {
                const Vec3 to = E - aim;
                const Vec3 f = length(to) > 1e-5f ? to / length(to) : jline;
                if (r.pivotWeight[k] > 0.f) {
                    const Quat R = fromTo(jline, f);
                    Wd = aim + R.rotate(jo);
                    r.wrist[k] = r.pivot[k] + R.rotate(jo);
                }
                r.foreTo[k] = f;
                r.wristBend[k] = rad2deg(std::acos(clampf(dot(f, r.foreLine[k]), -1.f, 1.f)));
            }
            // THE ARM COVERS THE GAP (0.3.33): what noteArms leaves showing at a hand that holds the ball, both bones longer
            r.foreShort[k] = Wd;
            r.gapCovered[k] = 0.f;
            if (T.gapCover && swing) {
                const Vec3 gap = r.wrist[k] - Wd;
                const float gl = length(gap), show = slackNow(*swing, k, std::min(gl, kHandShiftMost), hi.holding);
                if (gl > 1e-5f && show > 0.f) {
                    const Vec3 by = gap * (show / gl);
                    E = E + by * (Lu / (Lu + Lf));
                    Wd = Wd + by;
                    r.gapCovered[k] = show;
                }
            }
            // INSIDE OUT (the owner, 2026-11-27, arm circles in the builder's mirror: "at a specific point in the rotation
            // the elbows flip inside out"; the owner's MOTION LOG take, at the bottom of each circle):
            // - the inner elbow faces the forearm, and with the arm straight the way it last bent (the swing's state).
            //   Its front was the forearm plus a nudge forward, which a forearm pointing back cancelled: the upper arm
            //   turned over, up to 164 degrees in a frame, its crease to the outside
            // - the forearm's front is the controller's top as a straightened wrist would carry it (the least turn from
            //   the wrist's straight line to the forearm), not as it is: with the wrist bent near 90 degrees (low, a
            //   handle held level) the top lay along the forearm, and its twist flipped 100-160 degrees in a frame
            //   (its way from the swing's state, which keeps it through a straight arm: a nearly straight arm's own
            //   elbow, a few millimetres off the line, turned it any way in a frame, 100 degrees and more)
            Vec3 inner = fwd;
            {
                const Vec3 sw = aim - S;
                const float sl = length(sw);
                if (sl > 1e-4f) {
                    const Vec3 n = sw / sl, u = E - (S + n * dot(E - S, n));
                    Vec3 dw{0, 0, 0};
                    if (swing && swing->elbowKnown[k]) {
                        dw = r.torso.q.rotate(swing->elbowDir[k]);
                        dw = dw - n * dot(dw, n);
                    }
                    if (length(dw) > 0.2f) inner = normalize(dw) * -1.f;
                    else if (length(u) > 0.005f) inner = u * (-1.f / length(u));
                }
            }
            const Vec3 ua = normalize(S - E), fa = Wd - E;
            const Vec3 perp = fa - ua * dot(fa, ua);
            const float straight = 1.f - smooth01(length(perp) / (0.3f * L2t));
            if (T.insideOut) {
                // (tried, on the owner's four recordings: the forward nudge kept where the forearm points forward, by
                // the cosine or fully to 72 degrees: the upper arm turned over 85 and 200 times in the third, to 34 without
                // it. With it gone the upper arm turns as its elbow swings round, as a real one does, and a hand turned
                // far round has its forearm's twist fade sooner: FOREARM TWIST's test)
                r.upper[k] = {S, E, perp + inner * (0.3f * L2t * straight) + fwd * 1e-3f, L1};   // the inner elbow faces the forearm
                r.fore[k] = {E, Wd, T.foreStraight ? fromTo(back, normalize(E - Wd)).rotate(hi.grip.q.rotate({0, 1, 0})) : hi.grip.q.rotate({0, 1, 0}), L2};
            } else {
                r.upper[k] = {S, E, (Wd - E) + fwd * 0.3f, L1};
                r.fore[k] = {E, Wd, hi.grip.q.rotate({0, 1, 0}), L2};   // thumb side (controller top) is the front
            }
        }
        const bool mir = k == 0;
        r.skin[BONE_UPPER_L + k] = boneMatrix(r.upper[k], mir, B.arm * T.armThick) * affineInverse(boneMatrix(bu, mir, 1.f));
        r.skin[BONE_FORE_L + k] = boneMatrix(r.fore[k], mir, B.arm * T.armThick) * affineInverse(boneMatrix(bf, mir, 1.f));
        // FOREARM TWIST: the forearm as the upper arm carries it (its bind direction and front, turned the least way onto
        // where the forearm points) is the untwisted one; the roll is how far the hand's turns it from that, about the
        // forearm. More than 135 degrees from the hand held thumbs up it fades out (a wrist can't turn that far; at 180 the
        // turn's side is a guess: no snap from one side to the other)
        const Mat4& Mu = r.skin[BONE_UPPER_L + k];
        const Mat4& Mf = r.skin[BONE_FORE_L + k];
        const Vec3 dv = K.wrist[k] - K.elbow[k];
        const Vec3 bfront = bf.front - dv * (dot(bf.front, dv) / std::max(1e-8f, dot(dv, dv)));
        const Vec3 Ew = xfPoint(Mf, K.elbow[k]), dw = xfDir(Mf, dv);
        const float Lw = std::max(1e-4f, length(dw));
        const Vec3 ax = dw / Lw;
        const Vec3 a1 = xfDir(Mu, dv);
        Vec3 f0 = fromTo(normalize(a1), ax).rotate(xfDir(Mu, bfront)), fa = xfDir(Mf, bfront);
        f0 = f0 - ax * dot(f0, ax);
        fa = fa - ax * dot(fa, ax);
        float roll = 0.f;
        if (length2(f0) > 1e-10f && length2(fa) > 1e-10f) roll = std::atan2(dot(cross(f0, fa), ax), dot(f0, fa));
        // (about the hand held thumbs up, where the forearm is turned some 60 degrees out from the bind's: the turns a
        // wrist makes, about 90 degrees either way, stay clear of the fade)
        const float neutral = side * 1.0471976f, rel = wrapAngle(roll - neutral);
        roll = neutral + rel;
        r.roll[k] = roll;
        // (THE WRIST JOINT: none once the joint has taken over. The hand's turn is the joint's and the cuff's then: her
        // 98.05 s, the forearm turned 30-90 degrees off the controller's line, its skin twisted at the elbow by the
        // controller's top opened the forearm's end there to the camera, a cut rim between the bracer and the upper arm)
        const float fade = (1.f - smooth01((std::fabs(rel) - 2.356194f) / (kPi - 2.356194f))) * (1.f - r.pivotWeight[k]);
        float* t = r.twist;
        const float v[4][4] = {{K.elbow[k].x, K.elbow[k].y, K.elbow[k].z, 1.f / (0.96f * std::max(1e-8f, dot(dv, dv)))},
                               {dv.x, dv.y, dv.z, roll * fade},
                               {Ew.x, Ew.y, Ew.z, 1.f / (0.96f * Lw)},
                               {ax.x, ax.y, ax.z, 0.f}};
        for (int j = 0; j < 4; ++j) std::memcpy(t + (2 * j + k) * 4, v[j], sizeof v[j]);
        if (std::fabs(roll * fade) > 1e-4f) r.twisted = true;
        // UPPER ARM TWIST (0.3.27; the owner, 2026-11-28, the feminine body in the QIPAO turning THE ROPE in the asset
        // viewer: "you can see hers pinch"): the upper arm as the collarbone carries it (its bind way and front, turned the
        // least way onto where the upper arm points) is the untwisted one; the roll is how far the elbow's way turns it
        // from that, about the upper arm. The shader turns the upper arm's skin back by it at the shoulder, less and less
        // toward the elbow (none from 96% of the way), so a shoulder shared with the collarbone isn't averaged across most
        // of a half turn (THE ROPE: up to 176 degrees once a turn, the top of the shoulder notched). With the rig's state
        // the roll goes on from the last frame's past half a turn (no flip from one side to the other); without it (a
        // picture's single pose) it fades out from 135 degrees as the forearm's does
        {
            const Mat4& Mc = r.skin[BONE_CLAV_L + k];
            const Vec3 du = K.elbow[k] - K.shoulder[k];
            const Vec3 ufront = bu.front - du * (dot(bu.front, du) / std::max(1e-8f, dot(du, du)));
            const Vec3 Sw = xfPoint(Mu, K.shoulder[k]), dwu = xfDir(Mu, du);
            const float Lu = std::max(1e-4f, length(dwu));
            const Vec3 axu = dwu / Lu;
            Vec3 g0 = fromTo(normalize(xfDir(Mc, du)), axu).rotate(xfDir(Mc, ufront)), ga = xfDir(Mu, ufront);
            g0 = g0 - axu * dot(g0, axu);
            ga = ga - axu * dot(ga, axu);
            float ur = 0.f;
            if (length2(g0) > 1e-10f && length2(ga) > 1e-10f) ur = std::atan2(dot(cross(g0, ga), axu), dot(g0, ga));
            float uFade = 1.f;
            if (swing && T.upperTwist && hi.tracked) {
                if (swing->upperKnown[k]) ur = swing->upperRoll[k] + wrapAngle(ur - swing->upperRoll[k]);
                if (std::fabs(ur) > 1.5f * kPi) ur = wrapAngle(ur);   // (wound past three half turns: back within one)
                swing->upperRoll[k] = ur;
                swing->upperKnown[k] = true;
            } else {
                if (swing) swing->upperKnown[k] = false;
                uFade = 1.f - smooth01((std::fabs(ur) - 2.356194f) / (kPi - 2.356194f));
            }
            if (!T.upperTwist) uFade = 0.f;
            r.upperRoll[k] = ur;
            const float u[4][4] = {{K.shoulder[k].x, K.shoulder[k].y, K.shoulder[k].z, 1.f / (0.96f * std::max(1e-8f, dot(du, du)))},
                                   {du.x, du.y, du.z, ur * uFade},
                                   {Sw.x, Sw.y, Sw.z, 1.f / (0.96f * Lu)},
                                   {axu.x, axu.y, axu.z, 0.f}};
            for (int j = 0; j < 4; ++j) std::memcpy(t + 32 + (2 * j + k) * 4, u[j], sizeof u[j]);
            if (std::fabs(ur * uFade) > 1e-4f) r.twisted = true;
        }
    }
    return r;
}
}  // namespace

#if defined(PA_ASTER_QUEST_PORT)
Rig mirrorArmVisuals(const AvatarDesc& d, const Rig& canonical, MirrorArmVisualState& visual, double frame) {
    if (!(frame >= 0.0)) return canonical;
    if (visual.cachedFrame == frame) return visual.cached;
    Rig r = canonical;
    const BodyBind& K = bodyBind(bodyType(d));
    const RigTuning& T = rigTuning();
    const Build B = buildOf(d.build);
    const float thick = B.arm * T.armThick;
    const Vec3 fwd = canonical.torso.q.rotate({0, 0, -1});
    auto plane = [](Vec3 p, const Vec3& n) { return p - n * dot(p, n); };
    auto turn = [&](const Vec3& a, const Vec3& b, const Vec3& n) {
        return std::atan2(dot(cross(a, b), n), dot(a, b));
    };
    auto bound = [](float rel, float limit, float tail) {
        const float ar = std::fabs(rel);
        return ar <= limit ? rel : std::copysign(limit - tail * std::expm1(-(ar - limit) / tail), rel);
    };
    auto put = [&](int k, int start, const Vec3& o, const Vec3& delta, const Mat4& m, float phase) {
        const Vec3 point = xfPoint(m, o), axis = xfDir(m, delta);
        const float l = std::max(1e-4f, length(axis));
        const Vec3 n = axis / l;
        const float v[4][4] = {{o.x,o.y,o.z,1.f/(0.96f*std::max(1e-8f,length2(delta)))},
                               {delta.x,delta.y,delta.z,phase}, {point.x,point.y,point.z,1.f/(0.96f*l)},
                               {n.x,n.y,n.z,0.f}};
        for (int j=0;j<4;++j) std::memcpy(r.twist + start + (2*j+k)*4, v[j], sizeof v[j]);
        r.twisted = r.twisted || std::fabs(phase) > 1e-4f;
    };
    for (int k=0;k<2;++k) {
        if (!canonical.arm[k]) continue;
        auto& st = visual.arm[k];
        const bool tick = st.frame != frame;
        const float dt = st.frame >= 0.0 ? clampf(float(frame-st.frame),0.f,0.1f) : 0.f;
        const Vec3 S=canonical.upper[k].a, C0=canonical.upper[k].b, W=canonical.fore[k].b;
        const Vec3 span=W-S;
        if (length2(span)<1e-7f) continue;
        const Vec3 n=normalize(span), center=S+n*dot(C0-S,n), radial=C0-center;
        const float radius=length(radial);
        const Vec3 chestBack=canonical.torso.q.rotate({0,0,1});
        const Vec3 chestSide=canonical.torso.q.rotate({k ? 1.f : -1.f,0,0});
        Vec3 target=radius>1e-5f ? radial/radius : plane(chestSide+chestBack*0.5f,n);
        if (length2(target)<1e-7f) target=plane(canonical.torso.q.rotate({0,-1,0}),n);
        target=normalize(target);
        Vec3 orbit=target;
        if (st.directionKnown) {
            orbit=plane(fromTo(st.aim,n).rotate(st.orbit),n);
            orbit=length2(orbit)>1e-7f ? normalize(orbit) : target;
            if (tick) {
                const float confidence=smooth01((radius-.005f)/.018f);
                const float maxTurn=8.f*dt*confidence;
                orbit=Quat::axisAngle(n,clampf(turn(orbit,target,n),-maxTurn,maxTurn)).rotate(orbit);
            }
        }
        const float share=T.insideOut ? (1.f-smooth01((radius-.012f)/.023f))*(1.f-canonical.pivotWeight[k]) : 0.f;
        Vec3 E=C0;
        if (share>0.f && radius>1e-5f) {
            const float dAngle=turn(target,orbit,n)*share;
            const Vec3 maybe=center+Quat::axisAngle(n,dAngle).rotate(radial);
            const TorsoShape& ts=kTorsoShape[bodyType(d)];
            const Vec3 scale{B.width,1.f,B.depth};
            const float uRad=ts.upperArm*thick*T.armClearShare, fRad=ts.foreArm*thick*T.armClearShare;
            const auto inside=[&](Vec3 e){return armInTorso(ts,canonical.torso,scale,S,e,W,uRad,fRad);};
            if (inside(maybe)<=std::max(T.elbowAllow,inside(C0))+.002f) E=maybe;
        }
        const bool mirror=k==0;
        const float L1=length(K.elbow[k]-K.shoulder[k]), L2=length(K.wrist[k]-K.elbow[k]);
        const Bone bu={K.shoulder[k],K.elbow[k],(K.wrist[k]-K.elbow[k])+Vec3{0,0,-.3f},L1};
        const Bone bf={K.elbow[k],K.wrist[k],K.thumb[k]-K.wrist[k],L2};
        const Vec3 ua=normalize(S-E), fa=normalize(E-W);
        const Vec3 un=normalize(S-C0), fn=normalize(C0-W);
        Vec3 upper=fromTo(un,ua).rotate(canonical.upper[k].front);
        if (share>0.f) {
            const Vec3 perp=plane(W-E,ua);
            const float L1u=L1*T.upperLen, L2f=L2*T.foreLen, g=canonical.armScale-1.f;
            const float L2t=L2f*(1.f+g*(1.f-(kUpperShare-1.f)*L1u/L2f));
            const Vec3 goal=perp+plane(orbit*-1.f,ua)*(0.3f*L2t*(1.f-smooth01(length(perp)/(0.3f*L2t))))+fwd*1e-3f;
            const Vec3 base=plane(upper,ua), wanted=plane(goal,ua);
            if (length2(base)>1e-8f && length2(wanted)>1e-8f) {
                const Vec3 b=normalize(base), w=normalize(wanted);
                upper=Quat::axisAngle(ua,share*turn(b,w,ua)).rotate(b);
            }
        }
        const Vec3 tf=plane(upper,ua);
        if (length2(tf)>1e-8f && st.directionKnown && share>0.f) {
            const Vec3 prev=plane(fromTo(st.upperAxis,ua).rotate(st.upperFront),ua);
            if (length2(prev)>1e-8f) {
                const Vec3 from=normalize(prev), to=normalize(tf);
                const float angle=turn(from,to,ua);
                const float maxTurn=10.f*dt;
                const float visualTurn=clampf(angle,-maxTurn,maxTurn);
                upper=Quat::axisAngle(ua,visualTurn+(angle-visualTurn)*(1.f-share)).rotate(from);
            }
        }
        if (tick || !st.directionKnown) {
            st.orbit=orbit; st.aim=n;
            const Vec3 uf=plane(upper,ua);
            if (length2(uf)>1e-8f) {
                st.upperFront=normalize(uf); st.upperAxis=ua; st.directionKnown=true;
            }
            st.frame=frame;
        }
        r.upper[k]={S,E,upper,L1};
        r.fore[k]={E,W,fromTo(fn,fa).rotate(canonical.fore[k].front),L2};
        const Mat4 mu=boneMatrix(r.upper[k],mirror,thick)*affineInverse(boneMatrix(bu,mirror,1.f));
        const Mat4 mf=boneMatrix(r.fore[k],mirror,thick)*affineInverse(boneMatrix(bf,mirror,1.f));
        r.skin[BONE_UPPER_L+k]=mu; r.skin[BONE_FORE_L+k]=mf;
        const Vec3 du=K.elbow[k]-K.shoulder[k], dv=K.wrist[k]-K.elbow[k];
        auto getRoll=[&](const Mat4& a,const Mat4& b,const Vec3& d0,const Vec3& f0) {
            const Vec3 axis=normalize(xfDir(b,d0));
            const Vec3 q=plane(f0,normalize(d0));
            const Vec3 v=plane(fromTo(normalize(xfDir(a,d0)),axis).rotate(xfDir(a,q)),axis);
            const Vec3 u=plane(xfDir(b,q),axis);
            return length2(v)>1e-10f && length2(u)>1e-10f ? turn(v,u,axis) : 0.f;
        };
        const float lowerNeutral=k ? 1.0471976f : -1.0471976f;
        r.roll[k]=lowerNeutral+wrapAngle(getRoll(mu,mf,dv,bf.front)-lowerNeutral);
        const float rel=r.roll[k]-lowerNeutral;
        const float lowerFade=(1.f-smooth01((std::fabs(rel)-2.356194f)/(kPi-2.356194f)))*(1.f-canonical.pivotWeight[k]);
        put(k,0,K.elbow[k],dv,mf,r.roll[k]*lowerFade);
        const float ur=getRoll(canonical.skin[BONE_CLAV_L+k],mu,du,bu.front);
        if (!st.upperKnown) { st.upperPhase=ur; st.upperKnown=true; }
        else if (tick) {
            const float maxUpperStep = deg2rad(945.f)*dt;
            st.upperPhase += clampf(wrapAngle(ur-st.upperPhase),-maxUpperStep,maxUpperStep);
        }
        r.upperRoll[k]=T.upperTwist ? bound(st.upperPhase,4.712389f,1.5707963f) : 0.f;
        put(k,32,K.shoulder[k],du,mu,r.upperRoll[k]);
    }
    visual.cached=r; visual.cachedFrame=frame;
    return r;
}
#endif

Rig solveRig(const PlayerInput& in, const AvatarDesc& d, const RigState* st) {
    RigFrame F = frameOf(in, d);
    F.pane = st ? st->pane : nullptr;
    if (st && st->started) {
        const Vec3 a = constrain(F, {wrapAngle(st->torso.x - F.headHeading), st->torso.y, st->torso.z});
        return solveWith(F, in, d, a, st->slide, st->armScale, st);
    }
    const float scale = st ? st->armScale : 1.f;
    return solveWith(F, in, d, targetPosture(F, scale), nullptr, scale);
}

constexpr float kFistR = 0.035f;   // (HANDS OUT OF THE BODY: a fist's half width, m)
PlayerInput handsOutOfBody(const PlayerInput& in, RigState& st, double now) {
    if (!rigTuning().handsOut || !st.started || !in.headTracked) return in;
    PlayerInput out = in;
    const float dt = st.outAt < 0.0 ? 0.f : clampf(float(now - st.outAt), 0.f, 0.1f);
    const bool fresh = st.outAt < 0.0 || now < st.outAt || now - st.outAt > 0.5;
    if (fresh || dt > 0.f) {
        const RigFrame F = frameOf(in, in.avatar);
        const Pose torso = torsoAt(F, constrain(F, {wrapAngle(st.torso.x - F.headHeading), st.torso.y, st.torso.z}));
        const TorsoShape& TS = kTorsoShape[bodyType(in.avatar)];
        const Quat iq = torso.q.conj();
        for (int k = 0; k < 2; ++k) {
            const HandInput& h = in.hand[k];
            Vec3 want{0, 0, 0};
            if (h.tracked && !h.resting && !h.holding && !st.pane[k].up) {
                // (the fist's middle against the torso's own shape: straight out from its line at that height)
                const Vec3 q = iq.rotate(h.grip.transform({0, 0, -0.03f}) - torso.p);
                const Vec3 l{q.x / F.scale.x, q.y, q.z / F.scale.z};
                const float deep = torsoDepth(TS, l, kFistR, 0.f);
                if (deep > 0.f) {
                    const float fi = clampf((l.y - kTorsoY0) / kTorsoDY, 0.f, float(kTorsoSlices - 1));
                    const int i0 = int(fi), i1 = std::min(kTorsoSlices - 1, i0 + 1);
                    Vec3 o{l.x, 0.f, l.z - (TS.cz[i0] + (TS.cz[i1] - TS.cz[i0]) * (fi - float(i0)))};
                    const float ol = length(o);
                    // (near the middle line there is no way out to speak of: to the hand's own side and ahead)
                    const Vec3 own = normalize(Vec3{k == 1 ? 1.f : -1.f, 0.f, -1.f});
                    o = normalize((ol > 1e-4f ? o / ol : own) * std::min(1.f, ol / 0.06f) + own * std::max(0.f, 1.f - ol / 0.06f));
                    want = torso.q.rotate(o) * std::min(kOutMost, deep);
                }
            }
            if (fresh) { st.outShift[k] = want; continue; }
            const Vec3 to = want - st.outShift[k];
            const float l = length(to), most = kOutSpeed * dt;
            st.outShift[k] = l > most ? st.outShift[k] + to * (most / l) : want;
        }
        st.outAt = now;
    }
    for (int k = 0; k < 2; ++k)   // (a ball just taken, a shield just raised: the hand where the game has it, at once)
        if (out.hand[k].tracked && !out.hand[k].resting && !out.hand[k].holding && !st.pane[k].up)
            out.hand[k].grip.p = out.hand[k].grip.p + st.outShift[k];
    return out;
}

// AT REST: the frame a hand last seen is kept in: the head's place and heading (so a hand held a moment moves with
// the player, not left behind in the room)
static Pose seenFrame(const RigFrame& F, const PlayerInput& in) {
    return {Quat::axisAngle({0, 1, 0}, F.headHeading), in.head.p};
}

PlayerInput restingHands(const PlayerInput& in, const RigState* st, double now, int heldHand) {
    if (in.hand[0].tracked && in.hand[1].tracked) return in;
    // the wrist 95% of the arm's reach out from the shoulder at rest: the elbow a little bent, never out of reach (THE
    // REACH would draw the shoulder after it, or leave a gap between the sleeve and the glove)
    constexpr float kRestReach = 0.95f;
    // a hand lost a moment (out of view in a wind-up, a flicker): held where it was last seen, then eased to its side
    constexpr double kHold = 0.25, kEase = 0.45;
    PlayerInput out = in;
    const RigFrame F = frameOf(in, in.avatar);
    const RigTuning& T = *F.T;
    const BodyBind& K = *F.K;
    const float scale = st ? st->armScale : 1.f;
    const Vec3 a = st && st->started ? constrain(F, {wrapAngle(st->torso.x - F.headHeading), st->torso.y, st->torso.z})
                                     : targetPosture(F, scale);   // (the posture solveRig draws, as near as it knows)
    const Pose torso = torsoAt(F, a);
    const Quat up = Quat::axisAngle({0, 1, 0}, F.headHeading + a.x);   // (the torso's heading: the arm hangs plumb)
    const Pose here = seenFrame(F, in);
    for (int k = 0; k < 2; ++k) {
        HandInput& h = out.hand[k];
        if (h.tracked) continue;
        const bool seen = st && st->seenAt[k] >= 0.0 && now >= st->seenAt[k];
        // (its look as last seen: bare, or round its controller, if seen in the last 30 s; else the other hand's, a
        // player's hands being alike; else as last seen at all. An untracked hand arrives from the network never bare.
        // A rig's state outlives a match and a room: a place once held by a player on bare hands, and now by one with a
        // controller asleep, had its resting hand drawn bare beside a controller; the code review, 2026-12-12)
        constexpr double kLookFresh = 30.0;
        const bool bare = seen && now - st->seenAt[k] < kLookFresh ? st->seen[k].bare
                          : in.hand[1 - k].tracked                 ? in.hand[1 - k].bare
                          : seen                                   ? st->seen[k].bare
                                                                   : h.bare;
        if (k == heldHand) {   // (the ball in it: the hand where the game holds the ball, as it was last sent)
            h.bare = bare;
            h.tracked = h.resting = true;
            continue;
        }
        const float side = k == 1 ? 1.f : -1.f;
        const Vec3 S = torso.transform({K.shoulder[k].x * F.scale.x + side * T.shoulder.x, K.shoulder[k].y + T.shoulder.y,
                                        K.shoulder[k].z * F.scale.z + T.shoulder.z});
        // down, a little forward, and out from the hips: the woman's further (her hips wider), a broad build's further
        // still (every body and build looked at from behind, 2026-12-08: the glove clear of the hip)
        const float outward = (bodyType(in.avatar) == 1 ? 0.22f : 0.15f) + 0.3f * (F.scale.x - 1.f);
        const Vec3 W = S + up.rotate(normalize(Vec3{side * outward, -1.f, -0.10f})) * (kRestReach * F.natural[k] * scale);
        HandInput r = h;
        r.bare = bare;
        // turned as real players hold a hanging hand: 125,356 tracked moments of 43 recorded matches (hands well below the
        // head, near the body and nearly still; the left mirrored onto the right), their average turn in the heading's
        // frame: the controller pointing 49 degrees down and 19 out. So every glove style rests as a real hand there is drawn
        r.grip.q = up * (k == 1 ? Quat{-0.4354f, -0.0082f, 0.2291f, 0.8706f} : Quat{-0.4354f, 0.0082f, -0.2291f, 0.8706f});
        r.grip.p = {0, 0, 0};
        PlayerInput one = in;   // (where this glove's forearm ends, its grip at the origin: frameOf's W, the cuff's own)
        one.hand[k] = r;
        one.hand[k].tracked = one.hand[k].resting = true;
        r.grip.p = W - frameOf(one, in.avatar).W[k];
        r.angVel = {0, 0, 0};
        r.swing = false;
        r.trigger = 0.f;
        r.squeeze = 1.f;   // (a closed fist)
        const double gone = seen ? now - st->seenAt[k] : 1e9;
        if (gone < kHold + kEase) {   // (lost a moment ago: from where it was, carried with the player since)
            const HandInput& s = st->seen[k];
            const Pose was = here * s.grip;
            float u = clampf(float((gone - kHold) / kEase), 0.f, 1.f);
            u = u * u * (3.f - 2.f * u);
            r.grip = {nlerp(was.q, r.grip.q, u), lerp(was.p, r.grip.p, u)};
            r.trigger = s.trigger * (1.f - u);
            r.squeeze = s.squeeze + (1.f - s.squeeze) * u;
            // (no further from the shoulder than the arm reaches: a resting hand never leans the body after it, so a
            // hand lost at full stretch would have left a gap between the sleeve and the glove)
            PlayerInput two = in;
            two.hand[k] = r;
            two.hand[k].tracked = two.hand[k].resting = true;
            const Vec3 Wr = frameOf(two, in.avatar).W[k], d = Wr - S;
            const float most = kRestReach * F.natural[k] * scale;
            if (length(d) > most) r.grip.p = r.grip.p + (S + normalize(d) * most - Wr);
        }
        r.tracked = r.resting = true;
        h = r;
    }
    return out;
}

// The bot already takes a real step with its head and hands. Transfer a little weight below the waist with
// that step rather than starting another idle oscillator. Hands, shoulders and hit geometry stay where they are.
void poseBotHips(Rig& r, const PlayerInput& in, int slot, float sideMetres) {
    if (!in.headTracked) return;
    const Mat4& m = r.pelvis;
    const Vec3 right = normalize({m.m[0], m.m[1], m.m[2]});
    const Vec3 back = normalize({m.m[8], m.m[9], m.m[10]});
    float extension = 0.f;
    for (const HandInput& h : in.hand)
        if (h.tracked) extension = std::max(extension, dot(in.head.p - h.grip.p, back));
    const float braced = clampf((extension - 0.30f) / 0.30f, 0.f, 1.f);
    // What differs at rest is how much the pelvis settles over one side, not how far a bot may reach.
    // Overlapping profiles: slot/face vary the resting side and amount within each body type.
    const int habit = (slot + 3 * faceOf(in.avatar)) & 3;
    const bool fem = bodyType(in.avatar) == 1;
    const float bias = (habit & 1 ? 1.f : -1.f) * ((fem ? 0.27f : 0.16f) + (habit & 2 ? 0.08f : -0.08f));
    const float load = clampf(bias * (1.f - 0.75f * braced) + 3.6f * sideMetres, -1.f, 1.f);
    const float roll = deg2rad(2.7f * load);
    const float hinge = deg2rad((fem ? 0.35f : 0.85f) + 0.7f * braced);
    const Quat turn = Quat::axisAngle(back, roll) * Quat::axisAngle(right, hinge);
    // Pivot at the hip, not at the mesh origin (the neck). Each fitted top and lower already shares the
    // shader's smooth waist blend. Left-multiply in world space to keep broad/slim build scales intact.
    const Vec3 hip{m.m[12] - 0.50f * m.m[4], m.m[13] - 0.50f * m.m[5], m.m[14] - 0.50f * m.m[6]};
    const Vec3 shift = right * (0.014f * load);
    r.pelvis = Mat4::fromPose({turn, hip + shift - turn.rotate(hip)}) * m;
    r.bent = true;
}

// ---------------------------------------------------------------- TENNIS SKIRT and KILT
// (PR #25: his swish.mjs, the inspector's) The hem's target is where drag and inertia carry it, against the hips'
// filtered speed and its change, in the garment's frame, at most maxOffset; the twist lags the hips' turn. A damped
// spring follows them (240 steps a second), never past the bounds. A jump (30 cm or 1 rad in a step), a stall
// (0.12 s), a step back in time or another skirt: afresh, at rest.
namespace {
struct SwishStyle { float omega, damping, maxOffset, maxTwist, drag, inertia, turnLag; };
const SwishStyle kSwish[6] = {{11.f, 0.61f, 0.065f, 0.23f, 0.025f, 0.007f, 0.10f},    // the tennis skirt
                              {8.f, 0.72f, 0.05f, 0.17f, 0.020f, 0.006f, 0.12f},      // the kilt
                              // the CHERRY POODLE SKIRT, a full circle skirt (the owner, 2026-11-27: "the poodle skirt
                              // needs to swish way more"): it trails further and slower, swings back past the middle
                              // before it settles, and twirls behind a turn
                              {6.5f, 0.38f, 0.17f, 0.55f, 0.070f, 0.020f, 0.28f},
                              // HOPLITE PTERUGES (PR #32): its leather strips, stiff (a little swing, quick to settle)
                              {9.f, 0.55f, 0.045f, 0.12f, 0.020f, 0.008f, 0.10f},
                              // HOPLITE CLOAK: loose cloth from the shoulders (the owner, 2026-11-30: "the cape doesn't
                              // sway enough, really make it flowy"): it trails well behind a run, swings slowly back past
                              // the middle, twists far behind a turn; and ripples (flowAmount, render.cpp uSwF)
                              {3.6f, 0.30f, 0.30f, 0.60f, 0.150f, 0.035f, 0.40f},
                              // the HOODIE's drawstrings (0.3.33; the owner, 2026-12-19: "slight swing to them";
                              // tools/hoodie_strings_swish.py): light cords, a small quick swing that settles soon
                              {7.f, 0.32f, 0.03f, 0.10f, 0.022f, 0.010f, 0.06f}};
}  // namespace

int swishKind(const AvatarDesc& d) {   // (PELURU LAYERED DRESS: its skirt sways as the tennis skirt does; the POODLE SKIRT its own)
    return d.suit == kSuitDress ? 0 : d.suit == kSuitPoodle ? 2 : fullDress(d.suit) || jungleSuit(d.suit) ? -1 : d.lower == 5 ? 0 : d.lower == 6 ? 1 :
           d.lower == kLowerHoplite ? 3 : -1;
}

int capeKind(const AvatarDesc& d) { return d.suit == kSuitHopliteCloak ? 4 : d.suit == 4 ? 5 : -1; }   // (5: the HOODIE's drawstrings)

float flowAmount(const Swish& s) {
    if (s.kind != 4) return 0.f;
    const float run = std::min(1.f, std::hypot(s.fvx, s.fvz) / 2.5f);
    return 0.010f + 0.035f * run;
}

void stepSwish(Swish& s, int kind, float px, float pz, float yaw, double now) {
    auto afresh = [&] {
        s = Swish{};
        s.kind = kind;
        s.ready = kind >= 0;
        s.time = now; s.px = px; s.pz = pz; s.yaw = yaw;
    };
    if (kind < 0) { if (s.kind >= 0) s = Swish{}; return; }
    if (!s.ready || s.kind != kind) { afresh(); return; }
    const double dtd = now - s.time;
    if (dtd == 0) return;   // (another draw in the same frame)
    if (dtd < 0 || dtd > 0.12) { afresh(); return; }
    const float dt = (float)dtd;
    const float dx = px - s.px, dz = pz - s.pz, dyaw = wrapAngle(yaw - s.yaw);
    if (std::hypot(dx, dz) > 0.3f || std::fabs(dyaw) > 1.f) { afresh(); return; }
    const SwishStyle& c = kSwish[kind];
    const float alpha = 1.f - std::exp(-dt / 0.045f), ovx = s.fvx, ovz = s.fvz;
    s.fvx += (clampf(dx / dt, -4.f, 4.f) - s.fvx) * alpha;
    s.fvz += (clampf(dz / dt, -4.f, 4.f) - s.fvz) * alpha;
    s.fturn += (clampf(dyaw / dt, -5.f, 5.f) - s.fturn) * alpha;
    const float ax = clampf((s.fvx - ovx) / dt, -12.f, 12.f), az = clampf((s.fvz - ovz) / dt, -12.f, 12.f);
    const float cy = std::cos(yaw), sy = std::sin(yaw);
    float tx = -(cy * s.fvx - sy * s.fvz) * c.drag - (cy * ax - sy * az) * c.inertia;
    float tz = -(sy * s.fvx + cy * s.fvz) * c.drag - (sy * ax + cy * az) * c.inertia;
    const float tr = std::hypot(tx, tz);
    if (tr > c.maxOffset) { tx *= c.maxOffset / tr; tz *= c.maxOffset / tr; }
    const float tt = clampf(-s.fturn * c.turnLag, -c.maxTwist, c.maxTwist);
    const int n = std::max(1, (int)std::ceil(dt * 240.f));
    const float h = dt / (float)n, k = c.omega * c.omega, dd = 2.f * c.damping * c.omega;
    for (int i = 0; i < n; ++i) {
        s.vx += (k * (tx - s.x) - dd * s.vx) * h;
        s.vz += (k * (tz - s.z) - dd * s.vz) * h;
        s.vt += (k * (tt - s.twist) - dd * s.vt) * h;
        s.x += s.vx * h; s.z += s.vz * h; s.twist += s.vt * h;
        const float rr = std::hypot(s.x, s.z);
        if (rr > c.maxOffset) {
            s.x *= c.maxOffset / rr; s.z *= c.maxOffset / rr;
            const float out = (s.vx * s.x + s.vz * s.z) / std::max(rr, 1e-9f);
            if (out > 0) { s.vx -= out * s.x / c.maxOffset; s.vz -= out * s.z / c.maxOffset; }
        }
        if (std::fabs(s.twist) > c.maxTwist) {
            s.twist = clampf(s.twist, -c.maxTwist, c.maxTwist);
            if (s.twist * s.vt > 0) s.vt = 0;
        }
    }
    if (kind == 4) {   // (the cloak's ripple: a slow wave at rest, quicker as you move, down its length)
        const float run = std::min(1.f, std::hypot(s.fvx, s.fvz) / 2.5f);
        s.flow = std::fmod(s.flow + dt * (1.6f + 4.0f * run), 6.2831853f * 64.f);
    }
    s.time = now; s.px = px; s.pz = pz; s.yaw = yaw;
}

// The current feminine tops are built on the same template: every one of them moves (the plates, harness and piping on
// it with the cloth, in the same envelope, so nothing parts from what it lies on). Issue #31's patch kept VANGUARD's
// chest plate, PILOT's harness and NIGHTFORGE's armour still; the owner, 2026-11-30: "vanguard and one other newer
// costume doesn't allow the chest movement"
static bool flexibleChest(const AvatarDesc& d) {
    // (19, 20: silk, a blouse; 21-24, SCARAB, SENTINEL and the HOPLITE suits, too: the owner, 2026-11-30, "the chest
    // physics have not been applied to this outfit or the other two new ones")
    return bodyType(d) == 1 && (d.suit <= kSuitHopliteCloak || d.suit == kSuitJungleCrop);   // (the crop top's bra top, as
                                                                                            // astrobleem set it; the tucked shirt not)
}

static void stepChest(ChestMotion& s, const AvatarDesc& d, const Pose& torso, bool tracked, double now) {
    if (!tracked || bodyType(d) != 1) { s = {}; return; }
    const AvatarDesc outfit = uniform(d);
    if (!flexibleChest(outfit)) { s = {}; return; }
    const int key = outfit.suit * 4 + outfit.build;
    const Vec3 anchor = torso.transform({0, -0.17f, -0.10f});
    if (!std::isfinite(length2(anchor)) || !std::isfinite(now)) { s = {}; return; }
    const float dt = float(now - s.time);
    if (s.outfit == key && dt == 0) return;   // same frame, including later stereo/additive passes
    const Vec3 travel = anchor - s.anchor;
    // A new outfit, missed tracking, stall or teleport never kicks the spring.
    if (s.outfit != key || dt <= 0 || dt > 0.10f || length2(travel) > (5.f * dt) * (5.f * dt)) {
        s = {};
        s.outfit = key;
        s.time = now;
        s.anchor = anchor;
        return;
    }
    const Vec3 speed = lerp(s.speed, travel / dt, 1.f - std::exp(-dt / 0.045f));
    const Vec3 accel = torso.q.conj().rotate((speed - s.speed) / dt);
    // (2026-11-27, the owner: "slightly and i mean slightly more jiggly dont be obscene": a third more response, 8 mm
    // at most instead of 6, and a spring a little under critical damping: one small rebound, about a tenth, settled
    // in about 0.3 s; until then critically damped, no rebound)
    Vec3 target{0, -0.0011f * accel.y, -0.00085f * accel.z};
    constexpr float maxOffset = 0.008f;  // eight millimetres in the undeformed model
    const float targetSize = length(target);
    if (targetSize > maxOffset) target *= maxOffset / targetSize;
    // A spring at 0.6 of critical damping, in 2 ms steps: the same at any display rate.
    constexpr float omega = 22.f, zeta = 0.6f;
    const int steps = std::max(1, (int)std::ceil(dt / 0.002f));
    const float h = dt / (float)steps;
    for (int i = 0; i < steps; ++i) {
        const Vec3 acc = (target - s.offset) * (omega * omega) - s.rate * (2.f * zeta * omega);
        s.rate = s.rate + acc * h;
        s.offset = s.offset + s.rate * h;
    }
    const float amount = length(s.offset);
    if (amount > maxOffset) {
        const Vec3 direction = s.offset / amount;
        s.offset = direction * maxOffset;
        s.rate = s.rate - direction * std::max(0.f, dot(direction, s.rate));
    }
    if (length2(s.offset) < 1e-12f && length2(s.rate) < 1e-10f && length2(target) < 1e-12f)
        s.offset = s.rate = {};
    s.time = now;
    s.anchor = anchor;
    s.speed = speed;
}

static void stepBeard(BeardMotion& s, const AvatarDesc& d, const Pose& head, bool tracked, double now) {
    const int style = facialHairOf(d);
    if (!tracked || !style || maskOf(d)) { s = {}; return; }
    const Vec3 anchor = head.transform({0, -0.12f, -0.07f});   // (the chin, head space)
    if (!std::isfinite(length2(anchor)) || !std::isfinite(now)) { s = {}; return; }
    const float dt = float(now - s.time);
    if (s.style == style && dt == 0) return;   // (the same frame: later passes)
    const Vec3 travel = anchor - s.anchor;
    if (s.style != style || dt <= 0 || dt > 0.10f || length2(travel) > (5.f * dt) * (5.f * dt)) {   // (a stall, a jump: afresh)
        const float ph = s.style < 0 ? std::fmod(std::fabs(anchor.x * 37.f + anchor.z * 53.f), 6.2832f) : s.phase;
        s = {};
        s.style = style;
        s.time = now;
        s.anchor = anchor;
        s.phase = ph;
        return;
    }
    const Vec3 speed = lerp(s.speed, travel / dt, 1.f - std::exp(-dt / 0.035f));
    const Vec3 accel = head.q.conj().rotate((speed - s.speed) / dt);   // (head-local: bind space's axes)
    // lags the chin's acceleration: 1 m/s^2 -> 5 mm at a long beard's point, 25 mm at most
    constexpr float maxOffset = 0.025f;
    Vec3 target = accel * -0.005f;
    target.y *= 0.5f;   // (a beard hangs: it swings more than it bobs)
    const float ts = length(target);
    if (ts > maxOffset) target *= maxOffset / ts;
    // a loose spring, about 1.4 swings a second, well under critical damping: a few waves, then still; 2 ms steps
    constexpr float omega = 9.f, zeta = 0.3f;
    const int steps = std::max(1, (int)std::ceil(dt / 0.002f));
    const float h = dt / (float)steps;
    for (int i = 0; i < steps; ++i) {
        const Vec3 acc = (target - s.offset) * (omega * omega) - s.rate * (2.f * zeta * omega);
        s.rate = s.rate + acc * h;
        s.offset = s.offset + s.rate * h;
    }
    const float amount = length(s.offset);
    if (amount > maxOffset) {
        const Vec3 dir = s.offset / amount;
        s.offset = dir * maxOffset;
        s.rate = s.rate - dir * std::max(0.f, dot(dir, s.rate));
    }
    // and a slow sway of its own, three or four millimetres at the point (never quite still)
    const float t = float(std::fmod(now, 1000.0)) + s.phase;
    s.out = s.offset + Vec3{0.0035f * std::sin(t * 1.7f), 0.0008f * std::sin(t * 1.1f + 1.f), 0.0018f * std::sin(t * 1.3f + 2.f)};
    s.time = now;
    s.anchor = anchor;
    s.speed = speed;
}

void stepRig(RigState& st, const PlayerInput& in, const AvatarDesc& d, double now, double visualFrame, bool chestVisible) {
    if (st.started && now - st.time < 0.0005) {
        if (chestVisible && (now < st.time || !in.headTracked)) { st.chest = {}; st.beard = {}; }
        return;
    }
    ++rigSteps;
    RigFrame F = frameOf(in, d);
    F.pane = st.pane;
    for (int k = 0; k < 2; ++k)   // (AT REST: each hand as last seen, in the head's frame; restingHands)
        if (F.tracked[k] && !F.resting[k]) {
            const Pose f = seenFrame(F, in);
            st.seen[k] = in.hand[k];
            st.seen[k].grip = Pose{f.q.conj(), f.q.conj().rotate(-f.p)} * in.hand[k].grip;
            st.seenAt[k] = now;
        }
    const float dt = st.started ? clampf(float(now - st.time), 0.f, 0.1f) : 0.f;
    const Vec3 target = targetPosture(F, st.armScale);
    Vec3 posture = target;
    if (st.started) {
        // toward what the moment asks, smoothly (frame-rate independent), never faster than kTorsoSpeed
        const Vec3 prev = constrain(F, {wrapAngle(st.torso.x - F.headHeading), st.torso.y, st.torso.z});
        Vec3 delta = (target - prev) * (1.f - std::exp(-dt / kRigTau));
        const float dl = length(delta), maxStep = kTorsoSpeed * dt;
        if (dl > maxStep && dl > 0) delta = delta * (maxStep / dl);
        posture = constrain(F, prev + delta);
        // a hand that the target reaches but the smoothed torso leaves short: as much further toward the target as
        // it takes (contact first), then the whole step bounded again (never a snap)
        auto worst = [&](const Vec3& p) { return std::max(shortfall(F, 0, p, st.armScale, nullptr), shortfall(F, 1, p, st.armScale, nullptr)); };
        if (worst(posture) > kTouch && worst(target) <= kTouch) {
            float lo = 0, hi = 1;
            for (int i = 0; i < 16; ++i) { const float m = (lo + hi) * 0.5f; (worst(lerp(posture, target, m)) <= kTouch ? hi : lo) = m; }
            posture = lerp(posture, target, hi);
        }
        const Quat oldQ = torsoRot(F, prev);
        auto turned = [&](const Vec3& p) {
            const Quat qq = torsoRot(F, p);
            const float c = std::fabs(oldQ.x * qq.x + oldQ.y * qq.y + oldQ.z * qq.z + oldQ.w * qq.w);
            return 2.f * std::acos(clampf(c, 0.f, 1.f));
        };
        if (turned(posture) > maxStep) {
            const Vec3 want = posture;
            float lo = 0, hi = 1;
            for (int i = 0; i < 18; ++i) { const float m = (lo + hi) * 0.5f; (turned(lerp(prev, want, m)) <= maxStep ? lo : hi) = m; }
            posture = lerp(prev, want, lo);
        }
    }
    st.torso = {F.headHeading + posture.x, posture.y, posture.z};
    // each shoulder's swing, the same way (40 cm a second at most, contact first)
    const Pose torso = torsoAt(F, posture);
    stepSwish(st.swish, swishKind(d), torso.p.x, torso.p.z, st.torso.x, now);   // (TENNIS SKIRT / KILT)
    stepSwish(st.cape, capeKind(d), torso.p.x, torso.p.z, st.torso.x, now);     // (HOPLITE CLOAK)
    if (chestVisible) stepChest(st.chest, d, torso, in.headTracked, visualFrame >= 0.0 ? visualFrame : now);
    if (chestVisible) stepBeard(st.beard, uniform(d), in.head, in.headTracked, visualFrame >= 0.0 ? visualFrame : now);
    const Mat4 torsoSkin = Mat4::fromPose(torso, F.scale);
    for (int k = 0; k < 2; ++k) {
        const float total = F.natural[k] * st.armScale;
        const Shoulder want = shoulderOf(F, k, torso, torsoSkin, total, nullptr);
        if (!st.started || !F.tracked[k]) { st.slide[k] = want.wanted; continue; }
        auto gap = [&](const Vec3& s) {
            const Shoulder o = shoulderOf(F, k, torso, torsoSkin, total, &s);
            return std::max(0.f, length(F.W[k] - o.S) - total + 2e-4f);
        };
        const float maxStep = kSlideSpeed * dt;
        Vec3 s = st.slide[k] + (want.wanted - st.slide[k]) * (1.f - std::exp(-dt / kRigTau));
        if (length(s - st.slide[k]) > maxStep) s = st.slide[k] + normalize(s - st.slide[k]) * maxStep;
        if (gap(s) > kTouch && gap(want.wanted) <= kTouch) {
            float lo = 0, hi = 1;
            for (int i = 0; i < 16; ++i) { const float m = (lo + hi) * 0.5f; (gap(lerp(s, want.wanted, m)) <= kTouch ? hi : lo) = m; }
            s = lerp(s, want.wanted, hi);
        }
        if (length(s - st.slide[k]) > maxStep) s = st.slide[k] + normalize(s - st.slide[k]) * maxStep;
        if (length(s) > F.T->reach) s = normalize(s) * F.T->reach;
        st.slide[k] = s;
    }
    // ARM SIZING: how far each hand gets from its shoulder on the torso at rest (no turn or lean toward the hand), with
    // the shoulder's own forward swing as the hand asks (a real shoulder blade's, up to T.reach): the player's arm, not
    // what the body does to reach. A reach longer than the arms lengthens them toward it over kArmSizing (a jump faster
    // than a hand moves is tracking, not a reach). So the arms grow only past what the shoulder covers, and the lean is
    // for reaches past those. (From the leant, smoothed shoulder, a quick punch looked longer than it was and longer arms
    // leant less: they grew to the cap; from a shoulder that never swings, every full reach grew them by its swing)
    const Pose restTorso = torsoAt(F, constrain(F, {F.restOffset, 0, 0}));
    const Mat4 restSkin = Mat4::fromPose(restTorso, F.scale);
    float peakNow = 0.f;   // (this frame's longest reach, either hand)
    for (int k = 0; k < 2; ++k) {
        if (!F.tracked[k] || F.resting[k]) { st.handSeen[k] = false; continue; }   // (AT REST: no reach of the player's)
        const Shoulder sh = shoulderOf(F, k, restTorso, restSkin, F.natural[k] * st.armScale, nullptr);
        const float ratio = length(F.W[k] - sh.S) / std::max(0.1f, F.natural[k]);
        const bool jumped = st.handSeen[k] && length(F.W[k] - st.lastW[k]) > 8.f * std::max(dt, 1.f / 90.f);
        // (a hand across the body is no measure of the arm: the real shoulder turns and reaches with it, so from the
        // shoulder at rest it looks further than the arm is long: pointing at a menu across the body grew the arms)
        Vec3 out = sh.S - restTorso.p;
        out.y = 0.f;
        const bool ownSide = length(out) < 1e-4f || dot(F.W[k] - restTorso.p, normalize(out)) > -0.05f;
        if (st.started && dt > 0 && !jumped && ownSide && ratio > st.armScale && ratio < 1.6f)
            st.armScale = std::min(kMaxArmScale, st.armScale + (ratio - st.armScale) * (1.f - std::exp(-dt / kArmSizing)));
        if (!jumped && ownSide && ratio < 1.6f) peakNow = std::max(peakNow, ratio);
        st.lastW[k] = F.W[k];
        st.handSeen[k] = true;
    }
    if (!st.started) {
        st.reachPeak = st.armScale;   // (the arms' own length: nothing shortens them before reaches are seen)
        st.peakAt = now;
    } else if (dt > 0) {
        // (a reach as long as the one remembered: held again. Within 2% until 2026-11-17: the fade stopped 2% above the
        // reach the hands showed, and an arm 2% too long is bent 24 degrees at its full reach)
        if (peakNow >= st.reachPeak - 0.001f) st.peakAt = now;
        // (fading only while a hand is out at arm's length, reaching shorter than remembered: hands by the chest in a
        // menu don't shorten them)
        const float fall = now - st.peakAt > kPeakHold && peakNow >= kPeakOut ? kPeakFall * dt : 0.f;
        st.reachPeak = std::max(peakNow, st.reachPeak - fall);
        const float toward = std::max(kMinArmScale, st.reachPeak);
        if (st.armScale > toward) st.armScale += (toward - st.armScale) * (1.f - std::exp(-dt / kArmShrink));
    }
    // ELBOW SWING: each elbow's place round its shoulder-to-wrist line swung toward where this frame's rig wants it, no
    // faster than elbowSwing (radians a second); from its last place carried onto this frame's line
    if (F.T->elbowSwing > 0.f) {
        const Vec3 pa = constrain(F, {wrapAngle(st.torso.x - F.headHeading), st.torso.y, st.torso.z});
        const Rig want = solveWith(F, in, d, pa, st.slide, st.armScale, nullptr);
        for (int k = 0; k < 2; ++k) {
            if (!F.tracked[k]) { st.elbowKnown[k] = false; continue; }
            if (!want.elbowWantOk[k]) continue;   // (the arm straight: its elbow's way kept for when it bends again)
            const Vec3 to = want.elbowWant[k], n = want.elbowAxis[k];
            Vec3 p = st.elbowDir[k] - n * dot(st.elbowDir[k], n);
            if (!st.elbowKnown[k] || !st.started || dt <= 0.f || length(p) < 0.2f) {
                st.elbowDir[k] = to;
                st.elbowPush[k] = 0.f;
                st.elbowKnown[k] = true;
                continue;
            }
            p = normalize(p);
            const Vec3 v = cross(n, p);
            const float most = F.T->elbowSwing * dt;
            float ang = std::atan2(dot(to, v), dot(to, p));   // (the short way round)
            if (std::fabs(ang) > most) {   // a swing of some frames: the long way round, if the short way is through the body
                const RigTuning& T = *F.T;
                const TorsoShape& TS = kTorsoShape[bodyType(d)];
                const float thick = buildOf(d.build).arm * T.armThick * T.armClearShare;
                const Vec3 S = want.upper[k].a, W = want.fore[k].b, nW = want.torso.q.rotate(n);
                const Vec3 C = S + nW * dot(want.upper[k].b - S, nW);
                const float rho = length(want.upper[k].b - C);
                auto deepest = [&](float total) {
                    float worst = 0.f;
                    for (int i = 1; i <= 8; ++i) {
                        const float a = total * float(i) / 8.f;
                        const Vec3 E = C + want.torso.q.rotate(p * std::cos(a) + v * std::sin(a)) * rho;
                        worst = std::max(worst, armInTorso(TS, want.torso, F.scale, S, E, W, TS.upperArm * thick, TS.foreArm * thick));
                    }
                    return worst;
                };
                const float other = ang > 0.f ? ang - 2.f * kPi : ang + 2.f * kPi;
                const float dShort = deepest(ang);
                if ((T.swingLong || want.pivotWeight[k] > 0.f) && dShort > T.elbowAllow + 0.01f && deepest(other) < dShort - 0.01f) ang = other;
            }
            ang = clampf(ang, -most, most);
            st.elbowDir[k] = p * std::cos(ang) + v * std::sin(ang);
            // (on its way round, deeper in the body than where it's going: pushed out again, the least way from where it
            // is. Not at once: which side is out changes from frame to frame, and the elbow jumped across.
            // Where it's going may itself not clear, the hand inside the body)
            float push = 0.f;
            if (F.T->swingClear && std::fabs(ang) < 3.f) {
                const RigTuning& T = *F.T;
                const Rig::ElbowOf& o = want.elbowOf[k];
                const TorsoShape& TS = kTorsoShape[bodyType(d)];
                const float thick = F.B.arm * T.armThick * T.armClearShare;
                const float ur = TS.upperArm * thick, fr = TS.foreArm * thick;
                const Vec3 nw = want.torso.q.rotate(n), uw = want.torso.q.rotate(st.elbowDir[k]);
                const Vec3 E = o.C + uw * o.rho, Et = o.C + want.torso.q.rotate(to) * o.rho;
                if (length(E - Et) > 0.002f) {
                    const float dE = armInTorso(TS, want.torso, F.scale, o.S, E, o.aim, ur, fr);
                    if (dE > T.elbowAllow + 0.002f && dE > armInTorso(TS, want.torso, F.scale, o.S, Et, o.aim, ur, fr) + 0.002f) {
                        const Vec3 c = elbowClear(TS, want.torso, F.scale, k ? 1.f : -1.f, o.S, o.aim, E, ur, fr, T.elbowAllow) - o.C;
                        push = std::atan2(dot(c, cross(nw, uw)), dot(c, uw));
                    }
                }
            }
            // (the elbow as drawn, swing and push together, no faster than pushSpeed: a push can hold it at the body's side
            // while the swing goes on in, and never makes it faster than a swing alone)
            const float mostAll = F.T->pushSpeed * dt;
            st.elbowPush[k] += clampf(push - st.elbowPush[k], -mostAll - ang, mostAll - ang);
        }
    }
    st.started = true;
    st.time = now;
}

Mat4 boneMatrix(const Bone& b, bool mirrorX, float thick) {
    Vec3 axis = b.a - b.b;
    float len = length(axis);
    Vec3 y = len > 1e-5f ? axis / len : Vec3{0, 1, 0};
    Vec3 fr = b.front - y * dot(b.front, y);
    if (length2(fr) < 1e-8f) {
        fr = Vec3{0, 0, -1} - y * (-y.z);
        if (length2(fr) < 1e-8f) fr = Vec3{1, 0, 0} - y * y.x;
    }
    Vec3 z = -normalize(fr);
    Vec3 x = cross(y, z);
    if (mirrorX) x = -x;
    float s = len / b.natural;
    return Mat4::fromBasis(x * thick, y * s, z * thick, b.a);
}

void drawList(const Rig& r, const PlayerInput& in, const AvatarDesc& din, std::vector<PartDraw>& out, bool lod) {
    AvatarDesc d = uniform(din);   // (sanitized; with a country, the team kit)
    const char bk = bodyType(d) ? 'f' : 'm';
    const int face = faceOf(d);
    char fk[4] = {bk, 0, 0, 0};   // the face's own parts (head, face shields, masks): m / m1 / m2 / m3
    if (face) fk[1] = char('0' + face);
    char name[32];
    auto add = [&](const char* model, const Mat4& m, bool mirrored, uint8_t flags = 0) {
        PartDraw p;
        std::snprintf(p.model, sizeof p.model, "%s", model);
        p.m = m;
        p.mirrored = mirrored;
        p.flags = flags;
        out.push_back(p);
    };
    const Mat4 head = Mat4::fromPose(in.head, {kHeadScale, kHeadScale, kHeadScale});
    const Mat4 I = Mat4::identity();
    // (the bodies of FACE 5 and 6's characters are BUILDs of their own, STRONG and LEAN / SOFT, for any face and outfit)
    const uint8_t topFlags = PART_SKINNED | (!lod && flexibleChest(d) ? PART_CHEST_MOTION : 0);
    // (the QIPAO and the POODLE SKIRT under a COUNTRY KIT of MY OUTFIT: their country versions, the silk and the felt in
    // the flag's colours, tools/build_country_kits.py; the owner, 2026-11-27: "the new outfits not changing to the
    // country colors")
    // (the HOPLITE suits too: their bronze in the flag's main colour, the tunic and cloak its second, tools/import_hoplite.py;
    // the owner, 2026-11-30: "The hoplite doesn't do really follow country flag colors")
    // (the jungle outfits too: the shirt in the flag's main colour, the shorts its second, tools/build_jungle_kits.py)
    const bool kitted = nationOf(d) && (d.suit == kSuitQipao || d.suit == kSuitPoodle || d.suit == kSuitHoplite ||
                                        d.suit == kSuitHopliteCloak || jungleSuit(d.suit));
    std::snprintf(name, sizeof name, kitted ? "av_top_%dc_%c" : coatWithoutSkirt(d.suit, d.lower) ? "av_top_%ds_%c" : "av_top_%d_%c",
                  d.suit, bk);
    add(name, I, false, topFlags);
    // (FACE 6's masculine head has a beard painted into its skin: always its plain-skinned copy, tools/build_facial_hair.py
    // shaven(). With facial hair worn the painted stubble showed around it; and with NONE it was still stubble, the
    // owner, 2026-11-27: "male face 6 none still has the stubble". FACIAL HAIR decides)
    const bool shaven = !std::strcmp(fk, "m5");
    std::snprintf(name, sizeof name, shaven ? "av_bhead_%ss" : "av_bhead_%s", fk);
    add(name, I, false, PART_SKINNED);
    if (jungleSuit(d.suit))   // (the jungle outfits' UTILITY SHORTS in the LOWER BODY's place)
        { std::snprintf(name, sizeof name, nationOf(d) ? "av_bottom_junglec_%c" : "av_bottom_jungle_%c", bk); add(name, I, false, PART_SKINNED); }
    else if (fullDress(d.suit)) {}   // PELURU LAYERED DRESS, QIPAO, POODLE SKIRT: their skirts in the LOWER BODY's place (nothing under it)
    else if (ownLower(d.suit, d.lower))   // VECTOR and NIGHTFORGE: their own shorts; the TUXEDO: its own lower bodies
        { std::snprintf(name, sizeof name, "av_sbottom_%d_%d_%c", d.suit, d.lower, bk); add(name, I, false, PART_SKINNED); }
    else {   // (the HOPLITE PTERUGES with a country: its leather in the flag's main colour; never NONE: sanitize)
        std::snprintf(name, sizeof name, nationOf(d) && d.lower == kLowerHoplite ? "av_bottom_%dc_%c" : "av_bottom_%d_%c", d.lower, bk);
        add(name, I, false, PART_SKINNED);
    }
    const bool kitGear = nationOf(d) && d.headgear == kGearHoplite;   // (the HOPLITE HELM with a country: its shell the flag's)
    if (d.headgear) { std::snprintf(name, sizeof name, kitGear ? "av_gear_%dc_%c" : "av_gear_%d_%c", d.headgear, bk); add(name, head, false); }
    if (d.headgear == kGearScarab && !lod) {   // SCARAB: its antennae, which swing as hair does
        std::snprintf(name, sizeof name, "av_gear_%da_%c", kGearScarab, bk);
        add(name, head, false, PART_HAIR);
    }
    if (d.headgear == kGearHoplite) {   // HOPLITE HELM: its horsehair swings as hair does (far away: as made, still)
        std::snprintf(name, sizeof name, kitGear ? "av_gear_%dac_%c" : "av_gear_%da_%c", kGearHoplite, bk);   // (its second colour)
        add(name, head, false, lod ? 0 : PART_HAIR);
    }
    else if (lod && d.hair && !machineHead(d) && !hiddenUnder(d)) { std::snprintf(name, sizeof name, "av_hair_%d_%c", d.hair, bk); add(name, head, false, neonHair(d) ? PART_NEON : 0); }
    if (lod) return;   // miniatures: the silhouette is enough
    if (d.suit >= 10 && d.suit <= 13) {   // CIRCUIT RUNNER and the LIVE suits: the pulses along their raised traces (scrolled by the game)
        std::snprintf(name, sizeof name, "av_tpulse_%d_%c", d.suit, bk);
        add(name, I, false, topFlags | PART_PULSE);
    }
    // hair under every headgear: the game keeps it inside the helmet, hood or cap, so what shows is what would (a
    // ponytail from under a helmet's rim, a fringe in a hood)
    if (d.hair && !machineHead(d) && !hiddenUnder(d)) {   // (SCARAB: a whole head, nothing under it; DREADLOCKS)
        const uint8_t hf = uint8_t(PART_HAIR | (neonHair(d) ? PART_NEON : 0));
        std::snprintf(name, sizeof name, "av_hair_%d_%c", d.hair, bk);
        add(name, head, false, hf);
        // (PONYTAIL's tail not under the HOPLITE HELM: it came out under the rim where the helm's own tassel hangs and the
        // two ran through each other; the owner, 2026-11-30: "take the ponytail away during the hoplite helm also, it clips")
        if ((d.hair == 3 && d.headgear != kGearHoplite) || d.hair == 7 || (d.hair == kHairHighPigtails && !closedHelmet(d.headgear))) {   // PONYTAIL's tail, TOP KNOT's ends, HIGH PIGTAILS: parts of their own (they swing)
            std::snprintf(name, sizeof name, "av_hair_%dt_%c", d.hair, bk);
            add(name, head, false, hf);
        }
    }
    // face shields and masks are fitted to each face (the game falls back to the base head's if one is missing)
    // FACIAL HAIR: fitted to each face, skinned as the head is, in the hair colour; under a mask (it covers the mouth
    // and jaw) none shows
    if (const int fh = facialHairOf(d); fh && !maskOf(d) && !machineHead(d)) {
        std::snprintf(name, sizeof name, "av_fhair_%d_%s", fh, fk);
        add(name, I, false, uint8_t(PART_SKINNED | PART_BEARD_MOTION | (neonHair(d) ? PART_NEON : 0)));
    }
    if (d.visor && !machineHead(d)) { std::snprintf(name, sizeof name, "av_visor_%d_%s", d.visor, fk); add(name, head, false); }
    // (the BANDANA's point below the chin swings, its cloth drawn as hair is: av_mask_4_*.swing)
    if (const int mk = machineHead(d) ? 0 : maskOf(d)) {
        std::snprintf(name, sizeof name, "av_mask_%d_%s", mk, fk);
        // (SUGAR SKULL: skinned as the head is, the owner, 2026-12-28: stiff, the nose and chin came through as the head turned)
        if (mk == 6) add(name, I, false, PART_SKINNED);
        else add(name, head, false, mk == 4 ? PART_HAIR : 0);
    }
    if (maskOf(d) == 4 && !machineHead(d)) {   // BANDANA: its two tails, a part of their own (one per body, every face): they swing as hair does
        std::snprintf(name, sizeof name, "av_mask_4t_%c", bk);
        add(name, head, false, PART_HAIR);
    }
    if (d.suit == kSuitDress) {   // PELURU LAYERED DRESS: its hoop earrings, which swing as hair does
        std::snprintf(name, sizeof name, "av_top_%de_%c", kSuitDress, bk);
        add(name, head, false, PART_HAIR);
    }
}

}  // namespace avatar
