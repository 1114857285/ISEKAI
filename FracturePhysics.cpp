// AI_NAV_FRACTURE_PHYSICS
#include "FracturePhysics.h"
#include "Physics/PhysicsGpuDynamics.h"

#include <Windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

ID3D12Device* GetDirect3DDevice();   // Direct3D12.h

namespace Fracture {
namespace {
bool Flag(const char* name) {
    const char* v = std::getenv(name);
    return v && v[0] == '1';
}
} // namespace

// The GPU world and the queue it runs on (P0-2b). Steps are pipelined: Step
// waits for and returns the step Flush submitted; Flush submits the next one
// with every change made since, so the GPU solves while the CPU runs the rest
// of the frame (see FracturePhysics.h).
// Trace is answered on the CPU from the last resolved snapshot.
struct PhysicsWorld::Gpu {
    static constexpr unsigned kFrames = 3;   // command allocators in rotation (Phys::GpuDynamics frames)
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue;
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocators[kFrames], traceAllocator;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list, traceList;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence;
    HANDLE event = nullptr;
    UINT64 value = 0, done[kFrames] = {};
    bool failed = false;
    Phys::GpuDynamics world;
    std::uint64_t submitted = 0, steps = 0;
    int inflight = -1;            // ring slot submitted and not yet resolved
    bool due = false;             // Step returned results: the next step waits for Flush
    unsigned dueQuanta = 1;
    UINT64 traceDone = 0;
    double gpuMs = 0, waitMs = 0;

    // The existing readback describes the last substep per completed
    // Record, including overlaps already present before the solve.
    struct Contacts {
        std::uint64_t points=0, deep=0, excess=0, large=0, pool=0, resets=0, peakStep=0;
        float peak=0;
        void Sample(const Phys::GpuDynamics& dynamics, std::uint64_t step) {
            using S=Phys::GpuRigidSolver;
            const auto* st=dynamics.LastStats();
            points+=st[S::Contacts];
            deep+=st[S::DeepContacts];
            excess+=st[S::PairOverflow];
            large+=st[S::LargeOverflow];
            pool+=st[S::PoolOverflow];
            resets+=st[S::JointOverflow] >> 16;
            float d;
            std::memcpy(&d,st+S::DeepestBits,sizeof(d));
            if (d>peak) {
                peak=d; peakStep=step;
                if (d>3.f) { std::printf("[RigidContact] new deepest %.2f m at step %llu\n",d,step); std::fflush(stdout); }
            }
        }
        void Report(std::uint64_t n) const {
            std::printf("[RigidContact] samples=%llu points=%llu deep=%llu peak=%.4f at=%llu candidatesLost=%llu largeLost=%llu poolLost=%llu resets=%llu\n",
                        n,points,deep,peak,peakStep,excess,large,pool,resets);
        }
    } contacts;

    // Only the second step of a display frame can depend on a command
    // we just issued. Let the fence wake a worker to process those contacts
    // instead of parking a thread. No graphics list or swap chain access.
    struct Continuation {
        PTP_WAIT wait = nullptr;
        HANDLE ready = nullptr, complete = nullptr;
        void (*run)(void*) = nullptr;
        void* context = nullptr;
        static void CALLBACK Resume(PTP_CALLBACK_INSTANCE instance, void* p, PTP_WAIT, TP_WAIT_RESULT) {
            auto& c = *static_cast<Continuation*>(p);
            SetEventWhenCallbackReturns(instance, c.complete);
            c.run(c.context);
        }
        bool Init() {
            if (!ready) ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            if (!complete) complete = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            if (!wait) wait = CreateThreadpoolWait(Resume, this, nullptr);
            return ready && complete && wait;
        }
        void Join() {
            if (!run) return;
            WaitForSingleObject(complete, INFINITE);
            run = nullptr;
        }
        ~Continuation() {
            Join();
            if (wait) CloseThreadpoolWait(wait);
            if (ready) CloseHandle(ready);
            if (complete) CloseHandle(complete);
        }
    } continuation;

