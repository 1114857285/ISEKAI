#pragma once

#include "IsekaiSiegeRound.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

// Project-owned battle policy, not an AI Native route or Actor permit. The
// fortress host publishes physical evidence; the character motor owns all
// positions, sweeps, grounding and the return to gravity when detached.
namespace IsekaiCastleLadder {

using Actor = IsekaiSiege::EntityRef;
inline constexpr std::size_t MaxChannels = 4;

struct Point {
	float x = 0, y = 0, z = 0;
};
struct RouteKey {
	std::uint64_t session = 0;
	std::uint64_t round = 0;
	Actor device;
	std::uint64_t revision = 0;
	constexpr bool Valid() const { return session && round && device.Valid() && revision; }
	constexpr bool operator==(const RouteKey& b) const {
		return session == b.session && round == b.round && device == b.device && revision == b.revision;
	}
};

// Endpoints are capsule feet, not camera points or collider centers. Mount
// and crest need not be supported. The two landings must each be supported.
struct Channel {
	Point lowerLanding{}, foot{}, crest{}, upperLanding{};
};
struct LinkSpec {
	RouteKey key{};
	std::uint64_t lowerOwner = 0, upperOwner = 0;
	std::array<Channel, MaxChannels> channels{};
	std::size_t channelCount = 0;
	float capsuleRadius = .34f, capsuleHeight = 1.8f, skin = .035f;
	float corridorTolerance = .15f, nearEndpoint = .15f;
	float maxMetersPerNativeStep = .22f;
	std::uint32_t maxStepsWithoutProgress = 120;
};
struct ChannelReceipt {
	bool lowerSupport = false, upperSupport = false;
	bool ascendClear = false, descendClear = false;
};
struct GeometryReceipt {
	RouteKey key{};
	std::uint64_t physicsStep = 0;
	std::uint64_t lowerOwner = 0, upperOwner = 0;
	float radius = 0, height = 0, skin = 0;
	std::array<ChannelReceipt, MaxChannels> channels{};
};

enum class Direction : std::uint8_t { Ascend, Descend };
enum class ApproachAccess : std::uint8_t { Unavailable, Standby, Entry };
enum class Phase : std::uint8_t { Approach, Climb, Dismount };
enum class Status : std::uint8_t { Rejected, Held, Moving, Finished, DropRequired };
enum class StopReason : std::uint8_t {
	None, Cancelled, RouteClosed, LostActor, ControlInterrupted, StaleController, NativeResult,
	OutsideCorridor, MovedWhileBlocked, NoProgress, Obstructed, LandingSupport, Overspeed, Reversed,
	CombatHitReaction, ForcedMotion, ActionConflict, Count
};
inline constexpr std::array<const char*,static_cast<std::size_t>(StopReason::Count)> kStopReasonKeys{
	"none","cancelled","route_closed","lost_actor","control_interrupted","stale_controller","native_result",
	"outside_corridor","moved_while_blocked","no_progress","obstructed","landing_support","overspeed","reversed",
	"combat_hit_reaction","forced_motion","action_conflict"};
inline constexpr std::array<const char*,3> kTraversalPhaseKeys{"approach","climb","dismount"};
inline constexpr StopReason ClassifyControlInterruption(bool hitReaction,bool forcedMotion,bool otherAction) {
	return hitReaction ? StopReason::CombatHitReaction : forcedMotion ? StopReason::ForcedMotion :
		otherAction ? StopReason::ActionConflict : StopReason::ControlInterrupted;
}

struct Observation {
	RouteKey key{};
	Actor actor{};
	std::uint64_t physicsStep = 0;
	Point feet{};
	std::uint64_t supportOwner = 0;
	bool alive = false, grounded = false, sweepClear = false;
};
struct Ticket {
	RouteKey key{};
	Actor actor{};
	std::uint64_t serial = 0;
	std::size_t channel = MaxChannels;
	Direction direction = Direction::Ascend;
	constexpr bool Valid() const { return key.Valid() && actor.Valid() && serial && channel < MaxChannels; }
};
struct MotorOrder {
	Phase phase = Phase::Approach;
	Point targetFeet{};
	float maxMetersPerStep = 0;
};
struct TraversalEvidence {
	std::uint64_t ascended = 0, descended = 0, interrupted = 0;
	std::uint64_t ascentCombatDrops = 0;
	Ticket last{};
	std::uint64_t lastObservedStep = 0, exitSupportOwner = 0;
	Phase lastPhase = Phase::Approach;
	StopReason lastStop = StopReason::None;
	Point lastFeet{}; // The actual sample that prompted completion or failure, not the authored destination.
	std::array<std::array<unsigned,kStopReasonKeys.size()>,kTraversalPhaseKeys.size()> drops{};
};

namespace detail {
inline bool Finite(Point p) {
	return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}
inline Point Delta(Point a, Point b) { return { a.x-b.x, a.y-b.y, a.z-b.z }; }
inline float Dot(Point a, Point b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
inline float DistanceSq(Point a, Point b) { const auto d = Delta(a,b); return Dot(d,d); }
inline bool Near(Point p, Point target, float tolerance) { return DistanceSq(p,target) <= tolerance*tolerance; }
// The entrance capture radius is not safe for handing a rider over to a
// shallow wall-top segment. Climbing ends at the crest, above the deck.
inline constexpr float PhaseEndRadius(Phase phase,Direction direction,float nearEndpoint) {
	return phase==Phase::Climb && direction==Direction::Ascend ? (std::min)(nearEndpoint,.025f) : nearEndpoint;
}
// The fallback motor filters horizontal and vertical displacements separately.
// 1 mm (ordinary walking) discards the rise along the wall-top transfer at
// ordinary fixed-step rates. Use the backend's 0.1 mm floor only while the
// explicit ladder order owns movement; keep default walking/landing/falling.
inline float MotorMinimumTravel(float ordinaryMinimum, bool drivesVertical) {
	return drivesVertical ? .0001f : ordinaryMinimum;
}
inline Point MotorDelta(const MotorOrder& order, Point feet, float dt) {
	const auto delta = Delta(order.targetFeet,feet);
	const float distance = std::sqrt(Dot(delta,delta));
	const float speed = order.phase == Phase::Climb ? 1.55f : 1.20f;
	const float maxStep = (std::min)(order.maxMetersPerStep*.85f,speed*dt);
	if (!(distance > maxStep)) return delta;
	const float scale = maxStep/distance;
	return {delta.x*scale,delta.y*scale,delta.z*scale};
}
inline float ProgressMeters(Point feet, Point from, Point to) {
	const auto axis = Delta(to,from);
	return Dot(Delta(feet,from),axis) / std::sqrt(Dot(axis,axis));
}
inline bool ValidDirection(Direction d) { return d == Direction::Ascend || d == Direction::Descend; }
inline std::array<Point,4> Points(const Channel& c, Direction d) {
	return d == Direction::Ascend ? std::array<Point,4>{ c.lowerLanding,c.foot,c.crest,c.upperLanding }
		: std::array<Point,4>{ c.upperLanding,c.crest,c.foot,c.lowerLanding };
}
inline bool ValidChannel(const Channel& c) {
	const auto p = Points(c,Direction::Ascend);
	for (const auto point : p) if (!Finite(point)) return false;
	for (std::size_t j = 1; j < p.size(); ++j) {
		const float lengthSq = DistanceSq(p[j],p[j-1]);
		if (!std::isfinite(lengthSq) || lengthSq < .04f || lengthSq > 400.f) return false;
	}
	return c.crest.y - c.foot.y >= .5f && c.upperLanding.y - c.lowerLanding.y >= .5f;
}
// Reserve one complete centerline corridor per channel. These interval
// envelopes deliberately reject crossing/overlapping channels at any phase
// combination; adjacent single-channel devices can have separate policies.
inline bool RoomsSeparated(const Channel& a, const Channel& b, float spacing) {
	const auto pa = Points(a,Direction::Ascend), pb = Points(b,Direction::Ascend);
	const auto gap = [&](bool axisX) {
		auto limits = [axisX](const std::array<Point,4>& points) {
			const auto coord = [axisX](Point p) { return axisX ? p.x : p.z; };
			std::array<float,2> bounds{coord(points[0]),coord(points[0])};
			for (const auto p : points) {
				bounds[0] = (std::min)(bounds[0],coord(p)); bounds[1] = (std::max)(bounds[1],coord(p));
			}
			return bounds;
		};
		const auto l = limits(pa), r = limits(pb);
		return (std::max)({0.f,r[0]-l[1],l[0]-r[1]});
	};
	return std::hypot(gap(true),gap(false)) >= spacing;
}
inline bool SameMeasure(float a, float b) { return std::isfinite(a) && std::fabs(a-b) <= .0001f; }
inline bool Validated(const LinkSpec& spec, const GeometryReceipt& receipt) {
	if (!spec.key.Valid() || !(receipt.key == spec.key) || !receipt.physicsStep ||
		!spec.channelCount || spec.channelCount > MaxChannels || !spec.lowerOwner || !spec.upperOwner ||
		receipt.lowerOwner != spec.lowerOwner || receipt.upperOwner != spec.upperOwner ||
		!SameMeasure(receipt.radius,spec.capsuleRadius) || !SameMeasure(receipt.height,spec.capsuleHeight) ||
		!SameMeasure(receipt.skin,spec.skin) || spec.capsuleRadius <= 0.f ||
		spec.capsuleHeight < spec.capsuleRadius * 2.f || spec.skin <= 0.f ||
		!std::isfinite(spec.corridorTolerance) || spec.corridorTolerance <= 0.f || spec.corridorTolerance > .25f ||
		!std::isfinite(spec.nearEndpoint) || spec.nearEndpoint <= 0.f || spec.nearEndpoint > spec.corridorTolerance ||
		!std::isfinite(spec.maxMetersPerNativeStep) || spec.maxMetersPerNativeStep <= 0.f ||
		spec.maxMetersPerNativeStep > .30f || !spec.maxStepsWithoutProgress) return false;
	const float spacing = 2.f * (spec.capsuleRadius + spec.skin + spec.corridorTolerance);
	for (std::size_t i=0; i<spec.channelCount; ++i) {
		const auto& p = receipt.channels[i];
		if (!ValidChannel(spec.channels[i]) || !p.lowerSupport || !p.upperSupport || !p.ascendClear || !p.descendClear) return false;
		for (std::size_t j=0; j<i; ++j)
			if (!RoomsSeparated(spec.channels[i],spec.channels[j],spacing)) return false;
	}
	return true;
}
} // namespace detail

class TraversalLink {
public:
	TraversalLink() = default;
	TraversalLink(const TraversalLink&) = delete;
	TraversalLink& operator=(const TraversalLink&) = delete;

