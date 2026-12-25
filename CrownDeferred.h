// AI_NAV_CROWN_DEFERRED. Material G-buffer of the Crown city's deferred
// opaque path, after DeferredSurfaceBuffers (DeferredMaterialBuffers.h,
// the production project's layout and lifetime rules). Three RGBA16F
// targets; Res/crown_deferred_ps.hlsl documents the channels. Position is
// reconstructed from the scene depth instead of a fourth RGBA32F target.
#pragma once
#include "Direct3D12.h"
#include <array>

namespace CrownCity {
class GBuffer {
public:
	static constexpr size_t TargetCount = 3;
	// Zero roughness marks an uncovered pixel; covered pixels write all targets.
	static constexpr size_t CoverageTarget = 2;
	static constexpr DXGI_FORMAT Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
	static constexpr std::array<const char*, TargetCount> Names = {
		"Crown.Deferred.BaseMetallic", "Crown.Deferred.Normals", "Crown.Deferred.GlintRoughness"};

	bool Prepare(unsigned width, unsigned height) {
		if (mRtvHeap && width == mWidth && height == mHeight) return true;
		if (!width || !height || !GetDirect3DDevice()) return false;
		Shutdown();
		mRtvHeap = CreateDescriptorHeap(static_cast<int>(TargetCount), D3D12_DESCRIPTOR_HEAP_TYPE_RTV,
			GpuResourceOwnerKind::FeatureOwned, "Crown.Deferred.RTVs", L"Crown Deferred RTVs");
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
		desc.Format = Format;
		desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
		D3D12_CLEAR_VALUE clear = {};
		clear.Format = Format;
		for (size_t i = 0; i < TargetCount; ++i) {
			if (FAILED(GetDirect3DDevice()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
				D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear, IID_PPV_ARGS(&mTextures[i])))) {
				Shutdown();
				return false;
			}
			RegisterGpuResource(mTextures[i], GpuResourceCategory::RenderTarget, GpuResourceOwnerKind::FeatureOwned,
				UINT64(width) * height * 8, Names[i], L"Crown deferred G-buffer");
			GetDirect3DDevice()->CreateRenderTargetView(mTextures[i], nullptr, handle);
			mTargets[i] = handle;
			handle.ptr += step;
		}
		mWidth = width;
		mHeight = height;
		return true;
	}
	// Shader resource -> render target, and clear the coverage target.
	void Begin(ID3D12GraphicsCommandList* cmd) const {
		Transition(cmd, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
		const float zero[4] = {};
		cmd->ClearRenderTargetView(mTargets[CoverageTarget], zero, 0, nullptr);
	}
	void End(ID3D12GraphicsCommandList* cmd) const {
		Transition(cmd, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	}
	const std::array<ID3D12Resource*, TargetCount>& Textures() const { return mTextures; }
	const std::array<D3D12_CPU_DESCRIPTOR_HANDLE, TargetCount>& Targets() const { return mTargets; }
	bool Ready() const { return mRtvHeap != nullptr; }

	void Shutdown() {
		for (size_t i = 0; i < mTextures.size(); ++i) DeferredReleaseAndNull(mTextures[i], Names[i]);
		DeferredReleaseAndNull(mRtvHeap, "Crown.Deferred.RTVs");
		mTargets = {};
		mWidth = mHeight = 0;
	}

private:
	void Transition(ID3D12GraphicsCommandList* cmd, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) const {
		D3D12_RESOURCE_BARRIER b[TargetCount] = {};
		for (size_t i = 0; i < TargetCount; ++i) b[i] = InitResourceBarrier(mTextures[i], from, to);
		cmd->ResourceBarrier(UINT(TargetCount), b);
	}
	std::array<ID3D12Resource*, TargetCount> mTextures = {};
	std::array<D3D12_CPU_DESCRIPTOR_HANDLE, TargetCount> mTargets = {};
	ID3D12DescriptorHeap* mRtvHeap = nullptr;
	unsigned mWidth = 0, mHeight = 0;
};
} // namespace CrownCity
