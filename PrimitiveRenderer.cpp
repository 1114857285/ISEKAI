/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "PrimitiveRenderer.h"
#include "StaticWorldGpuBatch.h"
#include "DescriptorAllocator.h"
#include "UploadManager.h"
#include "ForwardRenderTargets.h"

#include "FrameResources.h"

#include "Camera.h"
#include "DebugRuntimeSettings.h"
#include "RenderFrameContext.h"
#include "ShadowRenderer.h"
#include "TransparentDrawQueue.h"

#include <DirectXCollision.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <utility>
#include <wrl/client.h>

using namespace DirectX;

namespace {
#if defined(NDEBUG)
	// Use only the FXC outputs alongside this process, never another worktree's
	// build or a working-directory cache. Check each source in the include
	// closure so local HLSL edits keep the existing source-compile behaviour.
	bool ReadFreshFurStage(const std::filesystem::path& directory,const wchar_t* filename,
		std::initializer_list<const wchar_t*> dependencies,ID3DBlob** output) {
		const auto binary=directory/filename;
		std::error_code error;
		const auto cooked=std::filesystem::last_write_time(binary,error);
		if (error) return false;
		for (const wchar_t* source:dependencies) {
			const auto edited=std::filesystem::last_write_time(source,error);
			if (error || edited>cooked) return false;
		}
		return SUCCEEDED(D3DReadFileToBlob(binary.c_str(),output)) && *output && (*output)->GetBufferSize()>0;
	}
	std::filesystem::path FurShaderBuildDirectory() {
		wchar_t file[32768];
		const DWORD length=GetModuleFileNameW(nullptr,file,static_cast<DWORD>(std::size(file)));
		return length && length<std::size(file) ? std::filesystem::path(std::wstring(file,length)).parent_path() :
			std::filesystem::path{};
	}
#endif
	constexpr UINT kPrimitiveSrvDiffuseIrradiance = 0;
	constexpr UINT kPrimitiveSrvPrefilteredColor = 1;
	constexpr UINT kPrimitiveSrvBrdfLut = 2;
	constexpr UINT kPrimitiveSrvBaseColor = 3;
	constexpr UINT kPrimitiveSrvNormal = 4;
	constexpr UINT kPrimitiveSrvRoughness = 5;
	constexpr UINT kPrimitiveSrvMetallic = 6;
	constexpr UINT kPrimitiveSrvAo = 7;
	constexpr UINT kPrimitiveSrvEmissive = 8;
	constexpr UINT kPrimitiveSrvShadow = 9;
	constexpr UINT kPrimitiveSrvCount = 10;
	constexpr float kFurFadeStartMeters = 17.0f;
	constexpr float kFurMaxDistanceMeters = 22.0f;

	struct PrimitiveFrameConstants {
		XMFLOAT4X4 projection = {};
		XMFLOAT4X4 view = {};
		XMFLOAT4 cameraPosition = {};
		XMFLOAT4 environmentLightingParams = { 1.0f, 1.0f, 0.85f, 0.65f };
		XMFLOAT4 reflectionProbeCenter = { 0.0f, 0.0f, 0.0f, 0.0f };
		XMFLOAT4 reflectionProbeExtents = { 1.0f, 1.0f, 1.0f, 0.0f };
		XMFLOAT4 pointLightPositionRadius[RenderFrameContext::kMaxPointLights] = {};
		XMFLOAT4 pointLightColorIntensity[RenderFrameContext::kMaxPointLights] = {};
		XMFLOAT4 pointLightParams = { 0.0f, 1.0f, 0.0f, 0.0f };
		XMFLOAT4 fixtureRoomMin[16] = {}, fixtureRoomMax[16] = {};
		XMFLOAT4 fixtureBlockerMin[384] = {}, fixtureBlockerMax[384] = {};
		XMFLOAT4 fixtureBounce[RenderFrameContext::kMaxPointLights * 48] = {};
		XMFLOAT4 fixtureReceiverMin[RenderFrameContext::kMaxPointLights * 16] = {};
		XMFLOAT4 fixtureReceiverMax[RenderFrameContext::kMaxPointLights * 16] = {};
	};
	static_assert(sizeof(PrimitiveFrameConstants) <= 64 * 1024,
		"Primitive frame constants must fit one D3D12 constant buffer.");

	struct PrimitiveObjectConstants {
		XMFLOAT4X4 world = {};
		XMFLOAT4X4 normalWorld = {};
		XMFLOAT4 baseColor = { 1.0f, 1.0f, 1.0f, 1.0f };
		XMFLOAT4 material = { 0.0f, 0.75f, 1.0f, 0.0f };
		XMFLOAT4 textureTransform = { 1.0f, 1.0f, 0.0f, 0.0f };
		XMFLOAT4 textureUvClampRect = { 0.0f, 0.0f, 1.0f, 1.0f };
		XMFLOAT4 surfaceStain = { 0.0f, 0.0f, 0.0f, 0.0f };
	};

	struct PrimitiveIdObjectConstants {
		XMFLOAT4X4 world = {};
		XMFLOAT4 ids = { 0.0f, 0.0f, 0.0f, 0.0f };
	};

	struct PrimitiveShadowObjectConstants {
		XMFLOAT4X4 world = {};
	};

	static_assert(sizeof(PrimitiveInstanceData) == sizeof(XMFLOAT4) * 13, "Primitive instance layout must match HLSL.");
	static_assert(sizeof(XMFLOAT4X4) == sizeof(XMFLOAT4) * 4 &&
		offsetof(PrimitiveInstanceData, world0) == 0 &&
		offsetof(PrimitiveInstanceData, world1) == sizeof(XMFLOAT4) &&
		offsetof(PrimitiveInstanceData, world2) == sizeof(XMFLOAT4) * 2 &&
		offsetof(PrimitiveInstanceData, world3) == sizeof(XMFLOAT4) * 3,
		"Full and shadow-only instance buffers must expose the same four world rows.");

	XMFLOAT4 MatrixRow(const XMFLOAT4X4& m, int row) {
		switch (row) {
		case 0: return { m._11, m._12, m._13, m._14 };
		case 1: return { m._21, m._22, m._23, m._24 };
		case 2: return { m._31, m._32, m._33, m._34 };
		default: return { m._41, m._42, m._43, m._44 };
		}
	}

	D3D12_DEPTH_STENCIL_DESC MakeDepthStencilDesc() {
		D3D12_DEPTH_STENCIL_DESC depth = {};
		depth.DepthEnable = TRUE;
		depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
		depth.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		depth.StencilEnable = FALSE;
		depth.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
		depth.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;
		return depth;
	}

	D3D12_DEPTH_STENCIL_DESC MakeSceneDepthStencilDesc() {
		D3D12_DEPTH_STENCIL_DESC depth = MakeDepthStencilDesc();
		// Bit 0 classifies dynamic actors as non-receivers for ground marks. This is
		// written during the existing opaque draw, so it adds no geometry pass.
		depth.StencilEnable = TRUE;
		depth.StencilReadMask = 0x01;
		depth.StencilWriteMask = 0x01;
		depth.FrontFace.StencilFailOp = D3D12_STENCIL_OP_KEEP;
		depth.FrontFace.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
		depth.FrontFace.StencilPassOp = D3D12_STENCIL_OP_REPLACE;
		depth.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
		depth.BackFace = depth.FrontFace;
		return depth;
	}

	D3D12_DEPTH_STENCIL_DESC MakeIdDepthStencilDesc() {
		D3D12_DEPTH_STENCIL_DESC depth = MakeDepthStencilDesc();
		depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
		return depth;
	}

	D3D12_RASTERIZER_DESC MakeRasterizerDesc() {
		D3D12_RASTERIZER_DESC raster = {};
		raster.FillMode = D3D12_FILL_MODE_SOLID;
		raster.CullMode = D3D12_CULL_MODE_NONE;
		raster.FrontCounterClockwise = FALSE;
		raster.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
		raster.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
		raster.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
		raster.DepthClipEnable = TRUE;
		raster.MultisampleEnable = FALSE;
		raster.AntialiasedLineEnable = FALSE;
		raster.ForcedSampleCount = 0;
		raster.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
		return raster;
	}

	D3D12_BLEND_DESC MakeOpaqueBlendDesc() {
		D3D12_BLEND_DESC blend = {};
		blend.AlphaToCoverageEnable = FALSE;
		blend.IndependentBlendEnable = FALSE;
		D3D12_RENDER_TARGET_BLEND_DESC rt = {};
		rt.BlendEnable = FALSE;
		rt.LogicOpEnable = FALSE;
		rt.SrcBlend = D3D12_BLEND_ONE;
		rt.DestBlend = D3D12_BLEND_ZERO;
		rt.BlendOp = D3D12_BLEND_OP_ADD;
		rt.SrcBlendAlpha = D3D12_BLEND_ONE;
		rt.DestBlendAlpha = D3D12_BLEND_ZERO;
		rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		rt.LogicOp = D3D12_LOGIC_OP_NOOP;
		rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
		for (int i = 0; i < 8; ++i) {
			blend.RenderTarget[i] = rt;
		}
		return blend;
	}

	ID3D12RootSignature* CreatePrimitiveRootSignature() {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) {
			return nullptr;
		}
		D3D12_DESCRIPTOR_RANGE textureRange = {};
		textureRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		textureRange.NumDescriptors = kPrimitiveSrvShadow;
		textureRange.BaseShaderRegister = 0;
		textureRange.RegisterSpace = 0;
		textureRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_DESCRIPTOR_RANGE shadowRange = {};
		shadowRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		shadowRange.NumDescriptors = 1;
		shadowRange.BaseShaderRegister = kPrimitiveSrvShadow;
		shadowRange.RegisterSpace = 0;
		shadowRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER rootParameters[5] = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[0].Descriptor.ShaderRegister = 0;
		rootParameters[0].Descriptor.RegisterSpace = 0;
		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[1].Descriptor.ShaderRegister = 1;
		rootParameters[1].Descriptor.RegisterSpace = 0;
		rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[2].DescriptorTable.NumDescriptorRanges = 1;
		rootParameters[2].DescriptorTable.pDescriptorRanges = &textureRange;
		rootParameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		rootParameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[3].Descriptor.ShaderRegister = 2;
		rootParameters[3].Descriptor.RegisterSpace = 0;
		rootParameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[4].DescriptorTable.NumDescriptorRanges = 1;
		rootParameters[4].DescriptorTable.pDescriptorRanges = &shadowRange;

		D3D12_STATIC_SAMPLER_DESC samplers[2] = {};
		samplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		samplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		samplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		samplers[0].MipLODBias = 0.0f;
		samplers[0].MaxAnisotropy = 1;
		samplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
		samplers[0].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
		samplers[0].MinLOD = 0.0f;
		samplers[0].MaxLOD = D3D12_FLOAT32_MAX;
		samplers[0].ShaderRegister = 0;
		samplers[0].RegisterSpace = 0;
		samplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		samplers[1] = samplers[0];
		samplers[1].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
		samplers[1].AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
		samplers[1].AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
		samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
		samplers[1].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		samplers[1].ShaderRegister = 1;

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
				printf("[PrimitiveRenderer] Root signature serialize failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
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
			printf("[PrimitiveRenderer] Root signature create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(rootSignature,
			GpuResourceCategory::GlobalObject,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"PrimitiveRenderer.RootSignature",
			L"Primitive Renderer Root Signature");
		return rootSignature;
	}

