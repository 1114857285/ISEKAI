/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include <d3d12.h>
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct RenderGraphResourceHandle {
	uint32_t id = 0;
	bool IsValid() const { return id != 0; }
};

struct RenderGraphPassHandle {
	uint32_t id = 0;
	bool IsValid() const { return id != 0; }
};

enum class RenderGraphResourceKind {
	Unknown,
	Texture,
	Buffer,
	External
};

enum class RenderGraphAccess {
	Read,
	Write,
	ReadWrite
};

struct RenderGraphBarrier {
	RenderGraphResourceHandle resource = {};
	uint32_t beforePassIndex = 0;
	D3D12_RESOURCE_STATES beforeState = D3D12_RESOURCE_STATE_COMMON;
	D3D12_RESOURCE_STATES afterState = D3D12_RESOURCE_STATE_COMMON;
	bool finalBarrier = false;
};

struct RenderGraphStats {
	size_t passCount = 0;
	size_t resourceCount = 0;
	size_t barrierCount = 0;
	size_t barrierBatchCount = 0;
	bool barrierBatchingEnabled = true;
};

// Optional bounded CPU instrumentation. This records command generation,
// never GPU work, and holds names only until the sampled graph is destroyed.
struct RenderGraphCpuSample {
	struct Pass { const char* name=nullptr; double ms=0.0; };
	std::array<Pass,4> slowPasses{};
	double barriersMs=0.0,callbacksMs=0.0;
	unsigned callbackCount=0;
};

class RenderGraph;

class RenderGraphBuilder {
public:
	RenderGraphResourceHandle Import(const char* name, RenderGraphResourceKind kind = RenderGraphResourceKind::External);
	RenderGraphResourceHandle ImportTexture(const char* name,
		ID3D12Resource* resource,
		D3D12_RESOURCE_STATES initialState,
		D3D12_RESOURCE_STATES finalState);
	void Export(RenderGraphResourceHandle handle);
	void Export(RenderGraphResourceHandle handle, D3D12_RESOURCE_STATES finalState);
	void Read(RenderGraphResourceHandle handle);
	void Read(RenderGraphResourceHandle handle, D3D12_RESOURCE_STATES requiredState);
	void Write(RenderGraphResourceHandle handle);
	void Write(RenderGraphResourceHandle handle, D3D12_RESOURCE_STATES requiredState);

private:
	friend class RenderGraph;
	RenderGraphBuilder(RenderGraph* graph, uint32_t passIndex);

	RenderGraph* mGraph = nullptr;
	uint32_t mPassIndex = 0;
};

class RenderGraph {
public:
	using SetupFunc = std::function<void(RenderGraphBuilder&)>;
	using ExecuteFunc = std::function<void(ID3D12GraphicsCommandList*)>;

	RenderGraphPassHandle AddPass(const char* name, SetupFunc setup, ExecuteFunc execute);
	bool Compile();
	void Execute(ID3D12GraphicsCommandList* commandList, RenderGraphCpuSample* cpuSample=nullptr) const;
	void Clear();
	std::string DumpDebug() const;
	size_t GetPassCount() const;
	size_t GetResourceCount() const;
	size_t GetBarrierCount() const;
	size_t GetBarrierBatchCount() const;
	RenderGraphStats GetStats() const;

private:
	friend class RenderGraphBuilder;

	struct ResourceRecord {
		RenderGraphResourceHandle handle = {};
		std::string name;
		RenderGraphResourceKind kind = RenderGraphResourceKind::Unknown;
		ID3D12Resource* resource = nullptr;
		D3D12_RESOURCE_STATES initialState = D3D12_RESOURCE_STATE_COMMON;
		D3D12_RESOURCE_STATES finalState = D3D12_RESOURCE_STATE_COMMON;
		bool imported = false;
		bool exported = false;
	};

	struct AccessRecord {
		RenderGraphResourceHandle resource = {};
		RenderGraphAccess access = RenderGraphAccess::Read;
		D3D12_RESOURCE_STATES requiredState = D3D12_RESOURCE_STATE_COMMON;
	};

	struct PassRecord {
		RenderGraphPassHandle handle = {};
		std::string name;
		SetupFunc setup;
		ExecuteFunc execute;
		std::vector<AccessRecord> accesses;
	};

	RenderGraphResourceHandle AddResource(const char* name, RenderGraphResourceKind kind, bool imported);
	RenderGraphResourceHandle AddTextureResource(const char* name,
		ID3D12Resource* resource,
		D3D12_RESOURCE_STATES initialState,
		D3D12_RESOURCE_STATES finalState,
		bool imported);
	void AddAccess(uint32_t passIndex,
		RenderGraphResourceHandle resource,
		RenderGraphAccess access,
		D3D12_RESOURCE_STATES requiredState);
	void MarkExport(RenderGraphResourceHandle handle, D3D12_RESOURCE_STATES finalState);
	const ResourceRecord* FindResource(RenderGraphResourceHandle handle) const;
	void SubmitBarrier(ID3D12GraphicsCommandList* commandList, const RenderGraphBarrier& barrier) const;
	void SubmitBarriers(ID3D12GraphicsCommandList* commandList, const std::vector<RenderGraphBarrier>& barriers) const;

	std::vector<ResourceRecord> mResources;
	std::vector<PassRecord> mPasses;
	std::vector<uint32_t> mCompiledPassOrder;
	std::vector<RenderGraphBarrier> mCompiledBarriers;
	std::vector<std::vector<RenderGraphBarrier>> mCompiledBarriersByPass;
	std::vector<RenderGraphBarrier> mCompiledFinalBarriers;
};

void LogRenderGraphDebug(const RenderGraph& graph, const char* context, bool forceLog = false);
void RememberLastRenderGraphDebugDump(const RenderGraph& graph);
void LogLastRenderGraphDebugDump(const char* context, bool forceLog = false);
