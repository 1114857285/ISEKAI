#pragma once

#include "IsekaiCastleLadder.h"
#include "PhysicsOwnerKeys.h"
#include "PhysicsWorld.h"

// Authored gameplay only. This adapter never calls MoveCharacter, writes an
// ECS transform, promotes an SDK handoff or substitutes target coordinates for
// a native result. The ordinary character motor remains the sole mover.
namespace IsekaiCastleLadder {

struct NativeFrame {
	Actor actor{};
	const void* worldDomain = nullptr; // The actual EcsWorld that produced the request.
	std::uint64_t worldEpoch = 0, physicsStep = 0;
	bool alive = false, controlAllowed = false; // Deployed, not hit-stunned, no conflicting action.
	StopReason controlDenial=StopReason::ControlInterrupted;
};

enum class NativeMode { Ignored, Ready, Detached, AlreadyPrepared };

// Debug-only output of the original short-circuit motion tests. A native
// hit without an owner remains distinct from an ECS peer rejection.
struct MotionBlockWitness {
	enum class Leg { None, Diagonal, Horizontal, Vertical, Landing };
	Leg leg=Leg::None;
	Phase phase=Phase::Approach;
	std::uint64_t owner=0;
	PhysicsColliderRole role=PhysicsColliderRole::Wall;
	float fraction=0.f;
	bool penetrates=false;
};

namespace native_detail {
constexpr std::uint64_t ActorKey(Actor actor) {
	return PhysicsOwnerKeys::CharacterController(actor.id,actor.generation);
}
inline Point FromNative(const DirectX::XMFLOAT3& p) { return {p.x,p.y,p.z}; }
inline DirectX::XMFLOAT3 ToNative(Point p) { return {p.x,p.y,p.z}; }
inline Point Add(Point a, Point b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline bool SameTicket(const Ticket& a, const Ticket& b) {
	return a.Valid() && b.Valid() && a.actor == b.actor && a.key == b.key &&
		a.serial == b.serial && a.channel == b.channel && a.direction == b.direction;
}
inline bool MatchFrame(const NativeFrame& frame, const PhysicsCharacterDesc& desc) {
	const auto packed = ActorKey(frame.actor);
	return frame.actor.Valid() && frame.worldDomain && frame.worldEpoch && frame.physicsStep &&
		desc.lifetime.domain == frame.worldDomain && desc.lifetime.epoch == frame.worldEpoch &&
		desc.lifetime.identity == packed && (desc.ownerKey == packed || desc.ownerKey == frame.actor.id);
}
inline bool MatchesProfile(const PhysicsCharacterDesc& character, const LinkSpec& spec) {
	return detail::SameMeasure(character.radius,spec.capsuleRadius) &&
		detail::SameMeasure(character.height,spec.capsuleHeight) && detail::SameMeasure(character.skinWidth,spec.skin);
}
inline bool ValidCapsule(const PhysicsCharacterDesc& desc) {
	return detail::Finite(FromNative(desc.position)) && std::isfinite(desc.radius) && std::isfinite(desc.height) &&
		std::isfinite(desc.skinWidth) && desc.radius > 0.f && desc.height >= desc.radius*2.f && desc.skinWidth > 0.f;
}
inline PhysicsQueryFilter NativeFilter(const PhysicsCharacterDesc& desc, Actor actor, bool otherCharacters) {
	PhysicsQueryFilter filter{};
	filter.ignoreOwnerKey = desc.ownerKey;
	// The authored ECS proxy and the native motor capsule may use the two
	// existing representations of *this same actor*. Ignore both, not anyone else.
	filter.secondaryIgnoreOwnerKey = desc.ownerKey == actor.id ? ActorKey(actor) : actor.id;
	filter.includeTriggers = false;
	filter.includeCharacters = otherCharacters;
	return filter;
}
inline std::uint64_t GroundUnderFeet(PhysicsWorld& physics, const PhysicsCharacterDesc& desc,
	Actor actor, Point feet) {
	PhysicsRaycastRequest ray{};
	ray.origin = { feet.x, feet.y+.040f, feet.z };
	ray.direction = {0,-1,0};
	ray.maxDistance = .10f;
	ray.filter = NativeFilter(desc,actor,false); // Do not pick a floor behind another solid.
	const auto hit = physics.Raycast(ray);
	return hit.hit && hit.role == PhysicsColliderRole::Ground && hit.normal.y >= .7f &&
		std::isfinite(hit.position.y) && std::fabs(feet.y-hit.position.y) <= .052f ? hit.ownerKey : 0;
}
inline bool ClearSegment(PhysicsWorld& physics, const PhysicsCharacterDesc& desc, Actor actor,
	Point start, Point motion, MotionBlockWitness* witness=nullptr,
	MotionBlockWitness::Leg leg=MotionBlockWitness::Leg::Diagonal) {
	const Point center{ start.x,start.y+desc.height*.5f+.008f,start.z };
	// A short upward sweep instead of a zero-length sweep also probes the
	// stationary capsule in backends that early-out on zero-length queries.
	if (detail::Dot(motion,motion) < 1.0e-10f) motion.y = .004f;
	const auto hit = physics.SweepCapsule(ToNative(center),desc.radius,desc.height,ToNative(motion),
		NativeFilter(desc,actor,true),desc.skinWidth);
	const bool clear=!hit.hit && !hit.startPenetrating;
	if (!clear && witness) {
		witness->leg=leg;
		witness->owner=hit.ownerKey;
		witness->role=hit.role;
		witness->fraction=hit.fraction;
		witness->penetrates=hit.startPenetrating;
	}
	return clear;
}
inline bool ClearMotion(PhysicsWorld& physics, const PhysicsCharacterDesc& desc, Actor actor,
	Point start, Point motion, MotionBlockWitness* witness=nullptr) {
	// KinematicFallback resolves horizontal then vertical, while Jolt can
	// move along the combined segment. Probe both when the order is diagonal.
	if (!ClearSegment(physics,desc,actor,start,motion,witness)) return false;
	const Point horizontal{motion.x,0,motion.z};
	if (std::fabs(motion.y) < .0001f || detail::Dot(horizontal,horizontal) < 1.0e-8f) return true;
	return ClearSegment(physics,desc,actor,start,horizontal,witness,MotionBlockWitness::Leg::Horizontal) &&
		ClearSegment(physics,desc,actor,Add(start,horizontal),{0,motion.y,0},witness,MotionBlockWitness::Leg::Vertical);
}
inline void ResumeGravity(PhysicsCharacterMoveRequest& request) {
	request.overrideVerticalVelocity = false;
	request.desiredVerticalVelocity = 0.f;
	request.jumpPressed = false;
	request.currentVelocity.y = std::isfinite(request.currentVelocity.y) ? (std::min)(0.f,request.currentVelocity.y) : 0.f;
	// The previous grounded Y is not a floor while the rider is in the air.
	request.desc.groundY = -1000.f;
}
inline bool SameHandle(PhysicsCharacterHandle a, PhysicsCharacterHandle b) {
	return a.id == b.id && a.generation == b.generation;
}
} // namespace native_detail

// Helper for a grounded actor approaching the mouth. It does not certify a
// route: the host still needs distinct geometry probes and Publish's receipt.
inline Observation ObserveStanding(PhysicsWorld& physics, const NativeFrame& frame, const RouteKey& key,
	const PhysicsCharacterDesc& desc, bool grounded) {
	Observation out{};
	if (!key.Valid() || !frame.alive || !frame.controlAllowed || !grounded || !physics.IsQueryAvailable() ||
		!native_detail::MatchFrame(frame,desc) || !native_detail::ValidCapsule(desc)) return out;
	out = {key,frame.actor,frame.physicsStep,native_detail::FromNative(desc.position),0,true,true,false};
	out.supportOwner = native_detail::GroundUnderFeet(physics,desc,frame.actor,out.feet);
	out.sweepClear = out.supportOwner && native_detail::ClearSegment(physics,desc,frame.actor,out.feet,{});
	return out;
}

class NativeMotor {
public:
	// Integration in a fixed step (one adapter per TraversalLink):
	// 1. Reserve at the end of the completed entry step, using the actual
	//    grounded capsule. The motion override starts on a later fixed step.
	//    Pass the actual actor's unposed canonical request, with bottom/feet
	//    origin, controller lifetime and the immutable LinkSpec used by Publish.
	// 2. Ready -> invoke PhysicsWorld::MoveCharacter ONCE as usual, consume its
	//    returned feet/velocity/handle in ECS, and call Complete in the same step.
	//    NPCs on the link must skip their normal XZ ground snap for that step.
	// 3. AlreadyPrepared -> a duplicate call; do NOT invoke either motor again.
	//    Detached -> respect the ordinary gravity request now, release the gameplay
	//    command and acknowledge drop via ConsumeDrop. Never use a target warp.
	// 4. Complete DropRequired -> keep actual resolved feet; remove the override
	//    on the next fixed step. Death/unload may release immediately after the
	//    actor is authoritatively absent. Cross-link arbitration is host-owned.
	std::optional<Ticket> Reserve(PhysicsWorld& physics, TraversalLink& link, const LinkSpec& spec,
		const NativeFrame& frame, const PhysicsCharacterDesc& desc, bool grounded, Direction direction) {
		if (!native_detail::MatchesProfile(desc,spec)) return std::nullopt;
		const auto entry = ObserveStanding(physics,frame,spec.key,desc,grounded);
		const auto ticket = link.TryReserve(spec.key,frame.actor,direction,entry);
		if (ticket) entries_[ticket->channel] = { *ticket,desc.lifetime,frame.physicsStep };
		return ticket;
	}

