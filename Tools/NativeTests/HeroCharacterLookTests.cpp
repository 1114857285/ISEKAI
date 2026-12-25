#include "../../HeroCharacterLook.h"
#include "../../PrimitiveMeshFactory.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <queue>

using namespace isekai::hero_look;

template<class Shape>
bool Connected(Shape solid) {
    std::array<bool,4096> visited{};
    std::queue<std::array<int,3>> queue;
    int filled=0;
    for(int z=0;z<16;++z) for(int y=0;y<16;++y) for(int x=0;x<16;++x) if(solid(x,y,z)) {
        if(filled++==0) {queue.push({x,y,z}); visited[x+y*16+z*256]=true;}
    }
    int reached=0;
    while(!queue.empty()) {
        const auto p=queue.front(); queue.pop(); ++reached;
        for(int axis=0;axis<3;++axis) for(int dy : {-1,1}) {
            auto q=p; q[axis]+=dy;
            if(!solid(q[0],q[1],q[2])) continue;
            const auto i=q[0]+16*q[1]+256*q[2];
            if(!visited[i]) { visited[i]=true; queue.push(q); }
        }
    }
    return filled>0 && reached==filled;
}

int main(int argc,char** argv) {
    static_assert(Resolve(true,"Player.Sandbox.CubeRig")==Style::Player);
    static_assert(Resolve(false,"Isekai.Greenfall.Npc.Adventurer.CubeRig")==Style::Nia);
    static_assert(Resolve(false,"Isekai.WildForest.Npc.Companion.Adventurer.CubeRig")==Style::Nia);
    static_assert(Resolve(false,"Isekai.Greenfall.Guild.Npc.Adventurer.ReportReader")==Style::Existing);
    static_assert(Resolve(false,"Arena.Soldier.Nia")==Style::Existing);
    static_assert(!TravelVest(7,7,15) && TravelVest(3,7,15) && TravelVest(8,7,0));
    if(!Connected(TravelVest)) return 1;
    constexpr std::array names{"player-crown","nia-crown","tunic","shoulder","sleeve","vest","skull","hair-lock","eye","iris"};
    std::ofstream exportObj;
    if(argc==2) {
        exportObj.open(argv[1]);
        if(!exportObj) return 7;
        exportObj << "# Isekai actual engine mesh masters: normalized part-local, Y up; not an assembled or skinned character\n";
    }
    size_t nextVertex=1;
    for (const auto k : {PrimitiveMeshKind::HeroHairSweep,PrimitiveMeshKind::HeroHairNia,
        PrimitiveMeshKind::HeroTunic,PrimitiveMeshKind::HeroShoulder,PrimitiveMeshKind::HeroSleeve,PrimitiveMeshKind::HeroTravelVest,
        PrimitiveMeshKind::HeroSkull,PrimitiveMeshKind::HeroHairLock,PrimitiveMeshKind::HeroEyeGraphic,PrimitiveMeshKind::HeroIrisGraphic}) {
        PrimitiveMeshBuildDesc desc{}; desc.kind=k;
        const auto mesh=PrimitiveMeshFactory::Build(desc);
        if (mesh.indices.size()<24||mesh.indices.size()>720||mesh.indices.size()%3) return 2;
        for (const auto i:mesh.indices) if(i>=mesh.vertices.size()) return 3;
        for (const auto& v:mesh.vertices) {
            if(!(v.texcoord.x>=-.08f&&v.texcoord.x<=1.08f&&v.texcoord.y>=-.08f&&v.texcoord.y<=1.08f)) return 4;
            if(!(std::fabs(v.normal.x*v.tangent.x+v.normal.y*v.tangent.y+v.normal.z*v.tangent.z)<.0001f)) return 5;
        }
        for(size_t i=0;i+2<mesh.indices.size();i+=3) {
            const auto& a=mesh.vertices[mesh.indices[i]]; const auto& b=mesh.vertices[mesh.indices[i+1]]; const auto& c=mesh.vertices[mesh.indices[i+2]];
            using namespace DirectX;
            const auto ab=XMVectorSubtract(XMLoadFloat3(&b.position),XMLoadFloat3(&a.position));
            const auto ac=XMVectorSubtract(XMLoadFloat3(&c.position),XMLoadFloat3(&a.position));
            if(!(XMVectorGetX(XMVector3Dot(XMVector3Cross(ab,ac),XMLoadFloat3(&a.normal)))>0)) return 6;
        }
        std::printf("kind=%u triangles=%zu\n",static_cast<unsigned>(k),mesh.indices.size()/3);
        if(exportObj.is_open()) {
            const auto part=static_cast<size_t>(k)-static_cast<size_t>(PrimitiveMeshKind::HeroHairSweep);
            exportObj << "o " << names.at(part) << '\n';
            for(const auto& v:mesh.vertices) exportObj << "v " << v.position.x+static_cast<float>(part)*1.25f << ' ' << v.position.y << ' ' << v.position.z << '\n';
            for(const auto& v:mesh.vertices) exportObj << "vt " << v.texcoord.x << ' ' << 1.f-v.texcoord.y << '\n';
            for(const auto& v:mesh.vertices) exportObj << "vn " << v.normal.x << ' ' << v.normal.y << ' ' << v.normal.z << '\n';
            for(size_t i=0;i<mesh.indices.size();i+=3) {
                exportObj << "f";
                for(size_t j=0;j<3;++j) {
                    const auto index=nextVertex+mesh.indices[i+j];
                    exportObj << ' ' << index << '/' << index << '/' << index;
                }
                exportObj << '\n';
            }
            nextVertex+=mesh.vertices.size();
            if(!exportObj) return 8;
        }
    }
    return 0;
}
