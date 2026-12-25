/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "EffectsRenderer.h"
#include "VfxSourceGeometryCache.h"

#include "Camera.h"
#include "D3D12ComputeBufferUtils.h"
#include "DescriptorAllocator.h"
#include "UploadManager.h"
#include "DebugRuntimeSettings.h"
#include "RenderFrameContext.h"
#include "RuntimeEnvironment.h"
#include "Utils.h"
#include "ViewFrustumCulling.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <vector>

using namespace DirectX;

static_assert(sizeof(EffectsRenderer::EffectInstance) == 192u,
	"EffectInstance must match the HLSL structured/input layout.");

namespace {
	struct EffectsConstants {
		XMFLOAT4X4 projection = {};
		XMFLOAT4X4 view = {};
		XMFLOAT4 viewportParams = {};
		XMFLOAT4 gbufferParams = {};
	};
	struct EffectsGpuCullConstants {
		XMFLOAT4X4 projection = {};
		XMFLOAT4X4 view = {};
		XMFLOAT4 groupStarts = {};
		XMFLOAT4 groupCounts = {};
		uint32_t instanceCount = 0;
		uint32_t frustumCullingEnabled = 1;
		uint32_t padding[2] = {};
	};
	struct alignas(16) GpuEffectParticle {
		XMFLOAT4 positionAge = {};
		XMFLOAT4 ribbonEndReserved = {};
		XMFLOAT4 velocityLifetime = {};
		XMFLOAT4 colorBase = {};
		XMFLOAT4 colorStart = {};
		XMFLOAT4 colorMid = {};
		XMFLOAT4 colorEnd = {};
		XMFLOAT4 sizeParams = {};
		XMFLOAT4 curveTimes = {};
		XMFLOAT4 physicsParams = {};
		XMFLOAT4 geometryParams = {};
		XMFLOAT4 materialParams = {};
		XMFLOAT4 emissiveCurve = {};
		XMFLOAT4 dissolveCurve = {};
		XMFLOAT4 distortionCurve = {};
		XMFLOAT4 uvStartMid = {};
		XMFLOAT4 uvEndCurrent = {};
		XMFLOAT4 moduleOriginPhase = {};
		XMFLOAT4 moduleParams0 = {};
		XMFLOAT4 moduleParams1 = {};
		XMFLOAT4 moduleParams2 = {};
		XMFLOAT4 axisRight = {};
		XMFLOAT4 axisUp = {};
		XMUINT4 atlasMaterial0 = {};
		XMUINT4 atlasMaterial1 = {};
		XMUINT4 topology0 = {};
		XMUINT4 topology1 = {};
		XMUINT4 identity = {};
	};
	struct alignas(16) GpuEffectSpawnCommand {
		GpuEffectParticle particle = {};
		XMFLOAT4 origin = {};
		XMFLOAT4 tangent = {};
		XMFLOAT4 normal = {};
		XMFLOAT4 forward = {};
		XMFLOAT4 localOffset = {};
		XMFLOAT4 localJitter = {};
		XMFLOAT4 velocityCoverage = {};
		XMFLOAT4 coverageParams = {};
		XMUINT4 dispatchParams = {};
	};
	struct alignas(16) EffectsGpuParticleConstants {
		XMFLOAT4X4 projection = {};
		XMFLOAT4X4 view = {};
		XMFLOAT4 cameraRight = {};
		XMFLOAT4 cameraUp = {};
		XMFLOAT4 cameraForward = {};
		XMFLOAT4 cameraPosition = {};
		XMFLOAT4 viewport = {};
		XMFLOAT4 tuning = {};
		XMUINT4 counts = {};
		XMUINT4 spawnInfo = {};
	};
	static_assert(sizeof(GpuEffectParticle) == 448u, "GpuEffectParticle must match effects_particle_pool_cs.hlsl");
	static_assert(static_cast<uint32_t>(VfxSortMode::None) == 0u &&
		static_cast<uint32_t>(VfxSortMode::DepthBackToFront) == 1u &&
		static_cast<uint32_t>(VfxSortMode::AgeAscending) == 2u &&
		static_cast<uint32_t>(VfxSortMode::AgeDescending) == 3u, "GPU particle sort mode ABI");
	static_assert(sizeof(GpuEffectSpawnCommand) == 592u, "GpuEffectSpawnCommand must match effects_particle_pool_cs.hlsl");
	constexpr uint32_t kEffectsGpuCullThreadGroupSize = 128u;
	constexpr uint32_t kEffectsGpuDrawGroupCount = 4u;
	constexpr uint32_t kEffectsGpuCullDescriptorCount = 2u;
	constexpr uint32_t kEffectsGpuParticleThreadGroupSize = 128u;
	constexpr uint32_t kEffectsGpuParticleDescriptorCount = 7u;
	constexpr uint32_t kEffectsGpuParticleAlphaBucketCount = 8u;
	constexpr uint32_t kEffectsGpuParticleDrawGroupCount = 2u + kEffectsGpuParticleAlphaBucketCount * 2u;
	constexpr size_t kEffectsGpuParticleDefaultCapacity = 131072u;
	constexpr size_t kEffectsGpuParticleMaximumCapacity = 131072u;
	// A single battlefield impact graph contributes several compact spawn commands.
	// 16K keeps simultaneous 500v500 compound graphs from truncating the command
	// stream while particles themselves remain in the persistent GPU pool.
	constexpr size_t kEffectsGpuParticleSpawnCapacity = 16384u;
	// Below this count, compute dispatch + UAV barriers + ExecuteIndirect cost more
	// than the visibility work they save. Geometry is still GPU-instanced.
	constexpr size_t kEffectsGpuCullMinimumInstances = 2048u;
	// Warm every texture used by the battlefield compound graphs before the first
	// particle. Fire/electric/mystic used to fall back to the generic atlas in the
	// fast shader and could also hitch on their first spell cast.
	constexpr std::array<uint32_t, 8> kBattlefieldVfxWarmTextureSlots = {
		2u, 3u, 4u, 5u, 6u, 52u, 55u, 59u
	};

	D3D12_RESOURCE_DESC MakeBufferDesc(UINT64 byteSize) {
		D3D12_RESOURCE_DESC desc = {};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		desc.Width = byteSize;
		desc.Height = 1;
		desc.DepthOrArraySize = 1;
		desc.MipLevels = 1;
		desc.Format = DXGI_FORMAT_UNKNOWN;
		desc.SampleDesc.Count = 1;
		desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		desc.Flags = D3D12_RESOURCE_FLAG_NONE;
		return desc;
	}

	D3D12_BLEND_DESC MakeAdditiveBlendDesc() {
		D3D12_BLEND_DESC blend = {};
		D3D12_RENDER_TARGET_BLEND_DESC rt = {};
		rt.BlendEnable = TRUE;
		rt.LogicOpEnable = FALSE;
		rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		rt.DestBlend = D3D12_BLEND_ONE;
		rt.BlendOp = D3D12_BLEND_OP_ADD;
		rt.SrcBlendAlpha = D3D12_BLEND_ONE;
		rt.DestBlendAlpha = D3D12_BLEND_ONE;
		rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		rt.LogicOp = D3D12_LOGIC_OP_NOOP;
		rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
		for (int i = 0; i < 8; ++i) {
			blend.RenderTarget[i] = rt;
		}
		return blend;
	}

	D3D12_BLEND_DESC MakeAlphaBlendDesc() {
		D3D12_BLEND_DESC blend = {};
		D3D12_RENDER_TARGET_BLEND_DESC rt = {};
		rt.BlendEnable = TRUE;
		rt.LogicOpEnable = FALSE;
		rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
		rt.BlendOp = D3D12_BLEND_OP_ADD;
		rt.SrcBlendAlpha = D3D12_BLEND_ONE;
		rt.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
		rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		rt.LogicOp = D3D12_LOGIC_OP_NOOP;
		rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
		for (int i = 0; i < 8; ++i) {
			blend.RenderTarget[i] = rt;
		}
		return blend;
	}

	D3D12_RASTERIZER_DESC MakeRasterizerDesc() {
		D3D12_RASTERIZER_DESC raster = {};
		raster.FillMode = D3D12_FILL_MODE_SOLID;
		raster.CullMode = D3D12_CULL_MODE_NONE;
		raster.FrontCounterClockwise = FALSE;
		raster.DepthClipEnable = TRUE;
		return raster;
	}

	D3D12_DEPTH_STENCIL_DESC MakeDepthStencilDesc() {
		D3D12_DEPTH_STENCIL_DESC depth = {};
		depth.DepthEnable = FALSE;
		depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
		depth.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
		depth.StencilEnable = FALSE;
		return depth;
	}

	DXGI_FORMAT ResolveSrvFormat(ID3D12Resource* texture, DXGI_FORMAT requestedFormat) {
		if (requestedFormat != DXGI_FORMAT_UNKNOWN) {
			return requestedFormat;
		}
		return texture ? texture->GetDesc().Format : DXGI_FORMAT_UNKNOWN;
	}

	void WriteTexture2DSrv(ID3D12Resource* texture, DXGI_FORMAT format, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Format = ResolveSrvFormat(texture, format);
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D.MostDetailedMip = 0;
		srvDesc.Texture2D.MipLevels = texture ? texture->GetDesc().MipLevels : 1;
		srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;
		// A null resource still requires a typed view description in D3D12.
		GetDirect3DDevice()->CreateShaderResourceView(texture, &srvDesc, handle);
	}

	float EvaluateParticleSize(const EffectParticle& particle, float t) {
		if (!particle.useSizeOverLife) {
			return particle.startSize + (particle.endSize - particle.startSize) * t;
		}
		const float midTime = (std::max)(0.001f, (std::min)(particle.sizeMidTime, 0.999f));
		if (t <= midTime) {
			return particle.startSize + (particle.midSize - particle.startSize) * (t / midTime);
		}
		return particle.midSize + (particle.endSize - particle.midSize) * ((t - midTime) / (1.0f - midTime));
	}

	D3D12_CPU_DESCRIPTOR_HANDLE OffsetCpuHandle(D3D12_CPU_DESCRIPTOR_HANDLE handle, UINT descriptorSize, UINT offset) {
		handle.ptr += static_cast<SIZE_T>(descriptorSize) * offset;
		return handle;
	}

	constexpr UINT kEffectsMainAtlasSrv = 0;
	constexpr UINT kEffectsSlashRibbonSrv = 1;
	constexpr UINT kEffectsSlashSparkSrv = 2;
	constexpr UINT kEffectsSlashElectricSrv = 3;
	constexpr UINT kEffectsSlashFireSrv = 4;
	constexpr UINT kEffectsSlashCloudSrv = 5;
	constexpr UINT kEffectsSlashGalaxySrv = 6;
	constexpr UINT kEffectsSlashIceSrv = 7;
	constexpr UINT kEffectsSlashWaterSrv = 8;
	constexpr UINT kEffectsSlashRockSrv = 9;
	constexpr UINT kEffectsSlashNoiseSrv = 10;
	constexpr UINT kEffectsSlashNormalSrv = 11;
	constexpr UINT kEffectsSlashFlowSrv = 12;
	constexpr UINT kEffectsSlashTrailGenericSrv = 13;
	constexpr UINT kEffectsSlashTrailFireSrv = 14;
	constexpr UINT kEffectsSlashTrailDarkSrv = 15;
	constexpr UINT kEffectsSlashTrailIceSrv = 16;
	constexpr UINT kEffectsSlashTrailWindSrv = 17;
	constexpr UINT kEffectsSlashAuraSrv = 18;
	constexpr UINT kEffectsSlashSparkMaterialSrv = 19;
	constexpr UINT kEffectsSlashElectricMaterialSrv = 20;
	constexpr UINT kEffectsSlashGlowDarkSrv = 21;
	constexpr UINT kEffectsSlashWaterMaterialSrv = 22;
	constexpr UINT kEffectsSlashRockMaterialSrv = 23;
	constexpr UINT kEffectsSlashOilFireMaterialSrv = 24;
	constexpr UINT kEffectsSlashTrailMysticSrv = 25;
	constexpr UINT kEffectsSlashTrailRockSrv = 26;
	constexpr UINT kEffectsSlashTrailDistortSrv = 27;
	constexpr UINT kEffectsSlashTrailDistort2Srv = 28;
	constexpr UINT kEffectsSlashTrailDistortWindSrv = 29;
	constexpr UINT kEffectsSlashHelixSrv = 30;
	constexpr UINT kEffectsSlashMeshCurveSrv = 31;
	constexpr UINT kEffectsSlashMesh2Srv = 32;
	constexpr UINT kEffectsSlashTrailInstSrv = 33;
	constexpr UINT kEffectsSlashTrailMysticInstSrv = 34;
	constexpr UINT kEffectsSlashTrailRockInstSrv = 35;
	constexpr UINT kEffectsSlashTrailWindInstSrv = 36;
	constexpr UINT kEffectsSlashElecOrbSrv = 37;
	constexpr UINT kEffectsSlashWeaponFireSrv = 38;
	constexpr UINT kEffectsSlashWeaponElectricSrv = 39;
	constexpr UINT kEffectsSlashWeaponIceSrv = 40;
	constexpr UINT kEffectsSlashWeaponDarkSrv = 41;
	constexpr UINT kEffectsSlashWeaponCosmoSrv = 42;
	constexpr UINT kEffectsSlashWeaponRockSandSrv = 43;
	constexpr UINT kEffectsSlashWeaponWaterSrv = 44;
	constexpr UINT kEffectsSlashWeaponWindSrv = 45;
	constexpr UINT kEffectsSlashSmokeSrv = 46;
	constexpr UINT kEffectsSlashSmokeInstSrv = 47;
	constexpr UINT kEffectsSlashWaterGroundAttackSrv = 48;
	constexpr UINT kEffectsSlashFractalNoise02Srv = 49;
	constexpr UINT kEffectsSlashFractalNoiseM05Srv = 50;
	constexpr UINT kEffectsSlashNoiseFractal04Srv = 51;
	constexpr UINT kEffectsSlashMicroNoiseSrv = 52;
	constexpr UINT kEffectsSlashIceNormalSrv = 53;
	constexpr UINT kEffectsSlashIce4Srv = 54;
	constexpr UINT kEffectsSlashRaindropSplashSrv = 55;
	constexpr UINT kEffectsSlashBlurredNoiseSrv = 56;
	constexpr UINT kEffectsSlashWindRectSrv = 57;
	constexpr UINT kEffectsSlashVoronoiSrv = 58;
	constexpr UINT kEffectsSlashSandSrv = 59;
	constexpr UINT kEffectsSlashNoise03Srv = 60;
	constexpr UINT kEffectsDepthSrv = 61;
	constexpr UINT kEffectsGBufferAlbedoSrv = 62;
	constexpr UINT kEffectsGBufferNormalRoughnessSrv = 63;
	constexpr UINT kEffectsGBufferMaterialSrv = 64;
	constexpr UINT kEffectsSrvCount = 65;
	constexpr UINT kSourceTextureCapacity = 32;
	// The existing 0..64 table is immutable. t65 is separately rebound to a
	// single immutable content-addressed SRV per draw (SM5 compatible).
	constexpr UINT kSourceHeapSize = kEffectsSrvCount + kSourceTextureCapacity;

