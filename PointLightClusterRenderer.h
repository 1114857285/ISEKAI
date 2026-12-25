#pragma once

#include "Camera.h"
#include "Direct3D12.h"
#include "RenderFrameContext.h"
#include "Res/point_light_cluster_config.hlsli"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
#include <d3dcompiler.h>

class PointLightClusterRenderer {
public:
	struct Grid {
		ID3D12Resource* masks = nullptr;
		D3D12_GPU_VIRTUAL_ADDRESS constants = 0;
		unsigned x = 0, y = 0, lightCount = 0;
	};

	Grid Prepare(const RenderFrameContext& frame, const DirectX::XMMATRIX& projection, unsigned width, unsigned height,
		const DirectX::XMFLOAT4* fixtureEmitterCenterRadius = nullptr) {
		using namespace DirectX;
		XMFLOAT4X4 proj;
		XMStoreFloat4x4(&proj, projection);
		// Match the engine's LH, perspective viewport. Other projection conventions use the original loop.
		if (!width || !height || !frame.camera || proj._34 != 1.0f || proj._44 != 0.0f ||
			proj._14 != 0.0f || proj._24 != 0.0f || proj._12 != 0.0f || proj._21 != 0.0f ||
			proj._41 != 0.0f || proj._42 != 0.0f || !(proj._11 > 0.0f) || !(proj._22 > 0.0f)) return {};
		const auto count = static_cast<unsigned>(frame.pointLightParams.x + 0.5f);
		if (frame.pointLightParams.z < 0.5f || count < 4 || count > POINT_LIGHT_CLUSTER_MAX) return {};
		Packet packet = {};
		packet.tilesX = (width + POINT_LIGHT_TILE_SIZE - 1) / POINT_LIGHT_TILE_SIZE;
		packet.tilesY = (height + POINT_LIGHT_TILE_SIZE - 1) / POINT_LIGHT_TILE_SIZE;
		packet.count = count;
		for (unsigned i = 0; i < count; ++i) {
			const auto& origin = frame.pointLightPositionRadius[i];
			const auto* aperture = fixtureEmitterCenterRadius ? &fixtureEmitterCenterRadius[i] : nullptr;
			Bounds bounds;
			if (!Extend(bounds, origin, origin.w, frame.camera->mViewMatrix, proj) ||
				(aperture && aperture->w > 0.0f && !Extend(bounds, *aperture, origin.w, frame.camera->mViewMatrix, proj))) return {};
			if (bounds.farDepth <= 0.0f || bounds.left > 1.0f || bounds.right < -1.0f ||
				bounds.top < -1.0f || bounds.bottom > 1.0f) {
				packet.rectangles[i] = {1, 1, 0, 0};
				continue;
			}
			const float sx = 0.5f * width, sy = 0.5f * height;
			packet.rectangles[i] = {
				Tile((bounds.left + 1.0f) * sx - 2.0f, packet.tilesX),
				Tile((1.0f - bounds.top) * sy - 2.0f, packet.tilesY),
				Tile((bounds.right + 1.0f) * sx + 2.0f, packet.tilesX),
				Tile((1.0f - bounds.bottom) * sy + 2.0f, packet.tilesY),
			};
			packet.slices[i] = {Slice(bounds.nearDepth), Slice(bounds.farDepth), 0, 0};
		}
		if (!Initialize() || !EnsureBuffer(packet.tilesX, packet.tilesY)) return {};
		// A recorded dispatch is not reusable until the main DIRECT submission succeeds.
		if (mRecordingSerial != 0) {
			mValid = mRecordingSerial == GetD3D12LastSuccessfulCommandSubmissionSerial();
			mRecordingSerial = 0;
		}
		if (mValid && std::memcmp(&packet, &mLast, sizeof(packet)) == 0)
			return {mMasks, 0, packet.tilesX, packet.tilesY, count};
		const auto fence = GetD3D12FrameConnectionStats();
		if (fence.deviceRemoved) return {};
		for (auto& upload : mUploads) {
			if (upload.fence > fence.completedFenceValue) continue;
			if (!upload.resource) {
				constexpr int constantBytes = (sizeof(Packet) + 255u) & ~255u;
				upload.resource = GenConstantBuffer(constantBytes, GpuResourceOwnerKind::FeatureOwned,
					"PointLightCluster.Constants", L"Point Light Cluster Constants");
			}
			if (!upload.resource) return {};
			const D3D12_RANGE noCpuReads = {0, 0};
			void* mapped = nullptr;
			if (FAILED(upload.resource->Map(0, &noCpuReads, &mapped)) || !mapped) return {};
			std::memcpy(mapped, &packet, sizeof(packet));
			const D3D12_RANGE written = {0, sizeof(packet)};
			upload.resource->Unmap(0, &written);
			upload.fence = fence.currentFenceValue + 1;
			mPending = packet;
			return {mMasks, upload.resource->GetGPUVirtualAddress(), packet.tilesX, packet.tilesY, count};
		}
		return {};
	}

