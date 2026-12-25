#pragma once
#include "EcsWorld.h"
#include "LightweightClothSimulation.h"
#include "PrimitiveRenderer.h"
#include <vector>

struct GameplayClothDesc {
    std::string name;
    DirectX::XMFLOAT3 anchorMeters={};
    float yawRadians=0;
    DirectX::XMFLOAT4 color={0.12f,0.42f,0.66f,1};
    LightweightCloth::Config simulation;
};
class GameplayClothSystem {
public:
    void Configure(EcsWorld& world,RenderScene& scene,const std::vector<GameplayClothDesc>& descriptions);
    void Clear(EcsWorld& world);
    // Mount or retire only the visit's anchors. The mesh slots are reusable.
    void SetResident(EcsWorld& world,bool resident);
    void TickAndSubmit(EcsWorld& world,RenderScene& scene,PrimitiveRenderer& renderer,
        ID3D12GraphicsCommandList* cmd,float deltaSeconds,const EcsRenderSubmitFilter& filter,
        const DirectX::XMFLOAT3& cameraMeters);
    void DrawDebugPanel();
private:
    struct Entry {
        GameplayClothDesc desc;
        EcsEntity anchor;
        RenderAssetHandle asset;
        LightweightCloth::Simulation simulation;
        PrimitiveMeshData mesh;
        bool uploaded=false;
    };
    std::vector<Entry> mEntries;
    bool mWind=true,mWire=false,mPaused=false;
    float mWindAcceleration=7.f,mStiffness=100.f;
    uint32_t mVisibleCount=0,mActiveParticles=0,mActiveSprings=0;
    float mSimulationMs=0,mMaxStretch=1;
};
GameplayClothSystem& GetGameplayClothSystem();
