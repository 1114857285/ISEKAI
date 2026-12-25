#include "CrownMatter.h"
#include "Physics/PhysicsParallel.h"
#include "Physics/PhysicsSoilRelief.h"
#include <unordered_map>
#include <DirectXMath.h>
#include <array>
#include <cstdio>
#include <chrono>

#include "Res/fracture_units.hlsli"
#include "Physics/PhysicsErosion.h"
#include "Physics/PhysicsWaterBed.h"
#include "Physics/PhysicsProfile.h"
#include "CrownTestBuild.h"
#include <cstring>
#include <cstdlib>

namespace CrownCity {
namespace {
Fracture::Finish FinishOf(Material m,Gilding grade) {
    // Style lives on the load frame. In particular, a cornice and the
    // portion carried away by an impact must inherit the same finish.
    // Only optical properties change. Keep stone and mass intact.
    const bool warm=m.rgb.x>m.rgb.y&&m.rgb.y>m.rgb.z+.04f;
    if(m.density<.92f||!warm)grade=Gilding::None;
    if(grade==Gilding::Residence){
        if(m.stone>.5f&&m.metal>.14f){
            const float l=std::clamp(.25f+.76f*m.rgb.y,.43f,.795f);
            m.rgb={l*1.18f,l,l*.72f};
            m.metal=.062f;
            m.rough=.676f;
        }else if(m.metal>.45f){
            const bool roofing=m.density<1.32f;
            m.rgb=m.rgb*(roofing?.881f:.845f);
            m.rough=std::min(.64f,m.rough+(roofing?.079f:.096f));
        }
    }else if(grade==Gilding::Civic){
        if(m.stone>.5f&&m.metal>.13f){
            m.rgb={.9f*m.rgb.x,.91f*m.rgb.y,.912f*m.rgb.z+.044f};
            m.metal*=.77f;
            m.rough=std::min(.69f,m.rough+.071f);
        }else if(m.metal>.45f) m.rough+=.036f;
    }
    return {m.rgb,m.metal,m.rough,m.stone,float(grade),m.density};
}
Fracture::Facing Pinned(const Finish& f,const Fracture::Tile& t,Gilding grade) {
    auto index=[](float x,float lo,float pitch,U n){
        return U(std::clamp(int(std::floor((x-lo)/pitch)),0,int(n-1)));
    };
    U id=Fracture::Topology::Index(t,index(f.pin.x,t.lo.x,t.pitch.x,t.n.x),
        index(f.pin.y,t.lo.y,t.pitch.y,t.n.y),index(f.pin.z,t.lo.z,t.pitch.z,t.n.z));
    using namespace DirectX;
    auto mat=XMMatrixScaling(f.size.x,f.size.y,f.size.z)*
        XMMatrixRotationRollPitchYaw(f.angles.x,f.angles.y,f.angles.z);
    auto row=[&](int i) {
        XMFLOAT3 a;XMStoreFloat3(&a,mat.r[i]);return V{a.x,a.y,a.z};
    };
    return {row(0),id,row(1),f.profile.x,row(2),f.profile.y,f.centre,f.profile.z,FinishOf(f.material,grade)};
}
// A cornice can span an entire wall. Cut the finish along its local long
// axis and attach each piece independently, preserving the authored slope.
void Attach(const Finish& f,const Fracture::Tile& t,Gilding grade,std::vector<Fracture::Facing>& out) {
    const float length=std::max({f.size.x,f.size.y,f.size.z});
    const float p=std::max({t.pitch.x,t.pitch.y,t.pitch.z});
    const U n=f.profile.y!=0.f?1u:U(std::max(1.f,std::ceil(length/std::max(3.55f,p*1.65f))));
    auto base=Pinned(f,t,grade);
    if(n==1){out.push_back(base);return;}
    const V axis=length==f.size.x?base.x:length==f.size.y?base.y:base.z;
    Finish segment=f;
    if(length==f.size.x)segment.size.x/=n;
    else if(length==f.size.y)segment.size.y/=n;
    else segment.size.z/=n;
    for(U i=0;i<n;++i){
        segment.centre=f.centre+axis*((i+.5f)/n-.5f);
        segment.pin=Fracture::Max(t.lo,Fracture::Min(segment.centre,t.hi));
        out.push_back(Pinned(segment,t,grade));
    }
}
float Volume(V pitch) {return pitch.x*pitch.y*pitch.z;}
// Audit the authored supports once, before a strike can wake an unrelated
// disconnected roof. Connectivity within a pristine tile is implicit.
void CheckFoundations(const Plan& plan,const Fracture::Topology& t){
    std::vector<U> parent(t.tiles.size());
    std::iota(parent.begin(),parent.end(),0u);
    std::vector<U> tile(t.total);
    std::vector<unsigned char> supported(t.tiles.size());
    for(const auto& s:t.tiles)std::fill_n(tile.begin()+s.base,s.count,s.source);
    auto root=[&](U a){
        while(a!=parent[a]){parent[a]=parent[parent[a]];a=parent[a];}
        return a;
    };
    for(auto b:t.bonds){
        U a=root(tile[b.a]),c=root(tile[b.b]);
        if(a!=c)parent[c]=a;
    }
    for(const auto& s:t.tiles){
        auto& held=supported[root(s.source)];
        for(U i=0;!held&&i<s.n.x*s.n.z;++i)if(s.lo.y<=t.anchors[s.foot+i]+.0885f)held=1;
    }
    U errors=0;
    for(const auto& s:t.tiles)if(root(s.source)==s.source&&!supported[s.source]){
        auto id=plan.masses[s.source].site;
        if(++errors<12)std::printf("[Support] loose=%u tile=%u kind=%u min=%.2f,%.2f,%.2f\n",
            id,s.source,U(plan.sites[id].use),s.lo.x,s.lo.y,s.lo.z);
    }
    std::printf("[Support] unanchored=%u tiles=%zu\n",errors,t.tiles.size());
}
bool BoxHit(Box body,V origin,V dir,float& distance,V& normal) {
    float start=-1.e8f,end=distance;
    V n{};
    auto clip=[&](float l,float h,float p,float v,V axis) {
        if(std::fabs(v)<1.e-7f)return p>=l && p<=h;
        float a=(l-p)/v,b=(h-p)/v;
        if(a>b)std::swap(a,b);
        if(a>start){n=axis*(v>0.f?-1.f:1.f);start=a;}
        end=std::min(end,b);
        return start<=end;
    };
    if(!clip(body.lo.x,body.hi.x,origin.x,dir.x,{1,0,0})||
        !clip(body.lo.y,body.hi.y,origin.y,dir.y,{0,1,0})||
        !clip(body.lo.z,body.hi.z,origin.z,dir.z,{0,0,1})||
        end<0||start<-.0001f)return false;
    normal=n;distance=std::max(0.f,start);return true;
}
}

bool Matter::Build(const Plan& p,Fracture::Topology& t,Fracture::Skin& surface) {
    *this={}; surface={};
    if(!land.Load(p.terrain,p.layers))return false;
    land.paving=p.paving;
    std::vector<Fracture::Layout> desc;
    desc.reserve(p.masses.size());contact.reserve(p.masses.size());
    for(const auto& site:p.sites)structures.push_back({site.use});
    for(const auto& m:p.masses) {
        if(m.site>=structures.size())return false;
        structures[m.site].peak=std::max(structures[m.site].peak,m.shape.hi.y);
        structures[m.site].base=std::min(structures[m.site].base,m.shape.lo.y);
    }
    for(const auto& m:p.masses) {
        auto& status=structures[m.site];
        Collision part;
        if(!part.volume.Reset(m.shape,m.pitch))return false;
        part.solids.push_back(m.shape);part.structure=m.site;
        part.summit=m.shape.Center().y>status.base+(status.peak-status.base)*.78f;
        part.timber=m.material.stone<-.5f;
        part.bedrock=m.material.stone>1.5f;
        if(m.shape.lo.y<=status.base+.05f)land.Foundation(m.shape,!part.timber&&status.use!=Use::Rock);
        status.total+=part.volume.Size();
        if(part.summit)status.apex+=part.volume.Size();
        if(status.use!=Use::Rock)capacity+=Volume(m.shape.Span());
        status.left=status.total;status.topLeft=status.apex;
        desc.emplace_back(part.volume,0u);
        desc.back().structure=m.site+1;
        contact.emplace_back(std::move(part));
        surface.solids.push_back(FinishOf(m.material,p.sites[m.site].gilding));
    }
    if(!t.Build(desc,[&](const auto&,float x,float z){return land.Sample(x,z);}))return false;
    CheckFoundations(p,t);
    // Match the columns touched by the settling section in Measure.
    // Use actual lattice centres rather than one proxy per building.
    for(const auto& tile:t.tiles){
        auto& site=structures[contact[tile.source].structure];
        const auto y=site.base+.04f;
        if(y<tile.lo.y||y>=tile.hi.y)continue;
        const auto base=tile.lo.y+std::floor((y-tile.lo.y)/tile.pitch.y)*tile.pitch.y;
        for(U z=0;z<tile.n.z;++z)for(U x=0;x<tile.n.x;++x){
            V a{tile.lo.x+(x+.5f)*tile.pitch.x,base,tile.lo.z+(z+.5f)*tile.pitch.z};
            const bool held=a.y<=land.Sample(a.x,a.z)+.09f;
            if(held)site.seated64+=std::max(1u,U(std::nearbyint(64.f*tile.pitch.x*tile.pitch.z)));
            footings.push_back({a,tile.source,held,held});
        }
    }
    std::vector<std::pair<U,U>> leaves,bark;
    for(auto& f:p.detail) {
        if(f.host>=t.tiles.size()||!Fracture::Finite(f.centre)||!Fracture::Finite(f.pin))return false;
        const size_t facing=surface.facings.size();
        Attach(f,t.tiles[f.host],p.sites[p.masses[f.host].site].gilding,surface.facings);
        // One solid inner tuft per authored spray. The foot and the camera
        // remain free to move through the leaves. The aiming and spell rays
        // hit their real location, never a cylinder spanning the whole tree.
        if(contact[f.host].timber&&f.material.density<.3f&&f.profile.x>.9f){
            if(trees.empty()||trees.back().tile!=f.host)
                trees.push_back({f.host,p.masses[f.host].shape.Center(),0.f,{}});
            auto& tree=trees.back();
            const V d=f.centre-tree.centre;
            const float r=.48f*std::max({f.size.x,f.size.y,f.size.z});
            tree.lobes.push_back({f.centre,f.pin,r,{}});
            tree.radius=std::max(tree.radius,r+std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z));
        }
        if(contact[f.host].timber&&f.material.density<.3f)
            for(size_t k=facing;k<surface.facings.size();++k)leaves.push_back({f.host,U(k)});
        else if(contact[f.host].timber)
            for(size_t k=facing;k<surface.facings.size();++k)bark.push_back({f.host,U(k)});
    }
    // Every leaf to the nearest spray of its tree: that is how it burns.
    for(const auto& [host,k]:leaves){
        const auto tree=std::find_if(trees.begin(),trees.end(),[&](const Canopy& c){return c.tile==host;});
        if(tree==trees.end())continue;
        const auto& f=surface.facings[k];
        const auto apart=[&](const Bough& b){const V d=f.centre-b.centre;return d.x*d.x+d.y*d.y+d.z*d.z;};
        std::min_element(tree->lobes.begin(),tree->lobes.end(),[&](const Bough& a,const Bough& b){return apart(a)<apart(b);})->leaf.push_back({k,f});
    }
    // Gardens::Tree adds the stem just before the wood that carries the crown.
    std::unordered_map<U,U> trunks;
    for(U k=0;k<trees.size();++k){
        auto& c=trees[k];
        const U stem=c.tile-1u;
        if(c.tile==0||!contact[stem].timber||contact[stem].structure!=contact[c.tile].structure)continue;
        const auto& s=p.masses[stem].shape;
        if(std::abs(s.hi.y-p.masses[c.tile].shape.lo.y)>.3f)continue;
        const V m=s.Center();
        c.stem=stem;c.foot={m.x,s.lo.y,m.z};c.clear=s.hi.y-s.lo.y;c.wood=s.hi.x-s.lo.x;c.peak=p.masses[c.tile].shape.hi.y-s.lo.y;
        c.finish[0]=surface.solids[stem];c.finish[1]=surface.solids[c.tile];
        trunks[stem]=trunks[c.tile]=k;
    }
    for(const auto& [host,k]:bark)if(const auto at=trunks.find(host);at!=trunks.end())trees[at->second].bark.push_back({k,surface.facings[k]});
    std::printf("[Grove] crowns=%zu leaves=%zu trunks=%zu\n",trees.size(),leaves.size(),trunks.size()/2);
    surface.Index(t,land);
    cells=surface.grid;
    std::printf("[Crown] structures=%zu masses=%zu decorations=%zu volume=%.1f cells=%u bonds=%zu\n",
        p.sites.size(),p.masses.size(),surface.facings.size(),capacity,t.total,t.bonds.size());
    return true;
}
void Matter::Restore() {
    land.Restart();
    for(auto& f:footings)f.bearing=f.initial;
    for(auto& site:structures){site.left=site.total;site.topLeft=site.apex;site.fallen=false;}
    for(auto& c:contact)if(c.volume.Revision()) {
        const auto b=c.volume.Bounds();
        c.volume.Refill();
        c.solids.assign(1,b);
    }
    for(auto& tree:trees)for(auto& b:tree.lobes)b.left=1;
    destroyed={};
}

