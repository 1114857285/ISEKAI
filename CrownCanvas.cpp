#include "CrownCanvas.h"
#include "CrownTestBuild.h"
#include "CrownShader.h"
#include "Direct3D12.h"
#include "Camera.h"
#include "FrameBuffer.h"
#include "RenderFrameContext.h"
#include "ShadowRenderer.h"
#include "D3D12ComputeBufferUtils.h"
#include "UploadManager.h"
#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <utility>

namespace CrownCity {
using namespace DirectX;
namespace {
struct Params {
    XMFLOAT4X4 vp;
    V right;float t;
    V up;float age;
    V eye;float energy;
    V p;float mode;
    V n;float salt;
    float invW,invH,lastX,lastY;
};
constexpr U words=sizeof(Params)/4;
static_assert(words==40);
constexpr U maxBeats=24;
constexpr float contactLife=1.23f;
// Only the field around a held or travelling bolt is compressed. The
// contact front reaches the entire spell radius, independent of luminosity.
float CoreField(float reach){return .38f+.055f*reach+.17f*std::sqrt(reach);}
float WaveTime(float reach){return .20f+.00215f*reach;}
float Expansion(float u){return 1.f-.91f*(1.f-u)*(1.f-u);}
struct OpticalVolume {
    V centre;float radius;
    V axis;float axialRadius;
    float projX,projY,halfLength,strength;
    float bandWidth;
};
static_assert(sizeof(OpticalVolume)==13*4);
using Cmd=ID3D12GraphicsCommandList*;
void ViewParams(Params& a,const RenderFrameContext& ctx,const Play& game){
    XMFLOAT4X4 view;
    XMStoreFloat4x4(&view,ctx.camera->mViewMatrix);
    XMStoreFloat4x4(&a.vp,*ctx.projection);
    a.right={view._11,view._21,view._31};
    a.up={view._12,view._22,view._32};
    a.n={view._13,view._23,view._33};
    a.eye=game.eye;
    a.t=game.hud.time;
    // The two fullscreen passes share the renderer's normalized sun vector.
    // Individual impact draws overwrite p with their own world position.
    a.p={-.81f,.375f,-.45f};
    if(ctx.shadowFrameConstantsCpu){
        const auto& l=ctx.shadowFrameConstantsCpu->lightDirection;
        a.p={l.x,l.y,l.z};
    }
}
bool Shader(const char* entry,const char* profile,Microsoft::WRL::ComPtr<ID3DBlob>& code,
            const wchar_t* file=L"Res/crown_canvas.hlsl"){
    static const D3D_SHADER_MACRO trial[]={{"CROWN_WATER_MASK","1"},{nullptr,nullptr}};
    Microsoft::WRL::ComPtr<ID3DBlob> info;
    auto hr=CrownShader::Compile(file,Crown::TestBuild()?trial:nullptr,entry,profile,
        D3DCOMPILE_OPTIMIZATION_LEVEL3,&code,&info);
    if(info)std::printf("[Crown] %s: %s\n",entry,static_cast<const char*>(info->GetBufferPointer()));
    return SUCCEEDED(hr);
}
}

#include "CrownMotes.inl"

Canvas::Canvas()=default;
Canvas::~Canvas()=default;

bool Canvas::Init(){
    beats.reserve(maxBeats);
    fields.reserve(maxBeats+8);
    auto d=GetDirect3DDevice();
    D3D12_ROOT_PARAMETER p[5]{};
    p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    p[0].Constants={0,0,words};
    // t0,t1 are the scene and depth. Point t2,t3,t4 independently at
    // completed lens surfaces. Never include a live RTV in an SRV range.
    D3D12_DESCRIPTOR_RANGE tex[4]{};
    for(U i=0;i<4;++i){
        tex[i]={D3D12_DESCRIPTOR_RANGE_TYPE_SRV,i?1u:2u,i?i+1u:0u,0,0};
        p[i+1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p[i+1].DescriptorTable={1,&tex[i]};
        p[i+1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    }
    D3D12_STATIC_SAMPLER_DESC sam[2]{};
    for(U i=0;i<2;++i){
        auto& s=sam[i];
        s.Filter=D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        s.AddressU=s.AddressV=s.AddressW=i?D3D12_TEXTURE_ADDRESS_MODE_BORDER:D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s.BorderColor=D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
        s.MaxLOD=1;s.MaxAnisotropy=1;s.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        s.ShaderRegister=i;s.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    }
    D3D12_ROOT_SIGNATURE_DESC def{5,p,2,sam,D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    Handle<ID3DBlob> rs;
    if(FAILED(D3D12SerializeRootSignature(&def,D3D_ROOT_SIGNATURE_VERSION_1,&rs,nullptr))||
       FAILED(d->CreateRootSignature(0,rs->GetBufferPointer(),rs->GetBufferSize(),IID_PPV_ARGS(&root))))return false;
    D3D12_DESCRIPTOR_HEAP_DESC slots{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,3+LensCount,
        D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
    if(FAILED(d->CreateDescriptorHeap(&slots,IID_PPV_ARGS(&inputs))))return false;
    D3D12_DESCRIPTOR_HEAP_DESC targets{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,LensCount,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
    if(FAILED(d->CreateDescriptorHeap(&targets,IID_PPV_ARGS(&lensTargets))))return false;
    Handle<ID3DBlob> fullscreen;
    if(!Shader("ToneVS","vs_5_1",fullscreen))return false;
    enum class Pass { Impact, Ridge, Display, Lens, Field };
    struct Pipeline { Handle<ID3D12PipelineState>& output;const char* pixel;Pass pass; };
    const Pipeline stages[]={{contact,"EmberPS",Pass::Impact},{ridges,"RidgePS",Pass::Ridge},
        {finish,"TonePS",Pass::Display},{extract,"ExtractPS",Pass::Lens},
        {reduce,"ReducePS",Pass::Lens},{aperture,"AperturePS",Pass::Lens},
        {refraction,"FieldPS",Pass::Field}};
    for(const auto& stage:stages){
        const bool ridge=stage.pass==Pass::Ridge;
        const bool depth=ridge||stage.pass==Pass::Impact;
        const bool field=stage.pass==Pass::Field;
        Handle<ID3DBlob> vs,ps;
        if(field){
            const auto file=L"Res/energy_distortion.hlsl";
            if(!Shader("FieldVS","vs_5_1",vs,file)||!Shader(stage.pixel,"ps_5_1",ps,file))return false;
        }else {
            if(!depth)vs=fullscreen;
            else if(!Shader(ridge?"RidgeVS":"EmberVS","vs_5_1",vs))return false;
            if(!Shader(stage.pixel,"ps_5_1",ps))return false;
        }
        D3D12_GRAPHICS_PIPELINE_STATE_DESC graphic{};
        graphic.pRootSignature=root.Get();
        graphic.VS={vs->GetBufferPointer(),vs->GetBufferSize()};
        graphic.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
        graphic.BlendState=InitDefaultBlendDesc();
        auto& blend=graphic.BlendState.RenderTarget[0];
        blend.BlendEnable=depth;blend.SrcBlend=D3D12_BLEND_ONE;blend.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOp=D3D12_BLEND_OP_ADD;
        if(field){
            blend.BlendEnable=TRUE;
            blend.SrcBlend=blend.DestBlend=blend.SrcBlendAlpha=blend.DestBlendAlpha=D3D12_BLEND_ONE;
            blend.BlendOpAlpha=D3D12_BLEND_OP_ADD;
        }
        blend.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;

        graphic.SampleMask=UINT_MAX;
        graphic.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
        graphic.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        graphic.RasterizerState.DepthClipEnable=TRUE;
        graphic.DepthStencilState.DepthEnable=depth;
        graphic.DepthStencilState.DepthFunc=ridge?D3D12_COMPARISON_FUNC_EQUAL:D3D12_COMPARISON_FUNC_LESS_EQUAL;
        graphic.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
        graphic.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        graphic.NumRenderTargets=1;
        graphic.RTVFormats[0]=stage.pass==Pass::Display?DXGI_FORMAT_R8G8B8A8_UNORM:Format;
        graphic.DSVFormat=depth?FrameBuffer::DepthViewFormat:DXGI_FORMAT_UNKNOWN;
        graphic.SampleDesc.Count=1;
        if(FAILED(d->CreateGraphicsPipelineState(&graphic,IID_PPV_ARGS(stage.output.GetAddressOf()))))return false;
    }
    motes=std::make_unique<Airborne>();
    return motes->Init(d);
}

void Canvas::Source(ID3D12Resource* hdr){
    if(source==hdr)return;
    // PreviousSubmission has retired. Earlier mote draws in this recording
    // only reference the depth slot, never this final HDR colour slot.
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format=Format;
    view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Texture2D.MipLevels=1;
    GetDirect3DDevice()->CreateShaderResourceView(hdr,&view,inputs->GetCPUDescriptorHandleForHeapStart());
    source=hdr;
}
void Canvas::Water(ID3D12Resource* before){
    wet=before!=nullptr;
    if(!wet||dry==before)return;
    // Made anew only when the raster is resized, and that waits for the GPU.
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format=DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Texture2D.MipLevels=1;
    auto at=inputs->GetCPUDescriptorHandleForHeapStart();
    auto* device=GetDirect3DDevice();
    at.ptr+=size_t(2+LensCount)*device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    device->CreateShaderResourceView(before,&view,at);
    dry=before;
}

bool Canvas::Bind(FrameBuffer& target,U displayWidth,U displayHeight){
    if(!target.mColorBuffer||!target.mDSBuffer||target.mWidth<=0||target.mHeight<=0)return false;
    auto d=GetDirect3DDevice();
    // Stage::Resize waits for the previous submission before Bind. Stage
    // destruction likewise follows WaitForGpuIdle. No in-flight heap edits.
    std::array<LensSurface,LensCount> next{};
    constexpr U divisor[LensCount]={4,8,16,4};
    constexpr const wchar_t* names[LensCount]={L"Crown.Highlights",L"Crown.Mids",L"Crown.Wide",L"Crown.Aperture"};
    auto heap=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
    for(U i=0;i<LensCount;++i){
        auto& level=next[i];
        level.w=(displayWidth+divisor[i]-1)/divisor[i];
        level.h=(displayHeight+divisor[i]-1)/divisor[i];
        D3D12_RESOURCE_DESC image{};
        image.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        image.Width=level.w;image.Height=level.h;image.DepthOrArraySize=1;
        image.MipLevels=1;image.Format=Format;image.SampleDesc.Count=1;
        image.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        const auto hr=d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&image,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(level.texture.GetAddressOf()));
        if(FAILED(hr)){
            std::printf("[Crown] lens target %u %ux%u failed 0x%08X\n",i,level.w,level.h,U(hr));
            return false;
        }
        level.texture->SetName(names[i]);
    }
    const auto srvStep=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const auto rtvStep=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    auto dst=inputs->GetCPUDescriptorHandleForHeapStart();
    D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
    desc.Format=target.mFormat;
    desc.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    desc.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
    desc.Texture2D.MipLevels=1;
    source=nullptr;
    Source(target.mColorBuffer);
    dst.ptr+=srvStep;
    desc.Format=DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    d->CreateShaderResourceView(target.mDSBuffer,&desc,dst);
    desc.Format=Format;
    auto rtv=lensTargets->GetCPUDescriptorHandleForHeapStart();
    auto srv=inputs->GetGPUDescriptorHandleForHeapStart();
    srv.ptr+=srvStep;
    for(auto& level:next){
        dst.ptr+=srvStep;srv.ptr+=srvStep;
        level.srv=srv;level.rtv=rtv;
        d->CreateShaderResourceView(level.texture.Get(),&desc,dst);
        d->CreateRenderTargetView(level.texture.Get(),nullptr,rtv);
        rtv.ptr+=rtvStep;
    }
    lens=std::move(next);
    return motes->Bind(target,inputs.Get(),srvStep);
}

void Canvas::Light(RenderFrameContext& ctx,const Play& game){
    // Keep the brighter horizon in polished trim without filling in the
    // undersides of stone arches with diffuse light.
    ctx.environmentLightingParams={.55f,1.21f,.88f,.97f};
    const auto now=game.hud.time;
    U count=0;
    if(auto gen=game.Stats().generation;gen!=epoch){
        epoch=gen;beats.clear();seed=0;motes->Reset();
    }
    beats.erase(std::remove_if(beats.begin(),beats.end(),[&](auto& b){return now-b.begin>contactLife;}),beats.end());
    for(const auto& f:game.feedback){
        if(!(f.size>0.f)||!std::isfinite(f.size)||!Fracture::Finite(f.point)||!Fracture::Finite(f.normal))continue;
        const bool landing=f.type==Flash::Type::Collapse;
        if(landing&&f.burnt)continue;
        // A spell reports its influence radius. Only its core emits light.
        // A landing reports the strength of a contact on an intact surface.
        const float radius=landing?std::min(8.8f,.8f+std::sqrt(f.size)):std::min(46.f,.32f*f.size);
        if(landing){
            const V delta=f.point-game.eye;
            const float range=std::min(1900.f,140.f+radius*216.f);
            if(delta.x*delta.x+delta.y*delta.y+delta.z*delta.z>range*range)continue;
            auto merged=std::find_if(beats.rbegin(),beats.rend(),[&](const Beat& b){
                if(b.flash.type!=Flash::Type::Collapse||now-b.begin>.12f)return false;
                const V d=b.flash.point-f.point;
                const float span=.48f*(radius+b.radius);
                return d.x*d.x+d.y*d.y+d.z*d.z<span*span;
            });
            if(merged!=beats.rend()){
                // Keep the first contact's clock. A resting pile cannot
                // continually restart a burst at the same position.
                if(merged->begin==now&&radius>merged->radius){merged->flash=f;merged->radius=radius;}
                continue;
            }
        }
        if(beats.size()>=maxBeats){
            auto drop=std::find_if(beats.begin(),beats.end(),[](const Beat& b){
                return b.flash.type==Flash::Type::Collapse;
            });
            if(drop==beats.end()){
                if(landing)continue;
                drop=beats.begin();
            }
            beats.erase(drop);
        }
        beats.push_back({f,now,radius,++seed});
    }
    auto light=[&](V p,float radius,float power,bool divine=false){
        if(count>=6||power<=.01f)return;
        ctx.pointLightPositionRadius[count]={p.x,p.y,p.z,radius};
        ctx.pointLightColorIntensity[count++]={1,divine?.806f:.265f,divine?.24f:.054f,power};
    };
    if(game.hud.transforming){
        const auto& p=game.Pose();
        const float heat=std::clamp(p.awakening*5.f,0.f,1.f)*std::clamp((1.f-p.awakening)*4.f,0.f,1.f);
        light({p.foot.x,p.foot.y+7.f*p.scale,p.foot.z},22.f*p.scale,heat*58.f*p.scale*p.scale);
    }
    if(game.hud.charge>0){
        auto h=CastingPoint(game.Pose());
        light({h.x,h.y,h.z},16.f,35*game.hud.charge);
    }
    if(game.battle.DivineCharge()){
        auto h=CastingPoint(game.battle.deity);
        light({h.x,h.y,h.z},16.f,35.f*game.battle.deity.charge,true);
    }
    for(auto b:game.Bolts())light(b.p,11+12*b.charge,55+120*b.charge,b.divine);
    for(auto it=beats.rbegin();it!=beats.rend();++it){
        auto& f=it->flash;
        if(f.type==Flash::Type::Collapse)continue;
        const float a=std::max(0.f,1.f-(now-it->begin)*4.4f);
        const float r=it->radius;
        light(f.point+f.normal*(.32f*r),2.45f*r,5.5f*r*r*a*a,f.divine);
    }
    // Fires and windows of the people who live here, the nearest ones. The night that is laid over
    // the picture (HdrPS) takes most of it again.
    const float night=1+7*game.days.dark;
    if(!game.days.lamps.empty()){
        std::vector<std::pair<float,const Days::Lamp*>> near_;
        for(const auto& l:game.days.lamps)if(l.lit>.02f){const V to=l.p-game.eye;near_.push_back({to.x*to.x+to.y*to.y+to.z*to.z,&l});}
        std::sort(near_.begin(),near_.end(),[](const auto& a,const auto& b){return a.first<b.first;});
        for(size_t k=0;k<near_.size()&&count<RenderFrameContext::kMaxPointLights;++k){
            const auto& l=*near_[k].second;
            const float flicker=.92f+.08f*std::sin(11.f*now+3.1f*float(k))*std::sin(17.f*now+l.p.x);
            ctx.pointLightPositionRadius[count]={l.p.x,l.p.y,l.p.z,l.reach};
            ctx.pointLightColorIntensity[count++]={l.tint.x,l.tint.y,l.tint.z,.55f*l.reach*l.lit*flicker*night};
        }
    }
    ctx.pointLightParams={float(count),1,float(count!=0),0};
}

void Canvas::Sparks(RenderFrameContext& ctx,const Play& game,Fracture::PhaseTrace& times){
    fields.clear();
    auto cmd=ctx.cmd;
    cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,&ctx.depthDsv);
    cmd->SetGraphicsRootSignature(root.Get());
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    Params a{};
    ViewParams(a,ctx,game);
    // D24 equals its clear value only in open sky. Draw before translucent
    // material and bolts, which use depth testing without writing depth.
    cmd->SetPipelineState(ridges.Get());
    cmd->SetGraphicsRoot32BitConstants(0,words,&a,0);
    cmd->DrawInstanced(3,1,0,0);
    times.Pass("Motes");
    const bool drawn=motes->Draw(ctx,game,a);
    if(beats.empty()&&game.Bolts().empty()&&game.hud.charge<=0&&!game.battle.DivineCharge()&&game.days.lamps.empty())return;
    times.Pass("Flash");
    if(drawn)cmd->SetGraphicsRootSignature(root.Get());
    cmd->SetPipelineState(contact.Get());
    XMStoreFloat4x4(&a.vp,ctx.camera->mViewMatrix**ctx.projection);
    auto emit=[&](V at,V dir,float size,float age,float type,float id,U n){
        a.p=at;a.n=dir;a.energy=size;
        a.mode=type;a.age=age;a.salt=id;
        cmd->SetGraphicsRoot32BitConstants(0,words,&a,0);
        cmd->DrawInstanced(6,n,0,0);
    };
    for(const auto& l:game.days.lamps){
        const float day=1-.93f*game.days.dark;
        a.lastY=0;
        if(l.smoke>.02f)emit(l.top,V{.40f,.385f,.37f}*day+l.tint*(.05f*l.lit*game.days.dark),l.smoke,0,8.f,l.top.x*.37f+l.top.z*.11f,24u);
        if(l.lit>.02f&&game.days.dark>.05f){
            // What is laid over the picture at night is blue: a flame has to be redder to look like one.
            const V flame{l.tint.x*7.f,l.tint.y*5.f,l.tint.z*2.4f};
            if(l.home==~0u||!l.panes||l.panes>std::size(l.pane))emit(l.p,flame*(1.2f*game.days.dark),l.lit,0,9.f,0,1u);
            const V to=l.p-game.eye;
            if(l.panes<=std::size(l.pane)&&to.x*to.x+to.z*to.z<240.f*240.f)for(unsigned k=0;k<l.panes;++k){const auto& w=l.pane[k];emit(w.at,flame*(.95f*game.days.dark*l.lit),w.tall,float(w.side),9.f,w.wide,1u);}
        }
    }
    for(auto& b:beats){
        auto& f=b.flash;
        const bool landing=f.type==Flash::Type::Collapse;
        a.lastY=f.divine?1.f:0.f;
        const float elapsed=a.t-b.begin;
        const float phase=elapsed/WaveTime(f.size);
        if(!landing&&phase>=0&&phase<1.f){
            const auto front=f.field.Expanded(Expansion(phase));
            const float tail=1.f-phase;
            fields.push_back({front,.132f*(tail*(2.f-tail)),.18f+.13f*tail});
            // The luminous edge and refraction share one evolving surface.
            a.lastX=front.axialRadius;
            emit(front.centre,f.type==Flash::Type::Orb?f.normal:front.axis,
                 front.radius,phase,6.f,float(b.seed),32u*8u);
        }
        emit(f.point,f.normal,b.radius,elapsed,float(f.type),float(b.seed),landing?24u:b.radius>12.f?88u:56u);
    }
    for(auto b:game.Bolts()){
        const float r=CoreField(b.radius);
        const float length=std::min(b.travelled,3.6f*r);
        fields.push_back({Energy::Volume::Capsule(b.p-b.dir*length,b.p,r),.103f,.39f});
        a.lastY=b.divine?1.f:0.f;
        emit(b.p,b.dir,b.charge,0,4,b.distance,48);
    }
    if(game.battle.DivineCharge()){
        const auto& pose=game.battle.deity;
        const auto hand=CastingPoint(pose);
        const V p{hand.x,hand.y,hand.z},dir{std::sin(pose.yaw)*std::cos(pose.pitch),
            std::sin(pose.pitch),std::cos(pose.yaw)*std::cos(pose.pitch)};
        const float r=CoreField(BlastRadius(game.battle.DivinePower()));
        a.lastY=1.f;
        fields.push_back({Energy::Volume::Sphere(p+dir*(.17f*r),r),.047f+.058f*pose.charge,.425f});
        emit(p,dir,pose.charge,0,5,0,32);
    }
    if(game.hud.charge>0&&game.ShowBody()){
        a.lastY=0;
        auto h=CastingPoint(game.Pose());
        const float r=CoreField(game.hud.radius);
        const V focus=V{h.x,h.y,h.z}+game.look*(.17f*r);
        fields.push_back({Energy::Volume::Sphere(focus,r),.047f+.058f*game.hud.charge,.425f});
        emit({h.x,h.y,h.z},game.look,game.hud.charge,0,5,0,32);
    }
}

void Canvas::Grade(RenderFrameContext& ctx,const Play& game,int w,int h,Fracture::PhaseTrace& times,bool temporal,const Haze& haze){
    auto cmd=ctx.cmd;
    cmd->SetGraphicsRootSignature(root.Get());
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D12DescriptorHeap* heaps[]{inputs.Get()};
    cmd->SetDescriptorHeaps(1,heaps);
    const auto scene=inputs->GetGPUDescriptorHandleForHeapStart();
    for(U slot=1;slot<=4;++slot)cmd->SetGraphicsRootDescriptorTable(slot,scene);
    auto viewport=[&](U width,U height){
        D3D12_VIEWPORT view{0,0,float(width),float(height),0,1};
        D3D12_RECT rect{0,0,LONG(width),LONG(height)};
        cmd->RSSetViewports(1,&view);
        cmd->RSSetScissorRects(1,&rect);
    };
    Params a{};
    a.lastX=float(w-1);a.lastY=float(h-1);
    auto draw=[&](const LensSurface& dst,ID3D12PipelineState* pipeline,U srcW,U srcH){
        // Each fullscreen triangle overwrites the entire level. Its initial
        // and final state is identical on the same graphics command list.
        auto write=InitResourceBarrier(dst.texture.Get(),
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        cmd->ResourceBarrier(1,&write);
        cmd->OMSetRenderTargets(1,&dst.rtv,FALSE,nullptr);
        viewport(dst.w,dst.h);
        cmd->SetPipelineState(pipeline);
        a.invW=1.f/srcW;a.invH=1.f/srcH;
        cmd->SetGraphicsRoot32BitConstants(0,words,&a,0);
        cmd->DrawInstanced(3,1,0,0);
        std::swap(write.Transition.StateAfter,write.Transition.StateBefore);
        cmd->ResourceBarrier(1,&write);
    };
    draw(lens[Highlights],extract.Get(),w,h);
    for(U i=Mids;i<=Wide;++i){
        const auto& source=lens[i-1];
        cmd->SetGraphicsRootDescriptorTable(2,source.srv);
        draw(lens[i],reduce.Get(),source.w,source.h);
    }
    for(U i=Highlights;i<=Wide;++i)cmd->SetGraphicsRootDescriptorTable(2+i,lens[i].srv);
    draw(lens[Combined],aperture.Get(),lens[Highlights].w,lens[Highlights].h);

    ViewParams(a,ctx,game);
    cmd->SetGraphicsRootDescriptorTable(2,lens[Combined].srv);
    const bool bends=!fields.empty()||haze;
    if(bends){
        times.Pass(haze?"Haze":"Distortion");
        // Highlights has had its final reader this frame. Reuse its FP16
        // surface for signed displacements. Never sample the current RTV.
        const auto& dest=lens[Highlights];
        auto rt=InitResourceBarrier(dest.texture.Get(),
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        cmd->ResourceBarrier(1,&rt);
        cmd->OMSetRenderTargets(1,&dest.rtv,FALSE,nullptr);
        const float blank[4]{};
        cmd->ClearRenderTargetView(dest.rtv,blank,0,nullptr);
        if(haze){
            haze(dest.rtv,dest.w,dest.h);
            // It has a root signature and a heap of its own.
            cmd->SetGraphicsRootSignature(root.Get());
            cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            cmd->SetDescriptorHeaps(1,heaps);
            cmd->SetGraphicsRootDescriptorTable(1,scene);
            cmd->SetGraphicsRootDescriptorTable(2,lens[Combined].srv);
            cmd->SetGraphicsRootDescriptorTable(3,lens[Mids].srv);
            cmd->SetGraphicsRootDescriptorTable(4,lens[Wide].srv);
            cmd->OMSetRenderTargets(1,&dest.rtv,FALSE,nullptr);
        }
        viewport(dest.w,dest.h);
        cmd->SetPipelineState(refraction.Get());
        auto view=[&](V v){
            auto dot=[&](V b){return v.x*b.x+v.y*b.y+v.z*b.z;};
            return V{dot(a.right),dot(a.up),dot(a.n)};
        };
        for(const auto& distortion:fields){
            auto& f=distortion.field;
            if(!(f.radius>.001f&&f.axialRadius>.001f)||!Fracture::Finite(f.centre)||!Fracture::Finite(f.axis))continue;
            const V centre=view(f.centre-game.eye);
            if(centre.z+std::max(f.radius,f.axialRadius)+f.halfLength<.35f)continue;
            V axis=view(f.axis);
            const float length=std::sqrt(axis.x*axis.x+axis.y*axis.y+axis.z*axis.z);
            axis=length>.0001f?axis*(1.f/length):V{0,1,0};
            OpticalVolume lensBody{centre,f.radius,axis,f.axialRadius,a.vp._11,a.vp._22,
                f.halfLength,distortion.strength,distortion.width};
            cmd->SetGraphicsRoot32BitConstants(0,sizeof(lensBody)/4,&lensBody,0);
            cmd->DrawInstanced(6,1,0,0);
        }
        std::swap(rt.Transition.StateBefore,rt.Transition.StateAfter);
        cmd->ResourceBarrier(1,&rt);
        cmd->SetGraphicsRootDescriptorTable(3,dest.srv);
        a.mode=1.f;
    }

    times.Pass(bends?"ToneRefract":"Tone");
    // Restore the swap target and full viewport before tone mapping and HUD.
    cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,nullptr);
    viewport(w,h);
    cmd->SetPipelineState(finish.Get());
    a.lastX=wet?1.f:0.f;
    if(Crown::TestBuild()){
        // AI_NAV_CROWN_DAYS: night in the whole part, dusk in the fraction.
        const auto sky=game.Heaven();
        a.lastY=std::floor(255.f*sky.night+.5f)+.99f*std::clamp(sky.dusk,0.f,1.f);
        // Without water the scene depth itself: then nothing lies in front.
        auto at=scene;
        at.ptr+=size_t(wet?2+LensCount:1)*GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        cmd->SetGraphicsRootDescriptorTable(4,at);
        wet=false;
    }
    a.invW=1.f/w;a.invH=1.f/h;
    a.salt=temporal?1.f:0.f;
    a.age=float(w)/(4.f*lens[Combined].w);
    a.energy=float(h)/(4.f*lens[Combined].h);
    cmd->SetGraphicsRoot32BitConstants(0,words,&a,0);
    cmd->DrawInstanced(3,1,0,0);
}
} // namespace CrownCity