    ~Gpu() {
        continuation.Join();
        if (steps%600) contacts.Report(steps);
        if (queue && fence) { queue->Signal(fence.Get(), ++value); Wait(value); }   // nothing in flight at destruction
        if (event) CloseHandle(event);
    }
    bool Create(ID3D12Device* device) {
        // An asynchronous compute queue: the solver fills the gaps of the
        // frame on the graphics queue instead of taking turns with it. On a
        // DIRECT queue the heavy bench ran at 60 fps against Jolt's 98, the
        // GPU waiting 14 ms a frame (2026-12-20). DX12_PHYSICS_GPU_QUEUE=direct: the old queue.
        const char* kind = std::getenv("DX12_PHYSICS_GPU_QUEUE");
        const auto type = kind && std::strcmp(kind, "direct") == 0 ? D3D12_COMMAND_LIST_TYPE_DIRECT : D3D12_COMMAND_LIST_TYPE_COMPUTE;
        D3D12_COMMAND_QUEUE_DESC q{};
        q.Type = type;
        event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!event || FAILED(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue))) ||
            FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))) ||
            FAILED(device->CreateCommandAllocator(type, IID_PPV_ARGS(&traceAllocator))))
            return false;
        queue->SetName(type == D3D12_COMMAND_LIST_TYPE_COMPUTE ? L"FracturePhysics.Compute" : L"FracturePhysics.Direct");
        for (auto& a : allocators)
            if (FAILED(device->CreateCommandAllocator(type, IID_PPV_ARGS(&a)))) return false;
        return SUCCEEDED(device->CreateCommandList(0, type, allocators[0].Get(), nullptr, IID_PPV_ARGS(&list))) &&
               SUCCEEDED(device->CreateCommandList(0, type, traceAllocator.Get(), nullptr, IID_PPV_ARGS(&traceList))) &&
               SUCCEEDED(traceList->Close());
    }
    bool Wait(UINT64 v) {
        if (fence->GetCompletedValue() >= v) return true;
        LARGE_INTEGER start, end, hz;
        QueryPerformanceCounter(&start);
        fence->SetEventOnCompletion(v, event);
        const bool ok = WaitForSingleObject(event, 10000) == WAIT_OBJECT_0;
        QueryPerformanceCounter(&end); QueryPerformanceFrequency(&hz);
        waitMs += 1000.0 * double(end.QuadPart - start.QuadPart) / double(hz.QuadPart);
        if (!ok) { std::printf("[FracturePhysics] GPU world timed out after 10 s\n"); failed = true; }
        return ok;
    }
    UINT64 Run(ID3D12GraphicsCommandList* l) {
        ID3D12CommandList* lists[] = {l};
        queue->ExecuteCommandLists(1, lists);
        queue->Signal(fence.Get(), ++value);
        return value;
    }
    // The init list (allocator 0, already open): execute and wait.
    bool Initial() {
        if (FAILED(list->Close())) return false;
        done[0] = Run(list.Get());   // allocator 0 again for the first step, after this wait
        return Wait(done[0]);
    }
    // Record one step on the next allocator of the ring and submit it.
    bool Submit(unsigned quanta) {
        if (failed) return false;
        const unsigned k = unsigned(submitted % kFrames);
        if (!Wait(done[k]) || FAILED(allocators[k]->Reset()) || FAILED(list->Reset(allocators[k].Get(), nullptr))) { failed = true; return false; }
        const unsigned slot = world.Record(list.Get(), quanta);
        if (slot != k || FAILED(list->Close())) { failed = true; return false; }
        done[k] = Run(list.Get());
        ++submitted;
        inflight = int(slot);
        return true;
    }
    // Wait for the step in flight and decode it.
    bool Resolve() {
        if (inflight < 0) return false;
        const unsigned k = unsigned(inflight);
        inflight = -1;
        if (!Wait(done[k])) return false;
        world.Resolve(k);
        return true;
    }
};

