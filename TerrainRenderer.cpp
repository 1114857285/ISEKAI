/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "TerrainRenderer.h"
#include "TerrainShadowIndexRun.h"
#include "ForwardRenderTargets.h"

#include "Camera.h"
#include "DebugRuntimeSettings.h"
#include "DeferredMaterialBuffers.h"
#include "RenderFrameContext.h"
#include "RuntimeEnvironment.h"
#include "ShadowRenderer.h"
#include "UploadManager.h"
#include "Utils.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <future>
#include <limits>
#include <string>
#include <string_view>
#include <vector>
#include <d3dcompiler.h>
#include <wrl/client.h>

using namespace DirectX;

namespace {
	using Microsoft::WRL::ComPtr;
	enum class TerrainPixelCompileRequest { Default, Reference, Optimized };
	struct AuthoredTerrainPsoBuild {
		ComPtr<ID3D12PipelineState> pso;
		UINT pixelFlags{};
		std::size_t pixelBytes{};
		double pixelMs{};
	};
	constexpr UINT kAuthoredDebugFlags = D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
	constexpr UINT kAuthoredOptimizedPixelFlags = D3DCOMPILE_DEBUG | D3DCOMPILE_OPTIMIZATION_LEVEL3;
	constexpr wchar_t kTerrainPixelCompileSource[] = L"Res/terrain_authored_pbr_pasture_ps.hlsl";
	TerrainPixelCompileRequest GetTerrainPixelCompileRequest(bool scoped, const wchar_t* shader) {
		if (!scoped || !shader || std::wstring_view(shader) != kTerrainPixelCompileSource || GetEnvironmentFlag(L"DX12_ISEKAI_SESSION_SAVE",true))
			return TerrainPixelCompileRequest::Default;
		static const auto mode = GetEnvironmentPath(L"DX12_ISEKAI_MISTBANK_TERRAIN_PS_COMPILE");
		if (mode==L"reference") return TerrainPixelCompileRequest::Reference;
		if (mode==L"optimized") return TerrainPixelCompileRequest::Optimized;
		return TerrainPixelCompileRequest::Default;
	}
	void ReportTerrainPixelCompile(TerrainPixelCompileRequest mode, const AuthoredTerrainPsoBuild& build,
		const char* path, const wchar_t* shader) {
		if (mode==TerrainPixelCompileRequest::Default) return;
		std::printf("[IsekaiTerrainPixelCompile] requested=%s active=%s path=%s flags=0x%08X pixelBytes=%zu pixelMs=%.3f shader=\"%ls\"\n",
			mode==TerrainPixelCompileRequest::Optimized?"optimized":"reference",
			build.pixelFlags==kAuthoredOptimizedPixelFlags?"optimized":"reference",path,
			build.pixelFlags,build.pixelBytes,build.pixelMs,shader);
	}
	// A cancelled scene can drop its claim without waiting for the driver.
	// All access to the request/registry is on the render thread; the single
	// job owns only the immutable layout, COM inputs and its output.
	struct AuthoredTerrainPsoJob {
		const TerrainRenderer* owner=nullptr;
		ForwardRenderTargetLayout layout{};
		TerrainPixelCompileRequest pixelRequest{};
		const wchar_t* shader=nullptr;
		std::future<AuthoredTerrainPsoBuild> result;
	};
	AuthoredTerrainPsoJob gAuthoredTerrainPsoJob;
	constexpr uint32_t kTerrainLayerCount = 4;
	constexpr uint32_t kTerrainAllLayerMask = (1u << kTerrainLayerCount) - 1u;
	constexpr uint32_t kTerrainLayerTextureSlotCount = 4;
	constexpr uint32_t kTerrainLightingSrvCount = 3;
	constexpr uint32_t kTerrainChunkCellSize = 16;
	constexpr uint32_t kTerrainLodCount = 3;
	constexpr uint32_t kTerrainShadowSrvIndex = kTerrainLightingSrvCount + kTerrainLayerCount * kTerrainLayerTextureSlotCount;
	constexpr uint32_t kTerrainSrvCount = kTerrainShadowSrvIndex + 1;
	constexpr uint32_t kTerrainDeferredTargetCount = 5;
	static_assert(kTerrainDeferredTargetCount == GltfDeferredMaterialBuffers::Formats.size());
	constexpr uint32_t kTerrainDeferredTextureStart = kTerrainLightingSrvCount + 1;
	constexpr uint32_t kTerrainDeferredTextureRegister = 34;
	constexpr uint32_t kTerrainDeferredTextureRootSlot = 5;
	constexpr uint32_t kTerrainExactLayerMaskRootSlot = 5; // forward material only
	constexpr int kTerrainProceduralTextureSize = 64;