	template<class ActorsClear>
	NativeMode Prepare(PhysicsWorld& physics, TraversalLink& link, const LinkSpec& spec, const Ticket& ticket,
		const NativeFrame& frame, PhysicsCharacterMoveRequest& request, ActorsClear&& actorsClear,
		MotionBlockWitness* witness=nullptr) {
		using namespace native_detail;
		if (!ticket.Valid() || !(ticket.key == spec.key) || frame.actor != ticket.actor || !MatchFrame(frame,request.desc))
			return NativeMode::Ignored;
		const auto bound = link.Find(frame.actor);
		if (!bound || !SameTicket(*bound,ticket)) return NativeMode::Ignored;
		const auto& entry = entries_[ticket.channel];
		if (!SameTicket(ticket,entry.ticket) || !(entry.lifetime == request.desc.lifetime)) {
			link.Cancel(ticket,StopReason::StaleController);
			ResumeGravity(request);
			return NativeMode::Detached;
		}
		if (frame.physicsStep <= entry.physicsStep) return NativeMode::AlreadyPrepared;
		auto& pending = flights_[ticket.channel];
		if (pending.physicsStep && frame.worldDomain == pending.desc.lifetime.domain &&
			frame.worldEpoch == pending.desc.lifetime.epoch && frame.physicsStep <= pending.physicsStep) {
			// A channel can be booked by a new actor on the same tick that a
			// prior actor exits. Defer that channel, not emit another motor step.
			return NativeMode::AlreadyPrepared;
		}
		link.ExpireStalled(ticket.key,frame.physicsStep);
		const auto order = link.Order(ticket);
		if (!order || !frame.alive || !frame.controlAllowed || !physics.IsQueryAvailable() ||
			!ValidCapsule(request.desc) || !MatchesProfile(request.desc,spec) ||
			!std::isfinite(request.deltaTime) || request.deltaTime <= 0.f || request.deltaTime > .05f) {
			link.Cancel(ticket,!frame.alive ? StopReason::LostActor :
				!frame.controlAllowed ? frame.controlDenial : StopReason::NativeResult);
			ResumeGravity(request);
			return NativeMode::Detached;
		}
		const auto feet = FromNative(request.desc.position);
		const float distance = std::sqrt(detail::DistanceSq(order->targetFeet,feet));
		if (!std::isfinite(distance)) {
			link.Cancel(ticket,StopReason::NativeResult);
			ResumeGravity(request);
			return NativeMode::Detached;
		}
		const float dt = request.deltaTime;
		Point delta = detail::MotorDelta(*order,feet,dt);
		const auto expectedExitOwner = ticket.direction == Direction::Ascend ? spec.upperOwner : spec.lowerOwner;
		const bool allowLanding = order->phase == Phase::Dismount && distance <= (std::min)(spec.nearEndpoint,.05f) &&
			GroundUnderFeet(physics,request.desc,frame.actor,feet) == expectedExitOwner;
		if (allowLanding) delta.y = 0.f; // Normal physical contact/gravity confirms the final landing.
		if (witness) witness->phase=order->phase;
		const bool clear = ClearMotion(physics,request.desc,frame.actor,feet,delta,witness) && actorsClear(order->phase,feet,delta);
		if (!clear) delta = {};
		pending = {ticket,request.desc,request.handle,frame.physicsStep,order->phase,clear,true};
		request.desiredHorizontalVelocity = {delta.x/dt,0,delta.z/dt};
		request.desc.groundY = -1000.f;
		request.desc.stepHeight = request.desc.groundSnapDistance = 0.f;
		request.jumpPressed = false;
		request.overrideVerticalVelocity = !(allowLanding && clear);
		request.desc.minMoveDistance = detail::MotorMinimumTravel(request.desc.minMoveDistance,
			request.overrideVerticalVelocity);
		request.desiredVerticalVelocity = delta.y/dt;
		request.currentVelocity.y = request.desiredVerticalVelocity;
		if (request.overrideVerticalVelocity) request.gravity = 0.f;
		return NativeMode::Ready;
	}

