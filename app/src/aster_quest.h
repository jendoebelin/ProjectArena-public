#pragma once
#include "math3d.h"
#include "render.h"
#include "avatar.h"
#include "aster_quest_clearance.h"
#include <array>
#include <cstddef>
#include <cstdint>

namespace asterQuest {
inline constexpr int kStyle=4;
// THE SHIELDCASTER ON EVERY GAUNTLET (the owner, 2026-12-24: "I love the shield raising mechanism and feel like it should
// be on all the gloves because they feel empty without the shield aster"): each with a plate on the back of the hand. The
// CONTROLLER look is your own bare hand, no glove: none. GRAPPLER's own besides: its fitted cuff, the controller giving
// way to the held ball, its guard fading
inline bool wears(int style) { return avatar::plateGauntlet(style); }
// (REGALIA's: its jewel and frame, which stood where the foot goes, are off the plate in the caster's asset set:
// tools/seat_regalia_aster.py)
// (m: off GRAPPLER's plate, up from the back of the hand: how high each one's plate lies under it)
inline constexpr float kSeat[avatar::kGauntletStyles]={-.0012f,0.f,-.0022f,0.f,0.f,-.0022f,-.0012f,0.f};

struct Motion {
    float phase=0.f, sampled=-1.f;
    float update(float now,bool powered) {
        if (sampled<0.f || now<sampled || now-sampled>.25f) phase=0.f;
        else {
            const float step=(now-sampled)/(powered?.22f:.16f);
            phase=clampf(phase+(powered?step:-step),0.f,1.f);
        }
        sampled=now;
        return phase;
    }
};

inline bool wingPowered(bool tracked, bool raised, bool held, int heldHand, int hand, bool charged) {
    return tracked && raised && held && heldHand==hand && charged;
}

inline Mat4 guardAt(const Mat4& stock) {
    return stock*Mat4::fromPose({Quat{},Vec3{.001f*-15,.001f*-30,.001f*-15}});
}

inline Vec3 angleRadial(float);
inline float easing(float);
inline Mat4 coverAt(float);
inline constexpr float kShieldCasterDiameter=.043f;
inline constexpr float kShieldCasterRise=.00420f;
inline constexpr float kShieldCasterClock=-47.547993f;
inline constexpr float kShieldCasterHingeBias=-19.722888f;
inline constexpr float kShieldCasterHingeOffset=-.018948531f;
inline constexpr float kShieldCasterHingeLimit=20.314565f;
inline constexpr float kShieldCasterScale=kShieldCasterDiameter/.0312f;

inline Mat4 shieldCasterFootFrame(const Mat4& plate, bool left) {
    Mat4 m=Mat4::identity();
    if (left) { m.m[0]=-1.f; m.m[12]=.0022f; }
    const Vec3 n=normalize(Vec3{1.f,-.261f,-.147f});
    const Vec3 u=normalize(Vec3{0,1,0}-n*n.y);
    return (plate*m)*Mat4::fromBasis(n,u,cross(n,u),Vec3{.0673f,.018f,.010f}+n*.0060f+u*.0050f);
}

// the back of the hand's plate (the middle metacarpal's frame) as the caster sits on this gauntlet's
inline Mat4 seated(const Mat4& plate,bool left,int style) {
    if (style==kStyle || !wears(style)) return plate;
    Vec3 d=normalize(Vec3{1.f,-.261f,-.147f})*kSeat[style];
    if (left) d.x=-d.x;
    return plate*Mat4::fromPose({Quat{},d});
}

inline Vec3 point(const Mat4& m,Vec3 p) {
    return {m.m[0]*p.x+m.m[4]*p.y+m.m[8]*p.z+m.m[12],
            m.m[1]*p.x+m.m[5]*p.y+m.m[9]*p.z+m.m[13],
            m.m[2]*p.x+m.m[6]*p.y+m.m[10]*p.z+m.m[14]};
}
inline Mat4 mirrored(const Mat4& plate,bool left) {
    Mat4 m=Mat4::identity();
    if(left){m.m[0]=-1.f;m.m[12]=.0022f;}
    return plate*m;
}

inline Vec3 applyDirection(const Mat4& m,Vec3 a) {
    return {m.m[0]*a.x+m.m[4]*a.y+m.m[8]*a.z,
            m.m[1]*a.x+m.m[5]*a.y+m.m[9]*a.z,
            m.m[2]*a.x+m.m[6]*a.y+m.m[10]*a.z};
}
inline float shieldCasterWristBend(const Mat4& plate,bool left,const Mat4* cuffWorld) {
    if(!cuffWorld)return 0.f;
    const Mat4 anchor=shieldCasterFootFrame(plate,left);
    const Vec3 n=normalize(applyDirection(anchor,{1,0,0}));
    const Vec3 u=normalize(applyDirection(anchor,{0,1,0}));
    const Vec3 folded=normalize(applyDirection(*cuffWorld,n));
    // Only a bend toward the dorsal shell presses the hinge. Roll,
    // extension in the other direction, and ordinary flex leave it flat.
    return std::atan2(-dot(folded,u),dot(folded,n))*180.f/kPi;
}
inline float shieldCasterHingeAngle(const Mat4& plate,bool left,const Mat4* cuffWorld) {
    const float bend=shieldCasterWristBend(plate,left,cuffWorld);
    return kShieldCasterHingeLimit*easing((bend-25.f)/57.f);
}
inline Vec3 shieldCasterHingeAxis() {
    return cross(angleRadial(kShieldCasterHingeBias),Vec3{1,0,0});
}
inline Vec3 shieldCasterHingePivot() {
    return Vec3{kShieldCasterRise,0,0}+angleRadial(kShieldCasterHingeBias)*kShieldCasterHingeOffset;
}
inline Mat4 shieldCasterHinge(float bend) {
    if(bend==0.f)return Mat4::identity();
    const Vec3 axis=shieldCasterHingeAxis(),p=shieldCasterHingePivot();
    const float t=deg2rad(bend),c=std::cos(t),s=std::sin(t);
    auto turn=[&](Vec3 v){return v*c+cross(axis,v)*s+axis*(dot(axis,v)*(1.f-c));};
    return Mat4::fromBasis(turn({1,0,0}),turn({0,1,0}),turn({0,0,1}),p-turn(p));
}
inline Mat4 shieldCasterFrame(const Mat4& plate,bool left,const Mat4* cuffWorld=nullptr) {
    const float a=deg2rad(kShieldCasterClock),s=kShieldCasterScale;
    const Mat4 rig=Mat4::fromBasis({s,0,0},{0,s*std::cos(a),s*std::sin(a)},
                  {0,-s*std::sin(a),s*std::cos(a)},{kShieldCasterRise,0,0});
    return shieldCasterFootFrame(plate,left)*shieldCasterHinge(shieldCasterHingeAngle(plate,left,cuffWorld))*rig;
}
inline Vec3 shieldCasterAperture(const Mat4& seat,float trigger) {
    return point(seat*coverAt(trigger),{.00678f,0,0});
}

inline Vec3 angleRadial(float a) {
    return {0,std::cos(deg2rad(a)),std::sin(deg2rad(a))};
}

inline float easing(float t) {
    t=clampf(t,0.f,1.f);
    return t*t*(3.f-2.f*t);
}
inline constexpr float kCoverR=.01560f;
inline constexpr float kCoverTravel=.00525f;

struct Track {float angle,start,finish,tilt,height,stroke,roll,run,stop;};
inline constexpr Track track[3]{
    // Same circular case and original long pointed leaves. Three
    // radial slots, roots and tips at exact 120-degree centers.
    {216.f,-.0050408743f,.0137177407f,29.5100177f,.0054095659f,.0149428224f,0.f,.14f,.48f},
    {336.f,-.0092961507f,.015f,27.8979702f,.007f,.0133602146f,0.f,.307f,.52f},
    {96.f,-.00390361913f,.0123348041f,25.2905022f,.0037834498f,.01399385645f,0.f,.19033f,.36419f}
};
inline constexpr float parkedX[3]={.00556f,.00238f,.00397f};
inline float travelAt(float trigger){return kCoverTravel*easing(trigger/.14f);}
inline Vec3 carriage(int i,float trigger) {
    const Track& k=track[i];
    const float a=easing((trigger-k.run)/(k.stop-k.run));
    // Third carriage follows a shallow axial cam only while passing
    // the open palm crease; full reach and the approved case don't move.
    const float cam=i==2?.00235f*easing((trigger-.319f)/.113f)
                              *(1.f-easing((trigger-.464f)/.121f)):0.f;
    return angleRadial(k.angle)*(k.start+(k.finish-k.start)*a)
              +Vec3{parkedX[i]+(k.height-parkedX[i])*a+cam,0,0};
}
inline Mat4 wingAt(int i,float trigger,bool bare=true) {
    (void)bare;
    const Track& k=track[i];
    constexpr float L[3]={1.11f,.78f,.95f}, W[3]={.94f,.74f,.88f};
    const float pitch=easing((trigger-.43f)/.43f);
    const Vec3 X{1,0,0};
    const Vec3 dir=angleRadial(k.angle+k.roll*pitch), span=cross(X,dir);
    const float bend=deg2rad(k.tilt*pitch);
    const Vec3 u=dir*std::cos(bend)+X*std::sin(bend);
    return Mat4::fromBasis(cross(u,span)*.84f,u*L[i],span*W[i],carriage(i,trigger));
}
inline Mat4 coverAt(float trigger) {
    Mat4 t=Mat4::identity(); t.m[12]=travelAt(trigger);return t;
}
inline Mat4 sliderAt(float trigger) {
    return coverAt(trigger);
}
inline Mat4 drawbarAt(float trigger) {
    (void)trigger;return Mat4::identity();
}
inline Mat4 runnerAt(int i,float trigger) {
    const Vec3 p=carriage(i,trigger);
    Mat4 m=Mat4::identity();m.m[12]=p.x;m.m[13]=p.y;m.m[14]=p.z;return m;
}
// A fixed tongue translates down a physically open channel only after
// the casing has cleared the curled fingers. Both solids are always drawn.
inline Mat4 insertAt(int i,float trigger,bool bare=true) {
    constexpr float L[3]={.64f,.57f,.57f};
    constexpr float S[3]={.0024f,.0014f,.0024f};
    (void)bare;
    const float open=easing((trigger-.58f)/.42f);
    return Mat4::fromBasis({.36f,0,0},{0,L[i],0},{0,0,.22641509f},
                           {-.00012f,S[i]+track[i].stroke*open,0});
}
inline constexpr Vec3 kTongueApex{.00065f,.0199f,0};
inline bool electrodeOnInsert(int i,float trigger,bool bare=true) {
    return point(insertAt(i,trigger,bare),kTongueApex).y>.01710f;
}
inline Vec3 electrode(const Mat4& seat,int i,float trigger,bool bare=true) {
    const Mat4 hinge=seat*wingAt(i,trigger,bare);
    const Mat4 in=insertAt(i,trigger,bare);
    const Vec3 tip=point(in,kTongueApex);
    // Until the tongue leaves the slot, the patterned sleeve lip is
    // the outer terminal; both points are real material surfaces.
    return point(hinge,electrodeOnInsert(i,trigger,bare)?tip:Vec3{.00059f,.0169f,0});
}


enum Part : size_t { Foot, Rocker, Housing, Lid, Slider, Drawbar, Rail, Runner, Sleeve, Tongue, PartCount };
inline constexpr const char* kAssets[PartCount] = {
    "shieldcaster_mount_foot", "shieldcaster_hinge_rocker", "shieldcaster_housing", "shieldcaster_lid",
    "shieldcaster_piston_slider", "shieldcaster_fixed_drawbar", "shieldcaster_guide_rail",
    "shieldcaster_wing_runner", "shieldcaster_wing_sleeve", "shieldcaster_wing_tongue"
};

struct OpticalHand;

struct DrawState {
    bool show=false;
    float phase=0.f, power=0.f;
    bool shieldRaised=false;
    Mat4 pane;
    OpticalHand* optical=nullptr;
};

inline float terminalExposure(int w, float phase) {
    if (travelAt(phase)<kCoverTravel*.999f) return 0.f;
    const Vec3 q=electrode(Mat4::identity(),w,phase);
    return easing((std::sqrt(q.y*q.y+q.z*q.z)-kCoverR-.0012f)/.0045f);
}

inline float gain(bool tracked,bool shieldRaised,float exposed,float seconds) {
    if (!tracked || !shieldRaised || !(exposed>0.f)) return 0.f;
    const float pulse=0.74f+0.15f*std::sin(seconds*17.f)+0.09f*std::sin(seconds*28.f+0.4f);
    return clampf(exposed,0.f,1.f)*pulse;
}

template<class Submit>
inline void pieces(const Mat4& plate,bool left,const Mat4* wrist,float phase,Submit&& submit) {
    const Mat4 foot=shieldCasterFootFrame(plate,left);
    const float hinge=shieldCasterHingeAngle(plate,left,wrist);
    const Mat4 seat=shieldCasterFrame(plate,left,wrist);
    submit(Foot,foot,-1);
    submit(Rocker,foot*shieldCasterHinge(hinge),-1);
    submit(Housing,seat,-1);
    submit(Lid,seat*coverAt(phase),-1);
    submit(Slider,seat*sliderAt(phase),-1);
    submit(Drawbar,seat*drawbarAt(phase),-1);
    submit(Rail,seat,-1);
    for (int w=0;w<3;++w) {
        const Mat4 mount=seat*wingAt(w,phase);
        submit(Runner,seat*runnerAt(w,phase),w);
        submit(Sleeve,mount,w);
        submit(Tongue,mount*insertAt(w,phase),w);
    }
}

struct Models {
    std::array<Model,PartCount> models;
    std::array<std::array<clearance::Mesh,PartCount>,2> surfaces;
    clearance::Mesh pane;
    mutable std::vector<clearance::AsterPaneFacet> facets;

