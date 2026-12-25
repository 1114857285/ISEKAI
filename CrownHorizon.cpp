// AI_NAV_CROWN_HORIZON. GPU-visible ground and shadow casters share a live
// sample buffer with the fracture pipeline. See CrownCity/SOIL_CONTACT_CN.md.
#include "CrownHorizon.h"
#include "CrownTestBuild.h"
#include "RuntimeEnvironment.h"
#include "CrownFilm.h"
#include "CrownWaterPrograms.h"
#include "Physics/PhysicsWaterBed.h"
#include "Res/crown_water_lut.hlsli"
#include "D3D12PhaseTrace.h"
#include "Physics/PhysicsGpuWater.h"
#include "CrownGround.h"
#include "UploadManager.h"
#include "Direct3D12.h"
#include "D3D12ComputeBufferUtils.h"
#include "RenderFrameContext.h"
#include "ShadowRenderer.h"
#include "FrameBuffer.h"
#include "Camera.h"
#include <wrl/client.h>
#include <cstring>

ID3D12PipelineState* GenMeshPipeline(const D3D12_GRAPHICS_PIPELINE_STATE_DESC&,D3D12_SHADER_BYTECODE); // Direct3D12.cpp

namespace CrownCity {
namespace {
using namespace DirectX;
using Microsoft::WRL::ComPtr;
using U=std::uint32_t;
using Cmd=ID3D12GraphicsCommandList*;
constexpr auto owned=GpuResourceOwnerKind::FeatureOwned;
constexpr U cells=32, elements=6*cells*cells;
constexpr U indexOffset=512, heightOffset=indexOffset+elements*sizeof(std::uint16_t);
// A wet sample owns four half-cells. The central fan has four shared
// face centres and four shared corners, independently for each layer.
constexpr U patchArguments=32,patchIndices=96;
constexpr U wetHeader=2*sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
constexpr std::uint16_t patch[]={4,0,3, 4,3,6, 4,6,7, 4,7,8, 4,8,5, 4,5,2, 4,2,1, 4,1,0};
constexpr U patchSize=U(std::size(patch));
static_assert(patchArguments+wetHeader<=patchIndices&&patchIndices+6*sizeof(patch)<=indexOffset);
constexpr DXGI_FORMAT hdr=DXGI_FORMAT_R16G16B16A16_FLOAT;
static_assert(sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)==20 && heightOffset%256==0);
struct View {
    XMFLOAT4X4 matrix;
    XMFLOAT2 origin;
    U nx,nz;
    float pitch;
    U cull;
    U waterFields;   // AI_NAV_PHYSICS_WATER
    float clock;
    XMFLOAT4 screen; // inverse raster size, projection depth coefficients
    Phys::GpuWater::Window window;
    U civicPaving;
};
struct Lights {
    XMFLOAT4 eye,params;
    XMFLOAT4 position[RenderFrameContext::kMaxPointLights];
    XMFLOAT4 color[RenderFrameContext::kMaxPointLights];
};
static_assert(sizeof(View)==132 && sizeof(Lights)==544);
constexpr U lightStride=(sizeof(Lights)+255u)&~255u;

void Retire(ComPtr<ID3D12Resource>& buffer) {
    if (!buffer) return;
    UnregisterGpuResource(buffer.Get());
    ReleaseD3D12ObjectAfterGpuIdle(buffer.Detach(),"Crown.Ground");
}
D3D12_SHADER_BYTECODE Bytes(ID3DBlob* code) { return {code->GetBufferPointer(),code->GetBufferSize()}; }
void Transition(Cmd cmd,ID3D12Resource* r,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after) {
    const auto barrier=InitResourceBarrier(r,before,after);
    cmd->ResourceBarrier(1,&barrier);
}
} // namespace

struct Horizon::State {
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12CommandSignature> signature,dropletSignature;
    ComPtr<ID3D12PipelineState> spray,falls,resolveJets,probes,makeTable,makeBreeze;
    ComPtr<ID3D12PipelineState> cull,main,crackedBank,mainLaid,mainSeen,crackedLaid,crackedSeen,depth,wetCull,wetMain,wetOwners,wetMask,wetCalm,wetFalls;
    bool coarseWater=false;   // DX12_CROWN_WATER_RATE=1 for every pixel
    static constexpr U jetStart=6,flipStart=jetStart+2,mistStart=flipStart+4,latticeStart=mistStart+6,srvCount=latticeStart+2;
    ID3D12Resource* table=nullptr,*breeze=nullptr,*comets=nullptr,*swirl=nullptr,*holes=nullptr,*lattice=nullptr;
    ComPtr<ID3D12Resource> latticeStaging;
    // The particle build also keeps where and when the front water left its lip.
    const DXGI_FORMAT jetSurface=Phys::GpuFlip::Requested()?DXGI_FORMAT_R32G32B32A32_FLOAT:DXGI_FORMAT_R32G32_FLOAT;
    ID3D12Resource* scene[2]{},*jetImages[2]{};
    // AI_NAV_WATER_BEHIND: the picture and its depth once more, with the surfaces
    // of the water in them. Whatever flies is seen in front of those.
    ID3D12Resource* wetScene[2]{},*target[2]{};
    // AI_NAV_WATER_FLIP: front depth, motion, and the filter's other depth.
    ComPtr<ID3D12PipelineState> streams,drape,drapeMesh; // AI_NAV_WATER_BRINK, _DRAPE, _DRAPE_MESH
    ComPtr<ID3D12CommandSignature> meshSignature;
    ComPtr<ID3D12PipelineState> mist,mistTorn,mistCrest,mistFoot,resolveMist,makeComets,makeSwirl,makeHoles; // AI_NAV_WATER_MIST
    ID3D12Resource* mistImages[2]{};
    ComPtr<ID3D12PipelineState> beads,markTiles,smoothX,smoothY,resolveFlip,aloftFlip,contact; // AI_NAV_WATER_ALOFT, _CONTACT
    ComPtr<ID3D12PipelineState> film,drips,froth;         // AI_NAV_WATER_FILM, _FROTH
    ComPtr<ID3D12PipelineState> dropTorn,dropPuff,dropCrest,dropFoot; // AI_NAV_WATER_DROPS
    const Films* solids=nullptr;                   // for the frame being drawn
    ID3D12Resource* swell=nullptr;                 // GpuSwell::Picture, likewise
    Part part=Part::All;                           // of the ground
    ID3D12Resource* flipImages[3]{},*flipTiles=nullptr;   // AI_NAV_WATER_TILES
    U tileCount=0;
    static constexpr DXGI_FORMAT flipFormats[3]={DXGI_FORMAT_R32_FLOAT,hdr,DXGI_FORMAT_R32_FLOAT};
    ComPtr<ID3D12DescriptorHeap> jetHeap;
    U rtvStep=0;
    ComPtr<ID3D12DescriptorHeap> shadows;
    ComPtr<ID3D12Resource> staging,fixed,visible,wetTiles,lights;
    View view{};
    U tilesX=0,tilesZ=0,slots=0,step=0;
    ~State() {
        DeferredReleaseAndNull(table,"Crown.Water.Detail");
        DeferredReleaseAndNull(breeze,"Crown.Water.Breeze");
        DeferredReleaseAndNull(comets,"Crown.Water.Comets");
        DeferredReleaseAndNull(swirl,"Crown.Water.Swirl");
        DeferredReleaseAndNull(holes,"Crown.Water.Holes");
        DeferredReleaseAndNull(lattice,"Crown.Lattice");
        Retire(latticeStaging);
        for(auto& image:scene)DeferredReleaseAndNull(image,"Crown.WaterView");
        for(auto& image:wetScene)DeferredReleaseAndNull(image,"Crown.WaterView");
        for(auto& image:jetImages)DeferredReleaseAndNull(image,"Crown.Jets");
        for(auto& image:flipImages)DeferredReleaseAndNull(image,"Crown.Flip");
        DeferredReleaseAndNull(flipTiles,"Crown.Flip.Tiles");
        for(auto& image:mistImages)DeferredReleaseAndNull(image,"Crown.Mist");
        if(jetHeap){
            UnregisterGpuResource(jetHeap.Get());
            ReleaseD3D12ObjectAfterGpuIdle(jetHeap.Detach(),"Crown.JetViews");
        }
        Retire(staging); Retire(fixed); Retire(visible); Retire(wetTiles); Retire(lights);
        if (shadows) {
            UnregisterGpuResource(shadows.Get());
            ReleaseD3D12ObjectAfterGpuIdle(shadows.Detach(),"Crown.Ground.Shadows");
        }
    }