	bool Publish(const LinkSpec& spec, const GeometryReceipt& receipt) {
		if (!detail::Validated(spec,receipt) || CountReserved()) return false;
		if (spec_.key.Valid()) {
			// Late receipts from a retired round or from the original closed
			// revision must never republish it.
			if (spec.key.session < spec_.key.session ||
				(spec.key.session == spec_.key.session && (spec.key.round < spec_.key.round ||
				(spec.key.round == spec_.key.round &&
				(spec.key.revision <= spec_.key.revision || receipt.physicsStep <= proofStep_))))) return false;
		}
		if (spec.key.session != spec_.key.session || spec.key.round != spec_.key.round) evidence_ = {};
		spec_ = spec;
		proofStep_ = receipt.physicsStep;
		open_ = true;
		return true;
	}
	bool Open() const { return open_; }
	const RouteKey& Key() const { return spec_.key; }
	const TraversalEvidence& Evidence() const { return evidence_; }
	std::size_t CountReserved() const {
		std::size_t n = 0;
		for (const auto& rider : riders_) if (rider.ticket.Valid()) ++n;
		return n;
	}
	// For prompts and approach orders only. Does not consume a seat or
	// replace the per-attempt native contact, capsule and current-step checks.
	bool CanApproach(const RouteKey& key, Actor actor, Direction dir, Point feet) const {
		return AvailableEntry(key,actor,dir,feet).has_value();
	}
	// Standby permits an outside walking order only. It does not grant an
	// occupied channel or hold the link against a later opposite-direction use.
	ApproachAccess ReadApproachAccess(const RouteKey& key, std::size_t channel, Direction dir) const {
		if (channel>=spec_.channelCount || !AcceptsDirection(key,dir)) return ApproachAccess::Unavailable;
		return riders_[channel].ticket.Valid() ? ApproachAccess::Standby : ApproachAccess::Entry;
	}
	bool ChannelReadyForApproach(const RouteKey& key, std::size_t channel, Direction dir) const {
		return ReadApproachAccess(key,channel,dir)==ApproachAccess::Entry;
	}
	std::optional<Ticket> Occupant(std::size_t channel) const {
		if (channel >= spec_.channelCount || !riders_[channel].ticket.Valid()) return std::nullopt;
		return riders_[channel].ticket;
	}

