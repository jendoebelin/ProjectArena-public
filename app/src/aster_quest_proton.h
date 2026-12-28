#pragma once
#include "aster_quest.h"
#include "live_hand.h"
#include <cstdio>

namespace asterQuest {

struct OpticalHand {
    bool tracked=false,ready=false,fitted=false,caster=false,raised=false,powered=false;
    bool glassShown=false,controllerShown=false,distant=false,wristValid=false;
    int style=kStyle;
    float phase=0.f;
    Vec3 grip{};
    Mat4 hand,plate,wrist,guard,controller,pane;
    Vec3 controllerMin,controllerMax;
    Pose joints[livehand::kJoints];
    Mat4 bones[2][9];
};

namespace proton {
using clearance::Mesh;
using clearance::MeshRef;
using clearance::Tri;
using clearance::lower;
using clearance::upper;

inline constexpr float kGap=.003f, kGrace=.004f;
inline constexpr float kMaxProjection=.125f, kMaxPath=.135f;
inline constexpr int kMaxMeshes=40, kMaxBoxes=2, kRays=18, kForks=6;

struct Box {Mat4 inverse;Vec3 lo,hi;};
struct Route {
    std::array<Vec3,7> core;
    std::array<Vec3,4> fork;
    bool visible=false,branched=false;
    float level=0.f;
};

inline bool overlap(Vec3 a,Vec3 b,Vec3 c,Vec3 d) {
    return a.x<=d.x && a.y<=d.y && a.z<=d.z && b.x>=c.x && b.y>=c.y && b.z>=c.z;
}

inline bool paneHit(const MeshRef& pane,Vec3 from,Vec3 dir,Vec3& hit) {
    const Vec3 p=point(pane.inverse,from),d=applyDirection(pane.inverse,dir);
    const Vec3 reach=p+d*kMaxProjection;
    const Vec3 lo=lower(p,reach),hi=upper(p,reach);
    float best=kMaxProjection+1.f;
    for (const Tri& t:pane.mesh->triangles) {
        if (!overlap(lo,hi,t.lo,t.hi)) continue;
        const Vec3 e=t.b-t.a,f=t.c-t.a,df=cross(d,f),a=p-t.a,q=cross(a,e);
        const float det=dot(e,df);
        if (std::fabs(det)<=1e-12f) continue;
        const float u=dot(a,df)/det,v=dot(d,q)/det,s=dot(f,q)/det;
        if (u>=-1e-6f && v>=-1e-6f && u+v<=1.000001f && s>=.004f && s<=kMaxProjection && s<best)
            best=s;
    }
    if (best>kMaxProjection) return false;
    hit=from+dir*best;
    return true;
}

inline bool boxClear(const Vec3& p,const Vec3& q,const Box& b) {
    const Vec3 a=point(b.inverse,p),z=point(b.inverse,q),dv=z-a,pad=clearance::localPad(b.inverse,kGap);
    const Vec3 lo=b.lo-pad,hi=b.hi+pad;
    const float start[3]={a.x,a.y,a.z},d[3]={dv.x,dv.y,dv.z};
    const float mn[3]={lo.x,lo.y,lo.z},mx[3]={hi.x,hi.y,hi.z};
    float t0=0.f,t1=1.f;
    for(int i=0;i<3;++i) {
        if (std::fabs(d[i])<1e-8f) {
            if(start[i]<mn[i] || start[i]>mx[i]) return true;
        } else {
            const float l=(mn[i]-start[i])/d[i],r=(mx[i]-start[i])/d[i];
            t0=std::max(t0,std::min(l,r)); t1=std::min(t1,std::max(l,r));
            if(t0>t1) return true;
        }
    }
    return false;
}

inline float pointTri2(Vec3 p,const Tri& t,Vec3 n,float nn) {
    const float d=dot(p-t.a,n);
    if (clearance::projectedIn(p-n*(d/nn),t,n,nn)) return d*d/nn;
    return std::min({clearance::pointSegment2(p,t.a,t.b),clearance::pointSegment2(p,t.b,t.c),
                     clearance::pointSegment2(p,t.c,t.a)});
}

struct Bounds {
    struct Group {Vec3 lo,hi;};
    static constexpr size_t kSpan=24;
    std::vector<Group> groups;

