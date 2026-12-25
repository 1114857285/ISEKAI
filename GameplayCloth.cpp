#include "GameplayCloth.h"
#include "ThirdParty/imgui/imgui.h"
#include <chrono>
#include <cstdio>

using namespace DirectX;
using namespace LightweightCloth;

namespace {
XMFLOAT3 Position(Vec3 v) { return {v.x,v.y,v.z}; }
void BuildClothMesh(PrimitiveMeshData& mesh,const Simulation& sim) {
    const auto& cfg=sim.Settings();
    const uint32_t count=cfg.columns*cfg.rows;
    mesh.vertices.resize(count*2);
    // Separate reversed faces give correct outward normals on both sides.
    for(uint32_t side=0;side<2;++side) for(uint32_t y=0;y+1<cfg.rows;++y)
        for(uint32_t x=0;x+1<cfg.columns;++x) {
            uint32_t a=y*cfg.columns+x+side*count,b=a+1,c=a+cfg.columns,d=c+1;
            if(side==0) mesh.indices.insert(mesh.indices.end(),{a,c,b,b,c,d});
            else mesh.indices.insert(mesh.indices.end(),{a,b,c,b,d,c});
        }
    // A contrasting sewn border carries useful shape information without textures.
    PrimitiveMeshMaterialSlot surface; surface.startIndex=0;
    surface.indexCount=static_cast<uint32_t>(mesh.indices.size());
    mesh.materialSlots.push_back(surface);
}
void UpdateClothVertices(PrimitiveMeshData& mesh,const Simulation& sim) {
    const auto& cfg=sim.Settings(); uint32_t count=cfg.columns*cfg.rows;
    for(uint32_t y=0;y<cfg.rows;++y) for(uint32_t x=0;x<cfg.columns;++x) {
        const uint32_t i=y*cfg.columns+x;
        Vec3 horizontal=sim.PresentationPosition(y*cfg.columns+std::min(x+1,cfg.columns-1))
            -sim.PresentationPosition(y*cfg.columns+(x==0?0:x-1));
        Vec3 vertical=sim.PresentationPosition(std::min(y+1,cfg.rows-1)*cfg.columns+x)
            -sim.PresentationPosition((y==0?0:y-1)*cfg.columns+x);
        Vec3 normal=Unit(Cross(vertical,horizontal));
        Vec3 tangent=Unit(horizontal,{1,0,0});
        for(uint32_t side=0;side<2;++side) {
            auto& v=mesh.vertices[i+side*count];
            // Tiny thickness avoids coplanar double-sided depth competition.
            v.position=Position(sim.PresentationPosition(i)+normal*(side==0?0.004f:-0.004f));
            v.normal=Position(normal*(side==0?1.f:-1.f));
            v.tangent={tangent.x,tangent.y,tangent.z,side==0?1.f:-1.f};
            v.texcoord={static_cast<float>(x)/(cfg.columns-1),static_cast<float>(y)/(cfg.rows-1)};
        }
    }
}
void SubmitStrand(RenderScene& scene,const XMMATRIX& anchor,Vec3 a,Vec3 b,
    float thickness,XMFLOAT4 color,const char* name,uint32_t owner) {
    Vec3 up=Unit(b-a,{0,1,0});
    Vec3 right=Unit(Cross(up,std::fabs(up.z)<0.9f?Vec3{0,0,1}:Vec3{1,0,0}),{1,0,0});
    Vec3 forward=Unit(Cross(right,up)); Vec3 mid=(a+b)*0.5f;
    XMMATRIX local(
        right.x*thickness,right.y*thickness,right.z*thickness,0,
        up.x*Length(b-a),up.y*Length(b-a),up.z*Length(b-a),0,
        forward.x*thickness,forward.y*thickness,forward.z*thickness,0,
        mid.x,mid.y,mid.z,1);
    XMFLOAT4X4 transform; XMStoreFloat4x4(&transform,local*anchor);
    PrimitiveRenderDesc material; material.baseColor=color; material.roughness=0.95f;
    scene.SubmitPrimitiveMesh(transform,material,name,owner);
}
}
GameplayClothSystem& GetGameplayClothSystem() { static GameplayClothSystem system; return system; }

