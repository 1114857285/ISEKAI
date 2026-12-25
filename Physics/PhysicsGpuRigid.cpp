// AI_NAV_PHYSICS_GPU_RIGID
#include "PhysicsGpuRigid.h"
#include "PhysicsParallel.h"

#include "../DxrPixelShader.h"
#include "../CrownShader.h"
#include <DirectXPackedVector.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>

namespace Phys {
namespace {
// Keep in sync with the #defines at the top of Res/physics_rigid.hlsl.
constexpr unsigned kThreads = 64, kPairsPerBody = 32, kLoadsPerBody = 32, kInlineEdges = 16;
constexpr unsigned kEventPage = 512;   // also passed to DXC for the two 64-bit predicates
constexpr unsigned kMaxColors = GpuRigidSolver::MaxColors, kColorRounds = 12, kBuckets = 262144, kGridLevels = 6;   // the page macros say six (RIGID_SIX_LEVELS)
constexpr unsigned kPairBytes = 16, kContactBytes = 96;
// physics_rigid.hlsl STAT_HIST: contact histogram (16) and largest per colour (MAX_COLORS).
constexpr unsigned kStatHist = 16 + 128 + 1 + 1024, kStatExtra = 16 + GpuRigidSolver::MaxColors + 2 * kGridLevels + 4;   // + STAT_REACH, STAT_SCAN
// physics_rigid.hlsl STAT_TRACE: after the profile statistics.
constexpr unsigned kStatTrace = kStatHist + kStatExtra, kTraceStride = 20;
// physics_rigid.hlsl STAT_BUSY: four words for each of 16 passes (profiler build).
constexpr unsigned kStatBusy = kStatTrace + kTraceStride * GpuRigidSolver::MaxTraces + 32, kBusyWords = 64;
// BIN_COUNT, BIN_START and BIN_GROUPS (AI_NAV_PHYSICS_GPU_BINS): 32 lists of 8 bins, then the groups of each list.
constexpr unsigned kStatGroups = kStatBusy + kBusyWords + 2 * 8 * 32;
constexpr const char* kEntries[] = {"Predict", "ClearGrid", "Insert", "FindPairs", "Narrow", "ColorPick", "ColorCommit",
                                    "ColorHistogram", "ColorPrefix", "ColorScatter", "Primal", "Dual", "Finish", "InitPairs", "Wake", "SortIncoming",
                                    "TerrainWake", "ApplyEdits", "Loads", "ApplyForces", "ClearEvents",
                                    "JointPrepare", "SleepInit", "SleepSpread", "SleepCopy", "SleepApply", "LargeCount", "PackSpread", "GridScanBlocks", "GridScanPartials", "GridScatter", "TraceClear", "TraceFirst", "TraceWinner", "TraceOut", "RebaseAdds", "Sift"};

// A fresh lab trial must replace all body and contact state. Reuse only
// DXIL. Hash and compile the same snapshot even if the file is edited
// while DXC is compiling the 37 entry points.
constexpr wchar_t rigidFile[] = L"Res/physics_rigid.hlsl";
struct RigidCodeCache {
    Microsoft::WRL::ComPtr<ID3DBlob> file;
    DxcBuffer source{};
    std::wstring directory;
    std::string inputs;

    explicit RigidCodeCache(const std::wstring& abi) {
        const auto dir = CrownShader::Directory();
        if (dir.empty() || FAILED(D3DReadFileToBlob(rigidFile, &file))) return;
        const std::string_view text(static_cast<const char*>(file->GetBufferPointer()), file->GetBufferSize());
        // This kernel has no include files. If a directive can introduce
        // other inputs, use normal DXC compilation with its include handler.
        // The rest only picks among the text that is hashed. (An allow-list
        // without #else had turned the cache off: two seconds of every start.)
        if (text.find('\0') != text.npos) return;
        for (auto i = text.find('#'); i != text.npos; i = text.find('#', i + 1)) {
            const auto word = text.find_first_not_of(" \t", i + 1);
            if (word == text.npos || text.compare(word, 7, "include")) continue;
            std::printf("[CrownDXC] not cached: the kernel includes other files\n");
            return;
        }
        inputs = "RigidDXC1 cs_6_0 -HV 2021 -O3 -WX";
        CrownShader::Digest digest;
        if (!CrownShader::AppendCompiler(inputs, DxrPixelShader::CompilerModule()) ||
            !CrownShader::Hash(file->GetBufferPointer(), file->GetBufferSize(), digest)) return;
        inputs.append(reinterpret_cast<const char*>(abi.c_str()), (abi.size() + 1) * sizeof(wchar_t));
        inputs.append(reinterpret_cast<const char*>(digest.data()), digest.size());
        source = {file->GetBufferPointer(), file->GetBufferSize(), DXC_CP_UTF8};
        directory = dir;
    }
};

D3D12_RESOURCE_BARRIER TransitionBarrier(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = from;
    b.Transition.StateAfter = to;
    return b;
}
void Rotate(const float q[4], const double v[3], double out[3]) {
    // v + 2w(u x v) + 2u x (u x v), u = q.xyz
    const double ux = q[0], uy = q[1], uz = q[2], w = q[3];
    const double tx = 2 * (uy * v[2] - uz * v[1]), ty = 2 * (uz * v[0] - ux * v[2]), tz = 2 * (ux * v[1] - uy * v[0]);
    out[0] = v[0] + w * tx + (uy * tz - uz * ty);
    out[1] = v[1] + w * ty + (uz * tx - ux * tz);
    out[2] = v[2] + w * tz + (ux * ty - uy * tx);
}
} // namespace

void MakeCompoundBody(const RestBox* boxes, unsigned count, const BodyPose& pose, float friction, bool moving,
                      std::vector<GpuShape>& shapes, GpuBody& out, float comRest[3]) {
    out = {};
    double mass = 0, com[3] = {0, 0, 0};
    for (unsigned i = 0; i < count; ++i) {
        const auto& b = boxes[i];
        const double sx = b.hi[0] - b.lo[0], sy = b.hi[1] - b.lo[1], sz = b.hi[2] - b.lo[2];
        const double m = b.density * sx * sy * sz;
        mass += m;
        for (int k = 0; k < 3; ++k) com[k] += m * 0.5 * (b.lo[k] + b.hi[k]);
    }
    if (mass > 0) for (double& c : com) c /= mass;
    // Inertia tensor about the centre of mass: box tensors plus parallel axis.
    double radius2 = 0;
    double I[3][3] = {};
    for (unsigned i = 0; i < count; ++i) {
        const auto& b = boxes[i];
        const double s[3] = {b.hi[0] - b.lo[0], b.hi[1] - b.lo[1], b.hi[2] - b.lo[2]};
        const double m = b.density * s[0] * s[1] * s[2];
        const double d[3] = {0.5 * (b.lo[0] + b.hi[0]) - com[0], 0.5 * (b.lo[1] + b.hi[1]) - com[1],
                             0.5 * (b.lo[2] + b.hi[2]) - com[2]};
        I[0][0] += m * (s[1] * s[1] + s[2] * s[2]) / 12.0;
        I[1][1] += m * (s[0] * s[0] + s[2] * s[2]) / 12.0;
        I[2][2] += m * (s[0] * s[0] + s[1] * s[1]) / 12.0;
        const double dd = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) I[r][c] += m * ((r == c ? dd : 0.0) - d[r] * d[c]);
        // Contact box shrinks like FractureDynamics; mass is unchanged.
        const double hmin = 0.5 * std::min({s[0], s[1], s[2]});
        const double gap = moving ? std::min(0.032, 0.09 * hmin) : 0.0;
        GpuShape shape{};
        for (int k = 0; k < 3; ++k) {
            shape.center[k] = float(d[k]);
            shape.half[k] = float(0.5 * s[k] - gap);
        }
        // These boxes share the body's rest axes. The farthest corner
        // from the COM takes the sign of each centre coordinate. Use the
        // actual, shrunken float geometry, then rotate the aggregate only.
        double corner2 = 0;
        for (int k = 0; k < 3; ++k) {
            const double reach = std::abs(double(shape.center[k])) + shape.half[k];
            if (reach > out.half[k]) {
                out.half[k] = float(reach);
                if (out.half[k] < reach)
                    out.half[k] = std::nextafter(out.half[k], out.half[k] + out.half[k]);
            }
            corner2 += reach * reach;
        }
        radius2 = std::max(radius2, corner2);
        shapes.push_back(shape);
    }
    double comWorld[3];
    Rotate(pose.rotation, com, comWorld);
    for (int k = 0; k < 3; ++k) {
        out.x[k] = float(pose.origin[k] + comWorld[k]);
        out.v[k] = pose.velocity[k];
        out.w[k] = pose.angular[k];
        comRest[k] = float(com[k]);
    }
    out.x[3] = moving ? float(mass) : 0.f;
    for (int k = 0; k < 4; ++k) out.q[k] = pose.rotation[k];
    out.v[3] = friction;
    out.half[3] = float(std::sqrt(radius2));
    if (double(out.half[3]) * out.half[3] < radius2)
        out.half[3] = std::nextafter(out.half[3], out.half[3] + out.half[3]);
    out.inertia[0] = float(I[0][0]); out.inertia[1] = float(I[1][1]); out.inertia[2] = float(I[2][2]);
    out.inertia[3] = 1.f;
    out.inertiaOff[0] = float(I[0][1]); out.inertiaOff[1] = float(I[0][2]); out.inertiaOff[2] = float(I[1][2]);
    out.shape[0] = std::uint32_t(shapes.size() - count);
    out.shape[1] = count;
}

void MakeCapsuleBody(float radius, float halfSegment, float mass, const BodyPose& pose, float friction,
                     std::uint32_t flags, std::vector<GpuShape>& shapes, GpuBody& out) {
    out = {};
    GpuShape s{};
    s.center[3] = float(ShapeType::Capsule);
    s.half[0] = radius; s.half[1] = halfSegment;
    shapes.push_back(s);
    // Solid capsule inertia: cylinder plus two hemispheres (about the centre).
    const double r = radius, hl = halfSegment, L = 2 * hl;
    const double vc = 3.14159265358979 * r * r * L, vs = 4.0 / 3.0 * 3.14159265358979 * r * r * r;
    const double m = mass > 0 ? mass : 1.0;
    const double mc = m * vc / (vc + vs), ms = m - mc;
    const double iy = mc * r * r / 2 + ms * 2 * r * r / 5;
    const double ix = mc * (r * r / 4 + L * L / 12) + ms * (2 * r * r / 5 + hl * hl + 3 * hl * r / 4);
    for (int k = 0; k < 3; ++k) { out.x[k] = pose.origin[k]; out.v[k] = pose.velocity[k]; out.w[k] = pose.angular[k]; }
    for (int k = 0; k < 4; ++k) out.q[k] = pose.rotation[k];
    out.x[3] = mass > 0 && !(flags & BodyKinematic) ? mass : 0.f;
    out.v[3] = friction;
    out.half[0] = out.half[2] = radius;
    out.half[1] = out.half[3] = radius + halfSegment;
    out.inertia[0] = float(ix); out.inertia[1] = float(iy); out.inertia[2] = float(ix); out.inertia[3] = 1.f;
    out.shape[0] = std::uint32_t(shapes.size() - 1);
    out.shape[1] = 1;
    out.shape[2] = flags & (BodyKinematic | BodyNoRotation | BodyAwake);
}