bool Matter::LostBearing(Soil::Rect r,std::vector<U>& sites) {
    sites.clear();
    // Include a one-cell rim: a height sample is shared by six triangles.
    const float loX=land.lower.x+(float(r.x0)-1)*land.pitch,hiX=land.lower.x+float(r.x1)*land.pitch;
    const float loZ=land.lower.z+(float(r.z0)-1)*land.pitch,hiZ=land.lower.z+float(r.z1)*land.pitch;
    // The rect is only a broad phase. A gap between originally staggered
    // footings elsewhere in it has not become a new structural failure.
    for(auto& f:footings){
        V p=f.at;
        if(p.x<loX||p.x>hiX||p.z<loZ||p.z>hiZ)continue;
        const auto& part=contact[f.tile];
        const float level=land.Sample(p.x,p.z);
        const bool buried=part.timber&&level>p.y+std::max(.7f,1.8f*part.volume.Pitch().x);
        const bool held=!buried&&p.y<=level+.09f;
        if(f.bearing&&!held){
            const auto& shape=part.volume;
            const U id=part.structure+1;
            if(sites.empty()||!sites[id]){
                p.y+=.5f*shape.Pitch().y;
                if(shape.Occupied(p)){
                    if(sites.empty())sites.resize(structures.size()+1);
                    const auto& site=structures[part.structure];
                    sites[id]=site.seated64+1;
                    if(Crown::TestBuild())
                        std::printf("[Bearing] lost site=%u kind=%u base=%.3f bed=%.3f initialArea=%.3f\n",
                            id,unsigned(site.use),f.at.y,level,site.seated64/64.f);
                }
            }
        }
        f.bearing=held;
    }
    return !sites.empty();
}

