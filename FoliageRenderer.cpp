/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "FoliageRenderer.h"
#include "ForwardRenderTargets.h"

#include "Camera.h"
#include "DebugRuntimeSettings.h"
#include "RenderFrameContext.h"
#include "RuntimeEnvironment.h"
#include "ShadowRenderer.h"
#include "UploadManager.h"
#include "Utils.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

using namespace DirectX;

namespace {
	constexpr const wchar_t* kFoliageColorPath = L"Res/Terrain/Textures/Foliage001_1K-JPG/Foliage001_1K-JPG_Color.jpg";
	constexpr const wchar_t* kFoliageOpacityPath = L"Res/Terrain/Textures/Foliage001_1K-JPG/Foliage001_1K-JPG_Opacity.jpg";
	constexpr const wchar_t* kFoliageNormalPath = L"Res/Terrain/Textures/Foliage001_1K-JPG/Foliage001_1K-JPG_NormalDX.jpg";
	constexpr const wchar_t* kFoliageRoughnessPath = L"Res/Terrain/Textures/Foliage001_1K-JPG/Foliage001_1K-JPG_Roughness.jpg";

	struct FoliageFrameConstants {
		XMFLOAT4X4 projection = {};
		XMFLOAT4X4 view = {};
		XMFLOAT4 cameraPosition = {};
		XMFLOAT4 lightDirectionTime = { 0.45f, 0.48f, -0.75f, 0.0f };
		XMFLOAT4 params = { 0.38f, 0.18f, 0.70f, 1.0f };
		XMFLOAT4 materialParams = { 0.72f, 0.42f, 0.38f, 0.18f };
	};

	float Clamp01(float value) {
		return (std::max)(0.0f, (std::min)(value, 1.0f));
	}

	float Lerp(float a, float b, float t) {
		return a + (b - a) * t;
	}

	float Smooth01(float value) {
		const float t = Clamp01(value);
		return t * t * (3.0f - 2.0f * t);
	}

	uint32_t HashU32(uint32_t x) {
		x ^= x >> 16;
		x *= 0x7feb352du;
		x ^= x >> 15;
		x *= 0x846ca68bu;
		x ^= x >> 16;
		return x;
	}

	float Hash01(uint32_t x, uint32_t z, uint32_t seed) {
		const uint32_t h = HashU32(x * 73856093u ^ z * 19349663u ^ seed * 83492791u);
		return static_cast<float>(h & 0x00ffffffu) / static_cast<float>(0x01000000u);
	}

	float Hash01Signed(int x, int z, uint32_t seed) {
		const uint32_t ux = static_cast<uint32_t>(x) * 73856093u;
		const uint32_t uz = static_cast<uint32_t>(z) * 19349663u;
		const uint32_t h = HashU32(ux ^ uz ^ seed * 83492791u);
		return static_cast<float>(h & 0x00ffffffu) / static_cast<float>(0x01000000u);
	}

	float ValueNoise2D(float x, float z, uint32_t seed) {
		const int ix = static_cast<int>(std::floor(x));
		const int iz = static_cast<int>(std::floor(z));
		const float tx = Smooth01(x - static_cast<float>(ix));
		const float tz = Smooth01(z - static_cast<float>(iz));
		const float n00 = Hash01Signed(ix, iz, seed);
		const float n10 = Hash01Signed(ix + 1, iz, seed);
		const float n01 = Hash01Signed(ix, iz + 1, seed);
		const float n11 = Hash01Signed(ix + 1, iz + 1, seed);
		return Lerp(Lerp(n00, n10, tx), Lerp(n01, n11, tx), tz);
	}

	D3D12_CPU_DESCRIPTOR_HANDLE OffsetCpuHandle(ID3D12DescriptorHeap* heap, UINT index) {
		D3D12_CPU_DESCRIPTOR_HANDLE handle = heap->GetCPUDescriptorHandleForHeapStart();
		const UINT stride = GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
		handle.ptr += static_cast<SIZE_T>(stride) * index;
		return handle;
	}

	void WriteTexture2DSrv(ID3D12Resource* texture, DXGI_FORMAT format, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Format = format != DXGI_FORMAT_UNKNOWN ? format : (texture ? texture->GetDesc().Format : DXGI_FORMAT_R8G8B8A8_UNORM);
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D.MostDetailedMip = 0;
		srvDesc.Texture2D.MipLevels = texture ? texture->GetDesc().MipLevels : 1;
		srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;
		GetDirect3DDevice()->CreateShaderResourceView(texture, texture ? &srvDesc : nullptr, handle);
	}

