// AI_NAV_CROWN_ELEMENTS. See CrownElements.h.
#include "CrownElements.h"
#include "CrownTestBuild.h"
#include "RuntimeEnvironment.h"
#include "Physics/PhysicsGpuMix.h"
#include "Physics/PhysicsGpuAir.h"
#include "Physics/PhysicsGpuWater.h"
#include "Physics/PhysicsParallel.h"
#include "Physics/PhysicsWaterMud.h"
#include <chrono>
#include <cstdio>

namespace CrownCity {
namespace {
namespace E=Phys::Elements;
constexpr float gravity=9.80665f;                // as the solver of the bodies has it
constexpr float skyline=38.f;             // m that rain falls through
constexpr float parcel=.008f;             // m^3 of rain in one Drop
template<class T,class F> void Prune(std::vector<T>& of,F gone){of.erase(std::remove_if(of.begin(),of.end(),gone),of.end());}
constexpr U mostDrops=3000,mostPieces=980,mostFloes=820,mostEmbers=2400,mostSpots=420;
constexpr float kLump=.62f;                     // of its box that a lump fills (lump in crown_elements.hlsl)
float Dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
float Length(V a){return std::sqrt(Dot(a,a));}
// std::hypot guards against overflow, at ten times the price.
float Planar(float x,float z){return std::sqrt(x*x+z*z);}
V Cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
V Unit(V a){return a*(1.f/std::max(Length(a),1.e-5f));}
// A place in the unit ball that goes with a number.
V Scatter(U k){
    const auto next=[&]{k^=k<<13;k^=k>>17;k^=k<<5;return 2.f*float(k>>8)*(1.f/16777216.f)-1.f;};
    k=k*2654435761u+1u;
    V p{next(),next(),next()};
    const float r=Length(p);
    return r>1?p*(1/r):p;
}
float Ease(float t){t=std::clamp(t,0.f,1.f);return t*t*(3-2*t);}
// Grass is not dry alike everywhere: patches of some ten metres that begin to burn
// sooner or later than the book says, .92 .. 1.24.
float Damp(U x,U z){
    const auto at=[](U a,U b){U h=(a*73856093u)^(b*19349663u);h*=2654435761u;h^=h>>15;return float(h&0xffffu)*(1.f/65535.f);};
    const float u=Ease(float(x&3u)*.25f),v=Ease(float(z&3u)*.25f);const U a=x>>2,b=z>>2;
    return .92f+.32f*((at(a,b)*(1-u)+at(a+1,b)*u)*(1-v)+(at(a,b+1)*(1-u)+at(a+1,b+1)*u)*v);
}

// What each spell is, in numbers. None of them knows of another.
//                 radius length  heat    air  push lift water rain soil vapour charge every pull
const Field spells[Elements::Kinds]={
    /* water */   {   3.f,  0.f,   0.f,   0.f,  0.f, 0.f, 60.f, 0.f, 0.f,  0.f,   0.f, 0.f},
    /* cold */    {   8.f,  0.f,-125.f, -70.f,  0.f,-1.f,  0.f, 0.f, 0.f,  0.f,   0.f, 0.f},
    /* fire */    {   3.f, 30.f,  22.f,1300.f, 24.f, 2.f,  0.f, 0.f, 0.f, 14.f,   0.f, 0.f},
    /* storm */   {   2.f,  0.f,  60.f,   0.f,  0.f, 0.f,  0.f, 0.f, 0.f,  0.f,1800.f,.55f},
    /* wind */    {   7.f, 60.f,   0.f,   0.f, 38.f, 0.f,  0.f, 0.f, 0.f,  0.f,   0.f, 0.f},
    /* earth */   {   4.f,  0.f,   0.f,   0.f,  0.f, 0.f,  0.f, 0.f, 9.f,  0.f,   0.f, 0.f},
    /* rain */    {  15.f,  0.f,   0.f,   0.f,  0.f, 0.f,  0.f, 5.f, 0.f,  0.f,   0.f, 0.f},
    /* pull */    {   8.f,  0.f,   0.f,   0.f,  0.f, 0.f,  0.f, 0.f, 0.f,  0.f,   0.f, 0.f, 75.f},
};
// How each of them leaves a hand.
//                 gather s, speed m/s (0: it is there at once), acts s, times the amounts
struct Manner {float gather,speed,stay,power;};
const Manner manners[Elements::Kinds]={
    /* water */   {1.3f,17.f,0.f,1.f},
    /* cold */    {1.0f,46.f,2.5f,2.f},
    /* fire */    { .9f,32.f,.7f,2.f},
    /* storm */   {1.1f, 0.f,.01f,3.f},
    /* wind */    { .8f, 0.f,1.6f,1.f},
    /* earth */   {1.0f,16.f,0.f,9.f},
    /* rain */    {1.1f, 0.f,7.f,1.4f},
    /* pull */    { .1f, 0.f,0.f,1.f},
};
} // namespace

const Field& Elements::Spell(U kind){return spells[std::min<U>(kind,Kinds-1)];}
const char* Elements::Name(U kind){
    static const char* names[Kinds]={u8"\u6c34",u8"\u51b0",u8"\u706b",u8"\u96f7",u8"\u98ce",u8"\u571f",u8"\u96e8",u8"\u5f15"};
    return names[std::min<U>(kind,Kinds-1)];
}

void Elements::Reset(const Matter& matter,bool meadow,Fracture::Device* device){
    if(device){
        Look look;
        for(auto& t:trees)if(t.drawn<1||t.dressed){t.bend={};t.wind=0;Leaves(look,matter,t,1);}
        Show(*device,look);
    }
    swaying.clear();gusts.clear();
    const auto& land=matter.land;
    lower=land.lower;pitch=land.pitch;nx=land.nx;nz=land.nz;
    tiles.clear();at_.clear();pieces.clear();faces.clear();faceAt_.clear();char_.clear();charAt_=~0u;hot=look_=0;drops.clear();embers.clear();spots.clear();boards_.clear();arcs.clear();glares.clear();active.clear();fields.clear();tosses.clear();
    pours.clear();blasts.clear();felled.clear();puffs.clear();loose.clear();
    climate={};balls.clear();hands.clear();slams.clear();casts.clear();
    sum={};roll=1;serial=0;burnt=burntAge=burntSeen=burntPace=spare=0;meadow_=meadow;
    trees.clear();grove.clear();
    for(U k=0;k<matter.contact.size();++k){
        const auto& c=matter.contact[k];
        if(!c.timber||matter.structures[c.structure].use==Use::Garden)continue;
        const auto b=c.volume.Bounds();
        boards_.push_back({k,b.lo,b.hi});
    }
    grass_.clear();
    if(meadow){
        // Grass where the ground is neither paved nor steep.
        grass_.assign(size_t(nx)*nz,0.f);
        for(U z=1;z+1<nz;++z)for(U x=1;x+1<nx;++x){
            const U i=x+z*nx;
            const float dx=(land.heights[i+1]-land.heights[i-1])/(2*pitch),dz=(land.heights[i+nx]-land.heights[i-nx])/(2*pitch);
            const float flat=1-std::clamp((dx*dx+dz*dz-.15f)/.35f,0.f,1.f);
            grass_[i]=flat*(1-std::clamp(i<land.paving.size()?2*land.paving[i]:0.f,0.f,1.f));
        }
    }
    for(U k=0;k<matter.trees.size();++k){
        const auto& t=matter.trees[k];
        // The crown, not the stem: the middle of its sprays.
        V centre{};float n=0,radius=1;
        for(const auto& b:t.lobes){centre=centre+b.centre;n+=1;}
        if(n<=0)continue;
        centre=centre*(1/n);
        for(const auto& b:t.lobes)radius=std::max(radius,.6f*b.radius+.8f*Length(b.centre-centre));
        trees.push_back({k,centre,radius});
        const int x=int(std::floor((centre.x-lower.x)/(pitch*side))),z=int(std::floor((centre.z-lower.z)/(pitch*side)));
        if(x>=0&&z>=0)grove[U(x)|U(z)<<16].push_back(U(trees.size()-1));
    }
}

void Elements::Tile::Owe(U k,float metres,U turn,U looked){
    auto* a=&owed[last];
    if(!a->on||a->turn!=turn){
        U next=(last+1)%U(owed.size());
        // No room: it is written off a little late, never early.
        if(owed[next].on&&int(looked-owed[next].turn)<=0)a->turn=turn;
        else{
            if(owed[next].on)for(U i=0;i<cells;++i)owes[i]-=owed[next].m[i];
            last=next;a=&owed[last];a->m.fill(0.f);a->turn=turn;a->on=true;
        }
    }
    a->m[k]+=metres;owes[k]+=metres;
}
void Elements::Tile::Settle(U looked){
    bool any=false;
    for(auto& a:owed)if(a.on){
        if(int(looked-a.turn)>0){a.on=false;for(U i=0;i<cells;++i)owes[i]-=a.m[i];}
        else any=true;
    }
    if(!any)owes.fill(0.f);         // no dust of rounding
}

Elements::Tile& Elements::Wake(int x,int z){
    const U key=U(x)|U(z)<<16;
    const auto [place,made]=at_.try_emplace(key,U(tiles.size()));
    if(made){
        tiles.push_back(std::make_unique<Tile>());
        auto& t=*tiles.back();
        t.x=U(x);t.z=U(z);
        if(!grass_.empty())for(U j=0;j<side;++j)for(U i=0;i<side;++i){
            const U gx=t.x*side+i,gz=t.z*side+j;
            if(gx<nx&&gz<nz)t.c[i+j*side].grass=grass_[gx+gz*nx];
        }
        ++sum.wakes;
    }
    auto& t=*tiles[place->second];
    t.awake=true;t.calm=0;
    return t;
}
Elements::Column* Elements::Cell(const Soil& land,float x,float z,bool make,Tile** tile,U* index){
    const int gx=int(std::floor((x-land.lower.x)/land.pitch+.5f)),gz=int(std::floor((z-land.lower.z)/land.pitch+.5f));
    if(gx<1||gz<1||gx+1>=int(land.nx)||gz+1>=int(land.nz))return nullptr;
    Tile* t=make?&Wake(gx/int(side),gz/int(side)):Find(gx/int(side),gz/int(side));
    if(!t)return nullptr;
    const U i=U(gx)%side+U(gz)%side*side;
    if(tile)*tile=t;
    if(index)*index=i;
    return &t->c[i];
}
const Elements::Column* Elements::At(V p) const {
    if(tiles.empty())return nullptr;
    const int gx=int(std::floor((p.x-lower.x)/pitch+.5f)),gz=int(std::floor((p.z-lower.z)/pitch+.5f));
    if(gx<0||gz<0||gx>=int(nx)||gz>=int(nz))return nullptr;
    const auto* t=Find(gx/int(side),gz/int(side));
    return t?&t->c[U(gx)%side+U(gz)%side*side]:nullptr;
}
bool Elements::Freezing(float x,float z,float reach) const {
    for(const auto& a:active)if(a.heat<0&&Planar(a.at.x-x,a.at.z-z)<a.radius+reach)return true;
    if(climate.radius>0&&climate.celsius<0&&Planar(climate.at.x-x,climate.at.z-z)<climate.radius+reach)return true;
    return mud_.on&&x>mud_.x0-reach&&z>mud_.z0-reach&&x<mud_.x1+reach&&z<mud_.z1+reach;
}

void Elements::Hold(U kind,V target,V from,V look,float scale,bool wall){
    if(kind>=Kinds)return;
    auto it=std::find_if(active.begin(),active.end(),[&](const Active& a){return a.kind==kind&&a.left>0;});
    if(it==active.end()){
        Active a;static_cast<Field&>(a)=spells[kind];
        a.kind=kind;
        // Lengths grow with the hand, amounts with the area.
        a.radius*=scale;a.length*=scale;a.water*=scale*scale;a.rain*=scale*scale;a.soil*=scale*scale;a.vapour*=scale*scale;a.charge*=scale*scale;
        a.push*=std::sqrt(scale);
        a.at=target;
        active.push_back(a);it=active.end()-1;
    }
    if(it->pull>0){
        // Close over what was aimed at, then as far off as it was; and up,
        // until what lies on the ground is out of its reach.
        // In front of a wall it stays there and tears.
        if(it->reach<=0){
            it->wall=wall;
            const V first=wall?target-look*(.55f*it->radius):target;
            it->at=first+V{0,wall?0.f:.5f*it->radius,0};
            it->reach=std::max(1.5f*it->radius,Length(first-from));it->goal=it->at;
        }else it->goal=from+look*it->reach+V{0,it->wall?0.f:(.5f+.75f*Ease((it->age-.7f)/1.8f))*it->radius,0};
        it->left=.12f;it->from=from;it->way=look;
        return;
    }
    it->left=.12f;it->at=target;it->from=from;it->way=Unit(target-from);
    if(it->length>0&&Length(target-from)<.5f)it->way=look;
}

// Streams come from the hand and spread one in seven, discs reach from the
// ground up to where rain starts to fall.
V Elements::Air(V p,float& kelvin) const {
    V wind{};kelvin=0;
    for(const auto& a:active){
        float k=0;
        if(a.length>0){
            const V d=p-a.from;
            const float s=Dot(d,a.way);
            if(s<0||s>a.length)continue;
            const V off=d-a.way*s;
            const float r=.35f*a.radius+s/7.f;
            k=std::exp(-Dot(off,off)/(r*r))*(1-.6f*s/a.length);
        }else if(a.air!=0||a.lift!=0){
            const float h=p.y-a.at.y;
            if(h<-6||h>30)continue;
            k=1-Ease((Planar(p.x-a.at.x,p.z-a.at.z)/a.radius-.7f)/.5f);
        }
        if(k<.01f)continue;
        wind=wind+a.way*(a.push*k)+V{0,a.lift*k,0};
        kelvin+=a.air*k;
    }
    return wind;
}

// AI_NAV_CROWN_ELEMENTS_SPELLS: what each held spell gives to the ground.
void Elements::Spells(Scene& s,float dt){
    for(auto& a:active){
        a.age+=dt;a.left-=dt;
        const float ground=s.land.Sample(a.at.x,a.at.z);
        if(a.pull>0){
            // The hand follows the eye, no faster than what it holds can.
            V to=a.goal;to.y=std::max(to.y,s.land.Sample(to.x,to.z)+.55f*a.radius);
            V want=(to-a.at)*5.f;
            const float top=2.6f*a.radius;
            if(Length(want)>top)want=Unit(want)*top;
            a.drift=a.drift+(want-a.drift)*(1-std::exp(-8*dt));
            a.at=a.at+a.drift*dt;
            Phys::ForceField f;
            f.type=Phys::ForceField::Gather;f.radius=a.radius;f.strength=1.35f*a.radius;f.thickness=a.pull;
            f.center[0]=a.at.x;f.center[1]=a.at.y;f.center[2]=a.at.z;
            f.normal[0]=a.drift.x;f.normal[1]=a.drift.y;f.normal[2]=a.drift.z;
            f.duration=.1f;
            fields.push_back(f);
            if(a.left<=0){
                // Let go: all of it flies the way the eye looks.
                fields.pop_back();
                Phys::ForceField t;
                t.type=Phys::ForceField::Directional;t.radius=1.1f*a.radius;t.strength=5.f*a.radius/.12f;
                t.center[0]=a.at.x;t.center[1]=a.at.y;t.center[2]=a.at.z;
                t.direction[0]=a.way.x;t.direction[1]=a.way.y;t.direction[2]=a.way.z;
                t.duration=.1f;
                tosses.push_back({t,.12f});
                noises.push_back({3,a.at,a.radius});
            }
        }
        if(a.push>0&&a.length>0){
            Phys::ForceField f;
            f.type=Phys::ForceField::Stream;f.radius=a.radius;f.strength=a.push;f.thickness=a.length;
            f.center[0]=a.from.x;f.center[1]=a.from.y;f.center[2]=a.from.z;
            f.direction[0]=a.way.x;f.direction[1]=a.way.y;f.direction[2]=a.way.z;
            f.duration=.1f;
            fields.push_back(f);
        }
        // What a spell against a wall reaches of the ground is a smaller disc.
        // The ice that has grown on the ground is ground to it.
        const auto* under=At(a.at);
        const float high=std::max(0.f,a.at.y-ground-(under?under->ice:0.f)-2);
        if(a.heat!=0&&a.every<=0&&high<.9f*a.radius){
            // Shared by columns in proportion to how much of each it covers.
            const float r=std::sqrt(a.radius*a.radius-high*high),p=s.land.pitch;
            const int n=int(std::ceil(r/p))+1;
            for(int j=-n;j<=n;++j)for(int i=-n;i<=n;++i){
                const float x=a.at.x+i*p,z=a.at.z+j*p;
                Tile* t;U k;
                const float gx=s.land.lower.x+p*std::floor((x-s.land.lower.x)/p+.5f),gz=s.land.lower.z+p*std::floor((z-s.land.lower.z)/p+.5f);
                const float w=1-Ease((Planar(gx-a.at.x,gz-a.at.z)-r+.7f*p)/(1.4f*p));
                if(w<=0||!Cell(s.land,x,z,true,&t,&k))continue;
                t->flux[k]+=a.heat*w*dt;
            }
        }
        if(a.water>0){
            a.due+=a.water*dt;a.next-=dt;
            if(a.next<=0){
                pours.push_back({a.at,std::max(a.radius,1.05f*s.land.pitch),a.due,.2f});
                a.due=0;a.next=.2f;
            }
        }
        if(a.soil>0&&s.mix){
            // Clods that fall as points and give themselves to the ground when
            // they have come to rest (AI_NAV_PHYSICS_MIX).
            a.due+=a.soil*dt;
            // On a bridge or a roof the floor is there, not in the valley below.
            const bool stone=a.at.y>ground+1.2f&&s.matter.Trace(a.at+V{0,.6f,0},V{0,-1,0},1.5f,{},false,false).tile!=~U{};
            s.mix->Centre(a.at.x,stone?a.at.y:ground,a.at.z);
            if(a.due>.08f){
                const float down[3]={1.5f*Swing(),-5.f,1.5f*Swing()},r=.55f*a.radius;
                // Loose, with room for all of it: a giant throws a cartload at once.
                s.mix->Ball(Phys::GpuMix::Soil,a.at.x+r*Swing(),a.at.y+6.5f+1.5f*Swing(),a.at.z+r*Swing(),std::max(.42f,.72f*std::cbrt(a.due)),a.due,down);
                a.due=0;
            }
        }else if(a.soil>0){
            const float volume=a.soil*dt,p=s.land.pitch,r=a.radius;
            const int n=int(std::ceil(r/p));
            float all=0;
            for(int pass=0;pass<2;++pass)for(int j=-n;j<=n;++j)for(int i=-n;i<=n;++i){
                const float d=p*Planar(float(i),float(j)),w=std::max(0.f,1-d/(r+.5f*p));
                if(w<=0)continue;
                if(!pass){all+=w;continue;}
                const float x=a.at.x+i*p,z=a.at.z+j*p,metres=volume*w/(all*p*p);
                auto* c=Cell(s.land,x,z,false);
                if(c&&c->ice>.02f){Cell(s.land,x,z,true);c->grit+=metres;}
                else s.land.Deposit({x,0,z},metres);
            }
        }
        if(a.rain>0){
            a.due+=a.rain*dt/parcel;
            while(a.due>=1&&drops.size()<mostDrops){
                a.due-=1;
                const float r=a.radius*std::sqrt(Roll()),turn=6.2831853f*Roll();
                drops.push_back({{a.at.x+r*std::cos(turn),a.at.y+skyline*(.85f+.3f*Roll()),a.at.z+r*std::sin(turn)},
                                 {0,-9.f,0},std::cbrt(parcel),15.f,0,0,++serial});
            }
            a.due=std::min(a.due,64.f);
        }
        if(a.charge>0){
            a.next-=dt;
            if(a.next<=0){Stroke(s,a);a.next=a.every*(.75f+.5f*Roll());}
        }
    }
    Prune(active,[](const Active& a){return a.left<=0;});
    if(s.mix){
        for(const auto& r:s.mix->settled){
            if(r.soil>0){
                const float metres=r.soil/(s.land.pitch*s.land.pitch);
                auto* c=Cell(s.land,r.x,r.z,false);
                if(c&&c->ice>.02f){Cell(s.land,r.x,r.z,true);c->grit+=metres;}
                else{
                    s.land.Deposit({r.x,0,r.z},metres);
                    // It spreads over two columns to every side, and may drink there.
                    const float d=2*s.land.pitch;
                    for(int e=0;e<4;++e)Cell(s.land,r.x+(e&1?d:-d),r.z+(e&2?d:-d),true);
                }
            }
            if(r.water>0)pours.push_back({{r.x,s.land.Sample(r.x,r.z),r.z},1.05f*s.land.pitch,r.water,.2f});
        }
        s.mix->settled.clear();
    }
    for(auto& t:tosses){fields.push_back(t.f);t.left-=dt;}
    Prune(tosses,[](const Toss& t){return t.left<=0;});
}

void Elements::Fork(V a,V b,float width,int depth,float life){
    if(depth==0){if(arcs.size()<4000)arcs.push_back({a,b,width,0,life});return;}
    const float reach=.17f*Length(b-a);
    const V mid=(a+b)*.5f+V{Swing(),.6f*Swing(),Swing()}*reach;
    Fork(a,mid,width,depth-1,life);Fork(mid,b,width,depth-1,life);
    if(depth>2&&Roll()<.42f){
        const V d=b-mid;
        Fork(mid,mid+(d+V{Swing(),.4f*Swing(),Swing()}*Length(d))*.62f,.42f*width,depth-2,.7f*life);
    }
}
// AI_NAV_CROWN_ELEMENTS_STROKE. The channel is hot enough to light any gas on
// its way. Where it lands the charge spreads through what conducts and is
// connected: water, and wet ground around it. The current through a column
// falls with the distance, as in a half space, and each coulomb splits its
// share of the water (Faraday).
void Elements::Stroke(Scene& s,Active& a){
    ++sum.strokes;
    noises.push_back({0,a.at,1});
    const V at{a.at.x+a.radius*Swing(),0,a.at.z+a.radius*Swing()};
    float top=s.land.Sample(at.x,at.z),level=0;V flow{};
    const V probe{at.x,top+.1f,at.z};
    const bool wet=s.level&&s.level(s.user,probe,level,flow)&&level>top;
    V hit{at.x,std::max(top,a.at.y),at.z};
    if(wet)hit.y=std::max(hit.y,level);
    // The channel is as thick as a wrist (2.5 to 5 cm, Rakov & Uman 2003); what
    // looks thick on a picture is its glare. Its branches are thinner and dimmer.
    Fork(a.hand?a.from:hit+V{14.f*Swing(),85,14.f*Swing()},hit,.035f,7,.34f);
    glares.push_back({hit+V{0,5,0},75.f,420.f,0,.34f,{.72f,.76f,1.f}});
    if(!wet)puffs.push_back({hit+V{0,.6f,0},0,0,0,.02f,14.f,1.1f});
    // In water its foot is quenched at once: the heat goes into the flood and
    // comes back as a puff of steam. That it does not light the gas it has just
    // made is a choice, so that there can be something for a flame to find.
    else puffs.push_back({hit+V{0,.5f,0},0,0,6.f,0,0,1.6f});
     // the end of the channel: a few cubic metres at thousands of degrees
    if(!wet)puffs.push_back({hit+V{0,4.f,0},0,0,0,.01f,8.f,1.1f});
    if(auto* c=Cell(s.land,at.x,at.z,true))(void)c;
    if(!s.water||!wet)return;
    // Breadth first over connected wet columns, 45 m at most.
    const auto bed=s.water->BedFlow();
    const int cx=int(std::floor((at.x-s.land.lower.x)/s.land.pitch+.5f)),cz=int(std::floor((at.z-s.land.lower.z)/s.land.pitch+.5f));
    constexpr int reach=15,span=2*reach+1;
    std::array<std::uint8_t,span*span> seen{};
    struct Step {int x,z;float share;};
    std::vector<Step> path{{cx,cz,0}};
    seen[reach+reach*span]=1;
    double all=0;
    for(size_t k=0;k<path.size();++k){
        const auto [x,z,_]=path[k];
        const float depth=bed.At(x,z).depth,r=s.land.pitch*Planar(float(x-cx),float(z-cz));
        // The current leaves the foot of the channel to all sides. In a sheet of
        // water that is thin beside its width its density falls off as 1/r, so the
        // whole face gives off gas, the most of it where the stroke went in.
        path[k].share=std::min(depth,3.f)/(3.f+r)*std::clamp((s.land.pitch*reach-r)/12.f,0.f,1.f);all+=path[k].share;
        for(int e=0;e<4;++e){
            const int u=x+(e==0)-(e==1),v=z+(e==2)-(e==3),i=u-cx+reach,j=v-cz+reach;
            if(i<0||j<0||i>=span||j>=span||seen[i+j*span])continue;
            seen[i+j*span]=1;
            if(bed.At(u,v).depth>.04f)path.push_back({u,v,0});
        }
    }
    if(!(all>0))return;
    const float gas=a.charge*E::kGasPerCharge*E::kStroke;
    for(const auto& p:path){
        const float mine=float(p.share/all)*gas;
        const float x=s.land.lower.x+s.land.pitch*p.x,z=s.land.lower.z+s.land.pitch*p.z;
        Tile* t;U k;
        if(mine>1.e-5f*gas&&Cell(s.land,x,z,true,&t,&k))t->bubbles[k]+=mine;
        // The current shows on the water: short arcs that run away from the stroke.
        if(p.x!=cx||p.z!=cz)if(arcs.size()<3000&&Roll()<.5f){
            const V o{x+1.5f*Swing(),hit.y+.12f,z+1.5f*Swing()};
            V d=Unit(V{x-hit.x,0,z-hit.z});
            Fork(o-d*2.2f,o+d*2.2f+V{Swing(),0,Swing()},.012f,3,.22f);
        }
    }
    sum.gas+=gas;
}

// AI_NAV_CROWN_ELEMENTS_COLUMNS: the heat of the ground, tile by tile. Lanes
// only touch their own tile; what goes to the flood and to the air is put
// together afterwards, in the order of the tiles.
void Elements::Columns(Scene& s,float dt){
    static std::vector<U> busy;
    // Hot air wakes the ground under it.
    if(s.air)s.air->Hot(45.f,[&](float x,float z){Cell(s.land,x,z,true);});
    if(climate.radius>0){
        climate.age+=dt;
        const float wide=pitch*side;
        const int n=int(std::ceil(climate.radius/wide)),cx=int(std::floor((climate.at.x-lower.x)/wide)),cz=int(std::floor((climate.at.z-lower.z)/wide));
        for(int j=-n;j<=n;++j)for(int i=-n;i<=n;++i){
            const int x=cx+i,z=cz+j;
            if(x<0||z<0||U(x)*side>=nx||U(z)*side>=nz)continue;
            const float px=lower.x+wide*(x+.5f),pz=lower.z+wide*(z+.5f);
            if(Planar(px-climate.at.x,pz-climate.at.z)<climate.radius+.7f*wide)Wake(x,z);
        }
    }
    busy.clear();
    for(U k=0;k<tiles.size();++k)if(tiles[k]->awake)busy.push_back(k);
    busy_=busy;cold={};
    if(busy.empty())return;
    const bool wetland=s.water&&s.water->Active();
    const U turnNow=wetland?s.water->Turn():0u,looked=wetland?s.water->Looked():~0u;
    const auto* blocks=wetland&&!s.water->Summary().empty()?s.water->Summary().data():nullptr;
    const auto window=blocks?s.water->BlockWindow():decltype(s.water->BlockWindow()){};
    struct Lit {U tile,cell;};
    struct Drift {int x,z;float metres;};
    struct Shed_ {V p;float radius,mj;};
    struct Lane {std::vector<Phys::Seepage::Trade> trades;std::vector<Drift> drifts;std::vector<Shed_> sheds;std::vector<Puff> puffs;std::vector<Lit> lit;std::vector<Slip> slips,sinks;struct {double n=0,x=0,z=0,r=0;} cold;double frozen=0,melted=0,boiled=0,burnt=0;};
    static std::vector<Lane> lanes;
    lanes.resize(Phys::LanesFor(busy.size(),2));
    for(auto& l:lanes)l.cold={};
    for(auto& l:lanes){l.trades.clear();l.drifts.clear();l.sheds.clear();l.puffs.clear();l.lit.clear();l.slips.clear();l.sinks.clear();l.frozen=l.melted=l.boiled=l.burnt=0;}
    const auto bed=s.water&&s.water->Active()?s.water->BedFlow():Phys::WaterLoad::Grid{};
    const float area=pitch*pitch;
    Phys::Parallel(busy.size(),2,[&](size_t lane,size_t first,size_t last){
        auto& own=lanes[lane];
        for(size_t b=first;b<last;++b){
            Tile& t=*tiles[busy[b]];
            bool stir=false,shown=false,muddy=false;
            t.Settle(looked);
            for(U k=0;k<cells;++k){
                const U gx=t.x*side+k%side,gz=t.z*side+k/side;
                if(gx>=nx||gz>=nz)continue;
                Column& c=t.c[k];
                const auto here=bed.At(int(gx),int(gz));
                const float depth=std::max(0.f,here.depth+t.owes[k]);
                const float x=lower.x+pitch*gx,z=lower.z+pitch*gz;
                const bool floats=c.ice>0&&c.under>0;
                if(floats){if(depth>.004f)c.under=depth;else c.Land();}
                const float top=s.land.heights[gx+gz*nx]+(c.ice>0?c.Top():depth);
                float energy=t.flux[k];
                t.flux[k]=0;
                const float shone=std::max(0.f,energy);          // on to it from flames; the air only shares its warmth
                const float season=Season(x,z),mild=E::kAir+season;
                const float hot=s.air?s.air->Kelvin(x,top+.6f,z)+mild:mild;
                if(std::fabs(hot-E::kAir)>4)energy+=.05e-3f*E::kFlamePace*(hot-c.celsius)*dt;
                const float arrived=energy;
                if(c.ice>0||std::fabs(c.celsius-mild)>.5f)energy+=E::kWeather*(mild-c.celsius)*dt;
                if(season!=0&&(c.ice>0||depth>.004f))energy+=climate.pace*(mild-c.celsius)*dt;
                const float ice0=c.ice,brine0=c.brine;
                const float speed=Planar(here.u,here.w);
                const bool mixed=E::Mixed(depth,speed)||c.slush>.02f*depth;     // what has thickened goes on to set
                const auto y=E::Warm(c,depth,energy,mixed,energy>0?E::kInside*std::clamp(1-shone/energy,0.f,1.f):0.f);
                float swap=y.water;                              // one entry for a column
                if(c.slush>0&&c.under<=0){
                    // Crystals join on to what is frozen beside them (as Cover left it).
                    float beside=0;
                    if(!s.land.raise.empty()&&gx&&gz&&gx+1<nx&&gz+1<nz){
                        const U i=gx+gz*nx;
                        for(const U n:{i-1,i+1,i-nx,i+nx})beside+=s.land.raise[n]>s.land.raise[i]+.1f?.25f:0.f;
                    }
                    swap+=E::Set(c,std::max(0.f,depth+swap),beside,dt);
                }
                c.thick=depth+swap>.004f&&c.under<=0?std::clamp(c.slush/((depth+swap)*E::kSets),0.f,1.f):0.f;
                c.level=c.ice*(c.under>0?.917f:1.f)+std::max(0.f,depth+swap);
                if(c.brine>brine0){
                    // It keeps the run of the water that it was.
                    const float w=std::clamp((c.ice-ice0)/std::max(.01f,c.ice),0.f,1.f);
                    c.runs+=(here.u-c.runs)*w;c.slants+=(here.w-c.slants)*w;
                }
                if(c.ice>ice0+1.e-4f&&blocks){
                    // The soil that the water carried is in it for good.
                    const int bx=int(gx)/4-int(window.x),bz=int(gz)/4-int(window.z);
                    if(bx>=0&&bz>=0&&bx<int(window.w)&&bz<int(window.h)){
                        const auto& q=blocks[size_t(bx)+size_t(window.w)*size_t(bz)];
                        const float share=q.depth>.01f?std::clamp(q.sediment/(16*q.depth),0.f,1.f):0.f;
                        c.dirt+=(share-c.dirt)*(c.ice-ice0)/c.ice;
                    }
                    c.crack*=ice0/c.ice;
                }
                // AI_NAV_CROWN_ELEMENTS_SLUSH: crystals go with the water, and hold it back.
                if(c.slush>1.e-4f&&depth>1.e-3f){
                    const float share=c.slush/depth,go=std::min(.9f,(std::fabs(here.u)+std::fabs(here.w))*dt/pitch);
                    own.trades.push_back({float(gx+gz*nx),0,std::floor(255*std::min(1.f,share/E::kSets))+.999f*E::Drags(share,dt),-4});
                    if(go>1.e-3f){
                        const float moves=c.slush*go,all=std::fabs(here.u)+std::fabs(here.w);
                        c.slush-=moves;
                        own.drifts.push_back({int(gx)+(here.u>0?1:-1),int(gz),moves*std::fabs(here.u)/all});
                        own.drifts.push_back({int(gx),int(gz)+(here.w>0?1:-1),moves*std::fabs(here.w)/all});
                    }
                    stir=true;
                }
                E::Rots(c,energy>0,dt);
                c.hail=std::min(c.hail,c.ice);
                if(c.ice>ice0)own.frozen+=(c.ice-ice0)*c.Dense()*area;else own.melted+=(ice0-c.ice)*c.Dense()*area;
                if(y.steam>0){
                    own.boiled+=y.steam*area;
                    own.puffs.push_back({{x,top+.7f,z},0,0,std::min(90.f*dt*area,y.steam*area*E::kSteam),0,0,1.6f});
                }
                if(ice0>0&&c.ice<=0&&c.grit>0){c.wet=20;}       // what lay on it stays behind (Cover)
                if(depth>.02f)c.wet=20;
                else c.wet=std::max(0.f,c.wet-dt*(1+std::max(0.f,arrived)/std::max(1.e-4f,dt)*4.f));
                // Grass and litter: a few hundred grammes per square metre follow
                // the air and the glow of what burns beside them almost at once.
                if(c.grass>.01f&&c.ice<=0){
                    const float fuel=.6f;                        // kg/m^2
                    const auto& n=E::Of(E::Stuff::Grass);
                    const float takes=E::Soaks(n,.02f+.5f*(Damp(gx,gz)-.92f));
                    const float to=shone/((fuel*c.grass*.001f*n.capacity+.02f)*takes);
                    c.blade+=to;
                    c.blade+=(std::max(hot,E::kAir)-c.blade)*(1-std::exp(-dt/(hot>c.blade?.35f*takes:3.f)));
                    if(c.wet>0)c.blade=std::min(c.blade,95.f);
                    if(c.burning<=0&&c.blade>n.ignites&&c.wet<=0)c.burning=n.lasts;
                    if(c.burning>0){
                        if(c.wet>0)c.burning=0;
                        else{
                            const float used=std::min(c.grass,dt/n.lasts);
                            c.grass-=used;c.burning-=dt;c.blade=600;
                            const float mj=used*fuel*n.burns*area;
                            own.burnt+=mj;
                            own.sheds.push_back({{x,top+.6f,z},1.3f,mj});
                            for(int j=0;j<2;++j){
                                const V d=Scatter(gx*7919u+gz*104729u+U(j)*13u+6133u*U(c.burning*1.9f+.5f*j));
                                own.puffs.push_back({{x+1.4f*d.x,top+.45f,z+1.4f*d.z},0,.5f*mj/16.f,0,.02f*mj,.10f*mj,.8f});
                            }
                            c.char_=std::min(1.f,c.char_+1.3f*used);
                            own.lit.push_back({busy[b],k});
                            if(c.grass<=.01f){c.grass=0;c.burning=0;}
                        }
                    }
                }
                if(hot>420&&c.ice<=0&&depth<.04f)c.char_=std::min(1.f,c.char_+.12f*dt);
                // Gas rises through the water as a plume of bubbles, a metre a second.
                // Under a sheet of ice it stays where it is until that breaks.
                if(t.bubbles[k]+t.risen[k]>1.e-5f)stir=true;
                if(t.bubbles[k]+t.risen[k]>1.e-5f&&!floats){
                    const float rate=1-std::exp(-dt*2.4f/std::max(.4f,depth)),up=t.bubbles[k]*rate,out=t.risen[k]*rate;
                    t.bubbles[k]-=up;t.risen[k]+=up-out;
                    // Bubbles that burst throw up a little spray; and so many of them make
                    // the water white: they rise a quarter of a metre a second, and one part
                    // of air in a hundred is as white as milk.
                    own.puffs.push_back({{x,top+.6f,z},out,0,.30f*out,0,0,1.5f});
                    const float speeds=out/(std::max(1.e-4f,dt)*pitch*pitch),white=speeds/(speeds+.004f);
                    if(wetland&&white>.03f)own.trades.push_back({float(gx+gz*nx),0,std::floor(230*white)+.9995f,-4});
                    stir=true;
                }
                // AI_NAV_CROWN_ELEMENTS_MUD: loose soil drinks what stands on it.
                const float loose=s.land.heights[gx+gz*nx]-s.land.original[gx+gz*nx];
                if(loose>.12f&&c.ice<=0){
                    stir|=s.water&&s.water->Active();       // it waits for the flood
                    const float room=E::kThirst*loose;
                    if(depth>.003f&&c.soak<room){
                        const float take=std::min({depth,room-c.soak,E::kSoaks*dt});
                        c.soak+=take;swap-=take;
                    }else if(depth<=.003f)c.soak=std::max(0.f,c.soak-.0012f*dt);
                    if(c.soak>.12f*E::kThirst)own.slips.push_back({busy[b],k});
                    stir|=c.soak>0;
                }else c.soak=0;
                // What came as mud dries from its rim inwards (Dries); rain and flood fill it again.
                if(c.mud>0){
                    c.mud=std::min(c.mud,s.land.heights[gx+gz*nx]-c.floor);
                    if(c.mud<.004f)c.mud=c.full=0;
                    else if(depth>.012f)c.full=std::min(1.f,c.full+dt/1.5f);
                    else c.full=E::Dries(c.full,c.mud,dt);
                    stir|=c.full>0||depth>.004f;
                }
                // The air that dries mud dries the shallow puddles on it and beside it.
                if(t.muddy&&depth>.0005f&&depth<.35f&&c.ice<=0&&wetland){swap-=std::min(depth,E::kDries*dt);stir=true;}
                // Mud that has become ground gives up the rest of its water and shrinks.
                if(c.swell>0){
                    stir=true;
                    if(loose<=0||c.ice>0)c.swell=loose<=0?0.f:c.swell;
                    else if(depth<.03f&&(c.dry+=c.swell*dt/E::kShrinks)>std::min(.02f,.5f*c.swell))own.sinks.push_back({busy[b],k});
                }
                if(std::fabs(swap)>1.e-6f){
                    own.trades.push_back({float(gx+gz*nx),swap,0,-1});
                    if(wetland)t.Owe(k,swap,turnNow,looked);
                }
                if(c.ice>.02f||c.celsius<E::kAir-6){own.cold.n+=1;own.cold.x+=x;own.cold.z+=z;own.cold.r+=double(x)*x+double(z)*z;}
                stir|=c.ice>0||c.burning>0||std::fabs(c.celsius-E::kAir)>1||c.blade>40||hot>60;
                shown|=c.ice>0||c.char_>.01f||c.celsius<-1||c.soak>.002f||c.mud>0;muddy|=c.mud>0;
            }
            t.shown=shown;t.muddy=muddy;
            t.calm=stir?0:t.calm+dt;
            if(t.calm>2&&!t.fresh)t.awake=false;
        }
    });
    {
        double n=0,x=0,z=0,r=0;
        for(const auto& l:lanes){n+=l.cold.n;x+=l.cold.x;z+=l.cold.z;r+=l.cold.r;}
        if(n>0)cold={float(x/n),float(z/n),float(n),float(std::sqrt(std::max(0.,r/n-(x/n)*(x/n)-(z/n)*(z/n))))};
    }
    auto& give=s.land.trades;
    slips_.clear();
    for(auto& l:lanes){
        slips_.insert(slips_.end(),l.slips.begin(),l.slips.end());
        for(const auto& at:l.sinks){
            Tile& t=*tiles[at.tile];
            Column& c=t.c[at.cell];
            const float go=std::min(c.dry,c.swell);
            s.land.Change(t.x*side+at.cell%side+(t.z*side+at.cell/side)*nx,-double(go));s.land.drifted+=double(go)*area;
            c.swell=c.swell-go<.004f?0.f:c.swell-go;c.dry=0;
        }
        if(s.water&&s.water->Active())give.insert(give.end(),l.trades.begin(),l.trades.end());
        puffs.insert(puffs.end(),l.puffs.begin(),l.puffs.end());
        for(const auto& d:l.sheds)Shed(d.p,d.radius,d.mj,.10f);
        for(const auto& d:l.drifts){
            Tile* n;U k;
            if(d.metres>1.e-6f&&Cell(s.land,lower.x+pitch*d.x,lower.z+pitch*d.z,true,&n,&k))n->c[k].slush+=d.metres;
        }
        sum.frozen+=l.frozen;sum.melted+=l.melted;sum.boiled+=l.boiled;sum.burnt+=l.burnt;
        // A burning column glows on the four around it: 35 kW/m^2 at this
        // distance, at the pace of flames.
        for(const auto& f:l.lit){
            const auto& t=*tiles[f.tile];
            const int x=int(t.x*side+f.cell%side),z=int(t.z*side+f.cell/side);
            for(int e=0;e<4;++e){
                Tile* n;U k;
                if(Cell(s.land,lower.x+pitch*(x+(e==0)-(e==1)),lower.z+pitch*(z+(e==2)-(e==3)),true,&n,&k))
                    n->flux[k]+=.035e-3f*E::kFlamePace*dt*4;
            }
        }
    }
    Floes(s,bed);
    for(const U k:busy)Cover(s.land,*tiles[k]);
}

// AI_NAV_CROWN_ELEMENTS_FLOES. A sheet parts into plates: four to seven straight
// sides, as they lie side by side in photographs of an ice-out, some ten times as
// wide as thick. Their middles are points of a grid, each a little off its place
// (Seed; the same numbers as plateOf in crown_elements.hlsl, so that what stays
// ends where they came out). Lengths in columns.
namespace {
struct Middle {float x,z;U h;};
Middle Seed(int a,int b){
    U h=(U(a)*73856093u)^(U(b)*19349663u);
    h*=2654435761u;h^=h>>15;h*=2246822519u;h^=h>>13;
    return {2.f*a+.5f+1.3f*(float(h&255u)/255.f-.5f),2.f*b+.5f+1.3f*(float(h>>8&255u)/255.f-.5f),h};
}
bool Belongs(int a,int b,float x,float z){
    const auto o=Seed(a,b);
    const float mine=(x-o.x)*(x-o.x)+(z-o.z)*(z-o.z);
    for(int k=0;k<25;++k)if(k!=12){
        const auto n=Seed(a+k%5-2,b+k/5-2);
        if((x-n.x)*(x-n.x)+(z-n.z)*(z-n.z)<mine)return false;
    }
    return true;
}
}
void Elements::Floes(Scene& s,const Phys::WaterLoad::Grid& bed){
    if(!s.water||!s.water->Active())return;
    for(const U n:busy_){
        const Tile& t=*tiles[n];
        if((n+turn)%6u)continue;                                 // each a dozen times a second
        const int x=int(t.x*side)/2,z=int(t.z*side)/2;
        for(int b=z;b<z+int(side)/2;++b)for(int a=x;a<x+int(side)/2;++a){
            const auto& c=t.c[U(2*a)%side+U(2*b)%side*side];
            const auto& d=t.c[U(2*a+1)%side+U(2*b+1)%side*side];
            if(std::max(c.rot,d.rot)>.12f)Part(s,a,b,bed);
        }
    }
}
void Elements::Part(Scene& s,int a,int b,const Phys::WaterLoad::Grid& bed){
    U floes=0;
    for(const auto& p:pieces)floes+=p.floe&&!p.gone?1u:0u;
    if(floes>=mostFloes||pieces.size()>=mostPieces)return;
    struct Own {Tile* t;U k;int x,z;};
    Own own[36];U n=0,rim=0,open=0,whole=0;
    float steep=0,ice=0,rot=0,top=0,u=0,w=0,dirt=0,runs=0,slants=0,pores=0;
    for(int j=-2;j<4;++j)for(int i=-2;i<4;++i){
        const int gx=2*a+i,gz=2*b+j;
        if(gx<1||gz<1||gx+1>=int(nx)||gz+1>=int(nz))return;
        Tile* t=Find(gx/int(side),gz/int(side));
        const U k=U(gx)%side+U(gz)%side*side;
        const Column* c=t?&t->c[k]:nullptr;
        if(!Belongs(a,b,float(gx),float(gz))){
            if(i>=-1&&j>=-1&&i<3&&j<3){++rim;open+=!c||c->ice<.06f?1u:0u;}
            continue;
        }
        if(!c)return;
        const auto here=bed.At(gx,gz);
        own[n++]={t,k,gx,gz};
        if(c->ice<.14f)continue;
        ++whole;ice+=c->ice;rot+=c->rot;u+=here.u;w+=here.w;dirt+=c->dirt;runs+=c->runs;slants+=c->slants;pores+=c->brine/c->ice;
        const float mine=s.land.heights[U(gx)+U(gz)*nx]+c->Top();
        top+=mine;
        if(const Column* e=At({lower.x+pitch*(gx+1),0,lower.z+pitch*gz});e&&e->ice>.14f)steep+=std::fabs(s.land.heights[U(gx+1)+U(gz)*nx]+e->Top()-mine);
    }
    if(n<2||whole*4<n*3)return;
    const float each=1.f/float(whole);
    ice*=each;rot*=each;top*=each;u*=each;w*=each;dirt*=each;
    // It parts where it lies: what it is made of carries it, as soon as that is
    // water. High and dry on a slope it only melts.
    if(steep>.45f*pitch*whole)return;
    const auto o=Seed(a,b);
    if(rot<E::Holds(float(o.h>>16&255u)/255.f,rim?float(open)/float(rim):0.f,Planar(u,w)))return;
    // Its outline: what is nearer to this middle than to those around it.
    struct P2 {float x,z;};
    P2 shape[24]{{-3,-3},{3,-3},{3,3},{-3,3}},next[24];
    U count=4;
    for(int k=0;k<25;++k)if(k!=12){
        const auto q=Seed(a+k%5-2,b+k/5-2);
        const float dx=q.x-o.x,dz=q.z-o.z,half=.5f*(dx*dx+dz*dz);
        U m=0;
        for(U e=0;e<count;++e){
            const P2 p=shape[e],r=shape[(e+1)%count];
            const float fp=p.x*dx+p.z*dz-half,fr=r.x*dx+r.z*dz-half;
            if(fp<=0)next[m++]=p;
            if((fp<0&&fr>0)||(fp>0&&fr<0)){const float f=fp/(fp-fr);next[m++]={p.x+(r.x-p.x)*f,p.z+(r.z-p.z)*f};}
            if(m>=22)break;
        }
        count=m;
        if(count<3)return;
        std::copy_n(next,count,shape);
    }
    // At most eight corners: the nearest two become one.
    while(count>8){
        U at=0;float least=1.e9f;
        for(U e=0;e<count;++e){const auto &p=shape[e],&r=shape[(e+1)%count];const float d=Planar(p.x-r.x,p.z-r.z);if(d<least){least=d;at=e;}}
        const U to=(at+1)%count;
        shape[at]={.5f*(shape[at].x+shape[to].x),.5f*(shape[at].z+shape[to].z)};
        for(U e=to;e+1<count;++e)shape[e]=shape[e+1];
        --count;
    }
    float area=0,mx=0,mz=0,xx=0,zz=0,xz=0;
    for(U e=0;e<count;++e){
        const auto &p=shape[e],&r=shape[(e+1)%count];
        const float cross=.5f*(p.x*r.z-r.x*p.z);
        area+=cross;mx+=cross*(p.x+r.x)/3;mz+=cross*(p.z+r.z)/3;
        xx+=cross*(p.x*p.x+p.x*r.x+r.x*r.x)/6;zz+=cross*(p.z*p.z+p.z*r.z+r.z*r.z)/6;
        xz+=cross*(2*p.x*p.z+p.x*r.z+r.x*p.z+2*r.x*r.z)/12;
    }
    if(std::fabs(area)<.6f)return;
    mx/=area;mz/=area;
    xx=xx/area-mx*mx;zz=zz/area-mz*mz;xz=xz/area-mx*mz;
    // The box that turns as it does, along its long axis.
    const float angle=.5f*std::atan2(2*xz,xx-zz),mean=.5f*(xx+zz),diff=std::sqrt(.25f*(xx-zz)*(xx-zz)+xz*xz);
    const float thick=std::min(ice,.45f+.75f*float(o.h>>24)/255.f),cx=std::cos(angle),sx=std::sin(angle);
    Piece f;
    f.floe=true;f.corners=count;f.seed=++serial;f.dirt=dirt;f.turned=-angle;
    f.runs=runs*each;f.slants=slants*each;f.pores=std::min(1.f,pores*each);f.rot=rot;
    f.half={pitch*std::sqrt(3*(mean+diff)),.5f*thick,pitch*std::sqrt(3*std::max(.05f,mean-diff))};
    for(U e=0;e<count;++e){
        const float x=(shape[e].x-mx)*pitch*.985f,z=(shape[e].z-mz)*pitch*.985f;
        f.shape[e][0]=std::clamp((x*cx+z*sx)/f.half.x,-2.f,2.f);
        f.shape[e][1]=std::clamp((z*cx-x*sx)/f.half.z,-2.f,2.f);
    }
    f.fromX=lower.x+pitch*(o.x+mx);f.fromZ=lower.z+pitch*(o.z+mz);
    f.pose.at=f.pose.com={f.fromX,top-f.half.y,f.fromZ};
    f.pose.velocity={.7f*u,0,.7f*w};
    f.pose.rotation.y=std::sin(-.5f*angle);f.pose.rotation.w=std::cos(.5f*angle);
    f.pose.active=true;
    // What swims presses as much water aside as it would be itself: the level is
    // the same as if it had melted here, and so the flood gets that at once.
    const U turnNow=s.water->Turn(),looked=s.water->Looked();
    for(U e=0;e<n;++e){
        Column& c=own[e].t->c[own[e].k];
        if(c.ice>0){
            const float whole_=c.ice,cut=whole_-thick<.10f?whole_:thick;
            const float pores=whole_-cut>0?c.brine*(1-cut/whole_):0.f,solid=cut-c.brine*cut/whole_,gives=solid*.917f+c.brine*cut/whole_+pores;
            // Ice that froze to the ground counts as heavy as water. A plate of it swims with
            // its top out all the same, and lets go of the rest while it melts.
            f.owes+=solid*std::max(0.f,c.Dense()-.917f)*pitch*pitch;
            c.ice-=cut;c.brine*=c.ice/whole_;c.rot=0;
            // What is left below has run dry, and begins again.
            const float ran=c.brine;c.brine=0;c.ice-=ran;
            if(c.ice<=0)c.ice=c.under=c.brine=c.crack=c.dirt=c.rot=c.runs=c.slants=0;
            s.land.trades.push_back({float(U(own[e].x)+U(own[e].z)*nx),gives,0,-1});
            own[e].t->Owe(own[e].k,gives,turnNow,looked);
            sum.melted+=gives*pitch*pitch;
        }
        c.parted=true;
        own[e].t->awake=true;own[e].t->calm=0;
    }
    pieces.push_back(f);
    ++sum.floes;
    if(sum.floes%6==1)noises.push_back({1,f.pose.com,2.f});
}

// AI_NAV_CROWN_ELEMENTS_MUD. Soil that fills with water on a slope gives way and
// becomes part of the flood, as mud (PhysicsWaterMud.h). Where mud stands still
// it is ground again, with its water in it.
void Elements::Mud(Scene& s,float dt){
    if(!s.water||!s.water->Active()){mud_.on=false;return;}
    auto& land=s.land;
    const float area=pitch*pitch;
    const auto see=[&](float x,float z){
        if(!mud_.on)mud_={x,z,x,z,0,0,true};
        mud_.x0=std::min(mud_.x0,x-9);mud_.z0=std::min(mud_.z0,z-9);
        mud_.x1=std::max(mud_.x1,x+9);mud_.z1=std::max(mud_.z1,z+9);mud_.seen=0;
    };
    for(const auto& at:slips_){
        Tile& t=*tiles[at.tile];
        Column& c=t.c[at.cell];
        const U gx=t.x*side+at.cell%side,gz=t.z*side+at.cell/side,i=gx+gz*nx;
        if(gx<3||gz<3||gx+4>nx||gz+4>nz)continue;
        const float here=land.heights[i],loose=here-land.original[i];
        if(loose<=.12f)continue;
        float slope=0;
        for(int e=0;e<8;++e){
            static constexpr int way[8][2]={{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}};
            slope=std::max(slope,(here-land.heights[i+way[e][0]+way[e][1]*int(nx)])/(pitch*(e<4?1.f:1.4142f)));
        }
        // All of the wet layer goes at once. The mud stands as high as the soil
        // did, so nothing jumps; it only begins to flow.
        const float wet=std::min(loose,c.soak/E::kThirst);
        if(E::SlopeSafety(wet,slope,1)>=1)continue;
        const float go=std::min(wet,.8f);
        land.Change(i,-double(go));land.drifted+=double(go)*area;
        c.soak=std::max(0.f,c.soak-E::kThirst*go);c.rest=0;
        // The voids between the grains are full: all of its volume flows.
        land.trades.push_back({float(i),go,E::kPacked*go,-3});
        t.Owe(at.cell,go,s.water->Turn(),s.water->Looked());
        sum.slid+=go*area;
        see(lower.x+pitch*gx,lower.z+pitch*gz);
    }
    if(!mud_.on)return;
    if((mud_.seen+=dt)>6){mud_.on=false;return;}
    if((mud_.next-=dt)>0)return;
    constexpr float every=.1f;
    mud_.next=every;
    // The flood knows its load by blocks of 4 x 4 columns, some frames late.
    const auto& blocks=s.water->Summary();
    const auto w=s.water->BlockWindow();
    const auto bed=s.water->BedFlow();
    if(blocks.empty())return;
    const auto block=[&](float v,float base){return int(std::floor((v-base)/pitch+.5f))/4;};
    const int x0=std::max(int(w.x),block(mud_.x0,lower.x)-3),x1=std::min(int(w.x+w.w)-1,block(mud_.x1,lower.x)+3);
    const int z0=std::max(int(w.z),block(mud_.z0,lower.z)-3),z1=std::min(int(w.z+w.h)-1,block(mud_.z1,lower.z)+3);
    for(int bz=z0;bz<=z1;++bz)for(int bx=x0;bx<=x1;++bx){
        const auto& b=blocks[size_t(bx-int(w.x))+size_t(w.w)*size_t(bz-int(w.z))];
        if(b.depth<.004f||b.sediment<MUD_FROM*16*b.depth)continue;
        const float c=std::min(MUD_MOST,b.sediment/(16*b.depth));
        for(int k=0;k<16;++k){
            const int gx=4*bx+(k&3),gz=4*bz+(k>>2);
            if(gx<3||gz<3||gx+4>int(nx)||gz+4>int(nz))continue;
            const auto q=bed.At(gx,gz);
            if(q.depth<.03f)continue;
            const float x=lower.x+pitch*gx,z=lower.z+pitch*gz;
            see(x,z);
            Tile* t;U n;
            Column* at=Cell(land,x,z,true,&t,&n);
            if(!at||at->ice>0)continue;
            at->rest=q.u*q.u+q.w*q.w<.12f*.12f?at->rest+every:0.f;
            const float left=std::max(0.f,q.depth+t->owes[n]);
            if(at->rest<1.2f||left<.02f){at->bank=0;continue;}
            // What has settled is ground as high as the mud was: nothing jumps. It
            // is loose still, and shrinks to six tenths of grains as it dries (Step).
            at->bank+=E::Settles(left,every);
            if(at->bank<std::min(.03f,left))continue;       // the ground changes in steps that count
            const float bulk=std::min(left,at->bank),grains=c*bulk;
            at->bank=0;
            const U i=U(gx)+U(gz)*nx;
            if(at->mud<=0){at->mud=at->full=0;at->floor=land.heights[i];}
            at->full=(at->full*at->mud+bulk)/(at->mud+bulk);at->mud+=bulk;
            land.Change(i,double(bulk));land.drifted-=double(bulk)*area;
            at->soak+=.5f*E::kThirst*bulk;
            at->swell+=std::max(0.f,1-c/E::kPacked)*bulk;
            land.trades.push_back({float(i),-bulk,-grains,-3});
            t->Owe(n,-bulk,s.water->Turn(),s.water->Looked());
            sum.laid+=bulk*area;
        }
    }
}

// What stands on the ground now, for everything that touches it: feet, bolts,
// rubble (Heightfield::cover, ::grip) and the water (::raise).
void Elements::Cover(Soil& land,Tile& t){
    if(land.cover.empty()){
        if(!t.shown)return;
        const size_t n=size_t(land.nx)*land.nz;
        land.cover.assign(n,0.f);land.raise.assign(n,0.f);land.grip.assign(n,0);
    }
    bool moved=false;
    for(U k=0;k<cells;++k){
        const U gx=t.x*side+k%side,gz=t.z*side+k/side;
        if(gx>=nx||gz>=nz)continue;
        const U i=gx+gz*nx;
        Column& c=t.c[k];
        if(c.ice<=0&&c.grit>0){land.Deposit({lower.x+pitch*gx,0,lower.z+pitch*gz},c.grit);c.grit=0;}
        const float top=c.Top();
        land.raise[i]=c.ice<=0?0.f:c.under>0?.917f*c.ice:c.ice+c.grit;
        const std::uint8_t grip=c.ice<.02f?0u:c.grit<.05f?1u:c.grit<.12f?2u:3u;
        const float step=std::fabs(top-land.cover[i]);
        // The solver takes a new height every three centimetres. Ice that grows
        // comes in decimetres: that is how it tells what is caught in it from
        // what lies on it (iceDepth in physics_rigid.hlsl).
        if(step>(c.ice>0&&top>land.cover[i]&&land.grip[i]==grip?.10f:.03f)||(step>0&&(top==0||t.calm>1))||grip!=land.grip[i]){
            land.cover[i]=top;land.grip[i]=grip;
            land.dirty.Touch(gx,gz);
            moved=true;
        }
    }
    t.fresh=moved;
}

// ---------------------------------------------------------------------------
bool Elements::Shatter(Soil& land,V p,float radius,V push){
    if(tiles.empty())return false;
    const float ground=land.Sample(p.x,p.z);
    if(p.y>ground+radius)return false;
    const int n=int(std::ceil(1.9f*radius/pitch));
    bool any=false;
    for(int j=-n;j<=n;++j)for(int i=-n;i<=n;++i){
        const float x=lower.x+pitch*std::floor((p.x-lower.x)/pitch+.5f+i),z=lower.z+pitch*std::floor((p.z-lower.z)/pitch+.5f+j);
        const float r=Planar(x-p.x,z-p.z);
        auto* c=Cell(land,x,z,false);
        if(!c||c->ice<.05f)continue;
        if(r>std::max(radius,.72f*pitch)){
            // Beyond what comes away the cracks run on.
            const float far_=1-(r-std::max(radius,.72f*pitch))/std::max(1.f,.9f*radius);
            if(far_>.05f&&far_>c->crack){Cell(land,x,z,true);c->crack=far_;}
            continue;
        }
        Cell(land,x,z,true);
        any=true;
        // A floating plate breaks through; a hill of ice loses what the blow reaches.
        const float reach=std::sqrt(std::max(0.f,radius*radius-r*r));
        const float cut=c->under>0?c->ice:std::min(c->ice,std::max(.6f*reach,.3f)*(1+.6f*c->crack));
        c->crack=1;
        const float height=land.heights[U((x-lower.x)/pitch+.5f)+U((z-lower.z)/pitch+.5f)*nx]+c->under+c->ice;
        const float whole=c->ice,ran=c->brine*cut/whole,dense=c->Dense();
        c->ice-=cut;c->brine-=ran;
        if(c->ice<.03f){c->ice=c->under=c->brine=c->crack=c->dirt=0;}
        if(ran>.001f)pours.push_back({{x,height,z},1.05f*pitch,ran*pitch*pitch,.3f});
        // Plates as thick as the ice, at most 1.5 m; each is cut across its
        // longer side until it is as wide as a bending plate stays whole: a few
        // times its thickness, smaller where the blow fell.
        const int layers=std::max(1,int(std::ceil(cut/1.5f)));
        const float thick=cut/layers,share=1-r/std::max(radius,.72f*pitch);
        for(int l=0;l<layers;++l){
            struct Sheet {float x,z,w,d;};
            Sheet open[32]{{0,0,pitch,pitch}};
            int left=1;
            while(left){
                auto a=open[--left];
                const float wide=std::max(a.w,a.d);
                const float whole=std::clamp(thick*(1.4f+4.f*Roll()*Roll())*(1.25f-.6f*share),.55f,2.7f);
                if(wide>whole&&wide>.9f&&left<30){
                    const float at=.34f+.32f*Roll();
                    auto b=a;
                    if(a.w>a.d){b.w=a.w*(1-at);b.x=a.x+.5f*a.w-.5f*b.w;a.w*=at;a.x-=.5f*b.w;}
                    else{b.d=a.d*(1-at);b.z=a.z+.5f*a.d-.5f*b.d;a.d*=at;a.z-=.5f*b.d;}
                    open[left++]=a;open[left++]=b;
                    continue;
                }
                const V half{.485f*a.w,.485f*std::max(thick,.14f),.485f*a.d};
                Break({x+a.x,height-(l+.5f)*thick,z+a.z},half,{},p,push);
                spare+=std::max(0.f,a.w*a.d*thick*dense-8*half.x*half.y*half.z*.917f);
            }
        }
        sum.melted+=cut*dense*pitch*pitch;                       // it leaves the columns; blocks melt back into the flood
        ++sum.shattered;
    }
    if(any)noises.push_back({1,p,radius});
    return any;
}
void Elements::Break(V at,V half,V velocity,V centre,V push){
    if(pieces.size()>=mostPieces){
        pours.push_back({at,1.05f*pitch,8*half.x*half.y*half.z*.917f,.3f});
        return;
    }
    Piece b;
    b.half=half;b.seed=++serial;
    const V d=at-centre;
    const float r=Length(d),speed=Length(push);
    b.pose.at=b.pose.com=at;
    b.pose.velocity=velocity+Unit(d+V{0,.7f,0})*(speed*std::exp(-r*.35f)*(.6f+.7f*Roll()));
    b.pose.angular={2.f*Swing()*std::min(1.f,.2f*speed),1.5f*Swing()*std::min(1.f,.2f*speed),2.f*Swing()*std::min(1.f,.2f*speed)};
    const float yaw=.25f*Swing();
    b.pose.rotation.y=std::sin(.5f*yaw);b.pose.rotation.w=std::cos(.5f*yaw);
    b.pose.active=true;b.size=std::min(half.x,std::min(half.y,half.z));Weak(b);
    pieces.push_back(b);
}
// Freshwater ice is a heap of crystals, and the warmth goes in between them first:
// every lump has a place where it is less of a piece.
void Elements::Weak(Piece& b){
    const float h[3]={b.half.x,b.half.y,b.half.z};
    b.waist=h[0]>=h[1]&&h[0]>=h[2]?0u:h[2]>=h[1]?2u:1u;
    b.at=.45f*Swing();b.weak=h[b.waist]>.42f&&Roll()<.88f;
}
// In two at the waist. The water that was between them, m^3.
float Elements::Split(U index){
    const Piece b=pieces[index];
    pieces[index].gone=true;
    const auto& q=b.pose.rotation;
    const V axes[3]={{1-2*(q.y*q.y+q.z*q.z),2*(q.x*q.y+q.w*q.z),2*(q.x*q.z-q.w*q.y)},
                     {2*(q.x*q.y-q.w*q.z),1-2*(q.x*q.x+q.z*q.z),2*(q.y*q.z+q.w*q.x)},
                     {2*(q.x*q.z+q.w*q.y),2*(q.y*q.z-q.w*q.x),1-2*(q.x*q.x+q.y*q.y)}};
    const V along=axes[b.waist];
    const float h[3]={b.half.x,b.half.y,b.half.z},whole=8*h[0]*h[1]*h[2]*b.fill;
    float left=whole;
    for(const float s:{-1.f,1.f}){
        Piece c;
        float part[3]={.96f*h[0],.96f*h[1],.96f*h[2]};
        part[b.waist]=.47f*h[b.waist]*(1-s*b.at);
        const V arm=along*(.5f*h[b.waist]*(b.at+s));
        c.half={part[0],part[1],part[2]};c.fill=b.fill;c.seed=++serial;c.size=std::min(part[0],std::min(part[1],part[2]));
        c.rot=.75f*b.rot;c.film=b.film;c.runs_=.5f*b.runs_;c.dirt=b.dirt;c.age=b.age;
        c.pose=b.pose;c.pose.at=c.pose.com=b.pose.com+arm;
        c.pose.velocity=b.pose.velocity+Cross(b.pose.angular,arm)+along*(.35f*s);
        c.pose.angular=b.pose.angular+axes[(b.waist+1)%3]*(.5f*s*Swing())+axes[(b.waist+2)%3]*(.5f*Swing());
        c.pose.active=true;
        Weak(c);
        left-=8*part[0]*part[1]*part[2]*b.fill;
        pieces.push_back(c);
    }
    if(b.size>.45f)noises.push_back({1,b.pose.com,.6f*b.size});
    ++sum.shattered;
    return std::max(0.f,left);
}
U Elements::Chunk(V at,V half,float yaw,V velocity){
    if(pieces.size()>=mostPieces)return 0;
    Piece b;
    b.half=half;b.seed=++serial;b.fill=kLump;b.size=std::min(half.x,std::min(half.y,half.z));
    b.pose.at=b.pose.com=at;b.pose.velocity=velocity;
    b.pose.angular={.5f*Swing(),.3f*Swing(),.5f*Swing()};
    b.pose.rotation.y=std::sin(.5f*yaw);b.pose.rotation.w=std::cos(.5f*yaw);
    b.pose.active=true;Weak(b);
    pieces.push_back(b);
    return b.seed;
}
const Elements::Piece* Elements::Lump(U seed) const {
    for(const auto& b:pieces)if(b.seed==seed&&!b.gone)return &b;
    return nullptr;
}

// AI_NAV_CROWN_ELEMENTS_BALL.
const Elements::Ball* Elements::Orb(U id) const {
    for(const auto& b:balls)if(b.id==id)return &b;
    return nullptr;
}
U Elements::Gather(V at,float full){
    if(!Handy()||!(full>0))return 0;
    Ball b;
    b.id=++serial;b.at=at;b.full=full;b.held=.25f;
    balls.push_back(b);
    return b.id;
}
bool Elements::Lift(U id,V at,V v,float share){
    for(auto& b:balls)if(b.id==id&&!b.loose){
        b.at=at;b.v=v;b.held=.25f;
        b.radius=std::max(b.radius,b.full*std::cbrt(std::clamp(share,0.f,1.f)));
        return true;
    }
    return false;
}
void Elements::Throw(U id,V v){
    for(auto& b:balls)if(b.id==id&&!b.loose){b.loose=true;b.v=v;b.age=0;return;}
}
U Elements::Freeze(U id){
    for(auto& b:balls)if(b.id==id&&!b.ice&&!b.down&&b.made>.02f&&water_){
        const float at[3]={b.at.x,b.at.y,b.at.z};
        // As much ice as there was water: a lump fills kLump of its box.
        const float h=.5f*std::cbrt(b.made/(.917f*kLump));
        if(pieces.size()>=mostPieces||!water_->Take(at,1.7f*b.radius+1.f,b.made))return 0;
        b.ice=Chunk(b.at,{h,.94f*h,1.03f*h},6.2831853f*Roll(),b.v);
        noises.push_back({1,b.at,.6f*b.radius});
        b.loose=b.down=true;
        return b.ice;
    }
    return 0;
}
// AI_NAV_CROWN_ELEMENTS_CAST.
U Elements::Begin(U kind,V hand,float scale){
    if(kind>=Pull||casts.size()>=64)return 0;
    Cast c;
    c.id=++serial;c.kind=kind;c.at=c.target=hand;c.scale=scale;c.held=.25f;
    if(kind==Water)c.ball=Gather(hand,.95f*scale);
    casts.push_back(c);
    return c.id;
}
bool Elements::Aim(U id,V hand,V target,V look){
    for(auto& c:casts)if(c.id==id&&!c.loose){
        c.held=.25f;c.target=target;c.look=look;
        // A great ball is held over the head, clear of whoever holds it.
        const float ball=.95f*c.scale;
        const V to=hand+(c.kind==Water?Unit(V{look.x,0,look.z})*(1.5f*c.scale+1.3f*ball)+V{0,.5f*c.scale+.7f*ball,0}:look*(.35f*c.scale)+V{0,.12f*c.scale,0});
        c.v=to-c.at;c.at=to;                // m in this step (Casts)
        return true;
    }
    return false;
}
void Elements::Loose(U id){for(auto& c:casts)if(c.id==id)c.held=0;}
void Elements::Fizzle(U id){
    for(auto& c:casts)if(c.id==id&&!c.loose){if(c.ball)Throw(c.ball,{});c.gone=true;}
}
V Elements::Lob(V from,V to,float speed){
    const V d=to-from;
    const float x=std::max(.1f,Planar(d.x,d.z)),g=Fracture::standardGravity;
    for(int k=0;k<24;++k,speed*=1.12f){
        const float s2=speed*speed,root=s2*s2-g*(g*x*x+2*d.y*s2);
        if(root<0)continue;
        const float up=std::atan2(s2-std::sqrt(root),g*x);
        return {d.x/x*speed*std::cos(up),speed*std::sin(up),d.z/x*speed*std::cos(up)};
    }
    return Unit(d)*speed;
}
// It is there: from here on the amounts of its kind act on the place.
void Elements::Arrive(Cast& c,V at,V way){
    const auto& m=manners[c.kind];
    const float f=std::max(.2f,c.full),much=m.power*f*c.scale*c.scale,wide=c.scale*(.6f+.4f*f);
    c.gone=true;
    Active a;static_cast<Field&>(a)=spells[c.kind];
    a.kind=c.kind|0x200u|c.id<<12;a.at=at;a.from=c.at;a.way=way;a.left=m.stay;
    a.radius*=wide;a.length*=c.scale;a.push*=std::sqrt(c.scale);
    a.heat*=m.power*f;a.rain*=much;a.charge*=much;a.vapour*=c.scale*c.scale;
    switch(c.kind){
    case Cold:
        noises.push_back({1,at,1.5f*c.scale});
        puffs.push_back({at+V{0,.5f,0},0,0,14.f*much,0,-10.f*much,2.2f*c.scale});
        a.from=at+V{0,2,0};
        break;
    case Fire:
        // The gas that it carried burns where it bursts, and the breath of it goes on.
        noises.push_back({2,at,1.2f*c.scale});
        puffs.push_back({at-way*.6f,0,1.1f*much,0,.02f*much,7.f*much,1.2f*c.scale});
        glares.push_back({at-way,26.f*c.scale,90.f*much,0,.35f,{1.f,.62f,.26f}});
        a.from=at-way*(2.5f*c.scale);a.length=9.f*c.scale;
        break;
    case Storm:a.hand=true;a.radius=.3f;break;
    case Water:
        // No room in the air for it (Handy): it is there all the same.
        a.left=.21f;a.water=3.6f*f*f*f*c.scale*c.scale*c.scale/.2f;
        break;
    default:break;
    }
    active.push_back(a);
}
void Elements::Casts(Scene& s,float dt){
    static const float tint[Kinds][3]={{.45f,.7f,1},{.6f,.85f,1},{1,.55f,.2f},{.62f,.66f,1},{.7f,.95f,.8f},{.8f,.6f,.35f},{.5f,.65f,.9f},{.7f,.5f,1}};
    for(auto& c:casts){
        if(c.gone)continue;
        const auto& m=manners[c.kind];
        const float size=std::sqrt(c.scale);
        const V fwd=Unit(c.target-c.at);
        if(!c.loose){
            const bool holds=c.held>0;
            c.held-=dt;
            c.full=std::min(1.f,c.full+dt/m.gather);
            if(c.kind==Water){
                if(c.ball){Lift(c.ball,c.at,c.v*(1/dt),c.full);if(const auto* b=Orb(c.ball);!b||b->loose)c.ball=0;}
            }
            c.v={};
            if(!holds){
                c.loose=true;
                if(m.speed>0)c.v=c.kind==Water||c.kind==Earth?Lob(c.at,c.target,m.speed*size):fwd*(m.speed*size);
                noises.push_back({3,c.at,.8f*c.scale});
                if(c.kind==Water&&c.ball){Throw(c.ball,c.v);c.gone=true;continue;}
                if(c.kind==Earth&&s.mix){
                    const float down[3]={c.v.x,c.v.y,c.v.z},much=std::max(.2f,c.full)*m.power*c.scale*c.scale;
                    s.mix->Centre(.5f*(c.at.x+c.target.x),std::min(s.land.Sample(c.at.x,c.at.z),s.land.Sample(c.target.x,c.target.z)),.5f*(c.at.z+c.target.z));
                    s.mix->Ball(Phys::GpuMix::Soil,c.at.x,c.at.y+.72f*std::cbrt(much),c.at.z,.72f*std::cbrt(much),much,down);
                    c.gone=true;continue;
                }
                if(m.speed<=0||c.kind==Water){Arrive(c,c.target,m.speed>0?fwd:c.kind==Wind?c.look:fwd);continue;}
            }
        }else{
            // It flies straight, until it meets stone, soil, ice or water.
            c.flown+=dt;
            const V way=Unit(c.v);
            const float step_=Length(c.v)*dt;
            const auto h=s.matter.Trace(c.at,way,step_+.3f,{},false,false);
            const V to=c.at+way*(h.Found()?std::min(step_,h.distance):step_);
            float level=0;V flow{};
            const float floor_=s.land.Sample(to.x,to.z);
            const bool ground=to.y<floor_+.1f,flood=s.level&&s.level(s.user,to,level,flow)&&to.y<level;
            if(h.Found()||ground||flood||c.flown>6){
                if(c.flown>6&&!h.Found()&&!ground&&!flood){c.gone=true;continue;}
                Arrive(c,h.Found()?h.point:V{to.x,flood?level:std::max(to.y,floor_),to.z},way);
                continue;
            }
            c.at=to;
        }
        // What can be seen of it, in the hand and on its way.
        const float q=c.full,on=c.loose?2.5f:1.f;
        const auto* t=tint[c.kind];
        switch(c.kind){
        case Fire:
            // In the hand a flame of a metre and a half, some 100 kW (Heskestad
            // 1983: .235 Q^.4). On its way it burns what it carries off.
            if(!c.loose)puffs.push_back({c.at,0,.035f*q*q*dt*c.scale,0,.0004f*q*dt,1.1f*q*dt*c.scale,.32f*size});
            else{
                // The air rushing past fans it: it burns up on its way, not at the hand.
                const float up=Ease(c.flown*Length(c.v)/(12.f*size));
                puffs.push_back({c.at,0,1.3f*q*up*dt*c.scale,0,.006f*q*up*dt,9.f*q*up*dt*c.scale,.45f*size});
            }
            break;
        case Cold:puffs.push_back({c.at,0,0,5.f*q*on*dt*c.scale,0,-2.4f*q*on*dt*c.scale,(.4f+.3f*q)*size});break;
        case Rain:puffs.push_back({c.at+V{0,.6f*size,0},0,0,3.f*q*dt*c.scale,0,-.6f*q*dt*c.scale,.7f*size});break;
        case Storm:
            // It crackles between his fingers; just before the stroke a faint
            // leader feels its way (Rakov & Uman 2003).
            if(Roll()<26*dt)Fork(c.at,c.at+V{Swing(),Swing(),Swing()}*((.25f+.75f*q)*size),.005f,3,.08f);
            if(q>.75f&&Roll()<16*dt)Fork(c.at,c.at+(c.target-c.at)*std::min(.9f,.25f+.7f*Roll()),.0035f,5,.06f);
            break;
        case Wind:{
            Active a;a.kind=c.kind|0x200u|c.id<<12;a.radius=2.2f*size;a.length=7.f*size;a.push=11.f*q;a.at=a.from=c.at;a.way=c.look;a.left=.5f*dt;
            active.push_back(a);
            break;}
        default:break;
        }
        if(c.kind!=Water&&c.kind!=Wind&&c.kind!=Earth)glares.push_back({c.at,(5.f+7.f*q)*size,(1.f+(c.kind==Fire||c.kind==Storm?11.f:3.f)*q*q)*c.scale,0,.02f,{t[0],t[1],t[2]}});
    }
    Prune(casts,[](const Cast& c){return c.gone;});
}
void Elements::Balls(Scene& s,float dt){
    water_=s.water;flies_=s.water&&s.water->Airborne();
    hands.clear();
    for(auto& b:balls){
        if(b.down){
            // What is behind goes on into it for as long as it is wide.
            if(!b.ice&&b.age*Length(b.v)<2.2f*b.radius){
                Phys::ForceField f;
                f.type=Phys::ForceField::Gather;f.duration=.1f;f.radius=1.95f*b.radius;f.strength=b.radius;f.thickness=0;
                b.at=b.at+b.v*dt;
                const float c[3]={b.at.x,b.at.y,b.at.z};std::copy_n(c,3,f.center);
                hands.push_back(f);
            }
            continue;
        }
        b.age+=dt;
        const float at[3]={b.at.x,b.at.y,b.at.z},v[3]={b.v.x,b.v.y,b.v.z};
        Phys::ForceField f;
        f.type=Phys::ForceField::Gather;f.duration=.1f;
        std::copy_n(at,3,f.center);std::copy_n(v,3,f.normal);
        if(!b.loose){
            // What is new comes from around it, as drops that run together.
            const float more=4.18879f*b.radius*b.radius*b.radius-b.made,wide=std::max(.5f,b.radius);
            if(more>.004f&&flies_)b.made+=s.water->Blob(at,2.1f*wide,1.25f*wide,more,v,2.5f*wide);
            // Out of the grid each parcel has its place within .45 of the reach
            // of the field, which is the ball (fieldPush in physics_flip.hlsl).
            f.radius=2.25f*wide;f.strength=6.f*wide;f.thickness=220.f;f.direction[1]=.8f;
            hands.push_back(f);
            b.at=b.at+b.v*dt;
            if((b.held-=dt)<=0){b.loose=true;b.age=0;}
        }else{
            // For a moment the hand gives all of it one speed; then only weight.
            if(b.age<=2*dt){f.radius=2.6f*std::max(.5f,b.radius);f.strength=.01f;f.thickness=6000.f;hands.push_back(f);}
            else{
                b.v.y-=Fracture::standardGravity*dt;
                // The air tears a body of water in about its width over its speed times
                // the root of the densities (Nicholls & Ranger 1969), from the skin
                // inwards: metres of it come down whole. A hold without any force says so.
                b.wear+=Length(b.v)*dt/(2*28.8f*std::max(.2f,b.radius));
                f.radius=b.radius*std::max(.8f,1.95f-1.6f*b.wear);f.strength=b.radius;f.thickness=0;
                hands.push_back(f);
            }
            const V to=b.at+b.v*dt;
            const float far_=Length(to-b.at);
            s.water->Wake(to.x,to.z,b.radius+6.f);
            // Five feelers over its width: the middle may go through a door.
            bool met=to.y-.5f*b.radius<s.land.Sample(to.x,to.z);
            if(far_>1.e-4f){
                const V way=(to-b.at)*(1/far_),side=Unit(Cross(way,std::abs(way.y)<.9f?V{0,1,0}:V{1,0,0})),over=Cross(side,way);
                for(int k=0;k<5&&!met;++k){
                    const V off=k?((k&1)?side:over)*(k<3?.6f*b.radius:-.6f*b.radius):V{};
                    met=s.matter.Trace(b.at+off,way,far_+(k?.7f:.85f)*b.radius,{},false,false).Found();
                }
            }
            if(met){
                b.down=true;b.age=0;
                slams.push_back({b.at,b.v,b.made,b.radius});
                noises.push_back({3,b.at,b.radius});
            }
            b.at=to;
        }
        // Cold air takes its heat from the outside in. It is a lump when the
        // shell bears: three tenths of all that has to go (E::kFuse).
        float out=0;
        for(const auto& a:active)if(a.heat<0&&Planar(a.at.x-b.at.x,a.at.z-b.at.z)<a.radius+b.radius)out-=a.heat;
        if(out>0&&b.made>.02f){
            b.chill+=out*3.14159f*b.radius*b.radius*dt/(.3f*334.f*b.made);
            if(b.chill>=1)Freeze(b.id);
        }
    }
    Prune(balls,[](const Ball& b){return b.down&&b.age>4;});
    for(auto& b:balls)if(b.down)b.age+=dt;
}
bool Elements::Hit(U body,V p,float radius,V push){
    const auto at=std::find_if(pieces.begin(),pieces.end(),[&](const Piece& b){return b.id==body&&!b.gone;});
    if(at==pieces.end())return false;
    const auto old=*at;
    at->gone=true;
    const V h=old.half;
    if(old.floe&&std::min(h.x,h.z)<.4f)return true;
    if(!old.floe&&std::min(h.x,std::min(h.y,h.z))<.16f)pours.push_back({old.pose.com,1.05f*pitch,8*h.x*h.y*h.z*.917f,.3f});
    else for(int k=0;k<8;++k){
        const V sign{k&1?1.f:-1.f,k&2?1.f:-1.f,k&4?1.f:-1.f};
        if(old.floe&&(k&2))continue;                             // a plate breaks across, not into layers
        const size_t before=pieces.size();
        V part=h*(.42f+.06f*Roll());
        if(old.floe)part.y=h.y;
        Break(old.pose.com+V{sign.x*h.x,old.floe?0.f:sign.y*h.y,sign.z*h.z}*.5f,part,old.pose.velocity,p,push);
        if(pieces.size()>before)pieces.back().floe=old.floe;
    }
    (void)radius;
    return true;
}

// AI_NAV_CROWN_ELEMENTS_BLOCKS: weight, buoyancy, drag and wind on loose ice,
// and what melts off it. As much water runs from a lump in a step as it lost in
// that step (it used to come all at once, with the last of it), and what swims
// takes its heat out of the water that it swims in.
void Elements::Blocks(Scene& s,float dt){
    for(const U id:loose)s.device.DropPiece(id);
    loose.clear();
    const float cubic=.917f;                                    // t/m^3
    // The water of a lump, to the column under it.
    const auto drains=[&](V p,float tonnes){
        if(!(tonnes>0))return;
        const int gx=int(std::floor((p.x-lower.x)/pitch+.5f)),gz=int(std::floor((p.z-lower.z)/pitch+.5f));
        sum.melted+=tonnes;
        // It comes at the melting point, and what stands there cools down with it.
        if(auto* c=Cell(s.land,p.x,p.z,true);c&&c->ice<=0){
            const float add=tonnes/(pitch*pitch);
            c->celsius-=c->celsius*std::clamp(add/std::max(.02f,c->level+add),0.f,1.f);
        }
        if(s.water&&s.water->Active()&&gx>0&&gz>0&&gx+1<int(nx)&&gz+1<int(nz))
            s.land.trades.push_back({float(U(gx)+U(gz)*nx),tonnes/(pitch*pitch),0,-1});
        else if((spare+=tonnes)>.4f){pours.push_back({p,1.05f*pitch,spare,.4f});spare=0;}
    };
    static std::vector<U> parts;
    static std::vector<Phys::Afloat> rides;
    parts.clear();rides.clear();
    for(auto& b:pieces){
        if(b.gone)continue;
        b.age+=dt;
        if(b.id&&!s.device.PiecePose(b.id,b.pose))continue;     // the first step is still out
        const V p=b.pose.com,h=b.half;
        float kelvin=0;
        V wind=Air(p,kelvin);
        if(s.air)kelvin+=s.air->Kelvin(p.x,p.y,p.z);
        float level=0;V flow{},slope{};
        const float volume=8*h.x*h.y*h.z*b.fill,tall=2*std::cbrt(h.x*h.y*h.z);
        // Four quarters of the plate float for themselves, so that it tips,
        // rights itself and is turned by the stream.
        const auto& q=b.pose.rotation;
        const V ax{1-2*(q.y*q.y+q.z*q.z),2*(q.x*q.y+q.w*q.z),2*(q.x*q.z-q.w*q.y)};
        const V ay{2*(q.x*q.y-q.w*q.z),1-2*(q.x*q.x+q.z*q.z),2*(q.y*q.z+q.w*q.x)};
        const V az{2*(q.x*q.z+q.w*q.y),2*(q.y*q.z-q.w*q.x),1-2*(q.x*q.x+q.y*q.y)};
        // Quarters across the axis that stands most upright; a lump is round, a plate is not.
        const V axis_[3]={ax,ay,az};const float reach_[3]={h.x,h.y,h.z};
        U tall_=1;
        for(U k=0;k<3;++k)if(std::fabs(axis_[k].y)>std::fabs(axis_[tall_].y)+.05f)tall_=k;
        const U one=(tall_+1)%3,two=(tall_+2)%3;
        const float rise[3]={axis_[tall_].y*reach_[tall_],axis_[one].y*reach_[one],axis_[two].y*reach_[two]};
        const float up=b.floe?std::fabs(rise[0])+.5f*(std::fabs(rise[1])+std::fabs(rise[2])):
            .95f*std::sqrt(rise[0]*rise[0]+rise[1]*rise[1]+rise[2]*rise[2]);
        const bool swims=s.plane&&s.plane(s.user,p,level,flow,slope)&&level>p.y-up;
        float drowned=0;                                        // as the solver has it (AI_NAV_PHYSICS_AFLOAT)
        for(int k=0;k<4;++k){
            const V arm=axis_[one]*((k&1?.5f:-.5f)*reach_[one])+axis_[two]*((k&2?.5f:-.5f)*reach_[two]);
            float share=swims?std::clamp((level+Dot(slope,V{arm.x,0,arm.z})-(p.y+arm.y-up))/(2*std::max(.01f,up)),0.f,1.f):0.f;
            if(!b.floe)share*=share*(3-2*share);
            drowned+=.25f*share;
        }
        b.wet=drowned;
        b.soak+=((drowned>.02f?1.f:0.f)-b.soak)*(1-std::exp(-dt*1.2f));
        if(swims&&b.age>2){
            if(p.y-up-s.land.Sample(p.x,p.z)>.12f){++sum.afloat;sum.sunk+=drowned;}
            else ++sum.aground;
        }
        // What each face gives up: to the air above, and to the water below.
        const float season=Season(p.x,p.z),mild=E::kAir+season;
        const float dry=.35f*std::max(0.f,E::kWeather*(mild+std::max(0.f,kelvin)*.5f)+(season!=0?climate.pace*mild:0.f)-(kelvin<-5?.4f:0.f));
        Tile* bath=nullptr;U spot=0;
        const Column* pool=drowned>0?Cell(s.land,p.x,p.z,true,&bath,&spot):nullptr;
        const float wet=pool?E::kBath*std::max(0.f,pool->celsius):0.f;
        const float off=(dry*(1-drowned)+wet*drowned)/(cubic*E::kFusion)*dt;
        // Rims and tips give way sooner than flat sides do, and the last of it goes
        // from all sides together: no disc is left standing, nor a pole.
        const float slim=std::min(h.x,std::min(h.y,h.z)),late=std::max(b.floe?0.f:.5f,std::clamp(1-slim/(b.floe?.18f:.30f),0.f,1.f));
        const auto worn=[&](float side_){return std::max(.001f,side_-off*(1+late*(side_/std::max(.004f,slim)-1)));};
        b.half={worn(h.x),worn(h.y),worn(h.z)};
        const float least=std::min(b.half.x,std::min(b.half.y,b.half.z));
        const bool over=least<(b.floe?.015f:.03f)||p.y<s.land.lower.y-60||b.age>400;
        const float after=over?0.f:8*b.half.x*b.half.y*b.half.z*b.fill,lost=(volume-after)*cubic;
        if(bath&&wet>0)bath->flux[spot]-=wet*drowned*dt*std::min(1.f,4*(h.x*h.y+h.y*h.z+h.z*h.x)/(pitch*pitch));
        if(!b.floe){
            b.rot=std::min(1.f,b.rot+off/std::max(.05f,.55f*b.size));
            drains(p,lost);
            b.film+=(std::clamp(dry/(cubic*E::kFusion)/.012f,0.f,1.f)-b.film)*(1-std::exp(-dt*1.6f));
            b.runs_+=(lost*(1-drowned)/dt-b.runs_)*(1-std::exp(-dt*4));
            // AI_NAV_CROWN_ELEMENTS_UNEVEN: the foot, while it is the foot.
            const float up_[3]={ax.y,ay.y,az.y},wide_[3]={b.half.x,b.half.y,b.half.z};
            U down=0;
            for(U k=1;k<3;++k)if(std::fabs(up_[k])>std::fabs(up_[down]))down=k;
            const U foot=down|(up_[down]<0?4u:0u);
            if(foot!=b.foot){if((b.taper-=dt*1.4f)<=0){b.taper=0;b.foot=foot;}}
            else if(drowned<.6f){
                const float seat=std::max(.1f,std::min(wide_[(down+1)%3],wide_[(down+2)%3]));
                b.taper+=(wet*std::min(1.f,5*drowned)+.35f*dry)/(cubic*E::kFusion)*dt/(.65f*seat);
            }
            // And the waist, twice as fast as a flat side.
            if(b.weak)b.neck+=1.9f*off/std::max(.1f,std::min(wide_[(b.waist+1)%3],wide_[(b.waist+2)%3]));
            if(!over&&least>.14f&&(b.neck>.80f||(b.weak&&b.taper>1)))parts.push_back(U(&b-pieces.data()));
            b.neck=std::min(b.neck,.92f);b.taper=std::min(b.taper,1.f);
            // Its cold goes into the air around it (every other step, for two).
            if(!over&&drowned<.8f&&((turn+b.seed)&1u)&&mild+kelvin>2)
                puffs.push_back({p,0,0,0,0,-2*dt*.35f*8*(h.x*h.y+h.y*h.z+h.z*h.x),std::max(h.x,std::max(h.y,h.z))+.5f});
        }
        if(b.owes>0){const float now=over?b.owes:b.owes*lost/std::max(1.e-6f,volume*cubic);drains(p,now);b.owes-=now;}
        if(over){b.gone=true;continue;}
        const float mass=volume*cubic;
        if(!b.id||std::max({(b.made.x-b.half.x)/b.made.x,(b.made.y-b.half.y)/b.made.y,(b.made.z-b.half.z)/b.made.z})>.14f){
            if(b.id)s.device.DropPiece(b.id);
            b.id=pieceBase+1+(serial++%0xfffeu);
            b.pose.at=b.pose.com;b.pose.mass=mass;b.heavy=mass;
            // A lump is smaller than its box, and the solver only knows boxes: a little less.
            const float hold=b.fill<1?.80f:1.f;
            float side_[3]={hold*b.half.x,hold*b.half.y,hold*b.half.z};
            if(!b.floe)for(U k=0;k<3;++k)if(k!=(b.foot&3u))side_[k]*=1-.30f*b.taper;    // it stands on less, and falls over
            const V solid{std::max(.05f,side_[0]),std::max(.05f,side_[1]),std::max(.05f,side_[2])};
            // Cold ice holds on to cold ice; wet, it is as slippery as it gets.
            const float holds=b.floe?.09f:std::max(.05f,.34f-4.f*b.rot);
            if(!s.device.AddPiece(b.id,solid,b.pose,mass/(8*solid.x*solid.y*solid.z),holds)){b.gone=true;b.id=0;continue;}
            b.made=b.half;
        }
        // Ice is but a twelfth lighter than water: what it pushes aside goes by the
        // weight that the solver has, else all that thaws would go down.
        if(swims){
            Phys::Afloat f;
            f.id=b.id;f.level=level;f.flow[0]=flow.x;f.flow[1]=flow.z;f.slope[0]=slope.x;f.slope[1]=slope.z;
            f.half[0]=h.x;f.half[1]=h.y;f.half[2]=h.z;
            f.volume=b.heavy/cubic;f.drag=1.1f;f.round=!b.floe;
            rides.push_back(f);
        }
        if(Dot(wind,wind)>1){
            const V rel=wind-b.pose.velocity;
            s.device.PushPiece(b.id,rel*(.5f*.0012f*1.1f*tall*tall*Length(rel)),p,dt);   // loads add up: no longer than the step
        }
    }
    s.device.Float(rides.data(),U(rides.size()));
    for(const U k:parts)if(!pieces[k].gone&&pieces.size()+2<=mostPieces){const V at=pieces[k].pose.com;drains(at,Split(k)*cubic);}
    for(auto& b:pieces)if(b.gone&&b.id){loose.push_back(b.id);b.id=0;}
    Prune(pieces,[](const Piece& b){return b.gone;});
}

// AI_NAV_CROWN_ELEMENTS_RAIN: parcels of rain. On the way down each takes the
// temperature of the air that it falls through, and is hail if that was cold
// for long enough.
// AI_NAV_CROWN_ELEMENTS_WALLS: fire on stone, and water on hot stone. Walls
// are not a grid; a face is made where the first heat arrives.
Elements::Face* Elements::Warm(V p,V n,float energy,float wood){
    constexpr float width=1.5f;
    // By a point a little inside; pilasters and joints are the same face as the
    // wall behind them, up to a cell deeper or shallower.
    const V in=p-n*.4f;
    const float along[3]={std::abs(n.x),std::abs(n.y),std::abs(n.z)};
    const int axis=along[0]>=along[1]&&along[0]>=along[2]?0:along[1]>=along[2]?1:2;
    int cell[3]={int(std::floor(in.x/width)),int(std::floor(in.y/width)),int(std::floor(in.z/width))};
    const bool back=(axis==0?n.x:axis==1?n.y:n.z)<0;
    const auto key=[&](int deeper){
        std::uint64_t k=std::uint64_t(axis*2+int(back))<<60;
        for(int e=0;e<3;++e)k|=std::uint64_t(U(cell[e]+(e==axis?deeper:0)+(1<<19))&0xfffffu)<<(20*e);
        return k;
    };
    auto it=faceAt_.end();
    for(const int deeper:{0,1,-1})if((it=faceAt_.find(key(deeper)))!=faceAt_.end())break;
    if(it==faceAt_.end()){
        if(faces.size()>=1500){
            // Room comes from what lies about, cold and burnt out.
            const auto old=std::find_if(faces.begin(),faces.end(),[](const Face& f){return f.loose&&!f.lit&&!f.gone&&f.skin.celsius<60;});
            if(old!=faces.end())old->gone=true;
            return nullptr;
        }
        faces.push_back({p,n});faces.back().key=key(0);
        it=faceAt_.emplace(key(0),U(faces.size()-1)).first;
        if(wood>0){
            auto& f=faces.back();
            // Two sides burn: each has half of it. Knots and damp make each piece its own.
            f.wood=true;f.fuel=std::clamp(.5f*wood+.03f,.08f,.25f);f.moist=.12f;
            f.begins=E::Of(E::Stuff::Timber).ignites*(.96f+.16f*(.5f+.5f*Scatter(U(f.key^f.key>>31)).x));
            // The other side of a board that burns, and what one that burned through had behind
            // it, were in the same fire: as dry, and warm. Along a wall it has to get there itself.
            for(const auto& o:faces)if(o.wood&&o.moist<=0&&o.key!=f.key&&(o.loose||o.fuel<=0||Dot(o.n,n)<.5f)&&Length((o.loose?o.home:o.p)-p)<1.7f){
                f.moist=0;f.skin.celsius=std::max(f.skin.celsius,std::min(o.skin.celsius,250.f));f.soot=std::max(f.soot,.5f);
                break;
            }
        }
    }
    auto& f=faces[it->second];
    if(f.wood){
        const auto& n=E::Of(E::Stuff::Timber);
        f.skin.celsius=std::min(f.skin.celsius+energy/(width*width)/(n.density*n.capacity*E::kBoard),f.moist>0?100.f:950.f);
        hot=std::max(hot,1u);
        return &f;
    }
    E::Shock(f.skin,E::Of(E::Stuff::Limestone),energy/(width*width),E::kQuench,0);
    return &f;
}
// AI_NAV_CROWN_ELEMENTS_CARRIED. Heat, soot and what is left to burn belong to the
// material: what breaks off takes them along, and burns or cools where it comes to lie.
void Elements::Attach(Scene& s,Face& f,U tile){
    if(f.cell!=~0u||f.loose)return;
    f.home=f.p;f.homeward=f.n;f.cell=s.device.CellAt(tile,f.p-f.n*.05f);
}
void Elements::Carry(Scene& s){
    bool changed=false;
    for(auto& f:faces)if(f.cell!=~0u&&!f.gone){
        V p=f.home,n=f.homeward;
        const U how=s.device.Follow(f.cell,p,n);
        if(how==2)f.gone=true;
        else if(how==1){
            // Its place in the wall is free for what stands there next.
            if(!f.loose){f.loose=changed=true;f.key=0;f.rain=1;f.skin.cracked=std::min(f.skin.cracked,E::kLoose-.01f);}
            f.p=p;f.n=n;
        }
    }
    for(const auto& f:faces)changed|=f.gone;
    if(!changed)return;
    Prune(faces,[](const Face& f){return f.gone;});
    faceAt_.clear();
    for(U k=0;k<faces.size();++k)if(!faces[k].loose)faceAt_[faces[k].key]=k;
}
void Elements::Loosened(V p,float radius){
    for(auto& f:faces)if(!f.loose&&Length(f.p-p)<radius)f.skin.cracked=0;
}
bool Elements::Charred(V p){
    const auto key=[](int x,int y,int z){return std::uint64_t(U(x)&0x1fffffu)|std::uint64_t(U(y)&0x1fffffu)<<21|std::uint64_t(U(z)&0x1fffffu)<<42;};
    const auto cell=[](float v){return int(std::floor(v/2.5f));};
    if(charAt_!=turn){
        charAt_=turn;char_.clear();
        for(const auto& f:faces)if(f.wood&&f.soot>.35f)char_.insert(key(cell(f.p.x),cell(f.p.y),cell(f.p.z)));
    }
    if(char_.empty())return false;
    for(int x=-1;x<2;++x)for(int y=-1;y<2;++y)for(int z=-1;z<2;++z)
        if(char_.count(key(cell(p.x)+x,cell(p.y)+y,cell(p.z)+z)))return true;
    return false;
}
void Elements::Walls(Scene& s,float dt){
    if(!faces.empty())Carry(s);
    constexpr float area=1.5f*1.5f;
    const auto stone=[&](V from,V way,float reach,float energy){
        const auto h=s.matter.Trace(from,way,reach,{},false,false);
        if(h.tile==~U{}||h.body)return;
        const auto& c=s.matter.contact[h.tile];
        if(c.timber&&s.matter.structures[c.structure].use==Use::Garden)return;
        const V d=c.volume.Bounds().Span();
        if(auto* f=Warm(h.point,h.normal,energy,c.timber?std::fabs(h.normal.x)*d.x+std::fabs(h.normal.y)*d.y+std::fabs(h.normal.z)*d.z:0.f))Attach(s,*f,h.tile);
    };
    // Weather as hot as an oven touches all of a wooden house, not only what a ray finds:
    // it feels its way over it, some places in each step.
    if(climate.radius>0&&climate.celsius>90&&climate.age>kNotice&&!boards_.empty())for(int k=0;k<40;++k){
        const auto& b=boards_[std::min(U(boards_.size()-1),U(Roll()*boards_.size()))];
        const V d=b.hi-b.lo;
        if(Season(b.lo.x+.5f*d.x,b.lo.z+.5f*d.z)<80)continue;
        const float all[3]={d.y*d.z,d.x*d.z,d.x*d.y};
        float pick=Roll()*(all[0]+all[1]+all[2]);
        const int axis=pick<all[0]?0:pick<all[0]+all[1]?1:2;
        const float side=Roll()<.5f?-1.f:1.f;
        V n{},p{b.lo.x+d.x*Roll(),b.lo.y+d.y*Roll(),b.lo.z+d.z*Roll()};
        (axis==0?n.x:axis==1?n.y:n.z)=side;
        (axis==0?p.x:axis==1?p.y:p.z)=axis==0?(side<0?b.lo.x:b.hi.x):axis==1?(side<0?b.lo.y:b.hi.y):(side<0?b.lo.z:b.hi.z);
        stone(p+n*.35f,n*-1.f,.6f,0);
    }
    // The breath of a flame, a ray for every few square metres of it.
    for(const auto& a:active){
        if(a.heat<=0||a.length<=0)continue;
        const float far_=Length(a.at-a.from);
        if(far_>a.length||far_<.5f)continue;
        const float wide=.35f*a.radius+far_/7.f,all=a.heat*(1-.6f*far_/a.length)*3.14159f*wide*wide*dt;
        const V right=Unit(Cross(a.way,std::abs(a.way.y)<.9f?V{0,1,0}:V{1,0,0})),up=Cross(right,a.way);
        const int n=std::clamp(int(.3f*wide*wide),6,24);
        for(int k=0;k<n;++k){
            const float r=wide*std::sqrt(Roll()),turn=6.2831853f*Roll();
            const V to=a.at+right*(r*std::cos(turn))+up*(r*std::sin(turn))-a.from;
            stone(a.from,Unit(to),a.length,all/n);
        }
    }
    // What burns near by shines on it, at the pace of flames.
    float fuel=0;
    for(const auto& p:puffs)fuel+=p.vapour;
    if(fuel>0){
        constexpr int n=8;
        float next=fuel*Roll()/n;int k=0;
        for(const auto& p:puffs){
            for(next-=p.vapour;next<0&&k<n;next+=fuel/n,++k){
                V way{Swing(),.8f*Swing(),Swing()};
                if(Length(way)<.1f)way={0,1,0};
                stone(p.p,Unit(way),5.f,.3f*16.f*fuel/n);
            }
            if(k>=n)break;
        }
    }
    hot=0;
    if(faces.empty())return;
    // A few of them each step: is there still a wall, and does rain reach it?
    for(int k=0;k<8;++k){
        auto& f=faces[look_=(look_+1)%U(faces.size())];
        if(f.cell==~0u&&s.matter.Trace(f.p+f.n*.5f,f.n*-1.f,1.3f,{},false,false).tile==~U{}){f.gone=true;continue;}
        if(f.loose)continue;
        // It slants a little: the eaves keep only what is close under them dry.
        f.rain=s.matter.Trace(f.p+f.n*.5f,Unit(f.n*.45f+V{0,1,0}),30.f,{},false,false).tile==~U{}?1.f:0.f;
    }
    const auto& n=E::Of(E::Stuff::Limestone);
    for(size_t k=0;k<faces.size();++k){
        auto& f=faces[k];
        if(f.wood){Timber(s,f,dt);continue;}
        auto& t=f.skin;
        const float gas=s.air?s.air->Kelvin(f.p.x+.6f*f.n.x,f.p.y+.6f*f.n.y,f.p.z+.6f*f.n.z)+E::kAir:E::kAir;
        const float k4=(t.celsius+273)*(t.celsius+273)*(t.celsius+273)*(t.celsius+273);
        float energy=-(E::kStill*(t.celsius-E::kAir)+5.67e-14f*(k4-6.88e9f))*dt,film=E::kStill;
        if(std::fabs(gas-E::kAir)>4)energy+=.05e-3f*E::kFlamePace*(gas-t.celsius)*dt;
        if(gas>350)f.soot=std::min(1.f,f.soot+.35f*dt);
        // Water that reaches it: 1 as much as can boil there.
        float wet=0,most=1.e9f;
        for(const auto& a:active){
            const float flat=Planar(f.p.x-a.at.x,f.p.z-a.at.z);
            if(a.water>0&&flat<a.radius+1.5f&&f.p.y<a.at.y+a.radius+1.5f)wet=1;
            else if(a.rain>0&&flat<a.radius&&f.p.y<a.at.y+skyline&&f.rain>0&&wet<=0){
                // Most of what falls past a wall within reach of it runs down it.
                wet=1;most=.7f*a.rain/(3.14159f*a.radius*a.radius)*(E::kBoiling+356.f);
            }
            if(a.heat<0&&a.every<=0&&Length(f.p-a.at)<a.radius){energy+=std::max(a.heat,-.1f*(t.celsius+60))*dt;film=E::kQuench;}
        }
        float level=0;V flow{};
        if(wet<=0&&t.celsius>60&&s.level(s.user,f.p+f.n*.3f,level,flow)&&level>f.p.y)wet=1;
        if(wet>0&&t.celsius>E::kAir){
            const float away=std::min(E::kQuench*(t.celsius-E::kAir),most)*dt;
            energy-=away;film=E::kQuench;
            f.soot=std::max(0.f,f.soot-.04f*dt);
            if(t.celsius>100)puffs.push_back({f.p+f.n*.9f,0,0,std::min(60.f*dt*area,away*area/E::kBoiling*E::kSteam),0,0,1.1f});
        }
        E::Shock(t,n,energy,film,dt);
        hot+=std::fabs(t.celsius-E::kAir)>4;
    }
    if(std::any_of(faces.begin(),faces.end(),[](const Face& f){return f.gone;})){
        Prune(faces,[](const Face& f){return f.gone;});
        faceAt_.clear();
        for(U k=0;k<faces.size();++k)if(!faces[k].loose)faceAt_[faces[k].key]=k;
    }
}
// AI_NAV_CROWN_ELEMENTS_IGNITION: a metre and a half of a wooden wall. The gas in
// front of it and what shines on it (Warm) heat it; dry, and hot enough, it burns;
// it goes on only while its own flame, or its neighbours', keep it that hot.
void Elements::Timber(Scene& s,Face& f,float dt){
    constexpr float area=1.5f*1.5f;
    const auto& n=E::Of(E::Stuff::Timber);
    float& t=f.skin.celsius;
    // What lies in a heap burns upwards, whichever way it has turned.
    const V out=f.loose?f.p+f.n*.2f+V{0,.6f,0}:f.p+f.n*.6f,flame=f.loose?f.p+f.n*.2f+V{0,.5f,0}:f.p+f.n*.75f;
    const float mild=E::kAir+Season(f.p.x,f.p.z),gas=(s.air?s.air->Kelvin(out.x,out.y,out.z):0.f)+mild;
    const float holds=n.density*n.capacity*E::kBoard;                // MJ/(m^2 K)
    float to=.05e-3f*E::kFlamePace*(gas-t)*dt/holds;
    // What burns on it warms it too, less than it takes to keep a single board alight.
    if(f.lit)to+=.62f*(1150-t)*(1-std::exp(-dt/6.f));
    bool wet=false;
    for(const auto& a:active){
        const float flat=Planar(f.p.x-a.at.x,f.p.z-a.at.z);
        if(a.water>0&&flat<a.radius+1.5f&&f.p.y<a.at.y+a.radius+1.5f)wet=true;
        else if(a.rain>0&&flat<a.radius&&f.p.y<a.at.y+skyline&&f.rain>0)wet=true;
        if(a.heat<0&&a.every<=0&&Length(f.p-a.at)<a.radius)to+=std::max(a.heat,-.1f*(t+60))*dt/holds;
    }
    float level=0;V flow{};
    if(!wet&&t>60&&s.level(s.user,f.p+f.n*.3f,level,flow)&&level>f.p.y)wet=true;
    t=std::clamp(t+to,-60.f,950.f);
    if(wet){
        if(t>100)puffs.push_back({f.p+f.n*.9f,0,0,std::min(50.f*dt*area,(t-100)*holds*area/E::kBoiling*E::kSteam*8),0,0,1.1f});
        t+=(std::min(t,60.f)-t)*(1-std::exp(-dt*3));
        f.moist=std::min(.25f,f.moist+.10f*dt);f.lit=false;
    }else if(f.moist>0&&t>=99){
        // Its water boils off before it gets any hotter.
        const float dry=std::min(f.moist,dt*std::max(gas-100,f.lit?600.f:0.f)/4000.f);
        f.moist-=dry;if(f.moist<1.e-4f)f.moist=0;
        if(f.moist>0)t=std::min(t,100.f);
        puffs.push_back({f.p+f.n*.8f,0,0,dry*4.f*area,0,0,1.f});
    }
    // From some 200 degrees it turns brown and smokes; black where it has burned.
    const float smoulders=std::clamp((t-190)/(f.begins-190),0.f,1.f);
    f.soot=std::min(1.f,std::max(f.soot,f.soot+(f.lit?.45f:.16f*smoulders*(f.soot<.6f))*dt));
    if(!f.lit&&smoulders>.05f&&!wet)puffs.push_back({f.p+f.n*.8f,0,0,.08f*smoulders*area*dt,.05f*smoulders*area*dt,0,1.1f});
    const bool was=f.lit;
    f.lit=!wet&&f.fuel>0&&f.moist<=0&&t>(was?.86f:1.f)*f.begins;
    if(f.lit){
        if(!was){++sum.wakes;static U said=0;if(said++<8)std::printf("[Elements] wood at %.1f,%.1f,%.1f takes fire at %.0f C, air %.0f C\n",f.p.x,f.p.y,f.p.z,t,gas);}
        const float pace=std::clamp((t-.8f*f.begins)/250.f,.25f,1.f);
        f.fuel-=E::kChars*pace*dt;
        const float mj=E::kBlaze*pace*area*dt;
        sum.burnt+=mj;
        // A flame a metre wide comes off in puffs, 1.5 / sqrt(D) of them a second.
        const float beat=std::max(0.f,1+1.3f*std::sin(.11f*float(turn)+7.3f*(f.p.x+f.p.y+f.p.z)))/1.04f;
        puffs.push_back({flame+V{.7f*Swing()*(1-std::fabs(f.n.x)),.6f*Swing()*(1-std::fabs(f.n.y)),.7f*Swing()*(1-std::fabs(f.n.z))},0,beat*mj/16,0,.02f*mj,.12f*mj,.8f});
        Shed(f.p+f.n*.4f,.7f,mj,.9f);
        if(f.fuel<=0&&!f.loose)f.skin.cracked=1;       // burned through: it comes out of the wall
    }else if(f.fuel<=0&&!f.loose&&(f.spent+=dt)>2){f.spent=0;f.skin.cracked=1;}      // it still hangs there
    hot+=std::fabs(t-mild)>4||f.lit||mild>60;
}

// What a fire of so many MJ breaks off and carries up: few large chips among many
// small ones, as a power law, the way they are found on the ground downwind.
void Elements::Shed(V p,float radius,float mj,float share){
    float n=share*mj;
    n=std::floor(n)+(Roll()<n-std::floor(n)?1.f:0.f);
    for(;n>=1&&embers.size()<mostEmbers;n-=1){
        Ember e;
        e.p=p+Scatter(++serial)*(.85f*radius);e.seen=e.p;
        e.v={1.6f*Swing(),2.f+3.f*Roll(),1.6f*Swing()};
        e.size=std::min(.045f,.003f*std::pow(std::max(1.e-4f,Roll()),-1/2.2f));
        e.celsius=880;e.seed=serial;
        embers.push_back(e);++sum.embers;
    }
}
// AI_NAV_CROWN_ELEMENTS_EMBERS. They go with the air, sink through it by their size
// and glow away. What one comes down on burns if the heat that it has left is enough
// for a spot that keeps itself alight; else there is a small black mark.
void Elements::Embers(Scene& s,float dt){
    const auto mark=[&](V p,V n,float r,bool takes){
        if(spots.size()>=mostSpots){
            const auto old=std::find_if(spots.begin(),spots.end(),[](const Spot& a){return !a.takes;});
            if(old==spots.end())return;
            spots.erase(old);
        }
        spots.push_back({p,n,r,1.f,takes});
    };
    U k=0;
    for(auto& e:embers){
        ++k;
        e.left-=dt/E::EmberLasts(e.size)*(e.down?.7f:1.f);
        e.celsius=e.down?std::max(200.f,e.celsius-90*dt):e.celsius;
        if(e.down)continue;
        float kelvin=0;
        V wind=Air(e.p,kelvin);
        if(s.air){float w[3]={};s.air->Wind(e.p.x,e.p.y,e.p.z,w);const V a{w[0],w[1],w[2]};if(Dot(a,a)>Dot(wind,wind))wind=a;}
        const float sinks=E::EmberSinks(e.size*std::sqrt(std::max(.1f,e.left)));
        // Chips flutter: a little to the side, by their own number and time.
        const float flap=6.2831853f*(float(e.seed&255u)/255.f+e.left*(3.f+float(e.seed>>8&7u)));
        const V to=wind+V{1.1f*std::cos(flap),-sinks,1.1f*std::sin(flap)};
        e.v=e.v+(to-e.v)*(1-std::exp(-dt*9.8f/sinks));
        e.p=e.p+e.v*dt;
        const float ground=s.land.Sample(e.p.x,e.p.z);
        V n{0,1,0};
        U board=~0u;
        // Walls and roofs, for a quarter of them in each step.
        if((k+turn)%4==0||e.p.y<ground){
            const V path=e.p-e.seen;
            const float run=Length(path);
            if(run>.01f){
                const auto hit=s.matter.Trace(e.seen,path*(1/run),run,{},false,false);
                if(hit.tile!=~U{}){
                    const auto& c=s.matter.contact[hit.tile];
                    // Off a wall it drops; it stays where it can lie.
                    if(hit.normal.y<.5f&&Roll()<.7f){e.p=hit.point+hit.normal*.05f;e.v=hit.normal*.6f;e.seen=e.p;continue;}
                    e.p=hit.point;n=hit.normal;e.down=true;
                    if(!hit.body&&c.timber&&s.matter.structures[c.structure].use!=Use::Garden)board=hit.tile;
                }
            }
            e.seen=e.p;
        }
        if(!e.down&&e.p.y>ground)continue;
        const bool earth=!e.down;
        if(earth){e.p.y=ground+.01f;e.down=true;}
        e.v={};++sum.landed;
        const float kj=E::EmberGives(e.size,e.celsius,e.left);
        const auto* c=earth?At(e.p):nullptr;
        float level=0;V flow{};
        if(earth&&(c&&(c->ice>0||c->wet>0)||s.level(s.user,e.p+V{0,.05f,0},level,flow)&&level>e.p.y)){e.left=0;continue;}
        if(earth){
            const auto& grass=E::Of(E::Stuff::Grass);
            const int gx=int(std::floor((e.p.x-lower.x)/pitch+.5f)),gz=int(std::floor((e.p.z-lower.z)/pitch+.5f));
            const float green=gx<0||gz<0||U(gx)>=nx||U(gz)>=nz||grass_.empty()?0.f:c?c->grass:grass_[U(gx)+size_t(U(gz))*nx];
            const float r=E::SpotRadius(kj,E::Kindling(grass,.6f,c?c->blade:E::kAir,.10f*Damp(U(gx),U(gz))));
            const bool takes=green>.25f&&r>E::kCatchesGrass;
            if(takes){++sum.caught;static U said=0;if(said++<12)std::printf("[Elements] an ember of %.0f mm, %.1f kJ, takes in the grass at %.0f,%.0f (%u landed)\n",1000*e.size,kj,e.p.x,e.p.z,sum.landed);}
            mark(e.p,s.land.SurfaceNormal(e.p.x,e.p.z),std::max(.03f,r),takes);
        }else if(board!=~0u){
            const V d=s.matter.contact[board].volume.Bounds().Span();
            auto* f=Warm(e.p,n,1.e-3f*kj,std::fabs(n.x)*d.x+std::fabs(n.y)*d.y+std::fabs(n.z)*d.z);
            if(f)Attach(s,*f,board);
            const auto& wood=E::Of(E::Stuff::Timber);
            const float r=E::SpotRadius(kj,E::Kindling(wood,wood.density*1.f,f?f->skin.celsius:E::kAir,f?f->moist:.12f));
            const bool takes=f&&f->fuel>0&&r>E::kCatchesBoard;
            if(takes){
                ++sum.caught;f->moist=0;f->skin.celsius=std::max(f->skin.celsius,1.15f*f->begins);
                std::printf("[Elements] an ember of %.0f mm takes on wood at %.1f,%.1f,%.1f\n",1000*e.size,e.p.x,e.p.y,e.p.z);
            }
            mark(e.p,n,std::max(.03f,r),false);
        }
    }
    Prune(embers,[](const Ember& e){return e.left<=0||e.p.y<-500;});
    for(auto& a:spots){
        a.glow=std::max(0.f,a.glow-dt/1.2f);
        if(!a.takes)continue;
        // Fire in grass creeps outwards, faster the wider its front is, and with the wind.
        Tile* t;U cell;
        auto* c=Cell(s.land,a.p.x,a.p.z,true,&t,&cell);
        if(!c||c->grass<=.05f||c->burning>0||c->wet>0||c->ice>0){a.takes=false;continue;}
        float kelvin=0;
        const float blow=Length(Air(a.p,kelvin)),creeps=std::min(1.2f,.10f+.35f*a.r+.03f*blow),r0=a.r;
        a.r+=creeps*dt;a.glow=1;t->calm=0;
        const float mj=3.14159f*(a.r*a.r-r0*r0)*.6f*E::Of(E::Stuff::Grass).burns*c->grass;
        const V d=Scatter(++serial);
        puffs.push_back({a.p+V{a.r*d.x,.35f,a.r*d.z},0,mj/16,0,.02f*mj,.15f*mj,.6f});
        if(a.r>.55f*pitch){c->burning=E::Of(E::Stuff::Grass).lasts;c->blade=600;a.takes=false;}
    }
}

const Elements::Face* Elements::Spent() const {
    const Face* worst=nullptr;
    for(const auto& f:faces)if(!f.gone&&!f.loose&&f.skin.cracked>=E::kLoose&&(!worst||f.skin.cracked>worst->skin.cracked))worst=&f;
    return worst;
}
void Elements::Bare(V p,float radius){for(auto& f:faces)if(Length(f.p-p)<radius)f.gone=true;hot=std::max(hot,1u);}

void Elements::Falling(Scene& s,float dt){
    std::unordered_map<U,std::pair<V,float>> landed;
    constexpr float memory=.5f;
    shower_.volume*=std::exp(-dt/memory);
    for(auto& d:drops){
        d.age+=dt;
        if(d.down){continue;}
        float kelvin=0;
        const V wind=Air(d.p,kelvin);
        // A drop of 4.6 mm falls at 9 m/s. Stones of 4 to 10 cm, as they are drawn, at
        // 110 sqrt(D): a rough lump of ice falls slower than a smooth ball of its size.
        const float terminal=d.frozen>.5f?110.f*std::sqrt(.04f+.06f*float(d.seed*2654435761u>>24)/255.f):9.f;
        d.v.y+=(-terminal-d.v.y)*(1-std::exp(-dt*gravity/terminal));
        const float along=1-std::exp(-dt*1.1f);
        d.v.x+=(wind.x-d.v.x)*along;d.v.z+=(wind.z-d.v.z)*along;d.v.y+=wind.y*along;
        // A shower of millimetre drops trades its heat in a second or two.
        const float flux=(E::kAir+kelvin-d.celsius)*(1-std::exp(-dt*1.4f));
        // At the melting point heat goes into the ice and not into degrees. It
        // freezes at the pace of this world, and thaws like the stone it is.
        float heat=flux;
        if(d.frozen<=0){d.celsius+=flux;heat=std::min(0.f,d.celsius);}
        if(heat<0&&d.frozen<1||heat>0){
            d.frozen=std::clamp(d.frozen-heat*4.19f/E::kFusion*(heat<0?6.f:.4f),0.f,1.f);
            d.celsius=d.frozen<1?0.f:-1.f;
        }
        const V next=d.p+d.v*dt;
        float floor=s.land.Sample(next.x,next.z);
        const V path=next-d.p;
        const float run=Length(path);
        if(run>0){
            const auto hit=s.matter.Trace(d.p,Unit(path),run,{.05f,.05f,.05f},false,false);
            if(hit.Found())floor=std::max(floor,hit.point.y);
        }
        d.p=next;
        if(d.p.y>floor)continue;
        if(d.frozen>.5f&&d.v.y<-6){      // a stone leaps up again, once
            d.p.y=floor+.02f;d.v={d.v.x*.3f+1.3f*Swing(),-d.v.y*(.12f+.14f*Roll()),d.v.z*.3f+1.3f*Swing()};
            continue;
        }
        d.p.y=floor;d.down=true;d.age=0;
        const float volume=d.cube*d.cube*d.cube;
        Tile* t;U k;
        auto* c=Cell(s.land,d.p.x,d.p.z,d.frozen>.5f||!tiles.empty()&&At(d.p),&t,&k);
        if(d.frozen>.5f){
            // Hail lies where it fell, as a thin rough cover of ice.
            if(c&&floor<s.land.Sample(d.p.x,d.p.z)+.3f){
                const float lay=volume/(pitch*pitch*c->Dense());
                c->ice+=lay;c->hail+=lay;sum.frozen+=volume;c->celsius=std::min(c->celsius,-1.f);}
        }else{
            if(c)c->wet=20;
            const int gx=int((d.p.x-lower.x)/(2*pitch)),gz=int((d.p.z-lower.z)/(2*pitch));
            auto& pool=landed[U(gx)|U(gz)<<16];
            pool.first=d.p;pool.second+=volume;
            auto& w=shower_;
            if(w.volume<1.e-4f)w={0,d.p.x,d.p.z,9};
            w.volume+=volume;
            const float share=std::min(.2f,volume/w.volume),ox=d.p.x-w.x,oz=d.p.z-w.z;
            w.x+=share*ox;w.z+=share*oz;w.off+=share*(ox*ox+oz*oz-w.off);
        }
    }
    Prune(drops,[](const Drop& d){return d.down&&(d.frozen<=.5f||d.age>2.5f)||d.p.y<-500;});
    if(s.mix){                               // a disc with the same spread
        const float r2=2*std::max(1.f,shower_.off);
        s.mix->Rain(shower_.x,shower_.z,std::sqrt(r2),shower_.volume>.01f?shower_.volume/(memory*3.14159f*r2):0.f);
    }
    // Rain puddles where it falls. A few cups at a time are saved up.
    static float saved=0;
    for(const auto& [_,pool]:landed)saved+=pool.second;
    if(saved>.3f&&!landed.empty()){
        const auto& pool=std::max_element(landed.begin(),landed.end(),[](const auto& a,const auto& b){
            return a.second.second!=b.second.second?a.second.second<b.second.second:a.first<b.first;})->second;
        pours.push_back({pool.first,2.f*pitch,saved,.5f});saved=0;
    }
}

// The sprays of a crown go one after another; each blackens and shrinks to its twig.
void Elements::Show(Fracture::Device& device,const Look& look){
    if(!look.facings.empty())device.Decorate(look.facings);
    for(const auto& k:look.stems)device.Lean(k.tile,*k.built,k.upright?nullptr:k.off);
}
void Elements::Straighten(Fracture::Device& device,const Matter& matter,const std::vector<U>& of){
    Look look;
    for(const U tree:of){
        const auto at=std::lower_bound(trees.begin(),trees.end(),tree,[](const Tree& a,U b){return a.index<b;});
        if(at==trees.end()||at->index!=tree)continue;
        at->bend={};at->wind=0;
        Leaves(look,matter,*at,at->drawn);
    }
    Show(device,look);
}
void Elements::Leaves(Look& look,const Matter& matter,Tree& t,float left) const {
    if(left<=0&&t.drawn>0)std::printf("[Elements] crown %u is bare, %zu sprays at %.0f,%.0f,%.0f\n",t.index,matter.trees[t.index].lobes.size(),t.p.x,t.p.y,t.p.z);
    t.drawn=left;
    const auto& canopy=matter.trees[t.index];
    const auto& lobes=canopy.lobes;
    // The line of the stem: it turns more and more towards its thin end, so the
    // foot stands still and the crown goes the whole way.
    const float lean=Planar(t.bend.lean[0],t.bend.lean[1]);
    const bool bent=canopy.stem!=~0u&&(lean>1.e-4f||t.wind>1);
    constexpr int parts=16;
    constexpr float power=1.4f;
    const float tall=std::max(1.f,t.p.y-canopy.foot.y),full=1.7f*tall,most=std::min(1.45f,(power+1)*lean);
    const V way=lean>1.e-4f?V{t.bend.lean[0]/lean,0,t.bend.lean[1]/lean}:V{1,0,0},axis{way.z,0,-way.x};
    float out[parts+1]{},high[parts+1]{};
    for(int k=1;k<=parts;++k){
        const float a=std::min(1.5f,most*std::pow(std::min(1.f,(k-.5f)/parts*full/tall),power)),ds=full/parts;    // above the load nothing bends it
        out[k]=out[k-1]+ds*std::sin(a);high[k]=high[k-1]+ds*std::cos(a);
    }
    const auto put=[&](Fracture::Facing f,float flutter){
        const V d=f.centre-canopy.foot;
        const float h=std::clamp(d.y/full,0.f,1.f)*parts;const int k=std::min(parts-1,int(h));
        const float a=std::min(1.5f,most*std::pow(std::clamp(d.y/tall,0.f,1.f),power))+flutter,c=std::cos(a),s=std::sin(a);
        const auto turn=[&](V v){return v*c+Cross(axis,v)*s+axis*(Dot(axis,v)*(1-c));};
        const float low=std::min(0.f,d.y);
        f.centre=canopy.foot+way*(out[k]+(h-k)*(out[k+1]-out[k]))+V{0,high[k]+(h-k)*(high[k+1]-high[k])+low,0}+turn({d.x,0,d.z});
        f.x=turn(f.x);f.y=turn(f.y);f.z=turn(f.z);
        return f;
    };
    // The boughs are thin: long before the stem gives they swing round into the wind,
    // as its square, each from where it points: those to the sides sweep back, the top
    // lies over, and the ones that already trail behind stay as they are (Vogel).
    const float gust=.10f*std::min(1.f,t.wind/20.f),laid=std::min(.55f,3.6e-4f*t.wind*t.wind);
    const float blows=Planar(t.way.x,t.way.z);
    const V down=blows>.01f?V{t.way.x/blows,0,t.way.z/blows}:way;
    if(bent||t.dressed){
        for(const auto& [k,f]:canopy.bark)look.facings.emplace_back(k,bent?put(f,0):f);
        const auto off=[&](float up){const float h=std::clamp(up/full,0.f,1.f)*parts;const int k=std::min(parts-1,int(h));return out[k]+(h-k)*(out[k+1]-out[k]);};
        const float mid=off(canopy.clear),top=off(canopy.peak);
        look.stems.push_back({canopy.stem,&canopy.finish[0],{0,0,way.x*mid,way.z*mid},!bent});
        look.stems.push_back({canopy.tile,&canopy.finish[1],{way.x*mid,way.z*mid,way.x*top,way.z*top},!bent});
    }
    for(size_t k=0;k<lobes.size();++k){
        const auto& b=lobes[k];
        const float turn=std::fmod(float(k)*.618034f+.37f*float(t.index%7),1.f);     // a different order in each
        const float now=left>=1?1.f:Ease((left-.72f*turn)/.28f);
        if(now==b.left&&!bent&&!t.dressed)continue;
        b.left=now;
        V out_{};
        if(bent)for(const auto& leaf:b.leaf)out_=out_+(leaf.second.centre-b.pin);
        const float far_=Length(out_);
        const V turns=far_>1.e-3f?Cross(out_*(1/far_),down):V{};
        const float broad=Length(turns);
        const V hinge=broad>.02f?turns*(1/broad):V{down.z,0,-down.x};
        for(size_t j=0;j<b.leaf.size();++j){
            auto f=b.leaf[j].second;
            const float size=now<.02f?1.e-4f:.25f+.75f*now,green=now>=1?1.f:.10f+.55f*now*now;
            f.x=f.x*size;f.y=f.y*size;f.z=f.z*size;
            f.centre=b.pin+(f.centre-b.pin)*(.4f+.6f*size);
            f.surface.color.x*=green;f.surface.color.y*=green*(.75f+.25f*now);f.surface.color.z*=green*(.6f+.4f*now);
            if(bent){
                const float beat=std::sin(6.2832f*turn+.13f*float(serial_)*(1+.35f*turn));
                const float a=laid*std::min(1.f,1.25f*broad)*(1+.35f*beat),c=std::cos(a),q=std::sin(a);
                const auto swing=[&](V v){return v*c+Cross(hinge,v)*q+hinge*(Dot(hinge,v)*(1-c));};
                f.centre=b.pin+swing(f.centre-b.pin);f.x=swing(f.x);f.y=swing(f.y);f.z=swing(f.z);
                f=put(f,gust*std::sin(turn*(17.f+3.f*(j%3))+.31f*float(serial_)*(1+.3f*(j%4))));
            }
            look.facings.emplace_back(b.leaf[j].first,f);
        }
    }
    t.dressed=bent;
}

// AI_NAV_CROWN_ELEMENTS_SWAY. A crown in the wind, before a blast or in the pull
// of a hand is a load on the end of its stem (Physics/PhysicsBend.h): it swings,
// it stays bent, or it breaks. Only the trees that something reaches are looked at:
// a source is noted in the tiles it reaches, the trees of a tile go through the
// notes of that tile alone. The cores share the tiles, then the trees; what
// others see of it is handed over afterwards, in the order of the list.
void Elements::Sway(Scene& s,float dt){
    using F=Phys::ForceField;
    struct Load {float x=0,z=0,knock[2]{},wind=0;V way{};};
    for(const auto& b:blasts)gusts.push_back(b);
    if(trees.empty()||(fields.empty()&&gusts.empty()&&swaying.empty())){gusts.clear();return;}
    static const bool timed=GetEnvironmentFlag(L"DX12_GPU_PASS_TIMING",false);
    using Clock=std::chrono::steady_clock;
    const auto began=Clock::now();

    struct Plot {const std::vector<U>* trees;std::vector<U> sources;std::vector<std::pair<U,Load>> felt;};
    std::vector<Plot> plots;
    const float wide=pitch*side;
    const int across=int(nx/side)+1,down=int(nz/side)+1;
    std::vector<U> plotOf;
    const auto note=[&](U source,V at,float reach){
        if(plotOf.empty())plotOf.assign(size_t(across)*down,~0u);
        const int x0=std::max(0,int(std::floor((at.x-reach-lower.x)/wide))),x1=std::min(across-1,int(std::floor((at.x+reach-lower.x)/wide)));
        const int z0=std::max(0,int(std::floor((at.z-reach-lower.z)/wide))),z1=std::min(down-1,int(std::floor((at.z+reach-lower.z)/wide)));
        for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){
            U& plot=plotOf[size_t(z)*across+x];
            if(plot==~0u){
                const auto g=grove.find(U(x)|U(z)<<16);
                plot=g==grove.end()?~1u:U(plots.size());
                if(g!=grove.end())plots.push_back({&g->second,{},{}});
            }
            if(plot!=~1u)plots[plot].sources.push_back(source);
        }
    };
    for(U i=0;i<U(fields.size());++i){
        const auto& f=fields[i];
        const V c{f.center[0],f.center[1],f.center[2]},d{f.direction[0],f.direction[1],f.direction[2]};
        if(f.type==F::Stream)note(i,c+d*(.5f*f.thickness),.5f*f.thickness+.35f*f.radius+4);
        else note(i,c,f.radius);
    }
    const auto reaches=[](const Blast& b){return std::min(400.f,9.f*std::cbrt(b.energy/Phys::Elements::kTnt));};
    for(U i=0;i<U(gusts.size());++i)note(U(fields.size())+i,gusts[i].p,reaches(gusts[i]));

