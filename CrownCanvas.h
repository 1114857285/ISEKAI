#pragma once
#include "CrownPlay.h"
#include <array>
#include <functional>
#include <memory>
#include <wrl/client.h>
#include <d3d12.h>
struct RenderFrameContext;
class FrameBuffer;
namespace CrownCity {
// Direct HDR drawing owned by the game scene. No emitter assets or editor.
class Canvas {
    template<class T> using Handle=Microsoft::WRL::ComPtr<T>;
    Handle<ID3D12RootSignature> root;
    Handle<ID3D12PipelineState> contact, finish, ridges, refraction;
    Handle<ID3D12PipelineState> extract, reduce, aperture;
    Handle<ID3D12DescriptorHeap> inputs, lensTargets;
    ID3D12Resource* source=nullptr; // borrowed; Bind is called on every resize
    ID3D12Resource* dry=nullptr;    // borrowed: the depth before the water
    bool wet=false;
    enum : unsigned { Highlights, Mids, Wide, Combined, LensCount };
    struct LensSurface {
        Handle<ID3D12Resource> texture;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
        D3D12_GPU_DESCRIPTOR_HANDLE srv{};
        unsigned w=0,h=0;
    };
    std::array<LensSurface,LensCount> lens{};
    struct Airborne;
    std::unique_ptr<Airborne> motes;
    struct Beat { Flash flash; float begin,radius; unsigned seed; };
    std::vector<Beat> beats;
    std::vector<Energy::Distortion> fields;
    unsigned seed=0,epoch=0;
public:
    Canvas();
    ~Canvas();
    static constexpr DXGI_FORMAT Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
    bool Init();
    bool Bind(FrameBuffer&,unsigned displayWidth,unsigned displayHeight);
    void Source(ID3D12Resource*);
    // This frame has water: its pixels get no contact shading. Test build.
    void Water(ID3D12Resource* depthBefore);
    void Light(RenderFrameContext&,const Play&);
    void Sparks(RenderFrameContext&,const Play&,Fracture::PhaseTrace&);
    // Haze: draws what hot air does to the picture into a target of the size given.
    using Haze=std::function<bool(D3D12_CPU_DESCRIPTOR_HANDLE,unsigned w,unsigned h)>;
    void Grade(RenderFrameContext&,const Play&,int w,int h,Fracture::PhaseTrace&,bool temporal,const Haze& haze={});
};
}