	void FreeImageData(ImageData*& image) {
		if (!image) {
			return;
		}
		free(image->mPixelData);
		delete image;
		image = nullptr;
	}

	size_t EstimateTextureBytes(ID3D12Resource* texture) {
		if (!texture) {
			return 0;
		}
		const D3D12_RESOURCE_DESC desc = texture->GetDesc();
		const UINT64 pixelBytes = (std::max)(UINT64(1), desc.Width) *
			(std::max)(UINT64(1), static_cast<UINT64>(desc.Height)) * 4ull;
		return static_cast<size_t>(pixelBytes * (std::max)(UINT16(1), desc.MipLevels));
	}

	void AppendBladeCard(std::vector<FoliageRenderer::FoliageVertex>& vertices, std::vector<uint32_t>& indices, float angleRadians, float bladeSeedOffset) {
		constexpr int kSegments = 4;
		constexpr float kHalfWidth = 0.075f;
		const float ca = std::cos(angleRadians);
		const float sa = std::sin(angleRadians);
		const uint32_t base = static_cast<uint32_t>(vertices.size());
		for (int row = 0; row <= kSegments; ++row) {
			const float v = static_cast<float>(row) / static_cast<float>(kSegments);
			// Pre-bend the card a little so the silhouette is not a perfect rectangle.
			const float bend = (v * v) * 0.065f;
			const float taper = 1.0f - v * 0.22f;
			for (int side = 0; side < 2; ++side) {
				const float sideSign = side == 0 ? -1.0f : 1.0f;
				const float x = sideSign * kHalfWidth * taper;
				const float z = bend;
				FoliageRenderer::FoliageVertex vertex = {};
				vertex.position = { x * ca - z * sa, v, x * sa + z * ca };
				vertex.texcoordBlade = { side == 0 ? 0.0f : 1.0f, 1.0f - v, bladeSeedOffset };
				vertices.push_back(vertex);
			}
		}
		for (int row = 0; row < kSegments; ++row) {
			const uint32_t i0 = base + static_cast<uint32_t>(row * 2 + 0);
			const uint32_t i1 = base + static_cast<uint32_t>(row * 2 + 1);
			const uint32_t i2 = base + static_cast<uint32_t>((row + 1) * 2 + 0);
			const uint32_t i3 = base + static_cast<uint32_t>((row + 1) * 2 + 1);
			indices.push_back(i0);
			indices.push_back(i2);
			indices.push_back(i1);
			indices.push_back(i1);
			indices.push_back(i2);
			indices.push_back(i3);
		}
	}

	ID3D12RootSignature* CreateFoliageRootSignature() {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) {
			return nullptr;
		}
		D3D12_DESCRIPTOR_RANGE textureRange = {};
		textureRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		textureRange.NumDescriptors = 4;
		textureRange.BaseShaderRegister = 0;
		textureRange.RegisterSpace = 0;
		textureRange.OffsetInDescriptorsFromTableStart = 0;

		D3D12_ROOT_PARAMETER rootParameters[1] = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[0].Descriptor.ShaderRegister = 0;
		rootParameters[0].Descriptor.RegisterSpace = 0;

		D3D12_ROOT_PARAMETER descriptorParameter = {};
		descriptorParameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		descriptorParameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		descriptorParameter.DescriptorTable.NumDescriptorRanges = 1;
		descriptorParameter.DescriptorTable.pDescriptorRanges = &textureRange;

		D3D12_ROOT_PARAMETER parameters[2] = { rootParameters[0], descriptorParameter };

		D3D12_STATIC_SAMPLER_DESC sampler = {};
		sampler.Filter = D3D12_FILTER_ANISOTROPIC;
		sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		sampler.MaxAnisotropy = 4;
		sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
		sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
		sampler.MinLOD = 0.0f;
		sampler.MaxLOD = D3D12_FLOAT32_MAX;
		sampler.ShaderRegister = 0;
		sampler.RegisterSpace = 0;
		sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters = _countof(parameters);
		desc.pParameters = parameters;
		desc.NumStaticSamplers = 1;
		desc.pStaticSamplers = &sampler;
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

