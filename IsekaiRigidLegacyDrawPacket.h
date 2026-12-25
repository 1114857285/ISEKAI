#pragma once

#include "Direct3D12.h"

#include <wrl/client.h>

#include <cstddef>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <type_traits>
#include <utility>
#include <vector>

// Immutable direct-draw arguments for a rigid, indexed IA stream. Mesh buffers,
// material, PSO, topology and object bindings remain the caller's responsibility.
class IsekaiRigidLegacyDrawPacket {
public:
	struct Entry {
		D3D12_VERTEX_BUFFER_VIEW vertex{};
		D3D12_INDEX_BUFFER_VIEW index{};
		D3D12_DRAW_INDEXED_ARGUMENTS draw{};
	};

	IsekaiRigidLegacyDrawPacket() = default;
	~IsekaiRigidLegacyDrawPacket() { Reset(); }
	IsekaiRigidLegacyDrawPacket(const IsekaiRigidLegacyDrawPacket&) = delete;
	IsekaiRigidLegacyDrawPacket& operator=(const IsekaiRigidLegacyDrawPacket&) = delete;
	IsekaiRigidLegacyDrawPacket(IsekaiRigidLegacyDrawPacket&& other) noexcept
		: mArguments(std::exchange(other.mArguments, nullptr)),
		  mSignature(std::move(other.mSignature)), mCount(std::exchange(other.mCount, 0)) {}
	IsekaiRigidLegacyDrawPacket& operator=(IsekaiRigidLegacyDrawPacket&& other) noexcept {
		if (this == &other) return *this;
		Reset();
		mArguments = std::exchange(other.mArguments, nullptr);
		mSignature = std::move(other.mSignature);
		mCount = std::exchange(other.mCount, 0);
		return *this;
	}

	// Empty/unavailable/invalid packets fail without publishing partial commands.
	// A published packet is immutable; Reset before rebuilding it. Use on the
	// engine's ordinary graphics device/queue and before the original asset retires.
	bool Initialize(ID3D12Device* device, const std::vector<Entry>& entries) noexcept {
		if (mCount || !device || IsDirect3DDeviceRemoved() || entries.empty() ||
			entries.size() > (std::numeric_limits<UINT>::max)() ||
			entries.size() > (std::numeric_limits<size_t>::max)() / kStride) return false;
		for (const auto& entry : entries) {
			const UINT indexBytes = entry.index.Format == DXGI_FORMAT_R16_UINT ? 2u :
				entry.index.Format == DXGI_FORMAT_R32_UINT ? 4u : 0u;
			if (!indexBytes || !entry.vertex.BufferLocation || !entry.vertex.StrideInBytes ||
				entry.vertex.SizeInBytes < entry.vertex.StrideInBytes || !entry.index.BufferLocation ||
				entry.index.BufferLocation % indexBytes || !entry.draw.IndexCountPerInstance ||
				!entry.draw.InstanceCount || static_cast<UINT64>(entry.draw.StartIndexLocation) +
				entry.draw.IndexCountPerInstance > entry.index.SizeInBytes / indexBytes) return false;
		}

		try {
			auto signature = AcquireSignature(device);
			if (!signature) return false;
			const size_t byteSize = entries.size() * kStride;
			const auto heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
			D3D12_RESOURCE_DESC desc{};
			desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
			desc.Width = byteSize;
			desc.Height = 1;
			desc.DepthOrArraySize = 1;
			desc.MipLevels = 1;
			desc.SampleDesc.Count = 1;
			desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
			Microsoft::WRL::ComPtr<ID3D12Resource> arguments;
			// A read-only UPLOAD buffer includes INDIRECT_ARGUMENT in GENERIC_READ.
			// No copy or barrier is needed at draw time, and it is never CPU-written again.
			if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
				D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(arguments.GetAddressOf())))) return false;
			D3D12_RANGE noRead{0,0};
			void* mapped = nullptr;
			if (FAILED(arguments->Map(0, &noRead, &mapped))) return false;
			if (!mapped) { arguments->Unmap(0, &noRead); return false; }
			auto* dst = static_cast<std::byte*>(mapped);
			for (const auto& entry : entries) {
				// The packed payload is 52 bytes. Entry may have tail padding;
				// never write that padding into the GPU command ABI.
				std::memcpy(dst, &entry, kStride);
				dst += kStride;
			}
			const D3D12_RANGE wrote{0,byteSize};
			arguments->Unmap(0, &wrote);
			if (!RegisterGpuResource(arguments.Get(), GpuResourceCategory::UploadBuffer,
				GpuResourceOwnerKind::FeatureOwned, byteSize, "RigidLegacy.IndirectArguments",
				L"Rigid Legacy Indirect Arguments").IsValid()) return false;
			mArguments = arguments.Detach();
			mSignature = std::move(signature);
			mCount = static_cast<UINT>(entries.size());
			return true;
		} catch (...) {
			return false;
		}
	}

	// ExecuteIndirect nulls IA slot 0 and the index view; after success rebind
	// them (or invalidate any caller cache of them) before another direct draw.
	// All other state is inherited, including caller predication if it is set.
	bool Execute(ID3D12GraphicsCommandList* cmd, UINT first, UINT count) const noexcept {
		if (!cmd || !mArguments || !mSignature || !count || first >= mCount || count > mCount - first) return false;
		cmd->ExecuteIndirect(mSignature->command, count, mArguments, static_cast<UINT64>(first) * kStride, nullptr, 0);
		return true;
	}

	UINT Count() const noexcept { return mCount; }
	void Reset() noexcept {
		mCount = 0;
		DeferredReleaseAndNull(mArguments, "RigidLegacy.IndirectArguments");
		mSignature.reset();
	}

