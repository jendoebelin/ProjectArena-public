#include "render.h"
#include "model_pack.h"
#include "tex_pack.h"
#include "log.h"
#include "platform.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

// ------------------------------------------------------------------ shaders
static const char* kVS = R"(#version 300 es
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNrm;
layout(location=2) in vec2 aUV0;
layout(location=3) in vec2 aUV1;
layout(location=4) in vec4 aCol;
layout(location=5) in vec4 aBone;
layout(location=6) in vec4 aWeight;
#ifdef PA_INST   // (MANY AT ONCE, Renderer::instBegin: each copy's place, colour and texture offset)
layout(location=7) in vec4 iR0;
layout(location=8) in vec4 iR1;
layout(location=9) in vec4 iR2;
layout(location=10) in vec4 iTint;
layout(location=11) in vec2 iUV;
flat out vec4 vITint;
#endif
uniform mat4 uMVP;
uniform mat4 uModel;
uniform int uSkinned;
uniform mat4 uBones[9];
uniform vec2 uChestMotion;  // upper-body follow-through, metres up and back
uniform vec3 uBeardMotion;  // FACIAL HAIR's swing (bind space): each vertex by its UV1.x
uniform int uBend;          // THE REACH: bending at the waist: bone 0 is uPelvis below it, uBones[0] above (bind-space height)
uniform mat4 uPelvis;
uniform int uTwist;         // FOREARM TWIST (PR #25): the forearm's skin turned back toward the elbow (avatar.h Rig::twist)
uniform vec4 uTw[16];       // (0..7 the forearms; 8..15 the upper arms, 0.3.27's UPPER ARM TWIST: back toward the shoulder)
uniform vec4 uArmCut;       // YOUR FOREARMS IN YOUR CUFFS (DrawParams::armCut): where the arm ends (n.xyz, d); xyz 0: none
uniform vec4 uArmEnd;       // (its end's middle on that plane, and how far back from it the arm narrows to it)
uniform vec4 uArmFit[6];    // CLASSIC's CUFF (DrawParams::armFit): each forearm kept inside its cuff; [0].w, [3].w 0: none
uniform int uSwish;         // TENNIS SKIRT / KILT (PR #25): swung about the hips, kept out of the body (avatar.h Swish)
uniform vec4 uSw;           // the swing: x, z (m, the garment's frame), twist (rad), lift (m)
uniform vec4 uSwC;          // the hips' centre x, z, the most a vertex moves (m)
uniform vec4 uSwP;          // the body's radii (uSwTex): the first row's height, 1 / row step, rows, columns
uniform vec2 uSwF;          // HOPLITE CLOAK: its ripple's phase (rad) and size (m where the weight is 1)
uniform highp sampler2D uSwTex;
uniform int uUV;
uniform vec4 uUVRect;
uniform int uTuck;          // hair under headgear: kept inside it (uTuckTex: per direction from uTuckC, the radius)
uniform vec3 uTuckC;
uniform sampler2D uTuckTex;
uniform highp int uDecals;  // prints on the garment (DrawParams::decal): its bind-space position in each box
uniform mat4 uDecalM[2];
uniform int uShape;         // BUILD's own bodies (0.3.27): the rest pose moved by a 3D grid (DrawParams::shapeTex)
uniform highp sampler3D uShapeTex;
uniform vec3 uShapeMin;
uniform vec3 uShapeInv;
// SOFT LINES (0.3.29; Material MAT_SOFTLINE): a light line drawn as a ribbon turned about its own line to face the eye,
// its light fading to nothing at both edges (palette tex soft_strip across it). From anywhere it is as wide and as
// bright as the light tube it stands for, and it has no edge to dance as the head moves: a tube a pixel or two wide had
// two, SMOOTH EDGES or not (the owner, 2026-12-05: "I feel like i saw the lines dancing flickering again"). Its vertices
// (tools/build_open_assets.py soft_lines): aPos a point on the line, aNrm the way the line runs, aUV0.x 0 or 1 its two
// edges, aUV1.x its width
uniform int uSoftLine;
uniform highp vec3 uEyeM;   // (the eye in the model's own space)
// (and never under 1.5 pixels across: uSoftMin, the width a metre away that is; a thinner line is drawn that wide with
// its light cut to match, so far off it fades instead of popping: the owner, 2026-12-05, on MOJO, "there is flickering
// on many of the lines in the arena")
uniform float uSoftMin;
out float vSoftK;
out vec3 vDec0;
out vec3 vDec1;
out vec2 vDecN;
out vec3 vN;
out vec3 vW;
out vec2 vUV;
out vec4 vCol;
#ifndef PA_LEAN   // (THE LEAN SHADER: Renderer::init's second program, for the arena; what only the avatars use left out)
out vec3 vTint;
out highp vec4 vBind;    // CODE RAIN: the point in the part's own (bind) space, and its weight on bone 0 (the hips, the legs)          // SKIN AND EYES: the colour's own variation (charTint), worked out per vertex, not per pixel
#endif
// SKIN AND EYES (0.3.28): which part this is (avatar.h CH_SKIN, CH_HAIR; Material::eye). highp: ints are highp in a
// vertex shader and these are in the fragment shader too, or the two stages won't link
uniform highp int uSkin;
uniform highp int uHair;
uniform highp int uEyeball;
// BLINKING (0.3.28): the upper lid really closes. A head's own upper-lid skin (and its lashes, in the brows' section)
// turns down about each eye's centre, on an axis across the eye, until its rim meets the lower lid; what counts as lid
// and how far each part of it turns from the face's own table (render.cpp kLids, measured off the head models): uLid
// the right eye's centre (the left mirrors it in x) and the eyeball's radius; uLidA the brow line (a plane: x its
// offset, uLidB its normal: the brows are past it and never move) and y 1 for the lashes' part; uLidG across the eye
// (12 points from the inner corner, x -r, to the outer, +r) the upper rim's height (radians above straight ahead) and
// how far it turns to meet the lower lid. The eyeball, behind it, turns lid as it closes (kFS: uLidY), so nothing of
// the eye or its socket shows round the lid's edge and corners
#ifdef PA_AVLIGHT   // (AVATAR LIGHT, Renderer::setAvatarLight: no blinking, the lids' code folds away)
const vec4 uLid = vec4(0.0);
#else
uniform vec4 uLid;          // (w 0: no lids in this section)
#endif
uniform vec4 uLidA;
uniform vec3 uLidB;
uniform float uLidT;        // how far shut: 0 open .. 1 (DrawParams::blink)
uniform float uLidG[24];
#ifndef PA_LEAN
out vec3 vLidP;             // (an eyeball: where this point is about the eye's centre, in its radii, x outward)
float swishRadius(float y, float th) {   // the body's radius at this height and angle (his radialRadius)
    int rows = int(uSwP.z), cols = int(uSwP.w);
    float fy = clamp((y - uSwP.x) * uSwP.y, 0.0, float(rows - 1));
    int lo = int(floor(fy)), hi = min(lo + 1, rows - 1);
    float u = fract(th * 0.1591549 + 1.0) * float(cols);
    int i = int(floor(u)) % cols, j = (i + 1) % cols;
    float f = u - floor(u);
    float ra = mix(texelFetch(uSwTex, ivec2(i, lo), 0).r, texelFetch(uSwTex, ivec2(j, lo), 0).r, f);
    float rb = mix(texelFetch(uSwTex, ivec2(i, hi), 0).r, texelFetch(uSwTex, ivec2(j, hi), 0).r, f);
    return mix(ra, rb, fy - float(lo));
}
float lidAt(float u, int o) {   // uLidG's curve o (0: the rim, 12: the turn) at u across the eye
    float f = clamp((u + 1.0) * 5.5, 0.0, 10.999);
    int i = int(f);
    return mix(uLidG[o + i], uLidG[o + i + 1], f - float(i));
}
float lidShade = 1.0;
void lidClose(inout vec3 p, inout vec3 n) {
    float sx = p.x >= 0.0 ? 1.0 : -1.0;
    vec3 c = vec3(uLid.x * sx, uLid.yz);
    vec3 d = p - c;
    float r = uLid.w;
    float a = -d.z, b = d.y;   // (forward and up, in the plane across the eye's axis)
    if (a <= 0.0) return;
    bool lash = uLidA.y > 0.5;
    float el = atan(b, a), u = d.x * sx / r, up = lidAt(u, 0), turn = lidAt(u, 12);
    // the lid: from its rim up to the crease, round the eyeball, to its corners. The lashes (and a FACE's eyeliner):
    // all of them over the rim come down whole; the liner round the outer corner, between the rims, is drawn together
    // toward the lower one, so shut they lie in one line along the closed lid's edge
    if (!lash) {   // (the lower lid's rim, which the shut lid meets: rounded on into the lid and in its shade, not a
                   // pale line under the lashes catching the light)
        float k = uLidT * smoothstep(up - turn - 0.30, up - turn - 0.12, el) * (1.0 - smoothstep(up - 0.20, up - 0.10, el))
                * (1.0 - smoothstep(r + 0.002, r + 0.005, length(d))) * (1.0 - smoothstep(1.2, 1.6, abs(u)));
        lidShade = 1.0 - 0.35 * k;
        n = normalize(mix(n, d / max(length(d), 1e-4), k));
    }
    float w = lash ? clamp((el - up + turn) / turn, 0.0, 1.0) * (1.0 - smoothstep(r + 0.016, r + 0.022, length(d)))
                     * (1.0 - smoothstep(1.15, 1.60, abs(u)))   // (the liner turns as far out as the lid skin, or the skin folds over it at the corner)
                   : smoothstep(up - 0.105, up - 0.017, el) * (1.0 - smoothstep(up + 0.244, up + 0.838, el))
                     * (1.0 - smoothstep(r + 0.005, r + 0.010, length(d))) * (1.0 - smoothstep(1.10, 1.50, abs(u)));
    // (never the brows. The lashes' section marks its brow pieces, UV1.y = 1 (tools/mark_brows.py): the plane between
    // brow and liner held the feminine liner's wing where it crosses it, torn at the outer corner, shut; the owner,
    // 2026-11-30. The skin keeps the plane: its brow ridge stays)
    if (lash) w *= 1.0 - step(0.5, aUV1.y);
    else w *= 1.0 - smoothstep(uLidA.x - 0.003, uLidA.x + 0.002, dot(vec3(d.x * sx, d.yz), uLidB));
    if (w <= 0.0) return;
    // (the rim to the lower lid's, and 4 degrees over it. Toward the outer end, where the lids meet in a point, less and
    // then nothing: at the outer corner the upper liner closed past the lower one, the two crossed and the lid showed
    // between them; the owner, 2026-11-30)
    float th = uLidT * (lidAt(u, 12) + 0.07) * w * (1.0 - uLidA.z * (0.55 * smoothstep(uLidA.w, 1.00, u) + 0.45 * smoothstep(1.00, 1.30, u)));
    float cs = cos(th), sn = sin(th);
    p.y = c.y + b * cs - a * sn;
    p.z = c.z - (a * cs + b * sn);
    float na = -n.z, nb = n.y;
    n.y = nb * cs - na * sn;
    n.z = -(na * cs + nb * sn);
    n = normalize(mix(n, normalize(p - c), uLidT * w));   // (a shut lid: smooth over the eyeball)
}
// SKIN AND EYES, NOT ONE FLAT COLOUR (0.3.28), per vertex: p where it is as modelled (bind space; a head's parts in head
// space: +y up, the face toward -z, the eyes at y 0.17 - 0.18 and x +-0.034, the nose's tip at (0, 0.133, -0.155), the
// body below y 0.05). Broad shapes only: what still reads across the arena (no blotches, no strands)
float bump(vec3 p, vec3 c, vec3 r) { vec3 d = (p - c) / r; return exp(-dot(d, d)); }
vec3 charTint(vec3 p, vec3 nrm) {
    if (uEyeball == 1) {   // an eyeball (a sphere): its top in the lid's shade, the corners pinker
        vec3 en = normalize(nrm);
        return (1.0 - 0.40 * smoothstep(-0.10, 0.30, en.y)) * mix(vec3(1.0), vec3(0.80, 0.62, 0.62), smoothstep(0.45, 0.80, abs(en.x)));
    }
    if (uSkin == 1 && p.y > 0.04) {   // the face: redder where the blood is near the surface, the lips, under the eyes
        vec3 s = vec3(abs(p.x), p.yz);
        float flush = clamp(0.9 * bump(p, vec3(0.0, 0.133, -0.150), vec3(0.016, 0.016, 0.030))     // the nose
                          + 0.6 * bump(s, vec3(0.045, 0.140, -0.115), vec3(0.025, 0.022, 0.040))   // the cheeks
                          + 0.8 * bump(s, vec3(0.088, 0.180, -0.005), vec3(0.015, 0.030, 0.030))   // the ears
                          + 0.3 * bump(p, vec3(0.0, 0.070, -0.120), vec3(0.020, 0.015, 0.030)), 0.0, 1.0);   // the chin
        vec3 t = mix(vec3(1.0), vec3(1.0, 0.82, 0.80), 0.55 * flush);
        t *= mix(vec3(1.0), vec3(0.92, 0.66, 0.68), 0.75 * bump(p, vec3(0.0, 0.096, -0.130), vec3(0.022, 0.009, 0.020)));
        return t * (vec3(1.0) - 0.14 * bump(s, vec3(0.034, 0.160, -0.118), vec3(0.016, 0.007, 0.020)) * vec3(1.0, 1.04, 0.96));
    }
    if (uHair == 1) {   // the layers lying on the scalp in the shade of the ones over them (not the brows or a beard)
        float d = length((p - vec3(0.0, 0.172, -0.030)) / vec3(0.092, 0.115, 0.100));
        float scalp = p.y > 0.13 && !(p.z < -0.09 && p.y < 0.215) ? 1.0 : 0.0;
        return vec3(mix(1.0, mix(0.70, 1.0, smoothstep(1.03, 1.13, d)), scalp));
    }
    return vec3(1.0);
}
)"   // (kVS goes on: in pieces, as MSVC takes at most 16380 characters in one literal, C2026)
R"(vec2 chestEdge(float v, float lo, float hi) {
    float t = clamp((v - lo) / (hi - lo), 0.0, 1.0);
    return vec2(t * t * (3.0 - 2.0 * t), 6.0 * t * (1.0 - t) / (hi - lo));
}
#endif
void main() {
    vec4 p = vec4(aPos, 1.0);
    vec3 nrm = aNrm;
    vSoftK = 1.0;
#ifndef PA_LEAN
    vTint = charTint(aPos, aNrm);
    vLidP = vec3(0.0);
    if (uLid.w > 0.0 && uLidT > 0.0) {   // BLINKING: the lids close; the eyeball under them stays, its place for kFS
        if (uEyeball == 1) { float sx = aPos.x >= 0.0 ? 1.0 : -1.0; vLidP = (aPos - vec3(uLid.x * sx, uLid.yz)) * vec3(sx, 1.0, 1.0) / uLid.w; }
        else lidClose(p.xyz, nrm);
    }
    float pin = 0.0;
    float armShade = 1.0;   // (YOUR FOREARMS IN YOUR CUFFS: its end darkened, as a sleeve's inside)
    if (uSwish == 1 && aUV1.x > 0.0) {   // (the skirt: its weight and the room it keeps from the body in aUV1)
        float w = aUV1.x, a = uSw.z * w, c = cos(a), s = sin(a);
        vec2 d = aPos.xz - uSwC.xy;
        vec3 q = vec3(uSwC.x + c * d.x + s * d.y + uSw.x * w, aPos.y + uSw.w * w, uSwC.y - s * d.x + c * d.y + uSw.y * w);
        if (uSwF.y > 0.0) {   // (the cloak ripples: a wave down its length and across it, out from the back and in)
            float ph = uSwF.x - aPos.y * 7.0 + aPos.x * 4.0;
            q.z += uSwF.y * w * sin(ph);
            q.x += 0.45 * uSwF.y * w * sin(ph * 0.71 + 1.9);
        }
        vec3 m = q - aPos;
        float L = length(m), bound = uSwC.z * w;
        if (L > bound) q = aPos + m * (bound / L);
        vec2 e = q.xz - uSwC.xy;
        float r = length(e), target = swishRadius(q.y, atan(e.x, -e.y)) + aUV1.y;
        if (r < target) q.xz = uSwC.xy + (r > 1e-6 ? e * (target / r) : vec2(target, 0.0));
        p.xyz = q;
        nrm = vec3(c * aNrm.x + s * aNrm.z, aNrm.y, -s * aNrm.x + c * aNrm.z);
    }
    if (uTuck == 1) {   // pulled in (smoothly, from 6 mm short of the radius) and, where the gear covers it, held still
        vec3 d = aPos - uTuckC;
        float r = max(length(d), 1e-4);
        vec2 tc = vec2(atan(d.x, d.z) * 0.1591549 + 0.5, asin(clamp(d.y / r, -1.0, 1.0)) * 0.3183099 + 0.5);
        float lim = 0.05 + 0.5 * textureLod(uTuckTex, tc, 0.0).r;
        float x = r - (lim - 0.006);
        if (x > 0.0) p.xyz = uTuckC + d * ((lim - 0.006 + 0.006 * (1.0 - exp(-x / 0.006))) / r);
        pin = clamp((0.45 - lim) * 4.0, 0.0, 1.0);
    }
    if (uDecals > 0) {   // (before skinning: the print stays on the same stitches however the body bends)
        vDec0 = (uDecalM[0] * p).xyz;
        vDec1 = (uDecalM[1] * p).xyz;
        vDecN = vec2((mat3(uDecalM[0]) * aNrm).z, (mat3(uDecalM[1]) * aNrm).z);
    }
    if (uChestMotion != vec2(0.0)) {
        // Same bind-space envelope on the top, exposed skin and any animated
        // piping. It ends before the shoulders, collar, waist and back.
        vec2 side = chestEdge(abs(aPos.x), 0.095, 0.145);
        vec2 low = chestEdge(aPos.y, -0.270, -0.195), high = chestEdge(aPos.y, -0.150, -0.095);
        vec2 back = chestEdge(aPos.z, -0.125, -0.068);
        vec3 w = vec3(1.0 - side.x, low.x * (1.0 - high.x), 1.0 - back.x);
        vec3 g = vec3(-side.y * sign(aPos.x) * w.y * w.z,
                      (low.y * (1.0 - high.x) - low.x * high.y) * w.x * w.z,
                      -back.y * w.x * w.y);
        vec3 d = vec3(0.0, uChestMotion);
        p.xyz += d * (w.x * w.y * w.z);
        // Inverse transpose of this local displacement, before the normal is skinned.
        nrm -= g * (dot(d, nrm) / (1.0 + dot(g, d)));
    }
    if (uBeardMotion != vec3(0.0)) {   // (FACIAL HAIR: its share of the swing)
        // (where it lies on the skin, UV1.y 1, it slides along the face but never into it: its edges are 0.6 mm off the
        // skin and the swing a few millimetres, the skin showed through in patches as the head moved; the owner's
        // headset, 2026-11-27. LONG BEARD's hanging part, 0, swings free)
        vec3 bm = uBeardMotion * aUV1.x;
        if (aUV1.y > 0.5) bm -= aNrm * min(0.0, dot(bm, aNrm));
        p.xyz += bm;
    }
    if (uShape == 1) p.xyz += textureLod(uShapeTex, (aPos - uShapeMin) * uShapeInv, 0.0).xyz;   // (after the print's place)
    vBind = vec4(p.xyz, 0.0);   // (CODE RAIN: only what hangs from the hips dissolves; an arm hanging down never)
    if (uSkinned == 1) for (int i = 0; i < 4; ++i) if (int(aBone[i]) == 0) vBind.w += aWeight[i];
    if (uSkinned == 1) {   // linear blend skinning over the avatar's 9 bones (avatar.h BONE_*)
        // (each influence moves the vertex and its normal in turn, and the weighted results are added, the same sum as
        // the four bone matrices blended: those four held at once, with the twist's turn multiplied into each,
        // overflowed the vertex shader's registers to memory, five times the work per vertex on a Mali-G78; the PICO 4's
        // frame rate, 2026-12-11)
        float twG[4] = float[4](0.0, 0.0, 0.0, 0.0);
        vec4 sp = vec4(0.0);
        vec3 sn3 = vec3(0.0);
        float tb = uBend == 1 ? smoothstep(-0.50, -0.26, aPos.y) : 0.0;
        for (int i = 0; i < 4; ++i) {
            int b = int(aBone[i]);
            // (the torso bending at the waist: from the hips, the pelvis, to the chest, the torso)
            mat4 Bi = (uBend == 1 && b == 0) ? uPelvis * (1.0 - tb) + uBones[0] * tb : uBones[b];
            vec4 pi = Bi * p;
            vec3 ni = mat3(Bi) * nrm;
            // (the forearm twist: a forearm influence turned about the forearm by -roll at the elbow, none from 96% of
            // the way to the wrist (smoothly); the normal follows the turn and its change along the arm. The upper arm the
            // same about the upper arm from the shoulder toward the elbow: its entries 8 further on, k 2 and 3 here)
            if (uTwist == 1 && b >= 3 && b <= 6) {
                int k = b >= 5 ? b - 5 : b + 5;   // (5, 6 the forearms: 0, 1; 3, 4 the upper arms: 8, 9)
                float s = clamp(dot(aPos - uTw[k].xyz, uTw[2 + k].xyz) * uTw[k].w, 0.0, 1.0);
                float th = -uTw[2 + k].w * (1.0 - s * s * (3.0 - 2.0 * s));
                vec3 ax = uTw[6 + k].xyz, E = uTw[4 + k].xyz;
                float c = cos(th), sn = sin(th);
                vec3 d = pi.xyz - E * pi.w;   // (turned by th about ax through E: Rodrigues' rotation, as the matrix was)
                pi.xyz = E * pi.w + d * c + cross(ax, d) * sn + ax * (dot(ax, d) * (1.0 - c));
                ni = ni * c + cross(ax, ni) * sn + ax * (dot(ax, ni) * (1.0 - c));
                twG[i] = uTw[2 + k].w * 6.0 * s * (1.0 - s) * uTw[4 + k].w;
            }
            sp += pi * aWeight[i];
            sn3 += ni * aWeight[i];
        }
        if (uTuck == 1) { sp = sp * (1.0 - pin) + p * pin; sn3 = sn3 * (1.0 - pin) + nrm * pin; }   // (hair rigs: bone 0 is the head)
        p = sp;
        nrm = sn3;
        if (uArmCut.xyz != vec3(0.0)) {   // (the arm's end: drawn in to its line over its last uArmEnd.w, rounded and
            vec3 an = uArmCut.xyz;           // darkening, to a point on the plane; past the plane, to that point)
            float e = dot(p.xyz, an) - uArmCut.w;
            float s = clamp(1.0 + e / uArmEnd.w, 0.0, 1.0);
            if (s > 0.0) {
                vec3 rel = p.xyz - uArmEnd.xyz;
                vec3 rad = rel - an * dot(rel, an);
                p.xyz = uArmEnd.xyz + an * min(e, 0.0) + rad * sqrt(max(1.0 - s * s, 0.0));
                nrm = normalize(mix(nrm, an, s));
                armShade = 1.0 - 0.9 * s;
            }
        }
        for (int k = 0; k < 2; ++k) {   // (CLASSIC's CUFF: the forearm's last few centimetres drawn in under the cuff,
            vec4 F0 = uArmFit[3 * k], F1 = uArmFit[3 * k + 1], F2 = uArmFit[3 * k + 2];   // so none of it comes
            if (F0.w <= 0.0) continue;                                                       // through, whatever its build)
            float w = 0.0;   // (only the forearm's own skin: a hand held against the body squeezes no body)
            for (int i = 0; i < 4; ++i) if (int(aBone[i]) == int(F2.x)) w += aWeight[i];
            vec3 rel = p.xyz - F0.xyz;
            float t = dot(rel, F1.xyz);   // (from the forearm's end toward the elbow)
            if (w <= 0.0 || t < F2.y - 0.025 || t > F1.w) continue;
            vec3 rad = rel - F1.xyz * t;
            float r = length(rad);
            // (the cuff inside: its band's front F0.w to its back F2.z, the cone narrowing into the hand ahead of the
            // band, opening again past the band toward the elbow, none at F1.w)
            float lim = mix(F0.w, F2.z, clamp((t - F2.y) / (0.019 - F2.y), 0.0, 1.0));
            if (t < F2.y) lim *= mix(1.0, 0.45, clamp((F2.y - t) / 0.025, 0.0, 1.0));
            float open = F1.w - 0.018;
            if (t > open) lim += (t - open) * 1.2;
            const float kk = 0.003;
            if (r > lim - kk && r > 1e-5) {
                float rn = lim - kk + kk * (1.0 - exp(-(r - lim + kk) / kk));
                p.xyz = F0.xyz + F1.xyz * t + rad * (mix(r, rn, clamp(w, 0.0, 1.0)) / r);
            }
        }
        if (uTwist == 1) {
            for (int i = 0; i < 4; ++i) {
                if (twG[i] != 0.0) {
                    int b = int(aBone[i]);
                    int k = b >= 5 ? b - 5 : b + 5;
                    vec3 ax = uTw[6 + k].xyz;
                    nrm -= aWeight[i] * twG[i] * ax * dot(cross(ax, p.xyz - uTw[4 + k].xyz), nrm);
                }
            }
        }
    }
#endif
    if (uSoftLine == 1) {   // SOFT LINES: square to the line and to the eye; and brought toward the eye by more than
        vec3 e = uEyeM - aPos;   // half its width, so the surface it runs along never cuts into it (its place on the
        float d = max(length(e), 1e-3);   // screen stays: only its depth changes)
        vec3 x = cross(aNrm, e);
        float xl = length(x);
        x = xl > 1e-4 * d ? x / xl : vec3(0.0);   // (looking straight along it: nothing to draw)
        float w = max(aUV1.x, uSoftMin * d);
        vSoftK = aUV1.x / w;
        p = vec4(aPos + x * ((aUV0.x - 0.5) * w) + e * ((0.5 * w + 0.01) / d), 1.0);
        nrm = e / d;
    }
#ifdef PA_INST
    vW = vec3(dot(iR0, p), dot(iR1, p), dot(iR2, p));
    gl_Position = uMVP * vec4(vW, 1.0);
    vN = vec3(dot(iR0.xyz, nrm), dot(iR1.xyz, nrm), dot(iR2.xyz, nrm));
    vITint = iTint;
#else
    gl_Position = uMVP * p;
    vW = (uModel * p).xyz;
    vN = mat3(uModel) * nrm;
#endif
    if (uUV == -1) {
        // The reflection proxy needs wall coordinates at the hex texture's full UV precision.
        vUV = abs(aNrm.x) > 0.5 ? vec2(vW.z, -vW.y)
            : abs(aNrm.z) > 0.5 ? vec2(vW.x, -vW.y) : vW.xz;
    } else vUV = (uUV == 1 ? aUV1 : aUV0) * uUVRect.xy + uUVRect.zw;
#ifdef PA_INST
    vUV += iUV;
#endif
    vCol = aCol;
#ifndef PA_LEAN
    vCol.r *= lidShade * armShade;   // (BLINKING: lidClose; YOUR FOREARMS IN YOUR CUFFS: its end)
#endif
}
)";

// Shader kinds approximate the original UE4 material families on mobile:
//  LIT        textured/tinted lit surface (props, avatars, tools)
//  COURTMASK  court walls: the "brawlCourt_00_lightmap" texture is a channel-packed mask
//             (G = baked ambient light, R/B = per-team glow regions), see the developers' research notes
//  ADDITIVE / TRANSLUCENT / UNLIT for VFX, glass and HUD
// CODE RAIN (code_rain.h): the cubes' hash (kRainVS)
#define PA_CODE_GLSL R"(
highp float codeHash(highp vec2 p) {   // (a cell's own number 0..1: floats only, highp, the same on every GPU we draw on)
    highp vec2 q = fract(floor(p) * vec2(0.1031, 0.1137) + vec2(0.371, 0.713));
    q += dot(q, q.yx + 19.19);
    return fract((q.x + 0.5) * q.y * 3.1);
}
)"

