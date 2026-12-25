#pragma once
#include <cstdint>
#include <cstddef>

class EcsWorld;
class PhysicsWorld;
namespace LegionResidentMotion { struct MotionRequest; }
namespace CharacterBodyContact { struct Body; }
namespace BattlefieldTargetSelection { class StableBlocks; }

// Main simulation thread only. One immutable input set per live AI step.
// These are *decisions*, not positions to overlay onto a later render.
namespace LegionField {
constexpr uint32_t Capacity = 4096;
enum Flags : uint32_t {
    Eligible = 1, OnGround = 2, HasTactic = 4, Ranged = 8, Backline = 16,
    Breaker = 32, Shield = 64, EliteSword = 128, Threatened = 256,
    Scan = 512, Steer = 1024
};
struct Actor {
    float x, y, z; uint32_t id;
    uint32_t generation, faction, flags, squad;
    float healthFraction, frontX, frontZ; uint32_t targetSquad;
    float slotX, slotZ, slotRadius, engagementDepth;
    float medicX, medicY, medicZ, medicPriority;
    uint32_t preferredId, preferredGeneration, unused0, unused1;
};
struct Decision {
    uint32_t id, generation, epoch, flags;
    uint32_t targetId, targetGeneration, contacts, awareness;
    float pushX, pushZ, contactScale, score;
};
static_assert(sizeof(Actor) == 96 && sizeof(Decision) == 48);

void SetBattle(const EcsWorld* world, uint64_t visit);
void Shutdown();
// Only usable in the same combat step. A successful consume is equivalent
// to one original pass-0 pair, not an additional impulse.
void BeginBodies(const EcsWorld* world);
bool ClaimBodies(const EcsWorld* world);
bool ResolvePair(CharacterBodyContact::Body& a, uint32_t generationA,
    CharacterBodyContact::Body& b, uint32_t generationB, bool& changed);
struct MotorOutput {
    float root[3]; uint32_t id;
    uint32_t generation, flags, ownerLo, ownerHi;
    float velocity[2]; uint32_t epoch; float travel;
};
static_assert(sizeof(MotorOutput) == 48);
class WalkBatch {
public:
    bool Begin(PhysicsWorld* world, bool allowed);
    bool Append(const LegionResidentMotion::MotionRequest& input);
    void AddBody(const CharacterBodyContact::Body& body, uint32_t generation);
    void Submit();
    uint32_t Count() const { return mCount; }
    uint32_t Submitted() const { return mSubmitted; }
    const LegionResidentMotion::MotionRequest& Request(uint32_t index) const;
    const MotorOutput* Poll(uint32_t index);
    void Accepted(const MotorOutput& output);
private:
    bool mOpen = false;
    bool mReady = false;
    uint32_t mCount = 0, mSubmitted = 0, mEpoch = 0;
};
class Step {
public:
    Step(const EcsWorld* world, std::size_t count, bool allowed);
    ~Step();
    Step(const Step&) = delete;
    Step& operator=(const Step&) = delete;
    Actor* Actors() const { return mRows; }
    void Submit(const BattlefieldTargetSelection::StableBlocks& blocks);
    const Decision* Lookup(uint32_t id, uint32_t generation, uint32_t flag, float x, float z,
        float frontX, float frontZ, uint32_t preferredId = 0, uint32_t preferredGeneration = 0);
    void Accepted(uint32_t flag);
private:
    Actor* mRows = nullptr;
    const Decision* mResults = nullptr;
    uint32_t mCount = 0, mEpoch = 0, mPollCountdown = 0;
};
}