	ID3D12PipelineState* CreatePrimitivePso(
		ID3D12RootSignature* rootSignature,
		GPUProgram* program,
		DXGI_FORMAT colorFormat,
		DXGI_FORMAT depthFormat,
		bool instanced, DXGI_FORMAT indirectFormat, D3D12_SHADER_BYTECODE geometryShader = {}, bool cameraNearBlend = false,
		const DXGI_FORMAT* targetFormats = nullptr, UINT targetCount = 0) {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device || !rootSignature || !program) {
			return nullptr;
		}
		D3D12_INPUT_ELEMENT_DESC inputElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(PrimitiveMeshVertex, position), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(PrimitiveMeshVertex, normal), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(PrimitiveMeshVertex, tangent), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(PrimitiveMeshVertex, texcoord), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
		};
		D3D12_INPUT_ELEMENT_DESC instancedInputElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(PrimitiveMeshVertex, position), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(PrimitiveMeshVertex, normal), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(PrimitiveMeshVertex, tangent), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(PrimitiveMeshVertex, texcoord), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "INSTANCEWORLD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, world0), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INSTANCEWORLD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, world1), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INSTANCEWORLD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, world2), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INSTANCEWORLD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, world3), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INSTANCENORMAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, normal0), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INSTANCENORMAL", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, normal1), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INSTANCENORMAL", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, normal2), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INSTANCENORMAL", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, normal3), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INSTANCECOLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, baseColor), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INSTANCEMATERIAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, material), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INSTANCETEXFORM", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, textureTransform), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INSTANCETEXCLAMP", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, textureUvClampRect), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INSTANCESTAIN", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, surfaceStain), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 }
		};

		D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
		desc.pRootSignature = rootSignature;
		desc.VS = program->mVertexShader;
		desc.PS = program->mFragmentShader;
		desc.GS = geometryShader;
		desc.BlendState = MakeOpaqueBlendDesc();
		desc.SampleMask = UINT_MAX;
		desc.RasterizerState = MakeRasterizerDesc();
		desc.DepthStencilState = MakeSceneDepthStencilDesc();
		if (cameraNearBlend) {
			// Match the deferred transparency lane: linear HDR color only,
			// the opaque depth remains authoritative, and no stencil is written.
			desc.DepthStencilState = MakeIdDepthStencilDesc();
			auto& color=desc.BlendState.RenderTarget[0];
			color.BlendEnable=TRUE;
			color.SrcBlend=D3D12_BLEND_SRC_ALPHA;
			color.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;
			color.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
		}
		if (instanced) {
			desc.InputLayout = { instancedInputElements, _countof(instancedInputElements) };
		}
		else {
			desc.InputLayout = { inputElements, _countof(inputElements) };
		}
		desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		ForwardRenderTargetLayout::Make(colorFormat, depthFormat, indirectFormat).ApplyTo(desc);
		if (targetFormats) {
			// AI_NAV_CROWN_DEFERRED: a material G-buffer instead of the forward targets.
			desc.NumRenderTargets = targetCount;
			for (UINT i = 0; i < 8; ++i) desc.RTVFormats[i] = i < targetCount ? targetFormats[i] : DXGI_FORMAT_UNKNOWN;
		}
		if (!desc.PS.pShaderBytecode) {
			desc.NumRenderTargets = 0;
			for (auto& format : desc.RTVFormats) format = DXGI_FORMAT_UNKNOWN;
			desc.DepthStencilState.StencilEnable = FALSE;
		}
		desc.SampleDesc.Count = 1;

		ID3D12PipelineState* pso = nullptr;
		const HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
		const bool fur = geometryShader.pShaderBytecode != nullptr;
		if (FAILED(hr)) {
			printf("[PrimitiveRenderer] %sPSO create failed hr=0x%08X\n", cameraNearBlend ? "Camera near blend " : (fur ? "Fur " : (instanced ? "Instanced " : "")), static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(pso,
			GpuResourceCategory::PipelineState,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			cameraNearBlend ? "PrimitiveRenderer.CameraNearBlendPSO" : (fur ? "PrimitiveRenderer.FurPSO" : (instanced ? "PrimitiveRenderer.InstancedPSO" : "PrimitiveRenderer.PSO")),
			cameraNearBlend ? L"Primitive Renderer Camera Near Blend PSO" : (fur ? L"Primitive Renderer Fur PSO" : (instanced ? L"Primitive Renderer Instanced PSO" : L"Primitive Renderer PSO")));
		return pso;
	}

	ID3D12PipelineState* CreatePrimitiveIdPso(
		ID3D12RootSignature* rootSignature,
		GPUProgram* program,
		DXGI_FORMAT objectIdFormat,
		DXGI_FORMAT materialIdFormat,
		DXGI_FORMAT depthFormat) {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device || !rootSignature || !program) {
			return nullptr;
		}
		D3D12_INPUT_ELEMENT_DESC inputElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(PrimitiveMeshVertex, position), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(PrimitiveMeshVertex, normal), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(PrimitiveMeshVertex, tangent), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(PrimitiveMeshVertex, texcoord), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
		};

		D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
		desc.pRootSignature = rootSignature;
		desc.VS = program->mVertexShader;
		desc.PS = program->mFragmentShader;
		desc.BlendState = MakeOpaqueBlendDesc();
		desc.SampleMask = UINT_MAX;
		desc.RasterizerState = MakeRasterizerDesc();
		desc.DepthStencilState = MakeIdDepthStencilDesc();
		desc.InputLayout = { inputElements, _countof(inputElements) };
		desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		desc.NumRenderTargets = 2;
		desc.RTVFormats[0] = objectIdFormat == DXGI_FORMAT_UNKNOWN ? DXGI_FORMAT_R32_UINT : objectIdFormat;
		desc.RTVFormats[1] = materialIdFormat == DXGI_FORMAT_UNKNOWN ? DXGI_FORMAT_R32_UINT : materialIdFormat;
		desc.DSVFormat = depthFormat == DXGI_FORMAT_UNKNOWN ? GetDepthStencilFormat() : depthFormat;
		desc.SampleDesc.Count = 1;

		ID3D12PipelineState* pso = nullptr;
		const HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
		if (FAILED(hr)) {
			printf("[PrimitiveRenderer] ID PSO create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(pso,
			GpuResourceCategory::PipelineState,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"PrimitiveRenderer.IdPSO",
			L"Primitive Renderer ID PSO");
		return pso;
	}

	ID3D12RootSignature* CreatePrimitiveShadowRootSignature() {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) {
			return nullptr;
		}
		D3D12_ROOT_PARAMETER rootParameters[2] = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		rootParameters[0].Descriptor.ShaderRegister = 0;
		rootParameters[0].Descriptor.RegisterSpace = 0;
		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		rootParameters[1].Descriptor.ShaderRegister = 1;
		rootParameters[1].Descriptor.RegisterSpace = 0;

		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters = _countof(rootParameters);
		desc.pParameters = rootParameters;
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
			D3D12_ROOT_SIGNATURE_FLAG_DENY_PIXEL_SHADER_ROOT_ACCESS;

		ID3DBlob* signature = nullptr;
		ID3DBlob* error = nullptr;
		HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
		if (FAILED(hr)) {
			if (error) {
				printf("[PrimitiveRenderer] Shadow root signature serialize failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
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
			printf("[PrimitiveRenderer] Shadow root signature create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(rootSignature,
			GpuResourceCategory::GlobalObject,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"PrimitiveRenderer.ShadowRootSignature",
			L"Primitive Renderer Shadow Root Signature");
		return rootSignature;
	}

	ID3D12PipelineState* CreatePrimitiveShadowPso(
		ID3D12RootSignature* rootSignature,
		GPUProgram* program,
		DXGI_FORMAT depthFormat,
		int depthBias,
		float slopeScaledDepthBias,
		bool instanced) {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device || !rootSignature || !program) {
			return nullptr;
		}
		D3D12_INPUT_ELEMENT_DESC inputElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(PrimitiveMeshVertex, position), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(PrimitiveMeshVertex, normal), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(PrimitiveMeshVertex, tangent), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(PrimitiveMeshVertex, texcoord), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
		};
		D3D12_INPUT_ELEMENT_DESC instancedInputElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(PrimitiveMeshVertex, position), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(PrimitiveMeshVertex, normal), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(PrimitiveMeshVertex, tangent), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(PrimitiveMeshVertex, texcoord), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "INSTANCEWORLD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, world0), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INSTANCEWORLD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, world1), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INSTANCEWORLD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, world2), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INSTANCEWORLD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(PrimitiveInstanceData, world3), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 }
		};

		D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
		desc.pRootSignature = rootSignature;
		desc.VS = program->mVertexShader;
		desc.PS = program->mFragmentShader;
		desc.BlendState = MakeOpaqueBlendDesc();
		desc.SampleMask = UINT_MAX;
		desc.RasterizerState = MakeRasterizerDesc();
		desc.RasterizerState.DepthBias = depthBias;
		desc.RasterizerState.SlopeScaledDepthBias = slopeScaledDepthBias;
		desc.DepthStencilState = MakeDepthStencilDesc();
		if (instanced) {
			desc.InputLayout = { instancedInputElements, _countof(instancedInputElements) };
		}
		else {
			desc.InputLayout = { inputElements, _countof(inputElements) };
		}
		desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		desc.NumRenderTargets = 0;
		desc.DSVFormat = depthFormat == DXGI_FORMAT_UNKNOWN ? DXGI_FORMAT_D32_FLOAT : depthFormat;
		desc.SampleDesc.Count = 1;

		ID3D12PipelineState* pso = nullptr;
		const HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
		if (FAILED(hr)) {
			printf("[PrimitiveRenderer] %sShadow PSO create failed hr=0x%08X\n", instanced ? "Instanced " : "", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(pso,
			GpuResourceCategory::PipelineState,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			instanced ? "PrimitiveRenderer.ShadowInstancedPSO" : "PrimitiveRenderer.ShadowPSO",
			instanced ? L"Primitive Renderer Shadow Instanced PSO" : L"Primitive Renderer Shadow PSO");
		return pso;
	}

	XMFLOAT4X4 IdentityMatrix() {
		XMFLOAT4X4 value = {};
		XMStoreFloat4x4(&value, XMMatrixIdentity());
		return value;
	}

	XMFLOAT4X4 InverseTransposeOrIdentity(const XMFLOAT4X4& world) {
		XMFLOAT4X4 inverseTranspose = IdentityMatrix();
		XMVECTOR determinant = {};
		const XMMATRIX model = XMLoadFloat4x4(&world);
		const XMMATRIX inverseModel = XMMatrixInverse(&determinant, model);
		const float det = XMVectorGetX(determinant);
		if (std::isfinite(det) && std::fabs(det) > 0.00000001f) {
			XMStoreFloat4x4(&inverseTranspose, XMMatrixTranspose(inverseModel));
		}
		return inverseTranspose;
	}

	PrimitiveInstanceData BuildInstanceData(const RenderSubmission& submission, uint32_t materialFlags) {
		PrimitiveInstanceData data = {};
		const XMFLOAT4X4 normalWorld = InverseTransposeOrIdentity(submission.worldTransform);
		data.world0 = MatrixRow(submission.worldTransform, 0);
		data.world1 = MatrixRow(submission.worldTransform, 1);
		data.world2 = MatrixRow(submission.worldTransform, 2);
		data.world3 = MatrixRow(submission.worldTransform, 3);
		data.normal0 = MatrixRow(normalWorld, 0);
		data.normal1 = MatrixRow(normalWorld, 1);
		data.normal2 = MatrixRow(normalWorld, 2);
		data.normal3 = MatrixRow(normalWorld, 3);
		data.baseColor = submission.primitive.baseColor;
		data.material = {
			submission.primitive.metallic,
			submission.primitive.roughness,
			submission.primitive.alpha,
			static_cast<float>(materialFlags)
		};
		const float tiling = (std::max)(0.01f, submission.primitive.textureTiling);
		data.textureTransform = { tiling, tiling, 0.0f, 0.0f };
		data.textureUvClampRect = { 0.0f, 0.0f, 1.0f, 1.0f };
		data.surfaceStain = submission.primitive.surfaceStain;
		return data;
	}

	PrimitiveInstanceData BuildInstanceData(const PrimitiveDirectInstanceDesc& instance, uint32_t materialFlags) {
		PrimitiveInstanceData data = {};
		const XMFLOAT4X4 normalWorld = InverseTransposeOrIdentity(instance.world);
		data.world0 = MatrixRow(instance.world, 0);
		data.world1 = MatrixRow(instance.world, 1);
		data.world2 = MatrixRow(instance.world, 2);
		data.world3 = MatrixRow(instance.world, 3);
		data.normal0 = MatrixRow(normalWorld, 0);
		data.normal1 = MatrixRow(normalWorld, 1);
		data.normal2 = MatrixRow(normalWorld, 2);
		data.normal3 = MatrixRow(normalWorld, 3);
		data.baseColor = instance.color;
		data.material = {
			instance.metallic,
			instance.roughness,
			instance.alpha,
			static_cast<float>(materialFlags)
		};
		const float tiling = (std::max)(0.01f, instance.textureTiling);
		data.textureTransform = { tiling, tiling, 0.0f, 0.0f };
		data.textureUvClampRect = { 0.0f, 0.0f, 1.0f, 1.0f };
		data.surfaceStain = instance.surfaceStain;
		return data;
	}

	uint32_t EncodePrimitiveMaterialId(const RenderSubmission& submission) {
		return 0x1000u + static_cast<uint32_t>(submission.primitive.kind);
	}

	uint32_t EncodeStaticModelMaterialId(RenderAssetHandle asset, uint32_t materialSlot) {
		const uint32_t safeAsset = asset.IsValid() ? (asset.id & 0xFFFFu) : 0u;
		return 0x200000u | (safeAsset << 8) | (materialSlot & 0xFFu);
	}

	PrimitiveMeshBuildDesc UnitBuildDesc(PrimitiveMeshKind kind) {
		PrimitiveMeshBuildDesc desc = {};
		desc.kind = kind;
		desc.size = { 1.0f, 1.0f, 1.0f };
		desc.radius = 0.5f;
		desc.height = 1.0f;
		if (kind == PrimitiveMeshKind::Capsule) {
			desc.height = 2.0f;
		}
		desc.segments = 32;
		return desc;
	}

	DXGI_FORMAT ResolveSrvFormat(ID3D12Resource* texture, DXGI_FORMAT requestedFormat) {
		if (requestedFormat != DXGI_FORMAT_UNKNOWN) {
			return requestedFormat;
		}
		return texture ? texture->GetDesc().Format : DXGI_FORMAT_UNKNOWN;
	}

	D3D12_CPU_DESCRIPTOR_HANDLE OffsetDescriptorHandle(ID3D12DescriptorHeap* heap, UINT index) {
		D3D12_CPU_DESCRIPTOR_HANDLE handle = heap->GetCPUDescriptorHandleForHeapStart();
		const UINT stride = GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
		handle.ptr += static_cast<SIZE_T>(index) * stride;
		return handle;
	}

	D3D12_GPU_DESCRIPTOR_HANDLE OffsetGpuDescriptorHandle(ID3D12DescriptorHeap* heap, UINT index) {
		D3D12_GPU_DESCRIPTOR_HANDLE handle = heap->GetGPUDescriptorHandleForHeapStart();
		const UINT stride = GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
		handle.ptr += static_cast<UINT64>(index) * stride;
		return handle;
	}

	void WriteTextureCubeSrv(ID3D12Resource* texture, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Format = ResolveSrvFormat(texture, DXGI_FORMAT_UNKNOWN);
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
		srvDesc.TextureCube.MostDetailedMip = 0;
		srvDesc.TextureCube.MipLevels = texture->GetDesc().MipLevels;
		srvDesc.TextureCube.ResourceMinLODClamp = 0.0f;
		GetDirect3DDevice()->CreateShaderResourceView(texture, &srvDesc, handle);
	}

	void WriteTexture2DSrv(ID3D12Resource* texture, DXGI_FORMAT format, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Format = ResolveSrvFormat(texture, format);
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D.MostDetailedMip = 0;
		srvDesc.Texture2D.MipLevels = texture->GetDesc().MipLevels;
		srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;
		GetDirect3DDevice()->CreateShaderResourceView(texture, &srvDesc, handle);
	}

	bool CreateMaterialSrvHeap(
		ID3D12Resource* baseColorTexture,
		DXGI_FORMAT baseColorFormat,
		ID3D12Resource* normalTexture,
		DXGI_FORMAT normalFormat,
		ID3D12Resource* roughnessTexture,
		DXGI_FORMAT roughnessFormat,
		ID3D12Resource* metallicTexture,
		DXGI_FORMAT metallicFormat,
		ID3D12Resource* aoTexture,
		DXGI_FORMAT aoFormat,
		ID3D12Resource* emissiveTexture,
		DXGI_FORMAT emissiveFormat,
		const PrimitiveRendererLightingResources& lightingResources,
		ID3D12DescriptorHeap*& outHeap) {
		outHeap = nullptr;
		if (!baseColorTexture || !normalTexture || !roughnessTexture || !metallicTexture || !aoTexture || !emissiveTexture || !GetDirect3DDevice()) {
			return false;
		}
		if (!lightingResources.diffuseIrradianceCubeMap ||
			!lightingResources.prefilteredColorCubeMap ||
			!lightingResources.brdfLut) {
			printf("[PrimitiveRenderer] Missing IBL resources; primitive/model PBR descriptor table was not created.\n");
			return false;
		}
		outHeap = DescriptorAllocator::AllocateCpu(
			kPrimitiveSrvCount,
			D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
			GpuResourceOwnerKind::FeatureOwned,
			"PrimitiveRenderer.PbrSrvHeap",
			L"Primitive Renderer PBR SRV Template").heap;
		if (!outHeap) {
			return false;
		}
		WriteTextureCubeSrv(lightingResources.diffuseIrradianceCubeMap, OffsetDescriptorHandle(outHeap, kPrimitiveSrvDiffuseIrradiance));
		WriteTextureCubeSrv(lightingResources.prefilteredColorCubeMap, OffsetDescriptorHandle(outHeap, kPrimitiveSrvPrefilteredColor));
		WriteTexture2DSrv(lightingResources.brdfLut, DXGI_FORMAT_UNKNOWN, OffsetDescriptorHandle(outHeap, kPrimitiveSrvBrdfLut));
		WriteTexture2DSrv(baseColorTexture, baseColorFormat, OffsetDescriptorHandle(outHeap, kPrimitiveSrvBaseColor));
		WriteTexture2DSrv(normalTexture, normalFormat, OffsetDescriptorHandle(outHeap, kPrimitiveSrvNormal));
		WriteTexture2DSrv(roughnessTexture, roughnessFormat, OffsetDescriptorHandle(outHeap, kPrimitiveSrvRoughness));
		WriteTexture2DSrv(metallicTexture, metallicFormat, OffsetDescriptorHandle(outHeap, kPrimitiveSrvMetallic));
		WriteTexture2DSrv(aoTexture, aoFormat, OffsetDescriptorHandle(outHeap, kPrimitiveSrvAo));
		WriteTexture2DSrv(emissiveTexture, emissiveFormat, OffsetDescriptorHandle(outHeap, kPrimitiveSrvEmissive));
		WriteShadowMapSrv(nullptr, OffsetDescriptorHandle(outHeap, kPrimitiveSrvShadow));
		return true;
	}

	size_t EstimateTextureBytes(ID3D12Resource* texture) {
		if (!texture) {
			return 0;
		}
		const D3D12_RESOURCE_DESC desc = texture->GetDesc();
		const UINT64 pixels = desc.Width * desc.Height * desc.DepthOrArraySize;
		return static_cast<size_t>(pixels * 4);
	}
}

bool PrimitiveRenderer::Init(ID3D12GraphicsCommandList* cmd, const PrimitiveRendererLightingResources& lightingResources) {
	if (mRootSignature) {
		mLightingResources = lightingResources;
		if (!mShadowRootSignature) {
			mShadowRootSignature = CreatePrimitiveShadowRootSignature();
		}
		if (!mDefaultMaterialTextureHeap && cmd) {
			CreateDefaultTexture(cmd);
		}
		return IsReady();
	}
	mLightingResources = lightingResources;
	mRootSignature = CreatePrimitiveRootSignature();
	mShadowRootSignature = CreatePrimitiveShadowRootSignature();
	if (!mRootSignature || !mShadowRootSignature || !cmd) {
		return false;
	}
	if (!CreateDefaultTexture(cmd)) {
		return false;
	}
	UploadMesh(cmd, PrimitiveMeshKind::Cube);
	UploadMesh(cmd, PrimitiveMeshKind::Sphere);
	UploadMesh(cmd, PrimitiveMeshKind::Capsule);
	UploadMesh(cmd, PrimitiveMeshKind::Cylinder);
	UploadMesh(cmd, PrimitiveMeshKind::Cone);
	UploadMesh(cmd, PrimitiveMeshKind::Plane);
	UploadMesh(cmd, PrimitiveMeshKind::Wedge);
	UploadMesh(cmd, PrimitiveMeshKind::Pyramid);
	UploadMesh(cmd, PrimitiveMeshKind::Octahedron);
	for(size_t i=static_cast<size_t>(PrimitiveMeshKind::CharacterBevelBox); i<kPrimitiveMeshKindCount; ++i)
		UploadMesh(cmd,static_cast<PrimitiveMeshKind>(i));
	return IsReady();
}

bool PrimitiveRenderer::IsReady() const {
	return mRootSignature && mDefaultMaterialTextureHeap;
}