static const char* kFS = R"(#version 300 es
#ifdef PA_DISSOLVE
#extension GL_OES_sample_variables : enable
#endif
precision mediump float;
in vec3 vN;
in vec3 vW;
#ifdef PA_FLOORBAKE
uniform float uFloorBake;   // (THE FLOOR IN ONE PASS: 2 baking, 1 drawn from the bake; Renderer::floorBakeBegin)
#endif
// highp (2026-12-04, from astrobleem's PR #33): at half precision a coordinate past 2 lands only on 512ths, past 4 on
// 256ths. The end zones' hex grid (court_fx, open_hex: 512 x 886, u up to 4.1) came out saw-toothed, its lines stepping
// a texel or two, on the PC with an NVIDIA card and on chips that run mediump at half precision, as the Quest's does
in highp vec2 vUV;
in vec4 vCol;
#ifndef PA_LEAN
in vec3 vTint;
#endif
#ifdef PA_SH
#define uShader PA_SH
#else
uniform int uShader;
#endif
#ifdef PA_INST
flat in vec4 vITint;
#define uTint vITint
#else
uniform vec4 uTint;
#endif
uniform vec4 uEmissive;
uniform int uHasDiffuse;
uniform int uHasMask;
uniform sampler2D uDiffuse;
uniform sampler2D uMask;
uniform highp samplerCube uArenaCube;
uniform mediump samplerCube uEnvCube;   // (arenaEnvRough, made at start: Renderer::makeEnvCube; mip k: rough k / 10)
uniform float uArenaMaxLod;
uniform vec4 uTeam0;
uniform vec4 uTeam1;
uniform vec3 uEye;
uniform vec3 uLightDir;
uniform int uVColFade;
uniform int uVColTint;   // (UI BATCH: the vertex's colour on its texel)
uniform vec2 uUVOff;
uniform float uErode;
uniform vec4 uRim;
uniform int uPattern;
uniform sampler2D uPatternTex;
uniform vec4 uPatCol;
uniform vec4 uPatGlow;
uniform int uDesign;
uniform vec4 uDesCol;
uniform vec4 uDesGlow;
uniform int uChar;        // avatar parts: character lighting (charLight: physically based, by the palette's gloss)
uniform vec4 uFab;        // the cloth (kFabric): its weave's repeats across the UV, its contrast, the least roughness, the sheen
uniform int uCloth;       // garment fabric: knit texture and sheen instead of a glossy highlight
uniform highp int uSkin;    // avatar skin (channel CH_SKIN): light scattered under it, its own reflectance
uniform highp int uHair;    // avatar hair (channel CH_HAIR): darker by the scalp (charTint)
uniform highp int uEyeball; // an eyeball (Material::eye): wet, shaded by its lids (charTint; the lids close: lidClose)
// EYE COLOR (0.3.28): the iris in this colour (a 1: chosen; 0: the face's own). Both eye textures (quaternius_eye_brown,
// tessa_iris) have it in the same place: a ring about uv (0.497, 0.497), the pupil to 0.035, the white from 0.10. Each
// texel keeps its own light and dark against the ring's average (a coarse mip inside it), so the fibres stay
uniform vec4 uEyeCol;
#ifdef PA_AVLIGHT   // AVATAR LIGHT (Renderer::setAvatarLight): the avatars in 0.3.28's lighting (the 0.3.27 one) and with no
const int uCharPBR = 0;   // blinking (uLidS below), a program of their own for a PICO that can't hold 72 (the owner, 2026-12-11)
#else
uniform int uCharPBR;       // PHYSICALLY BASED CHARACTERS on (Renderer::setCharacterLighting); off: the 0.3.27 lighting
#endif
// BLINKING: an eyeball, as its lids close, the lid's skin from the top down, so what shows round the closing lid is
// lid (its corners and rim too) and shut, the eye is all lid with a clean line where it meets the lower lid. uLidY
// (kLids, the face's own) across the eye as kVS's uLidG: how high the opening reaches seen from the front, its top
// and its bottom (in the eyeball's radii); uLidS the lid's colour and how far shut (DrawParams::blink; 0: open)
#ifndef PA_LEAN
in vec3 vLidP;
uniform highp float uLidY[24];
#ifdef PA_AVLIGHT
const vec4 uLidS = vec4(0.0);
#else
uniform vec4 uLidS;
#endif
uniform vec4 uLidUV;        // (a painted skin: xy where the lid is on it, z 1; w 1: the skin in the 0.3.27 lighting)
uniform sampler2D uLidTex;  // (that skin's texture)
float lidCover() {
    if (uLidS.a <= 0.0 || vLidP.z >= 0.0) return 0.0;
    float f = clamp((vLidP.x + 1.0) * 5.5, 0.0, 10.999);
    int i = int(f);
    float k = f - float(i);
    float top = mix(uLidY[i], uLidY[i + 1], k), bottom = mix(uLidY[12 + i], uLidY[13 + i], k);
    float edge = mix(top, bottom - 0.05, uLidS.a);   // (shut: a little past the lower lid's rim, behind it)
    float aa = max(fwidth(vLidP.y), 0.01);
    return smoothstep(edge - aa, edge + aa, vLidP.y);
}
uniform sampler2D uFabric;
uniform highp int uDecals;   // (highp: the vertex shader's int precision, or the two stages won't link)
uniform sampler2D uDecalTex;
uniform vec4 uPatch;
in vec3 vDec0;
in vec3 vDec1;
in vec2 vDecN;
in highp vec4 vBind;
uniform highp vec4 uRain;   // CODE RAIN (DrawParams::rain): the part's end (bind-space height), -, the time, the strength
uniform vec4 uRainC;        // (the avatar's glow, its seed)
)" PA_CODE_GLSL R"(
// CODE RAIN, micro-pixel dust (the owner, 2026-12-15, her picture: "Micro-Pixel / Voxel Dust Disintegration"): where
// a leg ends it breaks into tiny glowing pixels, 5 mm on every part (a 3D grid), in the avatar's glow: on the leg, a ragged bright strip
// of them along the end (its top edge wandering 0.6 to 2 cm up, slowly) and loose specks a few centimetres above it,
// fewer the higher; under the end (the legs' glowing fade) only specks, thinning out downward, nothing between them.
// No text, no trails. Nothing discarded (a headset's programs never discard: the Adreno's early depth test)
#endif
#ifndef PA_LEAN
// CODE RAIN's dissolve (the owner, 2026-12-15: "build the dissolve with fewer particles"; her research on how the
// original fades its avatars): the last kDisBand of a leg see-through in a moving noise, by coverage: each pixel keeps
// as many of its MSAA samples as the noise leaves it (alpha to coverage, Renderer::draw: on for these draws only), so
// the leg thins out in steps, smoky, instead of a cut; a faint glow at the edge. Our own noise, on the avatar's own
// body (bind space, so it moves with it), drifting down
const highp float kDisBand = 0.10;   // (m above where the leg ends: the original's 10 cm band)
float disNoise1(highp vec3 p) {     // (value noise, smooth, 0..1; codeHash floors: whole-number corners)
    highp vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = codeHash(vec2(i.x + i.z * 113.0, i.y)), b = codeHash(vec2(i.x + 1.0 + i.z * 113.0, i.y));
    float c = codeHash(vec2(i.x + i.z * 113.0, i.y + 1.0)), d = codeHash(vec2(i.x + 1.0 + i.z * 113.0, i.y + 1.0));
    float e = codeHash(vec2(i.x + (i.z + 1.0) * 113.0, i.y)), g = codeHash(vec2(i.x + 1.0 + (i.z + 1.0) * 113.0, i.y));
    float h = codeHash(vec2(i.x + (i.z + 1.0) * 113.0, i.y + 1.0)), k = codeHash(vec2(i.x + 1.0 + (i.z + 1.0) * 113.0, i.y + 1.0));
    return mix(mix(mix(a, b, f.x), mix(c, d, f.x), f.y), mix(mix(e, g, f.x), mix(h, k, f.x), f.y), f.z);
}
// how much of this point is left (1 whole, 0 gone), and the edge's glow (0..1). As the owner's research found the
// original does it: heights on the body (b, bind space), the noise laid out in the world (w) so it flows through the legs
// as they move, about 10 cm across and drifting down 15 cm/s, moving the line up to about 3 cm; up-facing parts kept
// about 3 cm lower; the line a little lower away from the middle (0.05 of the way out); the glow faint (a tenth, cubed)
vec2 dissolveAt(highp vec3 b, highp vec3 w, float upFacing, highp float time) {
    highp float above = b.y - float(uRain.x);
    if (above > kDisBand + 0.04) return vec2(1.0, 0.0);
    highp vec3 q = vec3(w.x, w.y + time * 0.15, w.z) / 0.10;
    float n = 0.65 * disNoise1(q) + 0.35 * disNoise1(q * 2.3 + 7.1);
    float m = (float(above) + 0.05 * abs(float(b.x))) / kDisBand + 1.0 * (n - 0.5) + 0.3 * max(upFacing, 0.0);
    float cov = clamp((m - 0.3) / 0.7, 0.0, 1.0);
    return vec2(cov, pow(1.0 - cov, 3.0) * step(0.001, cov));
}
float gCover = 1.0;   // (the dissolve's coverage for this pixel: oColor.a at the end)
#endif
in float vSoftK;   // (SOFT LINES: their light, cut where they are drawn wider than they are)
out vec4 oColor;
#ifndef PA_LEAN
vec3 printed(vec3 alb, vec3 d, float facing, inout float cover) {   // a print (uDecalTex) where this point lies in its
    if (facing <= 0.0 || abs(d.x) > 0.5 || abs(d.y) > 0.5 || abs(d.z) > 0.5) return alb;   // box, facing out
    vec4 t = texture(uDecalTex, vec2(d.x + 0.5, 0.5 - d.y));
    if (uPatch.a > 0.0) {   // (A TEAM'S PATCH: its art has a ground of its own, which lay on a shirt as a black box, or on
        // a black one as a faint square; the owner's pictures, 2026-12-24. Heights: 1 = the print's)
        vec2 q = abs(vec2(d.x * 1.5, d.y)) - vec2(0.75 - 0.15, 0.5 - 0.15);
        float e = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - 0.15;   // (0 at the edge, less inside)
        t.rgb = mix(t.rgb, uPatch.rgb, smoothstep(-0.075, -0.055, e));
        t.a *= 1.0 - smoothstep(-0.015, 0.0, e);
    }
    cover = max(cover, t.a);
    return mix(alb, t.rgb, t.a);
}
// COUNTRY KIT (MY OUTFIT): how much of a print lies over this point. Under one a suit's own glow gives way to it (its
// glowing lines and its pulses), as the jersey has none there
float printCover() {
    float a = 0.0;
    vec3 x = vec3(0.0);
    if (uDecals > 0) x = printed(x, vDec0, vDecN.x, a);
    if (uDecals > 1) x = printed(x, vDec1, vDecN.y, a);
    return a;
}
#endif
// The mip chain is prefiltered in linear radiance for perceptual roughness 0..1.
vec3 bakedArenaSpec(vec3 direction, float roughness) {
    return textureLod(uArenaCube, direction, roughness * uArenaMaxLod).rgb;
}
// Stand-in for reflections of the arena: dark below, the bright band of stadium light slats around the horizon,
// cool ceiling glow above.
vec3 arenaEnv(vec3 r) {
    // dark arena with discrete bright light columns around the horizon (the slat galleries) and a dim ceiling
    float band = exp(-((r.y - 0.10) / 0.09) * ((r.y - 0.10) / 0.09));
    float cols = pow(max(0.5 + 0.5 * sin(atan(r.z, r.x) * 26.0), 0.0), 6.0);
    vec3 c = mix(vec3(0.004, 0.006, 0.012), vec3(0.04, 0.055, 0.08), smoothstep(-0.2, 1.0, r.y));
    float sides = smoothstep(0.35, 0.85, abs(r.z));   // the galleries run along the long sides (app z)
    return c + vec3(0.42, 0.47, 0.55) * band * sides * (0.15 + 0.85 * cols);
}
// PHYSICALLY BASED CHARACTERS (0.3.28): the avatars lit as skin, cloth and plastic under the arena's lights instead of
// by a light carried by the viewer (the old fill from the eye lit every face from the front: the cartoon look).
// The palette's gloss (tools/blender/palette.py, emissive.a; matte < 0) as a GGX roughness: skin 0.05 -> 0.45,
// suits 0.10 -> 0.41, armour 0.45 -> 0.25, visor 1.0 -> 0.10, cloth -0.6 -> 0.79, hair -0.85 -> 0.89
#ifndef PA_LEAN
float charRough(float gloss) {
    return gloss < 0.0 ? 0.55 + 0.4 * min(-gloss, 1.0) : mix(0.55, 0.10, sqrt(clamp(gloss, 0.0, 1.0)));
}
#endif
// arenaEnv as a rough surface reflects it: the slat band spread wider (as bright in all), its columns averaged out
vec3 arenaEnvRough(vec3 r, float rough) {
    float w = 0.09 + 0.55 * rough * rough;
    float x = (r.y - 0.10) / w;
    float band = (0.09 / w) / (1.0 + x * x * (1.0 + 0.5 * x * x));   // (exp(-x^2), near enough, without the exp)
    float cols = 0.23;   // (the columns blur out on all but the glossy: visors, armour. rough is the material's, so a
    if (rough < 0.3) {   //  whole draw takes the same branch)
        float q = 0.5 + 0.5 * sin(atan(r.z, r.x) * 26.0);
        q *= q;
        cols = mix(q * q * q, 0.23, smoothstep(0.15, 0.3, rough));
    }
    vec3 c = mix(vec3(0.004, 0.006, 0.012), vec3(0.04, 0.055, 0.08), smoothstep(-0.2 - rough, 1.0, r.y));
    float sides = smoothstep(0.35 - 0.3 * rough, 0.85, abs(r.z));
    return c + vec3(0.42, 0.47, 0.55) * band * sides * (0.15 + 0.85 * cols);
}
#ifndef PA_LEAN
// the light falling on a surface facing n from the arena itself (the old fill came from the viewer): the dim ceiling
// and floor, and the bright galleries all round the horizon, brightest along the long sides (z)
vec3 arenaIrr(vec3 n) {
    float hx = (n.y - 0.05) / 0.75;
    float horizon = 1.0 / (1.0 + hx * hx * (1.0 + 0.5 * hx * hx));   // (exp(-x^2), near enough)
    float sides = 0.65 + 0.35 * smoothstep(0.0, 0.9, abs(n.z));
    return vec3(0.05 + 0.10 * (0.5 + 0.5 * n.y)) + vec3(0.24, 0.253, 0.28) * horizon * sides;
}
// an avatar part: alb its colour (baked occlusion ao in it already), skin: light scattered under the skin, eye: the
// wet cornea (a tight highlight, the arena's lights in it)
vec3 charLight(vec3 alb, vec3 n, vec3 v, float ao, float gloss, int cloth, int skin, int eye) {
    float rough = charRough(gloss);
    if (cloth == 1) rough = max(rough, uFab.z);
    if (skin == 1) rough = max(rough, 0.42);
    if (eye == 1) rough = 0.07;
    // specular anti-aliasing (Tokuyoshi & Kaplanyan): roughness widened where the normal changes fast across a pixel,
    // or thin rims and visors sparkle in the headset (MSAA does not reach a highlight inside a triangle). Only the
    // glossy need it (rough comes from the material, so the whole draw takes the same branch)
    float r2 = rough * rough;
    float a2 = r2 * r2;
    if (rough < 0.35) { vec3 dx = dFdx(n), dy = dFdy(n); a2 += min(0.5 * (dot(dx, dx) + dot(dy, dy)), 0.18); }
    a2 = clamp(a2, 0.002, 1.0);
    vec3 l = -uLightDir;
    vec3 h = normalize(v + l);
    float nlRaw = dot(n, l), nl = max(nlRaw, 0.0), nv = max(dot(n, v), 1e-3);
    float nh = max(dot(n, h), 0.0), vh = max(dot(v, h), 0.0);
    // reflectance head on: plastic, cloth and hair 4 %, skin 2.8 %, the glossiest (visors' mirror coat, trim) up to 50 %
    float f0 = skin == 1 ? 0.028 : eye == 1 ? 0.025 : 0.04 + 0.46 * smoothstep(0.5, 1.0, max(gloss, 0.0));
    const float KEY = 0.80;   // the key light (uLightDir): stronger than the old key, the fill it replaced was the viewer's
    // the key's highlight: GGX, Schlick's Fresnel, Smith-Schlick visibility (k = alpha / 2). 1 - nh^2 as |n x h|^2
    // (Filament): this shader is mediump, and at half precision 1 - nh * nh is lost near the peak (visors banded)
    vec3 nxh = cross(n, h);
    float d = dot(nxh, nxh) + nh * nh * a2;
    float k = 0.5 * sqrt(a2);
    float spec = a2 / (3.14159 * d * d) * 0.25 / ((nl * (1.0 - k) + k) * (nv * (1.0 - k) + k));
    float fv = 1.0 - vh, fv2 = fv * fv;
    spec = min(spec * (f0 + (1.0 - f0) * fv2 * fv2 * fv), 24.0) * nl * KEY * 3.14159;
    // the arena reflected, by roughness (Karis's fit of the split-sum lookup for mobile), dimmed in creases
    vec4 rr = rough * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
    float a004 = min(rr.x * rr.x, exp2(-9.28 * nv)) * rr.x + rr.y;
    vec2 ab = vec2(-1.04, 1.04) * a004 + rr.zw;
    vec3 env = arenaEnvRough(reflect(-v, n), rough) * (f0 * ab.x + ab.y) * ao;
    // the key wrapped a little (the arena's lights are wide, not a point; normalised, so no brighter); skin wraps red
    // furthest, green less, blue least: most of what tells skin from painted plastic
    vec3 w = skin == 1 ? vec3(0.55, 0.32, 0.25) : vec3(0.25);
    vec3 key = clamp((vec3(nlRaw) + w) / ((1.0 + w) * (1.0 + w)), 0.0, 1.0);
    vec3 amb = arenaIrr(n) * (skin == 1 ? vec3(1.10, 0.97, 0.92) : vec3(1.0));   // skin: its shadows warm, not grey
    vec3 diff = alb * (1.0 - f0) * (amb + KEY * key);
    float e1 = 1.0 - nv;
    if (cloth == 1) diff += alb * uFab.w * e1 * e1 * e1 * amb;   // fibres catching the light edge-on
    return diff + spec + env;
}
#endif
)"   // (kFS goes on: in pieces, as MSVC takes at most 16380 characters in one literal, C2026)
R"(// Pixel coverage of a neon tube thinner than a texel in the capture. The distance
// and pixel footprint are measured on the proxy wall, in metres.
float tubeCoverage(highp float distance, float radius, highp float pixel) {
    highp float halfPixel = max(0.0001, pixel) * 0.5;
    return clamp((min(halfPixel, radius - distance) - max(-halfPixel, -radius - distance))
                 / (2.0 * halfPixel), 0.0, 1.0);
}
// (a pixel that adds nothing: in the additive draws only, uShader 2 and 6, drawn ONE + ONE with no depth written, so
// nothing is what discarding it gave; but a program that can discard isn't tested for depth early on the Adreno, every
// draw it makes, the players' too. Black to the end of main(), after the reflection's fade and the grade; the PICO
// session's find, 2026-12-12)
)"   // (and on: C2026, as above)
R"(bool gNothing = false;
void shade() {
    if (uShader == 6) {
        // The exit face of the upside-down box is the reflected ray's wall hit. Its interpolated
        // position supplies local parallax and its depth lets a nearer mirrored player occlude it.
        // (the derivatives below taken before the early out (a discard until 2026-12-12): after it a 2x2 block's left
        // pixels need not run on, and along the reflection's edge the hexes' mip level and the rails' widths would be
        // anyone's guess, the code review, 2026-12-05)
        bool back = abs(vN.x) > 0.5;
        bool side = abs(vN.z) > 0.5;
        highp float along = back ? 2.48 - sign(vW.x) * vUV.x
            : 2.355 - sign(vW.z) * (vUV.x - sign(vUV.x) * 7.125);
        highp vec2 hexUV = vec2(along / 1.2, 1.0 - (vUV.y - 0.02) / 2.078461);
        highp vec2 dx = dFdx(hexUV), dy = dFdy(hexUV);
        highp vec2 pixel = max(fwidth(vUV), vec2(0.0002));
        vec3 eyeRay = vW - uEye;
        vec2 onFloor = uEye.xz + eyeRay.xz * (uEye.y / -eyeRay.y);
        if (any(greaterThan(abs(onFloor), vec2(9.5, 2.5)))) { gNothing = true; oColor = vec4(0.0); return; }
        vec3 direction = vec3(vW.x, -vW.y - 1.6, vW.z);
        float nv = abs(normalize(eyeRay).y);
        float F = 0.04 + 0.96 * pow(max(1.0 - nv, 0.0), 5.0);
        vec3 light = bakedArenaSpec(direction, 0.08) * (0.42 * F);
        // The camera sees the emissive panels, while the physics bake treats their hex decals as
        // transparent. Sample the same open_hex texture as those decals at their true wall hit.
        if ((back || side) && along > 0.0 && along < (back ? 4.96 : 4.71)
            && vUV.y > 0.02 && vUV.y < 3.98) {
            vec3 team = vW.x < 0.0 ? vec3(0.1, 0.7, 1.0) : vec3(1.0, 0.4, 0.1);
            light += team * (back ? 0.042 : 0.12) * textureGrad(uDiffuse, hexUV, dx, dy).rgb;
        }
        // Resolve the thin court uprights and inset end portal at screen resolution. The
        // 16 mm uprights on the far wall occupy a fraction of a capture texel (pixel: above).
        float rail = 0.0;
        if (side) {
            highp float ribX = floor(vUV.x / 2.375 + 0.5) * 2.375;
            float radius = abs(abs(ribX) - 4.75) < 0.01 || abs(ribX) > 9.4 ? 0.016 : 0.008;
            rail = tubeCoverage(abs(vUV.x - ribX), radius, pixel.x);
            if (abs(vUV.x) < 4.75)
                rail = max(rail, tubeCoverage(abs(vUV.y - 1.1), 0.006, pixel.y));
        } else if (back) {
            if (vUV.y > 0.45 && vUV.y < 3.7)
                rail = tubeCoverage(abs(abs(vUV.x) - 2.2), 0.006, pixel.x);
            if (abs(vUV.x) < 2.2)
                rail = max(rail, tubeCoverage(min(abs(vUV.y - 0.45), abs(vUV.y - 3.7)), 0.006, pixel.y));
        }
        vec3 core = abs(vW.x) < 4.74 ? vec3(0.80, 0.95, 1.0)
            : (vW.x < 0.0 ? vec3(0.45, 0.88, 1.0) : vec3(1.0, 0.62, 0.35));
        light = max(light, core * (0.30 * rail));
        oColor = vec4(light * uTint.rgb, 0.0);
        return;
    }
    vec3 n = normalize(vN);
    if (!gl_FrontFacing) n = -n;
    vec4 base = uTint;
    if (uHasDiffuse == 1) base *= texture(uDiffuse, vUV);
    if (uVColTint == 1) base *= vCol;
    if (uShader == 5) {
#ifdef PA_FLOORBAKE
        // THE FLOOR IN ONE PASS, baking: each layer's light (halved: the bake keeps to 1), and in alpha its gloss (x4), for
        // the blending to weigh as it weighed the layers (Renderer::draw: their own alpha as a constant, in both)
        if (uFloorBake > 1.5) { oColor = vec4(base.rgb * 0.5, uEmissive.a * 4.0); return; }
#endif
        vec3 v = normalize(uEye - vW);
        vec3 r = reflect(-v, n);
        float fres = pow(max(1.0 - max(dot(n, v), 0.0), 0.0), 5.0);
        vec3 F = uEmissive.rgb + (vec3(1.0) - uEmissive.rgb) * fres * 0.6;
        // (the arena's lights in a polished frame, widened where the surface turns faster than a pixel, as charLight's
        // specular anti-aliasing: on the roof's curved frame their band was a line a pixel wide that popped, the owner,
        // 2026-12-05, on MOJO: "the light bar". Flat, as before: arenaEnvRough at 0 is arenaEnv. Looked up, not worked
        // out: arenaEnvRough made into uEnvCube at the start, as the stadium's every pixel had it, 0.3.30, the PICO 4)
        vec3 ndx = dFdx(n), ndy = dFdy(n);
        float nvar = min(0.5 * (dot(ndx, ndx) + dot(ndy, ndy)), 0.18);
#ifdef PA_ENVMATH   // (GPU PROFILE "lean": worked out, as before, to time the cube against)
        oColor = vec4(base.rgb + arenaEnvRough(r, sqrt(sqrt(nvar))) * F * uEmissive.a, base.a);
#else
        oColor = vec4(base.rgb + textureLod(uEnvCube, r, sqrt(sqrt(nvar)) * 10.0).rgb * F * uEmissive.a, base.a);
#endif
#ifdef PA_FLOORBAKE
        // ... and drawn from the bake: its light, and the arena's lights in it weighed by the layers' gloss as they were
        // weighed. Every layer lay flat and faced up (a back face's normal turned to the eye), so each had this same
        // reflection, at the same angle; the tiles' bevelled edges, a centimetre, are taken as flat
        oColor = vec4(base.rgb * 2.0 + textureLod(uEnvCube, r, 0.0).rgb * F * base.a * 0.25, 1.0);
#endif
        return;
    }
    if (uShader == 1) {
        // court layers: albedo baked (sqrt-encoded) into vCol; G = baked light, R/B = team glow; emissive.a = metallic
        vec4 m;
        if (uHasMask == 1) m = texture(uMask, vUV);
        else {   // open assets: baked AO in vertex alpha, team glow from the end zones (|x| 4.6 .. 9.5 m, inside the court)
            float inside = step(abs(vW.z), 2.7) * step(abs(vW.x), 9.7) * step(vW.y, 4.2);
            inside *= abs(vW.x) > 9.4 ? 0.35 : 1.0;   // back walls stay dark, only a hint of team colour
            m = vec4(clamp((-vW.x - 4.6) / 4.9, 0.0, 1.0) * inside, vCol.a, clamp((vW.x - 4.6) / 4.9, 0.0, 1.0) * inside, 1.0);
        }
        vec3 alb = base.rgb * vCol.rgb * vCol.rgb;
        float metal = clamp(uEmissive.a, 0.0, 1.0);
        vec3 v = normalize(uEye - vW);
        vec3 r = reflect(-v, n);
        // cheap stand-in for the dark stadium reflection: deep navy below, cool steel blue toward the ceiling lights
        vec3 env = mix(vec3(0.010, 0.014, 0.026), vec3(0.16, 0.24, 0.34), smoothstep(-0.2, 0.9, r.y));
        float fres = 0.04 + 0.96 * pow(max(1.0 - max(dot(n, v), 0.0), 0.0), 5.0);
        vec3 spec = env * mix(vec3(0.04 + fres * 0.3), alb * 1.1 + 0.03, metal);
        vec3 diff = alb * (1.0 - 0.85 * metal) * (0.05 + 0.85 * m.g * m.g);
        vec3 glow = (uTeam0.rgb * m.r * m.r * uTeam0.a + uTeam1.rgb * m.b * m.b * uTeam1.a) * 0.30;
        oColor = vec4(diff + spec + glow + uEmissive.rgb, base.a);
    } else if (uShader == 2) {
        // additive; uErode > 0 dissolves the texture (FadeSubtractMask): only texels brighter than uErode survive
#ifndef PA_LEAN
        // (a suit's pulses under a print: nothing drawn, main() zeroing it. No early return: the texture read below takes
        // its derivatives from the pixel's neighbours, and a neighbour that had returned left them undefined along a
        // print's edge; the code review, 2026-12-12)
        if (uDecals > 0 && printCover() > 0.5) gNothing = true;
#endif
        vec4 tx = uHasDiffuse == 1 ? texture(uDiffuse, vUV + uUVOff) : vec4(1.0);
        float k = 1.0;
#ifndef PA_LEAN
        if (uRain.w > 0.0 && vBind.w > 0.5 && vBind.y < uRain.x + 0.003) k = 1.0 - uRain.w;   // (CODE RAIN: the dissolve instead)
#endif
        if (uErode > 0.0) {
            float lum = max(tx.r, max(tx.g, tx.b));
            k = clamp((lum - uErode) / max(1e-3, 1.0 - uErode), 0.0, 1.0) / max(lum, 1e-3);
        }
        vec3 own = uVColTint == 1 ? vCol.rgb : vec3(1.0);   // (GLOW BATCH: each sprite's colour, in its vertices)
        oColor = vec4(uTint.rgb * own * tx.rgb * (k * uTint.a * vSoftK) + uEmissive.rgb, 1.0);
    } else if (uShader == 3) {
        float f = uVColFade == 1 ? vCol.a : 1.0;
        if (uVColFade == 1) f *= sin(3.14159 * clamp(vUV.x, 0.0, 1.0));   // ribbons: feathered edges across the width
        oColor = vec4((base.rgb + uEmissive.rgb) * f, base.a * f);
    } else {
        vec3 alb = base.rgb, glowAdd = vec3(0.0);
#ifdef PA_LEAN   // (the arena's lit surfaces: no design, pattern, print, eye, lid, character lighting or rim; those
        alb *= vCol.r;   //  draws take the full program, Renderer::draw)
        float gloss = uEmissive.a;
#else
        if (uDesign == 1) {   // garment design (mask texture): R trim colour, G glowing lines, B white accents
            vec4 dm = texture(uMask, vUV);
            alb = mix(alb, uDesCol.rgb, dm.r);
            alb = mix(alb, vec3(0.80), dm.b);
            glowAdd += uDesGlow.rgb * dm.g;
        }
        alb *= vCol.r;   // baked ambient occlusion (1 on models without it)
        if (uPattern == 1) {   // avatar suit pattern: R = secondary colour regions, G = glowing lines
            vec4 pt = texture(uPatternTex, vUV);
            alb = mix(alb, uPatCol.rgb, pt.r);
            glowAdd += uPatGlow.rgb * pt.g;
        }
        if (uDecals > 0) {   // NATIONS: the flags printed on the garment (lit and knit like the rest of it), over its glow
            float cover = 0.0;
            alb = printed(alb, vDec0, vDecN.x, cover);
            if (uDecals > 1) alb = printed(alb, vDec1, vDecN.y, cover);
            glowAdd *= 1.0 - cover;
        }
        if (uEyeball == 1 && uEyeCol.a > 0.5 && uHasDiffuse == 1) {   // EYE COLOR
            float r = length(vUV - vec2(0.497, 0.497));
            float avg = max(dot(textureLod(uDiffuse, vec2(0.562, 0.497), 3.0).rgb, vec3(0.299, 0.587, 0.114)), 1e-3);
            float k = dot(alb, vec3(0.299, 0.587, 0.114)) / avg;
            float w = smoothstep(0.032, 0.044, r) * (1.0 - smoothstep(0.092, 0.104, r)) * (1.0 - smoothstep(1.8, 2.6, k));
            alb = mix(alb, uEyeCol.rgb * clamp(k, 0.45, 1.7), w);
        }
        if (uChar == 1 && (uHasDiffuse == 0 || uEyeball == 1)) alb *= vTint;   // SKIN AND EYES (charTint)
        float lid = uEyeball == 1 ? lidCover() : 0.0;   // BLINKING: the eyeball, closing, lid
        if (lid > 0.0) alb = mix(alb, uLidS.rgb * (uLidUV.z > 0.5 ? textureLod(uLidTex, uLidUV.xy, 3.0).rgb : vec3(1.0)), lid);
        // (shut, the cover's outer part showed beside the liner's wing as a pale patch, the owner, 2026-11-30: dark there,
        // as the liner and the crease's shadow are; under the closed lid the rest of it is never seen)
        if (lid > 0.0) alb *= 1.0 - 0.95 * lid * uLidS.a * smoothstep(0.25, 0.55, vLidP.x);
        float gloss = lid > 0.5 ? 0.0 : uEmissive.a;
#endif
        float hemi = 0.5 + 0.5 * n.y;
        float ndl = max(dot(n, -uLightDir), 0.0);
        vec3 v = normalize(uEye - vW);
        vec3 h = normalize(v - uLightDir);
        float nv = max(dot(n, v), 0.0);
        // negative gloss: matte (hair, cloth); past -1 (to -4/3) the rim light below fades out too, for cloth in shade
        // (the HOPLITE CUIRASS's lining under the armholes: lit edge-on in the team's colour it was a pale sheet under a
        // raised arm, the owner, 2026-12-03)
        float matte = gloss < 0.0 ? -gloss : 0.0;
        float spec = pow(max(dot(n, h), 0.0), 32.0) * 0.25 * max(1.0 - matte, 0.0);
        vec3 c = alb * (0.10 + 0.18 * hemi + 0.80 * ndl) + spec + uEmissive.rgb + glowAdd;
#ifdef PA_LEAN
#ifndef PA_NOGLOSS   // (a draw with no gloss (uEmissive.a <= 0) takes the program without it: half the registers)
        if (gloss > 0.0) {
            float fres = 0.04 + 0.96 * pow(max(1.0 - nv, 0.0), 5.0);
            c += arenaEnv(reflect(-v, n)) * (0.25 + fres) * (gloss * 1.5) + pow(max(dot(n, h), 0.0), 96.0) * gloss * 0.8;
        }
#endif
#else
        if (uChar == 1 && uCharPBR == 1 && !(lid > 0.5 && uLidUV.w > 0.5)) {   // PHYSICALLY BASED CHARACTERS (charLight)
            if (uCloth == 1) alb *= 1.0 + uFab.y * (texture(uFabric, vUV * uFab.x).r - 0.5);
            c = charLight(alb, n, v, vCol.r, gloss, uCloth, lid > 0.5 ? 1 : uSkin, lid > 0.5 ? 0 : uEyeball) + uEmissive.rgb + glowAdd;
        } else if (uChar == 1) {   // (the 0.3.27 character lighting: a wrapped key and a fill from the viewer)
            float wrap = clamp((dot(n, -uLightDir) + 0.5) / 1.5, 0.0, 1.0);
            float fill = max(dot(n, v), 0.0);
            float diff = 0.10 + 0.12 * hemi + 0.42 * wrap + 0.36 * fill;
            if (uCloth == 1) {
                alb *= 1.0 + uFab.y * (texture(uFabric, vUV * uFab.x).r - 0.5);
                float sheen = pow(max(1.0 - nv, 0.0), 3.0) * uFab.w / 0.30;
                c = alb * (diff + 0.45 * sheen) + vec3(0.025) * sheen + uEmissive.rgb + glowAdd;
            } else {
                c = alb * diff + spec + uEmissive.rgb + glowAdd;
            }
        }
        if ((uChar == 0 || uCharPBR == 0) && gloss > 0.0 && uCloth == 0) {   // gloss: the arena's lights reflected in polished props
            float fres = 0.04 + 0.96 * pow(max(1.0 - nv, 0.0), 5.0);
            c += arenaEnv(reflect(-v, n)) * (0.25 + fres) * (gloss * 1.5) + pow(max(dot(n, h), 0.0), 96.0) * gloss * 0.8;
        }
        // team-colour rim light (avatars). On skin, only on the outline it is for (THE RIM LIGHT ON A FACE, 0.3.29: a
        // bright line between the lips in the team's colour, on every face, the owner, 2026-12-04): vCol.g, the share
        // loadModel works out for a head's skin (none in the face's folds; 1 on other skin), and never into a crease (the
        // baked occlusion, vCol.r: the inside of the lips 0.42 to 0.53, the outline 0.8 and over; only the heads have it).
        // And none on skin that faces down (issue #37, 0.3.33: under the jaw and chin, edge-on from in front, the rim drew
        // a bright V in the team's colour below the face, and lit the nose's tip and nostrils): it fades out as the
        // surface turns from level (n.y -0.15) to facing down (-0.55); the outline round the cheeks and jaw stays.
        // Nothing but skin takes it (issue #37, the owner, 2026-12-19: from before/after pictures, "ones on the right look
        // better", none on garment fabric; then on MOJO, "i still saw the glow in the characters": ECHO SUIT LIVE's collar
        // band and the CIRCUIT SHORTS' waistband, materials not marked as fabric, kept a cyan edge): no rim on any suit,
        // lower body, hair or headgear material. The team colour stays where the outfit lights itself (the CIRCUIT
        // strips set to TEAM, glow channels: emissive, not the rim), and the skin's outline round the cheeks and jaw
        // Nor on the neck or below (the owner on MOJO, 2026-12-19: "a little bit more on the neck": its sides edge-on
        // drew a pale line down to the collar): skin above the chin only (the part's bind height, vBind.y, the heads'
        // chin about 0.12 m), so the face keeps its outline and the neck, chest and arms take none
        float rimOcc = uSkin == 1 ? smoothstep(0.55, 0.9, vCol.r) * vCol.g * smoothstep(-0.55, -0.15, n.y) * smoothstep(0.11, 0.14, vBind.y) : 0.0;
        c += uRim.rgb * (uRim.a * pow(max(1.0 - nv, 0.0), 2.5) * max(1.0 - 0.75 * matte, 0.0) * rimOcc);
        if (uRain.w > 0.0 && vBind.w > 0.5) {   // (CODE RAIN: the leg's end dissolving)
            vec2 dg = dissolveAt(vBind.xyz, vW, n.y, float(uRain.z));
            gCover = mix(1.0, dg.x, uRain.w);
            c += uRainC.rgb * (0.1 * dg.y * uRain.w);
        }
#endif
        oColor = vec4(c, base.a);
    }
}
// COLOR GRADING (GRAPHICS, 0.3.22): the post-processing review's filmic grade (a filmic curve, Narkowicz's fit of ACES at
// 1.35 exposure, then 12% more saturation), here at the end of each surface's shading instead of a pass over the
// frame. Glows (additive) get the saturation only: the curve is for a whole surface, not light added on top. Menus,
// text and screens (unlit) stay as they are
uniform float uGrade;
uniform vec2 uGradeK;   // (exposure, saturation)
)"   // (and on: C2026, as above)
R"(// PASSTHROUGH: PORTAL (DrawParams::portal; w 0: off) and the things that stay solid (uSolidA 1, Renderer::setKeeper)
uniform vec4 uPortal;
uniform vec4 uPortalWin;   // (its window: DrawParams::portalWin; w 0 none)
uniform float uSolidA;
// FLOOR REFLECTIONS (0.3.27, the owner: the court under the floor "breaks my immersion"): the mirrored court fades
// the deeper it is under the floor (a glossy floor shows what stands on it, not the roof) and looking down (a floor
// reflects most at a grazing look); x the depth scale (m), y what is left looking straight down; x 0: as it was
uniform vec2 uRefl;
// THE CUTAWAY (Renderer::setCut): the walls between a preset camera and the court left out, their floor edge kept
uniform int uCutN;
uniform vec4 uCut[4];
uniform vec3 uCutY;   // (y0, sign, half-width)
uniform vec4 uRoof;   // (its height, its footprint's half-length (or apothem) and half-width, footprint: 1 a box, 2 a square
                      // turned 45 degrees, 3 an octagon; 0 no roof)
