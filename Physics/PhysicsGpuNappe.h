#pragma once
// AI_NAV_WATER_BRINK. Water over the edge of a deck or a cliff near the view,
// divided into the streams that leave through the real gaps of the stone and
// fall freely (Res/physics_nappe.hlsl). The packets of the depth field keep
// the litres and the landing. It also joins parcels of spray that fly alike
// (AI_NAV_WATER_PUFF). The result lies behind the surface of GpuSwell
// in GpuWater's buffer. PhysicsGpuNappe.inl has the definitions.
#include "PhysicsGpuFlip.h"

namespace Phys {
class GpuNappe {
public:
    static constexpr unsigned kWindow=64,kCrest=1024,kStreams=65536,kPuffs=16384,
        kFaces=4096,kShown=1536,kStrips=12288; // as in physics_water_fields.hlsli
    static constexpr std::uint64_t kBytes=64+128ull*kWindow*kWindow+4ull*kCrest*kCrest+64ull*kStreams+48ull*kPuffs,
        // AI_NAV_WATER_DRAPE: heads, rows, lists and the knots of the falling surface
        kCrestBytes=32+4ull*327680, // AI_NAV_WATER_CREST, behind the stains and the power
        kLoftBytes=32+4ull*131072,  // AI_NAV_WATER_DROPS, behind the crests
        kFlyBytes=64+4ull*(131072+262144),   // AI_NAV_WATER_FLYING, _CROWDED (binCount), behind these
        kDrapeBytes=64+16ull*kFaces+32ull*64*kFaces+16ull*kShown+4ull*kStrips+48ull*3*65*kShown;
    static constexpr unsigned kDraw=16;            // offset of the arguments of the draw
    bool Init();
    void Release();
    bool Ready() const {return root_!=nullptr;}
    bool Live() const {return live_;}
    void Restart(){live_=false;}
    // The stones are looked at again when they change or the view has moved on.
    bool Moved() const {return Ready()&&seen_&&(!held_||wantX_!=x_||wantZ_!=z_);}
    void Place(const GpuFlip::Camera& eye,float pitch,float originX,float originZ){
        eye_=eye;seen_=true;
        const float run=std::max(.001f,std::hypot(eye.lookX,eye.lookZ));
        const auto first=[&](float at,float origin,int have){
            const float c=(at-origin)/pitch-float(kWindow/2);
            return held_&&std::abs(c-float(have))<14.f?have:int(std::floor(c/8.f+.5f))*8;
        };
        wantX_=first(eye.x+eye.lookX/run*30.f,originX,x_);
        wantZ_=first(eye.z+eye.lookZ/run*30.f,originZ,z_);
    }
    void Look(ID3D12GraphicsCommandList*,const GpuFlip::View&,D3D12_GPU_VIRTUAL_ADDRESS tiles,
              D3D12_GPU_VIRTUAL_ADDRESS cellTiles,D3D12_GPU_VIRTUAL_ADDRESS owners,unsigned cells);
    // Once per frame, after the last substep. True if it left its own root
    // signature on the list.
    bool Step(ID3D12GraphicsCommandList*,const GpuFlip::View&,std::uint64_t base,D3D12PhaseTrace*);
private:
    enum Kernel:unsigned {KClearCrest,KCrest,KBrink,KBegin,KShed,KLipRows,KPick,KDrape,KPuffClear,KPuffGather,KPuffStore,KPuffShow,KernelCount};
    struct Constants {
        unsigned nx,nz;int wx,wz;
        float pitch,originX,originZ,gravity;
        unsigned h,voxels,ready;float now;
        float eye[3],wide,look[3],dt,focal,spare[3];
    };
    static_assert(sizeof(Constants)==24*4);
    Constants Fill(const GpuFlip::View&) const;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12CommandSignature> dispatch_;
    Microsoft::WRL::ComPtr<ID3D12Resource> args_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_[KernelCount];
    GpuFlip::Camera eye_;
    int x_=0,z_=0,wantX_=0,wantZ_=0;
    unsigned wet_[4]{};                        // x, z, end x, end z of all that has been wet
    double now_=0;
    bool held_=false,seen_=false,live_=false;
};
} // namespace Phys