bool PrimitiveRenderer::UploadMesh(ID3D12GraphicsCommandList* cmd, PrimitiveMeshKind kind) {
	const size_t index = static_cast<size_t>(kind);
	if (index >= mMeshes.size()) {
		return false;
	}
	PrimitiveGpuMesh& gpuMesh = mMeshes[index];
	if (gpuMesh.ready) {
		return true;
	}
	PrimitiveMeshData mesh = PrimitiveMeshFactory::Build(UnitBuildDesc(kind));
	if (mesh.vertices.empty() || mesh.indices.empty()) {
		return false;
	}
	BoundingBox bounds;
	BoundingBox::CreateFromPoints(bounds,mesh.vertices.size(),&mesh.vertices.front().position,sizeof(PrimitiveMeshVertex));
	gpuMesh.localCenter=bounds.Center;
	gpuMesh.localHalfExtents=bounds.Extents;
	const auto vertexCount = static_cast<UINT>(mesh.vertices.size());
	const auto indexCount = static_cast<UINT>(mesh.indices.size());
	const bool hull = kind == PrimitiveMeshKind::Cube && vertexCount == 24 && indexCount == 36;
	if (hull) {
		// Colour needs one chart per face. Directional depth only needs the
		// eight corners. Bake fractureGrid's positive-face rotation into the
		// index stream so every cracked, non-planar quad keeps its diagonal.
		// Ordinary and tapered faces are planar. A zero normal tells the
		// shadow VS that it must not rotate this grid a second time.
		mesh.vertices.resize(vertexCount + 8);
		mesh.indices.reserve(indexCount * 2);
		for (UINT i = 0; i < indexCount; ++i) {
			const auto& v = mesh.vertices[mesh.indices[i]];
			auto p = v.position;
			const auto& n = v.normal;
			if (n.x + n.y + n.z > 0) {
				const auto face = XMLoadFloat3(&n);
				XMStoreFloat3(&p, XMVector3Cross(face, XMLoadFloat3(&p)) + face * .5f);
			}
			const UINT corner = UINT(p.x > 0) | (UINT(p.y > 0) << 1) | (UINT(p.z > 0) << 2);
			auto& point = mesh.vertices[vertexCount + corner];
			point.position = p;
			point.normal = {};
			mesh.indices.push_back(corner);
		}
		// AI_NAV_CROWN_FRONT_FACES: after the colour and hull streams.
		for (UINT i = 0; i < 18; ++i) mesh.indices.push_back(mesh.indices[i]);
		for (UINT i = 0; i < 18; ++i) mesh.indices.push_back(0);
	}
	const size_t vertexBytes = mesh.vertices.size() * sizeof(PrimitiveMeshVertex);
	const size_t indexBytes = mesh.indices.size() * sizeof(uint32_t);
	if (vertexBytes > static_cast<size_t>((std::numeric_limits<int>::max)()) ||
		indexBytes > static_cast<size_t>((std::numeric_limits<int>::max)())) {
		return false;
	}
	gpuMesh.vertexBuffer = GenBufferObject(cmd, mesh.vertices.data(), static_cast<int>(vertexBytes), D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
	gpuMesh.indexBuffer = GenBufferObject(cmd, mesh.indices.data(), static_cast<int>(indexBytes), D3D12_RESOURCE_STATE_INDEX_BUFFER);
	if (!gpuMesh.vertexBuffer || !gpuMesh.indexBuffer) {
		printf("[PrimitiveRenderer] Mesh upload failed kind=%d\n", static_cast<int>(kind));
		DeferredReleaseAndNull(gpuMesh.vertexBuffer, "PrimitiveRenderer.VertexUploadFailed");
		DeferredReleaseAndNull(gpuMesh.indexBuffer, "PrimitiveRenderer.IndexUploadFailed");
		return false;
	}
	gpuMesh.kind = kind;
	gpuMesh.vertexCount = vertexCount;
	gpuMesh.indexCount = indexCount;
	gpuMesh.vertexBytes = vertexBytes;
	gpuMesh.indexBytes = indexBytes;
	gpuMesh.vertexView.BufferLocation = gpuMesh.vertexBuffer->GetGPUVirtualAddress();
	gpuMesh.vertexView.SizeInBytes = static_cast<UINT>(vertexBytes);
	gpuMesh.vertexView.StrideInBytes = sizeof(PrimitiveMeshVertex);
	gpuMesh.indexView.BufferLocation = gpuMesh.indexBuffer->GetGPUVirtualAddress();
	gpuMesh.indexView.SizeInBytes = static_cast<UINT>(indexBytes);
	gpuMesh.indexView.Format = DXGI_FORMAT_R32_UINT;
	if (hull) {
		gpuMesh.vertexView.SizeInBytes = vertexCount * sizeof(PrimitiveMeshVertex);
		gpuMesh.indexView.SizeInBytes = indexCount * sizeof(uint32_t);
		gpuMesh.hullVertices = {gpuMesh.vertexView.BufferLocation + gpuMesh.vertexView.SizeInBytes,
			8 * sizeof(PrimitiveMeshVertex), sizeof(PrimitiveMeshVertex)};
		gpuMesh.frontIndices = {gpuMesh.indexView.BufferLocation + 2 * gpuMesh.indexView.SizeInBytes,
			gpuMesh.indexView.SizeInBytes, DXGI_FORMAT_R32_UINT};
		gpuMesh.hullIndices = {gpuMesh.indexView.BufferLocation + gpuMesh.indexView.SizeInBytes,
			gpuMesh.indexView.SizeInBytes, DXGI_FORMAT_R32_UINT};
	}
	gpuMesh.ready = true;
	return true;
}

const PrimitiveRenderer::PrimitiveGpuMesh* PrimitiveRenderer::FindMesh(PrimitiveMeshKind kind) const {
	const size_t index = static_cast<size_t>(kind);
	if (index >= mMeshes.size() || !mMeshes[index].ready) {
		if (kind >= PrimitiveMeshKind::CharacterBevelBox && index < mMeshes.size()) return FindMesh(PrimitiveMeshKind::Cube);
		return nullptr;
	}
	return &mMeshes[index];
}

bool PrimitiveRenderer::GetPrimitiveLocalBounds(PrimitiveMeshKind kind, XMFLOAT3& center, XMFLOAT3& extent) const {
	const auto* mesh = FindMesh(kind);
	if (!mesh) return false;
	center = mesh->localCenter;
	extent = mesh->localHalfExtents;
	return true;
}

bool PrimitiveRenderer::GetRigidModelLocalBounds(RenderAssetHandle asset, XMFLOAT3& center, XMFLOAT3& extent) const {
	const auto* mesh = FindModelMesh(asset);
	if (!mesh || !mesh->localBoundsValid || (mesh->deformedVertexView.BufferLocation &&
		mesh->deformationFrame == FrameResources::GetStats().totalBegins)) return false;
	center = mesh->localCenter;
	extent = mesh->localHalfExtents;
	return true;
}

const PrimitiveRenderer::ModelGpuMesh* PrimitiveRenderer::FindModelMesh(RenderAssetHandle asset) const {
	if (!asset.IsValid()) {
		return nullptr;
	}
	for (const ModelGpuMesh& mesh : mModelMeshes) {
		if (mesh.asset.id == asset.id && mesh.ready) {
			return &mesh;
		}
	}
	return nullptr;
}

bool PrimitiveRenderer::HasModelMesh(RenderAssetHandle asset) const {
	return FindModelMesh(asset) != nullptr;
}

size_t PrimitiveRenderer::FindModelTexture(const std::wstring& sourcePath) const {
	if (sourcePath.empty()) {
		return static_cast<size_t>(-1);
	}
	for (size_t i = 0; i < mModelTextures.size(); ++i) {
		if (_wcsicmp(mModelTextures[i].sourcePath.c_str(), sourcePath.c_str()) == 0) {
			return i;
		}
	}
	return static_cast<size_t>(-1);
}

bool PrimitiveRenderer::CreateDefaultTexture(ID3D12GraphicsCommandList* cmd) {
	if (mDefaultWhiteTexture && mDefaultNormalTexture && mDefaultRoughnessTexture &&
		mDefaultMetallicTexture && mDefaultAoTexture && mDefaultEmissiveTexture &&
		mDefaultMaterialTextureHeap) {
		return true;
	}
	if (!cmd) {
		return false;
	}
	auto createSolidTexture = [cmd](const unsigned char rgba[4], ID3D12Resource*& outTexture, DXGI_FORMAT& outFormat) -> bool {
		if (outTexture) {
			return true;
		}
		ImageData image = {};
		image.mDXGI_FORMAT = DXGI_FORMAT_R8G8B8A8_UNORM;
		image.mImageWidth = 1;
		image.mImageHeight = 1;
		image.mBPP = 32;
		image.mBPR = 4;
		image.mPixelData = const_cast<unsigned char*>(rgba);
		image.mPixelDataLen = 4;
		outFormat = DXGI_FORMAT_UNKNOWN;
		outTexture = CreateTexture2DFromImageData(cmd, &image, outFormat);
		return outTexture != nullptr;
	};
	const unsigned char whitePixel[4] = { 255, 255, 255, 255 };
	const unsigned char normalPixel[4] = { 128, 128, 255, 255 };
	const unsigned char roughnessPixel[4] = { 191, 191, 191, 255 };
	const unsigned char metallicPixel[4] = { 0, 0, 0, 255 };
	const unsigned char blackPixel[4] = { 0, 0, 0, 255 };
	DXGI_FORMAT whiteFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT normalFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT roughnessFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT metallicFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT aoFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT emissiveFormat = DXGI_FORMAT_UNKNOWN;
	if (!createSolidTexture(whitePixel, mDefaultWhiteTexture, whiteFormat) ||
		!createSolidTexture(normalPixel, mDefaultNormalTexture, normalFormat) ||
		!createSolidTexture(roughnessPixel, mDefaultRoughnessTexture, roughnessFormat) ||
		!createSolidTexture(metallicPixel, mDefaultMetallicTexture, metallicFormat) ||
		!createSolidTexture(whitePixel, mDefaultAoTexture, aoFormat) ||
		!createSolidTexture(blackPixel, mDefaultEmissiveTexture, emissiveFormat)) {
		return false;
	}
	if (!CreateMaterialSrvHeap(
		mDefaultWhiteTexture,
		whiteFormat,
		mDefaultNormalTexture,
		normalFormat,
		mDefaultRoughnessTexture,
		roughnessFormat,
		mDefaultMetallicTexture,
		metallicFormat,
		mDefaultAoTexture,
		aoFormat,
		mDefaultEmissiveTexture,
		emissiveFormat,
		mLightingResources,
		mDefaultMaterialTextureHeap)) {
		DeferredReleaseAndNull(mDefaultWhiteTexture, "PrimitiveRenderer.DefaultTextureSrvFailed");
		DeferredReleaseAndNull(mDefaultNormalTexture, "PrimitiveRenderer.DefaultTextureSrvFailed");
		DeferredReleaseAndNull(mDefaultRoughnessTexture, "PrimitiveRenderer.DefaultTextureSrvFailed");
		DeferredReleaseAndNull(mDefaultMetallicTexture, "PrimitiveRenderer.DefaultTextureSrvFailed");
		DeferredReleaseAndNull(mDefaultAoTexture, "PrimitiveRenderer.DefaultTextureSrvFailed");
		DeferredReleaseAndNull(mDefaultEmissiveTexture, "PrimitiveRenderer.DefaultTextureSrvFailed");
		return false;
	}
	return true;
}

size_t PrimitiveRenderer::GetOrCreateModelTexture(ID3D12GraphicsCommandList* cmd, const std::wstring& sourcePath) {
	if (sourcePath.empty()) {
		return static_cast<size_t>(-1);
	}
	const size_t existing = FindModelTexture(sourcePath);
	if (existing != static_cast<size_t>(-1)) {
		return existing;
	}
	DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
	ID3D12Resource* texture = CreateTexture2D(cmd, sourcePath.c_str(), format);
	if (!texture) {
		wprintf(L"[PrimitiveRenderer] Failed to load model material texture: %ls\n", sourcePath.c_str());
		return static_cast<size_t>(-1);
	}
	ModelGpuTexture gpuTexture = {};
	gpuTexture.sourcePath = sourcePath;
	gpuTexture.texture = texture;
	gpuTexture.format = format;
	gpuTexture.bytes = EstimateTextureBytes(texture);
	gpuTexture.ready = true;
	mModelTextures.push_back(gpuTexture);
	return mModelTextures.size() - 1;
}

ID3D12DescriptorHeap* PrimitiveRenderer::GetFrameMaterialTextureSetHeap(
	const RenderFrameContext& ctx, size_t textureSetIndex) {
	ID3D12DescriptorHeap* source = mDefaultMaterialTextureHeap;
	if (textureSetIndex < mMaterialTextureSets.size() && mMaterialTextureSets[textureSetIndex].ready) {
		source = mMaterialTextureSets[textureSetIndex].srvHeap;
	}
	if (!source) return nullptr;

	const uint64_t recording = GetD3D12CommandRecordingSerial();
	auto* shadowMap = ctx.shadowsEnabled ? ctx.shadowMap : nullptr;
	if (mMaterialRecordingSerial != recording || mFrameMaterialShadowMap != shadowMap) {
		mFrameMaterialTables.clear();
		mMaterialRecordingSerial = recording;
		mFrameMaterialShadowMap = shadowMap;
	}
	const auto cached = mFrameMaterialTables.find(source);
	if (cached != mFrameMaterialTables.end()) return cached->second;

	auto* table = DescriptorAllocator::AllocateTransientShaderHeap(kPrimitiveSrvCount);
	if (!table) return nullptr;
	GetDirect3DDevice()->CopyDescriptorsSimple(kPrimitiveSrvCount,
		table->GetCPUDescriptorHandleForHeapStart(), source->GetCPUDescriptorHandleForHeapStart(),
		D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	WriteShadowMapSrv(shadowMap, OffsetDescriptorHandle(table, kPrimitiveSrvShadow));
	mFrameMaterialTables.emplace(source, table);
	return table;
}

bool PrimitiveRenderer::IsTextureReady(size_t textureIndex) const {
	return textureIndex < mModelTextures.size() && mModelTextures[textureIndex].ready;
}

PrimitiveRenderer::MaterialTextureSetKey PrimitiveRenderer::ResolveMaterialTextureKeyFromDefaults(
	ID3D12GraphicsCommandList* cmd,
	const PrimitiveRenderDesc& desc,
	size_t baseColor,
	size_t normal,
	size_t roughness,
	size_t metallic,
	size_t ao,
	size_t emissive,
	bool requireExplicitOverride) {
	MaterialTextureSetKey key = {};
	key.baseColor = baseColor;
	key.normal = normal;
	key.roughness = roughness;
	key.metallic = metallic;
	key.ao = ao;
	key.emissive = emissive;
	const auto shouldOverrideTexture = [&](uint32_t flag, size_t currentTexture) -> bool {
		if (!requireExplicitOverride) {
			return true;
		}
		return (desc.materialFlags & flag) != 0 || currentTexture == static_cast<size_t>(-1);
	};
	if (!desc.baseColorTexturePath.empty() && shouldOverrideTexture(PrimitiveMaterialFlag_BaseColorTexture, key.baseColor)) {
		key.baseColor = GetOrCreateModelTexture(cmd, desc.baseColorTexturePath);
	}
	if (!desc.normalTexturePath.empty() && shouldOverrideTexture(PrimitiveMaterialFlag_NormalTexture, key.normal)) {
		key.normal = GetOrCreateModelTexture(cmd, desc.normalTexturePath);
	}
	if (!desc.roughnessTexturePath.empty() && shouldOverrideTexture(PrimitiveMaterialFlag_RoughnessTexture, key.roughness)) {
		key.roughness = GetOrCreateModelTexture(cmd, desc.roughnessTexturePath);
	}
	if (!desc.metallicTexturePath.empty() && shouldOverrideTexture(PrimitiveMaterialFlag_MetallicTexture, key.metallic)) {
		key.metallic = GetOrCreateModelTexture(cmd, desc.metallicTexturePath);
	}
	if (!desc.aoTexturePath.empty() && shouldOverrideTexture(PrimitiveMaterialFlag_AoTexture, key.ao)) {
		key.ao = GetOrCreateModelTexture(cmd, desc.aoTexturePath);
	}
	if (!desc.emissiveTexturePath.empty() && shouldOverrideTexture(PrimitiveMaterialFlag_EmissiveTexture, key.emissive)) {
		key.emissive = GetOrCreateModelTexture(cmd, desc.emissiveTexturePath);
	}
	return key;
}

PrimitiveRenderer::MaterialTextureSetKey PrimitiveRenderer::ResolveMaterialTextureKey(ID3D12GraphicsCommandList* cmd, const PrimitiveRenderDesc& desc, const ModelGpuMesh* mesh) {
	return ResolveMaterialTextureKeyFromDefaults(
		cmd,
		desc,
		mesh ? mesh->baseColorTextureIndex : static_cast<size_t>(-1),
		mesh ? mesh->normalTextureIndex : static_cast<size_t>(-1),
		mesh ? mesh->roughnessTextureIndex : static_cast<size_t>(-1),
		mesh ? mesh->metallicTextureIndex : static_cast<size_t>(-1),
		mesh ? mesh->aoTextureIndex : static_cast<size_t>(-1),
		mesh ? mesh->emissiveTextureIndex : static_cast<size_t>(-1));
}

size_t PrimitiveRenderer::ResolveMaterialTextureSet(ID3D12GraphicsCommandList* cmd, const PrimitiveRenderDesc& desc, const ModelGpuMesh* mesh) {
	const MaterialTextureSetKey key = ResolveMaterialTextureKey(cmd, desc, mesh);
	return ResolveMaterialTextureSet(key);
}

size_t PrimitiveRenderer::ResolveMaterialTextureSet(const MaterialTextureSetKey& key) {
	for (size_t i = 0; i < mMaterialTextureSets.size(); ++i) {
		const MaterialTextureSetKey& candidate = mMaterialTextureSets[i].key;
		if (candidate.baseColor == key.baseColor &&
			candidate.normal == key.normal &&
			candidate.roughness == key.roughness &&
			candidate.metallic == key.metallic &&
			candidate.ao == key.ao &&
			candidate.emissive == key.emissive) {
			return i;
		}
	}
	auto textureResource = [this](size_t index, ID3D12Resource* fallback) -> ID3D12Resource* {
		return IsTextureReady(index) ? mModelTextures[index].texture : fallback;
	};
	auto textureFormat = [this](size_t index, DXGI_FORMAT fallback) -> DXGI_FORMAT {
		return IsTextureReady(index) ? mModelTextures[index].format : fallback;
	};
	ID3D12DescriptorHeap* heap = nullptr;
	if (!CreateMaterialSrvHeap(
		textureResource(key.baseColor, mDefaultWhiteTexture),
		textureFormat(key.baseColor, DXGI_FORMAT_UNKNOWN),
		textureResource(key.normal, mDefaultNormalTexture),
		textureFormat(key.normal, DXGI_FORMAT_UNKNOWN),
		textureResource(key.roughness, mDefaultRoughnessTexture),
		textureFormat(key.roughness, DXGI_FORMAT_UNKNOWN),
		textureResource(key.metallic, mDefaultMetallicTexture),
		textureFormat(key.metallic, DXGI_FORMAT_UNKNOWN),
		textureResource(key.ao, mDefaultAoTexture),
		textureFormat(key.ao, DXGI_FORMAT_UNKNOWN),
		textureResource(key.emissive, mDefaultEmissiveTexture),
		textureFormat(key.emissive, DXGI_FORMAT_UNKNOWN),
		mLightingResources,
		heap)) {
		return static_cast<size_t>(-1);
	}
	MaterialTextureSet set = {};
	set.key = key;
	set.srvHeap = heap;
	set.ready = true;
	mMaterialTextureSets.push_back(set);
	return mMaterialTextureSets.size() - 1;
}

uint32_t PrimitiveRenderer::MaterialFlagsForTextureSet(uint32_t baseFlags, size_t textureSetIndex) const {
	uint32_t flags = baseFlags;
	if (textureSetIndex < mMaterialTextureSets.size() && mMaterialTextureSets[textureSetIndex].ready) {
		const MaterialTextureSetKey& key = mMaterialTextureSets[textureSetIndex].key;
		if (IsTextureReady(key.baseColor)) {
			flags |= PrimitiveMaterialFlag_BaseColorTexture;
		}
		if (IsTextureReady(key.normal)) {
			flags |= PrimitiveMaterialFlag_NormalTexture;
		}
		if (IsTextureReady(key.roughness)) {
			flags |= PrimitiveMaterialFlag_RoughnessTexture;
		}
		if (IsTextureReady(key.metallic)) {
			flags |= PrimitiveMaterialFlag_MetallicTexture;
		}
		if (IsTextureReady(key.ao)) {
			flags |= PrimitiveMaterialFlag_AoTexture;
		}
		if (IsTextureReady(key.emissive)) {
			flags |= PrimitiveMaterialFlag_EmissiveTexture;
		}
	}
	return flags;
}

bool PrimitiveRenderer::RegisterModelMesh(ID3D12GraphicsCommandList* cmd, RenderAssetHandle asset, const PrimitiveMeshData& mesh, const PrimitiveModelMaterialDesc& material) {
	if (!cmd || !asset.IsValid() || mesh.vertices.empty() || mesh.indices.empty()) {
		return false;
	}
	if (HasModelMesh(asset)) {
		return true;
	}
	const size_t vertexBytes = mesh.vertices.size() * sizeof(PrimitiveMeshVertex);
	const size_t indexBytes = mesh.indices.size() * sizeof(uint32_t);
	if (vertexBytes > static_cast<size_t>((std::numeric_limits<int>::max)()) ||
		indexBytes > static_cast<size_t>((std::numeric_limits<int>::max)())) {
		printf("[PrimitiveRenderer] Model mesh too large asset=%u vertices=%zu indices=%zu\n",
			asset.id,
			mesh.vertices.size(),
			mesh.indices.size());
		return false;
	}
	ModelGpuMesh gpuMesh = {};
	gpuMesh.asset = asset;
	{
		auto lo = XMLoadFloat3(&mesh.vertices.front().position);
		auto hi = lo;
		bool valid = true;
		for (const auto& vertex : mesh.vertices) {
			const auto p = XMLoadFloat3(&vertex.position);
			if (XMVector3IsNaN(p) || XMVector3IsInfinite(p)) { valid = false; break; }
			lo = XMVectorMin(lo, p);
			hi = XMVectorMax(hi, p);
		}
		if (valid) {
			XMStoreFloat3(&gpuMesh.localCenter, XMVectorScale(XMVectorAdd(lo, hi), .5f));
			XMStoreFloat3(&gpuMesh.localHalfExtents, XMVectorScale(XMVectorSubtract(hi, lo), .5f));
			gpuMesh.localBoundsValid = true;
		}
	}
	gpuMesh.vertexBuffer = GenBufferObject(cmd, const_cast<PrimitiveMeshVertex*>(mesh.vertices.data()), static_cast<int>(vertexBytes), D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
	gpuMesh.indexBuffer = GenBufferObject(cmd, const_cast<uint32_t*>(mesh.indices.data()), static_cast<int>(indexBytes), D3D12_RESOURCE_STATE_INDEX_BUFFER);
	if (!gpuMesh.vertexBuffer || !gpuMesh.indexBuffer) {
		printf("[PrimitiveRenderer] Model mesh upload failed asset=%u\n", asset.id);
		DeferredReleaseAndNull(gpuMesh.vertexBuffer, "PrimitiveRenderer.ModelVertexUploadFailed");
		DeferredReleaseAndNull(gpuMesh.indexBuffer, "PrimitiveRenderer.ModelIndexUploadFailed");
		return false;
	}
	gpuMesh.vertexCount = static_cast<UINT>(mesh.vertices.size());
	gpuMesh.indexCount = static_cast<UINT>(mesh.indices.size());
	gpuMesh.vertexBytes = vertexBytes;
	gpuMesh.indexBytes = indexBytes;
	gpuMesh.vertexView.BufferLocation = gpuMesh.vertexBuffer->GetGPUVirtualAddress();
	gpuMesh.vertexView.SizeInBytes = static_cast<UINT>(vertexBytes);
	gpuMesh.vertexView.StrideInBytes = sizeof(PrimitiveMeshVertex);
	gpuMesh.indexView.BufferLocation = gpuMesh.indexBuffer->GetGPUVirtualAddress();
	gpuMesh.indexView.SizeInBytes = static_cast<UINT>(indexBytes);
	gpuMesh.indexView.Format = DXGI_FORMAT_R32_UINT;
	gpuMesh.baseColorTextureIndex = GetOrCreateModelTexture(cmd, material.baseColorTexturePath);
	gpuMesh.normalTextureIndex = GetOrCreateModelTexture(cmd, material.normalTexturePath);
	gpuMesh.roughnessTextureIndex = GetOrCreateModelTexture(cmd, material.roughnessTexturePath);
	gpuMesh.metallicTextureIndex = GetOrCreateModelTexture(cmd, material.metallicTexturePath);
	gpuMesh.aoTextureIndex = GetOrCreateModelTexture(cmd, material.aoTexturePath);
	gpuMesh.emissiveTextureIndex = GetOrCreateModelTexture(cmd, material.emissiveTexturePath);
	for (const PrimitiveMeshMaterialSlot& slot : mesh.materialSlots) {
		if (slot.indexCount == 0 || slot.startIndex >= gpuMesh.indexCount) {
			continue;
		}
		ModelGpuSubmesh submesh = {};
		submesh.startIndex = slot.startIndex;
		submesh.indexCount = (std::min)(slot.indexCount, gpuMesh.indexCount - slot.startIndex);
		submesh.baseColor = slot.baseColor;
		submesh.baseColorTextureIndex = GetOrCreateModelTexture(cmd, slot.baseColorTexturePath);
		submesh.normalTextureIndex = GetOrCreateModelTexture(cmd, slot.normalTexturePath);
		submesh.roughnessTextureIndex = GetOrCreateModelTexture(cmd, slot.roughnessTexturePath);
		submesh.metallicTextureIndex = GetOrCreateModelTexture(cmd, slot.metallicTexturePath);
		submesh.aoTextureIndex = GetOrCreateModelTexture(cmd, slot.aoTexturePath);
		submesh.emissiveTextureIndex = GetOrCreateModelTexture(cmd, slot.emissiveTexturePath);
		submesh.clampTextureUv = slot.clampTextureUv;
		submesh.textureUvClampRect = slot.textureUvClampRect;
		gpuMesh.submeshes.push_back(submesh);
	}
	gpuMesh.lightingModel = material.lightingModel;
	gpuMesh.shaderVariant = material.shaderVariant;
	gpuMesh.ready = true;
	mModelMeshes.push_back(gpuMesh);
	return true;
}

bool PrimitiveRenderer::UpdateModelMeshVertices(RenderAssetHandle asset, const std::vector<PrimitiveMeshVertex>& vertices) {
	for (ModelGpuMesh& mesh : mModelMeshes) {
		if (mesh.asset.id != asset.id || !mesh.ready) continue;
		if (vertices.size() != mesh.vertexCount) return false;
		DirectInstanceUploadFrame* frame = nullptr;
		size_t offset = 0;
		if (!AcquireDirectInstanceUploadRange(mesh.vertexBytes, frame, offset)) return false;
		std::memcpy(static_cast<unsigned char*>(frame->mapped) + offset, vertices.data(), mesh.vertexBytes);
		// Store the transient upload address separately; the arena slot is reused
		// and may hold unrelated instance/vertex data on a later frame.
		mesh.deformedVertexView = mesh.vertexView;
		mesh.deformedVertexView.BufferLocation = frame->resource->GetGPUVirtualAddress() + offset;
		mesh.deformationFrame = frame->frameSerial;
		return true;
	}
	return false;
}

bool PrimitiveRenderer::EnsurePipelineState(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat, DXGI_FORMAT indirectFormat) {
	const ForwardRenderTargetLayout layout = ForwardRenderTargetLayout::Make(colorFormat, depthFormat, indirectFormat);
	if (mPipelineState && mPsoTargetLayout == layout) {
		return true;
	}
	// Layout changes in one permutation do not invalidate the others. In
	// particular, the first regular non-instanced draw must not evict the
	// already-prepared fur pipeline (or the object-ID pipeline).
	DeferredReleaseAndNull(mPipelineState, "PrimitiveRenderer.PSO");
	GPUProgram* program = GPUProgram::GetGPUProgram(L"Res/primitive_vs.hlsl", L"Res/primitive_ps.hlsl");
	if (!program) {
		return false;
	}
	mPipelineState = CreatePrimitivePso(mRootSignature, program, colorFormat, depthFormat, false, indirectFormat);
	mPsoTargetLayout = layout;
	return mPipelineState != nullptr;
}

bool PrimitiveRenderer::EnsureInstancedPipelineState(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat, DXGI_FORMAT indirectFormat) {
	const ForwardRenderTargetLayout layout = ForwardRenderTargetLayout::Make(colorFormat, depthFormat, indirectFormat);
	if (mInstancedPipelineState && mInstancedPsoTargetLayout == layout) {
		return true;
	}
	DeferredReleaseAndNull(mInstancedPipelineState, "PrimitiveRenderer.InstancedPSO");
	GPUProgram* program = GPUProgram::GetGPUProgram(L"Res/primitive_instanced_vs.hlsl", L"Res/primitive_ps.hlsl");
	if (!program) {
		return false;
	}
	mInstancedPipelineState = CreatePrimitivePso(mRootSignature, program, colorFormat, depthFormat, true, indirectFormat);
	mInstancedPsoTargetLayout = layout;
	return mInstancedPipelineState != nullptr;
}

bool PrimitiveRenderer::EnsureCameraNearBlendPipeline(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat) {
	const auto layout=ForwardRenderTargetLayout::Make(colorFormat,depthFormat,DXGI_FORMAT_UNKNOWN);
	if (mCameraNearBlendAttempted && mCameraNearBlendTargetLayout==layout) return mCameraNearBlendPipeline!=nullptr;
	DeferredReleaseAndNull(mCameraNearBlendPipeline,"PrimitiveRenderer.CameraNearBlendPSO");
	mCameraNearBlendAttempted=true;
	mCameraNearBlendTargetLayout=layout;
	if (auto* program=GPUProgram::GetGPUProgram(L"Res/primitive_instanced_vs.hlsl", L"Res/primitive_ps.hlsl"))
		mCameraNearBlendPipeline=CreatePrimitivePso(mRootSignature,program,colorFormat,depthFormat,true,DXGI_FORMAT_UNKNOWN,{},true);
	return mCameraNearBlendPipeline!=nullptr;
}

bool PrimitiveRenderer::PrepareFurPipeline(const ForwardRenderTargetLayout& layout) {
	if (!IsReady() || (layout.count != 1 && layout.count != 2) ||
		layout.formats[0] == DXGI_FORMAT_UNKNOWN || layout.depthFormat == DXGI_FORMAT_UNKNOWN) {
		return false;
	}
	const auto started = std::chrono::steady_clock::now();
	const bool ready = EnsureFurPipelineState(layout.formats[0], layout.depthFormat, layout.formats[1]);
	printf("[PrimitiveRenderer] Fur PSO loading ready=%d color=%u depth=%u indirect=%u ms=%.3f.\n",
		ready ? 1 : 0, static_cast<unsigned>(layout.formats[0]), static_cast<unsigned>(layout.depthFormat),
		static_cast<unsigned>(layout.formats[1]),
		std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
	return ready;
}

bool PrimitiveRenderer::EnsureFurPipelineState(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat, DXGI_FORMAT indirectFormat) {
	const ForwardRenderTargetLayout layout = ForwardRenderTargetLayout::Make(colorFormat, depthFormat, indirectFormat);
	if (mFurPsoAttempted && mFurPsoTargetLayout == layout) {
		return mFurPipelineState != nullptr;
	}
	DeferredReleaseAndNull(mFurPipelineState, "PrimitiveRenderer.FurPSO");
	mFurPsoAttempted = true;
	mFurPsoTargetLayout = layout;
#if defined(NDEBUG)
	const auto directory=FurShaderBuildDirectory();
	GPUProgram cooked;
	Microsoft::WRL::ComPtr<ID3DBlob> cookedGs;
	if (!directory.empty() &&
		ReadFreshFurStage(directory,L"primitive_instanced_vs.cso",{L"Res/primitive_instanced_vs.hlsl"},&cooked.mVertexShaderData) &&
		ReadFreshFurStage(directory,L"primitive_fur_gs.cso",{L"Res/primitive_fur_gs.hlsl",L"Res/primitive_fur_common.hlsli"},cookedGs.GetAddressOf()) &&
		ReadFreshFurStage(directory,L"primitive_fur_ps.cso",{L"Res/primitive_fur_ps.hlsl",L"Res/primitive_fur_common.hlsli",
			L"Res/primitive_ps.hlsl",L"Res/forward_indirect_output.hlsli",L"Res/shadow_receiver_plane.hlsli",
			L"Res/fixture_lighting.hlsli",L"Res/diffuse_bounce.hlsli"},&cooked.mFragmentShaderData)) {
		cooked.mVertexShader={cooked.mVertexShaderData->GetBufferPointer(),cooked.mVertexShaderData->GetBufferSize()};
		cooked.mFragmentShader={cooked.mFragmentShaderData->GetBufferPointer(),cooked.mFragmentShaderData->GetBufferSize()};
		const D3D12_SHADER_BYTECODE geometry={cookedGs->GetBufferPointer(),cookedGs->GetBufferSize()};
		mFurPipelineState=CreatePrimitivePso(mRootSignature,&cooked,colorFormat,depthFormat,true,indirectFormat,geometry);
		if (mFurPipelineState) {
			std::printf("[PrimitiveRenderer] Fur PSO shader source=release_fxc\n");
			return true;
		}
		std::printf("[PrimitiveRenderer] Fur cooked PSO rejected; using source fallback\n");
	}
#endif
	std::printf("[PrimitiveRenderer] Fur PSO shader source=runtime_hlsl\n");
	GPUProgram* program = GPUProgram::GetGPUProgram(L"Res/primitive_instanced_vs.hlsl", L"Res/primitive_fur_ps.hlsl");
	if (!program) return false;
	ID3DBlob* shader = nullptr;
	ID3DBlob* messages = nullptr;
	const HRESULT hr = D3DCompileFromFile(L"Res/primitive_fur_gs.hlsl", nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
		"main", "gs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &shader, &messages);
	if (FAILED(hr) || !shader) {
		printf("[PrimitiveRenderer] Fur geometry shader compile failed hr=0x%08X %s\n",
			static_cast<unsigned int>(hr), messages ? static_cast<const char*>(messages->GetBufferPointer()) : "");
	}
	else {
		const D3D12_SHADER_BYTECODE geometry = { shader->GetBufferPointer(), shader->GetBufferSize() };
		mFurPipelineState = CreatePrimitivePso(mRootSignature, program, colorFormat, depthFormat, true, indirectFormat, geometry);
	}
	if (messages) messages->Release();
	if (shader) shader->Release();
	return mFurPipelineState != nullptr;
}

bool PrimitiveRenderer::EnsureIdPipelineState(DXGI_FORMAT objectIdFormat, DXGI_FORMAT materialIdFormat, DXGI_FORMAT depthFormat) {
	if (mIdPipelineState &&
		mIdPsoObjectIdFormat == objectIdFormat &&
		mIdPsoMaterialIdFormat == materialIdFormat &&
		mIdPsoDepthFormat == depthFormat) {
		return true;
	}
	DeferredReleaseAndNull(mIdPipelineState, "PrimitiveRenderer.IdPSO");
	GPUProgram* program = GPUProgram::GetGPUProgram(L"Res/primitive_id_vs.hlsl", L"Res/primitive_id_ps.hlsl");
	if (!program || !mRootSignature) {
		return false;
	}
	mIdPipelineState = CreatePrimitiveIdPso(mRootSignature, program, objectIdFormat, materialIdFormat, depthFormat);
	mIdPsoObjectIdFormat = objectIdFormat;
	mIdPsoMaterialIdFormat = materialIdFormat;
	mIdPsoDepthFormat = depthFormat;
	return mIdPipelineState != nullptr;
}

bool PrimitiveRenderer::EnsureShadowPipelineState(DXGI_FORMAT depthFormat, int depthBias, float slopeScaledDepthBias) {
	if (mShadowPipelineState &&
		mShadowPsoDepthFormat == depthFormat &&
		mShadowDepthBias == depthBias &&
		std::fabs(mShadowSlopeScaledDepthBias - slopeScaledDepthBias) < 0.0001f) {
		return true;
	}
	ReleaseShadowPipelineState();
	if (!mShadowRootSignature) {
		mShadowRootSignature = CreatePrimitiveShadowRootSignature();
	}
	GPUProgram* program = GPUProgram::GetVertexOnlyGPUProgram(L"Res/shadow_depth_vs.hlsl");
	if (!program || !mShadowRootSignature) {
		return false;
	}
	mShadowPipelineState = CreatePrimitiveShadowPso(mShadowRootSignature, program, depthFormat, depthBias, slopeScaledDepthBias, false);
	mShadowPsoDepthFormat = depthFormat;
	mShadowDepthBias = depthBias;
	mShadowSlopeScaledDepthBias = slopeScaledDepthBias;
	return mShadowPipelineState != nullptr;
}

bool PrimitiveRenderer::EnsureShadowInstancedPipelineState(DXGI_FORMAT depthFormat, int depthBias, float slopeScaledDepthBias) {
	if (mShadowInstancedPipelineState &&
		mShadowInstancedPsoDepthFormat == depthFormat &&
		mShadowInstancedDepthBias == depthBias &&
		std::fabs(mShadowInstancedSlopeScaledDepthBias - slopeScaledDepthBias) < 0.0001f) {
		return true;
	}
	DeferredReleaseAndNull(mShadowInstancedPipelineState, "PrimitiveRenderer.ShadowInstancedPSO");
	if (!mShadowRootSignature) {
		mShadowRootSignature = CreatePrimitiveShadowRootSignature();
	}
	GPUProgram* program = GPUProgram::GetVertexOnlyGPUProgram(L"Res/shadow_depth_instanced_vs.hlsl");
	if (!program || !mShadowRootSignature) {
		return false;
	}
	mShadowInstancedPipelineState = CreatePrimitiveShadowPso(mShadowRootSignature, program, depthFormat, depthBias, slopeScaledDepthBias, true);
	mShadowInstancedPsoDepthFormat = depthFormat;
	mShadowInstancedDepthBias = depthBias;
	mShadowInstancedSlopeScaledDepthBias = slopeScaledDepthBias;
	return mShadowInstancedPipelineState != nullptr;
}

bool PrimitiveRenderer::AcquireDirectInstanceUploadRange(
	size_t requiredBytes,
	DirectInstanceUploadFrame*& outFrame,
	size_t& outOffset,
	size_t alignment) {
	outFrame = nullptr;
	outOffset = 0;
	if (requiredBytes == 0 || IsDirect3DDeviceRemoved() || !GetDirect3DDevice()) {
		return false;
	}
	const FrameResourcesStats frameStats = FrameResources::GetStats();
	const size_t frameCount = static_cast<size_t>((std::max)(1, GetDefaultFrameBufferCount()));
	if (mDirectInstanceUploadFrames.size() != frameCount) {
		for (DirectInstanceUploadFrame& frame : mDirectInstanceUploadFrames) {
			if (frame.resource && frame.mapped) {
				frame.resource->Unmap(0, nullptr);
				frame.mapped = nullptr;
			}
			DeferredReleaseAndNull(frame.resource, "PrimitiveRenderer.DirectInstanceUploadFrame.Resize");
		}
		mDirectInstanceUploadFrames.clear();
		mDirectInstanceUploadFrames.resize(frameCount);
	}
	DirectInstanceUploadFrame& frame = mDirectInstanceUploadFrames[frameStats.activeFrameIndex % frameCount];
	if (frame.frameSerial != frameStats.totalBegins) {
		frame.cursor = 0;
		frame.frameSerial = frameStats.totalBegins;
	}
	const size_t alignedCursor = (frame.cursor + alignment - 1u) & ~(alignment - 1u);
	const size_t requiredCapacity = alignedCursor + requiredBytes;
	if (frame.resource && frame.mapped && frame.capacity >= requiredCapacity) {
		outOffset = alignedCursor;
		frame.cursor = requiredCapacity;
		outFrame = &frame;
		return true;
	}
	const size_t previousCapacity = frame.capacity;
	if (frame.resource && frame.mapped) {
		frame.resource->Unmap(0, nullptr);
		frame.mapped = nullptr;
	}
	DeferredReleaseAndNull(frame.resource, "PrimitiveRenderer.DirectInstanceUploadFrame.Grow");
	frame.capacity = 0;
	frame.cursor = 0;

	const size_t minimumBytes = static_cast<size_t>(sizeof(PrimitiveInstanceData) * 16);
	const size_t doubledBytes = previousCapacity > 0 ? previousCapacity * 2u : 0u;
	const size_t alignedBytes = (std::max)({ requiredBytes, minimumBytes, doubledBytes });
	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = static_cast<UINT64>((alignedBytes + 255u) & ~static_cast<size_t>(255u));
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_UNKNOWN;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

	D3D12_HEAP_PROPERTIES heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
	const HRESULT hr = GetDirect3DDevice()->CreateCommittedResource(
		&heap,
		D3D12_HEAP_FLAG_NONE,
		&desc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&frame.resource));
	if (FAILED(hr) || !frame.resource) {
		printf("[PrimitiveRenderer] Direct instance upload buffer create failed hr=0x%08X bytes=%llu\n",
			static_cast<unsigned int>(hr),
			static_cast<unsigned long long>(desc.Width));
		return false;
	}
	D3D12_RANGE readRange = { 0, 0 };
	if (FAILED(frame.resource->Map(0, &readRange, &frame.mapped)) || !frame.mapped) {
		DeferredReleaseAndNull(frame.resource, "PrimitiveRenderer.DirectInstanceUploadFrame.MapFailed");
		return false;
	}
	RegisterGpuResource(frame.resource,
		GpuResourceCategory::UploadBuffer,
		GpuResourceOwnerKind::FeatureOwned,
		desc.Width,
		"PrimitiveRenderer.DirectInstanceUploadFrame",
		L"Primitive Renderer Direct Instance Upload Frame");
	frame.capacity = static_cast<size_t>(desc.Width);
	frame.cursor = requiredBytes;
	outOffset = 0;
	outFrame = &frame;
	return true;
}

void PrimitiveRenderer::Draw(const RenderFrameContext& ctx, const std::vector<RenderSubmission>& submissions,
	size_t omitFirst, const std::vector<uint8_t>* omitMask) {
	const auto omitted = [&](const RenderSubmission& submission) {
		if (!omitMask) return false;
		const auto local = static_cast<size_t>(&submission - submissions.data()) - omitFirst;
		return local < omitMask->size() && (*omitMask)[local] != 0;
	};
	const uint64_t frameSerial = FrameResources::GetStats().totalBegins;
	mLastStats = {};
	mLastStats.enabled = true;
	mLastStats.ready = IsReady();
	mLastStats.submissions = submissions.size();
	for (const PrimitiveGpuMesh& mesh : mMeshes) {
		if (!mesh.ready) {
			continue;
		}
		++mLastStats.meshCount;
		mLastStats.vertexCount += mesh.vertexCount;
		mLastStats.indexCount += mesh.indexCount;
		mLastStats.vertexBufferBytes += mesh.vertexBytes;
		mLastStats.indexBufferBytes += mesh.indexBytes;
	}
	for (const ModelGpuMesh& mesh : mModelMeshes) {
		if (!mesh.ready) {
			continue;
		}
		++mLastStats.meshCount;
		mLastStats.vertexCount += mesh.vertexCount;
		mLastStats.indexCount += mesh.indexCount;
		mLastStats.vertexBufferBytes += mesh.vertexBytes;
		mLastStats.indexBufferBytes += mesh.indexBytes;
	}
	for (const ModelGpuTexture& texture : mModelTextures) {
		if (!texture.ready) {
			continue;
		}
		++mLastStats.modelTextureCount;
		mLastStats.textureBytes += texture.bytes;
	}
	if (!ctx.cmd || !ctx.projection || !ctx.camera || !IsReady()) {
		return;
	}
	const bool hasMultiMaterialModelSubmission = std::any_of(submissions.begin(), submissions.end(),
		[&](const RenderSubmission& submission) {
			if (!submission.visible || submission.kind != RenderObjectKind::StaticModel || omitted(submission)) {
				return false;
			}
			const ModelGpuMesh* mesh = FindModelMesh(submission.asset);
			return mesh && !mesh->submeshes.empty();
		});
	const bool useInstancedPath = DebugSetting_PrimitiveInstancing() &&
		!hasMultiMaterialModelSubmission &&
		EnsureInstancedPipelineState(ctx.colorFormat, ctx.depthFormat, ctx.indirectFormat);
	if (!ValidateForwardRenderTargets(ctx) || (!useInstancedPath && !EnsurePipelineState(ctx.colorFormat, ctx.depthFormat, ctx.indirectFormat))) {
		return;
	}

	PrimitiveFrameConstants frameConstants = {};
	XMStoreFloat4x4(&frameConstants.projection, *ctx.projection);
	XMStoreFloat4x4(&frameConstants.view, ctx.camera->mViewMatrix);
	frameConstants.cameraPosition = ctx.cameraPosition;
	frameConstants.environmentLightingParams = ctx.environmentLightingParams;
	frameConstants.reflectionProbeCenter = ctx.reflectionProbeCenter;
	frameConstants.reflectionProbeExtents = ctx.reflectionProbeExtents;
	for (unsigned int i = 0; i < RenderFrameContext::kMaxPointLights; ++i) {
		frameConstants.pointLightPositionRadius[i] = ctx.pointLightPositionRadius[i];
		frameConstants.pointLightColorIntensity[i] = ctx.pointLightColorIntensity[i];
	}
	frameConstants.pointLightParams = ctx.pointLightParams;
	std::copy_n(ctx.fixtureRoomMin,16,frameConstants.fixtureRoomMin);
	std::copy_n(ctx.fixtureRoomMax,16,frameConstants.fixtureRoomMax);
	std::copy_n(ctx.fixtureBlockerMin,384,frameConstants.fixtureBlockerMin);
	std::copy_n(ctx.fixtureBlockerMax,384,frameConstants.fixtureBlockerMax);
	std::copy_n(ctx.fixtureBounce,RenderFrameContext::kMaxPointLights*48,frameConstants.fixtureBounce);
	std::copy_n(ctx.fixtureReceiverMin,256,frameConstants.fixtureReceiverMin);
	std::copy_n(ctx.fixtureReceiverMax,256,frameConstants.fixtureReceiverMax);
	const auto frameAddress = UploadManager::UploadTransientConstants(&frameConstants, sizeof(frameConstants));
	if (!frameAddress) return;

	if (ctx.colorRtv.ptr != 0) {
		if (!BindForwardRenderTargets(ctx)) return;
	}
	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootSignature(ctx.cmd, mRootSignature);
		ctx.commandStateCache->SetPipelineState(ctx.cmd, useInstancedPath ? mInstancedPipelineState : mPipelineState);
		ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, frameAddress);
		if (ctx.shadowFrameConstants != 0) {
			ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 3, ctx.shadowFrameConstants);
		}
	}
	else {
		ctx.cmd->SetGraphicsRootSignature(mRootSignature);
		ctx.cmd->SetPipelineState(useInstancedPath ? mInstancedPipelineState : mPipelineState);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.cmd->SetGraphicsRootConstantBufferView(0, frameAddress);
		if (ctx.shadowFrameConstants != 0) {
			ctx.cmd->SetGraphicsRootConstantBufferView(3, ctx.shadowFrameConstants);
		}
	}

	if (useInstancedPath) {
		struct InstanceBatch {
			RenderObjectKind kind = RenderObjectKind::PrimitiveMesh;
			PrimitiveMeshKind primitiveKind = PrimitiveMeshKind::Cube;
			RenderAssetHandle asset = {};
			size_t textureSetIndex = static_cast<size_t>(-1);
			const PrimitiveGpuMesh* primitiveMesh = nullptr;
			const ModelGpuMesh* modelMesh = nullptr;
			UINT receiverStencilRef = 0u;
			std::vector<PrimitiveInstanceData> instances;
		};
		std::vector<InstanceBatch> batches;
		size_t totalInstances = 0;
		for (const RenderSubmission& submission : submissions) {
			if (omitted(submission) || !submission.visible ||
				(submission.kind != RenderObjectKind::PrimitiveMesh && submission.kind != RenderObjectKind::StaticModel)) {
				continue;
			}
			if (submission.kind == RenderObjectKind::PrimitiveMesh) {
				const PrimitiveGpuMesh* mesh = FindMesh(submission.primitive.kind);
				if (!mesh) {
					continue;
				}
				const size_t textureSetIndex = ResolveMaterialTextureSet(ctx.cmd, submission.primitive, nullptr);
				const UINT receiverStencilRef = submission.ownerEntityId != 0 ? 1u : 0u;
				InstanceBatch* batch = nullptr;
				for (InstanceBatch& candidate : batches) {
					if (candidate.kind == RenderObjectKind::PrimitiveMesh &&
						candidate.primitiveKind == submission.primitive.kind &&
						candidate.textureSetIndex == textureSetIndex &&
						candidate.receiverStencilRef == receiverStencilRef) {
						batch = &candidate;
						break;
					}
				}
				if (!batch) {
					InstanceBatch newBatch = {};
					newBatch.kind = RenderObjectKind::PrimitiveMesh;
					newBatch.primitiveKind = submission.primitive.kind;
					newBatch.textureSetIndex = textureSetIndex;
					newBatch.primitiveMesh = mesh;
					newBatch.receiverStencilRef = receiverStencilRef;
					batches.push_back(std::move(newBatch));
					batch = &batches.back();
				}
				uint32_t materialFlags = MaterialFlagsForTextureSet(submission.primitive.materialFlags, textureSetIndex);
				batch->instances.push_back(BuildInstanceData(submission, materialFlags));
				++totalInstances;
			}
			else {
				const ModelGpuMesh* mesh = FindModelMesh(submission.asset);
				if (!mesh) {
					continue;
				}
				const size_t textureSetIndex = ResolveMaterialTextureSet(ctx.cmd, submission.primitive, mesh);
				const UINT receiverStencilRef = submission.ownerEntityId != 0 ? 1u : 0u;
				InstanceBatch* batch = nullptr;
				for (InstanceBatch& candidate : batches) {
					if (candidate.kind == RenderObjectKind::StaticModel &&
						candidate.asset.id == submission.asset.id &&
						candidate.textureSetIndex == textureSetIndex &&
						candidate.receiverStencilRef == receiverStencilRef) {
						batch = &candidate;
						break;
					}
				}
				if (!batch) {
					InstanceBatch newBatch = {};
					newBatch.kind = RenderObjectKind::StaticModel;
					newBatch.asset = submission.asset;
					newBatch.textureSetIndex = textureSetIndex;
					newBatch.modelMesh = mesh;
					newBatch.receiverStencilRef = receiverStencilRef;
					batches.push_back(std::move(newBatch));
					batch = &batches.back();
				}
				uint32_t materialFlags = MaterialFlagsForTextureSet(submission.primitive.materialFlags, textureSetIndex);
				batch->instances.push_back(BuildInstanceData(submission, materialFlags));
				++totalInstances;
			}
		}
		const size_t instanceBytes = totalInstances * sizeof(PrimitiveInstanceData);
		const auto instances = UploadManager::AllocateTransient(instanceBytes, alignof(PrimitiveInstanceData));
		if (instances) {
			PrimitiveInstanceData* dst = reinterpret_cast<PrimitiveInstanceData*>(instances.cpuAddress);
			size_t instanceOffset = 0;
			for (const InstanceBatch& batch : batches) {
				if (!batch.instances.empty()) {
					std::memcpy(dst + instanceOffset, batch.instances.data(), batch.instances.size() * sizeof(PrimitiveInstanceData));
					instanceOffset += batch.instances.size();
				}
			}
			instanceOffset = 0;
			for (const InstanceBatch& batch : batches) {
				if (batch.instances.empty()) {
					continue;
				}
				ctx.cmd->OMSetStencilRef(batch.receiverStencilRef);
				ID3D12DescriptorHeap* textureHeap = GetFrameMaterialTextureSetHeap(ctx, batch.textureSetIndex);
				if (!textureHeap) continue;
				if (textureHeap) {
					if (ctx.commandStateCache) {
						ctx.commandStateCache->SetDescriptorHeap(ctx.cmd, textureHeap);
						ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 2, textureHeap->GetGPUDescriptorHandleForHeapStart());
						ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 4, OffsetGpuDescriptorHandle(textureHeap, kPrimitiveSrvShadow));
					}
					else {
						ID3D12DescriptorHeap* heaps[] = { textureHeap };
						ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
						ctx.cmd->SetGraphicsRootDescriptorTable(2, textureHeap->GetGPUDescriptorHandleForHeapStart());
						ctx.cmd->SetGraphicsRootDescriptorTable(4, OffsetGpuDescriptorHandle(textureHeap, kPrimitiveSrvShadow));
					}
				}
				D3D12_VERTEX_BUFFER_VIEW instanceView = {};
				instanceView.BufferLocation = instances.gpuAddress + instanceOffset * sizeof(PrimitiveInstanceData);
				instanceView.SizeInBytes = static_cast<UINT>(batch.instances.size() * sizeof(PrimitiveInstanceData));
				instanceView.StrideInBytes = sizeof(PrimitiveInstanceData);
				if (batch.primitiveMesh) {
					D3D12_VERTEX_BUFFER_VIEW views[2] = { batch.primitiveMesh->vertexView, instanceView };
					ctx.cmd->IASetVertexBuffers(0, 2, views);
					ctx.cmd->IASetIndexBuffer(&batch.primitiveMesh->indexView);
					ctx.cmd->DrawIndexedInstanced(batch.primitiveMesh->indexCount, static_cast<UINT>(batch.instances.size()), 0, 0, 0);
				}
				else if (batch.modelMesh) {
					D3D12_VERTEX_BUFFER_VIEW views[2] = { batch.modelMesh->VertexViewForFrame(frameSerial), instanceView };
					ctx.cmd->IASetVertexBuffers(0, 2, views);
					ctx.cmd->IASetIndexBuffer(&batch.modelMesh->indexView);
					ctx.cmd->DrawIndexedInstanced(batch.modelMesh->indexCount, static_cast<UINT>(batch.instances.size()), 0, 0, 0);
				}
				mLastStats.visibleSubmissions += batch.instances.size();
				++mLastStats.drawCalls;
				++mLastStats.instancedDrawCalls;
				mLastStats.instancedItems += batch.instances.size();
				instanceOffset += batch.instances.size();
			}
			mLastStats.instanceBufferBytes = (std::max)(mLastStats.instanceBufferBytes, instanceBytes);
			ctx.cmd->OMSetStencilRef(0u);
			return;
		}
	}

	if (useInstancedPath) {
		if (!EnsurePipelineState(ctx.colorFormat, ctx.depthFormat, ctx.indirectFormat)) {
			return;
		}
		if (ctx.commandStateCache) {
			ctx.commandStateCache->SetPipelineState(ctx.cmd, mPipelineState);
		}
		else {
			ctx.cmd->SetPipelineState(mPipelineState);
		}
	}

	UINT activeReceiverStencilRef = UINT_MAX;
	const auto setReceiverStencilRef = [&](UINT value) {
		if (activeReceiverStencilRef != value) {
			ctx.cmd->OMSetStencilRef(value);
			activeReceiverStencilRef = value;
		}
	};

	for (const RenderSubmission& submission : submissions) {
		if (omitted(submission) || submission.kind != RenderObjectKind::PrimitiveMesh || !submission.visible) {
			continue;
		}
		const PrimitiveGpuMesh* mesh = FindMesh(submission.primitive.kind);
		if (!mesh) {
			continue;
		}
		setReceiverStencilRef(submission.ownerEntityId != 0 ? 1u : 0u);
		PrimitiveObjectConstants objectConstants = {};
		objectConstants.world = submission.worldTransform;
		objectConstants.normalWorld = InverseTransposeOrIdentity(submission.worldTransform);
		objectConstants.baseColor = submission.primitive.baseColor;
		const size_t textureSetIndex = ResolveMaterialTextureSet(ctx.cmd, submission.primitive, nullptr);
		uint32_t materialFlags = MaterialFlagsForTextureSet(submission.primitive.materialFlags, textureSetIndex);
		objectConstants.material = {
			submission.primitive.metallic,
			submission.primitive.roughness,
			submission.primitive.alpha,
			static_cast<float>(materialFlags)
		};
		const float tiling = (std::max)(0.01f, submission.primitive.textureTiling);
		objectConstants.textureTransform = { tiling, tiling, 0.0f, 0.0f };
		objectConstants.textureUvClampRect = { 0.0f, 0.0f, 1.0f, 1.0f };
		objectConstants.surfaceStain = submission.primitive.surfaceStain;
		const auto objectAddress = UploadManager::UploadTransientConstants(&objectConstants, sizeof(objectConstants));
		if (!objectAddress) continue;
		ID3D12DescriptorHeap* textureHeap = GetFrameMaterialTextureSetHeap(ctx, textureSetIndex);
		if (!textureHeap) continue;
		if (ctx.commandStateCache) {
			ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 1, objectAddress);
			if (textureHeap) {
				ctx.commandStateCache->SetDescriptorHeap(ctx.cmd, textureHeap);
				ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 2, textureHeap->GetGPUDescriptorHandleForHeapStart());
				ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 4, OffsetGpuDescriptorHandle(textureHeap, kPrimitiveSrvShadow));
			}
		}
		else {
			ctx.cmd->SetGraphicsRootConstantBufferView(1, objectAddress);
			if (textureHeap) {
				ID3D12DescriptorHeap* heaps[] = { textureHeap };
				ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
				ctx.cmd->SetGraphicsRootDescriptorTable(2, textureHeap->GetGPUDescriptorHandleForHeapStart());
				ctx.cmd->SetGraphicsRootDescriptorTable(4, OffsetGpuDescriptorHandle(textureHeap, kPrimitiveSrvShadow));
			}
		}
		ctx.cmd->IASetVertexBuffers(0, 1, &mesh->vertexView);
		ctx.cmd->IASetIndexBuffer(&mesh->indexView);
		ctx.cmd->DrawIndexedInstanced(mesh->indexCount, 1, 0, 0, 0);
		++mLastStats.visibleSubmissions;
		++mLastStats.drawCalls;
	}

	for (const RenderSubmission& submission : submissions) {
		if (submission.kind != RenderObjectKind::StaticModel || !submission.visible || omitted(submission)) {
			continue;
		}
		const ModelGpuMesh* mesh = FindModelMesh(submission.asset);
		if (!mesh) {
			continue;
		}
		setReceiverStencilRef(submission.ownerEntityId != 0 ? 1u : 0u);
	ctx.cmd->IASetVertexBuffers(0, 1, &mesh->VertexViewForFrame(frameSerial));
		ctx.cmd->IASetIndexBuffer(&mesh->indexView);
		const float tiling = (std::max)(0.01f, submission.primitive.textureTiling);
		auto drawRange = [&](UINT startIndex, UINT indexCount, DirectX::XMFLOAT4 materialColor, const MaterialTextureSetKey& textureKey, bool clampTextureUv, DirectX::XMFLOAT4 textureUvClampRect) {
			if (indexCount == 0) {
				return;
			}
			PrimitiveObjectConstants objectConstants = {};
			objectConstants.world = submission.worldTransform;
			objectConstants.normalWorld = InverseTransposeOrIdentity(submission.worldTransform);
			objectConstants.baseColor = {
				submission.primitive.baseColor.x * materialColor.x,
				submission.primitive.baseColor.y * materialColor.y,
				submission.primitive.baseColor.z * materialColor.z,
				submission.primitive.baseColor.w * materialColor.w
			};
			const size_t textureSetIndex = ResolveMaterialTextureSet(textureKey);
			uint32_t materialFlags = MaterialFlagsForTextureSet(submission.primitive.materialFlags, textureSetIndex);
			if (clampTextureUv) {
				materialFlags |= PrimitiveMaterialFlag_ClampTextureUv;
			}
			objectConstants.material = {
				submission.primitive.metallic,
				submission.primitive.roughness,
				(std::max)(0.0f, (std::min)(submission.primitive.alpha * materialColor.w, 1.0f)),
				static_cast<float>(materialFlags)
			};
			objectConstants.textureTransform = { tiling, tiling, 0.0f, 0.0f };
			const DirectX::XMFLOAT4 defaultUvClampRect = { 0.0f, 0.0f, 1.0f, 1.0f };
			objectConstants.textureUvClampRect = clampTextureUv ? textureUvClampRect : defaultUvClampRect;
			objectConstants.surfaceStain = submission.primitive.surfaceStain;
			const auto objectAddress = UploadManager::UploadTransientConstants(&objectConstants, sizeof(objectConstants));
			if (!objectAddress) return;
			ID3D12DescriptorHeap* textureHeap = GetFrameMaterialTextureSetHeap(ctx, textureSetIndex);
			if (!textureHeap) return;
			if (ctx.commandStateCache) {
				ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 1, objectAddress);
				if (textureHeap) {
					ctx.commandStateCache->SetDescriptorHeap(ctx.cmd, textureHeap);
					ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 2, textureHeap->GetGPUDescriptorHandleForHeapStart());
					ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 4, OffsetGpuDescriptorHandle(textureHeap, kPrimitiveSrvShadow));
				}
			}
			else {
				ctx.cmd->SetGraphicsRootConstantBufferView(1, objectAddress);
				if (textureHeap) {
					ID3D12DescriptorHeap* heaps[] = { textureHeap };
					ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
					ctx.cmd->SetGraphicsRootDescriptorTable(2, textureHeap->GetGPUDescriptorHandleForHeapStart());
					ctx.cmd->SetGraphicsRootDescriptorTable(4, OffsetGpuDescriptorHandle(textureHeap, kPrimitiveSrvShadow));
				}
			}
			ctx.cmd->DrawIndexedInstanced(indexCount, 1, startIndex, 0, 0);
			++mLastStats.drawCalls;
		};
		if (!mesh->submeshes.empty()) {
			for (const ModelGpuSubmesh& submesh : mesh->submeshes) {
				MaterialTextureSetKey textureKey = ResolveMaterialTextureKeyFromDefaults(
					ctx.cmd,
					submission.primitive,
					submesh.baseColorTextureIndex,
					submesh.normalTextureIndex,
					submesh.roughnessTextureIndex,
					submesh.metallicTextureIndex,
					submesh.aoTextureIndex,
					submesh.emissiveTextureIndex,
					true);
				drawRange(submesh.startIndex, submesh.indexCount, submesh.baseColor, textureKey, submesh.clampTextureUv, submesh.textureUvClampRect);
			}
		}
		else {
			const MaterialTextureSetKey textureKey = ResolveMaterialTextureKey(ctx.cmd, submission.primitive, mesh);
			drawRange(0, mesh->indexCount, { 1.0f, 1.0f, 1.0f, 1.0f }, textureKey, false, { 0.0f, 0.0f, 1.0f, 1.0f });
		}
		++mLastStats.visibleSubmissions;
	}
	ctx.cmd->OMSetStencilRef(0u);
}

