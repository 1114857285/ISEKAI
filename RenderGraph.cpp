/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "RenderGraph.h"

#include "Direct3D12.h"
#include "RuntimeEnvironment.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace {
	std::string gLastRenderGraphDump;

	const char* StateName(D3D12_RESOURCE_STATES state) {
		switch (state) {
		case D3D12_RESOURCE_STATE_COMMON: return "COMMON/PRESENT";
		case D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER: return "VERTEX/CB";
		case D3D12_RESOURCE_STATE_INDEX_BUFFER: return "INDEX";
		case D3D12_RESOURCE_STATE_RENDER_TARGET: return "RTV";
		case D3D12_RESOURCE_STATE_UNORDERED_ACCESS: return "UAV";
		case D3D12_RESOURCE_STATE_DEPTH_WRITE: return "DEPTH_WRITE";
		case D3D12_RESOURCE_STATE_DEPTH_READ: return "DEPTH_READ";
		case D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE: return "NON_PS_SRV";
		case D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE: return "PS_SRV";
		case D3D12_RESOURCE_STATE_COPY_DEST: return "COPY_DEST";
		case D3D12_RESOURCE_STATE_COPY_SOURCE: return "COPY_SOURCE";
		case D3D12_RESOURCE_STATE_GENERIC_READ: return "GENERIC_READ";
		default: return "STATE";
		}
	}

	bool ShouldLogRenderGraph(bool forceLog) {
		return forceLog || GetEnvironmentFlag(L"DX12_RENDER_GRAPH_LOG", false);
	}

	bool ShouldBatchRenderGraphBarriers() {
		return GetEnvironmentFlag(L"DX12_RENDER_GRAPH_BATCH_BARRIERS", true);
	}

	bool ShouldTraceRenderGraphExecute() {
		static int cached = -1;
		if (cached < 0) {
			cached = GetEnvironmentFlag(L"DX12_FRAME_PHASE_TRACE", false) ? 1 : 0;
		}
		return cached != 0;
	}

	std::filesystem::path RenderGraphTracePath() {
		std::wstring configured = GetEnvironmentPath(L"DX12_FRAME_PHASE_TRACE_PATH");
		if (configured.empty()) {
			configured = L"Res/AiBridge/Pipeline/frame_phase_trace.log";
		}
		return std::filesystem::path(configured);
	}

	void TraceRenderGraphExecutePhase(uint32_t passIndex, const char* passName, const char* phase) {
		if (!ShouldTraceRenderGraphExecute() || !phase) {
			return;
		}
		const std::filesystem::path path = RenderGraphTracePath();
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
			<< " renderGraphPass=" << passIndex
			<< " phase=" << phase
			<< " name=" << (passName ? passName : "<unnamed>")
			<< "\n";
	}
}

RenderGraphBuilder::RenderGraphBuilder(RenderGraph* graph, uint32_t passIndex)
	: mGraph(graph)
	, mPassIndex(passIndex) {
}

RenderGraphResourceHandle RenderGraphBuilder::Import(const char* name, RenderGraphResourceKind kind) {
	return mGraph ? mGraph->AddResource(name, kind, true) : RenderGraphResourceHandle{};
}

RenderGraphResourceHandle RenderGraphBuilder::ImportTexture(const char* name,
	ID3D12Resource* resource,
	D3D12_RESOURCE_STATES initialState,
	D3D12_RESOURCE_STATES finalState) {
	return mGraph ? mGraph->AddTextureResource(name, resource, initialState, finalState, true) : RenderGraphResourceHandle{};
}

void RenderGraphBuilder::Export(RenderGraphResourceHandle handle) {
	if (mGraph) {
		mGraph->MarkExport(handle, D3D12_RESOURCE_STATE_COMMON);
	}
}

void RenderGraphBuilder::Export(RenderGraphResourceHandle handle, D3D12_RESOURCE_STATES finalState) {
	if (mGraph) {
		mGraph->MarkExport(handle, finalState);
	}
}