void main() {
#ifndef PA_NOCUT   // (a headset's programs: never a cutaway there, kHeadsetDefs)
    if ((uCutN > 0 || uRoof.w > 0.5) && (vW.y - uCutY.x) * uCutY.y > 0.0) {
        for (int i = 0; i < 4; ++i)
            if (i < uCutN && abs(dot(uCut[i].xyz, vW) - uCut[i].w) < uCutY.z) discard;
        if (uRoof.w > 0.5 && abs(vW.y - uRoof.x) < uCutY.z) {
            vec2 q = abs(vW.xz);
            bool inside = uRoof.w < 1.5 ? (q.x < uRoof.y && q.y < uRoof.z)
                        : uRoof.w < 2.5 ? (q.x + q.y < uRoof.y)
                        : (max(max(q.x, q.y), (q.x + q.y) * 0.70710678) < uRoof.y);
            if (inside) discard;
        }
    }
#endif
    shade();
    if (uRefl.x > 0.0) {
        float d = max(-vW.y, 0.0) / uRefl.x;
        float down = abs(normalize(vW - uEye).y);
        float k = exp(-d * d) * mix(1.0, uRefl.y, down * down);
        oColor *= k;
    }
    if (uGrade > 0.5 && uShader != 3) {
        vec3 c = max(oColor.rgb, vec3(0.0));
        if (uShader != 2 && uShader != 6) {
            vec3 x = c * uGradeK.x;
            c = clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
        }
        float y = dot(c, vec3(0.2126, 0.7152, 0.0722));
        oColor.rgb = max(vec3(y) + (c - vec3(y)) * uGradeK.y, vec3(0.0));
    }
    if (uSolidA > 0.5)   // (a glow covers the room as bright as it is; anything else wholly)
        oColor.a = uShader == 2 ? clamp(2.0 * max(oColor.r, max(oColor.g, oColor.b)), 0.0, 1.0) : 1.0;
    if (uPortal.w > 0.0) {
        highp float d = dot(vW.xz, uPortal.xy);
        float kp = clamp((uPortal.z - d) / uPortal.w + 0.5, 0.0, 1.0);
        float k = kp;
        if (uPortalWin.w > 0.5) {   // the window: where the eye's line to this point crosses the portal's plane
            highp float de = dot(uEye.xz, uPortal.xy);
            float kw = 1.0;
            if (de > uPortal.z && d < de - 0.01) {
                highp vec3 hit = mix(uEye, vW, (de - uPortal.z) / (de - d));
                highp float lat = dot(hit.xz, vec2(-uPortal.y, uPortal.x));
                if (uPortalWin.x > 0.0) kw *= clamp((uPortalWin.x - abs(lat)) / uPortalWin.z + 0.5, 0.0, 1.0);
                if (uPortalWin.y > 0.0) kw *= clamp((uPortalWin.y - hit.y) / uPortalWin.z + 0.5, 0.0, 1.0);
            }
            k = uPortalWin.w > 1.5 ? 1.0 - kp + kp * kw : kp * kw;
        }
        oColor *= k;
    } else if (uPortal.w < 0.0) {   // AROUND THE ARM (DrawParams::armHole): clear within that of the arm's line
        highp float da = length(cross(vW - uPortal.xyz, uPortalWin.xyz));
        oColor *= clamp((da + uPortal.w) / 0.02, 0.0, 1.0);
    }
#ifndef PA_LEAN
    // (CODE RAIN's dissolve: how many of the pixel's samples it keeps, the first 0 to 4 of them, so a pixel is a quarter,
    // half or three quarters see-through, smooth; the owner's headset video, 2026-12-15: alpha to coverage's own pattern
    // of dots showed at the leg's end. Without sample masks (a GPU without the extension): alpha to coverage as before)
#if defined(PA_DISSOLVE) && (defined(GL_OES_sample_variables) || __VERSION__ >= 320)   // (only the DISSOLVE programs: Renderer::initDissolve)
    gl_SampleMask[0] = gCover < 1.0 ? (1 << int(gCover * float(gl_NumSamples) + 0.5)) - 1 : -1;   // (every pixel writes it: else undefined; the samples there are, 4X, 2X or none)
#else
    if (gCover < 1.0) oColor.a = (uSolidA > 0.5 ? oColor.a : 1.0) * gCover;
#endif
#endif
    if (gNothing) oColor = vec4(0.0);
}
)";

static GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[2048];
        glGetShaderInfoLog(s, sizeof buf, nullptr, buf);
        LOGE("shader compile failed: %s", buf);
    }
    return s;
}

// a skirt's body radii (TENNIS SKIRT / KILT): cols x rows floats, read exactly (texelFetch)
GLuint Renderer::swishTexture(int cols, int rows, const float* v) {
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, cols, rows, 0, GL_RED, GL_FLOAT, v);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

GLuint Renderer::tuckTexture(int w, int h, const uint8_t* v) {
    std::vector<uint8_t> px((size_t)w * h * 4);
    for (int i = 0; i < w * h; ++i) px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = px[i * 4 + 3] = v[i];
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);          // round the head
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);   // straight down .. straight up
    return t;
}

// ------------------------------------------------------------------ asset helpers
// FABRICS (0.3.33, the owner, 2026-12-20): each cloth's weave (tools/fabrics.py) and look: its repeats across the UV (a
// garment's UV is about 1.8 m across), its contrast, the least roughness, the sheen at the edges. KNIT: what every garment had
struct Fabric { const char* tex; float look[4]; };
static const Fabric kFabric[] = {
    {"open_fabric", {28.f, 0.36f, 0.80f, 0.30f}},           // KNIT
    {"open_fabric_stretch", {56.f, 0.16f, 0.52f, 0.14f}},   // STRETCH: smooth, a soft shine
    {"open_fabric_plain", {40.f, 0.34f, 0.72f, 0.16f}},     // PLAIN WEAVE
    {"open_fabric_fleece", {30.f, 0.34f, 0.98f, 0.80f}},    // FLEECE: no shine, a furry edge
    {"open_fabric_twill", {20.f, 0.46f, 0.76f, 0.18f}},     // TWILL
    {"open_fabric_mesh", {36.f, 0.52f, 0.66f, 0.14f}},      // MESH
};
constexpr int kFabrics = int(sizeof kFabric / sizeof kFabric[0]);

GLuint Renderer::loadTexture(const std::string& rel, bool srgb) {
    if (rel.empty()) return 0;
    std::string key = rel + (srgb ? "#s" : "#l");
    auto it = texCache_.find(key);
    if (it != texCache_.end()) return it->second;
    std::string file = "tex/";
    for (char c : rel) file += (c == '/' ? '_' : c);
    file += ".tex";
    std::vector<uint8_t> d;
    GLuint t = 0;
    if (assetRead(file, d) && d.size() > 16 && std::memcmp(d.data(), "STEX", 4) == 0) {
        uint32_t w, h;
        std::memcpy(&w, d.data() + 4, 4);
        std::memcpy(&h, d.data() + 8, 4);
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexImage2D(GL_TEXTURE_2D, 0, srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, d.data() + 16);
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        LOGI("texture %s %ux%u (gl %u)", file.c_str(), w, h, t);
    } else if (d.size() > 32 && std::memcmp(d.data(), "STXA", 4) == 0) {
        // ASTC (0.3.28, the Quest's and PICO's copy: tools/compress_textures.py): every mipmap level made already, each
        // level's blocks as the graphics chip reads them; sRGB or linear as the caller asks (the blocks are the same)
        uint32_t h6[6] = {};   // width, height, block x, block y, levels, flags
        std::vector<stxa::Level> levels;   // (read as the tests read the packer's own files: tex_pack.h)
        stxa::parse(d.data(), d.size(), h6, levels);
        static int astc = -1;   // (the chip reads ASTC: OpenGL ES 3.2, or its extension)
        if (astc < 0) {
            const char* ext = (const char*)glGetString(GL_EXTENSIONS);
            const char* ver = (const char*)glGetString(GL_VERSION);
            astc = (ext && std::strstr(ext, "GL_KHR_texture_compression_astc_ldr")) || (ver && std::strstr(ver, "OpenGL ES 3.2")) ? 1 : 0;
            LOGI("textures: ASTC %s", astc ? "read by the graphics chip" : "NOT supported: compressed textures left out");
        }
        const uint32_t bx = h6[2], by = h6[3];
        // GL_COMPRESSED_RGBA_ASTC_4x4_KHR 0x93B0 .. 8x8 0x93B7; the sRGB ones 0x93D0 ..: in the order 4x4 5x4 5x5 6x5 6x6 8x5 8x6 8x8
        const uint32_t kBlocks[8][2] = {{4, 4}, {5, 4}, {5, 5}, {6, 5}, {6, 6}, {8, 5}, {8, 6}, {8, 8}};
        int bi = -1;
        for (int k = 0; k < 8; ++k) if (kBlocks[k][0] == bx && kBlocks[k][1] == by) bi = k;
        if (astc == 1 && bi >= 0 && h6[4] >= 1) {
            const GLenum fmt = GLenum((srgb ? 0x93D0 : 0x93B0) + bi);
            glGenTextures(1, &t);
            glBindTexture(GL_TEXTURE_2D, t);
            const uint32_t lv = (uint32_t)levels.size();
            for (uint32_t i = 0; i < lv; ++i)
                glCompressedTexImage2D(GL_TEXTURE_2D, (GLint)i, fmt, (GLsizei)levels[i].w, (GLsizei)levels[i].h, 0,
                                       (GLsizei)levels[i].bytes, d.data() + levels[i].at);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, lv > 0 ? (GLint)lv - 1 : 0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, lv > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
            if (lv != h6[4]) LOGW("texture %s: ASTC level %u of %u is broken", file.c_str(), lv, h6[4]);
            LOGI("texture %s %ux%u ASTC %ux%u, %u levels (gl %u)", file.c_str(), h6[0], h6[1], bx, by, lv, t);
        } else {
            LOGW("texture %s: ASTC it can't read", file.c_str());
        }
    } else {
        LOGW("missing texture %s", file.c_str());
    }
    texCache_[key] = t;
    return t;
}

// ARC1: face size, mip count and reserved zero (little-endian uint32); then mip-major
// +X,-X,+Y,-Y,+Z,-Z. Each texel is linear RGB9_E5. All mips are prefiltered offline.
static GLuint loadArenaCube(int& maxLod) {
    std::vector<uint8_t> bytes;
    if (!assetRead("arena_reflection.cube", bytes)) return 0;
    uint32_t header[3];
    if (bytes.size() < 16 || std::memcmp(bytes.data(), "ARC1", 4) != 0) return 0;
    std::memcpy(header, bytes.data() + 4, sizeof header);
    const uint32_t size = header[0];
    if (size < 2 || size > 512 || (size & (size - 1)) || header[2] != 0) return 0;
    uint32_t levels = 0;
    size_t total = 16;
    for (uint32_t width = size; width; width >>= 1) {
        ++levels;
        total += 6 * width * width * sizeof(uint32_t);
    }
    if (header[1] != levels || bytes.size() != total) return 0;

    // An earlier GL error belongs to its original operation, not this optional resource.
    for (GLenum old = glGetError(); old != GL_NO_ERROR; old = glGetError()) {
        LOGW("GL error before arena cube upload: %x", (unsigned)old);
        if (old == 0x0507) return 0;   // GL_CONTEXT_LOST
    }
    GLuint cube = 0;
    glGenTextures(1, &cube);
    glActiveTexture(GL_TEXTURE9);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
    size_t offset = 16;
    uint32_t width = size;
    for (uint32_t level = 0; level < levels; ++level, width >>= 1) {
        for (int face = 0; face < 6; ++face) {
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, level, GL_RGB9_E5, width, width,
                         0, GL_RGB, GL_UNSIGNED_INT_5_9_9_9_REV, bytes.data() + offset);
            offset += width * width * sizeof(uint32_t);
        }
    }
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, levels - 1);
    glActiveTexture(GL_TEXTURE0);
    const GLenum error = glGetError();
    if (error != GL_NO_ERROR) {
        LOGW("arena reflection cube upload failed: GL %x", (unsigned)error);
        glDeleteTextures(1, &cube);
        return 0;
    }
#ifdef _WIN32
    glEnable(0x884F);   // GL_TEXTURE_CUBE_MAP_SEAMLESS on desktop GL (always seamless on GLES 3)
#endif
    maxLod = int(levels) - 1;
    return cube;
}

// THE STADIUM'S REFLECTION (0.3.30, the PICO 4's frame rate): kFS's arenaEnvRough, the arena's light bands and columns
// in a polished surface, worked out for every pixel of the stadium (SH_LIGHTMAP), made once here into a cube instead:
// 256 a face, mip k at rough k / 10 (kFS: textureLod(uEnvCube, r, rough * 10)), linear RGB9_E5 as arena_reflection.cube
static float smoothstepf(float a, float b, float x) { const float t = std::min(std::max((x - a) / (b - a), 0.f), 1.f); return t * t * (3.f - 2.f * t); }
static uint32_t packRGB9E5(float r, float g, float b) {
    const float mx = std::max(std::max(r, g), std::max(b, 0.f));
    if (mx <= 0.f) return 0;
    int e = std::max(-16, (int)std::floor(std::log2(mx))) + 1 + 15;   // (shared exponent, bias 15, 9-bit mantissas)
    float scale = std::exp2(float(e - 15 - 9));
    if ((int)std::floor(mx / scale + 0.5f) == 512) { ++e; scale *= 2.f; }
    auto m = [&](float v) { return (uint32_t)std::min(511.f, std::floor(std::max(v, 0.f) / scale + 0.5f)); };
    return m(r) | (m(g) << 9) | (m(b) << 18) | (uint32_t(std::min(e, 31)) << 27);
}
static void arenaEnvRoughCPU(float rx, float ry, float rz, float rough, float out[3]) {   // (kFS's arenaEnvRough)
    const float w = 0.09f + 0.55f * rough * rough, x = (ry - 0.10f) / w;
    const float band = (0.09f / w) / (1.f + x * x * (1.f + 0.5f * x * x));
    float cols = 0.23f;
    if (rough < 0.3f) {
        float q = 0.5f + 0.5f * std::sin(std::atan2(rz, rx) * 26.f);
        q *= q;
        const float k = smoothstepf(0.15f, 0.3f, rough);
        cols = q * q * q * (1.f - k) + 0.23f * k;
    }
    const float t = smoothstepf(-0.2f - rough, 1.f, ry), sides = smoothstepf(0.35f - 0.3f * rough, 0.85f, std::fabs(rz));
    const float lo[3] = {0.004f, 0.006f, 0.012f}, hi[3] = {0.04f, 0.055f, 0.08f}, lit[3] = {0.42f, 0.47f, 0.55f};
    for (int c = 0; c < 3; ++c) out[c] = lo[c] + (hi[c] - lo[c]) * t + lit[c] * band * sides * (0.15f + 0.85f * cols);
}
GLuint Renderer::makeEnvCube() {
    const int size = 256, levels = 9;
    for (GLenum old = glGetError(); old != GL_NO_ERROR; old = glGetError()) { if (old == 0x0507) return 0; }
    GLuint cube = 0;
    glGenTextures(1, &cube);
    glActiveTexture(GL_TEXTURE10);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
    std::vector<uint32_t> px(size_t(size) * size);
    for (int level = 0, wd = size; level < levels; ++level, wd >>= 1) {
        const float rough = level / 10.f;
        for (int face = 0; face < 6; ++face) {
            for (int j = 0; j < wd; ++j)
                for (int i = 0; i < wd; ++i) {
                    const float sc = 2.f * (i + 0.5f) / wd - 1.f, tc = 2.f * (j + 0.5f) / wd - 1.f;
                    float d[3];   // (GL's cube faces: +X, -X, +Y, -Y, +Z, -Z)
                    switch (face) {
                        case 0: d[0] = 1; d[1] = -tc; d[2] = -sc; break;
                        case 1: d[0] = -1; d[1] = -tc; d[2] = sc; break;
                        case 2: d[0] = sc; d[1] = 1; d[2] = tc; break;
                        case 3: d[0] = sc; d[1] = -1; d[2] = -tc; break;
                        case 4: d[0] = sc; d[1] = -tc; d[2] = 1; break;
                        default: d[0] = -sc; d[1] = -tc; d[2] = -1; break;
                    }
                    const float l = 1.f / std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                    float c[3];
                    arenaEnvRoughCPU(d[0] * l, d[1] * l, d[2] * l, rough, c);
                    px[size_t(j) * wd + i] = packRGB9E5(c[0], c[1], c[2]);
                }
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, level, GL_RGB9_E5, wd, wd, 0, GL_RGB,
                         GL_UNSIGNED_INT_5_9_9_9_REV, px.data());
        }
    }
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, levels - 1);
    glActiveTexture(GL_TEXTURE0);
    const GLenum error = glGetError();
    if (error != GL_NO_ERROR) {
        LOGE("the stadium's reflection cube failed: GL %x", (unsigned)error);
        glDeleteTextures(1, &cube);
        return 0;
    }
#ifdef _WIN32
    glEnable(0x884F);   // GL_TEXTURE_CUBE_MAP_SEAMLESS on desktop GL (always seamless on GLES 3)
#endif
    return cube;
}

// THE FLOOR IN ONE PASS (0.3.30's list, item 5: the PICO 4 at 72 with the look kept; 2026-12-12). The court's floor was its
// model's every face blended over the last at 0.8 (with FLOOR REFLECTIONS off), none of them writing depth, none culled:
// a tile's bottom and then its top, the underlay's bottom and top (under the whole court), in the model's order, so four
// layers at every pixel of it, each with its lightmap and the arena's lights in it, the PICO 4's GRAPHICS TEST had the
// floor at 2.6 ms (383). Each layer's light is the same from every angle, and every layer lies flat facing up (a back
// face's normal is turned to the eye), so the lights in each are the same reflection at the same angle, only weighed by
// its gloss: so the floor made once from straight above, its layers blended as in the arena (colour: their light; alpha:
// their gloss; render.cpp kFS, PA_FLOORBAKE), is all of it but the lights, and they are the reflection there times what
// alpha kept. What was under the floor (0.2^4 of it on a tile, 0.2^2 between tiles) is all that isn't kept.
bool Renderer::floorBakeBegin(int w, int h, const float box[4]) {
    FloorBake& b = floorBake_;
    if (!leanOn_ || !lean_[kLeanVars + 2].prog || w <= 0 || h <= 0 || !(box[1] > box[0]) || !(box[3] > box[2])) return false;
    for (GLenum old = glGetError(); old != GL_NO_ERROR; old = glGetError()) { if (old == 0x0507) return false; }
    // (half floats: the floor is dark, a few levels of 255 where it's darkest, and each of its four layers is stored again
    // as it's blended; at 8 bits that came out up to an eighth darker there, the PC pictures, 2026-12-12. 8-bit sRGB if
    // the chip can't draw into half floats)
    auto make = [&](GLenum fmt) {
        GLint was = 0;   // (the texture bound there, put back)
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &was);
        if (b.tex) glDeleteTextures(1, &b.tex);
        int levels = 1;
        for (int d = std::max(w, h); d > 1; d >>= 1) ++levels;
        glGenTextures(1, &b.tex);
        glBindTexture(GL_TEXTURE_2D, b.tex);
        glTexStorage2D(GL_TEXTURE_2D, levels, fmt, w, h);   // (an sRGB one's alpha stays linear)
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, (GLuint)was);
        if (!b.fbo) glGenFramebuffers(1, &b.fbo);
        b.w = w; b.h = h;
        b.fmt = fmt;
    };
    const bool fresh = !b.tex || b.w != w || b.h != h;
    if (fresh) make(GL_RGBA16F);
    // (what's put back at the end: this happens in the middle of a view, the first time the floor is drawn)
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &b.fboWas[0]);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &b.fboWas[1]);
    glGetIntegerv(GL_VIEWPORT, b.viewport);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, b.clearWas);
    glGetIntegerv(GL_BLEND_SRC_RGB, &b.blendFn[0]);
    glGetIntegerv(GL_BLEND_DST_RGB, &b.blendFn[1]);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &b.blendFn[2]);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &b.blendFn[3]);
    GLboolean on = GL_FALSE;
    glGetBooleanv(GL_DEPTH_TEST, &on); b.depthWas = on;
    glGetBooleanv(GL_BLEND, &on); b.blendWas = on;
    glGetBooleanv(GL_CULL_FACE, &on); b.cullWas = on;
    glGetBooleanv(GL_SCISSOR_TEST, &on); b.scissorWas = on;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &on); b.maskWas = on;
#ifdef _WIN32
    glGetBooleanv(GL_FRAMEBUFFER_SRGB, &on); b.srgbWas = on;
#endif
    b.view = view_; b.proj = proj_; b.eye = eye_;
    b.cutN = cutN_;
    std::memcpy(b.cut, cut_, sizeof b.cut);
    std::memcpy(b.cutY, cutY_, sizeof b.cutY);
    std::memcpy(b.roof, roof_, sizeof b.roof);
    b.gradeWas = grade_;
    glBindFramebuffer(GL_FRAMEBUFFER, b.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, b.tex, 0);
    if (fresh && b.fmt == GL_RGBA16F && glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        make(GL_SRGB8_ALPHA8);
        glBindFramebuffer(GL_FRAMEBUFFER, b.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, b.tex, 0);
    }
    if (fresh) LOGI("the floor's bake: %dx%d, %s", w, h, b.fmt == GL_RGBA16F ? "half floats" : "8-bit sRGB");
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        LOGE("the floor's bake: its target isn't complete");
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, b.fboWas[0]);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, b.fboWas[1]);
        return false;
    }
    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
#ifdef _WIN32
    glEnable(GL_FRAMEBUFFER_SRGB);   // (blended in linear light, as the arena's view is)
#endif
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    setCut(0, nullptr, 0, 0, 0);
    grade_ = false;
    // the world straight onto the texture: x across it, z up it (u = (x - x0) / (x1 - x0), v = (z - z0) / (z1 - z0))
    Mat4 P{};
    P.m[0] = 2.f / (box[1] - box[0]); P.m[12] = -(box[1] + box[0]) / (box[1] - box[0]);
    P.m[9] = 2.f / (box[3] - box[2]); P.m[13] = -(box[3] + box[2]) / (box[3] - box[2]);
    P.m[6] = -0.1f;   // (height into depth, well inside the range: nothing's tested against it)
    P.m[15] = 1.f;
    beginEye(Mat4::identity(), P, Vec3{0.5f * (box[0] + box[1]), 50.f, 0.5f * (box[2] + box[3])});
    return true;
}

void Renderer::floorBakeEnd() {
    FloorBake& b = floorBake_;
    GLint was = 0;   // (the texture bound there, put back)
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &was);
    glBindTexture(GL_TEXTURE_2D, b.tex);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, (GLuint)was);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, b.fboWas[0]);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, b.fboWas[1]);
    glViewport(b.viewport[0], b.viewport[1], b.viewport[2], b.viewport[3]);
    glClearColor(b.clearWas[0], b.clearWas[1], b.clearWas[2], b.clearWas[3]);
    glBlendFuncSeparate(b.blendFn[0], b.blendFn[1], b.blendFn[2], b.blendFn[3]);
    if (b.depthWas) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (b.blendWas) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (b.cullWas) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (b.scissorWas) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    glDepthMask(b.maskWas ? GL_TRUE : GL_FALSE);
#ifdef _WIN32
    if (b.srgbWas) glEnable(GL_FRAMEBUFFER_SRGB); else glDisable(GL_FRAMEBUFFER_SRGB);
#endif
    grade_ = b.gradeWas;
    setCut(b.cutN, b.cut, b.cutY[0], b.cutY[1], b.cutY[2], b.roof);
    beginEye(b.view, b.proj, b.eye);
    const GLenum error = glGetError();
    if (error != GL_NO_ERROR) LOGE("the floor's bake: GL %x", (unsigned)error);
}

// BUILD's own bodies (0.3.27): <name>.grd, a 3D grid of movements over the rest pose (tools/bake_build_shapes.py:
// 'SGRD', nx ny nz, min[3], max[3], then half floats x y z, x fastest), as an RGB16F 3D texture sampled before skinning
GLuint Renderer::loadShapeGrid(const char* name, float mn[3], float inv[3]) {
    std::vector<uint8_t> d;
    if (!assetRead(std::string(name) + ".grd", d) || d.size() < 40 || std::memcmp(d.data(), "SGRD", 4) != 0) return 0;
    uint32_t n[3];
    float lo[3], hi[3];
    std::memcpy(n, d.data() + 4, 12);
    std::memcpy(lo, d.data() + 16, 12);
    std::memcpy(hi, d.data() + 28, 12);
    if (!n[0] || !n[1] || !n[2] || d.size() < 40 + size_t(n[0]) * n[1] * n[2] * 6) return 0;
    // (the box's corners are the first and last cells' middles: texture coordinates from half a cell in)
    for (int k = 0; k < 3; ++k) {
        const float cell = n[k] > 1 ? (hi[k] - lo[k]) / float(n[k] - 1) : 1.f;
        mn[k] = lo[k] - 0.5f * cell;
        inv[k] = 1.f / (cell * float(n[k]));
    }
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_3D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGB16F, n[0], n[1], n[2], 0, GL_RGB, GL_HALF_FLOAT, d.data() + 40);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_3D, 0);
    LOGI("build shape %s %ux%ux%u (gl %u)", name, n[0], n[1], n[2], t);
    return t;
}

