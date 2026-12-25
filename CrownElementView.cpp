// AI_NAV_CROWN_ELEMENTS_VIEW. See CrownElementView.h.
#include "CrownElementView.h"
#include "CrownElements.h"
#include "CrownWaterPrograms.h"
#include "Direct3D12.h"
#include "D3D12ComputeBufferUtils.h"
#include "Camera.h"
#include "D3D12PhaseTrace.h"
#include "FrameBuffer.h"
#include "Physics/PhysicsGpuMix.h"
#include "Physics/PhysicsGpuWater.h"
#include "RenderFrameContext.h"
#include "ShadowRenderer.h"
#include "UploadManager.h"
#include <DirectXPackedVector.h>
#include <array>
#include <cstring>

namespace CrownCity {
namespace {
using namespace DirectX;
using Microsoft::WRL::ComPtr;
constexpr DXGI_FORMAT hdr=DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr auto readable=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
constexpr auto writable=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
struct Constants {
    XMFLOAT4X4 vp,back;
    float eye[3],pitch,origin[2];U extent[2];
    U field[3];float clock;
    float screen[4],lens[2],groundY,pad;
    float body[4];
};
static_assert(sizeof(Constants)==224);
struct Batch {U count,kind,pad[2];};
constexpr D3D_SHADER_MACRO none[]={{nullptr,nullptr}};
enum Pipeline:U {Ice,Stain,Block,Fall,Arcs,Warmth,Glow,Slush,Lump,Drip,Cast,Char,Pipelines};
// AI_NAV_CROWN_MIX_VIEW. The passes over the box of sand, soil, snow and water.
enum Cover:U {Beads,Coats,EvenX,EvenY,Body,Veil,BodyDepth,VeilDepth,Covers};
constexpr U pictures=5,tables=8,frames=24;          // of the box; its tables of 4; descriptors before them
// AI_NAV_CROWN_ICE_PICTURE. Two of them, `sizes` steps of size each; descriptors
// after all the others: both whole, then for each size what is read and written.
constexpr U pictureSide=2048,sizes=10,glassAt=frames+4*tables;
constexpr DXGI_FORMAT glassFormats[2]={DXGI_FORMAT_R8G8B8A8_UNORM,DXGI_FORMAT_R8G8B8A8_SNORM};
constexpr DXGI_FORMAT formats[pictures]={DXGI_FORMAT_R32G32_FLOAT,DXGI_FORMAT_R32G32_FLOAT,hdr,hdr,DXGI_FORMAT_R16G16_FLOAT};
} // namespace

struct ElementView::State {
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> store,raise,grow,paint,draw[Pipelines],cover[Covers];
    ComPtr<ID3D12DescriptorHeap> heap,targets;
    ComPtr<ID3D12Resource> picture[pictures];
    U across=0,down=0,table=0;
    ComPtr<ID3D12Resource> map,bed,glass[2],mesh;        // mesh: indices of a tile, for each distance
    bool painted=false;
    ID3D12Resource* soil=nullptr;      // the ground, of this frame
    U nx=0,nz=0,step=0;
    float pitch=3,lower[3]{};
    bool blank=true,iced=false;
    std::vector<U> shown,ice,slush;          // tiles, x and z, for this frame
    // AI_NAV_CROWN_ELEMENTS_CRUMBS. A page of 128 x 128 for every tile that has
    // had ice in this round, and what of its columns is still on the move.
    static constexpr U pageBytes=128*128*4,mostPages=1024;
    struct Page {std::array<float,Elements::cells> ice{};std::array<std::uint8_t,Elements::cells> hold{};std::array<bool,Elements::cells> less{};bool blank=true;U x=0,z=0,has=0;};      // has: 1 ice that stands, 2 ice that swims, in it or beside it
    ComPtr<ID3D12Resource> crumbs;
    U room=0;                                // pages that `crumbs` has
    std::vector<Page> pages;
    std::vector<U> pageOf,moving,drawn;      // by tile: 1 + its page; columns that change; tiles with crumbs, x and z
    std::vector<U> met;U look=0;             // by column: the last frame in which it was put on the list
    U Wide() const {return (nx+Elements::side-1)/Elements::side;}
    // Pages for all of them. What was there goes along.
    bool Pages(ID3D12GraphicsCommandList* cmd){
        if(pages.size()<=room)return true;
        const U want=std::min(mostPages,std::max<U>(64,U(pages.size()*2)));
        ComPtr<ID3D12Resource> larger;
        larger.Attach(D3D12CreateDefaultBuffer(size_t(want)*pageBytes,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_DEST,GpuResourceOwnerKind::FeatureOwned,"Crown.Elements.Crumbs",L"Crown.Elements.Crumbs"));
        if(!larger)return false;
        if(crumbs){
            Turn(cmd,crumbs.Get(),readable,D3D12_RESOURCE_STATE_COPY_SOURCE);
            cmd->CopyBufferRegion(larger.Get(),0,crumbs.Get(),0,size_t(room)*pageBytes);
            UnregisterGpuResource(crumbs.Get());ReleaseD3D12ObjectAfterGpuIdle(crumbs.Detach(),"Crown.Elements");
        }
        Turn(cmd,larger.Get(),D3D12_RESOURCE_STATE_COPY_DEST,readable);
        crumbs=larger;room=want;
        std::printf("[Elements] crumbs of ice: room for %u tiles, %.0f MB\n",room,room*(pageBytes/1048576.));
        return true;
    }
    ~State(){
        for(auto* r:{std::addressof(map),std::addressof(bed),std::addressof(crumbs)})if(*r){UnregisterGpuResource(r->Get());ReleaseD3D12ObjectAfterGpuIdle(r->Detach(),"Crown.Elements");}
        for(auto& r:picture)if(r){UnregisterGpuResource(r.Get());ReleaseD3D12ObjectAfterGpuIdle(r.Detach(),"Crown.Elements");}
        if(heap){UnregisterGpuResource(heap.Get());ReleaseD3D12ObjectAfterGpuIdle(heap.Detach(),"Crown.Elements");}
    }
    bool Init(const Soil& land){
        auto* device=GetDirect3DDevice();
        if(!device)return false;
        nx=land.nx;nz=land.nz;pitch=land.pitch;lower[0]=land.lower.x;lower[1]=land.lower.y;lower[2]=land.lower.z;
        D3D12_ROOT_PARAMETER p[16]{};
        p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;p[0].Descriptor={0,0};
        p[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;p[1].Descriptor={1,0};
        p[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;p[2].Constants={2,0,sizeof(Batch)/4};
        for(U k=0;k<4;++k){p[3+k].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;p[3+k].Descriptor={k,0};}
        D3D12_DESCRIPTOR_RANGE pictures{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,2,4,0,0};
        p[7].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;p[7].DescriptorTable={1,&pictures};
        p[8].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;p[8].Descriptor={0,0};
        p[9].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;p[9].Descriptor={1,0};
        D3D12_DESCRIPTOR_RANGE covers{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,4,6,0,0};
        p[10].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;p[10].DescriptorTable={1,&covers};
        for(U k=0;k<2;++k){p[11+k].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;p[11+k].Descriptor={10+k,0};}
        p[13].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;p[13].Descriptor={2,0};
        const D3D12_DESCRIPTOR_RANGE glasses{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,2,12,0,0},wet{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,2,3,0,0};
        p[14].ParameterType=p[15].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p[14].DescriptorTable={1,&glasses};p[15].DescriptorTable={1,&wet};
        D3D12_STATIC_SAMPLER_DESC samplers[2]{},&s=samplers[0];
        s.Filter=D3D12_FILTER_MIN_MAG_MIP_POINT;s.AddressU=s.AddressV=s.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s.MaxLOD=D3D12_FLOAT32_MAX;s.MaxAnisotropy=1;s.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;s.ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
        samplers[1]=s;samplers[1].Filter=D3D12_FILTER_ANISOTROPIC;samplers[1].MaxAnisotropy=4;samplers[1].ShaderRegister=1;
        samplers[1].AddressU=samplers[1].AddressV=samplers[1].AddressW=D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        const D3D12_ROOT_SIGNATURE_DESC desc{16,p,2,samplers,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> bytes,errors;
        if(FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,&errors))||
           FAILED(device->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),IID_PPV_ARGS(&root))))return false;
        const auto load=[&](const char* name,const char* profile,ComPtr<ID3DBlob>& code){
            ComPtr<ID3DBlob> text;
            const CrownWaterPrograms::Program program{L"Res/crown_elements.hlsl",none,name,profile,D3DCOMPILE_OPTIMIZATION_LEVEL3};
            if(SUCCEEDED(program.Load(code,text)))return true;
            std::printf("[Elements] %s: %s\n",name,text?static_cast<const char*>(text->GetBufferPointer()):"compile failed");
            return false;
        };
        for(U k=0;k<4;++k){
            const char* name=k==3?"PaintCS":k==2?"GrowCS":k?"BedCS":"MapCS";
            auto& to=k==3?paint:k==2?grow:k?raise:store;
            ComPtr<ID3DBlob> code;
            if(!load(name,"cs_5_1",code))return false;
            D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
            d.pRootSignature=root.Get();d.CS={code->GetBufferPointer(),code->GetBufferSize()};
            if(FAILED(device->CreateComputePipelineState(&d,IID_PPV_ARGS(&to))))return false;
        }
        static constexpr const char* names[][2]={{"IceVS","IcePS"},{"ScreenVS","StainPS"},{"BlockVS","BlockPS"},{"FallVS","FallPS"},{"ArcVS","ArcPS"},{"ScreenVS","HeatPS"},{"GlowVS","GlowPS"},{"SlushVS","SlushPS"},{"LumpVS","LumpPS"},{"DripVS","DripPS"},{"CastVS",nullptr},{"ScreenVS","CharPS"}};
        for(U k=0;k<Pipelines;++k){
            ComPtr<ID3DBlob> vs,ps;
            if(!load(names[k][0],"vs_5_1",vs)||(names[k][1]&&!load(names[k][1],"ps_5_1",ps)))return false;
            D3D12_GRAPHICS_PIPELINE_STATE_DESC g{};
            g.pRootSignature=root.Get();
            g.VS={vs->GetBufferPointer(),vs->GetBufferSize()};if(ps)g.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
            g.BlendState=InitDefaultBlendDesc();g.SampleMask=UINT_MAX;g.SampleDesc.Count=1;
            g.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;g.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;g.RasterizerState.DepthClipEnable=TRUE;
            g.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            g.NumRenderTargets=1;g.RTVFormats[0]=hdr;
            // The far sides of a box, so that it works from the inside too.
            if(k==Glow)g.RasterizerState.CullMode=D3D12_CULL_MODE_FRONT;
            if(k!=Stain&&k!=Warmth&&k!=Glow&&k!=Char){
                g.DSVFormat=FrameBuffer::DepthViewFormat;
                g.DepthStencilState.DepthEnable=TRUE;g.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS_EQUAL;
                g.DepthStencilState.DepthWriteMask=k==Ice||k==Block||k==Lump?D3D12_DEPTH_WRITE_MASK_ALL:D3D12_DEPTH_WRITE_MASK_ZERO;
            }
            if(k==Cast){
                const ShadowSettings settings{};
                g.NumRenderTargets=0;g.RTVFormats[0]=DXGI_FORMAT_UNKNOWN;g.DSVFormat=DXGI_FORMAT_D32_FLOAT;
                g.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL;
                g.RasterizerState.DepthBias=settings.terrainDepthBias;g.RasterizerState.SlopeScaledDepthBias=settings.terrainSlopeScaledDepthBias;
            }else if(k!=Block&&k!=Lump){
                auto& b=g.BlendState.RenderTarget[0];
                b.BlendEnable=TRUE;b.SrcBlend=D3D12_BLEND_ONE;b.DestBlend=k==Stain||k==Char?D3D12_BLEND_SRC_ALPHA:D3D12_BLEND_INV_SRC_ALPHA;
                b.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_RED|D3D12_COLOR_WRITE_ENABLE_GREEN|D3D12_COLOR_WRITE_ENABLE_BLUE;
                // The picture's alpha of 1 becomes 2 under ice: ContactPS knows it by that.
                if(k==Glow){                        // sums, into a picture of their own (AI_NAV_CROWN_ELEMENTS_CHAR)
                    g.RTVFormats[0]=formats[2];b.DestBlend=b.SrcBlendAlpha=b.DestBlendAlpha=D3D12_BLEND_ONE;b.BlendOpAlpha=D3D12_BLEND_OP_ADD;b.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
                }
                if(k==Ice){b.SrcBlendAlpha=b.DestBlendAlpha=D3D12_BLEND_ONE;b.BlendOpAlpha=D3D12_BLEND_OP_ADD;b.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;}
            }
            if(FAILED(device->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&draw[k])))){std::printf("[Elements] pipeline %s\n",names[k][1]);return false;}
        }
        static constexpr const char* passes[][2]={{"BeadVS","BeadPS"},{"BeadVS","CoatPS"},{"ScreenVS","EvenXPS"},{"ScreenVS","EvenYPS"},{"ScreenVS","BodyPS"},{"ScreenVS","VeilPS"},{"ScreenVS","BodyDepthPS"},{"ScreenVS","VeilDepthPS"}};
        for(U k=0;k<Covers;++k){
            ComPtr<ID3DBlob> vs,ps;
            if(!load(passes[k][0],"vs_5_1",vs)||!load(passes[k][1],"ps_5_1",ps))return false;
            D3D12_GRAPHICS_PIPELINE_STATE_DESC g{};
            g.pRootSignature=root.Get();
            g.VS={vs->GetBufferPointer(),vs->GetBufferSize()};g.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
            g.BlendState=InitDefaultBlendDesc();g.SampleMask=UINT_MAX;g.SampleDesc.Count=1;
            g.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;g.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;g.RasterizerState.DepthClipEnable=TRUE;
            g.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            g.NumRenderTargets=k==Coats?3:k>=BodyDepth?0:1;
            if(k==Coats)for(U t=0;t<3;++t)g.RTVFormats[t]=formats[2+t];
            else if(k==Body||k==Veil)g.RTVFormats[0]=hdr;
            else if(k<BodyDepth)g.RTVFormats[0]=formats[0];
            if(k>=BodyDepth){
                g.DSVFormat=FrameBuffer::DepthViewFormat;
                g.DepthStencilState.DepthEnable=TRUE;g.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS_EQUAL;g.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL;
            }
            const bool over=k==Body||k==Veil;
            if(k==Beads||k==Coats||over){
                if(k==Coats)g.BlendState.IndependentBlendEnable=FALSE;
                auto& b=g.BlendState.RenderTarget[0];
                b.BlendEnable=TRUE;b.SrcBlend=b.SrcBlendAlpha=D3D12_BLEND_ONE;b.DestBlend=b.DestBlendAlpha=over?D3D12_BLEND_SRC_ALPHA:D3D12_BLEND_ONE;
                b.BlendOp=b.BlendOpAlpha=k==Beads?D3D12_BLEND_OP_MAX:D3D12_BLEND_OP_ADD;
                b.RenderTargetWriteMask=over?D3D12_COLOR_WRITE_ENABLE_RED|D3D12_COLOR_WRITE_ENABLE_GREEN|D3D12_COLOR_WRITE_ENABLE_BLUE:D3D12_COLOR_WRITE_ENABLE_ALL;
            }
            if(FAILED(device->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&cover[k])))){std::printf("[Elements] pipeline %s\n",passes[k][1]);return false;}
        }
        D3D12_DESCRIPTOR_HEAP_DESC h{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,glassAt+2+4*sizes,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
        if(FAILED(device->CreateDescriptorHeap(&h,IID_PPV_ARGS(&heap))))return false;
        step=device->GetDescriptorHandleIncrementSize(h.Type);
        constexpr auto owner=GpuResourceOwnerKind::FeatureOwned;
        map.Attach(D3D12CreateDefaultBuffer(size_t(nx)*nz*16,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,readable,owner,"Crown.Elements.Map",L"Crown.Elements.Map"));
        bed.Attach(D3D12CreateDefaultBuffer(size_t(nx)*nz*4,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,readable,owner,"Crown.Elements.Bed",L"Crown.Elements.Bed"));
        const auto local=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
        for(U k=0;k<2;++k){
            D3D12_RESOURCE_DESC d{};
            d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=d.Height=pictureSide;d.DepthOrArraySize=1;d.MipLevels=sizes;d.SampleDesc.Count=1;
            d.Format=glassFormats[k];d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            if(FAILED(device->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&d,writable,nullptr,IID_PPV_ARGS(&glass[k]))))return false;
            glass[k]->SetName(L"Crown.Elements.Glass");
            const auto at=[&](U n){return D3D12_CPU_DESCRIPTOR_HANDLE{heap->GetCPUDescriptorHandleForHeapStart().ptr+size_t(glassAt+n+k)*step};};
            D3D12_SHADER_RESOURCE_VIEW_DESC v{};
            v.Format=d.Format;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;v.Texture2D.MipLevels=sizes;
            device->CreateShaderResourceView(glass[k].Get(),&v,at(0));
            v.Texture2D.MipLevels=1;
            for(U m=0;m<sizes;++m){
                v.Texture2D.MostDetailedMip=m?m-1:0;
                device->CreateShaderResourceView(glass[k].Get(),&v,at(2+4*m));
                D3D12_UNORDERED_ACCESS_VIEW_DESC u{};
                u.Format=d.Format;u.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;u.Texture2D.MipSlice=m;
                device->CreateUnorderedAccessView(glass[k].Get(),nullptr,&u,at(4+4*m));
            }
        }
        mesh.Attach(D3D12CreateDefaultBuffer(Before(4)*2,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_COPY_DEST,owner,"Crown.Elements.Mesh",L"Crown.Elements.Mesh"));
        std::printf("[Elements] view ready\n");
        return map&&bed&&mesh;
    }
    // Indices of the meshes with 128, 64, 32 .. quads a side that come before the k-th.
    static constexpr U Before(U k){U sum=0;for(U j=0;j<k;++j)sum+=6*(128u>>j)*(128u>>j);return sum;}
    // Once: the pictures of the ice, and the meshes of its tiles.
    void Paint(ID3D12GraphicsCommandList* cmd){
        auto to=UploadManager::AllocateTransient(size_t(Before(4))*2,256);
        if(!to)return;
        auto* n=static_cast<std::uint16_t*>(static_cast<void*>(to.cpuAddress));
        for(U k=0;k<4;++k){
            const U lids=128u>>k,row=lids+1;
            for(U j=0;j<lids*lids;++j){
                const U a=j%lids+j/lids*row;
                for(const U v:{a,a+1,a+row,a+row,a+1,a+row+1})*n++=std::uint16_t(v);
            }
        }
        cmd->CopyBufferRegion(mesh.Get(),0,to.resource,to.offset,size_t(Before(4))*2);
        Turn(cmd,mesh.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_INDEX_BUFFER);
        ID3D12DescriptorHeap* heaps[]={heap.Get()};
        cmd->SetDescriptorHeaps(1,heaps);
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetPipelineState(paint.Get());
        const auto turn=[&](U first,U count,D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){
            std::vector<D3D12_RESOURCE_BARRIER> all;
            for(auto& g:glass)for(U m=first;m<first+count;++m){auto t=InitResourceBarrier(g.Get(),a,b);t.Transition.Subresource=m;all.push_back(t);}
            cmd->ResourceBarrier(U(all.size()),all.data());
        };
        for(U m=0;m<sizes;++m){
            if(m)turn(m-1,1,writable,readable);
            const Batch b{pictureSide>>m,m};
            const auto base=heap->GetGPUDescriptorHandleForHeapStart().ptr+size_t(glassAt+2+4*m)*step;
            cmd->SetComputeRoot32BitConstants(2,4,&b,0);
            cmd->SetComputeRootDescriptorTable(14,{base});
            cmd->SetComputeRootDescriptorTable(15,{base+2*size_t(step)});
            const U groups=std::max(1u,(pictureSide>>m)/8);
            cmd->Dispatch(groups,groups,1);
        }
        turn(sizes-1,1,writable,readable);
        painted=true;
    }
    // Pictures as large as the frame. The tables of the size before are still
    // read by frames on their way: the next pair is written beside them.
    bool Pictures(U width,U height){
        if(width==across&&height==down&&picture[0])return true;
        auto* device=GetDirect3DDevice();
        if(!targets){
            const D3D12_DESCRIPTOR_HEAP_DESC h{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,pictures,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
            if(FAILED(device->CreateDescriptorHeap(&h,IID_PPV_ARGS(&targets))))return false;
        }
        for(auto& r:picture)if(r)ReleaseD3D12ObjectAfterGpuIdle(r.Detach(),"Crown.Elements");
        table=(table+2)%tables;
        const auto rtv=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        const auto local=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
        for(U k=0;k<pictures;++k){
            D3D12_RESOURCE_DESC d{};
            d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=width;d.Height=height;d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;
            d.Format=formats[k];d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            const D3D12_CLEAR_VALUE none_{d.Format,{0,0,0,0}};
            if(FAILED(device->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,&none_,IID_PPV_ARGS(&picture[k])))){across=0;return false;}
            picture[k]->SetName(L"Crown.Elements.Cover");
            device->CreateRenderTargetView(picture[k].Get(),nullptr,{targets->GetCPUDescriptorHandleForHeapStart().ptr+size_t(k)*rtv});
        }
        for(U t=0;t<2;++t)for(U k=0;k<4;++k)
            device->CreateShaderResourceView(picture[k?k+1:t].Get(),nullptr,{heap->GetCPUDescriptorHandleForHeapStart().ptr+size_t(frames+4*(table+t)+k)*step});
        across=width;down=height;
        return true;
    }
    void Turn(ID3D12GraphicsCommandList* cmd,ID3D12Resource* r,D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){
        const auto t=InitResourceBarrier(r,a,b);cmd->ResourceBarrier(1,&t);
    }
    bool Fixed(Constants& c,D3D12_GPU_VIRTUAL_ADDRESS& where){
        c.pitch=pitch;c.origin[0]=lower[0];c.origin[1]=lower[2];c.extent[0]=nx;c.extent[1]=nz;c.groundY=0;
        auto at=UploadManager::AllocateTransient(sizeof(c),256);
        if(!at)return false;
        std::memcpy(at.cpuAddress,&c,sizeof(c));where=at.gpuAddress;
        return true;
    }
};
ElementView::ElementView()=default;
ElementView::~ElementView()=default;
bool ElementView::Init(const Soil& land){
    auto s=std::make_unique<State>();
    if(!s->Init(land))return false;
    state_=std::move(s);
    return true;
}