	bool TerrainEnvironmentFlag(const wchar_t* name, bool defaultValue) {
		if (!name || name[0] == L'\0') {
			return defaultValue;
		}
		wchar_t buffer[32] = {};
		const DWORD bufferCount = static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0]));
		const DWORD count = GetEnvironmentVariableW(name, buffer, bufferCount);
		if (count == 0 || count >= bufferCount) {
			return defaultValue;
		}
		if (buffer[0] == L'0' || buffer[0] == L'n' || buffer[0] == L'N' || buffer[0] == L'f' || buffer[0] == L'F') {
			return false;
		}
		return true;
	}

	struct TerrainFrameConstants {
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
	static_assert(sizeof(TerrainFrameConstants) <= 64 * 1024,
		"Terrain frame constants must fit one D3D12 constant buffer.");

	struct TerrainObjectConstants {
		XMFLOAT4X4 world = {};
		XMFLOAT4X4 normalWorld = {};
		XMFLOAT4 layerColors[4] = {};
		XMFLOAT4 layerMaterials[4] = {};
		XMFLOAT4 layerExtras[4] = {};
		XMFLOAT4 layerHeightStrengths = {};
		XMFLOAT4 material = { 0.0f, 0.86f, 1.0f, 0.0f };
		XMFLOAT4 parallax = { 0.0f, 1.0f, 5.0f, 14.0f };
		XMFLOAT4 vertexRoadDetail = {};
	};
	static_assert(offsetof(TerrainObjectConstants, vertexRoadDetail) == 368 &&
		sizeof(TerrainObjectConstants) <= 512, "Terrain object constants must match b1.");

	struct TerrainShadowObjectConstants {
		XMFLOAT4X4 world = {};
	};

	struct TerrainFrustumPlanes {
		XMFLOAT4 planes[6] = {};
		bool valid = false;
	};

	XMFLOAT4X4 IdentityMatrix() {
		XMFLOAT4X4 result = {};
		XMStoreFloat4x4(&result, XMMatrixIdentity());
		return result;
	}

	XMFLOAT4 NormalizePlane(const XMFLOAT4& plane) {
		const float length = std::sqrt(plane.x * plane.x + plane.y * plane.y + plane.z * plane.z);
		if (length <= 0.000001f) {
			return plane;
		}
		const float invLength = 1.0f / length;
		return { plane.x * invLength, plane.y * invLength, plane.z * invLength, plane.w * invLength };
	}

	TerrainFrustumPlanes BuildTerrainFrustum(const Camera* camera, const XMMATRIX* projection) {
		TerrainFrustumPlanes result = {};
		if (!camera || !projection) {
			return result;
		}
		const XMMATRIX viewProjection = XMMatrixMultiply(camera->mViewMatrix, *projection);
		XMFLOAT4X4 m = {};
		XMStoreFloat4x4(&m, viewProjection);
		result.planes[0] = NormalizePlane({ m._14 + m._11, m._24 + m._21, m._34 + m._31, m._44 + m._41 });
		result.planes[1] = NormalizePlane({ m._14 - m._11, m._24 - m._21, m._34 - m._31, m._44 - m._41 });
		result.planes[2] = NormalizePlane({ m._14 + m._12, m._24 + m._22, m._34 + m._32, m._44 + m._42 });
		result.planes[3] = NormalizePlane({ m._14 - m._12, m._24 - m._22, m._34 - m._32, m._44 - m._42 });
		result.planes[4] = NormalizePlane({ m._13, m._23, m._33, m._43 });
		result.planes[5] = NormalizePlane({ m._14 - m._13, m._24 - m._23, m._34 - m._33, m._44 - m._43 });
		result.valid = std::all_of(std::begin(result.planes), std::end(result.planes), [](const XMFLOAT4& p) {
			return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) && std::isfinite(p.w);
		});
		return result;
	}

	bool TerrainChunkVisibleInFrustum(const TerrainFrustumPlanes& frustum, const XMFLOAT3& center, const XMFLOAT3& halfExtents,
		bool conservativeWorldCoordinates) {
		if (!frustum.valid) {
			return true;
		}
		for (const XMFLOAT4& plane : frustum.planes) {
			const float px = plane.x >= 0.0f ? center.x + halfExtents.x : center.x - halfExtents.x;
			const float py = plane.y >= 0.0f ? center.y + halfExtents.y : center.y - halfExtents.y;
			const float pz = plane.z >= 0.0f ? center.z + halfExtents.z : center.z - halfExtents.z;
			const float x = plane.x * px, y = plane.y * py, z = plane.z * pz;
			// The scene origin is far from the terrain. Allow roundoff where
			// normalized dot products cancel large world and plane terms.
			const float tolerance = conservativeWorldCoordinates ?
				(std::abs(x) + std::abs(y) + std::abs(z) + std::abs(plane.w)) * (16.0f * std::numeric_limits<float>::epsilon()) : 0.0f;
			if (x + y + z + plane.w < -tolerance) {
				return false;
			}
		}
		return true;
	}

	bool TerrainChunkVisibleInLightClip(const XMFLOAT4X4* lightViewProjection, const XMFLOAT3& center, const XMFLOAT3& halfExtents) {
		if (!lightViewProjection) {
			return true;
		}
		const XMMATRIX lightVp = XMLoadFloat4x4(lightViewProjection);
		const float padX = (std::max)(halfExtents.x * 0.08f, 0.25f);
		const float padY = (std::max)(halfExtents.y * 0.08f, 0.25f);
		const float padZ = (std::max)(halfExtents.z * 0.08f, 0.25f);
		const XMFLOAT3 minPoint = { center.x - halfExtents.x - padX, center.y - halfExtents.y - padY, center.z - halfExtents.z - padZ };
		const XMFLOAT3 maxPoint = { center.x + halfExtents.x + padX, center.y + halfExtents.y + padY, center.z + halfExtents.z + padZ };
		bool outsideLeft = true;
		bool outsideRight = true;
		bool outsideBottom = true;
		bool outsideTop = true;
		for (int i = 0; i < 8; ++i) {
			const float x = (i & 1) ? maxPoint.x : minPoint.x;
			const float y = (i & 2) ? maxPoint.y : minPoint.y;
			const float z = (i & 4) ? maxPoint.z : minPoint.z;
			const XMVECTOR clip = XMVector4Transform(XMVectorSet(x, y, z, 1.0f), lightVp);
			const float cx = XMVectorGetX(clip);
			const float cy = XMVectorGetY(clip);
			const float cw = XMVectorGetW(clip);
			if (cw <= 0.000001f || !std::isfinite(cw)) {
				return true;
			}
			outsideLeft = outsideLeft && cx < -cw;
			outsideRight = outsideRight && cx > cw;
			outsideBottom = outsideBottom && cy < -cw;
			outsideTop = outsideTop && cy > cw;
		}
		// Keep the shadow terrain test XY-only, matching the rest of our shadow
		// caster culling. Z/depth can be very conservative for large terrain chunks
		// and should not be the reason a potential caster disappears.
		return !(outsideLeft || outsideRight || outsideBottom || outsideTop);
	}

	uint32_t ChooseTerrainLod(const XMFLOAT3& center, const XMFLOAT4& cameraPosition, bool lodEnabled) {
		if (!lodEnabled) {
			return 0;
		}
		const float dx = center.x - cameraPosition.x;
		const float dy = center.y - cameraPosition.y;
		const float dz = center.z - cameraPosition.z;
		const float distanceSq = dx * dx + dy * dy + dz * dz;
		if (distanceSq > 96.0f * 96.0f) {
			return 2;
		}
		if (distanceSq > 48.0f * 48.0f) {
			return 1;
		}
		return 0;
	}

	uint32_t ChooseTerrainShadowLod(uint32_t cascadeIndex, bool lodEnabled) {
		if (!lodEnabled) {
			return 0;
		}
		if (cascadeIndex == 0) {
			return 0;
		}
		if (cascadeIndex == 1) {
			return 1;
		}
		return 2;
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

	DXGI_FORMAT ResolveSrvFormat(ID3D12Resource* texture) {
		return texture ? texture->GetDesc().Format : DXGI_FORMAT_UNKNOWN;
	}

	size_t EstimateTextureBytes(ID3D12Resource* texture) {
		if (!texture) {
			return 0;
		}
		const D3D12_RESOURCE_DESC desc = texture->GetDesc();
		const size_t pixelBytes = desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM ||
			desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ||
			desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM ||
			desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB
			? 4u
			: 4u;
		size_t totalBytes = 0;
		UINT64 width = desc.Width;
		UINT height = desc.Height;
		const UINT mipLevels = desc.MipLevels > 0 ? desc.MipLevels : 1;
		for (UINT mip = 0; mip < mipLevels; ++mip) {
			totalBytes += static_cast<size_t>(width) * static_cast<size_t>(height) * pixelBytes;
			width = (std::max)(static_cast<UINT64>(1), width / static_cast<UINT64>(2));
			height = (std::max)(1u, height / 2u);
		}
		return totalBytes;
	}

	void WriteTextureCubeSrv(ID3D12Resource* texture, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Format = ResolveSrvFormat(texture);
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
		srvDesc.TextureCube.MostDetailedMip = 0;
		srvDesc.TextureCube.MipLevels = texture->GetDesc().MipLevels;
		srvDesc.TextureCube.ResourceMinLODClamp = 0.0f;
		GetDirect3DDevice()->CreateShaderResourceView(texture, &srvDesc, handle);
	}

	void WriteTexture2DSrv(ID3D12Resource* texture, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Format = ResolveSrvFormat(texture);
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D.MostDetailedMip = 0;
		srvDesc.Texture2D.MipLevels = texture->GetDesc().MipLevels;
		srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;
		GetDirect3DDevice()->CreateShaderResourceView(texture, &srvDesc, handle);
	}

	bool IsBuiltinTerrainTexturePath(const std::string& path) {
		return path.empty() || path.rfind("builtin:", 0) == 0;
	}

	const char* DefaultBuiltinTerrainTexturePath(uint32_t layerIndex) {
		static const char* kPaths[4] = {
			"builtin:grass",
			"builtin:dirt",
			"builtin:rock",
			"builtin:rockroad"
		};
		return kPaths[(std::min)(layerIndex, 3u)];
	}

	void FreeImageData(ImageData*& image) {
		if (!image) {
			return;
		}
		free(image->mPixelData);
		delete image;
		image = nullptr;
	}

	BYTE ByteFromFloat(float value) {
		return static_cast<BYTE>((std::max)(0.0f, (std::min)(value, 1.0f)) * 255.0f + 0.5f);
	}

	BYTE SampleImageChannelNearest(const ImageData* image, int targetX, int targetY, int targetWidth, int targetHeight, BYTE fallback) {
		if (!image || !image->mPixelData || image->mImageWidth <= 0 || image->mImageHeight <= 0 ||
			image->mBPP <= 0 || image->mBPR <= 0 || targetWidth <= 0 || targetHeight <= 0) {
			return fallback;
		}
		const int bytesPerPixel = (std::max)(1, image->mBPP / 8);
		const int srcX = (std::min)(image->mImageWidth - 1, (std::max)(0, (targetX * image->mImageWidth) / targetWidth));
		const int srcY = (std::min)(image->mImageHeight - 1, (std::max)(0, (targetY * image->mImageHeight) / targetHeight));
		const size_t offset = static_cast<size_t>(srcY) * static_cast<size_t>(image->mBPR) + static_cast<size_t>(srcX) * static_cast<size_t>(bytesPerPixel);
		if (offset >= static_cast<size_t>(image->mPixelDataLen)) {
			return fallback;
		}
		return image->mPixelData[offset];
	}

	std::string ResolveBaseColorSourcePath(const TerrainLayerDesc& layer, uint32_t layerIndex) {
		return layer.baseColorTexturePath.empty() ? DefaultBuiltinTerrainTexturePath(layerIndex) : layer.baseColorTexturePath;
	}

	std::string ResolveNormalSourcePath(const TerrainLayerDesc& layer) {
		return layer.normalTexturePath.empty() ? "builtin:flat-normal" : layer.normalTexturePath;
	}

	std::string ResolveHeightSourcePath(const TerrainLayerDesc& layer) {
		return layer.heightTexturePath.empty() ? "builtin:height-flat" : layer.heightTexturePath;
	}

	std::string ResolveOrmSourceKey(const TerrainLayerDesc& layer) {
		char values[64] = {};
		std::snprintf(values, sizeof(values), "|r=%.4f|m=%.4f", layer.roughness, layer.metallic);
		const std::string aoPath = layer.aoTexturePath.empty() ? "builtin:ao" : layer.aoTexturePath;
		const std::string roughnessPath = layer.roughnessTexturePath.empty() ? "builtin:roughness" : layer.roughnessTexturePath;
		const std::string metallicPath = layer.metallicTexturePath.empty() ? "builtin:metallic" : layer.metallicTexturePath;
		return "orm|ao=" + aoPath + "|rough=" + roughnessPath + "|metal=" + metallicPath + values;
	}

	std::wstring Utf8ToWideString(const std::string& value) {
		if (value.empty()) {
			return {};
		}
		const int required = MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, nullptr, 0);
		if (required <= 0) {
			return std::wstring(value.begin(), value.end());
		}
		std::wstring result(static_cast<size_t>(required), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, &result[0], required);
		if (!result.empty() && result.back() == L'\0') {
			result.pop_back();
		}
		return result;
	}

	ID3D12Resource* CreateTerrainTextureFromFileWithMips(
		ID3D12GraphicsCommandList* cmd,
		const std::string& sourcePath,
		TextureMipGenerationMode mipMode,
		DXGI_FORMAT& outFormat,
		bool& outGpuMips,
		bool authoredPbr = false) {
		outGpuMips = false;
		const std::wstring widePath = Utf8ToWideString(sourcePath);
		ImageData* image = widePath.empty() ? nullptr : LoadImageDataFromFile(widePath.c_str());
		if (!image) {
			return nullptr;
		}
		ImageData prepared = *image;
		std::vector<BYTE> rgba;
		if (authoredPbr && mipMode == TextureMipGenerationMode::SrgbColor) {
			if (prepared.mDXGI_FORMAT == DXGI_FORMAT_R8G8B8A8_UNORM) prepared.mDXGI_FORMAT = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
			else if (prepared.mDXGI_FORMAT == DXGI_FORMAT_B8G8R8A8_UNORM || prepared.mDXGI_FORMAT == DXGI_FORMAT_B8G8R8X8_UNORM)
				prepared.mDXGI_FORMAT = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB; // RGB only; the unused alpha byte is not sampled.
			if (prepared.mDXGI_FORMAT != DXGI_FORMAT_R8G8B8A8_UNORM_SRGB && prepared.mDXGI_FORMAT != DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) {
				FreeImageData(image);
				return nullptr;
			}
		} else if (authoredPbr && mipMode == TextureMipGenerationMode::NormalMap) {
			// WIC decodes RGB16 PNG normals to RGBA16 UNORM. The existing
			// normal-aware GPU/CPU mip generators consume RGBA8; normalize the
			// source representation once, instead of returning mipless maps.
			const bool rgba16 = prepared.mDXGI_FORMAT == DXGI_FORMAT_R16G16B16A16_UNORM && prepared.mBPP == 64;
			const bool bgra8 = prepared.mDXGI_FORMAT == DXGI_FORMAT_B8G8R8A8_UNORM && prepared.mBPP == 32;
			if (rgba16 || bgra8) {
				const size_t width = static_cast<size_t>(prepared.mImageWidth), height = static_cast<size_t>(prepared.mImageHeight);
				const size_t srcStride = rgba16 ? 8u : 4u;
				const size_t maxPixels = static_cast<size_t>((std::numeric_limits<int>::max)()) / 4u;
				if (prepared.mBPR <= 0 || prepared.mPixelDataLen <= 0 || !width || !height || width > maxPixels / height ||
					width*srcStride > static_cast<size_t>(prepared.mBPR) ||
					height > static_cast<size_t>(prepared.mPixelDataLen) / static_cast<size_t>(prepared.mBPR)) {
					FreeImageData(image);
					return nullptr;
				}
				rgba.resize(width*height*4u);
				for (size_t y=0; y<height; ++y) for (size_t x=0; x<width; ++x) {
					const auto* src = prepared.mPixelData + y*static_cast<size_t>(prepared.mBPR)+x*srcStride;
					auto* dst = rgba.data()+(y*width+x)*4u;
					for (unsigned c=0; c<3; ++c) {
						const unsigned value = rgba16 ? static_cast<unsigned>(src[c*2])+256u*src[c*2+1] : src[2-c];
						dst[c] = static_cast<BYTE>(rgba16 ? (value*255u+32767u)/65535u : value);
					}
					dst[3] = 255;
				}
				prepared.mPixelData = rgba.data();
				prepared.mPixelDataLen = static_cast<int>(rgba.size());
				prepared.mBPP = 32;
				prepared.mBPR = static_cast<int>(width*4u);
				prepared.mDXGI_FORMAT = DXGI_FORMAT_R8G8B8A8_UNORM;
			}
			if (prepared.mDXGI_FORMAT != DXGI_FORMAT_R8G8B8A8_UNORM || prepared.mBPP != 32) {
				FreeImageData(image);
				return nullptr;
			}
		}
		ID3D12Resource* texture = nullptr;
		if (DebugSetting_TerrainGpuMips()) {
			texture = CreateTexture2DFromImageDataWithGpuMips(cmd, &prepared, outFormat, mipMode);
			outGpuMips = texture != nullptr;
		}
		if (!texture) {
			texture = CreateTexture2DFromImageDataWithMips(cmd, &prepared, outFormat, mipMode);
		}
		FreeImageData(image);
		return texture;
	}

	uint32_t TerrainNoiseHash(uint32_t x, uint32_t y, uint32_t seed) {
		uint32_t value = x * 374761393u + y * 668265263u + seed * 2246822519u;
		value = (value ^ (value >> 13u)) * 1274126177u;
		return value ^ (value >> 16u);
	}

	float TerrainNoise01(uint32_t x, uint32_t y, uint32_t seed) {
		return static_cast<float>(TerrainNoiseHash(x, y, seed) & 0xFFFFu) / 65535.0f;
	}

	XMFLOAT3 BuiltinTerrainTextureBaseColor(uint32_t layerIndex) {
		switch ((std::min)(layerIndex, 3u)) {
		case 0: return { 0.16f, 0.58f, 0.18f };
		case 1: return { 0.58f, 0.35f, 0.18f };
		case 2: return { 0.42f, 0.45f, 0.48f };
		default: return { 0.45f, 0.46f, 0.43f };
		}
	}

	ID3D12Resource* CreateProceduralTerrainLayerTexture(ID3D12GraphicsCommandList* cmd, uint32_t layerIndex, DXGI_FORMAT& outFormat, bool& outGpuMips) {
		outGpuMips = false;
		std::vector<BYTE> pixels(static_cast<size_t>(kTerrainProceduralTextureSize) * kTerrainProceduralTextureSize * 4u);
		const XMFLOAT3 base = BuiltinTerrainTextureBaseColor(layerIndex);
		const uint32_t seed = 811u + layerIndex * 97u;
		for (int y = 0; y < kTerrainProceduralTextureSize; ++y) {
			for (int x = 0; x < kTerrainProceduralTextureSize; ++x) {
				const float coarse = TerrainNoise01(static_cast<uint32_t>(x / 4), static_cast<uint32_t>(y / 4), seed);
				const float fine = TerrainNoise01(static_cast<uint32_t>(x), static_cast<uint32_t>(y), seed + 17u);
				float variation = (coarse - 0.5f) * 0.22f + (fine - 0.5f) * 0.08f;
				if (layerIndex == 2u) {
					const bool vein = ((x + y * 2 + static_cast<int>(TerrainNoise01(x, y, seed + 31u) * 7.0f)) % 17) == 0;
					variation += vein ? 0.20f : 0.0f;
				}
				if (layerIndex == 3u) {
					const bool jointX = (x % 14) == 0;
					const bool jointY = ((y + ((x / 14) & 1) * 7) % 14) == 0;
					variation += (jointX || jointY) ? -0.28f : 0.12f;
				}
				const float shade = (std::max)(0.55f, (std::min)(1.35f, 1.0f + variation));
				const size_t offset = (static_cast<size_t>(y) * kTerrainProceduralTextureSize + x) * 4u;
				pixels[offset + 0] = static_cast<BYTE>((std::max)(0.0f, (std::min)(base.x * shade, 1.0f)) * 255.0f);
				pixels[offset + 1] = static_cast<BYTE>((std::max)(0.0f, (std::min)(base.y * shade, 1.0f)) * 255.0f);
				pixels[offset + 2] = static_cast<BYTE>((std::max)(0.0f, (std::min)(base.z * shade, 1.0f)) * 255.0f);
				pixels[offset + 3] = 255;
			}
		}
		ImageData image = {};
		image.mDXGI_FORMAT = DXGI_FORMAT_R8G8B8A8_UNORM;
		image.mImageWidth = kTerrainProceduralTextureSize;
		image.mImageHeight = kTerrainProceduralTextureSize;
		image.mBPP = 32;
		image.mBPR = kTerrainProceduralTextureSize * 4;
		image.mPixelData = pixels.data();
		image.mPixelDataLen = static_cast<int>(pixels.size());
		ID3D12Resource* texture = nullptr;
		if (DebugSetting_TerrainGpuMips()) {
			texture = CreateTexture2DFromImageDataWithGpuMips(cmd, &image, outFormat, TextureMipGenerationMode::SrgbColor);
			outGpuMips = texture != nullptr;
		}
		if (!texture) {
			texture = CreateTexture2DFromImageDataWithMips(cmd, &image, outFormat, TextureMipGenerationMode::SrgbColor);
		}
		return texture;
	}

	ID3D12Resource* CreateProceduralTerrainNormalTexture(ID3D12GraphicsCommandList* cmd, DXGI_FORMAT& outFormat, bool& outGpuMips) {
		outGpuMips = false;
		std::vector<BYTE> pixels(static_cast<size_t>(kTerrainProceduralTextureSize) * kTerrainProceduralTextureSize * 4u);
		for (size_t i = 0; i < pixels.size(); i += 4u) {
			pixels[i + 0] = 128;
			pixels[i + 1] = 128;
			pixels[i + 2] = 255;
			pixels[i + 3] = 255;
		}
		ImageData image = {};
		image.mDXGI_FORMAT = DXGI_FORMAT_R8G8B8A8_UNORM;
		image.mImageWidth = kTerrainProceduralTextureSize;
		image.mImageHeight = kTerrainProceduralTextureSize;
		image.mBPP = 32;
		image.mBPR = kTerrainProceduralTextureSize * 4;
		image.mPixelData = pixels.data();
		image.mPixelDataLen = static_cast<int>(pixels.size());
		ID3D12Resource* texture = nullptr;
		if (DebugSetting_TerrainGpuMips()) {
			texture = CreateTexture2DFromImageDataWithGpuMips(cmd, &image, outFormat, TextureMipGenerationMode::NormalMap);
			outGpuMips = texture != nullptr;
		}
		if (!texture) {
			texture = CreateTexture2DFromImageDataWithMips(cmd, &image, outFormat, TextureMipGenerationMode::NormalMap);
		}
		return texture;
	}

	ID3D12Resource* CreateProceduralTerrainHeightTexture(
		ID3D12GraphicsCommandList* cmd,
		uint32_t layerIndex,
		const std::string& sourcePath,
		DXGI_FORMAT& outFormat,
		bool& outGpuMips) {
		outGpuMips = false;
		const bool flat = sourcePath.find("flat") != std::string::npos;
		std::vector<BYTE> pixels(static_cast<size_t>(kTerrainProceduralTextureSize) * kTerrainProceduralTextureSize * 4u);
		const uint32_t seed = 1427u + layerIndex * 251u;
		for (int y = 0; y < kTerrainProceduralTextureSize; ++y) {
			for (int x = 0; x < kTerrainProceduralTextureSize; ++x) {
				float height = 0.5f;
				if (!flat) {
					const float coarse = TerrainNoise01(static_cast<uint32_t>(x / 5), static_cast<uint32_t>(y / 5), seed);
					const float fine = TerrainNoise01(static_cast<uint32_t>(x), static_cast<uint32_t>(y), seed + 41u);
					height = 0.50f + (coarse - 0.5f) * 0.30f + (fine - 0.5f) * 0.12f;
					if (layerIndex == 2u) {
						const float ridge = TerrainNoise01(static_cast<uint32_t>(x / 2), static_cast<uint32_t>(y / 2), seed + 97u);
						height += (ridge - 0.5f) * 0.22f;
					}
					else if (layerIndex == 3u) {
						const bool jointX = (x % 14) <= 1;
						const bool jointY = ((y + ((x / 14) & 1) * 7) % 14) <= 1;
						height += (jointX || jointY) ? -0.38f : 0.18f;
					}
				}
				const BYTE value = ByteFromFloat(height);
				const size_t offset = (static_cast<size_t>(y) * kTerrainProceduralTextureSize + x) * 4u;
				pixels[offset + 0] = value;
				pixels[offset + 1] = value;
				pixels[offset + 2] = value;
				pixels[offset + 3] = 255;
			}
		}
		ImageData image = {};
		image.mDXGI_FORMAT = DXGI_FORMAT_R8G8B8A8_UNORM;
		image.mImageWidth = kTerrainProceduralTextureSize;
		image.mImageHeight = kTerrainProceduralTextureSize;
		image.mBPP = 32;
		image.mBPR = kTerrainProceduralTextureSize * 4;
		image.mPixelData = pixels.data();
		image.mPixelDataLen = static_cast<int>(pixels.size());
		ID3D12Resource* texture = nullptr;
		if (DebugSetting_TerrainGpuMips()) {
			texture = CreateTexture2DFromImageDataWithGpuMips(cmd, &image, outFormat, TextureMipGenerationMode::Linear);
			outGpuMips = texture != nullptr;
		}
		if (!texture) {
			texture = CreateTexture2DFromImageDataWithMips(cmd, &image, outFormat, TextureMipGenerationMode::Linear);
		}
		return texture;
	}

	ID3D12Resource* CreateTerrainOrmTexture(
		ID3D12GraphicsCommandList* cmd,
		const TerrainLayerDesc& layer,
		DXGI_FORMAT& outFormat,
		bool& outLoadedFromFile,
		bool& outProcedural,
		bool& outGpuMips,
		bool requireAuthoredChannels = false) {
		outLoadedFromFile = false;
		outProcedural = false;
		outGpuMips = false;
		ImageData* aoImage = nullptr;
		ImageData* roughnessImage = nullptr;
		ImageData* metallicImage = nullptr;
		const std::string aoPath = layer.aoTexturePath.empty() ? "builtin:ao" : layer.aoTexturePath;
		const std::string roughPath = layer.roughnessTexturePath.empty() ? "builtin:roughness" : layer.roughnessTexturePath;
		const std::string metalPath = layer.metallicTexturePath.empty() ? "builtin:metallic" : layer.metallicTexturePath;
		if (!IsBuiltinTerrainTexturePath(aoPath)) {
			const std::wstring wide = Utf8ToWideString(aoPath);
			aoImage = wide.empty() ? nullptr : LoadImageDataFromFile(wide.c_str());
		}
		if (!IsBuiltinTerrainTexturePath(roughPath)) {
			const std::wstring wide = Utf8ToWideString(roughPath);
			roughnessImage = wide.empty() ? nullptr : LoadImageDataFromFile(wide.c_str());
		}
		if (!IsBuiltinTerrainTexturePath(metalPath)) {
			const std::wstring wide = Utf8ToWideString(metalPath);
			metallicImage = wide.empty() ? nullptr : LoadImageDataFromFile(wide.c_str());
		}
		if (requireAuthoredChannels && (!aoImage || !roughnessImage || (!IsBuiltinTerrainTexturePath(metalPath) && !metallicImage))) {
			FreeImageData(aoImage);
			FreeImageData(roughnessImage);
			FreeImageData(metallicImage);
			return nullptr;
		}
		const ImageData* reference = aoImage ? aoImage : (roughnessImage ? roughnessImage : metallicImage);
		const int width = reference ? reference->mImageWidth : kTerrainProceduralTextureSize;
		const int height = reference ? reference->mImageHeight : kTerrainProceduralTextureSize;
		if (width <= 0 || height <= 0) {
			FreeImageData(aoImage);
			FreeImageData(roughnessImage);
			FreeImageData(metallicImage);
			return nullptr;
		}
		std::vector<BYTE> pixels(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
		const BYTE fallbackAo = 255;
		const BYTE fallbackRoughness = ByteFromFloat(layer.roughness);
		const BYTE fallbackMetallic = ByteFromFloat(layer.metallic);
		for (int y = 0; y < height; ++y) {
			for (int x = 0; x < width; ++x) {
				const size_t offset = (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4u;
				pixels[offset + 0] = SampleImageChannelNearest(aoImage, x, y, width, height, fallbackAo);
				pixels[offset + 1] = SampleImageChannelNearest(roughnessImage, x, y, width, height, fallbackRoughness);
				pixels[offset + 2] = SampleImageChannelNearest(metallicImage, x, y, width, height, fallbackMetallic);
				pixels[offset + 3] = 255;
			}
		}
		outLoadedFromFile = aoImage || roughnessImage || metallicImage;
		outProcedural = !outLoadedFromFile;
		FreeImageData(aoImage);
		FreeImageData(roughnessImage);
		FreeImageData(metallicImage);

		ImageData image = {};
		image.mDXGI_FORMAT = DXGI_FORMAT_R8G8B8A8_UNORM;
		image.mImageWidth = width;
		image.mImageHeight = height;
		image.mBPP = 32;
		image.mBPR = width * 4;
		image.mPixelData = pixels.data();
		image.mPixelDataLen = static_cast<int>(pixels.size());
		ID3D12Resource* texture = nullptr;
		if (DebugSetting_TerrainGpuMips()) {
			texture = CreateTexture2DFromImageDataWithGpuMips(cmd, &image, outFormat, TextureMipGenerationMode::Linear);
			outGpuMips = texture != nullptr;
		}
		if (!texture) {
			texture = CreateTexture2DFromImageDataWithMips(cmd, &image, outFormat, TextureMipGenerationMode::Linear);
		}
		return texture;
	}

	ID3D12RootSignature* CreateTerrainRootSignature(bool deferredLighting = false, bool exactLayerMask = false) {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) {
			return nullptr;
		}
		D3D12_DESCRIPTOR_RANGE textureRange = {};
		textureRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		textureRange.NumDescriptors = deferredLighting ? kTerrainLightingSrvCount : kTerrainShadowSrvIndex;
		textureRange.BaseShaderRegister = 0;
		textureRange.RegisterSpace = 0;
		textureRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_DESCRIPTOR_RANGE shadowRange = {};
		shadowRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		shadowRange.NumDescriptors = 1;
		shadowRange.BaseShaderRegister = kTerrainShadowSrvIndex;
		shadowRange.RegisterSpace = 0;
		shadowRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_DESCRIPTOR_RANGE deferredRange = {};
		deferredRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		deferredRange.NumDescriptors = kTerrainDeferredTargetCount;
		deferredRange.BaseShaderRegister = kTerrainDeferredTextureRegister;
		deferredRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

		D3D12_ROOT_PARAMETER rootParameters[kTerrainDeferredTextureRootSlot + 1] = {};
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
		rootParameters[kTerrainDeferredTextureRootSlot].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[kTerrainDeferredTextureRootSlot].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		rootParameters[kTerrainDeferredTextureRootSlot].DescriptorTable.NumDescriptorRanges = 1;
		rootParameters[kTerrainDeferredTextureRootSlot].DescriptorTable.pDescriptorRanges = &deferredRange;
		if (!deferredLighting && exactLayerMask) {
			auto& mask = rootParameters[kTerrainExactLayerMaskRootSlot];
			mask = {};
			mask.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
			mask.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
			mask.Constants.ShaderRegister = 3;
			mask.Constants.Num32BitValues = 1;
		}

		D3D12_STATIC_SAMPLER_DESC samplers[2] = {};
		samplers[0].Filter = D3D12_FILTER_ANISOTROPIC;
		samplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		samplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		samplers[0].MipLODBias = 0.0f;
		samplers[0].MaxAnisotropy = 8;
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
		samplers[1].MaxAnisotropy = 1;
		samplers[1].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		samplers[1].ShaderRegister = 1;

		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters = (deferredLighting || exactLayerMask) ? _countof(rootParameters) : kTerrainDeferredTextureRootSlot;
		desc.pParameters = rootParameters;
		desc.NumStaticSamplers = _countof(samplers);
		desc.pStaticSamplers = samplers;
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

		ID3DBlob* signature = nullptr;
		ID3DBlob* error = nullptr;
		HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
		if (FAILED(hr)) {
			if (error) {
				printf("[TerrainRenderer] Root signature serialize failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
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
			printf("[TerrainRenderer] Root signature create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(rootSignature,
			GpuResourceCategory::GlobalObject,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			deferredLighting ? "TerrainRenderer.DeferredLightingRoot" : "TerrainRenderer.RootSignature",
			deferredLighting ? L"Terrain Deferred Lighting Root Signature" : L"Terrain Renderer Root Signature");
		return rootSignature;
	}

	enum class TerrainPass { Forward, DeferredGeometry, DeferredLighting };

	ID3D12PipelineState* CreateTerrainPso(ID3D12Device* device, ID3D12RootSignature* rootSignature,
		D3D12_SHADER_BYTECODE vs, D3D12_SHADER_BYTECODE ps, const ForwardRenderTargetLayout& layout,
		TerrainPass pass = TerrainPass::Forward) {
		if (!device || !rootSignature || !vs.pShaderBytecode || !ps.pShaderBytecode) {
			return nullptr;
		}
		D3D12_INPUT_ELEMENT_DESC inputElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(TerrainCookedMesh::Vertex, position), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(TerrainCookedMesh::Vertex, normal), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(TerrainCookedMesh::Vertex, texcoord), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(TerrainCookedMesh::Vertex, layerWeights), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
		};
		D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
		desc.pRootSignature = rootSignature;
		desc.VS = vs;
		desc.PS = ps;
		desc.BlendState = MakeOpaqueBlendDesc();
		desc.SampleMask = UINT_MAX;
		desc.RasterizerState = MakeRasterizerDesc();
		desc.DepthStencilState = MakeDepthStencilDesc();
		desc.InputLayout = { inputElements, _countof(inputElements) };
		desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		layout.ApplyTo(desc);
		if (pass == TerrainPass::DeferredGeometry) {
			desc.NumRenderTargets = kTerrainDeferredTargetCount;
			std::copy(GltfDeferredMaterialBuffers::Formats.begin(), GltfDeferredMaterialBuffers::Formats.end(), desc.RTVFormats);
		} else if (pass == TerrainPass::DeferredLighting) {
			desc.InputLayout = {};
			desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
			desc.DepthStencilState.DepthEnable = FALSE;
			desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
			desc.DepthStencilState.StencilEnable = FALSE;
			desc.DSVFormat = DXGI_FORMAT_UNKNOWN;
		}
		desc.SampleDesc.Count = 1;
		ID3D12PipelineState* pso = nullptr;
		const HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
		if (FAILED(hr)) {
			printf("[TerrainRenderer] PSO create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		return pso;
	}

	ID3D12PipelineState* CreateTerrainDeferredPso(ID3D12RootSignature* rootSignature,
		const ForwardRenderTargetLayout& layout, TerrainPass pass, const wchar_t* pixelShader) {
		const bool lighting = pass == TerrainPass::DeferredLighting;
		const auto* program = GPUProgram::GetVertexOnlyGPUProgram(
			lighting ? L"Res/indirect_ao_apply_vs.hlsl" : L"Res/terrain_vs.hlsl");
		if (!program || !rootSignature) return nullptr;
		const char* entry = lighting ? "DeferredLighting" : "DeferredGeometry";
		ComPtr<ID3DBlob> shader, messages;
		const HRESULT hr = D3DCompileFromFile(pixelShader, nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
			entry, "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
			shader.GetAddressOf(), messages.GetAddressOf());
		if (messages) std::printf("[TerrainRenderer] %s: %s\n", entry, static_cast<const char*>(messages->GetBufferPointer()));
		if (FAILED(hr) || !shader) {
			std::fprintf(stderr, "[TerrainRenderer] %s shader unavailable, retaining forward terrain (hr=0x%08X)\n",
				entry, static_cast<unsigned>(hr));
			return nullptr;
		}
		auto* pso = CreateTerrainPso(GetDirect3DDevice(), rootSignature, program->mVertexShader,
			{shader->GetBufferPointer(), shader->GetBufferSize()}, layout, pass);
		if (pso) RegisterGpuResource(pso, GpuResourceCategory::PipelineState, GpuResourceOwnerKind::FeatureOwned, 0,
			lighting ? "TerrainRenderer.DeferredLighting" : "TerrainRenderer.DeferredGeometry",
			lighting ? L"Terrain Deferred Lighting PSO" : L"Terrain Deferred Geometry PSO");
		return pso;
	}

	void RegisterTerrainPso(ID3D12PipelineState* pso) {
		if (!pso) return;
		RegisterGpuResource(pso,
			GpuResourceCategory::PipelineState,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"TerrainRenderer.PSO",
			L"Terrain Renderer PSO");
	}

	AuthoredTerrainPsoBuild CompileAuthoredTerrainPso(ComPtr<ID3D12Device> device,
		ComPtr<ID3D12RootSignature> root, ForwardRenderTargetLayout layout, const wchar_t* pixelShader,
		TerrainPixelCompileRequest request) {
		const auto compile=[](const wchar_t* path, const char* target, ID3DInclude* include, UINT flags) {
			ComPtr<ID3DBlob> bytecode, error;
			const auto hr=D3DCompileFromFile(path,nullptr,include,"main",target,
				flags,0,bytecode.GetAddressOf(),error.GetAddressOf());
			if (FAILED(hr)) {
				std::fprintf(stderr,"[TerrainRenderer] authored terrain shader %s failed hr=0x%08X: %s\n",
					target,static_cast<unsigned>(hr),error ? static_cast<const char*>(error->GetBufferPointer()) : "no compiler message");
				bytecode.Reset();
			}
			return bytecode;
		};
		std::printf("[TerrainRenderer] authored terrain shader compile begin: %ls\n",pixelShader);
		std::fflush(stdout);
		const auto vs=compile(L"Res/terrain_vs.hlsl","vs_5_0",nullptr,kAuthoredDebugFlags);
		if (!vs) return {};
		const auto buildPixel=[&](UINT flags) {
			const auto start=std::chrono::steady_clock::now();
			const auto ps=compile(pixelShader,"ps_5_0",D3D_COMPILE_STANDARD_FILE_INCLUDE,flags);
			AuthoredTerrainPsoBuild result;
			if (!ps) return result;
			result.pixelFlags=flags;
			result.pixelBytes=ps->GetBufferSize();
			result.pixelMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
			std::puts("[TerrainRenderer] authored terrain driver pipeline begin");
			std::fflush(stdout);
			result.pso.Attach(CreateTerrainPso(device.Get(),root.Get(),{vs->GetBufferPointer(),vs->GetBufferSize()},
				{ps->GetBufferPointer(),ps->GetBufferSize()},layout));
			return result;
		};
		if (request==TerrainPixelCompileRequest::Optimized) {
			auto candidate=buildPixel(kAuthoredOptimizedPixelFlags);
			if (candidate.pso) return candidate;
			std::puts("[IsekaiTerrainPixelCompileFallback] reason=optimized_shader_or_pso");
		}
		return buildPixel(kAuthoredDebugFlags);
	}

	ID3D12RootSignature* CreateTerrainShadowRootSignature() {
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
				printf("[TerrainRenderer] Shadow root signature serialize failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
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
			printf("[TerrainRenderer] Shadow root signature create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(rootSignature,
			GpuResourceCategory::GlobalObject,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"TerrainRenderer.ShadowRootSignature",
			L"Terrain Renderer Shadow Root Signature");
		return rootSignature;
	}

	ID3D12PipelineState* CreateTerrainShadowPso(
		ID3D12RootSignature* rootSignature,
		GPUProgram* program,
		DXGI_FORMAT depthFormat,
		int depthBias,
		float slopeScaledDepthBias) {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device || !rootSignature || !program) {
			return nullptr;
		}
		D3D12_INPUT_ELEMENT_DESC inputElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(TerrainCookedMesh::Vertex, position), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(TerrainCookedMesh::Vertex, normal), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(TerrainCookedMesh::Vertex, texcoord), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(TerrainCookedMesh::Vertex, layerWeights), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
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
		desc.InputLayout = { inputElements, _countof(inputElements) };
		desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		desc.NumRenderTargets = 0;
		desc.DSVFormat = depthFormat == DXGI_FORMAT_UNKNOWN ? DXGI_FORMAT_D32_FLOAT : depthFormat;
		desc.SampleDesc.Count = 1;
		ID3D12PipelineState* pso = nullptr;
		const HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
		if (FAILED(hr)) {
			printf("[TerrainRenderer] Shadow PSO create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(pso,
			GpuResourceCategory::PipelineState,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"TerrainRenderer.ShadowPSO",
			L"Terrain Renderer Shadow PSO");
		return pso;
	}
}

bool TerrainRenderer::Init(ID3D12GraphicsCommandList* cmd, const TerrainRendererLightingResources& lightingResources, const wchar_t* assetPath,
	const TerrainAsset* pinnedWalkable, DirectX::XMFLOAT2 walkableCenterXZ, uint32_t walkableSplitColumn,
	TerrainVertexRoadDetail vertexRoadDetail, PinnedMaterials pinnedMaterials, bool deferAuthoredPbrUploads, bool allowMistbankForwardExperiments) {
	if (deferAuthoredPbrUploads && (mRootSignature || !pinnedWalkable || pinnedMaterials == PinnedMaterials::VertexLayers)) return false;
	if (mRootSignature) {
		mLightingResources = lightingResources;
		if (!mShadowRootSignature) {
			mShadowRootSignature = CreateTerrainShadowRootSignature();
		}
		ReleaseMaterialDescriptorHeaps();
		ReleaseDeferredLightingHeap();
		EnsureIblDescriptorHeap();
		return IsReady();
	}
	mLightingResources = lightingResources;
	const bool mistbankForward = allowMistbankForwardExperiments && pinnedWalkable &&
		pinnedMaterials == PinnedMaterials::AuthoredPbrStochasticPasture && !TerrainEnvironmentFlag(L"DX12_DEFERRED_TERRAIN", false);
	mReportMistbankShadowFilter = mistbankForward && TerrainEnvironmentFlag(L"DX12_ISEKAI_MISTBANK_STREET_COMPARISON", false);
	mExactLayerMask = mistbankForward && TerrainEnvironmentFlag(L"DX12_ISEKAI_TERRAIN_EXACT_LAYER_MASK", false);
	mStaticViewCull = mistbankForward && TerrainEnvironmentFlag(L"DX12_ISEKAI_TERRAIN_STATIC_VIEW_CULL", false);
	if (mistbankForward && !mExactLayerMask && TerrainEnvironmentFlag(L"DX12_ISEKAI_TERRAIN_SOFT_SHADOW_GATHER", false)) {
		auto* device = GetDirect3DDevice();
		D3D12_FEATURE_DATA_FORMAT_SUPPORT support{DXGI_FORMAT_R32_FLOAT};
		mSoftShadowGather = device && SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support))) &&
			(support.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_GATHER);
		if (!mSoftShadowGather) DisableSoftShadowGather("r32_float_shader_gather");
	}
	mRootSignature = CreateTerrainRootSignature(false, mExactLayerMask);
	if (!mRootSignature && mExactLayerMask) {
		DisableExactLayerMask("root_signature");
		mRootSignature = CreateTerrainRootSignature();
	}
	mShadowRootSignature = CreateTerrainShadowRootSignature();
	mShadowObjectConstantBuffer = GenConstantBuffer(
		256,
		GpuResourceOwnerKind::FeatureOwned,
		"TerrainRenderer.ShadowObjectCB",
		L"Terrain Renderer Shadow Object Constant Buffer");
	if (!mRootSignature || !mShadowRootSignature || !mShadowObjectConstantBuffer || !cmd) {
		return false;
	}
	// The terrain mesh already uses world coordinates. Every shadow pass uses this same object matrix.
	const TerrainShadowObjectConstants shadowConstants{IdentityMatrix()};
	const D3D12_RANGE noReads{0, 0};
	void* mapped = nullptr;
	if (FAILED(mShadowObjectConstantBuffer->Map(0, &noReads, &mapped)) || !mapped) return false;
	std::memcpy(mapped, &shadowConstants, sizeof(shadowConstants));
	const D3D12_RANGE written{0, sizeof(shadowConstants)};
	mShadowObjectConstantBuffer->Unmap(0, &written);
	mPinnedWalkable = pinnedWalkable != nullptr;
	mPinnedMaterials = mPinnedWalkable ? pinnedMaterials : PinnedMaterials::VertexLayers;
	mWalkableCenterXZ = walkableCenterXZ;
	mWalkableSplitColumn = mPinnedWalkable ? walkableSplitColumn : 0u;
	mVertexRoadDetail = mPinnedWalkable ? vertexRoadDetail : TerrainVertexRoadDetail{};
	if (deferAuthoredPbrUploads) {
		mPreparationTexture = 0;
		mPreparingAuthoredPbr = PrepareAssetMesh(*pinnedWalkable);
		return mPreparingAuthoredPbr;
	}
	return pinnedWalkable ? UpdateAsset(cmd, *pinnedWalkable) :
		LoadOrCreate(cmd, assetPath && assetPath[0] != 0 ? assetPath : L"Res/Terrain/Default.dxterrain");
}

bool TerrainRenderer::LoadOrCreate(ID3D12GraphicsCommandList* cmd, const wchar_t* assetPath) {
	if (!cmd) {
		return false;
	}
	LoadOrCreateTerrainAsset(assetPath, mAsset);
	return UpdateAsset(cmd, mAsset);
}

bool TerrainRenderer::UpdateAsset(ID3D12GraphicsCommandList* cmd, const TerrainAsset& asset) {
	if (!cmd || mPreparingAuthoredPbr || !PrepareAssetMesh(asset)) {
		return false;
	}
	bool layerTexturesChanged = false;
	if ((!mPinnedWalkable || UsesAuthoredPbr()) && !EnsureLayerTextures(cmd, layerTexturesChanged)) {
		return false;
	}
	if (layerTexturesChanged) {
		ReleaseMaterialDescriptorHeaps();
	}
	return FinishAssetUpload(cmd);
}

bool TerrainRenderer::PrepareAssetMesh(const TerrainAsset& asset) {
	mAsset = asset;
	if (mPinnedWalkable) mLastStats.asset = {};
	mCookedMesh = BuildTerrainCookedMesh(mAsset);
	if (mWalkableSplitColumn && (mCookedMesh.width < 3 || mWalkableSplitColumn >= mCookedMesh.width - 1)) {
		return false;
	}
	if (mPinnedWalkable) {
		// Bake into world coordinates before chunk/frustum construction. The
		// shadow pass uses the exact same vertex buffer and chunk bounds.
		for (auto& v : mCookedMesh.vertices) {
			v.position.x += mWalkableCenterXZ.x;
			v.position.z += mWalkableCenterXZ.y;
		}
		// The walking heightfield's two planes share the (00,11) diagonal.
		if (!mAsset.cookSettings.renderMatchesCollision) {
			for (size_t i = 0; i + 5 < mCookedMesh.indices.size(); i += 6) {
				auto* p = mCookedMesh.indices.data() + i;
				const auto i0=p[0], i2=p[1], i1=p[2], i3=p[5];
				p[0]=i0;p[1]=i2;p[2]=i3;p[3]=i0;p[4]=i3;p[5]=i1;
			}
		}
	}
	BuildChunksAndIndices();
	ReleaseMesh();
	return true;
}

bool TerrainRenderer::FinishAssetUpload(ID3D12GraphicsCommandList* cmd) {
	if (!EnsureIblDescriptorHeap()) {
		return false;
	}
	const bool uploaded = UploadCookedMesh(cmd);
	FillBaseStats(uploaded && IsReady());
	return uploaded;
}

TerrainRenderer::PreparationStep TerrainRenderer::AdvanceAuthoredPbrUploads(ID3D12GraphicsCommandList* cmd) {
	if (!cmd || !mPreparingAuthoredPbr) return PreparationStep::Failed;
	while (mPreparationTexture < kTerrainLayerCount*kTerrainLayerTextureSlotCount) {
		const auto index = mPreparationTexture++;
		const auto slot = index % kTerrainLayerTextureSlotCount;
		if (!UsesLayerTexture(slot)) continue;
		bool changed = false; // The fresh staged renderer has no descriptor heap to invalidate.
		if (EnsureLayerTexture(cmd, index/kTerrainLayerTextureSlotCount, slot, changed)) return PreparationStep::Pending;
		mPreparingAuthoredPbr = false;
		return PreparationStep::Failed;
	}
	mPreparingAuthoredPbr = false;
	return FinishAssetUpload(cmd) ? PreparationStep::Ready : PreparationStep::Failed;
}

TerrainRenderer::PreparationStep TerrainRenderer::AdvanceAuthoredPbrForwardPipeline(const ForwardRenderTargetLayout& layout) {
	if (!UsesAuthoredPbr() || !mRootSignature || (layout.count!=1 && layout.count!=2)) return PreparationStep::Failed;
	if (mPipelineState && mPsoTargetLayout==layout) return PreparationStep::Ready;
	const auto* pixelShader=AuthoredPbrPixelShader();
	const auto pixelRequest=GetTerrainPixelCompileRequest(mReportMistbankShadowFilter&&!mStaticViewCull,pixelShader);
	auto& job=gAuthoredTerrainPsoJob;
	if (job.result.valid()) {
		if (job.result.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return PreparationStep::Pending;
		const bool current=job.owner==this && job.layout==layout && job.pixelRequest==pixelRequest &&
			job.shader && std::wstring_view(job.shader)==pixelShader;
		job.owner=nullptr;
		auto built=job.result.get();
		if (current) {
			if (built.pso) {
				ReleasePipelineState();
				mPipelineState=built.pso.Detach();
				mPsoTargetLayout=layout;
				RegisterTerrainPso(mPipelineState);
				ReportTerrainPixelCompile(pixelRequest,built,"staged",pixelShader);
				if (mSoftShadowGather) std::puts("[IsekaiTerrainSoftShadowGather] active=1 pso=staged mode=soft_sun");
				return PreparationStep::Ready;
			}
			// The ordinary authored shader also fits this root signature.
			if (mExactLayerMask) DisableExactLayerMask("staged_forward_pipeline");
			else if (mSoftShadowGather) DisableSoftShadowGather("staged_forward_pipeline");
			else return PreparationStep::Failed;
		}
	}
	ComPtr<ID3D12Device> device(GetDirect3DDevice());
	if (!device) return PreparationStep::Failed;
	job.layout=layout;
	job.owner=this;
	job.pixelRequest=GetTerrainPixelCompileRequest(mReportMistbankShadowFilter&&!mStaticViewCull,AuthoredPbrPixelShader());
	job.shader=AuthoredPbrPixelShader();
	job.result=std::async(std::launch::async,CompileAuthoredTerrainPso,device,ComPtr<ID3D12RootSignature>(mRootSignature),layout,
		job.shader,job.pixelRequest);
	return PreparationStep::Pending;
}

bool TerrainRenderer::UpdateAssetSourceOnly(const TerrainAsset& asset) {
	mAsset = asset;
	if (mPinnedWalkable) mLastStats.asset = {};
	FillBaseStats(IsReady());
	return IsReady();
}

bool TerrainRenderer::IsReady() const {
	return mRootSignature && mShadowObjectConstantBuffer && mVertexBuffer && mIndexBuffer && mIblSrvHeap;
}

bool TerrainRenderer::UploadCookedMesh(ID3D12GraphicsCommandList* cmd) {
	if (!cmd || mCookedMesh.vertices.empty() || mChunkIndices.empty()) {
		return false;
	}
	const size_t vertexBytes = mCookedMesh.vertices.size() * sizeof(TerrainCookedMesh::Vertex);
	const size_t indexBytes = mChunkIndices.size() * sizeof(uint32_t);
	if (vertexBytes > static_cast<size_t>((std::numeric_limits<int>::max)()) ||
		indexBytes > static_cast<size_t>((std::numeric_limits<int>::max)())) {
		printf("[TerrainRenderer] Cooked mesh too large vertices=%zu indices=%zu\n",
			mCookedMesh.vertices.size(),
			mChunkIndices.size());
		return false;
	}
	mVertexBuffer = GenBufferObject(cmd, const_cast<TerrainCookedMesh::Vertex*>(mCookedMesh.vertices.data()), static_cast<int>(vertexBytes), D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
	mIndexBuffer = GenBufferObject(cmd, mChunkIndices.data(), static_cast<int>(indexBytes), D3D12_RESOURCE_STATE_INDEX_BUFFER);
	if (!mVertexBuffer || !mIndexBuffer) {
		printf("[TerrainRenderer] Cooked mesh upload failed.\n");
		DeferredReleaseAndNull(mVertexBuffer, "TerrainRenderer.VertexUploadFailed");
		DeferredReleaseAndNull(mIndexBuffer, "TerrainRenderer.IndexUploadFailed");
		return false;
	}
	mVertexView.BufferLocation = mVertexBuffer->GetGPUVirtualAddress();
	mVertexView.SizeInBytes = static_cast<UINT>(vertexBytes);
	mVertexView.StrideInBytes = sizeof(TerrainCookedMesh::Vertex);
	mIndexView.BufferLocation = mIndexBuffer->GetGPUVirtualAddress();
	mIndexView.SizeInBytes = static_cast<UINT>(indexBytes);
	mIndexView.Format = DXGI_FORMAT_R32_UINT;
	return true;
}

void TerrainRenderer::BuildChunksAndIndices() {
	mChunks.clear();
	mChunkIndices.clear();
	mChunkDebugInfo.clear();
	mExactWholeShadowLod0Indices = 0;
	if (mCookedMesh.width < 2 || mCookedMesh.height < 2 || mCookedMesh.vertices.empty()) {
		return;
	}
	const uint32_t cellsX = mCookedMesh.width - 1;
	const uint32_t cellsZ = mCookedMesh.height - 1;
	const bool collisionFacets = mPinnedWalkable || mAsset.cookSettings.renderMatchesCollision;
	for (uint32_t z0 = 0; z0 < cellsZ; z0 += kTerrainChunkCellSize) {
		const uint32_t z1 = (std::min)(z0 + kTerrainChunkCellSize, cellsZ);
		for (uint32_t x0 = 0; x0 < cellsX;) {
			// Retain all original chunk boundaries; insert only the shared
			// vertex column. West/east chunks share vertices, never triangles.
			uint32_t x1 = (std::min)((x0 / kTerrainChunkCellSize + 1) * kTerrainChunkCellSize, cellsX);
			if (x0 < mWalkableSplitColumn && x1 > mWalkableSplitColumn) {
				x1 = mWalkableSplitColumn;
			}
			TerrainChunk chunk = {};
			chunk.highX = mWalkableSplitColumn != 0 && x0 >= mWalkableSplitColumn;
			uint32_t layerMask = 0;
			XMFLOAT3 minP = { (std::numeric_limits<float>::max)(), (std::numeric_limits<float>::max)(), (std::numeric_limits<float>::max)() };
			XMFLOAT3 maxP = { -(std::numeric_limits<float>::max)(), -(std::numeric_limits<float>::max)(), -(std::numeric_limits<float>::max)() };
			for (uint32_t z = z0; z <= z1; ++z) {
				for (uint32_t x = x0; x <= x1; ++x) {
					const size_t vertexIndex = static_cast<size_t>(z) * mCookedMesh.width + x;
					if (vertexIndex >= mCookedMesh.vertices.size()) {
						layerMask = kTerrainAllLayerMask;
						continue;
					}
					const auto& vertex = mCookedMesh.vertices[vertexIndex];
					const XMFLOAT3& p = vertex.position;
					if (mExactLayerMask && layerMask != kTerrainAllLayerMask) {
						// Include every vertex of the chunk, including shared edges. Only
						// an uninterpolated all-zero channel for every vertex may be skipped.
						const auto& w = vertex.layerWeights;
						const float weights[] = {w.x, w.y, w.z, w.w};
						for (uint32_t i = 0; i < kTerrainLayerCount; ++i) {
							if (!std::isfinite(weights[i]) || weights[i] < 0.0f) {
								layerMask = kTerrainAllLayerMask;
								break;
							}
							if (weights[i] != 0.0f) layerMask |= 1u << i;
						}
					}
					minP.x = (std::min)(minP.x, p.x);
					minP.y = (std::min)(minP.y, p.y);
					minP.z = (std::min)(minP.z, p.z);
					maxP.x = (std::max)(maxP.x, p.x);
					maxP.y = (std::max)(maxP.y, p.y);
					maxP.z = (std::max)(maxP.z, p.z);
				}
			}
			chunk.exactLayerMask = static_cast<uint8_t>(layerMask ? layerMask : kTerrainAllLayerMask);
			chunk.center = {
				(minP.x + maxP.x) * 0.5f,
				(minP.y + maxP.y) * 0.5f,
				(minP.z + maxP.z) * 0.5f
			};
			chunk.halfExtents = {
				(std::max)(0.05f, (maxP.x - minP.x) * 0.5f),
				(std::max)(0.05f, (maxP.y - minP.y) * 0.5f + 0.15f),
				(std::max)(0.05f, (maxP.z - minP.z) * 0.5f)
			};
			for (uint32_t lod = 0; lod < (collisionFacets ? 1u : kTerrainLodCount); ++lod) {
				const uint32_t step = 1u << lod;
				chunk.lod[lod].startIndex = static_cast<uint32_t>(mChunkIndices.size());
				for (uint32_t z = z0; z < z1; z += step) {
					const uint32_t nextZ = (std::min)(z + step, z1);
					if (nextZ == z) {
						continue;
					}
					for (uint32_t x = x0; x < x1; x += step) {
						const uint32_t nextX = (std::min)(x + step, x1);
						if (nextX == x) {
							continue;
						}
						const uint32_t i0 = z * mCookedMesh.width + x;
						const uint32_t i1 = z * mCookedMesh.width + nextX;
						const uint32_t i2 = nextZ * mCookedMesh.width + x;
						const uint32_t i3 = nextZ * mCookedMesh.width + nextX;
						mChunkIndices.push_back(i0);
						mChunkIndices.push_back(i2);
						mChunkIndices.push_back(collisionFacets ? i3 : i1);
						mChunkIndices.push_back(collisionFacets ? i0 : i1);
						mChunkIndices.push_back(collisionFacets ? i3 : i2);
						mChunkIndices.push_back(collisionFacets ? i1 : i3);
					}
				}
				chunk.lod[lod].indexCount = static_cast<uint32_t>(mChunkIndices.size()) - chunk.lod[lod].startIndex;
			}
			mChunks.push_back(chunk);
			x0 = x1;
		}
	}
	if (collisionFacets) {
		// Only accept the complete original LOD0 index sequence. Never stitch
		// around a skipped chunk or include a byte from a different LOD.
		TerrainShadowIndexRun::FullLod0 run;
		for (const auto& chunk : mChunks) {
			if (!run.Append(chunk.lod[0].startIndex, chunk.lod[0].indexCount)) break;
		}
		mExactWholeShadowLod0Indices = run.Count(mChunkIndices.size());
	}
}

void TerrainRenderer::FillBaseStats(bool ready) {
	const auto lastCook = mLastStats.asset;
	mLastStats = {};
	mLastStats.enabled = true;
	mLastStats.ready = ready;
	mLastStats.loadedFromFile = mAsset.loadedFromFile;
	mLastStats.vertexCount = mCookedMesh.vertices.size();
	mLastStats.indexCount = mChunkIndices.size();
	mLastStats.vertexBufferBytes = mCookedMesh.vertices.size() * sizeof(TerrainCookedMesh::Vertex);
	mLastStats.indexBufferBytes = mChunkIndices.size() * sizeof(uint32_t);
	mLastStats.chunkCount = mChunks.size();
	mLastStats.chunkIndexCount = mChunkIndices.size();
	mLastStats.chunkCullingEnabled = DebugSetting_TerrainChunkCulling();
	mLastStats.lodEnabled = !mPinnedWalkable && !mAsset.cookSettings.renderMatchesCollision && DebugSetting_TerrainLod();
	mLastStats.layerTexturesEnabled = UsesAuthoredPbr() || (!mPinnedWalkable && DebugSetting_TerrainTextures());
	mLastStats.gpuMipsEnabled = DebugSetting_TerrainGpuMips();
	for (uint32_t layer = 0; layer < kTerrainLayerCount; ++layer) {
		for (uint32_t slot = 0; slot < kTerrainLayerTextureSlotCount; ++slot) {
			const TerrainLayerTexture& texture = mLayerTextures[layer][slot];
			if (!texture.resource) {
				continue;
			}
			++mLastStats.layerTextureCount;
			mLastStats.layerTextureGpuBytes += texture.bytes;
			if (texture.loadedFromFile) {
				++mLastStats.layerTextureLoadedCount;
			}
			if (texture.procedural) {
				++mLastStats.layerTextureProceduralCount;
			}
			if (texture.gpuMips) {
				++mLastStats.layerTextureGpuMipCount;
			}
		}
	}
	mLastStats.asset = mPinnedWalkable && lastCook.valid ? lastCook : BuildTerrainAssetStats(mAsset, mCookedMesh);
	for (int i = 0; i < 4; ++i) {
		mLastStats.layers[i] = mAsset.layers[i];
	}
}

bool TerrainRenderer::EnsureLayerTextures(ID3D12GraphicsCommandList* cmd, bool& outChanged) {
	outChanged = false;
	if (!cmd) {
		return false;
	}
	for (uint32_t layerIndex = 0; layerIndex < kTerrainLayerCount; ++layerIndex) {
		for (uint32_t slot = 0; slot < kTerrainLayerTextureSlotCount; ++slot) {
			if (UsesLayerTexture(slot) && !EnsureLayerTexture(cmd, layerIndex, slot, outChanged)) return false;
		}
	}
	return true;
}

bool TerrainRenderer::EnsureLayerTexture(ID3D12GraphicsCommandList* cmd, uint32_t layerIndex, uint32_t slot, bool& outChanged) {
	const TerrainLayerDesc& layer = mAsset.layers[layerIndex];
	std::string sourcePath;
	if (slot == LayerTextureBaseColor) {
		sourcePath = ResolveBaseColorSourcePath(layer, layerIndex);
	}
	else if (slot == LayerTextureNormal) {
		sourcePath = ResolveNormalSourcePath(layer);
	}
	else if (slot == LayerTextureOrm) {
		sourcePath = ResolveOrmSourceKey(layer);
	}
	else {
		sourcePath = ResolveHeightSourcePath(layer);
	}
	TerrainLayerTexture& record = mLayerTextures[layerIndex][slot];
	if (record.resource && record.sourcePath == sourcePath) {
		return true;
	}
	DeferredReleaseAndNull(record.resource, "TerrainRenderer.LayerTexture");
	record = {};
	record.sourcePath = sourcePath;

	DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
	ID3D12Resource* texture = nullptr;
	bool loadedFromFile = false;
	bool procedural = false;
	bool gpuMips = false;
	if (slot == LayerTextureBaseColor) {
		if (!IsBuiltinTerrainTexturePath(sourcePath)) {
			texture = CreateTerrainTextureFromFileWithMips(cmd, sourcePath, TextureMipGenerationMode::SrgbColor, format, gpuMips, UsesAuthoredPbr());
			loadedFromFile = texture != nullptr;
			if (!texture && !UsesAuthoredPbr()) {
				printf("[TerrainRenderer] Layer base texture '%s' failed, using procedural fallback.\n", sourcePath.c_str());
			}
		}
		if (!texture && !UsesAuthoredPbr()) {
			texture = CreateProceduralTerrainLayerTexture(cmd, layerIndex, format, gpuMips);
			procedural = texture != nullptr;
		}
	}
	else if (slot == LayerTextureNormal) {
		if (!IsBuiltinTerrainTexturePath(sourcePath)) {
			texture = CreateTerrainTextureFromFileWithMips(cmd, sourcePath, TextureMipGenerationMode::NormalMap, format, gpuMips, UsesAuthoredPbr());
			loadedFromFile = texture != nullptr;
			if (!texture && !UsesAuthoredPbr()) {
				printf("[TerrainRenderer] Layer normal texture '%s' failed, using flat fallback.\n", sourcePath.c_str());
			}
		}
		if (!texture && !UsesAuthoredPbr()) {
			texture = CreateProceduralTerrainNormalTexture(cmd, format, gpuMips);
			procedural = texture != nullptr;
		}
	}
	else if (slot == LayerTextureOrm) {
		texture = CreateTerrainOrmTexture(cmd, layer, format, loadedFromFile, procedural, gpuMips, UsesAuthoredPbr());
	}
	else {
		if (!IsBuiltinTerrainTexturePath(sourcePath)) {
			texture = CreateTerrainTextureFromFileWithMips(cmd, sourcePath, TextureMipGenerationMode::Linear, format, gpuMips);
			loadedFromFile = texture != nullptr;
			if (!texture) {
				printf("[TerrainRenderer] Layer height texture '%s' failed, using procedural fallback.\n", sourcePath.c_str());
			}
		}
		if (!texture) {
			texture = CreateProceduralTerrainHeightTexture(cmd, layerIndex, sourcePath, format, gpuMips);
			procedural = texture != nullptr;
		}
	}
	if (!texture) {
		printf("[TerrainRenderer] Failed to create terrain layer texture layer=%u slot=%u authored=%d source=%s.\n",
			layerIndex, slot, UsesAuthoredPbr() ? 1 : 0, sourcePath.c_str());
		return false;
	}
	record.resource = texture;
	record.format = format;
	record.bytes = EstimateTextureBytes(texture);
	record.loadedFromFile = loadedFromFile;
	record.procedural = procedural;
	record.gpuMips = gpuMips;
	outChanged = true;
	return true;
}

bool TerrainRenderer::EnsureIblDescriptorHeap() {
	if (!mIblSrvHeap) mIblSrvHeap = CreateIblDescriptorHeap(nullptr);
	return mIblSrvHeap != nullptr;
}

ID3D12DescriptorHeap* TerrainRenderer::CreateIblDescriptorHeap(ID3D12Resource* shadowMap) const {
	if (!mLightingResources.diffuseIrradianceCubeMap ||
		!mLightingResources.prefilteredColorCubeMap ||
		!mLightingResources.brdfLut ||
		!GetDirect3DDevice()) {
		return nullptr;
	}
	for (uint32_t layer = 0; layer < kTerrainLayerCount; ++layer) {
		for (uint32_t slot = 0; slot < kTerrainLayerTextureSlotCount; ++slot) {
			if (UsesLayerTexture(slot) && !mLayerTextures[layer][slot].resource) {
				return nullptr;
			}
		}
	}
	auto* heap = CreateDescriptorHeap(
		kTerrainSrvCount,
		D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
		GpuResourceOwnerKind::FeatureOwned,
		"TerrainRenderer.SrvHeap",
		L"Terrain Renderer SRV Heap");
	if (!heap) {
		return nullptr;
	}
	WriteTextureCubeSrv(mLightingResources.diffuseIrradianceCubeMap, OffsetDescriptorHandle(heap, 0));
	WriteTextureCubeSrv(mLightingResources.prefilteredColorCubeMap, OffsetDescriptorHandle(heap, 1));
	WriteTexture2DSrv(mLightingResources.brdfLut, OffsetDescriptorHandle(heap, 2));
	for (uint32_t slot = 0; slot < kTerrainLayerTextureSlotCount; ++slot) {
		for (uint32_t layer = 0; layer < kTerrainLayerCount; ++layer) {
			const uint32_t descriptorIndex = kTerrainLightingSrvCount + slot * kTerrainLayerCount + layer;
			if (!UsesLayerTexture(slot)) {
				// The shader's texture branch is disabled. Bind a typed null SRV
				// instead of loading/generating sixteen unused photoreal maps.
				D3D12_SHADER_RESOURCE_VIEW_DESC s{};
				s.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
				s.Format = DXGI_FORMAT_R8G8B8A8_UNORM; s.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; s.Texture2D.MipLevels = 1;
				GetDirect3DDevice()->CreateShaderResourceView(nullptr,&s,OffsetDescriptorHandle(heap, descriptorIndex));
			} else WriteTexture2DSrv(mLayerTextures[layer][slot].resource, OffsetDescriptorHandle(heap, descriptorIndex));
		}
	}
	WriteShadowMapSrv(shadowMap, OffsetDescriptorHandle(heap, kTerrainShadowSrvIndex));
	return heap;
}

ID3D12DescriptorHeap* TerrainRenderer::GetForwardDescriptorHeap(ID3D12Resource* shadowMap) {
	if (!shadowMap) return mIblSrvHeap;
	if (mForwardShadowSrvHeap && mForwardShadowMap.Get() == shadowMap) return mForwardShadowSrvHeap;
	// A recorded draw retains its table until its graphics fence retires.
	auto* heap = CreateIblDescriptorHeap(shadowMap);
	if (!heap) {
		std::printf("[TerrainRenderer] Forward material descriptors unavailable for current shadow map.\n");
		return nullptr;
	}
	DeferredReleaseAndNull(mForwardShadowSrvHeap, "TerrainRenderer.ForwardShadowSrvHeap");
	mForwardShadowSrvHeap = heap;
	mForwardShadowMap = shadowMap;
	return heap;
}

void TerrainRenderer::DisableExactLayerMask(const char* reason) {
	mExactLayerMask = false;
	std::printf("[IsekaiTerrainExactLayerMask] active=0 fallback=%s\n", reason);
}

void TerrainRenderer::DisableSoftShadowGather(const char* reason) {
	mSoftShadowGather = false;
	std::printf("[IsekaiTerrainSoftShadowGather] active=0 fallback=%s\n", reason);
}

const wchar_t* TerrainRenderer::MaterialPixelShader() const {
	if (UsesAuthoredPbr()) return AuthoredPbrPixelShader();
	if (mPinnedWalkable) return mVertexRoadDetail.townGround
		? L"Res/terrain_greenfall_ground_ps.hlsl" : L"Res/terrain_vertex_layers_ps.hlsl";
	return L"Res/terrain_ps.hlsl";
}

bool TerrainRenderer::EnsurePipelineState(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat, DXGI_FORMAT indirectFormat) {
	const ForwardRenderTargetLayout layout = ForwardRenderTargetLayout::Make(colorFormat, depthFormat, indirectFormat);
	if (mPipelineState && mPsoTargetLayout == layout) {
		return true;
	}
	ReleasePipelineState();
	const auto build = [&]() -> ID3D12PipelineState* {
		GPUProgram* program = GPUProgram::GetGPUProgram(L"Res/terrain_vs.hlsl", MaterialPixelShader());
		return program ? CreateTerrainPso(GetDirect3DDevice(), mRootSignature, program->mVertexShader, program->mFragmentShader, layout) : nullptr;
	};
	mPipelineState = build();
	if (!mPipelineState && mExactLayerMask) {
		DisableExactLayerMask("forward_pipeline");
		mPipelineState = build();
	}
	if (!mPipelineState && mSoftShadowGather) {
		DisableSoftShadowGather("forward_pipeline");
		mPipelineState = build();
	}
	RegisterTerrainPso(mPipelineState);
	if (mPipelineState) {
		const auto* shader=MaterialPixelShader();
		const auto mode=GetTerrainPixelCompileRequest(mReportMistbankShadowFilter&&!mStaticViewCull,shader);
		AuthoredTerrainPsoBuild rebind;
		rebind.pixelFlags=kAuthoredDebugFlags;
		ReportTerrainPixelCompile(mode,rebind,"forward",shader); // Explicitly not a staged bytecode witness.
	}
	if (mPipelineState && mSoftShadowGather) std::puts("[IsekaiTerrainSoftShadowGather] active=1 pso=forward mode=soft_sun");
	mPsoTargetLayout = layout;
	return mPipelineState != nullptr;
}

bool TerrainRenderer::PrepareDeferred(const RenderFrameContext& ctx) {
	if (!IsReady() || ctx.colorFormat == DXGI_FORMAT_UNKNOWN || ctx.depthFormat == DXGI_FORMAT_UNKNOWN) return false;
	const auto layout = ForwardRenderTargetLayout::Make(ctx.colorFormat, ctx.depthFormat, ctx.indirectFormat);
	if (mDeferredAttempted && mDeferredLayout == layout) return mDeferredGeometryPso && mDeferredLightingPso;
	ReleaseDeferredPipelineStates();
	mDeferredAttempted = true;
	mDeferredLayout = layout;
	if (!mDeferredLightingRoot) mDeferredLightingRoot = CreateTerrainRootSignature(true);
	if (!mDeferredLightingRoot) return false;
	mDeferredGeometryPso = CreateTerrainDeferredPso(mRootSignature, layout, TerrainPass::DeferredGeometry, MaterialPixelShader());
	if (mDeferredGeometryPso)
		mDeferredLightingPso = CreateTerrainDeferredPso(mDeferredLightingRoot, layout, TerrainPass::DeferredLighting,
			L"Res/terrain_ps.hlsl");
	return mDeferredGeometryPso && mDeferredLightingPso;
}

bool TerrainRenderer::EnsureDeferredLightingHeap(const RenderFrameContext& ctx,
	const std::array<ID3D12Resource*, 5>& textures) {
	if (!textures.front()) return false;
	const auto extent = textures.front()->GetDesc();
	for (size_t i = 0; i < textures.size(); ++i) {
		if (!textures[i]) return false;
		const auto desc = textures[i]->GetDesc();
		if (desc.Format != GltfDeferredMaterialBuffers::Formats[i] || desc.Width != extent.Width ||
			desc.Height != extent.Height || desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
			desc.DepthOrArraySize != 1 || desc.SampleDesc.Count != 1) return false;
	}
	auto* shadowMap = ctx.shadowsEnabled ? ctx.shadowMap : nullptr;
	if (mDeferredLightingSrvHeap && mDeferredTextures == textures && mDeferredShadowMap == shadowMap) return true;
	if (!mLightingResources.diffuseIrradianceCubeMap || !mLightingResources.prefilteredColorCubeMap ||
		!mLightingResources.brdfLut) return false;
	auto* heap = CreateDescriptorHeap(kTerrainDeferredTextureStart + kTerrainDeferredTargetCount,
		D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, GpuResourceOwnerKind::FeatureOwned,
		"TerrainRenderer.DeferredLightingSRVs", L"Terrain deferred lighting SRVs");
	if (!heap) return false;
	WriteTextureCubeSrv(mLightingResources.diffuseIrradianceCubeMap, OffsetDescriptorHandle(heap, 0));
	WriteTextureCubeSrv(mLightingResources.prefilteredColorCubeMap, OffsetDescriptorHandle(heap, 1));
	WriteTexture2DSrv(mLightingResources.brdfLut, OffsetDescriptorHandle(heap, 2));
	WriteShadowMapSrv(shadowMap, OffsetDescriptorHandle(heap, kTerrainLightingSrvCount));
	for (uint32_t i = 0; i < kTerrainDeferredTargetCount; ++i)
		WriteTexture2DSrv(textures[i], OffsetDescriptorHandle(heap, kTerrainDeferredTextureStart + i));
	ReleaseDeferredLightingHeap();
	mDeferredLightingSrvHeap = heap;
	mDeferredTextures = textures;
	mDeferredShadowMap = shadowMap;
	return true;
}

bool TerrainRenderer::EnsureShadowPipelineState(DXGI_FORMAT depthFormat, int depthBias, float slopeScaledDepthBias) {
	if (mShadowPipelineState &&
		mShadowPsoDepthFormat == depthFormat &&
		mShadowDepthBias == depthBias &&
		std::fabs(mShadowSlopeScaledDepthBias - slopeScaledDepthBias) < 0.0001f) {
		return true;
	}
	ReleaseShadowPipelineState();
	if (!mShadowRootSignature) {
		mShadowRootSignature = CreateTerrainShadowRootSignature();
	}
	GPUProgram* program = GPUProgram::GetVertexOnlyGPUProgram(L"Res/shadow_depth_vs.hlsl");
	if (!program || !mShadowRootSignature) {
		return false;
	}
	mShadowPipelineState = CreateTerrainShadowPso(mShadowRootSignature, program, depthFormat, depthBias, slopeScaledDepthBias);
	mShadowPsoDepthFormat = depthFormat;
	mShadowDepthBias = depthBias;
	mShadowSlopeScaledDepthBias = slopeScaledDepthBias;
	return mShadowPipelineState != nullptr;
}

void TerrainRenderer::Draw(const RenderFrameContext& ctx, ChunkSide side) {
	FillBaseStats(IsReady());
	mChunkDebugInfo.clear();
	if (!ctx.cmd || !ctx.projection || !ctx.camera || !IsReady()) {
		return;
	}
	if (!ValidateForwardRenderTargets(ctx) || !EnsurePipelineState(ctx.colorFormat, ctx.depthFormat, ctx.indirectFormat)) {
		return;
	}
	if (ctx.colorRtv.ptr != 0 && !BindForwardRenderTargets(ctx)) return;
	auto* heap = GetForwardDescriptorHeap(ctx.shadowsEnabled ? ctx.shadowMap : nullptr);
	if (!heap) return;
	const auto constants = PrepareDrawConstants(ctx);
	if (!constants) return;
	BindDrawGeometry(ctx, mPipelineState, heap, constants);
	DrawVisibleChunks(ctx, side);
	if (mReportMistbankShadowFilter && mLastStats.drawCalls && ctx.shadowsEnabled &&
		ctx.shadowMap && ctx.shadowFrameConstantsCpu) {
		const auto& shadow = *ctx.shadowFrameConstantsCpu;
		const auto map = ctx.shadowMap->GetDesc();
		std::printf("[IsekaiTerrainShadowFilter] gather=%d mode=%.0f width=%llu height=%u cascades=%.0f\n",
			mSoftShadowGather ? 1 : 0, shadow.shadowParams.w,
			static_cast<unsigned long long>(map.Width), map.Height, shadow.cascadeParams.x);
		mReportMistbankShadowFilter = false;
	}
}

bool TerrainRenderer::DrawDeferredGeometry(const RenderFrameContext& ctx,
	const std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 5>& targets,
	const std::array<ID3D12Resource*, 5>& textures, ChunkSide side) {
	mDeferredGeometryRecordingSerial = 0;
	const auto serial = GetD3D12CommandRecordingSerial();
	if (!serial || !ctx.cmd || !ctx.projection || !ctx.camera || !ctx.depthDsv.ptr || !ctx.colorRtv.ptr ||
		!ctx.shadowFrameConstants || !ValidateForwardRenderTargets(ctx) || !PrepareDeferred(ctx)) return false;
	for (const auto target : targets) if (!target.ptr) return false;
	if (!EnsureDeferredLightingHeap(ctx, textures)) return false;
	FillBaseStats(true);
	mChunkDebugInfo.clear();
	const auto constants = PrepareDrawConstants(ctx);
	if (!constants) return false;
	ctx.cmd->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), FALSE, &ctx.depthDsv);
	BindDrawGeometry(ctx, mDeferredGeometryPso, mIblSrvHeap, constants);
	DrawVisibleChunks(ctx, side);
	if (mLastStats.drawCalls) {
		mDeferredDrawConstants = constants;
		mDeferredGeometryRecordingSerial = serial;
	}
	return true;
}

bool TerrainRenderer::DrawDeferredLighting(const RenderFrameContext& ctx) {
	if (!mDeferredGeometryRecordingSerial || mDeferredGeometryRecordingSerial != GetD3D12CommandRecordingSerial() ||
		!ctx.cmd || !ctx.colorRtv.ptr || !ctx.shadowFrameConstants || !mDeferredLightingSrvHeap ||
		!mDeferredLightingPso || !ValidateForwardRenderTargets(ctx)) return false;
	mDeferredGeometryRecordingSerial = 0;
	const D3D12_CPU_DESCRIPTOR_HANDLE targets[] = {ctx.colorRtv, ctx.indirectRtv};
	ctx.cmd->OMSetRenderTargets(ctx.indirectResource ? 2u : 1u, targets, FALSE, nullptr);
	if (ctx.commandStateCache) ctx.commandStateCache->Reset();
	ctx.cmd->SetGraphicsRootSignature(mDeferredLightingRoot);
	ctx.cmd->SetPipelineState(mDeferredLightingPso);
	ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ctx.cmd->SetGraphicsRootConstantBufferView(0, mDeferredDrawConstants.frame);
	ctx.cmd->SetGraphicsRootConstantBufferView(1, mDeferredDrawConstants.object);
	ctx.cmd->SetGraphicsRootConstantBufferView(3, ctx.shadowFrameConstants);
	ID3D12DescriptorHeap* heaps[] = {mDeferredLightingSrvHeap};
	ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
	ctx.cmd->SetGraphicsRootDescriptorTable(2, mDeferredLightingSrvHeap->GetGPUDescriptorHandleForHeapStart());
	ctx.cmd->SetGraphicsRootDescriptorTable(4, OffsetGpuDescriptorHandle(mDeferredLightingSrvHeap, kTerrainLightingSrvCount));
	ctx.cmd->SetGraphicsRootDescriptorTable(kTerrainDeferredTextureRootSlot,
		OffsetGpuDescriptorHandle(mDeferredLightingSrvHeap, kTerrainDeferredTextureStart));
	ctx.cmd->DrawInstanced(3, 1, 0, 0);
	if (ctx.commandStateCache) ctx.commandStateCache->Reset();
	return true;
}

TerrainRenderer::DrawConstants TerrainRenderer::PrepareDrawConstants(const RenderFrameContext& ctx) {
	TerrainFrameConstants frameConstants = {};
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

	TerrainObjectConstants objectConstants = {};
	objectConstants.world = IdentityMatrix();
	objectConstants.normalWorld = IdentityMatrix();
	for (int i = 0; i < 4; ++i) {
		objectConstants.layerColors[i] = mAsset.layers[i].baseColor;
		objectConstants.layerMaterials[i] = {
			mAsset.layers[i].metallic,
			mAsset.layers[i].roughness,
			(std::max)(0.01f, mAsset.layers[i].textureTiling),
			(std::max)(0.0f, (std::min)(mAsset.layers[i].textureStrength, 1.0f))
		};
		objectConstants.layerExtras[i] = {
			(std::max)(0.0f, (std::min)(mAsset.layers[i].normalStrength, 2.0f)),
			(std::max)(0.0f, (std::min)(mAsset.layers[i].roughnessTextureStrength, 1.0f)),
			(std::max)(0.0f, (std::min)(mAsset.layers[i].metallicTextureStrength, 1.0f)),
			(std::max)(0.0f, (std::min)(mAsset.layers[i].aoStrength, 1.0f))
		};
	}
	const bool rockRoadParallax = TerrainEnvironmentFlag(L"DX12_TERRAIN_ROCK_ROAD_PARALLAX", false);
	objectConstants.layerHeightStrengths = {
		(std::max)(0.0f, (std::min)(mAsset.layers[0].heightStrength, 0.15f)),
		(std::max)(0.0f, (std::min)(mAsset.layers[1].heightStrength, 0.15f)),
		(std::max)(0.0f, (std::min)(mAsset.layers[2].heightStrength, 0.15f)),
		rockRoadParallax ? (std::max)(0.0f, (std::min)(mAsset.layers[3].heightStrength, 0.15f)) : 0.0f
	};
	if (UsesAuthoredPbr()) {
		// Authored material uses no parallax. The same four CB slots carry
		// per-layer width/height, keeping rectangular authored maps in proportion.
		const auto aspect = [&](unsigned layer) {
			const auto desc = mLayerTextures[layer][LayerTextureBaseColor].resource->GetDesc();
			return static_cast<float>(desc.Width) / static_cast<float>(desc.Height);
		};
		objectConstants.layerHeightStrengths = {aspect(0),aspect(1),aspect(2),aspect(3)};
	}
	const float terrainTextureEnabled = UsesAuthoredPbr() || (!mPinnedWalkable && DebugSetting_TerrainTextures()) ? 1.0f : 0.0f;
	const float terrainSpanX = mAsset.source.width > 1 ? static_cast<float>(mAsset.source.width - 1) * mAsset.source.spacing : 1.0f;
	const float terrainSpanZ = mAsset.source.height > 1 ? static_cast<float>(mAsset.source.height - 1) * mAsset.source.spacing : 1.0f;
	const float terrainWorldSpan = (std::max)(1.0f, (std::max)(terrainSpanX, terrainSpanZ));
	// material.w lets the shader keep layer texture scale stable across render/cook mesh density changes.
	objectConstants.material = { terrainTextureEnabled, terrainTextureEnabled, terrainTextureEnabled, terrainWorldSpan };
	const int parallaxMinSteps = DebugSetting_TerrainParallaxMinSteps();
	const int parallaxMaxSteps = DebugSetting_TerrainParallaxMaxSteps();
	objectConstants.parallax = {
		!mPinnedWalkable && DebugSetting_TerrainParallax() ? 1.0f : 0.0f,
		DebugSetting_TerrainParallaxStrength(),
		static_cast<float>(parallaxMinSteps),
		static_cast<float>((std::max)(parallaxMinSteps, parallaxMaxSteps))
	};
	objectConstants.parallax.y = (std::max)(0.0f, objectConstants.parallax.y);
	objectConstants.parallax.w = (std::max)(objectConstants.parallax.z, objectConstants.parallax.w);
	objectConstants.parallax.x *= DebugSetting_TerrainParallaxDistance();
	objectConstants.vertexRoadDetail = UsesAuthoredPbr() ? XMFLOAT4{mWalkableCenterXZ.x, mWalkableCenterXZ.y,0,0}
		: XMFLOAT4{mVertexRoadDetail.fadeStartX, mVertexRoadDetail.fadeLength,mVertexRoadDetail.stoneWidth,mVertexRoadDetail.stoneDepth};
	const auto frameAddress = UploadManager::UploadTransientConstants(&frameConstants, sizeof(frameConstants));
	const auto objectAddress = UploadManager::UploadTransientConstants(&objectConstants, sizeof(objectConstants));
	if (!frameAddress || !objectAddress) {
		std::fprintf(stderr, "[TerrainRenderer] Terrain frame constants could not be uploaded.\n");
		return {};
	}
	return {frameAddress, objectAddress};
}

void TerrainRenderer::BindDrawGeometry(const RenderFrameContext& ctx, ID3D12PipelineState* pso,
	ID3D12DescriptorHeap* heap, const DrawConstants& constants) {
	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootSignature(ctx.cmd, mRootSignature);
		ctx.commandStateCache->SetPipelineState(ctx.cmd, pso);
		ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, constants.frame);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 1, constants.object);
		if (ctx.shadowFrameConstants != 0) {
			ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 3, ctx.shadowFrameConstants);
		}
		ctx.commandStateCache->SetDescriptorHeap(ctx.cmd, heap);
		ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 2, heap->GetGPUDescriptorHandleForHeapStart());
		ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 4, OffsetGpuDescriptorHandle(heap, kTerrainShadowSrvIndex));
	}
	else {
		ctx.cmd->SetGraphicsRootSignature(mRootSignature);
		ctx.cmd->SetPipelineState(pso);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.cmd->SetGraphicsRootConstantBufferView(0, constants.frame);
		ctx.cmd->SetGraphicsRootConstantBufferView(1, constants.object);
		if (ctx.shadowFrameConstants != 0) {
			ctx.cmd->SetGraphicsRootConstantBufferView(3, ctx.shadowFrameConstants);
		}
		ID3D12DescriptorHeap* heaps[] = { heap };
		ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
		ctx.cmd->SetGraphicsRootDescriptorTable(2, heap->GetGPUDescriptorHandleForHeapStart());
		ctx.cmd->SetGraphicsRootDescriptorTable(4, OffsetGpuDescriptorHandle(heap, kTerrainShadowSrvIndex));
	}
	ctx.cmd->IASetVertexBuffers(0, 1, &mVertexView);
	ctx.cmd->IASetIndexBuffer(&mIndexView);
}