    void update(const Mesh& m) {
        groups.resize((m.triangles.size()+kSpan-1)/kSpan);
        for(size_t i=0;i<groups.size();++i) {
            auto& g=groups[i];
            const size_t begin=i*kSpan,end=std::min(begin+kSpan,m.triangles.size());
            g={m.triangles[begin].lo,m.triangles[begin].hi};
            for(size_t j=begin+1;j<end;++j) {
                g.lo=lower(g.lo,m.triangles[j].lo);
                g.hi=upper(g.hi,m.triangles[j].hi);
            }
        }
    }
};

inline bool meshClear(Vec3 a,Vec3 b,const MeshRef& m,const Bounds* bounds=nullptr) {
    const Vec3 la=point(m.inverse,a),lb=point(m.inverse,b),pad=clearance::localPad(m.inverse,kGap);
    const Vec3 lo=lower(la,lb)-pad,hi=upper(la,lb)+pad;
    if(!overlap(lo,hi,m.mesh->lo,m.mesh->hi)) return true;
    auto triangleClear=[&](const Tri& l) {
        if(!overlap(lo,hi,l.lo,l.hi)) return true;
        const Tri t{point(m.world,l.a),point(m.world,l.b),point(m.world,l.c),{},{}};
        const Vec3 n=cross(t.b-t.a,t.c-t.a);
        const float nn=length2(n);
        if(nn<=1e-15f) return true;
        const float da=dot(a-t.a,n),db=dot(b-t.a,n);
        if((da>=0.f)!=(db>=0.f) && clearance::projectedIn(lerp(a,b,da/(da-db)),t,n,nn)) return false;
        const float r2=kGap*kGap;
        if(pointTri2(a,t,n,nn)<r2 || pointTri2(b,t,n,nn)<r2 ||
           clearance::segmentSegment2(a,b,t.a,t.b)<r2 || clearance::segmentSegment2(a,b,t.b,t.c)<r2 ||
           clearance::segmentSegment2(a,b,t.c,t.a)<r2) return false;
        return true;
    };
    const auto& t=m.mesh->triangles;
    if(!bounds) {
        for(const auto& tri:t) if(!triangleClear(tri)) return false;
    } else {
        for(size_t i=0;i<bounds->groups.size();++i) {
            const auto& g=bounds->groups[i];
            if(!overlap(lo,hi,g.lo,g.hi)) continue;
            const size_t begin=i*Bounds::kSpan,end=std::min(begin+Bounds::kSpan,t.size());
            for(size_t j=begin;j<end;++j) if(!triangleClear(t[j])) return false;
        }
    }
    return true;
}

struct Scene {
    std::array<MeshRef,kMaxMeshes> meshes{};
    std::array<const Bounds*,kMaxMeshes> bounds{};
    std::array<Box,kMaxBoxes> boxes{};
    int count=0,nBox=0;
    bool valid=true;
    int add(const Mesh& m,const Mat4& world,const Bounds* b=nullptr) {
        if(m.triangles.empty() || count>=kMaxMeshes) {valid=false;return -1;}
        const int i=count++;
        meshes[i]={&m,avatar::affineInverse(world),world};
        bounds[i]=b;
        return i;
    }
    void addBox(const Mat4& world,Vec3 lo,Vec3 hi) {
        if(nBox>=kMaxBoxes) {valid=false;return;}
        boxes[nBox++]={avatar::affineInverse(world),lo,hi};
    }
};

template<size_t N> inline bool clear(const std::array<Vec3,N>& line,const Scene& s,int terminal) {
    if(!s.valid || terminal>=s.count || !s.count) return false;
    float travelled=0.f;
    for(size_t j=1;j<N;++j) {
        const Vec3 a=line[j-1],b=line[j];
        const float span=length(b-a);
        if(!(span>1e-5f)) return false;
        for(int i=0;i<s.nBox;++i) if(!boxClear(a,b,s.boxes[i])) return false;
        for(int i=0;i<s.count;++i) {
            const float allowed=i==terminal?kGrace-travelled:0.f;
            if(allowed>=span) continue;
            if(!meshClear(allowed>0.f?lerp(a,b,allowed/span):a,b,s.meshes[i],s.bounds[i])) return false;
        }
        travelled+=span;
    }
    return travelled<=kMaxPath;
}

template<size_t N> inline void filament(std::array<Vec3,N>& pts,Vec3 from,Vec3 to,Vec3 u,Vec3 v,float phase,float jag) {
    pts.front()=from;pts.back()=to;
    for(size_t i=1;i+1<N;++i) {
        const float t=float(i)/float(N-1);
        const float a=std::sin(phase*.81f+i*2.39f)*.65f+((i&1)?.35f:-.35f);
        const float b=std::sin(phase*1.07f+i*4.13f)*.65f;
        pts[i]=lerp(from,to,t)+(u*a+v*b)*(jag*std::sin(kPi*t));
    }
}

inline Route project(float exposure,float seconds,Vec3 origin,Vec3 outward,Vec3 radial,
                     const MeshRef& pane,const Scene& scene,int terminal) {
    Route r{};
    r.level=gain(true,true,exposure,seconds);
    if(!(r.level>0.f) || terminal<0 || !scene.valid) return r;
    const Vec3 n=normalize(outward);
    if(length2(n)<.9f) return r;
    Vec3 u=normalize(radial-n*dot(radial,n));
    if(length2(u)<.9f) u=normalize(cross(n,std::fabs(n.y)>.8f?Vec3{1,0,0}:Vec3{0,1,0}));
    const Vec3 v=normalize(cross(n,u));
    const float phase=std::fmod(std::max(0.f,seconds),4096.f)*28.f;
    for(int i=0;i<kRays;++i) {
        const float theta=(i-2)*kPi/4.f;
        const Vec3 lean=i==0?u*.14f:i==1?Vec3{}:u*.10f+(u*std::cos(theta)+v*std::sin(theta))*(i<10?.23f:.42f);
        const Vec3 axis=normalize(n+lean);
        Vec3 landing;
        if(!paneHit(pane,origin,axis,landing)) continue;
        const float d=length(landing-origin);
        filament(r.core,origin,landing,u,v,phase,std::min(.00175f,d*.048f));
        if(!clear(r.core,scene,terminal)) {
            filament(r.core,origin,landing,u,v,phase,std::min(.00032f,d*.02f));
            if(!clear(r.core,scene,terminal)) continue;
        }
        r.visible=true;
        for(int f=0;f<kForks && !r.branched;++f) {
            const float az=(f+.23f)*kPi/3.f;
            const Vec3 q=u*std::cos(az)+v*std::sin(az);
            Vec3 end;
            if(!paneHit(pane,origin,normalize(axis+q*.145f),end) || length(end-landing)<.0011f) continue;
            filament(r.fork,r.core[4],end,u,v,phase+2.f,std::min(.00065f,d*.02f));
            r.branched=clear(r.fork,scene,-1);
        }
        return r;
    }
    return r;
}

// The same ribbon batching already used for the Quest streams, with PC's
// halo/core/fork colours and half-widths. Preserve actual depth testing.
// The existing batch's alpha is its taper; put the pulse into RGB.
inline void draw(Renderer& gfx,const std::array<Route,3>& routes) {
    std::array<Renderer::Ribbon,9> batch{};
    int count=0;
    auto submit=[&](const auto& pts,float w,Vec3 rgb,float intensity,bool taper) {
        batch[count++]={pts.data(),int(pts.size()),w,
            {rgb.x*intensity,rgb.y*intensity,rgb.z*intensity,1.f},taper};
    };
    for(const auto& r:routes) if(r.visible) {
        submit(r.core,.00160f,{.17f,.51f,1.f},.19f*r.level,false);
        submit(r.core,.00082f,{.61f,.85f,1.f},.97f*r.level,false);
        if(r.branched) submit(r.fork,.00060f,{.42f,.72f,1.f},.50f*r.level,true);
    }
    if(count) gfx.drawRibbons(batch.data(),count);
}

struct Source {
    std::vector<uint32_t> ix;
    std::vector<uint8_t> bind;
    size_t n=0,stride=0;