// BLINKING (0.3.28): each FACE's eyes and lids, measured off its head model (av_bhead_*; head space). The right eye's
// centre and the eyeball's radius; the brow line: a plane (offset from the eye's centre, metres; its normal) past which
// the brows' section is the brows, not the lashes, and doesn't move; then at 12 points across the eye, from its inner
// corner (x -r from its centre) to its outer (+r): the upper lid's rim (degrees above straight ahead about the eye's
// centre), how far it turns to meet the lower lid's (degrees), and the opening as seen from the front, its top and its
// bottom (heights over the eye's centre, in the eyeball's radii; each the most of it near that point, so the lid's
// colour drawn on the eyeball between them covers all of it); where on the skin's texture the upper lid is. Measured
// by tools/measure_lids.py
const LidShape kLids[] = {
    {"av_bhead_f", {0.0345f, 0.1711f, -0.0997f}, 0.0165f, 0.00802f, {-0.1828f, 0.9755f, 0.1223f},
     {-8.0f, -5.5f, 2.5f, 5.0f, 6.5f, 8.0f, 9.0f, 10.0f, 11.2f, 13.2f, 15.2f, 15.8f},
     {36.2f, 36.2f, 36.8f, 36.0f, 35.5f, 36.0f, 37.2f, 38.5f, 40.2f, 45.0f, 44.5f, 44.8f},
     {-0.06f, 0.03f, 0.08f, 0.11f, 0.14f, 0.16f, 0.17f, 0.18f, 0.18f, 0.18f, 0.18f, 0.15f},
     {-0.38f, -0.44f, -0.46f, -0.47f, -0.47f, -0.47f, -0.47f, -0.47f, -0.46f, -0.43f, -0.41f, -0.28f},
     {0.1391f, 0.8353f}},
    {"av_bhead_f1", {0.0345f, 0.1711f, -0.0997f}, 0.0165f, 0.00799f, {-0.1764f, 0.9738f, 0.1434f},
     {-10.2f, -7.2f, 1.5f, 4.5f, 6.5f, 7.5f, 8.5f, 9.5f, 10.8f, 12.5f, 15.0f, 15.2f},
     {34.2f, 36.0f, 37.0f, 36.5f, 36.5f, 36.5f, 37.5f, 39.5f, 41.8f, 46.5f, 51.8f, 52.0f},
     {-0.07f, 0.02f, 0.07f, 0.11f, 0.13f, 0.15f, 0.16f, 0.17f, 0.17f, 0.17f, 0.17f, 0.15f},
     {-0.39f, -0.45f, -0.47f, -0.48f, -0.49f, -0.49f, -0.49f, -0.49f, -0.48f, -0.46f, -0.43f, -0.34f},
     {0.1391f, 0.8353f}},
    {"av_bhead_f2", {0.0345f, 0.1711f, -0.0997f}, 0.0165f, 0.00802f, {-0.1871f, 0.9785f, 0.0868f},
     {-3.5f, -1.2f, 5.0f, 7.2f, 8.5f, 9.5f, 10.5f, 11.8f, 24.0f, 27.8f, 34.0f, 34.5f},
     {36.5f, 36.5f, 36.2f, 35.2f, 34.5f, 35.0f, 36.0f, 36.8f, 49.0f, 50.5f, 66.0f, 67.5f},
     {-0.01f, 0.07f, 0.11f, 0.14f, 0.16f, 0.18f, 0.20f, 0.37f, 0.37f, 0.36f, 0.36f, 0.32f},
     {-0.35f, -0.40f, -0.42f, -0.43f, -0.43f, -0.43f, -0.43f, -0.43f, -0.41f, -0.38f, -0.31f, -0.31f},
     {0.1369f, 0.8344f}},
    {"av_bhead_f3", {0.0345f, 0.1711f, -0.0997f}, 0.0165f, 0.00747f, {-0.2001f, 0.9668f, 0.1587f},
     {-11.0f, -8.0f, 0.2f, 3.2f, 5.2f, 6.5f, 7.8f, 9.0f, 10.0f, 12.0f, 14.5f, 15.0f},
     {35.5f, 36.5f, 36.8f, 36.2f, 36.2f, 36.5f, 37.8f, 39.5f, 41.5f, 46.8f, 52.0f, 52.5f},
     {-0.08f, 0.00f, 0.05f, 0.08f, 0.11f, 0.13f, 0.15f, 0.16f, 0.16f, 0.16f, 0.16f, 0.14f},
     {-0.40f, -0.46f, -0.48f, -0.49f, -0.50f, -0.50f, -0.50f, -0.50f, -0.49f, -0.47f, -0.44f, -0.35f},
     {0.1391f, 0.8353f}},
    {"av_bhead_f4", {0.0345f, 0.1711f, -0.0997f}, 0.0165f, 0.00825f, {-0.2206f, 0.9669f, 0.1285f},
     {-9.0f, -6.2f, 2.2f, 5.0f, 7.0f, 8.0f, 9.2f, 10.5f, 12.0f, 14.2f, 17.2f, 18.0f},
     {30.8f, 33.2f, 35.0f, 35.0f, 35.0f, 35.0f, 36.2f, 38.0f, 40.5f, 44.8f, 47.8f, 47.5f},
     {-0.06f, 0.03f, 0.08f, 0.12f, 0.14f, 0.16f, 0.18f, 0.19f, 0.19f, 0.19f, 0.19f, 0.17f},
     {-0.37f, -0.42f, -0.45f, -0.45f, -0.46f, -0.46f, -0.46f, -0.46f, -0.44f, -0.42f, -0.39f, -0.29f},
     {0.1391f, 0.8353f}},
    {"av_bhead_f5", {0.0345f, 0.1711f, -0.0997f}, 0.0165f, 0.00677f, {-0.1663f, 0.9711f, 0.1712f},
     {-7.0f, -4.0f, 3.0f, 5.5f, 7.5f, 8.2f, 10.0f, 11.2f, 12.5f, 15.2f, 20.2f, 21.2f},
     {22.3f, 26.8f, 31.5f, 33.0f, 33.5f, 34.0f, 36.0f, 38.2f, 40.0f, 45.0f, 51.8f, 52.5f},
     {-0.04f, 0.04f, 0.09f, 0.13f, 0.14f, 0.17f, 0.19f, 0.20f, 0.20f, 0.21f, 0.21f, 0.20f},
     {-0.29f, -0.37f, -0.41f, -0.42f, -0.44f, -0.44f, -0.44f, -0.44f, -0.44f, -0.41f, -0.38f, -0.30f},
     {0.1391f, 0.8353f}},
    {"av_bhead_m", {0.0338f, 0.1781f, -0.1073f}, 0.0150f, 0.00263f, {-0.2105f, 0.9410f, 0.2650f},
     {-12.8f, -8.2f, 1.0f, 6.2f, 9.5f, 12.5f, 13.5f, 14.0f, 15.0f, 17.2f, 21.8f, 22.8f},
     {21.0f, 24.2f, 31.0f, 36.2f, 39.0f, 42.0f, 41.5f, 41.2f, 39.5f, 39.8f, 40.5f, 40.5f},
     {-0.09f, 0.01f, 0.09f, 0.16f, 0.22f, 0.23f, 0.23f, 0.23f, 0.23f, 0.23f, 0.23f, 0.21f},
     {-0.31f, -0.38f, -0.44f, -0.47f, -0.50f, -0.50f, -0.49f, -0.47f, -0.44f, -0.37f, -0.29f, -0.18f},
     {0.1451f, 0.8373f}},
    {"av_bhead_m1", {0.0338f, 0.1781f, -0.1073f}, 0.0150f, 0.00241f, {-0.1904f, 0.9533f, 0.2343f},
     {-15.5f, -10.8f, -2.2f, 2.8f, 6.0f, 9.0f, 10.0f, 10.0f, 11.0f, 12.5f, 16.0f, 16.5f},
     {23.8f, 27.0f, 31.2f, 35.2f, 38.0f, 41.0f, 40.5f, 40.0f, 39.0f, 39.5f, 41.5f, 41.5f},
     {-0.11f, -0.03f, 0.04f, 0.10f, 0.16f, 0.17f, 0.17f, 0.17f, 0.17f, 0.17f, 0.17f, 0.16f},
     {-0.35f, -0.42f, -0.48f, -0.51f, -0.53f, -0.53f, -0.53f, -0.50f, -0.48f, -0.42f, -0.35f, -0.25f},
     {0.1446f, 0.8350f}},
    {"av_bhead_m2", {0.0338f, 0.1781f, -0.1073f}, 0.0150f, 0.00240f, {-0.2457f, 0.9122f, 0.3278f},
     {-7.5f, -2.3f, 6.8f, 12.5f, 15.5f, 18.0f, 18.5f, 19.0f, 20.8f, 24.0f, 29.3f, 31.2f},
     {23.2f, 30.0f, 40.2f, 45.5f, 47.5f, 49.0f, 48.5f, 48.5f, 46.8f, 46.5f, 45.0f, 44.8f},
     {-0.03f, 0.09f, 0.19f, 0.26f, 0.31f, 0.32f, 0.32f, 0.32f, 0.32f, 0.32f, 0.32f, 0.28f},
     {-0.30f, -0.42f, -0.48f, -0.51f, -0.52f, -0.52f, -0.51f, -0.50f, -0.47f, -0.39f, -0.29f, -0.15f},
     {0.1435f, 0.8378f}},
    {"av_bhead_m3", {0.0338f, 0.1781f, -0.1073f}, 0.0150f, 0.00253f, {-0.2102f, 0.9509f, 0.2270f},
     {-12.0f, -7.8f, 0.0f, 4.5f, 7.5f, 10.2f, 11.0f, 11.5f, 12.5f, 14.2f, 18.8f, 19.5f},
     {23.2f, 26.0f, 30.5f, 35.0f, 37.5f, 40.0f, 39.5f, 39.5f, 38.2f, 38.8f, 41.0f, 41.0f},
     {-0.08f, 0.00f, 0.07f, 0.13f, 0.17f, 0.19f, 0.20f, 0.20f, 0.20f, 0.19f, 0.19f, 0.19f},
     {-0.32f, -0.39f, -0.45f, -0.48f, -0.50f, -0.50f, -0.49f, -0.47f, -0.45f, -0.38f, -0.32f, -0.21f},
     {0.1451f, 0.8373f}},
    {"av_bhead_m4", {0.0362f, 0.1797f, -0.1071f}, 0.0146f, 0.00152f, {-0.2468f, 0.9248f, 0.2896f},
     {-15.8f, -13.0f, -4.0f, 2.0f, 5.8f, 9.0f, 10.5f, 11.0f, 12.2f, 14.5f, 19.2f, 20.2f},
     {32.2f, 32.0f, 33.0f, 36.5f, 38.2f, 41.0f, 40.5f, 40.2f, 40.0f, 40.5f, 45.2f, 45.5f},
     {-0.13f, -0.05f, 0.03f, 0.09f, 0.16f, 0.18f, 0.19f, 0.19f, 0.19f, 0.19f, 0.19f, 0.19f},
     {-0.41f, -0.46f, -0.50f, -0.52f, -0.53f, -0.53f, -0.53f, -0.50f, -0.47f, -0.41f, -0.34f, -0.25f},
     {0.1451f, 0.8373f}},
    {"av_bhead_m5", {0.0341f, 0.1785f, -0.1077f}, 0.0154f, 0.00240f, {-0.2100f, 0.9402f, 0.2681f},
     {-16.2f, -11.2f, -0.8f, 4.8f, 8.5f, 11.5f, 12.0f, 12.5f, 13.5f, 15.2f, 18.8f, 19.5f},
     {19.0f, 22.5f, 30.2f, 35.8f, 39.0f, 42.0f, 41.0f, 41.0f, 39.5f, 39.2f, 39.5f, 39.5f},
     {-0.12f, -0.01f, 0.07f, 0.14f, 0.20f, 0.21f, 0.21f, 0.21f, 0.21f, 0.21f, 0.21f, 0.19f},
     {-0.32f, -0.40f, -0.46f, -0.49f, -0.50f, -0.51f, -0.51f, -0.48f, -0.46f, -0.39f, -0.31f, -0.20f},
     {0.1451f, 0.8373f}},
    {"av_bhead_m5s", {0.0341f, 0.1785f, -0.1077f}, 0.0154f, 0.00240f, {-0.2100f, 0.9402f, 0.2681f},
     {-16.2f, -11.2f, -0.8f, 4.8f, 8.5f, 11.5f, 12.0f, 12.5f, 13.5f, 15.2f, 18.8f, 19.5f},
     {19.0f, 22.5f, 30.2f, 35.8f, 39.0f, 42.0f, 41.0f, 41.0f, 39.5f, 39.2f, 39.5f, 39.5f},
     {-0.12f, -0.01f, 0.07f, 0.14f, 0.20f, 0.21f, 0.21f, 0.21f, 0.21f, 0.21f, 0.21f, 0.19f},
     {-0.32f, -0.40f, -0.46f, -0.49f, -0.50f, -0.51f, -0.51f, -0.48f, -0.46f, -0.39f, -0.31f, -0.20f},
     {0.1451f, 0.8373f}},
};
const int kLidCount = int(sizeof(kLids) / sizeof(kLids[0]));

// a model from vertices (render.cpp's 44-byte layout, 52 skinned) and 32-bit triangles in memory, made at run time
// (gltf_model.cpp: a controller's model, 0.3.28; astrobleem's controllers patch): bounds, each section's bounds, the
// buffers. Any buffers m held are freed first
bool Renderer::createModel(Model& m, const void* vertsIn, uint32_t nv, bool skinned, const uint32_t* idx, uint32_t ni,
                           const std::vector<Section>& secs, const std::vector<Material>& mats, const char* name) {
    freeModel(m);
    const uint8_t* verts = (const uint8_t*)vertsIn;
    const size_t vsz = skinned ? 52 : 44;
    m.skinned = skinned;
    m.sections = secs;
    m.mats = mats;
    m.bmin = {1e9f, 1e9f, 1e9f};
    m.bmax = {-1e9f, -1e9f, -1e9f};
    for (uint32_t i = 0; i < nv; ++i) {
        float pos[3];
        std::memcpy(pos, verts + i * vsz, 12);
        m.bmin = {std::min(m.bmin.x, pos[0]), std::min(m.bmin.y, pos[1]), std::min(m.bmin.z, pos[2])};
        m.bmax = {std::max(m.bmax.x, pos[0]), std::max(m.bmax.y, pos[1]), std::max(m.bmax.z, pos[2])};
    }
    m.secMin.assign(secs.size(), Vec3{1e9f, 1e9f, 1e9f});
    m.secMax.assign(secs.size(), Vec3{-1e9f, -1e9f, -1e9f});
    for (size_t s = 0; s < secs.size(); ++s)
        for (uint32_t k = secs[s].first; k < secs[s].first + secs[s].count && k < ni; ++k) {
            if (idx[k] >= nv) continue;
            float pos[3];
            std::memcpy(pos, verts + size_t(idx[k]) * vsz, 12);
            Vec3& lo = m.secMin[s];
            Vec3& hi = m.secMax[s];
            lo = {std::min(lo.x, pos[0]), std::min(lo.y, pos[1]), std::min(lo.z, pos[2])};
            hi = {std::max(hi.x, pos[0]), std::max(hi.y, pos[1]), std::max(hi.z, pos[2])};
        }
    glGenVertexArrays(1, &m.vao);
    glBindVertexArray(m.vao);
    glGenBuffers(1, &m.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, nv * vsz, verts, GL_STATIC_DRAW);
    glGenBuffers(1, &m.ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, size_t(ni) * 4, idx, GL_STATIC_DRAW);
    const GLsizei v = (GLsizei)vsz;
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, v, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, v, (void*)12);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, v, (void*)24);
    glEnableVertexAttribArray(3); glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, v, (void*)32);
    glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, v, (void*)40);
    if (skinned) {
        glEnableVertexAttribArray(5); glVertexAttribPointer(5, 4, GL_UNSIGNED_BYTE, GL_FALSE, v, (void*)44);
        glEnableVertexAttribArray(6); glVertexAttribPointer(6, 4, GL_UNSIGNED_BYTE, GL_TRUE, v, (void*)48);
    }
    glBindVertexArray(0);
    LOGI("model %s: %u verts %u tris %u sections (made at run time)", name, nv, ni / 3, (unsigned)secs.size());
    return true;
}

// FAR AWAY for a model made at run time (EVERYONE'S OWN CONTROLLER): the lighter triangles over the same vertices
void Renderer::addFar(Model& m, const std::vector<uint32_t>& idx, const std::vector<Section>& secs) {
    if (!m.vao || m.vaoLod || idx.empty() || secs.size() != m.sections.size()) return;
    const GLsizei v = m.skinned ? 52 : 44;
    glGenVertexArrays(1, &m.vaoLod);
    glBindVertexArray(m.vaoLod);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glGenBuffers(1, &m.iboLod);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.iboLod);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * 4, idx.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, v, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, v, (void*)12);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, v, (void*)24);
    glEnableVertexAttribArray(3); glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, v, (void*)32);
    glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, v, (void*)40);
    if (m.skinned) {
        glEnableVertexAttribArray(5); glVertexAttribPointer(5, 4, GL_UNSIGNED_BYTE, GL_FALSE, v, (void*)44);
        glEnableVertexAttribArray(6); glVertexAttribPointer(6, 4, GL_UNSIGNED_BYTE, GL_TRUE, v, (void*)48);
    }
    glBindVertexArray(0);
    m.lodSections = secs;
    m.lodType = GL_UNSIGNED_INT;
    LOGI("model: %u triangles far away", (unsigned)(idx.size() / 3));
}

// a model's vertices replaced in place (THE LIVE HAND: the same count and layout, posed on the CPU)
void Renderer::updateVertices(Model& m, const void* verts, size_t bytes) {
    if (!m.vbo) return;
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)bytes, verts);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

// a model's buffers and vertex arrays freed, and the textures made for it alone; m left empty
void Renderer::freeModel(Model& m) {
    if (m.vaoLod) glDeleteVertexArrays(1, &m.vaoLod);
    if (m.iboLod) glDeleteBuffers(1, &m.iboLod);
    if (m.vao) glDeleteVertexArrays(1, &m.vao);
    if (m.vbo) glDeleteBuffers(1, &m.vbo);
    if (m.ibo) glDeleteBuffers(1, &m.ibo);
    for (GLuint t : m.ownTextures) glDeleteTextures(1, &t);
    m = Model();
}

// a texture from RGBA8 pixels in memory (mipmapped, repeating), not cached: its owner frees it
GLuint Renderer::createTexture(int w, int h, const uint8_t* rgba, bool srgb) {
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    return t;
}

// THE RIM LIGHT ON A FACE (0.3.29): how much of the team-colour rim light (the main shader) each skin point takes, in its
// vertex colour's g, which the avatars' lighting doesn't otherwise read (r is the baked occlusion). A head's skin takes
// it where its surface follows the head's broad shape, the outline the rim is for, and none in the face's folds: where
// the lips meet, under the nose, round the lids. Seen from in front those are edge-on too, and the rim lit them as an
// outline: a bright line between the lips in the team's colour, on every face (the owner, 2026-12-04, FACE 6 in the
// builder's mirror). The broad shape: the skin's normals smoothed, each point with its neighbours, 8 times (about 3 cm
// on these heads, whose edges are about 1 cm); the share is smoothstep(0.6, 0.9) of the two normals' dot. Any other
// skin takes all of it (255). Worked out as each model loads: the files stay as they are
static void rimShares(uint8_t* verts, uint32_t nv, size_t vsz, const uint8_t* idx, uint32_t ni, const Model& m, bool head) {
    std::vector<uint32_t> tri;   // the skin's triangles
    for (const Section& s : m.sections) {
        if (s.material >= m.mats.size() || matChannel(m.mats[s.material].flags) != 4) continue;   // (avatar.h CH_SKIN)
        for (uint32_t k = s.first; k + 3 <= s.first + s.count && k + 3 <= ni; k += 3) {
            uint32_t t[3];
            std::memcpy(t, idx + size_t(k) * 4, 12);
            if (t[0] < nv && t[1] < nv && t[2] < nv) tri.insert(tri.end(), t, t + 3);
        }
    }
    if (tri.empty()) return;
    std::vector<uint32_t> pts(tri);   // the skin's points
    std::sort(pts.begin(), pts.end());
    pts.erase(std::unique(pts.begin(), pts.end()), pts.end());
    if (!head) {
        for (uint32_t v : pts) verts[size_t(v) * vsz + 41] = 255;
        return;
    }
    auto at = [&](uint32_t v, int off) { float f; std::memcpy(&f, verts + size_t(v) * vsz + off, 4); return f; };   // (p 0, n 12)
    // the copies of a point (the texture's seams) welded by position
    std::vector<uint32_t> order(pts);
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
        for (int k = 0; k < 3; ++k) { const float x = at(a, 4 * k), y = at(b, 4 * k); if (x != y) return x < y; }
        return a < b;
    });
    std::vector<int> weld(nv, -1);
    int nw = 0;
    for (size_t i = 0; i < order.size(); ++i) {
        const uint32_t v = order[i], u = i ? order[i - 1] : v;
        weld[v] = i && at(u, 0) == at(v, 0) && at(u, 4) == at(v, 4) && at(u, 8) == at(v, 8) ? weld[u] : nw++;
    }
    auto unit = [](std::vector<float>& V) {
        for (size_t i = 0; i + 2 < V.size(); i += 3) {
            const float l = std::sqrt(V[i] * V[i] + V[i + 1] * V[i + 1] + V[i + 2] * V[i + 2]);
            if (l > 1e-9f) { V[i] /= l; V[i + 1] /= l; V[i + 2] /= l; }
        }
    };
    std::vector<float> S(size_t(nw) * 3, 0.f), acc;
    for (uint32_t v : pts) for (int a = 0; a < 3; ++a) S[size_t(weld[v]) * 3 + a] += at(v, 12 + 4 * a);
    unit(S);
    std::vector<std::pair<int, int>> E;   // the welded skin's edges, each once
    E.reserve(tri.size());
    for (size_t t = 0; t + 2 < tri.size(); t += 3)
        for (int c = 0; c < 3; ++c) {
            const int a = weld[tri[t + c]], b = weld[tri[t + (c + 1) % 3]];
            if (a != b) E.push_back({std::min(a, b), std::max(a, b)});
        }
    std::sort(E.begin(), E.end());
    E.erase(std::unique(E.begin(), E.end()), E.end());
    for (int it = 0; it < 8; ++it) {
        acc = S;
        for (const auto& e : E)
            for (int a = 0; a < 3; ++a) {
                acc[size_t(e.first) * 3 + a] += S[size_t(e.second) * 3 + a];
                acc[size_t(e.second) * 3 + a] += S[size_t(e.first) * 3 + a];
            }
        unit(acc);
        S.swap(acc);
    }
    for (uint32_t v : pts) {
        const float n[3] = {at(v, 12), at(v, 16), at(v, 20)}, *s = &S[size_t(weld[v]) * 3];
        const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        const float dt = l > 1e-9f ? (n[0] * s[0] + n[1] * s[1] + n[2] * s[2]) / l : 1.f;
        const float t = std::min(1.f, std::max(0.f, (dt - 0.6f) / 0.3f));
        verts[size_t(v) * vsz + 41] = uint8_t(std::lround(255.f * t * t * (3.f - 2.f * t)));
    }
}

// CODE RAIN: a skinned part's end as rings (Model::rainRing): the surface's points (not its glow) within 1.5 cm of its
// lowest; two rings, one each side, where nothing of it crosses the middle (two legs), else one (a skirt's, a cloak's
// hem); each ring's sectors where the points are (a cloak open in front, pteruges with gaps between them)
static void rainShape(const uint8_t* verts, uint32_t nv, size_t vsz, const uint8_t* idx, uint32_t ni, Model& m) {
    float end = 1e9f;
    for (size_t i = 0; i < m.sections.size(); ++i)
        if (m.mats[m.sections[i].material].shader != SH_ADDITIVE) end = std::min(end, m.secMin[i].y);
    if (end > 1e8f) return;
    std::vector<uint8_t> near(nv, 0);
    for (const Section& sec : m.sections) {
        if (m.mats[sec.material].shader == SH_ADDITIVE) continue;
        for (uint32_t k = sec.first; k < sec.first + sec.count && k < ni; ++k) {
            uint32_t vi; std::memcpy(&vi, idx + size_t(k) * 4, 4);
            if (vi >= nv || near[vi]) continue;
            float pos[3]; std::memcpy(pos, verts + size_t(vi) * vsz, 12);
            if (pos[1] < end + 0.015f) near[vi] = 1;
        }
    }
    bool middle = false;
    float lo[2][2] = {{1e9f, 1e9f}, {1e9f, 1e9f}}, hi[2][2] = {{-1e9f, -1e9f}, {-1e9f, -1e9f}};
    for (uint32_t i = 0; i < nv; ++i) {
        if (!near[i]) continue;
        float pos[3]; std::memcpy(pos, verts + size_t(i) * vsz, 12);
        middle |= std::fabs(pos[0]) < 0.012f;
    }
    const int n = middle ? 1 : 2;
    for (uint32_t i = 0; i < nv; ++i) {
        if (!near[i]) continue;
        float pos[3]; std::memcpy(pos, verts + size_t(i) * vsz, 12);
        const int g = n == 1 ? 0 : pos[0] > 0.f ? 1 : 0;
        lo[g][0] = std::min(lo[g][0], pos[0]); hi[g][0] = std::max(hi[g][0], pos[0]);
        lo[g][1] = std::min(lo[g][1], pos[2]); hi[g][1] = std::max(hi[g][1], pos[2]);
    }
    int k = 0;
    for (int g = 0; g < n; ++g) {
        if (lo[g][0] > hi[g][0]) continue;
        RainShape& r = m.rainRing[k];
        r.cx = 0.5f * (lo[g][0] + hi[g][0]); r.cz = 0.5f * (lo[g][1] + hi[g][1]);
        r.rx = std::max(0.015f, 0.5f * (hi[g][0] - lo[g][0])); r.rz = std::max(0.015f, 0.5f * (hi[g][1] - lo[g][1]));
        r.y = end;
        r.mask = 0;
        for (uint32_t i = 0; i < nv; ++i) {
            if (!near[i]) continue;
            float pos[3]; std::memcpy(pos, verts + size_t(i) * vsz, 12);
            if (n == 2 && (pos[0] > 0.f ? 1 : 0) != g) continue;
            const float a = std::atan2((pos[2] - r.cz) / r.rz, (pos[0] - r.cx) / r.rx) + 3.14159265f;
            r.mask |= 1u << (std::min(15, std::max(0, (int)(a * 16.f / 6.2831853f))));
        }
        ++k;
    }
    for (int i = 0; i < k; ++i) {   // (a ring's points a sector or two apart: the sectors between them covered too)
        const uint32_t v = m.rainRing[i].mask;
        m.rainRing[i].mask = (v | ((v << 1) | (v >> 15)) | ((v >> 1) | (v << 15))) & 0xFFFFu;
    }
    m.rainRings = k;
}

bool Renderer::loadModel(const char* name, Model& m) {
    std::vector<uint8_t> d;
    std::string path = std::string(name) + ".mdl";
    if (!assetRead(path, d) || !unpackModel(d) || d.size() < 24 || std::memcmp(d.data(), "SMDL", 4) != 0) {   // (a slim one expanded)
        LOGE("failed to load model %s", path.c_str());
        return false;
    }
    uint32_t hdr[5];
    std::memcpy(hdr, d.data() + 4, sizeof hdr);
    uint32_t nv = hdr[1], ni = hdr[2], ns = hdr[3], nm = hdr[4];
    const uint8_t* p = d.data() + 24;
    m.skinned = hdr[0] >= 3;
    const size_t vsz = m.skinned ? 52 : 44;
    const uint8_t* verts = p; p += nv * vsz;
    const uint8_t* idx = p; p += ni * 4;
    m.sections.resize(ns);
    std::memcpy(m.sections.data(), p, ns * 12); p += ns * 12;
    m.mats.resize(nm);
    for (uint32_t i = 0; i < nm; ++i) {
        Material& mt = m.mats[i];
        std::memcpy(&mt.shader, p, 4); p += 4;
        std::memcpy(mt.tint, p, 16); p += 16;
        std::memcpy(mt.emissive, p, 16); p += 16;
        std::memcpy(&mt.uv, p, 4); p += 4;
        std::memcpy(&mt.flags, p, 4); p += 4;
        char dn[65] = {}, mn[65] = {};
        std::memcpy(dn, p, 64); p += 64;
        std::memcpy(mn, p, 64); p += 64;
        mt.diffuse = loadTexture(dn, true);
        mt.mask = loadTexture(mn, false);
        mt.eye = std::strstr(dn, "eye") || std::strstr(dn, "iris");   // (THE EYES: the heads' eyeballs, by their texture)
    }
    for (int i = 0; i < kLidCount; ++i)   // (BLINKING: a head with its own eyes and lids)
        if (std::strcmp(name, kLids[i].model) == 0) m.lid = i;
    // FACE 5 and 6 (0.3.27) take the same lighting as every face (0.3.28; the owner, 2026-11-29, in the headset: kept
    // in the 0.3.27 lighting, their heads no longer matched the neck under them: a line where they meet). Their
    // normals are no further off than FACE 1's; the faceted jaw was feminine FACE 5's shape (tools/smooth_jaw.py),
    // and their painted skin is never tinted (charTint: untextured skin only). Model::ownSkin stays for a face that needs it
    m.bmin = {1e9f, 1e9f, 1e9f}; m.bmax = {-1e9f, -1e9f, -1e9f};
    for (uint32_t i = 0; i < nv; ++i) {
        float pos[3]; std::memcpy(pos, verts + i * vsz, 12);
        m.bmin = {std::min(m.bmin.x, pos[0]), std::min(m.bmin.y, pos[1]), std::min(m.bmin.z, pos[2])};
        m.bmax = {std::max(m.bmax.x, pos[0]), std::max(m.bmax.y, pos[1]), std::max(m.bmax.z, pos[2])};
    }
    m.secMin.assign(ns, Vec3{1e9f, 1e9f, 1e9f});
    m.secMax.assign(ns, Vec3{-1e9f, -1e9f, -1e9f});
    for (uint32_t s = 0; s < ns; ++s) {
        const Section& sec = m.sections[s];
        for (uint32_t k = sec.first; k < sec.first + sec.count && k < ni; ++k) {
            uint32_t vi; std::memcpy(&vi, idx + size_t(k) * 4, 4);
            if (vi >= nv) continue;
            float pos[3]; std::memcpy(pos, verts + size_t(vi) * vsz, 12);
            Vec3& lo = m.secMin[s]; Vec3& hi = m.secMax[s];
            lo = {std::min(lo.x, pos[0]), std::min(lo.y, pos[1]), std::min(lo.z, pos[2])};
            hi = {std::max(hi.x, pos[0]), std::max(hi.y, pos[1]), std::max(hi.z, pos[2])};
        }
    }
    if (m.skinned) rainShape(verts, nv, vsz, idx, ni, m);   // (CODE RAIN: where its surface ends)
    rimShares(d.data() + 24, nv, vsz, idx, ni, m, std::strncmp(name, "av_bhead_", 9) == 0);   // (THE RIM LIGHT ON A FACE)
    glGenVertexArrays(1, &m.vao);
    glBindVertexArray(m.vao);
    glGenBuffers(1, &m.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, nv * vsz, verts, GL_STATIC_DRAW);
    // THE FLOOR IN ONE PASS (main.cpp floorBakeReady): the floor's upright faces, each section's, again after the rest
    // (Model::sideSections: its tiles' sides, the seams' dark edge seen at an angle, which a bake from above can't see)
    std::vector<uint32_t> sides;
    m.sideSections.clear();
    if (std::strcmp(name, "floor") == 0 && !m.skinned) {
        for (uint32_t s = 0; s < ns; ++s) {
            const Section& sec = m.sections[s];
            Section out{ni + (uint32_t)sides.size(), 0, sec.material};
            for (uint32_t k = sec.first; k + 3 <= sec.first + sec.count && k + 3 <= ni; k += 3) {
                uint32_t vi[3];
                std::memcpy(vi, idx + size_t(k) * 4, 12);
                if (vi[0] >= nv || vi[1] >= nv || vi[2] >= nv) continue;
                float P[3][3];
                for (int j = 0; j < 3; ++j) std::memcpy(P[j], verts + size_t(vi[j]) * vsz, 12);
                const Vec3 e1{P[1][0] - P[0][0], P[1][1] - P[0][1], P[1][2] - P[0][2]};
                const Vec3 e2{P[2][0] - P[0][0], P[2][1] - P[0][1], P[2][2] - P[0][2]};
                const Vec3 n = cross(e1, e2);
                const float len = length(n);
                if (len > 1e-12f && std::fabs(n.y) < 0.5f * len) { sides.insert(sides.end(), vi, vi + 3); out.count += 3; }
            }
            m.sideSections.push_back(out);
        }
    }
    glGenBuffers(1, &m.ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (ni + sides.size()) * 4, nullptr, GL_STATIC_DRAW);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, ni * 4, idx);
    if (!sides.empty()) glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, ni * 4, sides.size() * 4, sides.data());
    auto attribs = [&]() {   // (the vertex layout, on whichever vertex array is bound)
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, vsz, (void*)0);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, vsz, (void*)12);
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, vsz, (void*)24);
        glEnableVertexAttribArray(3); glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, vsz, (void*)32);
        glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, vsz, (void*)40);
        if (m.skinned) {
            glEnableVertexAttribArray(5); glVertexAttribPointer(5, 4, GL_UNSIGNED_BYTE, GL_FALSE, vsz, (void*)44);
            glEnableVertexAttribArray(6); glVertexAttribPointer(6, 4, GL_UNSIGNED_BYTE, GL_TRUE, vsz, (void*)48);
        }
    };
    attribs();
    glBindVertexArray(0);
    // FAR AWAY: <model>.lod, the lighter triangles over the same vertices (a second vertex array, the same buffer)
    std::vector<uint8_t> ld;
    m.vaoLod = m.iboLod = 0;
    m.lodSections.clear();
    m.lodType = 0;
    if (assetRead(std::string(name) + ".lod", ld) && ld.size() >= 16 && std::memcmp(ld.data(), "SLOD", 4) == 0) {
        uint32_t lv = 0, lns = 0, lni = 0;
        std::memcpy(&lv, ld.data() + 4, 4);
        std::memcpy(&lns, ld.data() + 8, 4);
        const size_t isz = lv == 2 ? 2 : 4, at = 12 + size_t(lns) * 8;
        if (lns == ns && ld.size() >= at + 4) std::memcpy(&lni, ld.data() + at, 4);
        if ((lv == 1 || lv == 2) && lns == ns && ld.size() >= at + 4 + size_t(lni) * isz) {
            m.lodSections.resize(ns);
            bool ok = true;
            for (uint32_t s = 0; s < ns; ++s) {
                uint32_t fc[2];
                std::memcpy(fc, ld.data() + 12 + size_t(s) * 8, 8);
                m.lodSections[s] = {fc[0], fc[1], m.sections[s].material};
                ok &= size_t(fc[0]) + fc[1] <= lni;
            }
            if (ok) {
                glGenVertexArrays(1, &m.vaoLod);
                glBindVertexArray(m.vaoLod);
                glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
                glGenBuffers(1, &m.iboLod);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.iboLod);
                glBufferData(GL_ELEMENT_ARRAY_BUFFER, size_t(lni) * isz, ld.data() + at + 4, GL_STATIC_DRAW);
                attribs();
                glBindVertexArray(0);
                m.lodType = isz == 2 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
            } else {
                m.lodSections.clear();
                LOGE("model %s: its .lod doesn't fit it", name);
            }
        }
    }
    LOGI("model %s: %u verts %u tris %u sections %u mats%s", name, nv, ni / 3, ns, nm, m.vaoLod ? " (+ far)" : "");
    return true;
}

// Blending writes the image's alpha too, as premultiplied coverage, so PASSTHROUGH can show the room where nothing is
// drawn: translucent surfaces add their coverage, additive light adds colour and leaves the coverage alone (glows
// brighten the room behind them). With an opaque background the colours are exactly as before.
static void blendAlpha() { glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA); }
static void blendAdditive() { glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE); }

void Renderer::buildPrimitive(Model& m, const std::vector<float>& v, const std::vector<uint32_t>& idx) {
    // v: pos3 nrm3 uv2 per vertex -> expand to the 44-byte layout
    size_t nv = v.size() / 8;
    std::vector<uint8_t> buf(nv * 44, 0);
    for (size_t i = 0; i < nv; ++i) {
        std::memcpy(&buf[i * 44], &v[i * 8], 32);
        std::memcpy(&buf[i * 44 + 32], &v[i * 8 + 6], 8);
        std::memset(&buf[i * 44 + 40], 255, 4);
    }
    glGenVertexArrays(1, &m.vao);
    glBindVertexArray(m.vao);
    glGenBuffers(1, &m.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, buf.size(), buf.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &m.ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * 4, idx.data(), GL_STATIC_DRAW);
    const GLsizei s = 44;
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, s, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, s, (void*)12);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, s, (void*)24);
    glEnableVertexAttribArray(3); glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, s, (void*)32);
    glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, s, (void*)40);
    glBindVertexArray(0);
    m.sections = {{0, (uint32_t)idx.size(), 0}};
    m.mats.resize(1);
}

// 5x7 fallback font for ' '..'Z' (LSB = top row), downsampled from our own stroke font (tools/gen_open_textures.py
// font()); used when an asset set has no open_font texture.
static const uint8_t kFont[59][5] = {
    {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x7F,0x7F,0x14},
    {0x6E,0x6B,0x7F,0x6B,0x3B},{0x63,0x33,0x1C,0x66,0x63},{0x7E,0x4F,0x5F,0x73,0x70},{0x00,0x00,0x07,0x00,0x00},
    {0x00,0x3E,0x7F,0x41,0x00},{0x00,0x41,0x7F,0x3E,0x00},{0x04,0x1C,0x7E,0x1C,0x04},{0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x00,0x40,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x00,0x40,0x00,0x00},{0x40,0x70,0x1C,0x07,0x01},
    {0x7F,0x71,0x5D,0x45,0x7F},{0x00,0x43,0x7F,0x40,0x40},{0x43,0x61,0x71,0x59,0x4F},{0x41,0x41,0x4D,0x4F,0x7B},
    {0x38,0x3C,0x36,0x7F,0x30},{0x4F,0x49,0x49,0x49,0x79},{0x7F,0x49,0x49,0x49,0x79},{0x01,0x41,0x71,0x1D,0x07},
    {0x7F,0x49,0x49,0x49,0x7F},{0x4F,0x59,0x59,0x59,0x7F},{0x00,0x00,0x26,0x00,0x00},{0x00,0x00,0x66,0x00,0x00},
    {0x08,0x1C,0x34,0x22,0x62},{0x14,0x14,0x14,0x14,0x14},{0x62,0x22,0x34,0x1C,0x08},{0x03,0x01,0x79,0x09,0x0F},
    {0x7F,0x7D,0x77,0x7D,0x7F},{0x7F,0x09,0x09,0x09,0x7F},{0x7F,0x49,0x49,0x49,0x7F},{0x7F,0x41,0x41,0x41,0x41},
    {0x7F,0x41,0x41,0x41,0x7F},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},{0x7F,0x41,0x49,0x49,0x79},
    {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x60,0x41,0x41,0x41,0x7F},{0x7F,0x1C,0x34,0x62,0x41},
    {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x06,0x0C,0x06,0x7F},{0x7F,0x06,0x1C,0x30,0x7F},{0x7F,0x41,0x41,0x41,0x7F},
    {0x7F,0x09,0x09,0x09,0x0F},{0x7F,0x41,0x41,0x61,0x7F},{0x7F,0x09,0x19,0x39,0x6F},{0x4F,0x49,0x49,0x49,0x79},
    {0x01,0x01,0x7F,0x01,0x01},{0x7F,0x40,0x40,0x40,0x7F},{0x0F,0x3C,0x60,0x3C,0x0F},{0x7F,0x78,0x1C,0x78,0x7F},
    {0x63,0x3E,0x1C,0x3E,0x63},{0x03,0x06,0x7C,0x06,0x03},{0x61,0x71,0x5D,0x47,0x43}};
