// Offline structural and arithmetic regression only. Does not exercise DX12.
#include "CrownMatter.h"
#include <cassert>
#include <cstdio>
#include <numeric>
using namespace CrownCity;
int main(){
    auto p=MakePlan();
    Fracture::Topology t;
    Fracture::Skin s;
    Matter m;
    assert(m.Build(p,t,s));
    unsigned houses=0,targets=0;
    for(auto& site:m.structures) {
        if(site.use==Use::House)++houses;
        if(site.use==Use::Crown){++targets;assert(site.apex>0);}
    }
    std::printf("houses=%u crowns=%u groups=%u\n",houses,targets,t.clusters);
    assert(houses>=120&&targets==3);
    for(auto& f:s.facings)assert(f.cell<t.total);
    std::vector<U> tile(t.total),root(t.tiles.size()+1);
    std::iota(root.begin(),root.end(),0u);
    auto top=[&](U i){while(i!=root[i])i=root[i];return i;};
    for(auto& a:t.tiles) {
        assert(a.lo.y>=-.0002f);
        if(a.lo.y<.001f)root[a.source+1]=0;
        for(U i=0;i<a.count;++i)tile[a.base+i]=a.source+1;
    }
    for(auto& b:t.bonds) {
        U a=tile[b.a],c=tile[b.b];
        assert(t.tiles[a-1].unused==t.tiles[c-1].unused);
        a=top(a);c=top(c);if(a!=c)root[std::max(a,c)]=std::min(a,c);
    }
    int floating=0,overlap=0;
    for(auto& a:t.tiles){
        if(top(a.source+1)!=0&&++floating<5)
            std::printf("unattached tile=%u xyz=(%.2f,%.2f,%.2f)\n",a.source,a.lo.x,a.lo.y,a.lo.z);
        for(auto& b:t.tiles) {
            if(b.source<=a.source)continue;
            V v=Fracture::Min(a.hi,b.hi)-Fracture::Max(a.lo,b.lo);
            if(v.x>.003f&&v.z>.003f&&v.y>.003f&&++overlap<=7)
                std::printf("overlap %u %.2f %.2f %.2f with %u %.2f %.2f %.2f depth=(%.2f %.2f %.2f)\n",
                    a.source,a.lo.x,a.lo.y,a.lo.z,b.source,b.lo.x,b.lo.y,b.lo.z,v.x,v.y,v.z);
        }
    }
    std::printf("unsupported=%d intersections=%d\n",floating,overlap);
    if(floating||overlap)return 3;
    // A full clear should produce no hits and be reversible with no rebake.
    const auto origin=V{31.f,7.f,-244.f},dir=V{0,0,1};
    const auto hit=m.Trace(origin,dir,120.f);
    assert(hit.Found()&&!m.Trace(origin,{0,1,0},120.f).Found());
    Fracture::Publication a;
    for(auto& v:t.tiles) {
        a.removed.emplace_back(v.count);
        std::iota(a.removed.back().begin(),a.removed.back().end(),0u);
    }
    a.cut=t.total;
    Loss change;
    assert(m.Apply(a,change)&&m.destroyed.crowns==3&&!m.Trace(origin,dir,120.f).Found());
    assert(!m.Apply(a,change));
    m.Restore();
    assert(m.Trace(origin,dir,120.f).tile==hit.tile&&m.destroyed.cells==0);
    std::puts("All structural and collision arithmetic checks passed.");
}