	const wchar_t* EffectsTexturePath(uint32_t slot) {
		switch (slot) {
#define ISEKAI_EFFECT_TEXTURE(id, name, path) case id: return L##path;
#include "Res/effects_texture_catalog.inc"
#undef ISEKAI_EFFECT_TEXTURE
		default: return nullptr;
		}
	}

	void WriteDepthSrv(ID3D12Resource* texture, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D.MostDetailedMip = 0;
		srvDesc.Texture2D.MipLevels = 1;
		srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;
		GetDirect3DDevice()->CreateShaderResourceView(texture, &srvDesc, handle);
	}

	ID3D12RootSignature* CreateEffectsRootSignature() {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) {
			return nullptr;
		}
		D3D12_DESCRIPTOR_RANGE textureRange = {};
		textureRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		textureRange.NumDescriptors = kEffectsSrvCount;
		textureRange.BaseShaderRegister = 0;
		textureRange.RegisterSpace = 0;
		textureRange.OffsetInDescriptorsFromTableStart = 0;

		D3D12_DESCRIPTOR_RANGE sourceRange = textureRange;
		sourceRange.BaseShaderRegister = kEffectsSrvCount;
		sourceRange.NumDescriptors = 1;
		D3D12_ROOT_PARAMETER rootParameters[3] = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[0].Descriptor.ShaderRegister = 0;
		rootParameters[0].Descriptor.RegisterSpace = 0;
		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[1].DescriptorTable.NumDescriptorRanges = 1;
		rootParameters[1].DescriptorTable.pDescriptorRanges = &textureRange;
		rootParameters[2] = rootParameters[1];
		rootParameters[2].DescriptorTable.pDescriptorRanges = &sourceRange;

		D3D12_STATIC_SAMPLER_DESC sampler = {};
		sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		sampler.MipLODBias = 0.0f;
		sampler.MaxAnisotropy = 1;
		sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
		sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
		sampler.MinLOD = 0.0f;
		sampler.MaxLOD = D3D12_FLOAT32_MAX;
		sampler.ShaderRegister = 0;
		sampler.RegisterSpace = 0;
		sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		// glTF source surfaces accept repeat UVs, unlike the legacy atlas which
		// clamps its tile edges. Keep the two sampler contracts independent.
		D3D12_STATIC_SAMPLER_DESC samplers[] = {sampler, sampler};
		samplers[1].ShaderRegister = 1;
		samplers[1].AddressU = samplers[1].AddressV = samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;

		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters = _countof(rootParameters);
		desc.pParameters = rootParameters;
		desc.NumStaticSamplers = _countof(samplers);
		desc.pStaticSamplers = samplers;
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