static GLuint g_fontTex = 0;
static GLuint g_softTex[2] = {0, 0};   // gaussian blob, soft ring
static GLint g_uUVRect = -1;

// THE CUTAWAY's discard only where there can be a cutaway: the PC window's preset cameras (main.cpp: dcCut). A headset's
// programs, every one, are made without it (PA_NOCUT): on the Adreno a program that can discard isn't tested for depth
// early, so what a nearer surface hides was shaded anyway (the PICO session's find, 2026-12-12; MOJO, the arena's lean
// programs with it and without, held still, six times each: 6.90-7.00 ms a frame against 6.37-6.65)
#ifdef __ANDROID__
static const char* const kHeadsetDefs = "#define PA_NOCUT 1\n";
#else
static const char* const kHeadsetDefs = "";
#endif
static std::string withDefs(const char* src, const std::string& defs) {   // (after the #version line)
    std::string s(src);
    const size_t nl = s.find('\n');
    s.insert(nl == std::string::npos ? s.size() : nl + 1, defs);
    return s;
}

// THE LEAN SHADER (Renderer::setLeanEnvironment): kVS and kFS with PA_LEAN defined, after their #version line
static std::string leanSource(const char* src, int sh, bool noGloss = false, bool envMath = false, bool floorBake = false,
                              bool inst = false) {
    std::string s(src);
    const size_t nl = s.find('\n');
    std::string defs = std::string("#define PA_LEAN 1\n") + kHeadsetDefs;
    if (sh >= 0) defs += "#define PA_SH " + std::to_string(sh) + "\n";
    if (noGloss) defs += "#define PA_NOGLOSS 1\n";
    if (envMath) defs += "#define PA_ENVMATH 1\n";
    if (floorBake) defs += "#define PA_FLOORBAKE 1\n";
    if (inst) defs += "#define PA_INST 1\n";
    s.insert(nl == std::string::npos ? s.size() : nl + 1, defs);
    return s;
}

void Renderer::initLean() {
    for (LeanVar& v : lean_) v = LeanVar();   // (a new context: the last one's names are stale, not deleted)
    leanReady_ = false;
    static const int kKind[kLeanVars] = {SH_LIT, SH_COURTMASK, SH_ADDITIVE, SH_UNLIT, SH_LIGHTMAP, SH_ARENA_REFLECTION, SH_LIT};
    static const char* const kNames[kLeanU] = {"uMVP", "uModel", "uShader", "uTint", "uEmissive", "uUV", "uUVRect",
        "uHasDiffuse", "uHasMask", "uVColFade", "uVColTint", "uUVOff", "uErode", "uSoftLine", "uEyeM", "uRefl", "uEye",
        "uSoftMin", "uLightDir", "uTeam0", "uTeam1", "uGrade", "uGradeK", "uCutN", "uCut", "uCutY", "uRoof", "uFloorBake", "uPortal", "uSolidA", "uPortalWin"};
    const std::string vsSrc = leanSource(kVS, -1);
    const GLuint vs = compile(GL_VERTEX_SHADER, vsSrc.c_str());
    const std::string vsInst = leanSource(kVS, -1, false, false, false, true);
    for (int i = 0; i <= kLeanInst; ++i) {   // (then 383's one program; the lightmap's worked out, GPU PROFILE; then
                                                 //  THE FLOOR IN ONE PASS's)
        const bool inst = i == kLeanInst;   // (MANY AT ONCE: the additive kind's, its own vertex shader)
        const int kind = inst ? int(SH_ADDITIVE) : i < kLeanVars ? kKind[i] : i == kLeanVars ? -1 : int(SH_LIGHTMAP);
        const std::string fs = leanSource(kFS, kind, i == kLeanVars - 1, i == kLeanVars + 1, i == kLeanVars + 2, inst);   // (kind 6: lit, no gloss)
        GLuint p = glCreateProgram();
        glAttachShader(p, inst ? compile(GL_VERTEX_SHADER, vsInst.c_str()) : vs);
        glAttachShader(p, compile(GL_FRAGMENT_SHADER, fs.c_str()));
        glLinkProgram(p);
        GLint ok = 0;
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) {   // (no lean programs: everything drawn with the main one, as before)
            char buf[2048];
            glGetProgramInfoLog(p, sizeof buf, nullptr, buf);
            LOGE("lean program %d link failed: %s", kind, buf);
            glDeleteProgram(p);
            // (GPU PROFILE's two (383's one program, the lightmap's worked out) and THE FLOOR IN ONE PASS's are
            // optional: left empty, draws take the kind's own program and the floor is drawn as before (floorBakeBegin
            // asks for its slot). One of them failing had turned every lean program off; the code review, 2026-12-12)
            if (i >= kLeanVars) continue;
            for (LeanVar& v : lean_) { if (v.prog) glDeleteProgram(v.prog); v = LeanVar(); }
            leanOn_ = false;
            return;
        }
        LeanVar& v = lean_[i];
        for (int k = 0; k < kLeanU; ++k) v.loc[k] = glGetUniformLocation(p, kNames[k]);
        glUseProgram(p);
        glUniform1i(glGetUniformLocation(p, "uArenaCube"), 9);
        glUniform1i(glGetUniformLocation(p, "uDiffuse"), 0);
        glUniform1i(glGetUniformLocation(p, "uMask"), 1);
        glUniform1i(glGetUniformLocation(p, "uEnvCube"), 10);
        v.prog = p;
        v.gen = globalsGen_ - 1;   // (its eye, light, teams, grade and cutaway: at its first draw)
    }
    glUseProgram(prog_);
    leanReady_ = true;
    if (const char* e = std::getenv("PA_LEAN_ENV")) leanOn_ = e[0] == '1';   // (the PC: to compare pictures)
}

// before a draw through the lean program (bound): the main program's values for what it reads. draw()'s own go through
// su*(), so ucache_ holds them (a place past it: asked of GL); the eye's and the cutaway's from what beginEye and setCut
// were given, again only when those have been called since
void Renderer::leanSync(LeanVar& lv, const Mat4& mvp, const Mat4& model) {
    glUniformMatrix4fv(lv.loc[LU_MVP], 1, GL_FALSE, mvp.m);
    glUniformMatrix4fv(lv.loc[LU_MODEL], 1, GL_FALSE, model.m);
    struct M { int k; GLint main; int n; bool isInt; };
    const M mirror[] = {{LU_SHADER, uShader_, 1, true}, {LU_TINT, uTint_, 4, false}, {LU_EMISSIVE, uEmissive_, 4, false},
        {LU_UV, uUV_, 1, true}, {LU_UVRECT, g_uUVRect, 4, false}, {LU_HASDIFFUSE, uHasDiffuse_, 1, true},
        {LU_HASMASK, uHasMask_, 1, true}, {LU_VCOLFADE, uVColFade_, 1, true}, {LU_VCOLTINT, uVColTint_, 1, true},
        {LU_UVOFF, uUVOff_, 2, false}, {LU_ERODE, uErode_, 1, false}, {LU_SOFTLINE, uSoftLine_, 1, true},
        {LU_EYEM, uEyeM_, 3, false}, {LU_REFL, uRefl_, 2, false}, {LU_PORTAL, uPortal_, 4, false}, {LU_SOLIDA, uSolidA_, 1, false}, {LU_PORTALWIN, uPortalWin_, 4, false}};
    for (const M& m : mirror) {
        const GLint l = lv.loc[m.k];
        if (l < 0 || m.main < 0) continue;
        UVal v;
        if (m.main < kUCache && ucache_[m.main].n == m.n) v = ucache_[m.main];
        else {
            v.n = m.n; v.isInt = m.isInt;
            if (m.isInt) glGetUniformiv(prog_, m.main, &v.i); else glGetUniformfv(prog_, m.main, v.f);
        }
        UVal& c = lv.val[m.k];
        if (c.n == v.n && (m.isInt ? c.i == v.i : std::memcmp(c.f, v.f, sizeof(float) * v.n) == 0)) continue;
        c = v;
        if (m.isInt) glUniform1i(l, v.i);
        else if (v.n == 1) glUniform1f(l, v.f[0]);
        else if (v.n == 2) glUniform2f(l, v.f[0], v.f[1]);
        else if (v.n == 3) glUniform3f(l, v.f[0], v.f[1], v.f[2]);
        else glUniform4f(l, v.f[0], v.f[1], v.f[2], v.f[3]);
    }
    if (lv.gen != globalsGen_) {
        lv.gen = globalsGen_;
        glUniform3f(lv.loc[LU_EYE], eye_.x, eye_.y, eye_.z);
        glUniform1f(lv.loc[LU_SOFTMIN], softMin_);
        const Vec3 l = normalize(Vec3{0.3f, -1.0f, 0.2f});
        glUniform3f(lv.loc[LU_LIGHTDIR], l.x, l.y, l.z);
        glUniform4fv(lv.loc[LU_TEAM0], 1, team0_);
        glUniform4fv(lv.loc[LU_TEAM1], 1, team1_);
        glUniform1f(lv.loc[LU_GRADE], grade_ ? 1.f : 0.f);
        glUniform2f(lv.loc[LU_GRADEK], gradeExp_, gradeSat_);
        glUniform1i(lv.loc[LU_CUTN], cutN_);
        if (cutN_ > 0) glUniform4fv(lv.loc[LU_CUT], cutN_, cut_[0]);
        glUniform4fv(lv.loc[LU_ROOF], 1, roof_);
        glUniform3fv(lv.loc[LU_CUTY], 1, cutY_);
    }
}

// a main program's uniform: its place in the standard program (in the member, for draw() and su*()), and its name, to
// find it in AVATAR LIGHT's program
void Renderer::mainLoc(GLint& l, const char* name) {
    l = glGetUniformLocation(prog_, name);
    if (mainN_ >= kMainU) { LOGE("main program: more than %d uniforms (render.h kMainU)", kMainU); return; }
    mainPtr_[mainN_] = &l;
    mainName_[mainN_] = name;
    mainLoc_[0][mainN_] = l;
    ++mainN_;
}

// a main program's samplers and starting values (it bound, its places in the members)
void Renderer::mainDefaults(GLuint p) {
    static const struct { const char* name; int unit; } kSamplers[] = {{"uDiffuse", 0}, {"uMask", 1}, {"uPatternTex", 2},
        {"uFabric", 3}, {"uTuckTex", 4}, {"uDecalTex", 5}, {"uSwTex", 6}, {"uShapeTex", 7}, {"uLidTex", 8},
        {"uArenaCube", 9}, {"uEnvCube", 10}};
    for (const auto& k : kSamplers) glUniform1i(glGetUniformLocation(p, k.name), k.unit);
    su1i(uVColFade_, 0);
    su1i(uVColTint_, 0);
    su1i(uDecals_, 0);
    su1i(uTuck_, 0);
    su4f(uLid_, 0, 0, 0, 0);
    su4f(uLidS_, 0, 0, 0, 0);
    su1i(uPattern_, 0);
    su4f(g_uUVRect, 1, 1, 0, 0);
}

// AVATAR LIGHT's program: the main shaders with PA_AVLIGHT (0.3.28's avatar lighting, no blinking). Made the first time a
// draw asks for it; if it can't be made, the standard program draws on (logged once)
bool Renderer::initAvLight() {
    avTried_ = true;
    const std::string defs = std::string("#define PA_AVLIGHT 1\n") + kHeadsetDefs;
    const std::string vs = withDefs(kVS, defs), fs = withDefs(kFS, defs);
    GLuint p = glCreateProgram();
    const GLuint v = compile(GL_VERTEX_SHADER, vs.c_str()), f = compile(GL_FRAGMENT_SHADER, fs.c_str());
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[2048];
        glGetProgramInfoLog(p, sizeof buf, nullptr, buf);
        LOGE("avatar light: program link failed: %s", buf);
        glDeleteProgram(p);
        glUseProgram(prog_);
        return false;
    }
    for (int i = 0; i < mainN_; ++i) mainLoc_[1][i] = glGetUniformLocation(p, mainName_[i]);
    for (UVal& u : ucacheAll_[1]) u = UVal();
    avProg_ = p;
    avGen_ = globalsGen_ - 1;   // (its eye, light, teams, grade and cutaway: as it is first bound)
    useMain(1);
    mainDefaults(p);
    glUniform1f(glGetUniformLocation(p, "uArenaMaxLod"), arenaMaxLod_);
    useMain(0);
    LOGI("avatar light: ready");
    return true;
}

bool Renderer::initDissolve(int av) {
    disTried_[av] = true;
    const std::string defs = std::string("#define PA_DISSOLVE 1\n") + (av ? "#define PA_AVLIGHT 1\n" : "") + kHeadsetDefs;
    std::string vs = withDefs(kVS, defs), fs = withDefs(kFS, defs);
    GLuint p = 0, v = 0, f = 0;
    GLint ok = 0;
    auto make = [&] {
        p = glCreateProgram();
        v = compile(GL_VERTEX_SHADER, vs.c_str());
        f = compile(GL_FRAGMENT_SHADER, fs.c_str());
        if (v) glAttachShader(p, v);
        if (f) glAttachShader(p, f);
        glLinkProgram(p);
        if (v) glDeleteShader(v);
        if (f) glDeleteShader(f);
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
    };
    make();
#ifdef _WIN32
    // (AMD's PC driver says it has the extension and then doesn't know gl_SampleMask (astrobleem's log, 2026-12-28); in
    // GLSL ES 3.20 the variable is the language's own. Asked for only once the first way has failed)
    if (!ok || !v || !f) {
        glDeleteProgram(p);
        for (std::string* q : {&vs, &fs}) q->replace(0, q->find('\n'), "#version 320 es");
        LOGI("code rain: dissolve program %d again, as GLSL ES 3.20", av);
        make();
    }
#endif
    const int was = mainCur_;
    if (!ok || !v || !f) {
        char buf[2048] = "";
        glGetProgramInfoLog(p, sizeof buf, nullptr, buf);
        LOGE("code rain: dissolve program %d failed (the plain one draws on): %s", av, buf);
        glDeleteProgram(p);
        mainCur_ = -1; useMain(was);
        return false;
    }
    const int idx = 2 + av;
    for (int i = 0; i < mainN_; ++i) mainLoc_[idx][i] = glGetUniformLocation(p, mainName_[i]);
    for (UVal& u : ucacheAll_[idx]) u = UVal();
    disProg_[av] = p;
    disGen_[av] = globalsGen_ - 1;
    useMain(idx);
    mainDefaults(p);
    glUniform1f(glGetUniformLocation(p, "uArenaMaxLod"), arenaMaxLod_);
    useMain(was);
    LOGI("code rain: dissolve program %d ready", av);
    return true;
}

// the main program draws go through: 0 the standard one, 1 AVATAR LIGHT's, 2 and 3 their DISSOLVE (CODE RAIN) copies. Its uniforms' places into the members, its
// last values for su*(), and beginEye's and setCut's values if they have changed since it was last bound
void Renderer::useMain(int which) {
    const GLuint progs[4] = {prog_, avProg_, disProg_[0], disProg_[1]};
    if (which == mainCur_ || !progs[which]) return;
    glUseProgram(progs[which]);
    for (int i = 0; i < mainN_; ++i) *mainPtr_[i] = mainLoc_[which][i];
    ucache_ = ucacheAll_[which];
    mainCur_ = which;
    unsigned* gen = which == 1 ? &avGen_ : which >= 2 ? &disGen_[which - 2] : nullptr;
    if (gen && *gen != globalsGen_) {
        *gen = globalsGen_;
        glUniform3f(uEye_, eye_.x, eye_.y, eye_.z);
        glUniform1f(uSoftMin_, softMin_);
        const Vec3 l = normalize(Vec3{0.3f, -1.0f, 0.2f});
        glUniform3f(uLightDir_, l.x, l.y, l.z);
        glUniform4fv(uTeam0_, 1, team0_);
        glUniform4fv(uTeam1_, 1, team1_);
        glUniform1f(uGrade_, grade_ ? 1.f : 0.f);
        glUniform2f(uGradeK_, gradeExp_, gradeSat_);
        glUniform1i(uCutN_, cutN_);
        if (cutN_ > 0) glUniform4fv(uCut_, cutN_, cut_[0]);
        glUniform4fv(uRoof_, 1, roof_);
        glUniform3fv(uCutY_, 1, cutY_);
    }
}