void TerrainRenderer::DrawVisibleChunks(const RenderFrameContext& ctx, ChunkSide side) {
	// Terrain color submission is independent of the sandbox's actor policy.
	// This opt-in neither edits the terrain nor changes the separate DrawShadow list.
	const bool cullingEnabled = DebugSetting_TerrainChunkCulling() && (ctx.mainViewFrustumCullingEnabled || mStaticViewCull);
	const bool lodEnabled = !mPinnedWalkable && !mAsset.cookSettings.renderMatchesCollision && DebugSetting_TerrainLod();
	mLastStats.chunkCullingEnabled = cullingEnabled;
	mLastStats.lodEnabled = lodEnabled;
	const TerrainFrustumPlanes frustum = cullingEnabled
		? BuildTerrainFrustum(ctx.camera, ctx.projection)
		: TerrainFrustumPlanes{};
	if (mChunks.empty()) {
		if (side != ChunkSide::All) return;
		if (mExactLayerMask) ctx.cmd->SetGraphicsRoot32BitConstant(kTerrainExactLayerMaskRootSlot, kTerrainAllLayerMask, 0);
		ctx.cmd->DrawIndexedInstanced(static_cast<UINT>(mChunkIndices.size()), 1, 0, 0, 0);
		mLastStats.drawCalls = 1;
		mLastStats.visibleChunkCount = 1;
		mLastStats.drawnIndexCount = mChunkIndices.size();
		mLastStats.lodDrawCalls[0] = 1;
		mLastStats.lodIndexCount[0] = mChunkIndices.size();
		return;
	}
	mChunkDebugInfo.reserve(mChunks.size());
	uint32_t lastMask = 0;
	size_t omittedLayerDraws = 0;
	const bool reportMask = mExactLayerMask && !mExactLayerMaskReported;
	for (const TerrainChunk& chunk : mChunks) {
		if (side != ChunkSide::All && chunk.highX != (side == ChunkSide::HighX)) continue;
		const bool visible = !cullingEnabled || TerrainChunkVisibleInFrustum(frustum, chunk.center, chunk.halfExtents, mStaticViewCull);
		const uint32_t lod = (std::min)(ChooseTerrainLod(chunk.center, ctx.cameraPosition, lodEnabled), kTerrainLodCount - 1);
		TerrainChunkDebugInfo debugInfo = {};
		debugInfo.center = chunk.center;
		debugInfo.halfExtents = chunk.halfExtents;
		debugInfo.lod = lod;
		debugInfo.visible = visible;
		mChunkDebugInfo.push_back(debugInfo);
		if (!visible) {
			++mLastStats.culledChunkCount;
			continue;
		}
		const TerrainChunkRange& range = chunk.lod[lod];
		if (range.indexCount == 0) {
			continue;
		}
		if (mExactLayerMask && chunk.exactLayerMask != lastMask) {
			lastMask = chunk.exactLayerMask;
			ctx.cmd->SetGraphicsRoot32BitConstant(kTerrainExactLayerMaskRootSlot, lastMask, 0);
		}
		if (reportMask && chunk.exactLayerMask != kTerrainAllLayerMask) ++omittedLayerDraws;
		ctx.cmd->DrawIndexedInstanced(range.indexCount, 1, range.startIndex, 0, 0);
		++mLastStats.drawCalls;
		++mLastStats.visibleChunkCount;
		mLastStats.drawnIndexCount += range.indexCount;
		mLastStats.lodDrawCalls[lod] += 1;
		mLastStats.lodIndexCount[lod] += range.indexCount;
	}
	if (reportMask && mLastStats.drawCalls) {
		std::printf("[IsekaiTerrainExactLayerMask] active=1 chunks=%zu drawCalls=%zu omittedLayerDraws=%zu indices=%zu\n",
			mChunks.size(), static_cast<size_t>(mLastStats.drawCalls), omittedLayerDraws, static_cast<size_t>(mLastStats.drawnIndexCount));
		mExactLayerMaskReported = true;
	}
	if (mStaticViewCull && !mStaticViewCullReported && cullingEnabled && frustum.valid && mLastStats.drawCalls && mLastStats.culledChunkCount) {
		std::printf("[IsekaiTerrainStaticViewCull] active=1 chunks=%zu drawCalls=%zu culled=%zu indices=%zu\n",
			mChunks.size(), static_cast<size_t>(mLastStats.drawCalls), static_cast<size_t>(mLastStats.culledChunkCount),
			static_cast<size_t>(mLastStats.drawnIndexCount));
		mStaticViewCullReported = true;
	}
}

