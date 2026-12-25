#pragma once
// Shared FXC inputs for the water solver, terrain and free-flight renderer.
// A package is an ordinary DXBC shader with its input digest in PRIV.
#include "CrownShader.h"
#include "LegionDeviceShaders.h"
#include "DxrPixelShader.h"

namespace CrownWaterPrograms {
using Microsoft::WRL::ComPtr;
inline constexpr D3D_SHADER_MACRO switches[]={
    {"CROWN_CULL","1"},{"CROWN_WATER_LAYERS","1"},{"CROWN_WATER_STRIP","1"},{nullptr,nullptr}
};
struct Program {
    const wchar_t* file;
    const D3D_SHADER_MACRO* macros;
    const char* entry;
    const char* profile;
    UINT flags;

    std::wstring Filename() const {
        std::string id=std::string("crown_")+entry+"_"+profile+".cso";
        return std::wstring(id.begin(),id.end());
    }
    bool Key(CrownShader::Digest& key) const {
        return CrownShader::Inputs(file,macros,entry,profile,flags,key,true);
    }
    static bool Matches(ID3DBlob* code,const CrownShader::Digest& key) {
        ComPtr<ID3DBlob> part;
        return code && SUCCEEDED(D3DGetBlobPart(code->GetBufferPointer(),code->GetBufferSize(),
            D3D_BLOB_PRIVATE_DATA,0,&part)) && part->GetBufferSize()==key.size() &&
            !std::memcmp(key.data(),part->GetBufferPointer(),key.size());
    }
    HRESULT Load(ComPtr<ID3DBlob>& code,ComPtr<ID3DBlob>& messages) const {
        const auto start=GetTickCount64();
        CrownShader::Digest key;
        if(LegionDevice::LoadShader(Filename().c_str(),code) && Key(key) && Matches(code.Get(),key)){
            std::printf("[CrownFXC] %s packaged %llu ms\n",entry,GetTickCount64()-start);
            return S_OK;
        }
        code.Reset();
        return CrownShader::Compile(file,macros,entry,profile,flags,&code,&messages);
    }
};

// The solver alone resolves ripple links (AI_NAV_WATER_WAVE_LINKS); an
// older executable compiles the same source without them.
inline constexpr D3D_SHADER_MACRO solverSwitches[]={
    {"CROWN_WATER_LAYERS","1"},{"CROWN_WATER_STRIP","1"},{"CROWN_WAVE_LINKS","1"},{nullptr,nullptr}
};
constexpr Program Solver(const char* name){
    return {L"Res/physics_water.hlsl",solverSwitches,name,"cs_5_1",D3DCOMPILE_OPTIMIZATION_LEVEL3};
}
// Test build only (AI_NAV_WATER_WAVE_LIVELY): longer-lived ripples raised
// by the current. Packaged shaders keep Solver(); this compiles at load.
inline constexpr D3D_SHADER_MACRO livelySwitches[]={
    {"CROWN_WATER_LAYERS","1"},{"CROWN_WATER_STRIP","1"},{"CROWN_WAVE_LINKS","1"},{"CROWN_WAVE_LIVELY","1"},{nullptr,nullptr}
};
constexpr Program LivelySolver(const char* name){
    return {L"Res/physics_water.hlsl",livelySwitches,name,"cs_5_1",D3DCOMPILE_OPTIMIZATION_LEVEL3};
}
inline constexpr D3D_SHADER_MACRO sharedSwitches[]={
    {"CROWN_WATER_LAYERS","1"},{"CROWN_WATER_STRIP","1"},{"CROWN_WAVE_LINKS","1"},{"CROWN_NEAR_WAVES","1"},{"CROWN_FLIP","1"},{nullptr,nullptr}
};
// Same, for the depth update that shares its columns with the particles.
constexpr Program SharedSolver(const char* name){
    return {L"Res/physics_water.hlsl",sharedSwitches,name,"cs_5_1",D3DCOMPILE_OPTIMIZATION_LEVEL3};
}
// AI_NAV_WATER_PURE (test build, DX12_CROWN_PURE_WATER=1). Only the depth
// field, the 3-D particles and the sheet that leaves a brink. Everything that
// stood in for real water before is off: drops, spray, crests, fans, spouts.
inline constexpr D3D_SHADER_MACRO pureSwitches[]={
    {"CROWN_WATER_LAYERS","1"},{"CROWN_WATER_STRIP","1"},{"CROWN_WAVE_LINKS","1"},{"CROWN_NEAR_WAVES","1"},{"CROWN_FLIP","1"},{"CROWN_PURE","1"},{nullptr,nullptr}
};
constexpr Program PureSolver(const char* name){
    return {L"Res/physics_water.hlsl",pureSwitches,name,"cs_5_1",D3DCOMPILE_OPTIMIZATION_LEVEL3};
}
// The 3-D particle water near the camera (AI_NAV_WATER_FLIP, test build).
inline constexpr D3D_SHADER_MACRO particleSwitches[]={
    {"CROWN_WATER_STRIP","1"},{"CROWN_WAVE_LINKS","1"},{"CROWN_NEAR_WAVES","1"},{"CROWN_FLIP","1"},{nullptr,nullptr}
};
constexpr Program Particles(const char* name){
    return {L"Res/physics_flip.hlsl",particleSwitches,name,"cs_5_1",D3DCOMPILE_OPTIMIZATION_LEVEL3};
}
// Waves with their true speeds around it (AI_NAV_WATER_SWELL, test build).
constexpr Program Swell(const char* name){
    return {L"Res/physics_swell.hlsl",particleSwitches,name,"cs_5_1",D3DCOMPILE_OPTIMIZATION_LEVEL3};
}
// Water over an edge as parcels (AI_NAV_WATER_BRINK, test build).
constexpr Program Nappe(const char* name){
    return {L"Res/physics_nappe.hlsl",particleSwitches,name,"cs_5_1",D3DCOMPILE_OPTIMIZATION_LEVEL3};
}
constexpr Program Ground(const char* name,const char* profile){
    return {L"Res/crown_ground.hlsl",profile[0]=='c'?switches:switches+1,name,profile,
            D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_ENABLE_STRICTNESS};
}
// The order matches the GPU profiler and kernel dispatch table.
inline constexpr const char* kernels[]={
    "Faces","Limit","Depth","Summary","ClearBlocks","Footprint","Reset","CloseSeams","OpenArea",
    "Reconstruct","BeginDrops","MoveDrops","MoveFalls","BinFalls","ClearDye","FillReservoir","SpreadWaves","ScreenFaces",
    "NearScroll","NearWaves"
};
// Follows them in the kernel table; test build only, so it is not packaged.
inline constexpr const char* soakKernel="WaterSoak";
// The water surface reads the near ripple grid (AI_NAV_WATER_NEAR_WAVES).
inline constexpr D3D_SHADER_MACRO nearSurface[]={
    {"CROWN_WATER_LAYERS","1"},{"CROWN_WATER_STRIP","1"},{"CROWN_NEAR_WAVES","1"},{nullptr,nullptr}
};
// The particle water draws with its own programs; the sheet skips its columns.
inline constexpr D3D_SHADER_MACRO flipSurface[]={
    {"CROWN_WATER_LAYERS","1"},{"CROWN_WATER_STRIP","1"},{"CROWN_NEAR_WAVES","1"},{"CROWN_FLIP","1"},{nullptr,nullptr}
};
constexpr Program Bead(const char* name,const char* profile){
    return {L"Res/crown_ground.hlsl",flipSurface,name,profile,D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_ENABLE_STRICTNESS};
}
// AI_NAV_WATER_DRAPE_MESH. Two entries of Res/crown_drape_mesh.hlsl, compiled by
// DXC and kept beside those of FXC. False: no such compiler, or an error.
inline bool DrapeMesh(ComPtr<ID3DBlob>& mesh,ComPtr<ID3DBlob>& pixel) {
    constexpr auto file=L"Res/crown_drape_mesh.hlsl";
    const auto dir=CrownShader::Directory();
    CrownShader::Digest key{};
    const bool keyed=!dir.empty()&&CrownShader::Inputs(file,nullptr,"DrapeMS","ms_6_5",1,key);
    const auto load=[&](const char* entry,const wchar_t* wide,const char* profile,const wchar_t* target,ComPtr<ID3DBlob>& code){
        const auto start=GetTickCount64();
        const auto family=CrownShader::Family(file,entry,profile),path=dir+family+CrownShader::Version(key);
        ComPtr<ID3DBlob> none;
        if(keyed&&CrownShader::Read(path,key,code.ReleaseAndGetAddressOf(),&none))return true;
        const auto built=DxrPixelShader::CompileEntry(file,target,nullptr,entry,wide,L"2018",nullptr,false);
        if(!built||FAILED(D3DCreateBlob(built->GetBufferSize(),code.ReleaseAndGetAddressOf())))return false;
        std::memcpy(code->GetBufferPointer(),built->GetBufferPointer(),built->GetBufferSize());
        if(keyed){CrownShader::Write(path,key,built.Get(),nullptr);CrownShader::Prune(dir,family,4);}
        std::printf("[CrownDXC] %s compiled %llu ms\n",entry,GetTickCount64()-start);
        return true;
    };
    return load("DrapeMS",L"DrapeMS","ms_6_5",L"ms_6_5",mesh)&&load("DrapePS",L"DrapePS","ps_6_5",L"ps_6_5",pixel);
}
inline constexpr Program beads[]={
    Bead("SheetPS","ps_5_1"),Bead("FlipVS","vs_5_1"),Bead("FlipPS","ps_5_1"),
    Bead("FlipSmoothXPS","ps_5_1"),Bead("FlipSmoothYPS","ps_5_1"),Bead("FlipResolvePS","ps_5_1"),
    Bead("FallVS","vs_5_1"),Bead("FallPS","ps_5_1"),Bead("ResolveFallPS","ps_5_1"),
    Bead("FilmVS","vs_5_1"),Bead("FilmPS","ps_5_1"),Bead("DripVS","vs_5_1"),Bead("DripPS","ps_5_1"),
    Bead("WaterVS","vs_5_1"),Bead("WaveHS","hs_5_1"),Bead("WaveDS","ds_5_1"),
    Bead("FrothVS","vs_5_1"),Bead("FrothPS","ps_5_1"),Bead("DropTornVS","vs_5_1"),Bead("DropPS","ps_5_1"),
    Bead("SprayVS","vs_5_1"),Bead("SprayPS","ps_5_1"),Bead("FlipAloftPS","ps_5_1"),Bead("ContactPS","ps_5_1"),
    Bead("ShedVS","vs_5_1"),Bead("MistVS","vs_5_1"),Bead("MistTornVS","vs_5_1"),Bead("MistPS","ps_5_1"),Bead("ResolveMistPS","ps_5_1"),Bead("FallTablePS","ps_5_1"),
    Bead("DrapeVS","vs_5_1"),Bead("DrapePS","ps_5_1"),Bead("MistCrestVS","vs_5_1"),Bead("MistFootVS","vs_5_1"),
    Bead("DropPuffVS","vs_5_1"),Bead("DropCrestVS","vs_5_1"),Bead("DropFootVS","vs_5_1"),Bead("SheetMaskPS","ps_5_1"),
    Bead("SheetCalmPS","ps_5_1"),Bead("WaveCalmHS","hs_5_1"),Bead("WaveFallHS","hs_5_1"),Bead("SwirlTablePS","ps_5_1"),Bead("HoleTablePS","ps_5_1"),
    Bead("FlipTileVS","vs_5_1"),Bead("FlipTilesPS","ps_5_1")
};
// The ground with the banks that soak and crack (AI_NAV_WATER_SOAK).
inline constexpr D3D_SHADER_MACRO soakSurface[]={
    {"CROWN_WATER_LAYERS","1"},{"CROWN_WATER_STRIP","1"},{"CROWN_NEAR_WAVES","1"},{"CROWN_FLIP","1"},{"CROWN_SOAK","1"},{nullptr,nullptr}
};
constexpr Program Bank(const char* name,const char* profile){
    return {L"Res/crown_ground.hlsl",soakSurface,name,profile,D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_ENABLE_STRICTNESS};
}
inline constexpr Program banks[]={Bank("SurfaceVS","vs_5_1"),Bank("SurfacePS","ps_5_1"),Bank("BankVS","vs_5_1")};
inline constexpr Program ground[]={
    Ground("SelectTiles","cs_5_1"),Ground("SurfaceVS","vs_5_1"),Ground("SurfacePS","ps_5_1"),
    Ground("CasterVS","vs_5_1"),Ground("SelectWater","cs_5_1"),Ground("WaterVS","vs_5_1"),
    Program{L"Res/crown_ground.hlsl",nearSurface,"WaterPS","ps_5_1",D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_ENABLE_STRICTNESS},
    Ground("SprayVS","vs_5_1"),Ground("SprayPS","ps_5_1"),Ground("FallVS","vs_5_1"),Ground("FallPS","ps_5_1"),
    Ground("ProbeVS","vs_5_1"),Ground("ProbePS","ps_5_1"),Ground("WaterTablePS","ps_5_1"),
    Ground("ResolveFallVS","vs_5_1"),Ground("ResolveFallPS","ps_5_1"),
    Program{L"Res/crown_ground.hlsl",nearSurface,"BreezeTablePS","ps_5_1",D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_ENABLE_STRICTNESS}
};
} // namespace CrownWaterPrograms