bool PrimitiveRenderer::PrepareCharacterAtlas(ID3D12GraphicsCommandList* cmd, const PrimitiveRenderDesc& material) {
	const auto textureSet = ResolveMaterialTextureSet(cmd, material, nullptr);
	const auto required = PrimitiveMaterialFlag_BaseColorTexture | PrimitiveMaterialFlag_NormalTexture |
		PrimitiveMaterialFlag_RoughnessTexture;
	if ((MaterialFlagsForTextureSet(0, textureSet) & required) != required) return false;
	const auto& pair = mMaterialTextureSets[textureSet].key;
	const auto paint = mModelTextures[pair.baseColor].texture->GetDesc();
	const auto relief = mModelTextures[pair.normal].texture->GetDesc();
	const auto orm = mModelTextures[pair.roughness].texture->GetDesc();
	return paint.Width==2048 && paint.Height==1280 && relief.Width==paint.Width &&
		relief.Height==paint.Height && orm.Width==paint.Width && orm.Height==paint.Height;
}

size_t PrimitiveRenderer::DrawPrimitiveInstances(
	const RenderFrameContext& ctx,
	PrimitiveMeshKind kind,
	const PrimitiveDirectInstanceDesc* instances,
	size_t instanceCount,
	const PrimitiveRenderDesc& material, uint32_t cameraNearKeepEntity, TransparentDrawQueue* cameraNearQueue,
	bool includeFollowedActorInNearCoverage) {
	return DrawDirectInstances(ctx,kind,instances,instanceCount,material,cameraNearKeepEntity,cameraNearQueue,false,
		includeFollowedActorInNearCoverage);
}

