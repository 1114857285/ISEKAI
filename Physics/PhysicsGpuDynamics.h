#pragma once
// AI_NAV_PHYSICS_GPU_DYNAMICS
// Fracture::Dynamics on the GPU solver (P0-2 of the 2026-12-19 architecture
// review). Same calls, ids and units as FractureDynamics.h, so the game and
// the replay tool can switch between Jolt and the GPU without other changes.
//
// The world lives on the GPU. Calls that change it are queued and recorded
// by Record() into the caller's command list, followed by the steps and a
// copy of the results into a readback ring slot. Resolve() decodes a
// finished slot; until then Read / ReadMany / Reaction / Flight / Step's
// events describe the last resolved step (one or two frames old in the
// game, the current step in a synchronous replay).
#include "PhysicsGpuRigid.h"
#include "../FractureDynamics.h"
#include "../FractureTopology.h"

#include <cmath>
#include <unordered_map>

namespace Phys {

class GpuDynamics {
public:
    struct Config {
        unsigned bodies = 131072, shapes = 393216, joints = 131072, frames = 1;
        std::uint64_t timestampHz = 0;   // ID3D12CommandQueue::GetTimestampFrequency of the queue that runs Record
        GpuRigidSettings solver{};
        // false: quanta solver steps of one tick (1/120 s). true: one step of
        // quanta ticks, as Jolt does (P0-3 step-length test, AI_NAV_PHYSICS_GPU_RIGID).
        bool wholeStep = false;
        // At most this many solver steps per Step call; a longer call splits its
        // ticks evenly. FractureAssembly turns to 40 Hz (quanta 3) when it falls
        // behind, so that each step costs less, as one 1/40 s Jolt step does;
        // three 1/120 s GPU steps cost more and kept it behind (2026-12-20 log).
        unsigned maxSubsteps = 2;
        // Also copy each step's bodies into a GPU buffer the renderer reads
        // (RenderBodies, AI_NAV_FRACTURE_POSE_GATHER). The game only.
        bool renderCopies = false;
        // Adaptive iteration budget (2026-12-19 review, decision 1): the full
        // solver.iterations while at most adaptiveLow bodies are awake, falling
        // linearly to adaptiveFloor at adaptiveHigh and beyond. Replays of both
        // recordings and the 12k pile (2026-12-20): 7 iterations keep the
        // deviation and the deepest contact; 5 let the pile sink (1.8 m, 14
        // contacts over 5 cm while settling). Off: always solver.iterations.
        bool adaptiveIterations = false;
        unsigned adaptiveLow = 1500, adaptiveHigh = 3000, adaptiveFloor = 7;
    };
    bool Init(ID3D12Device* device, ID3D12GraphicsCommandList* cmd, const Config& config);

    // Fracture::Dynamics, same meaning. Changes are queued until Record().
    void Clear();
    bool Terrain(const Fracture::Heightfield& h, unsigned x0, unsigned z0, unsigned x1, unsigned z1);
    // parent: the body this one breaks off, placed from its snapshot pose; the
    // GPU moves it along with the parent's motion since that snapshot (P0-2b).
    bool Add(std::uint32_t id, const std::vector<Fracture::Box>& boxes, Fracture::V pivot,
             const Fracture::RigidPose& pose, bool moving, const std::vector<float>& densities = {}, std::uint32_t parent = 0,
             float friction = 0.74f);
    // AI_NAV_FRACTURE_SLICE: the next body that is added has this face, in its rest frame.
    void Cut(Fracture::V normal, Fracture::V at, float half, std::uint32_t id) { cutNormal_ = normal; cutAt_ = at; cutHalf_ = half; cutId_ = id; }
    void Erase(std::uint32_t id);
    bool Connect(std::uint32_t joint, std::uint32_t a, std::uint32_t b, Fracture::V worldPoint);
    void Disconnect(std::uint32_t joint);
    void Load(std::uint32_t id, Fracture::V force, Fracture::V point, float seconds, float delay = 0.f, bool wave = false);
    void LoadMany(const Fracture::Shove* in, std::size_t n);
    void Float(const Afloat* in, std::size_t n);   // by id (AI_NAV_PHYSICS_AFLOAT)
    bool Floats() const { return config_.solver.floats; }
    void Fields(const ForceField* in, std::size_t n) { solver_.ClearFields(); for (std::size_t k = 0; k < n; ++k) solver_.AddField(in[k]); }
    bool Launch(std::uint32_t index, Fracture::V foot, Fracture::V impulse, float mass);
    // Replay support: put a moving body in a given state (centre of mass, rotation, velocities).
    bool SetState(std::uint32_t id, Fracture::V com, Fracture::Q rotation, Fracture::V velocity, Fracture::V angular, bool active);

