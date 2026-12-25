#pragma once
// AI_NAV_FRACTURE_PHYSICS (P0-2 of the 2026-12-19 architecture review).
// The rigid world FractureAssembly talks to: Fracture::Dynamics (Jolt) or the
// GPU solver (Phys::GpuDynamics), same calls and meaning. The GPU world is
// chosen only in the test build with DX12_PHYSICS_GPU=1; everything else
// stays on Jolt.
//
// P0-2b: the GPU world is pipelined. Step waits for the step that Flush
// submitted and returns its results; the caller acts on them and calls Flush,
// which submits the next step with those changes. The step numbers seen and
// changed are the same as with Jolt; the GPU solves while the rest of the
// frame runs. Changes made after Flush (impacts from Assembly::Apply) take
// effect a step later, so a piece broken off a moving body is carried along
// its parent's motion on the GPU (Add's parent). Trace is answered on the CPU
// from the last resolved snapshot, which is the state Jolt's Trace would see.
// Drawing straight from the GPU poses (P0-2c) is next.
#include "FractureDynamics.h"
#include "Physics/PhysicsForceField.h"
#include "Physics/PhysicsAfloat.h"
#include <memory>
#include <optional>
#include <vector>

struct ID3D12Resource;

namespace Fracture {

// AI_NAV_FRACTURE_PHYSICS_SWITCH (P0-3). Which solver runs the rubble. The GPU
// modes exist only in the test build (DX12_TEST_BUILD=1). Gpu60: FractureAssembly
// steps at 60 Hz (two ticks a call) and the GPU solves each call in one step,
// as Jolt does a long step (the 1/60 s comparison).
enum class PhysicsMode : unsigned { Jolt, Gpu, Gpu60 };

// AI_NAV_FRACTURE_SLICE. The face that a cut has left on a body, in the frame of its
// boxes: normal upwards, a point on it, half a cell along the normal (m), whose cut it is.
// With `hole` > 0 the wall of a hole of that radius about `at`, or about the line along `normal`.
struct CutFace { V normal, at; float half = .5f; std::uint32_t id = 0; float hole = 0, length = 0; };

class PhysicsWorld {
    struct Gpu;
    Dynamics jolt_;
    std::unique_ptr<Gpu> gpu_;
    PhysicsMode mode_ = PhysicsMode::Jolt;
    bool joltReady_ = false;
public:
    // Fracture::Dynamics::AddGroup for the Jolt world; nothing to group on the GPU.
    class AddGroup {
        std::optional<Dynamics::AddGroup> group_;
    public:
        explicit AddGroup(PhysicsWorld& w) { if (!w.gpu_) group_.emplace(w.jolt_); }
        AddGroup(const AddGroup&) = delete;
        AddGroup& operator=(const AddGroup&) = delete;
    };
    PhysicsWorld();
    ~PhysicsWorld();
    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    // True when this world runs on the GPU solver (decided by Init).
    bool OnGpu() const { return gpu_ != nullptr; }
    // Starts the requested solver; again after Request, it replaces the
    // current one (the caller adds the ground and bodies again).
    bool Init(bool newTrial=false);
    PhysicsMode Mode() const { return mode_; }
    // The solver the next Init starts. At first: the GPU in the test build
    // with DX12_PHYSICS_GPU=1 (Gpu60 with DX12_PHYSICS_GPU_WHOLE_STEP=1), else Jolt.
    static PhysicsMode Requested();
    static void Request(PhysicsMode mode);   // GPU modes only in the test build
    static bool Switchable();                // the test build
    // GPU world: solver time of the last resolved step (GPU timestamps), else 0.
    double LastGpuStepMs() const;
    void Clear();
    bool Terrain(const Heightfield& h, unsigned x0, unsigned z0, unsigned x1, unsigned z1);
    // parent: the body this one breaks off (its pose came from reading the parent).
    // Jolt ignores it; the GPU world carries the child along the parent's motion
    // since that reading, which is a step old.
    bool Add(std::uint32_t id, const std::vector<Box>& boxes, V pivot, const RigidPose& pose, bool moving,
             const std::vector<float>& densities = {}, std::uint32_t parent = 0, float friction = .74f, const CutFace* cut = nullptr);
    void Erase(std::uint32_t id);
    bool Read(std::uint32_t id, RigidPose& pose) const;
    bool ReadMany(const std::vector<std::uint32_t>& ids, std::vector<RigidPose>& out) const;
    bool Connect(std::uint32_t joint, std::uint32_t a, std::uint32_t b, V worldPoint);
    void Disconnect(std::uint32_t joint);
    bool Reaction(std::uint32_t joint, V& onB) const;
    void Load(std::uint32_t id, V force, V point, float seconds, float delay = 0.f, bool wave = false);
    void LoadMany(const Shove* in, std::size_t n);
    // The water that these bodies are in; the solver works out the lift beside
    // the weight (AI_NAV_PHYSICS_AFLOAT). Not in the Jolt world.
    void Float(const Phys::Afloat* in, std::size_t n);
    bool Floats() const;
    // Fields that act from the next step on, in place of those given before (GPU solver only).
    void Fields(const Phys::ForceField* in, std::size_t n);
    bool Trace(V from, V direction, float length, V half, std::uint32_t& id, float& distance, V& normal,
               float minMass = 0.f) const;
    unsigned ActiveCount() const;
    // Jolt: one solver step now. GPU: the results of the step submitted by the
    // last Flush (or of one run now when none is in flight). Account for
    // InFlightTicks() before changing rate, then Flush the following width.
    bool Step(std::vector<TouchEvent>& out, unsigned quanta = 1);
    const std::vector<TouchEvent>& Rests() const;      // of the last step (GpuDynamics.h); Jolt: none
    unsigned InFlightTicks() const;
    // One continuation on the compute fence. The caller retains its
    // context, but must not touch the world until JoinStep returns.
    bool OnStepReady(void(*resume)(void*),void* context);
    void JoinStep();
    // GPU: submit the next step with every change made since Step returned.
    // Call it once the caller has acted on those results. Jolt: nothing.
    void Flush(unsigned following = 0);
    bool Launch(std::uint32_t index, V foot, V impulse, float mass);
    bool Flight(std::uint32_t index, V& foot, V& speed, bool& supported) const;

    // AI_NAV_FRACTURE_POSE_GATHER (P0-2c, GPU world only). The renderer builds
    // the draw palette on the GPU from the bodies of the last two resolved
    // steps; see Phys::GpuDynamics::RenderBodies for when they may be read.
    struct RenderBodies {
        ID3D12Resource* latest = nullptr;
        ID3D12Resource* previous = nullptr;
        std::uint32_t latestSerial = 0, previousSerial = 0, latestCount = 0, previousCount = 0;
        float sleepTime = 0;
    };
    bool Render(RenderBodies& out) const;
    // A body's slot in those buffers, the first step that includes it, the
    // vector from its centre of mass to its pivot (body frame) and its pose
    // until that step is resolved.
    struct BodySource {
        std::uint32_t slot = 0, serial = 0;
        bool moving = false;
        V toPivot{};
        RigidPose added{};
    };
    bool Source(std::uint32_t id, BodySource& out) const;
};

} // namespace Fracture