	void Dispatch(ID3D12GraphicsCommandList* cmd, const Grid& grid) {
		cmd->SetComputeRootSignature(mRoot);
		cmd->SetPipelineState(mPipeline);
		cmd->SetComputeRootConstantBufferView(0, grid.constants);
		cmd->SetComputeRootUnorderedAccessView(1, grid.masks->GetGPUVirtualAddress());
		cmd->Dispatch((grid.x + 7) / 8, (grid.y + 3) / 4, POINT_LIGHT_DEPTH_SLICES / 2);
		mLast = mPending;
		mRecordingSerial = GetD3D12CommandRecordingSerial();
		mValid = false;
	}

	void Shutdown() {
		for (auto& upload : mUploads) {
			DeferredReleaseAndNull(upload.resource, "PointLightCluster.Constants");
			upload.fence = 0;
		}
		DeferredReleaseAndNull(mMasks, "PointLightCluster.Masks");
		DeferredReleaseAndNull(mPipeline, "PointLightCluster.PSO");
		DeferredReleaseAndNull(mRoot, "PointLightCluster.Root");
		mCapacity = 0;
		mRecordingSerial = 0;
		mValid = mInitAttempted = false;
	}

private:
	static_assert(POINT_LIGHT_CLUSTER_MAX == RenderFrameContext::kMaxPointLights);
	struct Int4 { int x = 0, y = 0, z = 0, w = 0; };
	struct Packet {
		unsigned tilesX = 0, tilesY = 0, count = 0, reserved = 0;
		Int4 rectangles[POINT_LIGHT_CLUSTER_MAX];
		Int4 slices[POINT_LIGHT_CLUSTER_MAX];
	};
	static_assert(sizeof(Packet) == 528);
	struct Bounds {
		float left = 1.0e10f, right = -1.0e10f, bottom = 1.0e10f, top = -1.0e10f;
		float nearDepth = 1.0e10f, farDepth = 0.0f;
	};
	struct Upload { ID3D12Resource* resource = nullptr; unsigned long long fence = 0; };