		ID3DBlob* signature = nullptr;
		ID3DBlob* error = nullptr;
		const HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
		if (FAILED(hr)) {
			if (error) {
				printf("[Foliage] Root signature serialize failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
				error->Release();
			}
			return nullptr;
		}
		ID3D12RootSignature* rootSignature = nullptr;
		const HRESULT createHr = device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&rootSignature));
		signature->Release();
		if (error) {
			error->Release();
		}
		if (FAILED(createHr) || !rootSignature) {
			printf("[Foliage] Root signature create failed hr=0x%08X\n", static_cast<unsigned int>(createHr));
			return nullptr;
		}
		RegisterGpuResource(rootSignature, GpuResourceCategory::GlobalObject, GpuResourceOwnerKind::FeatureOwned, 0, "Foliage.RootSignature", L"Foliage Root Signature");
		return rootSignature;
	}

	ID3D12PipelineState* CreateFoliagePso(ID3D12RootSignature* rootSignature, GPUProgram* program, DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat, DXGI_FORMAT indirectFormat) {
		if (!rootSignature || !program || !GetDirect3DDevice()) {
			return nullptr;
		}
		D3D12_INPUT_ELEMENT_DESC inputLayout[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "INST_POSITION_SCALE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INST_NORMAL_YAW", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INST_COLOR_WIND", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 }
		};

		D3D12_RASTERIZER_DESC raster = {};
		raster.FillMode = D3D12_FILL_MODE_SOLID;
		raster.CullMode = D3D12_CULL_MODE_NONE;
		raster.DepthClipEnable = TRUE;

		D3D12_DEPTH_STENCIL_DESC depth = {};
		depth.DepthEnable = TRUE;
		depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
		depth.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		depth.StencilEnable = FALSE;

		D3D12_BLEND_DESC blend = {};
		blend.RenderTarget[0].BlendEnable = FALSE;
		blend.RenderTarget[0].LogicOpEnable = FALSE;
		blend.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE;
		blend.RenderTarget[0].DestBlend = D3D12_BLEND_ZERO;
		blend.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
		blend.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
		blend.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ZERO;
		blend.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
		blend.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

		D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
		desc.InputLayout = { inputLayout, _countof(inputLayout) };
		desc.pRootSignature = rootSignature;
		desc.VS = program->mVertexShader;
		desc.PS = program->mFragmentShader;
		desc.RasterizerState = raster;
		desc.BlendState = blend;
		desc.DepthStencilState = depth;
		desc.SampleMask = UINT_MAX;
		desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		ForwardRenderTargetLayout::Make(colorFormat, depthFormat, indirectFormat).ApplyTo(desc);
		desc.SampleDesc.Count = 1;

		ID3D12PipelineState* pso = nullptr;
		const HRESULT hr = GetDirect3DDevice()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
		if (FAILED(hr) || !pso) {
			printf("[Foliage] PSO create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(pso, GpuResourceCategory::PipelineState, GpuResourceOwnerKind::FeatureOwned, 0, "Foliage.PSO", L"Foliage Pipeline State");
		return pso;
	}

	ID3D12PipelineState* CreateFoliageShadowPso(
		ID3D12RootSignature* rootSignature,
		GPUProgram* program,
		DXGI_FORMAT depthFormat,
		int depthBias,
		float slopeScaledDepthBias) {
		if (!rootSignature || !program || !GetDirect3DDevice()) {
			return nullptr;
		}
		D3D12_INPUT_ELEMENT_DESC inputLayout[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "INST_POSITION_SCALE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INST_NORMAL_YAW", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 },
			{ "INST_COLOR_WIND", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 }
		};

		D3D12_RASTERIZER_DESC raster = {};
		raster.FillMode = D3D12_FILL_MODE_SOLID;
		raster.CullMode = D3D12_CULL_MODE_NONE;
		raster.DepthBias = depthBias;
		raster.SlopeScaledDepthBias = slopeScaledDepthBias;
		raster.DepthClipEnable = TRUE;

		D3D12_DEPTH_STENCIL_DESC depth = {};
		depth.DepthEnable = TRUE;
		depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
		depth.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		depth.StencilEnable = FALSE;

		D3D12_BLEND_DESC blend = {};
		D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
		desc.InputLayout = { inputLayout, _countof(inputLayout) };
		desc.pRootSignature = rootSignature;
		desc.VS = program->mVertexShader;
		desc.PS = program->mFragmentShader;
		desc.RasterizerState = raster;
		desc.BlendState = blend;
		desc.DepthStencilState = depth;
		desc.SampleMask = UINT_MAX;
		desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		desc.NumRenderTargets = 0;
		desc.DSVFormat = depthFormat != DXGI_FORMAT_UNKNOWN ? depthFormat : DXGI_FORMAT_D32_FLOAT;
		desc.SampleDesc.Count = 1;

		ID3D12PipelineState* pso = nullptr;
		const HRESULT hr = GetDirect3DDevice()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
		if (FAILED(hr) || !pso) {
			printf("[Foliage] Shadow PSO create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(pso, GpuResourceCategory::PipelineState, GpuResourceOwnerKind::FeatureOwned, 0, "Foliage.ShadowPSO", L"Foliage Shadow Pipeline State");
		return pso;
	}
}

bool FoliageRenderer::Init(ID3D12GraphicsCommandList* cmd) {
	Shutdown();
	if (!cmd || !GetDirect3DDevice()) {
		return false;
	}
	mRootSignature = CreateFoliageRootSignature();
	if (!mRootSignature) {
		Shutdown();
		return false;
	}
	if (!LoadTextures(cmd)) {
		Shutdown();
		return false;
	}

	std::vector<FoliageVertex> vertices;
	std::vector<uint32_t> indices;
	vertices.reserve(30);
	indices.reserve(72);
	AppendBladeCard(vertices, indices, 0.0f, 0.000f);
	AppendBladeCard(vertices, indices, 2.0943951f, 0.371f);
	AppendBladeCard(vertices, indices, 4.1887902f, 0.733f);
	mVertexCount = vertices.size();
	mIndexCount = indices.size();
	mVertexBuffer = GenBufferObject(cmd, vertices.data(), static_cast<int>(vertices.size() * sizeof(FoliageVertex)), D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
	mIndexBuffer = GenBufferObject(cmd, indices.data(), static_cast<int>(indices.size() * sizeof(uint32_t)), D3D12_RESOURCE_STATE_INDEX_BUFFER);
	if (!mVertexBuffer || !mIndexBuffer) {
		Shutdown();
		return false;
	}
	mVertexView.BufferLocation = mVertexBuffer->GetGPUVirtualAddress();
	mVertexView.StrideInBytes = sizeof(FoliageVertex);
	mVertexView.SizeInBytes = static_cast<UINT>(vertices.size() * sizeof(FoliageVertex));
	mIndexView.BufferLocation = mIndexBuffer->GetGPUVirtualAddress();
	mIndexView.Format = DXGI_FORMAT_R32_UINT;
	mIndexView.SizeInBytes = static_cast<UINT>(indices.size() * sizeof(uint32_t));
	return true;
}

bool FoliageRenderer::IsReady() const {
	return mRootSignature && mVertexBuffer && mIndexBuffer && mSrvHeap;
}

void FoliageRenderer::RebuildFromTerrain(const TerrainAsset& terrain) {
	mInstances.clear();
	mInstanceBufferDirty = true;
	const TerrainSourceData& source = terrain.source;
	if (source.width < 2 || source.height < 2 || source.spacing <= 0.0001f ||
		source.heights.empty() || source.foliageDensity.empty()) {
		return;
	}
	const size_t expected = static_cast<size_t>(source.width) * source.height;
	if (source.foliageDensity.size() < expected) {
		return;
	}
	const int maxInstances = (std::max)(0, GetEnvironmentInt(L"DX12_FOLIAGE_MAX_INSTANCES", 26000));
	if (maxInstances <= 0) {
		return;
	}
	const float densityScale = (std::max)(0.0f, GetEnvironmentFloat(L"DX12_FOLIAGE_DENSITY_SCALE", 1.0f));
	const float bladesPerSample = (std::max)(0.0f, GetEnvironmentFloat(L"DX12_FOLIAGE_BLADES_PER_SAMPLE", 5.5f));
	const float patchNoiseAmount = Clamp01(GetEnvironmentFloat(L"DX12_FOLIAGE_PATCH_NOISE", 0.35f));
	const float sizeScale = (std::max)(0.01f, GetEnvironmentFloat(L"DX12_FOLIAGE_SIZE_SCALE", 0.5f));
	const float grassLayerMin = Clamp01(GetEnvironmentFloat(L"DX12_FOLIAGE_GRASS_LAYER_MIN", 0.45f));
	const float minNormalY = (std::max)(0.15f, (std::min)(GetEnvironmentFloat(L"DX12_FOLIAGE_MIN_NORMAL_Y", 0.54f), 1.0f));
	const float halfX = static_cast<float>(source.width - 1) * source.spacing * 0.5f;
	const float halfZ = static_cast<float>(source.height - 1) * source.spacing * 0.5f;
	mInstances.reserve((std::min)(static_cast<size_t>(maxInstances), expected * 2u));
	for (uint32_t z = 0; z + 1 < source.height && mInstances.size() < static_cast<size_t>(maxInstances); ++z) {
		for (uint32_t x = 0; x + 1 < source.width && mInstances.size() < static_cast<size_t>(maxInstances); ++x) {
			const size_t i00 = static_cast<size_t>(z) * source.width + x;
			const size_t i10 = i00 + 1;
			const size_t i01 = i00 + source.width;
			const size_t i11 = i01 + 1;
			float grassLayerWeight = 1.0f;
			if (source.layerWeights.size() >= expected) {
				grassLayerWeight = (source.layerWeights[i00].x + source.layerWeights[i10].x + source.layerWeights[i01].x + source.layerWeights[i11].x) * 0.25f;
				if (grassLayerWeight <= grassLayerMin) {
					continue;
				}
				grassLayerWeight = Smooth01((grassLayerWeight - grassLayerMin) / (std::max)(0.0001f, 1.0f - grassLayerMin));
			}
			float density = (source.foliageDensity[i00] + source.foliageDensity[i10] + source.foliageDensity[i01] + source.foliageDensity[i11]) * 0.25f;
			const float patchNoise = ValueNoise2D(static_cast<float>(x) * 0.18f, static_cast<float>(z) * 0.18f, 907u);
			density *= grassLayerWeight * densityScale * Lerp(1.0f - patchNoiseAmount, 1.0f + patchNoiseAmount, patchNoise);
			density = Clamp01(density);
			if (density <= 0.002f) {
				continue;
			}
			const float instanceBudget = density * bladesPerSample;
			int count = static_cast<int>(std::floor(instanceBudget));
			if (Hash01(x, z, 13u) < instanceBudget - static_cast<float>(count)) {
				++count;
			}
			for (int i = 0; i < count && mInstances.size() < static_cast<size_t>(maxInstances); ++i) {
				const uint32_t sampleSeed = static_cast<uint32_t>(i) * 131u;
				const float cellX = static_cast<float>(x) + Hash01(x, z, 101u + sampleSeed);
				const float cellZ = static_cast<float>(z) + Hash01(x, z, 211u + sampleSeed);
				const float worldX = cellX * source.spacing - halfX;
				const float worldZ = cellZ * source.spacing - halfZ;
				float worldY = 0.0f;
				XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
				if (!terrain.SampleHeight(worldX, worldZ, worldY) || !terrain.SampleNormal(worldX, worldZ, normal)) {
					continue;
				}
				if (normal.y < minNormalY) {
					continue;
				}
				const float slopeFade = Clamp01((normal.y - minNormalY) / (1.0f - minNormalY));
				if (Hash01(x, z, 911u + sampleSeed) > slopeFade) {
					continue;
				}
				const float heightScale = (0.44f + Hash01(x, z, 307u + sampleSeed) * 0.56f) * sizeScale;
				const float colorJitter = 0.78f + Hash01(x, z, 401u + sampleSeed) * 0.32f;
				const float dryJitter = Hash01(x, z, 457u + sampleSeed);
				FoliageInstance instance = {};
				instance.positionScale = { worldX, worldY + 0.012f, worldZ, heightScale };
				instance.normalYaw = { normal.x, normal.y, normal.z, Hash01(x, z, 503u + sampleSeed) * 6.2831853f };
				instance.colorWind = {
					Lerp(0.48f, 0.66f, dryJitter) * colorJitter,
					Lerp(0.74f, 0.92f, dryJitter) * colorJitter,
					Lerp(0.28f, 0.42f, dryJitter) * colorJitter,
					Hash01(x, z, 601u + sampleSeed)
				};
				mInstances.push_back(instance);
			}
		}
	}
}

void FoliageRenderer::Draw(const RenderFrameContext& ctx) {
	mLastStats = {};
	mLastStats.enabled = true;
	mLastStats.ready = IsReady();
	mLastStats.instanceCount = mInstances.size();
	mLastStats.vertexCount = mVertexCount;
	mLastStats.indexCount = mIndexCount;
	mLastStats.textureBytes = EstimateTextureBytes(mColorTexture) + EstimateTextureBytes(mOpacityTexture) +
		EstimateTextureBytes(mNormalTexture) + EstimateTextureBytes(mRoughnessTexture);
	if (!ctx.cmd || !ctx.projection || !ctx.camera || !IsReady() || mInstances.empty()) {
		return;
	}
	if (!ValidateForwardRenderTargets(ctx) || !EnsurePipelineState(ctx.colorFormat, ctx.depthFormat, ctx.indirectFormat)) {
		return;
	}
	if (!EnsureInstanceBuffer(ctx.cmd)) {
		return;
	}
	mLastStats.instanceBufferBytes = mInstanceBufferCapacity;

	FoliageFrameConstants constants = {};
	XMStoreFloat4x4(&constants.projection, *ctx.projection);
	XMStoreFloat4x4(&constants.view, ctx.camera->mViewMatrix);
	constants.cameraPosition = ctx.cameraPosition;
	mTimeSeconds += (std::max)(0.0f, (std::min)(ctx.deltaTime, 0.05f));
	if (ctx.shadowFrameConstantsCpu) {
		constants.lightDirectionTime = ctx.shadowFrameConstantsCpu->lightDirection;
	}
	constants.lightDirectionTime.w = mTimeSeconds;
	constants.params = {
		GetEnvironmentFloat(L"DX12_FOLIAGE_ALPHA_CUTOFF", 0.38f),
		GetEnvironmentFloat(L"DX12_FOLIAGE_WIND_STRENGTH", 0.10f),
		GetEnvironmentFloat(L"DX12_FOLIAGE_AMBIENT", 0.70f),
		1.0f
	};
	constants.materialParams = {
		GetEnvironmentFloat(L"DX12_FOLIAGE_NORMAL_STRENGTH", 0.72f),
		GetEnvironmentFloat(L"DX12_FOLIAGE_TRANSLUCENCY", 0.42f),
		GetEnvironmentFloat(L"DX12_FOLIAGE_SPECULAR", 0.38f),
		GetEnvironmentFloat(L"DX12_FOLIAGE_COLOR_VARIATION", 0.18f)
	};
	const auto constantsAddress = UploadManager::UploadTransientConstants(&constants, sizeof(constants));
	if (!constantsAddress) return;

	if (ctx.colorRtv.ptr != 0) {
		if (!BindForwardRenderTargets(ctx)) return;
	}
	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootSignature(ctx.cmd, mRootSignature);
		ctx.commandStateCache->SetPipelineState(ctx.cmd, mPipelineState);
		ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, constantsAddress);
		ctx.commandStateCache->SetDescriptorHeap(ctx.cmd, mSrvHeap);
		ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 1, mSrvHeap->GetGPUDescriptorHandleForHeapStart());
	}
	else {
		ctx.cmd->SetGraphicsRootSignature(mRootSignature);
		ctx.cmd->SetPipelineState(mPipelineState);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.cmd->SetGraphicsRootConstantBufferView(0, constantsAddress);
		ID3D12DescriptorHeap* heaps[] = { mSrvHeap };
		ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
		ctx.cmd->SetGraphicsRootDescriptorTable(1, mSrvHeap->GetGPUDescriptorHandleForHeapStart());
	}
	D3D12_VERTEX_BUFFER_VIEW views[] = { mVertexView, mInstanceView };
	ctx.cmd->IASetVertexBuffers(0, _countof(views), views);
	ctx.cmd->IASetIndexBuffer(&mIndexView);
	ctx.cmd->DrawIndexedInstanced(static_cast<UINT>(mIndexCount), static_cast<UINT>(mInstances.size()), 0, 0, 0);
	mLastStats.drawCalls = 1;
}

