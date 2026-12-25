#pragma once
// AI_NAV_PHYSICS_GPU_RIGID
// Host side of the GPU rigid solver (Res/physics_rigid.hlsl). Renderer
// independent: it takes any D3D12 device and records into the caller's
// DIRECT command list, so the headless bench and the game use the same code.
// Design, sources and the Jolt parity list: Docs/IsekaiSandbox/CrownCity/GPU_RIGID_CN.md.
//
// AI_NAV_PHYSICS_EXTEND: new per-step kernels go in Kernel and kEntries in
// the same order as they are recorded in Step().
#include "PhysicsForceField.h"
#include "PhysicsAfloat.h"
#include <d3d12.h>
#include <wrl/client.h>
#include <intrin.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <queue>
#include <set>
#include <vector>

namespace Phys {

// Mirrors struct Body in physics_rigid.hlsl (224 bytes). Units: m, t, s.
// Position is the centre of mass; the body frame is the rest frame of its boxes.
struct GpuBody {
    float x[4];        // centre of mass, w = mass (0 = static)
    float q[4];        // orientation x y z w
    float v[4];        // linear velocity at the centre of mass, w = friction
    float w[4];        // angular velocity, w = time at rest (GPU)
    float x0[4], q0[4], y[4], qy[4];   // solver scratch, filled on the GPU
    float half[4];     // enclosing body-frame half extents, w = bounding radius, both about the COM
    float inertia[4];  // body-frame inertia diagonal (xx yy zz), w = adaptive warm-start weight
    float rest[4];     // sleep reference pose (GPU scratch)
    float restQ[4];
    std::uint32_t shape[4];  // x = first shape, y = shape count (AI_NAV_PHYSICS_GPU_COMPOUND)
    float inertiaOff[4];     // body-frame inertia off-diagonal: xy, xz, yz
};
static_assert(sizeof(GpuBody) == 224, "GpuBody must match physics_rigid.hlsl");

// One collision shape of a body, in the body frame relative to the centre of
// mass. center[3] = type: 0 box (half = half extents), 1 capsule (half[0] =
// radius, half[1] = half segment length; the segment runs along body y).
struct GpuShape {
    float center[4];
    float half[4];
};
enum class ShapeType : int { Box = 0, Capsule = 1 };

// World pose of a body being made (origin = the frame its shapes are given in).
struct BodyPose { float origin[3]; float rotation[4]; float velocity[3]; float angular[3]; };

// AI_NAV_PHYSICS_GPU_ACTORS. Body kinds (GpuBody.shape[2]; the solver adds its own bits).
enum BodyFlags : std::uint32_t {
    BodyKinematic = 2,    // moved by the game with MoveKinematic, never by forces (infinite mass)
    BodyNoRotation = 4,   // translation only: Jolt's actor capsules (soldiers in flight)
    BodyAwake = 8,        // never sleeps
    BodyCut = 256,        // AI_NAV_FRACTURE_SLICE: one more shape than it counts, the plane of its cut
    BodyGroups = 512,     // AI_NAV_PHYSICS_GPU_GROUPS: and after that the bounds of each 16 boxes, then of each 256 (set by Add)
    BodySupported = 16,   // read back: an actor stood on something in the last step
};
// A single-capsule body: an actor (dynamic, BodyNoRotation | BodyAwake, as
// Fracture::Dynamics::Launch: radius 0.32, half height 0.89) or one bone of
// a kinematic giant (mass 0 with BodyKinematic). Capsule along the pose's y.
void MakeCapsuleBody(float radius, float halfSegment, float mass, const BodyPose& pose, float friction,
                     std::uint32_t flags, std::vector<GpuShape>& shapes, GpuBody& out);
static_assert(sizeof(GpuShape) == 32, "GpuShape must match shapes[] in physics_rigid.hlsl");

// Box in a body's rest frame, with its density (t/m^3).
struct RestBox { float lo[3], hi[3]; float density; };

// AI_NAV_PHYSICS_GPU_COMPOUND. Builds a body from boxes in its rest frame,
// like Fracture::Dynamics::Add: mass and full inertia tensor about the centre
// of mass (parallel-axis theorem), shapes relative to that centre, and the
// same contact-box shrink as FractureDynamics (min(3.2 cm, 9% of the smallest
// half extent), mass kept). origin/rotation is the world pose of the rest
// frame's origin; the returned body sits at the world centre of mass.
// Appends the shapes to `shapes`. Returns the centre of mass in the rest frame.
void MakeCompoundBody(const RestBox* boxes, unsigned count, const BodyPose& pose, float friction, bool moving,
                      std::vector<GpuShape>& shapes, GpuBody& out, float comRest[3]);

struct GpuRigidSettings {
    float h = 1.f / 120.f;          // same tick as Fracture::Dynamics
    float gravity = -9.80665f;
    float alpha = 0.95f;            // demo uses 0.99; 1%/step is too slow for fast heavy debris at 120 Hz
    float gamma = 0.999f;
    float betaLin = 10000.f;        // scaled by effective mass in the shader
    float kMin = 1.f;               // scaled by effective mass in the shader
    float kMax = 1.0e10f;
    float slop = 0.006f;            // Jolt mPenetrationSlop
    float speculative = 0.012f;     // Jolt mSpeculativeContactDistance
    float angularDamping = 0.082f;  // FractureDynamics body setting
    float cellSize = 4.4f;          // >= largest bounding diameter
    float stickThreshold = 1e-5f;   // avbd-demo3d STICK_THRESH
    unsigned iterations = 10;
    // Colours from this one on share one dispatch per iteration (0 = one each).
    unsigned mergeColorsFrom = 3;
    // Diagnostics: record only kernels with index < lastKernel (see Kernel order).
    unsigned lastKernel = ~0u;
    unsigned debugFlags = 0;  // physics_rigid.hlsl Params.debugFlags (16: earlier overlap rule, by velocity)
    // AI_NAV_PHYSICS_GPU_SLEEP: Jolt values (mTimeBeforeSleep 0.4 s, mPointVelocitySleepThreshold 0.064 m/s).
    float sleepTime = 0.4f;
    float sleepSpeed = 0.064f;
    float wakeSpeed = 0.25f;  // an awake neighbour faster than this wakes a sleeper it touches
    float kStart = 1.f;       // new-contact normal stiffness, in units of effective mass / h^2
    unsigned contactsPerBody = 8;  // contact pool size = capacity * contactsPerBody
    unsigned terrainSamples = 0;   // heightfield capacity (nx * nz); 0 = flat ground at y = 0
    unsigned loadCapacity = 131072; // point loads alive at once: one to five for each body in the water
    unsigned eventCapacity = 65536; // contact events kept between ResetEvents calls
    unsigned jointCapacity = 131072; // point joints alive at once
    unsigned jointWakeHops = 4;      // island rest time spreads this many joints per step
    bool floats = false;             // AI_NAV_PHYSICS_AFLOAT: room for the water that each body is in
};

class GpuRigidSolver {
public:
    // stats() layout, mirrored from the shader.
    enum Stat : unsigned { PairOverflow, IncomingOverflow, Uncolored, ColorsUsed, Contacts, DeepestBits, PairsTouching,
                           DeepContacts, Awake, Woken, PoolCursor, PoolOverflow, EventImpulse10, JointOverflow, LargeOverflow,
                           LargeBodies, StatCount = 16 };

