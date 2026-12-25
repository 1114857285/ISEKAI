#pragma once

#include <cstdint>

struct ID3D12GraphicsCommandList;

namespace LegionResidentMotion {

// CPU/HLSL scalar ABI. The first implementation observes the ordinary grounded
// motor after steering; it cannot be selected as the authoritative battle.
enum : std::uint32_t {
	ProbeSupport = 1u << 0,
	ExpectedFirstHit = 1u << 2,
	ExpectedPenetration = 1u << 3,
	ExpectedSupport = 1u << 4,
	ProbeBeforeMove = 1u << 5,
	ExpectedPreSupport = 1u << 6,
	IntegrateGroundVelocity = 1u << 7,
	// Position handoff at the actual pre-contact boundary, not motor input.
	BodyPassiveCarry = 1u << 8,
	// Authored contact recovery impulse supersedes the previous locomotion
	// velocity for this step; the reaction releases locomotion after the sweep.
	PrescribedGroundReaction = 1u << 9,
	AirborneMotion = 1u << 10,
	AirborneImpulse = 1u << 11,
	AirborneGrounding = 1u << 12,
	// The four observed disposition bits, not decision inputs.
	AirborneDispositionShift = 13u,
	AirborneNewFlight = 1u << 17,
	AirborneProjectileKick = 1u << 18,
	AirborneMeleePrefix = 1u << 19,
	AirborneUnsupportedKickOrder = 1u << 20,
	CancelGroundVelocity = 1u << 21,
	// Actual stationary action-start, not a general body-only hold.
	StationaryActionHold = 1u << 22,
};
enum : std::uint32_t { ImpactMelee = 1u, ImpactProjectile = 2u };
struct AirborneStateWitness {
	float velocity[3], airTime, remaining, groundY;
};
struct AirborneImpact {
	float kick[3], duration;
	bool startsFlight;
	std::uint32_t sources{ImpactMelee};
};
struct AirbornePoseWitness {
	float before[3], reference[3];
	AirborneStateWitness after;
	float dt, drag, probePhase, groundOffset, minNormalY;
	std::uint32_t disposition; // probe, cache refreshed, contact, timeout
	bool groundingEnabled;
};
struct VelocityWitness {
	float before[2], direction[2];
	float desiredSpeed, acceleration, braking, dt;
	float accelerationScale, brakingScale, travelLimit, reactionSpeed;
	float after[2], reactionDirection[2];
};
struct MotionBody {
	float center[3]; std::uint32_t role; // 0 support, 1 blocker
	float half[3]; std::uint32_t ownerLo;
	std::uint32_t ownerHi, pad0, pad1, pad2;
};
// Independent packed world used only by the castle pass. One t1 row is still
// exactly one MotionBody; the field and resident audit retain their 512 cap.
inline constexpr std::uint32_t MaxSiegeWorldRows = 65536u;
struct MotionRequest {
	float center[3]; std::uint32_t entity;
	float root[3]; std::uint32_t generation;
	float half[3]; std::uint32_t flags;
	float move[2], probeUp, probeDown;
	float offsetY, snapUp, snapDown, minNormalY;
	float reference[3]; std::uint32_t expectedOwnerLo;
	std::uint32_t expectedOwnerHi, residentIndex, life; float centerOffsetY;
	VelocityWitness velocity;
};
struct MotionResult {
	float root[3]; std::uint32_t entity;
	std::uint32_t generation, flags, ownerLo, ownerHi;
};
struct BodySolveRow {
	float start[3]; std::uint32_t entity;
	float end[3]; std::uint32_t generation;
	float radius, height; std::uint32_t motionIndex, flags;
	float reference[3]; std::uint32_t reserved;
};
struct SpawnActor {
	float root[3];
	std::uint32_t entity, generation;
};
// True spawn/formation revival boundary, not a late pose sample. GPU uses
// the original native step even when the event first arrives after a gap.
struct LifecycleSeed {
	float root[3]; std::uint32_t entity;
	std::uint32_t generation, residentIndex, life, reason;
	std::uint32_t stepLo, stepHi, reserved0, reserved1;
};
enum : std::uint32_t { LifecycleSpawn = 1u, LifecycleRevival = 2u, LifecycleMedicalRevival = 3u };
inline constexpr std::uint32_t MaxResidentActors = 4096;
inline constexpr std::uint32_t MaxHardBodyActors = 1024;
// Spawn initialization can process several passes over the newly placed
// roster before ordinary separation, so keep the full exact first-step trace.
inline constexpr std::uint32_t MaxHardBodyTraceRows = 8192;
static_assert(sizeof(MotionBody) == 48 && sizeof(VelocityWitness) == 64 &&
	sizeof(MotionRequest) == 176 && sizeof(MotionResult) == 32 && sizeof(BodySolveRow) == 64 && sizeof(LifecycleSeed) == 48);

struct View {
	std::uint64_t address{};
	std::uint32_t count{};
	std::uint64_t sourceStep{};
	std::uint64_t renderReceiptAddress{};
};
View Record(ID3D12GraphicsCommandList* cmd, const MotionRequest*, std::uint32_t count,
	const MotionBody*, std::uint32_t bodyCount, std::uint64_t sourceStep, std::uint64_t visit,
	std::uint32_t residentEpoch, const BodySolveRow* hardBodyRows = nullptr, std::uint32_t hardBodyCount = 0,
	bool exactBodyTrace = false);
void PollRetired(ID3D12GraphicsCommandList* cmd);
void SealRenderReceipt(ID3D12GraphicsCommandList* cmd, const View& view);
void Shutdown();
}