size_t PrimitiveRenderer::DrawDirectInstances(const RenderFrameContext& ctx, PrimitiveMeshKind kind,
	const PrimitiveDirectInstanceDesc* instances, size_t instanceCount, const PrimitiveRenderDesc& material,
	uint32_t cameraNearKeepEntity, TransparentDrawQueue* cameraNearQueue, bool cameraNearTransition,
	bool includeFollowedActorInNearCoverage) {
	if (!instances || instanceCount == 0) {
		return 0;
	}
	if (!mLastStats.enabled) {
		mLastStats.enabled = true;
		mLastStats.ready = IsReady();
	}
	mLastStats.submissions += instanceCount;
	if (!ctx.cmd || !ctx.projection || !ctx.camera || !IsReady()) {
		return 0;
	}
	if (!ValidateForwardRenderTargets(ctx)) return 0;
	if (cameraNearTransition) {
		if (ctx.indirectFormat!=DXGI_FORMAT_UNKNOWN || !ctx.colorRtv.ptr || !ctx.depthDsv.ptr ||
			!EnsureCameraNearBlendPipeline(ctx.colorFormat,ctx.depthFormat)) return 0;
	} else if (!EnsureInstancedPipelineState(ctx.colorFormat, ctx.depthFormat, ctx.indirectFormat)) {
		return 0;
	}
	auto* pipeline=cameraNearTransition ? mCameraNearBlendPipeline : mInstancedPipelineState;
	const PrimitiveGpuMesh* mesh = FindMesh(kind);
	if (!mesh || instanceCount > static_cast<size_t>((std::numeric_limits<UINT>::max)())) {
		return 0;
	}


	const size_t textureSetIndex = ResolveMaterialTextureSet(ctx.cmd, material, nullptr);
	const size_t instanceBytes = instanceCount * sizeof(PrimitiveInstanceData);
	DirectInstanceUploadFrame* uploadFrame = nullptr;
	size_t instanceOffsetBytes = 0;
	if (!AcquireDirectInstanceUploadRange(instanceBytes, uploadFrame, instanceOffsetBytes) ||
		!uploadFrame || !uploadFrame->resource || !uploadFrame->mapped) {
		return 0;
	}
	PrimitiveInstanceData* dst = reinterpret_cast<PrimitiveInstanceData*>(
		static_cast<uint8_t*>(uploadFrame->mapped) + instanceOffsetBytes);
	if (ctx.colorRtv.ptr != 0 && !BindForwardRenderTargets(ctx)) return 0;
	// This is an engine-local transient bit, not an authored/serialized material.
	// Fallback = bit22, transition = bit23, split opaque = 22+23. The shader
	// receives material as nointerpolation and decodes the exact 24-bit float.
	constexpr uint32_t kTransition=1u<<23u;
	const bool useCameraNearQueue=!cameraNearTransition && cameraNearKeepEntity && cameraNearQueue &&
		kind!=PrimitiveMeshKind::Plane && kind!=PrimitiveMeshKind::Grid && EnsureCameraNearBlendPipeline(ctx.colorFormat,ctx.depthFormat);
	const auto queueNear=[&](const PrimitiveDirectInstanceDesc& instance, float& depth) {
		const auto& w=instance.world;
		const auto& h=mesh->localHalfExtents;
		const auto& center=mesh->localCenter;
		const float dx=center.x*w._11+center.y*w._21+center.z*w._31+w._41-ctx.cameraPosition.x;
		const float dy=center.x*w._12+center.y*w._22+center.z*w._32+w._42-ctx.cameraPosition.y;
		const float dz=center.x*w._13+center.y*w._23+center.z*w._33+w._43-ctx.cameraPosition.z;
		// Test the sphere against the actual transformed mesh AABB. Each axis
		// contributes only its distance outside the box. Leave 2 mm rounding pad.
		constexpr float outer=.782f;
		const float x=(std::max)(0.f,std::fabs(dx)-h.x*std::fabs(w._11)-h.y*std::fabs(w._21)-h.z*std::fabs(w._31));
		if (!(x<=outer)) return false;
		const float z=(std::max)(0.f,std::fabs(dz)-h.x*std::fabs(w._13)-h.y*std::fabs(w._23)-h.z*std::fabs(w._33));
		if (!(z<=outer)) return false;
		const float y=(std::max)(0.f,std::fabs(dy)-h.x*std::fabs(w._12)-h.y*std::fabs(w._22)-h.z*std::fabs(w._32));
		if (!(x*x+y*y+z*z<=outer*outer)) return false;
		depth=XMVectorGetX(XMVector3Dot(XMVectorSet(dx,dy,dz,0),ctx.camera->mViewDirection));
		return std::isfinite(depth);
	};
	bool writesDynamicReceiverStencil = false;
	for (size_t i = 0; i < instanceCount; ++i) {
		const auto& instance=instances[i];
		uint32_t baseFlags=material.materialFlags | instance.materialFlags;
		if (cameraNearTransition) baseFlags |= kTransition;
		else if (cameraNearKeepEntity && instance.entityId &&
			(instance.entityId!=cameraNearKeepEntity || includeFollowedActorInNearCoverage)) {
			if (!useCameraNearQueue) baseFlags |= PrimitiveMaterialFlag_CameraNearCrowdCoverage;
			else {
				float depth=0.0f;
				if (queueNear(instance,depth)) {
					const auto ordinal=cameraNearQueue->GetStats().enqueued;
					const bool queued=cameraNearQueue->Enqueue(depth,TransparentPacketSource::PrimitiveCameraNear,
						instance.entityId,instance.partId,ordinal,
						[this,kind,part=instance,material](const RenderFrameContext& transparent) {
							return DrawDirectInstances(transparent,kind,&part,1,material,0,nullptr,true,false)!=0;
						});
					baseFlags |= PrimitiveMaterialFlag_CameraNearCrowdCoverage;
					if (queued) baseFlags |= kTransition;
				}
			}
		}
		const uint32_t materialFlags = MaterialFlagsForTextureSet(baseFlags, textureSetIndex);
		dst[i] = BuildInstanceData(instance, materialFlags);
		writesDynamicReceiverStencil = writesDynamicReceiverStencil || (!cameraNearTransition && instance.entityId != 0);
	}

	D3D12_VERTEX_BUFFER_VIEW instanceView = {};
	instanceView.BufferLocation = uploadFrame->resource->GetGPUVirtualAddress() + instanceOffsetBytes;
	instanceView.SizeInBytes = static_cast<UINT>(instanceBytes);
	instanceView.StrideInBytes = sizeof(PrimitiveInstanceData);
	return SubmitDirectInstanceView(ctx, *mesh, pipeline, textureSetIndex, instanceView, instanceCount,
		writesDynamicReceiverStencil);
}