    bool Init(ID3D12Device* device, unsigned capacity, unsigned shapeCapacity, const GpuRigidSettings& settings = {});
    // Records the upload of bodies and their shapes; keep the solver alive until the list has executed.
    bool Upload(ID3D12GraphicsCommandList* cmd, const std::vector<GpuBody>& bodies, const std::vector<GpuShape>& shapes);
    // Records one full solver step. colorsHint is the number of colours the
    // previous step used (from stats); the solver dispatches hint + 2 colours,
    // and any body that would need more joins the last one, so a stale hint
    // never drops a body. 0 = use all MaxColors.
    // Optional per-phase timestamps: 5 queries from firstQuery (start,
    // after broad+narrow, after colouring, after solve, end).
    void Step(ID3D12GraphicsCommandList* cmd, unsigned colorsHint = 0,
              ID3D12QueryHeap* timer = nullptr, unsigned firstQuery = 0);
    static constexpr unsigned MaxColors = 24;
    static constexpr unsigned PhaseQueries = 5;
    // Records copies for host readback (destination must be a READBACK buffer).
    void CopyBodies(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, std::uint64_t offset = 0);
    // [first,end) retains slot addresses in both copies. The selected
    // render buffer is in COMMON, and is not in use by the graphics queue.
    struct BodyRange { unsigned first, end; };
    void CopyBodyRanges(ID3D12GraphicsCommandList* cmd, ID3D12Resource* cpu, ID3D12Resource* render,
                        const BodyRange* ranges, unsigned n, std::uint64_t cpuOffset = 0);