bool Renderer::init() {
    // a new context: these hold the last one's texture names (quitting and starting again keeps the process on Quest,
    // and a stale name lands on the new context's texture of that number: the fireballs' glow showed the US flag)
    g_softTex[0] = g_softTex[1] = 0;
    g_fontTex = 0;
    for (GlowRow& r : glowRows_) r = GlowRow();   // (drawGlowRow's: made again on this context)
    prog_ = glCreateProgram();
    const std::string fsMain = withDefs(kFS, kHeadsetDefs);   // (a headset's: no cutaway)
    glAttachShader(prog_, compile(GL_VERTEX_SHADER, kVS));
    glAttachShader(prog_, compile(GL_FRAGMENT_SHADER, fsMain.c_str()));
    glLinkProgram(prog_);
    for (auto& c : ucacheAll_) for (UVal& u : c) u = UVal();   // (a new program: nothing known set)
    ucache_ = ucacheAll_[0];
    mainN_ = mainCur_ = 0;
    avProg_ = 0;   // (AVATAR LIGHT: a new context's, made again when first asked for; the last one's name is stale)
    disProg_[0] = disProg_[1] = 0;   // (CODE RAIN's DISSOLVE: likewise)
    for (RigSent& r : rigSent_) r.b = r.p = r.t = false;
    for (bool& b : armFitLive_) b = false;   // (new programs: their uniforms start at zero)
    disTried_[0] = disTried_[1] = false;
    avTried_ = false;
    GLint ok = 0;
    glGetProgramiv(prog_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[2048];
        glGetProgramInfoLog(prog_, sizeof buf, nullptr, buf);
        LOGE("program link failed: %s", buf);
        return false;
    }
    mainLoc(uMVP_, "uMVP");
    mainLoc(uModel_, "uModel");
    mainLoc(uShader_, "uShader");
    mainLoc(uTint_, "uTint");
    mainLoc(uEmissive_, "uEmissive");
    mainLoc(uUV_, "uUV");
    mainLoc(uHasDiffuse_, "uHasDiffuse");
    mainLoc(uHasMask_, "uHasMask");
    mainLoc(uTeam0_, "uTeam0");
    mainLoc(uTeam1_, "uTeam1");
    mainLoc(uEye_, "uEye");
    mainLoc(uLightDir_, "uLightDir");
    mainLoc(g_uUVRect, "uUVRect");
    mainLoc(uGrade_, "uGrade");
    mainLoc(uGradeK_, "uGradeK");
    mainLoc(uCutN_, "uCutN");
    mainLoc(uCut_, "uCut");
    mainLoc(uCutY_, "uCutY");
    mainLoc(uRoof_, "uRoof");
    for (GLuint& p : postProg_) p = 0;   // (a new context: the passes and their pictures made again when first used)
    for (int i = 0; i < kBloomLevels; ++i) bloomTex_[i] = bloomFbo_[i] = 0;
    bloomW_ = bloomH_ = 0;
    aoTex_[0] = aoTex_[1] = aoFbo_[0] = aoFbo_[1] = 0;
    aoW_ = aoH_ = 0;
    linear_ = nearest_ = 0;
    mainLoc(uVColFade_, "uVColFade");
    mainLoc(uVColTint_, "uVColTint");
    mainLoc(uUVOff_, "uUVOff");
    mainLoc(uErode_, "uErode");
    mainLoc(uSoftLine_, "uSoftLine");
    mainLoc(uEyeM_, "uEyeM");
    mainLoc(uSoftMin_, "uSoftMin");
    mainLoc(uRefl_, "uRefl");
    mainLoc(uPortal_, "uPortal");
    mainLoc(uSolidA_, "uSolidA");
    mainLoc(uPortalWin_, "uPortalWin");
    mainLoc(uShape_, "uShape");
    mainLoc(uShapeMin_, "uShapeMin");
    mainLoc(uShapeInv_, "uShapeInv");
    mainLoc(uRim_, "uRim");
    mainLoc(uRain_, "uRain");
    mainLoc(uRainC_, "uRainC");
    mainLoc(uPattern_, "uPattern");
    mainLoc(uPatCol_, "uPatCol");
    mainLoc(uPatGlow_, "uPatGlow");
    mainLoc(uSkinned_, "uSkinned");
    mainLoc(uTuck_, "uTuck");
    mainLoc(uTuckC_, "uTuckC");
    mainLoc(uDecals_, "uDecals");
    mainLoc(uDecalM_, "uDecalM");
    mainLoc(uPatch_, "uPatch");
    mainLoc(uBones_, "uBones");
    mainLoc(uBend_, "uBend");
    mainLoc(uPelvis_, "uPelvis");
    mainLoc(uTwist_, "uTwist");
    mainLoc(uTw_, "uTw");
    mainLoc(uArmCut_, "uArmCut");
    mainLoc(uArmEnd_, "uArmEnd");
    mainLoc(uArmFit_, "uArmFit");
    mainLoc(uChestMotion_, "uChestMotion");
    mainLoc(uBeardMotion_, "uBeardMotion");
    mainLoc(uSwish_, "uSwish");
    mainLoc(uSw_, "uSw");
    mainLoc(uSwC_, "uSwC");
    mainLoc(uSwP_, "uSwP");
    mainLoc(uSwF_, "uSwF");
    mainLoc(uDesign_, "uDesign");
    mainLoc(uDesCol_, "uDesCol");
    mainLoc(uDesGlow_, "uDesGlow");
    mainLoc(uChar_, "uChar");
    mainLoc(uCloth_, "uCloth");
    mainLoc(uFab_, "uFab");
    mainLoc(uSkin_, "uSkin");
    mainLoc(uHair_, "uHair");
    mainLoc(uEyeball_, "uEyeball");
    mainLoc(uLid_, "uLid");
    mainLoc(uLidA_, "uLidA");
    mainLoc(uLidB_, "uLidB");
    mainLoc(uLidT_, "uLidT");
    mainLoc(uLidG_, "uLidG");
    mainLoc(uLidY_, "uLidY");
    mainLoc(uLidS_, "uLidS");
    mainLoc(uEyeCol_, "uEyeCol");
    mainLoc(uLidUV_, "uLidUV");
    mainLoc(uCharPBR_, "uCharPBR");
    glUseProgram(prog_);
    mainDefaults(prog_);
    if (const char* e = std::getenv("PA_AVLIGHT_ENV")) avLight_ = avForce_ = e[0] == '1';   // (the PC: to compare pictures)
    initLean();

    // UV sphere
    {
        std::vector<float> v; std::vector<uint32_t> idx;
        const int R = 16, S = 24;
        for (int i = 0; i <= R; ++i)
            for (int j = 0; j <= S; ++j) {
                float th = kPi * i / R, ph = 2 * kPi * j / S;
                Vec3 n{std::sin(th) * std::cos(ph), std::cos(th), std::sin(th) * std::sin(ph)};
                v.insert(v.end(), {n.x, n.y, n.z, n.x, n.y, n.z, float(j) / S, float(i) / R});
            }
        for (int i = 0; i < R; ++i)
            for (int j = 0; j < S; ++j) {
                uint32_t a = i * (S + 1) + j, b = a + S + 1;
                idx.insert(idx.end(), {a, a + 1, b, b, a + 1, b + 1});
            }
        buildPrimitive(sphere, v, idx);
    }
    // cylinder: radius 1, y from -1 to 0 (its top), capped
    {
        std::vector<float> v; std::vector<uint32_t> idx;
        const int S = 40;
        for (int k = 0; k < 2; ++k) {   // the caps: top (y 0, facing up), bottom (y -1, facing down)
            const float y = k ? -1.f : 0.f, ny = k ? -1.f : 1.f;
            const uint32_t c = v.size() / 8;
            v.insert(v.end(), {0, y, 0, 0, ny, 0, 0.5f, 0.5f});
            for (int j = 0; j <= S; ++j) {
                const float ph = 2 * kPi * j / S, x = std::cos(ph), z = std::sin(ph);
                v.insert(v.end(), {x, y, z, 0, ny, 0, 0.5f + 0.5f * x, 0.5f + 0.5f * z});
            }
            for (int j = 0; j < S; ++j)
                if (k) idx.insert(idx.end(), {c, c + 1 + j, c + 2 + j}); else idx.insert(idx.end(), {c, c + 2 + j, c + 1 + j});
        }
        const uint32_t base = v.size() / 8;   // the side
        for (int j = 0; j <= S; ++j) {
            const float ph = 2 * kPi * j / S, x = std::cos(ph), z = std::sin(ph);
            v.insert(v.end(), {x, 0, z, x, 0, z, float(j) / S, 0});
            v.insert(v.end(), {x, -1, z, x, 0, z, float(j) / S, 1});
        }
        for (int j = 0; j < S; ++j) {
            const uint32_t a = base + 2 * j;
            idx.insert(idx.end(), {a, a + 2, a + 1, a + 1, a + 2, a + 3});
        }
        buildPrimitive(cylinder, v, idx);
    }
    // unit cube [-1,1]
    {
        std::vector<float> v; std::vector<uint32_t> idx;
        const Vec3 n[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        for (int f = 0; f < 6; ++f) {
            Vec3 a = n[f], u = std::fabs(a.y) > 0.5f ? Vec3{1, 0, 0} : Vec3{0, 1, 0}, w = cross(a, u);
            uint32_t base = v.size() / 8;
            for (int k = 0; k < 4; ++k) {
                float su = (k == 1 || k == 2) ? 1.f : -1.f, sw = (k >= 2) ? 1.f : -1.f;
                Vec3 p = a + u * su + w * sw;
                v.insert(v.end(), {p.x, p.y, p.z, a.x, a.y, a.z, (su + 1) / 2, (sw + 1) / 2});
            }
            idx.insert(idx.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
        }
        buildPrimitive(box, v, idx);
    }
    // quad in XY plane [-0.5,0.5], facing +Z, uv (0,0) top-left
    {
        std::vector<float> v = {-0.5f, -0.5f, 0, 0, 0, 1, 0, 1,  0.5f, -0.5f, 0, 0, 0, 1, 1, 1,
                                0.5f, 0.5f, 0, 0, 0, 1, 1, 0,   -0.5f, 0.5f, 0, 0, 0, 1, 0, 0};
        buildPrimitive(quad, v, {0, 1, 2, 0, 2, 3});
    }
    // disc of radius 1 in the XY plane, facing +Z (the strike zones' frosted glass)
    {
        const int S = 64;
        std::vector<float> v = {0, 0, 0, 0, 0, 1, 0.5f, 0.5f};
        std::vector<uint32_t> idx;
        for (int j = 0; j <= S; ++j) {
            const float ph = 2 * kPi * j / S, x = std::cos(ph), y = std::sin(ph);
            v.insert(v.end(), {x, y, 0, 0, 0, 1, 0.5f + 0.5f * x, 0.5f - 0.5f * y});
        }
        for (int j = 0; j < S; ++j) idx.insert(idx.end(), {0u, uint32_t(1 + j), uint32_t(2 + j)});
        buildPrimitive(disc, v, idx);
    }
    // font atlas: 59 glyphs * 6 px wide, 8 px tall
    {
        const int W = 59 * 6, H = 8;
        std::vector<uint8_t> px(W * H * 4, 0);
        for (int g = 0; g < 59; ++g)
            for (int c = 0; c < 5; ++c)
                for (int r = 0; r < 7; ++r)
                    if (kFont[g][c] & (1 << r)) {
                        uint8_t* q = &px[((r)*W + g * 6 + c) * 4];
                        q[0] = q[1] = q[2] = q[3] = 255;
                    }
        glGenTextures(1, &g_fontTex);
        glBindTexture(GL_TEXTURE_2D, g_fontTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    // the open art set ships an anti-aliased stroke font in the same atlas layout (59 cells, ' '..'Z')
    for (int i = 0; i < kFabrics; ++i) fabricTex_[i] = loadTexture(kFabric[i].tex, false);   // (repeat + mipmaps)
    for (GLuint& t : fabricTex_) if (!t) t = fabricTex_[0];
    if (GLuint f = loadTexture("open_font", false)) {
        g_fontTex = f;
        glBindTexture(GL_TEXTURE_2D, f);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    int cubeMaxLod = 0;
    arenaCube_ = loadArenaCube(cubeMaxLod);
    envCube_ = makeEnvCube();
    floorHex_ = arenaCube_ ? loadTexture("open_hex", true) : 0;
    arenaMaxLod_ = float(cubeMaxLod);
    glUniform1f(glGetUniformLocation(prog_, "uArenaMaxLod"), arenaMaxLod_);
    for (const LeanVar& v : lean_) {   // (THE LEAN SHADER: the floor's reflection reads it too)
        if (!v.prog) continue;
        glUseProgram(v.prog);
        glUniform1f(glGetUniformLocation(v.prog, "uArenaMaxLod"), float(cubeMaxLod));
    }
    glUseProgram(prog_);
    return true;
}

void Renderer::su1i(GLint l, int v) {
    if (l < 0) return;
    if (l < kUCache) {
        UVal& u = ucache_[l];
        if (u.n == 1 && u.isInt && u.i == v) return;
        u.n = 1; u.isInt = true; u.i = v;
    }
    glUniform1i(l, v);
}

void Renderer::suf(GLint l, int n, const float* v) {
    if (l < 0) return;
    if (l < kUCache) {
        UVal& u = ucache_[l];
        if (u.n == n && !u.isInt && std::memcmp(u.f, v, sizeof(float) * n) == 0) return;   // (bit for bit)
        u.n = n; u.isInt = false;
        std::memcpy(u.f, v, sizeof(float) * n);
    }
    if (n == 1) glUniform1f(l, v[0]);
    else if (n == 2) glUniform2f(l, v[0], v[1]);
    else if (n == 3) glUniform3f(l, v[0], v[1], v[2]);
    else glUniform4f(l, v[0], v[1], v[2], v[3]);
}

void Renderer::beginEye(const Mat4& view, const Mat4& proj, const Vec3& eye) {
    view_ = view; proj_ = proj; viewProj_ = proj * view; eye_ = eye;
    glUseProgram(prog_);
    glUniform3f(uEye_, eye.x, eye.y, eye.z);
    {   // SOFT LINES: 1.5 pixels across, a metre away (the projection's x scale over the half-width in pixels)
        GLint vp[4] = {0, 0, 0, 0};
        glGetIntegerv(GL_VIEWPORT, vp);
        const float pxPerUnit = 0.5f * float(vp[2]) * std::fabs(proj.m[0]);
        softMin_ = pxPerUnit > 1.f ? 1.5f / pxPerUnit : 0.f;
        glUniform1f(uSoftMin_, softMin_);
    }
    ++globalsGen_;   // (THE LEAN SHADER: its copies of these, at its next draw)
    Vec3 l = normalize(Vec3{0.3f, -1.0f, 0.2f});
    glUniform3f(uLightDir_, l.x, l.y, l.z);
    glUniform4fv(uTeam0_, 1, team0_);
    glUniform4fv(uTeam1_, 1, team1_);
    glUniform1f(uGrade_, grade_ ? 1.f : 0.f);
    glUniform2f(uGradeK_, gradeExp_, gradeSat_);
}

void Renderer::setCut(int n, const float (*planes)[4], float y0, float sign, float w, const float* roof) {
    glUseProgram(prog_);
    n = planes ? std::max(0, std::min(4, n)) : 0;
    glUniform1i(uCutN_, n);
    if (n > 0) glUniform4fv(uCut_, n, planes[0]);
    const float none[4] = {0, 0, 0, 0};
    glUniform4fv(uRoof_, 1, roof ? roof : none);
    if (n > 0 || (roof && roof[3] > 0.5f)) glUniform3f(uCutY_, y0, sign, w);
    cutN_ = n;   // (the same for THE LEAN SHADER, at its next draw)
    for (int i = 0; i < n; ++i) std::memcpy(cut_[i], planes[i], sizeof cut_[i]);
    std::memcpy(roof_, roof ? roof : none, sizeof roof_);
    if (n > 0 || (roof && roof[3] > 0.5f)) { cutY_[0] = y0; cutY_[1] = sign; cutY_[2] = w; }
    ++globalsGen_;
}

void Renderer::setTeamColors(const float c0[4], const float c1[4], float glow0, float glow1) {
    std::memcpy(team0_, c0, 16); team0_[3] = glow0;
    std::memcpy(team1_, c1, 16); team1_[3] = glow1;
}

void Renderer::setSideColors(bool on, const float c0[3], const float c1[3], bool custom) {
    sidesOn_ = on;
    customSides_ = custom;
    for (int k = 0; k < 3; ++k) { side_[0][k] = c0[k]; side_[1][k] = c1[k]; }
}

// a point in a model's own space (model: any affine; its columns a, b, c and its place t)
static Vec3 intoModel(const Mat4& model, const Vec3& w) {
    const Vec3 a{model.m[0], model.m[1], model.m[2]}, b{model.m[4], model.m[5], model.m[6]}, c{model.m[8], model.m[9], model.m[10]};
    const Vec3 r{w.x - model.m[12], w.y - model.m[13], w.z - model.m[14]};
    const float det = dot(a, cross(b, c));
    if (std::fabs(det) < 1e-12f) return r;
    return {dot(cross(b, c), r) / det, dot(cross(c, a), r) / det, dot(cross(a, b), r) / det};
}

void Renderer::draw(const Model& m, const Mat4& model, const DrawParams& dp, int pass) {
    if (gated()) return;   // (PEEK: KEEP BALL's two steps)
    if (!m.valid()) return;
    if (instOn_ && pass == 1 && instTake(m, model, dp)) return;   // (MANY AT ONCE)
    {   // nothing of it in this pass (most of an avatar's parts have no see-through section): not set up at all. The
        // sections as below: skip, only, and `blended`
        bool any = false;
        for (size_t si = 0; si < m.sections.size() && !any; ++si) {
            if ((si < 64 && ((dp.skip >> si) & 1u)) || (dp.only >= 0 && (int)si != dp.only)) continue;
            const uint32_t sh = dp.forceShader >= 0 ? uint32_t(dp.forceShader) : m.mats[m.sections[si].material].shader;
            const bool blended = sh == SH_ADDITIVE || sh == SH_ARENA_REFLECTION || sh == SH_TRANSLUCENT ||
                                 dp.alphaMul < 0.999f || (dp.floorBake == 1 && sh == SH_LIGHTMAP);
            any = (pass == 1) == blended;
        }
        if (!any) return;
    }
    // AVATAR LIGHT: a player's draw (the team's rim light) through its program; the standard one bound again after
    const bool av = (avLight_ || avWarming_) && dp.rim[3] > 0.f && (avProg_ || (!avTried_ && initAvLight()));
    if (av) {
        useMain(1);
        if (!avWarming_) ++avDrawn;
    }
    // CODE RAIN: a skinned draw with it on through a DISSOLVE program (the only ones with sample masks)
    const int ai = av ? 1 : 0;
    const bool dis = m.skinned && dp.bones && dp.rain && (disProg_[ai] || (!disTried_[ai] && initDissolve(ai)));
    if (dis) useMain(2 + ai);
    Mat4 mvp = viewProj_ * model;
    glUniformMatrix4fv(uMVP_, 1, GL_FALSE, mvp.m);
    glUniformMatrix4fv(uModel_, 1, GL_FALSE, model.m);
    bool eyeMSet = false;   // (SOFT LINES: the eye in this model's space, once a soft line needs it)
    const bool skin = m.skinned && dp.bones;
    su1i(uSkinned_, skin ? 1 : 0);
    RigSent& sent = rigSent_[std::max(0, mainCur_)];
    auto fresh = [](float* had, bool& has, const float* now, size_t n) {   // (true: not what this program holds)
        if (has && !std::memcmp(had, now, n * sizeof(float))) return false;
        std::memcpy(had, now, n * sizeof(float));
        return has = true;
    };
    if (skin && fresh(sent.bones, sent.b, dp.bones[0].m, 144)) glUniformMatrix4fv(uBones_, 9, GL_FALSE, dp.bones[0].m);
    su1i(uBend_, skin && dp.pelvis ? 1 : 0);
    if (skin && dp.pelvis && fresh(sent.pelvis, sent.p, dp.pelvis->m, 16)) glUniformMatrix4fv(uPelvis_, 1, GL_FALSE, dp.pelvis->m);
    su2f(uChestMotion_, skin ? dp.chestMotion.y : 0.f, skin ? dp.chestMotion.z : 0.f);
    su3f(uBeardMotion_, skin ? dp.beardMotion.x : 0.f, skin ? dp.beardMotion.y : 0.f, skin ? dp.beardMotion.z : 0.f);
    su1i(uTwist_, skin && dp.twist ? 1 : 0);
    if (skin && dp.twist && fresh(sent.twist, sent.t, dp.twist, 64)) glUniform4fv(uTw_, 16, dp.twist);   // (the forearms', then the upper arms')
    static const float kNoCut[4] = {0, 0, 0, 0};
    su4fv(uArmCut_, skin && dp.armCut ? dp.armCut : kNoCut);
    if (skin && dp.armCut) su4fv(uArmEnd_, dp.armCut + 4);
    static const float kNoFit[24] = {};
    // (CLASSIC's CUFF: 24 floats, sent only for a draw that has one, and zeros once after it; the 0.3.32 review: every
    // draw sent them twice. Kept per main program, whichever is bound)
    if (uArmFit_ >= 0 && mainCur_ >= 0) {
        bool& live = armFitLive_[mainCur_];
        if (skin && dp.armFit) { glUniform4fv(uArmFit_, 6, dp.armFit); live = true; }
        else if (live) { glUniform4fv(uArmFit_, 6, kNoFit); live = false; }
    }
    const bool swish = skin && dp.swish && dp.swishShape && dp.swishShape->tex;
    su1i(uSwish_, swish ? 1 : 0);
    if (swish) {
        su4fv(uSw_, dp.swish);
        su4fv(uSwC_, dp.swishShape->c);
        su4fv(uSwP_, dp.swishShape->p);
        su2f(uSwF_, dp.swishFlow[0], dp.swishFlow[1]);
        glActiveTexture(GL_TEXTURE6); glBindTexture(GL_TEXTURE_2D, dp.swishShape->tex);
    }
    const int decals = dp.decalTex ? std::max(0, std::min(2, dp.decals)) : 0;
    su1i(uDecals_, decals);
    if (decals) {
        glUniformMatrix4fv(uDecalM_, 2, GL_FALSE, dp.decal[0].m);
        glUniform4fv(uPatch_, 1, dp.patch);
        glActiveTexture(GL_TEXTURE5); glBindTexture(GL_TEXTURE_2D, dp.decalTex);
    }
    su1i(uTuck_, dp.tuck ? 1 : 0);
    if (dp.tuck) {
        su3fv(uTuckC_, dp.tuckC);
        glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, dp.tuck);
    }
    const bool lodNow = dp.distant && m.vaoLod && m.lodSections.size() == m.sections.size() && !lodOff_;   // (FAR AWAY)
    glBindVertexArray(lodNow ? m.vaoLod : m.vao);
    const GLenum itype = lodNow ? m.lodType : GL_UNSIGNED_INT;
    const size_t isz = itype == GL_UNSIGNED_SHORT ? 2 : 4;
    glFrontFace(dp.mirrored ? GL_CW : GL_CCW);
    for (size_t si = 0; si < m.sections.size(); ++si) {
        const Section& s = lodNow ? m.lodSections[si] : m.sections[si];
        if ((si < 64 && ((dp.skip >> si) & 1u)) || (dp.only >= 0 && (int)si != dp.only)) continue;
        const Material& mt = m.mats[s.material];
        uint32_t sh = dp.forceShader >= 0 ? uint32_t(dp.forceShader) : mt.shader;
        const bool cubeFloor = sh == SH_ARENA_REFLECTION;
        const bool additive = sh == SH_ADDITIVE || cubeFloor;
        // (THE FLOOR IN ONE PASS: drawn from its bake where the floor was drawn, after the solid things, over what is
        // there, no depth written, as the floor's layers wrote none)
        const bool floorBaked = dp.floorBake == 1 && sh == SH_LIGHTMAP;
        const bool blended = additive || sh == SH_TRANSLUCENT || dp.alphaMul < 0.999f || floorBaked;
        if ((pass == 1) != blended) continue;
        const bool solid = keeper_ && solidKeepers_;   // (PASSTHROUGH: the ball, the players, the strike zones)
        if (additive) {
            glEnable(GL_BLEND);
            if (solid) glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ONE); else blendAdditive();
            glDepthMask(GL_FALSE);
        } else if (floorBaked) { glDisable(GL_BLEND); glDepthMask(GL_FALSE); }
        else if (blended) { glEnable(GL_BLEND); blendAlpha(); glDepthMask(GL_FALSE); }
        else { glDisable(GL_BLEND); glDepthMask(GL_TRUE); }
        const bool bothSides = (mt.flags & MAT_TWOSIDED) || blended || (skin && dp.skinBothSides && matChannel(mt.flags) == 4);
        if (!cubeFloor && bothSides) glDisable(GL_CULL_FACE); else glEnable(GL_CULL_FACE);
        float tint[4] = {mt.tint[0] * dp.tintMul[0], mt.tint[1] * dp.tintMul[1], mt.tint[2] * dp.tintMul[2], mt.tint[3] * dp.tintMul[3] * dp.alphaMul};
        if (sh == SH_TRANSLUCENT && dp.glassMul != 1.f) tint[3] = std::min(1.f, tint[3] * dp.glassMul);
        if (dp.floorBake == 2 && blended && !additive) {   // (THE FLOOR IN ONE PASS, baking: alpha carries the gloss, the
            glBlendColor(0, 0, 0, tint[3]);                 //  layer's own alpha the weight, in colour and alpha alike)
            glBlendFuncSeparate(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA, GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
        }
        float em[4] = {mt.emissive[0] + dp.emissiveAdd[0], mt.emissive[1] + dp.emissiveAdd[1], mt.emissive[2] + dp.emissiveAdd[2], mt.emissive[3]};
        const uint32_t ch = matChannel(mt.flags);
        if (dp.channels && ch && ch < 8) for (int k = 0; k < 3; ++k) tint[k] *= dp.channels[ch][k];
        if (sidesOn_ && (ch == 8 || ch == 9)) {   // a team end in a country's colour, as bright as it was built
            const float k0 = std::max(mt.tint[0], std::max(mt.tint[1], mt.tint[2]));
            for (int k = 0; k < 3; ++k) tint[k] = k0 * side_[ch - 8][k] * dp.tintMul[k];
        }
        if (dp.glowMul != 1.f && sh != SH_LIT && sh != SH_LIGHTMAP) {   // (the PC spectator's ARENA GLASS: lines, glow, glass)
            for (int k = 0; k < 3; ++k) tint[k] *= dp.glowMul;
            if (sh == SH_TRANSLUCENT) tint[3] *= dp.glowMul;
        }
        const bool pat = dp.channels && dp.pattern && (mt.flags & MAT_PATTERN) && sh == SH_LIT;
        su1i(uPattern_, pat ? 1 : 0);
        const bool design = dp.channels && (mt.flags & MAT_DESIGN) && mt.mask && sh == SH_LIT;
        su1i(uDesign_, design ? 1 : 0);
        const bool chr = dp.rim[3] > 0 && sh == SH_LIT;   // avatar parts (players carry the team rim light)
        const bool cloth = chr && (mt.flags & MAT_CLOTH) && fabricTex_[0];
        su1i(uChar_, chr ? 1 : 0);
        su1i(uCloth_, cloth ? 1 : 0);
        // FACE 5 and 6 (Model::ownSkin): their skin as they were made, in the 0.3.27 lighting, untinted
        const bool ownSkin = m.ownSkin && ch == 4;
        su1i(uSkin_, chr && ch == 4 && !ownSkin ? 1 : 0);   // (avatar.h CH_SKIN)
        su1i(uHair_, chr && ch == 6 ? 1 : 0);   // (avatar.h CH_HAIR)
        const bool eyeball = mt.eye && sh == SH_LIT;
        su1i(uEyeball_, eyeball ? 1 : 0);
        if (eyeball && dp.channels) su4fv(uEyeCol_, dp.channels[8]);   // (avatar.h CH_EYE: EYE COLOR)
        else su4f(uEyeCol_, 0, 0, 0, 0);
        su1i(uCharPBR_, charPBR_ && !ownSkin ? 1 : 0);
        // BLINKING: a head's skin and its brows' section (which holds the lashes) close over the eyes (lidClose); its
        // eyeballs turn lid behind them (lidCover)
        const bool lidded = m.lid >= 0 && dp.blink > 0.f && sh == SH_LIT;
        if (lidded && (ch == 4 || ch == 6)) {
            const LidShape& L = kLids[m.lid];
            const float deg = 0.0174533f;
            float g[24];
            for (int k = 0; k < 12; ++k) { g[k] = L.up[k] * deg; g[12 + k] = std::min(L.turn[k] * deg, L.up[k] * deg - std::asin(std::max(-1.f, std::min(1.f, L.bottom[k])))); }   // (the turn no further than the opening measured from the front: the table carries its last trusted turn on to the corners, past the lower lid there, and the liner closed behind it)
            su4f(uLid_, L.c[0], L.c[1], L.c[2], L.r);
            // (uLidA.z, w: the feminine faces' lids close less toward the outer corner, from a fifth of the way out, so
            // the closed line runs into the liner's wing; the owner, 2026-11-30. The masculine faces have no wing: as they were)
            const bool winged = L.model[9] == 'f';
            su4f(uLidA_, L.browD, ch == 6 ? 1.f : 0.f, winged ? 1.f : 0.f, 0.20f);
            su3fv(uLidB_, L.browN);
            su1f(uLidT_, dp.blink);
            glUniform1fv(uLidG_, 24, g);
            su4f(uLidS_, 0, 0, 0, 0);
        } else if (lidded && eyeball) {
            const LidShape& L = kLids[m.lid];
            float y[24], skin[3] = {0.8f, 0.6f, 0.5f};
            GLuint skinTex = 0;
            for (int k = 0; k < 12; ++k) { y[k] = L.top[k]; y[12 + k] = L.bottom[k]; }
            for (const Material& sm : m.mats)   // (the lid: the face's skin, as its own section is drawn, a little shaded;
                if (matChannel(sm.flags) == 4) {   // a painted skin's colour where its lid is)
                    for (int k = 0; k < 3; ++k) skin[k] = sm.tint[k] * dp.tintMul[k] * (dp.channels ? dp.channels[4][k] : 1.f) * 0.93f;
                    skinTex = sm.diffuse;
                    break;
                }
            if (skinTex) { glActiveTexture(GL_TEXTURE8); glBindTexture(GL_TEXTURE_2D, skinTex); }
            su4f(uLidUV_, L.uv[0], L.uv[1], skinTex ? 1.f : 0.f, m.ownSkin ? 1.f : 0.f);
            su4f(uLid_, L.c[0], L.c[1], L.c[2], L.r);
            su1f(uLidT_, dp.blink);
            glUniform1fv(uLidY_, 24, y);
            su4f(uLidS_, skin[0], skin[1], skin[2], dp.blink);
        } else {
            su4f(uLid_, 0, 0, 0, 0);
            su4f(uLidS_, 0, 0, 0, 0);
        }
        if (cloth) { glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, fabricTex_[matFabric(mt.flags)]); su4fv(uFab_, kFabric[std::min<uint32_t>(matFabric(mt.flags), kFabrics - 1)].look); }
        if (design) { su4fv(uDesCol_, dp.channels[2]); su4fv(uDesGlow_, dp.channels[3]); }
        if (pat) {
            float pc[4] = {mt.tint[0] * dp.tintMul[0] * dp.channels[2][0], mt.tint[1] * dp.tintMul[1] * dp.channels[2][1],
                           mt.tint[2] * dp.tintMul[2] * dp.channels[2][2], 1};
            su4fv(uPatCol_, pc);
            su4fv(uPatGlow_, dp.channels[3]);
            glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, dp.pattern);
        }
        su4fv(uRim_, dp.rim);
        su1i(uShader_, int(sh));
        su2f(uUVOff_, dp.uvOff[0], dp.uvOff[1]);
        su1f(uErode_, dp.erode);
        const bool softLine = sh == SH_ADDITIVE && (mt.flags & MAT_SOFTLINE) && !skin;
        su1i(uSoftLine_, softLine ? 1 : 0);
        if (softLine && !eyeMSet) {
            const Vec3 e = intoModel(model, eye_);
            su3f(uEyeM_, e.x, e.y, e.z);
            eyeMSet = true;
        }
        su1i(uShape_, dp.shapeTex ? 1 : 0);
        const bool rainOn = skin && dp.rain && (sh == SH_LIT || sh == SH_ADDITIVE);   // (CODE RAIN)
        su4fv(uRain_, rainOn ? dp.rain : kNoCut);
        if (rainOn) su4fv(uRainC_, dp.rain + 4);
        if (dp.shapeTex) {
            su3fv(uShapeMin_, dp.shapeMin);
            su3fv(uShapeInv_, dp.shapeInv);
            glActiveTexture(GL_TEXTURE7); glBindTexture(GL_TEXTURE_3D, dp.shapeTex);
        }
        const float* rf = dp.reflFade[0] > 0.f ? dp.reflFade : reflFadeAll;
        su2f(uRefl_, rf[0], rf[1]);
        static const float kNoPortal[4] = {0, 0, 0, 0};
        su4fv(uPortal_, dp.portal ? dp.portal : dp.armHole ? dp.armHole : kNoPortal);
        su4fv(uPortalWin_, dp.portal ? (dp.portalWin ? dp.portalWin : kNoPortal) : dp.armHole ? dp.armHole + 4 : kNoPortal);
        // (a see-through one: drawn as it is, then once more into the coverage alone, below)
        // (PORTAL's stadium too: some of its solid panels carry a texture's alpha, which let the room through them)
        su1f(uSolidA_, (solid && (additive || !blended)) || (dp.portal && !blended) ? 1.f : 0.f);
        su4fv(uTint_, tint);
        su4fv(uEmissive_, em);
        su1i(uUV_, cubeFloor ? -1 : int(mt.uv));
        su1i(uHasDiffuse_, mt.diffuse ? 1 : 0);
        su1i(uHasMask_, mt.mask ? 1 : 0);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, mt.diffuse ? mt.diffuse : 0);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, mt.mask ? mt.mask : 0);
        // THE LEAN SHADER: nothing of the avatars' in this section
        const bool lean = leanOn_ && !solid && !skin && !swish && !decals && !dp.tuck && !dp.shapeTex && !chr && !pat && !design
                          && !eyeball && !lidded && dp.rim[3] <= 0.f;
        if (lean) {
            const bool floorBake = dp.floorBake != 0 && sh == SH_LIGHTMAP;   // (THE FLOOR IN ONE PASS: its own program)
            int li = floorBake ? kLeanVars + 2 : !leanSplit_ ? kLeanVars : leanEnvMath_ && sh == SH_LIGHTMAP ? kLeanVars + 1 : -1;
            if (li < 0 || (!floorBake && !lean_[li].prog)) li = leanVar(sh, leanNoGloss_ ? em[3] : 1.f);   // (an optional one missing)
            LeanVar& lv = lean_[li];
            glUseProgram(lv.prog);
            leanSync(lv, mvp, model);
            if (floorBake) glUniform1f(lv.loc[LU_FLOORBAKE], float(dp.floorBake));
        }
        const bool dissolve = rainOn && sh == SH_LIT && !blended;   // (CODE RAIN: the leg's end by coverage)
        if (dissolve) glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        glDrawElements(GL_TRIANGLES, s.count, itype, (void*)(uintptr_t)(s.first * isz));
        if (dissolve) glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        ++drawCalls;
        trisDrawn += s.count / 3;
        if (lean) { glUseProgram(prog_); leanDrawn += s.count / 3; }
        if (solid && blended && !additive && !floorBaked && !avWarming_) {   // (glass that stays solid: its coverage made whole)
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
            su1f(uSolidA_, 1.f);
            glDrawElements(GL_TRIANGLES, s.count, itype, (void*)(uintptr_t)(s.first * isz));
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            su1f(uSolidA_, 0.f);
        }
    }
    glBindVertexArray(0);
    glFrontFace(GL_CCW);
    glDepthMask(GL_TRUE);
    if (!av && !dis) {   // (an avatar's own programs are draw()'s alone, and it sets every one of these itself)
    su2f(uUVOff_, 0, 0);   // text / ribbons don't go through draw(): leave neutral values behind
    su1i(uSkinned_, 0);
    su1i(uBend_, 0);
    su1i(uTwist_, 0);
    su4f(uArmCut_, 0, 0, 0, 0);
    su1i(uSwish_, 0);
    su2f(uChestMotion_, 0.f, 0.f);
    su3f(uBeardMotion_, 0.f, 0.f, 0.f);
    su1i(uTuck_, 0);
    su1i(uDecals_, 0);   // (left on, the next thing drawn another way wore the flag: the fireballs did)
    su1i(uDesign_, 0);
    su1i(uChar_, 0);
    su1i(uCloth_, 0);
    su1i(uSkin_, 0);
    su1i(uHair_, 0);
    su1i(uEyeball_, 0);
    su1f(uErode_, 0);
    su1i(uSoftLine_, 0);
    su2f(uRefl_, 0, 0);
    su4f(uPortal_, 0, 0, 0, 0);
    su4f(uPortalWin_, 0, 0, 0, 0);
    su1f(uSolidA_, 0);
    su1i(uShape_, 0);
    su1i(uPattern_, 0);
    su4f(uRim_, 0, 0, 0, 0);
    su4f(uRain_, 0, 0, 0, 0);
    }
    if (av || dis) useMain(0);
    if (avWarmLeft_ > 0 && !av && avProg_ && dp.rim[3] > 0.f) {   // AVATAR LIGHT warmed (prepareAvatarLight)
        --avWarmLeft_;
        GLboolean cm[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
        glGetBooleanv(GL_COLOR_WRITEMASK, cm);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        const uint64_t tris = trisDrawn;
        avWarming_ = true;
        draw(m, model, dp, pass);
        avWarming_ = false;
        trisDrawn = tris;   // (not counted: nothing of it is seen)
        glColorMask(cm[0], cm[1], cm[2], cm[3]);
        if (avWarmLeft_ == 0) LOGI("avatar light: warmed");
    }
}

static void setColor(Model& m, const float rgba[4], bool additive) {
    m.mats[0].shader = additive ? SH_ADDITIVE : (rgba[3] < 0.999f ? SH_TRANSLUCENT : SH_LIT);
    std::memcpy(m.mats[0].tint, rgba, 16);
}

void Renderer::drawArenaFloorReflection(float brightness, float fadeDepth, float downShare) {
    if (!canReflectArenaFloor()) return;
    // Reuse the box's buffers. Reverse the winding to draw only its far faces, with
    // ordinary depth testing and additive blending exactly where the luminous mirrors were.
    const Material saved = box.mats[0];
    const float tint[4] = {brightness, brightness, brightness, 1.f};
    setColor(box, tint, true);
    box.mats[0].diffuse = floorHex_;
    DrawParams dp;
    dp.forceShader = SH_ARENA_REFLECTION;
    dp.mirrored = true;
    dp.reflFade[0] = fadeDepth;
    dp.reflFade[1] = downShare;
    draw(box, Mat4::fromPose({Quat{}, {0.f, -2.f, 0.f}}, {9.5f, 2.f, 2.5f}), dp, 1);
    box.mats[0] = saved;
}

void Renderer::drawSphere(const Vec3& c, float r, const float rgba[4], bool additive) {
    setColor(sphere, rgba, additive);
    Mat4 mm = Mat4::fromPose({Quat{}, c}, {r, r, r});
    DrawParams dp;
    draw(sphere, mm, dp, (additive || rgba[3] < 0.999f) ? 1 : 0);
}

void Renderer::drawBox(const Mat4& model, const float rgba[4], bool additive) {
    setColor(box, rgba, additive);
    DrawParams dp;
    draw(box, model, dp, (additive || rgba[3] < 0.999f) ? 1 : 0);
}

void Renderer::drawQuad(const Mat4& model, const float rgba[4], bool additive) {
    setColor(quad, rgba, additive);
    DrawParams dp;
    draw(quad, model, dp, (additive || rgba[3] < 0.999f) ? 1 : 0);
}

static float softShape(int kind, float r) {   // (the soft blob (0) or ring (1) at r, 1 its edge; drawGlowRow's too)
    float a = kind == 0 ? std::exp(-r * r * 5.5f) * (1.f - std::min(1.f, r) * 0.15f)
                        : std::exp(-(r - 0.72f) * (r - 0.72f) / (2 * 0.075f * 0.075f));
    if (r > 0.98f) a *= std::max(0.f, (1.f - r) / 0.02f);
    return a;
}

static GLuint makeSoftTexture(int kind) {
    const int N = 64;
    std::vector<uint8_t> px(N * N * 4);
    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x) {
            float u = (x + 0.5f) / N * 2 - 1, v = (y + 0.5f) / N * 2 - 1, r = std::sqrt(u * u + v * v);
            const float a = softShape(kind, r);
            uint8_t c = uint8_t(std::min(255.f, a * 255.f));
            uint8_t* p = &px[(y * N + x) * 4];
            p[0] = p[1] = p[2] = c; p[3] = c;
        }
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, N, N, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    LOGI("texture soft %d (gl %u)", kind, t);
    return t;
}

GLuint Renderer::softTexture(int kind) {
    if (!g_softTex[0]) { g_softTex[0] = makeSoftTexture(0); g_softTex[1] = makeSoftTexture(1); }
    return g_softTex[kind & 1];
}

void Renderer::drawSpriteFlat(const Vec3& c, float size, const float rgba[4], const Vec3& n, int tex) {
    if (gated()) return;   // (PEEK: KEEP BALL)
    if (!g_softTex[0]) { g_softTex[0] = makeSoftTexture(0); g_softTex[1] = makeSoftTexture(1); }
    Quat q = fromTo({0, 0, 1}, normalize(n));
    if (glowOn_ && !(tex & 1)) { glowQuad(Mat4::fromPose({q, c}, {size, size, 1}), rgba); return; }
    std::memcpy(quad.mats[0].tint, rgba, 16);
    quad.mats[0].shader = SH_ADDITIVE;
    quad.mats[0].diffuse = g_softTex[tex & 1];
    quad.mats[0].flags = MAT_TWOSIDED;
    DrawParams dp;
    draw(quad, Mat4::fromPose({q, c}, {size, size, 1}), dp, 1);
    quad.mats[0].diffuse = 0;
}

void Renderer::drawShadowFlat(const Vec3& c, float size, float alpha, const Vec3& n) {
    if (gated()) return;   // (PEEK: KEEP BALL)
    if (!g_softTex[0]) { g_softTex[0] = makeSoftTexture(0); g_softTex[1] = makeSoftTexture(1); }
    Quat q = fromTo({0, 0, 1}, normalize(n));
    const float rgba[4] = {0, 0, 0, alpha};   // (black through the blended pass: the soft blob's alpha darkens)
    std::memcpy(quad.mats[0].tint, rgba, 16);
    quad.mats[0].shader = SH_UNLIT;
    quad.mats[0].diffuse = g_softTex[0];
    quad.mats[0].flags = MAT_TWOSIDED;
    DrawParams dp;
    dp.forceShader = SH_UNLIT;
    dp.alphaMul = 0.998f;   // (below 0.999: the blended pass)
    draw(quad, Mat4::fromPose({q, c}, {size, size, 1}), dp, 1);
    quad.mats[0].diffuse = 0;
}