bool Matter::Apply(const Fracture::Publication& delta,Loss& frame) {
    frame={};
    if(delta.removed.size()!=contact.size())return false;
    std::vector<Box> scratch;
    // Commit only validated changed tiles. No author-side second cut.
    std::vector<std::pair<U,Collision>> stage;
    for(U i=0;i<contact.size();i++) {
        const auto& gone=delta.removed[i];
        if(gone.empty())continue;
        Collision copy=contact[i];scratch.clear();
        if(!copy.volume.Publish(gone,scratch))return false;
        copy.solids.clear();
        if(gone.size()!=copy.volume.Size())copy.volume.Boxes(true,copy.solids);
        stage.emplace_back(i,std::move(copy));
        frame.cells+=U(gone.size());
    }
    if(frame.cells!=delta.cut+delta.detached)return false;
    U treeParts=0,treeCells=0,rockCells=0;
    for(auto& entry:stage) {
        const U i=entry.first;
        auto& part=contact[i];
        part=std::move(entry.second);
        U n=U(delta.removed[i].size());
        frame.volume+=Volume(part.volume.Pitch())*n;
        if(part.timber){++treeParts;treeCells+=n;}
        if(structures[part.structure].use==Use::Rock)rockCells+=n;
    }
    if(frame.cells&&!land.resting.empty())land.CheckResting(*this);
    if(rockCells)std::printf("[Crag] detached=%u\n",rockCells);
    if(treeParts)std::printf("[Grove] detached=%u cells=%u\n",treeParts,treeCells);
    return true;
}
bool Matter::Resolve(const std::vector<U>& departures,Loss& frame) {
    frame={};
    for(U tile:departures) {
        if(tile>=contact.size())return false;
        const auto& part=contact[tile];
        auto& s=structures[part.structure];
        if(!s.left||(part.summit&&!s.topLeft))return false;
        --s.left;
        ++frame.cells;
        if(s.use!=Use::Rock)frame.volume+=Volume(part.volume.Pitch());
        if(part.summit)--s.topLeft;
        if(s.fallen)continue;
        // A small chip off a finial does not count. No objective writes to
        // occupancy; a vanishing crown is only a consequence of real loss.
        if(s.use==Use::Crown) {
            if(s.apex>0 && s.topLeft*4u<=s.apex) {
                ++frame.crowns;
                s.fallen=true;
            }
        } else if(s.left*3u<=s.total) {
            s.fallen=true;
        }
        if(s.fallen&&part.timber&&s.use==Use::Garden)
            std::printf("[Grove] fell=%u standing=%u initial=%u\n",part.structure+1,s.left,s.total);
        if(s.fallen&&s.use!=Use::Curtain&&s.use!=Use::Span&&s.use!=Use::Garden&&s.use!=Use::Rock) {
            ++frame.sites;
            std::printf("[Crown] fallen=%u kind=%u standing=%u initial=%u\n",part.structure+1,U(s.use),s.left,s.total);
        }
    }
    destroyed.cells+=frame.cells;destroyed.volume+=frame.volume;
    destroyed.sites+=frame.sites;destroyed.crowns+=frame.crowns;
    return true;
}
// A sweep can start inside a solid when an actor changes size. Query the
// actual overlapping boxes, raising only to the top of each obstruction.
float Matter::ClearHeight(V p,V half) const {
    auto bin=[&](float v,float base,U n){return std::clamp(int(std::floor((v-base)/land.pitch)),0,int(n)-1);};
    const int x0=bin(p.x-half.x,land.lower.x,land.nx),x1=bin(p.x+half.x,land.lower.x,land.nx);
    const int z0=bin(p.z-half.z,land.lower.z,land.nz),z1=bin(p.z+half.z,land.lower.z,land.nz);
    for(;;){
        const V centre=p+V{0,half.y+.025f,0};
        const Box hull{centre-half,centre+half};
        float y=p.y;
        for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){
            const U i=x+z*land.nx;
            for(U j=cells[i];j<cells[i+1];++j)
                for(const auto& b:contact[cells[j]].solids)
                    if(hull.Intersects(b))y=std::max(y,b.hi.y);
        }
        if(y<=p.y)return p.y;
        p.y=y;
    }
}
bool Matter::Obstructed(V p) const {
    const int x=int(std::floor((p.x-land.lower.x)/land.pitch)),z=int(std::floor((p.z-land.lower.z)/land.pitch));
    if(x<0||z<0||x>=int(land.nx)||z>=int(land.nz))return false;
    const U bin=x+z*land.nx;
    for(U k=cells[bin];k<cells[bin+1];++k) {
        const auto& block=contact[cells[k]];
        if(!block.volume.Bounds().Contains(p))continue;
        for(const auto& b:block.solids)if(b.Contains(p))return true;
    }
    return false;
}
// Which tiles the query in hand has met. One per thread: the parcels of soil in
// the air ask from several at once (AI_NAV_PHYSICS_PARALLEL).
namespace {
struct Seen {
    std::vector<std::uint32_t> at;std::uint32_t tag=0;
    void Begin(size_t n){
        if(at.size()<n)at.resize(n,0);
        if(++tag==0){tag=1;std::fill(at.begin(),at.end(),0);}
    }
    bool Again(std::uint32_t i){if(at[i]==tag)return true;at[i]=tag;return false;}
};
thread_local Seen seen;
}
// BoxHit intentionally ignores origins inside a solid. Growth needs a
// true overlap query against the surviving boxes, including an indoor start.
Hit Matter::CrushContact(V centre,V half,float overhang) const {
    Hit hit;
    if(cells.empty())return hit;
    const Box core{centre-half,centre+half};
    const V wide{half.x+overhang,0,half.z+overhang};
    const Box shoulders{centre-wide+V{0,.20f*half.y,0},centre+wide+V{0,.64f*half.y,0}};
    auto bin=[&](float v,float base,U n){return std::clamp(int(std::floor((v-base)/land.pitch)),0,int(n)-1);};
    const int x0=bin(shoulders.lo.x,land.lower.x,land.nx),x1=bin(shoulders.hi.x,land.lower.x,land.nx);
    const int z0=bin(shoulders.lo.z,land.lower.z,land.nz),z1=bin(shoulders.hi.z,land.lower.z,land.nz);
    seen.Begin(contact.size());
    for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){
        const U key=x+z*land.nx;
        for(U j=cells[key];j<cells[key+1];++j){
            const U i=cells[j];
            if(contact[i].bedrock||seen.Again(i))continue;
            for(const auto& b:contact[i].solids){
                const Box& region=core.Intersects(b)?core:shoulders;
                if(!region.Intersects(b))continue;
                hit.tile=i;
                hit.point=(Fracture::Max(region.lo,b.lo)+Fracture::Min(region.hi,b.hi))*.5f;
                return hit;
            }
        }
    }
    return hit;
}
Hit Matter::Trace(V from,V unit,float distance,V half,bool surface,bool foliage) const {
    Hit hit;hit.distance=distance;hit.point=from+unit*distance;
    if(cells.empty()||!Fracture::Finite(from)||!Fracture::Finite(unit)||!std::isfinite(distance)||distance<=0)return hit;
    seen.Begin(contact.size());
    // Walk a conservative chain of overlapping XZ slabs. Every original tile
    // is tested at most once, even if the camera ray grazes a grid seam.
    if(surface){
        // Heights are affine between crossings of the X, Z and X-Z grid
        // lines. Check each linear segment, including the cell diagonal.
        auto next=[&](float c,float slope){
            if(std::abs(slope)<1.e-7f)return std::pair<float,float>{1.e9f,1.e9f};
            float edge=slope>0?std::floor(c)+1:std::ceil(c)-1;
            return std::pair<float,float>{(edge-c)*land.pitch/slope,land.pitch/std::abs(slope)};
        };
        float x=(from.x-land.lower.x)/land.pitch,z=(from.z-land.lower.z)/land.pitch;
        auto tx=next(x,unit.x),tz=next(z,unit.z),td=next(x-z,unit.x-unit.z);
        auto clearance=[&](float t){
            V p=from+unit*t;
            return p.y-half.y-land.Sample(p.x,p.z);
        };
        float prev=0,dy=clearance(0);
        while(prev<distance){
            float t=std::min({tx.first,tz.first,td.first,distance});
            const float end=clearance(t);
            if(end<=0||dy<0){
                const float u=dy>0?dy/(dy-end):0.f;
                hit.distance=prev+u*(t-prev);
                hit.point=from+unit*hit.distance;
                hit.normal=land.SurfaceNormal(hit.point.x,hit.point.z);
                hit.surface=true;
                break;
            }
            if(tx.first==t)tx.first+=tx.second;
            if(tz.first==t)tz.first+=tz.second;
            if(td.first==t)td.first+=td.second;
            dy=end;prev=t;
        }
    }
    if(surface&&foliage&&half.x<.5f){
        const auto dot=[](V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;};
        for(const auto& tree:trees){
            const V v=tree.centre-from;
            const float r=tree.radius+half.x;
            const V perp=v-unit*std::clamp(dot(v,unit),0.f,hit.distance);
            if(dot(perp,perp)>r*r)continue;
            for(const auto& b:tree.lobes){
                if(b.left<.25f)continue;
                const float radius=b.radius*b.left+half.x;
                const V delta=b.centre-from;
                const float along=dot(delta,unit);
                const V h=delta-unit*along;
                const float disc=radius*radius-dot(h,h);
                if(disc<0.f)continue;
                const float at=along-std::sqrt(disc);
                if(at<0||at>=hit.distance||!contact[tree.tile].volume.Occupied(b.pin))continue;
                hit.tile=tree.tile;hit.distance=at;hit.surface=false;
                hit.point=from+unit*at;
                hit.normal=(hit.point-b.centre)*(1.f/radius);
            }
        }
    }
    V d=unit*(land.pitch*.75f);
    auto idx=[&](float p,float off,U n){return std::clamp(int(std::floor((p-off)/land.pitch)),0,int(n-1));};
    for(float run=0;run<=hit.distance;run+=land.pitch*.75f) {
        V a=from+unit*run;
        V lo=Fracture::Min(a,a+d)-half,hi=Fracture::Max(a,a+d)+half;
        for(int z=idx(lo.z,land.lower.z,land.nz);z<=idx(hi.z,land.lower.z,land.nz);++z)
        for(int x=idx(lo.x,land.lower.x,land.nx);x<=idx(hi.x,land.lower.x,land.nx);++x) {
            U key=x+land.nx*z;
            for(U j=cells[key];j<cells[key+1];++j) {
                U i=cells[j];
                if(seen.Again(i))continue;
                for(auto b:contact[i].solids) {
                    V n{};
                    if(!BoxHit({b.lo-half,b.hi+half},from,unit,hit.distance,n))continue;
                    hit.tile=i;hit.normal=n;hit.point=from+unit*hit.distance;hit.surface=false;
                }
            }
        }
    }
    return hit;
}
#include "CrownSoil.inl"
#include "CrownSeep.inl"
} // namespace CrownCity