    bool Pipelines(ID3D12Device* device) {
        D3D12_ROOT_PARAMETER params[12]{};
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants={0,0,sizeof(View)/4};
        for (U i=1;i<=3;++i) {
            params[i].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
            params[i].Descriptor={i-1,0};
        }
        params[4].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;
        params[4].Descriptor={0,0};
        for (U i=5;i<=6;++i) {
            params[i].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
            params[i].Descriptor={i-4,0};          // the flood sheet splits by the distance to the eye
        }
        D3D12_DESCRIPTOR_RANGE map[]={{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,3,0,0},
                                      {D3D12_DESCRIPTOR_RANGE_TYPE_SRV,2,19,0,latticeStart}}; // AI_NAV_CROWN_LATTICE, _WATER_TILES
        params[7].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[7].DescriptorTable={2,map};
        params[7].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;     // drops in the air look once each (dropSun)
        params[8].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;   // t4: the water state
        params[8].Descriptor={4,0};
        D3D12_DESCRIPTOR_RANGE images[]={{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,3,5,0,0},
                                         {D3D12_DESCRIPTOR_RANGE_TYPE_SRV,2,11,0,3},
                                         {D3D12_DESCRIPTOR_RANGE_TYPE_SRV,6,13,0,mistStart-1}};
        params[9].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[9].DescriptorTable={3,images};
        params[9].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL; // DrapeVS shapes falling water with t11
        D3D12_DESCRIPTOR_RANGE jets{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,2,8,0,0};
        params[10].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[10].DescriptorTable={1,&jets};
        params[10].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        params[11].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[11].Descriptor={10,0};
        D3D12_STATIC_SAMPLER_DESC linear{};
        linear.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        linear.AddressU=linear.AddressV=linear.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        linear.MaxLOD=D3D12_FLOAT32_MAX;linear.MaxAnisotropy=1;
        linear.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        linear.ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL; // WaveDS lifts the mesh by the same noise
        D3D12_STATIC_SAMPLER_DESC samplers[]={linear,linear,linear};
        samplers[1].ShaderRegister=1;
        samplers[1].AddressU=samplers[1].AddressV=D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[2]=samplers[1];samplers[2].ShaderRegister=2;   // ripples seen at a slant
        samplers[2].Filter=D3D12_FILTER_ANISOTROPIC;samplers[2].MaxAnisotropy=8;
        D3D12_ROOT_SIGNATURE_DESC desc{12,params,3,samplers,D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        ComPtr<ID3DBlob> bytes;
        if (FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,nullptr)) ||
            FAILED(device->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),IID_PPV_ARGS(&root)))) return false;
        D3D12_INDIRECT_ARGUMENT_DESC arg{};
        arg.Type=D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
        D3D12_COMMAND_SIGNATURE_DESC draws{sizeof(D3D12_DRAW_INDEXED_ARGUMENTS),1,&arg,0};
        if (FAILED(device->CreateCommandSignature(&draws,nullptr,IID_PPV_ARGS(&signature)))) return false;

        arg.Type=D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
        draws.ByteStride=sizeof(D3D12_DRAW_ARGUMENTS);
        if(FAILED(device->CreateCommandSignature(&draws,nullptr,IID_PPV_ARGS(&dropletSignature))))return false;

        // Bind in the shared build manifest's order.
        std::array<ComPtr<ID3DBlob>,std::size(CrownWaterPrograms::ground)> shaders;
        auto& [cs,vs,ps,sun,wcs,wvs,wps,svs,sps,fvs,fps,pvs,pps,tablePS,rvs,rps,breezePS]=shaders;
        for(size_t i=0;i<std::size(shaders);++i){
            const bool soaks=Phys::GpuFlip::Requested()&&(i==1||i==2);
            const auto& program=soaks?CrownWaterPrograms::banks[i-1]:CrownWaterPrograms::ground[i];
            ComPtr<ID3DBlob> messages;
            const auto hr=program.Load(shaders[i],messages);
            if(messages)std::printf("[CrownGround] %s: %s\n",program.entry,static_cast<const char*>(messages->GetBufferPointer()));
            if(FAILED(hr))return false;
        }
        D3D12_COMPUTE_PIPELINE_STATE_DESC compute{};
        compute.pRootSignature=root.Get();
        compute.CS=Bytes(cs.Get());
        if (FAILED(device->CreateComputePipelineState(&compute,IID_PPV_ARGS(&cull)))) return false;
        compute.CS=Bytes(wcs.Get());
        if (FAILED(device->CreateComputePipelineState(&compute,IID_PPV_ARGS(&wetCull)))) return false;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature=root.Get();
        p.VS=Bytes(vs.Get());
        p.PS=Bytes(ps.Get());
        p.BlendState=InitDefaultBlendDesc();
        p.SampleMask=UINT_MAX;
        p.SampleDesc.Count=1;
        p.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode=D3D12_CULL_MODE_BACK;
        p.RasterizerState.DepthClipEnable=TRUE;
        p.DepthStencilState.DepthEnable=TRUE;
        p.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL;
        p.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS_EQUAL;
        p.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.NumRenderTargets=1;
        p.RTVFormats[0]=hdr;
        p.DSVFormat=FrameBuffer::DepthViewFormat;
        if (FAILED(device->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&main)))) return false;
        // The same corners twice: the depth alone, then the colour of what is left.
        const auto split=[&](ComPtr<ID3D12PipelineState>& laid,ComPtr<ID3D12PipelineState>& seen){
            auto q=p;
            q.PS={};q.NumRenderTargets=0;q.RTVFormats[0]=DXGI_FORMAT_UNKNOWN;
            if(FAILED(device->CreateGraphicsPipelineState(&q,IID_PPV_ARGS(&laid))))return false;
            q=p;q.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
            return SUCCEEDED(device->CreateGraphicsPipelineState(&q,IID_PPV_ARGS(&seen)));
        };
        if(!split(mainLaid,mainSeen))return false;
        if(Phys::GpuFlip::Requested()){
            ComPtr<ID3DBlob> code,messages;
            if(FAILED(CrownWaterPrograms::banks[2].Load(code,messages))){
                std::printf("[CrownGround] BankVS: %s\n",messages?static_cast<const char*>(messages->GetBufferPointer()):"compile failed");
                return false;
            }
            p.VS=Bytes(code.Get());
            if(FAILED(device->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&crackedBank))))return false;
            if(!split(crackedLaid,crackedSeen))return false;
        }
        p.VS=Bytes(wvs.Get());
        p.PS=Bytes(wps.Get());
        p.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        if (FAILED(device->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&wetMain)))) return false;
        p.NumRenderTargets=2;p.RTVFormats[1]=DXGI_FORMAT_R16_UNORM;
        if (FAILED(device->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&wetOwners)))) return false;
        p.RTVFormats[1]=DXGI_FORMAT_UNKNOWN;
        auto particles=p;
        particles.NumRenderTargets=1;
        auto texture=particles;
        texture.VS=Bytes(rvs.Get());texture.PS=Bytes(tablePS.Get());
        texture.RTVFormats[0]=DXGI_FORMAT_R8G8B8A8_UNORM;
        texture.DSVFormat=DXGI_FORMAT_UNKNOWN;
        texture.DepthStencilState.DepthEnable=FALSE;
        texture.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
        if(FAILED(device->CreateGraphicsPipelineState(&texture,IID_PPV_ARGS(&makeTable))))return false;
        texture.PS=Bytes(breezePS.Get());
        if(FAILED(device->CreateGraphicsPipelineState(&texture,IID_PPV_ARGS(&makeBreeze))))return false;
        particles.VS=Bytes(svs.Get());particles.PS=Bytes(sps.Get());
        particles.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
        auto& blend=particles.BlendState.RenderTarget[0];
        blend.BlendEnable=TRUE;
        blend.SrcBlend=D3D12_BLEND_ONE;blend.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;
        blend.SrcBlendAlpha=D3D12_BLEND_ONE;blend.DestBlendAlpha=D3D12_BLEND_INV_SRC_ALPHA;
        if(FAILED(device->CreateGraphicsPipelineState(&particles,IID_PPV_ARGS(&spray))))return false;
        particles.VS=Bytes(pvs.Get());particles.PS=Bytes(pps.Get());
        if(FAILED(device->CreateGraphicsPipelineState(&particles,IID_PPV_ARGS(&probes))))return false;
        // A resolved fluid surface is a visible layer, like the wet
        // terrain above. Contact shading, fog and any following spray
        // must see its depth, not the stonework behind it.
        particles.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL;
        particles.VS=Bytes(rvs.Get());particles.PS=Bytes(rps.Get());
        if(FAILED(device->CreateGraphicsPipelineState(&particles,IID_PPV_ARGS(&resolveJets))))return false;
        auto torn=particles;
        particles.VS=Bytes(fvs.Get());particles.PS=Bytes(fps.Get());
        particles.NumRenderTargets=2;particles.RTVFormats[0]=jetSurface;particles.RTVFormats[1]=hdr;
        particles.DSVFormat=DXGI_FORMAT_UNKNOWN;particles.DepthStencilState.DepthEnable=FALSE;
        particles.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
        particles.BlendState.IndependentBlendEnable=TRUE;
        blend.SrcBlend=blend.DestBlend=blend.SrcBlendAlpha=blend.DestBlendAlpha=D3D12_BLEND_ONE;
        particles.BlendState.RenderTarget[1]=blend;
        // Both targets add. RG32F accumulates a front-biased first
        // moment separately from the optical density of the whole column.
        if(FAILED(device->CreateGraphicsPipelineState(&particles,IID_PPV_ARGS(&falls))))return false;
        if(Phys::GpuFlip::Requested()){
            // Test build. The sheet is rebuilt without the particle columns.
            ComPtr<ID3DBlob> code[std::size(CrownWaterPrograms::beads)];
            for(size_t i=0;i<std::size(code);++i){
                ComPtr<ID3DBlob> messages;
                const auto& program=CrownWaterPrograms::beads[i];
                const auto hr=program.Load(code[i],messages);
                if(FAILED(hr)){
                    std::printf("[CrownGround] %s: %s\n",program.entry,messages?static_cast<const char*>(messages->GetBufferPointer()):"compile failed");
                    return false;
                }
            }
            auto s=p;
            // Split near the eye and lifted by the waves (AI_NAV_WATER_BASE).
            s.VS=Bytes(code[13].Get());s.HS=Bytes(code[14].Get());s.DS=Bytes(code[15].Get());s.PS=Bytes(code[0].Get());
            s.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH;
            s.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
            // The depth first, then the colour of what is in front (AI_NAV_WATER_ONCE).
            D3D12_FEATURE_DATA_D3D12_OPTIONS6 rates{};
            coarseWater=GetEnvironmentInt(L"DX12_CROWN_WATER_RATE",2)>1&&
                SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6,&rates,sizeof(rates)))&&
                rates.VariableShadingRateTier!=D3D12_VARIABLE_SHADING_RATE_TIER_NOT_SUPPORTED;
            const auto shaded=s;
            s.PS=Bytes(code[37].Get());s.NumRenderTargets=0;s.RTVFormats[0]=DXGI_FORMAT_UNKNOWN;
            if(FAILED(device->CreateGraphicsPipelineState(&s,IID_PPV_ARGS(&wetMask))))return false;
            s=shaded;
            s.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
            s.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS_EQUAL;
            if(const auto hr=device->CreateGraphicsPipelineState(&s,IID_PPV_ARGS(&wetMain));FAILED(hr)){
                std::printf("[CrownGround] flood sheet: %08lX\n",static_cast<unsigned long>(hr));
                ComPtr<ID3D12InfoQueue> log;       // with DX12_CROWN_DEBUG_LAYER=1
                if(SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&log))))for(UINT64 i=0;i<log->GetNumStoredMessages();++i){
                    SIZE_T bytes=0;log->GetMessage(i,nullptr,&bytes);
                    std::vector<std::uint8_t> text(bytes);
                    auto* m=reinterpret_cast<D3D12_MESSAGE*>(text.data());
                    if(SUCCEEDED(log->GetMessage(i,m,&bytes))&&m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR)std::printf("[D3D12] %s\n",m->pDescription);
                }
                return false;
            }
            s.HS=Bytes(code[40].Get());        // AI_NAV_WATER_CALM
            if(FAILED(device->CreateGraphicsPipelineState(&s,IID_PPV_ARGS(&wetFalls))))return false;
            s.HS=Bytes(code[39].Get());s.PS=Bytes(code[38].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&s,IID_PPV_ARGS(&wetCalm))))return false;
            s.HS=Bytes(code[14].Get());s.PS=Bytes(code[0].Get());
            s.NumRenderTargets=2;s.RTVFormats[1]=DXGI_FORMAT_R16_UNORM;
            if(FAILED(device->CreateGraphicsPipelineState(&s,IID_PPV_ARGS(&wetOwners))))return false;
            s.NumRenderTargets=1;s.RTVFormats[1]=DXGI_FORMAT_UNKNOWN;
            s.DepthStencilState=shaded.DepthStencilState;
            s.HS=s.DS={};s.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            s.VS=Bytes(rvs.Get());s.PS=Bytes(code[5].Get());
            const auto opaque=s.BlendState;
            auto& over=s.BlendState.RenderTarget[0];
            over.BlendEnable=TRUE;
            over.SrcBlend=over.SrcBlendAlpha=D3D12_BLEND_ONE;
            over.DestBlend=over.DestBlendAlpha=D3D12_BLEND_INV_SRC_ALPHA;
            {
                auto t=s;
                t.VS=Bytes(code[43].Get());
                if(FAILED(device->CreateGraphicsPipelineState(&t,IID_PPV_ARGS(&resolveFlip))))return false;
                t.PS=Bytes(code[22].Get());
                t.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
                if(FAILED(device->CreateGraphicsPipelineState(&t,IID_PPV_ARGS(&aloftFlip))))return false;
                t.VS=s.VS;t.PS=Bytes(code[23].Get());
                t.DSVFormat=DXGI_FORMAT_UNKNOWN;t.DepthStencilState.DepthEnable=FALSE;
                auto& times=t.BlendState.RenderTarget[0];
                times.SrcBlend=D3D12_BLEND_ZERO;times.DestBlend=D3D12_BLEND_SRC_COLOR;
                times.SrcBlendAlpha=D3D12_BLEND_ZERO;times.DestBlendAlpha=D3D12_BLEND_ONE;
                if(FAILED(device->CreateGraphicsPipelineState(&t,IID_PPV_ARGS(&contact))))return false;
            }
            auto skin=s;
            skin.VS=Bytes(code[9].Get());skin.PS=Bytes(code[10].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&skin,IID_PPV_ARGS(&film))))return false;
            skin.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
            const auto layer=[&](size_t k,ComPtr<ID3D12PipelineState>& to){
                skin.VS=Bytes(code[k].Get());skin.PS=Bytes(code[k+1].Get());
                return SUCCEEDED(device->CreateGraphicsPipelineState(&skin,IID_PPV_ARGS(to.ReleaseAndGetAddressOf())));
            };
            {   // Bodies of water that fall: a surface like the lake, so it writes its depth.
                auto t=s;
                t.VS=Bytes(code[30].Get());t.PS=Bytes(code[31].Get());
                if(FAILED(device->CreateGraphicsPipelineState(&t,IID_PPV_ARGS(&drape))))return false;
                drapeMesh.Reset();
                D3D12_FEATURE_DATA_D3D12_OPTIONS7 caps{};
                D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_5};
                ComPtr<ID3DBlob> mesh,pixel;
                if(GetEnvironmentFlag(L"DX12_CROWN_MESH",true)&&
                   SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7,&caps,sizeof(caps)))&&caps.MeshShaderTier>=D3D12_MESH_SHADER_TIER_1&&
                   SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL,&model,sizeof(model)))&&model.HighestShaderModel>=D3D_SHADER_MODEL_6_5&&
                   CrownWaterPrograms::DrapeMesh(mesh,pixel)){
                    t.VS={};t.PS=Bytes(pixel.Get());
                    drapeMesh.Attach(GenMeshPipeline(t,Bytes(mesh.Get())));
                    D3D12_INDIRECT_ARGUMENT_DESC groups{};
                    groups.Type=D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_MESH;
                    const D3D12_COMMAND_SIGNATURE_DESC one{sizeof(D3D12_DISPATCH_MESH_ARGUMENTS),1,&groups,0};
                    if(FAILED(device->CreateCommandSignature(&one,nullptr,IID_PPV_ARGS(meshSignature.ReleaseAndGetAddressOf()))))drapeMesh.Reset();
                }
                std::printf("[Horizon] falling water: %s\n",drapeMesh?"mesh shader":"vertex shader");
            }
            if(!layer(11,drips)||!layer(16,froth)||!layer(18,dropTorn)||!layer(20,spray))return false;
            skin.PS=Bytes(code[19].Get());
            skin.VS=Bytes(code[34].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&skin,IID_PPV_ARGS(&dropPuff))))return false;
            skin.VS=Bytes(code[35].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&skin,IID_PPV_ARGS(&dropCrest))))return false;
            skin.VS=Bytes(code[36].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&skin,IID_PPV_ARGS(&dropFoot))))return false;
            s.BlendState=opaque;
            s.DSVFormat=DXGI_FORMAT_UNKNOWN;s.DepthStencilState.DepthEnable=FALSE;
            s.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
            s.RTVFormats[0]=DXGI_FORMAT_R8G8B8A8_UNORM;
            s.PS=Bytes(code[29].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&s,IID_PPV_ARGS(&makeComets))))return false;
            s.RTVFormats[0]=hdr;s.PS=Bytes(code[41].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&s,IID_PPV_ARGS(&makeSwirl))))return false;
            s.PS=Bytes(code[42].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&s,IID_PPV_ARGS(&makeHoles))))return false;
            s.RTVFormats[0]=DXGI_FORMAT_R8_UNORM;
            s.PS=Bytes(code[44].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&s,IID_PPV_ARGS(&markTiles))))return false;
            s.RTVFormats[0]=flipFormats[0];
            s.VS=Bytes(code[43].Get());s.PS=Bytes(code[3].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&s,IID_PPV_ARGS(&smoothX))))return false;
            s.PS=Bytes(code[4].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&s,IID_PPV_ARGS(&smoothY))))return false;
            // Falling sheets that heave and tear (AI_NAV_WATER_NAPPE).
            torn.PS=Bytes(code[8].Get());
            torn.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO; // AI_NAV_WATER_VEIL
            if(FAILED(device->CreateGraphicsPipelineState(&torn,IID_PPV_ARGS(&resolveJets))))return false;
            particles.VS=Bytes(code[6].Get());particles.PS=Bytes(code[7].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&particles,IID_PPV_ARGS(&falls))))return false;
            particles.VS=Bytes(code[24].Get());    // near the view, AI_NAV_WATER_BRINK
            if(FAILED(device->CreateGraphicsPipelineState(&particles,IID_PPV_ARGS(&streams))))return false;
            particles.RTVFormats[0]=particles.RTVFormats[1]=hdr;       // AI_NAV_WATER_MIST
            // They add up, but of who stands in front only the nearest stays.
            const auto addUp=particles.BlendState;
            particles.BlendState.IndependentBlendEnable=TRUE;
            particles.BlendState.RenderTarget[1]=addUp.RenderTarget[addUp.IndependentBlendEnable?1:0];
            particles.BlendState.RenderTarget[0].BlendOpAlpha=D3D12_BLEND_OP_MAX;
            particles.PS=Bytes(code[27].Get());
            particles.VS=Bytes(code[25].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&particles,IID_PPV_ARGS(&mist))))return false;
            particles.VS=Bytes(code[26].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&particles,IID_PPV_ARGS(&mistTorn))))return false;
            particles.VS=Bytes(code[32].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&particles,IID_PPV_ARGS(&mistCrest))))return false;
            particles.VS=Bytes(code[33].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&particles,IID_PPV_ARGS(&mistFoot))))return false;
            particles.BlendState=addUp;
            torn.PS=Bytes(code[28].Get());
            if(FAILED(device->CreateGraphicsPipelineState(&torn,IID_PPV_ARGS(&resolveMist))))return false;
            particles.VS=Bytes(code[1].Get());particles.PS=Bytes(code[2].Get());
            particles.RTVFormats[0]=flipFormats[0];particles.RTVFormats[1]=flipFormats[1];
            particles.BlendState.RenderTarget[0].BlendOp=D3D12_BLEND_OP_MIN;
            particles.BlendState.RenderTarget[0].BlendOpAlpha=D3D12_BLEND_OP_MIN;
            if(FAILED(device->CreateGraphicsPipelineState(&particles,IID_PPV_ARGS(&beads))))return false;
        }
        p.RasterizerState.CullMode=D3D12_CULL_MODE_BACK;
        p.VS=Bytes(vs.Get());
        p.PS=Bytes(ps.Get());
        const ShadowSettings settings{};
        p.VS=Bytes(sun.Get());
        p.PS={};
        p.NumRenderTargets=0;
        p.RTVFormats[0]=DXGI_FORMAT_UNKNOWN;
        p.DSVFormat=DXGI_FORMAT_D32_FLOAT;
        p.RasterizerState.DepthBias=settings.terrainDepthBias;
        p.RasterizerState.SlopeScaledDepthBias=settings.terrainSlopeScaledDepthBias;
        return SUCCEEDED(device->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&depth)));
    }

    // AI_NAV_CROWN_LATTICE: random4 of crown_ground.hlsl for the cells from -512
    // to 511, as a texture that repeats. Uploaded with the first ground.
    bool Lattice(ID3D12Device* device){
        constexpr U edge=1024;
        std::vector<std::uint16_t> cells(size_t(edge)*edge);
        for(U y=0;y<edge;++y)for(U x=0;x<edge;++x){
            U v=U(int(x)-(x<edge/2?0:int(edge)))*0x8da6b343u+U(int(y)-(y<edge/2?0:int(edge)))*0xd8163841u;
            v=(v^(v>>16))*0x7feb352du;v=(v^(v>>15))*0x846ca68bu;v^=v>>16;
            cells[x+size_t(edge)*y]=std::uint16_t(v>>16);
        }
        latticeStaging.Attach(D3D12CreateUploadBufferFromData(cells.data(),cells.size()*2,owned,"Ground.LatticeStaging",L"Ground.LatticeStaging"));
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=d.Height=edge;d.DepthOrArraySize=d.MipLevels=1;
        d.Format=DXGI_FORMAT_R16_UNORM;d.SampleDesc.Count=1;
        const auto heap=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
        if(!latticeStaging||FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,
            D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&lattice))))return false;
        lattice->SetName(L"Crown.Lattice");
        for(U k=0;k<2*slots;++k){
            auto srv=shadows->GetCPUDescriptorHandleForHeapStart();
            srv.ptr+=size_t(k*srvCount+latticeStart)*step;
            device->CreateShaderResourceView(lattice,nullptr,srv);
        }
        return true;
    }
    bool Init(const Soil& h) {
        auto* device=GetDirect3DDevice();
        slots=GetD3D12CommandSlotCount();
        if (!device || !slots || h.nx>8192 || h.nz>8192 || !h.Valid() || !Pipelines(device)) return false;
        view.origin={h.lower.x,h.lower.z};
        view.nx=h.nx; view.nz=h.nz; view.pitch=h.pitch;
        tilesX=(h.nx-2)/cells+1;
        tilesZ=(h.nz-2)/cells+1;
        // A single immutable allocation contains the empty draw command, the
        // reusable local index lattice and the reference surface (world Y).
        const D3D12_DRAW_INDEXED_ARGUMENTS empty{elements,0,0,0,0};
        std::array<std::uint16_t,elements> indices{};
        U cursor=0;
        for (U z=0;z<cells;++z) for (U x=0;x<cells;++x) {
            const U a=z*(cells+1)+x,d=a+cells+2;
            // Same diagonal and winding as Jolt: A-C-D and A-D-B.
            for (U v:{a,d-1,d,a,d,a+1}) indices[cursor++]=std::uint16_t(v);
        }
        // A second channel follows the reference heights, never the mutable
        // height buffer. Exposure in the pixel shader strips paving on cuts.
        if(h.paving.size()!=h.heights.size())return false;
        std::vector<float> data(heightOffset/4+2*h.heights.size());
        std::memcpy(data.data(),&empty,sizeof(empty));
        // Only exposed patches need the four optional side strips.
        // The two commands consume opposite ends of the same ticket list.
        const D3D12_DRAW_INDEXED_ARGUMENTS wet[]={{patchSize,0,0,0,0},{5*patchSize,0,patchSize,0,0}};
        std::memcpy(data.data()+patchArguments/4,wet,sizeof(wet));
        std::array<std::uint16_t,6*patchSize> lattice{};
        U k=0;
        for(U part=0;part<6;++part)for(auto v:patch)lattice[k++]=std::uint16_t(9*part+v);
        std::memcpy(data.data()+patchIndices/4,lattice.data(),sizeof(lattice));
        std::memcpy(data.data()+indexOffset/4,indices.data(),sizeof(indices));
        for (size_t i=0;i<h.heights.size();++i) data[heightOffset/4+i]=h.lower.y+h.heights[i];
        auto surface=data.begin()+heightOffset/4+h.heights.size();
        std::copy(h.paving.begin(),h.paving.end(),surface);
        // Paving is [0,1]. Unpack the material at vertices before interpolation.
        for(size_t i=0;i<h.strata.size();++i)surface[i]=Phys::Water::Bed::Encode(surface[i],std::uint8_t(h.strata[i]&0x7fu));
        const auto size=data.size()*sizeof(float);
        staging.Attach(D3D12CreateUploadBufferFromData(data.data(),size,owned,"Ground.Staging",L"Ground.Staging"));
        fixed.Attach(D3D12CreateDefaultBuffer(size,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_COPY_DEST,
            owned,"Ground.Reference",L"Ground.Reference"));
        visible.Attach(D3D12CreateDefaultBuffer(sizeof(empty)+tilesX*tilesZ*sizeof(U),
            D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_DEST,
            owned,"Ground.Indirect",L"Ground.Indirect"));
        wetTiles.Attach(D3D12CreateDefaultBuffer(wetHeader+2ull*h.nx*h.nz*sizeof(U),
            D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_DEST,
            owned,"Water.Indirect",L"Water.Indirect"));
        std::vector<std::uint8_t> zero(slots*lightStride);
        lights.Attach(D3D12CreateUploadBufferFromData(zero.data(),zero.size(),owned,"Ground.Lights",L"Ground.Lights"));
        shadows.Attach(CreateDescriptorHeap(int(2*srvCount*slots),D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
            owned,"Ground.ShadowMap",L"Ground.ShadowMap"));
        step=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        jetHeap.Attach(CreateDescriptorHeap(int(8*slots+1),D3D12_DESCRIPTOR_HEAP_TYPE_RTV,owned,
            "Crown.JetViews",L"Crown.JetViews"));
        rtvStep=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        return staging && fixed && visible && wetTiles && lights && shadows && jetHeap && Lattice(device);
    }

    // Transient nearest depth + integrated thickness. Reuse the engine's
    // per-recording-slot descriptor scheme. Only wet frames allocate the
    // half-resolution targets, which never feed simulation.
    // The sky and screen captures are specific to a view. This material
    // texture is immutable across views, swaps, restarts and resizes.
    bool WaterTable(Cmd cmd,D3D12_RESOURCE_DESC sceneDesc,D3D12_CPU_DESCRIPTOR_HANDLE srv){
        auto* device=GetDirect3DDevice();
        if(!table){
            constexpr U side=CROWN_FLOW_TABLE_SIZE;
            const auto heap=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
            auto d=sceneDesc;
            d.Width=d.Height=side;d.MipLevels=d.DepthOrArraySize=1;
            d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,
                D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&table))))return false;
            table->SetName(L"Crown.Water.Detail");
            auto rtv=jetHeap->GetCPUDescriptorHandleForHeapStart();
            rtv.ptr+=size_t(2*slots)*rtvStep;
            device->CreateRenderTargetView(table,nullptr,rtv);
            const auto viewport=[&](UINT w,UINT h){
                const D3D12_VIEWPORT v{0,0,float(w),float(h),0,1};
                const D3D12_RECT scissor{0,0,LONG(w),LONG(h)};
                cmd->RSSetViewports(1,&v);cmd->RSSetScissorRects(1,&scissor);
            };
            cmd->SetGraphicsRootSignature(root.Get());
            auto* views=shadows.Get();                 // random4 is a table as well
            cmd->SetDescriptorHeaps(1,&views);
            auto first=views->GetGPUDescriptorHandleForHeapStart();
            first.ptr+=size_t(U(GetD3D12RecordingCommandSlot()))*srvCount*step;
            cmd->SetGraphicsRootDescriptorTable(7,first);
            cmd->SetPipelineState(makeTable.Get());
            cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            cmd->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
            viewport(side,side);
            cmd->DrawInstanced(3,1,0,0);
            cmd->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
            Transition(cmd,table,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            // AI_NAV_WATER_BREEZE: three bands of wind waves, every level exact.
            d.Width=d.Height=CROWN_BREEZE_SIZE;
            d.DepthOrArraySize=CROWN_BREEZE_BANDS;d.MipLevels=CROWN_BREEZE_LEVELS;
            if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,
                D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&breeze))))return false;
            breeze->SetName(L"Crown.Water.Breeze");
            cmd->SetPipelineState(makeBreeze.Get());
            for(U band=0;band<CROWN_BREEZE_BANDS;++band)for(U level=0;level<CROWN_BREEZE_LEVELS;++level){
                D3D12_RENDER_TARGET_VIEW_DESC to{};
                to.Format=d.Format;to.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
                to.Texture2DArray={level,band,1,0};
                device->CreateRenderTargetView(breeze,&to,rtv);
                cmd->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
                // The first two elements of the view matrix, unused here.
                const U which[2]={band,level};
                cmd->SetGraphicsRoot32BitConstants(0,2,which,0);
                viewport(CROWN_BREEZE_SIZE>>level,CROWN_BREEZE_SIZE>>level);
                cmd->DrawInstanced(3,1,0,0);
            }
            cmd->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
            Transition(cmd,breeze,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            if(makeComets){ // AI_NAV_WATER_THREADS: torn water, twelve pictures of it
                constexpr U edge=1024,levels=9,slices=3;
                d.Width=d.Height=edge;d.DepthOrArraySize=slices;d.MipLevels=levels;
                if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,
                    D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&comets))))return false;
                comets->SetName(L"Crown.Water.Comets");
                cmd->SetPipelineState(makeComets.Get());
                for(U slice=0;slice<slices;++slice)for(U level=0;level<levels;++level){
                    D3D12_RENDER_TARGET_VIEW_DESC to{};
                    to.Format=d.Format;to.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
                    to.Texture2DArray={level,slice,1,0};
                    const U which[2]={level,slice};
                    device->CreateRenderTargetView(comets,&to,rtv);
                    cmd->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
                    cmd->SetGraphicsRoot32BitConstants(0,2,which,0);
                    viewport(edge>>level,edge>>level);
                    cmd->DrawInstanced(3,1,0,0);
                }
                cmd->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
                Transition(cmd,comets,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                // AI_NAV_WATER_SWIRL, _HOLES: patterns that every pixel used to work out.
                const auto picture=[&](ID3D12Resource*& to,ID3D12PipelineState* draw,U edge,U sizes,const wchar_t* name){
                    d.Width=d.Height=edge;d.DepthOrArraySize=1;d.MipLevels=UINT16(sizes);d.Format=hdr;
                    if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,
                        D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&to))))return false;
                    to->SetName(name);
                    cmd->SetPipelineState(draw);
                    for(U level=0;level<sizes;++level){
                        D3D12_RENDER_TARGET_VIEW_DESC view{};
                        view.Format=d.Format;view.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2D;view.Texture2D={level,0};
                        device->CreateRenderTargetView(to,&view,rtv);
                        cmd->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
                        cmd->SetGraphicsRoot32BitConstants(0,1,&level,0);
                        viewport(edge>>level,edge>>level);
                        cmd->DrawInstanced(3,1,0,0);
                    }
                    cmd->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
                    Transition(cmd,to,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    return true;
                };
                if(!picture(swirl,makeSwirl.Get(),1024,4,L"Crown.Water.Swirl")||
                   !picture(holes,makeHoles.Get(),1024,8,L"Crown.Water.Holes"))return false;
            }
            viewport(UINT(sceneDesc.Width),sceneDesc.Height);
        }
        device->CreateShaderResourceView(table,nullptr,srv);
        srv.ptr+=step;
        device->CreateShaderResourceView(breeze,nullptr,srv);
        return true;
    }
    bool JetTargets(D3D12_RESOURCE_DESC color,U slot,D3D12_CPU_DESCRIPTOR_HANDLE srv){
        auto* device=GetDirect3DDevice();
        auto rtv=jetHeap->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr+=size_t(slot)*2*rtvStep;
        const auto heap=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
        // Smooth volumes only: with the detail added in the resolve, a third
        // of the resolution is enough (jetScale in crown_falls.hlsli).
        const U coarse=2u;
        const U width=U((color.Width+coarse-1)/coarse),height=(color.Height+coarse-1)/coarse;
        for(U k=0;k<2;k++){
            auto& tex=jetImages[k];
            if(tex&&(tex->GetDesc().Width!=width||tex->GetDesc().Height!=height))
                DeferredReleaseAndNull(tex,"Crown.Jets.Resize");
            const auto format=k?hdr:jetSurface;
            if(!tex){
                auto d=color;
                d.Width=width;d.Height=height;d.Format=format;
                d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
                D3D12_CLEAR_VALUE clear{};
                clear.Format=format;
                if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,
                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,&clear,IID_PPV_ARGS(&tex))))return false;
                tex->SetName(k?L"Crown.Jet.Thickness":L"Crown.Jet.Surface");
            }
            device->CreateRenderTargetView(tex,nullptr,rtv);
            D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
            desc.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
            desc.Format=format;desc.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            desc.Texture2D.MipLevels=1;
            device->CreateShaderResourceView(tex,&desc,srv);
            srv.ptr+=step;rtv.ptr+=rtvStep;
        }
        return true;
    }
    // AI_NAV_WATER_MIST. Half the width, `mistScale` in crown_mist.hlsli.
    D3D12_CPU_DESCRIPTOR_HANDLE MistRtv(U slot) const {
        auto rtv=jetHeap->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr+=size_t(5*slots+1+2*slot)*rtvStep;
        return rtv;
    }
    bool MistTargets(D3D12_RESOURCE_DESC color,U slot,D3D12_CPU_DESCRIPTOR_HANDLE srv){
        if(!mist)return true;
        auto* device=GetDirect3DDevice();
        auto rtv=MistRtv(slot);
        const auto heap=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
        const U width=U((color.Width+1)/2),height=(color.Height+1)/2;
        for(auto& tex:mistImages){
            if(tex&&(tex->GetDesc().Width!=width||tex->GetDesc().Height!=height))
                DeferredReleaseAndNull(tex,"Crown.Mist.Resize");
            if(!tex){
                auto d=color;
                d.Width=width;d.Height=height;d.Format=hdr;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
                D3D12_CLEAR_VALUE clear{};
                clear.Format=hdr;
                if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,
                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,&clear,IID_PPV_ARGS(&tex))))return false;
                tex->SetName(L"Crown.Water.Mist");
            }
            device->CreateRenderTargetView(tex,nullptr,rtv);
            device->CreateShaderResourceView(tex,nullptr,srv);
            srv.ptr+=step;rtv.ptr+=rtvStep;
        }
        device->CreateShaderResourceView(comets,nullptr,srv);
        srv.ptr+=step;
        D3D12_SHADER_RESOURCE_VIEW_DESC base{};    // t16, nothing without the base
        base.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;base.Format=hdr;
        base.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        base.Texture2D.MipLevels=Phys::GpuSwell::kLevels;
        device->CreateShaderResourceView(swell,&base,srv);
        srv.ptr+=step;
        device->CreateShaderResourceView(swirl,nullptr,srv); // t17
        srv.ptr+=step;
        device->CreateShaderResourceView(holes,nullptr,srv); // t18
        return true;
    }
    // Every parcel in the air adds itself up; then the cloud is lit once.
    void DrawMist(Cmd cmd,const RenderFrameContext& frame,U slot,const Phys::GpuWater& water){
        D3D12_CPU_DESCRIPTOR_HANDLE targets[2]{MistRtv(slot),MistRtv(slot)};
        targets[1].ptr+=rtvStep;
        const float clear[4]={};
        for(U k=0;k<2;++k){
            Transition(cmd,mistImages[k],D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
            cmd->ClearRenderTargetView(targets[k],clear,0,nullptr);
        }
        const auto view2=[&](ID3D12Resource* target){
            const auto d=target->GetDesc();
            const D3D12_VIEWPORT v{0,0,float(d.Width),float(d.Height),0,1};
            const D3D12_RECT all{0,0,LONG(d.Width),LONG(d.Height)};
            cmd->RSSetViewports(1,&v);cmd->RSSetScissorRects(1,&all);
        };
        view2(mistImages[0]);
        cmd->OMSetRenderTargets(2,targets,FALSE,nullptr);
        if(water.Brinks()){
            cmd->SetPipelineState(mist.Get());
            cmd->ExecuteIndirect(dropletSignature.Get(),1,water.DrawBuffer(),water.GrainArguments(),nullptr,0);
            cmd->SetPipelineState(mistCrest.Get());
            cmd->ExecuteIndirect(dropletSignature.Get(),1,water.DrawBuffer(),water.FlyArguments()+16,nullptr,0);
            cmd->SetPipelineState(mistFoot.Get());
            cmd->ExecuteIndirect(dropletSignature.Get(),1,water.DrawBuffer(),water.FootArguments(),nullptr,0);
        }
        if(water.Particles().Live()){
            cmd->SetPipelineState(mistTorn.Get());
            cmd->ExecuteIndirect(dropletSignature.Get(),1,water.DrawBuffer(),water.LoftArguments(),nullptr,0);
        }
        for(auto* tex:mistImages)
            Transition(cmd,tex,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        cmd->OMSetRenderTargets(1,&frame.colorRtv,FALSE,&frame.depthDsv);
        view2(scene[0]);
        cmd->SetPipelineState(resolveMist.Get());
        cmd->DrawInstanced(3,1,0,0);
    }
    static constexpr auto tileState=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    D3D12_CPU_DESCRIPTOR_HANDLE TileRtv(U slot) const {
        auto rtv=jetHeap->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr+=size_t(7*slots+1+slot)*rtvStep;
        return rtv;
    }
    bool FlipTargets(D3D12_RESOURCE_DESC color,U slot,D3D12_CPU_DESCRIPTOR_HANDLE srv){
        if(!beads)return true;
        auto* device=GetDirect3DDevice();
        auto rtv=jetHeap->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr+=size_t(2*slots+1+3*slot)*rtvStep;
        const auto heap=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
        const U width=U((color.Width+1)/2),height=(color.Height+1)/2;
        for(U k=0;k<3;++k){
            auto& tex=flipImages[k];
            if(tex&&(tex->GetDesc().Width!=width||tex->GetDesc().Height!=height))
                DeferredReleaseAndNull(tex,"Crown.Flip.Resize");
            if(!tex){
                auto d=color;
                d.Width=width;d.Height=height;d.Format=flipFormats[k];
                d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
                D3D12_CLEAR_VALUE clear{};
                clear.Format=d.Format;
                if(k!=1)clear.Color[0]=8192;
                if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,
                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,&clear,IID_PPV_ARGS(&tex))))return false;
                tex->SetName(k==1?L"Crown.Flip.Motion":L"Crown.Flip.Depth");
            }
            device->CreateRenderTargetView(tex,nullptr,rtv);
            rtv.ptr+=rtvStep;
        }
        // Two tables of (depth, motion), one for either side of the filter.
        for(U k:{0u,1u,2u,1u}){
            device->CreateShaderResourceView(flipImages[k],nullptr,srv);
            srv.ptr+=step;
        }
        const U across=(width+15)/16,down=(height+15)/16;
        tileCount=across*down;
        if(flipTiles&&(flipTiles->GetDesc().Width!=across||flipTiles->GetDesc().Height!=down))
            DeferredReleaseAndNull(flipTiles,"Crown.Flip.Resize");
        if(!flipTiles){
            auto d=color;
            d.Width=across;d.Height=down;d.Format=DXGI_FORMAT_R8_UNORM;
            d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,tileState,nullptr,IID_PPV_ARGS(&flipTiles))))return false;
            flipTiles->SetName(L"Crown.Flip.Tiles");
        }
        device->CreateRenderTargetView(flipTiles,nullptr,TileRtv(slot));
        srv=shadows->GetCPUDescriptorHandleForHeapStart();
        srv.ptr+=size_t(slot*srvCount+latticeStart+1)*step;
        device->CreateShaderResourceView(flipTiles,nullptr,srv);
        return true;
    }
    // Variable rate shading, where the card has it: outlines stay those of every
    // pixel, two neighbours share a colour. DX12_CROWN_WATER_RATE=1 for each its own.
    void Rate(Cmd cmd,D3D12_SHADING_RATE rate){
        ComPtr<ID3D12GraphicsCommandList5> list;
        if(coarseWater&&SUCCEEDED(cmd->QueryInterface(IID_PPV_ARGS(&list))))list->RSSetShadingRate(rate,nullptr);
    }
    void BeadTable(Cmd cmd,U slot,U k){
        auto h=shadows->GetGPUDescriptorHandleForHeapStart();
        h.ptr+=size_t(slot*srvCount+flipStart+2*k)*step;
        cmd->SetGraphicsRootDescriptorTable(10,h);
    }
    // The pictures of the particle water, before the flood sheet that reads them.
    void SplatBeads(Cmd cmd,U slot,const Phys::GpuWater& water,D3D12PhaseTrace* timing){
        D3D12_CPU_DESCRIPTOR_HANDLE rtv[3];
        for(U k=0;k<3;++k){
            rtv[k]=jetHeap->GetCPUDescriptorHandleForHeapStart();
            rtv[k].ptr+=size_t(2*slots+1+3*slot+k)*rtvStep;
        }
        const auto target=[&](U k){Transition(cmd,flipImages[k],D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);};
        const auto source=[&](U k){Transition(cmd,flipImages[k],D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);};
        const auto viewport=[&](ID3D12Resource* r){
            const auto d=r->GetDesc();
            const D3D12_VIEWPORT v{0,0,float(d.Width),float(d.Height),0,1};
            const D3D12_RECT scissor{0,0,LONG(d.Width),LONG(d.Height)};
            cmd->RSSetViewports(1,&v);cmd->RSSetScissorRects(1,&scissor);
        };
        const float none[4]={8192,0,0,0},zero[4]={};
        target(0);target(1);
        cmd->ClearRenderTargetView(rtv[0],none,0,nullptr);
        cmd->ClearRenderTargetView(rtv[1],zero,0,nullptr);
        viewport(flipImages[0]);
        cmd->OMSetRenderTargets(2,rtv,FALSE,nullptr);
        cmd->SetPipelineState(beads.Get());
        cmd->ExecuteIndirect(dropletSignature.Get(),1,water.DrawBuffer(),water.ParticleArguments(),nullptr,0);
        source(1);
        if(timing)timing->Pass("Flood/Smooth");
        {
            source(0);
            Transition(cmd,flipTiles,tileState,D3D12_RESOURCE_STATE_RENDER_TARGET);
            const auto tiles=TileRtv(slot);
            cmd->OMSetRenderTargets(1,&tiles,FALSE,nullptr);
            viewport(flipTiles);
            BeadTable(cmd,slot,0);
            cmd->SetPipelineState(markTiles.Get());
            cmd->DrawInstanced(3,1,0,0);
            Transition(cmd,flipTiles,D3D12_RESOURCE_STATE_RENDER_TARGET,tileState);
            viewport(flipImages[0]);
        }
        for(U pass=0;pass<4;++pass){
            const U from=pass&1u?2u:0u,to=2u-from;
            if(pass)source(from);
            target(to);
            cmd->ClearRenderTargetView(rtv[to],none,0,nullptr);
            cmd->OMSetRenderTargets(1,&rtv[to],FALSE,nullptr);
            BeadTable(cmd,slot,pass&1u);
            cmd->SetPipelineState(pass&1u?smoothY.Get():smoothX.Get());
            cmd->DrawInstanced(4,tileCount,0,0);
        }
        source(0);
        viewport(scene[0]);
    }
    void ResolveBeads(Cmd cmd,const RenderFrameContext& frame,U slot){
        cmd->OMSetRenderTargets(1,&frame.colorRtv,FALSE,&frame.depthDsv);
        BeadTable(cmd,slot,0);
        cmd->SetPipelineState(resolveFlip.Get());
        cmd->DrawInstanced(4,tileCount,0,0);
    }
    void DrawJets(Cmd cmd,const RenderFrameContext& frame,U slot,const Phys::GpuWater& water,D3D12PhaseTrace* timing){
        D3D12_CPU_DESCRIPTOR_HANDLE targets[2]{};
        auto rtv=jetHeap->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr+=size_t(slot)*2*rtvStep;
        for(U k=0;k<2;k++){
            Transition(cmd,jetImages[k],D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
            targets[k]=rtv;
            const float clear[4]={};
            cmd->ClearRenderTargetView(rtv,clear,0,nullptr);
            rtv.ptr+=rtvStep;
        }
        auto viewport=[&](ID3D12Resource* target){
            auto d=target->GetDesc();
            const D3D12_VIEWPORT v{0,0,float(d.Width),float(d.Height),0,1};
            const D3D12_RECT scissor{0,0,LONG(d.Width),LONG(d.Height)};
            cmd->RSSetViewports(1,&v);cmd->RSSetScissorRects(1,&scissor);
        };
        viewport(jetImages[0]);
        cmd->OMSetRenderTargets(2,targets,FALSE,nullptr);
        cmd->SetPipelineState(falls.Get());
        cmd->ExecuteIndirect(dropletSignature.Get(),1,water.DrawBuffer(),water.FallArguments(),nullptr,0);
        if(streams&&water.Brinks()){
            cmd->SetPipelineState(streams.Get());
            cmd->ExecuteIndirect(dropletSignature.Get(),1,water.DrawBuffer(),water.BrinkArguments(),nullptr,0);
        }
        if(timing)timing->Pass("Flood/Resolve");
        cmd->OMSetRenderTargets(1,&frame.colorRtv,FALSE,&frame.depthDsv);
        for(auto* tex:jetImages)
            Transition(cmd,tex,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        viewport(scene[0]);
        auto jets=shadows->GetGPUDescriptorHandleForHeapStart();
        jets.ptr+=size_t(slot*srvCount+jetStart)*step;
        cmd->SetGraphicsRootDescriptorTable(10,jets);
        cmd->SetPipelineState(resolveJets.Get());
        cmd->DrawInstanced(3,1,0,0);
    }

    // Snapshot the opaque world at the internal raster size, before the
    // water changes colour/depth. Never sample an RTV/DSV being written.
    bool Snapshot(const RenderFrameContext& frame,ID3D12Resource* color,ID3D12Resource* sky) {
        auto* device=GetDirect3DDevice();
        auto* cmd=frame.cmd;
        const auto slot=U(GetD3D12RecordingCommandSlot());
        if(slot>=slots||!frame.sceneDepthResource||!color||!sky)return false;
        ID3D12Resource* src[]={color,frame.sceneDepthResource};
        const D3D12_RESOURCE_STATES before[]={D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_DEPTH_WRITE};
        auto descriptor=shadows->GetCPUDescriptorHandleForHeapStart();
        descriptor.ptr+=size_t(srvCount*slot+1)*step;
        const auto heap=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
        cmd->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
        for(U k=0;k<2;++k){
            target[k]=src[k];
            auto d=src[k]->GetDesc();
            if(beads){
                if(wetScene[k]&&(wetScene[k]->GetDesc().Width!=d.Width||wetScene[k]->GetDesc().Height!=d.Height))
                    DeferredReleaseAndNull(wetScene[k],"Crown.WaterView.Resize");
                if(!wetScene[k]){
                    auto e=d;e.Flags=D3D12_RESOURCE_FLAG_NONE;
                    if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&e,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                        nullptr,IID_PPV_ARGS(&wetScene[k]))))return false;
                    wetScene[k]->SetName(k?L"Crown.Water.WetDepth":L"Crown.Water.WetColor");
                }
            }
            if(scene[k]&&(scene[k]->GetDesc().Width!=d.Width||scene[k]->GetDesc().Height!=d.Height))
                DeferredReleaseAndNull(scene[k],"Crown.WaterView.Resize");
            if(!scene[k]){
                d.Flags=D3D12_RESOURCE_FLAG_NONE;
                if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,
                    nullptr,IID_PPV_ARGS(&scene[k]))))return false;
                scene[k]->SetName(k?L"Crown.Water.Depth":L"Crown.Water.Color");
            }else Transition(cmd,scene[k],D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);
            Transition(cmd,src[k],before[k],D3D12_RESOURCE_STATE_COPY_SOURCE);
            cmd->CopyResource(scene[k],src[k]);
            Transition(cmd,src[k],D3D12_RESOURCE_STATE_COPY_SOURCE,before[k]);
            Transition(cmd,scene[k],D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }
        XMFLOAT4X4 projection;
        XMStoreFloat4x4(&projection,*frame.projection);
        const auto d=color->GetDesc();
        view.screen={1.f/float(d.Width),1.f/float(d.Height),projection._33,projection._43};
        if(!Views(cmd,d,slot,sky,descriptor,scene))return false;
        descriptor.ptr+=size_t(srvCount*slots)*step;
        return !beads||Views(cmd,d,slot,sky,descriptor,wetScene);
    }
    // The table of pictures (t5 and on) with one of the two scenes in it.
    bool Views(Cmd cmd,const D3D12_RESOURCE_DESC& d,U slot,ID3D12Resource* sky,D3D12_CPU_DESCRIPTOR_HANDLE descriptor,ID3D12Resource* const* from){
        auto* device=GetDirect3DDevice();
        for(U k=0;k<2;++k){
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Format=k?DXGI_FORMAT_R24_UNORM_X8_TYPELESS:hdr;
            srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv.Texture2D.MipLevels=1;
            device->CreateShaderResourceView(from[k],&srv,descriptor);
            descriptor.ptr+=step;
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC cube{};
        cube.ViewDimension=D3D12_SRV_DIMENSION_TEXTURECUBE;
        cube.Format=sky->GetDesc().Format;
        cube.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        cube.TextureCube.MipLevels=sky->GetDesc().MipLevels;
        device->CreateShaderResourceView(sky,&cube,descriptor);
        descriptor.ptr+=step;
        if(!WaterTable(cmd,d,descriptor))return false;
        descriptor.ptr+=size_t(2)*step;
        if(!JetTargets(d,slot,descriptor))return false;
        descriptor.ptr+=size_t(flipStart-jetStart)*step;
        if(!FlipTargets(d,slot,descriptor))return false;
        descriptor.ptr+=size_t(mistStart-flipStart)*step;
        return MistTargets(d,slot,descriptor);
    }
    // After the sheet, the particles and the bodies that fall, before all that
    // flies: a puff of spray used to end in a hard line where it met them.
    void Behind(Cmd cmd,const RenderFrameContext& frame,U slot){
        const D3D12_RESOURCE_STATES before[]={D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_DEPTH_WRITE};
        cmd->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
        for(U k=0;k<2;++k){
            const auto read=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            D3D12_RESOURCE_BARRIER to[]={InitResourceBarrier(target[k],before[k],D3D12_RESOURCE_STATE_COPY_SOURCE),
                                         InitResourceBarrier(wetScene[k],read,D3D12_RESOURCE_STATE_COPY_DEST)};
            cmd->ResourceBarrier(2,to);
            cmd->CopyResource(wetScene[k],target[k]);
            for(auto& b:to)std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
            cmd->ResourceBarrier(2,to);
        }
        auto h=shadows->GetGPUDescriptorHandleForHeapStart();
        h.ptr+=size_t(srvCount*(slots+slot)+1)*step;
        cmd->SetGraphicsRootDescriptorTable(9,h);
        cmd->OMSetRenderTargets(1,&frame.colorRtv,FALSE,&frame.depthDsv);
    }

    bool Lighting(const RenderFrameContext& frame,U slot) {
        if (slot>=slots || !frame.shadowsEnabled || !frame.shadowMap || !frame.shadowFrameConstants) return false;
        Lights source{};
        source.eye=frame.cameraPosition;
        source.params=frame.pointLightParams;
        // w belongs to this list only (the shared w is fixture suppression):
        // the water surface takes the lights in the test build (AI_NAV_WATER_POINT_LIGHTS).
        source.params.w=Crown::TestBuild()?1.f:0.f;
        std::memcpy(source.position,frame.pointLightPositionRadius,sizeof(source.position));
        std::memcpy(source.color,frame.pointLightColorIntensity,sizeof(source.color));
        const D3D12_RANGE noRead{0,0};
        void* mapped=nullptr;
        if (FAILED(lights->Map(0,&noRead,&mapped)) || !mapped) return false;
        const size_t start=slot*lightStride;
        std::memcpy(static_cast<std::uint8_t*>(mapped)+start,&source,sizeof(source));
        const D3D12_RANGE written{start,start+sizeof(source)};
        lights->Unmap(0,&written);
        auto handle=shadows->GetCPUDescriptorHandleForHeapStart();
        handle.ptr+=size_t(slot)*srvCount*step;
        WriteShadowMapSrv(frame.shadowMap,handle);
        return true;
    }

    bool Render(Cmd cmd,std::uint64_t height,const RenderFrameContext* frame,std::uint64_t flood=0,std::uint64_t inspect=0,std::uint64_t ownerRtv=0,const Phys::GpuWater* drops=nullptr,D3D12PhaseTrace* timing=nullptr,const std::vector<U>* cracks=nullptr,U patches=0) {
        if (!cmd || !height || (height&3u)) return false;
        const auto slot=U(GetD3D12RecordingCommandSlot());
        if (frame && !Lighting(*frame,slot)) return false;
        if (staging) {
            cmd->CopyBufferRegion(fixed.Get(),0,staging.Get(),0,fixed->GetDesc().Width);
            Transition(cmd,fixed.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COPY_SOURCE|
                D3D12_RESOURCE_STATE_INDEX_BUFFER|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            Retire(staging);
            D3D12_TEXTURE_COPY_LOCATION from{latticeStaging.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT},to{lattice,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            from.PlacedFootprint.Footprint={DXGI_FORMAT_R16_UNORM,1024,1024,1,2048};
            cmd->CopyTextureRegion(&to,0,0,0,&from,nullptr);
            Transition(cmd,lattice,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            Retire(latticeStaging);
        }

        // One counter and one tile ID per possible instance. Never read back
        // the list or assume the initial elevation bounds after a deformation.
        auto* args=flood?wetTiles.Get():visible.Get();
        const auto read=D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        const bool ground=frame&&!flood,laying=ground&&part==Part::Lay,seen=ground&&part==Part::Seen;
        if(!seen){                              // Lay has left its list
        cmd->CopyBufferRegion(args,0,fixed.Get(),flood?patchArguments:0,flood?wetHeader:sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
        Transition(cmd,args,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetPipelineState(flood?wetCull.Get():cull.Get());
        cmd->SetComputeRoot32BitConstants(0,sizeof(View)/4,&view,0);
        cmd->SetComputeRootShaderResourceView(1,height);
        cmd->SetComputeRootShaderResourceView(8,flood?flood:height);
        cmd->SetComputeRootUnorderedAccessView(4,args->GetGPUVirtualAddress());
        cmd->Dispatch(flood?(view.window.w+7)/8:tilesX,flood?(view.window.h+7)/8:tilesZ,1);
        Transition(cmd,args,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,read);
        }

        cmd->SetGraphicsRootSignature(root.Get());
        cmd->SetPipelineState(flood?(ownerRtv?wetOwners.Get():wetMain.Get()):laying?mainLaid.Get():seen?mainSeen.Get():frame?main.Get():depth.Get());
        cmd->SetGraphicsRoot32BitConstants(0,sizeof(View)/4,&view,0);
        cmd->SetGraphicsRootShaderResourceView(1,height);
        cmd->SetGraphicsRootShaderResourceView(8,flood?flood:inspect?inspect:height);
        if(drops)cmd->SetGraphicsRootShaderResourceView(11,drops->LabAddress()?drops->LabAddress():flood);
        cmd->SetGraphicsRootShaderResourceView(2,fixed->GetGPUVirtualAddress()+heightOffset);
        cmd->SetGraphicsRootShaderResourceView(3,args->GetGPUVirtualAddress());
        if (frame) {
            const D3D12_CPU_DESCRIPTOR_HANDLE rtvs[]={frame->colorRtv,{SIZE_T(ownerRtv)}};
            auto* heap=shadows.Get();
            cmd->SetDescriptorHeaps(1,&heap);
            auto srv=heap->GetGPUDescriptorHandleForHeapStart();
            srv.ptr+=size_t(slot)*srvCount*step;
            cmd->SetGraphicsRootConstantBufferView(5,frame->shadowFrameConstants);
            cmd->SetGraphicsRootConstantBufferView(6,lights->GetGPUVirtualAddress()+slot*lightStride);
            cmd->SetGraphicsRootDescriptorTable(7,srv);
            if(flood){srv.ptr+=step;cmd->SetGraphicsRootDescriptorTable(9,srv);}
            if(drops&&contact){
                cmd->OMSetRenderTargets(1,&frame->colorRtv,FALSE,nullptr);
                cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                cmd->SetPipelineState(contact.Get());
                Rate(cmd,D3D12_SHADING_RATE_2X1);           // a soft shade: one for two neighbours
                cmd->DrawInstanced(3,1,0,0);
                Rate(cmd,D3D12_SHADING_RATE_1X1);
                cmd->SetPipelineState(ownerRtv?wetOwners.Get():wetMain.Get());
            }
            if(drops&&beads){
                if(drops->Particles().Live()){
                    if(timing)timing->Pass("Flood/Splat");
                    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
                    SplatBeads(cmd,slot,*drops,timing);
                    cmd->SetPipelineState(ownerRtv?wetOwners.Get():wetMain.Get());
                }
                BeadTable(cmd,slot,0);
            }
            cmd->OMSetRenderTargets(laying?0:ownerRtv?2:1,laying?nullptr:rtvs,FALSE,&frame->depthDsv);
        }
        const D3D12_INDEX_BUFFER_VIEW indices{fixed->GetGPUVirtualAddress()+(flood?patchIndices:indexOffset),
                                             flood?U(6*sizeof(patch)):U(elements*sizeof(std::uint16_t)),DXGI_FORMAT_R16_UINT};
        cmd->IASetIndexBuffer(&indices);
        cmd->IASetPrimitiveTopology(flood&&beads?D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST:D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        if(flood&&beads&&wetMask){
            if(timing)timing->Pass("Flood/Lay");
            cmd->SetPipelineState(wetMask.Get());
            cmd->ExecuteIndirect(signature.Get(),2u,args,0,nullptr,0);
            cmd->SetPipelineState(ownerRtv?wetOwners.Get():wetMain.Get());
        }
        if(timing)timing->Pass("Flood/Sheet");
        // Its outline is that of every pixel, laid above; the colour of two
        // neighbours in a row is worked out once (variable rate shading).
        const bool rated=flood&&beads&&wetMask;
        if(rated)Rate(cmd,D3D12_SHADING_RATE_2X1);
        if(flood&&wetCalm&&!ownerRtv){
            cmd->SetPipelineState(wetFalls.Get());
            cmd->ExecuteIndirect(signature.Get(),2u,args,0,nullptr,0);
            cmd->SetPipelineState(wetCalm.Get());
        }
        cmd->ExecuteIndirect(signature.Get(),flood?2u:1u,args,0,nullptr,0);
        if(rated)Rate(cmd,D3D12_SHADING_RATE_1X1);
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        if(cracks&&patches&&crackedBank){
            auto list=UploadManager::AllocateTransient(cracks->size()*sizeof(U),256);
            if(!list.cpuAddress)return false;
            std::memcpy(list.cpuAddress,cracks->data(),cracks->size()*sizeof(U));
            cmd->SetPipelineState(laying?crackedLaid.Get():seen?crackedSeen.Get():crackedBank.Get());
            cmd->SetGraphicsRootShaderResourceView(3,list.gpuAddress);
            cmd->DrawIndexedInstanced(elements,patches,0,0,0);
        }
        if(drops){
            // Four corners per liquid or spray instance. The fullscreen
            // resolve between them draws a single triangle in either topology.
            cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
            if(beads&&drops->Particles().Live()){
                if(timing)timing->Pass("Flood/Beads");
                ResolveBeads(cmd,*frame,slot);
            }
            if(film&&solids&&!solids->Empty()){
                // AI_NAV_WATER_FILM: the skin of water, then what falls off it.
                // Before the water in the air, which may be in front of it.
                if(timing)timing->Pass("Flood/Film");
                auto list=UploadManager::AllocateTransient(solids->Bytes(),256);
                if(!list.cpuAddress)return false;
                const float at[3]={frame->cameraPosition.x,frame->cameraPosition.y,frame->cameraPosition.z};
                solids->Write(list.cpuAddress,at);
                cmd->SetGraphicsRootShaderResourceView(3,list.gpuAddress);
                cmd->SetPipelineState(film.Get());
                cmd->DrawInstanced(4,solids->Count(),0,0);
                cmd->SetPipelineState(drips.Get());
                cmd->DrawInstanced(4,solids->Count()*Films::kDrops,0,0);
            }
            if(aloftFlip&&drops->Particles().Live()){
                if(timing)timing->Pass("Flood/Aloft");
                BeadTable(cmd,slot,0);
                cmd->SetPipelineState(aloftFlip.Get());
                cmd->DrawInstanced(4,tileCount,0,0);
            }
            if(drape&&drops->Brinks()){
                if(timing)timing->Pass("Flood/Drape");
                cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                cmd->SetPipelineState(drapeMesh?drapeMesh.Get():drape.Get());
                Rate(cmd,D3D12_SHADING_RATE_1X2);           // it runs down: two above each other are alike
                if(drapeMesh)cmd->ExecuteIndirect(meshSignature.Get(),1,drops->DrawBuffer(),drops->DrapeMeshArguments(),nullptr,0);
                else cmd->ExecuteIndirect(dropletSignature.Get(),1,drops->DrawBuffer(),drops->DrapeArguments(),nullptr,0);
                Rate(cmd,D3D12_SHADING_RATE_1X1);
                cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
            }
            if(wetScene[1]){
                if(timing)timing->Pass("Flood/Behind");
                Behind(cmd,*frame,slot);
            }
            if(timing)timing->Pass("Flood/Volume");
            DrawJets(cmd,*frame,slot,*drops,timing);
            if(froth&&drops->Lathers()){
                if(timing)timing->Pass("Flood/Froth");
                cmd->SetPipelineState(froth.Get());
                cmd->DrawInstanced(4,Phys::GpuSwell::kFroth,0,0);
            }
            static const bool clouds=GetEnvironmentFlag(L"DX12_CROWN_MIST",true);
            if(mist&&clouds){
                if(timing)timing->Pass("Flood/Mist");
                DrawMist(cmd,*frame,slot,*drops);
            }
            if(timing)timing->Pass("Flood/Spray");
            if(view.waterFields&0x1000000u){
                cmd->SetPipelineState(probes.Get());
                cmd->ExecuteIndirect(dropletSignature.Get(),1,drops->DrawBuffer(),drops->FallArguments(),nullptr,0);
            }else{
                cmd->SetPipelineState(spray.Get());
                cmd->ExecuteIndirect(dropletSignature.Get(),1,drops->DrawBuffer(),drops->DropletArguments(),nullptr,0);
            }
            // AI_NAV_WATER_DROPS. What flies is drops, each for itself.
            if(dropTorn){
                if(timing)timing->Pass("Flood/Drops");
                cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                if(drops->Particles().Live()){
                    cmd->SetPipelineState(dropTorn.Get());
                    cmd->ExecuteIndirect(dropletSignature.Get(),1,drops->DrawBuffer(),drops->LoftArguments(),nullptr,0);
                }
                if(drops->Brinks()){
                    cmd->SetPipelineState(dropPuff.Get());
                    cmd->ExecuteIndirect(dropletSignature.Get(),1,drops->DrawBuffer(),drops->FlyArguments(),nullptr,0);
                    cmd->SetPipelineState(dropCrest.Get());
                    cmd->ExecuteIndirect(dropletSignature.Get(),1,drops->DrawBuffer(),drops->CrestArguments(),nullptr,0);
                    cmd->SetPipelineState(dropFoot.Get());
                    cmd->ExecuteIndirect(dropletSignature.Get(),1,drops->DrawBuffer(),drops->FootArguments(),nullptr,0);
                }
                cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
            }
            cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        }
        if(laying)cmd->OMSetRenderTargets(1,&frame->colorRtv,FALSE,&frame->depthDsv);
        else Transition(cmd,args,read,D3D12_RESOURCE_STATE_COPY_DEST);
        return true;
    }
};

Horizon::Horizon()=default;
Horizon::~Horizon()=default;
std::uint64_t Horizon::GroundReference() const {
    if(!state_)return 0;
    auto* src=state_->staging?state_->staging.Get():state_->fixed.Get();
    return src?src->GetGPUVirtualAddress()+heightOffset:0;
}

bool Horizon::Init(const Soil& initial,bool civicPaving) {
    auto next=std::make_unique<State>();
    if (!next->Init(initial)) return false;
    next->view.civicPaving=U(civicPaving);
    state_=std::move(next);
    return true;
}
bool Horizon::Draw(const RenderFrameContext& ctx,std::uint64_t address,const Soil* inspect,const Phys::GpuWater* wet,const Soil* banks,Part part) {
    if (!state_ || !ctx.camera || !ctx.projection || ctx.colorFormat!=hdr ||
        ctx.depthFormat!=FrameBuffer::DepthViewFormat) return false;
    XMStoreFloat4x4(&state_->view.matrix,ctx.camera->mViewMatrix * *ctx.projection);
    state_->view.cull=ctx.mainViewFrustumCullingEnabled?1u:0u;
    std::uint64_t overlay=0;
    if(inspect&&!inspect->soilState.disturbed.empty()){
        const auto& map=inspect->soilState.disturbed;
        const auto bytes=(map.size()+3u)&~size_t(3);
        auto slice=UploadManager::AllocateTransient(bytes,256);
        if(!slice)return false;
        std::memcpy(slice.cpuAddress,map.data(),map.size());
        overlay=slice.gpuAddress;
    }
    // The inspection map and water state share the existing terrain SRV.
    // Both have the same pitch and dimensions as the live heightfield.
    state_->view.waterFields=overlay?~0u:0u;
    if(!overlay&&wet&&wet->HasSurfaceTrace()&&wet->State()){
        overlay=wet->State();
        state_->view.waterFields=0x100u|wet->DepthField();
        state_->view.clock=wet->SurfaceSeconds();
    }
    state_->part=part;
    const bool ok=state_->Render(ctx.cmd,address,&ctx,0,overlay,0,nullptr,nullptr,banks&&!inspect&&!banks->skin.empty()?&banks->skin:nullptr,banks?U(banks->cracked.size()):0u);
    if (ctx.commandStateCache) ctx.commandStateCache->Reset();
    return ok;
}
bool Horizon::Water(const RenderFrameContext& ctx,std::uint64_t address,const Phys::GpuWater& water,float clock,bool debug,
    ID3D12Resource* color,ID3D12Resource* sky,std::uint64_t ownerRtv,D3D12PhaseTrace* timing,const Films* films) {
    if (!state_ || !water.State() || !ctx.camera || !ctx.projection || ctx.colorFormat!=hdr ||
        ctx.depthFormat!=FrameBuffer::DepthViewFormat) return false;
    XMStoreFloat4x4(&state_->view.matrix,ctx.camera->mViewMatrix * *ctx.projection);
    state_->view.cull=ctx.mainViewFrustumCullingEnabled?1u:0u;
    state_->view.waterFields=water.DepthField()|(water.UField()<<8)|(water.WField()<<16);
    if(debug&&water.LabAddress())state_->view.waterFields|=0x1000000u;
    state_->view.clock=clock;
    state_->view.window=water.DrawWindow();
    state_->swell=water.SwellPicture();
    if(!state_->Snapshot(ctx,color,sky))return false;
    if(timing)timing->Pass("Flood/Cull");
    state_->solids=films;
    const bool ok=state_->Render(ctx.cmd,address,&ctx,water.State(),0,ownerRtv,&water,timing);
    state_->solids=nullptr;
    if (ctx.commandStateCache) ctx.commandStateCache->Reset();
    return ok;
}
bool Horizon::PrepareWater(const RenderFrameContext& ctx,ID3D12Resource* color,ID3D12Resource* sky) {
    if(!state_||!ctx.projection)return false;
    if(state_->scene[0])return true;
    if(!state_->Snapshot(ctx,color,sky))return false;
    ctx.cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,&ctx.depthDsv);
    if(ctx.commandStateCache)ctx.commandStateCache->Reset();
    return true;
}
ID3D12Resource* Horizon::DepthBeforeWater() const {return state_?state_->scene[1]:nullptr;}
bool Horizon::Shadow(const ShadowRenderContext& ctx,std::uint64_t address) {
    if (!state_ || !ctx.cmd || !ctx.lightViewProjection || ctx.depthFormat!=DXGI_FORMAT_D32_FLOAT) return false;
    state_->view.matrix=*ctx.lightViewProjection;
    state_->view.cull=1;
    ctx.cmd->OMSetRenderTargets(0,nullptr,FALSE,&ctx.depthDsv);
    const bool ok=state_->Render(ctx.cmd,address,nullptr);
    if (ctx.commandStateCache) ctx.commandStateCache->Reset();
    return ok;
}
} // namespace CrownCity
