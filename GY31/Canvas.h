#pragma once
#include "Image.h"
#include "City.h"
#include "Models.h"
#include "Playback.h"
#include "Company.h"
#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#ifdef GY31_FILM
#include "Film.h"
#endif
#pragma comment(lib,"d3d12.lib")
#pragma comment(lib,"dxgi.lib")
#pragma comment(lib,"d3dcompiler.lib")
#pragma comment(lib,"ole32.lib")

namespace isekai::dawn {
using Buffer = ComPtr<ID3D12Resource>;
using Pipeline = ComPtr<ID3D12PipelineState>;
constexpr UINT SmokeQuads=256, WindQuads=768;
constexpr UINT ShotQuads=4, ClashQuads=20, NovaQuads=44, ScarQuads=3;
constexpr UINT Flight=2;
constexpr UINT ShadowWidth=3072;
constexpr DXGI_FORMAT OutputFormat=DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr DXGI_FORMAT LightFormat=DXGI_FORMAT_R16G16B16A16_FLOAT;
struct Mesh {
    Buffer vertices,indices;
    D3D12_VERTEX_BUFFER_VIEW vb{};
    D3D12_INDEX_BUFFER_VIEW ib{};
    UINT count{};
    void bind(ID3D12GraphicsCommandList* cmd)const{
        cmd->IASetVertexBuffers(0,1,&vb);
        cmd->IASetIndexBuffer(&ib);
    }
};
struct ArenaFrame {
    ComPtr<ID3D12CommandAllocator> allocator;
    Buffer target, constants;
    Buffer parts, effects;
    uint64_t ticket=0;
};
class Canvas {
    ComPtr<IDXGISwapChain3> swap;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    ComPtr<ID3D12Fence> fence;
    uint64_t sync=0;
    ComPtr<ID3D12RootSignature> signature;
    ComPtr<ID3D12DescriptorHeap> rt,ds,srv;
    ComPtr<IDXGIFactory4> factory;
    UINT width=0,height=0;
    ArenaFrame frame[Flight];
    Buffer color,depth,shadow;
    std::vector<Buffer> images,staging;
    Mesh terrain,troops,rampart,guard;
    Scenery scenery;
    Company company;
    Mesh principals;
    Pipeline castLight,castShade;
    Buffer weights;
    Pipeline heaven,ground,army,shade[2],magic,finish;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu(ID3D12DescriptorHeap* h,UINT n=0)const{
        auto p=h->GetCPUDescriptorHandleForHeapStart();
        p.ptr+=n*device->GetDescriptorHandleIncrementSize(h->GetDesc().Type);return p;
    }
    D3D12_GPU_DESCRIPTOR_HANDLE gpu(UINT n=0)const{
        auto p=srv->GetGPUDescriptorHandleForHeapStart();
        p.ptr+=n*device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);return p;
    }
    void descriptors(ComPtr<ID3D12DescriptorHeap>& heap,D3D12_DESCRIPTOR_HEAP_TYPE kind,UINT count){
        D3D12_DESCRIPTOR_HEAP_DESC desc{kind,count,kind==D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV?
            D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE:D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
        check(device->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&heap)),"Heap");
    }
    Buffer resource(D3D12_RESOURCE_DESC d,D3D12_RESOURCE_STATES state,
                    const D3D12_CLEAR_VALUE* clear=nullptr,bool upload=false){
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type=upload?D3D12_HEAP_TYPE_UPLOAD:D3D12_HEAP_TYPE_DEFAULT;
        hp.CreationNodeMask=hp.VisibleNodeMask=1;
        Buffer out;
        check(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,state,clear,
            IID_PPV_ARGS(&out)),"Graphics memory");
        return out;
    }
    Buffer buffer(UINT bytes,bool upload=true){
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        d.SampleDesc.Count=d.Height=1;d.DepthOrArraySize=d.MipLevels=1;
        d.Width=bytes;
        return resource(d,upload?D3D12_RESOURCE_STATE_GENERIC_READ:D3D12_RESOURCE_STATE_COPY_DEST,nullptr,upload);
    }
    static void fill(Buffer& dst,const void* bytes,size_t count){
        if(count>dst->GetDesc().Width)throw std::runtime_error("Stage buffer exceeded");
        D3D12_RANGE range{};void* ptr=nullptr;
        check(dst->Map(0,&range,&ptr),"Map");
        memcpy(ptr,bytes,count);
        dst->Unmap(0,nullptr);
    }
    void transition(ID3D12Resource* r,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after){
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,before,after};
        cmd->ResourceBarrier(1,&b);
    }
    void mesh(Mesh& m,const Geometry& g,bool dynamic=false){
        UINT bv=UINT(g.vertices.size()*sizeof(Vertex)),bi=UINT(g.indices.size()*sizeof(Index));
        auto part=[&](Buffer& dest,UINT bytes,const void* input,D3D12_RESOURCE_STATES state){
            if(dynamic){
                if(!dest||dest->GetDesc().Width<bytes)dest=buffer(bytes);
                fill(dest,input,bytes);return;
            }
            auto& src=staging.emplace_back(buffer(bytes));
            fill(src,input,bytes);dest=buffer(bytes,false);
            cmd->CopyBufferRegion(dest.Get(),0,src.Get(),0,bytes);
            transition(dest.Get(),D3D12_RESOURCE_STATE_COPY_DEST,state);
        };
        part(m.vertices,bv,g.vertices.data(),D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
        part(m.indices,bi,g.indices.data(),D3D12_RESOURCE_STATE_INDEX_BUFFER);
        m.vb={m.vertices->GetGPUVirtualAddress(),bv,sizeof(Vertex)};
        m.ib={m.indices->GetGPUVirtualAddress(),bi,DXGI_FORMAT_R32_UINT};
        m.count=UINT(g.indices.size());
    }
    static D3D12_RESOURCE_DESC image(UINT w,UINT h,DXGI_FORMAT fmt,D3D12_RESOURCE_FLAGS flags){
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Format=fmt;desc.Flags=flags;desc.Width=w;desc.Height=h;
        desc.DepthOrArraySize=desc.MipLevels=1;desc.SampleDesc.Count=1;
        return desc;
    }
    void view(const Buffer& b,UINT index,DXGI_FORMAT fmt){
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};
        d.Format=fmt;d.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.Texture2D.MipLevels=1;
        device->CreateShaderResourceView(b.Get(),&d,cpu(srv.Get(),index));
    }
    void texture(const PixelMap& im,bool gamma=true){
        const auto fmt=gamma?DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:OutputFormat;
        auto d=image(im.w,im.h,fmt,D3D12_RESOURCE_FLAG_NONE);
        auto dest=resource(d,D3D12_RESOURCE_STATE_COPY_DEST);
        UINT pitch=(im.w*4+255)&~255u;
        auto& src=staging.emplace_back(buffer(pitch*im.h));
        D3D12_RANGE range{};void* mapped=nullptr;
        check(src->Map(0,&range,&mapped),"Image map");
        for(UINT row=0;row<im.h;row++)
            memcpy(static_cast<BYTE*>(mapped)+pitch*row,im.rgba.data()+im.w*row,im.w*4);
        src->Unmap(0,nullptr);
        D3D12_TEXTURE_COPY_LOCATION to{},from{};
        to.pResource=dest.Get();
        from.pResource=src.Get();from.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        from.PlacedFootprint.Footprint={fmt,im.w,im.h,1,pitch};
        cmd->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        transition(dest.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        view(dest,2+UINT(images.size()),fmt);
        images.push_back(dest);
    }
    Buffer zbuffer(UINT w,UINT h,UINT index) {
        D3D12_CLEAR_VALUE clear{};
        clear.Format=DXGI_FORMAT_D32_FLOAT;clear.DepthStencil.Depth=1;
        auto d=image(w,h,DXGI_FORMAT_R32_TYPELESS,D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
        auto z=resource(d,D3D12_RESOURCE_STATE_DEPTH_WRITE,&clear);
        D3D12_DEPTH_STENCIL_VIEW_DESC v{};
        v.Format=clear.Format;v.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;
        device->CreateDepthStencilView(z.Get(),&v,cpu(ds.Get(),index));
        return z;
    }
    void targets(){
        for(UINT i=0;i<Flight;i++){
            check(swap->GetBuffer(i,IID_PPV_ARGS(&frame[i].target)),"Backbuffer");
            device->CreateRenderTargetView(frame[i].target.Get(),nullptr,cpu(rt.Get(),i));
        }
        depth=zbuffer(width,height,0);
        auto d=image(width,height,LightFormat,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        color=resource(d,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        device->CreateRenderTargetView(color.Get(),nullptr,cpu(rt.Get(),Flight));
        view(color,1,LightFormat);
    }
    uint64_t flush(){
        check(cmd->Close(),"Close");
        ID3D12CommandList* lists[]={cmd.Get()};
        queue->ExecuteCommandLists(1,lists);
        check(queue->Signal(fence.Get(),++sync),"Submit");
        return sync;
    }
    void awaitGpu(uint64_t ticket){
        if(fence->GetCompletedValue()<ticket)check(fence->SetEventOnCompletion(ticket,nullptr),"GPU fence");
    }
    void root(){
        // Slot 0 = palette and lens. Three independent textures permit a
        // temporary HDR target without ever sampling the active render target.
        D3D12_ROOT_PARAMETER p[8]{};
        for(UINT i=4;i<6;++i){
            p[i].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
            p[i].Descriptor={i-1,0};
            p[i].ShaderVisibility=D3D12_SHADER_VISIBILITY_VERTEX;
        }
        D3D12_DESCRIPTOR_RANGE table[3]{};
        p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
        for(UINT i=0;i<3;i++){
            table[i]={D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,i,0,0};
            p[i+1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            p[i+1].DescriptorTable={1,&table[i]};
            p[i+1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        }
        D3D12_DESCRIPTOR_RANGE dyes{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,8,5,0,0};
        p[6].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p[6].DescriptorTable={1,&dyes};
        p[6].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        p[7].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
        p[7].Descriptor={13,0};
        p[7].ShaderVisibility=D3D12_SHADER_VISIBILITY_VERTEX;
        D3D12_STATIC_SAMPLER_DESC s[2]{};
        for(UINT i=0;i<2;i++){
            s[i].Filter=i?D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT:D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            s[i].AddressU=s[i].AddressV=s[i].AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            s[i].ComparisonFunc=D3D12_COMPARISON_FUNC_LESS_EQUAL;
            s[i].MaxLOD=D3D12_FLOAT32_MAX;s[i].ShaderRegister=i;
            s[i].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        }
        D3D12_ROOT_SIGNATURE_DESC d{8,p,2,s,D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        ComPtr<ID3DBlob> blob,error;
        check(D3D12SerializeRootSignature(&d,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error),"Root layout");
        check(device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&signature)),"Root signature");
    }
    enum class Layer { Solid, Shadow, Sky, Flame, Ui };
    Pipeline pass(const fs::path& path,const char* vs,const char* ps,Layer layer) {
        const bool sunPass=layer==Layer::Shadow, ui=layer==Layer::Ui;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature=signature.Get();
        auto program=[&](const char* name,const char* type){
            ComPtr<ID3DBlob> blob,error;
            const std::string partition[]={std::to_string(SmokeQuads),std::to_string(ShotQuads),
                std::to_string(ClashQuads),std::to_string(NovaQuads),std::to_string(ScarQuads)};
            const D3D_SHADER_MACRO definitions[]={{"LIGHT_VIEW",sunPass?"1":"0"},
                {"SMOKE_N",partition[0].c_str()},{"SHOT_N",partition[1].c_str()},
                {"CLASH_N",partition[2].c_str()},{"NOVA_N",partition[3].c_str()},
                {"SCAR_N",partition[4].c_str()},{nullptr,nullptr}};
            HRESULT hr=D3DCompileFromFile(path.c_str(),definitions,D3D_COMPILE_STANDARD_FILE_INCLUDE,
                name,type,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&error);
            if(FAILED(hr)&&error)throw std::runtime_error(static_cast<char*>(error->GetBufferPointer()));
            check(hr,name);
            return blob;
        };
        auto vertex=program(vs,"vs_5_1");
        p.VS={vertex->GetBufferPointer(),vertex->GetBufferSize()};
        ComPtr<ID3DBlob> pixel;
        if(ps){
            pixel=program(ps,"ps_5_1");
            p.PS={pixel->GetBufferPointer(),pixel->GetBufferSize()};
        }
        D3D12_INPUT_ELEMENT_DESC layout[]={
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,pos)},
            {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,normal)},
            {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,offsetof(Vertex,uv)},
            {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,offsetof(Vertex,color)},
            {"TEXCOORD",1,DXGI_FORMAT_R32G32B32A32_FLOAT,0,offsetof(Vertex,extra)}
        };
        if(layer==Layer::Solid||sunPass)p.InputLayout={layout,UINT(std::size(layout))};
        p.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.SampleDesc.Count=1;p.SampleMask=UINT_MAX;
        p.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        p.RasterizerState.DepthClipEnable=TRUE;
        if(sunPass){
            p.RasterizerState.DepthBias=750;
            p.RasterizerState.SlopeScaledDepthBias=1.4f;
        }
        auto& z=p.DepthStencilState;
        z.DepthEnable=layer!=Layer::Sky&&!ui;
        z.DepthWriteMask=layer==Layer::Flame?D3D12_DEPTH_WRITE_MASK_ZERO:D3D12_DEPTH_WRITE_MASK_ALL;
        z.DepthFunc=D3D12_COMPARISON_FUNC_LESS_EQUAL;
        p.DSVFormat=z.DepthEnable?DXGI_FORMAT_D32_FLOAT:DXGI_FORMAT_UNKNOWN;
        if(!sunPass){
            p.NumRenderTargets=1;
            p.RTVFormats[0]=ui?OutputFormat:LightFormat;
            auto& b=p.BlendState.RenderTarget[0];
            b.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
            b.BlendEnable=layer==Layer::Flame;
            b.SrcBlend=b.SrcBlendAlpha=D3D12_BLEND_ONE;
            b.DestBlend=b.DestBlendAlpha=D3D12_BLEND_INV_SRC_ALPHA;
            b.BlendOp=b.BlendOpAlpha=D3D12_BLEND_OP_ADD;
        }
        Pipeline result;
        check(device->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&result)),vs);
        return result;
    }
    void setArea(UINT w,UINT h){
        D3D12_VIEWPORT vp{0,0,float(w),float(h),0,1};
        D3D12_RECT clip{0,0,LONG(w),LONG(h)};
        cmd->RSSetViewports(1,&vp);cmd->RSSetScissorRects(1,&clip);
    }
    void geometry(ArenaFrame& slot,const ArmyFrame& batch,bool light,bool city,float t){
        auto draw=[&](Mesh& m,Pipeline& pipe,UINT count){
            cmd->SetPipelineState(pipe.Get());m.bind(cmd.Get());
            cmd->DrawIndexedInstanced(m.count,count,0,0,0);
        };
        draw(city?rampart:terrain,light?shade[0]:ground,1);
        if(t>=0){
            cmd->SetPipelineState((light?castShade:castLight).Get());
            principals.bind(cmd.Get());
            auto show=[&](const CueInfo& q){cmd->DrawIndexedInstanced(q.count,1,q.first,0,0);};
            // The receiver and Nia's lodged mark share the pair's index range.
            // Submit it in both passes, including the caster's reverse angle.
            show(company.pair.take);
            if((t>=5.33f&&t<8.55f)||t>=10.34f)show(company.cast.take);
            return;
        }
        cmd->SetPipelineState((light?shade[1]:army).Get());
        (city?guard:troops).bind(cmd.Get());
        for(const auto& group:batch.groups)if(group.count) {
            cmd->SetGraphicsRootShaderResourceView(4,slot.parts->GetGPUVirtualAddress()+group.base*sizeof(Instance));
            cmd->DrawIndexedInstanced(group.length,group.count,group.start,0,0);
        }
    }