void GameplayClothSystem::Clear(EcsWorld& world) {
    SetResident(world,false);
    mEntries.clear(); mVisibleCount=mActiveParticles=mActiveSprings=0;
}
void GameplayClothSystem::SetResident(EcsWorld& world,bool resident) {
    for(auto& e:mEntries) {
        if(!resident) {
            if(world.IsAlive(e.anchor)) world.DestroyEntity(e.anchor);
            e.anchor={};
        } else if(!world.IsAlive(e.anchor)) {
            e.simulation.Initialize(e.desc.simulation);
            e.anchor=world.CreateEntity(e.desc.name.c_str());
            EcsTransformComponent transform;
            transform.position=e.desc.anchorMeters;
            transform.rotationEulerRadians.y=e.desc.yawRadians;
            world.AddTransform(e.anchor,transform);
        }
    }
    if(!resident) mVisibleCount=mActiveParticles=mActiveSprings=0;
}
void GameplayClothSystem::Configure(EcsWorld& world,RenderScene& scene,
    const std::vector<GameplayClothDesc>& descriptions) {
    Clear(world);
    // Hard cap: environment cloth is decorative; it cannot consume an army budget.
    mEntries.reserve(std::min(descriptions.size(),size_t{16}));
    for(const auto& desc:descriptions) {
        if(mEntries.size()==16) break;
        Entry e; e.desc=desc; e.simulation.Initialize(desc.simulation);
        if(desc.simulation.rows>1) {
            StaticModelRenderAssetDesc assetDesc; assetDesc.sourcePath=L"Procedural/RubberCloth";
            e.asset=scene.RegisterStaticModelAsset(assetDesc);
            BuildClothMesh(e.mesh,e.simulation);
        }
        mEntries.push_back(std::move(e));
    }
    SetResident(world,true);
    std::printf("[Cloth] configured=%zu maxActive=16 fixedStep=120Hz maxSteps=8 noParticleEntities=1\n",mEntries.size());
}
void GameplayClothSystem::TickAndSubmit(EcsWorld& world,RenderScene& scene,
    PrimitiveRenderer& renderer,ID3D12GraphicsCommandList* cmd,float dt,
    const EcsRenderSubmitFilter& filter,const XMFLOAT3& camera) {
    mVisibleCount=mActiveParticles=mActiveSprings=0; mMaxStretch=1;
    const auto begin=std::chrono::steady_clock::now();
    for(size_t index=0;index<mEntries.size();++index) {
        auto& e=mEntries[index]; const auto* t=world.GetTransform(e.anchor);
        if(!t||!world.IsAlive(e.anchor)) continue;
        const auto& p=t->position;
        if(filter.enabled&&(p.x<filter.min.x||p.x>filter.max.x||p.z<filter.min.z||p.z>filter.max.z)) continue;
        float dx=p.x-camera.x,dy=p.y-camera.y,dz=p.z-camera.z;
        if(dx*dx+dy*dy+dz*dz>65.f*65.f) continue;
        e.simulation.SetStiffness(mStiffness);
        if(!mPaused) e.simulation.Advance(dt,mWind,mWindAcceleration,static_cast<float>(index)*1.7f);
        ++mVisibleCount; mActiveParticles+=static_cast<uint32_t>(e.simulation.Particles().size());
        mActiveSprings+=static_cast<uint32_t>(e.simulation.Springs().size());
        mMaxStretch=std::max(mMaxStretch,e.simulation.MaxStretchRatio());
        const XMMATRIX anchor=XMMatrixRotationY(t->rotationEulerRadians.y)*XMMatrixTranslation(p.x,p.y,p.z);
        if(e.simulation.Settings().rows>1) {
            UpdateClothVertices(e.mesh,e.simulation);
            if(!e.uploaded) {
                e.uploaded=renderer.RegisterModelMesh(cmd,e.asset,e.mesh);
                if(e.uploaded) std::printf("[Cloth] meshReady name=%s vertices=%zu indices=%zu anchor=(%.2f,%.2f,%.2f)\n",
                    e.desc.name.c_str(),e.mesh.vertices.size(),e.mesh.indices.size(),p.x,p.y,p.z);
            }
            if(e.uploaded&&renderer.UpdateModelMeshVertices(e.asset,e.mesh.vertices)) {
                XMFLOAT4X4 matrix; XMStoreFloat4x4(&matrix,anchor);
                PrimitiveRenderDesc material; material.baseColor=e.desc.color;
                material.roughness=0.96f;
                scene.SubmitStaticModel(e.asset,matrix,material,e.desc.name.c_str(),e.anchor.id);
            }
            // A visible bound seam uses the same simulated vertices, never detached props.
            const auto& cfg=e.simulation.Settings();
            for(uint32_t x=0;x+1<cfg.columns;++x)
                SubmitStrand(scene,anchor,e.simulation.PresentationPosition((cfg.rows-1)*cfg.columns+x),
                    e.simulation.PresentationPosition((cfg.rows-1)*cfg.columns+x+1),0.024f,
                    {0.95f,0.69f,0.20f,1},e.desc.name.c_str(),e.anchor.id);
        }
        if(mWire||e.simulation.Settings().rows==1) for(const auto& s:e.simulation.Springs()) {
            if(!mWire&&s.kind!=0) continue;
            XMFLOAT4 color=s.kind==0?XMFLOAT4{0.26f,0.92f,0.50f,1}:
                s.kind==1?XMFLOAT4{1,0.58f,0.12f,1}:XMFLOAT4{0.25f,0.58f,1,1};
            SubmitStrand(scene,anchor,e.simulation.PresentationPosition(s.a),e.simulation.PresentationPosition(s.b),
                mWire?0.012f:0.055f,color,e.desc.name.c_str(),e.anchor.id);
        }
    }
    mSimulationMs=std::chrono::duration<float,std::milli>(std::chrono::steady_clock::now()-begin).count();
}
void GameplayClothSystem::DrawDebugPanel() {
    if(mEntries.empty()) return;
    ImGui::SetNextWindowSize(ImVec2(370,0),ImGuiCond_FirstUseEver);
    if(ImGui::Begin("Rubber & Cloth | GY31 No.05")) {
        ImGui::Checkbox("Wind",&mWind); ImGui::SameLine(); ImGui::Checkbox("Pause",&mPaused);
        ImGui::SliderFloat("Wind acceleration (m/s2)",&mWindAcceleration,0,18);
        ImGui::SliderFloat("Spring stiffness (N/m)",&mStiffness,25,200);
        ImGui::Checkbox("Show spring network",&mWire);
        if(ImGui::Button("Gust")) for(auto& e:mEntries) e.simulation.Impulse({0,0,3.5f});
        ImGui::SameLine();
        if(ImGui::Button("Pull down")) for(auto& e:mEntries) e.simulation.Impulse({0,-2.5f,0});
        ImGui::SameLine();
        if(ImGui::Button("Reset")) for(auto& e:mEntries) e.simulation.Reset();
        ImGui::Separator();
        ImGui::Text("Visible %u | particles %u | springs %u",mVisibleCount,mActiveParticles,mActiveSprings);
        ImGui::Text("CPU update + submit %.3f ms | stretch %.3fx",mSimulationMs,mMaxStretch);
        ImGui::TextWrapped("Hooke springs + shear + bending, gravity and damping. Fixed 120 Hz; max 8 steps/frame. No self/body collision in V1.");
    }
    ImGui::End();
}