size_t FoliageRenderer::DrawShadow(const ShadowRenderContext& ctx) {
	if (!ctx.cmd || !ctx.lightViewProjection || !IsReady() || mInstances.empty()) {
		return 0;
	}
	if (!EnsureShadowPipelineState(ctx.depthFormat, ctx.depthBias, ctx.slopeScaledDepthBias)) {
		return 0;
	}
	if (!EnsureInstanceBuffer(ctx.cmd)) {
		return 0;
	}

	FoliageFrameConstants constants = {};
	XMStoreFloat4x4(&constants.projection, XMLoadFloat4x4(ctx.lightViewProjection));
	XMStoreFloat4x4(&constants.view, XMMatrixIdentity());
	constants.cameraPosition = { 0.0f, 0.0f, 0.0f, 1.0f };
	constants.lightDirectionTime = { 0.45f, 0.48f, -0.75f, mTimeSeconds };
	constants.params = {
		GetEnvironmentFloat(L"DX12_FOLIAGE_ALPHA_CUTOFF", 0.38f),
		GetEnvironmentFloat(L"DX12_FOLIAGE_WIND_STRENGTH", 0.10f),
		GetEnvironmentFloat(L"DX12_FOLIAGE_AMBIENT", 0.70f),
		1.0f
	};
	constants.materialParams = {
		GetEnvironmentFloat(L"DX12_FOLIAGE_NORMAL_STRENGTH", 0.72f),
		GetEnvironmentFloat(L"DX12_FOLIAGE_TRANSLUCENCY", 0.42f),
		GetEnvironmentFloat(L"DX12_FOLIAGE_SPECULAR", 0.38f),
		GetEnvironmentFloat(L"DX12_FOLIAGE_COLOR_VARIATION", 0.18f)
	};
	const auto constantsAddress = UploadManager::UploadTransientConstants(&constants, sizeof(constants));
	if (!constantsAddress) return 0;

	if (ctx.depthDsv.ptr != 0) {
		ctx.cmd->OMSetRenderTargets(0, nullptr, FALSE, &ctx.depthDsv);
	}
	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootSignature(ctx.cmd, mRootSignature);
		ctx.commandStateCache->SetPipelineState(ctx.cmd, mShadowPipelineState);
		ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, constantsAddress);
		ctx.commandStateCache->SetDescriptorHeap(ctx.cmd, mSrvHeap);
		ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 1, mSrvHeap->GetGPUDescriptorHandleForHeapStart());
	}
	else {
		ctx.cmd->SetGraphicsRootSignature(mRootSignature);
		ctx.cmd->SetPipelineState(mShadowPipelineState);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.cmd->SetGraphicsRootConstantBufferView(0, constantsAddress);
		ID3D12DescriptorHeap* heaps[] = { mSrvHeap };
		ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
		ctx.cmd->SetGraphicsRootDescriptorTable(1, mSrvHeap->GetGPUDescriptorHandleForHeapStart());
	}
	D3D12_VERTEX_BUFFER_VIEW views[] = { mVertexView, mInstanceView };
	ctx.cmd->IASetVertexBuffers(0, _countof(views), views);
	ctx.cmd->IASetIndexBuffer(&mIndexView);
	ctx.cmd->DrawIndexedInstanced(static_cast<UINT>(mIndexCount), static_cast<UINT>(mInstances.size()), 0, 0, 0);
	return 1;
}