public:
    ~Canvas() {
        if(queue && fence && SUCCEEDED(queue->Signal(fence.Get(),++sync)))
            fence->SetEventOnCompletion(sync,nullptr);
    }
    void init(HWND window,UINT w,UINT h,Playback& battle,Playback& siege,const fs::path& programs,const PixelMap& imprint){
        width=w;height=h;
        check(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"DXGI");
        check(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)),"Direct3D 12");
        D3D12_COMMAND_QUEUE_DESC q{};
        check(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)),"Direct queue");
        check(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"Fence");
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width=w;sd.Height=h;sd.Format=OutputFormat;
        sd.BufferCount=Flight;sd.SampleDesc.Count=1;
        sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
        ComPtr<IDXGISwapChain1> out;
        check(factory->CreateSwapChainForHwnd(queue.Get(),window,&sd,nullptr,nullptr,&out),"Title surface");
        check(out.As(&swap),"Swap chain");
        factory->MakeWindowAssociation(window,DXGI_MWA_NO_ALT_ENTER);
        for(auto& slot:frame){
            check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&slot.allocator)),"Frame");
            slot.constants=buffer((sizeof(Frame)+255)&~255u);
        }
        check(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,frame[0].allocator.Get(),
            nullptr,IID_PPV_ARGS(&cmd)),"Commands");
        descriptors(rt,D3D12_DESCRIPTOR_HEAP_TYPE_RTV,Flight+1);
        descriptors(ds,D3D12_DESCRIPTOR_HEAP_TYPE_DSV,2);
        descriptors(srv,D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,32);
        targets();
        shadow=zbuffer(ShadowWidth,ShadowWidth,1);
        view(shadow,0,DXGI_FORMAT_R32_FLOAT);
        root();
        const fs::path file=programs/"Dawn.hlsl";
        heaven=pass(file,"ScreenVS","SkyPS",Layer::Sky);
        ground=pass(file,"StageVS","ScenePS",Layer::Solid);
        army=pass(file,"RankVS","ScenePS",Layer::Solid);
        castLight=pass(file,"CastVS","ScenePS",Layer::Solid);
        castShade=pass(file,"CastVS",nullptr,Layer::Shadow);
        shade[0]=pass(file,"StageVS",nullptr,Layer::Shadow);
        shade[1]=pass(file,"RankVS",nullptr,Layer::Shadow);
        magic=pass(file,"FxVS","FxPS",Layer::Flame);
        finish=pass(file,"ScreenVS","GradePS",Layer::Ui);

        texture(imprint,false);
        texture(readImage(programs/L"Tabi.png",true),false);