static D3D12_GPU_VIRTUAL_ADDRESS UploadDirectInstanceFrameConstants(const RenderFrameContext& ctx, bool includeFixtures = false) {
	PrimitiveFrameConstants frameConstants = {};
	XMStoreFloat4x4(&frameConstants.projection, *ctx.projection);
	XMStoreFloat4x4(&frameConstants.view, ctx.camera->mViewMatrix);
	frameConstants.cameraPosition = ctx.cameraPosition;
	frameConstants.environmentLightingParams = ctx.environmentLightingParams;
	frameConstants.reflectionProbeCenter = ctx.reflectionProbeCenter;
	frameConstants.reflectionProbeExtents = ctx.reflectionProbeExtents;
	for (unsigned int i = 0; i < RenderFrameContext::kMaxPointLights; ++i) {
		frameConstants.pointLightPositionRadius[i] = ctx.pointLightPositionRadius[i];
		frameConstants.pointLightColorIntensity[i] = ctx.pointLightColorIntensity[i];
	}
	frameConstants.pointLightParams = ctx.pointLightParams;
	if (includeFixtures) {
		std::copy_n(ctx.fixtureRoomMin,16,frameConstants.fixtureRoomMin);
		std::copy_n(ctx.fixtureRoomMax,16,frameConstants.fixtureRoomMax);
		std::copy_n(ctx.fixtureBlockerMin,384,frameConstants.fixtureBlockerMin);
		std::copy_n(ctx.fixtureBlockerMax,384,frameConstants.fixtureBlockerMax);
		std::copy_n(ctx.fixtureBounce,RenderFrameContext::kMaxPointLights*48,frameConstants.fixtureBounce);
		std::copy_n(ctx.fixtureReceiverMin,256,frameConstants.fixtureReceiverMin);
		std::copy_n(ctx.fixtureReceiverMax,256,frameConstants.fixtureReceiverMax);
	}
	return UploadManager::UploadTransientConstants(&frameConstants, sizeof(frameConstants));
}

size_t PrimitiveRenderer::SubmitDirectInstanceView(const RenderFrameContext& ctx, const PrimitiveGpuMesh& mesh,
	ID3D12PipelineState* pipeline, size_t textureSet, const D3D12_VERTEX_BUFFER_VIEW& instanceView,
	size_t count, bool dynamicReceiver) {
	const auto frameAddress = UploadDirectInstanceFrameConstants(ctx);
	if (!frameAddress) return 0;
	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootSignature(ctx.cmd, mRootSignature);
		ctx.commandStateCache->SetPipelineState(ctx.cmd, pipeline);
		ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, frameAddress);
		if (ctx.shadowFrameConstants != 0) {
			ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 3, ctx.shadowFrameConstants);
		}
	}
	else {
		ctx.cmd->SetGraphicsRootSignature(mRootSignature);
		ctx.cmd->SetPipelineState(pipeline);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.cmd->SetGraphicsRootConstantBufferView(0, frameAddress);
		if (ctx.shadowFrameConstants != 0) {
			ctx.cmd->SetGraphicsRootConstantBufferView(3, ctx.shadowFrameConstants);
		}
	}

	ID3D12DescriptorHeap* textureHeap = GetFrameMaterialTextureSetHeap(ctx, textureSet);
	if (!textureHeap) return 0;
	if (textureHeap) {
		if (ctx.commandStateCache) {
			ctx.commandStateCache->SetDescriptorHeap(ctx.cmd, textureHeap);
			ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 2, textureHeap->GetGPUDescriptorHandleForHeapStart());
			ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 4, OffsetGpuDescriptorHandle(textureHeap, kPrimitiveSrvShadow));
		}
		else {
			ID3D12DescriptorHeap* heaps[] = { textureHeap };
			ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
			ctx.cmd->SetGraphicsRootDescriptorTable(2, textureHeap->GetGPUDescriptorHandleForHeapStart());
			ctx.cmd->SetGraphicsRootDescriptorTable(4, OffsetGpuDescriptorHandle(textureHeap, kPrimitiveSrvShadow));
		}
	}

	D3D12_VERTEX_BUFFER_VIEW views[2] = { mesh.vertexView, instanceView };
	ctx.cmd->IASetVertexBuffers(0, 2, views);
	ctx.cmd->IASetIndexBuffer(&mesh.indexView);
	ctx.cmd->OMSetStencilRef(dynamicReceiver ? 1u : 0u);
	ctx.cmd->DrawIndexedInstanced(mesh.indexCount, static_cast<UINT>(count), 0, 0, 0);
	ctx.cmd->OMSetStencilRef(0u);

	mLastStats.visibleSubmissions += count;
	++mLastStats.drawCalls;
	++mLastStats.instancedDrawCalls;
	mLastStats.instancedItems += count;
	mLastStats.instanceBufferBytes = (std::max)(mLastStats.instanceBufferBytes, static_cast<size_t>(instanceView.SizeInBytes));
	return 1;
}

bool PrimitiveRenderer::PrepareGpuPrimitiveInstances(ID3D12GraphicsCommandList* cmd, DXGI_FORMAT color,
	DXGI_FORMAT depth, DXGI_FORMAT indirect, const PrimitiveRenderDesc& material, uint32_t& baseFlags) {
	if (!cmd || !IsReady() || !EnsureInstancedPipelineState(color, depth, indirect)) return false;
	const size_t textureSet = ResolveMaterialTextureSet(cmd, material, nullptr);
	// Do not take ownership of actors if the indirect draw would reject its material heap.
	if (textureSet == static_cast<size_t>(-1)) return false;
	baseFlags = MaterialFlagsForTextureSet(material.materialFlags, textureSet);
	return true;
}

uint32_t PrimitiveRenderer::PackImmutableDefaultMaterial(const RenderSubmission& source, PrimitiveInstanceData& out) const {
	const auto& d = source.primitive;
	if (source.kind != RenderObjectKind::PrimitiveMesh || !source.visible || source.ownerEntityId ||
		!(d.alpha >= 0.999f && d.baseColor.w >= 0.999f) || d.lightingModel != PrimitiveLightingModel::PbrIbl ||
		d.shaderVariant != PrimitiveShaderVariant::PbrIbl || !d.baseColorTexturePath.empty() ||
		!d.normalTexturePath.empty() || !d.roughnessTexturePath.empty() || !d.metallicTexturePath.empty() ||
		!d.aoTexturePath.empty() || !d.emissiveTexturePath.empty()) return 0;
	const auto* mesh = FindMesh(d.kind);
	if (!mesh || !mesh->indexCount) return 0;
	out = BuildInstanceData(source, d.materialFlags);
	return mesh->indexCount;
}

uint32_t PrimitiveRenderer::PrimitiveIndexCount(PrimitiveMeshKind kind) const {
	const auto* mesh = FindMesh(kind);
	return mesh ? mesh->indexCount : 0u;
}

ID3D12PipelineState* PrimitiveRenderer::CreateOpaqueBatchPso(DXGI_FORMAT color, DXGI_FORMAT depth,
	D3D12_SHADER_BYTECODE vertex, D3D12_SHADER_BYTECODE pixel, DXGI_FORMAT auxiliary) {
	if (!mRootSignature || !vertex.pShaderBytecode || !vertex.BytecodeLength) return nullptr;
	GPUProgram code;
	code.mVertexShader = vertex;
	code.mFragmentShader = pixel;
	return CreatePrimitivePso(mRootSignature, &code, color, depth, true, auxiliary);
}

ID3D12PipelineState* PrimitiveRenderer::CreateGBufferBatchPso(const DXGI_FORMAT* targets, UINT count, DXGI_FORMAT depth,
	D3D12_SHADER_BYTECODE vertex, D3D12_SHADER_BYTECODE pixel) {
	if (!mRootSignature || !vertex.pShaderBytecode || !pixel.pShaderBytecode || !targets || !count || count > 8) return nullptr;
	GPUProgram code;
	code.mVertexShader = vertex;
	code.mFragmentShader = pixel;
	return CreatePrimitivePso(mRootSignature, &code, targets[0], depth, true, DXGI_FORMAT_UNKNOWN, {}, false, targets, count);
}

ID3D12PipelineState* PrimitiveRenderer::CreateFullscreenPso(DXGI_FORMAT color, D3D12_SHADER_BYTECODE vertex,
	D3D12_SHADER_BYTECODE pixel) {
	ID3D12Device* device = GetDirect3DDevice();
	if (!device || !mRootSignature || !vertex.pShaderBytecode || !pixel.pShaderBytecode) return nullptr;
	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
	desc.pRootSignature = mRootSignature;
	desc.VS = vertex;
	desc.PS = pixel;
	desc.BlendState = MakeOpaqueBlendDesc();
	desc.SampleMask = UINT_MAX;
	desc.RasterizerState = MakeRasterizerDesc();
	desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	desc.DepthStencilState.DepthEnable = FALSE;
	desc.DepthStencilState.StencilEnable = FALSE;
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	desc.NumRenderTargets = 1;
	desc.RTVFormats[0] = color;
	desc.SampleDesc.Count = 1;
	ID3D12PipelineState* pso = nullptr;
	if (FAILED(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso)))) {
		printf("[PrimitiveRenderer] Fullscreen PSO create failed\n");
		return nullptr;
	}
	RegisterGpuResource(pso, GpuResourceCategory::PipelineState, GpuResourceOwnerKind::FeatureOwned, 0,
		"PrimitiveRenderer.FullscreenPSO", L"Primitive Renderer Fullscreen PSO");
	return pso;
}

