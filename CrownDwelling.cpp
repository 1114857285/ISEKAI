// AI_NAV_CROWN_DWELLING. Court houses, loggias and stepped garden roofs.
// Comparisons and scale checks in Docs/IsekaiSandbox/CrownCity/WARDS_CN.md.
#include "CrownPlan.h"

namespace CrownCity {
namespace {
constexpr float quarterTurn=1.570796327f;
constexpr float wall=.58f;
constexpr float halfDoor=.95f;
constexpr float clearHeight=2.4f;
constexpr Material ivory{{1.f,.762f,.382f},.19f,.48f,1,2.14f};
constexpr Material honey{{.985f,.554f,.112f},.42f,.4f,1,2.17f};
constexpr Material pearl{{.976f,.647f,.198f},.355f,.44f,1,2.19f};
constexpr Material gold{{1.f,.575f,.068f},.78f,.236f,0,2.42f};
constexpr Material paleGold{{1.f,.711f,.246f},.72f,.292f,0,2.37f};
constexpr Material night{{.021f,.036f,.063f},.085f,.66f,0,1.63f};
constexpr Material lamp{{1.79f,1.06f,.24f},.07f,.35f,0};
constexpr Material glass{{.031f,.095f,.141f},.27f,.21f,0};
constexpr Material cobalt{{.043f,.11f,.205f},.34f,.36f,0,1.18f};
constexpr Material peacock{{.037f,.142f,.159f},.34f,.37f,0,1.16f};
constexpr Material midnight{{.019f,.043f,.091f},.31f,.38f,0,1.16f};
constexpr Material floorStone{{.788f,.624f,.341f},.09f,.54f,1,1.56f};

Material Glaze(Material m,float value) {
    m.rgb=m.rgb*value;
    return m;
}

// Local street edge is -Z. Exact quarter turns keep structural faces coincident;
// roof pitches are rolls in the local frame, before the DirectX yaw.
struct Frame {
    Plan& plan;
    V base;
    U site;
    int side;
    float pitch;

    Frame Turn(int steps) const { return {plan,base,site,(side+steps)&3,pitch}; }

    V World(V p) const {
        switch (side) {
        case 1: return base+V{-p.z,p.y,p.x};
        case 2: return base+V{-p.x,p.y,-p.z};
        case 3: return base+V{p.z,p.y,-p.x};
        default: return base+p;
        }
    }

    Frame At(float x,float z) const {return {plan,World({x,0,z}),site,side,pitch};}

    U Solid(V lo,V hi,Material finish) const {
        const V size=hi-lo;
        const float grid=size.y<.45f ? std::max(pitch,std::max(size.x,size.z)*.252f) : pitch;
        return plan.Add(site,World((lo+hi)*.5f),side&1 ? V{size.z,size.y,size.x} : size,finish,grid);
    }

    void Facing(U host,V centre,V size,Material finish,float roll=0.f) const {
        plan.Trim(host,World(centre),size,finish,{0.f,-side*quarterTurn,roll});
        // Pin inside the half-open host, not exactly at the outer face.
        const auto& bounds=plan.masses[host].shape;
        constexpr V inset{.01f,.01f,.01f};
        const V pin=World(centre);
        plan.detail.back().pin=Fracture::Max(bounds.lo+inset,Fracture::Min(pin,bounds.hi-inset));
    }