#ifdef ISEKAI_TITLE_STANDALONE
        const auto library=programs;
#else
        const auto library=programs.parent_path()/L"Res/Gameplay/IsekaiSandbox/CharacterSurfaces/PbrLibrary";
#endif
        texture(readImage(library/L"albedo-srgb.png"));
        texture(readImage(library/L"normal-linear.png"),false);
        texture(readImage(library/L"orm-linear.png"),false);
        Forms field;
        field.valley();
        mesh(terrain,field);
        mesh(troops,battle.load(programs/L"Warfront.ibf",1000));
        mesh(guard,siege.load(programs/L"Mistbank.ibf",240));
        City citySet;
        citySet.load(programs/L"MistbankSet.ibf");
        scenery=std::move(citySet.scenery);
        Forms cliffs;
        Seed rng;
        cliffs.horizon(rng,true);
        cliffs.siegeDress(rng);
        for(auto i:cliffs.indices)citySet.indices.push_back(i+uint32_t(citySet.vertices.size()));
        citySet.vertices.insert(citySet.vertices.end(),cliffs.vertices.begin(),cliffs.vertices.end());
        mesh(rampart,citySet);
        for(unsigned i=0;i<setLayers;i++)texture(citySet.pages[i],i==0);
        company.load(programs/L"Company.ibf");
        mesh(principals,company);
        const auto weightBytes=UINT(company.weights.size()*sizeof(Influence));
        weights=buffer(weightBytes);
        fill(weights,company.weights.data(),weightBytes);
        texture(company.atlas);
        company.atlas={};
        company.vertices={};company.indices={};company.weights={};
        transition(shadow.Get(),D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        awaitGpu(flush());
        staging.clear();
    }
    void resize(UINT w,UINT h) {
        if(width==w&&height==h)return;
        check(queue->Signal(fence.Get(),++sync),"Resize fence");
        awaitGpu(sync);
        for(auto& slot:frame)slot.target.Reset();
        width=w;height=h;
        check(swap->ResizeBuffers(Flight,w,h,OutputFormat,0),"Resize window");
        targets();
    }