void RenderGraphBuilder::Read(RenderGraphResourceHandle handle) {
	if (mGraph) {
		mGraph->AddAccess(mPassIndex, handle, RenderGraphAccess::Read, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	}
}

void RenderGraphBuilder::Read(RenderGraphResourceHandle handle, D3D12_RESOURCE_STATES requiredState) {
	if (mGraph) {
		mGraph->AddAccess(mPassIndex, handle, RenderGraphAccess::Read, requiredState);
	}
}

void RenderGraphBuilder::Write(RenderGraphResourceHandle handle) {
	if (mGraph) {
		mGraph->AddAccess(mPassIndex, handle, RenderGraphAccess::Write, D3D12_RESOURCE_STATE_RENDER_TARGET);
	}
}

void RenderGraphBuilder::Write(RenderGraphResourceHandle handle, D3D12_RESOURCE_STATES requiredState) {
	if (mGraph) {
		mGraph->AddAccess(mPassIndex, handle, RenderGraphAccess::Write, requiredState);
	}
}

RenderGraphPassHandle RenderGraph::AddPass(const char* name, SetupFunc setup, ExecuteFunc execute) {
	PassRecord pass = {};
	pass.handle.id = static_cast<uint32_t>(mPasses.size() + 1);
	pass.name = name ? name : "<unnamed>";
	pass.setup = setup;
	pass.execute = execute;
	mPasses.push_back(pass);
	if (setup) {
		RenderGraphBuilder builder(this, static_cast<uint32_t>(mPasses.size() - 1));
		setup(builder);
	}
	return mPasses.back().handle;
}

bool RenderGraph::Compile() {
	mCompiledPassOrder.clear();
	mCompiledBarriers.clear();
	mCompiledBarriersByPass.clear();
	mCompiledFinalBarriers.clear();
	mCompiledPassOrder.reserve(mPasses.size());
	std::unordered_map<uint32_t, D3D12_RESOURCE_STATES> currentStates;
	for (const ResourceRecord& resource : mResources) {
		currentStates[resource.handle.id] = resource.initialState;
	}
	for (uint32_t i = 0; i < mPasses.size(); ++i) {
		mCompiledPassOrder.push_back(i);
		for (const AccessRecord& access : mPasses[i].accesses) {
			if (!access.resource.IsValid()) {
				continue;
			}
			D3D12_RESOURCE_STATES& currentState = currentStates[access.resource.id];
			if (currentState != access.requiredState) {
				RenderGraphBarrier barrier = {};
				barrier.resource = access.resource;
				barrier.beforePassIndex = i;
				barrier.beforeState = currentState;
				barrier.afterState = access.requiredState;
				mCompiledBarriers.push_back(barrier);
				currentState = access.requiredState;
			}
		}
	}
	for (const ResourceRecord& resource : mResources) {
		if (!resource.exported || !resource.handle.IsValid()) {
			continue;
		}
		D3D12_RESOURCE_STATES currentState = currentStates[resource.handle.id];
		if (currentState != resource.finalState) {
			RenderGraphBarrier barrier = {};
			barrier.resource = resource.handle;
			barrier.beforePassIndex = static_cast<uint32_t>(mPasses.size());
			barrier.beforeState = currentState;
			barrier.afterState = resource.finalState;
			barrier.finalBarrier = true;
			mCompiledBarriers.push_back(barrier);
			currentStates[resource.handle.id] = resource.finalState;
		}
	}
	mCompiledBarriersByPass.assign(mPasses.size(), {});
	for (const RenderGraphBarrier& barrier : mCompiledBarriers) {
		if (barrier.finalBarrier) {
			mCompiledFinalBarriers.push_back(barrier);
			continue;
		}
		if (barrier.beforePassIndex < mCompiledBarriersByPass.size()) {
			mCompiledBarriersByPass[barrier.beforePassIndex].push_back(barrier);
		}
	}
	return true;
}

void RenderGraph::Execute(ID3D12GraphicsCommandList* commandList, RenderGraphCpuSample* cpuSample) const {
	if (!commandList) {
		return;
	}
	const bool batchBarriers = ShouldBatchRenderGraphBarriers();
	using Clock=std::chrono::steady_clock;
	const auto elapsed=[](Clock::time_point start) {
		return std::chrono::duration<double,std::milli>(Clock::now()-start).count();
	};
	if (cpuSample) *cpuSample={};
	const bool gpuTiming = !mCompiledPassOrder.empty() && BeginD3D12GpuPassGraph(commandList);
	for (uint32_t passIndex : mCompiledPassOrder) {
		const char* passName = passIndex < mPasses.size() ? mPasses[passIndex].name.c_str() : "<out-of-range>";
		TraceRenderGraphExecutePhase(passIndex, passName, "beforeBarriers");
		const bool measureGpuPass = gpuTiming && BeginD3D12GpuPassTiming(commandList, passIndex, passName);
		const auto barrierStart=cpuSample ? Clock::now() : Clock::time_point{};
		if (batchBarriers) {
			if (passIndex < mCompiledBarriersByPass.size()) {
				SubmitBarriers(commandList, mCompiledBarriersByPass[passIndex]);
			}
		}
		else {
			for (const RenderGraphBarrier& barrier : mCompiledBarriers) {
				if (barrier.finalBarrier || barrier.beforePassIndex != passIndex) {
					continue;
				}
				SubmitBarrier(commandList, barrier);
			}
		}
		if (cpuSample) cpuSample->barriersMs+=elapsed(barrierStart);
		TraceRenderGraphExecutePhase(passIndex, passName, "afterBarriers");
		if (passIndex < mPasses.size() && mPasses[passIndex].execute) {
			TraceRenderGraphExecutePhase(passIndex, passName, "beforeExecute");
			const auto passStart=cpuSample ? Clock::now() : Clock::time_point{};
			mPasses[passIndex].execute(commandList);
			if (cpuSample) {
				const auto duration=elapsed(passStart);
				cpuSample->callbacksMs+=duration;
				++cpuSample->callbackCount;
				RenderGraphCpuSample::Pass slow{passName,duration};
				for (auto& entry:cpuSample->slowPasses)
					if (slow.ms>entry.ms) { const auto displaced=entry; entry=slow; slow=displaced; }
			}
			TraceRenderGraphExecutePhase(passIndex, passName, "afterExecute");
		}
		if (measureGpuPass) EndD3D12GpuPassTiming(commandList);
	}
	if (gpuTiming) EndD3D12GpuPassGraph(commandList);
	TraceRenderGraphExecutePhase(static_cast<uint32_t>(mPasses.size()), "FinalBarriers", "beforeFinalBarriers");
	const auto finalStart=cpuSample ? Clock::now() : Clock::time_point{};
	if (batchBarriers) {
		SubmitBarriers(commandList, mCompiledFinalBarriers);
	}
	else {
		for (const RenderGraphBarrier& barrier : mCompiledFinalBarriers) {
			SubmitBarrier(commandList, barrier);
		}
	}
	if (cpuSample) cpuSample->barriersMs+=elapsed(finalStart);
	TraceRenderGraphExecutePhase(static_cast<uint32_t>(mPasses.size()), "FinalBarriers", "afterFinalBarriers");
}

void RenderGraph::Clear() {
	mResources.clear();
	mPasses.clear();
	mCompiledPassOrder.clear();
	mCompiledBarriers.clear();
	mCompiledBarriersByPass.clear();
	mCompiledFinalBarriers.clear();
}

std::string RenderGraph::DumpDebug() const {
	std::ostringstream out;
	out << "[RenderGraph] passes=" << mPasses.size() << " resources=" << mResources.size() << "\n";
	out << "  barriers=" << mCompiledBarriers.size()
		<< " barrierBatches=" << GetBarrierBatchCount()
		<< " batchEnabled=" << (ShouldBatchRenderGraphBarriers() ? 1 : 0) << "\n";
	for (const PassRecord& pass : mPasses) {
		out << "  pass[" << pass.handle.id << "] '" << pass.name << "' accesses=" << pass.accesses.size() << "\n";
		for (const AccessRecord& access : pass.accesses) {
			out << "    access resource=" << access.resource.id
				<< " state=" << StateName(access.requiredState) << "\n";
		}
	}
	for (const ResourceRecord& resource : mResources) {
		out << "  resource[" << resource.handle.id << "] '" << resource.name << "' imported="
			<< (resource.imported ? 1 : 0) << " exported=" << (resource.exported ? 1 : 0)
			<< " initial=" << StateName(resource.initialState)
			<< " final=" << StateName(resource.finalState) << "\n";
	}
	for (const RenderGraphBarrier& barrier : mCompiledBarriers) {
		out << "  barrier resource=" << barrier.resource.id
			<< " pass=" << barrier.beforePassIndex
			<< " before=" << StateName(barrier.beforeState)
			<< " after=" << StateName(barrier.afterState)
			<< " final=" << (barrier.finalBarrier ? 1 : 0) << "\n";
	}
	return out.str();
}

size_t RenderGraph::GetPassCount() const {
	return mPasses.size();
}

size_t RenderGraph::GetResourceCount() const {
	return mResources.size();
}

size_t RenderGraph::GetBarrierCount() const {
	return mCompiledBarriers.size();
}

size_t RenderGraph::GetBarrierBatchCount() const {
	size_t batches = 0;
	for (const std::vector<RenderGraphBarrier>& barriers : mCompiledBarriersByPass) {
		if (!barriers.empty()) {
			++batches;
		}
	}
	if (!mCompiledFinalBarriers.empty()) {
		++batches;
	}
	return batches;
}

RenderGraphStats RenderGraph::GetStats() const {
	RenderGraphStats stats = {};
	stats.passCount = GetPassCount();
	stats.resourceCount = GetResourceCount();
	stats.barrierCount = GetBarrierCount();
	stats.barrierBatchCount = GetBarrierBatchCount();
	stats.barrierBatchingEnabled = ShouldBatchRenderGraphBarriers();
	return stats;
}

RenderGraphResourceHandle RenderGraph::AddResource(const char* name, RenderGraphResourceKind kind, bool imported) {
	ResourceRecord resource = {};
	resource.handle.id = static_cast<uint32_t>(mResources.size() + 1);
	resource.name = name ? name : "<unnamed-resource>";
	resource.kind = kind;
	resource.imported = imported;
	mResources.push_back(resource);
	return resource.handle;
}

RenderGraphResourceHandle RenderGraph::AddTextureResource(const char* name,
	ID3D12Resource* resource,
	D3D12_RESOURCE_STATES initialState,
	D3D12_RESOURCE_STATES finalState,
	bool imported) {
	ResourceRecord record = {};
	record.handle.id = static_cast<uint32_t>(mResources.size() + 1);
	record.name = name ? name : "<unnamed-texture>";
	record.kind = RenderGraphResourceKind::Texture;
	record.resource = resource;
	record.initialState = initialState;
	record.finalState = finalState;
	record.imported = imported;
	mResources.push_back(record);
	return record.handle;
}

void RenderGraph::AddAccess(uint32_t passIndex,
	RenderGraphResourceHandle resource,
	RenderGraphAccess access,
	D3D12_RESOURCE_STATES requiredState) {
	if (passIndex >= mPasses.size() || !resource.IsValid()) {
		return;
	}
	AccessRecord record = {};
	record.resource = resource;
	record.access = access;
	record.requiredState = requiredState;
	mPasses[passIndex].accesses.push_back(record);
}

void RenderGraph::MarkExport(RenderGraphResourceHandle handle, D3D12_RESOURCE_STATES finalState) {
	if (!handle.IsValid()) {
		return;
	}
	const uint32_t index = handle.id - 1;
	if (index < mResources.size()) {
		mResources[index].exported = true;
		mResources[index].finalState = finalState;
	}
}

const RenderGraph::ResourceRecord* RenderGraph::FindResource(RenderGraphResourceHandle handle) const {
	if (!handle.IsValid()) {
		return nullptr;
	}
	const uint32_t index = handle.id - 1;
	return index < mResources.size() ? &mResources[index] : nullptr;
}

void RenderGraph::SubmitBarrier(ID3D12GraphicsCommandList* commandList, const RenderGraphBarrier& barrier) const {
	if (!commandList) {
		return;
	}
	const ResourceRecord* resource = FindResource(barrier.resource);
	if (!resource || !resource->resource) {
		return;
	}
	const D3D12_RESOURCE_BARRIER d3dBarrier = InitResourceBarrier(resource->resource,
		barrier.beforeState,
		barrier.afterState);
	commandList->ResourceBarrier(1, &d3dBarrier);
}

void RenderGraph::SubmitBarriers(ID3D12GraphicsCommandList* commandList, const std::vector<RenderGraphBarrier>& barriers) const {
	if (!commandList || barriers.empty()) {
		return;
	}
	// Keep the very common small batch allocation-free. As before, skip
	// unresolved imports, then submit everything else in one ordered call.
	D3D12_RESOURCE_BARRIER localBatch[16];
	std::vector<D3D12_RESOURCE_BARRIER> overflowBatch;
	D3D12_RESOURCE_BARRIER* d3dBarriers=localBatch;
	if (barriers.size()>_countof(localBatch)) { overflowBatch.resize(barriers.size()); d3dBarriers=overflowBatch.data(); }
	UINT written=0;
	for (const RenderGraphBarrier& barrier : barriers) {
		const ResourceRecord* resource = FindResource(barrier.resource);
		if (!resource || !resource->resource) {
			continue;
		}
		d3dBarriers[written++]=InitResourceBarrier(resource->resource,
			barrier.beforeState,
			barrier.afterState);
	}
	if (written) {
		commandList->ResourceBarrier(written, d3dBarriers);
	}
}

void LogRenderGraphDebug(const RenderGraph& graph, const char* context, bool forceLog) {
	if (!ShouldLogRenderGraph(forceLog)) {
		return;
	}
	const std::string dump = graph.DumpDebug();
	printf("[RenderGraph] dump context=%s\n%s", context ? context : "<null>", dump.c_str());
}

void RememberLastRenderGraphDebugDump(const RenderGraph& graph) {
	gLastRenderGraphDump = graph.DumpDebug();
}

void LogLastRenderGraphDebugDump(const char* context, bool forceLog) {
	if (gLastRenderGraphDump.empty() || !ShouldLogRenderGraph(forceLog)) {
		return;
	}
	printf("[RenderGraph] last dump context=%s\n%s", context ? context : "<null>", gLastRenderGraphDump.c_str());
}