bool PrimitiveRenderer::DrawFullscreenLighting(const RenderFrameContext& ctx, ID3D12PipelineState* pso,
	D3D12_GPU_VIRTUAL_ADDRESS constants, ID3D12Resource* const* textures, const DXGI_FORMAT* formats, UINT count) {
	if (!ctx.cmd || !ctx.camera || !ctx.projection || !pso || !constants || !ctx.colorRtv.ptr ||
		!textures || !formats || count > kPrimitiveSrvShadow - kPrimitiveSrvBaseColor) return false;
	const PrimitiveRenderDesc defaultMaterial{};
	const auto defaultSet = ResolveMaterialTextureSet(ctx.cmd, defaultMaterial, nullptr);
	if (defaultSet == static_cast<size_t>(-1)) return false;
	ID3D12DescriptorHeap* source = mDefaultMaterialTextureHeap;
	if (defaultSet < mMaterialTextureSets.size() && mMaterialTextureSets[defaultSet].ready)
		source = mMaterialTextureSets[defaultSet].srvHeap;
	auto* table = source ? DescriptorAllocator::AllocateTransientShaderHeap(kPrimitiveSrvCount) : nullptr;
	if (!table) return false;
	// Same IBL and shadow map as DrawStaticGpuBatches; the G-buffer takes
	// the unused material texture slots (t3..), in order.
	GetDirect3DDevice()->CopyDescriptorsSimple(kPrimitiveSrvCount,
		table->GetCPUDescriptorHandleForHeapStart(), source->GetCPUDescriptorHandleForHeapStart(),
		D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	for (UINT i = 0; i < count; ++i) {
		if (!textures[i]) return false;
		WriteTexture2DSrv(textures[i], formats[i], OffsetDescriptorHandle(table, kPrimitiveSrvBaseColor + i));
	}
	WriteShadowMapSrv(ctx.shadowsEnabled ? ctx.shadowMap : nullptr, OffsetDescriptorHandle(table, kPrimitiveSrvShadow));
	const auto frame = UploadDirectInstanceFrameConstants(ctx, true);
	if (!frame) return false;
	if (ctx.commandStateCache) ctx.commandStateCache->Reset();
	ctx.cmd->OMSetRenderTargets(1, &ctx.colorRtv, FALSE, nullptr);
	ctx.cmd->SetGraphicsRootSignature(mRootSignature);
	ctx.cmd->SetPipelineState(pso);
	ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ctx.cmd->SetGraphicsRootConstantBufferView(0, frame);
	ctx.cmd->SetGraphicsRootConstantBufferView(1, constants);
	if (ctx.shadowFrameConstants) ctx.cmd->SetGraphicsRootConstantBufferView(3, ctx.shadowFrameConstants);
	ctx.cmd->SetDescriptorHeaps(1, &table);
	ctx.cmd->SetGraphicsRootDescriptorTable(2, table->GetGPUDescriptorHandleForHeapStart());
	ctx.cmd->SetGraphicsRootDescriptorTable(4, OffsetGpuDescriptorHandle(table, kPrimitiveSrvShadow));
	ctx.cmd->DrawInstanced(3, 1, 0, 0);
	if (ctx.commandStateCache) ctx.commandStateCache->Reset();
	return BindForwardRenderTargets(ctx);
}

bool PrimitiveRenderer::DrawStaticGpuBatches(const RenderFrameContext& ctx, const StaticWorldGpuBatch::Frame& selected,
	ID3D12CommandSignature* signature, const std::vector<StaticWorldGpuBatch::Bin>& bins,
	const std::vector<PrimitiveMeshKind>& kinds, const PrimitiveRenderDesc* characterMaterial,
	ID3D12PipelineState* opaque, bool depthOnly, D3D12_CPU_DESCRIPTOR_HANDLE auxiliary,
	const D3D12_CPU_DESCRIPTOR_HANDLE* targets, UINT targetCount, bool frontCube) {
	if (auxiliary.ptr && (!opaque || depthOnly || !ctx.colorRtv.ptr || !ctx.depthDsv.ptr)) return false;
	if (targets && (!opaque || depthOnly || auxiliary.ptr || !targetCount || targetCount > 8 || !ctx.depthDsv.ptr)) return false;
	if (!ctx.cmd || !ctx.camera || !ctx.projection || !selected || !signature || bins.empty() ||
		bins.size() != kinds.size() || bins.size() * sizeof(D3D12_DRAW_INDEXED_ARGUMENTS) > selected.arguments->GetDesc().Width ||
		!ValidateForwardRenderTargets(ctx) || (opaque && (characterMaterial || ctx.indirectFormat != DXGI_FORMAT_UNKNOWN)) ||
		(depthOnly && !opaque) || (!opaque && !EnsureInstancedPipelineState(ctx.colorFormat, ctx.depthFormat, ctx.indirectFormat))) return false;
	// Preflight every bin and all descriptor/constant allocations before the
	// first indirect draw. The caller may then omit the entire legacy range.
	for (size_t i = 0; i < bins.size(); ++i) {
		const auto* mesh = FindMesh(kinds[i]);
		if (!mesh || mesh->indexCount != bins[i].indexCount || !selected.View(bins[i]).BufferLocation) return false;
	}
	const PrimitiveRenderDesc defaultMaterial{};
	const auto defaultSet = ResolveMaterialTextureSet(ctx.cmd, characterMaterial ? *characterMaterial : defaultMaterial, nullptr);
	if (defaultSet == static_cast<size_t>(-1)) return false;
	auto* textures = GetFrameMaterialTextureSetHeap(ctx, defaultSet);
	const auto constants = UploadDirectInstanceFrameConstants(ctx, true);
	if (!textures || !constants || (ctx.colorRtv.ptr && !BindForwardRenderTargets(ctx))) return false;
	if (ctx.commandStateCache) ctx.commandStateCache->Reset();
	if (depthOnly) ctx.cmd->OMSetRenderTargets(0, nullptr, FALSE, &ctx.depthDsv);
	if (auxiliary.ptr) {
		const D3D12_CPU_DESCRIPTOR_HANDLE pair[] = { ctx.colorRtv, auxiliary };
		ctx.cmd->OMSetRenderTargets(2, pair, FALSE, &ctx.depthDsv);
	}
	if (targets) ctx.cmd->OMSetRenderTargets(targetCount, targets, FALSE, &ctx.depthDsv);
	ctx.cmd->SetGraphicsRootSignature(mRootSignature);
	ctx.cmd->SetPipelineState(opaque ? opaque : mInstancedPipelineState);
	ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ctx.cmd->SetGraphicsRootConstantBufferView(0, constants);
	if (ctx.shadowFrameConstants) ctx.cmd->SetGraphicsRootConstantBufferView(3, ctx.shadowFrameConstants);
	ctx.cmd->SetDescriptorHeaps(1, &textures);
	ctx.cmd->SetGraphicsRootDescriptorTable(2, textures->GetGPUDescriptorHandleForHeapStart());
	ctx.cmd->SetGraphicsRootDescriptorTable(4, OffsetGpuDescriptorHandle(textures, kPrimitiveSrvShadow));
	ctx.cmd->OMSetStencilRef(characterMaterial ? 1u : 0u);
	for (size_t i = 0; i < bins.size(); ++i) {
		const auto& mesh = *FindMesh(kinds[i]);
		const D3D12_VERTEX_BUFFER_VIEW views[]{ mesh.vertexView, selected.View(bins[i]) };
		ctx.cmd->IASetVertexBuffers(0, 2, views);
		ctx.cmd->IASetIndexBuffer(frontCube && mesh.frontIndices.BufferLocation ? &mesh.frontIndices : &mesh.indexView);
		ctx.cmd->ExecuteIndirect(signature, 1, selected.arguments, i * sizeof(D3D12_DRAW_INDEXED_ARGUMENTS), nullptr, 0);
	}
	if (characterMaterial) ctx.cmd->OMSetStencilRef(0u);
	if ((depthOnly || auxiliary.ptr || targets) && !BindForwardRenderTargets(ctx)) return false;
	return true;
}

bool PrimitiveRenderer::DrawStaticGpuShadows(const ShadowRenderContext& ctx, const StaticWorldGpuBatch::Frame& selected,
	ID3D12CommandSignature* signature, const std::vector<StaticWorldGpuBatch::Bin>& bins,
	const std::vector<PrimitiveMeshKind>& kinds) {
	if (!ctx.cmd || !ctx.shadowFrameConstants || !ctx.depthDsv.ptr || !selected || !signature || bins.empty() ||
		selected.view != ctx.cascadeIndex + 1 || bins.size() != kinds.size() ||
		bins.size() * sizeof(D3D12_DRAW_INDEXED_ARGUMENTS) > selected.arguments->GetDesc().Width ||
		!EnsureShadowInstancedPipelineState(ctx.depthFormat, ctx.depthBias, ctx.slopeScaledDepthBias)) return false;
	// Same shadow mesh, depth state, bias, and first four instance rows as
	// DrawShadow. Validate every bin before replacing any legacy caster.
	for (size_t i = 0; i < bins.size(); ++i) {
		const auto* mesh = FindMesh(kinds[i]);
		if (!mesh || mesh->indexCount != bins[i].indexCount || !selected.View(bins[i]).BufferLocation) return false;
	}
	ctx.cmd->SetGraphicsRootSignature(mShadowRootSignature);
	ctx.cmd->SetPipelineState(mShadowInstancedPipelineState);
	ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ctx.cmd->SetGraphicsRootConstantBufferView(0, ctx.shadowFrameConstants);
	for (size_t i = 0; i < bins.size(); ++i) {
		const auto& mesh = *FindMesh(kinds[i]);
		const bool hull = selected.compactShadow && mesh.hullVertices.BufferLocation != 0;
		const D3D12_VERTEX_BUFFER_VIEW views[]{ hull ? mesh.hullVertices : mesh.vertexView, selected.View(bins[i]) };
		ctx.cmd->IASetVertexBuffers(0, 2, views);
		ctx.cmd->IASetIndexBuffer(hull ? &mesh.hullIndices : &mesh.indexView);
		ctx.cmd->ExecuteIndirect(signature, 1, selected.arguments, i * sizeof(D3D12_DRAW_INDEXED_ARGUMENTS), nullptr, 0);
	}
	return true;
}

size_t PrimitiveRenderer::DrawGpuPrimitiveInstances(const RenderFrameContext& ctx, PrimitiveMeshKind kind,
	const D3D12_VERTEX_BUFFER_VIEW& view, uint32_t count, const PrimitiveRenderDesc& material, bool dynamicReceiver) {
	const auto* mesh = FindMesh(kind);
	if (!mesh || !count || !view.BufferLocation || view.StrideInBytes != sizeof(PrimitiveInstanceData) ||
		!ctx.cmd || !ctx.camera || !ctx.projection || !ValidateForwardRenderTargets(ctx) ||
		!EnsureInstancedPipelineState(ctx.colorFormat, ctx.depthFormat, ctx.indirectFormat)) return 0;
	if (ctx.colorRtv.ptr && !BindForwardRenderTargets(ctx)) return 0;
	mLastStats.enabled = true;
	mLastStats.ready = true;
	mLastStats.submissions += count;
	return SubmitDirectInstanceView(ctx, *mesh, mInstancedPipelineState,
		ResolveMaterialTextureSet(ctx.cmd, material, nullptr), view, count, dynamicReceiver);
}

size_t PrimitiveRenderer::DrawGpuPrimitiveInstanceShadows(const ShadowRenderContext& ctx, PrimitiveMeshKind kind,
	const D3D12_VERTEX_BUFFER_VIEW& view, uint32_t count) {
	const auto* mesh = FindMesh(kind);
	const bool validStride = view.StrideInBytes == sizeof(PrimitiveInstanceData) || view.StrideInBytes == sizeof(XMFLOAT4X4);
	if (!mesh || !count || !view.BufferLocation || !validStride || count > view.SizeInBytes / view.StrideInBytes ||
		!ctx.cmd || !ctx.shadowFrameConstants ||
		!EnsureShadowInstancedPipelineState(ctx.depthFormat, ctx.depthBias, ctx.slopeScaledDepthBias)) return 0;

	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootSignature(ctx.cmd, mShadowRootSignature);
		ctx.commandStateCache->SetPipelineState(ctx.cmd, mShadowInstancedPipelineState);
		ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, ctx.shadowFrameConstants);
	} else {
		ctx.cmd->SetGraphicsRootSignature(mShadowRootSignature);
		ctx.cmd->SetPipelineState(mShadowInstancedPipelineState);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.cmd->SetGraphicsRootConstantBufferView(0, ctx.shadowFrameConstants);
	}
	const D3D12_VERTEX_BUFFER_VIEW inputs[] = {mesh->vertexView, view};
	ctx.cmd->IASetVertexBuffers(0, 2, inputs);
	ctx.cmd->IASetIndexBuffer(&mesh->indexView);
	ctx.cmd->DrawIndexedInstanced(mesh->indexCount, count, 0, 0, 0);
	return 1;
}

bool PrimitiveRenderer::PrepareDirectPrimitiveInstanceShadowView(PrimitiveMeshKind kind,
	const PrimitiveDirectInstanceDesc* instances, size_t count, D3D12_VERTEX_BUFFER_VIEW& view,
	uint32_t& opaqueCount) {
	view = {};
	opaqueCount = 0;
	if (!count || !FindMesh(kind)) return true;
	constexpr UINT worldStride = sizeof(XMFLOAT4X4);
	if (!instances || count > (std::numeric_limits<UINT>::max)() / worldStride) return false;
	DirectInstanceUploadFrame* frame = nullptr;
	size_t offset = 0;
	if (!AcquireDirectInstanceUploadRange(count * worldStride, frame, offset)) return false;
	// The depth shader reads the world rows alone. Keep the legacy alpha filter and instance order.
	auto* dst = static_cast<uint8_t*>(frame->mapped) + offset;
	uint32_t opaque = 0;
	for (size_t i = 0; i < count; ++i) {
		if (instances[i].alpha >= 0.999f) {
			std::memcpy(dst + opaque * worldStride, &instances[i].world, worldStride);
			++opaque;
		}
	}
	opaqueCount = opaque;
	if (opaque) view = {frame->resource->GetGPUVirtualAddress() + offset, opaque * worldStride, worldStride};
	return true;
}

size_t PrimitiveRenderer::DrawDirectPrimitiveInstanceShadows(const ShadowRenderContext& ctx, PrimitiveMeshKind kind,
	const PrimitiveDirectInstanceDesc* instances, size_t count) {
	if (!count || !instances || !FindMesh(kind)) return 0;
	DirectInstanceUploadFrame* frame = nullptr;
	size_t offset = 0;
	const size_t bytes = count * sizeof(PrimitiveInstanceData);
	if (!AcquireDirectInstanceUploadRange(bytes, frame, offset)) return 0;
	auto* data = reinterpret_cast<PrimitiveInstanceData*>(static_cast<uint8_t*>(frame->mapped) + offset);
	uint32_t opaque = 0;
	for (size_t i = 0; i < count; ++i) {
		if (instances[i].alpha >= 0.999f) data[opaque++] = BuildInstanceData(instances[i], 0);
	}
	const D3D12_VERTEX_BUFFER_VIEW view = {frame->resource->GetGPUVirtualAddress() + offset,
		opaque * static_cast<UINT>(sizeof(PrimitiveInstanceData)), static_cast<UINT>(sizeof(PrimitiveInstanceData))};
	return DrawGpuPrimitiveInstanceShadows(ctx, kind, view, opaque);
}

void PrimitiveRenderer::TraceSubmittedDirectInstances(const PrimitiveDirectInstanceDesc* instances, size_t count,
	const XMFLOAT3& origin, const XMFLOAT3& direction, PrimitiveDirectRayHit& nearest) {
	if (!instances || !count || !(nearest.distance>0.0f)) return;
	struct UnitTraceMesh {
		PrimitiveMeshData source;
		BoundingBox bounds;
		bool ready=false;
	};
	// Build from the same descriptor and factory as the actual GPU unit mesh.
	// Allocation is deferred until an explicit capture asks for this witness.
	static std::array<UnitTraceMesh,kPrimitiveMeshKindCount> geometry{};
	const XMVECTOR at=XMLoadFloat3(&origin), along=XMLoadFloat3(&direction);
	for (size_t i=0;i<count;++i) {
		const auto& instance=instances[i];
		const auto kind=static_cast<size_t>(instance.kind);
		if (!instance.entityId || !(instance.alpha>.01f && instance.color.w>.01f) || kind>=geometry.size()) continue;
		auto& unit=geometry[kind];
		if (!unit.ready) {
			unit.source=PrimitiveMeshFactory::Build(UnitBuildDesc(instance.kind));
			if (!unit.source.vertices.empty()) BoundingBox::CreateFromPoints(unit.bounds,unit.source.vertices.size(),
				&unit.source.vertices.front().position,sizeof(PrimitiveMeshVertex));
			unit.ready=true;
		}
		if (unit.source.indices.empty() || unit.source.vertices.empty()) continue;
		XMMATRIX linear=XMLoadFloat4x4(&instance.world);
		const XMVECTOR offset=at-linear.r[3];
		linear.r[3]=XMVectorSet(0,0,0,1);
		XMVECTOR determinant{};
		const XMMATRIX inverse=XMMatrixInverse(&determinant,linear);
		const float det=XMVectorGetX(determinant);
		if (!std::isfinite(det) || det==0.0f) continue;
		const XMVECTOR localOrigin=XMVector3TransformNormal(offset,inverse);
		const XMVECTOR localRay=XMVector3TransformNormal(along,inverse);
		const float scale=XMVectorGetX(XMVector3Length(localRay));
		if (!std::isfinite(scale) || !(scale>0.0f)) continue;
		const XMVECTOR localDirection=XMVectorScale(localRay,1.0f/scale);
		float entry=0.0f;
		if (!unit.bounds.Intersects(localOrigin,localDirection,entry) || entry>nearest.distance*scale) continue;
		const auto& vertices=unit.source.vertices;
		const auto& indices=unit.source.indices;
		for (size_t tri=0;tri+2<indices.size();tri+=3) {
			float t=0.0f;
			if (TriangleTests::Intersects(localOrigin,localDirection,XMLoadFloat3(&vertices[indices[tri]].position),
				XMLoadFloat3(&vertices[indices[tri+1]].position),XMLoadFloat3(&vertices[indices[tri+2]].position),t) &&
				std::isfinite(t) && t>=0.0f && t<nearest.distance*scale) {
				nearest={instance.entityId,instance.partId,instance.kind,t/scale};
			}
		}
	}
}

size_t PrimitiveRenderer::DrawFurInstances(
	const RenderFrameContext& ctx, const PrimitiveFurInstanceDesc* instances, size_t instanceCount) {
	if (!instances || !instanceCount || !ctx.cmd || !ctx.projection || !ctx.camera ||
		!ctx.colorRtv.ptr || !ctx.depthDsv.ptr || !IsReady() || !ValidateForwardRenderTargets(ctx)) {
		return 0;
	}
	const PrimitiveGpuMesh* mesh = FindMesh(PrimitiveMeshKind::Cube);
	if (!mesh || !mDefaultMaterialTextureHeap) return 0;

	PrimitiveInstanceData furInstances[kPrimitiveFurInstanceBudget] = {};
	size_t count = 0;
	for (size_t i = 0; i < instanceCount && count < kPrimitiveFurInstanceBudget; ++i) {
		const PrimitiveFurInstanceDesc& fur = instances[i];
		const PrimitiveDirectInstanceDesc& cube = fur.primitive;
		if (cube.kind != PrimitiveMeshKind::Cube || !std::isfinite(fur.lengthMeters) || fur.lengthMeters <= 0.0f ||
			!std::isfinite(fur.density) || fur.density <= 0.0f) continue;
		const float dx = cube.world._41 - ctx.cameraPosition.x;
		const float dy = cube.world._42 - ctx.cameraPosition.y;
		const float dz = cube.world._43 - ctx.cameraPosition.z;
		const float distanceSq = dx * dx + dy * dy + dz * dz;
		if (!std::isfinite(distanceSq) || distanceSq >= kFurMaxDistanceMeters * kFurMaxDistanceMeters) continue;
		const float distance = std::sqrt(distanceSq);
		const float fade = std::clamp((kFurMaxDistanceMeters - distance) / (kFurMaxDistanceMeters - kFurFadeStartMeters), 0.0f, 1.0f);
		const float length = (std::min)(0.055f, fur.lengthMeters) * fade;
		if (length < 0.001f) continue;
		const XMMATRIX world = XMLoadFloat4x4(&cube.world);
		const float sx = XMVectorGetX(XMVector3Length(world.r[0]));
		const float sy = XMVectorGetX(XMVector3Length(world.r[1]));
		const float sz = XMVectorGetX(XMVector3Length(world.r[2]));
		if (!std::isfinite(sx + sy + sz) || (std::min)({ sx, sy, sz }) < 0.001f) continue;

		// The fur PS uses the same lighting and stain code, but not base material
		// maps. Only this PSO reads these two IA slots as fur parameters.
		PrimitiveInstanceData& data = furInstances[count++];
		data = BuildInstanceData(cube, cube.materialFlags & PrimitiveMaterialFlag_SurfaceStain);
		data.material.z = 1.0f;
		const float layers = distanceSq < 64.0f ? 8.0f : (distanceSq < 225.0f ? 5.0f : 3.0f);
		data.textureTransform = { length, (std::min)(1.0f, fur.density) * fade, static_cast<float>(fur.mask), layers };
		const uint32_t seed = (cube.entityId * 1664525u + cube.partId * 1013904223u) & 255u;
		data.textureUvClampRect = { sx, sy, sz, static_cast<float>(seed) };
	}
	if (!count || !EnsureFurPipelineState(ctx.colorFormat, ctx.depthFormat, ctx.indirectFormat)) return 0;

	// Both CBV and IA data are copied once into the fence-isolated frame arena.
	// Do not write the shared primitive frame CB (other draws may still read it).
	constexpr size_t cbAlignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
	constexpr size_t shadowOffset = (sizeof(PrimitiveFrameConstants) + cbAlignment - 1u) & ~(cbAlignment - 1u);
	constexpr size_t shadowBytes = (sizeof(ShadowFrameConstants) + cbAlignment - 1u) & ~(cbAlignment - 1u);
	const size_t instanceOffset = shadowOffset + (ctx.shadowFrameConstants ? 0u : shadowBytes);
	const size_t instanceBytes = count * sizeof(PrimitiveInstanceData);
	DirectInstanceUploadFrame* uploadFrame = nullptr;
	size_t offset = 0;
	if (!AcquireDirectInstanceUploadRange(instanceOffset + instanceBytes, uploadFrame, offset, cbAlignment)) return 0;
	auto* dest = static_cast<uint8_t*>(uploadFrame->mapped) + offset;
	const D3D12_GPU_VIRTUAL_ADDRESS gpu = uploadFrame->resource->GetGPUVirtualAddress() + offset;

	PrimitiveFrameConstants frameConstants = {};
	XMStoreFloat4x4(&frameConstants.projection, *ctx.projection);
	XMStoreFloat4x4(&frameConstants.view, ctx.camera->mViewMatrix);
	frameConstants.cameraPosition = ctx.cameraPosition;
	frameConstants.environmentLightingParams = ctx.environmentLightingParams;
	frameConstants.reflectionProbeCenter = ctx.reflectionProbeCenter;
	frameConstants.reflectionProbeExtents = ctx.reflectionProbeExtents;
	std::copy_n(ctx.pointLightPositionRadius, RenderFrameContext::kMaxPointLights, frameConstants.pointLightPositionRadius);
	std::copy_n(ctx.pointLightColorIntensity, RenderFrameContext::kMaxPointLights, frameConstants.pointLightColorIntensity);
	frameConstants.pointLightParams = ctx.pointLightParams;
	// Match DrawPrimitiveInstances exactly: a cutout must not switch the base
	// skin and coat between different room-lighting policies at the same point.
	std::memcpy(dest, &frameConstants, sizeof(frameConstants));
	D3D12_GPU_VIRTUAL_ADDRESS shadowCb = ctx.shadowFrameConstants;
	if (!shadowCb) {
		const ShadowFrameConstants noShadow = {};
		std::memcpy(dest + shadowOffset, &noShadow, sizeof(noShadow));
		shadowCb = gpu + shadowOffset;
	}
	std::memcpy(dest + instanceOffset, furInstances, instanceBytes);

	if (!BindForwardRenderTargets(ctx)) return 0;
	auto* textureHeap = GetFrameMaterialTextureSetHeap(ctx, static_cast<size_t>(-1));
	if (!textureHeap) return 0;
	const auto materialTable = textureHeap->GetGPUDescriptorHandleForHeapStart();
	const auto shadowTable = OffsetGpuDescriptorHandle(textureHeap, kPrimitiveSrvShadow);
	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootSignature(ctx.cmd, mRootSignature);
		ctx.commandStateCache->SetPipelineState(ctx.cmd, mFurPipelineState);
		ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, gpu);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 3, shadowCb);
		ctx.commandStateCache->SetDescriptorHeap(ctx.cmd, textureHeap);
		ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 2, materialTable);
		ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 4, shadowTable);
	}
	else {
		ctx.cmd->SetGraphicsRootSignature(mRootSignature);
		ctx.cmd->SetPipelineState(mFurPipelineState);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.cmd->SetGraphicsRootConstantBufferView(0, gpu);
		ctx.cmd->SetGraphicsRootConstantBufferView(3, shadowCb);
		ID3D12DescriptorHeap* heaps[] = { textureHeap };
		ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
		ctx.cmd->SetGraphicsRootDescriptorTable(2, materialTable);
		ctx.cmd->SetGraphicsRootDescriptorTable(4, shadowTable);
	}
	const D3D12_VERTEX_BUFFER_VIEW views[] = {
		mesh->vertexView,
		{ gpu + instanceOffset, static_cast<UINT>(instanceBytes), static_cast<UINT>(sizeof(PrimitiveInstanceData)) }
	};
	ctx.cmd->IASetVertexBuffers(0, _countof(views), views);
	ctx.cmd->IASetIndexBuffer(&mesh->indexView);
	ctx.cmd->OMSetStencilRef(1u);
	ctx.cmd->DrawIndexedInstanced(mesh->indexCount, static_cast<UINT>(count), 0, 0, 0);
	ctx.cmd->OMSetStencilRef(0u);

	++mLastStats.drawCalls;
	++mLastStats.instancedDrawCalls;
	mLastStats.instancedItems += count;
	mLastStats.instanceBufferBytes = (std::max)(mLastStats.instanceBufferBytes, instanceBytes);
	return 1;
}