void Renderer::drawGlowRow(int slot, const Pose& pose, bool flipX, int n, float size, float spacing, const float* w,
                           const float rgba[4]) {
    if (gated()) return;   // (PEEK: KEEP BALL)
    if (slot < 0 || slot >= 4 || n < 1 || n > 16 || size <= 0.f) return;
    GlowRow& r = glowRows_[slot];
    const float len = size + spacing * (n - 1);
    bool same = r.tex && r.n == n && r.size == size && r.spacing == spacing;
    for (int i = 0; same && i < n; ++i) same = r.w[i] == w[i];
    if (!same) {   // the row's light: its blobs' sum, at the texels' centres, as the sprites' texture is (64 across a blob)
        if (r.tex) glDeleteTextures(1, &r.tex);
        r = GlowRow();
        r.n = n; r.size = size; r.spacing = spacing;
        for (int i = 0; i < n; ++i) r.w[i] = w[i];
        // (as fine along as across, as the sprites were: twice as fine along, the far end of a wall, seen edge-on, took a
        // smaller mip and so a blurrier one across, up to 8 levels darker there in the PC's picture)
        const int H = 64, W = std::max(64, std::min(2048, (int)std::ceil(len / size * 64.f)));
        std::vector<float> sum(size_t(W) * H, 0.f);
        float peak = 0.f;
        for (int y = 0; y < H; ++y) {
            const float v = (y + 0.5f) / H * 2 - 1;
            for (int x = 0; x < W; ++x) {
                const float at = ((x + 0.5f) / W - 0.5f) * len;   // (the row's x, its middle 0)
                float s = 0.f;
                for (int i = 0; i < n; ++i) {
                    const float u = (at - (-0.5f * len + 0.5f * size + spacing * i)) / (0.5f * size);
                    if (std::fabs(u) < 1.f) s += w[i] * softShape(0, std::sqrt(u * u + v * v));
                }
                sum[size_t(y) * W + x] = s;
                peak = std::max(peak, s);
            }
        }
        r.peak = peak > 0.f ? peak : 1.f;
        std::vector<uint8_t> px(size_t(W) * H * 4);
        for (size_t k = 0; k < sum.size(); ++k) {
            const uint8_t c = uint8_t(std::lround(std::min(1.f, sum[k] / r.peak) * 255.f));
            px[k * 4] = px[k * 4 + 1] = px[k * 4 + 2] = px[k * 4 + 3] = c;
        }
        glGenTextures(1, &r.tex);
        glBindTexture(GL_TEXTURE_2D, r.tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        LOGI("glow row %d: %d blobs, %dx%d (gl %u)", slot, n, W, H, r.tex);
    }
    const float tint[4] = {rgba[0] * r.peak, rgba[1] * r.peak, rgba[2] * r.peak, rgba[3]};
    std::memcpy(quad.mats[0].tint, tint, 16);
    quad.mats[0].shader = SH_ADDITIVE;
    quad.mats[0].diffuse = r.tex;
    quad.mats[0].flags = MAT_TWOSIDED;
    DrawParams dp;
    draw(quad, Mat4::fromPose(pose, {flipX ? -len : len, size, 1}), dp, 1);
    quad.mats[0].diffuse = 0;
}

void Renderer::drawSprite(const Vec3& c, float size, const float rgba[4], const Vec3& viewer, int tex, float roll) {
    if (gated()) return;   // (PEEK: KEEP BALL)
    Vec3 n = viewer - c;
    if (length2(n) < 1e-6f) n = {0, 0, 1};
    if (!g_softTex[0]) { g_softTex[0] = makeSoftTexture(0); g_softTex[1] = makeSoftTexture(1); }
    Quat q = fromTo({0, 0, 1}, normalize(n)) * Quat::axisAngle({0, 0, 1}, roll);
    if (glowOn_ && !(tex & 1)) { glowQuad(Mat4::fromPose({q, c}, {size, size, 1}), rgba); return; }
    std::memcpy(quad.mats[0].tint, rgba, 16);
    quad.mats[0].shader = SH_ADDITIVE;
    quad.mats[0].diffuse = g_softTex[tex & 1];
    quad.mats[0].flags = MAT_TWOSIDED;
    DrawParams dp;
    draw(quad, Mat4::fromPose({q, c}, {size, size, 1}), dp, 1);
    quad.mats[0].diffuse = 0;
}

// MANY AT ONCE (0.3.33): FIREBALL BLITZ's twelve fireballs and their 48 echoes were 190 draws for each eye, and the
// headset's processor, not its graphics chip, held it under 90 (astrobleem's log, 2026-12-26: 1,110-1,190 draws a frame,
// 84-88 a second). Between instBegin and instEnd, a draw that only adds light is kept instead, and each model's section
// goes out in one instanced draw. Light adds up the same in any order, so the picture is the same. Anything else is drawn
// at once, as is everything without its program or with PASSTHROUGH's solid things
void Renderer::instBegin() {
    instGroups_ = 0;
    instOn_ = !instOff && lean_[kLeanInst].prog && !(keeper_ && solidKeepers_);
}

bool Renderer::instTake(const Model& m, const Mat4& M, const DrawParams& dp) {
    if (m.skinned || dp.bones || dp.forceShader >= 0 || dp.skip || dp.only >= 0 || dp.mirrored || dp.erode > 0.f || dp.rim[3] > 0.f ||
        dp.glowMul != 1.f || dp.portal || dp.armHole || dp.channels || dp.shapeTex || dp.tuck || dp.decalTex || dp.floorBake || dp.reflFade[0] > 0.f ||
        dp.emissiveAdd[0] != 0.f || dp.emissiveAdd[1] != 0.f || dp.emissiveAdd[2] != 0.f) return false;
    for (const Section& s : m.sections) {
        const Material& mt = m.mats[s.material];
        if (mt.shader != SH_ADDITIVE || mt.uv != 0 || mt.mask || (mt.flags & MAT_SOFTLINE) || matChannel(mt.flags) ||
            mt.emissive[0] != 0.f || mt.emissive[1] != 0.f || mt.emissive[2] != 0.f) return false;
    }
    const bool lod = dp.distant && m.vaoLod && m.lodSections.size() == m.sections.size() && !lodOff_;
    for (size_t si = 0; si < m.sections.size(); ++si) {
        const Section& s = lod ? m.lodSections[si] : m.sections[si];
        if (!s.count) continue;
        const Material& mt = m.mats[s.material];
        const GLuint ibo = lod ? m.iboLod : m.ibo;
        InstGroup* g = nullptr;
        for (size_t k = 0; k < instGroups_ && !g; ++k)
            if (inst_[k].ibo == ibo && inst_[k].first == s.first && inst_[k].tex == mt.diffuse) g = &inst_[k];
        if (!g) {
            if (instGroups_ == inst_.size()) inst_.emplace_back();
            g = &inst_[instGroups_++];
            g->vbo = m.vbo; g->ibo = ibo; g->tex = mt.diffuse; g->first = s.first; g->count = s.count;
            g->type = lod ? m.lodType : GL_UNSIGNED_INT;
            g->at.clear();
        }
        InstVert v;
        for (int r = 0; r < 3; ++r) for (int k = 0; k < 4; ++k) v.m[r * 4 + k] = M.m[k * 4 + r];
        for (int k = 0; k < 3; ++k) v.tint[k] = mt.tint[k] * dp.tintMul[k];
        v.tint[3] = mt.tint[3] * dp.tintMul[3] * dp.alphaMul;
        v.uv[0] = dp.uvOff[0]; v.uv[1] = dp.uvOff[1];
        g->at.push_back(v);
    }
    return true;
}

void Renderer::instEnd() {
    if (!instOn_) return;
    instOn_ = false;
    if (!instGroups_) return;
    size_t n = 0;
    for (size_t k = 0; k < instGroups_; ++k) n += inst_[k].at.size();
    if (!instVbo_) glGenBuffers(1, &instVbo_);
    glBindBuffer(GL_ARRAY_BUFFER, instVbo_);
    glBufferData(GL_ARRAY_BUFFER, n * sizeof(InstVert), nullptr, GL_STREAM_DRAW);
    size_t at = 0;
    for (size_t k = 0; k < instGroups_; ++k) {
        glBufferSubData(GL_ARRAY_BUFFER, at * sizeof(InstVert), inst_[k].at.size() * sizeof(InstVert), inst_[k].at.data());
        at += inst_[k].at.size();
    }
    // the uniforms as draw() has them for these (the lean program copies them: leanSync)
    static const float zero[4] = {0, 0, 0, 0};
    su1i(uShader_, SH_ADDITIVE);
    su4fv(uEmissive_, zero);
    su1i(uUV_, 0);
    su1i(uHasMask_, 0);
    su2f(uUVOff_, 0, 0);
    su1f(uErode_, 0);
    su1i(uSoftLine_, 0);
    su2f(uRefl_, reflFadeAll[0], reflFadeAll[1]);
    su4fv(uPortal_, zero);
    su4fv(uPortalWin_, zero);
    su1f(uSolidA_, 0.f);
    glEnable(GL_BLEND);
    blendAdditive();
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glFrontFace(GL_CCW);
    glActiveTexture(GL_TEXTURE0);
    LeanVar& lv = lean_[kLeanInst];
    const Mat4 id = Mat4::identity();
    at = 0;
    for (size_t k = 0; k < instGroups_; ++k) {
        const InstGroup& g = inst_[k];
        GLuint vao = 0;
        for (const InstVao& v : instVaos_) if (v.vbo == g.vbo && v.ibo == g.ibo) vao = v.vao;
        if (!vao) {   // (the model's own vertices and triangles, and the copies' beside them)
            glGenVertexArrays(1, &vao);
            glBindVertexArray(vao);
            glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ibo);
            glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 44, (void*)0);
            glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 44, (void*)12);
            glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 44, (void*)24);
            glEnableVertexAttribArray(3); glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, 44, (void*)32);
            glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, 44, (void*)40);
            for (int l = 7; l <= 11; ++l) { glEnableVertexAttribArray(l); glVertexAttribDivisor(l, 1); }
            instVaos_.push_back({g.vbo, g.ibo, vao});
        } else glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, instVbo_);
        const size_t o = at * sizeof(InstVert);
        for (int l = 0; l < 4; ++l) glVertexAttribPointer(7 + l, 4, GL_FLOAT, GL_FALSE, sizeof(InstVert), (void*)(uintptr_t)(o + l * 16));
        glVertexAttribPointer(11, 2, GL_FLOAT, GL_FALSE, sizeof(InstVert), (void*)(uintptr_t)(o + 64));
        su1i(uHasDiffuse_, g.tex ? 1 : 0);
        glBindTexture(GL_TEXTURE_2D, g.tex);
        glUseProgram(lv.prog);
        leanSync(lv, viewProj_, id);
        glDrawElementsInstanced(GL_TRIANGLES, (GLsizei)g.count, g.type, (void*)(uintptr_t)(g.first * (g.type == GL_UNSIGNED_SHORT ? 2 : 4)), (GLsizei)g.at.size());
        glUseProgram(prog_);
        ++drawCalls;
        trisDrawn += g.count / 3 * g.at.size();
        leanDrawn += g.count / 3 * g.at.size();
        at += g.at.size();
    }
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
}

void Renderer::glowBegin() { glowOn_ = true; glow_.clear(); }

void Renderer::glowQuad(const Mat4& m, const float rgba[4]) {
    static const float x[4] = {-0.5f, 0.5f, 0.5f, -0.5f}, y[4] = {-0.5f, -0.5f, 0.5f, 0.5f};
    for (int k = 0; k < 4; ++k) {
        GlowVert v;
        for (int i = 0; i < 3; ++i) { v.p[i] = m.m[i] * x[k] + m.m[4 + i] * y[k] + m.m[12 + i]; v.nrm[i] = m.m[8 + i]; }
        v.uv[0] = x[k] + 0.5f; v.uv[1] = y[k] + 0.5f;   // (the blob is round: which way up doesn't show)
        std::memcpy(v.c, rgba, 16);
        glow_.push_back(v);
    }
}

void Renderer::glowEnd() {
    glowOn_ = false;
    const size_t n = std::min<size_t>(16383, glow_.size() / 4);   // (16-bit indices)
    if (!n) return;
    // an invisible sprite first, the ordinary way: it leaves every state and uniform as the sprites have them
    const float none[4] = {0, 0, 0, 0}, white[4] = {1, 1, 1, 1};
    const Vec3 at{glow_[0].p[0], glow_[0].p[1], glow_[0].p[2]};
    drawSprite(at, 1e-4f, none, eye_, 0);
    if (!glowVao_) {
        glGenVertexArrays(1, &glowVao_);
        glGenBuffers(1, &glowVbo_);
        glGenBuffers(1, &glowIbo_);
        glBindVertexArray(glowVao_);
        glBindBuffer(GL_ARRAY_BUFFER, glowVbo_);
        const GLsizei st = sizeof(GlowVert);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void*)0);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, st, (void*)12);
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, st, (void*)24);
        glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, st, (void*)32);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, glowIbo_);
    }
    glBindVertexArray(glowVao_);
    if (glowCap_ < n) {
        glowCap_ = std::min<size_t>(16383, std::max<size_t>(128, n * 2));
        std::vector<uint16_t> idx(glowCap_ * 6);
        for (size_t g = 0; g < glowCap_; ++g) {
            const uint16_t b = (uint16_t)(g * 4);
            const uint16_t q[6] = {b, (uint16_t)(b + 1), (uint16_t)(b + 2), b, (uint16_t)(b + 2), (uint16_t)(b + 3)};
            std::memcpy(&idx[g * 6], q, sizeof q);
        }
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * 2, idx.data(), GL_STATIC_DRAW);
    }
    glBindBuffer(GL_ARRAY_BUFFER, glowVbo_);
    glBufferData(GL_ARRAY_BUFFER, n * 4 * sizeof(GlowVert), glow_.data(), GL_STREAM_DRAW);
    const Mat4 id = Mat4::identity();
    glUniformMatrix4fv(uMVP_, 1, GL_FALSE, viewProj_.m);
    glUniformMatrix4fv(uModel_, 1, GL_FALSE, id.m);
    su4fv(uTint_, white);
    su1i(uUV_, 0);
    su1i(uHasDiffuse_, 1);
    su1i(uVColTint_, 1);
    glEnable(GL_BLEND);
    if (keeper_ && solidKeepers_) glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ONE); else blendAdditive();
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_softTex[0]);
    const bool lean = leanOn_ && !(keeper_ && solidKeepers_);   // (THE LEAN SHADER, as Renderer::draw has the sprites)
    if (lean) {
        LeanVar& lv = lean_[leanSplit_ ? leanVar(SH_ADDITIVE, 1.f) : kLeanVars];
        glUseProgram(lv.prog);
        leanSync(lv, viewProj_, id);
    }
    glDrawElements(GL_TRIANGLES, (GLsizei)(n * 6), GL_UNSIGNED_SHORT, nullptr);
    ++drawCalls;
    trisDrawn += n * 2;
    if (lean) { glUseProgram(prog_); leanDrawn += n * 2; }
    su1i(uVColTint_, 0);
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
}

void Renderer::drawPanel(const Mat4& model, const float rgba[4]) {
    if (gated()) return;   // (PEEK: KEEP BALL)
    setColor(quad, rgba, false);
    quad.mats[0].flags = MAT_TWOSIDED;
    DrawParams dp;
    dp.forceShader = SH_UNLIT;
    dp.alphaMul = 0.998f;   // below the 0.999 threshold: routes through the blended pass
    draw(quad, model, dp, 1);
}

void Renderer::drawBackdrop(const float portal[4], const float rgb[3], const float* win) {
    const float rgba[4] = {rgb[0], rgb[1], rgb[2], 1.f};
    setColor(box, rgba, false);
    const uint32_t flags = box.mats[0].flags;
    box.mats[0].flags = MAT_TWOSIDED;   // (seen from inside)
    DrawParams dp;
    dp.forceShader = SH_UNLIT;
    dp.portal = portal;
    dp.portalWin = win;
    draw(box, Mat4::fromPose({Quat{}, {0, 0, 0}}, {300.f, 300.f, 300.f}), dp, 0);
    box.mats[0].flags = flags;
}

void Renderer::drawDisc(const Mat4& model, const float rgba[4]) {
    setColor(disc, rgba, false);
    disc.mats[0].flags = MAT_TWOSIDED;
    DrawParams dp;
    dp.forceShader = SH_UNLIT;
    dp.alphaMul = 0.998f;   // (the blended pass)
    draw(disc, model, dp, 1);
}

void Renderer::drawPanelSolid(const Mat4& model, const float rgb[3]) {
    const float rgba[4] = {rgb[0], rgb[1], rgb[2], 1.f};
    setColor(quad, rgba, false);
    quad.mats[0].flags = MAT_TWOSIDED;
    DrawParams dp;
    dp.forceShader = SH_UNLIT;
    draw(quad, model, dp, 0);
}

void Renderer::drawText(const std::string& s, const Pose& pose, float height, const float rgba[4]) {
    if (gated()) return;   // (PEEK: KEEP BALL)
    // The string centred on `pose` (it faces pose +Z), each glyph a quad cw x height of the font atlas (59 cells, 6 px
    // wide). A line's glyphs go in one draw (2026-11-21: they were a draw each, about 300 for the main menu alone, and
    // the start screen was over its frame budget; the same quads, the same pixels). Spaces are left out (empty cells).
    const float cw = height * 6.f / 8.f;
    const float total = cw * s.size();
    struct V { float p[3], nrm[3], uv0[2], uv1[2]; uint8_t c[4]; };
    static const int kMaxGlyphs = 128;
    if (!textVao_) {
        glGenVertexArrays(1, &textVao_);
        glGenBuffers(1, &textVbo_);
        glGenBuffers(1, &textIbo_);
        glBindVertexArray(textVao_);
        glBindBuffer(GL_ARRAY_BUFFER, textVbo_);
        glBufferData(GL_ARRAY_BUFFER, kMaxGlyphs * 4 * sizeof(V), nullptr, GL_STREAM_DRAW);
        std::vector<uint16_t> idx(kMaxGlyphs * 6);
        for (int g = 0; g < kMaxGlyphs; ++g) {
            const uint16_t b = (uint16_t)(g * 4);
            const uint16_t q[6] = {b, (uint16_t)(b + 1), (uint16_t)(b + 2), b, (uint16_t)(b + 2), (uint16_t)(b + 3)};
            std::memcpy(&idx[g * 6], q, sizeof q);
        }
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, textIbo_);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * 2, idx.data(), GL_STATIC_DRAW);
        const GLsizei st = sizeof(V);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void*)0);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, st, (void*)12);
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, st, (void*)24);
        glEnableVertexAttribArray(3); glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, st, (void*)32);
        glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, st, (void*)40);
        glBindVertexArray(0);
    }
    static V buf[kMaxGlyphs * 4];
    const Mat4 mm = Mat4::fromPose(pose);
    const Mat4 mvp = viewProj_ * mm;
    glUniformMatrix4fv(uMVP_, 1, GL_FALSE, mvp.m);
    glUniformMatrix4fv(uModel_, 1, GL_FALSE, mm.m);
    su1i(uShader_, SH_UNLIT);
    su4fv(uTint_, rgba);
    const float zero[4] = {0, 0, 0, 0};
    su4fv(uEmissive_, zero);
    su1i(uUV_, 0);
    su1i(uHasDiffuse_, 1);
    su1i(uHasMask_, 0);
    su4f(g_uUVRect, 1, 1, 0, 0);   // (each vertex has its glyph's own place in the atlas)
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_fontTex);
    glEnable(GL_BLEND);
    blendAlpha();
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    glBindVertexArray(textVao_);
    glBindBuffer(GL_ARRAY_BUFFER, textVbo_);
    int n = 0;
    auto flush = [&]() {
        if (!n) return;
        glBufferData(GL_ARRAY_BUFFER, kMaxGlyphs * 4 * sizeof(V), nullptr, GL_STREAM_DRAW);   // (a fresh buffer: no wait)
        glBufferSubData(GL_ARRAY_BUFFER, 0, n * 4 * sizeof(V), buf);
        glDrawElements(GL_TRIANGLES, n * 6, GL_UNSIGNED_SHORT, nullptr);
        n = 0;
    };
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c == ' ') continue;
        const bool under = c == '_';   // no '_' cell in the atlas: the dash, dropped to the baseline
        const int g = under ? '-' - 32 : (c >= 32 && c <= 'Z') ? c - 32 : 0;
        const float x = -total * 0.5f + cw * (i + 0.5f), y = under ? -height * 0.42f : 0.f;
        const float u0 = g / 59.f, u1 = (g + 1) / 59.f;
        // (the unit quad's corners and texture coordinates: (-0.5, -0.5) at the atlas's bottom, v 1; top v 0)
        const float cx[4] = {-0.5f, 0.5f, 0.5f, -0.5f}, cy[4] = {-0.5f, -0.5f, 0.5f, 0.5f};
        const float cu[4] = {u0, u1, u1, u0}, cv[4] = {1, 1, 0, 0};
        for (int k = 0; k < 4; ++k) {
            V& v = buf[n * 4 + k];
            v.p[0] = x + cx[k] * cw; v.p[1] = y + cy[k] * height; v.p[2] = 0;
            v.nrm[0] = 0; v.nrm[1] = 0; v.nrm[2] = 1;
            v.uv0[0] = cu[k]; v.uv0[1] = cv[k];
            v.uv1[0] = v.uv1[1] = 0;
            v.c[0] = v.c[1] = v.c[2] = v.c[3] = 255;
        }
        if (++n == kMaxGlyphs) flush();
    }
    flush();
    glBindVertexArray(0);
    quad.mats[0].diffuse = 0;
    glDepthMask(GL_TRUE);
}

void Renderer::uiGlyphs(std::vector<UiVert>& out, const std::string& s, const Mat4& m, float height, const float rgba[4]) {
    // (drawText's glyphs, placed in the world here, each vertex the line's colour)
    const float cw = height * 6.f / 8.f, total = cw * s.size();
    uint8_t c[4];
    for (int k = 0; k < 4; ++k) c[k] = (uint8_t)std::lround(std::min(1.f, std::max(0.f, rgba[k])) * 255.f);
    const Vec3 n{m.m[8], m.m[9], m.m[10]};
    for (size_t i = 0; i < s.size(); ++i) {
        char ch = s[i];
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch == ' ') continue;
        const bool under = ch == '_';
        const int g = under ? '-' - 32 : (ch >= 32 && ch <= 'Z') ? ch - 32 : 0;
        const float x = -total * 0.5f + cw * (i + 0.5f), y = under ? -height * 0.42f : 0.f;
        const float u0 = g / 59.f, u1 = (g + 1) / 59.f;
        const float cx[4] = {-0.5f, 0.5f, 0.5f, -0.5f}, cy[4] = {-0.5f, -0.5f, 0.5f, 0.5f};
        const float cu[4] = {u0, u1, u1, u0}, cv[4] = {1, 1, 0, 0};
        for (int k = 0; k < 4; ++k) {
            UiVert v;
            const float lx = x + cx[k] * cw, ly = y + cy[k] * height;
            v.p[0] = m.m[0] * lx + m.m[4] * ly + m.m[12];
            v.p[1] = m.m[1] * lx + m.m[5] * ly + m.m[13];
            v.p[2] = m.m[2] * lx + m.m[6] * ly + m.m[14];
            v.nrm[0] = n.x; v.nrm[1] = n.y; v.nrm[2] = n.z;
            v.uv0[0] = cu[k]; v.uv0[1] = cv[k];
            v.uv1[0] = v.uv1[1] = 0;
            std::memcpy(v.c, c, 4);
            out.push_back(v);
        }
    }
}

void Renderer::uiBegin() {
    uiOn_ = !(keeper_ && solidKeepers_);   // (PASSTHROUGH's solid things: each panel its own draw, as drawPanel has them)
    uiQuads_.clear();
    uiText_.clear();
}

void Renderer::uiQuad(const Mat4& model, const float rgba[4]) {
    if (gated()) return;   // (PEEK: KEEP BALL, as drawPanel)
    if (!uiOn_) { drawPanel(model, rgba); return; }
    const float a[4] = {rgba[0], rgba[1], rgba[2], rgba[3] * 0.998f};   // (as drawPanel: the blended pass)
    uint8_t c[4];
    for (int k = 0; k < 4; ++k) c[k] = (uint8_t)std::lround(std::min(1.f, std::max(0.f, a[k])) * 255.f);
    const float cx[4] = {-0.5f, 0.5f, 0.5f, -0.5f}, cy[4] = {-0.5f, -0.5f, 0.5f, 0.5f};
    for (int k = 0; k < 4; ++k) {
        UiVert v;
        v.p[0] = model.m[0] * cx[k] + model.m[4] * cy[k] + model.m[12];
        v.p[1] = model.m[1] * cx[k] + model.m[5] * cy[k] + model.m[13];
        v.p[2] = model.m[2] * cx[k] + model.m[6] * cy[k] + model.m[14];
        v.nrm[0] = model.m[8]; v.nrm[1] = model.m[9]; v.nrm[2] = model.m[10];
        v.uv0[0] = 0.5f; v.uv0[1] = 0.5f;   // (the white texture's one texel)
        v.uv1[0] = v.uv1[1] = 0;
        std::memcpy(v.c, c, 4);
        uiQuads_.push_back(v);
    }
}

void Renderer::uiText(const std::string& s, const Pose& pose, float height, const float rgba[4]) {
    if (!uiOn_) { drawText(s, pose, height, rgba); return; }
    uiGlyphs(uiText_, s, Mat4::fromPose(pose), height, rgba);
}

void Renderer::uiEnd() {
    if (!uiOn_) return;
    uiOn_ = false;
    const size_t nq = uiQuads_.size() / 4, nt = uiText_.size() / 4, n = nq + nt;
    if (!n) return;
    if (!whiteTex_) {
        const uint8_t px[4] = {255, 255, 255, 255};
        glGenTextures(1, &whiteTex_);
        glBindTexture(GL_TEXTURE_2D, whiteTex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    if (!uiVao_) {
        glGenVertexArrays(1, &uiVao_);
        glGenBuffers(1, &uiVbo_);
        glGenBuffers(1, &uiIbo_);
        glBindVertexArray(uiVao_);
        glBindBuffer(GL_ARRAY_BUFFER, uiVbo_);
        const GLsizei st = sizeof(UiVert);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void*)0);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, st, (void*)12);
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, st, (void*)24);
        glEnableVertexAttribArray(3); glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, st, (void*)32);
        glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, st, (void*)40);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, uiIbo_);
        glBindVertexArray(0);
    }
    const size_t cap = std::min<size_t>(16383, n);   // (16-bit indices: 16383 quads at most)
    glBindVertexArray(uiVao_);
    if (uiCap_ < cap) {   // the quads' indices, two triangles each, for as many as it has held
        uiCap_ = std::min<size_t>(16383, std::max(cap, uiCap_ * 2));
        std::vector<uint16_t> idx(uiCap_ * 6);
        for (size_t g = 0; g < uiCap_; ++g) {
            const uint16_t b = (uint16_t)(g * 4);
            const uint16_t q[6] = {b, (uint16_t)(b + 1), (uint16_t)(b + 2), b, (uint16_t)(b + 2), (uint16_t)(b + 3)};
            std::memcpy(&idx[g * 6], q, sizeof q);
        }
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * 2, idx.data(), GL_STATIC_DRAW);
    }
    // one buffer a batch: the panels' quads, then the glyphs
    glBindBuffer(GL_ARRAY_BUFFER, uiVbo_);
    glBufferData(GL_ARRAY_BUFFER, n * 4 * sizeof(UiVert), nullptr, GL_STREAM_DRAW);
    if (nq) glBufferSubData(GL_ARRAY_BUFFER, 0, nq * 4 * sizeof(UiVert), uiQuads_.data());
    if (nt) glBufferSubData(GL_ARRAY_BUFFER, nq * 4 * sizeof(UiVert), nt * 4 * sizeof(UiVert), uiText_.data());
    const Mat4 id = Mat4::identity();
    glUniformMatrix4fv(uMVP_, 1, GL_FALSE, viewProj_.m);
    glUniformMatrix4fv(uModel_, 1, GL_FALSE, id.m);
    su1i(uShader_, SH_UNLIT);
    const float white[4] = {1, 1, 1, 1}, zero[4] = {0, 0, 0, 0};
    su4fv(uTint_, white);
    su4fv(uEmissive_, zero);
    su1i(uUV_, 0);
    su1i(uHasDiffuse_, 1);
    su1i(uHasMask_, 0);
    su4f(g_uUVRect, 1, 1, 0, 0);
    su1i(uVColTint_, 1);
    glEnable(GL_BLEND);
    blendAlpha();
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    glActiveTexture(GL_TEXTURE0);
    for (int part = 0; part < 2; ++part) {   // (the panels, then the text over them)
        const size_t first = part ? nq : 0, count = std::min(part ? nt : nq, cap - std::min(cap, first));
        if (!count) continue;
        glBindTexture(GL_TEXTURE_2D, part ? g_fontTex : whiteTex_);
        glDrawElements(GL_TRIANGLES, (GLsizei)(count * 6), GL_UNSIGNED_SHORT, (void*)(uintptr_t)(first * 6 * 2));
        ++drawCalls;
        trisDrawn += count * 2;
    }
    su1i(uVColTint_, 0);
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
}

// (each ribbon's vertices in a fresh buffer of their own size: to 0.3.32 each was written over the last one's, still in
// use, so the driver waited or copied for each: THE GUTTER's 36 lines were 30% of the SQUARE's drawing on the PC,
// 2026-12-24. Mapped unsynchronized instead, the PC's driver stopped for each and the CPU's time doubled)
static void streamVerts(const void* v, int n) { glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)n * 44, v, GL_STREAM_DRAW); }

void Renderer::drawRibbon(const Vec3* pts, int n, float width, const float rgba[4], bool taper) {
    if (gated()) return;   // (PEEK: KEEP BALL)
    if (n < 2) return;
    if (!ribbonVao_) {
        glGenVertexArrays(1, &ribbonVao_);
        glGenBuffers(1, &ribbonVbo_);
        glBindVertexArray(ribbonVao_);
        glBindBuffer(GL_ARRAY_BUFFER, ribbonVbo_);
        glBufferData(GL_ARRAY_BUFFER, 256 * 2 * 44, nullptr, GL_STREAM_DRAW);
        const GLsizei st = 44;
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void*)0);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, st, (void*)12);
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, st, (void*)24);
        glEnableVertexAttribArray(3); glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, st, (void*)32);
        glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, st, (void*)40);
        glBindVertexArray(0);
    }
    n = std::min(n, 256);
    struct V { float p[3], nrm[3], uv0[2], uv1[2]; uint8_t c[4]; };
    static V buf[512];
    // a smooth loop (its last point on its first, as the full SHOT CLOCK ring is): both ends turned the same way, so
    // the two ends meet edge to edge, without a sliver of light or a gap where it closes. (A loop with a corner there,
    // as the squares, diamonds and octagons drawn in main.cpp have, is left as it was: its other corners aren't
    // mitred either.)
    bool loop = false;
    if (n > 2 && length2(pts[n - 1] - pts[0]) < 1e-12f)
        loop = dot(normalize(pts[1] - pts[0]), normalize(pts[n - 1] - pts[n - 2])) > 0.95f;
    for (int i = 0; i < n; ++i) {
        Vec3 d = (i + 1 < n) ? pts[i + 1] - pts[i] : pts[i] - pts[i - 1];
        if (loop && (i == 0 || i == n - 1)) d = pts[1] - pts[n - 2];
        Vec3 side = normalize(cross(d, eye_ - pts[i]));
        float t = float(i) / float(n - 1);          // 0 = tail, 1 = head
        float w = taper ? width * (0.15f + 0.85f * t) : width;
        uint8_t a = taper ? uint8_t(255 * t * t) : 255;
        for (int k = 0; k < 2; ++k) {
            V& v = buf[i * 2 + k];
            Vec3 q = pts[i] + side * (k ? w : -w);
            v.p[0] = q.x; v.p[1] = q.y; v.p[2] = q.z;
            v.nrm[0] = 0; v.nrm[1] = 1; v.nrm[2] = 0;
            v.uv0[0] = float(k); v.uv0[1] = t; v.uv1[0] = v.uv1[1] = 0;
            v.c[0] = v.c[1] = v.c[2] = 255; v.c[3] = a;
        }
    }
    glBindBuffer(GL_ARRAY_BUFFER, ribbonVbo_);
    static_assert(sizeof(V) == 44, "streamVerts' vertex");
    streamVerts(buf, n * 2);
    Mat4 id = Mat4::identity();
    glUniformMatrix4fv(uMVP_, 1, GL_FALSE, viewProj_.m);
    glUniformMatrix4fv(uModel_, 1, GL_FALSE, id.m);
    su1i(uShader_, SH_UNLIT);
    su4fv(uTint_, rgba);
    float zero[4] = {0, 0, 0, 0};
    su4fv(uEmissive_, zero);
    su1i(uUV_, 0);
    su4f(g_uUVRect, 1, 1, 0, 0);   // uv0.x = 0..1 across the ribbon (feathered edges)
    su1i(uHasDiffuse_, 0);
    su1i(uHasMask_, 0);
    glEnable(GL_BLEND);
    blendAdditive();   // additive light
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    su1i(uVColFade_, 1);
    glBindVertexArray(ribbonVao_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, n * 2);
    glBindVertexArray(0);
    su1i(uVColFade_, 0);
    glDepthMask(GL_TRUE);
}

void Renderer::drawRibbons(const Ribbon* rs, int count) {
    if (gated()) return;   // (PEEK: KEEP BALL)
    constexpr int kCap = 2048;
    if (!ribbonsVao_) {
        glGenVertexArrays(1, &ribbonsVao_);
        glGenBuffers(1, &ribbonsVbo_);
        glBindVertexArray(ribbonsVao_);
        glBindBuffer(GL_ARRAY_BUFFER, ribbonsVbo_);
        glBufferData(GL_ARRAY_BUFFER, kCap * 44, nullptr, GL_STREAM_DRAW);
        const GLsizei st = 44;
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void*)0);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, st, (void*)12);
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, st, (void*)24);
        glEnableVertexAttribArray(3); glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, st, (void*)32);
        glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, st, (void*)40);
        glBindVertexArray(0);
    }
    struct V { float p[3], nrm[3], uv0[2], uv1[2]; uint8_t c[4]; };
    static V buf[kCap];
    int m = 0;
    float S = 1.f;   // (colours over 1, a bright glow's: all of them carried over S, the tint S)
    for (int r = 0; r < count; ++r)
        for (int c = 0; c < 3; ++c) S = std::max(S, rs[r].rgba[c]);
    auto b8 = [S](float x) { return uint8_t(std::lround(std::min(1.f, std::max(0.f, x / S)) * 255.f)); };
    for (int r = 0; r < count; ++r) {
        const Vec3* pts = rs[r].pts;
        const int n = std::min(rs[r].n, 256);
        if (n < 2 || m + n * 2 + 2 > kCap) continue;
        const bool taper = rs[r].taper;
        const float width = rs[r].width;
        const uint8_t cr = b8(rs[r].rgba[0]), cg = b8(rs[r].rgba[1]), cb = b8(rs[r].rgba[2]);
        if (m > 0) buf[m] = buf[m - 1], ++m;   // (the join: the last vertex again, then this ribbon's first, twice)
        const int first = m;
        for (int i = 0; i < n; ++i) {   // (as drawRibbon, but no loops: the stream's ribbons never close)
            Vec3 d = (i + 1 < n) ? pts[i + 1] - pts[i] : pts[i] - pts[i - 1];
            Vec3 side = normalize(cross(d, eye_ - pts[i]));
            float t = float(i) / float(n - 1);
            float w = taper ? width * (0.15f + 0.85f * t) : width;
            uint8_t a = taper ? uint8_t(255 * t * t) : 255;
            for (int k = 0; k < 2; ++k) {
                V& v = buf[m++];
                Vec3 q = pts[i] + side * (k ? w : -w);
                v.p[0] = q.x; v.p[1] = q.y; v.p[2] = q.z;
                v.nrm[0] = 0; v.nrm[1] = 1; v.nrm[2] = 0;
                v.uv0[0] = float(k); v.uv0[1] = t; v.uv1[0] = v.uv1[1] = 0;
                v.c[0] = cr; v.c[1] = cg; v.c[2] = cb; v.c[3] = a;
            }
        }
        if (first > 0) {   // (the join's second half: this ribbon's first vertex once more, in front of it)
            for (int i = m; i > first; --i) buf[i] = buf[i - 1];
            ++m;
        }
    }
    if (m < 4) return;
    glBindBuffer(GL_ARRAY_BUFFER, ribbonsVbo_);
    static_assert(sizeof(V) == 44, "streamVerts' vertex");
    streamVerts(buf, m);
    Mat4 id = Mat4::identity();
    glUniformMatrix4fv(uMVP_, 1, GL_FALSE, viewProj_.m);
    glUniformMatrix4fv(uModel_, 1, GL_FALSE, id.m);
    su1i(uShader_, SH_UNLIT);
    const float tint[4] = {S, S, S, 1};
    su4fv(uTint_, tint);
    float zero[4] = {0, 0, 0, 0};
    su4fv(uEmissive_, zero);
    su1i(uUV_, 0);
    su4f(g_uUVRect, 1, 1, 0, 0);
    su1i(uHasDiffuse_, 0);
    su1i(uHasMask_, 0);
    glEnable(GL_BLEND);
    blendAdditive();
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    su1i(uVColFade_, 1);
    su1i(uVColTint_, 1);   // (each ribbon's colour, in its vertices)
    glBindVertexArray(ribbonsVao_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, m);
    glBindVertexArray(0);
    su1i(uVColTint_, 0);
    su1i(uVColFade_, 0);
    glDepthMask(GL_TRUE);
}