    // AI_NAV_PHYSICS_GPU_TERRAIN. Ground heightfield in the layout of
    // Fracture::Heightfield (heights relative to lower[1], row-major in z,
    // nx * nz samples). SetTerrain installs the whole grid; UpdateTerrain
    // copies the rectangle [x0,x1) x [z0,z1) from the same full array, as
    // Dynamics::Terrain does, and wakes the sleeping bodies above it. Call
    // after Upload. GpuDynamics retains upload pages through Resolve.
    // Standalone callers retain the last eight uploads of each kind.
    bool SetTerrain(ID3D12GraphicsCommandList* cmd, const float* heights, unsigned nx, unsigned nz,
                    const float lower[3], float pitch);
    // stamps (optional, full grid like heights): the serial of the last edit
    // that changed each sample; then only bodies over samples stamped with
    // `serial` wake, not the whole rectangle (AI_NAV_PHYSICS_GPU_TERRAIN).
    bool UpdateTerrain(ID3D12GraphicsCommandList* cmd, const float* heights, unsigned x0, unsigned z0,
                       unsigned x1, unsigned z1, const std::uint32_t* stamps = nullptr, std::uint32_t serial = 0);
    // Optional replay-only classification, compiled out of the game kernels.
    static constexpr unsigned AuditContacts = 512u, AuditSolved = 2048u;
    static constexpr unsigned BeforeWords = 28u, AfterWords = 32u, AuditWords = BeforeWords + AfterWords;
    void CopyStats(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, std::uint64_t offset, bool audit = false);
    // Diagnostics: the last step's pairs (16 bytes per slot, PairsPerBody per body) and
    // contact pool (96 bytes each), as the shader has them.
    void CopyContacts(ID3D12GraphicsCommandList* cmd, ID3D12Resource* pairsDst, ID3D12Resource* contactsDst, unsigned contacts);
    static constexpr unsigned PairsPerBody = 32;
    // Solver iterations of the next Steps (GpuDynamics's adaptive budget).
    void SetIterations(unsigned n) { settings_.iterations = n < 1u ? 1u : (n > 32u ? 32u : n); }
    unsigned BodyCount() const { return count_; }   // slots in use, free ones included (high-water mark)
    unsigned ShapeHigh() const { return shapeHigh_; }   // shape slots in use (high-water mark)
    // AI_NAV_PHYSICS_GPU_PACK: FractureDynamics' rest packing (on with 760 or
    // more moving bodies). Buried rubble is held in the soil whenever it runs.
    void SetPacking(bool on) { packing_ = on; }
    // Awake bodies at the last readback (0 = unknown): sizes Primal's grid.
    void SetAwakeHint(unsigned awake) { primalHint_ = awake; }
    // The thread groups that each list of Primal took, read back from a step,
    // and from word 24 the pairs and awake bodies (physics_rigid.hlsl BACK_PAIRS).
    static constexpr unsigned PrimalLists = 32;
    void CopyPrimalGroups(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, std::uint64_t offset);
    std::uint32_t PrimalGroups(unsigned list) const { return primalGroups_[list]; }
    std::uint32_t LastDispatched(unsigned list) const { return dispatched_[list]; }
    void SetPrimalGroups(const std::uint32_t* groups) { std::copy_n(groups, PrimalLists, primalGroups_); primalKnown_ = true; }
    // AI_NAV_PHYSICS_GPU_TRACE. Fracture::Dynamics::Trace, batched: up to
    // MaxTraces ray (half = 0) or box casts against the moving bodies, run on
    // the current state when recorded. CopyTraces copies TraceBytes per query;
    // TraceHitOf decodes one from the readback.
    static constexpr unsigned MaxTraces = 64, TraceBytes = 80;
    struct TraceQuery { float from[3]; float direction[3]; float length; float half[3]; float minMass; };
    void RecordTraces(ID3D12GraphicsCommandList* cmd, const TraceQuery* queries, unsigned count);
    void CopyTraces(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, std::uint64_t offset);
    unsigned TraceCount() const { return traceCount_; }
    static bool TraceHitOf(const void* words, unsigned q, unsigned& slot, float& distance, float normal[3]);
    // Length of the following steps (s). Loads and fields count steps of the
    // initial length; a longer step only frees their records later.
    void SetStepLength(float h) { if (h > 0.f && std::isfinite(h)) settings_.h = h; }
    // Diagnostics (DX12_PHYSICS_KERNEL_PROFILE=1): a timestamp after every
    // dispatch. Synchronous use only (replay, benches): ProfileResolve at the
    // end of the command list, ProfileCollect once it has executed.
    void ProfileResolve(ID3D12GraphicsCommandList* cmd);
    void ProfileCollect();
    void ProfileReport(double ticksPerMs) const;
    void ProfileReset() {
        std::fill(std::begin(profileMs_),std::end(profileMs_),0.);std::fill(std::begin(profileCalls_),std::end(profileCalls_),0);
        std::fill(std::begin(profileHist_),std::end(profileHist_),0);std::fill(std::begin(profileScan_),std::end(profileScan_),0);
        std::fill(std::begin(profileColourMs_),std::end(profileColourMs_),0.);std::fill(std::begin(profileColourCalls_),std::end(profileColourCalls_),0);
        std::fill(std::begin(profileColourBodies_),std::end(profileColourBodies_),0);
        std::fill(std::begin(profileColourMaxContacts_),std::end(profileColourMaxContacts_),0);
        std::fill(std::begin(profileBusy_),std::end(profileBusy_),0);profileLongest_=0;
        profileSteps_=profileSamples_=profileScanMaxSum_=0;
    }
    const GpuRigidSettings& Settings() const { return settings_; }