    bool load(const char* name) {
        std::vector<uint8_t> b;
        if(!assetRead(std::string(name)+".mdl",b) || !unpackModel(b) || b.size()<24 ||
           std::memcmp(b.data(),"SMDL",4)!=0) return false;
        auto read=[&](int off){uint32_t r;std::memcpy(&r,b.data()+off,4);return r;};
        const unsigned v=read(4); if(v!=2 && v!=3) return false;
        const size_t size=v==3?52:44,nv=read(8),ni=read(12);
        if(!nv || nv>8192 || !ni || ni>49152 || ni%3 || nv>(b.size()-24)/size) return false;
        const size_t off=24+nv*size;
        if(ni>(b.size()-off)/4) return false;
        ix.resize(ni);std::memcpy(ix.data(),b.data()+off,ni*4);
        for(auto i:ix) if(i>=nv) {ix.clear();return false;}
        bind.assign(b.begin()+24,b.begin()+off);n=nv;stride=size;
        return true;
    }
    bool ready() const {return n && !ix.empty();}
};

struct Cache {
    Mesh hand,armour[2];
    Bounds handBounds,armourBounds[2];
    bool ready=false;
    bool fitted=false;
    int style=-1;
    Pose j[livehand::kJoints];
    Mat4 bones[2][9];
    std::vector<uint8_t> posed;

