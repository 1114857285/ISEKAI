// Project-side binding. The publisher owns the native source loader and
// validator; neither this binding nor the renderer can invent missing terrain.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "GreenfallTerrain.h"
#include "AiNativeTerrainDraft.h"
#include "PhysicsWorld.h"
#include "TerrainRenderer.h"
#include <roapi.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>
#pragma comment(lib, "runtimeobject.lib")
#pragma comment(lib, "windowsapp.lib")

namespace GreenfallTerrain {
namespace {
    TerrainRenderer renderer;
    PhysicsTerrainDesc field;
    std::string sha;
    bool ready=false;
    TerrainRenderer streetRenderer;
    PhysicsTerrainDesc streetField;
    bool streetPrepared=false, streetEnabled=false;
    std::filesystem::path streetSourcePath;
    std::string streetSha;
    TerrainRenderer townRenderer;
    PhysicsTerrainDesc townField;
    std::string townSha;
    bool townPrepared=false, townEnabled=false;
    // Insert a shared mesh edge within the authored identical-height overlap.
    // These two column indices name the same world X at 1.125 m spacing.
    constexpr unsigned LegacySeamColumn=103, StreetSeamColumn=44;
    constexpr int SeamSupportColumnsEachSide=5;
    constexpr char Source[]="Res/IsekaiSandbox/SettlementDesign/LakesideTerrain/greenfall-lakeside.dxterrain";
    void Require(bool ok,const char* why){if(!ok) throw std::runtime_error(why);}
    struct Apartment {
        HRESULT result=RoInitialize(RO_INIT_MULTITHREADED);
        ~Apartment(){if(SUCCEEDED(result))RoUninitialize();}
    };
    float LinearByte(int hex) {
        const float srgb=hex/255.f;
        return srgb<=.04045f?srgb/12.92f:std::pow((srgb+.055f)/1.055f,2.4f);
    }
    DirectX::XMFLOAT4 ParseColor(const std::string& c) {
        Require(c.size()==7 && c.front()=='#' && c.find_first_not_of("0123456789abcdefABCDEF",1)==std::string::npos,"invalid terrain palette");
        return {LinearByte(std::stoi(c.substr(1,2),nullptr,16)),LinearByte(std::stoi(c.substr(3,2),nullptr,16)),
                LinearByte(std::stoi(c.substr(5,2),nullptr,16)),1.0f};
    }
}
bool Prepare(ID3D12GraphicsCommandList* cmd,const TerrainRendererLightingResources& lighting,const ForwardRenderTargetLayout& target) {
    if(ready)return true;
    try {
        Apartment apt;
        Require(SUCCEEDED(apt.result)||apt.result==RPC_E_CHANGED_MODE,"cannot initialize native config reader");
        const auto sourcePath=std::filesystem::absolute(Source);
        const auto binding=sourcePath.parent_path()/L"terrain-binding.json";
        std::error_code ec;
        const auto size=std::filesystem::file_size(binding,ec);
        Require(!ec && size>0 && size<65536,"terrain binding missing or oversized");
        std::string bytes(static_cast<size_t>(size),'\0');
        std::ifstream file(binding,std::ios::binary);Require(static_cast<bool>(file.read(bytes.data(),bytes.size())),"cannot read terrain binding");
        const auto m=winrt::Windows::Data::Json::JsonObject::Parse(winrt::to_hstring(bytes));
        Require(m.GetNamedString(L"schema")==L"isekai.lakeside_native_terrain.v1" &&
                winrt::to_string(m.GetNamedString(L"terrainPath"))==Source,"incorrect terrain binding identity");
        const auto center=m.GetNamedArray(L"nativeOriginWorldXZ");
        const auto bounds=m.GetNamedArray(L"worldBoundsXZ");
        Require(center.Size()==2 && center.GetNumberAt(0)==421.5 && center.GetNumberAt(1)==7.5 &&
                bounds.Size()==4 && bounds.GetNumberAt(0)==349.5 && bounds.GetNumberAt(1)==-64.5 &&
                bounds.GetNumberAt(2)==493.5 && bounds.GetNumberAt(3)==79.5 &&
                m.GetNamedNumber(L"scaleXZ")==1.5 && m.GetNamedNumber(L"scaleY")==1 &&
                m.GetNamedNumber(L"offsetY")==0 && m.GetNamedNumber(L"nativeSpacingMeters")==.75 &&
                m.GetNamedNumber(L"worldSpacingMeters")==1.125 && m.GetNamedNumber(L"sourceResolution")==129,"terrain placement does not match formal town");
        const std::string expected=winrt::to_string(m.GetNamedString(L"terrainSha256"));
        TerrainAsset asset;std::string error;
        if(!AiNativeTerrainDraft::LoadPinnedDraft(sourcePath,expected,asset,error))throw std::runtime_error(error);
        Require(asset.source.width==129 && asset.source.height==129 && asset.source.spacing==.75f &&
                asset.source.layerWeights.size()==129u*129u && asset.manualLayerWeights,"unexpected terrain source/weights");
        asset.source.spacing*=static_cast<float>(m.GetNamedNumber(L"scaleXZ"));
        asset.cookSettings.renderDownsample=asset.cookSettings.collisionDownsample=1;
        const auto palette=m.GetNamedArray(L"palette"); Require(palette.Size()==4,"four tint layers required");
        for(unsigned i=0;i<4;++i) {
            auto c=palette.GetObjectAt(i);Require(c.GetNamedNumber(L"layer")==i,"palette/weight order disagrees");
            asset.layers[i].baseColor=ParseColor(winrt::to_string(c.GetNamedString(L"srgb")));
        }
        const DirectX::XMFLOAT2 worldCenter{static_cast<float>(center.GetNumberAt(0)),static_cast<float>(center.GetNumberAt(1))};
        auto f=BuildTerrainCollisionHeightfield(asset);
        Require(f.width==129 && f.height==129 && f.heights.size()==129u*129u && f.spacing==1.125f,"invalid terrain collision cook");
        field={};field.ownerKey=OwnerKey;field.debugName="Isekai.Greenfall.NativeTerrain";field.origin={worldCenter.x+f.origin.x,0,worldCenter.y+f.origin.z};
        field.sampleCount=f.width;field.spacing=f.spacing;field.heights=std::move(f.heights);
        field.supportsFallbackCharacters=true;
        field.orientedStaticGround=true;
        field.sampleRevision=std::stoull(expected.substr(0,16),nullptr,16);
        if(!field.sampleRevision)field.sampleRevision=1;
        field.collisionMask=DefaultPhysicsCollisionMask(field.collisionLayer);
        Require(field.origin.x+LegacySeamColumn*field.spacing==StreetSeamX,"legacy terrain seam grid disagrees");
        Require(renderer.Init(cmd,lighting,nullptr,&asset,worldCenter,LegacySeamColumn) && renderer.IsReady(),"terrain GPU buffers or bindings unavailable");
        Require(renderer.PrepareForwardPipeline(target),"terrain pipeline incompatible with the current framebuffer");
        const auto& mesh=renderer.GetCookedMesh();
        Require(mesh.vertices.size()==field.heights.size() && mesh.indices.size()==128u*128u*6u,"terrain geometry/height field size mismatch");
        for(size_t j=0;j<mesh.vertices.size();++j) {
            const auto& v=mesh.vertices[j].position;
            Require(v.x==field.origin.x+field.spacing*(j%f.width) && v.z==field.origin.z+field.spacing*(j/f.width) &&
                    v.y==field.heights[j] && std::isfinite(v.y),"renderer/physics sample mismatch");
        }
        sha=expected;ready=true;
        std::printf("[GreenfallTerrain] prepared sha=%s samples=%zu indices=%zu origin=(%.2f,%.2f) spacing=%.3f owner=%llu\n",
            sha.c_str(),field.heights.size(),mesh.indices.size(),field.origin.x,field.origin.z,field.spacing,static_cast<unsigned long long>(OwnerKey));
        return true;
    } catch(const std::exception& e) {
        std::printf("[GreenfallTerrain] unavailable: %s; keep previous formal town\n",e.what());
    } catch(...) {std::printf("[GreenfallTerrain] unavailable: invalid binding configuration; keep previous formal town\n");}
    Release();return false;
}
bool Ready(){return ready;}
bool PrepareStreet(ID3D12GraphicsCommandList* cmd,const TerrainRendererLightingResources& lighting,const ForwardRenderTargetLayout& target,
        const std::filesystem::path& pinnedPath,std::string_view pinnedSha256) {
    try {
        Require(!pinnedPath.empty() && pinnedSha256.size()==64,"street source requires a path and a pinned SHA-256");
        const auto sourcePath=std::filesystem::absolute(pinnedPath).lexically_normal();
        const std::string expected(pinnedSha256);
        if(streetPrepared) {
            // Changes to an active immutable source require a new preparation
            // lifecycle, not reusing a GPU mesh under a different pin.
            Require(sourcePath==streetSourcePath && expected==streetSha,
                    "street source changed after preparation; a fresh terrain lifecycle is required");
            return true;
        }
        Require(ready,"street overlap requires the existing formal terrain");
        TerrainAsset asset;
        std::string error;
        if(!AiNativeTerrainDraft::LoadPinnedDraft(sourcePath,expected,asset,error))
            throw std::runtime_error(error);
        const DirectX::XMFLOAT2 center{487.875f,7.5f};
        Require(asset.source.width==129 && asset.source.height==129 && asset.source.spacing==field.spacing &&
                asset.source.spacing==1.125f && asset.source.heights.size()==field.heights.size() &&
                asset.source.layerWeights.size()==field.heights.size() && asset.manualLayerWeights &&
                asset.cookSettings.renderDownsample==1 && asset.cookSettings.collisionDownsample==1,
                "street tile is not metre-aligned");
        const auto& legacyAsset=renderer.GetAsset();
        // The exported street has PBR-source tints (neutral white). The
        // pinned production shader uses vertex materials without those PBR
        // textures, so both tiles use the already approved town palette.
        for(unsigned layer=0;layer<4;++layer) {
            asset.layers[layer].baseColor=legacyAsset.layers[layer].baseColor;
            Require(asset.layers[layer].roughness==legacyAsset.layers[layer].roughness &&
                    asset.layers[layer].metallic==legacyAsset.layers[layer].metallic,"street and legacy vertex material mismatch");
        }
        // Preserve the pinned sources. Canonicalize only the in-memory shared
        // support band after rejecting anything beyond source decimal rounding.
        // A capsule can sample either active heightfield across this band.
        for(unsigned z=0;z<asset.source.height;++z) {
            for(int dx=-SeamSupportColumnsEachSide;dx<=SeamSupportColumnsEachSide;++dx) {
                const size_t oldIndex=z*field.sampleCount+static_cast<unsigned>(static_cast<int>(LegacySeamColumn)+dx);
                const size_t newIndex=z*asset.source.width+static_cast<unsigned>(static_cast<int>(StreetSeamColumn)+dx);
                const float oldY=field.heights[oldIndex];
                Require(std::abs(asset.source.heights[newIndex]-oldY)<=.000001f,
                        "street switch overlaps a triangle of a different height");
                asset.source.heights[newIndex]=oldY;
                const auto& oldW=legacyAsset.source.layerWeights[oldIndex];
                auto& newW=asset.source.layerWeights[newIndex];
                Require(std::abs(oldW.x-newW.x)<=.000003f && std::abs(oldW.y-newW.y)<=.000003f &&
                        std::abs(oldW.z-newW.z)<=.000003f && std::abs(oldW.w-newW.w)<=.000003f,
                        "street switch overlaps different authored layer weights");
                newW=oldW;
            }
        }
        auto baked=BuildTerrainCollisionHeightfield(asset);
        const DirectX::XMFLOAT3 origin{center.x+baked.origin.x,0.f,center.y+baked.origin.z};
        Require(baked.width==129 && baked.height==129 && baked.spacing==1.125f &&
                baked.heights.size()==129u*129u && origin.x==415.875f && origin.z==field.origin.z &&
                origin.x+StreetSeamColumn*baked.spacing==StreetSeamX,"street terrain seam grid disagrees");
        // Paint across the existing road mask only. Fade within the common
        // seam band where the original road must look the same on both sides.
        const TerrainVertexRoadDetail paving{StreetSeamX,SeamSupportColumnsEachSide*baked.spacing,.42f,.28f};
        Require(streetRenderer.Init(cmd,lighting,nullptr,&asset,center,StreetSeamColumn,paving) && streetRenderer.IsReady() &&
                streetRenderer.PrepareForwardPipeline(target),"street GPU terrain binding failed");
        const auto& mesh=streetRenderer.GetCookedMesh();
        Require(mesh.vertices.size()==baked.heights.size() && mesh.indices.size()==128u*128u*6u,"street render/collision topology differs");
        for(size_t j=0;j<mesh.vertices.size();++j){
            const auto& p=mesh.vertices[j].position;
            Require(p.x==origin.x+baked.spacing*(j%129) && p.z==origin.z+baked.spacing*(j/129) && p.y==baked.heights[j],
                "street render/collision vertex differs");
        }
        const auto& oldMesh=renderer.GetCookedMesh();
        for(unsigned z=0;z<baked.height;++z) {
            const auto& a=oldMesh.vertices[z*oldMesh.width+LegacySeamColumn];
            const auto& b=mesh.vertices[z*mesh.width+StreetSeamColumn];
            Require(a.position.x==b.position.x && a.position.y==b.position.y && a.position.z==b.position.z &&
                    a.normal.x==b.normal.x && a.normal.y==b.normal.y && a.normal.z==b.normal.z &&
                    a.layerWeights.x==b.layerWeights.x && a.layerWeights.y==b.layerWeights.y &&
                    a.layerWeights.z==b.layerWeights.z && a.layerWeights.w==b.layerWeights.w,
                    "street and legacy baked seam vertex disagreement");
        }
        streetField={};streetField.ownerKey=StreetOwnerKey;streetField.debugName="Isekai.Greenfall.DoubleBridge.Terrain";
        streetField.origin=origin;streetField.sampleCount=129;streetField.spacing=baked.spacing;
        streetField.heights=std::move(baked.heights);streetField.supportsFallbackCharacters=true;streetField.orientedStaticGround=true;
        streetField.sampleRevision=std::stoull(expected.substr(0,16),nullptr,16)^OwnerKey;
        if(!streetField.sampleRevision)streetField.sampleRevision=1;
        streetField.collisionMask=DefaultPhysicsCollisionMask(streetField.collisionLayer);
        streetSourcePath=sourcePath;streetSha=expected;
        streetPrepared=true;
        std::printf("[DoubleBridge] terrain prepared sha=%s source=129@1.125 crossoverX=%.3f legacyColumn=%u streetColumn=%u\n",
            streetSha.c_str(),StreetSeamX,LegacySeamColumn,StreetSeamColumn);
        return true;
    } catch(const std::exception& e) {
        std::printf("[DoubleBridge] terrain not adopted: %s\n",e.what());
        if(!streetPrepared) {
            streetEnabled=false; streetRenderer.Shutdown(); streetField={};
            streetSourcePath.clear();streetSha.clear();
        }
        return false;
    }
}
void EnablePreparedStreet(bool enabled){streetEnabled=enabled&&streetPrepared;}
bool PrepareWholeTown(ID3D12GraphicsCommandList* cmd, const TerrainRendererLightingResources& lighting,
        const ForwardRenderTargetLayout& target, const std::filesystem::path& root,
        const std::filesystem::path& relativeTerrainPath, std::string_view pin) {
    if(townPrepared) return pin==townSha;
    try {
        constexpr unsigned n=257;
        constexpr float spacing=1.125f;
        constexpr DirectX::XMFLOAT2 center{493.5f,7.5f};
        const auto readPinned = [&](const std::filesystem::path& relative, std::string_view expected) {
            const auto path=(root/relative).lexically_normal();
            Require(!relative.has_root_path() && relative.lexically_normal()==relative &&
                relative.begin()!=relative.end() && *relative.begin()!=L".." && expected.size()==64 &&
                std::filesystem::canonical(path)==path,"whole town source path or pin invalid");
            const auto bytes=std::filesystem::file_size(path);
            Require(bytes>0 && bytes<8u*1024u*1024u,"whole town terrain size invalid");
            std::ifstream input(path,std::ios::binary);
            std::string payload(static_cast<size_t>(bytes),'\0');
            Require(static_cast<bool>(input.read(payload.data(),static_cast<std::streamsize>(bytes))) &&
                input.peek()==std::char_traits<char>::eof() && AiNativeTerrainDraft::Sha256(payload)==expected,
                "whole town source bytes do not match the adopted pin");
            return payload;
        };
        const auto payload=readPinned(relativeTerrainPath,pin);
        // This is the game's own extended field, not an SDK terrain-draft claim.
        // Keep the exact engine render/triangle collider match used by the old town.
        TerrainAsset asset;
        Require(LoadTerrainAssetTextBytes(payload,asset) && !asset.procedural && asset.manualLayerWeights &&
            asset.source.width==n && asset.source.height==n && asset.source.spacing==spacing &&
            asset.source.layerWeights.size()==n*n && asset.cookSettings.renderDownsample==1 &&
            asset.cookSettings.collisionDownsample==1,"whole town terrain source contract mismatch");
        constexpr const char* palette[]={"#61794D","#907653","#74766B","#998C78"};
        for(unsigned i=0;i<4;++i) asset.layers[i].baseColor=ParseColor(palette[i]);
        auto cooked=BuildTerrainCollisionHeightfield(asset);
        const DirectX::XMFLOAT3 gridOrigin{center.x+cooked.origin.x,0,center.y+cooked.origin.z};
        Require(cooked.width==n && cooked.height==n && cooked.heights.size()==n*n && cooked.spacing==spacing &&
            gridOrigin.x==349.5f && gridOrigin.z==-136.5f,"whole town collision cook mismatch");
        const TerrainVertexRoadDetail setts{gridOrigin.x-1,.5f,.36f,.23f,true};
        Require(townRenderer.Init(cmd,lighting,nullptr,&asset,center,0,setts) && townRenderer.IsReady() &&
            townRenderer.PrepareForwardPipeline(target),"whole town GPU binding failed");
        const auto& mesh=townRenderer.GetCookedMesh();
        Require(mesh.vertices.size()==cooked.heights.size() && mesh.indices.size()==256u*256u*6u,"whole town mesh count differs from the collision field");
        for(size_t i=0;i<mesh.vertices.size();++i) {
            const auto& p=mesh.vertices[i].position;
            Require(std::isfinite(p.y) && p.x==gridOrigin.x+spacing*(i%n) && p.z==gridOrigin.z+spacing*(i/n) &&
                p.y==cooked.heights[i],"whole town renderer and physics disagree on a vertex");
        }
        townField={};townField.origin=gridOrigin;townField.spacing=spacing;townField.sampleCount=n;
        townField.heights=std::move(cooked.heights);townField.ownerKey=WholeTownOwnerKey;
        townField.debugName="Isekai.Greenfall.DoubleBridge.WholeTownTerrain";
        townField.supportsFallbackCharacters=true;townField.orientedStaticGround=true;
        townField.sampleRevision=std::stoull(std::string(pin.substr(0,16)),nullptr,16)^WholeTownOwnerKey;
        if(!townField.sampleRevision)townField.sampleRevision=1;
        townField.collisionMask=DefaultPhysicsCollisionMask(townField.collisionLayer);
        townSha=std::string(pin);townPrepared=true;
        std::printf("[DoubleBridge] whole town render/collision terrain prepared: %u vertices, %.3fm, sha=%s\n",n*n,spacing,townSha.c_str());
        return true;
    } catch(const std::exception& e) {
        std::fprintf(stderr,"[DoubleBridge] whole town terrain rejected: %s\n",e.what());
        townRenderer.Shutdown();townField={};townSha.clear();
        return false;
    }
}
void EnablePreparedWholeTown(bool enabled){townEnabled=enabled&&townPrepared&&streetEnabled;}
bool WholeTownActive(){return townEnabled;}
static bool StreetAt(float x,float z){return streetEnabled&&x>=StreetSeamX&&z>=streetField.origin.z&&
    z<=streetField.origin.z+(streetField.sampleCount-1u)*streetField.spacing;}
const PhysicsTerrainDesc* PhysicsSurface(){return townEnabled?&townField:(ready?&field:nullptr);}
const PhysicsTerrainDesc* PhysicsSurfaceAt(float x,float z){return !townEnabled&&StreetAt(x,z)?&streetField:PhysicsSurface();}
const char* SourceSha256(){return townEnabled?townSha.c_str():sha.c_str();}
const char* SourceSha256At(float x,float z){return !townEnabled&&StreetAt(x,z)?streetSha.c_str():SourceSha256();}
DrawStats Draw(const RenderFrameContext& ctx) {
    if(townEnabled){townRenderer.Draw(ctx);const auto& stats=townRenderer.GetLastStats();return {stats.drawCalls,stats.drawnIndexCount};}
    using Side=TerrainRenderer::ChunkSide;
    renderer.Draw(ctx,streetEnabled?Side::LowX:Side::All);
    DrawStats stats{renderer.GetLastStats().drawCalls,renderer.GetLastStats().drawnIndexCount};
    if(streetEnabled) {
        streetRenderer.Draw(ctx,Side::HighX);
        stats.drawCalls+=streetRenderer.GetLastStats().drawCalls;
        stats.drawnIndexCount+=streetRenderer.GetLastStats().drawnIndexCount;
    }
    return stats;
}
std::size_t DrawShadow(const ShadowRenderContext& ctx) {
    if(townEnabled)return townRenderer.DrawShadow(ctx);
    using Side=TerrainRenderer::ChunkSide;
    auto calls=renderer.DrawShadow(ctx,streetEnabled?Side::LowX:Side::All);
    if(streetEnabled) calls+=streetRenderer.DrawShadow(ctx,Side::HighX);
    return calls;
}
TerrainRenderer& Renderer(){return townEnabled?townRenderer:renderer;}
TerrainRenderer* SingleDrawRenderer(){
    return townEnabled?&townRenderer:(ready&&!streetEnabled?&renderer:nullptr);
}
TerrainRenderer& RendererAt(float x,float z){return townEnabled?townRenderer:(StreetAt(x,z)?streetRenderer:renderer);}
bool SampleWorldHeight(float x,float z,float& y) {
    if(!ready || !std::isfinite(x)||!std::isfinite(z))return false;
    const auto& current=*PhysicsSurfaceAt(x,z);
    const float u=(x-current.origin.x)/current.spacing,v=(z-current.origin.z)/current.spacing;
    const unsigned n=current.sampleCount;
    if(u<0||v<0||u>n-1||v>n-1)return false;
    const unsigned i=static_cast<unsigned>(u),j=static_cast<unsigned>(v),i1=(std::min)(i+1,n-1),j1=(std::min)(j+1,n-1);
    const auto& h=current.heights;
    y=current.origin.y+WalkableHeightfieldTriangle(h[j*n+i],h[j*n+i1],h[j1*n+i],h[j1*n+i1],u-i,v-j);
    return true;
}
bool RaiseArrivalToSurface(DirectX::XMFLOAT3& position) {
    float groundY=0.0f;
    if (!std::isfinite(position.y)||!SampleWorldHeight(position.x,position.z,groundY)) return false;
    position.y=(std::max)(position.y,groundY);
    return true;
}
void Release(){townEnabled=townPrepared=false;townField={};townSha.clear();townRenderer.Shutdown();streetEnabled=streetPrepared=false;streetField={};streetSourcePath.clear();streetSha.clear();streetRenderer.Shutdown();ready=false;sha.clear();field={};renderer.Shutdown();}
}