bool GpuRigidSolver::Allocate(Buffer b, std::uint64_t bytes) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = std::max<std::uint64_t>(bytes, 256);
    desc.Height = 1; desc.DepthOrArraySize = 1; desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON,
                                                nullptr, IID_PPV_ARGS(&buffers_[b])))) return false;
    // Named for DRED page-fault reports (same order as the Buffer enum).
    static const wchar_t* const names[] = {L"Rigid.Bodies", L"Rigid.GridHead", L"Rigid.PairsA", L"Rigid.ContactsA", L"Rigid.PairsB",
                                           L"Rigid.ContactsB", L"Rigid.Incoming", L"Rigid.ColorData", L"Rigid.Stats", L"Rigid.Shapes",
                                           L"Rigid.Terrain", L"Rigid.Edits", L"Rigid.EditShapes", L"Rigid.Forces", L"Rigid.Events",
                                           L"Rigid.Impact", L"Rigid.Joints", L"Rigid.JointList", L"Rigid.Packs"};
    static_assert(sizeof(names) / sizeof(names[0]) == BufferCount, "name every buffer");
    buffers_[b]->SetName(names[b]);
    return true;
}

bool GpuRigidSolver::Init(ID3D12Device* device, unsigned capacity, unsigned shapeCapacity, const GpuRigidSettings& settings) {
    if (!device || !capacity || !shapeCapacity) return false;
    device_ = device;
    capacity_ = capacity;
    shapeCapacity_ = shapeCapacity;
    settings_ = settings;
    contactCapacity_ = capacity * std::max(1u, settings.contactsPerBody);

    D3D12_ROOT_PARAMETER params[2 + BufferCount]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants = {0, 0, sizeof(Params) / 4};
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].Constants = {1, 0, 4};   // colour, step index, slot capacity, Primal groups
    for (unsigned i = 0; i < BufferCount; ++i) {
        params[2 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        params[2 + i].Descriptor.ShaderRegister = i;
    }
    D3D12_ROOT_SIGNATURE_DESC rootDesc{};
    rootDesc.NumParameters = 2 + BufferCount;
    rootDesc.pParameters = params;
    Microsoft::WRL::ComPtr<ID3DBlob> blob, error;
    if (FAILED(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error)) ||
        FAILED(device_->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root_)))) {
        std::printf("[GpuRigid] root signature failed\n");
        return false;
    }
    static_assert(_countof(kEntries) == KernelCount);
    const auto start = GetTickCount64();
    const auto abi = (settings.debugFlags & AuditContacts ? L"RIGID_AUDIT6_PAGE=" : std::getenv("DX12_PHYSICS_KERNEL_PROFILE") ? L"RIGID_LANES6_PAGE=" :
                      settings.floats ? L"RIGID_FLOAT6_PAGE=" : L"RIGID_REST6_PAGE=") + std::to_wstring(kEventPage);
    const RigidCodeCache cache(abi);
    unsigned hits = 0;
    for (unsigned k = 0; k < KernelCount; ++k) {
        // DXC, as the DXR path: FXC took about five minutes on Narrow (its
        // contact arrays), DXC compiles all kernels in a few seconds. HLSL
        // 2021: "valid ? buf[k] : 0" and "a && buf[k]" must not read buf[k]
        // when the guard fails. Under 2018 both sides ran, and a guarded
        // out-of-range read through a root UAV (no bounds) hung the GPU.
        wchar_t entry[64] = {};
        for (unsigned c = 0; kEntries[k][c] && c + 1 < 64; ++c) entry[c] = wchar_t(kEntries[k][c]);
        D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};
        ps.pRootSignature = root_.Get();
        CrownShader::Digest key;
        std::wstring path;
        if (!cache.directory.empty()) {
            auto inputs = cache.inputs + kEntries[k];
            if (CrownShader::Hash(inputs.data(), inputs.size(), key)) {
                path = cache.directory + L"Rigid." + entry + L".dxil";
                Microsoft::WRL::ComPtr<ID3DBlob> cached, messages;
                if (CrownShader::Read(path, key, &cached, &messages)) {
                    ps.CS = {cached->GetBufferPointer(), cached->GetBufferSize()};
                    if (SUCCEEDED(device_->CreateComputePipelineState(&ps, IID_PPV_ARGS(&pso_[k])))) {
                        ++hits;
                        continue;
                    }
                }
            }
        }
        // The event page size controls both buffer allocation and shader layout.
        const auto code = DxrPixelShader::CompileEntry(rigidFile, L"cs_6_0", abi.c_str(), "GpuRigid", entry, L"2021",
                                                       cache.directory.empty() ? nullptr : &cache.source);
        if (!code) {
            std::printf("[GpuRigid] %s: compile failed (dxcompiler.dll found?)\n", kEntries[k]);
            return false;
        }
        ps.CS = {code->GetBufferPointer(), code->GetBufferSize()};
        if (FAILED(device_->CreateComputePipelineState(&ps, IID_PPV_ARGS(&pso_[k])))) return false;
        if (!path.empty()) CrownShader::Write(path, key, code.Get(), nullptr);
    }
    if (!cache.directory.empty()) std::printf("[CrownDXC] rigid cached=%u/%u pipelines=%llu ms\n",
                                             hits, unsigned(KernelCount), GetTickCount64() - start);
    profile_ = std::getenv("DX12_PHYSICS_KERNEL_PROFILE") != nullptr;
    if (profile_) {
        D3D12_QUERY_HEAP_DESC qh{};
        qh.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        qh.Count = kProfileQueries;
        D3D12_HEAP_PROPERTIES rb{};
        rb.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = 8ull * kProfileQueries + 4ull * (MaxColors + kStatExtra + kBusyWords);   // timestamps, then colour sizes and histograms
        rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.SampleDesc.Count = 1;
        rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(device_->CreateQueryHeap(&qh, IID_PPV_ARGS(&profileHeap_))) ||
            FAILED(device_->CreateCommittedResource(&rb, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                    IID_PPV_ARGS(&profileBack_))))
            profile_ = false;
    }
    const std::uint64_t n = capacity;
    // One incoming endpoint per non-empty contact pair, at most two
    // endpoints per joint. Reuse the consumed force lists as link storage.
    const std::uint64_t edges = contactCapacity_ + 2ull * settings.jointCapacity;
    const auto scratch = std::max(n * kLoadsPerBody, 2 * edges);
    return Allocate(Bodies, n * sizeof(GpuBody)) && Allocate(GridHead, 4ull * (2ull * 2 * kBuckets * kGridLevels + 2 * kBuckets * kGridLevels / 1024 + 64) + (56 + 36 + 32) * n) &&   // cells, sorted bodies, then PAIR_ITEMS
           Allocate(PairsA, n * kPairsPerBody * kPairBytes) && Allocate(PairsB, n * kPairsPerBody * kPairBytes) &&
           Allocate(ContactsA, std::uint64_t(contactCapacity_) * kContactBytes) &&
           Allocate(ContactsB, std::uint64_t(contactCapacity_) * kContactBytes) &&
           Allocate(Incoming, 4ull * (5 * n + scratch)) &&   // load counts, push-out, pair counts, load lists / links
           Allocate(ColorData, 4ull * 4 * n) &&                       // colour, tentative, list, weight
           Allocate(Stats, 4ull * (kStatGroups + PrimalLists +
                                   ((settings.debugFlags & AuditContacts) ? AfterWords : 0u))) &&
           Allocate(Shapes, std::uint64_t(shapeCapacity) * sizeof(GpuShape)) &&
           Allocate(Terrain, 4ull * (16 + 2ull * settings.terrainSamples)) &&   // heights, then stamps
           Allocate(Edits, n * sizeof(EditRecord)) &&
           Allocate(EditShapes, std::uint64_t(shapeCapacity) * sizeof(GpuShape)) &&
           Allocate(Forces, 16ull * (1 + 4 * MaxFields + 6ull * settings.loadCapacity + (settings.floats ? 4ull * n : 0ull))) &&
           Allocate(Events, sizeof(Event) * std::uint64_t(std::max(1u, settings.eventCapacity))) &&
           Allocate(Impact, 4ull * (8 + 2ull * n)) &&
           Allocate(Joints, 16ull * (1 + 6ull * std::max(1u, settings.jointCapacity))) &&
           Allocate(JointList, 4ull * (2 * (2 + kInlineEdges) * n + edges)) &&  // two sorted rows per body plus shared space
           Allocate(Packs, 4ull * 8 * n);             // rest packing state (physics_rigid.hlsl PACK_STRIDE)
}

GpuRigidSolver::UploadPage GpuRigidSolver::NewUploadPage(std::uint64_t bytes) {
    UploadPage page;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes; desc.Height = 1; desc.DepthOrArraySize = 1; desc.MipLevels = 1;
    desc.SampleDesc.Count = 1; desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                nullptr, IID_PPV_ARGS(&page.resource))))
        return {};
    const D3D12_RANGE noReads{0, 0};
    void* mapped = nullptr;
    if (FAILED(page.resource->Map(0, &noReads, &mapped)) || !mapped) return {};
    page.mapped = static_cast<std::uint8_t*>(mapped);
    page.size = bytes;
    return page;
}

GpuRigidSolver::UploadSlice GpuRigidSolver::ReserveUpload(std::uint64_t bytes, RecentUploads& standalone) {
    if (!bytes) return {};
    if (!recording_) {
        // Isolated solver calls have no frame fence. Give each operation
        // its own source, following the existing retention contract.
        auto page = NewUploadPage(bytes);
        if (!page.mapped) return {};
        standalone.push_back(page.resource);
        while (standalone.size() > 8) standalone.pop_front();
        return {page.resource.Get(), page.mapped, 0};
    }
    // Same write-only mapping and bump allocation as the renderer,
    // with a separate lifetime per compute slot. CopyBufferRegion only
    // needs byte offsets. Keep start addresses aligned for CPU writes.
    UploadPage* spare = nullptr;
    for (auto& page : recording_->pages) {
        const auto offset = (page.used + 15ull) & ~15ull;
        if (offset <= page.size && bytes <= page.size - offset) {
            page.used = offset + bytes;
            return {page.resource.Get(), page.mapped + offset, offset};
        }
        if (!page.used && (!spare || spare->size < page.size)) spare = &page;
    }
    constexpr std::uint64_t pageBytes = 1u << 20;
    auto page = NewUploadPage(std::max(bytes, pageBytes));
    if (!page.mapped) return {};
    page.used = bytes;
    // A larger map may grow the same slot repeatedly. Replace an unused
    // undersized page once its fence has passed, preserving active slices.
    if (spare) *spare = page;
    else recording_->pages.push_back(page);
    return {page.resource.Get(), page.mapped, 0};
}