void PrimitiveRenderer::DrawIdTargets(
	const RenderFrameContext& ctx,
	const std::vector<RenderSubmission>& submissions,
	D3D12_CPU_DESCRIPTOR_HANDLE objectIdRtv,
	D3D12_CPU_DESCRIPTOR_HANDLE materialIdRtv,
	DXGI_FORMAT objectIdFormat,
	DXGI_FORMAT materialIdFormat) {
	const uint64_t frameSerial = FrameResources::GetStats().totalBegins;
	if (!ctx.cmd || !ctx.projection || !ctx.camera || objectIdRtv.ptr == 0 || materialIdRtv.ptr == 0 || !IsReady()) {
		return;
	}
	if (!EnsureIdPipelineState(objectIdFormat, materialIdFormat, ctx.depthFormat)) {
		return;
	}

	const float width = ctx.gbufferParams.y > 0.0f ? ctx.gbufferParams.y : static_cast<float>((std::max)(1, GetD3D12ViewportWidth()));
	const float height = ctx.gbufferParams.z > 0.0f ? ctx.gbufferParams.z : static_cast<float>((std::max)(1, GetD3D12ViewportHeight()));

	PrimitiveFrameConstants frameConstants = {};
	XMStoreFloat4x4(&frameConstants.projection, *ctx.projection);
	XMStoreFloat4x4(&frameConstants.view, ctx.camera->mViewMatrix);
	frameConstants.cameraPosition = ctx.cameraPosition;
	const auto frameAddress = UploadManager::UploadTransientConstants(&frameConstants, sizeof(frameConstants));
	if (!frameAddress) return;

	D3D12_CPU_DESCRIPTOR_HANDLE rtvs[2] = { objectIdRtv, materialIdRtv };
	D3D12_CPU_DESCRIPTOR_HANDLE* depthHandle = ctx.depthDsv.ptr != 0 ? const_cast<D3D12_CPU_DESCRIPTOR_HANDLE*>(&ctx.depthDsv) : nullptr;
	D3D12_VIEWPORT viewport = { 0.0f, 0.0f, width, height, 0.0f, 1.0f };
	D3D12_RECT scissor = {
		0,
		0,
		static_cast<LONG>((std::max)(1.0f, width)),
		static_cast<LONG>((std::max)(1.0f, height))
	};
	ctx.cmd->OMSetRenderTargets(2, rtvs, FALSE, depthHandle);
	ctx.cmd->RSSetViewports(1, &viewport);
	ctx.cmd->RSSetScissorRects(1, &scissor);

	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootSignature(ctx.cmd, mRootSignature);
		ctx.commandStateCache->SetPipelineState(ctx.cmd, mIdPipelineState);
		ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, frameAddress);
	}
	else {
		ctx.cmd->SetGraphicsRootSignature(mRootSignature);
		ctx.cmd->SetPipelineState(mIdPipelineState);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.cmd->SetGraphicsRootConstantBufferView(0, frameAddress);
	}

	for (const RenderSubmission& submission : submissions) {
		if (submission.kind != RenderObjectKind::PrimitiveMesh || !submission.visible) {
			continue;
		}
		const PrimitiveGpuMesh* mesh = FindMesh(submission.primitive.kind);
		if (!mesh || !submission.object.IsValid()) {
			continue;
		}
		PrimitiveIdObjectConstants objectConstants = {};
		objectConstants.world = submission.worldTransform;
		objectConstants.ids = {
			static_cast<float>(submission.object.id),
			static_cast<float>(EncodePrimitiveMaterialId(submission)),
			0.0f,
			0.0f
		};
		const auto objectAddress = UploadManager::UploadTransientConstants(&objectConstants, sizeof(objectConstants));
		if (!objectAddress) continue;
		if (ctx.commandStateCache) {
			ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 1, objectAddress);
		}
		else {
			ctx.cmd->SetGraphicsRootConstantBufferView(1, objectAddress);
		}
		ctx.cmd->IASetVertexBuffers(0, 1, &mesh->vertexView);
		ctx.cmd->IASetIndexBuffer(&mesh->indexView);
		ctx.cmd->DrawIndexedInstanced(mesh->indexCount, 1, 0, 0, 0);
	}

	for (const RenderSubmission& submission : submissions) {
		if (submission.kind != RenderObjectKind::StaticModel || !submission.visible) {
			continue;
		}
		const ModelGpuMesh* mesh = FindModelMesh(submission.asset);
		if (!mesh || !submission.object.IsValid()) {
			continue;
		}
		ctx.cmd->IASetVertexBuffers(0, 1, &mesh->VertexViewForFrame(frameSerial));
		ctx.cmd->IASetIndexBuffer(&mesh->indexView);

		auto drawIdRange = [&](UINT startIndex, UINT indexCount, uint32_t materialSlot) {
			if (indexCount == 0) {
				return;
			}
			PrimitiveIdObjectConstants objectConstants = {};
			objectConstants.world = submission.worldTransform;
			objectConstants.ids = {
				static_cast<float>(submission.object.id),
				static_cast<float>(EncodeStaticModelMaterialId(submission.asset, materialSlot)),
				0.0f,
				0.0f
			};
			const auto objectAddress = UploadManager::UploadTransientConstants(&objectConstants, sizeof(objectConstants));
			if (!objectAddress) return;
			if (ctx.commandStateCache) {
				ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 1, objectAddress);
			}
			else {
				ctx.cmd->SetGraphicsRootConstantBufferView(1, objectAddress);
			}
			ctx.cmd->DrawIndexedInstanced(indexCount, 1, startIndex, 0, 0);
		};

		if (!mesh->submeshes.empty()) {
			uint32_t slot = 1;
			for (const ModelGpuSubmesh& submesh : mesh->submeshes) {
				drawIdRange(submesh.startIndex, submesh.indexCount, slot++);
			}
		}
		else {
			drawIdRange(0, mesh->indexCount, 1);
		}
	}

	if (ctx.commandStateCache) {
		ctx.commandStateCache->Reset();
	}
}

size_t PrimitiveRenderer::DrawShadow(const ShadowRenderContext& ctx, const std::vector<RenderSubmission>& submissions) {
	const uint64_t frameSerial = FrameResources::GetStats().totalBegins;
	if (!ctx.cmd || !ctx.lightViewProjection || ctx.shadowFrameConstants == 0 || !IsReady()) {
		return 0;
	}
	const bool hasMultiMaterialModelSubmission = std::any_of(submissions.begin(), submissions.end(),
		[&](const RenderSubmission& submission) {
			if (!submission.visible || submission.kind != RenderObjectKind::StaticModel) {
				return false;
			}
			const ModelGpuMesh* mesh = FindModelMesh(submission.asset);
			return mesh && !mesh->submeshes.empty();
		});
	const bool useInstancedPath = DebugSetting_PrimitiveInstancing() &&
		!hasMultiMaterialModelSubmission &&
		EnsureShadowInstancedPipelineState(ctx.depthFormat, ctx.depthBias, ctx.slopeScaledDepthBias);
	if (!useInstancedPath && !EnsureShadowPipelineState(ctx.depthFormat, ctx.depthBias, ctx.slopeScaledDepthBias)) {
		return 0;
	}
	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootSignature(ctx.cmd, mShadowRootSignature);
		ctx.commandStateCache->SetPipelineState(ctx.cmd, useInstancedPath ? mShadowInstancedPipelineState : mShadowPipelineState);
		ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, ctx.shadowFrameConstants);
	}
	else {
		ctx.cmd->SetGraphicsRootSignature(mShadowRootSignature);
		ctx.cmd->SetPipelineState(useInstancedPath ? mShadowInstancedPipelineState : mShadowPipelineState);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.cmd->SetGraphicsRootConstantBufferView(0, ctx.shadowFrameConstants);
	}

	size_t drawCalls = 0;
	if (useInstancedPath) {
		struct InstanceBatch {
			RenderObjectKind kind = RenderObjectKind::PrimitiveMesh;
			PrimitiveMeshKind primitiveKind = PrimitiveMeshKind::Cube;
			RenderAssetHandle asset = {};
			const PrimitiveGpuMesh* primitiveMesh = nullptr;
			const ModelGpuMesh* modelMesh = nullptr;
			std::vector<PrimitiveInstanceData> instances;
		};
		std::vector<InstanceBatch> batches;
		size_t totalInstances = 0;
		for (const RenderSubmission& submission : submissions) {
			if (!submission.visible ||
				(submission.kind != RenderObjectKind::PrimitiveMesh && submission.kind != RenderObjectKind::StaticModel)) {
				continue;
			}
			if (submission.kind == RenderObjectKind::PrimitiveMesh) {
				const PrimitiveGpuMesh* mesh = FindMesh(submission.primitive.kind);
				if (!mesh) {
					continue;
				}
				InstanceBatch* batch = nullptr;
				for (InstanceBatch& candidate : batches) {
					if (candidate.kind == RenderObjectKind::PrimitiveMesh &&
						candidate.primitiveKind == submission.primitive.kind) {
						batch = &candidate;
						break;
					}
				}
				if (!batch) {
					InstanceBatch newBatch = {};
					newBatch.kind = RenderObjectKind::PrimitiveMesh;
					newBatch.primitiveKind = submission.primitive.kind;
					newBatch.primitiveMesh = mesh;
					batches.push_back(std::move(newBatch));
					batch = &batches.back();
				}
				batch->instances.push_back(BuildInstanceData(submission, submission.primitive.materialFlags));
				++totalInstances;
			}
			else {
				const ModelGpuMesh* mesh = FindModelMesh(submission.asset);
				if (!mesh) {
					continue;
				}
				InstanceBatch* batch = nullptr;
				for (InstanceBatch& candidate : batches) {
					if (candidate.kind == RenderObjectKind::StaticModel &&
						candidate.asset.id == submission.asset.id) {
						batch = &candidate;
						break;
					}
				}
				if (!batch) {
					InstanceBatch newBatch = {};
					newBatch.kind = RenderObjectKind::StaticModel;
					newBatch.asset = submission.asset;
					newBatch.modelMesh = mesh;
					batches.push_back(std::move(newBatch));
					batch = &batches.back();
				}
				batch->instances.push_back(BuildInstanceData(submission, submission.primitive.materialFlags));
				++totalInstances;
			}
		}
		const size_t instanceBytes = totalInstances * sizeof(PrimitiveInstanceData);
		const auto instances = UploadManager::AllocateTransient(instanceBytes, alignof(PrimitiveInstanceData));
		if (instances) {
			PrimitiveInstanceData* dst = reinterpret_cast<PrimitiveInstanceData*>(instances.cpuAddress);
			size_t instanceOffset = 0;
			for (const InstanceBatch& batch : batches) {
				if (!batch.instances.empty()) {
					std::memcpy(dst + instanceOffset, batch.instances.data(), batch.instances.size() * sizeof(PrimitiveInstanceData));
					instanceOffset += batch.instances.size();
				}
			}
			instanceOffset = 0;
			for (const InstanceBatch& batch : batches) {
				if (batch.instances.empty()) {
					continue;
				}
				D3D12_VERTEX_BUFFER_VIEW instanceView = {};
				instanceView.BufferLocation = instances.gpuAddress + instanceOffset * sizeof(PrimitiveInstanceData);
				instanceView.SizeInBytes = static_cast<UINT>(batch.instances.size() * sizeof(PrimitiveInstanceData));
				instanceView.StrideInBytes = sizeof(PrimitiveInstanceData);
				if (batch.primitiveMesh) {
					D3D12_VERTEX_BUFFER_VIEW views[2] = { batch.primitiveMesh->vertexView, instanceView };
					ctx.cmd->IASetVertexBuffers(0, 2, views);
					ctx.cmd->IASetIndexBuffer(&batch.primitiveMesh->indexView);
					ctx.cmd->DrawIndexedInstanced(batch.primitiveMesh->indexCount, static_cast<UINT>(batch.instances.size()), 0, 0, 0);
				}
				else if (batch.modelMesh) {
					D3D12_VERTEX_BUFFER_VIEW views[2] = { batch.modelMesh->VertexViewForFrame(frameSerial), instanceView };
					ctx.cmd->IASetVertexBuffers(0, 2, views);
					ctx.cmd->IASetIndexBuffer(&batch.modelMesh->indexView);
					ctx.cmd->DrawIndexedInstanced(batch.modelMesh->indexCount, static_cast<UINT>(batch.instances.size()), 0, 0, 0);
				}
				++drawCalls;
				instanceOffset += batch.instances.size();
			}
			return drawCalls;
		}
		if (!EnsureShadowPipelineState(ctx.depthFormat, ctx.depthBias, ctx.slopeScaledDepthBias)) {
			return 0;
		}
		if (ctx.commandStateCache) {
			ctx.commandStateCache->SetPipelineState(ctx.cmd, mShadowPipelineState);
		}
		else {
			ctx.cmd->SetPipelineState(mShadowPipelineState);
		}
	}
	for (const RenderSubmission& submission : submissions) {
		if (!submission.visible ||
			(submission.kind != RenderObjectKind::PrimitiveMesh && submission.kind != RenderObjectKind::StaticModel)) {
			continue;
		}
		const PrimitiveGpuMesh* primitiveMesh = nullptr;
		const ModelGpuMesh* modelMesh = nullptr;
		if (submission.kind == RenderObjectKind::PrimitiveMesh) {
			primitiveMesh = FindMesh(submission.primitive.kind);
			if (!primitiveMesh) {
				continue;
			}
		}
		else {
			modelMesh = FindModelMesh(submission.asset);
			if (!modelMesh) {
				continue;
			}
		}
		PrimitiveShadowObjectConstants objectConstants = {};
		objectConstants.world = submission.worldTransform;
		const auto objectAddress = UploadManager::UploadTransientConstants(&objectConstants, sizeof(objectConstants));
		if (!objectAddress) continue;
		if (ctx.commandStateCache) {
			ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 1, objectAddress);
		}
		else {
			ctx.cmd->SetGraphicsRootConstantBufferView(1, objectAddress);
		}
		if (primitiveMesh) {
			ctx.cmd->IASetVertexBuffers(0, 1, &primitiveMesh->vertexView);
			ctx.cmd->IASetIndexBuffer(&primitiveMesh->indexView);
			ctx.cmd->DrawIndexedInstanced(primitiveMesh->indexCount, 1, 0, 0, 0);
		}
		else if (modelMesh) {
			ctx.cmd->IASetVertexBuffers(0, 1, &modelMesh->VertexViewForFrame(frameSerial));
			ctx.cmd->IASetIndexBuffer(&modelMesh->indexView);
			ctx.cmd->DrawIndexedInstanced(modelMesh->indexCount, 1, 0, 0, 0);
		}
		++drawCalls;
	}
	return drawCalls;
}

void PrimitiveRenderer::Shutdown() {
	ReleasePipelineState();
	ReleaseShadowPipelineState();
	DeferredReleaseAndNull(mRootSignature, "PrimitiveRenderer.RootSignature");
	DeferredReleaseAndNull(mShadowRootSignature, "PrimitiveRenderer.ShadowRootSignature");
	for (DirectInstanceUploadFrame& frame : mDirectInstanceUploadFrames) {
		if (frame.resource && frame.mapped) {
			frame.resource->Unmap(0, nullptr);
			frame.mapped = nullptr;
		}
		DeferredReleaseAndNull(frame.resource, "PrimitiveRenderer.DirectInstanceUploadFrame");
		frame = {};
	}
	mDirectInstanceUploadFrames.clear();
	mFrameMaterialTables.clear();
	mFrameMaterialShadowMap = nullptr;
	mMaterialRecordingSerial = 0;
	for (PrimitiveGpuMesh& mesh : mMeshes) {
		DeferredReleaseAndNull(mesh.vertexBuffer, "PrimitiveRenderer.VertexBuffer");
		DeferredReleaseAndNull(mesh.indexBuffer, "PrimitiveRenderer.IndexBuffer");
		mesh = {};
	}
	for (ModelGpuMesh& mesh : mModelMeshes) {
		DeferredReleaseAndNull(mesh.vertexBuffer, "PrimitiveRenderer.ModelVertexBuffer");
		DeferredReleaseAndNull(mesh.indexBuffer, "PrimitiveRenderer.ModelIndexBuffer");
	}
	mModelMeshes.clear();
	for (ModelGpuTexture& texture : mModelTextures) {
		DeferredReleaseAndNull(texture.texture, "PrimitiveRenderer.ModelTexture");
	}
	mModelTextures.clear();
	for (MaterialTextureSet& set : mMaterialTextureSets) {
		DeferredReleaseAndNull(set.srvHeap, "PrimitiveRenderer.MaterialTextureSetSrvHeap");
	}
	mMaterialTextureSets.clear();
	DeferredReleaseAndNull(mDefaultWhiteTexture, "PrimitiveRenderer.DefaultWhiteTexture");
	DeferredReleaseAndNull(mDefaultNormalTexture, "PrimitiveRenderer.DefaultNormalTexture");
	DeferredReleaseAndNull(mDefaultRoughnessTexture, "PrimitiveRenderer.DefaultRoughnessTexture");
	DeferredReleaseAndNull(mDefaultMetallicTexture, "PrimitiveRenderer.DefaultMetallicTexture");
	DeferredReleaseAndNull(mDefaultAoTexture, "PrimitiveRenderer.DefaultAoTexture");
	DeferredReleaseAndNull(mDefaultEmissiveTexture, "PrimitiveRenderer.DefaultEmissiveTexture");
	DeferredReleaseAndNull(mDefaultMaterialTextureHeap, "PrimitiveRenderer.DefaultMaterialTextureHeap");
	mLightingResources = {};
	mLastStats = {};
}

void PrimitiveRenderer::ReleasePipelineState() {
	DeferredReleaseAndNull(mPipelineState, "PrimitiveRenderer.PSO");
	DeferredReleaseAndNull(mInstancedPipelineState, "PrimitiveRenderer.InstancedPSO");
	DeferredReleaseAndNull(mCameraNearBlendPipeline, "PrimitiveRenderer.CameraNearBlendPSO");
	DeferredReleaseAndNull(mFurPipelineState, "PrimitiveRenderer.FurPSO");
	DeferredReleaseAndNull(mIdPipelineState, "PrimitiveRenderer.IdPSO");
	mPsoTargetLayout = {};
	mInstancedPsoTargetLayout = {};
	mCameraNearBlendTargetLayout = {};
	mCameraNearBlendAttempted = false;
	mFurPsoTargetLayout = {};
	mFurPsoAttempted = false;
	mIdPsoObjectIdFormat = DXGI_FORMAT_UNKNOWN;
	mIdPsoMaterialIdFormat = DXGI_FORMAT_UNKNOWN;
	mIdPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
}

void PrimitiveRenderer::ReleaseShadowPipelineState() {
	DeferredReleaseAndNull(mShadowPipelineState, "PrimitiveRenderer.ShadowPSO");
	DeferredReleaseAndNull(mShadowInstancedPipelineState, "PrimitiveRenderer.ShadowInstancedPSO");
	mShadowPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
	mShadowInstancedPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
	mShadowDepthBias = 0;
	mShadowInstancedDepthBias = 0;
	mShadowSlopeScaledDepthBias = 0.0f;
	mShadowInstancedSlopeScaledDepthBias = 0.0f;
}
