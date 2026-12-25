#pragma once

#include "FractureVolume.h"
#include "Res/fracture_units.hlsli"
#include <memory>

namespace Fracture {

struct Heightfield;

struct Q { float x=0, y=0, z=0, w=1; };

// Shared with the GPU instance buffer. A slot id changes on recycling.
struct RigidTransform { Q q; V offset; std::uint32_t id=0; };
static_assert(sizeof(RigidTransform)==32);

struct RigidPose {
    V at{};
    Q rotation{};
    V velocity{}, angular{}, com{};
    float mass=0;
    bool active=false;
    float rotationalEnergy=0;
};

// A push at a point for some seconds, from what flows past a body.
struct Shove {
    std::uint32_t id;V force,at;float seconds;
};
struct TouchEvent {
    std::uint32_t a=0, b=0;
    V point{}, normal{}; // World space, normal points from a to b.
    float speed=0, impulse=0;
};

// Boxes are supplied in a common rest frame. A point p in that frame is at
// pose.at + rotate(pose.rotation, p - pivot). Linear velocity is at the COM.
// ID zero is reserved for the ground and survives Clear().
class Dynamics {
    struct State;
    std::unique_ptr<State> state_;
    void GroupAdds(bool begin);
public:
    // The owner publishes one topology change between solver steps. New
    // bodies can be read by ID immediately, and enter the broad phase
    // together at the end of this scope, before casts or simulation.
    class AddGroup {
        Dynamics& world;
    public:
        explicit AddGroup(Dynamics& d):world(d){world.GroupAdds(true);}
        AddGroup(const AddGroup&)=delete;
        AddGroup& operator=(const AddGroup&)=delete;
        ~AddGroup(){world.GroupAdds(false);}
    };
    Dynamics();
    ~Dynamics();
    Dynamics(const Dynamics&)=delete;
    Dynamics& operator=(const Dynamics&)=delete;
    Dynamics(Dynamics&&) noexcept;
    Dynamics& operator=(Dynamics&&) noexcept;

    // Temporary upright capsules in the same collision world as rubble.
    // Impulses are in tonne metres/second. These ids never name material.
    static constexpr std::uint32_t actorBase=0xfffe0000u, actorLimit=4096;
    static constexpr float actorHeight=.89f;
    bool Launch(std::uint32_t index,V foot,V impulse,float mass);
    bool Flight(std::uint32_t index,V& foot,V& speed,bool& supported) const;
    bool Init();
    void Shutdown();
    void Clear();
    // First call installs the entire grid. Later rectangles address samples
    // [x0,x1) x [z0,z1). Ground anchors keep their world-space positions.
    bool Terrain(const Heightfield& h, unsigned x0, unsigned z0, unsigned x1, unsigned z1);
    bool Add(std::uint32_t id, const std::vector<Box>& boxes, V pivot,
             const RigidPose& pose, bool moving, const std::vector<float>& densities={});
    void Erase(std::uint32_t id);
    bool Read(std::uint32_t id, RigidPose& pose) const;
    // One world snapshot in caller order, including sleepers and repeated
    // IDs. A missing body or invalid pose fails the batch and clears out.
    bool ReadMany(const std::vector<std::uint32_t>& ids, std::vector<RigidPose>& out) const;
    bool Connect(std::uint32_t joint, std::uint32_t a, std::uint32_t b, V worldPoint);
    void Disconnect(std::uint32_t joint);
    // World-space impulse applied to B in the last solver tick. A gets -onB.
    bool Reaction(std::uint32_t joint, V& onB) const;
    // Diagnostics (replay teacher reset): a moving body to a recorded state.
    bool SetState(std::uint32_t id, V com, Q rotation, V velocity, V angular, bool active);
    // Forces are in kN and applied at a material point, in world space.
    void Load(std::uint32_t id, V force, V point, float seconds, float delay=0.f, bool wave=false);
    // Unit direction. Ignore static bodies and overlap at the start of the cast.
    bool Trace(V from, V direction, float length, V half, std::uint32_t& id,
               float& distance, V& normal, float minMass=0.f) const;
    // Includes bodies made active by the latest completed add group.
    unsigned ActiveCount() const;
    // A topology change has to take effect before the next solver step.
    static constexpr double tick=1./120.;
    bool Step(std::vector<TouchEvent>& out,unsigned quanta=1);
};

} // namespace Fracture