size_t TerrainRenderer::DrawShadow(const ShadowRenderContext& ctx, ChunkSide side, bool coalesceFullLod0,
	TerrainShadowSubmissionStats* stats) {
	if (stats) *stats = {};
	if (!ctx.cmd || !ctx.lightViewProjection || ctx.shadowFrameConstants == 0 || !IsReady() || !mShadowObjectConstantBuffer) {
		return 0;
	}
	if (!EnsureShadowPipelineState(ctx.depthFormat, ctx.depthBias, ctx.slopeScaledDepthBias)) {
		return 0;
	}

	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootSignature(ctx.cmd, mShadowRootSignature);
		ctx.commandStateCache->SetPipelineState(ctx.cmd, mShadowPipelineState);
		ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, ctx.shadowFrameConstants);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 1, mShadowObjectConstantBuffer->GetGPUVirtualAddress());
	}
	else {
		ctx.cmd->SetGraphicsRootSignature(mShadowRootSignature);
		ctx.cmd->SetPipelineState(mShadowPipelineState);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.cmd->SetGraphicsRootConstantBufferView(0, ctx.shadowFrameConstants);
		ctx.cmd->SetGraphicsRootConstantBufferView(1, mShadowObjectConstantBuffer->GetGPUVirtualAddress());
	}
	ctx.cmd->IASetVertexBuffers(0, 1, &mVertexView);
	ctx.cmd->IASetIndexBuffer(&mIndexView);

	size_t drawCalls = 0;
	if (mChunks.empty()) {
		if (side != ChunkSide::All) return 0;
		ctx.cmd->DrawIndexedInstanced(static_cast<UINT>(mChunkIndices.size()), 1, 0, 0, 0);
		if (stats) stats->indices = mChunkIndices.size();
		return 1;
	}
	const bool cullingEnabled = DebugSetting_ShadowCasterCulling() && DebugSetting_ShadowTerrainCulling();
	const bool lodEnabled = !mPinnedWalkable && !mAsset.cookSettings.renderMatchesCollision && DebugSetting_ShadowTerrainLod();
	const uint32_t shadowLod = (std::min)(ChooseTerrainShadowLod(ctx.cascadeIndex, lodEnabled), kTerrainLodCount - 1);
	const bool completeLod0 = side == ChunkSide::All && !cullingEnabled && shadowLod == 0 && mExactWholeShadowLod0Indices != 0;
	if (stats) {
		stats->chunks = mChunks.size();
		stats->lod = shadowLod;
		stats->culling = cullingEnabled;
		if (completeLod0) stats->indices = mExactWholeShadowLod0Indices;
	}
	if (coalesceFullLod0 && completeLod0) {
		ctx.cmd->DrawIndexedInstanced(mExactWholeShadowLod0Indices, 1, 0, 0, 0);
		if (stats) stats->coalesced = true;
		return 1;
	}
	const bool tallyPartial = stats && !completeLod0;
	for (const TerrainChunk& chunk : mChunks) {
		if (side != ChunkSide::All && chunk.highX != (side == ChunkSide::HighX)) continue;
		if (cullingEnabled && !TerrainChunkVisibleInLightClip(ctx.lightViewProjection, chunk.center, chunk.halfExtents)) {
			continue;
		}
		const TerrainChunkRange& range = chunk.lod[shadowLod];
		if (range.indexCount == 0) {
			continue;
		}
		ctx.cmd->DrawIndexedInstanced(range.indexCount, 1, range.startIndex, 0, 0);
		if (tallyPartial) stats->indices += range.indexCount;
		++drawCalls;
	}
	return drawCalls;
}

