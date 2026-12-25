// AI_NAV_CROWN_PERCHES. One bake while both the authored facings and the
// pristine collision volumes still exist. No derived map survives the bake.
#include "CrownPerches.h"
#include "CrownAvatar.h"
#include "CrownMatter.h"
#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace CrownCity {
namespace Perches {
constexpr U count=companyCount*companySize;
constexpr float margin=.64f;
constexpr float eye=1.39f;
constexpr float aim=giantAimHeight;

// Same scaling/rotation and local sector shear as CrownMatter::Pinned and
// primitive_instanced_vs. Project the two slanted edges together. This bounds
// even flared rings and pitched hips without a triangle mesh for each facing.
Box Envelope(const Finish& f){
    using namespace DirectX;
    const auto r=XMMatrixRotationRollPitchYaw(f.angles.x,f.angles.y,f.angles.z);
    const float sx=f.size.x*(1.f+.5f*(std::abs(f.profile.x)+std::abs(f.profile.y)));
    const auto z=XMVectorScale(r.r[2],f.size.z);
    const auto y=XMVectorAdd(XMVectorScale(r.r[1],f.size.y),XMVectorScale(z,f.profile.z));
    const auto x=XMVectorScale(r.r[0],sx);
    XMFLOAT3 a;
    XMStoreFloat3(&a,XMVectorScale(XMVectorAdd(XMVectorAbs(x),XMVectorAdd(XMVectorAbs(y),XMVectorAbs(z))),.5f));
    const V ext{a.x,a.y,a.z};
    return {f.centre-ext,f.centre+ext};
}

// Query the entire footprint, including room to draw and recover. A row
// cannot be split by a roof ornament or placed across a gap in the bridge.
struct Grid {
    struct Bin {
        std::vector<U> ids;
        float peak=-1.e9f;
    };
    static constexpr float stride=12.f;
    V base;
    int nx,nz;
    std::vector<Bin> bins;
    std::vector<Box> boxes;
    U solids;
    int X(float x)const{return std::clamp(int((x-base.x)/stride),0,nx-1);}
    int Z(float z)const{return std::clamp(int((z-base.z)/stride),0,nz-1);}
    template<class F> bool Any(V lo,V hi,F visit)const{
        const int x0=X(lo.x),x1=X(hi.x),z1=Z(hi.z);
        for(int z=Z(lo.z);z<=z1;++z)
            for(int x=x0;x<=x1;++x)if(visit(bins[x+z*nx]))return true;
        return false;
    }
    explicit Grid(const Plan& p):base(p.terrain.lower),
        nx(1+int(p.terrain.nx*p.terrain.pitch/stride)),
        nz(1+int(p.terrain.nz*p.terrain.pitch/stride)),bins(nx*nz),solids(U(p.masses.size())){
        boxes.reserve(p.masses.size()+p.detail.size());
        for(const auto& m:p.masses)boxes.push_back(m.shape);
        for(const auto& f:p.detail)boxes.push_back(Envelope(f));
        for(U i=0;i<boxes.size();++i){
            const auto b=boxes[i];
            const int x0=X(b.lo.x),x1=X(b.hi.x),z1=Z(b.hi.z);
            for(int z=Z(b.lo.z);z<=z1;++z)for(int x=x0;x<=x1;++x){
                auto& bin=bins[x+z*nx];
                bin.ids.push_back(i);
                bin.peak=std::max(bin.peak,b.hi.y);
            }
        }
    }
    // Require open sky over the stance. A free 2.3 m capsule alone accepts
    // voids inside a decorative crown, galleries and interior floors.
    bool Covered(V p,V half)const{
        const Box column{p-half+V{0,.002f,0},p+half+V{0,1.e6f,0}};
        return Any(column.lo,column.hi,[&](const Bin& cell){
            if(cell.peak<=column.lo.y)return false;
            for(U i:cell.ids){
                const Box& b=boxes[i];
                if(!column.Intersects(b))continue;
                if(i>=solids&&b.hi.y<=p.y+.036f)continue; // flush pavement inlay
                return true;
            }
            return false;
        });
    }
    // A conservative visual check on the complete sight line, including
    // screens which intentionally have no contact geometry in Matter.
    bool Screened(V from,V to,float distance)const{
        const V delta=to-from;
        const int n=std::max(1,int(std::ceil(distance/stride)));
        const V step=delta*(1.f/n);
        const V pad{.055f,.055f,.055f};
        auto inverse=[](float a){return std::abs(a)>1.e-8f?1.f/a:1.e12f;};
        const V inv{inverse(delta.x),inverse(delta.y),inverse(delta.z)};
        for(int i=0;i<n;++i){
            const V p=from+step*float(i),q=p+step;
            const Box sweep{Fracture::Min(p,q)-pad,Fracture::Max(p,q)+pad};
            if(Any(sweep.lo,sweep.hi,[&](const Bin& cell){
                if(cell.peak<sweep.lo.y)return false;
                for(U j:cell.ids){
                    const Box& b=boxes[j];
                    if(!sweep.Intersects(b))continue;
                    const V l=b.lo-pad-from,h=b.hi+pad-from;
                    const V a{l.x*inv.x,l.y*inv.y,l.z*inv.z},c{h.x*inv.x,h.y*inv.y,h.z*inv.z};
                    const V lo=Fracture::Min(a,c),hi=Fracture::Max(a,c);
                    if(std::max({0.f,lo.x,lo.y,lo.z})<=std::min({1.f,hi.x,hi.y,hi.z}))return true;
                }
                return false;
            }))return true;
        }
        return false;
    }
};

struct Deck {
    V centre,across,back;
    U tile,site;
    float pitch,clearance;
    V Foot(U slot)const{
        return centre+across*((float(slot)-.5f*(companySize-1))*pitch);
    }
};

float Norm(V d){return std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z);}
bool Visible(const Grid& grid,const Matter& m,V from,V target){
    from.y+=eye;
    const V d=target-from;
    const float r=Norm(d);
    return r>.1f&&!grid.Screened(from,target,r)&&
        !m.Trace(from,d*(1.f/r),r,{.055f,.055f,.055f},true,false).Found();
}
bool Supported(const Matter& m,const Deck& deck){
    const auto& block=m.contact[deck.tile].volume;
    for(U i=0;i<companySize;++i){
        const V foot=deck.Foot(i);
        if(!block.Occupied(foot-V{0,.05f,0}))return false;
        for(float x:{-margin,margin})for(float z:{-margin,margin})
            if(foot.y<m.land.Sample(foot.x+x,foot.z+z)+5.f)return false;
    }
    return true;
}