    bool ready=false;
    // THE CASTER CLOSED, IN ONE (0.3.33): everything on the seat (all but the foot and the rocker) never moves against the
    // rest while it is shut, which is nearly always; made into one mesh, a section for each material. Each near one was
    // some 40 draws an eye, your own two 160 a frame (2026-12-26). The same triangles, normals and materials
    Model closed;

    bool makeClosed(Renderer& gfx) {
        std::vector<uint8_t> verts;
        std::vector<Material> mats;
        std::vector<std::vector<uint32_t>> tris;
        bool ok=true;
        pieces(Mat4::identity(),false,nullptr,0.f,[&](Part part,const Mat4& world,int) {
            if (!ok || part==Foot || part==Rocker) return;
            const Mat4 x=avatar::affineInverse(shieldCasterFrame(Mat4::identity(),false,nullptr))*world;
            std::vector<uint8_t> b;
            uint32_t h[6];
            if (!assetRead(std::string(kAssets[part])+".mdl",b) || !unpackModel(b) || b.size()<24) { ok=false; return; }
            std::memcpy(h,b.data(),24);
            const size_t nv=h[2],ni=h[3];
            const Model& m=models[part];   // (loaded, so whole: assetMesh has checked its sizes and indices)
            if (h[1]!=2 || b.size()<24+nv*44+ni*4) { ok=false; return; }
            const uint32_t base=uint32_t(verts.size()/44);
            for (size_t i=0;i<nv;++i) {
                uint8_t v[44];
                std::memcpy(v,b.data()+24+i*44,44);
                float f[6]; std::memcpy(f,v,24);
                const Vec3 at=point(x,{f[0],f[1],f[2]}),n=applyDirection(x,{f[3],f[4],f[5]});
                const float out[6]={at.x,at.y,at.z,n.x,n.y,n.z};
                std::memcpy(v,out,24);
                verts.insert(verts.end(),v,v+44);
            }
            for (const Section& sec:m.sections) {
                const Material& mt=m.mats[sec.material];
                size_t k=0;
                while (k<mats.size() && !(mats[k].shader==mt.shader && mats[k].uv==mt.uv && mats[k].flags==mt.flags &&
                       mats[k].diffuse==mt.diffuse && mats[k].mask==mt.mask && !std::memcmp(mats[k].tint,mt.tint,16) &&
                       !std::memcmp(mats[k].emissive,mt.emissive,16))) ++k;
                if (k==mats.size()) { mats.push_back(mt); tris.emplace_back(); }
                for (uint32_t i=0;i<sec.count;++i) {
                    uint32_t v; std::memcpy(&v,b.data()+24+nv*44+size_t(sec.first+i)*4,4);
                    tris[k].push_back(base+v);
                }
            }
        });
        if (!ok || mats.empty()) return false;
        std::vector<uint32_t> idx;
        std::vector<Section> secs;
        for (size_t k=0;k<mats.size();++k) {
            Section sec{};
            sec.first=uint32_t(idx.size()); sec.count=uint32_t(tris[k].size()); sec.material=uint32_t(k);
            idx.insert(idx.end(),tris[k].begin(),tris[k].end());
            secs.push_back(sec);
        }
        return gfx.createModel(closed,verts.data(),uint32_t(verts.size()/44),false,idx.data(),uint32_t(idx.size()),secs,mats,
                               "Shieldcaster, closed");
    }

