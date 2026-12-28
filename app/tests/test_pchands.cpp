// BARE HANDS ON A PC (pc/pc_hands.h): bare or on a controller, the pinch, the menu's gesture, the pointing ray
#include <cmath>
#include <cstdio>
#include <cstring>
#include "../src/controls.h"
#include "../src/pc/pc_hands.h"
#include "../src/pc/steamvr_info.h"
static int g_ok = 0, g_bad = 0;
static void check(bool b, const char* what) { b ? ++g_ok : ++g_bad; if (!b) printf("  FAILED: %s\n", what); }

// a right hand held up, its palm toward +Z (the face), fingers up, open
static void openHand(Pose J[26]) {
    const Quat q = Quat::axisAngle({1, 0, 0}, 3.14159265f * 0.5f);   // (-Y to -Z; turned below)
    const Quat face = Quat::axisAngle({0, 1, 0}, 3.14159265f) * q;
    for (int j = 0; j < 26; ++j) J[j] = {face, {0, 0, 0}};
    J[0].p = {0, 1.3f, -0.4f}; J[1].p = {0, 1.24f, -0.4f};
    for (int k = 0; k < 4; ++k) J[2 + k].p = {0.03f + 0.015f * k, 1.27f + 0.02f * k, -0.39f};
    for (int f = 0; f < 4; ++f)
        for (int k = 0; k < 5; ++k) J[6 + 5 * f + k].p = {0.03f - 0.02f * f, 1.28f + 0.03f * k + (k ? 0.02f : 0.f), -0.4f};
}

