#include "../../GltfRasterCookedPixel.h"
#include "../../PrimitiveRasterCookedPixel.h"
#include "../../TerrainRasterCookedPixel.h"

#include <chrono>
#include <iostream>
#include <string_view>

static_assert(GltfRasterCookedPixel::MatchesRasterPair(L"Res/skinned_pbr_vs.hlsl",GltfRasterCookedPixel::Source));
static_assert(GltfRasterCookedPixel::MatchesRasterPair(L"Res/skinned_pbr_instanced_vs.hlsl",GltfRasterCookedPixel::Source));
static_assert(GltfRasterCookedPixel::MatchesRasterPair(L"Res/skinned_pbr_palette_indexed_vs.hlsl",GltfRasterCookedPixel::Source));
static_assert(!GltfRasterCookedPixel::MatchesRasterPair(L"Res/skinned_pbr_instanced_vs.hlsl",L"Res/gltf_pbr_dxr_ps.hlsl"));
static_assert(!GltfRasterCookedPixel::MatchesRasterPair(L"Res/standard_static_vs.hlsl",GltfRasterCookedPixel::Source));
static_assert(TerrainRasterCookedPixel::MatchesRasterPair(L"Res/terrain_vs.hlsl",TerrainRasterCookedPixel::Standard));
static_assert(TerrainRasterCookedPixel::MatchesRasterPair(L"Res/terrain_vs.hlsl",TerrainRasterCookedPixel::Painted));
static_assert(!TerrainRasterCookedPixel::MatchesRasterPair(L"Res/terrain_vs.hlsl",L"Res/terrain_authored_pbr_pasture_ps.hlsl"));

int wmain(int argc,wchar_t** argv) {
	namespace fs=std::filesystem;
	using namespace GltfRasterCookedPixel;
	if (argc!=4 && argc!=5) return 2; // project root, real Release blob, new directory, optional route
	const std::wstring_view route=argc==5 ? argv[4] : L"gltf";
	const bool primitive=route==L"primitive",standardTerrain=route==L"terrain",paintedTerrain=route==L"terrain-painted";
	if (!primitive && !standardTerrain && !paintedTerrain && route!=L"gltf") return 2;
	const fs::path root=argv[1],release=argv[2],scratch=argv[3];
	const auto source=root/(primitive ? PrimitiveRasterCookedPixel::Source : standardTerrain ? TerrainRasterCookedPixel::Standard :
		paintedTerrain ? TerrainRasterCookedPixel::Painted : Source);
	const auto read=[&](const fs::path& file,const fs::path& resources,ID3DBlob** out) {
		if (standardTerrain) return ReadFreshFor(file,resources,TerrainRasterCookedPixel::StandardDependencies,out);
		if (paintedTerrain) return ReadFreshFor(file,resources,TerrainRasterCookedPixel::PaintedDependencies,out);
		return primitive ? ReadFreshFor(file,resources,PrimitiveRasterCookedPixel::Dependencies,out) : ReadFresh(file,resources,out);
	};
	const auto check=[&](bool good,const char* label) {
		if (!good) std::cerr << "failed: " << label << '\n';
		return good;
	};
	ID3DBlob* actual=nullptr;
	bool ok=check(read(release,root,&actual),"current Release produces a compatible two-target SM5.0 pixel shader");
	if (actual) {
		ID3DBlob* runtime=nullptr;
		const auto compiled=D3DCompileFromFile(source.c_str(),nullptr,D3D_COMPILE_STANDARD_FILE_INCLUDE,"main","ps_5_0",
			D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION,0,&runtime,nullptr);
		ID3DBlob* actualAssembly=nullptr;
		ID3DBlob* referenceAssembly=nullptr;
		const auto instructions=[](ID3DBlob* asmBlob) -> std::string_view {
			if (!asmBlob) return {};
			const std::string_view bytes(static_cast<const char*>(asmBlob->GetBufferPointer()),asmBlob->GetBufferSize());
			const auto start=bytes.find("\nps_5_0");
			return start==std::string_view::npos ? std::string_view{} : bytes.substr(start);
		};
		const bool disassembled=SUCCEEDED(compiled) && runtime &&
			SUCCEEDED(D3DDisassemble(actual->GetBufferPointer(),actual->GetBufferSize(),D3D_DISASM_DISABLE_DEBUG_INFO,nullptr,&actualAssembly)) &&
			SUCCEEDED(D3DDisassemble(runtime->GetBufferPointer(),runtime->GetBufferSize(),D3D_DISASM_DISABLE_DEBUG_INFO,nullptr,&referenceAssembly));
		const auto actualInstructions=instructions(actualAssembly);
		ok=check(disassembled && !actualInstructions.empty() && actualInstructions==instructions(referenceAssembly),
			"raster instructions match original runtime source compilation including declarations and register use") && ok;
		if (referenceAssembly) referenceAssembly->Release();
		if (actualAssembly) actualAssembly->Release();
		if (runtime) runtime->Release();
	}
	if (actual) { actual->Release(); actual=nullptr; }
	ok=check(!read(scratch/L"missing.cso",root,&actual) && !actual,"missing file uses original fallback") && ok;
	ok=check(!read(release,scratch,&actual) && !actual,"missing sources do not authorize cooked") && ok;
	ok=check(!read(source,root,&actual) && !actual,"plain HLSL cannot masquerade as a binary") && ok;
	ID3DBlob* wrong=nullptr;
	static constexpr char vertex[]="float4 main(float4 p : POSITION) : SV_Position { return p; }";
	const auto compiled=D3DCompile(vertex,sizeof(vertex)-1,nullptr,nullptr,nullptr,"main","vs_5_0",
		0,0,&wrong,nullptr);
	ok=check(SUCCEEDED(compiled) && wrong && !HasRasterAbi(wrong),"wrong stage has no raster pixel ABI") && ok;
	if (wrong) wrong->Release();
	std::error_code ec;
	const auto stale=scratch/L"stale.cso";
	fs::copy_file(release,stale,ec);
	if (ec) return 3;
	fs::last_write_time(stale,fs::last_write_time(source)-std::chrono::hours(24),ec);
	ok=check(!ec && !read(stale,root,&actual) && !actual,"a source newer than the blob rejects it") && ok;
	if (actual) actual->Release();
	if (ok) std::cout << (primitive ? "Primitive" : standardTerrain ? "Terrain" : paintedTerrain ? "Painted terrain" : "GLTF") << " (exact instructions)"
		<< " Release raster bytecode: actual ABI, wrong-stage, missing and stale fallbacks passed; no device or game started.\n";
	return ok ? 0 : 1;
}