    bool load(Renderer& gfx) {
        for (size_t i=0;i<PartCount;++i) {
            auto& m=models[i];
            if (!clearance::assetMesh(kAssets[i],surfaces[0][i],&surfaces[1][i]) ||
                !gfx.loadModel(kAssets[i],m) || m.skinned || !m.vaoLod ||
                m.lodSections.size()!=m.sections.size() || m.sections.empty() || m.sections.size()>64) {
                for (auto& mesh:models) gfx.freeModel(mesh);
                ready=false;
                return false;
            }
        }
        if (!clearance::assetMesh("shield",pane)) {
            for (auto& mesh:models) gfx.freeModel(mesh);
            return ready=false;
        }
        facets.reserve(pane.triangles.size());
        if (!makeClosed(gfx)) gfx.freeModel(closed);   // (then drawn in its parts, as before)
        return ready=true;
    }

    // The pane does not move to make the caster appear clear. Use the actual
    // index stream picked for this distance. Rewind the coupled mechanism
    // when a pose approaches the stock pane, or do not draw an impossible fit.
    bool fit(const Mat4& plate,bool left,const Mat4* cuff,bool distant,const DrawState& state,float& phase) const {
        phase=state.phase;
        if (!state.shieldRaised) return true;
        const clearance::MeshRef stock{&pane,avatar::affineInverse(state.pane),state.pane};
        clearance::asterMakePaneFacets(stock,facets);
        if (facets.empty()) return false;
        const auto& tier=surfaces[distant ? 1 : 0];
        auto clear=[&](float f,bool fixed) {
            bool ok=true;
            pieces(plate,left,cuff,f,[&](Part part,const Mat4& x,int) {
                const bool base=part==Foot || part==Rocker || part==Housing || part==Drawbar || part==Rail;
                if (ok && base==fixed)
                    ok=clearance::asterPaneMeshClear(tier[part],x,stock,facets,fixed?.0008f:.00275f);
            });
            return ok;
        };
        if (!clear(0.f,true)) return false;
        if (clear(phase,false)) return true;
        const float desired=phase;
        float unsafe=phase;
        for (int i=1;i<=12;++i) {
            phase=desired*(1.f-float(i)/12.f);
            if (!clear(phase,false)) { unsafe=phase; continue; }
            for (int j=0;j<6;++j) {
                const float q=(phase+unsafe)*.5f;
                if (clear(q,false)) phase=q; else unsafe=q;
            }
            return true;
        }
        return false;
    }