void TerrainRenderer::Shutdown() {
	if (gAuthoredTerrainPsoJob.owner==this) gAuthoredTerrainPsoJob.owner=nullptr;
	mExactWholeShadowLod0Indices = 0;
	mPinnedWalkable = false;
	mPinnedMaterials = PinnedMaterials::VertexLayers;
	mPreparingAuthoredPbr = false;
	mExactLayerMask = false;
	mExactLayerMaskReported = false;
	mSoftShadowGather = false;
	mReportMistbankShadowFilter = false;
	mStaticViewCull = false;
	mStaticViewCullReported = false;
	mPreparationTexture = 0;
	mWalkableCenterXZ = {};
	mWalkableSplitColumn = 0;
	mVertexRoadDetail = {};
	ReleasePipelineState();
	ReleaseDeferredPipelineStates();
	ReleaseDeferredLightingHeap();
	ReleaseShadowPipelineState();
	ReleaseMesh();
	ReleaseLayerTextures();
	DeferredReleaseAndNull(mRootSignature, "TerrainRenderer.RootSignature");
	DeferredReleaseAndNull(mDeferredLightingRoot, "TerrainRenderer.DeferredLightingRoot");
	DeferredReleaseAndNull(mShadowRootSignature, "TerrainRenderer.ShadowRootSignature");
	DeferredReleaseAndNull(mShadowObjectConstantBuffer, "TerrainRenderer.ShadowObjectCB");
	ReleaseMaterialDescriptorHeaps();
	mAsset = {};
	mCookedMesh = {};
	mLightingResources = {};
	mLastStats = {};
}