bool GpuRigidSolver::Stage(ID3D12GraphicsCommandList* cmd, Buffer target, const void* data, std::uint64_t bytes,
                           Microsoft::WRL::ComPtr<ID3D12Resource>& upload) {
    auto page = NewUploadPage(bytes);
    if (!page.mapped) return false;
    upload = page.resource;
    std::memcpy(page.mapped, data, bytes);
    Transition(cmd, target, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
    cmd->CopyBufferRegion(buffers_[target].Get(), 0, upload.Get(), 0, bytes);
    Transition(cmd, target, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    return true;
}

bool GpuRigidSolver::Upload(ID3D12GraphicsCommandList* cmd, const std::vector<GpuBody>& bodies,
                            const std::vector<GpuShape>& shapes) {
    // An empty world is fine (a game starts with no debris); bodies arrive through Add.
    if (!cmd || bodies.size() > capacity_ || shapes.size() > shapeCapacity_) return false;
    for (const auto& b : bodies)
        if (b.shape[1] == 0 || b.shape[0] + b.shape[1] > shapes.size()) return false;  // every body needs valid shapes
    if (!initialised_) {
        // Committed buffers start zeroed in COMMON. Move everything to UAV once.
        std::vector<D3D12_RESOURCE_BARRIER> toUav;
        for (unsigned b = 0; b < BufferCount; ++b)
            toUav.push_back(TransitionBarrier(buffers_[b].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
        cmd->ResourceBarrier(UINT(toUav.size()), toUav.data());
    }
    if ((!bodies.empty() && !Stage(cmd, Bodies, bodies.data(), bodies.size() * sizeof(GpuBody), upload_)) ||
        (!shapes.empty() && !Stage(cmd, Shapes, shapes.data(), shapes.size() * sizeof(GpuShape), uploadShapes_)))
        return false;
    count_ = unsigned(bodies.size());
    generation_.assign(count_, 0);
    for (unsigned i = 0; i < count_; ++i) generation_[i] = bodies[i].shape[3];
    kinematicPose_.assign(count_, {});
    for (unsigned i = 0; i < count_; ++i)
        if (bodies[i].shape[2] & BodyKinematic) {
            kinematicPose_[i].set = true;
            for (int k = 0; k < 3; ++k) kinematicPose_[i].x[k] = bodies[i].x[k];
            for (int k = 0; k < 4; ++k) kinematicPose_[i].q[k] = bodies[i].q[k];
        }
    primalKnown_ = false; fields_.clear(); freeLoads_.Clear(); loadEnds_.clear(); loadHigh_ = 0; pendingLoads_.clear();
    afloat_.clear(); afloatPages_.clear(); afloatEnd_ = 0;
    freeJoints_.clear(); jointHigh_ = 0; pendingJoints_.clear();
    jointsDirty_ = true;   // empty joint header before the first step
    forcesDirty_ = true;   // write an empty header before the first step
    // Edit bookkeeping restarts from this set.
    slotShapes_.assign(count_, {});
    for (unsigned i = 0; i < count_; ++i) slotShapes_[i] = {bodies[i].shape[0], bodies[i].shape[1]};
    freeSlots_ = {};
    freeShapes_.clear();
    shapeHigh_ = unsigned(shapes.size());
    pendingEdits_.clear(); pendingShapes_.clear(); pendingShapeRanges_.clear(); pendingFree_.clear(); pendingEditIndex_.clear();
    // Empty both pair buffers so the first warm start finds nothing.
    Params p{};
    p.bodyCount = count_;
    cmd->SetComputeRootSignature(root_.Get());
    cmd->SetComputeRoot32BitConstants(0, sizeof(Params) / 4, &p, 0);
    { const UINT pass0[3] = {0u, UINT(steps_), capacity_}; cmd->SetComputeRoot32BitConstants(1, 3, pass0, 0); }   // slotCapacity for merged buffers
    cmd->SetComputeRootUnorderedAccessView(2 + 2, buffers_[PairsA]->GetGPUVirtualAddress());   // u2 pairs
    cmd->SetComputeRootUnorderedAccessView(2 + 4, buffers_[PairsB]->GetGPUVirtualAddress());   // u4 pairsPrev
    cmd->SetPipelineState(pso_[InitPairs].Get());
    cmd->Dispatch((capacity_ * kPairsPerBody + kThreads - 1) / kThreads, 1, 1);   // every slot an add may reuse
    Barrier(cmd);
    steps_ = 0;
    initialised_ = true;
    ResetEvents(cmd);
    return true;
}

// AI_NAV_PHYSICS_GPU_EVENTS
void GpuRigidSolver::ResetEvents(ID3D12GraphicsCommandList* cmd) {
    if (!initialised_ || !cmd) return;
    Params p{};
    p.bodyCount = std::max(1u, settings_.eventCapacity);   // ClearEvents reads the capacity here
    cmd->SetComputeRootSignature(root_.Get());
    cmd->SetComputeRoot32BitConstants(0, sizeof(Params) / 4, &p, 0);
    const UINT pass[3] = {0u, UINT(steps_), capacity_};
    cmd->SetComputeRoot32BitConstants(1, 3, pass, 0);
    BindAll(cmd);
    cmd->SetPipelineState(pso_[ClearEvents].Get());
    cmd->Dispatch((capacity_ + kThreads - 1) / kThreads, 1, 1);
    Barrier(cmd);
}

void GpuRigidSolver::CopyEvents(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, std::uint64_t offset, unsigned maxEvents) {
    auto* impact = buffers_[Impact].Get();
    auto* events = buffers_[Events].Get();
    const auto read = D3D12_RESOURCE_STATE_COPY_SOURCE | D3D12_RESOURCE_STATE_PREDICATION;
    const D3D12_RESOURCE_BARRIER in[2] = {
        TransitionBarrier(impact, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, read),
        TransitionBarrier(events, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE)};
    cmd->ResourceBarrier(2, in);
    cmd->CopyBufferRegion(dst, offset, impact, 0, 16);
    maxEvents = std::min(maxEvents, settings_.eventCapacity);
    // Always copy the small prefix. Narrow marks a tail only when it
    // appends the first record in that tail, across *all* substeps.
    // No mid-step wait and no truncation based on the previous frame.
    const auto first = std::min(maxEvents, kEventPage);
    if (first) cmd->CopyBufferRegion(dst, offset + 16, events, 0, sizeof(Event) * std::uint64_t(first));
    if (maxEvents > first) {
        const auto predicates = 4ull * (4 + 2ull * capacity_);
        const unsigned ends[] = {first, std::min(maxEvents, kEventPage * 16), maxEvents};
        for (unsigned i = 0; i < 2 && ends[i] < ends[i+1]; ++i) {
            const auto start = sizeof(Event) * std::uint64_t(ends[i]);
            const auto size = sizeof(Event) * std::uint64_t(ends[i+1] - ends[i]);
            cmd->SetPredication(impact, predicates + 8ull * i, D3D12_PREDICATION_OP_EQUAL_ZERO);
            cmd->CopyBufferRegion(dst, offset + 16 + start, events, start, size);
        }
        cmd->SetPredication(nullptr, 0, D3D12_PREDICATION_OP_EQUAL_ZERO);
    }
    const D3D12_RESOURCE_BARRIER out[2] = {
        TransitionBarrier(impact, read, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
        TransitionBarrier(events, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS)};
    cmd->ResourceBarrier(2, out);
}

void GpuRigidSolver::CopyDirty(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, std::uint64_t offset, unsigned maxBodies) {
    maxBodies = std::min(maxBodies, capacity_);
    if (!maxBodies) return;
    Transition(cmd, Impact, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    cmd->CopyBufferRegion(dst, offset, buffers_[Impact].Get(), 4ull * (4 + capacity_), 4ull * maxBodies);
    Transition(cmd, Impact, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}

void GpuRigidSolver::Transition(ID3D12GraphicsCommandList* cmd, Buffer b, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    const auto barrier = TransitionBarrier(buffers_[b].Get(), from, to);
    cmd->ResourceBarrier(1, &barrier);
}

void GpuRigidSolver::Barrier(ID3D12GraphicsCommandList* cmd) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    b.UAV.pResource = nullptr;  // every UAV: the kernels form one dependent chain
    cmd->ResourceBarrier(1, &b);
}

void GpuRigidSolver::Run(ID3D12GraphicsCommandList* cmd, Kernel k, unsigned threads) {
    if (k >= settings_.lastKernel) return;
    static const bool trace = std::getenv("DX12_PHYSICS_TRACE_KERNELS") != nullptr;   // diagnostics: dispatch order for DRED
    if (trace) { static unsigned order = 0; std::printf("[Kernel] dispatch#%u kernel=%u threads=%u\n", order++, unsigned(k), threads); std::fflush(stdout); }
    cmd->SetPipelineState(pso_[k].Get());
    cmd->Dispatch(std::max(1u, (threads + kThreads - 1) / kThreads), 1, 1);
    Barrier(cmd);
    ProfileMark(cmd, k);
}

void GpuRigidSolver::ProfileMark(ID3D12GraphicsCommandList* cmd, unsigned kernel, unsigned colour) {
    if (!profile_ || profileKernel_.size() >= kProfileQueries) return;
    cmd->EndQuery(profileHeap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, UINT(profileKernel_.size()));
    profileKernel_.push_back(std::uint8_t(kernel));
    profileColour_.push_back(std::uint8_t(colour));
}

void GpuRigidSolver::ProfileResolve(ID3D12GraphicsCommandList* cmd) {
    if (!profile_ || profileKernel_.empty()) return;
    cmd->ResolveQueryData(profileHeap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, UINT(profileKernel_.size()), profileBack_.Get(), 0);
    // The last step's colour sizes, contact histogram and largest body per colour.
    Transition(cmd, Stats, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    cmd->CopyBufferRegion(profileBack_.Get(), 8ull * kProfileQueries, buffers_[Stats].Get(), 4ull * 16, 4ull * MaxColors);
    cmd->CopyBufferRegion(profileBack_.Get(), 8ull * kProfileQueries + 4ull * MaxColors, buffers_[Stats].Get(), 4ull * kStatHist, 4ull * kStatExtra);
    cmd->CopyBufferRegion(profileBack_.Get(), 8ull * kProfileQueries + 4ull * (MaxColors + kStatExtra), buffers_[Stats].Get(), 4ull * kStatBusy, 4ull * kBusyWords);
    Transition(cmd, Stats, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}

void GpuRigidSolver::ProfileCollect() {
    if (!profile_ || profileKernel_.empty()) return;
    void* mapped = nullptr;
    D3D12_RANGE range{0, 8 * profileKernel_.size()};
    if (SUCCEEDED(profileBack_->Map(0, &range, &mapped))) {
        const auto* t = static_cast<const std::uint64_t*>(mapped);
        for (size_t i = 0; i < profileKernel_.size(); ++i) {
            const unsigned k = profileKernel_[i];
            if (k == KernelCount) { ++profileSteps_; continue; }   // gap before a step: other work
            if (!i) continue;
            const double d = double(t[i] - t[i - 1]);
            profileMs_[k] += d;
            if (d > profileLongest_) { profileLongest_ = d; profileLongestKernel_ = k; profileLongestColour_ = profileColour_[i]; profileLongestStep_ = steps_; }
            ++profileCalls_[k];
            if (k == Primal && profileColour_[i] < MaxColors) { profileColourMs_[profileColour_[i]] += d; ++profileColourCalls_[profileColour_[i]]; }
        }
        const auto* s = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(mapped) + 8ull * kProfileQueries);
        for (unsigned c = 0; c < MaxColors; ++c) { profileColourBodies_[c] += s[c]; profileColourMaxContacts_[c] += s[MaxColors + 16 + c]; }
        for (unsigned b = 0; b < 16; ++b) profileHist_[b] += s[MaxColors + b];
        const std::uint32_t* scan = s + MaxColors + 16 + MaxColors + 2 * kGridLevels;
        profileScan_[0] += scan[0]; profileScan_[1] = std::max<std::uint64_t>(profileScan_[1], scan[1]);
        profileScan_[2] += scan[2]; profileScan_[3] += scan[3]; profileScanMaxSum_ += scan[1];
        for (unsigned k = 0; k < kBusyWords; ++k) profileBusy_[k] += s[MaxColors + kStatExtra + k];
        ++profileSamples_;
        D3D12_RANGE none{0, 0};
        profileBack_->Unmap(0, &none);
    }
    profileKernel_.clear();
    profileColour_.clear();
}

void GpuRigidSolver::ProfileReport(double ticksPerMs) const {
    if (!profile_ || !profileSteps_) return;
    double total = 0;
    for (unsigned k = 0; k < KernelCount; ++k) total += profileMs_[k];
    std::printf("[GpuProfile] %llu steps, %.3f ms per step in dispatches\n", (unsigned long long)profileSteps_, total / ticksPerMs / double(profileSteps_));
    for (unsigned k = 0; k < KernelCount; ++k)
        if (profileCalls_[k])
            std::printf("[GpuProfile]   %-15s %.3f ms/step  %.1f calls/step  %.2f us/call\n", kEntries[k],
                        profileMs_[k] / ticksPerMs / double(profileSteps_), double(profileCalls_[k]) / double(profileSteps_),
                        1000.0 * profileMs_[k] / ticksPerMs / double(profileCalls_[k]));
    std::printf("[GpuProfile]   longest dispatch: %.2f ms, %s, colour %u, near step %llu\n", profileLongest_ / ticksPerMs, kEntries[profileLongestKernel_],
                profileLongestColour_, (unsigned long long)profileLongestStep_);
    if (!profileSamples_) return;
    // Per colour: dispatch time, bodies in it and its busiest body (contacts + joints).
    for (unsigned c = 0; c < MaxColors; ++c)
        if (profileColourCalls_[c])
            std::printf("[GpuProfile]   colour %2u  %.2f us/dispatch  %.1f dispatches/step  bodies %.1f  busiest body %.1f contacts\n", c,
                        1000.0 * profileColourMs_[c] / ticksPerMs / double(profileColourCalls_[c]),
                        double(profileColourCalls_[c]) / double(profileSteps_), double(profileColourBodies_[c]) / double(profileSamples_),
                        double(profileColourMaxContacts_[c]) / double(profileSamples_));
    double bodies = 0;
    for (unsigned b = 0; b < 16; ++b) bodies += double(profileHist_[b]);
    std::printf("[GpuProfile]   FindPairs per step: scanned %.0f, in range %.0f, awake owners %.0f, most by one owner %.0f (worst %llu)\n",
                double(profileScan_[0]) / double(profileSamples_), double(profileScan_[2]) / double(profileSamples_),
                double(profileScan_[3]) / double(profileSamples_), double(profileScanMaxSum_) / double(profileSamples_),
                (unsigned long long)profileScan_[1]);
    // Threads that work, of threads held: work / (busiest lane x lanes) of each wave.
    static constexpr const char* names[] = {"FindPairs", "Narrow", "Primal 0", "Primal 1", "Primal 2", "Primal 3+", "Sift"};
    for (unsigned k = 0; k < sizeof(names) / sizeof(names[0]); ++k) {
        const std::uint64_t* w = profileBusy_ + 4 * k;
        if (w[1]) std::printf("[GpuLanes]   %-10s threads busy %.0f%%  work %.0f/step  useful %.0f of %.0f (%.0f%%)\n", names[k], 100.0 * double(w[0]) / double(w[1]),
                              double(w[0]) / double(profileSamples_), double(w[2]) / double(profileSamples_), double(w[3]) / double(profileSamples_), w[3] ? 100.0 * double(w[2]) / double(w[3]) : 0.0);
    }
    std::printf("[GpuProfile]   contacts per solved body:");
    for (unsigned b = 0; b < 16; ++b)
        if (profileHist_[b]) std::printf(" %s%u: %.2f%%", b ? "<" : "=", b ? 1u << b : 0u, 100.0 * double(profileHist_[b]) / std::max(1.0, bodies));
    std::printf("\n");
}

void GpuRigidSolver::BindAll(ID3D12GraphicsCommandList* cmd) {
    const bool odd = (steps_ & 1) != 0;
    const Buffer order[] = {Bodies, GridHead,   // unsized: the static_assert below counts it
                                       odd ? PairsB : PairsA, odd ? ContactsB : ContactsA,
                                       odd ? PairsA : PairsB, odd ? ContactsA : ContactsB,
                                       Incoming, ColorData, Stats, Shapes, Terrain, Edits, EditShapes, Forces,
                            Events, Impact, Joints, JointList, Packs};
    static_assert(sizeof(order) / sizeof(order[0]) == BufferCount, "bind every buffer");
    for (unsigned i = 0; i < BufferCount; ++i)
        cmd->SetComputeRootUnorderedAccessView(2 + i, buffers_[order[i]]->GetGPUVirtualAddress());
}

// AI_NAV_PHYSICS_GPU_TERRAIN
bool GpuRigidSolver::TerrainCopy(ID3D12GraphicsCommandList* cmd, const float* heights, unsigned x0, unsigned z0,
                                 unsigned x1, unsigned z1, bool wake, const std::uint32_t* stamps, std::uint32_t serial) {
    const unsigned nx = terrain_.nx, w = x1 - x0, rows = z1 - z0;
    const std::uint64_t rect = 4ull * w * rows;
    const std::uint64_t bytes = 64 + rect * (stamps ? 2 : 1);
    const auto upload = ReserveUpload(bytes, terrainUploads_);
    if (!upload.data) return false;
    auto* mapped = reinterpret_cast<float*>(upload.data);
    // Header: see the terrain buffer comment in physics_rigid.hlsl.
    float header[16] = {};
    header[0] = terrain_.lower[0]; header[1] = terrain_.lower[1]; header[2] = terrain_.lower[2];
    header[3] = terrain_.pitch;
    std::uint32_t u[3] = {terrain_.nx, terrain_.nz, 1u};
    std::memcpy(&header[4], u, sizeof(u));
    const float margin = terrain_.pitch;   // the triangles touching the edited samples change too
    header[8] = terrain_.lower[0] + terrain_.pitch * float(x0) - margin;
    header[9] = terrain_.lower[2] + terrain_.pitch * float(z0) - margin;
    header[10] = terrain_.lower[0] + terrain_.pitch * float(x1 - 1) + margin;
    header[11] = terrain_.lower[2] + terrain_.pitch * float(z1 - 1) + margin;
    const std::uint32_t request[2] = {wake ? 1u : 0u, stamps ? serial : 0u};
    std::memcpy(&header[12], request, 8);
    std::memcpy(mapped, header, 64);
    for (unsigned z = 0; z < rows; ++z)
        std::memcpy(mapped + 16 + std::size_t(z) * w, heights + std::size_t(z0 + z) * nx + x0, 4ull * w);
    if (stamps)
        for (unsigned z = 0; z < rows; ++z)
            std::memcpy(mapped + 16 + std::size_t(w) * rows + std::size_t(z) * w, stamps + std::size_t(z0 + z) * nx + x0, 4ull * w);
    Transition(cmd, Terrain, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
    cmd->CopyBufferRegion(buffers_[Terrain].Get(), 0, upload.source, upload.offset, 64);
    for (unsigned z = 0; z < rows; ++z)
        cmd->CopyBufferRegion(buffers_[Terrain].Get(), 4ull * (16 + std::size_t(z0 + z) * nx + x0), upload.source,
                              upload.offset + 64 + 4ull * z * w, 4ull * w);
    if (stamps) {   // stamps follow the heights: [16 + nx nz, 16 + 2 nx nz)
        const std::uint64_t base = 16 + std::uint64_t(nx) * terrain_.nz;
        for (unsigned z = 0; z < rows; ++z)
            cmd->CopyBufferRegion(buffers_[Terrain].Get(), 4ull * (base + std::size_t(z0 + z) * nx + x0), upload.source,
                                  upload.offset + 64 + rect + 4ull * z * w, 4ull * w);
    }
    Transition(cmd, Terrain, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (wake && count_) {
        Params p{};
        p.bodyCount = count_;
        p.sleepTime = settings_.sleepTime;
        cmd->SetComputeRootSignature(root_.Get());
        cmd->SetComputeRoot32BitConstants(0, sizeof(Params) / 4, &p, 0);
    { const UINT pass0[3] = {0u, UINT(steps_), capacity_}; cmd->SetComputeRoot32BitConstants(1, 3, pass0, 0); }   // slotCapacity for merged buffers
        BindAll(cmd);
        cmd->SetPipelineState(pso_[TerrainWake].Get());
        cmd->Dispatch((count_ + kThreads - 1) / kThreads, 1, 1);
        Barrier(cmd);
    }
    return true;
}

bool GpuRigidSolver::SetTerrain(ID3D12GraphicsCommandList* cmd, const float* heights, unsigned nx, unsigned nz,
                                const float lower[3], float pitch) {
    if (!initialised_ || !cmd || !heights || nx < 2 || nz < 2 || !(pitch > 0)) return false;
    if (std::uint64_t(nx) * nz > settings_.terrainSamples) {
        // Older command lists may still read the previous heightfield.
        // Frame-owned sources bypass the standalone retention queue.
        auto previous = buffers_[Terrain];
        if (!Allocate(Terrain, 4ull * (16 + 2ull * nx * nz))) {
            buffers_[Terrain] = previous;
            return false;
        }
        if (recording_) recording_->previousTerrain = previous;
        else terrainUploads_.push_back(previous);
        Transition(cmd, Terrain, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        settings_.terrainSamples = nx * nz;
    }
    for (int k = 0; k < 3; ++k) terrain_.lower[k] = lower[k];
    terrain_.pitch = pitch; terrain_.nx = nx; terrain_.nz = nz; terrain_.on = true;
    return TerrainCopy(cmd, heights, 0, 0, nx, nz, true);
}

bool GpuRigidSolver::UpdateTerrain(ID3D12GraphicsCommandList* cmd, const float* heights, unsigned x0, unsigned z0,
                                   unsigned x1, unsigned z1, const std::uint32_t* stamps, std::uint32_t serial) {
    if (!terrain_.on || !cmd || !heights || x0 >= x1 || z0 >= z1 || x1 > terrain_.nx || z1 > terrain_.nz) return false;
    return TerrainCopy(cmd, heights, x0, z0, x1, z1, true, stamps, serial);
}

// AI_NAV_PHYSICS_GPU_EDITS
bool GpuRigidSolver::AllocShapes(unsigned count, unsigned& start) {
    for (auto it = freeShapes_.begin(); it != freeShapes_.end(); ++it) {   // first fit, lowest address
        if (it->second < count) continue;
        start = it->first;
        const unsigned rest = it->second - count;
        freeShapes_.erase(it);
        if (rest) freeShapes_[start + count] = rest;
        return true;
    }
    if (shapeHigh_ + count > shapeCapacity_) return false;
    start = shapeHigh_;
    shapeHigh_ += count;
    return true;
}

void GpuRigidSolver::FreeShapes(Range r) {
    if (!r.count) return;
    auto next = freeShapes_.lower_bound(r.start);
    if (next != freeShapes_.end() && r.start + r.count == next->first) { r.count += next->second; next = freeShapes_.erase(next); }
    if (next != freeShapes_.begin()) {
        auto prev = std::prev(next);
        if (prev->first + prev->second == r.start) { prev->second += r.count; return; }
    }
    freeShapes_[r.start] = r.count;
}

GpuRigidSolver::EditRecord* GpuRigidSolver::PendingEdit(unsigned slot) {
    const auto n = slot < pendingEditIndex_.size() ? pendingEditIndex_[slot] : 0u;
    return n ? &pendingEdits_[n - 1u] : nullptr;
}

// ApplyEdits launches one independent GPU thread per record. Two whole
// body writes for a slot would race: in particular a late SetState can
// resurrect a body whose shape range has already been given to another.
void GpuRigidSolver::StageEdit(const EditRecord& r) {
    if (auto* old = PendingEdit(r.slot)) {
        *old = r;
        return;
    }
    if (pendingEditIndex_.size() <= r.slot) pendingEditIndex_.resize(r.slot + 1, 0);
    pendingEdits_.push_back(r);
    pendingEditIndex_[r.slot] = unsigned(pendingEdits_.size());
}

bool GpuRigidSolver::MoveKinematic(unsigned slot, const float position[3], const float rotation[4], float seconds) {
    if (!initialised_ || !Live(slot) || slot >= kinematicPose_.size() || !kinematicPose_[slot].set || !(seconds > 0)) return false;
    auto& from = kinematicPose_[slot];
    EditRecord r{};
    r.slot = slot; r.kind = 3;
    for (int k = 0; k < 3; ++k) { r.body.x[k] = from.x[k]; r.body.v[k] = (position[k] - from.x[k]) / seconds; }
    for (int k = 0; k < 4; ++k) r.body.q[k] = from.q[k];
    // Angular velocity from q_to * conj(q_from), shortest way round.
    const float* a = from.q;
    const float* b = rotation;
    float d[4] = {b[3] * -a[0] + b[0] * a[3] + b[1] * -a[2] - b[2] * -a[1],
                  b[3] * -a[1] - b[0] * -a[2] + b[1] * a[3] + b[2] * -a[0],
                  b[3] * -a[2] + b[0] * -a[1] - b[1] * -a[0] + b[2] * a[3],
                  b[3] * a[3] - b[0] * -a[0] - b[1] * -a[1] - b[2] * -a[2]};
    if (d[3] < 0) for (float& c : d) c = -c;
    const float s = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    const float angle = 2.f * std::atan2(s, d[3]);
    for (int k = 0; k < 3; ++k) r.body.w[k] = s > 1e-9f ? d[k] / s * angle / seconds : 0.f;
    if (auto* edit = PendingEdit(slot); edit && edit->kind == 1) {
        // Added in this batch: give the add its motion (one record per slot per batch).
        auto& add = edit->body;
        for (int k = 0; k < 3; ++k) { add.x[k] = r.body.x[k]; add.v[k] = r.body.v[k]; add.w[k] = r.body.w[k]; }
        for (int k = 0; k < 4; ++k) add.q[k] = r.body.q[k];
    } else {
        StageEdit(r);
    }
    for (int k = 0; k < 3; ++k) from.x[k] = position[k];
    for (int k = 0; k < 4; ++k) from.q[k] = rotation[k];
    return true;
}

bool GpuRigidSolver::SetState(unsigned slot, const float position[3], const float rotation[4], const float velocity[3],
                              const float angular[3], bool awake) {
    if (!initialised_ || !Live(slot)) return false;
    EditRecord r{};
    r.slot = slot; r.kind = 4;
    for (int k = 0; k < 3; ++k) { r.body.x[k] = position[k]; r.body.v[k] = velocity[k]; r.body.w[k] = angular[k]; }
    for (int k = 0; k < 4; ++k) r.body.q[k] = rotation[k];
    r.body.w[3] = awake ? 0.f : settings_.sleepTime;
    if (auto* edit = PendingEdit(slot); edit && edit->kind == 1) return false;   // added this batch: its state is the add's
    StageEdit(r);
    return true;
}

int GpuRigidSolver::AddFrom(const GpuBody& body, const GpuShape* shapes, unsigned shapeCount, unsigned parentSlot,
                            const GpuBody& parentSnapshot) {
    const int slot = Add(body, shapes, shapeCount);
    if (slot < 0 || pendingEdits_.empty()) return slot;
    EditRecord& r = pendingEdits_.back();
    r.pad1 = parentSlot + 1;
    for (int k = 0; k < 3; ++k) {
        r.body.rest[k] = parentSnapshot.x[k];
        r.body.y[k] = parentSnapshot.v[k];
        r.body.qy[k] = parentSnapshot.w[k];
    }
    for (int k = 0; k < 4; ++k) r.body.restQ[k] = parentSnapshot.q[k];
    std::memcpy(&r.body.y[3], &parentSnapshot.shape[3], 4);   // parent generation
    ++rebases_;
    return slot;
}

// AI_NAV_PHYSICS_GPU_GROUPS. Sort the boxes of a large body so that each 16, and each
// 256, stand close together: halve along the longest side, at a multiple of those.
static void SortGroups(GpuShape* s, unsigned n) {
    if (n <= 16) return;
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (unsigned i = 0; i < n; ++i)
        for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], s[i].center[k]); hi[k] = std::max(hi[k], s[i].center[k]); }
    int axis = 0;
    for (int k = 1; k < 3; ++k) if (hi[k] - lo[k] > hi[axis] - lo[axis]) axis = k;
    const unsigned unit = n > 256 ? 256 : 16, half = (n / 2 + unit - 1) / unit * unit, at = half < n ? half : half - unit;
    std::nth_element(s, s + at, s + n, [axis](const GpuShape& a, const GpuShape& b) { return a.center[axis] < b.center[axis]; });
    SortGroups(s, at);
    SortGroups(s + at, n - at);
}
static GpuShape GroupBounds(const GpuShape* s, unsigned n) {
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (unsigned i = 0; i < n; ++i)
        for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], s[i].center[k] - s[i].half[k]); hi[k] = std::max(hi[k], s[i].center[k] + s[i].half[k]); }
    GpuShape g{};
    for (int k = 0; k < 3; ++k) { g.center[k] = .5f * (lo[k] + hi[k]); g.half[k] = .5f * (hi[k] - lo[k]) + .001f; }
    return g;
}

int GpuRigidSolver::Add(const GpuBody& body, const GpuShape* shapes, unsigned shapeCount) {
    ++addedNow_;
    if (!initialised_ || !shapes || !shapeCount) return -1;
    static const bool groups = [] { const char* v = std::getenv("DX12_PHYSICS_GROUPS"); return !v || std::atoi(v) != 0; }();
    const unsigned boxes = shapeCount - (body.shape[2] & BodyCut ? 1u : 0u);
    bool grouped = groups && boxes > 32;
    for (unsigned i = 0; grouped && i < boxes; ++i) grouped = shapes[i].center[3] == float(ShapeType::Box);
    if (grouped) {
        grouped_.assign(shapes, shapes + shapeCount);
        SortGroups(grouped_.data(), boxes);
        for (unsigned size : {16u, 256u})
            for (unsigned i = 0; i < boxes; i += size) {
                const GpuShape g = GroupBounds(grouped_.data() + i, std::min(size, boxes - i));
                grouped_.push_back(g);
            }
        shapes = grouped_.data();
        shapeCount = unsigned(grouped_.size());
    }
    unsigned slot;
    if (!freeSlots_.empty()) slot = freeSlots_.top();
    else if (slotShapes_.size() < capacity_) slot = unsigned(slotShapes_.size());
    else return -1;
    unsigned start;
    if (!AllocShapes(shapeCount, start)) return -1;
    if (!freeSlots_.empty() && freeSlots_.top() == slot) freeSlots_.pop();
    else slotShapes_.push_back({});
    slotShapes_[slot] = {start, shapeCount};
    EditRecord r{};
    r.slot = slot; r.kind = 1;
    r.body = body;
    if (generation_.size() <= slot) generation_.resize(slot + 1, 0);
    r.body.shape[0] = start; r.body.shape[1] = boxes;
    r.body.shape[2] = 1u | (body.shape[2] & (BodyKinematic | BodyNoRotation | BodyAwake | BodyCut)) | (grouped ? unsigned(BodyGroups) : 0u);   // fresh + kind
    r.body.shape[3] = ++generation_[slot];
    if (kinematicPose_.size() <= slot) kinematicPose_.resize(slot + 1);
    kinematicPose_[slot] = {};
    if (body.shape[2] & BodyKinematic) {
        kinematicPose_[slot].set = true;
        for (int k = 0; k < 3; ++k) kinematicPose_[slot].x[k] = body.x[k];
        for (int k = 0; k < 4; ++k) kinematicPose_[slot].q[k] = body.q[k];
    }
    r.pad0 = unsigned(pendingShapes_.size());   // first staged shape (Edit.op.z)
    StageEdit(r);
    pendingShapes_.insert(pendingShapes_.end(), shapes, shapes + shapeCount);
    pendingShapeRanges_.push_back({start, shapeCount});
    return int(slot);
}

bool GpuRigidSolver::Erase(unsigned slot) {
    if (!Live(slot)) return false;
    if (auto* edit = PendingEdit(slot); edit && edit->kind == 1) {
        // Added in this same batch: cancel the add (kind 0 is skipped) instead
        // of racing an add and an erase on one slot.
        edit->kind = 0;
    } else {
        EditRecord r{};
        r.slot = slot; r.kind = 2;
        StageEdit(r);
    }
    FreeShapes(slotShapes_[slot]);   // the GPU reads shapes only for live bodies
    slotShapes_[slot] = {};
    pendingFree_.push_back(slot);    // reusable from the next Commit
    return true;
}

bool GpuRigidSolver::Commit(ID3D12GraphicsCommandList* cmd) {
    if (!initialised_ || !cmd) return false;
    if (pendingEdits_.empty()) return true;
    const std::uint64_t recordBytes = pendingEdits_.size() * sizeof(EditRecord);
    const std::uint64_t shapeBytes = pendingShapes_.size() * sizeof(GpuShape);
    if (pendingShapes_.size() > shapeCapacity_) return false;
    const auto upload = ReserveUpload(recordBytes + shapeBytes, editUploads_);
    if (!upload.data) return false;
    auto* mapped = upload.data;
    std::memcpy(mapped, pendingEdits_.data(), recordBytes);
    if (shapeBytes) std::memcpy(mapped + recordBytes, pendingShapes_.data(), shapeBytes);

    // Two copies; ApplyEdits scatters each add's shapes to its own range
    // (freed ranges are scattered, one copy per body was ~1.3 us each).
    D3D12_RESOURCE_BARRIER toCopy[2] = {
        TransitionBarrier(buffers_[Edits].Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST),
        TransitionBarrier(buffers_[EditShapes].Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST)};
    cmd->ResourceBarrier(2, toCopy);
    cmd->CopyBufferRegion(buffers_[Edits].Get(), 0, upload.source, upload.offset, recordBytes);
    if (shapeBytes) cmd->CopyBufferRegion(buffers_[EditShapes].Get(), 0, upload.source, upload.offset + recordBytes, shapeBytes);
    D3D12_RESOURCE_BARRIER toUav[2] = {
        TransitionBarrier(buffers_[Edits].Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
        TransitionBarrier(buffers_[EditShapes].Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS)};
    cmd->ResourceBarrier(2, toUav);

    Params p{};
    p.bodyCount = unsigned(pendingEdits_.size());
    p.sleepTime = settings_.sleepTime;
    p.cellSize = settings_.cellSize;
    cmd->SetComputeRootSignature(root_.Get());
    cmd->SetComputeRoot32BitConstants(0, sizeof(Params) / 4, &p, 0);
    { const UINT pass0[3] = {0u, UINT(steps_), capacity_}; cmd->SetComputeRoot32BitConstants(1, 3, pass0, 0); }   // slotCapacity for merged buffers
    BindAll(cmd);   // pairsPrev, contactsPrev and the grid are last step's
    // Neighbour wake requests and rebases both need the pre-edit world.
    if (rebases_ || (steps_ && !pendingFree_.empty())) {
        Run(cmd, RebaseAdds, unsigned(pendingEdits_.size()));
        rebases_ = 0;
    }
    cmd->SetPipelineState(pso_[ApplyEdits].Get());
    cmd->Dispatch((p.bodyCount + kThreads - 1) / kThreads, 1, 1);
    Barrier(cmd);
    count_ = unsigned(slotShapes_.size());
    for (unsigned s : pendingFree_) freeSlots_.push(s);
    // Leave the slot table sized for the next batch and reset only its writers.
    for (const auto& r : pendingEdits_) pendingEditIndex_[r.slot] = 0;
    pendingEdits_.clear(); pendingShapes_.clear(); pendingShapeRanges_.clear(); pendingFree_.clear();
    return true;
}

// AI_NAV_PHYSICS_GPU_FORCES
bool GpuRigidSolver::Load(unsigned slot, const float force[3], const float point[3], float seconds, float delay, bool wave) {
    if (!initialised_ || !Live(slot) || !force || !point || !(seconds > 0) || !std::isfinite(seconds) || !std::isfinite(delay))
        return false;
    for (int k = 0; k < 3; ++k) if (!std::isfinite(force[k]) || !std::isfinite(point[k])) return false;
    if (force[0] == 0 && force[1] == 0 && force[2] == 0) return false;
    unsigned record;
    if (freeLoads_.count) record = freeLoads_.Take();
    else if (loadHigh_ < settings_.loadCapacity) record = loadHigh_++, freeLoads_.next = loadHigh_;
    else {
        // Said once: a body that gets no load does not float.
        static bool said = false;
        if (!said) { said = true; std::printf("[GpuRigid] more than %u loads at once, the rest are dropped\n", settings_.loadCapacity); }
        return false;
    }
    if (loadEnds_.size() < loadHigh_) loadEnds_.resize(loadHigh_, 0);
    delay = std::max(0.f, delay);
    // Free once the GPU has surely finished it: the last active step plus margin.
    loadEnds_[record] = steps_ + std::uint64_t(std::ceil((delay + seconds) / settings_.h)) + 2;
    std::array<float, 24> r{};
    const std::uint32_t head[4] = {slot, 1u | 2u, slot < generation_.size() ? generation_[slot] : 0u, 0u};
    std::memcpy(&r[0], head, 16);
    r[4] = force[0]; r[5] = force[1]; r[6] = force[2]; r[7] = seconds;
    r[8] = point[0]; r[9] = point[1]; r[10] = point[2]; r[11] = delay;
    r[12] = wave ? seconds : 0.f;
    pendingLoads_.push_back({record, r});
    forcesDirty_ = true;
    return true;
}

// The same for thousands: the water on every body, each step.
void GpuRigidSolver::LoadMany(const LoadIn* in, std::size_t n) {
    if (!initialised_ || !n) return;
    const std::size_t before = pendingLoads_.size();
    loadPick_.clear();
    pendingLoads_.reserve(before + n);
    for (std::size_t k = 0; k < n; ++k) {
        const LoadIn& l = in[k];
        const float sum = l.force[0] + l.force[1] + l.force[2] + l.point[0] + l.point[1] + l.point[2];
        if (!Live(l.slot) || !(l.seconds > 0) || !std::isfinite(sum + l.seconds) || (l.force[0] == 0 && l.force[1] == 0 && l.force[2] == 0)) continue;
        unsigned record;
        if (loadHigh_ < settings_.loadCapacity && !freeLoads_.Ahead()) record = loadHigh_++, freeLoads_.next = loadHigh_;
        else if (freeLoads_.count) record = freeLoads_.Take();
        else break;
        loadPick_.push_back(std::uint32_t(k));
        pendingLoads_.emplace_back().first = record;
    }
    if (loadPick_.empty()) return;
    if (loadEnds_.size() < loadHigh_) loadEnds_.resize(loadHigh_, 0);
    Parallel(loadPick_.size(), 2048, [&](std::size_t, std::size_t first, std::size_t last) {
        for (std::size_t k = first; k < last; ++k) {
            const LoadIn& l = in[loadPick_[k]];
            auto& p = pendingLoads_[before + k];
            loadEnds_[p.first] = steps_ + std::uint64_t(std::ceil(l.seconds / settings_.h)) + 2;
            auto& r = p.second;
            r = {};
            const std::uint32_t head[4] = {l.slot, 1u | 2u, l.slot < generation_.size() ? generation_[l.slot] : 0u, 0u};
            std::memcpy(&r[0], head, 16);
            for (int i = 0; i < 3; ++i) { r[4 + i] = l.force[i]; r[8 + i] = l.point[i]; }
            r[7] = l.seconds;
        }
    });
    forcesDirty_ = true;
}

// AI_NAV_PHYSICS_AFLOAT
void GpuRigidSolver::Float(const Afloat* in, std::size_t n) {
    if (!initialised_ || !settings_.floats || !n) return;
    if (afloat_.size() < capacity_) { afloat_.resize(capacity_, std::array<float, 16>{}); afloatPages_.resize((capacity_ + 4095) / 4096, 0); }
    const std::uint64_t end = steps_ + kAfloat;
    Parallel(n, 2048, [&](std::size_t, std::size_t first, std::size_t last) {
        for (std::size_t k = first; k < last; ++k) {
            const Afloat& f = in[k];
            if (!Live(f.id) || f.id >= afloat_.size() || !(f.volume > 0) || !std::isfinite(f.level + f.flow[0] + f.flow[1] + f.slope[0] + f.slope[1])) continue;
            auto& r = afloat_[f.id];
            const auto half = [](float v) { return std::uint32_t(DirectX::PackedVector::XMConvertFloatToHalf(v)); };
            const std::uint32_t head[4] = {f.id < generation_.size() ? generation_[f.id] : 0u, std::uint32_t(end),
                                           half(f.slope[0]) | half(f.slope[1]) << 16, f.round ? 1u : 0u};
            std::memcpy(&r[0], head, 16);
            r[4] = f.level; r[5] = f.flow[0]; r[6] = f.flow[1]; r[7] = f.drag;
            for (int i = 0; i < 3; ++i) { r[8 + i] = f.half[i]; r[12 + i] = f.offset[i]; }
            r[11] = f.volume; r[15] = 0;
            _InterlockedOr64(reinterpret_cast<volatile long long*>(&afloatPages_[f.id / 4096u]), 1ll << (f.id / 64u % 64u));
        }
    });
    afloatEnd_ = end;
    forcesDirty_ = true;
}

bool GpuRigidSolver::AddField(const ForceField& field) {
    if (!initialised_ || fields_.size() >= MaxFields || !(field.radius > 0) || !std::isfinite(field.strength)) return false;
    const std::uint64_t first = steps_ + std::uint64_t(std::max(0.f, std::round(field.start / settings_.h)));
    const std::uint64_t last = first + std::max<std::uint64_t>(1, std::uint64_t(std::round(field.duration / settings_.h)));
    fields_.push_back({field, first, last});
    forcesDirty_ = true;
    return true;
}

bool GpuRigidSolver::AddCollapse(const float center[3], float radius, float pull, float pullSeconds, float push, float pushSeconds) {
    ForceField in{};
    in.type = ForceField::Radial;
    for (int k = 0; k < 3; ++k) in.center[k] = center[k];
    in.radius = radius;
    in.strength = -std::abs(pull);
    in.duration = pullSeconds;
    ForceField out = in;
    out.strength = std::abs(push);
    out.start = pullSeconds;
    out.duration = pushSeconds;
    return fields_.size() + 2 <= MaxFields && AddField(in) && AddField(out);
}

void GpuRigidSolver::ClearFields() {
    if (!fields_.empty()) forcesDirty_ = true;
    fields_.clear();
}

void GpuRigidSolver::RecordForces(ID3D12GraphicsCommandList* cmd) {
    // Retire finished loads and fields (host-side schedule, no GPU readback).
    for (unsigned e = 0; e < loadHigh_; ++e)
        if (loadEnds_[e] && loadEnds_[e] <= steps_) { loadEnds_[e] = 0; freeLoads_.Put(e); forcesDirty_ = true; }
    while (loadHigh_ && freeLoads_.Has(loadHigh_ - 1)) { freeLoads_.Drop(loadHigh_ - 1); --loadHigh_; }
    const size_t before = fields_.size();
    fields_.erase(std::remove_if(fields_.begin(), fields_.end(), [&](const FieldEntry& f) { return f.last <= steps_; }), fields_.end());
    if (fields_.size() != before) forcesDirty_ = true;
    if (!forcesDirty_) return;

    const std::uint64_t fieldBytes = 64ull * MaxFields, loadBytes = 96ull * pendingLoads_.size();
    // The water: whole pages of 64 slots; pages next to each other go up in one copy.
    std::vector<std::pair<unsigned, unsigned>> wet;   // first page, pages
    unsigned wetPages = 0;
    for (std::size_t w = 0; w < afloatPages_.size(); ++w)
        for (std::uint64_t bits = std::exchange(afloatPages_[w], 0ull); bits; bits &= bits - 1) {
            unsigned long k = 0;
            _BitScanForward64(&k, bits);
            const unsigned page = unsigned(w * 64u + k);
            if (!wet.empty() && wet.back().first + wet.back().second == page) ++wet.back().second;
            else wet.push_back({page, 1u});
            ++wetPages;
        }
    const std::uint64_t afloatAt = 16ull * (1 + 4 * MaxFields + 6ull * settings_.loadCapacity), pageBytes = 64ull * 64;
    const auto upload = ReserveUpload(16 + fieldBytes + loadBytes + pageBytes * wetPages, forceUploads_);
    if (!upload.data) return;
    forcesDirty_ = false;
    auto* mapped = upload.data;
    const std::uint32_t header[4] = {loadHigh_, std::uint32_t(fields_.size()), settings_.floats ? std::uint32_t(afloatAt / 16) : 0u, 0};
    std::memcpy(mapped, header, 16);
    std::memset(mapped + 16, 0, fieldBytes);
    for (size_t f = 0; f < fields_.size(); ++f) {
        const auto& d = fields_[f].field;
        float v[16] = {d.center[0], d.center[1], d.center[2], d.radius,
                       d.direction[0], d.direction[1], d.direction[2], d.strength,
                       d.normal[0], d.normal[1], d.normal[2], d.thickness, 0, 0, 0, 0};
        const std::uint32_t meta[4] = {std::uint32_t(d.type), d.perMass ? 0u : 1u, std::uint32_t(fields_[f].first),
                                       std::uint32_t(std::min<std::uint64_t>(fields_[f].last, 0xffffffffu))};
        std::memcpy(&v[12], meta, 16);
        std::memcpy(mapped + 16 + 64 * f, v, 64);
    }
    Parallel(pendingLoads_.size(), 4096, [&](size_t, size_t first, size_t last) {
        for (size_t k = first; k < last; ++k) std::memcpy(mapped + 16 + fieldBytes + 96 * k, pendingLoads_[k].second.data(), 96);
    });

    Transition(cmd, Forces, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
    cmd->CopyBufferRegion(buffers_[Forces].Get(), 0, upload.source, upload.offset, 16 + fieldBytes);
    for (size_t k = 0; k < pendingLoads_.size();) {   // one copy per run of consecutive records
        size_t j = k + 1;
        while (j < pendingLoads_.size() && pendingLoads_[j].first == pendingLoads_[j - 1].first + 1) ++j;
        cmd->CopyBufferRegion(buffers_[Forces].Get(), 16ull * (1 + 4 * MaxFields) + 96ull * pendingLoads_[k].first,
                              upload.source, upload.offset + 16 + fieldBytes + 96 * k, 96ull * (j - k));
        k = j;
    }
    std::uint64_t from = 16 + fieldBytes + loadBytes;
    for (const auto& run : wet) {
        const std::size_t slot = 64ull * run.first, slots = std::min<std::size_t>(64ull * run.second, afloat_.size() - slot);
        std::memcpy(mapped + from, afloat_[slot].data(), 64 * slots);
        cmd->CopyBufferRegion(buffers_[Forces].Get(), afloatAt + 64ull * slot, upload.source, upload.offset + from, 64ull * slots);
        from += pageBytes * run.second;
    }
    Transition(cmd, Forces, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    pendingLoads_.clear();
}

// AI_NAV_PHYSICS_GPU_TRACE
void GpuRigidSolver::RecordTraces(ID3D12GraphicsCommandList* cmd, const TraceQuery* queries, unsigned count) {
    traceCount_ = 0;
    if (!initialised_ || !cmd || !count || !count_) return;
    count = std::min(count, unsigned(MaxTraces));
    std::vector<std::uint32_t> words(std::size_t(kTraceStride) * count, 0u);
    for (unsigned q = 0; q < count; ++q) {
        const TraceQuery& r = queries[q];
        const float v[11] = {r.from[0], r.from[1], r.from[2], r.minMass, r.direction[0], r.direction[1], r.direction[2],
                             r.length, r.half[0], r.half[1], r.half[2]};
        std::memcpy(&words[std::size_t(kTraceStride) * q], v, sizeof(v));
    }
    const auto upload = ReserveUpload(4ull * words.size(), traceUploads_);
    if (!upload.data) return;
    auto* mapped = upload.data;
    std::memcpy(mapped, words.data(), 4 * words.size());
    Transition(cmd, Stats, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
    cmd->CopyBufferRegion(buffers_[Stats].Get(), 4ull * kStatTrace, upload.source, upload.offset, 4 * words.size());
    Transition(cmd, Stats, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

    Params p{};
    p.bodyCount = count_;
    cmd->SetComputeRootSignature(root_.Get());
    cmd->SetComputeRoot32BitConstants(0, sizeof(Params) / 4, &p, 0);
    const UINT pass[4] = {count, UINT(steps_), capacity_, 0u};   // activeColor = query count
    cmd->SetComputeRoot32BitConstants(1, 4, pass, 0);
    BindAll(cmd);
    Run(cmd, TraceClear, count);
    Run(cmd, TraceFirst, count * count_);
    Run(cmd, TraceWinner, count * count_);
    Run(cmd, TraceOut, count * count_);
    traceCount_ = count;
}

void GpuRigidSolver::CopyTraces(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, std::uint64_t offset) {
    if (!traceCount_) return;
    Transition(cmd, Stats, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    cmd->CopyBufferRegion(dst, offset, buffers_[Stats].Get(), 4ull * kStatTrace, 4ull * kTraceStride * traceCount_);
    Transition(cmd, Stats, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}

bool GpuRigidSolver::TraceHitOf(const void* words, unsigned q, unsigned& slot, float& distance, float normal[3]) {
    const auto* w = static_cast<const std::uint32_t*>(words) + std::size_t(kTraceStride) * q;
    if (w[14] == 0xffffffffu) return false;
    slot = w[14];
    std::memcpy(&distance, &w[15], 4);
    std::memcpy(normal, &w[16], 12);
    return true;
}

// AI_NAV_PHYSICS_GPU_JOINTS
int GpuRigidSolver::Connect(unsigned a, unsigned b, const float worldPoint[3]) {
    if (!initialised_ || !Live(a) || a == b || (b != Ground && !Live(b)) || !worldPoint) return -1;
    for (int k = 0; k < 3; ++k) if (!std::isfinite(worldPoint[k])) return -1;
    unsigned e;
    if (!freeJoints_.empty()) { e = *freeJoints_.begin(); freeJoints_.erase(freeJoints_.begin()); }
    else if (jointHigh_ < settings_.jointCapacity) e = jointHigh_++;
    else return -1;
    JointRecord r{};
    r.a = a; r.b = b;
    r.generationA = a < generation_.size() ? generation_[a] : 0u;
    r.generationB = (b != Ground && b < generation_.size()) ? generation_[b] : 0u;
    for (int k = 0; k < 3; ++k) r.anchorA[k] = worldPoint[k];
    r.flags = 1u | 2u;   // active, anchors still in world space
    r.id = e;
    pendingJoints_[e] = r;   // overrides an earlier write to a reused record
    jointsDirty_ = true;
    return int(e);
}

void GpuRigidSolver::Disconnect(int joint) {
    if (joint < 0 || unsigned(joint) >= jointHigh_ || freeJoints_.count(unsigned(joint))) return;
    JointRecord r{};   // flags 0: inactive
    pendingJoints_[unsigned(joint)] = r;
    freeJoints_.insert(unsigned(joint));   // reusable at once: a later write to it replaces this one
    jointsDirty_ = true;
}

void GpuRigidSolver::RecordJoints(ID3D12GraphicsCommandList* cmd) {
    if (!jointsDirty_) return;
    while (jointHigh_ && freeJoints_.count(jointHigh_ - 1)) { freeJoints_.erase(jointHigh_ - 1); --jointHigh_; }
    const std::uint64_t bytes = 16 + 96ull * pendingJoints_.size();
    const auto upload = ReserveUpload(bytes, jointUploads_);
    if (!upload.data) return;
    jointsDirty_ = false;
    auto* mapped = upload.data;
    const std::uint32_t header[4] = {jointHigh_, 0, 0, 0};
    std::memcpy(mapped, header, 16);
    size_t k = 0;
    for (const auto& [index, record] : pendingJoints_) std::memcpy(mapped + 16 + 96 * k++, &record, 96);
    Transition(cmd, Joints, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
    cmd->CopyBufferRegion(buffers_[Joints].Get(), 0, upload.source, upload.offset, 16);
    k = 0;
    for (auto it = pendingJoints_.begin(); it != pendingJoints_.end();) {   // one copy per run of consecutive records
        auto run = it;
        size_t n = 1;
        unsigned last = it->first;
        for (++it; it != pendingJoints_.end() && it->first == last + 1; ++it) { last = it->first; ++n; }
        cmd->CopyBufferRegion(buffers_[Joints].Get(), 16ull * (1 + 6ull * run->first), upload.source, upload.offset + 16 + 96 * k, 96ull * n);
        k += n;
    }
    Transition(cmd, Joints, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    pendingJoints_.clear();
}

void GpuRigidSolver::CopyJoints(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, std::uint64_t offset, unsigned count) {
    count = std::min(count, settings_.jointCapacity);
    if (!count) return;
    Transition(cmd, Joints, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    cmd->CopyBufferRegion(dst, offset, buffers_[Joints].Get(), 16, 96ull * count);
    Transition(cmd, Joints, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}

void GpuRigidSolver::Step(ID3D12GraphicsCommandList* cmd, unsigned colorsHint, ID3D12QueryHeap* timer, unsigned firstQuery) {
    if (!initialised_ || !count_) return;
    const unsigned colorLimit = colorsHint ? std::min(kMaxColors, colorsHint + 2) : kMaxColors;
    auto mark = [&](unsigned k) { if (timer) cmd->EndQuery(timer, D3D12_QUERY_TYPE_TIMESTAMP, firstQuery + k); };
    mark(0);
    ProfileMark(cmd, KernelCount);
    RecordForces(cmd);   // new loads, field changes (AI_NAV_PHYSICS_GPU_FORCES)
    RecordJoints(cmd);   // new and removed joints (AI_NAV_PHYSICS_GPU_JOINTS)
    Params p{};
    p.bodyCount = count_;
    p.colorLimit = colorLimit;
    p.h = settings_.h; p.gravity = settings_.gravity;
    p.alpha = settings_.alpha; p.gamma = settings_.gamma; p.betaLin = settings_.betaLin; p.kMin = settings_.kMin;
    p.kMax = settings_.kMax; p.slop = settings_.slop; p.speculative = settings_.speculative;
    p.angularDamping = settings_.angularDamping;
    p.cellSize = settings_.cellSize; p.stickThreshold = settings_.stickThreshold;
    // Colours from mergeColorsFrom on share one list and one dispatch (physics_rigid.hlsl listOf).
    const unsigned merge = settings_.mergeColorsFrom ? std::min(settings_.mergeColorsFrom, colorLimit) : colorLimit;
    p.debugFlags = settings_.debugFlags | (profile_ ? 256u : 0u) | merge << 24;   // 256: contact histogram for the profiler
    p.contactCapacity = contactCapacity_;
    p.sleepTime = settings_.sleepTime; p.sleepSpeed = settings_.sleepSpeed; p.wakeSpeed = settings_.wakeSpeed;
    p.kStart = settings_.kStart;
    p.packing = packing_ ? 1u : 0u;

    cmd->SetComputeRootSignature(root_.Get());
    cmd->SetComputeRoot32BitConstants(0, sizeof(Params) / 4, &p, 0);
    // Pairs and contacts alternate each step; the other copy is last step's,
    // used for warm starting.
    BindAll(cmd);
    // The number of potential contacts is rarely 32 times the size of
    // the city. FindPairs writes the real owner/awake lists on the GPU.
    // Start the lanes that the last readback had work for, a quarter more and
    // what has been added since; the kernels stride over any excess.
    added_[steps_ % 8u] = addedNow_;
    addedNow_ = 0;
    unsigned fresh = 0;
    for (unsigned n : added_) fresh += n;
    // The audit build has none of the lists, and nothing to read back.
    const bool listed = !(settings_.debugFlags & AuditContacts), known = listed && primalKnown_;
    const auto room = [&](unsigned n) { return n + n / 4 + 512; };
    const unsigned guess = primalHint_ ? std::min(count_, 2u * primalHint_ + 512u) : count_;
    const unsigned work = known ? std::min(count_, room(std::max(primalHint_, primalGroups_[28])) + fresh) : guess;
    const UINT pass[3] = {work, UINT(steps_), capacity_};
    cmd->SetComputeRoot32BitConstants(1, 3, pass, 0);
    // External loads and force fields act on velocity before the solve.
    if (loadHigh_) Run(cmd, Loads, loadHigh_);
    if (loadHigh_ || !fields_.empty() || steps_ < afloatEnd_) Run(cmd, ApplyForces, count_);
    if (jointHigh_) {   // island sleep (AI_NAV_PHYSICS_GPU_JOINTS)
        Run(cmd, SleepInit, count_);
        for (unsigned hop = 0; hop < settings_.jointWakeHops; ++hop) {
            Run(cmd, SleepSpread, jointHigh_);
            Run(cmd, SleepCopy, count_);
        }
        Run(cmd, SleepApply, count_);
    }
    Run(cmd, Predict, count_);
    if (jointHigh_) Run(cmd, JointPrepare, jointHigh_);
    Run(cmd, ClearGrid, 2 * kBuckets * kGridLevels);
    Run(cmd, Insert, count_);
    // 256-thread groups: 2048 blocks of 1024 cells, then one group for the block sums.
    Run(cmd, GridScanBlocks, 2 * kBuckets * kGridLevels / 1024 * kThreads);
    Run(cmd, GridScanPartials, kThreads);
    Run(cmd, GridScatter, count_);
    Run(cmd, LargeCount, 1);
    Run(cmd, FindPairs, count_);
    // AI_NAV_PHYSICS_GPU_PAIR_LIST: four lanes for each body of `work`; the
    // kernels stride when there are more pairs than lanes.
    constexpr unsigned kPairLanes = 4;
    const auto pairs = [&](Kernel k, unsigned lanes) {
        lanes = known ? (std::max(1u, std::min(lanes, count_ * kPairLanes)) + kThreads - 1) / kThreads * kThreads : guess * kPairLanes;
        cmd->SetComputeRoot32BitConstant(1, (lanes + kPairLanes - 1) / kPairLanes, 0);
        Run(cmd, k, lanes);
    };
    const std::uint32_t* back = primalGroups_ + 24;   // BACK_PAIRS
    pairs(Sift, room(back[0]) + 4 * fresh);
    pairs(Narrow, room(back[1]) + room(back[2]) + room(back[3]) + 3 * fresh);
    pairs(Wake, room(back[0]) + 4 * fresh);
    cmd->SetComputeRoot32BitConstant(1, work, 0);
    Run(cmd, SortIncoming, work);
    mark(1);
    for (unsigned r = 0; r < kColorRounds; ++r) {
        Run(cmd, ColorPick, work);
        Run(cmd, ColorCommit, work);
    }
    Run(cmd, ColorHistogram, work);
    Run(cmd, ColorPrefix, 1);
    Run(cmd, ColorScatter, work);
    mark(2);
    // Plain dispatches: one per colour per iteration, the dual update fused
    // into Primal. ExecuteIndirect per colour cost ~20 us each on this GPU.
    // Sized by the groups each list took at the last readback, with room to
    // grow; Primal strides when it took more, pass after pass (a quarter of the
    // city released at once took 400 ms that way). So count in what has been
    // added since. Before the first readback: eight bodies to a group.
    const unsigned fullGroups = (count_ + 7) / 8;
    const unsigned half = primalHint_ ? std::min(fullGroups, (primalHint_ + primalHint_ / 2 + 519) / 8) : fullGroups;
    for (unsigned it = 0; it < settings_.iterations; ++it) {
        cmd->SetPipelineState(pso_[Primal].Get());
        for (unsigned c = 0; c < std::min(merge + 1, colorLimit); ++c) {
            const unsigned groups = std::max(1u, std::min(half, known ? primalGroups_[c] + primalGroups_[c] / 4 + 32 + fresh / 12 : half));
            dispatched_[c] = groups;
            cmd->SetComputeRoot32BitConstant(1, listed || c < merge ? c : 64u + c, 0);
            cmd->SetComputeRoot32BitConstant(1, groups, 3);
            cmd->Dispatch(groups, 1, 1);
            Barrier(cmd);
            ProfileMark(cmd, Primal, c);
        }
        if (settings_.debugFlags & 8u) Run(cmd, Dual, count_ * kPairsPerBody);
    }
    mark(3);
    Run(cmd, Finish, count_);
    Run(cmd, PackSpread, count_);
    mark(4);
    if ((settings_.debugFlags & (AuditContacts | AuditSolved)) == (AuditContacts | AuditSolved)) {
        // Revisit the very same pairs at their final transforms. The high
        // bit selects the read-only branch in the audit variant of Narrow.
        cmd->SetComputeRoot32BitConstant(1, work | 0x80000000u, 0);
        Run(cmd, Narrow, work * kPairLanes);
    }
    ++steps_;
}

void GpuRigidSolver::CopyBodies(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, std::uint64_t offset) {
    const BodyRange all{0, count_};
    CopyBodyRanges(cmd, dst, nullptr, &all, 1, offset);
}

void GpuRigidSolver::CopyBodyRanges(ID3D12GraphicsCommandList* cmd, ID3D12Resource* cpu, ID3D12Resource* render,
                                    const BodyRange* ranges, unsigned n, std::uint64_t cpuOffset) {
    if (!count_ || !n) return;
    Transition(cmd, Bodies, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    for (unsigned i = 0; i < n; ++i) {
        const std::uint64_t start = std::uint64_t(ranges[i].first) * sizeof(GpuBody);
        const std::uint64_t bytes = std::uint64_t(ranges[i].end - ranges[i].first) * sizeof(GpuBody);
        cmd->CopyBufferRegion(cpu, cpuOffset + start, buffers_[Bodies].Get(), start, bytes);
        if (render) cmd->CopyBufferRegion(render, start, buffers_[Bodies].Get(), start, bytes);
    }
    Transition(cmd, Bodies, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}

void GpuRigidSolver::CopyContacts(ID3D12GraphicsCommandList* cmd, ID3D12Resource* pairsDst, ID3D12Resource* contactsDst, unsigned contacts) {
    // Step() bound pairs = odd ? PairsB : PairsA with odd = (steps_ & 1) before it counted the step.
    const bool odd = ((steps_ - 1) & 1) != 0;
    const Buffer p = odd ? PairsB : PairsA, c = odd ? ContactsB : ContactsA;
    Transition(cmd, p, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    Transition(cmd, c, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    cmd->CopyBufferRegion(pairsDst, 0, buffers_[p].Get(), 0, std::uint64_t(count_) * kPairsPerBody * kPairBytes);
    if (contacts) cmd->CopyBufferRegion(contactsDst, 0, buffers_[c].Get(), 0, std::uint64_t(contacts) * kContactBytes);
    Transition(cmd, p, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    Transition(cmd, c, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}

void GpuRigidSolver::CopyPrimalGroups(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, std::uint64_t offset) {
    Transition(cmd, Stats, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    cmd->CopyBufferRegion(dst, offset, buffers_[Stats].Get(), 4ull * kStatGroups, 4ull * PrimalLists);
    Transition(cmd, Stats, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}

void GpuRigidSolver::CopyStats(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, std::uint64_t offset, bool audit) {
    Transition(cmd, Stats, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    cmd->CopyBufferRegion(dst, offset, buffers_[Stats].Get(), 0, 4ull * StatCount);
    if (audit && (settings_.debugFlags & AuditContacts)) {
        constexpr unsigned auditBase = 16u + 100u; // STAT_AUDIT, before LARGE_BASE
        static_assert(auditBase + BeforeWords <= 16u + 128u);
        cmd->CopyBufferRegion(dst, offset + 4ull * StatCount, buffers_[Stats].Get(), 4ull * auditBase, 4ull * BeforeWords);
        constexpr unsigned after = kStatTrace + kTraceStride * MaxTraces; // STAT_SOLVED
        cmd->CopyBufferRegion(dst, offset + 4ull * (StatCount + BeforeWords), buffers_[Stats].Get(),
                              4ull * after, 4ull * AfterWords);
    }
    Transition(cmd, Stats, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}

} // namespace Phys
