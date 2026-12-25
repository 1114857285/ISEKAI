#pragma once

#include "Direct3D12.h"
#include <array>

template<size_t TargetCount>
class DeferredSurfaceBuffers {
public:
	static_assert(TargetCount == 4 || TargetCount == 5);
	static constexpr size_t CoverageTarget = 3;
	static constexpr auto Formats = [] {
		std::array<DXGI_FORMAT, TargetCount> formats = {
			DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT,
			DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT,
		};
		if constexpr (TargetCount == 5) formats[4] = DXGI_FORMAT_R16G16B16A16_FLOAT;
		return formats;
	}();
	static constexpr auto Names = [] {
		std::array<const char*, TargetCount> names = {
			"Deferred.BaseColorMetallic", "Deferred.NormalRoughness",
			"Deferred.EmissiveAO", "Deferred.WorldPositionSurface",
		};
		if constexpr (TargetCount == 5) names[4] = "Deferred.DielectricSpecular";
		return names;
	}();

	bool Prepare(unsigned width, unsigned height) {
		if (mRtvHeap && width == mWidth && height == mHeight) return true;
		if (!width || !height || !GetDirect3DDevice()) return false;
		Shutdown();
		mRtvHeap = CreateDescriptorHeap(static_cast<int>(Formats.size()), D3D12_DESCRIPTOR_HEAP_TYPE_RTV,
			GpuResourceOwnerKind::FeatureOwned, "Deferred.MaterialRTVs", L"Deferred Material RTVs");
		if (!mRtvHeap) return false;
		auto handle = mRtvHeap->GetCPUDescriptorHandleForHeapStart();
		const auto step = GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
		const auto heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
		D3D12_RESOURCE_DESC desc = {};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		desc.Width = width;
		desc.Height = height;
		desc.DepthOrArraySize = 1;
		desc.MipLevels = 1;
		desc.SampleDesc.Count = 1;
		desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
		for (size_t i = 0; i < Formats.size(); ++i) {
			desc.Format = Formats[i];
			D3D12_CLEAR_VALUE clear = {};
			clear.Format = Formats[i];
			if (FAILED(GetDirect3DDevice()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
				D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear, IID_PPV_ARGS(&mTextures[i])))) {
				Shutdown();
				return false;
			}
			const UINT64 pixelBytes = Formats[i] == DXGI_FORMAT_R32G32B32A32_FLOAT ? 16 : 8;
			RegisterGpuResource(mTextures[i], GpuResourceCategory::RenderTarget, GpuResourceOwnerKind::FeatureOwned,
				UINT64(width) * height * pixelBytes, Names[i], L"Deferred material GBuffer");
			GetDirect3DDevice()->CreateRenderTargetView(mTextures[i], nullptr, handle);
			mTargets[i] = handle;
			handle.ptr += step;
		}
		mWidth = width;
		mHeight = height;
		return true;
	}

	void Clear(ID3D12GraphicsCommandList* cmd) const {
		// The lighting pass tests coverage first. Covered pixels overwrite every attachment.
		const float zero[4] = {};
		cmd->ClearRenderTargetView(mTargets[CoverageTarget], zero, 0, nullptr);
	}

	const std::array<ID3D12Resource*, TargetCount>& Textures() const { return mTextures; }
	const std::array<D3D12_CPU_DESCRIPTOR_HANDLE, TargetCount>& Targets() const { return mTargets; }

	void Shutdown() {
		for (size_t i = 0; i < mTextures.size(); ++i) DeferredReleaseAndNull(mTextures[i], Names[i]);
		DeferredReleaseAndNull(mRtvHeap, "Deferred.MaterialRTVs");
		mTargets = {};
		mWidth = mHeight = 0;
	}

private:
	std::array<ID3D12Resource*, TargetCount> mTextures = {};
	std::array<D3D12_CPU_DESCRIPTOR_HANDLE, TargetCount> mTargets = {};
	ID3D12DescriptorHeap* mRtvHeap = nullptr;
	unsigned mWidth = 0, mHeight = 0;
};

using DeferredMaterialBuffers = DeferredSurfaceBuffers<4>;
using GltfDeferredMaterialBuffers = DeferredSurfaceBuffers<5>;