void TerrainRenderer::ReleasePipelineState() {
	DeferredReleaseAndNull(mPipelineState, "TerrainRenderer.PSO");
	mPsoTargetLayout = {};
}

void TerrainRenderer::ReleaseDeferredPipelineStates() {
	DeferredReleaseAndNull(mDeferredGeometryPso, "TerrainRenderer.DeferredGeometry");
	DeferredReleaseAndNull(mDeferredLightingPso, "TerrainRenderer.DeferredLighting");
	mDeferredLayout = {};
	mDeferredAttempted = false;
	mDeferredGeometryRecordingSerial = 0;
}

void TerrainRenderer::ReleaseDeferredLightingHeap() {
	DeferredReleaseAndNull(mDeferredLightingSrvHeap, "TerrainRenderer.DeferredLightingSRVs");
	mDeferredTextures = {};
	mDeferredShadowMap = nullptr;
	mDeferredGeometryRecordingSerial = 0;
}

void TerrainRenderer::ReleaseMaterialDescriptorHeaps() {
	DeferredReleaseAndNull(mForwardShadowSrvHeap, "TerrainRenderer.ForwardShadowSrvHeap");
	mForwardShadowMap.Reset();
	DeferredReleaseAndNull(mIblSrvHeap, "TerrainRenderer.IblSrvHeap");
}

void TerrainRenderer::ReleaseShadowPipelineState() {
	DeferredReleaseAndNull(mShadowPipelineState, "TerrainRenderer.ShadowPSO");
	mShadowPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
	mShadowDepthBias = 0;
	mShadowSlopeScaledDepthBias = 0.0f;
}

void TerrainRenderer::ReleaseMesh() {
	DeferredReleaseAndNull(mVertexBuffer, "TerrainRenderer.VertexBuffer");
	DeferredReleaseAndNull(mIndexBuffer, "TerrainRenderer.IndexBuffer");
	mVertexView = {};
	mIndexView = {};
}

void TerrainRenderer::ReleaseLayerTextures() {
	for (uint32_t layer = 0; layer < kTerrainLayerCount; ++layer) {
		for (uint32_t slot = 0; slot < kTerrainLayerTextureSlotCount; ++slot) {
			TerrainLayerTexture& texture = mLayerTextures[layer][slot];
			DeferredReleaseAndNull(texture.resource, "TerrainRenderer.LayerTexture");
			texture = {};
		}
	}
}