PhysicsWorld::PhysicsWorld() = default;
PhysicsWorld::~PhysicsWorld() = default;

namespace {
PhysicsMode& RequestedMode() {
    static PhysicsMode mode = Flag("DX12_TEST_BUILD") && !std::getenv("DX12_PHYSICS_RECORD")
        && (!std::getenv("DX12_PHYSICS_GPU") || Flag("DX12_PHYSICS_GPU"))
        ? (Flag("DX12_PHYSICS_GPU_WHOLE_STEP") ? PhysicsMode::Gpu60 : PhysicsMode::Gpu) : PhysicsMode::Jolt;
    return mode;
}
} // namespace
PhysicsMode PhysicsWorld::Requested() { return RequestedMode(); }
bool PhysicsWorld::Switchable() { return Flag("DX12_TEST_BUILD"); }
void PhysicsWorld::Request(PhysicsMode mode) { RequestedMode() = Switchable() ? mode : PhysicsMode::Jolt; }
double PhysicsWorld::LastGpuStepMs() const { return gpu_ ? gpu_->world.LastStepMs() : 0.0; }

bool PhysicsWorld::Init(bool newTrial) {
    gpu_.reset();   // waits for its queue
    // BodyManager recycles IDs in reverse destruction order. A comparative
    // trial starts with a fresh allocator, broad phase and contact history.
    // A PHYREC02 recording owns a single stream, never truncate it on reset.
    if (newTrial && joltReady_ && !std::getenv("DX12_PHYSICS_RECORD")) {
        jolt_.Shutdown();
        joltReady_ = false;
    }
    if (joltReady_) jolt_.Clear();   // switching away: no bodies left behind for a later switch back
    const PhysicsMode want = Requested();
    if (want != PhysicsMode::Jolt) {
        ID3D12Device* device = GetDirect3DDevice();
        auto gpu = std::make_unique<Gpu>();
        Phys::GpuDynamics::Config config;
        config.frames = Gpu::kFrames;
        // P0-3 step-length test: one solver step per Step call (quanta ticks), as Jolt.
        config.wholeStep = want == PhysicsMode::Gpu60;
        config.solver.floats = true;
        config.renderCopies = true;   // AI_NAV_FRACTURE_POSE_GATHER
        config.adaptiveIterations = !Flag("DX12_PHYSICS_GPU_FIXED_ITERATIONS");   // 10 down to 7 as more wake
        UINT64 hz = 0;
        if (device && gpu->Create(device) && SUCCEEDED(gpu->queue->GetTimestampFrequency(&hz))) {
            config.timestampHz = hz;
            if (gpu->world.Init(device, gpu->list.Get(), config) && gpu->Initial()) {
                gpu_ = std::move(gpu);
                mode_ = want;
                D3D12_COMMAND_QUEUE_DESC qd = gpu_->queue->GetDesc();
                std::printf("[FracturePhysics] backend=gpu (test build), %s queue, pipelined, %s\n",
                            qd.Type == D3D12_COMMAND_LIST_TYPE_COMPUTE ? "compute" : "direct",
                            config.wholeStep ? "one step per call (60 Hz test)" : "1/120 s steps, at most 2 per call");
                return true;
            }
        }
        std::printf("[FracturePhysics] GPU world failed to start; using Jolt\n");
    }
    mode_ = PhysicsMode::Jolt;
    joltReady_ = jolt_.Init();
    if (joltReady_) std::printf("[FracturePhysics] backend=jolt\n");
    return joltReady_;
}

void PhysicsWorld::Clear() { if (gpu_) gpu_->world.Clear(); else jolt_.Clear(); }

bool PhysicsWorld::Render(RenderBodies& out) const {
    out = {};
    if (!gpu_) return false;
    const auto r = gpu_->world.RenderBodies();
    if (!r.latest) return false;
    out = {r.latest, r.previous, r.latestSerial, r.previousSerial, r.latestCount, r.previousCount, r.sleepTime};
    return true;
}