    bool fill(const Source& glove,const Source* const plating[2],const livehand::Skin& skin,const OpticalHand& h) {
        if(!glove.ready() || glove.n!=skin.nv || !plating[0]->ready() || !plating[1]->ready()) return false;
        const bool changeJ=!ready || std::memcmp(j,h.joints,sizeof j)!=0;
        if(changeJ) {
            livehand::pose(skin,h.joints,posed);
            if(posed.size()!=glove.n*44) return (ready=false);
            clearance::fillMesh(hand,glove.ix.data(),glove.ix.size(),glove.n,[&](uint32_t i){
                float p[3];std::memcpy(p,posed.data()+size_t(i)*44,12);return Vec3{p[0],p[1],p[2]};
            });
            handBounds.update(hand);
            std::memcpy(j,h.joints,sizeof j);
        }
        for(int part=0;part<2;++part) {
            auto& s=*plating[part];
            if(s.stride!=52) return (ready=false);
            if(!ready || fitted!=h.fitted || style!=h.style || std::memcmp(bones[part],h.bones[part],sizeof bones[part])!=0) {
                clearance::fillMesh(armour[part],s.ix.data(),s.ix.size(),s.n,[&](uint32_t index){
                    const uint8_t* rec=s.bind.data()+size_t(index)*52;
                    float p[3];std::memcpy(p,rec,12);
                    Vec3 q{};
                    for(int k=0;k<4;++k) if(rec[48+k] && rec[44+k]<9)
                        q+=point(h.bones[part][rec[44+k]],{p[0],p[1],p[2]})*(rec[48+k]/255.f);
                    return q;
                });
                armourBounds[part].update(armour[part]);
                std::memcpy(bones[part],h.bones[part],sizeof bones[part]);
            }
        }
        fitted=h.fitted;
        style=h.style;
        return ready=!hand.triangles.empty() && !armour[0].triangles.empty() && !armour[1].triangles.empty();
    }
};

struct Optics {
    Source gloves[2],stock[avatar::kGauntletStyles][2][2],wrist[2];
    Mesh glass;
    Bounds glassBounds,pieceBounds[2][PartCount];
    Cache cache[2];
    const Models* indexed=nullptr;
    bool memoValid=false;
    float memoTime=0.f;
    OpticalHand memoHands[2];
    std::array<Route,3> memo{};

    static bool same(const OpticalHand& a,const OpticalHand& b) {
        if(a.tracked!=b.tracked || a.ready!=b.ready) return false;
        if(!a.tracked) return true;
        if(std::memcmp(&a.grip,&b.grip,sizeof a.grip)!=0) return false;
        if(!a.ready) return true;
        if(a.style!=b.style || a.fitted!=b.fitted || a.caster!=b.caster || a.raised!=b.raised || a.powered!=b.powered ||
           a.glassShown!=b.glassShown || a.controllerShown!=b.controllerShown || a.distant!=b.distant ||
           a.wristValid!=b.wristValid || a.phase!=b.phase) return false;
        auto eq=[](const Mat4& x,const Mat4& y) {return std::memcmp(x.m,y.m,sizeof x.m)==0;};
        return eq(a.hand,b.hand) && eq(a.plate,b.plate) && (!a.wristValid || eq(a.wrist,b.wrist)) &&
               (!a.glassShown || eq(a.guard,b.guard)) && (!a.raised || eq(a.pane,b.pane)) &&
               (!a.controllerShown ||
                (eq(a.controller,b.controller) && std::memcmp(&a.controllerMin,&b.controllerMin,sizeof(Vec3))==0 &&
                 std::memcmp(&a.controllerMax,&b.controllerMax,sizeof(Vec3))==0)) &&
               std::memcmp(a.joints,b.joints,sizeof a.joints)==0 && std::memcmp(a.bones,b.bones,sizeof a.bones)==0;
    }

    void load() {
        for(int h=0;h<2;++h) {
            const char* longSide=h?"right":"left";
            char path[48];
            std::snprintf(path,sizeof path,"hand_live_%s",longSide); gloves[h].load(path);
            std::snprintf(path,sizeof path,"aster_cuff_%s",longSide); wrist[h].load(path);
            for(int k=0;k<avatar::kGauntletChoices;++k)
                for(int p=0;p<2 && wears(k);++p) {
                    std::snprintf(path,sizeof path,"gauntlet_%d_live_%s_%c",k,longSide,p?'b':'a'); stock[k][h][p].load(path);
                }
        }
    }