    const auto area=[](const Tree& t){return 2.2f*t.radius*t.radius*(.25f+.75f*t.left);};
    const auto mass=[](const Tree& t){return .004f*t.radius*t.radius*t.radius*(.3f+.7f*t.left)+.02f;};        // t
    const auto field=[&](const F& f,const Tree& t,Load& l){
        const V c{f.center[0],f.center[1],f.center[2]},d{f.direction[0],f.direction[1],f.direction[2]},r=t.p-c;
        if(f.type==F::Stream){
            const float along=Dot(r,d);
            if(along<0||along>f.thickness)return false;
            const V off=r-d*along;
            const float broad=.35f*f.radius+along/7.f+.4f*t.radius,share=std::exp(-Dot(off,off)/(broad*broad))*(1-.6f*along/f.thickness);
            const float u=f.strength*share*(1+.18f*std::sin(.07f*float(serial_%8192)+.7f*t.index));     // it comes in gusts
            if(u<2)return false;
            const float push=Phys::WindForce(u,area(t));
            l.x+=push*d.x;l.z+=push*d.z;l.way=l.way+d*u;l.wind=std::max(l.wind,u);
            return true;
        }
        const float far_=Length(r);
        if(far_>=f.radius)return false;
        const float q=1-far_/f.radius,fade=q*q*(3-2*q);
        V a{};
        if(f.type==F::Directional)a=d*(f.strength*fade);
        else if(f.type==F::Radial)a=r*(f.strength*fade/std::max(.1f,far_));
        else if(f.type==F::Gather)a=r*(-f.thickness*std::min(1.f,2.5f*q)/std::max(1.f,far_));
        l.x+=mass(t)*a.x;l.z+=mass(t)*a.z;l.way=l.way+a;l.wind=std::max(l.wind,.4f*Length(a));
        return true;
    };
    const auto gust=[&](const Blast& b,const Tree& t,Load& l){
        const V r=t.p-b.p;
        const float far_=std::max(.5f,Length(r)),flat=std::max(.2f,Planar(r.x,r.z));
        if(far_>reaches(b))return false;
        const float knock=Phys::BlastWind(b.energy,far_)*Phys::kCrownDrag*area(t);
        l.knock[0]+=knock*r.x/flat;l.knock[1]+=knock*r.z/flat;l.way=l.way+r*(60/far_);l.wind=std::max(l.wind,std::min(45.f,1200*knock));
        return true;
    };
    Phys::Parallel(plots.size(),8,[&](size_t,size_t i,size_t end){
        for(;i<end;++i)for(const U k:*plots[i].trees){
            const auto& t=trees[k];
            if(t.gone||s.matter.trees[t.index].stem==~0u)continue;
            Load l;bool any=false;
            for(const U from:plots[i].sources)
                any=(from<fields.size()?field(fields[from],t,l):gust(gusts[from-fields.size()],t,l))||any;
            if(any)plots[i].felt.emplace_back(k,l);
        }
    });
    std::vector<U> feltAt;
    std::vector<Load> felt;
    if(!plots.empty())feltAt.assign(trees.size(),~0u);
    for(const auto& plot:plots)for(const auto& [k,l]:plot.felt){
        feltAt[k]=U(felt.size());felt.push_back(l);
        if(!trees[k].sways){trees[k].sways=true;swaying.push_back(k);}
    }
    gusts.clear();
    const auto known=Clock::now();