bool PhysicsWorld::Source(std::uint32_t id, BodySource& out) const {
    Phys::GpuDynamics::BodySource s;
    if (!gpu_ || !gpu_->world.Source(id, s)) return false;
    out = {s.slot, s.serial, s.moving, s.toPivot, s.added};
    return true;
}

bool PhysicsWorld::Terrain(const Heightfield& h, unsigned x0, unsigned z0, unsigned x1, unsigned z1) {
    return gpu_ ? gpu_->world.Terrain(h, x0, z0, x1, z1) : jolt_.Terrain(h, x0, z0, x1, z1);
}

bool PhysicsWorld::Add(std::uint32_t id, const std::vector<Box>& boxes, V pivot, const RigidPose& pose, bool moving,
                       const std::vector<float>& densities, std::uint32_t parent, float friction, const CutFace* cut) {
    if (gpu_ && cut) gpu_->world.Cut({cut->normal.x, cut->normal.y, cut->normal.z}, {cut->at.x, cut->at.y, cut->at.z}, cut->half, cut->id);
    return gpu_ ? gpu_->world.Add(id, boxes, pivot, pose, moving, densities, parent, friction) : jolt_.Add(id, boxes, pivot, pose, moving, densities);
}

void PhysicsWorld::Erase(std::uint32_t id) { if (gpu_) gpu_->world.Erase(id); else jolt_.Erase(id); }

bool PhysicsWorld::Read(std::uint32_t id, RigidPose& pose) const {
    return gpu_ ? gpu_->world.Read(id, pose) : jolt_.Read(id, pose);
}

bool PhysicsWorld::ReadMany(const std::vector<std::uint32_t>& ids, std::vector<RigidPose>& out) const {
    return gpu_ ? gpu_->world.ReadMany(ids, out) : jolt_.ReadMany(ids, out);
}

bool PhysicsWorld::Connect(std::uint32_t joint, std::uint32_t a, std::uint32_t b, V worldPoint) {
    return gpu_ ? gpu_->world.Connect(joint, a, b, worldPoint) : jolt_.Connect(joint, a, b, worldPoint);
}

void PhysicsWorld::Disconnect(std::uint32_t joint) { if (gpu_) gpu_->world.Disconnect(joint); else jolt_.Disconnect(joint); }

bool PhysicsWorld::Reaction(std::uint32_t joint, V& onB) const {
    return gpu_ ? gpu_->world.Reaction(joint, onB) : jolt_.Reaction(joint, onB);
}

void PhysicsWorld::Load(std::uint32_t id, V force, V point, float seconds, float delay, bool wave) {
    if (gpu_) gpu_->world.Load(id, force, point, seconds, delay, wave);
    else jolt_.Load(id, force, point, seconds, delay, wave);
}

void PhysicsWorld::Fields(const Phys::ForceField* in, std::size_t n) { if (gpu_) gpu_->world.Fields(in, n); }

void PhysicsWorld::Float(const Phys::Afloat* in, std::size_t n) { if (gpu_) gpu_->world.Float(in, n); }
bool PhysicsWorld::Floats() const { return gpu_ && gpu_->world.Floats(); }

void PhysicsWorld::LoadMany(const Shove* in, std::size_t n) {
    if (gpu_) gpu_->world.LoadMany(in, n);
    else for (std::size_t k = 0; k < n; ++k) jolt_.Load(in[k].id, in[k].force, in[k].at, in[k].seconds);
}

bool PhysicsWorld::Trace(V from, V direction, float length, V half, std::uint32_t& id, float& distance, V& normal,
                         float minMass) const {
    if (!gpu_) return jolt_.Trace(from, direction, length, half, id, distance, normal, minMass);
    // On the CPU, on the last resolved snapshot: answered at once, the GPU keeps working.
    return gpu_->world.TraceSnapshot(from, direction, length, half, minMass, id, distance, normal);
}