	Status Complete(PhysicsWorld& physics, TraversalLink& link, const Ticket& ticket, const NativeFrame& frame,
		const PhysicsCharacterMoveResult& result, MotionBlockWitness* witness=nullptr) {
		using namespace native_detail;
		if (!ticket.Valid()) return Status::Rejected;
		auto& pending = flights_[ticket.channel];
		if (!pending.waiting || !SameTicket(ticket,pending.ticket) || frame.actor != ticket.actor ||
			frame.physicsStep != pending.physicsStep || !MatchFrame(frame,pending.desc)) return Status::Rejected;
		pending.waiting = false;
		if (!frame.alive || !frame.controlAllowed || !physics.IsQueryAvailable() || !result.handle.IsValid() ||
			(pending.handle.IsValid() && !SameHandle(result.handle,pending.handle)) ||
			!detail::Finite(FromNative(result.position)) || !detail::Finite(FromNative(result.velocity))) {
			link.Cancel(ticket,!frame.alive ? StopReason::LostActor :
				!frame.controlAllowed ? frame.controlDenial : StopReason::NativeResult);
			return Status::DropRequired;
		}
		const auto feet = FromNative(result.position);
		const auto support = result.grounded ? GroundUnderFeet(physics,pending.desc,frame.actor,feet) : 0;
		if (witness) witness->phase=pending.phase;
		const bool landingClear = pending.phase != Phase::Dismount || !support ||
			ClearSegment(physics,pending.desc,frame.actor,feet,{},witness,MotionBlockWitness::Leg::Landing);
		const auto status = link.Advance(ticket,{ticket.key,frame.actor,frame.physicsStep,feet,support,frame.alive,
			result.grounded && support != 0, pending.clear && landingClear});
		if (status == Status::Rejected && link.Cancel(ticket,StopReason::NativeResult)) return Status::DropRequired;
		return status;
	}

private:
	struct Entry {
		Ticket ticket{};
		PhysicsCharacterLifetime lifetime{};
		std::uint64_t physicsStep = 0;
	};
	struct Flight {
		Ticket ticket{};
		PhysicsCharacterDesc desc{};
		PhysicsCharacterHandle handle{};
		std::uint64_t physicsStep = 0;
		Phase phase = Phase::Approach;
		bool clear = false, waiting = false;
	};
	std::array<Entry,MaxChannels> entries_{};
	std::array<Flight,MaxChannels> flights_{};
};

} // namespace IsekaiCastleLadder
