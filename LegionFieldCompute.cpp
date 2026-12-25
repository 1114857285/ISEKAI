#include "LegionFieldCompute.h"
#include "D3D12ComputeBufferUtils.h"
#include "Direct3D12.h"
#include "LegionResidentMotion.h"
#include "PhysicsWorld.h"
#include "CharacterBodyContact.h"
#include "BattlefieldTargetBroadphase.h"
#include <algorithm>
#include <cmath>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>
#include <wrl/client.h>

namespace LegionField {
namespace {
using Microsoft::WRL::ComPtr;
constexpr auto owned = GpuResourceOwnerKind::FeatureOwned;
struct Counters {
    uint64_t steps = 0, jobs = 0, missed = 0, invalid = 0, late = 0;
    uint64_t scans = 0, selected = 0, requests = 0, steered = 0;
    uint64_t motions = 0, sent = 0, moved = 0, supported = 0, obstacle = 0, rejected = 0;
    uint64_t pairBatches = 0, checked = 0, pairs = 0, pushed = 0;
};
Counters stats;
const EcsWorld* owner = nullptr;
uint64_t battle = 0;
uint32_t serial = 0;

void Report(const char* phase) {
    std::printf("[LegionField] phase=%s visit=%llu steps=%llu submitted=%llu notReady=%llu invalid=%llu "
        "expired=%llu gpuTargets=%llu/%llu gpuSteering=%llu/%llu\n", phase, battle,
        stats.steps, stats.jobs, stats.missed, stats.invalid, stats.late,
        stats.selected, stats.scans, stats.steered, stats.requests);
    std::printf("[LegionWalk] phase=%s visit=%llu steps=%llu gpu=%llu/%llu moved=%llu grounded=%llu "
        "contactFallback=%llu rejected=%llu\n", phase, battle, stats.steps, stats.motions, stats.sent,
        stats.moved, stats.supported, stats.obstacle, stats.rejected);
    std::printf("[LegionContact] phase=%s visit=%llu batches=%llu gpuClear=%llu gpuPairs=%llu movedPairs=%llu\n",
        phase, battle, stats.pairBatches, stats.checked, stats.pairs, stats.pushed);
}

struct HardInput {
    float start[3], radius;
    float height;
    uint32_t id, generation, walk;
};
struct PairOutput {
    uint32_t epoch, self, partner, status;
    float selfEnd[2], partnerEnd[2];
};
struct Bounds { float minX, minZ, maxX, maxZ; };
static_assert(BattlefieldTargetSelection::StableBlocks::BlockSize == 32 && sizeof(Bounds) == 16);
static_assert(sizeof(HardInput) == 32 && sizeof(PairOutput) == 32);

D3D12_RESOURCE_BARRIER Change(ID3D12Resource* r, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = { r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after };
    return b;
}

// A single bounded mailbox. A busy slot is never overwritten. Map on the
// readback is persistent; the CPU doesn't touch the bytes until fence retirement.
struct Mailbox {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> commands;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline, pairPipeline;
    ComPtr<ID3D12Resource> upload, input, output, readback;
    void* write = nullptr;
    void* read = nullptr;
    uint64_t ticket = 0;
    bool broken = false;
    ~Mailbox() {
        if (write) upload->Unmap(0, nullptr);
        const D3D12_RANGE empty{0, 0};
        if (read) readback->Unmap(0, &empty);
        for (IUnknown* r : { static_cast<IUnknown*>(upload.Get()), static_cast<IUnknown*>(input.Get()),
            static_cast<IUnknown*>(output.Get()), static_cast<IUnknown*>(readback.Get()),
            static_cast<IUnknown*>(pipeline.Get()), static_cast<IUnknown*>(pairPipeline.Get()), static_cast<IUnknown*>(root.Get()) })
            if (r) UnregisterGpuResource(r);
    }
    bool Init(ID3D12Device* d, const wchar_t* shader, size_t inBytes, size_t outBytes) {
        device = d;
        D3D12_COMMAND_QUEUE_DESC q{};
        q.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
        if (FAILED(d->CreateCommandQueue(&q, IID_PPV_ARGS(&queue))) ||
            FAILED(d->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&allocator))) ||
            FAILED(d->CreateCommandList(0, q.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&commands))) ||
            FAILED(commands->Close()) || FAILED(d->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))))
            return false;
        queue->SetName(L"Isekai Legion Field Decisions");
        D3D12_ROOT_PARAMETER p[6]{};
        p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        p[0].Constants = {0, 0, 4};
        p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        p[3].Descriptor.ShaderRegister = 1;
        p[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        p[4].Descriptor.ShaderRegister = 2;
        p[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        p[5].Descriptor.ShaderRegister = 1;
        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters = 6;
        desc.pParameters = p;
        ComPtr<ID3DBlob> signature, bytecode, diagnostics;
        if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, nullptr)) ||
            FAILED(d->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&root))))
            return false;
        RegisterGpuResource(root.Get(), GpuResourceCategory::GlobalObject, owned, 0, "LegionField.Root", L"Legion Field Root");
        if (FAILED(D3DCompileFromFile(shader, nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0",
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &bytecode, &diagnostics))) {
            if (diagnostics) std::printf("[LegionField] shader: %s\n", static_cast<char*>(diagnostics->GetBufferPointer()));
            return false;
        }
        D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};
        ps.pRootSignature = root.Get();
        ps.CS = {bytecode->GetBufferPointer(), bytecode->GetBufferSize()};
        if (FAILED(d->CreateComputePipelineState(&ps, IID_PPV_ARGS(&pipeline)))) return false;
        RegisterGpuResource(pipeline.Get(), GpuResourceCategory::PipelineState, owned, 0, "LegionField.PSO", L"Legion Field Compute");
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = inBytes;
        rd.Height = rd.DepthOrArraySize = rd.MipLevels = rd.SampleDesc.Count = 1;
        rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const auto heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
        if (FAILED(d->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr, IID_PPV_ARGS(&upload)))) return false;
        RegisterGpuResource(upload.Get(), GpuResourceCategory::UploadBuffer, owned, inBytes, "LegionField.Upload", L"Legion Field Upload");
        input.Attach(D3D12CreateDefaultBuffer(inBytes, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST,
            owned, "LegionField.Input", L"Legion Field Actors"));
        output.Attach(D3D12CreateDefaultBuffer(outBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            owned, "LegionField.Output", L"Legion Field Output"));
        readback.Attach(D3D12CreateReadbackBuffer(outBytes, owned, "LegionField.Readback", L"Legion Field Decisions"));
        const D3D12_RANGE noRead{0,0};
        return input && output && readback && SUCCEEDED(upload->Map(0, &noRead, &write)) && write &&
            SUCCEEDED(readback->Map(0, nullptr, &read)) && read;
    }
    bool InitPairs() {
        ComPtr<ID3DBlob> code, errors;
        if (FAILED(D3DCompileFromFile(L"Res/legion_field_pair_cs.hlsl", nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
            "main", "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_IEEE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3,
            0, &code, &errors))) return false;
        D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};
        ps.pRootSignature = root.Get();
        ps.CS = {code->GetBufferPointer(), code->GetBufferSize()};
        if (FAILED(device->CreateComputePipelineState(&ps, IID_PPV_ARGS(&pairPipeline)))) return false;
        RegisterGpuResource(pairPipeline.Get(), GpuResourceCategory::PipelineState, owned, 0,
            "LegionField.Contact", L"Legion Field Contacts");
        return true;
    }
    bool Ready() {
        if (broken) return false;
        const uint64_t done = fence->GetCompletedValue();
        if (done == UINT64_MAX) broken = true;
        return !broken && done >= ticket;
    }
    bool Dispatch(const void* data, size_t inBytes, size_t outBytes, uint32_t count, uint32_t epoch, uint32_t groups,
        const void* extra = nullptr, uint32_t entries = 0, size_t stride = 0,
        const HardInput* actors = nullptr, uint32_t hardCount = 0) {
        if (!Ready()) return false;
        if (FAILED(allocator->Reset()) || FAILED(commands->Reset(allocator.Get(), pipeline.Get()))) {
            broken = true;
            return false;
        }
        std::memcpy(write, data, inBytes);
        const auto bodyBytes = entries * stride;
        if (bodyBytes) std::memcpy(static_cast<char*>(write) + inBytes, extra, bodyBytes);
        const auto actorBytes = hardCount * sizeof(HardInput);
        if (actorBytes) std::memcpy(static_cast<char*>(write) + inBytes + bodyBytes, actors, actorBytes);
        auto* cmd = commands.Get();
        cmd->CopyBufferRegion(input.Get(), 0, upload.Get(), 0, inBytes + bodyBytes + actorBytes);
        auto src = Change(input.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        auto dst = Change(output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->ResourceBarrier(1, &src);
        cmd->SetComputeRootSignature(root.Get());
        const uint32_t constants[] = { count, epoch, entries, hardCount };
        cmd->SetComputeRoot32BitConstants(0, 4, constants, 0);
        cmd->SetComputeRootShaderResourceView(3, input->GetGPUVirtualAddress() + (bodyBytes ? inBytes : 0));
        cmd->SetComputeRootShaderResourceView(1, input->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(2, output->GetGPUVirtualAddress());
        cmd->Dispatch(groups, 1, 1);
        if (actorBytes) {
            const auto barrier = D3D12MakeUavBarrier(output.Get());
            cmd->ResourceBarrier(1, &barrier);
            cmd->SetPipelineState(pairPipeline.Get());
            cmd->SetComputeRootShaderResourceView(4, input->GetGPUVirtualAddress() + inBytes + bodyBytes);
            cmd->SetComputeRootUnorderedAccessView(5, output->GetGPUVirtualAddress() + outBytes);
            cmd->Dispatch(hardCount, 1, 1);
            outBytes += hardCount * sizeof(PairOutput);
        }
        cmd->ResourceBarrier(1, &dst);
        cmd->CopyBufferRegion(readback.Get(), 0, output.Get(), 0, outBytes);
        std::swap(src.Transition.StateBefore, src.Transition.StateAfter);
        std::swap(dst.Transition.StateBefore, dst.Transition.StateAfter);
        cmd->ResourceBarrier(1, &src);
        cmd->ResourceBarrier(1, &dst);
        if (FAILED(cmd->Close())) { broken = true; return false; }
        ID3D12CommandList* lists[] = { cmd };
        queue->ExecuteCommandLists(1, lists);
        if (FAILED(queue->Signal(fence.Get(), ++ticket))) { broken = true; return false; }
        return true;
    }
    bool RetireAtShutdown() {
        if (!ticket || fence->GetCompletedValue() >= ticket || FAILED(device->GetDeviceRemovedReason())) return true;
        HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (event) {
            if (SUCCEEDED(fence->SetEventOnCompletion(ticket, event))) WaitForSingleObject(event, 500);
            CloseHandle(event);
        }
        return fence->GetCompletedValue() >= ticket || FAILED(device->GetDeviceRemovedReason());
    }
};
struct State {
    Mailbox gpu;
    std::unique_ptr<Mailbox> walking;
    bool walkingFailed = false;
    std::vector<LegionResidentMotion::MotionBody> bodies;
    std::vector<LegionResidentMotion::MotionRequest> walk;
    std::vector<HardInput> hard;
    std::vector<uint32_t> walkById, hardById;
    uint32_t pairEpoch = 0, walkSent = 0;
    const PairOutput* contacts = nullptr;
    std::vector<Actor> roster;
    std::vector<Bounds> bounds;
    std::vector<uint32_t> byId;
};
State* live = nullptr;
ID3D12Device* failed = nullptr;
}

void SetBattle(const EcsWorld* world, uint64_t visit) {
    if (world == owner && visit == battle) return;
    if (stats.steps) Report("exit");
    owner = world;
    battle = visit;
    stats = {};
    if (live) { live->pairEpoch = 0; live->contacts = nullptr; }
}

void Shutdown() {
    SetBattle(nullptr, 0);
    failed = nullptr;
    if (live && live->gpu.RetireAtShutdown() && (!live->walking || live->walking->RetireAtShutdown()))
        delete std::exchange(live, nullptr);
    if (live) {
        live->gpu.broken = true;
        std::printf("[LegionField] queue still in flight at shutdown; retaining one mailbox\n");
    }
}

bool WalkBatch::Begin(PhysicsWorld* world, bool allowed) {
    if (!allowed || !world || !live || live->walkingFailed || !battle) return false;
    if (!world->ExportLegionMotionSnapshot(live->bodies) || live->bodies.empty() || live->bodies.size() > 512) return false;
    if (!live->walking) {
        auto mailbox = std::make_unique<Mailbox>();
        if (!mailbox->Init(live->gpu.device.Get(), L"Res/legion_field_motor_cs.hlsl",
            (sizeof(LegionResidentMotion::MotionRequest) + sizeof(HardInput)) * Capacity + 512 * sizeof(LegionResidentMotion::MotionBody),
            (sizeof(MotorOutput) + sizeof(PairOutput)) * Capacity)) {
            live->walkingFailed = true;
            std::printf("[LegionWalk] init failed, retaining CPU motor\n");
            return false;
        }
        if (!mailbox->InitPairs()) std::printf("[LegionContact] pipeline unavailable, using ordered CPU contacts\n");
        live->walking = std::move(mailbox);
    }
    if (!live->walking->Ready()) return false;
    live->walk.clear();
    live->walk.reserve(Capacity);
    live->hard.clear();
    live->walkById.resize(live->byId.size());
    live->hardById.resize(live->byId.size());
    mOpen = true;
    return true;
}

bool WalkBatch::Append(const LegionResidentMotion::MotionRequest& input) {
    if (!mOpen || mCount >= Capacity) return false;
    if (input.entity < live->walkById.size()) live->walkById[input.entity] = mCount;
    live->walk.push_back(input);
    ++mCount;
    return true;
}

void BeginBodies(const EcsWorld* world) {
    if (live && owner == world) {
        live->pairEpoch = 0;
        live->contacts = nullptr;
    }
}

void WalkBatch::AddBody(const CharacterBodyContact::Body& b, uint32_t generation) {
    if (!mOpen || !live->walking->pairPipeline || b.id >= live->walkById.size() ||
        live->hard.size() >= Capacity) return;
    const auto index = live->walkById[b.id];
    if (index >= mCount) return;
    const auto& q = live->walk[index];
    if (q.entity != b.id || q.generation != generation) return;
    live->hardById[b.id] = static_cast<uint32_t>(live->hard.size());
    live->hard.push_back({{b.start.x, b.start.y, b.start.z}, b.radius, b.height, b.id, generation, index});
}

bool ClaimBodies(const EcsWorld* world) {
    if (!live || owner != world || !battle || !live->pairEpoch || live->contacts || !live->walking->Ready()) return false;
    live->contacts = reinterpret_cast<const PairOutput*>(static_cast<const MotorOutput*>(live->walking->read) + live->walkSent);
    ++stats.pairBatches;
    return true;
}

static const PairOutput* Match(const CharacterBodyContact::Body& b, uint32_t generation) {
    if (b.id >= live->hardById.size()) return nullptr;
    const auto index = live->hardById[b.id];
    if (index >= live->hard.size()) return nullptr;
    const auto& h = live->hard[index];
    if (h.id != b.id || h.generation != generation || h.radius != b.radius || h.height != b.height ||
        h.start[0] != b.start.x || h.start[1] != b.start.y || h.start[2] != b.start.z) return nullptr;
    const auto& predicted = static_cast<const MotorOutput*>(live->walking->read)[h.walk];
    if (predicted.epoch != live->pairEpoch || predicted.id != b.id || predicted.generation != generation ||
        b.end.x != predicted.root[0] || b.end.y != predicted.root[1] || b.end.z != predicted.root[2]) return nullptr;
    const auto& c = live->contacts[index];
    return c.epoch == live->pairEpoch && c.self == b.id && c.status ? &c : nullptr;
}

bool ResolvePair(CharacterBodyContact::Body& a, uint32_t ga, CharacterBodyContact::Body& b, uint32_t gb, bool& changed) {
    const auto* ca = Match(a, ga);
    if (!ca) return false;
    const auto* cb = Match(b, gb);
    if (!cb) return false;
    if (ca->status == 1 && cb->status == 1) { ++stats.checked; return true; }
    if (ca->status != 3 || cb->status != 2 || ca->partner != b.id || cb->partner != a.id) return false;
    const float da = std::hypot(ca->selfEnd[0] - a.end.x, ca->selfEnd[1] - a.end.z);
    const float db = std::hypot(ca->partnerEnd[0] - b.end.x, ca->partnerEnd[1] - b.end.z);
    if (!std::isfinite(da + db)) return false;
    ++stats.pairs;
    if (da + db > 1e-5f) { changed = true; ++stats.pushed; }
    a.end.x = ca->selfEnd[0]; a.end.z = ca->selfEnd[1];
    b.end.x = ca->partnerEnd[0]; b.end.z = ca->partnerEnd[1];
    return true;
}

void WalkBatch::Submit() {
    if (!mOpen || mSubmitted || !mCount) return;
    mSubmitted = mCount;
    stats.sent += mCount;
    if (++serial == 0) ++serial;
    if (live->walking->Dispatch(live->walk.data(), mCount * sizeof(LegionResidentMotion::MotionRequest),
        mCount * sizeof(MotorOutput), mCount, serial, (mCount + 63) / 64,
        live->bodies.data(), static_cast<uint32_t>(live->bodies.size()), sizeof(LegionResidentMotion::MotionBody),
        live->hard.data(), static_cast<uint32_t>(live->hard.size()))) {
        mEpoch = serial;
        live->pairEpoch = live->hard.empty() ? 0u : serial;
        live->walkSent = mCount;
    }
}

const LegionResidentMotion::MotionRequest& WalkBatch::Request(uint32_t i) const {
    return live->walk[i];
}

const MotorOutput* WalkBatch::Poll(uint32_t i) {
    if (!mEpoch || i >= mSubmitted) return nullptr;
    if (!mReady && (i % 32 == 0)) mReady = live->walking->Ready();
    if (!mReady) return nullptr;
    const auto& r = static_cast<const MotorOutput*>(live->walking->read)[i];
    const auto& q = live->walk[i];
    if (r.id != q.entity || r.generation != q.generation || r.epoch != mEpoch ||
        !std::isfinite(r.velocity[0]) || !std::isfinite(r.velocity[1]) ||
        !std::isfinite(r.root[0]) || !std::isfinite(r.root[1]) || !std::isfinite(r.root[2]) ||
        !std::isfinite(r.travel) || r.travel < 0.f) {
        ++stats.rejected;
        return nullptr;
    }
    // Contact-dependent steering opens fresh side probes. Run the original
    // solver for the complete actor instead of mixing two partial responses.
    if (r.flags & (LegionResidentMotion::ExpectedFirstHit | LegionResidentMotion::ExpectedPenetration)) {
        ++stats.obstacle;
        return nullptr;
    }
    return &r;
}

void WalkBatch::Accepted(const MotorOutput& r) {
    ++stats.motions;
    if (r.travel > 0.0001f) ++stats.moved;
    if (r.flags & LegionResidentMotion::ExpectedSupport) ++stats.supported;
}

Step::Step(const EcsWorld* world, size_t count, bool allowed) {
    if (!allowed || !battle || world != owner || !count || count > Capacity) return;
    auto* device = GetDirect3DDevice();
    if (!device || failed == device || IsDirect3DDeviceRemoved()) return;
    if (live && live->gpu.device.Get() != device) {
        if (!live->gpu.RetireAtShutdown() || (live->walking && !live->walking->RetireAtShutdown())) return;
        delete std::exchange(live, nullptr);
    }
    if (!live) {
        auto state = std::make_unique<State>();
        if (!state->gpu.Init(device, L"Res/legion_field_cs.hlsl", Capacity * sizeof(Actor) + Capacity / 32 * sizeof(Bounds),
            Capacity * sizeof(Decision))) {
            std::printf("[LegionField] init failed, retaining CPU\n");
            failed = device;
            return;
        }
        live = state.release();
    }
    ++stats.steps;
    if (!live->gpu.Ready()) { ++stats.late; return; }
    live->roster.assign(count, Actor{});
    mRows = live->roster.data();
    mCount = static_cast<uint32_t>(count);
}

void Step::Submit(const BattlefieldTargetSelection::StableBlocks& blocks) {
    if (!mRows || blocks.Size() != mCount) return;
    auto& bounds = live->bounds;
    bounds.resize((mCount + 31) / 32);
    for (size_t i = 0; i < bounds.size(); ++i) {
        const auto& b = blocks.BlockAt(i);
        bounds[i] = b.initialized && b.finite ? Bounds{b.minX, b.minZ, b.maxX, b.maxZ} :
            Bounds{-FLT_MAX, -FLT_MAX, FLT_MAX, FLT_MAX};
    }
    uint32_t highest = 0;
    for (const Actor& a : live->roster) highest = (std::max)(highest, a.id);
    if (highest > 1024 * 1024) return;
    auto& index = live->byId;
    if (index.size() <= highest) index.resize(highest + 1);
    for (uint32_t i = 0; i < mCount; ++i) index[mRows[i].id] = i;
    if (++serial == 0) ++serial;
    if (live->gpu.Dispatch(mRows, mCount * sizeof(Actor), mCount * sizeof(Decision), mCount, serial, mCount,
        bounds.data(), static_cast<uint32_t>(bounds.size()), sizeof(Bounds))) {
        mEpoch = serial;
        ++stats.jobs;
    } else {
        ++stats.late;
    }
}

const Decision* Step::Lookup(uint32_t id, uint32_t generation, uint32_t flag, float x, float z,
        float frontX, float frontZ, uint32_t preferredId, uint32_t preferredGeneration) {
    if (!mEpoch) return nullptr;
    if (flag == Scan) ++stats.scans; else ++stats.requests;
    if (!mResults) {
        if (!mPollCountdown) {
            if (live->gpu.Ready()) mResults = static_cast<const Decision*>(live->gpu.read);
            else mPollCountdown = 15;
        } else --mPollCountdown;
        if (!mResults) { ++stats.missed; return nullptr; }
    }
    if (id >= live->byId.size()) return nullptr;
    const auto i = live->byId[id];
    if (i >= mCount) return nullptr;
    const auto& a = mRows[i];
    if (a.id != id || a.generation != generation || !(a.flags & flag) || a.x != x || a.z != z ||
        a.frontX != frontX || a.frontZ != frontZ || (flag == Scan &&
        (preferredId != a.preferredId || preferredGeneration != a.preferredGeneration))) return nullptr;
    const auto& r = mResults[i];
    if (r.epoch != mEpoch || r.id != id || r.generation != generation) { ++stats.invalid; return nullptr; }
    if (!(r.flags & flag)) return nullptr;
    if (flag == Steer && (!std::isfinite(r.pushX) || !std::isfinite(r.pushZ) || r.contacts > 8 ||
        r.awareness > 8 || !(r.contactScale >= 0.42f && r.contactScale <= 1.f))) { ++stats.invalid; return nullptr; }
    return &r;
}

void Step::Accepted(uint32_t flag) {
    if (flag == Scan) ++stats.selected;
    else ++stats.steered;
}

Step::~Step() {
    if (mRows && (stats.steps == 1 || stats.steps % 120 == 0)) Report("active");
}
}