    // AI_NAV_PHYSICS_GPU_EDITS. Bodies come and go between steps, as with
    // Fracture::Dynamics::Add / Erase. Add returns the body's slot (its index
    // in the body buffer and in CopyBodies), or -1 when full; body.shape is
    // filled in here. Erase frees a slot and wakes the sleeping bodies near it.
    // Both are queued and take effect when Commit records them, before the
    // next Step. A slot freed by one Commit is reused from the next one,
    // lowest first, so the same calls always give the same slots.
    int Add(const GpuBody& body, const GpuShape* shapes, unsigned shapeCount);
    // An add placed from a snapshot of parentSlot (P0-2b): the GPU carries it
    // along the parent's motion since that snapshot (physics_rigid.hlsl RebaseAdds).
    int AddFrom(const GpuBody& body, const GpuShape* shapes, unsigned shapeCount, unsigned parentSlot, const GpuBody& parentSnapshot);
    bool Erase(unsigned slot);
    bool Commit(ID3D12GraphicsCommandList* cmd);
    bool Live(unsigned slot) const { return slot < slotShapes_.size() && slotShapes_[slot].count; }
    // AI_NAV_PHYSICS_GPU_ACTORS. Drive a kinematic body (BodyKinematic): it
    // reaches `position` / `rotation` (centre of the body) after `seconds`
    // of steps, pushing whatever is in the way, and wakes what it touches.
    // Its start pose is the previous target, so the motion is continuous.
    bool MoveKinematic(unsigned slot, const float position[3], const float rotation[4], float seconds);
    // Overwrite a moving body's state (centre of mass, rotation, velocities), awake or asleep.
    bool SetState(unsigned slot, const float position[3], const float rotation[4], const float velocity[3], const float angular[3],
                  bool awake);

