// hoplite_plates: the HOPLITE suits' plate front (astrobleem's, "Hoplite-Quest-031", 2026-12-14: his plate.cpp as he
// wrote it; only its output now goes to a file). A bell over the chest and stomach with two lames below it, its rolled
// rims and gilt folds, a leather strap over each shoulder with a disc clasp, and three keepers a side. Positions in mm,
// the masculine body's; the feminine cut is the same plates reshaped (build(true)). Each point carries its finish (a
// tag tools/import_hoplite.py reads to pick the section and the shading) and its hinge.
//   hoplite_plates m|f 0|1 OUT    (0: near, 1: far: fewer rows, no rims)
// Built by tools/make_lods.bat beside make_lods.exe; run by tools/import_hoplite.py.
#include "../app/src/math3d.h"
#include <vector>
#include <cstdio>
#include <cstring>
#include <cstdint>
struct PcBell {
    bool far;

    enum Finish { Shell=1, Fold, Recess, Strap, Pin, UpperLame, LowerLame, Buckle, Wing, Drape };
    struct Point {
        Vec3 p,n;
        float u,v,tag,unused;
        uint8_t colour[4],joint[4],weight[4];
    };
    static_assert(sizeof(Point)==52, "armature stride");
    std::vector<uint8_t> vertices,indices;
    static float ease(float x){
        float a=std::min(1.f,std::max(0.f,x));return a*a*(3.f-2.f*a);
    }
    static float sq(float x){return x*x;}
    // A smooth, single drawn curve from notch to sternum to the oversailing lip;
    // the return near the axilla leaves clearance for the stock raised sleeve.
    static Vec3 plate(int level,float u,float t){

        float nearU=std::max(0.f,1.f-(1.f-std::fabs(u))/.120f);
        float nearV=std::max(0.f,1.f-std::min(t,1.f-t)/(level?.26f:.086f));
        float blend=.293f*sq(nearU*nearV);
        u-=std::copysign(.120f*blend,u);
        t+=(t<.5f?1.f:-1.f)*(level?.26f:.086f)*blend;

        const float a=std::fabs(u);
        float x,y,z;
        if(!level){
            float bottom=317.f-51.f*(std::sqrt(a*a+.018f)-.134f);
            float top=66.f-31.f*ease((a-.08f)/.61f)+10.f*ease((a-.78f)/.22f);
            y=top+(bottom-top)*t;
            float width=155.f-13.f*ease(t/.21f)+43.f*ease((t-.19f)/.35f)
                            -8.f*ease((t-.66f)/.28f)+5.f*ease((t-.93f)/.07f);
            x=u*width;
            float arc=215.f-25.f*ease((y-170.f)/137.f);
            float centre=201.f-.00245f*sq(std::max(0.f,161.f-y))-
                        11.f*ease((y-182.f)/95.f)+8.f*ease((t-.93f)/.07f);
            // An eased mid-ridge and a short skirt turned out, not a fitted ribcage.
            z=centre*std::sqrt(std::max(.02f,1.f-sq(x/arc)))+
                 (8.f*std::exp(-sq(x/16.f))+9.f*std::exp(-sq(x/88.f)))*ease(t/.36f);
        }else{
            y=(level==1?291.f:349.f)+t*(level==1?77.f:64.f)-51.f*(std::sqrt(a*a+.018f)-.134f);
            float w=(level==1?169.f:171.f)+t*5.f+ease((t-.84f)/.16f)*3.f;
            x=u*w;
            float shoulder=level==1?187.f:180.f;
            z=(shoulder+6.f*t+5.f*ease((t-.78f)/.22f))*std::sqrt(1.f-sq(x/(w+14.f)));
        }

        if(!level)z+=3.8f*std::exp(-sq(x/6.5f))*ease(t/.21f)*ease((1.f-t)/.14f);

        return {x,-y,-z};
    }
    int sideBone=0;
    float hinge=1.f;
    template<class F>
    void grid(int nx,int ny,Finish finish,F where,bool reverse=false){
        uint32_t begin=uint32_t(vertices.size()/52);
        for(int j=0;j<=ny;++j)for(int i=0;i<=nx;++i){
            float u=float(i)/nx,v=float(j)/ny;
            const float du=.22f/nx,dv=.22f/ny;
            Vec3 x=where(u+du,v)-where(u-du,v), y=where(u,v+dv)-where(u,v-dv);
            Vec3 n=normalize(cross(x,y)*(reverse?-1.f:1.f));
            Point p{where(u,v)*.001f,n,u,v,-float(finish),hinge,
                    {255,255,255,255},{0,0,0,0},{255,0,0,0}};
            if(sideBone){
                float x=std::fabs(p.p.x)*1000;
                int s=sideBone>0?1:0;
                // The mantle and the leaf under it use the same weights:
                // a clavicle must never lift the leaf through the gathered cloth.
                float h=ease((x-114.f)/102.f);
                float arm=ease((x-205.f)/92.f);
                p.joint[1]=uint8_t(7+s);p.joint[2]=uint8_t(3+s);
                p.weight[2]=uint8_t(255*h*arm+.5f);p.weight[0]=uint8_t(255*(1-h)+.5f);
                p.weight[1]=uint8_t(255-p.weight[2]-p.weight[0]);
            }
            auto len=vertices.size();vertices.resize(len+sizeof p);
            std::memcpy(vertices.data()+len,&p,sizeof p);
        }
        for(uint32_t j=0;j<uint32_t(ny);++j)for(uint32_t i=0;i<uint32_t(nx);++i){
            uint32_t a=begin+j*(nx+1)+i,b=a+1,c=a+nx+1,d=c+1;
            uint32_t tri[6]={a,b,c,c,b,d};
            if(reverse){std::swap(tri[1],tri[2]);std::swap(tri[4],tri[5]);}
            auto len=indices.size();indices.resize(len+sizeof tri);
            std::memcpy(indices.data()+len,tri,sizeof tri);
        }
    }
    static Vec3 face(float x,float y){
        float u=x/145.f,t=(y-40.f)/265.f;
        for(int k=0;k<5;k++){
            auto p=plate(0,u,t);
            u*=x/p.x;t+=(y+p.y)/258.f;
        }
        return plate(0,u,t);
    }

// Extra fitted surfaces for .31 only. Keep the parent bind positions (mm),
// waist blend per plate, stock arm weights and both stock build deformations.
    // (2026-12-14, the owner: "the plating is too thick": the rims turned back 9 mm, not 34: the plates now lie
    // 6 mm over the tunic, tools/import_hoplite.py's fit_plates)
    static constexpr float kRimDepth=9.f;
    static Vec3 roundRim(Vec3 p, float v) {
        // Return all four edges to a common inner outline. The four corner
        // pairs meet exactly, including after the second cut's deformation.
        return {p.x*(1.f-.024f*v*v),p.y+2.6f*v,p.z+kRimDepth*v};
    }
    void casing(int n) {
        hinge=n==0?1.f:n==1?.86f:.57f;
        const int across=far?8:(n?10:14), down=far?(n?1:5):(n?2:10);
        const auto skin=[=](float u,float v){return plate(n,2*u-1,v);};
        grid(across,down,n==0?Shell:n==1?UpperLame:LowerLame,skin);
        for(float edge:{0.f,1.f}){
            auto end=[&](float u){return skin(u,edge);};
            auto side=[&](float v){return skin(edge,v);};
            if(!far && (edge>.5f||!n)) grid(across,1,Recess,[&](float u,float r){return roundRim(end(u),r);},edge<.5f);
            if(!far) grid(down,1,Recess,[&](float v,float r){return roundRim(side(v),r);},edge>.5f);
            if(!far && !n)grid(1,down,Fold,[&](float v,float t){
                auto p=skin(edge+(v-edge)*.011f,t);p.z-=2.1f;p.x+=edge>.5f?1.7f:-1.7f;return p;
            });
            if(edge>.5f || !n)
                grid(across,1,Fold,[&](float u,float t){
                    auto p=skin(u,edge+(t-edge)*(n?.07f:.022f));
                    p.z-=1.65f; return p;
                });
        }
    }
    void clasp(float side) {
        float radius[]={23.5f,21.f,14.f,9.f,.04f}, relief[]={-.8f,7.f,6.f,8.f,12.2f};
        for(int j=0;j<4;j+=far?2:1){
            int k=j+(far?2:1);
            grid(far?5:8,1,j==2&&!far?Buckle:Pin,[&](float u,float t){
                float a=6.2831853f*u,r=radius[j]+t*(radius[k]-radius[j]);
                auto p=face(side*80.f+r*std::cos(a),108.f+r*std::sin(a));
                p.z-=relief[j]+t*(relief[k]-relief[j]);return p;
            });
        }
    }
    // The strap rolls around the shoulder with an unbroken tangent, then
    // seats over the neck roll and thins where the rosette bears down.
    static Vec3 saddle(float side,float u,float t,float underside) {
        const float w=2*u-1,corner=std::pow(std::fabs(w),8.f);
        const float h=30.f+(t-.54f)*78.f/.46f, y=std::max(h,30.f);
        const float x=side*(80.f+.29f*(108.f-y))+(18.f+2.2f*ease((104.f-y)/55.f))*w;
        const float lift=7.3f+2.8f*(1.f-ease((y-39.f)/24.f))+1.1f*(1.f-w*w)-1.45f*corner-4.8f*ease((y-80.f)/27.f);
        Vec3 p=face(x,y);
        p.z+=underside*6.4f-lift;
        if(t>=.54f)return p;
        float q=t/.54f,b=1.f-q;
        // The last control point follows the slope of the plate.
        Vec3 a{x+side*15.f,-8.f-6.4f*underside,46.f};
        Vec3 c{x+side*15.f,10.f-6.4f*underside,-69.f};
        Vec3 d=p+Vec3{side*9.f,31.f,19.f};
        return a*(b*b*b)+c*(3.f*q*b*b)+d*(3.f*b*q*q)+p*(q*q*q);
    }
    void shoulderStrap(float side){
        // (2026-12-14: the strap itself is laid over the shoulder and down the back by tools/import_hoplite.py's
        // shoulder_strap, on the fitted armour; only its clasp is made here. saddle() is his front run, kept for reference)
        clasp(side);
    }
    void keeper(int row,float side) {
        hinge=row==0?1.f:row==1?.86f:.57f;
        // The upper end is buried under the preceding overhang. Each
        // keeper moves with just its own lame across the full waist bend.
        auto tab=[&](float u,float v) {
            float w=u*2.f-1.f;
            float a=.674f+.073f*w*(1.f-.18f*ease((v-.68f)/.31f));
            float corner=w*w*(.35f+.65f*w*w);
            float b=v+(.118f-.246f*v)*corner;
            float t=row?.18f+.74f*b:.817f+.166f*b;
            Vec3 p=plate(row,side*a,t);
            p.z-=3.1f+1.9f*(1.f-w*w)-.94f*corner;
            return p;
        };
        if(far){ grid(1,1,Strap,tab,side<0);return;} grid(2,2,Strap,tab,side<0);
        grid(5,1,Pin,[&](float u,float t){
            float a=6.2831853f*u,r=.195f*(1.01f-t);
            auto p=tab(.50f+r*std::cos(a),.64f+r*.53f*std::sin(a));
            p.z+=.64f-3.66f*std::sin(1.5708f*t);
            return p;
        },side<0);
    }

