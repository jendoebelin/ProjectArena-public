#pragma once
#include "math3d.h"
#include "model_pack.h"
#include "platform.h"
#include <array>
#include <cstring>
#include <string>
#include <vector>

namespace asterQuest {
inline Vec3 point(const Mat4&, Vec3);
namespace clearance {
inline float pointSegment2(const Vec3& p, const Vec3& a, const Vec3& b) {
    const Vec3 d = b - a;
    const float t = clampf(dot(p - a, d) / std::max(1e-10f, length2(d)), 0.f, 1.f);
    return length2(p - (a + d * t));
}

inline float segmentSegment2(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d) {
    float best = std::min({pointSegment2(a, c, d), pointSegment2(b, c, d),
                           pointSegment2(c, a, b), pointSegment2(d, a, b)});
    const Vec3 u = b - a, v = d - c, w = a - c;
    const float uu = dot(u, u), vv = dot(v, v), uv = dot(u, v);
    const float det = uu * vv - uv * uv;
    if (det > 1e-16f) {
        const float uw = dot(u, w), vw = dot(v, w);
        const float s = (uv * vw - vv * uw) / det, t = (uu * vw - uv * uw) / det;
        if (s > 0.f && s < 1.f && t > 0.f && t < 1.f) best = std::min(best, length2(w + u * s - v * t));
    }
    return best;
}


struct Tri { Vec3 a,b,c,lo,hi; };
struct Mesh {
    std::vector<Tri> triangles;
    Vec3 lo,hi;
};
struct MeshRef { const Mesh* mesh; Mat4 inverse, world; float sourceGrace = 0.f; };
inline Vec3 lower(Vec3 a, Vec3 b) {return {std::min(a.x,b.x),std::min(a.y,b.y),std::min(a.z,b.z)};}
inline Vec3 upper(Vec3 a, Vec3 b) {return {std::max(a.x,b.x),std::max(a.y,b.y),std::max(a.z,b.z)};}
template<class Positions>
inline void fillMesh(Mesh& mesh, const uint32_t* indices, size_t n, size_t nv, Positions pos) {
    mesh.triangles.clear();
    mesh.triangles.reserve(n/3);
    mesh.lo={1e9f,1e9f,1e9f};
    mesh.hi={-1e9f,-1e9f,-1e9f};
    for (size_t i=0; i+2<n; i+=3) {
        const uint32_t a=indices[i],b=indices[i+1],c=indices[i+2];
        if (a>=nv || b>=nv || c>=nv) continue;
        const Vec3 x=pos(a),y=pos(b),z=pos(c);
        if (length2(cross(y-x,z-x))<1e-15f) continue;
        const Vec3 lo=lower(x,lower(y,z)),hi=upper(x,upper(y,z));
        mesh.triangles.push_back({x,y,z,lo,hi});
        mesh.lo=lower(mesh.lo,lo); mesh.hi=upper(mesh.hi,hi);
    }
}
inline bool projectedIn(const Vec3& p, const Tri& t, const Vec3& n, float nn) {
    const Vec3 ab=t.b-t.a,ac=t.c-t.a,ap=p-t.a;
    const float q=dot(cross(ab,ap),n),r=dot(cross(ap,ac),n);
    return q>=0.f && r>=0.f && q+r<=nn;
}
inline Vec3 localPad(const Mat4& m,float r) {
    return {r*length({m.m[0],m.m[4],m.m[8]}),r*length({m.m[1],m.m[5],m.m[9]}),
            r*length({m.m[2],m.m[6],m.m[10]})};
}
struct AsterPaneFacet {
    Tri local, metric;
    Vec3 normal;
    float norm2;
};

inline bool asterPaneFacetClear(const Tri& a,Vec3 an,float ann,const AsterPaneFacet& facet,float r2) {
    const auto& b=facet.metric;
    const Vec3 bn=facet.normal;
    const float bnn=facet.norm2;
    const Vec3 av[3]={a.a,a.b,a.c},bv[3]={b.a,b.b,b.c};
    float da[3],db[3];
    for(int i=0;i<3;++i) {
        da[i]=dot(av[i]-b.a,bn);
        db[i]=dot(bv[i]-a.a,an);
    }
    auto separated=[&](const float (&d)[3],float n) {
        const float lo=std::min({d[0],d[1],d[2]}),hi=std::max({d[0],d[1],d[2]});
        const float signedGap=lo>0.f?lo:hi<0.f?-hi:0.f;
        return signedGap*signedGap>=r2*n;
    };
    if(separated(da,bnn)||(ann>1e-15f && separated(db,ann))) return true;
    auto crossesOrNear=[&](const Vec3 (&v)[3],const float (&d)[3],const Tri& t,Vec3 n,float nn) {
        for(int i=0;i<3;++i) {
            const int j=(i+1)%3;
            if(d[i]*d[i]<r2*nn && projectedIn(v[i]-n*(d[i]/nn),t,n,nn)) return true;
            if((d[i]>=0.f)!=(d[j]>=0.f) && projectedIn(lerp(v[i],v[j],d[i]/(d[i]-d[j])),t,n,nn)) return true;
        }
        return false;
    };
    if(crossesOrNear(av,da,b,bn,bnn)||(ann>1e-15f && crossesOrNear(bv,db,a,an,ann))) return false;
    for(int i=0;i<3;++i) for(int j=0;j<3;++j)
        if(segmentSegment2(av[i],av[(i+1)%3],bv[j],bv[(j+1)%3])<r2) return false;
    return true;
}

inline bool asterPaneMeshClear(const Mesh& metal,const Mat4& world,const MeshRef& pane,
                               const std::vector<AsterPaneFacet>& facets,float margin) {
    const Mat4 local=pane.inverse*world;
    Mat4 metric=world;
    for(int k=12;k<15;++k) metric.m[k]-=pane.world.m[k];
    const Vec3 pad=localPad(pane.inverse,margin);
    auto overlap=[](Vec3 lo,Vec3 hi,Vec3 otherLo,Vec3 otherHi) {
        return !(lo.x>otherHi.x||lo.y>otherHi.y||lo.z>otherHi.z||hi.x<otherLo.x||hi.y<otherLo.y||hi.z<otherLo.z);
    };
    Vec3 lo{1e9f,1e9f,1e9f},hi{-1e9f,-1e9f,-1e9f};
    for(int i=0;i<8;++i){
        const Vec3 x=point(local,{i&1?metal.hi.x:metal.lo.x,i&2?metal.hi.y:metal.lo.y,i&4?metal.hi.z:metal.lo.z});
        lo=lower(lo,x);hi=upper(hi,x);
    }
    const Vec3 pieceLo=lo-pad,pieceHi=hi+pad;
    if(!overlap(pieceLo,pieceHi,pane.mesh->lo,pane.mesh->hi)) return true;
    // Restrict the finite pane once per piece in the stock mesh's actual
    // local bounds. Use relative world metres for exact narrow distances.
    std::array<size_t,128> indices{};
    size_t used=0;
    const bool bounded=facets.size()<=indices.size();
    for(size_t i=0;i<facets.size();++i)
        if(bounded && overlap(pieceLo,pieceHi,facets[i].local.lo,facets[i].local.hi)) indices[used++]=i;
    if(bounded && !used) return true;
    const float r2=margin*margin;
    for(const auto& t:metal.triangles) {
        const Vec3 a=point(local,t.a),b=point(local,t.b),c=point(local,t.c);
        const Vec3 tl=lower(a,lower(b,c))-pad,th=upper(a,upper(b,c))+pad;
        if(!overlap(tl,th,pane.mesh->lo,pane.mesh->hi)) continue;
        bool prepared=false;Tri m{};Vec3 normal{};float norm2=0.f;
        for(size_t j=0;j<(bounded?used:facets.size());++j) {
            const auto& f=facets[bounded?indices[j]:j];
            if(!overlap(tl,th,f.local.lo,f.local.hi)) continue;
            if(!prepared) {
                m={point(metric,t.a),point(metric,t.b),point(metric,t.c),{},{}};
                normal=cross(m.b-m.a,m.c-m.a);norm2=length2(normal);prepared=true;
            }
            if(!asterPaneFacetClear(m,normal,norm2,f,r2)) return false;
        }
    }
    return true;
}

inline void asterMakePaneFacets(const MeshRef& pane,std::vector<AsterPaneFacet>& facets) {
    facets.clear();facets.reserve(pane.mesh->triangles.size());
    Mat4 paneMetric=pane.world;
    paneMetric.m[12]=paneMetric.m[13]=paneMetric.m[14]=0.f;
    for(const auto& i:pane.mesh->triangles) {
        const Tri m{point(paneMetric,i.a),point(paneMetric,i.b),point(paneMetric,i.c),{},{}};
        const Vec3 n=cross(m.b-m.a,m.c-m.a);const float nn=length2(n);
        if(nn>1e-15f) facets.push_back({i,m,n,nn});
    }
}


// Decode exactly what the Android renderer consumes, including packed SMDL.
// Assets are validated up front; no CPU mesh or I/O allocation in the draw loop.
inline bool assetMesh(const char* name,Mesh& nearMesh,Mesh* farMesh=nullptr) {
    std::vector<uint8_t> b;
    if (!assetRead(std::string(name)+".mdl",b) || !unpackModel(b) || b.size()<24 ||
        std::memcmp(b.data(),"SMDL",4)!=0) return false;
    auto u32=[](const uint8_t* p) {uint32_t x;std::memcpy(&x,p,4);return x;};
    const size_t nv=u32(b.data()+8),ni=u32(b.data()+12),ns=u32(b.data()+16);
    if (u32(b.data()+4)!=2 || !nv || !ni || ni%3 || nv>(b.size()-24)/44) return false;
    const size_t io=24+nv*44;
    if (ni>(b.size()-io)/4) return false;
    const size_t so=io+4*ni,nm=u32(b.data()+20);
    if (!ns || ns>(b.size()-so)/12) return false;
    const size_t mo=so+12*ns;
    if (!nm || nm>(b.size()-mo)/172) return false;
    for (size_t i=0;i<ns;++i) {
        const uint8_t* sec=b.data()+so+12*i;
        const size_t first=u32(sec),n=u32(sec+4);
        if (!n || n%3 || first>ni || n>ni-first || u32(sec+8)>=nm) return false;
    }
    std::vector<uint32_t> idx(ni);
    std::memcpy(idx.data(),b.data()+io,ni*4);
    for (uint32_t i:idx) if (i>=nv) return false;
    auto pos=[&](uint32_t i) {
        float p[3]; std::memcpy(p,b.data()+24+size_t(i)*44,sizeof p);
        return Vec3{p[0],p[1],p[2]};
    };
    fillMesh(nearMesh,idx.data(),idx.size(),nv,pos);
    if (nearMesh.triangles.empty()) return false;
    if (!farMesh) return true;
    std::vector<uint8_t> l;
    if (!assetRead(std::string(name)+".lod",l) || l.size()<16 ||
        std::memcmp(l.data(),"SLOD",4)!=0 || u32(l.data()+4)!=2 ||
        u32(l.data()+8)!=ns || ns>(l.size()-16)/8) return false;
    const size_t at=12+ns*8,n=u32(l.data()+at);
    if (!n || n%3 || n>(l.size()-at-4)/2) return false;
    for (size_t i=0;i<ns;++i) {
        const uint8_t* sec=l.data()+12+8*i;
        const size_t first=u32(sec),count=u32(sec+4);
        if (!count || count%3 || first>n || count>n-first) return false;
    }
    idx.resize(n);
    for (size_t i=0;i<n;++i) {
        uint16_t j; std::memcpy(&j,l.data()+at+4+i*2,2);
        if (j>=nv) return false;
        idx[i]=j;
    }
    fillMesh(*farMesh,idx.data(),idx.size(),nv,pos);
    return !farMesh->triangles.empty();
}
} // namespace clearance
} // namespace asterQuest
