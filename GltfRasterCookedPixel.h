#pragma once

#include <windows.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <filesystem>
#include <string>
#include <string_view>

namespace GltfRasterCookedPixel {
inline constexpr wchar_t Source[] = L"Res/gltf_pbr_ps.hlsl";
inline constexpr wchar_t CompiledName[] = L"gltf_pbr_ps.cso";
// These variants change the vertex-side skin inputs only. They all use the
// same unqualified raster PS (no definitions or pipeline-state specialization).
inline constexpr bool MatchesRasterPair(std::wstring_view vertex,std::wstring_view pixel) noexcept {
	return pixel==Source && (vertex==L"Res/skinned_pbr_vs.hlsl" ||
		vertex==L"Res/skinned_pbr_instanced_vs.hlsl" ||
		vertex==L"Res/skinned_pbr_palette_indexed_vs.hlsl");
}
inline constexpr const wchar_t* Dependencies[] = {
	Source,L"Res/forward_indirect_output.hlsli",L"Res/material_specular.hlsli",L"Res/pbr_environment_energy.hlsli",
	L"Res/fixture_dxr_visibility.hlsli",L"Res/shadow_receiver_plane.hlsli",L"Res/fixture_lighting.hlsli",
	L"Res/diffuse_bounce.hlsli"
};

inline bool HasRasterAbi(ID3DBlob* blob) {
	if (!blob || !blob->GetBufferSize()) return false;
	ID3D11ShaderReflection* shader=nullptr;
	const auto reflected=D3DReflect(blob->GetBufferPointer(),blob->GetBufferSize(),
		__uuidof(ID3D11ShaderReflection),reinterpret_cast<void**>(&shader));
	if (FAILED(reflected) || !shader) return false;
	D3D11_SHADER_DESC desc{};
	bool matches=SUCCEEDED(shader->GetDesc(&desc)) && D3D11_SHVER_GET_TYPE(desc.Version)==D3D11_SHVER_PIXEL_SHADER &&
		D3D11_SHVER_GET_MAJOR(desc.Version)==5 && D3D11_SHVER_GET_MINOR(desc.Version)==0;
	unsigned colorMask=0;
	for (UINT i=0;matches && i<desc.OutputParameters;++i) {
		D3D11_SIGNATURE_PARAMETER_DESC output{};
		if (FAILED(shader->GetOutputParameterDesc(i,&output))) { matches=false; break; }
		if (output.SystemValueType==D3D_NAME_TARGET && output.SemanticIndex<2)
			colorMask|=1u<<output.SemanticIndex;
	}
	shader->Release();
	return matches && colorMask==3u;
}

template<std::size_t N>
inline bool ReadFreshFor(const std::filesystem::path& file,const std::filesystem::path& resourceRoot,
	const wchar_t* const (&dependencies)[N],ID3DBlob** out) {
	if (!out) return false;
	std::error_code error;
	const auto stamp=std::filesystem::last_write_time(file,error);
	if (error) return false;
	for (const auto source:dependencies) {
		const auto modified=std::filesystem::last_write_time(resourceRoot/source,error);
		if (error || modified>stamp) return false;
	}
	ID3DBlob* blob=nullptr;
	const auto loaded=D3DReadFileToBlob(file.c_str(),&blob);
	if (FAILED(loaded) || !HasRasterAbi(blob)) {
		if (blob) blob->Release();
		return false;
	}
	*out=blob;
	return true;
}

inline bool ReadFresh(const std::filesystem::path& file,const std::filesystem::path& resourceRoot,ID3DBlob** out) {
	return ReadFreshFor(file,resourceRoot,Dependencies,out);
}

template<std::size_t N>
inline bool ReadBesideExecutableFor(const wchar_t* compiledName,const wchar_t* const (&dependencies)[N],ID3DBlob** out) {
	std::wstring image(32768,L'\0');
	const DWORD length=GetModuleFileNameW(nullptr,image.data(),static_cast<DWORD>(image.size()));
	if (!length || length>=image.size()) return false;
	image.resize(length);
	return ReadFreshFor(std::filesystem::path(image).parent_path()/compiledName,{},dependencies,out);
}

inline bool ReadBesideExecutable(ID3DBlob** out) {
	return ReadBesideExecutableFor(CompiledName,Dependencies,out);
}
}