void FoliageRenderer::Shutdown() {
	ReleasePipelineState();
	ReleaseMesh();
	ReleaseTextures();
	DeferredReleaseAndNull(mRootSignature, "Foliage.RootSignature");
	mInstances.clear();
	mLastStats = {};
	mTimeSeconds = 0.0f;
}

bool FoliageRenderer::EnsurePipelineState(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat, DXGI_FORMAT indirectFormat) {
	const ForwardRenderTargetLayout layout = ForwardRenderTargetLayout::Make(colorFormat, depthFormat, indirectFormat);
	if (mPipelineState && mPsoTargetLayout == layout) {
		return true;
	}
	ReleasePipelineState();
	GPUProgram* program = GPUProgram::GetGPUProgram(L"Res/foliage_vs.hlsl", L"Res/foliage_ps.hlsl");
	if (!program) {
		return false;
	}
	mPipelineState = CreateFoliagePso(mRootSignature, program, colorFormat, depthFormat, indirectFormat);
	mPsoTargetLayout = layout;
	return mPipelineState != nullptr;
}

bool FoliageRenderer::EnsureShadowPipelineState(DXGI_FORMAT depthFormat, int depthBias, float slopeScaledDepthBias) {
	if (mShadowPipelineState &&
		mShadowPsoDepthFormat == depthFormat &&
		mShadowPsoDepthBias == depthBias &&
		std::fabs(mShadowPsoSlopeScaledDepthBias - slopeScaledDepthBias) < 0.0001f) {
		return true;
	}
	DeferredReleaseAndNull(mShadowPipelineState, "Foliage.ShadowPSO");
	GPUProgram* program = GPUProgram::GetGPUProgram(L"Res/foliage_vs.hlsl", L"Res/foliage_shadow_ps.hlsl");
	if (!program) {
		return false;
	}
	mShadowPipelineState = CreateFoliageShadowPso(mRootSignature, program, depthFormat, depthBias, slopeScaledDepthBias);
	mShadowPsoDepthFormat = depthFormat;
	mShadowPsoDepthBias = depthBias;
	mShadowPsoSlopeScaledDepthBias = slopeScaledDepthBias;
	return mShadowPipelineState != nullptr;
}