    static const auto& wood=Phys::Elements::Of(Phys::Elements::Stuff::Timber);
    static const Phys::Fibre green{Phys::kGreenStiff*wood.elastic,Phys::kGreenWood*wood.compressive,Phys::kGreenWood*wood.tensile,wood.ductile*3*Phys::kStemHinge/Phys::kStemTaper};
    ++serial_;
    enum : std::uint8_t {Rests=1,Bent=2,Broke=4};
    std::vector<std::uint8_t> end(swaying.size());
    if(looks_.size()<Phys::ParallelLanes())looks_.resize(Phys::ParallelLanes());
    for(auto& l:looks_)l.Clear();
    Phys::Parallel(swaying.size(),12,[&](size_t lane,size_t i,size_t to){
        for(;i<to;++i){
            const U k=swaying[i];
            auto& t=trees[k];
            const auto& c=s.matter.trees[t.index];
            // Cut by something else: what is left of it is a body on its way down.
            if(t.gone||s.matter.contact[c.stem].volume.Revision()||s.matter.contact[c.tile].volume.Revision()){end[i]=Rests;continue;}
            const Load l=feltAt.empty()||feltAt[k]==~0u?Load{}:felt[feltAt[k]];
            const float tall=std::max(1.f,t.p.y-c.foot.y),r=.5f*c.wood;
            const Phys::Member m{tall,r,Phys::kStemTaper,mass(t),.55f*3.14159f*r*r*tall*.5f};
            if(l.knock[0]!=0||l.knock[1]!=0)t.bend.Knock(m,l.knock[0],l.knock[1]);
            const float before=Planar(t.bend.set[0],t.bend.set[1]);
            const bool broke=t.bend.Step(m,green,l.x,l.z,dt);
            t.wind+=(l.wind-t.wind)*(1-std::exp(-dt/(l.wind>t.wind?.15f:.8f)));
            if(l.wind>0)t.way=t.way+(l.way*(1/std::max(.01f,Length(l.way)))-t.way)*(1-std::exp(-dt/.25f));
            if(before<.03f&&Planar(t.bend.set[0],t.bend.set[1])>=.03f)end[i]|=Bent;
            if(broke){
                end[i]|=Broke|Rests;
                // A blast takes it past where it parts within one step.
                const float lean=Planar(t.bend.lean[0],t.bend.lean[1]);
                if(lean>.9f)for(float& a:t.bend.lean)a*=.9f/lean;
            }
            else if(l.wind<=0&&t.wind<.4f&&t.bend.Still()){
                t.wind=0;for(int a=0;a<2;++a){t.bend.lean[a]=t.bend.set[a];t.bend.rate[a]=0;}
                end[i]|=Rests;
            }
            Leaves(looks_[lane],s.matter,t,t.drawn);
        }
    });
    const auto bent=Clock::now();
    U stay=0,parted=0;
    size_t keep=0;
    for(size_t i=0;i<swaying.size();++i){
        auto& t=trees[swaying[i]];
        const auto& c=s.matter.trees[t.index];
        if(end[i]&Bent&&++stay<=6)std::printf("[Elements] tree %u stays bent, %.0f deg\n",t.index,57.3f*Planar(t.bend.set[0],t.bend.set[1]));
        if(end[i]&Broke){
            t.gone=true;
            const float lean=std::max(1.e-3f,Planar(t.bend.lean[0],t.bend.lean[1]));
            const V way{t.bend.lean[0]/lean,0,t.bend.lean[1]/lean};
            const float height=std::min(.6f*c.clear,.18f*std::max(1.f,t.p.y-c.foot.y));
            felled.push_back({{c.foot.x,c.foot.y+height,c.foot.z},way,t.index,lean,Planar(t.bend.rate[0],t.bend.rate[1])});
            noises.push_back({1,c.foot+V{0,height,0},.4f});
            if(++parted<=6)std::printf("[Elements] tree %u breaks, %.0f cm thick, leaning %.0f deg\n",t.index,100*c.wood,57.3f*lean);
        }
        if(end[i]&Rests)t.sways=false;
        else swaying[keep++]=swaying[i];
    }
    const size_t moved=swaying.size();
    swaying.resize(keep);
    if(stay>6||parted>6)std::printf("[Elements] %u trees stay bent and %u break in this step\n",stay,parted);
    size_t rows=0;
    for(const auto& l:looks_){rows+=l.facings.size();Show(s.device,l);}
    if(timed&&(turn%8==0||moved>200)){
        const auto ms=[](auto a,auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
        std::printf("[Sway] trees=%zu rows=%zu load=%.3f bend=%.3f show=%.3f\n",moved,rows,ms(began,known),ms(known,bent),ms(bent,Clock::now()));
    }
}

// AI_NAV_CROWN_ELEMENTS_TREES: a crown is some sixty kilogrammes of leaf and
// twig. It dries, gives off gas, and burns; then the stem goes.
void Elements::Trees(Scene& s,float dt){
    if(trees.empty()||tiles.empty())return;
    Look look;
    for(const auto& tile:tiles){
        if(!tile->awake)continue;
        const auto g=grove.find(tile->x|tile->z<<16);
        if(g==grove.end())continue;
        for(const U k:g->second){
            auto& t=trees[k];
            if(t.gone)continue;
            float hot=0;
            if(s.air)for(int j=0;j<3;++j){
                const float a=2.1f*j;
                hot=std::max(hot,s.air->Kelvin(t.p.x+.5f*t.radius*std::cos(a),t.p.y+(j-1)*.5f*t.radius,t.p.z+.5f*t.radius*std::sin(a)));
            }
            const auto* c=At(t.p);
            const bool damp=c&&c->wet>19.f;
            const auto& n=E::Of(E::Stuff::Leaf);
            hot+=Season(t.p.x,t.p.z);
            t.celsius+=(E::kAir+hot-t.celsius)*(1-std::exp(-dt/(hot+E::kAir>t.celsius?1.6f:4.f)));
            if(damp){t.celsius=std::min(t.celsius,95.f);t.moist=std::min(1.f,t.moist+.2f*dt);}
            // Live leaves hold as much water as they weigh: they steam until it is gone.
            if(t.moist>0&&t.celsius>100){
                const float dry=std::min(t.moist,dt*(hot+E::kAir-100)/700.f*(.75f+.5f*Damp(t.index,7u)));
                t.moist-=dry;t.celsius=100;
                puffs.push_back({t.p+Scatter(t.index*29u+U(40*t.moist))*(.8f*t.radius),0,0,dry*4.f*t.radius*t.radius*t.radius,0,0,1.4f});
                tile->calm=0;
            }else if(t.lit<=0&&t.celsius>170&&t.left>.02f)
                puffs.push_back({t.p+Scatter(t.index*29u+U(t.celsius*.2f))*(.8f*t.radius),0,0,.8f*dt,.35f*dt,0,1.4f});
            if(t.lit<=0&&t.celsius>n.ignites&&t.left>.02f)t.lit=1.e-3f;
            if(t.lit<=0)continue;
            tile->calm=0;
            // A downpour brings a crown several times the water that its fire can
            // boil away: a second or two of it puts the fire out, in steam.
            t.soak=damp?t.soak+dt:std::max(0.f,t.soak-.5f*dt);
            if(t.soak>.3f)for(int j=0;j<2;++j)
                puffs.push_back({t.p+Scatter(t.index*17u+U(j)+U(t.lit*5))*t.radius,0,0,9.f*dt,0,0,1.2f});
            if(t.soak>1.6f){t.lit=t.soak=0;t.celsius=60;continue;}
            t.lit+=dt;
            const float used=std::min(t.left,dt/(1.5f*n.lasts)*std::min(1.f,t.lit));
            t.left-=used;
            if(t.left<=.001f||t.drawn-t.left>.02f)Leaves(look,s.matter,t,t.left<=.001f?0.f:t.left);
            const float mj=used*(2.2f*t.radius*t.radius*t.radius)*n.burns;
            sum.burnt+=mj;
            Shed(t.p,t.radius,mj,.85f);
            // It comes out of a few twigs at a time, each for half a second: thick
            // enough there to burn as a flame.
            constexpr int tongues=3;
            for(int j=0;j<tongues&&mj>0;++j){
                const V d=Scatter(t.index*31u+U(j)*7u+977u*U(t.lit*2.1f+.23f*j));
                puffs.push_back({t.p+V{d.x,.8f*d.y,d.z}*(.9f*t.radius),0,mj/(16.f*tongues),0,.02f*mj/tongues,.2f*mj/tongues,.75f});
            }
            for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i)if(auto* under=Cell(s.land,t.p.x+i*.6f*t.radius,t.p.z+j*.6f*t.radius,true))
                if(under->ice<=0&&under->wet<=0)under->char_=std::min(1.f,under->char_+.12f*dt);
            if(t.left<=.001f&&t.lit>2.6f*n.lasts){t.gone=true;const V stem=s.matter.trees[t.index].centre;felled.push_back({{stem.x,s.land.Sample(stem.x,stem.z)+1.2f,stem.z},{},t.index});}
        }
    }
    Show(s.device,look);
}

