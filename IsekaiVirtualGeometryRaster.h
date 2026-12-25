#pragma once

#include "Direct3D12.h"
#include "IsekaiVirtualGeometryGpuDraw.h"

class Material;
struct IDxcBlob;

namespace IsekaiVirtualGeometry {

enum class ColorVariant : std::uint8_t { Original, Early, Packed, Both };
enum class RasterPreparation : std::uint8_t { Pending, Ready, Failed };

// First rigid glTF lane binds the very same material objects and pixel
// program as legacy. Constants are the original camera/object and cascade
// snapshots. This entry is single-instance until the GPU object table lands.
class GeometryRaster {
public:
    GeometryRaster()=default;
    ~GeometryRaster();
    GeometryRaster(const GeometryRaster&)=delete;
    GeometryRaster& operator=(const GeometryRaster&)=delete;

    RasterPreparation AdvanceCreate(bool meshShader,bool passClip,bool amplifyMesh,bool pairBlocks,
        ColorVariant color,bool warmupMeshShaders);
    bool PreparePbr(Material* const* materials,std::uint32_t count,const ForwardRenderTargetLayout&);
    bool PrepareShadow(DXGI_FORMAT,int depthBias,float slopeBias);
    bool DrawPbr(ID3D12GraphicsCommandList*,GeometryGpuDraw&,const GeometryGpuDrawFrame&,
        D3D12_GPU_VIRTUAL_ADDRESS object,Material* const* materials,std::uint32_t count) const;
    // Binds the forward DSV without clearing it, only after the exact opaque color draw is ready.
    bool DrawPbrDepth(ID3D12GraphicsCommandList*,GeometryGpuDraw&,const GeometryGpuDrawFrame&,
        D3D12_GPU_VIRTUAL_ADDRESS object,Material* const* materials,std::uint32_t count,D3D12_CPU_DESCRIPTOR_HANDLE dsv);
    bool DrawShadow(ID3D12GraphicsCommandList*,GeometryGpuDraw&,const GeometryGpuDrawFrame&,D3D12_GPU_VIRTUAL_ADDRESS light,
        D3D12_GPU_VIRTUAL_ADDRESS object,std::uint32_t materialCount,std::uint32_t cascade) const;

private:
    struct Entry { Material* material{};ID3D12PipelineState* pso{};bool specialized{}; };
    struct MeshPbrPipeline { StandardPsoDesc state{};bool specialized{},depthOnly{};ID3D12PipelineState* pso{}; };
    std::vector<Entry> mMaterials;
    // Mesh material entries borrow these PSOs; vertex-pull entries still own their PSO.
    std::vector<MeshPbrPipeline> mMeshPbrPipelines;
    void ReleasePbrPipelines(const char* reason);
    ID3D12PipelineState* GetMeshPbrPipeline(const StandardPsoDesc&,bool specialized,bool depthOnly=false);
    ID3D12RootSignature* mPbrRoot{};
    ID3D12RootSignature* mShadowRoot{};
    ID3D12CommandSignature* mPbrSignature{};
    ID3D12CommandSignature* mShadowSignature{};
    ID3DBlob* mPbrVertex{};
    ID3DBlob* mShadowVertex{};
    IDxcBlob* mPbrMesh{};
    IDxcBlob* mShadowMesh{};
    IDxcBlob* mMeshPixel{};
    IDxcBlob* mVariantPixel{};
    IDxcBlob* mPbrAmplify{};
    IDxcBlob* mShadowAmplify{};
    bool mMeshShader{};
    bool mWarmupScoped{};
    ColorVariant mColorVariant{};
    mutable bool mColorVariantReported{};
    ID3D12PipelineState* mShadowPso{};
    ForwardRenderTargetLayout mLayout{};
    DXGI_FORMAT mDepth{};
    int mBias{};
    float mSlope{};
};
}