int main() {
    using namespace pchands;
    {
        Which w;
        check(!w.step(true, false, 0) && !w.bare, "a controller at the start: not bare");
        check(!w.step(false, true, 1.0) && !w.bare, "the cameras' joints for one frame: not yet");
        check(!w.step(false, true, 1.2), "... nor before a quarter second");
        check(w.step(false, true, 1.26) && w.bare, "... then bare");
        check(!w.step(false, false, 1.3) && !w.step(false, false, 20) && w.bare, "out of view: still bare");
        check(!w.step(true, false, 21) && w.bare, "a controller for one frame: not yet");
        check(w.step(true, false, 21.11) && !w.bare, "... then on it");
        check(!w.step(false, false, 30) && !w.bare, "a controller asleep: not a bare hand");
        for (int k = 0; k < 100; ++k) w.step(true, true, 31 + 0.011 * k);
        check(!w.bare, "both given: the controller");
        for (int k = 0; k < 100; ++k) w.step(k % 4 == 0, k % 4 != 0, 40 + 0.011 * k);
        check(!w.bare, "flickering between them: never bare");
    }
    Pose J[26];
    openHand(J);
    const Vec3 head{0, 1.65f, 0};
    check(dot(J[0].q.rotate({0, -1, 0}), Vec3{0, 0, 1}) > 0.9f, "the test's palm faces you");
    check(pinch(J) == 0.f, "an open hand: no pinch");
    check(!menuPose(J, head), "an open hand: no menu");
    Pose P[26];
    std::copy(J, J + 26, P);
    P[5].p = P[10].p + Vec3{0.010f, 0, 0};
    check(pinch(P) == 1.f, "thumb on the index: pinched");
    check(!menuPose(P, head), "the index's pinch: no menu (SteamVR's own)");
    P[5].p = P[10].p + Vec3{0.030f, 0, 0};
    check(pinch(P) > 0.4f && pinch(P) < 0.6f, "3 cm apart: half");
    std::copy(J, J + 26, P);
    P[15].p = {0.02f, 1.34f, -0.33f}; P[5].p = P[15].p + Vec3{0.012f, 0, 0};
    check(menuPose(P, head), "palm to you, thumb on the middle finger: the menu");
    check(!menuPose(P, {0, 1.65f, -3.f}), "... its back to you: no menu");
    Pose F[26];
    std::copy(P, P + 26, F);
    for (int f = 0; f < 4; ++f) F[10 + 5 * f].p = F[0].p + Vec3{0.02f - 0.012f * f, 0.02f, 0.03f};
    F[5].p = F[15].p + Vec3{0.0f, 0, 0.02f};
    check(!menuPose(F, head), "a fist, palm to you: no menu");
    MenuHold m;
    check(!m.step(true, 0) && !m.step(true, 0.3) && m.step(true, 0.41), "held 0.4 s");
    check(!m.step(false, 0.5) && !m.step(true, 0.6), "let go: again from the start");
    for (int h = 0; h < 2; ++h) {
        Pose A[26];
        for (int j = 0; j < 26; ++j) A[j] = {Quat{}, {h ? 0.17f : -0.17f, 1.45f, -0.5f}};
        const Vec3 d = aimRay(A, {Quat{}, {0, 1.65f, 0}}, h).q.rotate({0, 0, -1});
        check(length(d - Vec3{0, 0, -1}) < 1e-3f, h ? "the right hand straight ahead points ahead" : "the left hand straight ahead points ahead");
        for (int j = 0; j < 26; ++j) A[j].p = Vec3{h ? 0.17f : -0.17f, 1.45f, 0} + Vec3{0.3f, 0.3f, -0.3f};
        const Vec3 e = aimRay(A, {Quat{}, {0, 1.65f, 0}}, h).q.rotate({0, 0, -1});
        check(length(e - normalize(Vec3{1, 1, -1})) < 1e-3f, "up and right points up and right");
    }
    {   // SteamVR's settings file
        using namespace steaminfo;
        const char* app = "steam.app.5980790";
        const std::string quest = "{ \"DesktopUI\" : { \"x\" : \"{ \\\"LastKnown\\\"\", \"a\":[1,{\"HMDModel\":\"no\"}] },\n \"LastKnown\" : {\n \"ActualHMDDriver\" : \"vrlink\",\n"
                                  " \"HMDManufacturer\" : \"Oculus\", \"HMDModel\" : \"Oculus Quest3\" }, \"steamvr\": {\"chromaKeyMode\": 2, \"chromaKeyColor\": 1}";
        Info r = read(quest + "}", app);
        check(r.model == "Oculus Quest3" && r.link && r.pad == PAD_TOUCH && r.key == 0, "a Quest over Steam Link, no key for this game (the general one isn't its)");
        check(read(quest + ", \"steam.app.5980790\": { \"chromaKeyMode\": 2, \"chromaKeyColor\" : 5 } }", app).key == 5, "KEY CONTENT in pink");
        check(read(quest + ", \"steam.app.5980790\": {\"chromaKeyMode\":2}}", app).key == 2, "... its standard colour, green");
        check(read(quest + ", \"steam.app.5980790\": {\"chromaKeyMode\":1,\"chromaKeyColor\":5}}", app).key == 0, "PROTECT CONTENT isn't it");
        check(read(quest + ", \"steam.app.5980790\": {\"chroma_key_mode\":2,\"chroma_key_color\":6}}", app).key == 6, "its other names");
        check(read(quest + ", \"steam.app.59807901\": {\"chromaKeyMode\":2}}", app).key == 0, "nor another game's");
        check(read("{\"LastKnown\":{\"ActualHMDDriver\":\"playstation_vr2\",\"HMDModel\":\"PlayStation VR2\"},\"steam.app.5980790\":{\"chromaKeyMode\":2}}", app).key == 0, "a wired headset: no key");
        check(read("{\"LastKnown\":{\"HMDModel\":\"PlayStation VR2\"}}", app).pad == PAD_PSVR2 && read("{\"LastKnown\":{\"HMDModel\":\"Steam Frame\"}}", app).pad == PAD_FRAME, "PS VR2 and Steam Frame known");
        for (size_t n = 0; n < quest.size(); ++n) read(quest.substr(0, n), app);   // (cut off anywhere: no crash)
        check(read("", app).model.empty() && read("[[[\"", app).key == 0, "nothing, or garbage: nothing");
        check(configDir("{\"config\" : [ \"C:\\\\Program Files (x86)\\\\Steam\\\\config\" ], \"log\":[]}") == "C:\\Program Files (x86)\\Steam\\config", "its folder");
        unsigned char px[4];
        keyRgb(5, px);
        check(px[0] == 255 && px[1] == 0 && px[2] == 255 && px[3] == 255 && !std::strcmp(keyName(5), "PINK"), "5 is pink");
        using namespace controls;
        check(!std::strcmp(slotName(K_TOUCH, S_Y), "Y"), "a Touch's Y");
        g_touchNames = PAD_PSVR2;
        check(!std::strcmp(slotName(K_TOUCH, S_Y), "TRIANGLE") && !std::strcmp(slotName(K_INDEX, S_A), "RIGHT A"), "PS VR2's triangle; an Index as it was");
        g_touchNames = PAD_FRAME;
        check(!std::strcmp(slotName(K_TOUCH, S_Y), "D-PAD UP"), "Steam Frame's D-pad");
    }
    printf("test_pchands: %d passed, %d failed\n", g_ok, g_bad);
    return g_bad != 0;
}