    // Records the queued changes, `quanta` solver steps of Dynamics::tick
    // and the copy of their results. Returns the ring slot to Resolve once
    // the command list has executed. Returns ~0u if the next slot is
    // still pending. Its uploads and readbacks stay intact until Resolve.
    unsigned Record(ID3D12GraphicsCommandList* cmd, unsigned quanta);
    // Decodes a finished slot: poses, the step's contact events (one per
    // body pair, strongest, canonical order as Jolt's), reactions, actors.
    void Resolve(unsigned slot);
    void ProfileReset() { solver_.ProfileReset(); }
    void ProfileReport() const { solver_.ProfileReport(ticksPerMs_); }   // DX12_PHYSICS_KERNEL_PROFILE

    bool Read(std::uint32_t id, Fracture::RigidPose& pose) const;
    bool ReadMany(const std::vector<std::uint32_t>& ids, std::vector<Fracture::RigidPose>& out) const;
    bool Reaction(std::uint32_t joint, Fracture::V& onB) const;
    bool Flight(std::uint32_t index, Fracture::V& foot, Fracture::V& speed, bool& supported) const;
    // Fracture::Dynamics::Trace, deferred (AI_NAV_PHYSICS_GPU_TRACE): queued
    // queries run at the start of the next Record, on the state the game set
    // up to then; TraceResult reads them after that frame's Resolve. Returns
    // the query's index, or ~0u when this frame already has MaxTraces.
    unsigned QueueTrace(Fracture::V from, Fracture::V direction, float length, Fracture::V half, float minMass);
    bool TraceResult(unsigned query, std::uint32_t& id, float& distance, Fracture::V& normal) const;
    // The queued traces now, without a step (synchronous callers): record,
    // execute the list, then ResolveTracesNow; TraceResult reads them.
    void RecordTracesNow(ID3D12GraphicsCommandList* cmd);
    void ResolveTracesNow();
    // Fracture::Dynamics::Trace answered on the CPU at once, on the last
    // resolved snapshot (bodies added since: at their added pose). Same rules
    // and the same swept separating-axis test as the GPU queries; a grid of the
    // snapshot is built on the first query after each Resolve (P0-2b).
    bool TraceSnapshot(Fracture::V from, Fracture::V direction, float length, Fracture::V half, float minMass,
                       std::uint32_t& id, float& distance, Fracture::V& normal) const;
    unsigned ActiveCount() const { return active_; }
    const std::vector<Fracture::TouchEvent>& Events() const { return events_; }
    // AI_NAV_FRACTURE_REST: the forces between bodies, one step in four, in no
    // order. normal: the way a pushes b; impulse: kN; speed: half the width, m.
    const std::vector<Fracture::TouchEvent>& Rests() const { return rests_; }
    // Solver time of the last resolved Record, from GPU timestamps (ms).
    double LastStepMs() const { return stepMs_; }
    // Solver statistics of the last resolved step (GpuRigidSolver::Stat order).
    const std::uint32_t* LastStats() const { return stats_; }
    const std::uint32_t* ContactAudit() const { return audit_; }
    std::uint32_t RecordedId(unsigned slot) const { return slot < idOfSlot_.size() ? idOfSlot_[slot] : 0; }
    // Diagnostics: a joint's GPU record from the last snapshot.
    bool JointRecordOf(std::uint32_t joint, GpuRigidSolver::JointRecord& out) const {
        const auto it = joints_.find(joint);
        if (it == joints_.end() || it->second.handle < 0 || unsigned(it->second.handle) >= jointSnapshot_.size()) return false;
        out = jointSnapshot_[it->second.handle];
        return true;
    }
    // Diagnostics: awake moving bodies by speed (< 0.1, 0.1..1, > 1 m/s) and by
    // what they touch, and the per-phase GPU time of the last step.
    void AwakeBreakdown(unsigned out[3]) const {
        out[0] = out[1] = out[2] = 0;
        for (const auto& b : snapshot_) {
            if (b.x[3] <= 0.f || b.shape[1] == 0 || b.w[3] >= solver_.Settings().sleepTime) continue;
            const float v = std::sqrt(b.v[0] * b.v[0] + b.v[1] * b.v[1] + b.v[2] * b.v[2]);
            ++out[v < 0.1f ? 0 : (v < 1.f ? 1 : 2)];
        }
    }
    const double* PhaseMs() const { return phaseMs_; }
    // Diagnostics: with a body id set, the next Records also copy all pairs and
    // contacts; Resolve prints every contact that involves that body.
    void DebugBody(std::uint32_t id) { debugId_ = id; }
    // Diagnostics: the fastest body in the last snapshot (id, speed m/s, slot).
    void Fastest(std::uint32_t& id, float& speed, unsigned& slot) const {
        id = 0; speed = 0; slot = 0;
        for (unsigned s = 0; s < snapshot_.size(); ++s) {
            const auto& b = snapshot_[s];
            if (b.x[3] <= 0.f || b.shape[1] == 0) continue;
            const float v = std::sqrt(b.v[0] * b.v[0] + b.v[1] * b.v[1] + b.v[2] * b.v[2]);
            if (!(v <= speed)) { speed = v; slot = s; id = s < idOfSlot_.size() ? idOfSlot_[s] : 0; }
        }
    }
    // AI_NAV_FRACTURE_POSE_GATHER (P0-2c). The bodies of the last two resolved
    // steps in GPU memory (GpuBody records by slot; COMMON state, written on the
    // queue that runs Record), for a draw on another queue. The game steps the
    // physics after it submits a frame, up to twice, while that frame is
    // drawn. So each Record copies into one of five buffers that is neither
    // read by the last frame that called RenderBodies (pinned) nor one of the
    // last two resolved (the next frame may read them). The caller must not
    // record a frame that calls RenderBodies before its previous one finished
    // (the game waits for it at the start of each frame).
    struct RenderSource {
        ID3D12Resource* latest = nullptr;
        ID3D12Resource* previous = nullptr;   // null: no earlier resolved step
        std::uint32_t latestSerial = 0, previousSerial = 0, latestCount = 0, previousCount = 0;
        float sleepTime = 0;
    };
    RenderSource RenderBodies();
    // Where a body is drawn from: its slot and the first step that includes it
    // (until that step is resolved it is drawn at `added`), the vector from its
    // centre of mass to its pivot in the body frame, and `moving`.
    struct BodySource {
        std::uint32_t slot = 0, serial = 0;
        bool moving = false;
        Fracture::V toPivot{};
        Fracture::RigidPose added{};
    };
    bool Source(std::uint32_t id, BodySource& out) const;
    unsigned BodyCount() const { return unsigned(byId_.size()); }
    unsigned IterationsUsed() const { return iterationsUsed_; }   // of the last Record
    unsigned JointCount() const { return unsigned(joints_.size()); }
    GpuRigidSolver& Solver() { return solver_; }

private:
    struct Entry {
        unsigned slot = 0;
        bool moving = false;
        float pivot[3] = {}, comRest[3] = {};
        float mass = 0;
        Fracture::RigidPose added{};   // returned until the first step that includes it is resolved
        std::uint64_t serial = 0;       // the first Record that includes it (P0-2b: results arrive a step later)
        std::vector<GpuShape> shapes;   // collision shapes about the centre of mass (CPU queries)
        float radius = 0;               // bounding radius about the centre of mass
    };
    struct JointEntry { int handle = -1; bool flipped = false; std::uint64_t serial = 0; };
    struct Frame {
        Microsoft::WRL::ComPtr<ID3D12Resource> bodies, events, joints, stats, stamps, traces;
        GpuRigidSolver::UploadPages uploads;
        unsigned slots = 0, jointRecords = 0, quanta = 1, substeps = 1, traceCount = 0;
        const GpuBody* mappedBodies = nullptr;   // bodies, mapped once
        int render = -1;   // renderCopies: the render buffer this Record copied into
        std::uint64_t serial = 0;
        bool pending = false;
    };
    bool PoseOf(const Entry& e, Fracture::RigidPose& pose) const;
    Microsoft::WRL::ComPtr<ID3D12Resource> Readback(std::uint64_t bytes);

    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12QueryHeap> timer_;
    GpuRigidSolver solver_;
    Config config_;
    std::unordered_map<std::uint32_t, Entry> byId_;
    unsigned movingCount_ = 0;
    // Every changing slot, even a sleeping one, is copied on each
    // solve. Static pages are current until edited or reused.
    static constexpr unsigned slotsPerPage = 128;
    struct BodyPage { std::uint64_t revision; unsigned moving; };
    std::vector<BodyPage> bodyPages_;
    void EditPage(unsigned slot, int change);
    void SnapshotBodies(ID3D12GraphicsCommandList* cmd, Frame& f);
    std::vector<GpuRigidSolver::TraceQuery> pendingTraces_;
    struct TraceHit { bool hit = false; std::uint32_t id = 0; float distance = 0; Fracture::V normal{}; };
    std::vector<TraceHit> traceHits_;
    Microsoft::WRL::ComPtr<ID3D12Resource> traceNow_;
    unsigned traceNowCount_ = 0;
    void CommitEdits(ID3D12GraphicsCommandList* cmd);
    // CPU query grid over the snapshot (TraceSnapshot), rebuilt after each Resolve.
    struct QueryItem { std::uint32_t id; float x[3], q[4], radius; const Entry* e; };
    mutable bool queryDirty_ = true;
    mutable std::vector<QueryItem> queryItems_;
    mutable std::vector<std::uint32_t> queryStart_[3], queryList_[3], queryLarge_, queryPending_, queryStamp_;   // 3 = kQueryLevels
    mutable std::uint32_t queryVisit_ = 0, queryAsked_ = 0;
    mutable bool queryBuilt_ = false;
    bool QueryItemOf(std::uint32_t slot, QueryItem&) const;
    struct Decoded { std::uint64_t key; std::uint32_t order; Fracture::TouchEvent e; };
    std::vector<GpuRigidSolver::LoadIn> shoves_;
    std::vector<Afloat> afloat_;
    std::vector<Decoded> decoded_;   // the contacts of a step as read
    std::vector<const Entry*> slotEntry_;   // slot -> its body (byId_ nodes do not move), for the query grid
    // ReadMany: FractureAssembly reads the same ids, in the same order, every
    // step until a body is added or erased. Keep the entries of the last list.
    std::uint64_t entriesVersion_ = 0;
    mutable std::uint64_t readVersion_ = ~0ull;
    mutable std::vector<std::uint32_t> readIds_;
    mutable std::vector<const Entry*> readEntries_;
    // Bodies erased since the last Record (id -> slot, serial): a child added in
    // the same batch is placed from its parent's snapshot pose.
    struct Erased { unsigned slot; std::uint64_t serial; };
    std::unordered_map<std::uint32_t, Erased> erasedThisBatch_;
    Fracture::V cutNormal_{}, cutAt_{};
    float cutHalf_ = 0;
    std::uint32_t cutId_ = 0;
    void BuildQueryGrid() const;
    void DecodeTraces(ID3D12Resource* readback, unsigned count);   // FractureDynamics movingCount: moving bodies and actors (rest packing)
    std::vector<std::uint32_t> idOfSlot_;          // slot -> id (actors: actorBase + row)
    std::unordered_map<std::uint32_t, JointEntry> joints_;
    std::unordered_map<std::uint32_t, unsigned> actors_;   // row -> slot
    struct ActorStart { std::uint64_t serial = 0; Fracture::V foot{}, speed{}; };
    std::unordered_map<std::uint32_t, ActorStart> actorStart_;   // row -> launch, until its first step is resolved
    // Records so far, and the newest one Resolve has decoded. A body, joint or
    // actor is in the snapshot only once a Record that includes it is resolved.
    std::uint64_t recordSerial_ = 0, resolvedSerial_ = 0;
    std::vector<Frame> frames_;
    ID3D12Device* rawDevice_ = nullptr;
    unsigned iterationsUsed_ = 0;
    struct RenderCopy { Microsoft::WRL::ComPtr<ID3D12Resource> buffer; unsigned capacity = 0, slots = 0; std::uint64_t serial = 0; };
    static constexpr int kRenderCopies = 5;
    RenderCopy render_[kRenderCopies];
    int latestRender_ = -1, previousRender_ = -1, pinned_[2] = {-1, -1};
    int TakeRenderCopy(unsigned slots);
    // Changed samples since the last Record: one bounding rectangle over grid_.
    bool terrainPending_ = false;
    unsigned tx0_ = 0, tz0_ = 0, tx1_ = 0, tz1_ = 0;
    bool terrainSet_ = false;
    Fracture::Heightfield grid_;   // the heights the GPU has, to send only what really changed
    std::vector<std::uint32_t> stamp_;   // per sample: serial of the edit that last changed it
    std::uint32_t serial_ = 0;
    unsigned nextFrame_ = 0, colorsHint_ = 0;
    double ticksPerMs_ = 0;
    // Last resolved snapshot.
    // The last resolved poses, read in place from that frame's readback buffer
    // (mapped for good): with the ring of frames it is not written again until
    // two more steps have been recorded and resolved. No copy of ~10 MB a step.
    struct SnapshotView {
        const GpuBody* data = nullptr;
        std::size_t count = 0;
        std::size_t size() const { return count; }
        const GpuBody& operator[](std::size_t i) const { return data[i]; }
        const GpuBody* begin() const { return data; }
        const GpuBody* end() const { return data + count; }
    } snapshot_;
    std::vector<GpuRigidSolver::JointRecord> jointSnapshot_;
    std::vector<Fracture::TouchEvent> events_, rests_;
    unsigned active_ = 0;
    unsigned resolvedQuanta_ = 1;
    double stepMs_ = 0;
    std::uint32_t stats_[GpuRigidSolver::StatCount] = {};
    std::uint32_t audit_[GpuRigidSolver::AuditWords] = {};
    double phaseMs_[4] = {};   // broad + narrow, colouring, solve, finish (summed over the quanta)
    std::uint32_t debugId_ = 0;
    Microsoft::WRL::ComPtr<ID3D12Resource> debugPairs_, debugContacts_;
    unsigned debugContactCount_ = 0, debugSlots_ = 0;
};

} // namespace Phys