    void draw(Renderer& gfx,const Mat4& plate,bool left,const Mat4* cuff,bool distant,const DrawState& state) const {
        float phase;
        if (!ready) return;
        // (FAR AWAY, 0.3.33, every player with one on each hand: closed, only what shows from there, the foot and the
        // closed case, and no search for its fit; raised, the wings' sleeves and tongues too, not the works inside)
        const bool shut=distant && state.phase<=0.f;
        if (shut) phase=0.f;
        else if (!fit(plate,left,cuff,distant,state,phase)) return;
        const float power=state.power;
        const bool whole=!distant && phase<=0.f && closed.valid();
        pieces(plate,left,cuff,phase,[&](Part part,const Mat4& world,int w) {
            if (distant && (part==Rocker || part==Slider || part==Drawbar || part==Rail || part==Runner)) return;
            if (shut && w>=0) return;
            if (whole && part!=Foot && part!=Rocker && part!=Housing) return;   // (in the closed one, drawn as the housing)
            DrawParams dp;
            dp.mirrored=dot(cross(applyDirection(world,{1,0,0}),applyDirection(world,{0,1,0})),
                            applyDirection(world,{0,0,1}))<0.f;
            dp.distant=distant;
            const Model& m=whole && part==Housing ? closed : models[part];
            const bool terminal=part==Tongue || part==Sleeve;
            const float gain=terminal && electrodeOnInsert(w,phase)==(part==Tongue) ? power*terminalExposure(w,phase) : 0.f;
            uint64_t lit=0;
            if (gain>0.f)
                for (size_t i=0;i<m.sections.size();++i)
                    if (m.sections[i].material==3) lit|=uint64_t(1)<<i;
            dp.skip=lit;
            gfx.draw(m,world,dp,0);
            if (lit) {
                dp.skip=~lit;
                dp.emissiveAdd[0]=.18f*gain;
                dp.emissiveAdd[1]=.57f*gain;
                dp.emissiveAdd[2]=.84f*gain;
                gfx.draw(m,world,dp,0);
            }
        });
    }
};

} // namespace asterQuest
