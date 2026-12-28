#pragma once
#include <algorithm>
#include <cmath>
namespace aster_mirror_phase {
inline constexpr float deg(float degrees) { return degrees * 0.01745329251994329577f; }
inline float principal(float a) { return std::atan2(std::sin(a),std::cos(a)); }
struct Roll {
    double frame=-1.0;
    float phase[2]={};
    bool known[2]={};
    struct Sample { bool advance; float step; };
    Sample begin(double now) {
        const bool advance=frame!=now;
        const float dt=frame>=0.0 ? std::clamp(float(now-frame),0.f,.05f) : 0.f;
        frame=now;
        return {advance,std::min(deg(10.5f),deg(945.f)*dt)};
    }
    float update(int h, Sample time, float raw, float reference, float pivot) {
        const float neutral=deg(h ? 60.f : -60.f);
        const float anchor=reference+principal(raw-reference);
        if (!known[h]) {
            phase[h]=anchor;
            known[h]=true;
        } else if (time.advance) {
            const float delta=principal(raw-phase[h]);
            phase[h]+=std::clamp(delta,-time.step,time.step);
        }
        constexpr float kStart=4.188790204786391f, kTail=1.047197551196598f;
        const float rel=phase[h]-neutral, mag=std::fabs(rel);
        const float bounded=mag<=kStart ? rel : std::copysign(kStart-kTail*std::expm1(-(mag-kStart)/kTail),rel);
        return (neutral+bounded)*(1.f-std::clamp(pivot,0.f,1.f));
    }
};
}