    // AI_NAV_PHYSICS_GPU_FORCES. Same contract as Fracture::Dynamics::Load:
    // force in kN (t m/s^2) at a world-space material point, spread over
    // `seconds` after `delay`; `wave` gives a steep front and a linear decay
    // with the same total impulse. Ignored for static bodies. A load on a
    // body that is erased later simply stops. Takes effect from the next Step.
    bool Load(unsigned slot, const float force[3], const float point[3], float seconds, float delay = 0.f, bool wave = false);
    struct LoadIn { unsigned slot; float force[3], point[3], seconds; };
    void LoadMany(const LoadIn* in, std::size_t n);
    // The water that these bodies (by slot) are in, until told anew or for kAfloat steps.
    static constexpr unsigned kAfloat = 16;
    void Float(const Afloat* in, std::size_t n);
    // A force field from the next Step for `duration` seconds after `start`.
    bool AddField(const ForceField& field);
    // Pull bodies toward the centre, then throw them out (spec: spatial collapse).
    bool AddCollapse(const float center[3], float radius, float pull, float pullSeconds, float push, float pushSeconds);
    void ClearFields();
    static constexpr unsigned MaxFields = 32;

    // AI_NAV_PHYSICS_GPU_EVENTS. Impacts stay on the GPU. Each Step appends
    // one event per body pair hit at >= 1 m/s (FractureDynamics' filter),
    // records each body's strongest impulse and lists every body hit once
    // (dirty nodes for fracture). ResetEvents starts a new window; call it
    // once per frame before the steps. Readback is optional (tests, audio).
    struct Event {
        std::uint32_t a, b, step, rests; // a = owner slot, b = slot or Ground; 1: not an impact but a load (AI_NAV_FRACTURE_REST)
        float point[3], speed;           // closing speed, m/s
        float normal[3], impulse;        // normal from a toward b; impulse in t m/s
    };
    static_assert(sizeof(Event) == 48, "Event must match physics_rigid.hlsl");
    static constexpr std::uint32_t Ground = 0xfffffffeu;
    void ResetEvents(ID3D12GraphicsCommandList* cmd);
    // Copies {count, dropped, dirty count, capacity} then up to maxEvents events.
    void CopyEvents(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, std::uint64_t offset, unsigned maxEvents);
    // Copies the dirty list (slots), up to maxBodies.
    void CopyDirty(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, std::uint64_t offset, unsigned maxBodies);