#ifdef GY31_FILM
    Film film;
#endif
    void draw(const Frame& f,const ArmyFrame& batch,float battleTime) {
        const auto i=swap->GetCurrentBackBufferIndex();
        auto& slot=frame[i];
        awaitGpu(slot.ticket);
        check(slot.allocator->Reset(),"Frame allocator reset");
        check(cmd->Reset(slot.allocator.Get(),nullptr),"Frame reset");
        auto upload=[&](Buffer& resource,const auto& list){
            auto bytes=UINT(sizeof(list.front())*list.size());
            if(!resource||resource->GetDesc().Width<bytes)
                resource=buffer((bytes/65536+1)*65536);
            if(bytes)fill(resource,list.data(),bytes);
        };
        upload(slot.parts,batch.instances);
        upload(slot.effects,batch.fx);
        Frame constants=f;
        if(f.theatre.x>=0)company.place(constants);
        if(f.controls.y>0){
            scenery.place(battleTime,constants.fixtures);
            scenery.breach.animate(constants);
        }
        constants.counts={float(batch.ends[0]),float(batch.ends[1]),float(batch.ends[2]),float(batch.ends[3])};
        fill(slot.constants,&constants,sizeof(f));
        ID3D12DescriptorHeap* tables[]={srv.Get()};
        cmd->SetDescriptorHeaps(1,tables);
        cmd->SetGraphicsRootSignature(signature.Get());
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cmd->SetGraphicsRootConstantBufferView(0,slot.constants->GetGPUVirtualAddress());
        cmd->SetGraphicsRootShaderResourceView(7,weights->GetGPUVirtualAddress());
        cmd->SetGraphicsRootDescriptorTable(6,gpu(3));
        for(UINT k=1;k<=3;k++) cmd->SetGraphicsRootDescriptorTable(k,gpu(2));

        constexpr auto read=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,write=D3D12_RESOURCE_STATE_RENDER_TARGET;
        const auto light=cpu(ds.Get(),1),scene=cpu(rt.Get(),Flight),z=cpu(ds.Get()),out=cpu(rt.Get(),i);
        transition(shadow.Get(),read,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        setArea(ShadowWidth,ShadowWidth);
        cmd->OMSetRenderTargets(0,nullptr,false,&light);
        cmd->ClearDepthStencilView(light,D3D12_CLEAR_FLAG_DEPTH,1,0,0,nullptr);
        geometry(slot,batch,true,f.controls.y>0,f.theatre.x);
        transition(shadow.Get(),D3D12_RESOURCE_STATE_DEPTH_WRITE,read);

        transition(color.Get(),read,write);
        setArea(width,height);
        cmd->OMSetRenderTargets(1,&scene,false,nullptr);
        cmd->SetPipelineState(heaven.Get());
        cmd->DrawInstanced(3,1,0,0);
        cmd->OMSetRenderTargets(1,&scene,false,&z);
        cmd->ClearDepthStencilView(z,D3D12_CLEAR_FLAG_DEPTH,1,0,0,nullptr);
        cmd->SetGraphicsRootDescriptorTable(1,gpu(0));
        geometry(slot,batch,false,f.controls.y>0,f.theatre.x);
        cmd->SetPipelineState(magic.Get());
        cmd->SetGraphicsRootShaderResourceView(5,slot.effects->GetGPUVirtualAddress());
        auto e=batch.ends;
        UINT count=SmokeQuads+WindQuads+e[0]*ShotQuads+(e[1]-e[0])*ClashQuads+
            (e[2]-e[1])*NovaQuads+(e[3]-e[2])*ScarQuads;
        if(f.controls.y<.5f&&f.dash[0].w>0)count+=144;
        if(f.controls.y>.5f&&f.stone.w>-.9f&&f.contact.w<3.8f)count+=224;
        cmd->DrawInstanced(6,f.theatre.x>=0?1060:count,0,0);
        transition(color.Get(),write,read);

        transition(slot.target.Get(),D3D12_RESOURCE_STATE_PRESENT,write);
        cmd->OMSetRenderTargets(1,&out,false,nullptr);
        cmd->SetPipelineState(finish.Get());
        cmd->SetGraphicsRootDescriptorTable(2,gpu(1));
        cmd->SetGraphicsRootDescriptorTable(3,gpu(2));
        cmd->DrawInstanced(3,1,0,0);
#ifdef GY31_FILM
        transition(slot.target.Get(),write,D3D12_RESOURCE_STATE_COPY_SOURCE);
        film.copy(device.Get(),cmd.Get(),slot.target.Get());
        transition(slot.target.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_PRESENT);
#else
        transition(slot.target.Get(),write,D3D12_RESOURCE_STATE_PRESENT);
#endif
        slot.ticket=flush();
        check(swap->Present(1,0),"Present");
#ifdef GY31_FILM
        awaitGpu(slot.ticket);
        film.send();
#endif
    }
};
} // namespace isekai::dawn