std::uint64_t ElementView::Update(ID3D12GraphicsCommandList* cmd,Elements& e,std::uint64_t ground,ID3D12Resource* groundBuffer,float clock){
    if(!state_||!ground)return ground;
    auto& s=*state_;
    s.soil=groundBuffer;
    constexpr auto resting=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;    // `read` in FractureDevice.cpp
    using Tile=Elements::Tile;
    std::vector<Tile*> fresh;
    s.shown.clear();s.ice.clear();s.slush.clear();s.moving.clear();
    if(s.pageOf.empty()||e.tiles.empty()){s.pageOf.assign(size_t(s.Wide())*((s.nz+Elements::side-1)/Elements::side),0u);s.pages.clear();}
    if(s.met.empty())s.met.assign(size_t(s.nx)*s.nz,0u);
    ++s.look;s.drawn.clear();
    for(auto& p:s.pages)p.has=0;
    for(auto& t:e.tiles){
        if(t->awake||!t->sent){fresh.push_back(t.get());t->sent=true;}
        for(const auto& c:t->c)if(c.thick>.02f){s.slush.push_back(t->x);s.slush.push_back(t->z);break;}
        if(!t->shown)continue;
        s.shown.push_back(t->x);s.shown.push_back(t->z);
        U has=0;
        for(const auto& c:t->c)if(c.ice>.004f){has|=c.under>0?2u:1u;if(has==3)break;}
        const bool iced=has!=0;
        if(iced){s.ice.push_back(t->x);s.ice.push_back(t->z);}
        U& own=s.pageOf[t->x+size_t(t->z)*s.Wide()];
        if(iced&&!own&&s.pages.size()<State::mostPages){s.pages.emplace_back();own=U(s.pages.size());s.pages.back().x=t->x;s.pages.back().z=t->z;}
        if(!own)continue;
        auto& page=s.pages[own-1];
        page.has|=has;
        for(U k=0;k<Elements::cells;++k){
            const float now=t->c[k].ice;
            if(std::fabs(now-page.ice[k])>5.e-4f){page.less[k]=now<page.ice[k];page.ice[k]=now;page.hold[k]=60;}
            if(!page.hold[k])continue;
            --page.hold[k];
            const U x=t->x*Elements::side+k%Elements::side,z=t->z*Elements::side+k/Elements::side;
            s.moving.push_back(x|(page.less[k]?0x8000u:0u)|z<<16);
            s.met[x+size_t(z)*s.nx]=s.look;
        }
    }
    // The foot of the ice stands in the dry columns around it.
    for(size_t k=0,n=s.moving.size();k<n;++k){
        const U x=s.moving[k]&0x3fffu,z=s.moving[k]>>16,less=s.moving[k]&0x8000u;
        for(int j=0;j<9;++j){
            const U i=x+U(j%3)-1,l=z+U(j/3)-1;
            if(i>=s.nx||l>=s.nz||s.met[i+size_t(l)*s.nx]==s.look)continue;
            s.met[i+size_t(l)*s.nx]=s.look;
            const U a=i/Elements::side,b=l/Elements::side;
            U& own=s.pageOf[a+size_t(b)*s.Wide()];
            if(!own){
                if(s.pages.size()>=State::mostPages)continue;
                s.pages.emplace_back();own=U(s.pages.size());s.pages.back().x=a;s.pages.back().z=b;
            }
            s.moving.push_back(i|less|l<<16);
        }
    }
    // What a tile has shows in the first crumbs of those around it too.
    for(const auto& p:s.pages){
        U has=0;
        for(int j=0;j<9;++j){
            const U x=p.x+U(j%3)-1,z=p.z+U(j/3)-1;
            if(x>=s.Wide()||size_t(z)*s.Wide()+x>=s.pageOf.size())continue;
            if(const U n=s.pageOf[x+size_t(z)*s.Wide()])has|=s.pages[n-1].has;
        }
        if(has){s.drawn.push_back(p.x);s.drawn.push_back(p.z);s.drawn.push_back(has);}
    }
    if(e.tiles.empty()&&s.blank)return ground;
    Constants c{};
    c.clock=clock;
    D3D12_GPU_VIRTUAL_ADDRESS constants=0;
    if(!s.Fixed(c,constants))return ground;
    cmd->SetComputeRootSignature(s.root.Get());
    cmd->SetComputeRootConstantBufferView(0,constants);
    s.Turn(cmd,s.map.Get(),readable,writable);
    if(s.blank||e.tiles.empty()){
        // A new round: nothing lies anywhere. Zeros, a strip at a time.
        const size_t all=size_t(s.nx)*s.nz*16,strip=std::min<size_t>(all,2u<<20);
        auto zero=UploadManager::AllocateTransient(strip,256);
        if(zero){
            std::memset(zero.cpuAddress,0,strip);
            s.Turn(cmd,s.map.Get(),writable,D3D12_RESOURCE_STATE_COPY_DEST);
            for(size_t k=0;k<all;k+=strip)cmd->CopyBufferRegion(s.map.Get(),k,zero.resource,zero.offset,std::min(strip,all-k));
            s.Turn(cmd,s.map.Get(),D3D12_RESOURCE_STATE_COPY_DEST,writable);
            s.blank=e.tiles.empty();
        }
    }
    if(!fresh.empty()){
        constexpr size_t bytes=8+16*Elements::cells;
        auto list=UploadManager::AllocateTransient(bytes*fresh.size(),256);
        if(list){
            auto* to=static_cast<U*>(static_cast<void*>(list.cpuAddress));
            const auto half=[](float v){return U(PackedVector::XMConvertFloatToHalf(v));};
            const auto byte=[](float v){return U(std::clamp(v,0.f,1.f)*255.f+.5f);};
            for(const Tile* t:fresh){
                *to++=t->x;*to++=t->z;
                for(const auto& k:t->c){
                    // Without ice the second one tells how dark the soil is from the wet.
                    *to++=half(k.ice)|half(k.ice>0?k.grit:k.mud>0?0.f:std::min(1.f,k.soak/(.25f*Phys::Elements::kThirst)))<<16;
                    *to++=byte(k.char_)|byte(k.ice>0?k.hail/k.ice:-k.celsius/12.f)<<8|(k.Anchored()?65536u:0u)|U(std::clamp((k.celsius+60.f)/960.f,0.f,1.f)*1023.f)<<17|U(std::clamp(k.rot,0.f,1.f)*15.f+.5f)<<27|(k.parted?0x80000000u:0u);
                    // How the water ran that froze, .1 m/s; soil in it; its pores; cracks.
                    // Without ice: how thick the mud is that lies there, and how wet.
                    const auto run=[&](float v){return byte((v+12.75f)/25.5f);};
                    *to++=k.ice>0?run(k.runs)|run(k.slants)<<8|byte(k.dirt*2)<<16|byte(k.brine/k.ice)<<24:0x00008080u|byte(k.mud/1.5f)<<16|byte(k.full)<<24;
                    *to++=(k.ice>0?byte(k.crack):0u)|byte(k.thick)<<8|half(k.level)<<16;
                }
            }
            const Batch b{U(fresh.size())};
            cmd->SetComputeRoot32BitConstants(2,4,&b,0);
            cmd->SetComputeRootShaderResourceView(5,list.gpuAddress);
            cmd->SetComputeRootUnorderedAccessView(8,s.map->GetGPUVirtualAddress());
            cmd->SetPipelineState(s.store.Get());
            cmd->Dispatch(U(fresh.size()),1,1);
        }
    }
    s.Turn(cmd,s.map.Get(),writable,readable);
    if(!s.moving.empty()&&s.Pages(cmd)){
        // Crumbs that set and melt (AI_NAV_CROWN_ELEMENTS_CRUMBS).
        D3D12_GPU_VIRTUAL_ADDRESS table=0;
        auto pages=UploadManager::AllocateTransient(s.pageOf.size()*4,256);
        auto list=UploadManager::AllocateTransient(s.moving.size()*4,256);
        if(pages&&list){
            std::memcpy(pages.cpuAddress,s.pageOf.data(),s.pageOf.size()*4);table=pages.gpuAddress;
            std::memcpy(list.cpuAddress,s.moving.data(),s.moving.size()*4);
            bool any=false;
            for(const auto& p:s.pages)any|=p.blank;
            if(any)if(auto zero=UploadManager::AllocateTransient(State::pageBytes,256)){
                std::memset(zero.cpuAddress,0,State::pageBytes);
                s.Turn(cmd,s.crumbs.Get(),readable,D3D12_RESOURCE_STATE_COPY_DEST);
                for(size_t k=0;k<s.pages.size();++k)if(s.pages[k].blank){
                    cmd->CopyBufferRegion(s.crumbs.Get(),k*State::pageBytes,zero.resource,zero.offset,State::pageBytes);
                    s.pages[k].blank=false;
                }
                s.Turn(cmd,s.crumbs.Get(),D3D12_RESOURCE_STATE_COPY_DEST,readable);
            }
            s.Turn(cmd,s.crumbs.Get(),readable,writable);
            cmd->SetComputeRootShaderResourceView(3,ground);
            cmd->SetComputeRootShaderResourceView(4,s.map->GetGPUVirtualAddress());
            cmd->SetComputeRootShaderResourceView(12,table);
            cmd->SetComputeRootUnorderedAccessView(13,s.crumbs->GetGPUVirtualAddress());
            cmd->SetPipelineState(s.grow.Get());
            constexpr U most=65472;                 // groups in one go
            for(U first=0;first<U(s.moving.size());first+=most){
                const Batch b{std::min(most,U(s.moving.size())-first)};
                cmd->SetComputeRoot32BitConstants(2,4,&b,0);
                cmd->SetComputeRootShaderResourceView(5,list.gpuAddress+size_t(first)*4);
                cmd->Dispatch(b.count,1,1);
            }
            s.Turn(cmd,s.crumbs.Get(),writable,readable);
        }
    }
    if(s.ice.empty()||!groundBuffer)return ground;
    // The bed: the ground as it is now, and the ice on top of it.
    s.Turn(cmd,s.bed.Get(),readable,D3D12_RESOURCE_STATE_COPY_DEST);
    s.Turn(cmd,groundBuffer,resting,D3D12_RESOURCE_STATE_COPY_SOURCE);
    cmd->CopyBufferRegion(s.bed.Get(),0,groundBuffer,0,size_t(s.nx)*s.nz*4);
    s.Turn(cmd,groundBuffer,D3D12_RESOURCE_STATE_COPY_SOURCE,resting);
    s.Turn(cmd,s.bed.Get(),D3D12_RESOURCE_STATE_COPY_DEST,writable);
    auto list=UploadManager::AllocateTransient(s.ice.size()*4,256);
    if(list){
        std::memcpy(list.cpuAddress,s.ice.data(),s.ice.size()*4);
        const Batch b{U(s.ice.size()/2)};
        cmd->SetComputeRoot32BitConstants(2,4,&b,0);
        cmd->SetComputeRootShaderResourceView(3,ground);
        cmd->SetComputeRootShaderResourceView(4,s.map->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(5,list.gpuAddress);
        cmd->SetComputeRootUnorderedAccessView(9,s.bed->GetGPUVirtualAddress());
        cmd->SetPipelineState(s.raise.Get());
        cmd->Dispatch(b.count,1,1);
    }
    s.Turn(cmd,s.bed.Get(),writable,readable);
    return s.bed->GetGPUVirtualAddress();
}

namespace {
// The loose ice for the shaders: plates out of a sheet first, then lumps. How many plates.
U Loose(const Elements& e,std::vector<float>& list){
    U floes=0;
    list.clear();list.reserve(28*e.pieces.size());
    for(const bool plate:{true,false})for(const auto& b:e.pieces)if(b.floe==plate){
        floes+=plate?1u:0u;
        const auto& q=b.pose.rotation;
        list.insert(list.end(),{b.pose.com.x,b.pose.com.y,b.pose.com.z,b.soak,b.half.x,b.half.y,b.half.z,float(b.seed%997)*.73f,q.x,q.y,q.z,q.w,b.floe?b.fromX:b.neck,b.floe?b.fromZ:b.at,b.floe?b.turned:float(b.waist|(b.foot&7u)<<2),float(b.corners)+std::clamp(b.dirt,0.f,.99f),b.floe?b.runs:b.runs_,b.floe?b.slants:b.taper,b.floe?b.pores:b.film,b.rot});
        for(const auto& at:b.shape){
            const auto word=[](float v){return U(std::uint16_t(std::int16_t(std::lround(std::clamp(v*.5f,-1.f,1.f)*32767.f))));};
            const U both=word(at[0])|word(at[1])<<16;
            float bits;std::memcpy(&bits,&both,4);list.push_back(bits);
        }
    }
    return floes;
}
// Squares along each edge of the cube that a lump is made of.
U LumpSide(U lumps){return lumps<=160?9u:lumps<=400?6u:4u;}
}
bool ElementView::Shadow(const ShadowRenderContext& ctx,const Elements& e){
    if(!state_||!ctx.cmd||!ctx.lightViewProjection||e.pieces.empty())return true;
    auto& s=*state_;
    std::vector<float> list;
    const U floes=Loose(e,list),lumps=U(e.pieces.size())-floes;
    Constants c{};
    c.vp=*ctx.lightViewProjection;
    D3D12_GPU_VIRTUAL_ADDRESS constants=0;
    auto at=UploadManager::AllocateTransient(list.size()*4,256);
    if(!at||!s.Fixed(c,constants))return false;
    std::memcpy(at.cpuAddress,list.data(),list.size()*4);
    auto* cmd=ctx.cmd;
    cmd->OMSetRenderTargets(0,nullptr,FALSE,&ctx.depthDsv);
    cmd->SetGraphicsRootSignature(s.root.Get());
    cmd->SetGraphicsRootConstantBufferView(0,constants);
    cmd->SetGraphicsRootShaderResourceView(5,at.gpuAddress);
    cmd->SetPipelineState(s.draw[Cast].Get());
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    if(floes){
        const Batch b{0,0};
        cmd->SetGraphicsRoot32BitConstants(2,4,&b,0);cmd->DrawInstanced(288,floes,0,0);
    }
    if(lumps){
        const Batch b{floes,lumps<=400?5u:3u};
        cmd->SetGraphicsRoot32BitConstants(2,4,&b,0);cmd->DrawInstanced(36*b.kind*b.kind,lumps,0,0);
    }
    if(ctx.commandStateCache)ctx.commandStateCache->Reset();
    return true;
}
bool ElementView::Draw(bool before,const RenderFrameContext& ctx,const Elements& e,std::uint64_t ground,const Phys::GpuWater* water,ID3D12Resource* depth,unsigned width,unsigned height,float clock,D3D12PhaseTrace* timing){
    if(!state_||!ctx.camera||!ctx.projection||!ground)return true;
    auto& s=*state_;
    if(!s.painted)s.Paint(ctx.cmd);
    bool pulls=false;
    for(const auto& a:e.active)pulls|=a.pull>0;
    const bool grains=mix&&mix->Live()&&mix->Points();
    if(before?s.shown.empty()&&e.pieces.empty()&&e.faces.empty()&&e.spots.empty()&&!grains:s.ice.empty()&&s.slush.empty()&&e.drops.empty()&&e.arcs.empty()&&e.embers.empty()&&e.pieces.empty()&&!pulls)return true;
    if(timing)timing->Pass(before?"Elements":"Elements/Over");
    auto* cmd=ctx.cmd;
    auto* device=GetDirect3DDevice();
    Constants c{};
    XMStoreFloat4x4(&c.vp,ctx.camera->mViewMatrix**ctx.projection);
    XMMATRIX look=ctx.camera->mViewMatrix;look.r[3]=XMVectorSet(0,0,0,1);
    XMStoreFloat4x4(&c.back,XMMatrixInverse(nullptr,look**ctx.projection));
    XMFLOAT4X4 lens;XMStoreFloat4x4(&lens,*ctx.projection);
    c.eye[0]=ctx.cameraPosition.x;c.eye[1]=ctx.cameraPosition.y;c.eye[2]=ctx.cameraPosition.z;c.clock=clock;
    c.screen[0]=float(width);c.screen[1]=float(height);c.screen[2]=1.f/width;c.screen[3]=1.f/height;
    c.lens[0]=lens._43;c.lens[1]=lens._33;
    std::copy_n(body,4,c.body);
    const bool wet=water&&water->State();
    if(wet){c.field[0]=water->DepthField();c.field[1]=1u|water->UField()<<8|water->WField()<<16;c.field[2]=s.nx*s.nz;}
    D3D12_GPU_VIRTUAL_ADDRESS constants=0;
    if(!s.Fixed(c,constants))return false;
    const U slot=3*(GetD3D12RecordingCommandSlot()&3u)+(before?0u:1u);
    auto cpu=s.heap->GetCPUDescriptorHandleForHeapStart();cpu.ptr+=size_t(2*slot)*s.step;
    auto gpu=s.heap->GetGPUDescriptorHandleForHeapStart();gpu.ptr+=size_t(2*slot)*s.step;
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format=DXGI_FORMAT_R24_UNORM_X8_TYPELESS;srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;srv.Texture2D.MipLevels=1;
    device->CreateShaderResourceView(depth,&srv,cpu);
    cpu.ptr+=s.step;
    WriteShadowMapSrv(ctx.shadowMap,cpu);
    ID3D12DescriptorHeap* heaps[]={s.heap.Get()};
    cmd->SetDescriptorHeaps(1,heaps);
    cmd->SetGraphicsRootSignature(s.root.Get());
    cmd->SetGraphicsRootConstantBufferView(0,constants);
    cmd->SetGraphicsRootConstantBufferView(1,ctx.shadowFrameConstants);
    cmd->SetGraphicsRootShaderResourceView(3,ground);
    cmd->SetGraphicsRootShaderResourceView(4,s.map->GetGPUVirtualAddress());
    cmd->SetGraphicsRootShaderResourceView(6,wet?water->State():ground);
    cmd->SetGraphicsRootDescriptorTable(7,gpu);
    if(auto pages=UploadManager::AllocateTransient(std::max<size_t>(16,s.pageOf.size()*4),256)){
        std::memcpy(pages.cpuAddress,s.pageOf.data(),s.pageOf.size()*4);
        cmd->SetGraphicsRootShaderResourceView(11,s.crumbs?s.crumbs->GetGPUVirtualAddress():s.map->GetGPUVirtualAddress());
        cmd->SetGraphicsRootShaderResourceView(12,pages.gpuAddress);
    }else return false;
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const auto send=[&](const void* data,size_t bytes){
        auto at=UploadManager::AllocateTransient(std::max<size_t>(16,bytes),256);
        if(!at)return false;
        std::memcpy(at.cpuAddress,data,bytes);
        cmd->SetGraphicsRootShaderResourceView(5,at.gpuAddress);
        return true;
    };
    if(before&&(!s.shown.empty()||!e.faces.empty()||!e.spots.empty())){
        cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,nullptr);
        s.Turn(cmd,depth,D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_DEPTH_READ|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        if(s.soil)s.Turn(cmd,s.soil,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,readable);
        if(!s.shown.empty()){
            cmd->SetPipelineState(s.draw[Stain].Get());
            cmd->DrawInstanced(3,1,0,0);
        }
        if(!e.faces.empty()||!e.spots.empty()){
            std::vector<float> list;list.reserve(8*(e.faces.size()+e.spots.size()));
            for(const auto& f:e.faces)if(f.skin.celsius>300||f.soot>.03f||f.skin.cracked>.03f)
                list.insert(list.end(),{f.p.x,f.p.y,f.p.z,f.wood?-std::clamp(f.skin.celsius,1.f,900.f):f.skin.celsius,f.n.x,f.n.y,f.n.z,float(int(255*f.soot))+f.skin.cracked*.99f});
            // Where an ember came down: the length of the normal is the size of the mark.
            for(const auto& f:e.spots){
                const V n=f.n*std::min(1.f,(1.5f*f.r+.03f)/1.9f);
                list.insert(list.end(),{f.p.x,f.p.y,f.p.z,15+780*f.glow,n.x,n.y,n.z,254.f});
            }
            if(!list.empty()){
                // AI_NAV_CROWN_ELEMENTS_CHAR. Four hundred of them lie over each other ten
                // deep, and each worked out its own cracks: 7 of the 17 ms of a house on
                // fire. Now they only add up how black and how hot a place is, and the
                // cracks are worked out once for a pixel, however many there are.
                if(!s.Pictures(width,height)||!send(list.data(),list.size()*4))return false;
                const XMMATRIX all=XMLoadFloat4x4(&c.vp);
                const D3D12_RECT whole{0,0,LONG(width),LONG(height)};
                D3D12_RECT part=whole;
                float lo[2]={1,1},hi[2]={-1,-1};bool near_=false;
                for(size_t k=0;k<list.size()&&!near_;k+=8){
                    XMFLOAT4 q;XMStoreFloat4(&q,XMVector4Transform(XMVectorSet(list[k],list[k+1],list[k+2],1),all));
                    constexpr float reach=3.3f;                     // the corner of the box of 1.9
                    near_=q.w<reach+.2f;
                    const float x=reach*std::fabs(lens._11)/std::max(.2f,q.w-reach),y=reach*std::fabs(lens._22)/std::max(.2f,q.w-reach);
                    lo[0]=std::min(lo[0],q.x/q.w-x);hi[0]=std::max(hi[0],q.x/q.w+x);lo[1]=std::min(lo[1],q.y/q.w-y);hi[1]=std::max(hi[1],q.y/q.w+y);
                }
                if(!near_){
                    part.left=std::max<LONG>(0,LONG((lo[0]*.5f+.5f)*width));part.right=std::min<LONG>(whole.right,LONG((hi[0]*.5f+.5f)*width)+1);
                    part.top=std::max<LONG>(0,LONG((.5f-hi[1]*.5f)*height));part.bottom=std::min<LONG>(whole.bottom,LONG((.5f-lo[1]*.5f)*height)+1);
                }
                if(part.left<part.right&&part.top<part.bottom){
                    const D3D12_CPU_DESCRIPTOR_HANDLE sums{s.targets->GetCPUDescriptorHandleForHeapStart().ptr+size_t(2)*device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV)};
                    constexpr float zero[4]{};
                    s.Turn(cmd,s.picture[2].Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
                    cmd->ClearRenderTargetView(sums,zero,1,&part);
                    cmd->OMSetRenderTargets(1,&sums,FALSE,nullptr);
                    cmd->RSSetScissorRects(1,&part);
                    cmd->SetPipelineState(s.draw[Glow].Get());
                    cmd->DrawInstanced(36,U(list.size()/8),0,0);
                    s.Turn(cmd,s.picture[2].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                    cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,nullptr);
                    cmd->SetGraphicsRootDescriptorTable(10,{s.heap->GetGPUDescriptorHandleForHeapStart().ptr+size_t(frames+4*s.table)*s.step});
                    cmd->SetPipelineState(s.draw[Char].Get());
                    cmd->DrawInstanced(3,1,0,0);
                    cmd->RSSetScissorRects(1,&whole);
                }
            }
        }
        if(s.soil)s.Turn(cmd,s.soil,readable,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        s.Turn(cmd,depth,D3D12_RESOURCE_STATE_DEPTH_READ|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_DEPTH_WRITE);
    }
    cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,&ctx.depthDsv);
    if(before&&grains){
        if(!s.Pictures(width,height))return false;
        // Only where the box is on the screen.
        const D3D12_RECT whole{0,0,LONG(width),LONG(height)};
        D3D12_RECT part=whole;
        {
            const float* o=mix->Corner();
            const XMMATRIX all=XMLoadFloat4x4(&c.vp);
            float lo[2]={1,1},hi[2]={-1,-1};bool near_=false;
            for(int k=0;k<8;++k){
                using M=Phys::GpuMix;
                XMFLOAT4 q;XMStoreFloat4(&q,XMVector4Transform(XMVectorSet(o[0]+(k&1)*M::kX*M::kCell,o[1]+(k>>1&1)*M::kY*M::kCell,o[2]+(k>>2)*M::kZ*M::kCell,1),all));
                if(q.w<.2f){near_=true;break;}
                lo[0]=std::min(lo[0],q.x/q.w);hi[0]=std::max(hi[0],q.x/q.w);lo[1]=std::min(lo[1],q.y/q.w);hi[1]=std::max(hi[1],q.y/q.w);
            }
            if(!near_){
                part.left=std::max<LONG>(0,LONG((lo[0]*.5f+.5f)*width)-24);part.right=std::min<LONG>(whole.right,LONG((hi[0]*.5f+.5f)*width)+24);
                part.top=std::max<LONG>(0,LONG((.5f-hi[1]*.5f)*height)-24);part.bottom=std::min<LONG>(whole.bottom,LONG((.5f-lo[1]*.5f)*height)+24);
            }
        }
        if(part.left<part.right&&part.top<part.bottom){
            constexpr auto shown=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,painted=D3D12_RESOURCE_STATE_RENDER_TARGET;
            const auto rtv=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
            const auto target=[&](U k){return D3D12_CPU_DESCRIPTOR_HANDLE{s.targets->GetCPUDescriptorHandleForHeapStart().ptr+size_t(k)*rtv};};
            const auto read=[&](U k){cmd->SetGraphicsRootDescriptorTable(10,{s.heap->GetGPUDescriptorHandleForHeapStart().ptr+size_t(frames+4*(s.table+k))*s.step});};
            constexpr float zero[4]={};
            cmd->RSSetScissorRects(1,&part);
            s.Turn(cmd,mix->PointBuffer(),writable,readable);
            cmd->SetGraphicsRootShaderResourceView(5,mix->Points());
            const auto even=[&](U from,Cover how){
                s.Turn(cmd,s.picture[from].Get(),painted,shown);
                s.Turn(cmd,s.picture[from^1].Get(),shown,painted);
                const auto to=target(from^1);
                cmd->OMSetRenderTargets(1,&to,FALSE,nullptr);
                read(from);
                cmd->SetPipelineState(s.cover[how].Get());cmd->DrawInstanced(3,1,0,0);
            };
            s.Turn(cmd,s.picture[0].Get(),shown,painted);
            auto to=target(0);
            cmd->ClearRenderTargetView(to,zero,1,&part);
            cmd->OMSetRenderTargets(1,&to,FALSE,nullptr);
            cmd->SetPipelineState(s.cover[Beads].Get());cmd->DrawInstanced(6,mix->Count(),0,0);
            s.Turn(cmd,s.picture[0].Get(),painted,shown);
            read(0);
            for(U k=2;k<pictures;++k){s.Turn(cmd,s.picture[k].Get(),shown,painted);cmd->ClearRenderTargetView(target(k),zero,1,&part);}
            const D3D12_CPU_DESCRIPTOR_HANDLE coats[3]={target(2),target(3),target(4)};
            cmd->OMSetRenderTargets(3,coats,FALSE,nullptr);
            cmd->SetPipelineState(s.cover[Coats].Get());cmd->DrawInstanced(6,mix->Count(),0,0);
            for(U k=2;k<pictures;++k)s.Turn(cmd,s.picture[k].Get(),painted,shown);
            s.Turn(cmd,mix->PointBuffer(),readable,writable);
            s.Turn(cmd,s.picture[0].Get(),shown,painted);
            for(U again=0;again<2;++again){
                const Batch b{0,again};
                cmd->SetGraphicsRoot32BitConstants(2,4,&b,0);
                even(0,EvenX);even(1,EvenY);
            }
            s.Turn(cmd,s.picture[0].Get(),painted,shown);
            read(0);
            constexpr auto seen=D3D12_RESOURCE_STATE_DEPTH_READ|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            // Each over the picture by the depth that is there, and then into it.
            for(const auto [how,then]:{std::pair{Body,BodyDepth},std::pair{Veil,VeilDepth}}){
                cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,nullptr);
                s.Turn(cmd,depth,D3D12_RESOURCE_STATE_DEPTH_WRITE,seen);
                cmd->SetPipelineState(s.cover[how].Get());cmd->DrawInstanced(3,1,0,0);
                s.Turn(cmd,depth,seen,D3D12_RESOURCE_STATE_DEPTH_WRITE);
                cmd->OMSetRenderTargets(0,nullptr,FALSE,&ctx.depthDsv);
                cmd->SetPipelineState(s.cover[then].Get());cmd->DrawInstanced(3,1,0,0);
            }
            cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,&ctx.depthDsv);
            cmd->RSSetScissorRects(1,&whole);
        }
    }
    if(before&&!e.pieces.empty()){
        std::vector<float> list;
        const U floes=Loose(e,list),lumps=U(e.pieces.size())-floes;
        if(!send(list.data(),list.size()*4))return false;
        cmd->SetGraphicsRootDescriptorTable(14,{s.heap->GetGPUDescriptorHandleForHeapStart().ptr+size_t(glassAt)*s.step});
        if(floes){
            cmd->SetPipelineState(s.draw[Block].Get());
            cmd->DrawInstanced(288,floes,0,0);    // eight sides of three parts, two faces
        }
        if(lumps){
            const Batch b{floes,LumpSide(lumps)};
            cmd->SetGraphicsRoot32BitConstants(2,4,&b,0);
            cmd->SetPipelineState(s.draw[Lump].Get());
            cmd->DrawInstanced(36*b.kind*b.kind,lumps,0,0);
        }
    }
    if(!s.ice.empty()&&s.crumbs){
        // Tiles that can be seen, with fewer points the further away. The nearest
        // first, so that what is behind is not lit for nothing.
        struct Seen{float far_;U x,z;};
        std::vector<Seen> near_[4];
        const float wide=s.pitch*Elements::side;
        const auto away=[&](U x,U z){
            const float x0=s.lower[0]+wide*float(int(x))-.5f*s.pitch,z0=s.lower[2]+wide*float(int(z))-.5f*s.pitch;
            return std::hypot(std::max({0.f,x0-c.eye[0],c.eye[0]-x0-wide}),std::max({0.f,z0-c.eye[2],c.eye[2]-z0-wide}));
        };
        const auto step_=[](float far_){return far_<40?0u:far_<100?1u:far_<240?2u:3u;};
        for(size_t k=0;k<s.drawn.size();k+=3){
            if(!(s.drawn[k+2]&(before?1u:2u)))continue;
            const float x0=s.lower[0]+wide*s.drawn[k]-.5f*s.pitch,z0=s.lower[2]+wide*s.drawn[k+1]-.5f*s.pitch;
            U out=63;
            for(U corner=0;corner<8&&out;++corner){
                const XMFLOAT4 at{x0+(corner&1?wide:0),c.eye[1]+(corner&2?150.f:-300.f),z0+(corner&4?wide:0),1};
                XMFLOAT4 q;XMStoreFloat4(&q,XMVector4Transform(XMLoadFloat4(&at),XMLoadFloat4x4(&c.vp)));
                out&=U(q.x<-q.w)|U(q.x>q.w)<<1|U(q.y<-q.w)<<2|U(q.y>q.w)<<3|U(q.w<0)<<4;
            }
            if(out)continue;
            const float far_=away(s.drawn[k],s.drawn[k+1]);
            near_[step_(far_)].push_back({far_,s.drawn[k],s.drawn[k+1]});
        }
        if(timing&&before)timing->Pass("Elements/Ice");
        cmd->SetPipelineState(s.draw[Ice].Get());
        cmd->SetGraphicsRootDescriptorTable(14,{s.heap->GetGPUDescriptorHandleForHeapStart().ptr+size_t(glassAt)*s.step});
        const D3D12_INDEX_BUFFER_VIEW mesh{s.mesh->GetGPUVirtualAddress(),2*State::Before(4),DXGI_FORMAT_R16_UINT};
        cmd->IASetIndexBuffer(&mesh);
        for(U k=0;k<4;++k)if(!near_[k].empty()){
            std::sort(near_[k].begin(),near_[k].end(),[](const Seen& a,const Seen& b){return a.far_<b.far_;});
            std::vector<U> list;list.reserve(3*near_[k].size());
            for(const auto& t:near_[k]){
                const auto beside=[&](U x,U z){return 1u<<step_(away(x,z));};
                list.insert(list.end(),{t.x,t.z,beside(t.x-1,t.z)|beside(t.x+1,t.z)<<8|beside(t.x,t.z-1)<<16|beside(t.x,t.z+1)<<24});
            }
            if(!send(list.data(),list.size()*4))return false;
            const U lids=128u>>k;
            const Batch b{U(near_[k].size()),(before?1u:0u)|(1u<<k)<<8};
            cmd->SetGraphicsRoot32BitConstants(2,4,&b,0);
            cmd->DrawIndexedInstanced(6*lids*lids,U(near_[k].size()),State::Before(k),0,0);
        }
    }
    if(!before&&!s.slush.empty()){
        // Crystals on running water (AI_NAV_CROWN_ELEMENTS_SLUSH).
        if(!send(s.slush.data(),s.slush.size()*4))return false;
        const Batch b{U(s.slush.size()/2)};
        cmd->SetGraphicsRoot32BitConstants(2,4,&b,0);
        cmd->SetPipelineState(s.draw[Slush].Get());
        cmd->DrawInstanced(6*32*32,U(s.slush.size()/2),0,0);
    }
    if(!before&&std::any_of(e.pieces.begin(),e.pieces.end(),[](const auto& b){return !b.floe&&b.runs_>.002f;})){
        // The water that runs from the lumps (AI_NAV_CROWN_ELEMENTS_CHUNKS).
        std::vector<float> list;
        const U floes=Loose(e,list),lumps=U(e.pieces.size())-floes;
        if(!send(list.data(),list.size()*4))return false;
        const Batch b{floes,lumps<=160?14u:lumps<=400?7u:3u};
        cmd->SetGraphicsRoot32BitConstants(2,4,&b,0);
        cmd->SetPipelineState(s.draw[Drip].Get());
        cmd->DrawInstanced(48*b.kind,lumps,0,0);
    }
    if(!before&&!e.drops.empty()){
        std::vector<float> list;list.reserve(8*e.drops.size());
        for(const auto& d:e.drops)list.insert(list.end(),{d.p.x,d.p.y,d.p.z,d.down?-1.f:d.cube,d.v.x,d.v.y,d.v.z,d.frozen});
        if(!send(list.data(),list.size()*4))return false;
        cmd->SetPipelineState(s.draw[Fall].Get());
        cmd->DrawInstanced(6,U(10*e.drops.size()),0,0);
    }
    if(!before&&(!e.arcs.empty()||!e.embers.empty()||pulls)){
        std::vector<float> list;list.reserve(8*(e.arcs.size()+e.embers.size()+260));
        // Embers: the way that each went in the time that a shutter is open.
        for(const auto& a:e.embers){
            const float size=a.size*std::sqrt(std::max(.05f,a.left)),glows=std::clamp((a.celsius-250)/630,0.f,1.f)*(a.down?.55f:1.f);
            const V back=a.p-a.v*.016f-V{0,a.down?.6f*size:0.f,0};
            list.insert(list.end(),{back.x,back.y,back.z,.35f*size,a.p.x,a.p.y+(a.down?.6f*size:0.f),a.p.z,4+glows*std::min(1.f,4*a.left)});
        }
        // Dust that runs into a pull, by number and time only: in from the rim
        // along a spiral, faster as it gets nearer.
        for(const auto& a:e.active)if(a.pull>0)for(U k=0;k<260;++k){
            const auto roll=[&](U n){U h=(k*2654435761u)^(n*974634777u);h^=h>>15;h*=2246822519u;h^=h>>13;return float(h&0xffffff)*(1.f/16777216.f);};
            const float life=.8f+.7f*roll(1),t=clock/life+roll(2),u=t-std::floor(t);
            const U turn=U(std::floor(t));
            const auto at=[&](float v){
                const float r=a.radius*(1.05f-.80f*v*v),high=.75f*(2*roll(3)-1)*(1-.5f*v);
                const float angle=6.2831853f*(roll(4)+.618f*float(turn%64u))+3.4f*v*v+.8f*v;
                const float flat=std::sqrt(std::max(.05f,1-high*high));
                return a.at+V{r*flat*std::cos(angle),r*high,r*flat*std::sin(angle)};
            };
            const V p=at(u),q=at(std::max(0.f,u-.075f));
            const float bright=std::min(1.f,5*u)*std::min(1.f,6*(1-u))*std::min(1.f,3*a.age)*(.35f+.65f*roll(5));
            list.insert(list.end(),{q.x,q.y,q.z,.0032f*std::sqrt(a.radius)*(1+roll(6)),p.x,p.y,p.z,2+bright});
        }
        for(const auto& a:e.arcs)list.insert(list.end(),{a.a.x,a.a.y,a.a.z,a.width,a.b.x,a.b.y,a.b.z,std::min(1.f,a.age/a.life)+(a.beam?8.f:0.f)});
        if(!send(list.data(),list.size()*4))return false;
        cmd->SetPipelineState(s.draw[Arcs].Get());
        cmd->DrawInstanced(6,U(list.size()/8),0,0);
    }
    if(ctx.commandStateCache)ctx.commandStateCache->Reset();
    return true;
}
bool ElementView::Heat(const RenderFrameContext& ctx,std::uint64_t ground,const Phys::GpuWater* water,ID3D12Resource* depth,unsigned width,unsigned height){
    if(!state_||!ctx.camera||!ctx.projection||!ground)return true;
    auto& s=*state_;
    auto* cmd=ctx.cmd;
    Constants c{};
    XMMATRIX look=ctx.camera->mViewMatrix;look.r[3]=XMVectorSet(0,0,0,1);
    XMStoreFloat4x4(&c.back,XMMatrixInverse(nullptr,look**ctx.projection));
    c.eye[0]=ctx.cameraPosition.x;c.eye[1]=ctx.cameraPosition.y;c.eye[2]=ctx.cameraPosition.z;
    c.screen[0]=float(width);c.screen[1]=float(height);
    const bool wet=water&&water->State();
    if(wet){c.field[0]=water->DepthField();c.field[1]=1u|water->UField()<<8|water->WField()<<16;c.field[2]=s.nx*s.nz;}
    D3D12_GPU_VIRTUAL_ADDRESS constants=0;
    if(!s.Fixed(c,constants))return false;
    const U slot=3*(GetD3D12RecordingCommandSlot()&3u)+2u;
    auto cpu=s.heap->GetCPUDescriptorHandleForHeapStart();cpu.ptr+=size_t(2*slot)*s.step;
    auto gpu=s.heap->GetGPUDescriptorHandleForHeapStart();gpu.ptr+=size_t(2*slot)*s.step;
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format=DXGI_FORMAT_R24_UNORM_X8_TYPELESS;srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;srv.Texture2D.MipLevels=1;
    GetDirect3DDevice()->CreateShaderResourceView(depth,&srv,cpu);
    cpu.ptr+=s.step;
    WriteShadowMapSrv(ctx.shadowMap,cpu);
    ID3D12DescriptorHeap* heaps[]={s.heap.Get()};
    cmd->SetDescriptorHeaps(1,heaps);
    cmd->SetGraphicsRootSignature(s.root.Get());
    cmd->SetGraphicsRootConstantBufferView(0,constants);
    cmd->SetGraphicsRootConstantBufferView(1,ctx.shadowFrameConstants);
    cmd->SetGraphicsRootShaderResourceView(3,ground);
    cmd->SetGraphicsRootShaderResourceView(4,s.map->GetGPUVirtualAddress());
    cmd->SetGraphicsRootShaderResourceView(6,wet?water->State():ground);
    cmd->SetGraphicsRootDescriptorTable(7,gpu);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,nullptr);
    constexpr auto seen=D3D12_RESOURCE_STATE_DEPTH_READ|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    s.Turn(cmd,depth,D3D12_RESOURCE_STATE_DEPTH_WRITE,seen);
    if(s.soil)s.Turn(cmd,s.soil,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,readable);
    cmd->SetPipelineState(s.draw[Warmth].Get());
    cmd->DrawInstanced(3,1,0,0);
    if(s.soil)s.Turn(cmd,s.soil,readable,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    s.Turn(cmd,depth,seen,D3D12_RESOURCE_STATE_DEPTH_WRITE);
    cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,&ctx.depthDsv);
    if(ctx.commandStateCache)ctx.commandStateCache->Reset();
    return true;
}
} // namespace CrownCity