    // AI_NAV_PHYSICS_GPU_JOINTS. Same contract as Fracture::Dynamics::Connect:
    // a point joint holding body a and body b (or Ground) together at a world
    // point, from the next Step. Returns a handle, or -1. A joint whose body
    // is erased (or whose slot is reused) stops by itself.
    int Connect(unsigned a, unsigned b, const float worldPoint[3]);
    void Disconnect(int joint);
    // Joint records as the GPU keeps them (96 bytes each, handles [0, count)).
    struct JointRecord {
        std::uint32_t a, b, generationA, generationB;
        float anchorA[3]; std::uint32_t flags;   // flags: 1 active, 4 solved in the last step
        float anchorB[3]; std::uint32_t id;
        float lambda[3], pad0;                    // force on b (kN); a gets the opposite
        float k[3], pad1;
        float gap[3], pad2;
    };
    static_assert(sizeof(JointRecord) == 96, "JointRecord must match physics_rigid.hlsl");
    void CopyJoints(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, std::uint64_t offset, unsigned count);
    // Jolt's Reaction: the world impulse the joint applied to b in the last step (0 when it was resting).
    static void Reaction(const JointRecord& r, float h, float onB[3]) {
        const bool solved = (r.flags & 5u) == 5u;
        for (int k = 0; k < 3; ++k) onB[k] = solved ? r.lambda[k] * h : 0.f;
    }
    unsigned JointCount() const { return jointHigh_; }

private:
    enum Kernel : unsigned { Predict, ClearGrid, Insert, FindPairs, Narrow, ColorPick, ColorCommit,
                             ColorHistogram, ColorPrefix, ColorScatter, Primal, Dual, Finish, InitPairs, Wake, SortIncoming, TerrainWake, ApplyEdits,
                             Loads, ApplyForces, ClearEvents, JointPrepare, SleepInit, SleepSpread, SleepCopy, SleepApply,
                             LargeCount, PackSpread, GridScanBlocks, GridScanPartials, GridScatter,
                             TraceClear, TraceFirst, TraceWinner, TraceOut, RebaseAdds, Sift, KernelCount };
    struct Params {
        std::uint32_t bodyCount, colorLimit; float h, gravity;
        float alpha, gamma, betaLin, kMin;
        float kMax, slop, speculative, angularDamping;
        float cellSize, stickThreshold; std::uint32_t debugFlags, contactCapacity;
        float sleepTime, sleepSpeed, wakeSpeed, kStart;
        std::uint32_t packing;   // AI_NAV_PHYSICS_GPU_PACK
    };
    static_assert(sizeof(Params) == 84, "Params must match cbuffer Params");

