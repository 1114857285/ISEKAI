#pragma once
// AI_NAV_WATER_BASE. The one surface of the water near the view: 64 m at
// 6.25 cm (Res/physics_swell.hlsl). Bodies, stones, drops, falls, blasts and
// the wind push it; waves of every length answer with their true speed, and
// foam comes from how that surface moves. The result lives behind the
// particles in GpuWater's buffer. PhysicsGpuSwell.inl has the definitions.
#include "PhysicsGpuFlip.h"

namespace Phys {
class GpuSwell {
public:
    static constexpr unsigned kSide=1024,kLevels=5,kRows=2; // kRows: ROWS in physics_swell.hlsl
    static constexpr float kPitch=.0625f;
    static constexpr unsigned kFroth=196608; // lumps of bubbles
    static constexpr std::uint64_t kBytes=64+47ull*kSide*kSide+64+32ull*kFroth;
    bool Init();
    void Release();
    // What is drawn, as a texture with all its sizes: height, foam, slope x and
    // z. The filter of the GPU does in one read what took eight and their sum.
    ID3D12Resource* Picture() const {return picture_.Get();}
    // `base` is where this region begins in `state`, which is ready to be copied from.
    void Paint(ID3D12GraphicsCommandList*,ID3D12Resource* state,std::uint64_t base);
    void Restart(){live_=false;shown_=true;}
    bool Ready() const {return root_!=nullptr;}
    bool Live() const {return live_;}
    void SetSalt(bool sea){salt_=sea;} // foam lasts on the sea, AI_NAV_WATER_AIR
    void Drip(float x,float z,float volume,float down){drop_[0]=x;drop_[1]=z;drop_[2]=volume;drop_[3]=down;}
    // The window lies ahead of the camera; `depth` of the water in it.
    template<class H,class L> void Place(const GpuFlip::Camera& eye,H height,L level){
        const float run=std::max(.001f,std::hypot(eye.lookX,eye.lookZ));
        x_=eye.x+eye.lookX/run*20.f;z_=eye.z+eye.lookZ/run*20.f;
        double sum=0;unsigned n=0;
        for(int j=-3;j<=3;++j)for(int i=-3;i<=3;++i){
            const float x=x_+8.f*float(i),z=z_+8.f*float(j),h=level(x,z)-height(x,z);
            if(h>.1f){sum+=h;++n;}
        }
        depth_=n?float(sum/n):0;
    }
    // Once per frame, after the last substep. True if it left its own root
    // signature on the list. Costs nothing without water in view.
    bool Step(ID3D12GraphicsCommandList*,const GpuFlip::View&,D3D12_GPU_VIRTUAL_ADDRESS solids,D3D12PhaseTrace*);
private:
    enum Kernel:unsigned {KPress,KTransform,KTravel,KRise,KFroth,KShrink,KPublish,KernelCount};
    struct Constants {
        unsigned nx,nz;int ox,oz,px,pz;unsigned flags,axis;
        float pitch,originX,originZ,dx,dt,gravity,depth;unsigned h;
        float gain,fade,most,breeze;
        unsigned u,w,ping,serial;
        float drop[4],peak;
    };
    static_assert(sizeof(Constants)==29*4);
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_[KernelCount];
    Microsoft::WRL::ComPtr<ID3D12Resource> picture_;
    float x_=0,z_=0,depth_=0,drop_[4]{};
    int px_=0,pz_=0;
    unsigned serial_=0;
    bool live_=false,shown_=true,salt_=false;
};
} // namespace Phys