	static int Tile(float pixel, unsigned count) {
		return static_cast<int>(std::clamp(pixel / POINT_LIGHT_TILE_SIZE, 0.0f, static_cast<float>(count - 1)));
	}
	static int Slice(float depth) {
		return depth <= 0.0f ? 0 : std::clamp(std::ilogb(depth) + 127 - POINT_LIGHT_FIRST_EXPONENT, 0, POINT_LIGHT_DEPTH_SLICES - 1);
	}
	static std::pair<float, float> ProjectedSlopes(double axis, double z, double radius) {
		// The two tangent slopes are the extrema of axis / z over the projected sphere.
		const double denominator = z * z - radius * radius;
		const double offset = radius * std::sqrt(axis * axis + denominator);
		return {static_cast<float>((axis * z - offset) / denominator),
			static_cast<float>((axis * z + offset) / denominator)};
	}
	static bool Extend(Bounds& bounds, const DirectX::XMFLOAT4& p, float radius,
		const DirectX::XMMATRIX& view, const DirectX::XMFLOAT4X4& projection) {
		using namespace DirectX;
		XMFLOAT3 center;
		XMStoreFloat3(&center, XMVector3Transform(XMLoadFloat4(&p), view));
		if (!std::isfinite(radius) || !std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z)) return false;
		// Cover the two shader emitter definitions and interpolation error. Bounds may admit extra candidates.
		const float r = (std::max)(radius, 0.01f) + (std::max)(0.005f, std::abs(center.z) * 0.00001f);
		const float nearZ = center.z - r, farZ = center.z + r;
		if (!std::isfinite(farZ) || !std::isfinite(nearZ)) return false;
		if (farZ <= 0.0f) return true;
		bounds.nearDepth = (std::min)(bounds.nearDepth, nearZ);
		bounds.farDepth = (std::max)(bounds.farDepth, farZ);
		float left = -1.001f, right = 1.001f, bottom = -1.001f, top = 1.001f;
		if (nearZ > 0.01f) {
			const auto x = ProjectedSlopes(center.x, center.z, r);
			const auto y = ProjectedSlopes(center.y, center.z, r);
			left = x.first * projection._11 + projection._31;
			right = x.second * projection._11 + projection._31;
			bottom = y.first * projection._22 + projection._32;
			top = y.second * projection._22 + projection._32;
		}
		bounds.left = (std::min)(bounds.left, left);
		bounds.right = (std::max)(bounds.right, right);
		bounds.bottom = (std::min)(bounds.bottom, bottom);
		bounds.top = (std::max)(bounds.top, top);
		return true;
	}
	bool EnsureBuffer(unsigned x, unsigned y) {
		const UINT64 bytes = (POINT_LIGHT_CLUSTER_HEADER + UINT64(x) * y * POINT_LIGHT_DEPTH_SLICES) * sizeof(unsigned);
		if (mMasks && mCapacity >= bytes) return true;
		if (bytes > 8ull * 1024ull * 1024ull) return false;
		const auto heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
		D3D12_RESOURCE_DESC desc = {};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		desc.Width = bytes;
		desc.Height = 1;
		desc.DepthOrArraySize = 1;
		desc.MipLevels = 1;
		desc.SampleDesc.Count = 1;
		desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
		ID3D12Resource* resource = nullptr;
		if (FAILED(GetDirect3DDevice()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
			D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&resource)))) return false;
		RegisterGpuResource(resource, GpuResourceCategory::Buffer, GpuResourceOwnerKind::FeatureOwned,
			bytes, "PointLightCluster.Masks", L"Point Light Cluster Masks");
		DeferredReleaseAndNull(mMasks, "PointLightCluster.Resize");
		mMasks = resource;
		mCapacity = bytes;
		mRecordingSerial = 0;
		mValid = false;
		return true;
	}
	bool Initialize() {
		if (mInitAttempted) return mPipeline != nullptr;
		mInitAttempted = true;
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) return false;
		D3D12_ROOT_PARAMETER parameters[2] = {};
		parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters = _countof(parameters);
		desc.pParameters = parameters;
		ID3DBlob* rootBytes = nullptr;
		if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &rootBytes, nullptr))) return false;
		const HRESULT rootResult = device->CreateRootSignature(0, rootBytes->GetBufferPointer(),
			rootBytes->GetBufferSize(), IID_PPV_ARGS(&mRoot));
		rootBytes->Release();
		if (FAILED(rootResult)) return false;
		ID3DBlob* code = nullptr;
		ID3DBlob* errors = nullptr;
		const HRESULT compiled = D3DCompileFromFile(L"Res/point_light_clusters_cs.hlsl", nullptr,
			D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
		if (errors) {
			printf("[PointLightClusters] %s\n", static_cast<const char*>(errors->GetBufferPointer()));
			errors->Release();
		}
		if (FAILED(compiled)) return false;
		D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {};
		pipeline.pRootSignature = mRoot;
		pipeline.CS = {code->GetBufferPointer(), code->GetBufferSize()};
		const HRESULT result = device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(&mPipeline));
		code->Release();
		return SUCCEEDED(result);
	}

	ID3D12Resource* mMasks = nullptr;
	ID3D12RootSignature* mRoot = nullptr;
	ID3D12PipelineState* mPipeline = nullptr;
	std::array<Upload, 6> mUploads = {};
	Packet mPending = {}, mLast = {};
	UINT64 mCapacity = 0;
	UINT64 mRecordingSerial = 0;
	bool mValid = false, mInitAttempted = false;
};