unsigned PhysicsWorld::ActiveCount() const { return gpu_ ? gpu_->world.ActiveCount() : jolt_.ActiveCount(); }
unsigned PhysicsWorld::InFlightTicks() const { return gpu_ && gpu_->inflight >= 0 ? gpu_->dueQuanta : 0u; }

bool PhysicsWorld::OnStepReady(void (*resume)(void*), void* context) {
    if (!gpu_ || gpu_->inflight < 0 || !resume) return false;
    auto& g = *gpu_;
    auto& c = g.continuation;
    const auto target = g.done[g.inflight];
    if (g.fence->GetCompletedValue() >= target || !c.Init()) return false;
    if (FAILED(g.fence->SetEventOnCompletion(target, c.ready))) return false;
    c.context = context;
    c.run = resume;
    // A lost GPU must still reach Resolve's existing timeout and error path.
    LARGE_INTEGER timeout{};
    timeout.QuadPart = -100000000LL;
    FILETIME limit{timeout.LowPart, DWORD(timeout.HighPart)};
    SetThreadpoolWait(c.wait, c.ready, &limit);
    return true;
}

void PhysicsWorld::JoinStep() {
    if (gpu_) gpu_->continuation.Join();
}

const std::vector<TouchEvent>& PhysicsWorld::Rests() const {
    static const std::vector<TouchEvent> none;
    return gpu_ ? gpu_->world.Rests() : none;
}

bool PhysicsWorld::Step(std::vector<TouchEvent>& out, unsigned quanta) {
    if (!gpu_) return jolt_.Step(out, quanta);
    Gpu& g = *gpu_;
    // Nothing in flight (the first step, or Flush was not called): run one now.
    if (g.inflight < 0 && !g.Submit(g.due ? g.dueQuanta : quanta)) { out.clear(); return false; }
    if (!g.Resolve()) { out.clear(); return false; }
    out = g.world.Events();
    g.due = true;
    g.dueQuanta = quanta;
    g.gpuMs += g.world.LastStepMs();
    g.contacts.Sample(g.world, g.steps+1);
    // DX12_PHYSICS_KERNEL_PROFILE=150: a report for each 150 steps by itself.
    static const int profileEvery=[]{const char* v=std::getenv("DX12_PHYSICS_KERNEL_PROFILE");return v?std::atoi(v):0;}();
    if (profileEvery>1 && (g.steps+1)%profileEvery==0) {
        std::printf("[GpuProfile] up to step %llu, awake %u, iterations %u\n",(unsigned long long)g.steps+1,g.world.ActiveCount(),g.world.IterationsUsed());
        g.world.ProfileReport();g.world.ProfileReset();
    }
    if (++g.steps % 600 == 0) {
        g.contacts.Report(g.steps);
        std::printf("[FracturePhysics] gpu steps=%llu solve %.2f ms, submit+wait %.2f ms per step, active=%u iterations=%u\n",
                    (unsigned long long)g.steps, g.gpuMs / 600.0, g.waitMs / 600.0, g.world.ActiveCount(), g.world.IterationsUsed());
        g.gpuMs = 0; g.waitMs = 0;
        if (g.steps == 1200 || g.steps % 3000 == 0) g.world.ProfileReport();   // DX12_PHYSICS_KERNEL_PROFILE=1: per-kernel GPU time, so far
    }
    return true;
}

void PhysicsWorld::Flush(unsigned following) {
    if (!gpu_ || !gpu_->due) return;
    gpu_->due = false;
    if (following) gpu_->dueQuanta = following;
    gpu_->Submit(gpu_->dueQuanta);
}

bool PhysicsWorld::Launch(std::uint32_t index, V foot, V impulse, float mass) {
    return gpu_ ? gpu_->world.Launch(index, foot, impulse, mass) : jolt_.Launch(index, foot, impulse, mass);
}

bool PhysicsWorld::Flight(std::uint32_t index, V& foot, V& speed, bool& supported) const {
    return gpu_ ? gpu_->world.Flight(index, foot, speed, supported) : jolt_.Flight(index, foot, speed, supported);
}

} // namespace Fracture