    void build(bool fitted) {
        vertices.reserve(20000*52);
        indices.reserve(36000*12);
        for(int n=0;n<3;n++)casing(n);
        for(float side:{-1.f,1.f}){
            hinge=1.f;
            shoulderStrap(side);
            for(int i=0;i<3;i++)keeper(i,side);
        }
        // The second stock cut is narrower, with a deeper curved front.
        for(size_t at=0;at<vertices.size();at+=52){
            Point p;std::memcpy(&p,vertices.data()+at,52);
            if(fitted){
                auto shape=[](Vec3 v){
                    float h=-v.y;
                    float upper=ease((h-.045f)/.09f)*(1.f-ease((h-.18f)/.09f));
                    float flare=.865f+.085f*upper;
                    float lift=(.011f+.032f*ease((std::fabs(v.x)-.05f)/.125f))*upper;
                    return Vec3{v.x*flare,.95f*v.y-.013f,v.z*(1.07f-.16f*ease((h-.186f)/.122f))-lift};
                };
                auto axis=[&](Vec3 a){return (shape(p.p+a)-shape(p.p-a))*5000.f;};
                auto x=axis({.0001f,0,0}),y=axis({0,.0001f,0}),z=axis({0,0,.0001f});
                p.n=normalize(cross(y,z)*p.n.x+cross(z,x)*p.n.y+cross(x,y)*p.n.z);
                p.p=shape(p.p);
            }
            std::memcpy(vertices.data()+at,&p,52);
        }
    }
};
int main(int argc,char** argv){
    if(argc<4){std::fprintf(stderr,"usage: hoplite_plates m|f 0|1 OUT\n");return 1;}
    PcBell b;b.far=argv[2][0]=='1';b.build(argv[1][0]=='f');
    FILE* f=std::fopen(argv[3],"wb");
    if(!f){std::fprintf(stderr,"%s: can't write\n",argv[3]);return 1;}
    unsigned nv=unsigned(b.vertices.size()/52);std::fwrite(&nv,4,1,f);
    std::fwrite(b.vertices.data(),1,b.vertices.size(),f);
    std::fwrite(b.indices.data(),1,b.indices.size(),f);
    std::fclose(f);
    return 0;
}