// Districts are art-directed, the standing surfaces are not. These are
// search centres in the authoring plan, never unconditional spawn positions.
// The first three ranks of bows overlook the player's initial approach.
constexpr struct Ward {float x,z;} wards[]={
    {0,-230},{-78,-230},{78,-230},                        // grand crossing
    {-156,-425},{-325,-550},{160,-440},{336,-555},        // civic terraces
    {-116,-790},{141,-790},                               // south wall
    {-310,-230},{312,-230},                               // flanking arcades
    {-171,-55},{147,-70},{-453,86},{469,-44},              // raised streets
    {-219,124},{276,146},{505,201},{0,283},{-22,682}       // upper city
};
static_assert(sizeof(wards)/sizeof(*wards)==companyCount);

bool Bake(const Matter& m,const Plan& p,V player,std::vector<Perch>& out){
    using Clock=std::chrono::steady_clock;
    const auto start=Clock::now();
    out.clear();
    if(m.contact.size()!=p.masses.size()||m.structures.size()!=p.sites.size()||
        m.cells.empty()||!Fracture::Finite(player))return false;
    Grid grid(p);
    std::vector<Deck> decks;
    const V target=player+V{0,aim,0};
    U tested=0,rejected=0;
    for(U i=0;i<m.contact.size();++i){
        const auto& tile=m.contact[i];
        const auto& site=m.structures[tile.structure];
        if(site.use==Use::Garden||site.use==Use::Rock||tile.timber)continue;
        const auto b=tile.volume.Bounds();
        const auto span=b.Span();
        if(span.y<.1f||b.hi.y<site.base+5.f||b.hi.z<-850.f)continue;
        if(std::min(span.x,span.z)<8.5f||std::max(span.x,span.z)<56.f)continue;
        ++tested;
        for(int turn=0;turn<2;++turn){
            // One continuous line per roof. Keep the floor behind each
            // archer clear, not merely the narrow band under the feet.
            const V across=turn?V{0,0,1}:V{1,0,0},back=turn?V{1,0,0}:V{0,0,1};
            const float width=turn?span.z:span.x,depth=turn?span.x:span.z;
            if(width<56.f)continue;
            for(float pitch:{1.54f,1.46f,1.35f,1.22f,1.12f}){
                const float halfW=(companySize-1)*pitch*.5f+margin;
                const float halfD=2.08f;
                const float slide=width*.5f-halfW-.39f,inset=depth*.5f-halfD-.39f;
                if(slide<0||inset<0)continue;
                const V half=across*halfW+back*halfD;
                const int nx=std::clamp(int(std::ceil(slide/2.6f)),1,12);
                const int nz=std::clamp(int(std::ceil(inset/1.4f)),1,18);
                const V mid{(b.lo.x+b.hi.x)*.5f,b.hi.y,(b.lo.z+b.hi.z)*.5f};
                Deck best{};
                float cost=1.e20f;
                for(int z=-nz;z<=nz;++z)for(int x=-nx;x<=nx;++x){
                    const V centre=mid+across*(x*slide/nx)+back*(z*inset/nz);
                    const V offset=centre-mid;
                    const float rank=Norm(offset)+.084f*Norm(centre-player);
                    if(rank>=cost||Norm(centre-player)<54.f)continue;
                    const float lift=centre.y-m.land.Sample(centre.x,centre.z);
                    if(lift<5.f||grid.Covered(centre,half))continue;
                    Deck deck{centre,across,back,i,tile.structure,pitch,lift};
                    if(!Supported(m,deck)){++rejected;continue;}
                    best=deck;cost=rank;
                }
                if(cost<1.e19f){decks.push_back(best);break;}
            }
        }
    }
    const auto scanned=Clock::now();
    std::vector<Deck> chosen;
    out.reserve(count);
    U seen=0;
    float smallest=1.e9f,largest=0;
    for(U index=0;index<companyCount;++index){
        const auto& zone=wards[index];
        const Deck* picked=nullptr;
        float cost=1.e20f;
        for(const auto& d:decks){
            bool busy=false;
            for(const auto& other:chosen){
                const auto s=other.centre-d.centre;
                if(d.site==other.site||s.x*s.x+s.z*s.z<54.f*54.f){busy=true;break;}
            }
            if(busy)continue;
            const V c=d.centre;
            const V q=target-c;
            const float distance=std::hypot(c.x-zone.x,c.z-zone.z);
            // Prefer a broad front, not an end-on row. Both the line
            // and most of the supporting platform should be visible.
            const float facing=std::abs(d.back.x*q.x+d.back.z*q.z)/std::max(1.f,std::hypot(q.x,q.z));
            float rank=distance+27.f*(1.f-facing)+54.f*(1.54f-d.pitch)
                -.14f*std::min(100.f,d.clearance);
            if(m.structures[d.site].use==Use::Hall)rank-=19.f;
            if(rank>=cost)continue;
            if(!Visible(grid,m,c,target))rank+=index<3?28.f:44.f;
            if(rank<cost){cost=rank;picked=&d;}
        }
        if(!picked)break;
        auto d=*picked;
        const V front=player-d.centre;
        if(d.back.x*front.x+d.back.z*front.z>0)d.back=d.back*-1.f;
        d.across={-d.back.z,0,d.back.x};
        chosen.push_back(d);
        U open=0;
        for(U n=0;n<companySize;++n){
            const auto foot=d.Foot(n);
            out.push_back({foot,d.tile});
            if(Visible(grid,m,foot,target))++open;
        }
        smallest=std::min(smallest,d.centre.y);
        largest=std::max(largest,d.centre.y);
        seen+=open;
        std::printf("[CrownCompany] squad=%u tile=%u site=%u kind=%u soldiers=%u at=%.1f,%.1f,%.1f "
            "spacing=%.2f height=%.1f open=%u\n",index,d.tile,d.site,U(m.structures[d.site].use),companySize,
            d.centre.x,d.centre.y,d.centre.z,d.pitch,d.clearance,open);
    }
    using Millis=std::chrono::duration<double,std::milli>;
    std::printf("[Perches] count=%zu squads=%zu line=%u candidates=%zu tested=%u low=%u open=%u "
        "altitude=%.1f..%.1f scanMs=%.2f selectMs=%.2f\n",out.size(),chosen.size(),companySize,
        decks.size(),tested,rejected,seen,smallest,largest,Millis(scanned-start).count(),Millis(Clock::now()-scanned).count());
    if(out.size()==count)return true;
    out.clear();
    return false;
}
} // namespace Perches

bool PlaceArchers(const Matter& matter,const Plan& plan,V player,std::vector<Perch>& positions){
    return Perches::Bake(matter,plan,player,positions);
}
} // namespace CrownCity