void Elements::Step(Scene& s,float dt){
    pours.clear();blasts.clear();felled.clear();puffs.clear();noises.clear();fields.clear();slams.clear();++turn;
    if(!(dt>0)||!nx)return;
    for(auto& a:arcs)a.age+=dt;
    for(auto& g:glares)g.age+=dt;
    Prune(glares,[](const Glare& g){return g.age>g.life;});
    Prune(arcs,[](const Spark& a){return a.age>a.life;});
    Casts(s,dt);
    Balls(s,dt);
    if(Quiet()&&!(s.air&&s.air->Live())&&!(s.mix&&s.mix->Live()))return;
    // What each part costs, when a bench asks for it: ms of one step, mean of 90.
    static const bool timed=GetEnvironmentFlag(L"DX12_GPU_PASS_TIMING",false);
    static double cost[9]{};static U steps=0;
    const auto part=[&](int k,void (Elements::*work)(Scene&,float)){
        if(!timed){(this->*work)(s,dt);return;}
        const auto began=std::chrono::steady_clock::now();
        (this->*work)(s,dt);
        cost[k]+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-began).count();
    };
    part(0,&Elements::Spells);part(1,&Elements::Columns);part(2,&Elements::Mud);
    part(3,&Elements::Walls);part(4,&Elements::Falling);part(5,&Elements::Blocks);
    part(6,&Elements::Trees);part(7,&Elements::Embers);part(8,&Elements::Sway);
    if(timed&&++steps==90){
        for(double& c:cost)c/=steps;
        std::printf("[ElementCost] spells=%.3f columns=%.3f mud=%.3f walls=%.3f falling=%.3f blocks=%.3f trees=%.3f embers=%.3f sway=%.3f tiles=%zu faces=%zu pieces=%zu flying=%zu bending=%zu\n",
            cost[0],cost[1],cost[2],cost[3],cost[4],cost[5],cost[6],cost[7],cost[8],tiles.size(),faces.size(),pieces.size(),embers.size(),swaying.size());
        for(double& c:cost)c=0;
        steps=0;
    }
    // Gas that burned together goes off as one blow (GpuAir::Burnt, some frames old).
    if(s.air){
        Phys::GpuAir::Burn b;
        while(s.air->Burnt(b)){
            burnt+=b.energy;
            burntAt=burntAt+(V{b.x,b.y,b.z}-burntAt)*(b.energy/std::max(1.e-3f,burnt));
        }
        // One bang while the front still runs through the cloud; what burns off
        // slowly afterwards is a flame.
        burntAge=burnt>0?burntAge+dt:0;
        const float now=burnt-burntSeen;
        burntSeen=burnt;burntPace+=(now/dt-burntPace)*(1-std::exp(-dt/.03f));
        if(burnt>0&&burntAge>.1f&&(burntPace<2.2f*burnt||burntAge>.4f)){
            if(burnt>14.f){
                blasts.push_back({burntAt,burnt});
                noises.push_back({2,burntAt,burnt});
                const float size=std::cbrt(burnt/E::kTnt);           // of a kilogramme of TNT
                glares.push_back({burntAt,std::min(120.f,18.f*size),240.f*size*size,0,.30f,{1.f,.80f,.52f}});
            }
            sum.burnt+=burnt;
            burnt=burntAge=burntSeen=burntPace=0;
        }
    }
    // The roar of what burns: the gas that goes into the air as fuel.
    float power=0;V middle{};
    for(const auto& p:puffs)if(p.vapour>0){const float w=16*p.vapour/dt;power+=w;middle=middle+p.p*w;}
    for(const auto& a:active)if(a.vapour>0){const float w=16*a.vapour;power+=w;middle=middle+(a.from+a.way*4.f)*w;}
    if(power>0)roarAt=middle*(1/power);
    roar+=(power-roar)*(1-std::exp(-dt*4));
    static float said=0;
    if((said+=dt)>2){
        said=0;
        float warmest=0,worst=0;
        for(const auto& f:faces){warmest=std::max(warmest,f.skin.celsius);worst=std::max(worst,f.skin.cracked);}
        if(!faces.empty())std::printf("[Elements] walls: %zu faces, %u warm, up to %.0f C, cracked %.2f\n",faces.size(),hot,warmest,worst);
        double soil=0,ices=0,left=0,loose_=0;
        for(const auto& t:tiles)for(const auto& c:t->c){if(c.ice>.05f){soil+=c.dirt*c.ice;ices+=c.ice;}left+=c.ice*pitch*pitch;}
        for(const auto& b:pieces)loose_+=8*b.half.x*b.half.y*b.half.z*b.fill;
        std::printf("[Elements] ice left: %.1f m3 fast, %.1f m3 loose\n",left,loose_);
        if(sum.embers)std::printf("[Elements] embers: %zu in the air or aglow, %u so far, %u came down, %u took, %zu marks\n",embers.size(),sum.embers,sum.landed,sum.caught,spots.size());
        if(sum.afloat||sum.aground)std::printf("[Elements] afloat: %.1f%% of it under water, %.0f%% of the pieces in water touch the bed\n",
            sum.afloat?100.*sum.sunk/sum.afloat:0.,100.*sum.aground/double(sum.afloat+sum.aground));
        sum.afloat=sum.aground=0;sum.sunk=0;
        std::printf("[Elements] soil=%.4f of the ice, tiles=%zu pieces=%zu drops=%zu frozen=%.0f melted=%.0f boiled=%.1f gas=%.1f burnt=%.0f MJ strokes=%u floes=%u slid=%.0f laid=%.0f\n",
            ices>0?soil/ices:0.,tiles.size(),pieces.size(),drops.size(),sum.frozen,sum.melted,sum.boiled,sum.gas,sum.burnt,sum.strokes,sum.floes,sum.slid,sum.laid);
    }
}
} // namespace CrownCity