    // In a horizontal course the two outer widths and two depths are measured
    // at the corners. The opposite panels meet precisely at the mitre, even
    // on a long, narrow plot. Each panel belongs to its own side of the core.
    void Course(U host,float y,float h,float a,float b,float c,float d,
                float thickness,Material tile) const {
        const float t=std::min({thickness,.88f*std::min(a,c),.88f*std::min(b,d)});
        for(int i=0;i<4;++i){
            const float w0=i&1?b:a,w1=i&1?d:c;
            const float r0=i&1?a:b,r1=i&1?c:d;
            const float width=w0+w1-t;
            Turn(i).Facing(host,{0,y+.5f*h,-.5f*(r0+r1-t)},{width,h,t},tile);
            plan.detail.back().profile={2*(w1-w0)/width,-2*t/width,(r0-r1)/t};
        }
    }
    void Ring(U host,float y,float h,float low,float high,Material m,int sides=8) const {
        plan.Ring(host,World({0,y,0}),h,low,high,.57f*std::min(low,high),m,sides);
    }
};

struct Palette {
    Material stone,tile,metal,enamel;
    int ward;
};

// Colour and roof traditions follow a broad neighbourhood. Plot seeds only
// alter masonry value, spans and the disposition of the individual wings.
Palette District(V p,bool west,U paint) {
    const float bend=std::sin((p.x+.37f*p.z)*.0114f)+.67f*std::cos((p.z-.23f*p.x)*.0161f)
                     +(west?.23f:-.23f);
    const int ward=bend<-.47f ? 0 : bend>.54f ? 2 : 1;
    const auto stone=ward==0 ? pearl : ward==1 ? ivory : honey;
    const auto enamel=ward==0 ? midnight : ward==1 ? cobalt : peacock;
    // The hammered roof sheets are carried by a lighter timber substrate.
    // Roof mass and the metal leaf's reflectance are independent.
    Material tile=ward==0 ? Material{{.935f,.439f,.054f},.682f,.32f,0,1.16f}
                 : ward==1 ? Material{{.996f,.549f,.089f},.699f,.296f,0,1.18f}
                           : Material{{.992f,.654f,.152f},.724f,.339f,0,1.16f};
    return {Glaze(stone,.877f+.018f*(paint&7u)),Glaze(tile,.888f+.016f*((paint>>4)&7u)),
            ward==2 ? gold : paleGold,enamel,ward};
}

void Portal(const Frame& f,U west,U east,U beam,float x,float z,Material metal) {
    for(float s:{-1.f,1.f}){
        const U pier=s<0?west:east;
        f.Facing(pier,{x+s*(halfDoor+.21f),1.22f,z-.22f},{.42f,2.44f,.51f},ivory);
        f.Facing(pier,{x+s*(halfDoor+.21f),2.31f,z-.27f},{.42f,.23f,.64f},metal);
        f.Facing(beam,{x+s*.59f,2.85f,z-.29f},{1.42f,.26f,.72f},metal,-s*.44f);
    }
    f.Facing(beam,{x,3.16f,z-.57f},{.44f,.44f,.29f},metal,.78539816f);
    // A recessed door sits in the shadow below a small gilt hood.
    f.Facing(beam,{x,3.34f,z-.51f},{3.56f,.27f,1.17f},midnight);
    f.Facing(beam,{x,3.53f,z-.54f},{3.32f,.216f,1.19f},metal);
    f.plan.detail.back().profile={-.34f,.11f,.21f};
}

// A deep hood, a dark reveal and a second, narrower pane. The arch head
// contracts at the top. A ledge projects from the jamb into the light.
void Arch(const Frame& f,U host,float x,float y,float z,float w,float h,
          bool lit,Material metal,bool dressed) {
    const float cap=std::min(.31f*h,.485f*w),body=h-cap;
    f.Facing(host,{x,y+body*.5f,z-.046f},{w,body,.119f},night);
    f.Facing(host,{x,y+body+.5f*cap,z-.071f},{.68f*w,cap,.17f},night);
    f.plan.detail.back().profile={-.94f,.052f,0};
    if(dressed){
        f.Facing(host,{x,y+body*.52f,z-.117f},{w*.63f,body*.84f,.068f},lit?lamp:glass);
        f.Facing(host,{x,y,z-.17f},{w+.21f,.125f,.42f},metal);
        for(float s:{-1.f,1.f})
            f.Facing(host,{x+s*(w*.5f+.05f),y+body*.5f,z-.104f},
                     {.16f,body+.09f,.32f},metal);
    }
}

// Keep the arched crown of each house, but tie sills to the actual slabs.
void Bays(const Frame& f,U id,float x,float width,float z,float h,int levels,
          U key,Palette palette,bool front) {
    const float storey=h/levels;
    const int n=std::clamp(int(width/(front?3.55f:4.1f)),1,front?2:4);
    const float pitch=width/n;
    const float tall=std::min(2.06f,storey*.60f);
    const float sill=h-storey+.88f;
    for(int k=0;k<n;++k){
        const float centre=x+(k+.5f-.5f*n)*pitch;
        const float w=std::min(1.32f,pitch*.52f);
        Arch(f,id,centre,sill,z,w,tall,((key+k)%5u)==0,palette.metal,front);
        for(int j=0;j<levels-1;++j){
            const float pane=1.38f+.06f*((key+k)%3u);
            f.Facing(id,{centre,j*storey+.93f+.5f*pane,z-.067f},
                     {w*(front?.82f:.73f),pane,.168f},
                     ((key+k*7+j)%13u)==0?lamp:glass);
        }
    }
    f.Facing(id,{x,sill-.33f,z-.17f},{width,.30f,.44f},palette.metal);
    f.Facing(id,{x,sill-.59f,z-.15f},{width,.135f,.38f},palette.enamel);
    if(front){
        f.Facing(id,{x,h-.27f,z-.20f},{width,.52f,.65f},palette.tile);
        f.Facing(id,{x,.53f,z-.094f},{width,.33f,.28f},honey);
        if(width>2.57f && sill>4.79f && key%5u!=0){
            // Alternate a projecting window with an open balcony. The
            // return lips cast a deep shadow on a pale wall even at noon.
            float span=std::min(width-.29f,5.7f);
            const bool enclosed=key%3u==0;
            const float lip=enclosed?.83f:1.214f;
            f.Facing(id,{x,sill-.58f,z-.5f*lip},{span+.24f,.36f,lip+.34f},palette.metal);
            f.Facing(id,{x,sill-.248f,z-lip},{span,.617f,.26f},palette.enamel);
            f.Facing(id,{x,sill+.145f,z-lip},{span+.126f,.19f,.314f},gold);
            int div=std::clamp(int(span/.86f),3,7);
            for(int j=0;j<=div;++j){
                float a=x+(float(j)/div-.5f)*(span-.081f);
                f.Facing(id,{a,sill-.225f,z-lip-.118f},{.123f,.73f,.19f},paleGold);
            }
            for(float s:{-1.f,1.f}){
                float at=x+s*(span*.5f-.248f);
                f.Facing(id,{at,sill-1.01f,z-.32f},{.48f,.78f,.74f},ivory);
                f.plan.detail.back().profile={.39f,.12f,-.59f};
                if(enclosed)f.Facing(id,{at,sill+.5f*tall,z-lip},{.22f,tall,.26f},palette.metal);
            }
            if(enclosed){
                f.Facing(id,{x,sill+tall+.19f,z-.45f},{span+.44f,.57f,1.34f},palette.tile);
                f.plan.detail.back().profile={-.26f,.14f,.56f};
            }
        }
    }
}

void Shell(const Frame& f,float a,float b,int levels,float step,float door,
           Palette palette,U key) {
    const float h=step*levels;
    const U rear=f.Solid({-a+wall,0,b-wall},{a-wall,h,b},palette.stone);
    const U west=f.Solid({-a+wall,0,-b},{door-halfDoor,h,-b+wall},palette.stone);
    const U east=f.Solid({door+halfDoor,0,-b},{a-wall,h,-b+wall},palette.stone);
    const U lintel=f.Solid({door-halfDoor,clearHeight,-b},{door+halfDoor,h,-b+wall},palette.stone);
    for(int i=1;i<levels;++i)
        f.Solid({-a+wall,i*step-.25f,-b+wall},{a-wall,i*step,b-wall},floorStone);
    Portal(f,west,east,lintel,door,-b,palette.metal);
    Bays(f.Turn(2),rear,0,2*(a-wall),-b,h,levels,key+9,palette,false);
    for(float s:{-1.f,1.f}){
        const U jamb=s<0?west:east;
        const float run=a-wall-halfDoor-s*door;
        Bays(f,jamb,door+s*(halfDoor+.5f*run),run,-b,h,levels,key+(s>0?1u:2u),palette,true);
        const auto side=f.Turn(s<0?3:1);
        const U flank=side.Solid({-b,0,-a},{b,h,-a+wall},palette.stone);
        Bays(side,flank,0,2*b,-a,h,levels,key+(s<0?3u:5u),palette,false);
        for(float z:{-b+.25f,b-.25f})
            side.Facing(flank,{z,h*.5f,-a-.115f},{.74f,h,.56f},paleGold);
    }
}

// Each ledge is a floor, not a decorative rim. The edge mouldings are
// segmented by the standard skin builder and follow the surviving slab.
void Deck(const Frame& f,float a,float b,float y,Palette p,bool terrace) {
    const U id=f.Solid({-a,y,-b},{a,y+.48f,b},terrace?p.stone:p.tile);
    for(int i=0;i<4;++i){
        const float width=2*(i&1?b:a),z=-(i&1?a:b);
        f.Turn(i).Facing(id,{0,y+.13f,z-.052f},{width+.34f,.37f,.42f},p.metal);
        if(terrace)
            f.Turn(i).Facing(id,{0,y+.79f,z+.23f},{width,.67f,.37f},p.tile);
    }
}

// Four independently carried piers and a clear sight line below the roof.
void Gallery(const Frame& f,float a,float b,float y,float h,Palette p) {
    const float size=std::clamp(.26f*std::min(a,b),.54f,.88f);
    for(int i=0;i<4;++i){
        auto q=f.Turn(i);
        const float x=(i&1?b:a)-size,z=-(i&1?a:b)+size;
        const float r=.5f*size;
        const U id=q.Solid({x-r,y,z-r},{x+r,y+h,z+r},p.stone);
        q.Facing(id,{x,y+.19f,z},{size+.26f,.38f,size+.26f},honey);
        q.Facing(id,{x,y+h-.29f,z},{size+.41f,.45f,size+.41f},p.metal);
        if(h>4.1f)
            q.Facing(id,{x,y+h*.5f,z-r},{size*.36f,h-.9f,.15f},p.tile);
    }
}

// A flared hip, two easing slopes and a gilded ridge. The ring differential
// also handles rectangular hipped courses. The projecting tips lean upward.
void Eaves(const Frame& f,float a,float b,float y,float rise,Palette p,bool doubleLip) {
    const float r=std::min(a,b);
    const float retreat=r*.86f;
    const float stub=std::clamp(r*.17f,.35f,.68f);
    const U lower=f.Solid({-a+.14f,y,-b+.14f},{a-.14f,y+.22f,b-.14f},p.tile);
    f.Course(lower,y,.22f,a,b,a-.074f,b-.074f,.46f,p.enamel);
    for(int k=0;k<4;++k){
        const Frame q=f.Turn(k);
        const float x=(k&1?b:a)-.12f,z=-(k&1?a:b)+.12f;
        q.Facing(lower,{x,y+.45f,z},{.53f,1.49f,.74f},p.metal,-.44f);
        f.plan.detail.back().profile={-1.27f,.28f,-.91f};
    }
    y+=.22f;
    const float split=doubleLip?.54f:.47f;
    const float u=a-retreat*split,v=b-retreat*split;
    const float mid=y+rise*.265f;
    const float x=a-retreat,z=b-retreat;
    const U low=f.Solid({-u,y,-v},{u,mid,v},p.tile);
    f.Course(low,y,mid-y,a-.074f,b-.074f,u,v,stub,p.tile);
    if(doubleLip){
        f.Course(low,mid-.22f,.22f,u+.39f,v+.39f,u+.42f,v+.42f,.52f,p.enamel);
    }
    const U upper=f.Solid({-x,mid,-z},{x,y+rise,z},p.tile);
    const float protrude=doubleLip?.42f:0.f;
    f.Course(upper,mid,y+rise-mid,u+protrude,v+protrude,x,z,stub,Glaze(p.tile,1.04f));
    f.Facing(upper,{0,y+rise+.097f,0},{2*x+.44f,.43f,2*z+.44f},p.metal);
    if(std::abs(a-b)<1.75f)
        f.Facing(upper,{0,y+rise+.52f,0},{.54f,.96f,.54f},gold,.78539816f);
}

// A pierced lantern or an enclosed room can carry this low bell crown.
// The central support narrows towards the top, with a separate gold neck.
void Bell(const Frame& f,float r,float y,float h,Material tile,Material trim) {
    const auto course=[&](float bottom,float top,float span,Material m){
        const float core=.627f*std::min(bottom,top);
        const U id=f.Solid({-core,y,-core},{core,y+span,core},m);
        f.Ring(id,y,span,bottom,top,m);
        y+=span;
        return id;
    };
    course(.86f*r,r,.25f*h,tile);
    course(r,.78f*r,.33f*h,tile);
    course(.78f*r,.27f*r,.29f*h,tile);
    const U id=course(.27f*r,.087f*r,.13f*h,trim);
    f.Facing(id,{0,y+.29f,0},{.25f,.73f,.25f},gold);
}

// The street corner turns out onto an open, round-ended gallery. A short
// passage ties its cap into the main side wall. The centre stays accessible.
void Rotunda(const Frame& f,float r,float y,Palette p) {
    Gallery(f,.78f*r,.78f*r,0,y,p);
    const float k=.648f*r;
    const U cap=f.Solid({-k,y,-k},{k,y+.66f,k},p.stone);
    f.Solid({-.418f*r,y,k},{.418f*r,y+.66f,r},p.stone);
    f.Ring(cap,y,.48f,r*.90f,r,p.stone);
    f.Ring(cap,y+.48f,.18f,r,r,p.metal);
    for(int j=0;j<5;++j){
        const float theta=(j-2)*quarterTurn*.44f;
        const float x=.81f*r*std::sin(theta),z=-.81f*r*std::cos(theta);
        f.Facing(cap,{x,y+.99f,z},{.285f,.69f,.285f},ivory);
    }
}

// Shorter wing leaves a recessed court on the street corner. Its
// fourth bearing wall belongs to the adjoining hall. All floors meet it.
void Wing(const Frame& f,float w,float d,float sign,int levels,float step,Palette p,U key) {
    const float lo=sign>0 ? -w : -w+wall;
    const float hi=sign>0 ? w-wall : w;
    const float edge=sign*(w-wall*.5f);
    const float h=levels*step;
    const U end=f.Solid({edge-wall*.5f,0,-d},{edge+wall*.5f,h,d},p.stone);
    const U front=f.Solid({lo,0,-d},{hi,h,-d+wall},ivory);
    const U back=f.Solid({lo,0,d-wall},{hi,h,d},p.stone);
    for(int i=1;i<levels;++i)
        f.Solid({lo,i*step-.25f,-d+wall},{hi,i*step,d-wall},floorStone);
    Bays(f,front,(lo+hi)*.5f,hi-lo,-d,h,levels,key,p,true);
    Bays(f.Turn(sign>0?1:3),end,0,2*d,-w,h,levels,key+1,p,false);
    for(int i=0;i<levels;++i)
        Arch(f.Turn(2),back,0,i*step+.90f,-d,std::min(w*.81f,1.21f),1.84f,false,p.metal,false);
    Deck(f,w,d+.31f,h,p,false);
    Eaves(f,w,d+.54f,h+.48f,std::min(w*.91f,3.65f),p,false);
}

// An upper reception room sets back into the terrace. On the open variant
// the four posts remain separately breakable and light passes between them.
void Upper(const Frame& f,float a,float b,float y,float height,Palette p,
           bool open,bool bell,bool gilt,U key) {
    if(open)Gallery(f,a,b,y,height,p);
    else{
        for(int i=0;i<4;++i){
            const Frame side=f.Turn(i);
            const float x=(i&1?b-wall:a),z=i&1?a:b;
            const U id=side.Solid({-x,y,-z},{x,y+height,-z+wall},ivory);
            const int n=x>4.4f?2:1;
            const int floors=height>5.65f?2:1;
            for(int k=0;k<floors;++k)for(int j=0;j<n;++j)
                Arch(side,id,n>1?(j-.5f)*x:0,y+height*k/floors+.86f,-z,
                     std::min(1.39f,1.07f*x/n),std::min(2.08f,.60f*height/floors),
                     ((key+i+k)%6u)==0,p.metal,i==0);
        }
        if(height>5.65f)
            f.Solid({-a+wall,y+.5f*height-.25f,-b+wall},
                    {a-wall,y+.5f*height,b-wall},floorStone);
    }
    y+=height;
    Deck(f,a+.32f,b+.32f,y,p,false);
    const float r=std::min(a,b);
    if(bell)Bell(f,r+.28f,y+.48f,r*1.16f,gilt?p.metal:p.tile,paleGold);
    else Eaves(f,a+.78f,b+.78f,y+.48f,std::min(4.4f,1.03f*r),p,key%3u==0u);
}
} // namespace

void Dwelling(Plan& plan,V base,float width,float depth,int doorSide,U seed,bool copper) {
    const U style=Fracture::Hash(seed^0x73ad12a5u);
    const U paint=Fracture::Hash(seed^0xba4781c9u);
    const Palette p=District(base,copper,paint);
    const U type=style&15u;
    const float sign=style&0x10000u ? 1.f : -1.f;
    const bool longLot=depth>width;
    const bool round=std::max(width,depth)>=13.5f && type<(p.ward==0?5u:3u);
    const bool wing=!round&&width>=13.5f&&depth>=12.5f&&type<(p.ward==2?12u:9u);
    const float radius=round?std::min({4.34f,.185f*std::max(width,depth),
                                             .362f*std::min(width,depth)}):0.f;
    const float reserve=wing ? width*(.32f+.023f*((style>>5)&3u)) : longLot?0:2*radius;
    const float a=(width-reserve)*.5f,b=depth*.5f-(longLot?radius:0);
    constexpr int heights[]={2,3,3,4,4,4,5,5,5,5,6,6,6,7,7,8};
    const int stories=std::max(wing?4:round?3:2,heights[(style>>8)&15u]);
    const float step=3.24f+.09f*((paint>>10)&7u);
    const float pitch=std::clamp(.95f+std::max(a,b)*.262f+.24f*stories,3.36f,5.35f);
    const Frame lot{plan,base,plan.SiteAt(Use::House,base),doorSide&3,pitch};
    const Frame main=lot.At(-sign*.5f*reserve,longLot?-radius:0);
    const bool terrace=stories>=3&&((style>>12)&7u)<(p.ward==0?6u:p.ward==1?4u:5u);
    const int lift=terrace ? (stories>=5&&((style>>15)&1u)?2:1) : 0;
    const int levels=stories-lift;
    const float h=levels*step;
    const float door=(int((style>>18)%3u)-1)*.125f*a;
    if(round){
        const auto side=lot.Turn(longLot?2:sign>0?1:3);
        const float offset=(std::min(width,depth)*.5f-radius)*.86f;
        Rotunda(side.At((paint&0x100u?1.f:-1.f)*offset,radius-.5f*std::max(width,depth)),
                radius,(levels-1)*step-.66f,p);
    }else if(wing){
        const float d=depth*(.242f+.025f*((style>>21)&7u));
        const float z=(style&0x01000000u?1.f:-1.f)*(depth*.5f-d);
        const int floors=std::max(1,levels-2-int((style>>26)&1u));
        Wing(lot.At(sign*a,z),reserve*.5f,d,sign,floors,step,p,paint>>12);
    }
    Shell(main,a,b,levels,step,door,p,paint>>5);
    Deck(main,a+.39f,b+.39f,h,p,terrace);
    if(!terrace){
        const float rise=std::clamp(std::min(a,b)*(.64f+.08f*((style>>24)&7u)),3.f,8.2f);
        Eaves(main,a+.92f,b+.92f,h+.48f,rise,p,p.ward==1||(style&0x40000u));
        return;
    }

    const bool bell=((paint>>12)&7u)<(p.ward==2?4u:p.ward==0?2u:1u);
    const bool open=lift==1&&((style>>19)&3u)!=0;
    const bool gilt=bell&&((paint>>18)&3u)==0;
    const Frame ridge=main.Turn(b>a?1:0);
    const float w=std::max(a,b),d=std::min(a,b);
    const float r=std::min(.74f*d,4.32f);
    const float x=bell?r:w*(.48f+.067f*((paint>>16)&3u));
    const float z=bell?r:d*(.55f+.065f*((paint>>21)&3u));
    const float dx=sign*(w-x)*(.43f+.10f*((style>>29)&3u));
    const float dz=(style&0x20000u?.57f:-.57f)*(d-z);
    Upper(ridge.At(dx,dz),x,z,h+.48f,step*lift,p,open,bell,gilt,style);
}
} // namespace CrownCity