bool FoliageRenderer::EnsureInstanceBuffer(ID3D12GraphicsCommandList* cmd) {
	if (!cmd || mInstances.empty() || !GetDirect3DDevice()) {
		return false;
	}
	const size_t requiredBytes = mInstances.size() * sizeof(FoliageInstance);
	if (!mInstanceBufferDirty && mInstanceBuffer && mInstanceBufferCapacity >= requiredBytes) {
		return true;
	}
	if (requiredBytes > static_cast<size_t>((std::numeric_limits<int>::max)())) {
		return false;
	}

	DeferredReleaseAndNull(mInstanceBuffer, "Foliage.InstanceBuffer.Rebuild");
	mInstanceBuffer = GenBufferObject(
		cmd,
		mInstances.data(),
		static_cast<int>(requiredBytes),
		D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
	if (!mInstanceBuffer) {
		mInstanceBufferCapacity = 0;
		mInstanceView = {};
		return false;
	}
	mInstanceBufferCapacity = requiredBytes;
	mInstanceView.BufferLocation = mInstanceBuffer->GetGPUVirtualAddress();
	mInstanceView.StrideInBytes = sizeof(FoliageInstance);
	mInstanceView.SizeInBytes = static_cast<UINT>(requiredBytes);
	mInstanceBufferDirty = false;
	return true;
}

bool FoliageRenderer::LoadTextures(ID3D12GraphicsCommandList* cmd) {
	if (!cmd || !GetDirect3DDevice()) {
		return false;
	}
	ReleaseTextures();
	ImageData* colorImage = LoadImageDataFromFile(kFoliageColorPath);
	ImageData* opacityImage = LoadImageDataFromFile(kFoliageOpacityPath);
	ImageData* normalImage = LoadImageDataFromFile(kFoliageNormalPath);
	ImageData* roughnessImage = LoadImageDataFromFile(kFoliageRoughnessPath);
	if (colorImage) {
		mColorTexture = CreateTexture2DFromImageDataWithMips(cmd, colorImage, mColorFormat, TextureMipGenerationMode::SrgbColor);
	}
	if (opacityImage) {
		mOpacityTexture = CreateTexture2DFromImageDataWithMips(cmd, opacityImage, mOpacityFormat, TextureMipGenerationMode::Linear);
	}
	if (normalImage) {
		mNormalTexture = CreateTexture2DFromImageDataWithMips(cmd, normalImage, mNormalFormat, TextureMipGenerationMode::NormalMap);
	}
	if (roughnessImage) {
		mRoughnessTexture = CreateTexture2DFromImageDataWithMips(cmd, roughnessImage, mRoughnessFormat, TextureMipGenerationMode::Linear);
	}
	FreeImageData(colorImage);
	FreeImageData(opacityImage);
	FreeImageData(normalImage);
	FreeImageData(roughnessImage);
	if (!mColorTexture || !mOpacityTexture || !mNormalTexture || !mRoughnessTexture) {
		printf("[Foliage] Failed to load Foliage001 textures.\n");
		return false;
	}
	mSrvHeap = CreateDescriptorHeap(4, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, GpuResourceOwnerKind::FeatureOwned, "Foliage.SrvHeap", L"Foliage SRV Heap");
	if (!mSrvHeap) {
		return false;
	}
	WriteTexture2DSrv(mColorTexture, mColorFormat, OffsetCpuHandle(mSrvHeap, 0));
	WriteTexture2DSrv(mOpacityTexture, mOpacityFormat, OffsetCpuHandle(mSrvHeap, 1));
	WriteTexture2DSrv(mNormalTexture, mNormalFormat, OffsetCpuHandle(mSrvHeap, 2));
	WriteTexture2DSrv(mRoughnessTexture, mRoughnessFormat, OffsetCpuHandle(mSrvHeap, 3));
	return true;
}

void FoliageRenderer::ReleasePipelineState() {
	DeferredReleaseAndNull(mPipelineState, "Foliage.PSO");
	DeferredReleaseAndNull(mShadowPipelineState, "Foliage.ShadowPSO");
	mPsoTargetLayout = {};
	mShadowPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
	mShadowPsoDepthBias = 0;
	mShadowPsoSlopeScaledDepthBias = 0.0f;
}

void FoliageRenderer::ReleaseMesh() {
	DeferredReleaseAndNull(mVertexBuffer, "Foliage.VertexBuffer");
	DeferredReleaseAndNull(mIndexBuffer, "Foliage.IndexBuffer");
	DeferredReleaseAndNull(mInstanceBuffer, "Foliage.InstanceBuffer");
	mVertexView = {};
	mInstanceView = {};
	mIndexView = {};
	mVertexCount = 0;
	mIndexCount = 0;
	mInstanceBufferCapacity = 0;
	mInstanceBufferDirty = true;
}

void FoliageRenderer::ReleaseTextures() {
	DeferredReleaseAndNull(mColorTexture, "Foliage.ColorTexture");
	DeferredReleaseAndNull(mOpacityTexture, "Foliage.OpacityTexture");
	DeferredReleaseAndNull(mNormalTexture, "Foliage.NormalTexture");
	DeferredReleaseAndNull(mRoughnessTexture, "Foliage.RoughnessTexture");
	DeferredReleaseAndNull(mSrvHeap, "Foliage.SrvHeap");
	mColorFormat = DXGI_FORMAT_UNKNOWN;
	mOpacityFormat = DXGI_FORMAT_UNKNOWN;
	mNormalFormat = DXGI_FORMAT_UNKNOWN;
	mRoughnessFormat = DXGI_FORMAT_UNKNOWN;
}
