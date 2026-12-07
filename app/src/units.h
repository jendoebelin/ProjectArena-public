// UNITS (0.3.29): every speed, distance and height the game shows, in metric or in US standard units (the owner,
// 2026-12-05: "there needs to be a toggle for standard units throughout the game"; MENU > MY STATS > UNITS, on both
// tabs). The game itself works in metres and seconds; only what it shows changes. The developer's TUNING page, the
// logs and the files stay metric.
#pragma once

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace units {

constexpr double kFeetPerMetre = 3.280839895;
constexpr double kMetresPerInch = 0.0254;
constexpr double kMetresPerMile = 1609.344;
constexpr double kMphPerMps = 2.236936292;

// a number as the menus show one: under 10 with a decimal ("2.5"), else whole ("64")
inline std::string number(double x) {
    char b[32];
    std::snprintf(b, sizeof b, std::fabs(x) < 9.95 ? "%.1f" : "%.0f", x);
    return b;
}

// a speed: "89 KM/H" or "55 MPH"
inline int speedValue(double mps, bool us) { return (int)std::lround(mps * (us ? kMphPerMps : 3.6)); }
inline const char* speedUnit(bool us) { return us ? "MPH" : "KM/H"; }
inline std::string speed(double mps, bool us) { return std::to_string(speedValue(mps, us)) + " " + speedUnit(us); }

// a distance gone (an arm's swing, steps): metres, then kilometres from 1000 m; feet, then miles from a mile. Scale
// picks the unit for a total, so its parts can be shown in the same one
struct Scale { double perMetre; const char* name; };
inline Scale distanceScale(double m, bool us) {
    // (feet up to a mile: from 1000 FT it read 0.2 MI to 1.0 MI in tenths, the arm swing's sides "0.1"; the code
    // review, 2026-12-06)
    if (us) return m * kFeetPerMetre < 5279.5 ? Scale{kFeetPerMetre, "FT"} : Scale{1.0 / kMetresPerMile, "MI"};
    return m < 999.5 ? Scale{1.0, "M"} : Scale{0.001, "KM"};
}
inline std::string distance(double m, bool us) {
    const Scale s = distanceScale(m, us);
    return number(m * s.perMetre) + " " + s.name;
}

// a person's height: "1.73 M" or "5 FT 8 IN" (whole inches; "6 FT" on the foot)
inline std::string height(double m, bool us) {
    char b[32];
    if (!us) {
        std::snprintf(b, sizeof b, "%.2f M", m);
        return b;
    }
    const long in = std::lround(m / kMetresPerInch);
    if (in % 12) std::snprintf(b, sizeof b, "%ld FT %ld IN", in / 12, in % 12);
    else std::snprintf(b, sizeof b, "%ld FT", in / 12);
    return b;
}

// a short length, whole: "46 CM" or "18 IN"
inline std::string shortLength(double m, bool us) {
    char b[32];
    std::snprintf(b, sizeof b, us ? "%.0f IN" : "%.0f CM", us ? m / kMetresPerInch : m * 100.0);
    return b;
}

// a small change set in whole centimetres (HAND POSITION): "+2 CM", or in inches to a tenth, "+0.8 IN"
inline std::string signedCm(int cm, bool us) {
    char b[32];
    if (cm == 0) return us ? "0 IN" : "0 CM";
    if (us) std::snprintf(b, sizeof b, "%+.1f IN", cm / 2.54);
    else std::snprintf(b, sizeof b, "%+d CM", cm);
    return b;
}

// a line of text written in metres a second ("... 11 METRES A SECOND."): as it is, or in miles an hour
inline std::string text(const std::string& s, bool us) {
    static const char kMps[] = " METRES A SECOND";
    const size_t at = s.find(kMps);
    if (!us || at == std::string::npos) return s;
    size_t from = at;
    while (from > 0 && ((s[from - 1] >= '0' && s[from - 1] <= '9') || s[from - 1] == '.')) --from;
    if (from == at) return s;
    const double mps = std::atof(s.substr(from, at - from).c_str());
    return s.substr(0, from) + std::to_string(speedValue(mps, true)) + " MILES AN HOUR" + s.substr(at + sizeof kMps - 1);
}

}   // namespace units