private:
	struct SharedSignature {
		ID3D12Device* device = nullptr; // Non-owning; used only while command is alive.
		ID3D12CommandSignature* command = nullptr;
		~SharedSignature() { DeferredReleaseAndNull(command, "RigidLegacy.IndirectSignature"); }
	};

	static constexpr UINT kStride = sizeof(D3D12_VERTEX_BUFFER_VIEW) + sizeof(D3D12_INDEX_BUFFER_VIEW) +
		sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
	static_assert(std::is_trivially_copyable_v<Entry> && std::is_standard_layout_v<Entry>);
	static_assert(sizeof(D3D12_VERTEX_BUFFER_VIEW) == 16 && sizeof(D3D12_INDEX_BUFFER_VIEW) == 16 &&
		sizeof(D3D12_DRAW_INDEXED_ARGUMENTS) == 20 && offsetof(Entry, vertex) == 0 &&
		offsetof(Entry, index) == 16 && offsetof(Entry, draw) == 32 && kStride == 52 && kStride % 4 == 0);

	static std::shared_ptr<SharedSignature> AcquireSignature(ID3D12Device* device) {
		// The weak cache does not retain a GPU object after the last packet or
		// across device teardown. Packet owners hold all submitted references.
		static std::mutex mutex;
		static std::weak_ptr<SharedSignature> cached;
		const std::lock_guard guard(mutex);
		if (auto existing = cached.lock(); existing && existing->device == device) return existing;
		auto result = std::make_shared<SharedSignature>();
		D3D12_INDIRECT_ARGUMENT_DESC args[3]{};
		args[0].Type = D3D12_INDIRECT_ARGUMENT_TYPE_VERTEX_BUFFER_VIEW;
		args[0].VertexBuffer.Slot = 0;
		args[1].Type = D3D12_INDIRECT_ARGUMENT_TYPE_INDEX_BUFFER_VIEW;
		args[2].Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
		const D3D12_COMMAND_SIGNATURE_DESC desc{kStride, 3, args, 0};
		Microsoft::WRL::ComPtr<ID3D12CommandSignature> command;
		if (FAILED(device->CreateCommandSignature(&desc, nullptr, IID_PPV_ARGS(command.GetAddressOf()))) ||
			!RegisterGpuResource(command.Get(), GpuResourceCategory::GlobalObject, GpuResourceOwnerKind::FeatureOwned,
				0, "RigidLegacy.IndirectSignature", L"Rigid Legacy Indirect Signature").IsValid()) return {};
		result->device = device;
		result->command = command.Detach();
		cached = result;
		return result;
	}

	ID3D12Resource* mArguments = nullptr;
	std::shared_ptr<SharedSignature> mSignature;
	UINT mCount = 0;
};