	// A new rider is admitted only after actually reaching the physical
	// entry/exit surface. Waiting soldiers remain normal grounded actors.
	bool CanReserve(const RouteKey& key, Actor actor, Direction dir, const Observation& entry) const {
		return ReservableChannel(key,actor,dir,entry).has_value();
	}
	std::optional<Ticket> TryReserve(const RouteKey& key, Actor actor, Direction dir, const Observation& entry) {
		const auto channel = ReservableChannel(key,actor,dir,entry);
		if (!channel) return std::nullopt;
		const auto points = detail::Points(spec_.channels[*channel],dir);
		const Ticket ticket{ key,actor,++serial_,*channel,dir };
		riders_[*channel] = { ticket,Phase::Approach,entry.feet,entry.physicsStep,entry.physicsStep,
			detail::ProgressMeters(entry.feet,points[0],points[1]),false };
		riders_[*channel].lastSample=entry.feet;
		return ticket;
	}
	std::optional<Ticket> Find(Actor actor) const {
		if (!actor.Valid()) return std::nullopt;
		for (const auto& rider : riders_) if (rider.ticket.Valid() && rider.ticket.actor == actor) return rider.ticket;
		return std::nullopt;
	}
	std::optional<MotorOrder> Order(const Ticket& ticket) const {
		const auto* rider = Lookup(ticket);
		if (!rider || !open_ || rider->drop) return std::nullopt;
		const auto points = detail::Points(spec_.channels[ticket.channel],ticket.direction);
		return MotorOrder{ rider->phase,points[static_cast<std::size_t>(rider->phase)+1],spec_.maxMetersPerNativeStep };
	}
	Status Advance(const Ticket& ticket, const Observation& sample) {
		auto* rider = Lookup(ticket);
		if (!rider) return Status::Rejected;
		if (rider->drop || !open_) return Status::DropRequired;
		if (!SameObservation(ticket.key,ticket.actor,sample) || sample.physicsStep <= rider->lastStep) return Status::Rejected;
		if (!sample.alive) return RequireDrop(*rider,StopReason::LostActor);
		if (sample.physicsStep-rider->lastProgressStep > spec_.maxStepsWithoutProgress)
			return RequireDrop(*rider,rider->holdReason);
		rider->lastStep = sample.physicsStep;
		rider->lastSample=sample.feet;
		const auto p = detail::Points(spec_.channels[ticket.channel],ticket.direction);
		const auto i = static_cast<std::size_t>(rider->phase);
		const auto axis = detail::Delta(p[i+1],p[i]);
		const auto step = detail::Delta(sample.feet,rider->lastPosition);
		const float length = std::sqrt(detail::Dot(axis,axis));
		const float progress = detail::Dot(detail::Delta(sample.feet,p[i]),axis) / length;
		const float t = (std::clamp)(progress / length,0.f,1.f);
		const Point nearest{p[i].x+axis.x*t,p[i].y+axis.y*t,p[i].z+axis.z*t};
		if (!std::isfinite(progress) || !detail::Near(sample.feet,nearest,spec_.corridorTolerance))
			return RequireDrop(*rider,StopReason::OutsideCorridor);
		if (!detail::Near(sample.feet,rider->lastPosition,spec_.maxMetersPerNativeStep+.0001f))
			return RequireDrop(*rider,StopReason::Overspeed);
		if (progress+.003f<rider->progress) return RequireDrop(*rider,StopReason::Reversed);
		if (!sample.sweepClear) {
			if (detail::Dot(step,step)>.000001f) {
				// The physical controller can settle down onto the actual
				// deck after we withheld forward intent. Do not confuse that
				// with movement through the body that blocked the sweep.
				const bool settling=ticket.direction==Direction::Ascend && rider->phase==Phase::Dismount &&
					sample.grounded && sample.supportOwner==ExitOwner(ticket.direction) &&
					step.x*step.x+step.z*step.z<=.000001f && step.y<0.f && step.y>=-.10f;
				if (!settling) return RequireDrop(*rider,StopReason::MovedWhileBlocked);
				rider->lastPosition=sample.feet;
			}
			rider->holdReason=StopReason::Obstructed;
			return Status::Held; // No renewed progress time or landing credit while obstructed.
		}
		rider->holdReason=StopReason::NoProgress;
		rider->lastPosition = sample.feet;
		const bool progressAdvanced = progress > rider->progress + .002f;
		if (progressAdvanced) {
			rider->progress = progress;
			rider->lastProgressStep = sample.physicsStep;
		}
		if (!detail::Near(sample.feet,p[i+1],detail::PhaseEndRadius(rider->phase,ticket.direction,spec_.nearEndpoint)))
			return progressAdvanced ? Status::Moving : Status::Held;
		if (rider->phase != Phase::Dismount) {
			rider->phase = static_cast<Phase>(i+1);
			rider->progress = detail::ProgressMeters(sample.feet,p[i+1],p[i+2]);
			rider->lastProgressStep = sample.physicsStep;
			return Status::Moving;
		}
		if (!sample.grounded || sample.supportOwner != ExitOwner(ticket.direction)) {
			rider->holdReason=StopReason::LandingSupport;
			return Status::Held;
		}
		if (ticket.direction == Direction::Ascend) ++evidence_.ascended; else ++evidence_.descended;
		evidence_.last = ticket;
		evidence_.lastObservedStep = sample.physicsStep;
		evidence_.exitSupportOwner = sample.supportOwner;
		evidence_.lastPhase = rider->phase;
		evidence_.lastStop = StopReason::None;
		evidence_.lastFeet = sample.feet;
		*rider = {};
		return Status::Finished;
	}
	bool Invalidate(const RouteKey& key) {
		if (!open_ || !(key == spec_.key)) return false;
		open_ = false;
		for (auto& rider : riders_) if (rider.ticket.Valid()) RequireDrop(rider,StopReason::RouteClosed);
		return true;
	}
	bool Cancel(const Ticket& ticket,StopReason reason=StopReason::Cancelled) {
		auto* rider = Lookup(ticket);
		if (!rider || rider->drop) return false;
		RequireDrop(*rider,reason);
		return true;
	}
	// Call only after the host has removed the ladder-order override from
	// that exact actor (or observed its death/removal). Ordinary physics then
	// owns the fall. This acknowledges release, never requests relocation.
	bool ConsumeDrop(const Ticket& ticket) {
		auto* rider = Lookup(ticket);
		if (!rider || !rider->drop) return false;
		++evidence_.interrupted;
		if (ticket.direction==Direction::Ascend && rider->stop==StopReason::CombatHitReaction)
			++evidence_.ascentCombatDrops;
		evidence_.last = ticket;
		evidence_.lastObservedStep = rider->lastStep;
		evidence_.exitSupportOwner = 0;
		evidence_.lastPhase = rider->phase;
		evidence_.lastStop = rider->stop;
		evidence_.lastFeet = rider->lastSample;
		++evidence_.drops[static_cast<std::size_t>(rider->phase)][static_cast<std::size_t>(rider->stop)];
		*rider = {};
		return true;
	}
	// The fixed-step host must also expire actors who stopped reporting.
	void ExpireStalled(const RouteKey& key, std::uint64_t physicsStep) {
		if (!(key == spec_.key)) return;
		for (auto& rider : riders_) if (rider.ticket.Valid() && !rider.drop &&
			physicsStep > rider.lastProgressStep && physicsStep-rider.lastProgressStep > spec_.maxStepsWithoutProgress)
			RequireDrop(rider,rider.holdReason);
	}

private:
	bool AcceptsDirection(const RouteKey& key, Direction dir) const {
		if (!open_ || !(key == spec_.key) || !detail::ValidDirection(dir) ||
			serial_ == (std::numeric_limits<std::uint64_t>::max)()) return false;
		for (const auto& current : riders_)
			if (current.ticket.Valid() && (current.ticket.direction != dir || current.drop)) return false;
		return true;
	}
	std::optional<std::size_t> AvailableEntry(const RouteKey& key, Actor actor, Direction dir, Point feet) const {
		if (!AcceptsDirection(key,dir) || !actor.Valid() || actor.id == key.device.id ||
			!detail::Finite(feet)) return std::nullopt;
		for (const auto& current : riders_)
			if (current.ticket.Valid() && current.ticket.actor.id == actor.id) return std::nullopt;
		for (std::size_t i=0; i<spec_.channelCount; ++i) {
			const auto points = detail::Points(spec_.channels[i],dir);
			if (!riders_[i].ticket.Valid() && detail::Near(feet,points[0],spec_.nearEndpoint)) return i;
		}
		return std::nullopt;
	}
	std::optional<std::size_t> ReservableChannel(const RouteKey& key, Actor actor, Direction dir,
		const Observation& entry) const {
		if (!SameObservation(key,actor,entry) || !entry.alive || !entry.grounded || !entry.sweepClear ||
			entry.supportOwner != EntryOwner(dir)) return std::nullopt;
		return AvailableEntry(key,actor,dir,entry.feet);
	}
	struct Rider {
		Ticket ticket{};
		Phase phase = Phase::Approach;
		Point lastPosition{};
		std::uint64_t lastStep = 0, lastProgressStep = 0;
		float progress = 0;
		bool drop = false;
		StopReason stop = StopReason::None, holdReason = StopReason::NoProgress;
		Point lastSample{};
	};
	bool SameObservation(const RouteKey& key, Actor actor, const Observation& o) const {
		return key == spec_.key && o.key == key && actor == o.actor && o.physicsStep >= proofStep_ && detail::Finite(o.feet);
	}
	std::uint64_t EntryOwner(Direction dir) const { return dir == Direction::Ascend ? spec_.lowerOwner : spec_.upperOwner; }
	std::uint64_t ExitOwner(Direction dir) const { return dir == Direction::Ascend ? spec_.upperOwner : spec_.lowerOwner; }
	static Status RequireDrop(Rider& rider,StopReason reason) {
		if (!rider.drop) {
			rider.drop=true;
			rider.stop=reason>StopReason::None && reason<StopReason::Count ? reason : StopReason::Cancelled;
		}
		return Status::DropRequired;
	}
	const Rider* Lookup(const Ticket& t) const {
		if (!t.Valid() || !(t.key == spec_.key) || t.channel >= spec_.channelCount) return nullptr;
		const auto& live = riders_[t.channel];
		return live.ticket.serial == t.serial && live.ticket.actor == t.actor && live.ticket.direction == t.direction ? &live : nullptr;
	}
	Rider* Lookup(const Ticket& t) { return const_cast<Rider*>(static_cast<const TraversalLink*>(this)->Lookup(t)); }
	std::array<Rider, MaxChannels> riders_{};
	LinkSpec spec_{};
	TraversalEvidence evidence_{};
	std::uint64_t proofStep_ = 0, serial_ = 0;
	bool open_ = false;
};

} // namespace IsekaiCastleLadder