    // Root UAVs cost 2 of the 64 root DWORDs: buffers indexed by body share
    // one where they can (see the register list in physics_rigid.hlsl).
    enum Buffer : unsigned { Bodies, GridHead, PairsA, ContactsA, PairsB, ContactsB, Incoming, ColorData,
                             Stats, Shapes, Terrain, Edits, EditShapes, Forces, Events, Impact, Joints, JointList, Packs, BufferCount };
    bool Allocate(Buffer b, std::uint64_t bytes);
    void Barrier(ID3D12GraphicsCommandList* cmd);
    void Run(ID3D12GraphicsCommandList* cmd, Kernel k, unsigned threads);
    void Transition(ID3D12GraphicsCommandList* cmd, Buffer b, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to);
    bool Stage(ID3D12GraphicsCommandList* cmd, Buffer target, const void* data, std::uint64_t bytes,
               Microsoft::WRL::ComPtr<ID3D12Resource>& upload);
    // Compute submissions advance independently of the graphics upload
    // ring. A dynamics readback slot owns all sources of the same list.
    friend class GpuDynamics;
    using Resource = Microsoft::WRL::ComPtr<ID3D12Resource>;
    struct UploadPage {
        Resource resource;
        std::uint8_t* mapped = nullptr;
        std::uint64_t size = 0, used = 0;
    };
    struct UploadSlice {
        ID3D12Resource* source;
        std::uint8_t* data;
        std::uint64_t offset;
    };
    struct UploadPages {
        std::vector<UploadPage> pages;
        Resource previousTerrain;  // at most one heightfield switch per Record
    };
    using RecentUploads = std::deque<Resource>;
    UploadPages* recording_ = nullptr;
    struct Recording {
        GpuRigidSolver& solver;
        Recording(GpuRigidSolver& owner, UploadPages& slot) : solver(owner) {
            for (auto& page : slot.pages) page.used = 0;
            solver.recording_ = &slot;
        }
        Recording(const Recording&) = delete;
        Recording& operator=(const Recording&) = delete;
        ~Recording() { solver.recording_ = nullptr; }
    };
    UploadSlice ReserveUpload(std::uint64_t bytes, RecentUploads& standalone);
    UploadPage NewUploadPage(std::uint64_t bytes);
    bool TerrainCopy(ID3D12GraphicsCommandList* cmd, const float* heights, unsigned x0, unsigned z0, unsigned x1,
                     unsigned z1, bool wake, const std::uint32_t* stamps = nullptr, std::uint32_t serial = 0);
    void BindAll(ID3D12GraphicsCommandList* cmd);
    struct TerrainInfo { float lower[3] = {}, pitch = 1; unsigned nx = 0, nz = 0; bool on = false; } terrain_;
    RecentUploads terrainUploads_;
    // Edits (AI_NAV_PHYSICS_GPU_EDITS).
    struct EditRecord { std::uint32_t slot, kind, pad0, pad1; GpuBody body; };
    static_assert(sizeof(EditRecord) == 240, "EditRecord must match struct Edit in physics_rigid.hlsl");
    struct Range { unsigned start = 0, count = 0; };
    bool AllocShapes(unsigned count, unsigned& start);
    std::vector<GpuShape> grouped_;   // of the body being added (AI_NAV_PHYSICS_GPU_GROUPS)
    void FreeShapes(Range r);
    std::vector<Range> slotShapes_;                 // per slot; count 0 = free
    std::priority_queue<unsigned, std::vector<unsigned>, std::greater<unsigned>> freeSlots_;
    std::map<unsigned, unsigned> freeShapes_;       // start -> count, coalesced
    unsigned shapeHigh_ = 0;
    bool packing_ = false;
    unsigned primalHint_ = 0;
    std::uint32_t primalGroups_[32] = {};
    std::uint32_t dispatched_[32] = {};
    unsigned addedNow_ = 0, added_[8] = {};   // bodies added, by step
    bool primalKnown_ = false;
    unsigned rebases_ = 0;   // adds in this batch placed from a parent snapshot
    unsigned traceCount_ = 0;
    RecentUploads traceUploads_;
    void ProfileMark(ID3D12GraphicsCommandList* cmd, unsigned kernel, unsigned colour = 255);
    static constexpr unsigned kProfileQueries = 16384;
    bool profile_ = false;
    Microsoft::WRL::ComPtr<ID3D12QueryHeap> profileHeap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> profileBack_;
    std::vector<std::uint8_t> profileKernel_;   // kernel of each timestamp (KernelCount: step start)
    double profileMs_[KernelCount + 1] = {};      // summed ticks per kernel
    std::uint64_t profileCalls_[KernelCount + 1] = {};
    std::uint64_t profileSteps_ = 0, profileSamples_ = 0;
    std::uint64_t profileBusy_[64] = {};
    double profileLongest_ = 0;
    unsigned profileLongestKernel_ = 0, profileLongestColour_ = 0;
    std::uint64_t profileLongestStep_ = 0;
    std::vector<std::uint8_t> profileColour_;     // Primal's colour for each timestamp
    double profileColourMs_[MaxColors] = {};
    std::uint64_t profileColourCalls_[MaxColors] = {}, profileColourBodies_[MaxColors] = {}, profileColourMaxContacts_[MaxColors] = {};
    std::uint64_t profileHist_[16] = {};
    std::uint64_t profileScan_[4] = {}, profileScanMaxSum_ = 0;
    std::vector<EditRecord> pendingEdits_;
    std::vector<GpuShape> pendingShapes_;            // shapes of pending adds, in order
    std::vector<Range> pendingShapeRanges_;          // where each pending add's shapes go
    std::vector<unsigned> pendingFree_;              // slots erased in this batch
    std::vector<std::uint32_t> pendingEditIndex_;    // per slot: 1 + record index in this batch, 0 = none
    EditRecord* PendingEdit(unsigned slot);
    void StageEdit(const EditRecord& r);
    RecentUploads editUploads_;
    std::vector<std::uint32_t> generation_;          // per slot, bumped on Add (Body.shape.w)
    struct KinematicPose { float x[3], q[4]; bool set = false; };
    std::vector<KinematicPose> kinematicPose_;        // last target of each kinematic slot
    // Forces (AI_NAV_PHYSICS_GPU_FORCES).
    struct FieldEntry { ForceField field; std::uint64_t first, last; };   // steps [first, last)
    std::vector<FieldEntry> fields_;
    // Free records, a bit for each. A tree of them took a tenth of the main thread
    // with 27 000 bodies in the water, each with new loads every step.
    struct FreeRecords {
        std::vector<std::uint64_t> bits;
        unsigned count = 0;
        void Clear() { bits.clear(); count = next = 0; }
        bool Has(unsigned r) const { return r / 64u < bits.size() && (bits[r / 64u] >> (r % 64u) & 1u); }
        void Put(unsigned r) {
            if (bits.size() <= r / 64u) bits.resize(r / 64u + 1u);
            if (Has(r)) return;
            bits[r / 64u] |= 1ull << (r % 64u); ++count;
        }
        void Drop(unsigned r) { if (Has(r)) { bits[r / 64u] &= ~(1ull << (r % 64u)); --count; } }
        // The next free one from where the last was taken, round and round. What
        // is taken together is let go together, so a step's loads lie in one
        // piece and go up in one copy; from the lowest hole they had come in
        // thousands of pieces, a tenth of the main thread in copy commands.
        unsigned Take() {
            std::size_t w = next / 64u;
            std::uint64_t here = w < bits.size() ? bits[w] & (~0ull << (next % 64u)) : 0ull;
            while (!here && ++w < bits.size()) here = bits[w];
            if (!here) { w = 0; while (!(here = bits[w])) ++w; }
            unsigned long k = 0;
            _BitScanForward64(&k, here);
            const unsigned r = unsigned(w * 64u + k);
            Drop(r); next = r + 1u;
            return r;
        }
        unsigned next = 0;
        // Is there room for a run of them, at `next` or back at the start?
        bool Ahead() const { return count && (Has(next) || Has(0u)); }
    } freeLoads_;
    std::vector<std::uint64_t> loadEnds_;            // per record: step after which it is free
    unsigned loadHigh_ = 0;
    std::vector<std::pair<unsigned, std::array<float, 24>>> pendingLoads_;
    std::vector<std::uint32_t> loadPick_;
    std::vector<std::array<float, 16>> afloat_;      // per slot, as the GPU has it
    std::vector<std::uint64_t> afloatPages_;         // of 64 slots, a bit for each that changed
    std::uint64_t afloatEnd_ = 0;                    // the first step without any
    bool forcesDirty_ = false;
    RecentUploads forceUploads_;
    void RecordForces(ID3D12GraphicsCommandList* cmd);
    // Joints (AI_NAV_PHYSICS_GPU_JOINTS).
    std::set<unsigned> freeJoints_;
    unsigned jointHigh_ = 0;
    std::map<unsigned, JointRecord> pendingJoints_;   // latest write per record
    bool jointsDirty_ = false;
    RecentUploads jointUploads_;
    void RecordJoints(ID3D12GraphicsCommandList* cmd);

    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_[KernelCount];
    Microsoft::WRL::ComPtr<ID3D12Resource> buffers_[BufferCount];
    Microsoft::WRL::ComPtr<ID3D12Resource> upload_, uploadShapes_;
    GpuRigidSettings settings_;
    unsigned capacity_ = 0, shapeCapacity_ = 0, contactCapacity_ = 0, count_ = 0;
    std::uint64_t steps_ = 0;
    bool initialised_ = false;
};

} // namespace Phys
