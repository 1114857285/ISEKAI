#include "FractureAssembly.h"
#include "Physics/PhysicsParallel.h"
#include "Physics/PhysicsLoadGraph.h"
#include <unordered_map>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <limits>
#include <map>
#include <memory_resource>
#include <tuple>

namespace Fracture {
namespace {
using U=std::uint32_t;
constexpr V up{0,1,0};
float Dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
V Cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
float Norm(V a){return std::sqrt(Dot(a,a));}
V Unit(V a,V alt=up){float n=Norm(a);return n>1.e-5f?a*(1.f/n):alt;}
V Turn(Q q,V p){V axis{q.x,q.y,q.z};return p+Cross(axis,Cross(axis,p)+p*q.w)*2.f;}
float Rand(U k){return (Hash(k)&65535u)*(1.f/65535.f);}
float Volume(V v){return v.x*v.y*v.z;}
float Density(Finish f){return f.density>0?f.density:2.42f;}
float Energy(const RigidPose& p){return .5f*p.mass*Dot(p.velocity,p.velocity)+p.rotationalEnergy;}
float Longest(V v){return std::max(v.x,std::max(v.y,v.z));}
float Clamp01(float x){return std::clamp(x,0.f,1.f);}
}

V Assembly::Centre(U i) const {
    const auto& t=tiles[tileOf[i]];
    const auto j=i-t.base;
    return t.lo+V{(j%t.n.x+.5f)*t.pitch.x,(j/(t.n.x*t.n.z)+.5f)*t.pitch.y,
                  ((j/t.n.x)%t.n.z+.5f)*t.pitch.z};
}
V Assembly::World(U i,const Component& c) const {
    return c.pose.at+Turn(c.pose.rotation,Centre(i)-c.pivot);
}
bool Assembly::Init(const Topology& t,const Skin& s) {
    total=t.total;tiles=t.tiles;finishes=s.solids;
    if(!total||finishes.size()!=tiles.size()||!physics.Init())return false;
    tileOf.resize(total);labels.resize(total);
    // Intra-tile neighbours are implicit. Only store the cross-tile contacts.
    adjacent.resize(total);
    for(const auto& tile:tiles)
        std::fill_n(tileOf.begin()+tile.base,tile.count,tile.source);
    parts.reserve(6144);palette.reserve(6144);ties.reserve(12288);
    byId.reserve(6144);bodyKeys.reserve(6144);snapshots.reserve(6144);
    canopyRadius.clear();
    for(const auto& leaf:s.facings){
        if(leaf.cell>=total)return false;
        if(leaf.surface.density>=.3f||!finishes[tileOf[leaf.cell]].Timber())continue;
        V d=leaf.centre-Centre(leaf.cell);
        auto& radius=canopyRadius[leaf.cell];
        radius=std::max(radius,std::sqrt(d.x*d.x+d.z*d.z)+.5f*std::max(Norm(leaf.x),Norm(leaf.z)));
    }
    for(const auto& b:t.bonds){
        if(b.a>=total||b.b>=total)return false;
        adjacent[b.a].push_back(b.b);adjacent[b.b].push_back(b.a);
    }
    experimental=PhysicsWorld::Switchable();
    if(experimental)BuildLoads(t);
    return Reset();
}
bool Assembly::Reset(bool newTrial){
    // AI_NAV_FRACTURE_PHYSICS_SWITCH: a restart after PhysicsWorld::Request
    // starts the other solver; it gets the current ground before the city.
    // For a new trial the caller installs pristine ground after the tiles,
    // in the same order as the initial assembly. Never seed from the crater.
    if(newTrial){
        if(!physics.Init(true))return false;
    }else if(physics.Mode()!=PhysicsWorld::Requested()){
        if(!physics.Init())return false;
        if(!groundSurface.heights.empty()&&!physics.Terrain(groundSurface,0,0,groundSurface.nx,groundSurface.nz))return false;
    }
    physics.Clear();air.reset();
    cuts.clear();cutOf.clear();cutTurn=0;++cutRevision;
    lessons.clear();awaited.clear();
    changed=true;nextId=firstRigid;elapsed=0;
    pulseTicks=lastActive=lastRate=relief=0;pile=false;
    frameClock={};nextRate=1;
    displayed.clear();
    owners.assign(total+tiles.size(),0);stale.assign((owners.size()>>16)+1,~0ull);
    palette.assign(1,{});parts.clear();parts.resize(1);
    sources.assign(1,{});sourceDirty.clear();sourcesReset=true;
    restBits.clear();restQueue.clear();restWait=0;restCount=0;++restEpoch;
    if(experimental)ResetLoads();
    buryWait=0;buried=0;guests=0;
    byId.clear();freeSlots.clear();birth.clear();inbox.clear();contacts.clear();departures.clear();
    waterTrack=0;waterBreak={};
    material=liveCells=chipCount=largest=dirty=peakActive=landings=splits=0;
    fines.clear();drifted=0;fineMass=fineEnergy=0;buriedCells=0;warnings=0;
    nextTie=1;failedTies=steps=lastReport=until=tensionCracks=shearCracks=crushedJoints=0;
    ties.clear();
    PhysicsWorld::AddGroup city(physics);
    for(const auto& t:tiles)if(!physics.Add(t.source+1,{{t.lo,t.hi}},t.lo,{t.lo},false))return false;
    return true;
}
bool Assembly::Terrain(const Heightfield& h,U x0,U z0,U x1,U z1,const SoilState* soil) {
    if(!physics.Terrain(h,x0,z0,x1,z1))return false;
    if(!x0&&!z0&&x1==h.nx&&z1==h.nz)groundSurface=h;
    else{
        if(groundSurface.heights.size()!=h.heights.size())return false;
        for(U z=z0;z<z1;++z){
            const auto i=z*h.nx+x0;
            std::copy_n(h.heights.data()+i,x1-x0,groundSurface.heights.data()+i);
        }
    }
    if(experimental)GroundLoads(h,soil);
    for(size_t i=0;i<ties.size();){
        const auto& t=ties[i];
        if(t.b==earth&&groundSurface.Sample(t.point.x,t.point.z)<t.point.y-.09f){
            physics.Disconnect(t.id);
            ties[i]=ties.back();ties.pop_back();
            until=steps+180;
        }else ++i;
    }
    return true;
}
bool Assembly::Rebuild(U tile) {
    const auto& t=tiles[tile];
    work.clear();boxes.clear();
    for(U j=0;j<t.count;++j)if(!owners[t.base+j])work.push_back(j);
    physics.Erase(tile+1);
    if(work.empty())return true;
    Brick::Compound({t.lo,t.hi},t.n,work,boxes);
    return physics.Add(tile+1,boxes,t.lo,{t.lo},false,{},0,.74f,BladeOf(tile));
}
// How far p is beyond the face of a cut (above the blade, outside the hole), and which way out is.
static float Beyond(const CutFace& c,V p,V& out){
    const V d=p-c.at;
    if(c.hole<=0){out=c.normal;return Dot(d,c.normal);}
    const V q=d-c.normal*Dot(d,c.normal);
    const float far_=std::max(.001f,Norm(q));
    out=q*(1.f/far_);
    return far_-c.hole;
}
void Assembly::Cut(const Impact& h){
    cutOf.resize(tiles.size(),0);
    const U k=cutTurn++%mostCuts;
    if(k<cuts.size())for(auto& c:cutOf)if(c){       // its place is taken: forget the old one
        U left=0,at=0;
        for(U m=c;m;m>>=7)if((m&127u)!=k+1u){left|=(m&127u)<<at;at+=7;}
        c=left;
    }
    if(k>=cuts.size())cuts.emplace_back();
    CutFace face{h.travel,h.contact,.1f,cutTurn,h.hole,h.length};
    // Also those that it only just misses: the lattice above ends in steps that
    // reach half a cell through the plane and would catch on their sides.
    float widest=0;
    for(int pass=0;pass<2;++pass)for(U t=0;t<U(tiles.size());++t){
        const auto& q=tiles[t];
        if(q.unused!=h.struck||q.mask)continue;
        const V mid=(q.lo+q.hi)*.5f,half=(q.hi-q.lo)*.5f;
        const auto across=[&](V s){return face.hole>0?Norm(s):std::abs(face.normal.x)*s.x+std::abs(face.normal.y)*s.y+std::abs(face.normal.z)*s.z;};
        const float cell=across(q.pitch);
        V out;
        if(std::abs(Beyond(face,mid,out))>across(half)+.02f+.5f*widest)continue;
        if(face.hole<=0&&face.length>0&&Norm(mid-face.at)>face.length+Norm(half))continue;   // past the end of the blade
        if(!pass){if(cell<4)widest=std::max(widest,cell);continue;}
        cutOf[t]=((cutOf[t]<<7)&0xfffffffu)|(k+1u);
        face.half=std::max(face.half,.5f*cell+.03f);
    }
    cuts[k]=face;++cutRevision;
    if(h.hole>0){
        // Rubble that lies in it goes as well.
        std::vector<U> gone;
        for(const auto& entry:byId){
            const auto& c=parts[entry.second];
            const float along=Dot(c.pose.com-face.at,face.normal);
            V out;
            if(Beyond(face,c.pose.com,out)+.3f*Norm(c.bounds.Span())<0&&(Norm(face.normal)<.5f||(along>0&&along<face.length)))gone.push_back(entry.second);
        }
        if(!gone.empty())Return(gone);
        if(Norm(face.normal)<.5f)return;
    }
    // What the blade grinds out of the joint comes out of the walls with it.
    std::vector<U> along;
    V middle{};
    for(U t=0;t<U(tiles.size());++t)if((cutOf[t]&127u)==k+1u){
        const auto& q=tiles[t];
        const float cell=std::abs(face.normal.x)*q.pitch.x+std::abs(face.normal.y)*q.pitch.y+std::abs(face.normal.z)*q.pitch.z;
        for(U j=0;j<q.count;++j){
            const U i=q.base+j;
            V out;
            if(owners[i]||std::abs(Beyond(face,Centre(i),out))>.5f*(face.hole>0?Longest(q.pitch):cell))continue;
            along.push_back(i);middle=middle+Centre(i);
        }
    }
    if(along.empty())return;
    middle=middle*(1.f/float(along.size()));
    const size_t stride=1+along.size()/48;
    for(size_t j=0;j<along.size();j+=stride){
        const U i=along[j],seed=Hash(i+0x51ceu*cutTurn);
        const auto& finish=finishes[tileOf[i]];
        const V c=Centre(i);
        V side;
        const float beyond=Beyond(face,c,side);
        const V on=c-side*beyond;
        const V out=face.hole>0?Unit(face.normal*1.6f-side,{}):Unit(on-middle,{});
        const float size=std::cbrt(Volume(tiles[tileOf[i]].pitch));
        fines.push_back(DustCloud(on+out*(.6f*size),std::clamp(.55f*size*(.7f+.6f*Rand(seed+8u)),.3f,1.6f),
            out*(1.5f+2.5f*Rand(seed+4u)),seed,finish.Timber()?3u:finish.stone>1.5f?1u:0u));
    }
}
U Assembly::Slot(U id) const {
    auto it=byId.find(id);
    return it==byId.end()?0u:it->second;
}
bool Assembly::Cast(V from,V unit,V half,float& distance,V& normal,U& id,float minMass) const {
    if(byId.empty()||distance<=.0001f||Dot(unit,unit)<.99f)return false;
    float d=distance;
    U found=0;V n{};
    if(!physics.Trace(from,unit,distance,half,found,d,n,minMass)||!Slot(found)||d<0||d>distance)return false;
    distance=d;normal=n;id=found;
    return true;
}
void Assembly::Push(V from,V unit,V half,float distance,float speed){
    V normal{};
    U id=0;
    if(speed<.5f||!Cast(from,unit,half,distance,normal,id,1.f)||normal.y>.6f)return;
    const auto& body=parts[Slot(id)].pose;
    const V dir=Unit(unit+V{0,.18f,0},unit);
    const float closing=std::clamp(speed-Dot(body.velocity,dir),0.f,42.f);
    if(closing<=0)return;
    const V centre=from+unit*distance;
    const V contact=Max(centre-half,Min(centre+half,body.com));
    const float mass=body.mass/(1.f+body.mass/2600.f);
    physics.Load(id,dir*(mass*closing*.62f/.035f),contact,.035f);
}
void Assembly::Unrest(U slot){
    const U word=slot>>5,bit=1u<<(slot&31u);
    if(word<restBits.size()&&(restBits[word]&bit)){restBits[word]&=~bit;--restCount;++restEpoch;}
}
bool Assembly::Drifted(U slot) const{
    const U word=slot>>5;
    if(word>=restBits.size()||!(restBits[word]&(1u<<(slot&31u))))return false;
    const auto& c=parts[slot];
    const V d=c.pose.at-c.bakedAt;
    const auto& a=c.pose.rotation;const auto& b=c.bakedTurn;
    // 8 cm or about 0.6 degrees: the mid and far texels are 0.4-1.7 m wide.
    return d.x*d.x+d.y*d.y+d.z*d.z>.0064f||std::abs(a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w)<.99998f;
}
void Assembly::Settle(float seconds){
    if(restQueue.empty()){restWait=0;return;}
    restWait+=seconds;
    if(restWait<restBatch)return;
    restWait=0;
    bool joined=false;
    for(U slot:restQueue){
        auto& c=parts[slot];
        if(!c.queued)continue;   // moved, freed or reused since it was queued
        c.queued=false;
        if(!c.generation||c.still<restAfter)continue;
        const U word=slot>>5,bit=1u<<(slot&31u);
        if(restBits.size()<=word)restBits.resize(word+1,0u);
        if(!(restBits[word]&bit)){restBits[word]|=bit;++restCount;joined=true;c.bakedAt=c.pose.at;c.bakedTurn=c.pose.rotation;}
    }
    restQueue.clear();
    if(joined)++restEpoch;
}
#include "FractureWater.inl"
void Assembly::Flow(FlowSampler sample,void* user,float seconds,WaterEntry entry,PlaneSampler plane){
    if(!sample||!(seconds>0))return;
    const bool floats=plane&&physics.Floats();
    // Lanes work out what the water does to each body, in lists of their own;
    // then the solver and the splashes get them in the order of the slots.
    flowLanes.resize(Phys::LanesFor(parts.size(),256));
    for(auto& l:flowLanes){l.pushes.clear();l.splashes.clear();l.rides.clear();}
    Phys::Parallel(parts.size(),256,[&](size_t lane,size_t first,size_t last){
    auto& own=flowLanes[lane];
    for(size_t slot=std::max<size_t>(1,first);slot<last;++slot){
        auto& c=parts[slot];
        if(!c.generation)continue;
        // Arm only after observing dry clearance. New fracture children
        // below the surface must not repeatedly re-emit the parent's slam.
        if(entry&&c.volume>.03f){
            const WaterExtent extent(c);
            V foot=extent.centre;foot.y-=extent.box.y;
            float level=0.f;V velocity{};
            const bool wet=sample(user,foot,level,velocity);
            if(c.waterContact.Cross(wet,foot.y,level,-c.pose.velocity.y,extent.box.y)){
                const float area=std::min(extent.projected.y,c.volume/std::max(.01f,extent.box.y));
                const auto s=Phys::Water::Strike::Slam(area,c.volume,c.pose.mass,-c.pose.velocity.y);
                if(s.impulse>0.f){
                    foot.y=level;
                    own.splashes.push_back({foot,c.pose.velocity,s.radius,s.speed});
                    own.pushes.push_back({c.generation,{0,s.impulse/.04f,0},c.pose.com,.04f});
                }
            }
        }
        // AI_NAV_PHYSICS_AFLOAT: only where the water is; the solver does the rest.
        if(floats&&c.volume>0){
            const WaterExtent extent(c);
            Phys::Afloat f;V flow{},slope{};
            if(plane(user,c.pose.com,f.level,flow,slope)&&f.level>extent.centre.y-extent.box.y-.2f){
                const auto& q=c.pose.rotation;
                const V half=c.bounds.Span()*.5f,off=Turn({-q.x,-q.y,-q.z,q.w},extent.centre-c.pose.com);
                f.id=c.generation;f.volume=c.volume;f.drag=c.hydraulic?0.f:1.2f;
                f.flow[0]=flow.x;f.flow[1]=flow.z;f.slope[0]=slope.x;f.slope[1]=slope.z;
                f.half[0]=half.x;f.half[1]=half.y;f.half[2]=half.z;
                f.offset[0]=off.x;f.offset[1]=off.y;f.offset[2]=off.z;
                own.rides.push_back(f);
            }
        }
        if(c.hydraulic){Drift(c,sample,user,seconds,own.pushes,floats);continue;}
        if(floats)continue;
        float surface=0;V flow{};
        if(!sample(user,c.pose.com,surface,flow))continue;
        // A body about a cube of its own volume: the submerged share of its
        // height sets the buoyant volume and the frontal area.
        const float side=std::cbrt(std::max(.001f,c.volume));
        const float wet=std::clamp((surface-(c.pose.com.y-.5f*side))/side,0.f,1.f);
        if(wet<=0)continue;
        V rel=flow-c.pose.velocity;rel.y=0;
        const float speed=Norm(rel);
        // Water at 1 t/m^3 gives kN directly: drag 0.5 rho Cd A |v| v (Cd 1.2,
        // a blunt block), buoyancy rho g V. Never more than lifts the body.
        const V drag=rel*Phys::WaterLoad::DragGain(speed,side*side*wet,c.pose.mass,seconds);
        const float lift=std::min(standardGravity*c.volume*wet,.95f*standardGravity*c.pose.mass);
        own.pushes.push_back({c.generation,drag+V{0,lift,0},c.pose.com,seconds});
    }
    });
    for(const auto& l:flowLanes){
        for(const auto& s:l.splashes)entry(user,s.foot,s.velocity,s.radius,s.speed);
        physics.LoadMany(l.pushes.data(),l.pushes.size());
    }
    if(floats){
        auto& all=flowLanes[0].rides;
        for(size_t k=1;k<flowLanes.size();++k)all.insert(all.end(),flowLanes[k].rides.begin(),flowLanes[k].rides.end());
        if(!all.empty())physics.Float(all.data(),all.size());
    }
}
void Assembly::Wade(FlowSampler sample,void* user,V eye,size_t limit,std::vector<Wader>& out)const{
    out.clear();
    if(!sample)return;
    std::vector<std::vector<Wader>> found(Phys::LanesFor(parts.size(),512));
    Phys::Parallel(parts.size(),512,[&](size_t lane,size_t first,size_t last){
    for(size_t slot=std::max<size_t>(1,first);slot<last;++slot){
        const auto& c=parts[slot];
        if(!c.generation||!c.pose.active||c.volume<.03f)continue;
        const float speed=Norm(c.pose.velocity);
        if(speed<.3f)continue;
        const WaterExtent extent(c);
        const float away=std::max(4.f,Norm(extent.centre-eye));
        if(away>140.f)continue;
        V foot=extent.centre;foot.y-=extent.box.y;
        // Half a second ahead: the particles have to be there first.
        const float sink=std::max(0.f,-c.pose.velocity.y);
        V low=foot;low.y-=.5f*sink+1.25f;
        float level=0;V flow{};
        if(!sample(user,low,level,flow)||low.y>level||extent.centre.y+extent.box.y<level-1.f)continue;
        // A cluster fills only a part of its box. Shrink the box to its volume.
        const V half=c.bounds.Span()*.5f;
        const float full=std::max(1.e-4f,8*half.x*half.y*half.z),fit=std::clamp(std::cbrt(c.volume/full),.35f,1.f);
        found[lane].push_back({extent.centre,half*fit,c.pose.rotation,c.pose.velocity,c.pose.angular,std::cbrt(c.volume)*(1.f+speed)/away});
    }
    });
    for(const auto& l:found)out.insert(out.end(),l.begin(),l.end());
    const size_t n=std::min(limit,out.size());
    std::partial_sort(out.begin(),out.begin()+n,out.end(),[](const Wader& a,const Wader& b){return a.weight>b.weight;});
    out.resize(n);
}
#include "FractureLoads.inl"
// Take bodies out of the world: their joints first (ResolveJoints requires both
// ends of every tie on a live body; 2026-12-20: burying welded rubble without
// this failed the whole fracture world), then their cells as earth. One pass
// over the ties for all of them.
void Assembly::Return(const std::vector<U>& slots){
    if(slots.empty())return;
    std::vector<unsigned char> goes(parts.size(),0);
    for(U slot:slots)goes[slot]=1;
    const auto leaves=[&](U cell){const U o=owners[cell];return o<goes.size()&&goes[o];};
    for(size_t k=0;k<ties.size();){
        const auto& j=ties[k];
        if(leaves(j.a)||(j.b!=earth&&leaves(j.b))){
            if(j.id)physics.Disconnect(j.id);
            ties[k]=ties.back();ties.pop_back();
        }else ++k;
    }
    for(U slot:slots){
        if(!goes[slot])continue;
        goes[slot]=0;
        for(U i:parts[slot].cells)Own(i,earth);
        buriedCells+=U(parts[slot].cells.size());   // Free takes them off liveCells
        Free(slot);
        ++buried;
    }
    changed=true;
}
#include "FractureForesee.inl"
// A body qualifies when it has rested 12 s, holds at most 40 m^3, lies on
// the ground (not on a roof or another pile's top), and is over 120 m from
// the eye, so nobody sees a block turn into a bump. Its cells become earth
// (the renderer drops them, as for powder) and the body is freed. A pass every
// half second: each re-uploads the owner table.
void Assembly::Bury(V eye,float seconds,std::vector<Burial>& out){
    out.clear();
    // On unless DX12_CROWN_RUIN=0. Burying welded rubble once failed the
    // physics step (2026-12-20: its cells were missing from the ledger and its
    // ties left dangling); both fixed, and the step now recovers from such faults.
    static const bool enabled=[]{char* v=nullptr;size_t n=0;
        const bool off=_dupenv_s(&v,&n,"DX12_CROWN_RUIN")==0&&v&&v[0]=='0';std::free(v);return !off;}();
    if(!enabled)return;
    buryWait+=seconds;
    if(buryWait<.5f||groundSurface.heights.empty())return;
    buryWait=0;
    constexpr float settled=12.f,largest=40.f,porosity=.38f;
    static const float far=[]{char* v=nullptr;size_t n=0;float f=120.f;   // test override: DX12_CROWN_BURY_FAR
        if(_dupenv_s(&v,&n,"DX12_CROWN_BURY_FAR")==0&&v)f=float(std::atof(v));std::free(v);return f;}();
    U why[4]{};
    constexpr size_t most=192;     // in one pass: a quarter of the city lies down in seconds
    std::vector<U> going;
    const auto bury=[&](U slot,bool deposit){
        const auto& c=parts[slot];
        const float side=std::cbrt(std::max(c.volume,.001f));
        // A body the soil already covers occupies space the heightfield
        // counts as soil: adding its volume again lifted the ground by
        // metres under its neighbours (2026-12-21, a 7.35 m deep contact
        // right after 32 such burials). Only rubble on the ground deposits.
        if(deposit)out.push_back({c.pose.com,.5f*side,.5f*side,c.volume/(1.f-porosity)});
        going.push_back(slot);
    };
    // AI_NAV_FRACTURE_UNDERGROUND: a body the soil has since covered whole
    // (every cell under the ground) goes back at once, near or far, resting
    // or not: nobody can see it, and the solver cannot lift it out.
    U covered=0;
    static const bool underground=[]{char* v=nullptr;size_t n=0;
        const bool off=_dupenv_s(&v,&n,"DX12_CROWN_UNDERGROUND")==0&&v&&v[0]=='0';std::free(v);return !off;}();
    for(U slot=1;underground&&slot<parts.size()&&going.size()<most;++slot){
        const auto& c=parts[slot];
        if(!c.generation||c.cells.empty())continue;
        bool under=true;
        for(U i:c.cells){
            const V w=World(i,c);
            if(w.y+.5f*tiles[tileOf[i]].pitch.y>=groundSurface.Sample(w.x,w.z)-.25f){under=false;break;}
        }
        if(under){bury(slot,false);++covered;}
    }
    Return(going);going.clear();
    // Writing settled rubble back is a visible change still under test:
    // only the test build (DX12_TEST_BUILD=1) does it. The two fixes above
    // (cells left in the ground, bodies the soil covers) apply to both.
    static const bool testBuild=[]{char* v=nullptr;size_t n=0;
        const bool on=_dupenv_s(&v,&n,"DX12_TEST_BUILD")==0&&v&&v[0]=='1';std::free(v);return on;}();
    for(U word=0;testBuild&&word<restBits.size()&&going.size()<most;++word){
        U bits=restBits[word];
        while(bits&&going.size()<most){
            U low=0;while(!(bits&(1u<<low)))++low;
            const U slot=word*32+low;bits&=bits-1;
            if(slot>=parts.size())break;
            auto& c=parts[slot];
            if(!c.generation||c.cells.empty())continue;
            if(c.still<settled){++why[0];continue;}
            if(c.volume>largest){++why[1];continue;}
            const V d=c.pose.com-eye;
            if(d.x*d.x+d.z*d.z<far*far){++why[2];continue;}
            const float side=std::cbrt(std::max(c.volume,.001f));
            if(c.pose.com.y-.5f*side>groundSurface.Sample(c.pose.com.x,c.pose.com.z)+1.5f){++why[3];continue;}
            bury(slot,true);
        }
    }
    Return(going);
    static U passes=0;
    if((++passes%20)==0||!out.empty())
        std::printf("[Ruin] pass=%u resting=%u buried=%zu (covered by soil %u, underground cells so far %u) skipped: young=%u large=%u near=%u raised=%u\n",
                    passes,restCount,out.size(),covered,undergroundCells,why[0],why[1],why[2],why[3]);
}
void Assembly::Free(U slot) {
    auto& c=parts[slot];
    Unrest(slot);
    physics.Erase(c.generation);
    byId.erase(c.generation);
    liveCells-=U(c.cells.size());
    freeSlots.push_back(slot);
    c={};palette[slot]={};
    NoteSource(slot);
}
void Assembly::NoteSource(U slot){
    if(!physics.OnGpu())return;
    if(sources.size()<palette.size())sources.resize(palette.size());
    auto& s=sources[slot];
    s={};
    const auto& c=parts[slot];
    PhysicsWorld::BodySource b;
    if(c.generation&&physics.Source(c.generation,b)){
        // DisplayPose: local = Turn(conj(q), at-com) - pivot, and the palette
        // offset is com + Turn(q, local).
        const V local=b.toPivot-c.pivot;
        const auto& p=palette[slot];
        s={b.slot,c.generation,b.serial,(b.moving?1u:0u)|(b.added.active?2u:0u),
           {local.x,local.y,local.z,0},{p.q.x,p.q.y,p.q.z,p.q.w},{b.added.com.x,b.added.com.y,b.added.com.z,0},
           {p.offset.x,p.offset.y,p.offset.z,0}};
    }
    if(!sourcesReset)sourceDirty.push_back(slot);
}
void Assembly::DebugPose(U slot) const{
    if(slot>=parts.size())return;
    const auto& c=parts[slot];
    const auto& p=palette[slot];
    RigidPose now{};
    const bool read=c.generation&&physics.Read(c.generation,now);
    const auto& s=slot<sources.size()?sources[slot]:PoseSource{};
    std::printf("[FracturePose] slot=%u id=%u cells=%zu gpu=%u serial=%u flags=%u active=%d/%d palette=%.3f,%.3f,%.3f pose.at=%.3f,%.3f,%.3f com=%.3f,%.3f,%.3f read=%d at=%.3f,%.3f,%.3f active=%d\n",
        slot,c.generation,c.cells.size(),s.slot,s.serial,s.flags,int(c.pose.active),int(c.before.active),
        p.offset.x,p.offset.y,p.offset.z,c.pose.at.x,c.pose.at.y,c.pose.at.z,c.pose.com.x,c.pose.com.y,c.pose.com.z,
        int(read),now.at.x,now.at.y,now.at.z,int(now.active));
}
float Assembly::DisplayBlend() const{
    if(!lastRate||byId.empty())return 1.f;
    return Clamp01(float(elapsed/(lastRate*Dynamics::tick)));
}
void Assembly::UpdateTransform(U slot) {
    const auto& c=parts[slot];
    palette[slot]={c.pose.rotation,c.pose.at-Turn(c.pose.rotation,c.pivot),c.generation};
}

// Only the draw upload is interpolated. Fracture queries and collision
// keep the latest solved transform. Rotate about the moving centre of mass,
// which can be far from the authored pivot of an asymmetric component.
const std::vector<Assembly::Transform>& Assembly::DisplayPose(){
    if(!lastRate||byId.empty())return palette;
    const float t=Clamp01(float(elapsed/(lastRate*Dynamics::tick)));
    if(t>=1.f)return palette;
    displayed=palette;
    for(U i=1;i<parts.size();++i){
        const auto& c=parts[i];
        if(!c.generation||!c.pose.active)continue;
        const auto& a=c.before.rotation;
        const auto& b=c.pose.rotation;
        const float x=1.f-t,y=(a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w<0)?-t:t;
        Q q{a.x*x+b.x*y,a.y*x+b.y*y,a.z*x+b.z*y,a.w*x+b.w*y};
        const float n=1.f/std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
        q={q.x*n,q.y*n,q.z*n,q.w*n};
        const V local=Turn({-b.x,-b.y,-b.z,b.w},c.pose.at-c.pose.com)-c.pivot;
        displayed[i]={q,c.before.com*x+c.pose.com*t+Turn(q,local),c.generation};
    }
    return displayed;
}

// The field is an instantaneous snapshot of the unbroken scene, produced
// by the same compute dispatch that chose the newly fractured material.
float Assembly::Exposure(V offset) const {
    return PressureField{wave,waveReach}.Sample(offset);
}
Assembly::Pulse Assembly::Spherical(const std::vector<U>& cells,V pivot,const RigidPose& pose,const KickSource& src) const {
    Pulse load{};
    const auto q=pose.rotation;
    const V source=pivot+Turn({-q.x,-q.y,-q.z,q.w},src.point-pose.at);
    V sum{};
    float nearest=src.reach;
    for(const auto i:cells){
        const auto& t=tiles[tileOf[i]];
        const V r=Centre(i)-source;
        const float dist=Norm(r);
        if(dist>=src.reach)continue;
        const V s=t.pitch;
        const V n=Unit(r,up);
        const V d=Turn(q,r);
        const auto nrow=t.n.x*t.n.z;
        const U l=i-t.base;
        auto outer=[&](float component,U j,U size,U stride){
            if(component>0?j==0:j+1==size)return true;
            const U k=component>0?i-stride:i+stride;
            return !std::binary_search(cells.begin(),cells.end(),k);
        };
        float area=0;
        if(outer(n.x,l%t.n.x,t.n.x,1))area+=std::abs(n.x)*s.y*s.z;
        if(outer(n.y,l/nrow,t.n.y,nrow))area+=std::abs(n.y)*s.x*s.z;
        if(outer(n.z,(l/t.n.x)%t.n.z,t.n.z,t.n.x))area+=std::abs(n.z)*s.x*s.y;
        if(finishes[t.source].Timber()){
            const auto it=canopyRadius.find(i);
            if(it!=canopyRadius.end())area+=.20f*it->second*s.y*std::sqrt(n.x*n.x+n.z*n.z);
        }
        if(!(area>0))continue;
        // Each loaded face has its own radial direction. Contributions
        // across a wide wall may cancel. They never turn into a launch
        // velocity applied to the entire height of the tower.
        const float exposed=area*Exposure(d);
        if(exposed<1.e-6f)continue;
        sum=sum+n*exposed;
        load.area+=exposed;
        nearest=std::min(nearest,dist);
    }
    if(load.area<=.00001f)return {};
    // All radial lines of action go through the origin, so this is also
    // the exact moment of their resultant about the rigid body's COM.
    load.at=src.point;
    load.seconds=std::min(.068f,.023f+.00087f*src.reach);
    load.delay=std::min(.092f,nearest*.00118f);
    const float incident=(26.f+3.9f*src.reach);
    const float finite=1.f+incident*load.area/(47.f*std::max(.001f,pose.mass));
    load.force=Turn(q,sum)*(incident/(finite*load.seconds));
    return load;
}

// Integrate a finite pressure pulse over the loaded faces in the piece's
// current frame. Result is force (kN), centre of pressure (m) and time (s).
// The incoming pressure is independent of mass. Impulse and torque go to
// Jolt, which uses the actual mass distribution and inertia of the compound.
Assembly::Pulse Assembly::Pressure(const std::vector<U>& cells,V pivot,const RigidPose& pose,const KickSource& src) const {
    Pulse result{};
    if(cells.empty()||src.reach<=0.f)return result;
    if(src.radial)return Spherical(cells,pivot,pose,src);
    const float reach=src.reach;
    const auto rotation=pose.rotation;
    const auto inv=Q{-rotation.x,-rotation.y,-rotation.z,rotation.w};
    const V travel=Unit(src.direction,src.normal*-1.f);
    const V delta=pose.at-src.point;
    V normal=Unit(V{travel.x,0,travel.z},Unit(V{delta.x,0,delta.z},{1,0,0}));
    if(src.collision)normal=travel;
    else if(src.direct){
        const auto& tile=tiles[tileOf[cells.front()]];
        const auto s=tile.hi-tile.lo;
        auto axis=Turn(rotation,s.x<std::min(s.y,s.z)?V{1,0,0}:s.z<s.y?V{0,0,1}:up);
        const V radial=Unit(delta-travel*(.21f*reach),src.normal);
        if(Dot(axis,radial)<0)axis=axis*-1.f;
        normal=Unit(axis*.8f+radial*.46f+up*.052f,axis);
    }else normal=Unit(normal+up*std::clamp(travel.y,-.19f,.14f),normal);
    if(!src.collision&&travel.y<-.88f)normal=Unit(V{delta.x,reach*.38f,delta.z});
    // Integrate the union of the exposed surface on the plane normal to
    // the incident wave. Each ray contributes once, at the first solid.
    // A hollow shaft must not collect two loads on opposite walls or an
    // additional load at every floor joint. Keep holes in the projection.
    const V local=Unit(Turn(inv,normal));
    const V u=Unit(Cross(local,std::abs(local.y)<.95f?up:V{1,0,0}));
    const V v=Cross(local,u);
    auto absolute=[](V a){return V{std::fabs(a.x),std::fabs(a.y),std::fabs(a.z)};};
    const V au=absolute(u),av=absolute(v);
    float x0=1.e8f,y0=x0,x1=-x0,y1=-y0;
    for(U i:cells){
        const auto half=tiles[tileOf[i]].pitch*.5f;
        const V p=Centre(i)-pivot;
        const float x=Dot(u,p),y=Dot(v,p),a=Dot(au,half),b=Dot(av,half);
        x0=std::min(x0,x-a);y0=std::min(y0,y-b);
        x1=std::max(x1,x+a);y1=std::max(y1,y+b);
    }
    const int nx=std::clamp(int(std::ceil((x1-x0)*3.f)),6,192);
    const int ny=std::clamp(int(std::ceil((y1-y0)*3.f)),6,192);
    const float dx=(x1-x0)/nx,dy=(y1-y0)/ny;
    if(dx<.0001f||dy<.0001f)return result;
    std::vector<float> depth(nx*ny,1.e8f);
    auto recip=[](float d){return std::abs(d)<1.e-7f?1.e8f:1.f/d;};
    const V slope{recip(local.x),recip(local.y),recip(local.z)};
    auto times=[&](V p){return V{p.x*slope.x,p.y*slope.y,p.z*slope.z};};
    for(U i:cells){
        const V half=tiles[tileOf[i]].pitch*.5f;
        const V p=Centre(i)-pivot;
        const float x=Dot(u,p)-x0,y=Dot(v,p)-y0,a=Dot(au,half),b=Dot(av,half);
        const int endX=std::min(nx-1,int((x+a)/dx)),endY=std::min(ny-1,int((y+b)/dy));
        for(int iy=std::max(0,int((y-b)/dy));iy<=endY;iy++){
            const V row=p-v*(y0+(iy+.5f)*dy);
            for(int ix=std::max(0,int((x-a)/dx));ix<=endX;ix++){
                const V beam=row-u*(x0+(ix+.5f)*dx);
                const auto start=times(beam-half),end=times(beam+half);
                const auto enter=Longest(Min(start,end));
                const auto leave=Max(start,end);
                if(enter<=std::min({leave.x,leave.y,leave.z})){
                    auto& z=depth[iy*nx+ix];
                    z=std::min(z,enter);
                }
            }
        }
    }
    V centre{};
    float integrated=0;
    for(int iy=0;iy<ny;++iy)for(int ix=0;ix<nx;++ix){
        const float z=depth[iy*nx+ix];
        if(z>=1.e8f)continue;
        const V r=u*(x0+(ix+.5f)*dx)+v*(y0+(iy+.5f)*dy)+local*z;
        const V d=Turn(rotation,r)+delta;
        float w=dx*dy/(1.f+Dot(d,d)/(reach*reach*1.3f));
        if(!src.direct&&!src.collision)w*=Clamp01(2.2f-Norm(d)/reach);
        integrated+=w;
        centre=centre+r*w;
    }
    if(integrated<.001f)return result;
    result.area=integrated;
    result.at=pose.at+Turn(rotation,centre*(1.f/integrated));
    result.seconds=src.direct?.042f+.0016f*reach:.055f+.00455f*reach;
    // Local crushing consumes part of the incident work. Cohesive sections
    // receive the slower distributed load. These are spell parameters.
    const float stress=src.direct?235.f+27.f*reach:330.f+14.5f*reach;
    if(src.collision){
        result.seconds=.025f;
        result.force=normal*(src.impulse/result.seconds);
    }else {
        // Momentum exchange with a finite moving column limits thin flakes.
        // A free fragment can approach the flow speed but not exceed it.
        const float flow=src.direct?37.f:55.f;
        const float incident=stress*integrated;
        const float ratio=incident*result.seconds/(std::max(.001f,pose.mass)*flow);
        result.force=normal*(incident/(1.f+ratio));
    }
    return result;
}

bool Assembly::Spawn(std::vector<U>& cells,const KickSource& src,const Component* parent,const Crush* crush) {
    if(cells.empty())return true;
    // AI_NAV_FRACTURE_UNDERGROUND. A cell wholly under the ground it stands in
    // (a foundation authored into the slope, or a base the soil has since
    // covered) stays in the ground: as part of a rigid body it would start
    // tens of metres deep, where no solver can push it out (2026-12-21: body
    // 80466 began 36.85 m under the terrain and stayed there 2,910 steps).
    // It becomes earth and is counted as buried, like rubble written back.
    static const bool underground=[]{char* v=nullptr;size_t n=0;   // DX12_CROWN_UNDERGROUND=0: the old behaviour, for A/B
        const bool off=_dupenv_s(&v,&n,"DX12_CROWN_UNDERGROUND")==0&&v&&v[0]=='0';std::free(v);return !off;}();
    if(underground&&!groundSurface.heights.empty()){
        size_t kept=0;
        for(U i:cells){
            const auto& t=tiles[tileOf[i]];
            const V c=parent?World(i,*parent):Centre(i);
            if(c.y+.5f*t.pitch.y<groundSurface.Sample(c.x,c.z)-.25f){
                Own(i,earth);++buriedCells;++undergroundCells;
                spawnBuriedMass+=Volume(t.pitch)*Density(finishes[tileOf[i]]);
                continue;
            }
            cells[kept++]=i;
        }
        cells.resize(kept);
        if(cells.empty()){changed=true;return true;}
    }
    std::sort(cells.begin(),cells.end());
    V weighted{};
    Box bounds{V{1.e8f,1.e8f,1.e8f},V{-1.e8f,-1.e8f,-1.e8f}};
    float mass=0,vol=0;
    for(U i:cells){
        U j=tileOf[i];
        auto s=tiles[j].pitch;
        V mid=Centre(i);
        bounds.lo=Min(bounds.lo,mid-s*.5f);bounds.hi=Max(bounds.hi,mid+s*.5f);
        const float v=Volume(s),m=v*Density(finishes[j]);
        vol+=v;mass+=m;weighted=weighted+mid*m;
    }
    if(!(mass>0)||!bounds.Valid())return false;
    const V pivot=weighted*(1.f/mass);
    RigidPose pose{};
    pose.at=pivot;
    if(!parent&&src.stem){
        const auto& stem=*src.stem;
        const float turned=Norm(stem.tilt),half=std::sin(.5f*turned)/std::max(turned,1.e-6f);
        pose.rotation={stem.tilt.x*half,stem.tilt.y*half,stem.tilt.z*half,std::cos(.5f*turned)};
        pose.at=stem.foot+Turn(pose.rotation,pivot-stem.foot);
        pose.angular=stem.spin;
        pose.velocity=Cross(stem.spin,pose.at-stem.foot);
    }
    if(parent){
        const auto& previous=parent->pose;
        pose.rotation=previous.rotation;
        pose.at=previous.at+Turn(previous.rotation,pivot-parent->pivot);
        pose.velocity=previous.velocity+Cross(previous.angular,pose.at-previous.com);
        pose.angular=previous.angular;
    }
    const U key=Hash(cells.front());
    const V noise{Rand(key)-.5f,Rand(key+1)-.5f,Rand(key+2)-.5f};
    if(parent&&crush){
        // The contact solver has already reacted as though the parent were
        // indestructible. A fractured member must not inherit its rebound.
        // Sample the approach velocity at this child's COM. Near the contact
        // patch, normal motion is spent crushing material. Distant courses
        // retain more of the incoming motion until they hit a surface.
        const auto& incoming=parent->before;
        const V localCOM=Turn({-pose.rotation.x,-pose.rotation.y,-pose.rotation.z,pose.rotation.w},pose.at-parent->pose.com);
        const V r=Turn(incoming.rotation,localCOM);
        const V prior=incoming.velocity+Cross(incoming.angular,r);
        const V normal=crush->normal;
        const float approach=Dot(prior,normal);
        const float proximity=Clamp01(1.f-Norm(pose.at-crush->point)/crush->radius);
        const float k=crush->work;
        const V tangent=prior-normal*approach;
        // Bound the inherited normal change by the measured impulse per
        // tonne. The sum of tangential losses cannot exceed mu * Jn.
        const float budget=crush->deltaV;
        float normalLoss=k*(.27f+.7f*proximity),slidingLoss=k*(.22f+.39f*proximity);
        if(experimental){
            normalLoss=Phys::Impact::LimitedLoss(normalLoss,approach,budget);
            slidingLoss=Phys::Impact::LimitedLoss(slidingLoss,Norm(tangent),.74f*budget);
        }
        const float residual=approach-std::max(0.f,approach)*normalLoss;
        pose.velocity=tangent*(1.f-slidingLoss)+normal*residual;
        pose.angular=incoming.angular*(1.f-k*(.45f+.4f*proximity));
    }
    pose.mass=mass;
    const auto pulse=crush?Pulse{}:Pressure(cells,pivot,pose,src);
    const V impulse=pulse.force*pulse.seconds;
    if(src.radial&&pulse.area>0.f){
        pulseTicks=std::max(pulseTicks,U(std::ceil((pulse.delay+pulse.seconds)/Dynamics::tick)));
        sample.positive=sample.positive+Max(impulse,{});
        sample.negative=sample.negative+Min(impulse,{});
        sample.last=std::max(sample.last,pulse.delay+pulse.seconds);
        ++sample.bodies;
    }
    // Standalone chips have no load path. Their geometry, spin and source
    // material stay on the device, and their parent slot is never reused.
    const float extent=Longest(bounds.Span());
    const bool powder=IsPowder(vol,extent)||(experimental&&extent<=.52f&&vol<=.24f*.24f*.24f);
    if(experimental&&!powder&&(src.direct||crush||src.collision||(!parent&&src.reach>0))){
        // Gather at material points on the newly exposed cut. Only a
        // fraction of the fragments carry a visible plume. Large blocks
        // spread their dust over several faces rather than at their COM.
        const U samples=std::min(14u,1u+U(cells.size()/24));
        const V velocity=pose.velocity+impulse*(1.f/mass);
        for(U k=0;k<samples;++k){
            const U seed=Hash(key+0x9e3779b9u*k);
            const U cell=cells[(size_t(k)*cells.size()+(seed%cells.size()))/samples];
            const auto& tile=tiles[tileOf[cell]];
            const auto& finish=finishes[tileOf[cell]];
            const float size=std::cbrt(Volume(tile.pitch));
            const float chance=(crush?.26f:src.direct?.23f:.09f)*std::min(2.7f,.26f+size*.54f);
            if(Rand(seed+11u)>chance&&cells.size()<24u)continue;
            const V mid=pose.at+Turn(pose.rotation,Centre(cell)-pivot);
            const V out=src.point-mid;
            const V side=out*(1.f/std::max(.01f,Norm(out)));
            const V at=mid+side*(.43f*size);
            const V drift=velocity*(4.f/std::max(9.f,Norm(velocity)))+noise*3.f+V{0,1.7f+2.f*Rand(seed+4u),0};
            const float radius=std::clamp((1.1f+size*1.24f)*(.76f+.61f*Rand(seed+8u)),1.2f,finish.stone>1.5f?18.f:6.3f);
            fines.push_back(DustCloud(at,radius,drift,seed,finish.Timber()?3u:finish.stone>1.5f?1u:0u));
        }
    }
    if(cells.size()<=2u&&vol<2.6f&&(!finishes[tileOf[cells.front()]].Timber()||(experimental&&powder))){
        for(auto i:cells){
            Chip dust;
            dust.cell=i;dust.tile=tileOf[i];dust.q=pose.rotation;
            dust.pos=pose.at+Turn(dust.q,Centre(i)-pivot);
            const V s=tiles[dust.tile].pitch;
            const float radius=std::cbrt(Volume(s));
            const float moment=std::max(.01f,mass*Dot(s,s)/18.f);
            const V arm=(pulse.at-pose.at)+noise*(.16f*radius);
            const V J=impulse;
            dust.v=pose.velocity+Cross(pose.angular,dust.pos-pose.at)+J*(1.f/mass);
            dust.still=-pulse.delay;
            dust.spin=pose.angular+Cross(arm,J)*(1.f/moment);
            // The entire separated component must be tiny in *both*
            // measures. A long lintel or a thin plate cannot disappear.
            if(powder){
                const auto& f=finishes[dust.tile];
                const U kind=f.stone>1.5f?1u:f.density<1.3f?3u:0u;
                Own(i,earth);
                ++drifted;
                fines.push_back({dust.pos,radius,dust.v,(Hash(i)&0x3fffffffu)|(kind<<30)});
                const float m=Volume(s)*Density(f);
                fineMass+=m;
                fineEnergy+=.5*m*(Dot(dust.v,dust.v)+Dot(s,s)*Dot(dust.spin,dust.spin)/18.f);
            }else{
                Own(i,fragment|chipCount++);
                birth.push_back(dust);
            }
            if(!parent||!parent->departed)departures.push_back(dust.tile);
        }
        return true;
    }
    boxes.clear();densities.clear();
    for(size_t m=0;m<cells.size();){
        const auto& t=tiles[tileOf[cells[m]]];
        work.clear();
        while(m<cells.size()&&tileOf[cells[m]]==t.source)work.push_back(cells[m++]-t.base);
        const size_t first=boxes.size();
        Brick::Compound({t.lo,t.hi},t.n,work,boxes);
        densities.resize(boxes.size(),Density(finishes[t.source]));
        if(finishes[t.source].Timber()){
            // Compressible outer leaves, solid central boughs. Widen only
            // boxes that still carry leaves, preserving mass and centroid.
            for(size_t j=first;j<boxes.size();++j){
                auto& box=boxes[j];
                float r=0;
                for(U k:work){
                    auto leaf=canopyRadius.find(t.base+k);
                    if(leaf!=canopyRadius.end()&&box.Contains(Centre(t.base+k)))
                        r=std::max(r,.32f*leaf->second);
                }
                if(r<=0)continue;
                const V mid=box.Center();
                const V extent=Max(box.Span()*.5f,{r,0,r});
                const float volume=Volume(box.Span());
                box={mid-extent,mid+extent};
                densities[j]*=volume/Volume(box.Span());
            }
        }
    }
    U slot;
    if(freeSlots.empty()){
        slot=U(parts.size());
        parts.emplace_back();palette.emplace_back();
    }else{
        slot=freeSlots.back();freeSlots.pop_back();
    }
    auto& c=parts[slot];
    c.pivot=pivot;c.bounds=bounds;c.volume=vol;
    c.waterContact={};
    c.hydraulic=parent&&parent->hydraulic&&vol>.10f*parent->volume;
    c.structure=tiles[tileOf[cells.front()]].unused;
    c.generation=nextId++;
    c.depth=parent?parent->depth+1:0;
    c.departed=parent&&parent->departed;
    c.cells=std::move(cells);
    // The parent's id lets the GPU world carry this piece along the parent's
    // motion since the snapshot its pose came from (FracturePhysics.h).
    // What breaks off beside a cut keeps its part of the smooth face.
    c.cut=src.cut?src.cut->id:0u;
    const CutFace* face=src.cut;
    if(parent&&parent->cut)for(const auto& f:cuts)if(f.id==parent->cut)
        for(U i:c.cells){
            const V s=tiles[tileOf[i]].pitch;
            if(std::abs(Dot(Centre(i)-f.at,f.normal))>.5f*(std::abs(f.normal.x)*s.x+std::abs(f.normal.y)*s.y+std::abs(f.normal.z)*s.z))continue;
            face=&f;c.cut=f.id;break;
        }
    if(!physics.Add(c.generation,boxes,pivot,pose,true,densities,parent?parent->generation:0u,.74f,face))return false;
    byId[c.generation]=slot;
    for(U i:c.cells)Own(i,slot);
    liveCells+=U(c.cells.size());largest=std::max(largest,U(c.cells.size()));
    if(Norm(impulse)>.0001f)physics.Load(c.generation,pulse.force,pulse.at,pulse.seconds,pulse.delay,src.radial);
    if(!physics.Read(c.generation,c.pose)||std::fabs(c.pose.mass-mass)>.003f*mass+.0001f)return false;
    c.before=c.pose;
    UpdateTransform(slot);
    NoteSource(slot);
    if(c.cells.size()>=130u||(!parent&&pulse.area>0&&c.generation%19==0))
        std::printf("[Assembly] free=%u site=%u cells=%zu depth=%u solid=%.2f mass=%.2f boxes=%zu p=%.2f,%.2f,%.2f area=%.2f kN=%.1f duration=%.4f J=%.1f freeDv=%.2f wait=%.4f dir=%.2f,%.2f,%.2f\n",
            c.generation,c.structure,c.cells.size(),c.depth,c.volume,c.pose.mass,boxes.size(),
            c.pose.com.x,c.pose.com.y,c.pose.com.z,pulse.area,Norm(pulse.force),pulse.seconds,Norm(impulse),Norm(impulse)/mass,pulse.delay,Unit(impulse,{}).x,Unit(impulse,{}).y,Unit(impulse,{}).z);
    return true;
}
float Assembly::Transmission(U id,float reach) const {
    const U slot=Slot(id);
    if(!slot)return 0;
    const auto& c=parts[slot];
    // A small chip cannot absorb the entire field. A full tower can.
    const float scale=std::cbrt(c.pose.mass/2.42f)/std::max(1.f,reach);
    return Clamp01(1.f-1.8f*scale);
}
bool Assembly::Apply(std::vector<Selection>& batch,const Impact& h,bool pressure){
    using Timer=std::chrono::steady_clock;
    const auto begin=Timer::now();
    const U slot=Slot(h.body);
    if(h.body&&!slot)return batch.empty();
    const U wasSmall=chipCount,wasLarge=liveCells;
    const U source=slot?U(parts[slot].cells.size()):0;
    const float reach=h.settlement?0.f:Longest(h.carve.radii);
    if(h.settlement)pressure=false;
    // A pressure wave can displace sleeping rubble even in an existing hole.
    if(pressure&&!h.struck)Shock(h);
    if(pressure&&!h.collision)for(auto& entry:byId){
        auto& c=parts[entry.second];
        if(entry.second==slot)continue;
        auto d=c.pose.com-h.contact;
        float w=Clamp01(1.f-Norm(d)/(reach*1.08f));
        if(h.radial){
            if(Norm(d)>reach+.6f*Norm(c.bounds.Span()))continue;
            const auto p=Pressure(c.cells,c.pivot,c.pose,{h.contact,h.normal,{},reach,true,false,0,true});
            if(p.area>0){
                physics.Load(c.generation,p.force,p.at,p.seconds,p.delay,true);
                pulseTicks=std::max(pulseTicks,U(std::ceil((p.delay+p.seconds)/Dynamics::tick)));
            }
        }else if(w>0){
            auto p=Pressure(c.cells,c.pivot,c.pose,{h.contact,h.normal,Unit(d),reach,true});
            physics.Load(c.generation,Unit(d+up*.4f)*(Norm(p.force)*.6f*w*w),p.at,p.seconds);
        }
    }
    if(batch.empty())return true;
    if(slot&&source!=batch.size())return false;
    if(h.slice&&!slot)Cut(h);
    // Validate before touching physics. Store the direct/indirect bit with
    // each group so that a split in the same hit cannot erase other chips.
    std::vector<U> touched;
    std::vector<bool> seen(tiles.size());
    for(auto& s:batch){
        const auto i=s.cell&~fragment;
        if(i>=total||s.root>=total||owners[i]!=slot||labels[i])return false;
        labels[i]=1;
        if(!slot&&!seen[tileOf[i]]){
            seen[tileOf[i]]=true;touched.push_back(tileOf[i]);
        }
    }
    for(auto& s:batch){
        const auto i=s.cell&~fragment;
        if(!labels[s.root])return false;
        if(experimental&&!owners[i]){
            const U ti=tileOf[i];
            DirtyLoad(ti,true);
            for(U other:adjacent[i])
                if(tiles[tileOf[other]].unused!=tiles[ti].unused)DirtyLoad(tileOf[other],true);
        }
        Own(i,fragment);
    }
    for(auto& s:batch)labels[s.cell&~fragment]=0;
    std::sort(batch.begin(),batch.end(),[](auto a,auto b){return a.root<b.root;});
    const auto checked=Timer::now();
    Component old;
    if(slot){
        // Nothing fractured. Let the existing body absorb the point impulse.
        if(batch.front().root==batch.back().root&&source>2){
            for(auto& s:batch)Own(s.cell&~fragment,slot);
            auto& c=parts[slot];
            auto p=Pressure(c.cells,c.pivot,c.pose,{h.contact,h.normal,h.travel,reach,true,false,0,h.radial});
            if(h.radial&&p.area>0) pulseTicks=std::max(pulseTicks,U(std::ceil((p.delay+p.seconds)/Dynamics::tick)));
            const V force=h.radial?p.force:Unit(h.travel,h.normal*-1.f)*Norm(p.force);
            physics.Load(c.generation,force,h.contact,p.seconds,p.delay,h.radial);
            return true;
        }
        old=parts[slot];
        Free(slot);
    }else {
        PhysicsWorld::AddGroup standing(physics);
        // The tiles right below the plane have lost nothing but have a new face.
        if(h.slice)for(U t=0;t<U(tiles.size());++t)if((cutOf[t]&127u)==(cutTurn-1u)%mostCuts+1u&&!seen[t])touched.push_back(t);
        for(U t:touched){
            const U mark=1u|((t<cutOf.size()?cutOf[t]:0u)<<1);
            if(!owners[total+t])++dirty;
            if(owners[total+t]!=mark)Own(total+t,mark);
            if(!Rebuild(t))return false;
        }
        material+=U(batch.size());
    }
    // A falling body can spend a contact impulse once. Divide the incoming
    // momentum over the second building's faces, including the far side.
    const auto weight=[&](U i){
        const V d=Centre(i)-(h.squeeze?h.carve.center:h.contact);
        const auto s=tiles[tileOf[i]].pitch;
        if(h.expanding)return (s.y*s.z+s.x*s.y+s.x*s.z)/(1.f+Dot(d,d)/(reach*reach));
        return (s.y*s.z*std::abs(h.travel.x)+s.x*s.z*std::abs(h.travel.y)+s.x*s.y*std::abs(h.travel.z))/
            (1.f+4.f*Dot(d,d)/(reach*reach));
    };
    float sum=0;
    if(h.collision)for(auto& s:batch)
        if(!h.squeeze||!(s.cell&fragment))sum+=weight(s.cell&~fragment);
    const auto rebuilt=Timer::now();
    sample={};
    U groups=0,biggest=0,linked=0;
    {
      PhysicsWorld::AddGroup released(physics);
      for(size_t i=0;i<batch.size();){
        const auto first=batch[i];
        const size_t begin=i;
        while(i<batch.size()&&batch[i].root==first.root)++i;
        std::vector<U> group;group.reserve(i-begin);
        for(size_t j=begin;j<i;++j)group.push_back(batch[j].cell&~fragment);
        biggest=std::max(biggest,U(group.size()));
        if(group.size()>=8u)linked+=U(group.size());
        ++groups;
        if(h.hole>0&&!slot&&!(first.cell&fragment)){
            for(U j:group)Own(j,earth);
            drifted+=U(group.size());
            continue;
        }
        float received=0;
        V travel=h.travel;
        if(h.collision&&sum>0&&(!h.squeeze||!(first.cell&fragment))){
            float m=0;
            V centroid{};
            for(U j:group){
                received+=weight(j);
                m+=Volume(tiles[tileOf[j]].pitch)*Density(finishes[tileOf[j]]);
                if(h.expanding)centroid=centroid+Centre(j);
            }
            if(h.expanding){
                const V offset=centroid*(1.f/float(group.size()))-h.carve.center;
                travel=Unit(V{offset.x,std::max(.5f,.22f*offset.y+.12f*reach),offset.z},h.travel);
            }
            const float share=h.impulse*(received/sum);
            // Even a single roof tile cannot depart with more momentum
            // or energy than its patch received. Work also crushes masonry.
            received=std::min(share,std::sqrt(.38f*m*share*h.closing));
            received=std::min(received,.63f*m*h.closing);
        }
        const U representative=group.front();
        const Impact::Stem* stem=nullptr;
        if(!h.stems.empty()){
            const U site=tiles[tileOf[representative]].unused;
            const auto at=std::lower_bound(h.stems.begin(),h.stems.end(),site,[](const auto& a,U b){return a.structure<b;});
            if(at!=h.stems.end()&&at->structure==site)stem=&*at;
        }
        if(!Spawn(group,{h.contact,h.normal,travel,reach,reach>0&&!(first.cell&fragment),h.collision,received,h.radial,stem,h.slice&&!slot&&h.hole<=0?&cuts[(cutTurn-1u)%mostCuts]:nullptr},slot?&old:nullptr))return false;
        if(h.flooded||h.breach){
            const U owner=owners[representative];
            if(owner&&owner<parts.size())parts[owner].hydraulic=true;
        }
      }
    }
    const auto created=Timer::now();
    if(h.radial){
        V a=sample.positive,b=sample.negative;
        const V out=Unit(h.normal)*(.45f*reach);
        std::printf("[Pressure] hit=%u pieces=%u J+=%.1f,%.1f,%.1f J-=%.1f,%.1f,%.1f endMs=%.2f outward=%.3f inward=%.3f\n",
            h.sequence,sample.bodies,a.x,a.y,a.z,b.x,b.y,b.z,1000.f*sample.last,Exposure(out),Exposure(out*-1.f));
    }
    if(h.breach)
        std::printf("[Breach] moved site=%u cells=%zu groups=%u impulse=%.3f\n",
                    h.struck,batch.size(),groups,h.impulse);
    // No mortar is left across a cut.
    if(!(h.slice&&!slot)&&!Connect(batch,h,slot?&old:nullptr))return false;
    // A large release can take a quiet scene straight to thousands of
    // moving bodies. Select the fixed step using this population now.
    lastActive=physics.ActiveCount();
    const auto bound=Timer::now();
    const auto ms=[](auto a,auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
    if(ms(begin,bound)>1.0)
        std::printf("[AssemblyApply] edit=%u select=%.3f rebuild=%.3f create=%.3f connect=%.3f\n",
            h.sequence,ms(begin,checked),ms(checked,rebuilt),ms(rebuilt,created),ms(created,bound));
    changed=true;
    std::printf("[Assembly] hit=%u target=%u groups=%u largest=%u linked=%u chips=%u bodyCells=%u live=%zu total=%u accounted=%u fines=%u\n",
        h.sequence,h.body,groups,biggest,linked,chipCount-wasSmall,liveCells+source-wasLarge,
        byId.size(),material,Accounted(),drifted);
    Realign("an edit");
    return chipCount<=total;
}

#include "FractureJoints.inl"
#include "FractureContact.inl"
} // namespace Fracture