static const char* kAlphaVS = R"(#version 300 es
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));   // one triangle over the view
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";
static const char* kAlphaFS = R"(#version 300 es
precision highp float;
uniform sampler2D uTex;
out vec4 oColor;
vec3 toSrgb(vec3 c) { return mix(c * 12.92, 1.055 * pow(max(c, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c)); }
void main() {
    vec4 c = texelFetch(uTex, ivec2(gl_FragCoord.xy), 0);   // linear, premultiplied
    float a = clamp(max(c.a, max(c.r, max(c.g, c.b))), 0.0, 1.0);   // light added over nothing counts as cover
    vec3 s = a > 0.0 ? clamp(c.rgb / a, 0.0, 1.0) : vec3(0.0);
    oColor = vec4(toSrgb(s), a);
}
)";

void Renderer::transparentOut(GLuint srgbTex) {
    if (!alphaProg_) {
        GLuint vs = compile(GL_VERTEX_SHADER, kAlphaVS), fs = compile(GL_FRAGMENT_SHADER, kAlphaFS);
        alphaProg_ = glCreateProgram();
        glAttachShader(alphaProg_, vs);
        glAttachShader(alphaProg_, fs);
        glLinkProgram(alphaProg_);
        GLint ok = 0;
        glGetProgramiv(alphaProg_, GL_LINK_STATUS, &ok);
        if (!ok) LOGE("transparent output: shader link failed");
    }
    glUseProgram(alphaProg_);
    glUniform1i(glGetUniformLocation(alphaProg_, "uTex"), 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, srgbTex);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(quad.vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(prog_);
    glEnable(GL_DEPTH_TEST);
}

void Renderer::drawScreenTexture(GLuint tex, float alpha, bool behind) {
    if (!tex || alpha <= 0) return;
    Mat4 m = Mat4::identity();
    m.m[0] = 2; m.m[5] = 2; m.m[10] = 0;   // quad [-0.5, 0.5] -> clip [-1, 1], z = 0
    glUseProgram(prog_);
    glUniformMatrix4fv(uMVP_, 1, GL_FALSE, m.m);
    glUniformMatrix4fv(uModel_, 1, GL_FALSE, m.m);
    su1i(uShader_, SH_UNLIT);
    const float tint[4] = {1, 1, 1, alpha}, zero[4] = {0, 0, 0, 0};
    su4fv(uTint_, tint);
    su4fv(uEmissive_, zero);
    su1i(uUV_, 0);
    su4f(g_uUVRect, 1, -1, 0, 1);   // framebuffer rows run bottom-up
    su1i(uHasDiffuse_, 1);
    su1i(uHasMask_, 0);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, tex);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    if (behind) glBlendFunc(GL_ONE_MINUS_DST_ALPHA, GL_ONE);   // (black only: the alpha filled, the colours kept)
    else blendAlpha();
    glDepthMask(GL_FALSE);
    glBindVertexArray(quad.vao);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
    su4f(g_uUVRect, 1, 1, 0, 0);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

void Renderer::fadeToRoom(float k) {
    if (k <= 0) return;
    Mat4 m = Mat4::identity();
    m.m[0] = 2; m.m[5] = 2; m.m[10] = 0;   // quad [-0.5, 0.5] -> clip [-1, 1], z = 0
    glUseProgram(prog_);
    glUniformMatrix4fv(uMVP_, 1, GL_FALSE, m.m);
    glUniformMatrix4fv(uModel_, 1, GL_FALSE, m.m);
    su1i(uShader_, SH_UNLIT);
    const float tint[4] = {0, 0, 0, std::min(1.f, k)}, zero[4] = {0, 0, 0, 0};
    su4fv(uTint_, tint);
    su4fv(uEmissive_, zero);
    su1i(uUV_, 0);
    su1i(uHasDiffuse_, 0);
    su1i(uHasMask_, 0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_ZERO, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE_MINUS_SRC_ALPHA);   // premultiplied: scale it all
    glDepthMask(GL_FALSE);
    glBindVertexArray(quad.vao);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

static const char* kDepthVS = R"(#version 300 es
layout(location=0) in vec3 aPos;
uniform mat4 uMVP;
uniform mat4 uModel;
out vec3 vW;
void main() { vec4 p = vec4(aPos, 1.0); vW = (uModel * p).xyz; gl_Position = uMVP * p; }
)";
static const char* kDepthFS = R"(#version 300 es
precision highp float;
precision highp sampler2DArray;
uniform sampler2DArray uDepth;
uniform int uLayer;
uniform mat4 uDepthVP;
uniform mat4 uDepthView;
uniform vec2 uNearFar;
uniform vec4 uCol;
in vec3 vW;
out vec4 oColor;
void main() {
    vec4 c = uDepthVP * vec4(vW, 1.0);
    if (c.w <= 0.0) discard;
    vec2 uv = c.xy / c.w * 0.5 + 0.5;
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) discard;   // outside the depth cameras' view
    // the nearest of 9 samples round the spot (1.5 texels apart): the depth map is coarse, so a real thing's edge
    // gets covered cleanly instead of speckling (a slightly wider dark border round it)
    vec2 px = 1.5 / vec2(textureSize(uDepth, 0).xy);
    float d = 1.0;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i)
            d = min(d, texture(uDepth, vec3(uv + vec2(float(i), float(j)) * px, float(uLayer))).r);
    float n = uNearFar.x, f = uNearFar.y;
    // depth in [0, 1] to metres along the depth camera's axis (an infinite far plane when farZ is huge)
    float real = f > 1.0e5 ? n / max(1.0e-5, 1.0 - d) : (2.0 * n * f) / (f + n - (2.0 * d - 1.0) * (f - n));
    float glass = -(uDepthView * vec4(vW, 1.0)).z;
    if (real >= glass - 0.10) discard;   // the real surface is beyond the glass: your room shows there
    oColor = uCol;
}
)";

void Renderer::drawDepthBacking(const Mat4* quads, int n, GLuint depthTex, int layer, const Mat4& depthView, const Mat4& depthProj,
                                float nearZ, float farZ, const float rgba[4]) {
    if (gated()) return;   // (PEEK: KEEP BALL)
    if (!depthTex || n <= 0) return;
    if (!depthProg_) {
        depthProg_ = glCreateProgram();
        glAttachShader(depthProg_, compile(GL_VERTEX_SHADER, kDepthVS));
        glAttachShader(depthProg_, compile(GL_FRAGMENT_SHADER, kDepthFS));
        glLinkProgram(depthProg_);
        GLint ok = 0;
        glGetProgramiv(depthProg_, GL_LINK_STATUS, &ok);
        if (!ok) {
            char buf[2048];
            glGetProgramInfoLog(depthProg_, sizeof buf, nullptr, buf);
            LOGE("depth program link failed: %s", buf);
        }
        dMVP_ = glGetUniformLocation(depthProg_, "uMVP");
        dModel_ = glGetUniformLocation(depthProg_, "uModel");
        dDepthVP_ = glGetUniformLocation(depthProg_, "uDepthVP");
        dDepthView_ = glGetUniformLocation(depthProg_, "uDepthView");
        dNearFar_ = glGetUniformLocation(depthProg_, "uNearFar");
        dLayer_ = glGetUniformLocation(depthProg_, "uLayer");
        dTex_ = glGetUniformLocation(depthProg_, "uDepth");
        dCol_ = glGetUniformLocation(depthProg_, "uCol");
        LOGI("depth backing program %s", ok ? "ready" : "FAILED");
    }
    glUseProgram(depthProg_);
    const Mat4 dvp = depthProj * depthView;
    glUniformMatrix4fv(dDepthVP_, 1, GL_FALSE, dvp.m);
    glUniformMatrix4fv(dDepthView_, 1, GL_FALSE, depthView.m);
    glUniform2f(dNearFar_, nearZ, farZ > 1.0e6f || farZ != farZ ? 1.0e6f : farZ);
    glUniform1i(dLayer_, layer);
    const float col[4] = {rgba[0], rgba[1], rgba[2], 1.f};   // premultiplied, opaque
    glUniform4fv(dCol_, 1, col);
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D_ARRAY, depthTex);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    glUniform1i(dTex_, 5);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    // under what is already there: dst + (1 - dst coverage) * src
    glBlendFuncSeparate(GL_ONE_MINUS_DST_ALPHA, GL_ONE, GL_ONE_MINUS_DST_ALPHA, GL_ONE);
    glBindVertexArray(quad.vao);
    for (int i = 0; i < n; ++i) {
        const Mat4 mvp = viewProj_ * quads[i];
        glUniformMatrix4fv(dMVP_, 1, GL_FALSE, mvp.m);
        glUniformMatrix4fv(dModel_, 1, GL_FALSE, quads[i].m);
        glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
    }
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    glActiveTexture(GL_TEXTURE0);
    glDepthMask(GL_TRUE);
    glUseProgram(prog_);
}

void Renderer::drawTexturedPanel(const Mat4& model, GLuint tex, const float rgba[4], bool flipV, const float* uv) {
    if (gated()) return;   // (PEEK: KEEP BALL)
    setColor(quad, rgba, false);
    quad.mats[0].flags = MAT_TWOSIDED;
    quad.mats[0].diffuse = tex;
    DrawParams dp;
    dp.forceShader = SH_UNLIT;
    dp.alphaMul = 0.998f;
    if (uv) su4f(g_uUVRect, uv[0], uv[1], uv[2], uv[3]);
    else if (flipV) su4f(g_uUVRect, 1, -1, 0, 1);   // render targets are bottom-up
    else su4f(g_uUVRect, 1, 1, 0, 0);
    draw(quad, model, dp, 1);
    su4f(g_uUVRect, 1, 1, 0, 0);
    quad.mats[0].diffuse = 0;
}

// ------------------------------------------------------------------ GRAPHICS: passes over a finished frame (0.3.22)
// (the post-processing review, 2026-11-11, and the owner's go, 11-19: BLOOM on the headset and the PC spectator;
// AMBIENT OCCLUSION and VIGNETTE on the PC spectator only, where they cost the players nothing)
static const char* kPostVS = R"(#version 300 es
out vec2 vUV;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));   // one triangle over the view
    vUV = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";
// BLOOM's bright part at a quarter of the frame's size: four filtered taps of 2 x 2 texels each, the light above the
// threshold (a soft knee) taken from each tap before they are averaged, so a thin bright line far away still glows
static const char* kBloomPreFS = R"(#version 300 es
precision mediump float;
in vec2 vUV;
uniform sampler2D uTex;
uniform vec2 uTexel;
uniform float uThreshold;
out vec4 oColor;
vec3 bright(vec2 uv) {
    vec3 c = texture(uTex, uv).rgb;
    float y = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float k = clamp((y - uThreshold) / max(1e-3, 1.0 - uThreshold), 0.0, 1.0);
    return c * k * k;
}
void main() {
    vec3 s = bright(vUV + uTexel * vec2(-1.0, -1.0)) + bright(vUV + uTexel * vec2(1.0, -1.0)) +
             bright(vUV + uTexel * vec2(-1.0, 1.0)) + bright(vUV + uTexel * vec2(1.0, 1.0));
    oColor = vec4(s * 0.25, 1.0);
}
)";
// halving it (the dual filter's down step): the middle and the four corners a source texel out
static const char* kBloomDownFS = R"(#version 300 es
precision mediump float;
in vec2 vUV;
uniform sampler2D uTex;
uniform vec2 uTexel;
out vec4 oColor;
void main() {
    vec3 s = texture(uTex, vUV).rgb * 4.0;
    s += texture(uTex, vUV - uTexel).rgb + texture(uTex, vUV + uTexel).rgb;
    s += texture(uTex, vUV + vec2(uTexel.x, -uTexel.y)).rgb + texture(uTex, vUV - vec2(uTexel.x, -uTexel.y)).rgb;
    oColor = vec4(s * 0.125, 1.0);
}
)";
// doubling it back (the dual filter's up step), weighted and added onto that size's own: each size a wider glow
static const char* kBloomUpFS = R"(#version 300 es
precision mediump float;
in vec2 vUV;
uniform sampler2D uTex;
uniform vec2 uHalf;
uniform float uWeight;
out vec4 oColor;
void main() {
    vec3 s = texture(uTex, vUV + vec2(-2.0 * uHalf.x, 0.0)).rgb + texture(uTex, vUV + vec2(2.0 * uHalf.x, 0.0)).rgb +
             texture(uTex, vUV + vec2(0.0, -2.0 * uHalf.y)).rgb + texture(uTex, vUV + vec2(0.0, 2.0 * uHalf.y)).rgb;
    s += 2.0 * (texture(uTex, vUV + vec2(-uHalf.x, uHalf.y)).rgb + texture(uTex, vUV + uHalf).rgb +
                texture(uTex, vUV + vec2(uHalf.x, -uHalf.y)).rgb + texture(uTex, vUV - uHalf).rgb);
    oColor = vec4(s * (uWeight / 12.0), 1.0);
}
)";
static const char* kBloomOutFS = R"(#version 300 es
precision mediump float;
in vec2 vUV;
uniform sampler2D uTex;
uniform float uStrength;
out vec4 oColor;
void main() { oColor = vec4(texture(uTex, vUV).rgb * uStrength, 0.0); }
)";
// AMBIENT OCCLUSION at half size from the frame's depth, as the review's mock-up: 16 points in a 45 cm disc round each
// pixel, those nearer the eye than the surface there counting (less the further in front), the disc turned at each
// pixel (blurred out after); and how much that darkens here: nothing where the frame is bright (glowing lines, balls)
static const char* kAoFS = R"(#version 300 es
precision highp float;
in vec2 vUV;
uniform highp sampler2D uDepth;
uniform sampler2D uCol;
uniform vec4 uProj;
uniform float uStrength;
out vec4 oColor;
float viewZ(vec2 uv) {
    float z = texture(uDepth, uv).r * 2.0 - 1.0;
    return 2.0 * uProj.z * uProj.w / (uProj.w + uProj.z - z * (uProj.w - uProj.z));
}
void main() {
    float z = viewZ(vUV);
    float k = 1.0 - clamp(dot(texture(uCol, vUV).rgb, vec3(0.2126, 0.7152, 0.0722)) * 2.2, 0.0, 1.0);
    if (z > 80.0 || k <= 0.0) { oColor = vec4(1.0); return; }
    const float R = 0.45;
    vec2 perM = 0.5 * uProj.xy / z;
    float rot = 6.2831853 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float occ = 0.0;
    for (int i = 0; i < 16; ++i) {
        float fi = float(i);
        float r = R * sqrt((fi + 0.5) / 16.0);
        float ang = rot + fi * 2.3999632;
        float dz = z - viewZ(vUV + vec2(cos(ang), sin(ang)) * r * perM);
        if (dz > 0.03 && dz < R * 2.5) occ += 1.0 - dz / (R * 2.5);
    }
    oColor = vec4(vec3(1.0 - uStrength * k * (occ / 16.0)), 1.0);
}
)";
static const char* kAoBlurFS = R"(#version 300 es
precision mediump float;
in vec2 vUV;
uniform sampler2D uTex;
uniform vec2 uTexel;
out vec4 oColor;
void main() {
    float s = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) s += texture(uTex, vUV + vec2(float(x), float(y)) * 1.5 * uTexel).r;
    oColor = vec4(vec3(s / 9.0), 1.0);
}
)";
// the frame times the occlusion and the VIGNETTE (darker toward the edges, the review's)
static const char* kDarkenFS = R"(#version 300 es
precision mediump float;
in vec2 vUV;
uniform sampler2D uTex;
uniform float uUseAo;
uniform float uVignette;
out vec4 oColor;
void main() {
    float f = uUseAo > 0.5 ? texture(uTex, vUV).r : 1.0;
    float e = clamp((length((vUV - 0.5) * 2.0) / 1.414 - 0.35) / 0.65, 0.0, 1.0);
    f *= 1.0 - uVignette * e * e;
    oColor = vec4(vec3(f), 1.0);
}
)";

GLuint Renderer::postProgram(int k) {
    static const char* fs[kPostProgs] = {kBloomPreFS, kBloomDownFS, kBloomUpFS, kBloomOutFS, kAoFS, kAoBlurFS, kDarkenFS};
    if (!postProg_[k]) {
        GLuint p = glCreateProgram();
        glAttachShader(p, compile(GL_VERTEX_SHADER, kPostVS));
        glAttachShader(p, compile(GL_FRAGMENT_SHADER, fs[k]));
        glLinkProgram(p);
        GLint ok = 0;
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) {
            char buf[1024];
            glGetProgramInfoLog(p, sizeof buf, nullptr, buf);
            LOGE("graphics pass %d: link failed: %s", k, buf);
        }
        postProg_[k] = p;
    }
    glUseProgram(postProg_[k]);
    return postProg_[k];
}

// (the frame's own textures are read through these: an eye's swapchain image or a window's picture has no mipmaps and
// its own filter isn't ours to set)
void Renderer::samplers() {
    if (linear_) return;
    glGenSamplers(1, &linear_);
    glSamplerParameteri(linear_, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glSamplerParameteri(linear_, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glSamplerParameteri(linear_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(linear_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenSamplers(1, &nearest_);
    glSamplerParameteri(nearest_, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glSamplerParameteri(nearest_, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glSamplerParameteri(nearest_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(nearest_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

static void makeTarget(GLuint& tex, GLuint& fbo, GLenum fmt, int w, int h) {
    if (tex) glDeleteTextures(1, &tex);
    if (!fbo) glGenFramebuffers(1, &fbo);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, fmt, w, h);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
}

static void postState() {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
}

void Renderer::bloom(GLuint src, int w, int h, GLuint dst, float threshold, float strength, bool overAlpha) {
    if (!src || w < 64 || h < 64 || strength <= 0) return;
    const float kScatter = 0.85f;   // (each wider glow's share: the review's sizes were near even)
    if (w != bloomW_ || h != bloomH_) {
        for (int i = 0; i < kBloomLevels; ++i) {
            bloomLW_[i] = std::max(1, w >> (2 + i));
            bloomLH_[i] = std::max(1, h >> (2 + i));
            makeTarget(bloomTex_[i], bloomFbo_[i], GL_SRGB8_ALPHA8, bloomLW_[i], bloomLH_[i]);
        }
        bloomW_ = w; bloomH_ = h;
    }
    // (a target drawn over whole: what it held isn't wanted, said so before its pass, or a tiled GPU reads it all back
    // into its tiles first; 0.3.33, the first 30 s of a match in THE SQUARE at 77-88 a second with bloom, 90 without)
    auto fresh = [&]() {
        if (bloomReloads_) return;
        const GLenum c = GL_COLOR_ATTACHMENT0;
        glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &c);
    };
    samplers();
    postState();
    glBindVertexArray(quad.vao);
    glActiveTexture(GL_TEXTURE0);
    GLuint p = postProgram(PP_BLOOM_PRE);
    glUniform1i(glGetUniformLocation(p, "uTex"), 0);
    glUniform2f(glGetUniformLocation(p, "uTexel"), 1.f / w, 1.f / h);
    glUniform1f(glGetUniformLocation(p, "uThreshold"), threshold);
    glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[0]);
    fresh();
    glViewport(0, 0, bloomLW_[0], bloomLH_[0]);
    glBindTexture(GL_TEXTURE_2D, src);
    glBindSampler(0, linear_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindSampler(0, 0);
    p = postProgram(PP_BLOOM_DOWN);
    glUniform1i(glGetUniformLocation(p, "uTex"), 0);
    GLint u = glGetUniformLocation(p, "uTexel");
    for (int i = 1; i < kBloomLevels; ++i) {
        glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[i]);
        fresh();
        glViewport(0, 0, bloomLW_[i], bloomLH_[i]);
        glUniform2f(u, 1.f / bloomLW_[i - 1], 1.f / bloomLH_[i - 1]);
        glBindTexture(GL_TEXTURE_2D, bloomTex_[i - 1]);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    p = postProgram(PP_BLOOM_UP);
    glUniform1i(glGetUniformLocation(p, "uTex"), 0);
    glUniform1f(glGetUniformLocation(p, "uWeight"), kScatter);
    u = glGetUniformLocation(p, "uHalf");
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    for (int i = kBloomLevels - 2; i >= 0; --i) {
        glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[i]);
        glViewport(0, 0, bloomLW_[i], bloomLH_[i]);
        glUniform2f(u, 0.5f / bloomLW_[i], 0.5f / bloomLH_[i]);
        glBindTexture(GL_TEXTURE_2D, bloomTex_[i + 1]);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    float norm = 0, wk = 1;
    for (int i = 0; i < kBloomLevels; ++i) { norm += wk; wk *= kScatter; }
    p = postProgram(PP_BLOOM_OUT);
    glUniform1i(glGetUniformLocation(p, "uTex"), 0);
    glUniform1f(glGetUniformLocation(p, "uStrength"), strength / norm);
    glBindFramebuffer(GL_FRAMEBUFFER, dst);
    glViewport(0, 0, w, h);
    // (light added, the coverage kept: over passthrough's room or a keyed background only over what is drawn)
    glBlendFuncSeparate(overAlpha ? GL_DST_ALPHA : GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
    glBindTexture(GL_TEXTURE_2D, bloomTex_[0]);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(prog_);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

void Renderer::darken(GLuint col, GLuint depth, int w, int h, GLuint dst, float px, float py, float nearZ, float farZ, float ao,
                      float vignette) {
    const bool useAo = ao > 0 && depth && col && w >= 64 && h >= 64;
    if (!useAo && vignette <= 0) return;
    samplers();
    postState();
    glBindVertexArray(quad.vao);
    if (useAo) {
        const int hw = std::max(1, w / 2), hh = std::max(1, h / 2);
        if (hw != aoW_ || hh != aoH_) {
            makeTarget(aoTex_[0], aoFbo_[0], GL_R8, hw, hh);
            makeTarget(aoTex_[1], aoFbo_[1], GL_R8, hw, hh);
            aoW_ = hw; aoH_ = hh;
        }
        GLuint p = postProgram(PP_AO);
        glUniform1i(glGetUniformLocation(p, "uDepth"), 1);
        glUniform1i(glGetUniformLocation(p, "uCol"), 2);
        glUniform4f(glGetUniformLocation(p, "uProj"), px, py, nearZ, farZ);
        glUniform1f(glGetUniformLocation(p, "uStrength"), ao);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, depth); glBindSampler(1, nearest_);
        glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, col); glBindSampler(2, linear_);
        glBindFramebuffer(GL_FRAMEBUFFER, aoFbo_[0]);
        glViewport(0, 0, hw, hh);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindTexture(GL_TEXTURE_2D, 0); glBindSampler(2, 0);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, 0); glBindSampler(1, 0);
        glActiveTexture(GL_TEXTURE0);
        p = postProgram(PP_AO_BLUR);
        glUniform1i(glGetUniformLocation(p, "uTex"), 0);
        glUniform2f(glGetUniformLocation(p, "uTexel"), 1.f / hw, 1.f / hh);
        glBindFramebuffer(GL_FRAMEBUFFER, aoFbo_[1]);
        glBindTexture(GL_TEXTURE_2D, aoTex_[0]);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    GLuint p = postProgram(PP_DARKEN);
    glUniform1i(glGetUniformLocation(p, "uTex"), 0);
    glUniform1f(glGetUniformLocation(p, "uUseAo"), useAo ? 1.f : 0.f);
    glUniform1f(glGetUniformLocation(p, "uVignette"), vignette);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, useAo ? aoTex_[1] : 0);
    glBindFramebuffer(GL_FRAMEBUFFER, dst);
    glViewport(0, 0, w, h);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_ZERO, GL_SRC_COLOR, GL_ZERO, GL_ONE);   // (the colour times it; the coverage kept)
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(prog_);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

// CODE RAIN (code_rain.h): the owner, 2026-12-15 ("rebuild it as real particles"): where an avatar's legs end, small
// glowing cubes come off them: each leg (or a skirt's hem) its own ring (Model::rainRing: its cut's outline, measured when
// the part is loaded), kRainPer cubes round it, each born on the surface just above the end (only where the outline has
// surface: between pteruges none), drifting out and falling, turning, shrinking and fading, then born again somewhere
// else on the ring. Real geometry (36 vertices a cube, made from their number: no buffers), depth tested, added light, no
// depth written, no discard; the leg's own soft fade under them as ever
static const int kRainPer = 45;   // (the owner, 2026-12-15: fewer, with the dissolve)
static const char* kRainVS = R"(#version 300 es
uniform highp mat4 uVP;
uniform highp vec3 uEye;
uniform highp vec3 uC[4];     // each ring's top middle
uniform highp vec3 uAx[4];    // ... its horizontal axes (unit)
uniform highp vec3 uAz[4];
uniform highp vec4 uRing[4];  // ... its radii, -, the sectors (16) its outline covers
uniform highp vec4 uP;        // the cubes a ring, -, fall, time
uniform float uSeed;
flat out vec3 vLight;         // (the glow's share this face sends to the eye)
)" PA_CODE_GLSL R"(
const int kCube[36] = int[36](0,1,3, 0,3,2,  4,6,7, 4,7,5,  0,4,5, 0,5,1,  2,3,7, 2,7,6,  0,2,6, 0,6,4,  1,5,7, 1,7,3);
vec3 rot(vec3 v, vec3 ax, float an) {   // (v turned an about the unit axis ax)
    float c = cos(an), s = sin(an);
    return v * c + cross(ax, v) * s + ax * dot(ax, v) * (1.0 - c);
}
void main() {
    int per = int(uP.x);
    int id = gl_VertexID / 36, vi = gl_VertexID - id * 36;
    int i = id / per, j = id - i * per;
    float sd = uSeed + float(i) * 37.0;
    // (codeHash floors what it is given: each number from whole steps apart)
    float fj = float(j);
    float h1 = codeHash(vec2(fj, sd)), h2 = codeHash(vec2(fj + 1000.0, sd)),
          h3 = codeHash(vec2(fj + 2000.0, sd)), h4 = codeHash(vec2(fj + 3000.0, sd));
    highp float time = uP.w;
    float life = 1.5 + 1.3 * h2;
    highp float cyc = time / life + h3;
    float u = fract(cyc);                       // (its age, 0 born to 1 gone)
    float gen = floor(cyc);                     // (each life its own place round the ring)
    float g1 = codeHash(vec2(fj + 4000.0 + gen * 131.0, sd)), g2 = codeHash(vec2(fj + 5000.0 + gen * 131.0, sd));
    highp float ang = g1 * 6.2831853;
    int sector = int(floor(ang * 16.0 / 6.2831853)) & 15;
    vec4 R = uRing[i];
    if (((int(R.w) >> sector) & 1) == 0) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); vLight = vec3(0.0); return; }
    vec2 e = vec2(-cos(ang), -sin(ang));        // (the ring's own angle: atan(z, x) + pi)
    vec3 out1 = normalize(uAx[i] * e.x * R.y + uAz[i] * e.y * R.x);   // (out of the ellipse there, roughly)
    vec3 tang = cross(vec3(0.0, 1.0, 0.0), out1);
    // born on the leg's surface (the ring sits just inside it), up to 3.5 cm above where it ends, most near the end
    highp vec3 p0 = uC[i] + (uAx[i] * e.x * R.x + uAz[i] * e.y * R.y) * 1.09 + vec3(0.0, 0.008 + 0.045 * g2 * g2, 0.0);   // (in the dissolve)
    float fall = uP.z * (0.55 + 0.45 * h4);
    highp vec3 c = p0 + out1 * (0.035 * u + 0.015 * h1 * u) + tang * (0.012 * (h4 - 0.5) * u)
                   - vec3(0.0, fall * (0.15 * u + 0.85 * u * u), 0.0);
    // three sizes (about 1 cm, the owner's "larger chunks"), shrinking as it goes
    float size = (h1 < 0.5 ? 0.0075 : h1 < 0.85 ? 0.0105 : 0.014) * (1.0 - 0.55 * u);
    vec3 ax = normalize(vec3(h2 - 0.5, h3 - 0.5, h4 - 0.5) + vec3(0.0, 0.0, 1e-3));
    float an = h1 * 6.28 + u * (2.0 + 4.0 * h3);
    int k = kCube[vi];
    vec3 corner = vec3(float(k & 1), float((k >> 1) & 1), float((k >> 2) & 1)) - 0.5;
    int f = vi / 6;
    vec3 n = vec3(0.0);
    n[f >> 1] = (f & 1) == 0 ? -1.0 : 1.0;
    highp vec3 w = c + rot(corner, ax, an) * size;
    vec3 nw = rot(n, ax, an);
    vec3 toEye = normalize(uEye - c);
    float face = 0.45 + 0.55 * max(dot(nw, toEye), 0.0);   // (its faces lit unevenly: a cube, not a square)
    float bright = smoothstep(0.0, 0.06, u) * pow(1.0 - u, 1.3) * (0.65 + 0.35 * h4)
                   * (0.8 + 0.2 * sin(time * (3.0 + 4.0 * h2) + h3 * 6.28));
    vLight = vec3(face * bright);
    gl_Position = uVP * vec4(w, 1.0);
}
)";
static const char* kRainFS = R"(#version 300 es
precision mediump float;
uniform vec4 uCol;         // the glow, the strength
uniform float uSolid;      // (PASSTHROUGH: the players kept solid: the glow covers the room as bright as it is)
flat in vec3 vLight;
out vec4 oColor;
void main() {
    vec3 c = uCol.rgb * vLight * (1.3 * uCol.a);   // (fainter, beside the dissolve)
    oColor = vec4(c, uSolid > 0.5 ? clamp(2.0 * max(c.r, max(c.g, c.b)), 0.0, 1.0) : 0.0);
}
)";

void Renderer::drawCodeRain(int n, const RainRing* rings, float fall, const float rgb[3], float strength, float t, float seed) {
    n = std::min(n, 4);
    if (gated() || strength <= 0.f || n <= 0 || fall <= 0.f) return;
    if (!rainProg_ && !rainTried_) {
        rainTried_ = true;
        GLuint vs = compile(GL_VERTEX_SHADER, kRainVS), f = compile(GL_FRAGMENT_SHADER, kRainFS);
        GLuint p = glCreateProgram();
        glAttachShader(p, vs);
        glAttachShader(p, f);
        glLinkProgram(p);
        if (vs) glDeleteShader(vs);   // (the program keeps them; the review's leak, 0.3.32)
        if (f) glDeleteShader(f);
        GLint ok = 0;
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) {
            char buf[2048];
            glGetProgramInfoLog(p, sizeof buf, nullptr, buf);
            LOGE("code rain: program link failed: %s", buf);
            glDeleteProgram(p);
            return;
        }
        rainProg_ = p;
        rVP_ = glGetUniformLocation(p, "uVP"); rEye_ = glGetUniformLocation(p, "uEye"); rC_ = glGetUniformLocation(p, "uC");
        rAx_ = glGetUniformLocation(p, "uAx"); rAz_ = glGetUniformLocation(p, "uAz"); rP_ = glGetUniformLocation(p, "uP");
        rCol_ = glGetUniformLocation(p, "uCol"); rSolid_ = glGetUniformLocation(p, "uSolid");
        rSeed_ = glGetUniformLocation(p, "uSeed"); rRing_ = glGetUniformLocation(p, "uRing");
        glGenVertexArrays(1, &rainVao_);   // (no attributes: the vertices are made from their number)
        LOGI("code rain: ready");
    }
    if (!rainProg_) return;
    float c[12], x[12], z[12], r[16];
    int k = 0;
    for (int i = 0; i < n; ++i) {
        const RainRing& g = rings[i];
        if (g.rx <= 0.f || g.rz <= 0.f || !g.mask) continue;
        c[k * 3] = g.top.x; c[k * 3 + 1] = g.top.y; c[k * 3 + 2] = g.top.z;
        x[k * 3] = g.ax.x; x[k * 3 + 1] = g.ax.y; x[k * 3 + 2] = g.ax.z;
        z[k * 3] = g.az.x; z[k * 3 + 1] = g.az.y; z[k * 3 + 2] = g.az.z;
        r[k * 4] = g.rx; r[k * 4 + 1] = g.rz; r[k * 4 + 2] = 0.f; r[k * 4 + 3] = float(g.mask & 0xFFFFu);
        ++k;
    }
    if (!k) return;
    const bool solid = keeper_ && solidKeepers_;
    glUseProgram(rainProg_);
    glUniformMatrix4fv(rVP_, 1, GL_FALSE, viewProj_.m);
    glUniform3f(rEye_, eye_.x, eye_.y, eye_.z);
    glUniform3fv(rC_, k, c);
    glUniform3fv(rAx_, k, x);
    glUniform3fv(rAz_, k, z);
    glUniform4fv(rRing_, k, r);
    glUniform4f(rP_, float(kRainPer), 0.f, fall, t);
    glUniform4f(rCol_, rgb[0], rgb[1], rgb[2], strength);
    glUniform1f(rSolid_, solid ? 1.f : 0.f);
    glUniform1f(rSeed_, seed);
    glEnable(GL_BLEND);
    if (solid) glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ONE); else blendAdditive();
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(rainVao_);
    glEnable(GL_DEPTH_TEST);
    glDrawArrays(GL_TRIANGLES, 0, 36 * kRainPer * k);
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glUseProgram(prog_);
    if (mainCur_ != 0) useMain(0);
}