		ID3DBlob* signature = nullptr;
		ID3DBlob* error = nullptr;
		HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
		if (FAILED(hr)) {
			if (error) {
				printf("[Effects] Root signature serialize failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
				error->Release();
			}
			return nullptr;
		}
		if (error) {
			error->Release();
		}
		ID3D12RootSignature* rootSignature = nullptr;
		hr = device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&rootSignature));
		signature->Release();
		if (FAILED(hr)) {
			printf("[Effects] Root signature create failed: 0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(rootSignature,
			GpuResourceCategory::GlobalObject,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"Effects.RootSignature");
		return rootSignature;
	}

	ID3D12RootSignature* CreateEffectsGpuCullRootSignature() {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) {
			return nullptr;
		}
		D3D12_DESCRIPTOR_RANGE uavRange = {};
		uavRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
		uavRange.NumDescriptors = 2;
		uavRange.BaseShaderRegister = 0;
		uavRange.OffsetInDescriptorsFromTableStart = 0;
		D3D12_ROOT_PARAMETER parameters[3] = {};
		parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		parameters[0].Descriptor.ShaderRegister = 0;
		parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		parameters[1].Descriptor.ShaderRegister = 0;
		parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		parameters[2].DescriptorTable.NumDescriptorRanges = 1;
		parameters[2].DescriptorTable.pDescriptorRanges = &uavRange;
		parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters = _countof(parameters);
		desc.pParameters = parameters;
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
		ID3DBlob* signature = nullptr;
		ID3DBlob* error = nullptr;
		const HRESULT serializeHr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
		if (FAILED(serializeHr) || !signature) {
			if (error) {
				printf("[Effects] GPU cull root signature failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
				error->Release();
			}
			return nullptr;
		}
		if (error) {
			error->Release();
		}
		ID3D12RootSignature* rootSignature = nullptr;
		const HRESULT createHr = device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&rootSignature));
		signature->Release();
		if (FAILED(createHr) || !rootSignature) {
			return nullptr;
		}
		RegisterGpuResource(rootSignature,
			GpuResourceCategory::GlobalObject,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"Effects.GpuCullRootSignature");
		return rootSignature;
	}

	ID3D12RootSignature* CreateEffectsGpuParticleRootSignature() {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) {
			return nullptr;
		}
		D3D12_DESCRIPTOR_RANGE uavRange = {};
		uavRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
		uavRange.NumDescriptors = 7;
		uavRange.BaseShaderRegister = 0;
		uavRange.OffsetInDescriptorsFromTableStart = 0;
		D3D12_ROOT_PARAMETER parameters[5] = {};
		parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		parameters[0].Descriptor.ShaderRegister = 0;
		parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		parameters[1].Constants.ShaderRegister = 1;
		parameters[1].Constants.Num32BitValues = 4;
		parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		parameters[2].Descriptor.ShaderRegister = 0;
		parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		parameters[3].DescriptorTable.NumDescriptorRanges = 1;
		parameters[3].DescriptorTable.pDescriptorRanges = &uavRange;
		parameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		parameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		parameters[4].Descriptor.ShaderRegister = 1;
		parameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters = _countof(parameters);
		desc.pParameters = parameters;
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
		ID3DBlob* signature = nullptr;
		ID3DBlob* error = nullptr;
		const HRESULT serializeHr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
		if (FAILED(serializeHr) || !signature) {
			if (error) {
				printf("[Effects] GPU particle root signature failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
				error->Release();
			}
			return nullptr;
		}
		if (error) {
			error->Release();
		}
		ID3D12RootSignature* rootSignature = nullptr;
		const HRESULT createHr = device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&rootSignature));
		signature->Release();
		if (FAILED(createHr) || !rootSignature) {
			return nullptr;
		}
		RegisterGpuResource(rootSignature,
			GpuResourceCategory::GlobalObject,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"Effects.GpuParticleRootSignature");
		return rootSignature;
	}

	void WriteRawBufferUav(ID3D12Resource* resource, uint32_t byteSize, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
		D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {};
		desc.Format = DXGI_FORMAT_R32_TYPELESS;
		desc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
		desc.Buffer.FirstElement = 0;
		desc.Buffer.NumElements = byteSize / sizeof(uint32_t);
		desc.Buffer.StructureByteStride = 0;
		desc.Buffer.CounterOffsetInBytes = 0;
		desc.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
		GetDirect3DDevice()->CreateUnorderedAccessView(resource, nullptr, &desc, handle);
	}

	GpuEffectParticle BuildGpuEffectParticle(const EffectParticle& particle) {
		GpuEffectParticle gpu = {};
		gpu.positionAge = { particle.position.x, particle.position.y, particle.position.z, particle.age };
		gpu.ribbonEndReserved = { particle.ribbonNextPosition.x, particle.ribbonNextPosition.y, particle.ribbonNextPosition.z, 0.0f };
		gpu.velocityLifetime = { particle.velocity.x, particle.velocity.y, particle.velocity.z, (std::max)(0.01f, particle.lifetime) };
		gpu.colorBase = particle.color;
		gpu.colorStart = particle.colorStart;
		gpu.colorMid = particle.colorMid;
		gpu.colorEnd = particle.colorEnd;
		gpu.sizeParams = { particle.startSize, particle.midSize, particle.endSize, particle.sizeMidTime };
		gpu.curveTimes = { particle.colorMidTime, particle.emissiveMidTime, particle.dissolveMidTime, particle.distortionMidTime };
		gpu.physicsParams = { particle.gravity, particle.damping, particle.bloomBoost, particle.rotationRadians };
		gpu.geometryParams = { particle.angularVelocity, particle.aspectRatio, particle.softness, particle.depthFade };
		gpu.materialParams = { particle.noiseScale, particle.dissolveStrength, particle.distortionStrength, particle.meshScale };
		gpu.emissiveCurve = { particle.emissiveStart, particle.emissiveMid, particle.emissiveEnd, 0.0f };
		gpu.dissolveCurve = { particle.dissolveStart, particle.dissolveMid, particle.dissolveEnd, 0.0f };
		gpu.distortionCurve = { particle.distortionStart, particle.distortionMid, particle.distortionEnd, 0.0f };
		gpu.uvStartMid = { particle.uvScrollStart.x, particle.uvScrollStart.y, particle.uvScrollMid.x, particle.uvScrollMid.y };
		gpu.uvEndCurrent = { particle.uvScrollEnd.x, particle.uvScrollEnd.y, particle.uvScroll.x, particle.uvScroll.y };
		gpu.moduleOriginPhase = { particle.moduleOrigin.x, particle.moduleOrigin.y, particle.moduleOrigin.z, particle.randomPhase };
		gpu.moduleParams0 = { particle.curlNoiseStrength, particle.curlNoiseFrequency, particle.vortexStrength, particle.vortexRadius };
		gpu.moduleParams1 = { particle.orbitStrength, particle.dynamicMaterialScale, particle.flipbookFps, particle.pulseStrength };
		gpu.moduleParams2 = { particle.flipbookStartFrame, particle.ribbonUvScale, particle.distortionMidTime, particle.uvScrollMidTime };
		gpu.axisRight = { particle.axisRight.x, particle.axisRight.y, particle.axisRight.z, 0.0f };
		gpu.axisUp = { particle.axisUp.x, particle.axisUp.y, particle.axisUp.z, 0.0f };
		gpu.atlasMaterial0 = { particle.atlasBaseIndex, (std::max)(1u, particle.atlasFrameCount), particle.textureSlot, particle.noiseTextureSlot };
		gpu.atlasMaterial1 = { particle.normalTextureSlot, particle.flowTextureSlot, particle.materialFlags, particle.atlasColumns };
		gpu.topology0 = { particle.atlasRows, particle.ribbonId, particle.ribbonSegmentIndex, particle.ribbonSegmentCount };
		const uint32_t packedTypes = static_cast<uint32_t>(particle.shape) |
			(static_cast<uint32_t>(particle.blendMode) << 8u) |
			(static_cast<uint32_t>(particle.facingMode) << 9u) |
			(static_cast<uint32_t>(particle.sortMode) << 10u);
		uint32_t behaviorFlags = 0u;
		behaviorFlags |= particle.useColorOverLife ? (1u << 0u) : 0u;
		behaviorFlags |= particle.useSizeOverLife ? (1u << 1u) : 0u;
		behaviorFlags |= particle.useEmissiveOverLife ? (1u << 2u) : 0u;
		behaviorFlags |= particle.useDissolveOverLife ? (1u << 3u) : 0u;
		behaviorFlags |= particle.useDistortionOverLife ? (1u << 4u) : 0u;
		behaviorFlags |= particle.useUvScrollOverLife ? (1u << 5u) : 0u;
		gpu.topology1 = { particle.meshProxyKind, particle.moduleFlags, packedTypes, behaviorFlags };
		gpu.identity = { particle.moduleSeed, static_cast<uint32_t>(particle.priority), particle.sourceEmitterIndex, particle.sourceEmitterNameHash };
		return gpu;
	}

	GpuEffectSpawnCommand BuildGpuEffectSpawnCommand(
		const EffectParticleSpawnBatch& batch,
		uint32_t firstParticle) {
		GpuEffectSpawnCommand command = {};
		command.particle = BuildGpuEffectParticle(batch.particleTemplate);
		command.origin = { batch.origin.x, batch.origin.y, batch.origin.z, 0.0f };
		if (batch.sourceSpriteProgram != UINT32_MAX) {
			// Reuse unused lanes: do not grow the stride of the entire battlefield GPU pool.
			command.particle.topology1.w |= 1u << 6u;
			command.particle.ribbonEndReserved.w = static_cast<float>(batch.sourceSpriteProgram);
			command.origin.w = batch.sourceEventScale;
		}
		command.tangent = { batch.tangent.x, batch.tangent.y, batch.tangent.z, 0.0f };
		command.normal = { batch.normal.x, batch.normal.y, batch.normal.z, 0.0f };
		command.forward = { batch.forward.x, batch.forward.y, batch.forward.z, 0.0f };
		command.localOffset = { batch.localOffset.x, batch.localOffset.y, batch.localOffset.z, 0.0f };
		command.localJitter = { batch.localJitter.x, batch.localJitter.y, batch.localJitter.z, 0.0f };
		command.velocityCoverage = {
			batch.velocityMin,
			batch.velocityMax,
			batch.velocityConeRadians,
			batch.coverageRadius
		};
		uint32_t flags = 0u;
		flags |= batch.sphericalVelocity ? (1u << 0u) : 0u;
		flags |= batch.coverageScatter ? (1u << 1u) : 0u;
		flags |= batch.exactState ? (1u << 2u) : 0u;
		command.coverageParams = {
			batch.coverageInnerRatio,
			batch.coverageOuterRatio,
			static_cast<float>(flags),
			0.0f
		};
		command.dispatchParams = { firstParticle, batch.count, batch.seed, flags };
		return command;
	}

	ID3D12PipelineState* CreateEffectsPso(ID3D12RootSignature* rootSignature, DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat, bool alphaBlend) {
		(void)depthFormat;
		ID3D12Device* device = GetDirect3DDevice();
		const bool useFullShader = GetEnvironmentFlag(L"DX12_EFFECTS_FULL_SHADER", false);
		GPUProgram* program = GPUProgram::GetGPUProgram(
			L"Res/effects_sprite_vs.hlsl",
			useFullShader ? L"Res/effects_sprite_ps.hlsl" : L"Res/effects_sprite_fast_ps.hlsl");
		if (!device || !rootSignature || !program) {
			return nullptr;
		}
		constexpr D3D12_INPUT_CLASSIFICATION kInstanceData = D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA;
		D3D12_INPUT_ELEMENT_DESC inputElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(EffectsRenderer::EffectInstance, origin), kInstanceData, 1 },
			{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(EffectsRenderer::EffectInstance, axisRight), kInstanceData, 1 },
			{ "NORMAL", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(EffectsRenderer::EffectInstance, axisUp), kInstanceData, 1 },
			{ "NORMAL", 2, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(EffectsRenderer::EffectInstance, axisForward), kInstanceData, 1 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(EffectsRenderer::EffectInstance, drawParams), kInstanceData, 1 },
			{ "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(EffectsRenderer::EffectInstance, color), kInstanceData, 1 },
			{ "COLOR", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(EffectsRenderer::EffectInstance, colorEnd), kInstanceData, 1 },
			{ "TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(EffectsRenderer::EffectInstance, params), kInstanceData, 1 },
			{ "TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(EffectsRenderer::EffectInstance, params2), kInstanceData, 1 },
			{ "TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(EffectsRenderer::EffectInstance, params3), kInstanceData, 1 },
			{ "TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(EffectsRenderer::EffectInstance, params4), kInstanceData, 1 },
			{ "TEXCOORD", 5, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(EffectsRenderer::EffectInstance, params5), kInstanceData, 1 },
			{ "TEXCOORD", 7, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(EffectsRenderer::EffectInstance, params6), kInstanceData, 1 }
		};

		D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
		desc.pRootSignature = rootSignature;
		desc.VS = program->mVertexShader;
		desc.PS = program->mFragmentShader;
		desc.BlendState = alphaBlend ? MakeAlphaBlendDesc() : MakeAdditiveBlendDesc();
		desc.SampleMask = UINT_MAX;
		desc.RasterizerState = MakeRasterizerDesc();
		desc.DepthStencilState = MakeDepthStencilDesc();
		desc.InputLayout = { inputElements, _countof(inputElements) };
		desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		desc.NumRenderTargets = 1;
		desc.RTVFormats[0] = colorFormat == DXGI_FORMAT_UNKNOWN ? GetBackBufferFormat() : colorFormat;
		desc.DSVFormat = DXGI_FORMAT_UNKNOWN;
		desc.SampleDesc.Count = 1;

		ID3D12PipelineState* pso = nullptr;
		const HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
		if (FAILED(hr)) {
			printf("[Effects] %s PSO create failed hr=0x%08X\n",
				alphaBlend ? "Alpha" : "Additive",
				static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(pso,
			GpuResourceCategory::PipelineState,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			alphaBlend ? "Effects.AlphaPso" : "Effects.AdditivePso",
			0);
		return pso;
	}

	XMFLOAT3 Add3(const XMFLOAT3& a, const XMFLOAT3& b) {
		return { a.x + b.x, a.y + b.y, a.z + b.z };
	}

	XMFLOAT3 Scale3(const XMFLOAT3& value, float scale) {
		return { value.x * scale, value.y * scale, value.z * scale };
	}

	float Dot3(const XMFLOAT3& a, const XMFLOAT3& b) {
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}

	XMFLOAT3 Cross3(const XMFLOAT3& a, const XMFLOAT3& b) {
		return {
			a.y * b.z - a.z * b.y,
			a.z * b.x - a.x * b.z,
			a.x * b.y - a.y * b.x
		};
	}

	XMFLOAT3 Normalize3Or(const XMFLOAT3& value, const XMFLOAT3& fallback) {
		const float lenSq = value.x * value.x + value.y * value.y + value.z * value.z;
		if (lenSq <= 0.000001f) {
			return fallback;
		}
		const float invLen = 1.0f / std::sqrt(lenSq);
		return { value.x * invLen, value.y * invLen, value.z * invLen };
	}

	bool ShouldTraceEffectsRenderer() {
		static int cached = -1;
		if (cached < 0) {
			cached = GetEnvironmentFlag(L"DX12_FRAME_PHASE_TRACE", false) ? 1 : 0;
		}
		return cached != 0;
	}

	std::filesystem::path EffectsRendererTracePath() {
		std::wstring configured = GetEnvironmentPath(L"DX12_FRAME_PHASE_TRACE_PATH");
		if (configured.empty()) {
			configured = L"Res/AiBridge/Pipeline/frame_phase_trace.log";
		}
		return std::filesystem::path(configured);
	}

	void TraceEffectsRendererPhase(const char* phase, size_t value = 0) {
		if (!ShouldTraceEffectsRenderer() || !phase) {
			return;
		}
		const std::filesystem::path path = EffectsRendererTracePath();
		static bool ensuredParent = false;
		if (!ensuredParent) {
			std::error_code ec;
			const std::filesystem::path parent = path.parent_path();
			if (!parent.empty()) {
				std::filesystem::create_directories(parent, ec);
			}
			ensuredParent = true;
		}
		std::ofstream out(path, std::ios::app);
		if (!out.is_open()) {
			return;
		}
		out << GetTickCount64()
			<< " effectsPhase=" << phase
			<< " value=" << value
			<< "\n";
	}
}

bool EffectsRenderer::Init() {
	if (!mRootSignature) {
		mRootSignature = CreateEffectsRootSignature();
	}
	if (mScratchInstances.capacity() < 16384u) {
		mScratchInstances.reserve(16384u);
	}
	for (std::vector<const EffectParticle*>& group : mParticleGroupScratch) {
		if (group.capacity() < 4096u) {
			group.reserve(4096u);
		}
	}
	for (std::vector<const EffectParticle*>& ribbons : mRibbonParticleScratch) {
		if (ribbons.capacity() < 1024u) {
			ribbons.reserve(1024u);
		}
	}
	if (mRibbonSegmentScratch.capacity() < 4096u) {
		mRibbonSegmentScratch.reserve(4096u);
	}
	// Allocate and compile the persistent particle pool during scene startup so
	// an impact frame never owns shader compilation or large buffer creation.
	const bool gpuParticleReady = EnsureGpuParticleBuffers(
		static_cast<size_t>((std::max)(128, GetDebugRuntimeSettings().effectsMaxParticles)));
	// The compatibility path allocates upload slices only if a frame uses it.
	if (!gpuParticleReady) {
		EnsureGpuDrivenPipeline();
	}
	return mRootSignature != nullptr;
}

bool EffectsRenderer::EnsureGpuDrivenPipeline() {
	ID3D12Device* device = GetDirect3DDevice();
	if (!device) {
		return false;
	}
	const bool ready = mGpuCullRootSignature && mGpuCullPipelineState && mDrawCommandSignature;
	if (ready) {
		return true;
	}
	if (mGpuCullInitializationAttempted) {
		return false;
	}
	mGpuCullInitializationAttempted = true;
	if (!mGpuCullRootSignature) {
		mGpuCullRootSignature = CreateEffectsGpuCullRootSignature();
	}
	if (!mGpuCullPipelineState && mGpuCullRootSignature) {
		GPUProgram* program = GPUProgram::GetComputeProgram(L"Res/effects_instance_cull_cs.hlsl");
		if (program) {
			mGpuCullPipelineState = GenComputePipelineStateObject(mGpuCullRootSignature, program);
		}
	}
	if (!mDrawCommandSignature) {
		D3D12_INDIRECT_ARGUMENT_DESC argument = {};
		argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
		D3D12_COMMAND_SIGNATURE_DESC desc = {};
		desc.ByteStride = sizeof(D3D12_DRAW_ARGUMENTS);
		desc.NumArgumentDescs = 1;
		desc.pArgumentDescs = &argument;
		if (SUCCEEDED(device->CreateCommandSignature(&desc, nullptr, IID_PPV_ARGS(&mDrawCommandSignature))) && mDrawCommandSignature) {
			RegisterGpuResource(mDrawCommandSignature,
				GpuResourceCategory::GlobalObject,
				GpuResourceOwnerKind::FeatureOwned,
				0,
				"Effects.DrawCommandSignature");
		}
	}
	return mGpuCullRootSignature && mGpuCullPipelineState && mDrawCommandSignature;
}

bool EffectsRenderer::EnsureGpuParticlePipeline() {
	ID3D12Device* device = GetDirect3DDevice();
	if (!device) {
		return false;
	}
	const bool ready = mGpuParticleRootSignature && mGpuParticlePipelineState && mDrawCommandSignature;
	if (ready) {
		return true;
	}
	if (mGpuParticleInitializationAttempted) {
		return false;
	}
	mGpuParticleInitializationAttempted = true;
	mGpuParticleRootSignature = CreateEffectsGpuParticleRootSignature();
	if (mGpuParticleRootSignature) {
		GPUProgram* program = GPUProgram::GetComputeProgram(L"Res/effects_particle_pool_cs.hlsl");
		if (program) {
			mGpuParticlePipelineState = GenComputePipelineStateObject(mGpuParticleRootSignature, program);
		}
	}
	if (!mDrawCommandSignature) {
		D3D12_INDIRECT_ARGUMENT_DESC argument = {};
		argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
		D3D12_COMMAND_SIGNATURE_DESC desc = {};
		desc.ByteStride = sizeof(D3D12_DRAW_ARGUMENTS);
		desc.NumArgumentDescs = 1;
		desc.pArgumentDescs = &argument;
		if (SUCCEEDED(device->CreateCommandSignature(&desc, nullptr, IID_PPV_ARGS(&mDrawCommandSignature))) && mDrawCommandSignature) {
			RegisterGpuResource(mDrawCommandSignature,
				GpuResourceCategory::GlobalObject,
				GpuResourceOwnerKind::FeatureOwned,
				0,
				"Effects.DrawCommandSignature");
		}
	}
	return mGpuParticleRootSignature && mGpuParticlePipelineState && mDrawCommandSignature;
}

bool EffectsRenderer::EnsureGpuParticleBuffers(size_t requestedCapacity) {
	if (!EnsureGpuParticlePipeline()) {
		return false;
	}
	const size_t targetCapacity = (std::min)(
		kEffectsGpuParticleMaximumCapacity,
		(std::max)(kEffectsGpuParticleDefaultCapacity, requestedCapacity));
	if (mGpuParticleCapacity != 0u) {
		return mGpuParticlePool && mGpuAliveIndices[0] && mGpuAliveIndices[1] &&
			mGpuDeadIndices && mGpuParticleCounters && mGpuParticleInstances &&
			mGpuParticleIndirectArgs;
	}
	mGpuParticlePool = D3D12CreateDefaultBuffer(
		static_cast<uint64_t>(targetCapacity) * sizeof(GpuEffectParticle),
		D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
		D3D12_RESOURCE_STATE_COMMON,
		GpuResourceOwnerKind::FeatureOwned,
		"Effects.GpuParticlePool",
		L"Effects GPU Particle Pool");
	for (uint32_t i = 0; i < 2u; ++i) {
		mGpuAliveIndices[i] = D3D12CreateDefaultBuffer(
			static_cast<uint64_t>(targetCapacity) * sizeof(uint32_t),
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COMMON,
			GpuResourceOwnerKind::FeatureOwned,
			i == 0u ? "Effects.GpuAliveA" : "Effects.GpuAliveB",
			i == 0u ? L"Effects GPU Alive List A" : L"Effects GPU Alive List B");
	}
	mGpuDeadIndices = D3D12CreateDefaultBuffer(
		static_cast<uint64_t>(targetCapacity) * sizeof(uint32_t),
		D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
		D3D12_RESOURCE_STATE_COMMON,
		GpuResourceOwnerKind::FeatureOwned,
		"Effects.GpuDeadList",
		L"Effects GPU Dead List");
	mGpuParticleCounters = D3D12CreateDefaultBuffer(
		64u,
		D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
		D3D12_RESOURCE_STATE_COMMON,
		GpuResourceOwnerKind::FeatureOwned,
		"Effects.GpuParticleCounters",
		L"Effects GPU Particle Counters");
	mGpuParticleInstances = D3D12CreateDefaultBuffer(
		static_cast<uint64_t>(targetCapacity) * 4u * sizeof(EffectInstance),
		D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
		D3D12_RESOURCE_STATE_COMMON,
		GpuResourceOwnerKind::FeatureOwned,
		"Effects.GpuParticleInstances",
		L"Effects GPU Particle Instances");
	mGpuParticleIndirectArgs = D3D12CreateDefaultBuffer(
		static_cast<uint64_t>(kEffectsGpuParticleDrawGroupCount) * sizeof(D3D12_DRAW_ARGUMENTS),
		D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
		D3D12_RESOURCE_STATE_COMMON,
		GpuResourceOwnerKind::FeatureOwned,
		"Effects.GpuParticleIndirectArgs",
		L"Effects GPU Particle Indirect Arguments");
	const bool buffersReady = mGpuParticlePool && mGpuAliveIndices[0] && mGpuAliveIndices[1] &&
		mGpuDeadIndices && mGpuParticleCounters && mGpuParticleInstances && mGpuParticleIndirectArgs;
	if (!buffersReady) {
		return false;
	}
	mGpuParticleCapacity = targetCapacity;
	mGpuParticleReadAliveIndex = 0u;
	mGpuParticlePoolInitialized = false;
	mVertexBufferBytes = targetCapacity * 4u * sizeof(EffectInstance);
	return true;
}

bool EffectsRenderer::DispatchGpuParticleSimulation(const RenderFrameContext& ctx, const EffectsSystem& effects) {
	if (!ctx.cmd || !ctx.camera || !ctx.projection ||
		!EnsureGpuParticleBuffers(effects.GetMaxParticles())) {
		return false;
	}
	if (mLastGpuParticleResetSerial != effects.GetGpuResetSerial() || mSourceSpriteOwner != &effects) {
		mGpuParticlePoolInitialized = false;
		mGpuParticleReadAliveIndex = 0u;
		mLastGpuParticleResetSerial = effects.GetGpuResetSerial();
		mSourceSpriteOwner=&effects;
		mSourceSpriteProgramWords=0;
	}
	const std::vector<EffectParticle>& spawnParticles = effects.GetParticles();
	const std::vector<EffectParticleSpawnBatch>& spawnBatches = effects.GetGpuSpawnBatches();
	const size_t spawnCommandCount = (std::min)(kEffectsGpuParticleSpawnCapacity,
		spawnBatches.size() + spawnParticles.size());
	const size_t spawnBytes = (std::max)(size_t{1}, spawnCommandCount) * sizeof(GpuEffectSpawnCommand);
	const auto spawns = UploadManager::AllocateTransient(spawnBytes, alignof(GpuEffectSpawnCommand));
	auto* particleHeap = DescriptorAllocator::AllocateTransientShaderHeap(kEffectsGpuParticleDescriptorCount);
	if (!spawns || !particleHeap) return false;
	auto* mappedSpawns = reinterpret_cast<GpuEffectSpawnCommand*>(spawns.cpuAddress);
	const auto& programs=effects.GetSourceSpritePrograms();
	if (!programs.empty() && programs.size()!=mSourceSpriteProgramWords) {
		auto* next=D3D12CreateUploadBufferFromData(programs.data(),programs.size()*sizeof(XMFLOAT4),
			GpuResourceOwnerKind::FeatureOwned,"Effects.NativeSpriteCurves",L"Effects.NativeSpriteCurves");
		if (!next) return false;
		DeferredReleaseAndNull(mSourceSpritePrograms,"Effects.NativeSpriteCurves.Replace");
		mSourceSpritePrograms=next;
		mSourceSpriteProgramWords=programs.size();
	}
	uint32_t totalSpawnParticles = 0u;
	size_t commandIndex = 0u;
	for (const EffectParticleSpawnBatch& batch : spawnBatches) {
		if (commandIndex >= spawnCommandCount || batch.count == 0u) {
			break;
		}
		mappedSpawns[commandIndex++] = BuildGpuEffectSpawnCommand(batch, totalSpawnParticles);
		totalSpawnParticles += batch.count;
	}
	for (const EffectParticle& particle : spawnParticles) {
		if (commandIndex >= spawnCommandCount) {
			break;
		}
		EffectParticleSpawnBatch exactBatch = {};
		exactBatch.particleTemplate = particle;
		exactBatch.origin = particle.position;
		exactBatch.count = 1u;
		exactBatch.seed = particle.moduleSeed;
		exactBatch.exactState = true;
		mappedSpawns[commandIndex++] = BuildGpuEffectSpawnCommand(exactBatch, totalSpawnParticles);
		++totalSpawnParticles;
	}

	const UINT descriptorStride = GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	D3D12_CPU_DESCRIPTOR_HANDLE handle = particleHeap->GetCPUDescriptorHandleForHeapStart();
	D3D12WriteStructuredBufferUav(mGpuParticlePool, static_cast<uint32_t>(mGpuParticleCapacity), sizeof(GpuEffectParticle), handle);
	handle.ptr += descriptorStride;
	D3D12WriteStructuredBufferUav(mGpuAliveIndices[0], static_cast<uint32_t>(mGpuParticleCapacity), sizeof(uint32_t), handle);
	handle.ptr += descriptorStride;
	D3D12WriteStructuredBufferUav(mGpuAliveIndices[1], static_cast<uint32_t>(mGpuParticleCapacity), sizeof(uint32_t), handle);
	handle.ptr += descriptorStride;
	D3D12WriteStructuredBufferUav(mGpuDeadIndices, static_cast<uint32_t>(mGpuParticleCapacity), sizeof(uint32_t), handle);
	handle.ptr += descriptorStride;
	WriteRawBufferUav(mGpuParticleCounters, 64u, handle);
	handle.ptr += descriptorStride;
	D3D12WriteStructuredBufferUav(mGpuParticleInstances, static_cast<uint32_t>(mGpuParticleCapacity * 4u), sizeof(EffectInstance), handle);
	handle.ptr += descriptorStride;
	WriteRawBufferUav(mGpuParticleIndirectArgs, kEffectsGpuParticleDrawGroupCount * sizeof(D3D12_DRAW_ARGUMENTS), handle);

	EffectsGpuParticleConstants constants = {};
	XMStoreFloat4x4(&constants.projection, *ctx.projection);
	XMStoreFloat4x4(&constants.view, ctx.camera->mViewMatrix);
	const XMMATRIX inverseView = XMMatrixInverse(nullptr, ctx.camera->mViewMatrix);
	XMFLOAT3 cameraRight = {};
	XMFLOAT3 cameraUp = {};
	XMFLOAT3 cameraForward = {};
	XMFLOAT3 cameraPosition = { ctx.cameraPosition.x, ctx.cameraPosition.y, ctx.cameraPosition.z };
	XMStoreFloat3(&cameraRight, XMVector3Normalize(inverseView.r[0]));
	XMStoreFloat3(&cameraUp, XMVector3Normalize(inverseView.r[1]));
	XMStoreFloat3(&cameraForward, XMVector3Normalize(inverseView.r[2]));
	if (std::fabs(cameraPosition.x) + std::fabs(cameraPosition.y) + std::fabs(cameraPosition.z) <= 0.0001f) {
		XMStoreFloat3(&cameraPosition, ctx.camera->mPosition);
	}
	constants.cameraRight = { cameraRight.x, cameraRight.y, cameraRight.z, 0.0f };
	constants.cameraUp = { cameraUp.x, cameraUp.y, cameraUp.z, 0.0f };
	constants.cameraForward = { cameraForward.x, cameraForward.y, cameraForward.z, 0.0f };
	constants.cameraPosition = { cameraPosition.x, cameraPosition.y, cameraPosition.z, 1.0f };
	float viewportWidth = static_cast<float>((std::max)(1, GetD3D12ViewportWidth()));
	float viewportHeight = static_cast<float>((std::max)(1, GetD3D12ViewportHeight()));
	if (ctx.sceneDepthResource) {
		const D3D12_RESOURCE_DESC depthDesc = ctx.sceneDepthResource->GetDesc();
		viewportWidth = static_cast<float>(depthDesc.Width);
		viewportHeight = static_cast<float>(depthDesc.Height);
	}
	const float projectionScale = (std::max)(
		std::fabs(XMVectorGetX(ctx.projection->r[0])),
		std::fabs(XMVectorGetY(ctx.projection->r[1])));
	constants.viewport = { viewportWidth, viewportHeight, projectionScale, effects.GetFrameDeltaTime() };
	const DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	constants.tuning = {
		std::clamp(settings.effectsHdrBoost, 0.25f, 12.0f),
		std::clamp(settings.effectsAlphaBoost, 0.25f, 6.0f),
		55.0f,
		72.0f
	};
	constants.counts = {
		static_cast<uint32_t>(mGpuParticleCapacity),
		static_cast<uint32_t>(commandIndex),
		mGpuParticleFrameIndex,
		ctx.mainViewFrustumCullingEnabled ? 1u : 0u
	};
	constants.spawnInfo = {
		totalSpawnParticles,
		settings.effectsFullFidelity ? 1u : 0u,
		0u,
		0u
	};
	const auto constantsAddress = UploadManager::UploadTransientConstants(&constants, sizeof(constants));
	if (!constantsAddress) return false;
	ID3D12Resource* simulationResources[] = {
		mGpuParticlePool, mGpuAliveIndices[0], mGpuAliveIndices[1], mGpuDeadIndices, mGpuParticleCounters,
		mGpuParticleInstances, mGpuParticleIndirectArgs
	};
	D3D12_RESOURCE_BARRIER beginSimulation[_countof(simulationResources)]{};
	for (size_t i = 0; i < _countof(simulationResources); ++i) {
		beginSimulation[i] = InitResourceBarrier(simulationResources[i],
			D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	}
	ctx.cmd->ResourceBarrier(_countof(beginSimulation), beginSimulation);

	ID3D12DescriptorHeap* heaps[] = { particleHeap };
	ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
	ctx.cmd->SetComputeRootSignature(mGpuParticleRootSignature);
	ctx.cmd->SetPipelineState(mGpuParticlePipelineState);
	ctx.cmd->SetComputeRootConstantBufferView(0, constantsAddress);
	ctx.cmd->SetComputeRootShaderResourceView(2, spawns.gpuAddress);
	ctx.cmd->SetComputeRootDescriptorTable(3, particleHeap->GetGPUDescriptorHandleForHeapStart());
	ctx.cmd->SetComputeRootShaderResourceView(4, mSourceSpritePrograms ?
		mSourceSpritePrograms->GetGPUVirtualAddress() : spawns.gpuAddress);

	const uint32_t writeAliveIndex = 1u - mGpuParticleReadAliveIndex;
	uint32_t passConstants[4] = { 0u, mGpuParticlePoolInitialized ? 0u : 1u, mGpuParticleReadAliveIndex, writeAliveIndex };
	ctx.cmd->SetComputeRoot32BitConstants(1, 4u, passConstants, 0u);
	const uint32_t poolGroups = static_cast<uint32_t>((mGpuParticleCapacity + kEffectsGpuParticleThreadGroupSize - 1u) / kEffectsGpuParticleThreadGroupSize);
	ctx.cmd->Dispatch(mGpuParticlePoolInitialized ? 1u : poolGroups, 1u, 1u);
	D3D12_RESOURCE_BARRIER uavBarrier = D3D12MakeUavBarrier(nullptr);
	ctx.cmd->ResourceBarrier(1, &uavBarrier);
	mGpuParticlePoolInitialized = true;

	if (totalSpawnParticles > 0u) {
		passConstants[0] = 1u;
		passConstants[1] = 0u;
		ctx.cmd->SetComputeRoot32BitConstants(1, 4u, passConstants, 0u);
		const uint32_t spawnGroups = (totalSpawnParticles + kEffectsGpuParticleThreadGroupSize - 1u) / kEffectsGpuParticleThreadGroupSize;
		ctx.cmd->Dispatch(spawnGroups, 1u, 1u);
		ctx.cmd->ResourceBarrier(1, &uavBarrier);
	}

	passConstants[0] = 2u;
	ctx.cmd->SetComputeRoot32BitConstants(1, 4u, passConstants, 0u);
	ctx.cmd->Dispatch(poolGroups, 1u, 1u);
	ctx.cmd->ResourceBarrier(1, &uavBarrier);

	// Persistent simulation stays ordered on the DIRECT queue. Return every
	// buffer to a known boundary state so no state assumption crosses recording.
	D3D12_RESOURCE_BARRIER outputBarriers[_countof(simulationResources)]{};
	for (size_t i = 0; i < _countof(simulationResources) - 2; ++i) {
		outputBarriers[i] = InitResourceBarrier(simulationResources[i],
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
	}
	outputBarriers[_countof(simulationResources) - 2] = InitResourceBarrier(mGpuParticleInstances,
		D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
	outputBarriers[_countof(simulationResources) - 1] = InitResourceBarrier(mGpuParticleIndirectArgs,
		D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
	ctx.cmd->ResourceBarrier(_countof(outputBarriers), outputBarriers);
	mGpuParticleReadAliveIndex = writeAliveIndex;
	++mGpuParticleFrameIndex;
	mGpuDrivenLastFrame = true;
	mGpuIndirectLastFrame = true;
	return true;
}

bool EffectsRenderer::EnsureGpuDrivenBuffers(size_t instanceCount) {
	if (instanceCount == 0 || !EnsureGpuDrivenPipeline()) {
		return false;
	}
	if (!mIndirectArgsBuffer) {
		mIndirectArgsBuffer = D3D12CreateDefaultBuffer(
			sizeof(D3D12_DRAW_ARGUMENTS) * kEffectsGpuDrawGroupCount,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COMMON,
			GpuResourceOwnerKind::FeatureOwned,
			"Effects.IndirectArgs",
			L"Effects Indirect Draw Arguments");
	}
	if (instanceCount > mGpuOutputCapacity || !mGpuInstanceOutput) {
		const size_t newCapacity = (std::max)(instanceCount, (std::max)(mGpuOutputCapacity * 2u, static_cast<size_t>(16384u)));
		DeferredReleaseAndNull(mGpuInstanceOutput, "Effects.GpuInstanceOutput.Grow");
		mGpuInstanceOutput = D3D12CreateDefaultBuffer(
			static_cast<uint64_t>(newCapacity) * sizeof(EffectInstance),
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COMMON,
			GpuResourceOwnerKind::FeatureOwned,
			"Effects.GpuInstanceOutput",
			L"Effects GPU Culled Instance Buffer");
		mGpuOutputCapacity = mGpuInstanceOutput ? newCapacity : 0u;
	}
	return mIndirectArgsBuffer && mGpuInstanceOutput;
}

bool EffectsRenderer::DispatchGpuDrivenCull(const RenderFrameContext& ctx, const InstanceDrawRanges& ranges,
	D3D12_GPU_VIRTUAL_ADDRESS sourceInstances) {
	// The large-map top-down view intentionally disables main-view frustum culling.
	// In that mode this pass cannot reject a single instance, so dispatching compute,
	// transitioning two UAVs and issuing ExecuteIndirect only adds synchronization.
	// Keep the already grouped GPU-instanced draw path and reserve indirect compaction
	// for views where it can actually remove rendering work.
	if (!ctx.cmd || !sourceInstances || !ctx.mainViewFrustumCullingEnabled ||
		mScratchInstances.size() < kEffectsGpuCullMinimumInstances ||
		!EnsureGpuDrivenBuffers(mScratchInstances.size())) {
		return false;
	}
	D3D12_DRAW_ARGUMENTS drawArgs[kEffectsGpuDrawGroupCount] = {};
	const size_t groupStarts[kEffectsGpuDrawGroupCount] = {
		ranges.additiveQuadStart,
		ranges.additiveMeshStart,
		ranges.alphaQuadStart,
		ranges.alphaMeshStart
	};
	const UINT verticesPerInstance[kEffectsGpuDrawGroupCount] = { 6u, 36u, 6u, 36u };
	for (uint32_t group = 0; group < kEffectsGpuDrawGroupCount; ++group) {
		drawArgs[group].VertexCountPerInstance = verticesPerInstance[group];
		drawArgs[group].InstanceCount = 0u;
		drawArgs[group].StartVertexLocation = 0u;
		drawArgs[group].StartInstanceLocation = static_cast<UINT>(groupStarts[group]);
	}
	const auto drawArguments = UploadManager::AllocateTransient(sizeof(drawArgs), alignof(D3D12_DRAW_ARGUMENTS));
	auto* cullHeap = DescriptorAllocator::AllocateTransientShaderHeap(kEffectsGpuCullDescriptorCount);
	if (!drawArguments || !cullHeap) return false;
	memcpy(drawArguments.cpuAddress, drawArgs, sizeof(drawArgs));
	const UINT descriptorSize = GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	auto handle = cullHeap->GetCPUDescriptorHandleForHeapStart();
	D3D12WriteStructuredBufferUav(mGpuInstanceOutput, static_cast<uint32_t>(mGpuOutputCapacity), sizeof(EffectInstance), handle);
	handle.ptr += descriptorSize;
	WriteRawBufferUav(mIndirectArgsBuffer, sizeof(drawArgs), handle);

	EffectsGpuCullConstants constants = {};
	XMStoreFloat4x4(&constants.projection, *ctx.projection);
	XMStoreFloat4x4(&constants.view, ctx.camera->mViewMatrix);
	constants.groupStarts = {
		static_cast<float>(ranges.additiveQuadStart),
		static_cast<float>(ranges.additiveMeshStart),
		static_cast<float>(ranges.alphaQuadStart),
		static_cast<float>(ranges.alphaMeshStart)
	};
	constants.groupCounts = {
		static_cast<float>(ranges.additiveQuadCount),
		static_cast<float>(ranges.additiveMeshCount),
		static_cast<float>(ranges.alphaQuadCount),
		static_cast<float>(ranges.alphaMeshCount)
	};
	constants.instanceCount = static_cast<uint32_t>(mScratchInstances.size());
	constants.frustumCullingEnabled = ctx.mainViewFrustumCullingEnabled ? 1u : 0u;
	const auto constantsAddress = UploadManager::UploadTransientConstants(&constants, sizeof(constants));
	if (!constantsAddress) return false;
	D3D12_RESOURCE_BARRIER beginCull[] = {
		InitResourceBarrier(mGpuInstanceOutput, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
		InitResourceBarrier(mIndirectArgsBuffer, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST)
	};
	ctx.cmd->ResourceBarrier(_countof(beginCull), beginCull);
	ctx.cmd->CopyBufferRegion(mIndirectArgsBuffer, 0, drawArguments.resource, drawArguments.offset, sizeof(drawArgs));
	const auto argsUav = InitResourceBarrier(mIndirectArgsBuffer,
		D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	ctx.cmd->ResourceBarrier(1, &argsUav);

	ID3D12DescriptorHeap* heaps[] = { cullHeap };
	ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
	ctx.cmd->SetComputeRootSignature(mGpuCullRootSignature);
	ctx.cmd->SetPipelineState(mGpuCullPipelineState);
	ctx.cmd->SetComputeRootConstantBufferView(0, constantsAddress);
	ctx.cmd->SetComputeRootShaderResourceView(1, sourceInstances);
	ctx.cmd->SetComputeRootDescriptorTable(2, cullHeap->GetGPUDescriptorHandleForHeapStart());
	const uint32_t groupCount = (constants.instanceCount + kEffectsGpuCullThreadGroupSize - 1u) / kEffectsGpuCullThreadGroupSize;
	ctx.cmd->Dispatch(groupCount, 1u, 1u);
	D3D12_RESOURCE_BARRIER uavBarriers[2] = {
		D3D12MakeUavBarrier(mGpuInstanceOutput),
		D3D12MakeUavBarrier(mIndirectArgsBuffer)
	};
	ctx.cmd->ResourceBarrier(_countof(uavBarriers), uavBarriers);
	D3D12_RESOURCE_BARRIER transitions[2] = {
		InitResourceBarrier(mGpuInstanceOutput, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER),
		InitResourceBarrier(mIndirectArgsBuffer, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT)
	};
	ctx.cmd->ResourceBarrier(_countof(transitions), transitions);
	if (ctx.commandStateCache) {
		ctx.commandStateCache->Reset();
	}
	return true;
}

bool EffectsRenderer::EnsureTextureAtlas(ID3D12GraphicsCommandList* cmd) {
	TraceEffectsRendererPhase("EnsureTextureAtlas.begin");
	if (mAtlasTexture && mAtlasSrvHeap) {
		TraceEffectsRendererPhase("EnsureTextureAtlas.cached");
		return true;
	}
	if (!cmd || !GetDirect3DDevice()) {
		TraceEffectsRendererPhase("EnsureTextureAtlas.missingContext");
		return false;
	}
	ImageData* atlasImage = LoadImageDataFromFile(L"Res/Effects/vfx_atlas_kenney_4x4.png");
	if (atlasImage) {
		mAtlasTexture = CreateTexture2DFromImageDataWithMips(cmd, atlasImage, mAtlasFormat, TextureMipGenerationMode::Linear);
		free(atlasImage->mPixelData);
		delete atlasImage;
	}
	TraceEffectsRendererPhase("EnsureTextureAtlas.afterMainAtlasLoad");
	if (!mAtlasTexture) {
		// Missing VFX art must fail invisible; an opaque white fallback exposes the
		// underlying sprite quad as the large square seen in combat impacts.
		unsigned char transparentPixel[4] = { 0, 0, 0, 0 };
		ImageData fallback = {};
		fallback.mDXGI_FORMAT = DXGI_FORMAT_R8G8B8A8_UNORM;
		fallback.mImageWidth = 1;
		fallback.mImageHeight = 1;
		fallback.mBPP = 32;
		fallback.mBPR = 4;
		fallback.mPixelData = transparentPixel;
		fallback.mPixelDataLen = 4;
		mAtlasTexture = CreateTexture2DFromImageData(cmd, &fallback, mAtlasFormat);
		printf("[Effects] VFX atlas missing; using 1x1 fallback texture. Expected Res/Effects/vfx_atlas_kenney_4x4.png\n");
	}
	if (!mAtlasTexture) {
		TraceEffectsRendererPhase("EnsureTextureAtlas.noAtlasTexture");
		return false;
	}
	TraceEffectsRendererPhase("EnsureTextureAtlas.beforeHeap");
	mAtlasSrvHeap = DescriptorAllocator::AllocateCpu(kSourceHeapSize,
		D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, GpuResourceOwnerKind::FeatureOwned,
		"Effects.AtlasSrvTemplate", L"Effects Atlas SRV Template").heap;
	if (!mAtlasSrvHeap) {
		TraceEffectsRendererPhase("EnsureTextureAtlas.heapFailed");
		DeferredReleaseAndNull(mAtlasTexture, "Effects.AtlasSrvHeapFailed");
		for (ID3D12Resource*& texture : mExtraTextures) {
			DeferredReleaseAndNull(texture, "Effects.ExtraTextureHeapFailed");
		}
		return false;
	}
	TraceEffectsRendererPhase("EnsureTextureAtlas.afterHeap");
	const UINT descriptorSize = GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	D3D12_CPU_DESCRIPTOR_HANDLE heapStart = mAtlasSrvHeap->GetCPUDescriptorHandleForHeapStart();
	WriteTexture2DSrv(mAtlasTexture, mAtlasFormat, OffsetCpuHandle(heapStart, descriptorSize, kEffectsMainAtlasSrv));
	for (size_t i = 0; i < mExtraTextures.size(); ++i) {
		WriteTexture2DSrv(nullptr, DXGI_FORMAT_R8G8B8A8_UNORM, OffsetCpuHandle(heapStart, descriptorSize, static_cast<UINT>(i + 1)));
	}
	WriteDepthSrv(nullptr, OffsetCpuHandle(heapStart, descriptorSize, kEffectsDepthSrv));
	for (UINT slot = kEffectsSrvCount; slot < kSourceHeapSize; ++slot)
		WriteTexture2DSrv(nullptr, DXGI_FORMAT_R8G8B8A8_UNORM, OffsetCpuHandle(heapStart, descriptorSize, slot));
	WriteTexture2DSrv(mAtlasTexture, mAtlasFormat, OffsetCpuHandle(heapStart, descriptorSize, kEffectsGBufferAlbedoSrv));
	WriteTexture2DSrv(mAtlasTexture, mAtlasFormat, OffsetCpuHandle(heapStart, descriptorSize, kEffectsGBufferNormalRoughnessSrv));
	WriteTexture2DSrv(mAtlasTexture, mAtlasFormat, OffsetCpuHandle(heapStart, descriptorSize, kEffectsGBufferMaterialSrv));
	if (GetEnvironmentFlag(L"DX12_EFFECTS_PRELOAD_EXTRA_TEXTURES", false)) {
		for (uint32_t slot = 1; slot <= static_cast<uint32_t>(mExtraTextures.size()); ++slot) {
			EnsureExtraTextureSlot(cmd, slot);
		}
	}
	TraceEffectsRendererPhase("EnsureTextureAtlas.end");
	return true;
}

bool EffectsRenderer::EnsureExtraTextureSlot(ID3D12GraphicsCommandList* cmd, uint32_t textureSlot) {
	if (textureSlot == 0 || textureSlot > mExtraTextures.size()) {
		return true;
	}
	const size_t index = static_cast<size_t>(textureSlot - 1u);
	if (mExtraTextureLoadAttempted[index]) {
		return mExtraTextures[index] != nullptr;
	}
	if (!cmd || !mAtlasTexture || !mAtlasSrvHeap || !GetDirect3DDevice()) {
		return false;
	}
	mExtraTextureLoadAttempted[index] = true;
	const wchar_t* texturePath = EffectsTexturePath(textureSlot);
	ImageData* image = texturePath ? LoadImageDataFromFile(texturePath) : nullptr;
	if (image) {
		mExtraTextures[index] = CreateTexture2DFromImageDataWithMips(cmd, image, mExtraFormats[index], TextureMipGenerationMode::Linear);
		free(image->mPixelData);
		delete image;
	}
	ID3D12Resource* texture = mExtraTextures[index];
	if (!texture) {
		// Leave the typed null SRV in place: an unrelated atlas isn't this material.
		printf("[Effects] Texture unavailable: slot=%u path=%ls; null SRV retained.\n", textureSlot, texturePath ? texturePath : L"(unregistered)");
		return false;
	}
	const DXGI_FORMAT format = mExtraFormats[index];
	const UINT descriptorSize = GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	D3D12_CPU_DESCRIPTOR_HANDLE heapStart = mAtlasSrvHeap->GetCPUDescriptorHandleForHeapStart();
	WriteTexture2DSrv(texture, format, OffsetCpuHandle(heapStart, descriptorSize, textureSlot));
	return true;
}

void EffectsRenderer::EnsureRequiredExtraTextures(ID3D12GraphicsCommandList* cmd) {
	for (uint32_t slot = 1u; slot < static_cast<uint32_t>(mRequiredTextureSlots.size()); ++slot) {
		if (mRequiredTextureSlots[slot]) {
			EnsureExtraTextureSlot(cmd, slot);
		}
	}
}

EffectsRenderer::BattlefieldPrepareStep EffectsRenderer::PrepareBattlefieldStep(ID3D12GraphicsCommandList* cmd,
	DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat, size_t& textureCursor) {
	using Step=BattlefieldPrepareStep;
	if (!cmd || colorFormat==DXGI_FORMAT_UNKNOWN || depthFormat==DXGI_FORMAT_UNKNOWN) return Step::Fallback;
	if (!mAdditivePso || !mAlphaPso || mPsoColorFormat!=colorFormat || mPsoDepthFormat!=depthFormat) {
		if (!Init() || !EnsurePipelineState(colorFormat,depthFormat)) return Step::Fallback;
		return Step::Pending;
	}
	if (!mAtlasTexture || !mAtlasSrvHeap)
		return EnsureTextureAtlas(cmd) ? Step::Pending : Step::Fallback;
	if (mBattlefieldTexturesPrewarmed) return Step::Ready;
	while (textureCursor<kBattlefieldVfxWarmTextureSlots.size() &&
		mExtraTextureLoadAttempted[kBattlefieldVfxWarmTextureSlots[textureCursor]-1]) ++textureCursor;
	if (textureCursor<kBattlefieldVfxWarmTextureSlots.size()) {
		EnsureExtraTextureSlot(cmd,kBattlefieldVfxWarmTextureSlots[textureCursor++]);
		return Step::Pending;
	}
	mBattlefieldTexturesPrewarmed=std::all_of(kBattlefieldVfxWarmTextureSlots.begin(),
		kBattlefieldVfxWarmTextureSlots.end(),[this](uint32_t slot) { return mExtraTextures[slot-1]!=nullptr; });
	return mBattlefieldTexturesPrewarmed ? Step::Ready : Step::Fallback;
}

bool EffectsRenderer::PrepareBattlefield(ID3D12GraphicsCommandList* cmd, DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat) {
	// Each step creates the PSOs, the atlas, one slot or reports completion.
	// Record the work on the caller's list. No submission or fence wait here.
	size_t cursor = 0;
	for (size_t remaining = kBattlefieldVfxWarmTextureSlots.size() + 3; remaining; --remaining) {
		const auto step = PrepareBattlefieldStep(cmd, colorFormat, depthFormat, cursor);
		if (step != BattlefieldPrepareStep::Pending) return step == BattlefieldPrepareStep::Ready;
	}
	return false;
}

void EffectsRenderer::Draw(const RenderFrameContext& ctx, const EffectsSystem& effects) {
	TraceEffectsRendererPhase("Draw.begin", effects.GetParticles().size());
	mLastVertexCount = 0;
	mLastSourceMeshTriangles = mLastSourceSprites = 0;
	mBufferGrewLastFrame = false;
	mGpuDrivenLastFrame = false;
	mGpuIndirectLastFrame = false;
	if (!ctx.cmd || !ctx.projection || !ctx.camera || ctx.colorRtv.ptr == 0) {
		TraceEffectsRendererPhase("Draw.earlyReturn");
		return;
	}
	if (!Init()) {
		TraceEffectsRendererPhase("Draw.initFailed");
		return;
	}
	TraceEffectsRendererPhase("Draw.afterInit");
	if (!EnsurePipelineState(ctx.colorFormat, ctx.depthFormat)) {
		TraceEffectsRendererPhase("Draw.pipelineFailed");
		return;
	}
	TraceEffectsRendererPhase("Draw.afterPipeline");
	if (!EnsureTextureAtlas(ctx.cmd)) {
		TraceEffectsRendererPhase("Draw.textureAtlasFailed");
		return;
	}
	TraceEffectsRendererPhase("Draw.afterTextureAtlas");
	if (!mBattlefieldTexturesPrewarmed) {
		bool prewarmed = true;
		for (uint32_t textureSlot : kBattlefieldVfxWarmTextureSlots) {
			prewarmed = EnsureExtraTextureSlot(ctx.cmd, textureSlot) && prewarmed;
		}
		mBattlefieldTexturesPrewarmed = prewarmed;
	}
	if (!effects.HasRenderableParticles()) {
		TraceEffectsRendererPhase("Draw.prewarmedEarlyReturn");
		return;
	}

	mRequiredTextureSlots.fill(false);
	for (const EffectParticle& particle : effects.GetParticles()) {
		const uint32_t slots[] = {
			particle.textureSlot,
			particle.noiseTextureSlot,
			particle.normalTextureSlot,
			particle.flowTextureSlot
		};
		for (uint32_t slot : slots) {
			if (slot < mRequiredTextureSlots.size()) {
				mRequiredTextureSlots[slot] = true;
			}
		}
	}
	for (const EffectParticleSpawnBatch& batch : effects.GetGpuSpawnBatches()) {
		const EffectParticle& particle = batch.particleTemplate;
		const uint32_t slots[] = {
			particle.textureSlot,
			particle.noiseTextureSlot,
			particle.normalTextureSlot,
			particle.flowTextureSlot
		};
		for (uint32_t slot : slots) {
			if (slot < mRequiredTextureSlots.size()) {
				mRequiredTextureSlots[slot] = true;
			}
		}
	}
	EnsureRequiredExtraTextures(ctx.cmd);
	TraceEffectsRendererPhase("Draw.afterExtraTextures");
	const UINT descriptorSize = GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	auto* graphicsHeap = DescriptorAllocator::AllocateTransientShaderHeap(kSourceHeapSize);
	if (!graphicsHeap) return;
	D3D12_CPU_DESCRIPTOR_HANDLE heapStart = graphicsHeap->GetCPUDescriptorHandleForHeapStart();
	GetDirect3DDevice()->CopyDescriptorsSimple(kSourceHeapSize, heapStart,
		mAtlasSrvHeap->GetCPUDescriptorHandleForHeapStart(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	WriteDepthSrv(ctx.sceneDepthResource, OffsetCpuHandle(heapStart, descriptorSize, kEffectsDepthSrv));
	if (ctx.gbufferAlbedo && ctx.gbufferNormalRoughness && ctx.gbufferMaterial) {
		WriteTexture2DSrv(ctx.gbufferAlbedo, DXGI_FORMAT_R16G16B16A16_FLOAT, OffsetCpuHandle(heapStart, descriptorSize, kEffectsGBufferAlbedoSrv));
		WriteTexture2DSrv(ctx.gbufferNormalRoughness, DXGI_FORMAT_R16G16B16A16_FLOAT, OffsetCpuHandle(heapStart, descriptorSize, kEffectsGBufferNormalRoughnessSrv));
		WriteTexture2DSrv(ctx.gbufferMaterial, DXGI_FORMAT_R8G8B8A8_UNORM, OffsetCpuHandle(heapStart, descriptorSize, kEffectsGBufferMaterialSrv));
	}

	EffectsConstants constants = {};
	const DebugRuntimeSettings& runtimeSettings = GetDebugRuntimeSettings();
	XMStoreFloat4x4(&constants.projection, *ctx.projection);
	XMStoreFloat4x4(&constants.view, ctx.camera->mViewMatrix);
	if (ctx.sceneDepthResource) {
		const D3D12_RESOURCE_DESC depthDesc = ctx.sceneDepthResource->GetDesc();
		constants.viewportParams = {
			static_cast<float>(depthDesc.Width),
			static_cast<float>(depthDesc.Height),
			runtimeSettings.effectsSoftParticles ? 1.0f : 0.0f,
			0.0f
		};
	}
	constants.gbufferParams = ctx.gbufferParams;
	if (!runtimeSettings.effectsGBufferLighting) {
		constants.gbufferParams.x = 0.0f;
	}
	constants.gbufferParams.w = runtimeSettings.effectsGBufferLightingStrength;
	const auto constantsAddress = UploadManager::UploadTransientConstants(&constants, sizeof(constants));
	if (!constantsAddress) return;
	TraceEffectsRendererPhase("Draw.afterConstants");

	InstanceDrawRanges ranges = {};
	const bool gpuParticleDraw = DispatchGpuParticleSimulation(ctx, effects);
	bool legacyGpuCullDraw = false;
	D3D12_GPU_VIRTUAL_ADDRESS cpuInstanceAddress = 0;
	if (!gpuParticleDraw) {
		// Compatibility fallback for devices that cannot create the compute pool.
		// It is intentionally reported as a fallback, never as full GPU-driven VFX.
		TraceEffectsRendererPhase("Draw.beforeBuildInstances");
		BuildInstances(ctx, effects, mScratchInstances, ranges);
		TraceEffectsRendererPhase("Draw.afterBuildInstances", mScratchInstances.size());
		mLastVertexCount =
			(ranges.additiveQuadCount + ranges.alphaQuadCount) * 6u +
			(ranges.additiveMeshCount + ranges.alphaMeshCount) * 36u;
		if (!mScratchInstances.empty()) {
			const size_t bytes = mScratchInstances.size() * sizeof(EffectInstance);
			const auto instances = UploadManager::AllocateTransient(bytes, D3D12_RAW_UAV_SRV_BYTE_ALIGNMENT);
			if (!instances) {
				TraceEffectsRendererPhase("Draw.instanceBufferUnavailable", mScratchInstances.size());
				return;
			}
			memcpy(instances.cpuAddress, mScratchInstances.data(), bytes);
			cpuInstanceAddress = instances.gpuAddress;
			mBufferGrewLastFrame = bytes > mVertexBufferBytes;
			mVertexBufferBytes = (std::max)(mVertexBufferBytes, bytes);
			legacyGpuCullDraw = DispatchGpuDrivenCull(ctx, ranges, cpuInstanceAddress);
		} else if (effects.GetSourceSurfaces().empty()) return;
		mGpuDrivenLastFrame = legacyGpuCullDraw;
		mGpuIndirectLastFrame = legacyGpuCullDraw;
	}
	TraceEffectsRendererPhase(gpuParticleDraw ? "Draw.afterGpuParticleSimulation" : "Draw.gpuParticleFallback", effects.GetParticles().size());
	if (ctx.commandStateCache) {
		// Compute dispatches bind their own PSO and descriptor heap outside the
		// graphics cache. Invalidate cached graphics state so no stale equality
		// check can skip the required restore before ExecuteIndirect.
		ctx.commandStateCache->Reset();
	}

	ctx.cmd->OMSetRenderTargets(1, &ctx.colorRtv, FALSE, nullptr);
	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetDescriptorHeap(ctx.cmd, graphicsHeap);
		ctx.commandStateCache->SetRootSignature(ctx.cmd, mRootSignature);
		ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, constantsAddress);
		ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 1, graphicsHeap->GetGPUDescriptorHandleForHeapStart());
	}
	else {
		ID3D12DescriptorHeap* heaps[] = { graphicsHeap };
		ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
		ctx.cmd->SetGraphicsRootSignature(mRootSignature);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.cmd->SetGraphicsRootConstantBufferView(0, constantsAddress);
		ctx.cmd->SetGraphicsRootDescriptorTable(1, graphicsHeap->GetGPUDescriptorHandleForHeapStart());
	}

	D3D12_VERTEX_BUFFER_VIEW vbv = {};
	vbv.BufferLocation = gpuParticleDraw
		? mGpuParticleInstances->GetGPUVirtualAddress()
		: (legacyGpuCullDraw ? mGpuInstanceOutput->GetGPUVirtualAddress() : cpuInstanceAddress);
	vbv.SizeInBytes = gpuParticleDraw
		? static_cast<UINT>(mGpuParticleCapacity * 4u * sizeof(EffectInstance))
		: static_cast<UINT>(mScratchInstances.size() * sizeof(EffectInstance));
	vbv.StrideInBytes = sizeof(EffectInstance);
	if (vbv.SizeInBytes) ctx.cmd->IASetVertexBuffers(0, 1, &vbv);
	const auto drawBatch = [&](ID3D12PipelineState* pso, size_t startInstance, size_t instanceCount, UINT verticesPerInstance) {
		if (!pso || instanceCount == 0) {
			return;
		}
		if (ctx.commandStateCache) {
			ctx.commandStateCache->SetPipelineState(ctx.cmd, pso);
		}
		else {
			ctx.cmd->SetPipelineState(pso);
		}
		ctx.cmd->DrawInstanced(verticesPerInstance, static_cast<UINT>(instanceCount), 0, static_cast<UINT>(startInstance));
	};
	TraceEffectsRendererPhase("Draw.beforeGpuInstanceDraw", gpuParticleDraw ? mGpuParticleCapacity : mScratchInstances.size());
	if (gpuParticleDraw) {
		const auto executeGpuParticleGroup = [&](ID3D12PipelineState* pso, uint32_t groupIndex) {
			if (!pso) {
				return;
			}
			if (ctx.commandStateCache) {
				ctx.commandStateCache->SetPipelineState(ctx.cmd, pso);
			}
			else {
				ctx.cmd->SetPipelineState(pso);
			}
			ctx.cmd->ExecuteIndirect(
				mDrawCommandSignature,
				1u,
				mGpuParticleIndirectArgs,
				static_cast<UINT64>(groupIndex) * sizeof(D3D12_DRAW_ARGUMENTS),
				nullptr,
				0u);
		};
		executeGpuParticleGroup(mAdditivePso, 0u);
		executeGpuParticleGroup(mAdditivePso, 1u);
		for (uint32_t bucket = 0u; bucket < kEffectsGpuParticleAlphaBucketCount; ++bucket) {
			executeGpuParticleGroup(mAlphaPso, 2u + bucket);
		}
		for (uint32_t bucket = 0u; bucket < kEffectsGpuParticleAlphaBucketCount; ++bucket) {
			executeGpuParticleGroup(mAlphaPso, 10u + bucket);
		}
	}
	else if (legacyGpuCullDraw) {
		const auto executeIndirectGroup = [&](ID3D12PipelineState* pso, uint32_t groupIndex, size_t sourceCount) {
			if (!pso || sourceCount == 0u) {
				return;
			}
			if (ctx.commandStateCache) {
				ctx.commandStateCache->SetPipelineState(ctx.cmd, pso);
			}
			else {
				ctx.cmd->SetPipelineState(pso);
			}
			ctx.cmd->ExecuteIndirect(
				mDrawCommandSignature,
				1u,
				mIndirectArgsBuffer,
				static_cast<UINT64>(groupIndex) * sizeof(D3D12_DRAW_ARGUMENTS),
				nullptr,
				0u);
		};
		executeIndirectGroup(mAdditivePso, 0u, ranges.additiveQuadCount);
		executeIndirectGroup(mAdditivePso, 1u, ranges.additiveMeshCount);
		executeIndirectGroup(mAlphaPso, 2u, ranges.alphaQuadCount);
		executeIndirectGroup(mAlphaPso, 3u, ranges.alphaMeshCount);
	}
	else {
		drawBatch(mAdditivePso, ranges.additiveQuadStart, ranges.additiveQuadCount, 6u);
		drawBatch(mAdditivePso, ranges.additiveMeshStart, ranges.additiveMeshCount, 36u);
		drawBatch(mAlphaPso, ranges.alphaQuadStart, ranges.alphaQuadCount, 6u);
		drawBatch(mAlphaPso, ranges.alphaMeshStart, ranges.alphaMeshCount, 36u);
	}
	if (gpuParticleDraw || legacyGpuCullDraw) {
		// Both depth-independent particle draw modes finish on this recording.
		// Switch their shared output to COMMON before the next recording uses it.
		D3D12_RESOURCE_BARRIER finishIndirect[] = {
			InitResourceBarrier(gpuParticleDraw ? mGpuParticleInstances : mGpuInstanceOutput,
				D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, D3D12_RESOURCE_STATE_COMMON),
			InitResourceBarrier(gpuParticleDraw ? mGpuParticleIndirectArgs : mIndirectArgsBuffer,
				D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT, D3D12_RESOURCE_STATE_COMMON)
		};
		ctx.cmd->ResourceBarrier(_countof(finishIndirect), finishIndirect);
	}
	DrawSourceSurfaces(ctx, effects, graphicsHeap);
	TraceEffectsRendererPhase("Draw.end", gpuParticleDraw ? mGpuParticleCapacity : mScratchInstances.size());
}

void EffectsRenderer::Shutdown() {
	ReleaseSourceSurfaces();
	ReleaseGpuParticleResources();
	ReleaseGpuDrivenResources();
	ReleasePipelineState();
	DeferredReleaseAndNull(mRootSignature, "Effects.RootSignature");
	DeferredReleaseAndNull(mAtlasTexture, "Effects.AtlasTexture");
	for (ID3D12Resource*& texture : mExtraTextures) {
		DeferredReleaseAndNull(texture, "Effects.ExtraTexture");
	}
	DeferredReleaseAndNull(mAtlasSrvHeap, "Effects.AtlasSrvHeap");
	mVertexBufferBytes = 0;
	mLastVertexCount = 0;
	mBufferGrewLastFrame = false;
	mGpuDrivenLastFrame = false;
	mGpuIndirectLastFrame = false;
	mScratchInstances.clear();
	for (std::vector<const EffectParticle*>& group : mParticleGroupScratch) {
		group.clear();
	}
	for (std::vector<const EffectParticle*>& ribbons : mRibbonParticleScratch) {
		ribbons.clear();
	}
	mRibbonSegmentScratch.clear();
	mAtlasFormat = DXGI_FORMAT_UNKNOWN;
	for (DXGI_FORMAT& format : mExtraFormats) {
		format = DXGI_FORMAT_UNKNOWN;
	}
	for (bool& attempted : mExtraTextureLoadAttempted) {
		attempted = false;
	}
	mBattlefieldTexturesPrewarmed = false;
}

void EffectsRenderer::ReleaseGpuParticleResources() {
	DeferredReleaseAndNull(mGpuParticlePipelineState, "Effects.GpuParticlePipelineState");
	DeferredReleaseAndNull(mGpuParticleRootSignature, "Effects.GpuParticleRootSignature");
	DeferredReleaseAndNull(mGpuParticlePool, "Effects.GpuParticlePool");
	DeferredReleaseAndNull(mSourceSpritePrograms,"Effects.NativeSpriteCurves");
	mSourceSpriteOwner=nullptr;
	mSourceSpriteProgramWords=0;
	for (ID3D12Resource*& aliveList : mGpuAliveIndices) {
		DeferredReleaseAndNull(aliveList, "Effects.GpuAliveList");
	}
	DeferredReleaseAndNull(mGpuDeadIndices, "Effects.GpuDeadList");
	DeferredReleaseAndNull(mGpuParticleCounters, "Effects.GpuParticleCounters");
	DeferredReleaseAndNull(mGpuParticleInstances, "Effects.GpuParticleInstances");
	DeferredReleaseAndNull(mGpuParticleIndirectArgs, "Effects.GpuParticleIndirectArgs");
	mGpuParticleCapacity = 0u;
	mGpuParticleReadAliveIndex = 0u;
	mGpuParticleFrameIndex = 0u;
	mLastGpuParticleResetSerial = 0u;
	mGpuParticleInitializationAttempted = false;
	mGpuParticlePoolInitialized = false;
}

void EffectsRenderer::ReleaseGpuDrivenResources() {
	DeferredReleaseAndNull(mGpuCullPipelineState, "Effects.GpuCullPipelineState");
	DeferredReleaseAndNull(mGpuCullRootSignature, "Effects.GpuCullRootSignature");
	DeferredReleaseAndNull(mGpuInstanceOutput, "Effects.GpuInstanceOutput");
	DeferredReleaseAndNull(mIndirectArgsBuffer, "Effects.IndirectArgs");
	DeferredReleaseAndNull(mDrawCommandSignature, "Effects.DrawCommandSignature");
	mGpuOutputCapacity = 0;
	mGpuCullInitializationAttempted = false;
}

bool EffectsRenderer::EnsurePipelineState(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat) {
	if (mAdditivePso && mAlphaPso && mPsoColorFormat == colorFormat && mPsoDepthFormat == depthFormat) {
		return true;
	}
	ReleasePipelineState();
	mAdditivePso = CreateEffectsPso(mRootSignature, colorFormat, depthFormat, false);
	mAlphaPso = CreateEffectsPso(mRootSignature, colorFormat, depthFormat, true);
	mPsoColorFormat = colorFormat;
	mPsoDepthFormat = depthFormat;
	return mAdditivePso != nullptr && mAlphaPso != nullptr;
}

void EffectsRenderer::BuildInstances(const RenderFrameContext& ctx, const EffectsSystem& effects, std::vector<EffectInstance>& outInstances, InstanceDrawRanges& outRanges) const {
	const std::vector<EffectParticle>& particles = effects.GetParticles();
	outInstances.clear();
	outRanges = {};
	if (outInstances.capacity() < particles.size()) {
		outInstances.reserve(particles.size());
	}

	const XMMATRIX inverseView = XMMatrixInverse(nullptr, ctx.camera->mViewMatrix);
	const ViewFrustumCullData mainViewFrustum = ctx.mainViewFrustumCullingEnabled
		? BuildViewFrustumCullData(ctx.camera->mViewMatrix, *ctx.projection, 0.20f)
		: ViewFrustumCullData{};
	XMFLOAT3 right = {};
	XMFLOAT3 up = {};
	XMFLOAT3 viewForward = {};
	XMStoreFloat3(&right, XMVector3Normalize(inverseView.r[0]));
	XMStoreFloat3(&up, XMVector3Normalize(inverseView.r[1]));
	XMStoreFloat3(&viewForward, XMVector3Normalize(inverseView.r[2]));
	XMFLOAT3 cameraPosition = { ctx.cameraPosition.x, ctx.cameraPosition.y, ctx.cameraPosition.z };
	if (std::abs(cameraPosition.x) + std::abs(cameraPosition.y) + std::abs(cameraPosition.z) <= 0.0001f) {
		XMStoreFloat3(&cameraPosition, ctx.camera->mPosition);
	}
	for (std::vector<const EffectParticle*>& group : mParticleGroupScratch) {
		group.clear();
	}
	for (std::vector<const EffectParticle*>& ribbons : mRibbonParticleScratch) {
		ribbons.clear();
	}
	mRequiredTextureSlots.fill(false);
	const auto markTextureSlot = [&](uint32_t slot) {
		if (slot < mRequiredTextureSlots.size()) {
			mRequiredTextureSlots[slot] = true;
		}
	};
	// Classify once. The previous implementation rescanned the complete particle
	// pool for additive/alpha, ribbon/non-ribbon and mesh/non-mesh groups.
	for (const EffectParticle& particle : particles) {
		if (particle.shape != EffectParticleShape::Ribbon) {
			const float maximumSize = (std::max)(
				particle.startSize,
				(std::max)(particle.midSize, particle.endSize));
			const float aspect = (std::max)(1.0f, std::fabs(particle.aspectRatio));
			const float meshScale = particle.shape == EffectParticleShape::MeshProxy
				? (std::max)(1.0f, particle.meshScale)
				: 1.0f;
			const float conservativeRadius = maximumSize * aspect * meshScale * 1.65f + 0.35f;
			if (!ViewFrustumIntersectsSphere(mainViewFrustum, particle.position, conservativeRadius)) {
				continue;
			}
		}
		markTextureSlot(particle.textureSlot);
		markTextureSlot(particle.noiseTextureSlot);
		markTextureSlot(particle.normalTextureSlot);
		markTextureSlot(particle.flowTextureSlot);
		const size_t blendIndex = particle.blendMode == EffectParticleBlendMode::Alpha ? 1u : 0u;
		if (particle.shape == EffectParticleShape::Ribbon && particle.ribbonId != 0u) {
			mRibbonParticleScratch[blendIndex].push_back(&particle);
			continue;
		}
		const size_t meshIndex = particle.shape == EffectParticleShape::MeshProxy ? 1u : 0u;
		mParticleGroupScratch[blendIndex * 2u + meshIndex].push_back(&particle);
	}

	const auto applyParticleParams = [](EffectInstance& instance, const EffectParticle& particle) {
		instance.params = {
			static_cast<float>(static_cast<uint32_t>(particle.shape)),
			particle.softness,
			static_cast<float>(static_cast<uint32_t>(particle.blendMode)),
			static_cast<float>(particle.atlasIndex)
		};
		instance.params2 = {
			particle.depthFade,
			static_cast<float>(particle.textureSlot),
			static_cast<float>(particle.atlasColumns),
			static_cast<float>(particle.atlasRows)
		};
		instance.params3 = {
			static_cast<float>(particle.noiseTextureSlot),
			static_cast<float>(particle.flowTextureSlot),
			static_cast<float>(particle.normalTextureSlot),
			static_cast<float>(particle.materialFlags)
		};
		instance.params4 = {
			(std::max)(0.0f, (std::min)(particle.age / (std::max)(0.001f, particle.lifetime), 1.0f)),
			particle.noiseScale,
			particle.distortionStrength,
			particle.dissolveStrength
		};
		instance.params5 = {
			particle.uvScroll.x,
			particle.uvScroll.y,
			particle.randomPhase,
			particle.pulseStrength
		};
		instance.params6 = {
			static_cast<float>(particle.atlasNextIndex),
			particle.atlasFrameBlend,
			particle.meshProxyKind == 6u ? 1.0f : 0.0f,
			0.0f
		};
	};
	const DebugRuntimeSettings& effectsSettings = GetDebugRuntimeSettings();
	const float hdrVisibilityBoost = std::clamp(effectsSettings.effectsHdrBoost, 0.25f, 12.0f);
	const float alphaContributionBoost = std::clamp(effectsSettings.effectsAlphaBoost, 0.25f, 6.0f);
	const auto particleColor = [hdrVisibilityBoost, alphaContributionBoost](const EffectParticle& particle, float fade) {
		XMFLOAT4 color = particle.color;
		const float colorScale = particle.blendMode == EffectParticleBlendMode::Additive
			? particle.bloomBoost * hdrVisibilityBoost
			: alphaContributionBoost;
		color.x *= colorScale;
		color.y *= colorScale;
		color.z *= colorScale;
		color.w = (std::min)(1.0f, color.w * fade * (particle.blendMode == EffectParticleBlendMode::Alpha ? alphaContributionBoost : 1.0f));
		return color;
	};
	const auto particleSortDepth = [&](const XMFLOAT3& position) {
		return Dot3(Add3(position, Scale3(cameraPosition, -1.0f)), viewForward);
	};
	const auto particleNormalizedAge = [](const EffectParticle& particle) {
		return (std::max)(0.0f, (std::min)(particle.age / (std::max)(0.001f, particle.lifetime), 1.0f));
	};
	const auto particleSortLess = [&](const EffectParticle* a, const EffectParticle* b) {
		if (!a || !b) {
			return b != nullptr;
		}
		if (a->sortMode != b->sortMode) {
			return static_cast<uint32_t>(a->sortMode) < static_cast<uint32_t>(b->sortMode);
		}
		switch (a->sortMode) {
		case VfxSortMode::None: return false;
		case VfxSortMode::AgeAscending: return particleNormalizedAge(*a) < particleNormalizedAge(*b);
		case VfxSortMode::AgeDescending: return particleNormalizedAge(*a) > particleNormalizedAge(*b);
		case VfxSortMode::DepthBackToFront:
		default: return particleSortDepth(a->position) > particleSortDepth(b->position);
		}
	};

	const auto appendRibbonStrips = [&](EffectParticleBlendMode blendMode) {
		const size_t blendIndex = blendMode == EffectParticleBlendMode::Alpha ? 1u : 0u;
		std::vector<const EffectParticle*>& ribbonParticles = mRibbonParticleScratch[blendIndex];
		std::sort(ribbonParticles.begin(), ribbonParticles.end(), [](const EffectParticle* a, const EffectParticle* b) {
			return a->ribbonId != b->ribbonId ? a->ribbonId < b->ribbonId : a->ribbonSegmentIndex < b->ribbonSegmentIndex;
		});
		std::vector<RibbonSegmentScratch>& segments = mRibbonSegmentScratch;
		segments.clear();
		if (segments.capacity() < ribbonParticles.size()) {
			segments.reserve(ribbonParticles.size());
		}
		for (size_t i = 0; i + 1 < ribbonParticles.size(); ++i) {
			const EffectParticle* particle = ribbonParticles[i];
			const EffectParticle* nextParticle = ribbonParticles[i + 1];
			if (particle->ribbonSegmentIndex + 1 >= particle->ribbonSegmentCount ||
				nextParticle->ribbonId != particle->ribbonId ||
				nextParticle->ribbonSegmentIndex != particle->ribbonSegmentIndex + 1) {
				continue;
			}
			const XMFLOAT3 center = Scale3(Add3(particle->position, nextParticle->position), 0.5f);
			segments.push_back({ particle, nextParticle, particleSortDepth(center),
				(particleNormalizedAge(*particle) + particleNormalizedAge(*nextParticle)) * 0.5f, particle->sortMode });
		}
		if (blendMode == EffectParticleBlendMode::Alpha) {
			std::stable_sort(segments.begin(), segments.end(), [](const RibbonSegmentScratch& a, const RibbonSegmentScratch& b) {
				if (a.sortMode != b.sortMode) {
					return static_cast<uint32_t>(a.sortMode) < static_cast<uint32_t>(b.sortMode);
				}
				switch (a.sortMode) {
				case VfxSortMode::None: return false;
				case VfxSortMode::AgeAscending: return a.normalizedAge < b.normalizedAge;
				case VfxSortMode::AgeDescending: return a.normalizedAge > b.normalizedAge;
				case VfxSortMode::DepthBackToFront:
				default: return a.depth > b.depth;
				}
			});
		}
		for (const RibbonSegmentScratch& segment : segments) {
			const EffectParticle& particle = *segment.particle;
			const EffectParticle& nextParticle = *segment.nextParticle;
			const float t0 = particleNormalizedAge(particle);
			const float t1 = particleNormalizedAge(nextParticle);
			const float fade0 = (1.0f - t0) * (1.0f - t0);
			const float fade1 = (1.0f - t1) * (1.0f - t1);
			const float width0 = EvaluateParticleSize(particle, t0);
			const float width1 = EvaluateParticleSize(nextParticle, t1);
			if (width0 <= 0.0001f || width1 <= 0.0001f || (fade0 <= 0.001f && fade1 <= 0.001f)) {
				continue;
			}
			const XMFLOAT3 averageAxis = Normalize3Or(Add3(particle.axisUp, nextParticle.axisUp), up);
			const XMFLOAT3 segmentDir = Normalize3Or(Add3(nextParticle.position, Scale3(particle.position, -1.0f)), viewForward);
			const XMFLOAT3 cameraWidthAxis = Normalize3Or(Cross3(segmentDir, viewForward), averageAxis);
			const bool worldPlane = particle.facingMode == EffectParticleFacingMode::WorldPlane || nextParticle.facingMode == EffectParticleFacingMode::WorldPlane;
			const float worldWeight = worldPlane ? 0.88f : 0.62f;
			const XMFLOAT3 widthAxis = Normalize3Or(Add3(Scale3(averageAxis, worldWeight), Scale3(cameraWidthAxis, 1.0f - worldWeight)), averageAxis);
			const float segmentCount = (std::max)(1.0f, static_cast<float>(particle.ribbonSegmentCount - 1));
			const float uvScale = (std::max)(0.05f, particle.ribbonUvScale);
			EffectInstance instance = {};
			instance.origin = particle.position;
			instance.axisRight = widthAxis;
			instance.axisUp = {
				static_cast<float>(particle.ribbonSegmentIndex) / segmentCount,
				static_cast<float>(particle.ribbonSegmentIndex + 1) / segmentCount,
				0.0f
			};
			instance.axisForward = nextParticle.position;
			instance.drawParams = { 1.0f, width0, width1, uvScale };
			instance.color = particleColor(particle, fade0);
			instance.colorEnd = particleColor(nextParticle, fade1);
			applyParticleParams(instance, particle);
			outInstances.push_back(instance);
		}
	};

	const auto appendParticles = [&](EffectParticleBlendMode blendMode, bool meshOnly) {
		const size_t blendIndex = blendMode == EffectParticleBlendMode::Alpha ? 1u : 0u;
		const size_t meshIndex = meshOnly ? 1u : 0u;
		std::vector<const EffectParticle*>& drawableParticles = mParticleGroupScratch[blendIndex * 2u + meshIndex];
		if (blendMode == EffectParticleBlendMode::Alpha) {
			std::stable_sort(drawableParticles.begin(), drawableParticles.end(), particleSortLess);
		}
		for (const EffectParticle* particlePtr : drawableParticles) {
			const EffectParticle& particle = *particlePtr;
			const float t = particleNormalizedAge(particle);
			const float pulseWave = 0.5f + 0.5f * std::sin(t * 19.0f + particle.randomPhase);
			const float size = EvaluateParticleSize(particle, t) * (1.0f + particle.pulseStrength * 0.18f * pulseWave);
			const float linearFade = 1.0f - t;
			const float fade = particle.shape == EffectParticleShape::Spark ? linearFade : linearFade * linearFade;
			if (size <= 0.0001f || fade <= 0.001f) {
				continue;
			}
			const float aspect = (std::max)(0.05f, particle.aspectRatio);
			EffectInstance instance = {};
			instance.origin = particle.position;
			instance.color = particleColor(particle, fade);
			instance.colorEnd = instance.color;
			applyParticleParams(instance, particle);
			if (meshOnly) {
				const float meshSize = size * (std::max)(0.65f, aspect * 0.55f);
				const float yaw = particle.rotationRadians;
				const float c = std::cos(yaw);
				const float s = std::sin(yaw);
				const XMFLOAT3 baseRight = Normalize3Or(particle.axisRight, right);
				const XMFLOAT3 baseUp = Normalize3Or(particle.axisUp, up);
				const XMFLOAT3 baseForward = Normalize3Or(Cross3(baseRight, baseUp), viewForward);
				const XMFLOAT3 meshRight = Normalize3Or(Add3(Scale3(baseRight, c), Scale3(baseForward, s)), baseRight);
				const XMFLOAT3 meshForward = Normalize3Or(Add3(Scale3(baseRight, -s), Scale3(baseForward, c)), baseForward);
				const float kindStretch = particle.meshProxyKind == 2u ? 1.65f : (particle.meshProxyKind == 3u ? 1.35f : 1.0f);
				const float sx = meshSize * particle.meshScale * (particle.meshProxyKind == 5u ? 1.35f : 0.82f);
				const float sy = meshSize * particle.meshScale * (particle.meshProxyKind == 6u ? 0.64f : kindStretch);
				const float sz = meshSize * particle.meshScale * (particle.meshProxyKind == 4u ? 0.56f : 0.78f);
				instance.axisRight = Scale3(meshRight, sx);
				instance.axisUp = Scale3(baseUp, sy);
				instance.axisForward = Scale3(meshForward, sz);
				instance.drawParams = { 2.0f, static_cast<float>(particle.meshProxyKind), 0.0f, 0.0f };
			}
			else if (particle.shape == EffectParticleShape::Spark) {
				const XMFLOAT3 fallbackDir = particle.facingMode == EffectParticleFacingMode::WorldPlane
					? Normalize3Or(particle.axisRight, right) : right;
				const XMFLOAT3 sparkDir = Normalize3Or(particle.velocity, fallbackDir);
				const XMFLOAT3 fallbackWidth = Normalize3Or(Cross3(sparkDir, up), right);
				const XMFLOAT3 widthAxis = Normalize3Or(Cross3(sparkDir, viewForward), fallbackWidth);
				instance.axisRight = Scale3(sparkDir, size * (std::max)(1.0f, aspect));
				instance.axisUp = Scale3(widthAxis, (std::max)(size * 0.12f, 0.0025f));
				instance.drawParams.x = 0.0f;
			}
			else {
				const float c = std::cos(particle.rotationRadians);
				const float s = std::sin(particle.rotationRadians);
				const XMFLOAT3 baseRight = particle.facingMode == EffectParticleFacingMode::WorldPlane ? Normalize3Or(particle.axisRight, right) : right;
				const XMFLOAT3 baseUp = particle.facingMode == EffectParticleFacingMode::WorldPlane ? Normalize3Or(particle.axisUp, up) : up;
				instance.axisRight = Scale3(Add3(Scale3(baseRight, c), Scale3(baseUp, s)), size * aspect);
				instance.axisUp = Scale3(Add3(Scale3(baseRight, -s), Scale3(baseUp, c)), size);
				instance.drawParams.x = 0.0f;
			}
			outInstances.push_back(instance);
		}
	};

	outRanges.additiveQuadStart = outInstances.size();
	appendRibbonStrips(EffectParticleBlendMode::Additive);
	appendParticles(EffectParticleBlendMode::Additive, false);
	outRanges.additiveQuadCount = outInstances.size() - outRanges.additiveQuadStart;
	outRanges.additiveMeshStart = outInstances.size();
	appendParticles(EffectParticleBlendMode::Additive, true);
	outRanges.additiveMeshCount = outInstances.size() - outRanges.additiveMeshStart;
	outRanges.alphaQuadStart = outInstances.size();
	appendRibbonStrips(EffectParticleBlendMode::Alpha);
	appendParticles(EffectParticleBlendMode::Alpha, false);
	outRanges.alphaQuadCount = outInstances.size() - outRanges.alphaQuadStart;
	outRanges.alphaMeshStart = outInstances.size();
	appendParticles(EffectParticleBlendMode::Alpha, true);
	outRanges.alphaMeshCount = outInstances.size() - outRanges.alphaMeshStart;
}

void EffectsRenderer::ReleasePipelineState() {
	DeferredReleaseAndNull(mSourcePso, "Effects.SourceSurfacePso");
	DeferredReleaseAndNull(mAdditivePso, "Effects.AdditivePso");
	DeferredReleaseAndNull(mAlphaPso, "Effects.AlphaPso");
	mPsoColorFormat = DXGI_FORMAT_UNKNOWN;
	mPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
}

#include "EffectsSourceSurfaceRenderer.inl"