    bool blockers(const Models& caster,const OpticalHand& h,int side,Scene& scene,int (&term)[3],float phase) {
        const Source* armour[]={h.fitted?&wrist[side]:&stock[h.style][side][0],&stock[h.style][side][1]};
        auto& c=cache[side];
        // The caller has already prepared the posed meshes; not ready means
        // no guessed beam through this hand.
        if(!c.ready || !armour[0]->ready() || !armour[1]->ready()) return false;
        scene.add(c.hand,h.hand,&c.handBounds);
        scene.add(c.armour[0],h.hand,&c.armourBounds[0]);
        scene.add(c.armour[1],h.hand,&c.armourBounds[1]);
        if(h.glassShown) scene.add(glass,h.guard,&glassBounds);
        if(h.controllerShown) {
            const Vec3 travel{.008f,.008f,.008f};
            scene.addBox(h.controller,h.controllerMin-travel,h.controllerMax+travel);
        }
        if(h.caster && phase>=0.f) {
            const auto& s=caster.surfaces[h.distant?1:0];
            pieces(h.plate,side==0,h.wristValid?&h.wrist:nullptr,phase,[&](Part p,const Mat4& world,int w){
                const int index=scene.add(s[p],world,&pieceBounds[h.distant?1:0][p]);
                if(w>=0 && (p==Tongue || p==Sleeve) && electrodeOnInsert(w,phase)==(p==Tongue)) term[w]=index;
            });
        }
        return scene.valid;
    }

    std::array<Route,3> routes(const Models& caster,const OpticalHand (&h)[2],const livehand::Skin (&skin)[2],float time) {
        if(indexed!=&caster) {
            indexed=&caster;
            memoValid=false;
            glassBounds.update(glass);
            for(int lod=0;lod<2;++lod)
                for(size_t p=0;p<PartCount;++p) pieceBounds[lod][p].update(caster.surfaces[lod][p]);
        }
        // Both eye passes use the same tracked poses and game time. Cache only
        // exact visual input, never carry a route over a hold/shield transition.
        if(memoValid && memoTime==time && same(memoHands[0],h[0]) && same(memoHands[1],h[1])) return memo;
        std::array<Route,3> result{};
        for(int side=0;side<2;++side) {
            const auto& from=h[side];
            if(!from.ready || !from.caster || !from.raised || !from.powered || from.distant ||
               terminalExposure(0,from.phase)+terminalExposure(1,from.phase)+terminalExposure(2,from.phase)<=0.f) continue;
            DrawState s;
            s.phase=from.phase;s.shieldRaised=true;s.pane=from.pane;
            float phase;
            if(!caster.fit(from.plate,side==0,from.wristValid?&from.wrist:nullptr,from.distant,s,phase)) continue;
            const Mat4 seat=shieldCasterFrame(from.plate,side==0,from.wristValid?&from.wrist:nullptr);
            Scene scene;
            int term[3]={-1,-1,-1};
            const Source* own[]={from.fitted?&wrist[side]:&stock[from.style][side][0],&stock[from.style][side][1]};
            if(!cache[side].fill(gloves[side],own,skin[side],from) || !blockers(caster,from,side,scene,term,phase)) continue;
            const auto& other=h[1-side];
            // A hand on the far side of the body cannot reach a short arc.
            // Near the path, include the other fitted hand and hardware exactly.
            if(other.tracked && length2(other.grip-point(seat,{}))<.33f*.33f) {
                const Source* armour[]={other.fitted?&wrist[1-side]:&stock[other.style][1-side][0],&stock[other.style][1-side][1]};
                int unused[3]={-1,-1,-1};
                if(!other.ready || !cache[1-side].fill(gloves[1-side],armour,skin[1-side],other)) continue;
                DrawState ss;
                ss.phase=other.phase;ss.shieldRaised=other.raised;ss.pane=other.pane;
                float f=-1.f;
                if(other.caster && !caster.fit(other.plate,side!=0,other.wristValid?&other.wrist:nullptr,other.distant,ss,f))
                    f=-1.f;
                if(!blockers(caster,other,1-side,scene,unused,f)) continue;
            }
            const Vec3 centre=point(seat,{});
            const Vec3 outward=normalize(shieldCasterAperture(seat,phase)-centre);
            const MeshRef pane{&caster.pane,avatar::affineInverse(from.pane),from.pane};
            for(int w=0;w<3;++w) {
                const auto tip=electrode(seat,w,phase);
                result[w]=project(terminalExposure(w,phase),time+w*.041f,tip,outward,tip-centre,pane,scene,term[w]);
            }
            break; // stock game owns at most one charged ball per player
        }
        memoHands[0]=h[0];memoHands[1]=h[1];memoTime=time;
        memo=result;memoValid=true;
        return result;
    }
};

} // namespace proton
} // namespace asterQuest
